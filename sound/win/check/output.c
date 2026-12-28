// Exercise an actual WASAPI endpoint using zero samples only. This check is
// opt-in because unattended Windows builders often have no default endpoint.
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <mmdeviceapi.h>
#include <stdio.h>
#include "../../mac/sound_mac.h"

static const float silence[2 * 8820];

static int drain(struct sm_speaker *s) {
    struct sm_speaker_state st;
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

static int round_trip(struct sm_speaker *s) {
    sm_speaker_flush(s);
    if (sm_speaker_write(s, silence, 2 * 8820) != 8820) return 1;
    sm_speaker_finish(s);
    struct sm_speaker_state st;
    sm_speaker_state(s, 0, &st);
    if (st.playing || st.queued != 8820 || st.heard) return 1;

    return drain(s);
}

// Pin only the existing default. Never modify the system route, volume or
// choose a random connected display or a wireless speaker for the test.
static int pin_default(struct sm_speaker *s) {
    static const GUID devices_class = {0xbcde0395,0xe52f,0x467c,{0x8e,0x3d,0xc4,0x57,0x92,0x91,0x69,0x2e}};
    static const GUID devices_id = {0xa95664d2,0x9614,0x4f35,{0xa7,0x46,0xde,0x8d,0xb6,0x36,0x17,0xe6}};
    IMMDeviceEnumerator *devices = NULL;
    IMMDevice *device = NULL;
    LPWSTR id = NULL;
    char current[4096];
    int ok = 0;
    if (FAILED(CoInitializeEx(NULL,COINIT_MULTITHREADED))) return 1;
    if (SUCCEEDED(CoCreateInstance(&devices_class,NULL,CLSCTX_ALL,&devices_id,(void**)&devices)) &&
        SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(devices,eRender,eMultimedia,&device)) &&
        SUCCEEDED(IMMDevice_GetId(device,&id)) &&
        WideCharToMultiByte(CP_UTF8,0,id,-1,current,sizeof current,NULL,NULL)) {
        uint8_t bytes[65536];
        if (sm_outputs(bytes,2)) return 1;
        size_t used = sm_outputs(bytes,sizeof bytes);
        int count = 0;
        for (size_t i=0; i<used;) {
            const char *item = (const char *)bytes + i;
            const char *name = item + strlen(item) + 1;
            if (!*item || !*name) return 1;
            if (!strcmp(item,current)) {
                sm_speaker_output(s,(const uint8_t*)item,strlen(item));
                ok = 1;
            }
            i += strlen(item)+strlen(name)+2;
            count++;
        }
        printf("Listed %d outputs, matched default: %s\n",count,ok?"yes":"no");
    }
    CoTaskMemFree(id);
    if (device) IMMDevice_Release(device);
    if (devices) IMMDeviceEnumerator_Release(devices);
    CoUninitialize();
    return !ok;
}

static int missing(struct sm_speaker *s) {
    const char *absent = "Bloodify-test-no-such-endpoint";
    sm_speaker_output(s, (const uint8_t *)absent, strlen(absent));
    sm_speaker_flush(s);
    if (sm_speaker_write(s, silence, 2 * 8820) != 8820) return 1;
    sm_speaker_finish(s);
    sm_speaker_play(s, true);
    for (int i=0; i<200; i++) {
        struct sm_speaker_state st;
        Sleep(10);
        sm_speaker_state(s, 0, &st);
        if (st.heard || st.error) return 1;
        if (st.unplugged && !st.playing) {
            puts("Missing endpoint paused before any frames were heard");
            return 0;
        }
    }
    return 1;
}

int main(void) {
    struct sm_speaker *s = sm_speaker_new(8820);
    if (!s) return 1;
    int failed = sm_speaker_connect(s) != 0 || round_trip(s);
    if (!failed) {
        Sleep(400); // Let the idle endpoint close, then wake it again.
        failed = pin_default(s) || round_trip(s);
    }
    if (!failed) {
        Sleep(350);
        failed = missing(s);
    }
    if (!failed) {
        sm_speaker_output(s,NULL,0);
        failed = drain(s); // Replay the exact frames that were withheld.
    }
    sm_speaker_free(s);
    return failed;
}
