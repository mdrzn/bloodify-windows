// Some Media Foundation sources round duration to whole seconds (FLAC), or
// include the encoder's priming samples (MP3, AAC). Inspect only the headers
// before handing the stream over to the reader.
#pragma once

struct trim {
    uint64_t frames;
    uint32_t skip;
};

static uint32_t be16(const BYTE *p) { return ((uint32_t)p[0] << 8) | p[1]; }
static uint32_t be32(const BYTE *p) { return (be16(p) << 16) | be16(p + 2); }
static uint64_t be64(const BYTE *p) { return ((uint64_t)be32(p) << 32) | be32(p + 4); }

static bool bytes_at(IMFByteStream *stream, uint64_t at, BYTE *dst, ULONG len) {
    ULONG got = 0;
    return SUCCEEDED(IMFByteStream_SetCurrentPosition(stream, at)) &&
           SUCCEEDED(IMFByteStream_Read(stream, dst, len, &got)) && got == len;
}

// In an AAC-only M4A, a single edit identifies the priming frames to skip.
// Cap box traversal, including across nested containers.
static uint32_t aac_edit(IMFByteStream *stream, uint64_t size) {
    const char *names[] = { "moov", "trak", "edts", "elst" };
    uint64_t at = 0;
    int depth = 0;
    for (unsigned i = 0; i < 128 && size - at >= 8; ++i) {
        BYTE b[24];
        if (!bytes_at(stream, at, b, 8)) return 0;
        uint64_t length = be32(b), header = 8;
        if (length == 1) {
            if (!bytes_at(stream, at + 8, b + 8, 8)) return 0;
            length = be64(b + 8);
            header = 16;
        }
        if (length < header || length > size - at) return 0;
        if (memcmp(b + 4, names[depth], 4)) { at += length; continue; }
        size = at + length;
        at += header;
        if (++depth == 4) {
            if (size - at < 20 || !bytes_at(stream, at, b, 20) || be32(b + 4) != 1) return 0;
            uint64_t skip = be32(b + 12);
            if (b[0] == 1) {
                if (size - at < 24 || !bytes_at(stream, at + 16, b, 8)) return 0;
                skip = be64(b);
            }
            return skip <= 8192 ? (uint32_t)skip : 0;
        }
    }
    return 0;
}

static struct trim inspect(IMFByteStream *stream, uint64_t size) {
    struct trim trim = {0};
    BYTE b[192];
    uint64_t at = 0;
    if (!bytes_at(stream, 0, b, 12)) return trim;
    if (!memcmp(b + 4, "ftyp", 4)) {
        trim.skip = aac_edit(stream, size);
        return trim;
    }
    if (!memcmp(b, "ID3", 3)) {
        at = 10;
        for (int i = 6; i < 10; ++i) at += (uint64_t)(b[i] & 127) << (7 * (9 - i));
    }
    if (!bytes_at(stream, at, b, 26)) return trim;
    if (!memcmp(b, "fLaC", 4) && (b[4] & 127) == 0) {
        trim.frames = be64(b + 18) & 0xfffffffffull;
    } else if (b[0] == 255 && (b[1] & 0xe6) == 0xe2 && bytes_at(stream, at, b, sizeof b)) {
        bool mpeg1 = (b[1] & 24) == 24;
        bool mono = (b[3] & 192) == 192;
        BYTE *tag = b + 4 + (mpeg1 ? (mono ? 17 : 32) : (mono ? 9 : 17));
        bool cbr = !memcmp(tag, "Info", 4);
        if ((!cbr && memcmp(tag, "Xing", 4)) || !(tag[7] & 1)) return trim;
        BYTE *lame = tag + 12 + ((tag[7] & 2) ? 4 : 0) + ((tag[7] & 4) ? 100 : 0) + ((tag[7] & 8) ? 4 : 0);
        if (memcmp(lame, "LAME", 4) && memcmp(lame, "Lav", 3)) return trim;
        unsigned delay = be16(lame + 21) >> 4, pad = be16(lame + 22) & 4095;
        unsigned per = mpeg1 ? 1152 : 576;
        uint64_t count = (uint64_t)be32(tag + 8) * per;
        if (count > delay + pad && delay + pad) {
            trim.frames = count - delay - pad;
            // MF discards Xing packets but leaves the CBR Info frame.
            trim.skip = delay + 1 + (cbr ? per : 0);
        }
    }
    return trim;
}
