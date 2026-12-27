// The shared Tap contract requires taking exclusive ownership of the audio
// *before* it reaches the speakers. Windows process loopback cannot do this.
// Reject real PIDs so Soloist keeps playing directly at the selected volume.
// PID zero feeds samples in memory for the cross-platform DSP tests.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "../mac/sound_mac.h"
#include <stdlib.h>
#include <string.h>

#define RING 65536u

struct sm_tap {
    uint64_t read, written, sounded;
    float ring[2 * RING];
};

struct sm_tap *sm_tap_new(int32_t pid, bool mute) {
    (void)mute;
    return pid == 0 ? calloc(1, sizeof(struct sm_tap)) : NULL;
}

void sm_tap_free(struct sm_tap *t) { free(t); }

void sm_tap_state(struct sm_tap *t, struct sm_tap_state *out) {
    *out = (struct sm_tap_state){
        .waiting = t->written - t->read,
        .quiet_ms = t->sounded ? GetTickCount64() - t->sounded : UINT64_MAX
    };
}

uint64_t sm_tap_read(struct sm_tap *t, float *out, size_t samples) {
    uint64_t n = t->written - t->read;
    if (n > samples / 2) n = samples / 2;
    if (!n) return 0;
    uint64_t start = t->read % RING, first = RING - start < n ? RING - start : n;
    memcpy(out, t->ring + 2 * start, 8 * first);
    memcpy(out + 2 * first, t->ring, 8 * (n - first));
    t->read += n;
    return n;
}

void sm_tap_put(struct sm_tap *t, const float *in, size_t samples) {
    uint64_t n = RING - (t->written - t->read);
    if (n > samples / 2) n = samples / 2;
    if (!n) return;
    for (uint64_t i = 0; i < 2 * n; ++i) {
        if (in[i] != 0) { t->sounded = GetTickCount64(); break; }
    }
    uint64_t start = t->written % RING, first = RING - start < n ? RING - start : n;
    memcpy(t->ring + 2 * start, in, 8 * first);
    memcpy(t->ring, in + 2 * first, 8 * (n - first));
    t->written += n;
}
