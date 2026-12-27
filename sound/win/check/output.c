// Exercise an actual WASAPI endpoint using zero samples only. This check is
// opt-in because unattended Windows builders often have no default endpoint.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include "../../mac/sound_mac.h"

static const float silence[2 * 8820];

static int round_trip(struct sm_speaker *s) {
    sm_speaker_flush(s);
    if (sm_speaker_write(s, silence, 2 * 8820) != 8820) return 1;
    sm_speaker_finish(s);
    struct sm_speaker_state st;
    sm_speaker_state(s, 0, &st);
    if (st.playing || st.queued != 8820 || st.heard) return 1;

    sm_speaker_play(s, true);
    ULONGLONG start = GetTickCount64();
    uint64_t previous = 0;
    do {
        Sleep(10);
        sm_speaker_state(s, 0, &st);
        if (st.error || st.unplugged || st.heard < previous || st.missing || st.underruns) break;
        previous = st.heard;
        if (st.heard == 8820 && !st.queued && st.playing) {
            sm_speaker_play(s, false);
            printf("Rendered %llu silent frames in %llu ms\n", st.heard, GetTickCount64() - start);
            return 0;
        }
    } while (GetTickCount64() - start < 8000);
    fprintf(stderr, "WASAPI error 0x%08x, unplugged %d, heard %llu, queued %llu, missing %llu\n",
            st.error, st.unplugged, st.heard, st.queued, st.missing);
    return 1;
}

int main(void) {
    struct sm_speaker *s = sm_speaker_new(8820);
    if (!s) return 1;
    int failed = sm_speaker_connect(s) != 0 || round_trip(s);
    if (!failed) {
        Sleep(400); // Let the idle endpoint close, then wake it again.
        failed = round_trip(s);
    }
    sm_speaker_free(s);
    return failed;
}
