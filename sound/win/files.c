// Local files only. Media Foundation owns demuxing and decoding.
// We retain at most one decoded block across reads, including after a seek.
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <stdlib.h>
#include <string.h>
#include "../mac/sound_mac.h"
#include "headers.h"

#define AUDIO MF_SOURCE_READER_FIRST_AUDIO_STREAM
#define RATE 44100
#define TICKS 10000000ull
#define STRIDE (2 * sizeof(float))

struct sm_file {
    CO_MTA_USAGE_COOKIE apartment;
    bool started;
    struct aiff *aiff;
    IMFSourceReader *reader;
    IMFMediaBuffer *buffer;
    BYTE *data;
    size_t left;
    uint64_t frames, at, discard, priming;
    struct converter *converter;
    uint32_t channels, rate;
    uint64_t seek_to, source_at;
    bool coarse_seek;
    float mix[32][2];
    bool eof, seeking;
};

#include "aiff.h"
#include "resample.h"

static uint64_t frames_for(uint64_t ticks) {
    return (ticks / TICKS) * RATE + (ticks % TICKS * RATE + TICKS / 2) / TICKS;
}

static uint64_t ticks_for(uint64_t frames) {
    return (frames / RATE) * TICKS + (frames % RATE * TICKS) / RATE;
}

static int32_t error_for(HRESULT hr) {
    return HRESULT_CODE(hr) > 1 ? HRESULT_CODE(hr) : ERROR_BAD_FORMAT;
}

static void release_block(struct sm_file *f) {
    if (f->buffer) {
        if (f->data) IMFMediaBuffer_Unlock(f->buffer);
        IMFMediaBuffer_Release(f->buffer);
        f->buffer = NULL;
        f->data = NULL;
    }
    f->left = 0;
}

void sm_file_close(struct sm_file *f) {
    if (!f) return;
    release_block(f);
    if (f->aiff) {
        if (f->aiff->stream) IMFByteStream_Release(f->aiff->stream);
        free(f->aiff);
    }
    if (f->reader) IMFSourceReader_Release(f->reader);
    if (f->started) MFShutdown();
    if (f->apartment) CoDecrementMTAUsage(f->apartment);
    free(f->converter);
    free(f);
}

static uint32_t field(IMFMediaType *type, const GUID *key) {
    UINT32 value = 0;
    IMFMediaType_GetUINT32(type, key, &value);
    return value;
}

// FileInfo uses the same four-byte format tags on both OSes.
static uint32_t format_tag(const GUID *id) {
    if (IsEqualGUID(id, &MFAudioFormat_PCM) || IsEqualGUID(id, &MFAudioFormat_Float)) return 0x6c70636d;
    if (IsEqualGUID(id, &MFAudioFormat_MP3)) return 0x2e6d7033;
    if (IsEqualGUID(id, &MFAudioFormat_AAC)) return 0x61616320;
    if (IsEqualGUID(id, &MFAudioFormat_FLAC)) return 0x666c6163;
    if (IsEqualGUID(id, &MFAudioFormat_ALAC) || id->Data1 == 0x616c6163) return 0x616c6163;
    return 0;
}

// Reproduce the app's stereo balance for 5.1 and 7.1, including its
// exclusion of LFE. Mono and stereo are handled by the source reader.
static void plan_mix(struct sm_file *f, uint32_t mask) {
    const float half = 0.70710678f;
    if (!mask) mask = f->channels == 6 ? 0x3f : f->channels == 8 ? 0x63f : 3;
    float left = 0, right = 0;
    for (unsigned i = 0; i < f->channels && mask; ++i) {
        unsigned bit = mask & (0u - mask);
        mask &= ~bit;
        float *g = f->mix[i];
        switch (bit) {
        case SPEAKER_FRONT_LEFT: g[0] = 1; break;
        case SPEAKER_FRONT_RIGHT: g[1] = 1; break;
        case SPEAKER_FRONT_CENTER: g[0] = g[1] = half; break;
        case SPEAKER_BACK_LEFT: case SPEAKER_SIDE_LEFT: g[0] = half; break;
        case SPEAKER_BACK_RIGHT: case SPEAKER_SIDE_RIGHT: g[1] = half; break;
        case SPEAKER_BACK_CENTER: g[0] = g[1] = 0.5f; break;
        }
        left += g[0]; right += g[1];
    }
    float gain = left > right ? left : right;
    if (gain > 1) for (unsigned i = 0; i < f->channels; ++i) {
        f->mix[i][0] /= gain; f->mix[i][1] /= gain;
    }
}

static bool check_format(IMFMediaType *type, uint32_t channels, uint32_t rate) {
    GUID id;
    return SUCCEEDED(IMFMediaType_GetGUID(type, &MF_MT_SUBTYPE, &id)) &&
           IsEqualGUID(&id, &MFAudioFormat_Float) &&
           field(type, &MF_MT_AUDIO_NUM_CHANNELS) == channels &&
           field(type, &MF_MT_AUDIO_SAMPLES_PER_SECOND) == rate &&
           field(type, &MF_MT_AUDIO_BITS_PER_SAMPLE) == 32;
}

static HRESULT output_format(struct sm_file *f) {
    IMFSourceReader *reader = f->reader;
    IMFMediaType *type = NULL;
    HRESULT hr = MFCreateMediaType(&type);
    if (FAILED(hr)) return hr;
    hr = IMFMediaType_SetGUID(type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    if (SUCCEEDED(hr)) hr = IMFMediaType_SetGUID(type, &MF_MT_SUBTYPE, &MFAudioFormat_Float);
    if (SUCCEEDED(hr)) hr = IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_NUM_CHANNELS, f->channels);
    if (SUCCEEDED(hr)) hr = IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, f->rate);
    if (SUCCEEDED(hr)) hr = IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_BITS_PER_SAMPLE, 32);
    if (SUCCEEDED(hr)) hr = IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_BLOCK_ALIGNMENT, f->channels * 4);
    if (SUCCEEDED(hr)) hr = IMFMediaType_SetUINT32(type, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, f->rate * f->channels * 4);
    if (SUCCEEDED(hr)) hr = IMFSourceReader_SetCurrentMediaType(reader, AUDIO, NULL, type);
    IMFMediaType_Release(type);
    if (FAILED(hr)) return hr;
    hr = IMFSourceReader_GetCurrentMediaType(reader, AUDIO, &type);
    if (FAILED(hr)) return hr;
    if (!check_format(type, f->channels, f->rate)) hr = MF_E_INVALIDMEDIATYPE;
    if (f->channels > 2) plan_mix(f, field(type, &MF_MT_AUDIO_CHANNEL_MASK));
    IMFMediaType_Release(type);
    return hr;
}

static HRESULT configure(struct sm_file *f, struct sm_file_info *info, struct trim trim) {
    IMFSourceReader *r = f->reader;
    HRESULT hr = IMFSourceReader_SetStreamSelection(r, MF_SOURCE_READER_ALL_STREAMS, FALSE);
    if (SUCCEEDED(hr)) hr = IMFSourceReader_SetStreamSelection(r, AUDIO, TRUE);
    if (FAILED(hr)) return hr;
    IMFMediaType *native = NULL;
    hr = IMFSourceReader_GetNativeMediaType(r, AUDIO, 0, &native);
    if (FAILED(hr)) return hr;
    GUID id = {0};
    IMFMediaType_GetGUID(native, &MF_MT_SUBTYPE, &id);
    info->format = format_tag(&id);
    info->rate = field(native, &MF_MT_AUDIO_SAMPLES_PER_SECOND);
    info->channels = field(native, &MF_MT_AUDIO_NUM_CHANNELS);
    info->bits = field(native, &MF_MT_AUDIO_BITS_PER_SAMPLE);
    info->bit_rate = field(native, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND) * 8;
    IMFMediaType_Release(native);
    if (info->rate < 1000 || info->rate > 1000000 || !info->channels || info->channels > 32)
        return MF_E_INVALIDMEDIATYPE;
    PROPVARIANT length = {0};
    hr = IMFSourceReader_GetPresentationAttribute(r, MF_SOURCE_READER_MEDIASOURCE, &MF_PD_DURATION, &length);
    if (SUCCEEDED(hr) && length.vt == VT_UI8 && length.uhVal.QuadPart <= INT64_MAX)
        info->frames = f->frames = frames_for(length.uhVal.QuadPart);
    PropVariantClear(&length);
    uint64_t hz = f->rate = (uint32_t)info->rate;
    if (trim.frames && (info->format == 0x666c6163 || info->format == 0x2e6d7033))
        info->frames = f->frames = (trim.frames * RATE + hz / 2) / hz;
    if (info->format == 0x2e6d7033 || info->format == 0x61616320)
        f->discard = f->priming = trim.skip;
    if (!f->frames) return MF_E_INVALID_FILE_FORMAT;
    // The MP3 and FLAC handlers estimate seek positions by byte offset.
    // Even their returned timestamps may be off by a second on VBR tracks.
    f->coarse_seek = info->format == 0x666c6163 || info->format == 0x2e6d7033;
    f->channels = info->channels > 2 ? info->channels : 2;
    return output_format(f);
}

int32_t sm_file_open(const uint8_t *path, size_t len, struct sm_file_info *info, struct sm_file **out) {
    *out = NULL;
    *info = (struct sm_file_info){0};
    if (!len || len > INT_MAX || memchr(path, 0, len)) return SM_NO_ENTRY;
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)path, (int)len, NULL, 0);
    if (!n || n >= 32767) return SM_NO_ENTRY;
    WCHAR *name = calloc((size_t)n + 1, sizeof(WCHAR));
    if (!name) return ERROR_OUTOFMEMORY;
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)path, (int)len, name, n) != n ||
        GetFileAttributesW(name) == INVALID_FILE_ATTRIBUTES) {
        free(name);
        return SM_NO_ENTRY;
    }
    struct sm_file *f = calloc(1, sizeof *f);
    if (!f) { free(name); return ERROR_OUTOFMEMORY; }
    // A Blood task can resume on a different worker. Hold an MTA usage cookie
    // for the file lifetime instead of pairing COM calls on different threads.
    HRESULT hr = CoIncrementMTAUsage(&f->apartment);
    if (SUCCEEDED(hr)) {
        hr = MFStartup(MF_VERSION, MFSTARTUP_LITE);
        f->started = SUCCEEDED(hr);
    }
    IMFByteStream *stream = NULL;
    if (SUCCEEDED(hr)) hr = MFCreateFile(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST,
                                         MF_FILEFLAGS_NONE, name, &stream);
    free(name);
    if (SUCCEEDED(hr)) {
        QWORD size = 0;
        BYTE magic[4];
        hr = IMFByteStream_GetLength(stream, &size);
        if (SUCCEEDED(hr) && bytes_at(stream, 0, magic, 4) && !memcmp(magic, "FORM", 4)) {
            hr = open_aiff(stream, size, f, info);
        } else if (SUCCEEDED(hr)) {
            struct trim trim = inspect(stream, size);
            hr = IMFByteStream_SetCurrentPosition(stream, 0);
            if (SUCCEEDED(hr)) hr = MFCreateSourceReaderFromByteStream(stream, NULL, &f->reader);
            if (SUCCEEDED(hr)) hr = configure(f, info, trim);
        }
        IMFByteStream_Release(stream);
    }
    if (FAILED(hr)) {
        sm_file_close(f);
        return error_for(hr);
    }
    if (f->rate != RATE) {
        f->converter = converter_new(f->rate);
        if (!f->converter) { sm_file_close(f); return ERROR_OUTOFMEMORY; }
        converter_reset(f, 0);
    }
    *out = f;
    return 0;
}

static HRESULT next_block(struct sm_file *f) {
    IMFSample *sample = NULL;
    DWORD flags = 0;
    LONGLONG pts = 0;
    HRESULT hr = IMFSourceReader_ReadSample(f->reader, AUDIO, 0, NULL, &flags, &pts, &sample);
    if (FAILED(hr)) return hr;
    f->eof = (flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0;
    if (flags & MF_SOURCE_READERF_ERROR) hr = MF_E_INVALID_FILE_FORMAT;
    if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) hr = MF_E_INVALIDMEDIATYPE;
    if (!sample) return hr;
    if (SUCCEEDED(hr) && f->discard && !f->seeking) {
        DWORD total = 0;
        size_t stride = sizeof(float) * f->channels;
        if (SUCCEEDED(IMFSample_GetTotalLength(sample, &total)) &&
            !(total % stride) && total / stride <= f->discard) {
            f->discard -= total / stride;
            IMFSample_Release(sample);
            return S_OK;
        }
    }
    if (SUCCEEDED(hr)) hr = IMFSample_ConvertToContiguousBuffer(sample, &f->buffer);
    IMFSample_Release(sample);
    if (FAILED(hr)) return hr;
    DWORD bytes = 0;
    hr = IMFMediaBuffer_Lock(f->buffer, &f->data, NULL, &bytes);
    if (FAILED(hr)) return hr;
    size_t stride = sizeof(float) * f->channels;
    if (bytes % stride) return MF_E_INVALID_FILE_FORMAT;
    f->left = bytes / stride;
    if (f->seeking && f->left) {
        // A compressed stream can land on an earlier packet. Anchor once,
        // then count decoded frames to avoid accumulating timestamp rounding.
        uint64_t ticks = pts > 0 ? (uint64_t)pts : 0;
        uint64_t first = ticks / TICKS * f->rate + (ticks % TICKS * f->rate + TICKS / 2) / TICKS;
        uint64_t target = f->seek_to + f->priming;
        f->discard = first < target ? target - first : 0;
        f->seeking = false;
    }
    if (f->discard) {
        uint64_t skip = f->discard < f->left ? f->discard : f->left;
        f->data += skip * stride;
        f->left -= skip;
        f->discard -= skip;
    }
    return S_OK;
}

static int64_t read_source(struct sm_file *f, float *out, size_t want) {
    size_t got = 0;
    if (f->aiff) return read_aiff(f, out, want);
    while (got < want) {
        if (!f->left) {
            release_block(f);
            if (f->eof) break;
            HRESULT hr = next_block(f);
            if (FAILED(hr)) {
                release_block(f);
                return -error_for(hr);
            }
            if (!f->left) continue;
        }
        size_t n = f->left < want - got ? f->left : want - got;
        if (f->channels == 2) {
            memcpy(out + got * 2, f->data, n * STRIDE);
        } else {
            const float *in = (const float *)f->data;
            for (size_t i = 0; i < n; ++i, in += f->channels) {
                float l = 0, r = 0;
                for (uint32_t j = 0; j < f->channels; ++j) {
                    l += in[j] * f->mix[j][0];
                    r += in[j] * f->mix[j][1];
                }
                out[2 * (got + i)] = l;
                out[2 * (got + i) + 1] = r;
            }
        }
        f->data += n * f->channels * sizeof(float);
        f->left -= n;
        got += n;
    }
    f->source_at += got;
    return (int64_t)got;
}

int64_t sm_file_read(struct sm_file *f, float *out, size_t samples) {
    size_t want = samples / 2;
    if (want > f->frames - f->at) want = f->frames - f->at;
    int64_t got = f->converter ? converted(f, out, want) : read_source(f, out, want);
    if (got > 0) f->at += got;
    return got;
}

int32_t sm_file_seek(struct sm_file *f, uint64_t frame) {
    if (frame > f->frames) frame = f->frames;
    if (frame == f->at) return 0;
    if (f->aiff) {
        f->at = frame;
        f->aiff->position = converter_reset(f, frame);
        return 0;
    }
    int64_t start = f->converter ? window_start(f, frame) : (int64_t)frame;
    uint64_t desired = start > 0 ? (uint64_t)start : 0;
    // On coarse sources count samples from the last known position. Forward
    // jumps keep the decoded block, backward jumps rewind the source.
    if (f->coarse_seek && !f->eof && desired >= f->source_at && frame < f->frames) {
        uint64_t skip = desired - f->source_at;
        size_t buffered = skip < f->left ? (size_t)skip : f->left;
        if (buffered) f->data += buffered * f->channels * sizeof(float);
        f->left -= buffered;
        f->discard += skip - buffered;
        f->source_at = converter_reset(f, frame);
        f->at = frame;
        return 0;
    }
    if (frame < f->frames) {
        // Pre-roll to give compressed formats and resamplers some history.
        PROPVARIANT target = {0};
        target.vt = VT_I8;
        // Seek in whole seconds to preserve the resampler phase.
        uint64_t seconds = f->coarse_seek ? 0 : frame / RATE;
        target.hVal.QuadPart = seconds > 2 ? ticks_for((seconds - 2) * RATE) : 0;
        HRESULT hr = IMFSourceReader_SetCurrentPosition(f->reader, &GUID_NULL, &target);
        if (FAILED(hr)) return hr;
    }
    release_block(f);
    f->source_at = f->seek_to = converter_reset(f, frame);
    f->discard = f->coarse_seek ? f->seek_to + f->priming : 0;
    f->at = frame;
    f->eof = frame == f->frames;
    f->seeking = !f->coarse_seek && !f->eof;
    return 0;
}
