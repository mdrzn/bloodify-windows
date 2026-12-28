// The render thread owns every WASAPI object. It opens the selected endpoint on
// play, sleeps on its events and drains on pause, leaving the Blood thread free.
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <mmdeviceapi.h>
#include <propsys.h>
#include <audioclient.h>
#include <avrt.h>
#include <malloc.h>
#include "../common/speaker_core.h"

// From mmdeviceapi.h and audioclient.h. These interface IDs are absent from
// uuid.lib and the SDK only declares __uuidof for its C++ interfaces.
static const GUID cls_devices = {0xbcde0395,0xe52f,0x467c,{0x8e,0x3d,0xc4,0x57,0x92,0x91,0x69,0x2e}};
static const GUID iid_devices = {0xa95664d2,0x9614,0x4f35,{0xa7,0x46,0xde,0x8d,0xb6,0x36,0x17,0xe6}};
static const GUID iid_audio = {0x1cb9ad4c,0xdbfa,0x4c32,{0xb1,0x78,0xc2,0xf5,0x68,0xa7,0x03,0xb2}};
static const GUID iid_sink = {0xf294acfc,0x3146,0x4483,{0xa7,0xbf,0xad,0xdc,0xa7,0xc2,0x60,0xe2}};

static uint64_t now_ns(void) {
    LARGE_INTEGER tick, freq;
    QueryPerformanceCounter(&tick);
    QueryPerformanceFrequency(&freq);
    return tick.QuadPart / freq.QuadPart * 1000000000ull +
           tick.QuadPart % freq.QuadPart * 1000000000ull / freq.QuadPart;
}

static void soon(struct sm_speaker *s) {
    if (s->wake) SetEvent(s->wake);
}

// Device discovery runs on a library worker only when the picker is opened.
// Pack complete UTF-8 (endpoint ID, display name) pairs separated by NULs.
// The opaque ID, never a translated or duplicated display name, is the key.
static const PROPERTYKEY friendly_name = {
    {0xa45c254e,0xdf1c,0x4efd,{0x80,0x20,0x67,0xd1,0x46,0xa8,0x50,0xe0}}, 14
};

uint64_t sm_outputs(uint8_t *dst, uint64_t room) {
    if (!dst || !room || room > INT_MAX) return 0;
    HRESULT init = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(init) && init != RPC_E_CHANGED_MODE) return 0;
    IMMDeviceEnumerator *devices = NULL;
    IMMDeviceCollection *list = NULL;
    UINT count = 0;
    uint64_t used = 0;
    if (SUCCEEDED(CoCreateInstance(&cls_devices, NULL, CLSCTX_ALL, &iid_devices, (void **)&devices)) &&
        SUCCEEDED(IMMDeviceEnumerator_EnumAudioEndpoints(devices, eRender, DEVICE_STATE_ACTIVE, &list))) {
        IMMDeviceCollection_GetCount(list, &count);
    }
    for (UINT i=0; i<count && used<room; i++) {
        IMMDevice *device = NULL;
        LPWSTR id = NULL;
        IPropertyStore *props = NULL;
        PROPVARIANT value = {0};
        if (FAILED(IMMDeviceCollection_Item(list, i, &device))) continue;
        if (SUCCEEDED(IMMDevice_GetId(device, &id)) && wcslen(id) < OUTPUT_CHARS &&
            SUCCEEDED(IMMDevice_OpenPropertyStore(device, STGM_READ, &props)) &&
            SUCCEEDED(IPropertyStore_GetValue(props, &friendly_name, &value)) &&
            value.vt == VT_LPWSTR && value.pwszVal && *value.pwszVal) {
            int cap = (int)(room-used);
            int k = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, id, -1, (char *)dst+used, cap, NULL, NULL);
            if (k>1 && k<cap) {
                int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.pwszVal, -1,
                                           (char *)dst+used+k, cap-k, NULL, NULL);
                if (n>1) used += k+n;
            }
        }
        PropVariantClear(&value);
        if (props) IPropertyStore_Release(props);
        CoTaskMemFree(id);
        IMMDevice_Release(device);
    }
    if (list) IMMDeviceCollection_Release(list);
    if (devices) IMMDeviceEnumerator_Release(devices);
    if (SUCCEEDED(init)) CoUninitialize();
    return used;
}

// The render thread takes a short snapshot on attach. Never hold a lock
// during COM calls, while waiting for hardware or while filling buffers.
void sm_speaker_output(struct sm_speaker *s, const uint8_t *id, uint64_t length) {
    WCHAR choice[OUTPUT_CHARS] = {0};
    if (length) {
        if (!id || length > OUTPUT_CHARS*4 || memchr(id,0,(size_t)length) ||
            !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,(const char*)id,(int)length,
                                 choice,OUTPUT_CHARS-1)) {
            // Invalid saved identity must never send private audio to default speakers.
            wcscpy_s(choice, OUTPUT_CHARS, L"invalid endpoint");
        }
    }
    AcquireSRWLockExclusive(&s->output_lock);
    if (wcscmp(s->output, choice)) {
        wcscpy_s(s->output, OUTPUT_CHARS, choice);
        s->output_revision++;
    }
    ReleaseSRWLockExclusive(&s->output_lock);
    soon(s);
}

struct endpoint {
    bool pinned;
    uint64_t revision;
    IMMDevice *device;
    IAudioClient *client;
    IAudioRenderClient *sink;
    UINT32 frames;
    LPWSTR id;
    bool started;
};

static void drop(struct endpoint *e) {
    if (e->started) IAudioClient_Stop(e->client);
    if (e->sink) IAudioRenderClient_Release(e->sink);
    if (e->client) IAudioClient_Release(e->client);
    if (e->device) IMMDevice_Release(e->device);
    CoTaskMemFree(e->id);
    memset(e, 0, sizeof *e);
}

static HRESULT attach(struct endpoint *e, IMMDeviceEnumerator *devices, HANDLE ready, struct sm_speaker *s) {
    WCHAR choice[OUTPUT_CHARS];
    AcquireSRWLockShared(&s->output_lock);
    e->revision = s->output_revision;
    wcscpy_s(choice, OUTPUT_CHARS, s->output);
    ReleaseSRWLockShared(&s->output_lock);
    e->pinned = choice[0] != 0;
    HRESULT hr = e->pinned ? IMMDeviceEnumerator_GetDevice(devices, choice, &e->device) :
                             IMMDeviceEnumerator_GetDefaultAudioEndpoint(devices, eRender, eMultimedia, &e->device);
    if (e->pinned) {
        DWORD state;
        if (FAILED(hr) || FAILED(IMMDevice_GetState(e->device, &state)) || state != DEVICE_STATE_ACTIVE)
            return AUDCLNT_E_DEVICE_INVALIDATED;
    }
    if (FAILED(hr)) return hr;
    hr = IMMDevice_GetId(e->device, &e->id);
    if (FAILED(hr)) return hr;
    hr = IMMDevice_Activate(e->device, &iid_audio, CLSCTX_ALL, NULL, (void **)&e->client);
    if (FAILED(hr)) return hr;
    WAVEFORMATEX format = { WAVE_FORMAT_IEEE_FLOAT, 2, RATE, RATE * 8, 8, 32, 0 };
    DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                  AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    hr = IAudioClient_Initialize(e->client, AUDCLNT_SHAREMODE_SHARED, flags, 0, 0, &format, NULL);
    if (FAILED(hr)) return hr;
    hr = IAudioClient_GetBufferSize(e->client, &e->frames);
    if (FAILED(hr)) return hr;
    hr = IAudioClient_SetEventHandle(e->client, ready);
    if (FAILED(hr)) return hr;
    REFERENCE_TIME delay = 0;
    IAudioClient_GetStreamLatency(e->client, &delay);
    s->latency = delay > 0 ? (uint64_t)delay * 100 : 0;
    return IAudioClient_GetService(e->client, &iid_sink, (void **)&e->sink);
}

// A missing endpoint pauses playback. A user switching to a new one while
// the old one is still present should instead hear the next frame there.
static bool changed(IMMDeviceEnumerator *devices, const struct endpoint *e) {
    IMMDevice *current = NULL;
    LPWSTR id = NULL;
    if (FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(devices, eRender, eMultimedia, &current))) return false;
    bool different = SUCCEEDED(IMMDevice_GetId(current, &id)) && wcscmp(id, e->id) != 0;
    CoTaskMemFree(id);
    IMMDevice_Release(current);
    return different;
}

static HRESULT fill(struct endpoint *e, struct sm_speaker *s) {
    UINT32 waiting = 0;
    HRESULT hr = IAudioClient_GetCurrentPadding(e->client, &waiting);
    if (FAILED(hr) || waiting >= e->frames) return hr;
    UINT32 n = e->frames - waiting;
    BYTE *data = NULL;
    hr = IAudioRenderClient_GetBuffer(e->sink, n, &data);
    if (FAILED(hr)) return hr;
    // The bytes ahead of the new block have to play before its first frame.
    render(s, (float *)data, n, now_ns() + waiting * 1000000000ull / RATE);
    hr = IAudioRenderClient_ReleaseBuffer(e->sink, n, 0);
    if (SUCCEEDED(hr) && !e->started) {
        hr = IAudioClient_Start(e->client);
        e->started = SUCCEEDED(hr);
    }
    return hr;
}

static DWORD WINAPI pump(void *arg) {
    struct sm_speaker *s = arg;
    IMMDeviceEnumerator *devices = NULL;
    struct endpoint e = {0};
    HANDLE events[2] = { s->wake, CreateEventW(NULL, FALSE, FALSE, NULL) };
    DWORD task = 0;
    HANDLE priority = AvSetMmThreadCharacteristicsW(L"Audio", &task);
    HRESULT init = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    HRESULT hr = FAILED(init) ? init : CoCreateInstance(&cls_devices, NULL, CLSCTX_ALL,
                                                        &iid_devices, (void **)&devices);
    if (!events[1]) hr = E_OUTOFMEMORY;
    ULONGLONG check = 0, changed_at = 0, idle = 0, retry = 0;
    while (!s->closing) {
        if (!s->playing && !e.client) {
            if (s->dropped != s->flushed) go_back(s, s->flushed);
            WaitForSingleObject(s->wake, INFINITE);
            continue;
        }
        ULONGLONG now = GetTickCount64();
        if (e.client && e.revision != s->output_revision) {
            uint64_t at = heard_by(s, now_ns());
            drop(&e);
            go_back(s, at);
            retry = 0;
        }
        if (!e.client && SUCCEEDED(hr)) {
            hr = attach(&e, devices, events[1], s);
            check = now + 500;
            changed_at = idle = 0;
        }
        if (SUCCEEDED(hr) && now >= check) {
            check = now + 500;
            DWORD state = 0;
            if (FAILED(IMMDevice_GetState(e.device, &state)) || state != DEVICE_STATE_ACTIVE) {
                hr = AUDCLNT_E_DEVICE_INVALIDATED;
            } else if (e.pinned || !changed(devices, &e)) {
                changed_at = 0;
            } else if (!changed_at) {
                changed_at = now;
            } else if (now - changed_at >= 1000) {
                uint64_t at = heard_by(s, now_ns());
                drop(&e);
                go_back(s, at);
                continue;
            }
        }
        if (SUCCEEDED(hr)) hr = fill(&e, s);
        if (FAILED(hr)) {
            bool lost = (e.started || e.pinned) && (hr == AUDCLNT_E_DEVICE_INVALIDATED ||
                                      hr == AUDCLNT_E_RESOURCES_INVALIDATED);
            uint64_t at = heard_by(s, now_ns());
            drop(&e);
            go_back(s, at);
            if (lost) {
                s->unplugged = true;
                s->playing = false;
            } else if (!devices || !events[1] || (retry && now - retry >= 6000)) {
                s->error = hr;
                s->playing = false;
            } else {
                if (!retry) retry = now;
                WaitForSingleObject(s->wake, 100);
                hr = S_OK;
                continue;
            }
            if (devices && events[1]) hr = S_OK;
            retry = 0;
            continue;
        }
        retry = 0;
        if (!s->playing && s->quiet) {
            if (!idle) idle = now;
            if (now - idle >= 150 && heard_by(s, now_ns()) >= s->read) {
                drop(&e);
                continue;
            }
        } else idle = 0;
        // A vanished endpoint can stop sending events. Check its state even then.
        WaitForMultipleObjects(2, events, FALSE, 500);
    }
    drop(&e);
    if (devices) IMMDeviceEnumerator_Release(devices);
    if (SUCCEEDED(init)) CoUninitialize();
    if (priority) AvRevertMmThreadCharacteristics(priority);
    if (events[1]) CloseHandle(events[1]);
    return 0;
}

int32_t sm_speaker_connect(struct sm_speaker *s) {
    s->wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!s->wake) return (int32_t)GetLastError();
    s->worker = CreateThread(NULL, 0, pump, s, 0, NULL);
    return s->worker ? 0 : (int32_t)GetLastError();
}

void sm_speaker_free(struct sm_speaker *s) {
    if (!s) return;
    if (s->worker) {
        sm_speaker_play(s, false);
        for (int i = 0; i < 12 && (!s->quiet || heard_by(s, now_ns()) < s->read); i++) Sleep(5);
        s->closing = true;
        soon(s);
        WaitForSingleObject(s->worker, INFINITE);
        CloseHandle(s->worker);
    }
    if (s->wake) CloseHandle(s->wake);
    free(s->ring);
    _aligned_free(s);
}
