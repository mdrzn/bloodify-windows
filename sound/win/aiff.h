// Windows has no built-in Media Foundation source for AIFF. Decode packed
// integer PCM directly, keeping a bounded source window across reads.
#pragma once

struct aiff {
    IMFByteStream *stream;
    uint64_t offset, frames, position;
    unsigned width, channels, rate;
    bool little;
    BYTE block[32768];
};

static HRESULT open_aiff(IMFByteStream *stream, uint64_t size, struct sm_file *f, struct sm_file_info *info) {
    struct aiff *a = calloc(1, sizeof *a);
    if (!a) return E_OUTOFMEMORY;
    f->aiff = a;
    BYTE b[24];
    if (!bytes_at(stream, 0, b, 12)) return MF_E_INVALID_FILE_FORMAT;
    bool compressed = !memcmp(b + 8, "AIFC", 4);
    if (!compressed && memcmp(b + 8, "AIFF", 4)) return MF_E_INVALID_FILE_FORMAT;
    uint64_t at = 12, sound_bytes = 0;
    for (int i = 0; i < 4096 && at <= size && size - at >= 8; ++i) {
        if (!bytes_at(stream, at, b, 8)) return MF_E_INVALID_FILE_FORMAT;
        uint64_t length = be32(b + 4);
        at += 8;
        if (length > size - at) return MF_E_INVALID_FILE_FORMAT;
        if (!memcmp(b, "COMM", 4)) {
            ULONG n = compressed ? 22 : 18;
            if (length < n || !bytes_at(stream, at, b, n)) return MF_E_INVALID_FILE_FORMAT;
            a->channels = be16(b);
            a->frames = be32(b + 2);
            unsigned bits = be16(b + 6);
            a->width = bits / 8;
            // 80-bit extended sample rate, with an explicit integer bit.
            int e = (int)be16(b + 8) - 16383;
            if (e < 9 || e > 19 || bits % 8 || !bits || bits > 32 || !a->channels || a->channels > 2)
                return MF_E_INVALIDMEDIATYPE;
            a->rate = (unsigned)(be64(b + 10) >> (63 - e));
            if (a->rate < 1000) return MF_E_INVALIDMEDIATYPE;
            if (compressed && memcmp(b + 18, "NONE", 4) && memcmp(b + 18, "twos", 4)) {
                if (memcmp(b + 18, "sowt", 4)) return MF_E_INVALIDMEDIATYPE;
                a->little = true;
            }
        } else if (!memcmp(b, "SSND", 4)) {
            if (length < 8 || !bytes_at(stream, at, b, 8) || be32(b) > length - 8)
                return MF_E_INVALID_FILE_FORMAT;
            a->offset = at + 8 + be32(b);
            sound_bytes = length - 8 - be32(b);
        }
        if (sound_bytes && a->frames) break;
        at += length + (length & 1);
    }
    if (!a->frames || a->frames * a->width * a->channels > sound_bytes)
        return MF_E_INVALID_FILE_FORMAT;
    info->frames = f->frames = (a->frames * RATE + a->rate / 2) / a->rate;
    info->rate = f->rate = a->rate;
    info->channels = a->channels;
    info->bits = a->width * 8;
    info->bit_rate = info->bits * a->rate * a->channels;
    info->format = 0x6c70636d;
    a->stream = stream;
    IMFByteStream_AddRef(stream);
    return S_OK;
}

static float pcm(const BYTE *p, const struct aiff *a) {
    uint32_t bits = 0;
    for (unsigned i = 0; i < a->width; ++i)
        bits = (bits << 8) | p[a->little ? a->width - i - 1 : i];
    return (int32_t)(bits << (32 - 8 * a->width)) * (1.0f / 2147483648.0f);
}

static int64_t read_aiff(struct sm_file *f, float *out, size_t want) {
    struct aiff *a = f->aiff;
    size_t stride = a->channels * a->width;
    if (want > a->frames - a->position) want = a->frames - a->position;
    size_t done = 0;
    while (done < want) {
        size_t n = want - done;
        if (n > sizeof a->block / stride) n = sizeof a->block / stride;
        if (!bytes_at(a->stream, a->offset + a->position * stride, a->block, (ULONG)(n * stride)))
            return -ERROR_READ_FAULT;
        for (size_t i = 0; i < n; ++i) {
            const BYTE *p = a->block + i * stride;
            out[(done + i) * 2] = pcm(p, a);
            out[(done + i) * 2 + 1] = pcm(p + (a->channels - 1) * a->width, a);
        }
        a->position += n;
        done += n;
    }
    return (int64_t)done;
}
