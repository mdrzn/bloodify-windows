// Convert at a fixed ratio after trimming at the file rate. Asking the source
// reader to convert first loses a fraction of a frame of encoder delay, and
// can lose the last frame. A windowed sinc table repeats at the GCD of the
// sample rates. Only a small sliding window of decoded stereo stays in RAM.
#pragma once
#include <math.h>

#define BLOCK 4096
#define MAX_PHASES 1024
struct converter {
    uint32_t phases, radius;
    int64_t first;
    size_t count;
    float samples[BLOCK * 2];
    float table[];
};

static uint32_t gcd(uint32_t a, uint32_t b) {
    while (b) { uint32_t t = a % b; a = b; b = t; }
    return a;
}

static struct converter *converter_new(uint32_t rate) {
    uint32_t phases = RATE / gcd(RATE, rate);
    if (phases > MAX_PHASES) phases = MAX_PHASES;
    uint32_t radius = rate > RATE ? (uint32_t)(32ull * rate / RATE) : 32;
    if (radius > 192) radius = 192;
    struct converter *c = calloc(1, sizeof *c + (phases + 1) * radius * 2 * sizeof(float));
    if (!c) return NULL;
    c->radius = radius;
    c->phases = phases;
    const double pi = 3.14159265358979323846;
    double cutoff = rate > RATE ? 0.95 * RATE / rate : 1;
    for (uint32_t p = 0; p <= phases; ++p) {
        float *row = c->table + p * 2 * radius;
        double sum = 0;
        for (uint32_t j = 0; j < 2 * radius; ++j) {
            double x = (double)j - radius + 1 - (double)p / phases;
            double a = pi * x / radius;
            double window = 0.42 + 0.5 * cos(a) + 0.08 * cos(2 * a);
            double sinc = x == 0 ? cutoff : sin(pi * x * cutoff) / (pi * x);
            row[j] = (float)(sinc * window);
            sum += row[j];
        }
        for (uint32_t j = 0; j < 2 * radius; ++j) row[j] = (float)(row[j] / sum);
    }
    return c;
}

static uint64_t source_frame(const struct sm_file *f, uint64_t frame) {
    return frame / RATE * f->rate + frame % RATE * f->rate / RATE;
}

static int64_t window_start(const struct sm_file *f, uint64_t frame) {
    return (int64_t)source_frame(f, frame) + 1 - f->converter->radius;
}

// Begin a new run at a seek or on open. Unavailable history is silence.
static uint64_t converter_reset(struct sm_file *f, uint64_t frame) {
    struct converter *c = f->converter;
    if (!c) return frame;
    c->first = window_start(f, frame);
    c->count = c->first < 0 ? (size_t)-c->first : 0;
    memset(c->samples, 0, c->count * 2 * sizeof(float));
    return c->first > 0 ? (uint64_t)c->first : 0;
}

static int64_t read_source(struct sm_file *f, float *out, size_t want);

static int64_t converted(struct sm_file *f, float *out, size_t want) {
    struct converter *c = f->converter;
    size_t taps = c->radius * 2;
    for (size_t i = 0; i < want; ++i) {
        uint64_t frame = f->at + i;
        int64_t start = window_start(f, frame);
        size_t offset = (size_t)(start - c->first);
        if (offset + taps > c->count) {
            if (offset > c->count) return (int64_t)i;
            size_t keep = c->count - offset;
            memmove(c->samples, c->samples + offset * 2, keep * 2 * sizeof(float));
            int64_t got = read_source(f, c->samples + keep * 2, BLOCK - keep);
            if (got < 0) return got;
            size_t filled = keep + (size_t)got;
            if (filled < taps) {
                if (filled < c->radius) return (int64_t)i;
                memset(c->samples + filled * 2, 0, (taps - filled) * 2 * sizeof(float));
            }
            c->first = start;
            c->count = filled;
            offset = 0;
        }
        uint64_t part = (frame % RATE * f->rate) % RATE;
        uint32_t phase = (uint32_t)((part * c->phases + RATE / 2) / RATE);
        const float *weights = c->table + phase * taps;
        const float *src = c->samples + offset * 2;
        double l = 0, r = 0;
        for (size_t j = 0; j < taps; ++j) {
            l += weights[j] * src[j * 2];
            r += weights[j] * src[j * 2 + 1];
        }
        out[i * 2] = (float)l;
        out[i * 2 + 1] = (float)r;
    }
    return (int64_t)want;
}
