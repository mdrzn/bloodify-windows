// System Media Transport Controls for a desktop HWND. These APIs ship with
// Windows 10. Only load a session when the user has enabled the feature.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0a00
#include "media.h"
#include <roapi.h>
#include <winstring.h>
#include <shcore.h>
#include <shlwapi.h>
#include <windows.storage.streams.h>
#include <windows.media.h>
#include <systemmediatransportcontrolsinterop.h>
#include <stdlib.h>
#include <stdint.h>

typedef __x_ABI_CWindows_CMedia_CISystemMediaTransportControls Controls;
typedef __x_ABI_CWindows_CMedia_CISystemMediaTransportControls2 Controls2;
typedef __x_ABI_CWindows_CMedia_CISystemMediaTransportControlsDisplayUpdater Display;
typedef __x_ABI_CWindows_CMedia_CIMusicDisplayProperties Music;
typedef __x_ABI_CWindows_CMedia_CIMusicDisplayProperties2 Music2;
typedef __x_ABI_CWindows_CMedia_CISystemMediaTransportControlsTimelineProperties Timeline;
typedef struct __x_ABI_CWindows_CFoundation_CTimeSpan Span;
typedef enum __x_ABI_CWindows_CMedia_CSystemMediaTransportControlsButton Button;
typedef __x_ABI_CWindows_CMedia_CISystemMediaTransportControlsButtonPressedEventArgs KeyArgs;
typedef __x_ABI_CWindows_CMedia_CIPlaybackPositionChangeRequestedEventArgs PositionArgs;
typedef __FITypedEventHandler_2_Windows__CMedia__CSystemMediaTransportControls_Windows__CMedia__CSystemMediaTransportControlsButtonPressedEventArgs KeyHandler;
typedef __FITypedEventHandler_2_Windows__CMedia__CSystemMediaTransportControls_Windows__CMedia__CPlaybackPositionChangeRequestedEventArgs PositionHandler;
typedef __FITypedEventHandler_2_Windows__CMedia__CSystemMediaTransportControls_Windows__CMedia__CSystemMediaTransportControlsButtonPressedEventArgsVtbl KeyVtbl;
typedef __FITypedEventHandler_2_Windows__CMedia__CSystemMediaTransportControls_Windows__CMedia__CPlaybackPositionChangeRequestedEventArgsVtbl PositionVtbl;

// From windows.media.h and systemmediatransportcontrolsinterop.h. The C
// headers declare these IIDs but the desktop UUID import lib lacks them.
static const IID id_interop = {0xddb0472d,0xc911,0x4a1f,{0x86,0xd9,0xdc,0x3d,0x71,0xa9,0x5f,0x5a}};
static const IID id_controls = {0x99fa3ff4,0x1742,0x42a6,{0x90,0x2e,0x08,0x7d,0x41,0xf9,0x65,0xec}};
static const IID id_controls2 = {0xea98d2f6,0x7f3c,0x4af2,{0xa5,0x86,0x72,0x88,0x98,0x08,0xef,0xb1}};
static const IID id_timeline = {0x5125316a,0xc3a2,0x475b,{0x85,0x07,0x93,0x53,0x4d,0xc8,0x8f,0x15}};
static const IID id_music2 = {0x00368462,0x97d3,0x44b9,{0xb0,0x0f,0x00,0x8a,0xfc,0xef,0xaf,0x18}};
static const IID id_key = {0x0557e996,0x7b23,0x5bae,{0xaa,0x81,0xea,0x0d,0x67,0x11,0x43,0xa4}};
static const IID id_position = {0x44e34f15,0xbdc0,0x50a7,{0xac,0xe4,0x39,0xe9,0x1f,0xb7,0x53,0xf1}};

// No Blood objects or shared session state cross the callback boundary.
// A late event from a previous registration cannot control a new session.
typedef struct Listener {
    KeyHandler key;
    PositionHandler position;
    LONG refs;
    HWND window;
    WPARAM generation;
} Listener;
static WPARAM serial;
static struct {
    Controls *controls;
    Controls2 *extended;
    Display *display;
    Listener *listener;
    EventRegistrationToken key, position;
    BOOL initialized, keys, positions, active;
    double duration;
} session;

static ULONG retain(Listener *l) { return InterlockedIncrement(&l->refs); }
static ULONG drop(Listener *l) {
    LONG remaining = InterlockedDecrement(&l->refs);
    if (!remaining) free(l);
    return remaining;
}
static HRESULT query(Listener *l, REFIID iid, void **out) {
    if (!out) return E_POINTER;
    *out = NULL;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IAgileObject) ||
        IsEqualIID(iid, &id_key)) *out = &l->key;
    else if (IsEqualIID(iid, &id_position)) *out = &l->position;
    else return E_NOINTERFACE;
    retain(l);
    return S_OK;
}
#define OWNER(p, field) CONTAINING_RECORD(p, Listener, field)
static ULONG STDMETHODCALLTYPE key_add(KeyHandler *p) { return retain(OWNER(p, key)); }
static ULONG STDMETHODCALLTYPE key_release(KeyHandler *p) { return drop(OWNER(p, key)); }
static HRESULT STDMETHODCALLTYPE key_query(KeyHandler *p, REFIID id, void **v) { return query(OWNER(p, key), id, v); }
static ULONG STDMETHODCALLTYPE pos_add(PositionHandler *p) { return retain(OWNER(p, position)); }
static ULONG STDMETHODCALLTYPE pos_release(PositionHandler *p) { return drop(OWNER(p, position)); }
static HRESULT STDMETHODCALLTYPE pos_query(PositionHandler *p, REFIID id, void **v) { return query(OWNER(p, position), id, v); }
static void send_command(Listener *l, int action, UINT32 ms) {
    PostMessageW(l->window, BLOODIFY_TRANSPORT, l->generation | (WPARAM)action, (LPARAM)ms);
}
static HRESULT STDMETHODCALLTYPE key_pressed(KeyHandler *p, Controls *sender, KeyArgs *args) {
    (void)sender;
    Button key;
    HRESULT result = args->lpVtbl->get_Button(args, &key);
    if (FAILED(result)) return result;
    int action;
    switch (key) {
        case SystemMediaTransportControlsButton_Next: action = 2; break;
        case SystemMediaTransportControlsButton_Previous: action = 3; break;
        case SystemMediaTransportControlsButton_Play: action = 4; break;
        case SystemMediaTransportControlsButton_Stop:
        case SystemMediaTransportControlsButton_Pause: action = 5; break;
        default: return S_OK;
    }
    send_command(OWNER(p, key), action, 0);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE requested(PositionHandler *p, Controls *sender, PositionArgs *args) {
    (void)sender;
    Span at;
    HRESULT result = args->lpVtbl->get_RequestedPlaybackPosition(args, &at);
    if (FAILED(result)) return result;
    if (at.Duration >= 0 && at.Duration / 10000 <= UINT32_MAX)
        send_command(OWNER(p, position), 6, (UINT32)(at.Duration / 10000));
    return S_OK;
}
static KeyVtbl keys = {key_query, key_add, key_release, key_pressed};
static PositionVtbl positions = {pos_query, pos_add, pos_release, requested};

int media_command(WPARAM tag, LPARAM param, double *value) {
    if (!session.active || (tag & ~(WPARAM)7) != session.listener->generation) return 0;
    int action = tag & 7;
    if (action < 2 || action > 6) return 0;
    *value = 0;
    if (action == 6) {
        if (!session.positions || session.duration <= 0 || (UINT_PTR)param > UINT32_MAX) return 0;
        *value = (UINT32)param / 1000.0;
        if (*value > session.duration) *value = session.duration;
    }
    return action;
}

static HSTRING string(const WCHAR *text) {
    HSTRING result = NULL;
    if (text) WindowsCreateString(text, (UINT32)wcslen(text), &result);
    return result;
}
static void reset_track(void) {
    session.active = FALSE;
    Controls *c = session.controls;
    if (c) {
        c->lpVtbl->put_PlaybackStatus(c, MediaPlaybackStatus_Closed);
        c->lpVtbl->put_IsEnabled(c, FALSE);
    }
    Display *d = session.display;
    if (d) {
        d->lpVtbl->ClearAll(d);
        d->lpVtbl->Update(d);
    }
}
void media_close(void) {
    Controls *c = session.controls;
    Controls2 *ext = session.extended;
    reset_track();
    if (session.keys) c->lpVtbl->remove_ButtonPressed(c, session.key);
    if (session.positions) ext->lpVtbl->remove_PlaybackPositionChangeRequested(ext, session.position);
    if (session.listener) drop(session.listener);
    if (session.display) session.display->lpVtbl->Release(session.display);
    if (ext) ext->lpVtbl->Release(ext);
    if (c) c->lpVtbl->Release(c);
    BOOL initialized = session.initialized;
    ZeroMemory(&session, sizeof session);
    if (initialized) RoUninitialize();
}

HRESULT media_open(HWND window) {
    if (session.controls) return S_OK;
    if (!window) return E_INVALIDARG;
    HRESULT hr = RoInitialize(RO_INIT_SINGLETHREADED);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) return hr;
    session.initialized = SUCCEEDED(hr);
    HSTRING name = string(L"Windows.Media.SystemMediaTransportControls");
    ISystemMediaTransportControlsInterop *interop = NULL;
    hr = RoGetActivationFactory(name, &id_interop, (void **)&interop);
    WindowsDeleteString(name);
    if (FAILED(hr)) goto fail;
    hr = interop->lpVtbl->GetForWindow(interop, window, &id_controls, (void **)&session.controls);
    interop->lpVtbl->Release(interop);
    if (FAILED(hr)) goto fail;
    Controls *c = session.controls;
    hr = c->lpVtbl->get_DisplayUpdater(c, &session.display);
    if (FAILED(hr)) goto fail;
    Listener *l = session.listener = calloc(1, sizeof *l);
    if (!l) { hr = E_OUTOFMEMORY; goto fail; }
    l->key.lpVtbl = &keys;
    l->position.lpVtbl = &positions;
    l->refs = 1;
    l->window = window;
    l->generation = (serial += 8);
    hr = c->lpVtbl->add_ButtonPressed(c, &l->key, &session.key);
    if (FAILED(hr)) goto fail;
    session.keys = TRUE;
    c->lpVtbl->put_IsPlayEnabled(c, TRUE);
    c->lpVtbl->put_IsPauseEnabled(c, TRUE);
    c->lpVtbl->put_IsPreviousEnabled(c, TRUE);
    c->lpVtbl->put_IsNextEnabled(c, TRUE);
    if (SUCCEEDED(c->lpVtbl->QueryInterface(c, &id_controls2, (void **)&session.extended))) {
        Controls2 *ext = session.extended;
        session.positions = SUCCEEDED(ext->lpVtbl->add_PlaybackPositionChangeRequested(ext, &l->position, &session.position));
    }
    return S_OK;
fail:
    media_close();
    return hr;
}

static void timeline(double duration, double position) {
    if (!session.positions) return;
    HSTRING name = string(L"Windows.Media.SystemMediaTransportControlsTimelineProperties");
    IInspectable *object = NULL;
    HRESULT hr = RoActivateInstance(name, &object);
    WindowsDeleteString(name);
    if (FAILED(hr)) return;
    Timeline *line = NULL;
    hr = object->lpVtbl->QueryInterface(object, &id_timeline, (void **)&line);
    object->lpVtbl->Release(object);
    if (FAILED(hr)) return;
    Span start = {0}, end = {(INT64)(duration * 10000000)}, at = {(INT64)(position * 10000000)};
    line->lpVtbl->put_StartTime(line, start);
    line->lpVtbl->put_MinSeekTime(line, start);
    line->lpVtbl->put_EndTime(line, end);
    line->lpVtbl->put_MaxSeekTime(line, end);
    line->lpVtbl->put_Position(line, at);
    Controls2 *ext = session.extended;
    ext->lpVtbl->UpdateTimelineProperties(ext, line);
    line->lpVtbl->Release(line);
}

void media_track(const WCHAR *name, const WCHAR *artist, const WCHAR *album,
                 double length, double position, int state) {
    Controls *c = session.controls;
    if (!c) return;
    if (!state || !name) { reset_track(); return; }
    Display *d = session.display;
    Music *music = NULL;
    d->lpVtbl->put_Type(d, MediaPlaybackType_Music);
    if (SUCCEEDED(d->lpVtbl->get_MusicProperties(d, &music))) {
        HSTRING title = string(name), by = string(artist);
        music->lpVtbl->put_Title(music, title);
        music->lpVtbl->put_Artist(music, by);
        WindowsDeleteString(title);
        WindowsDeleteString(by);
        Music2 *m = NULL;
        if (SUCCEEDED(music->lpVtbl->QueryInterface(music, &id_music2, (void **)&m))) {
            HSTRING record = string(album);
            m->lpVtbl->put_AlbumTitle(m, record);
            WindowsDeleteString(record);
            m->lpVtbl->Release(m);
        }
        music->lpVtbl->Release(music);
        d->lpVtbl->Update(d);
    }
    session.duration = length > 0 && length <= UINT32_MAX / 1000.0 ? length : 0;
    if (!(position >= 0)) position = 0;
    if (position > session.duration) position = session.duration;
    if (!session.active) session.active = SUCCEEDED(c->lpVtbl->put_IsEnabled(c, TRUE));
    c->lpVtbl->put_PlaybackStatus(c, state == 1 ? MediaPlaybackStatus_Playing : MediaPlaybackStatus_Paused);
    timeline(session.duration, position);
}

// Use the existing decoded cover. A stream reference owns a copy of the
// bitmap, so neither the decoded buffer nor a file path escapes the player.
typedef __x_ABI_CWindows_CStorage_CStreams_CIRandomAccessStream Stream;
typedef __x_ABI_CWindows_CStorage_CStreams_CIRandomAccessStreamReference Reference;
typedef __x_ABI_CWindows_CStorage_CStreams_CIRandomAccessStreamReferenceStatics ReferenceFactory;
static const IID id_stream = {0x905a0fe1,0xbc53,0x11df,{0x8c,0x49,0x00,0x1e,0x4f,0xc6,0x86,0xda}};
static const IID id_factory = {0x857309dc,0x3fbf,0x4e7d,{0x98,0x6f,0xef,0x3b,0x1a,0x07,0xa9,0x64}};

static Reference *cover_reference(const uint8_t *rgba, UINT32 side) {
    UINT32 bytes = side * side * 4;
    BITMAPFILEHEADER header = {.bfType=0x4d42, .bfOffBits=sizeof header+sizeof(BITMAPINFOHEADER)};
    header.bfSize = header.bfOffBits + bytes;
    BITMAPINFOHEADER image = {.biSize=sizeof image, .biWidth=(LONG)side, .biHeight=-(LONG)side,
                              .biPlanes=1, .biBitCount=32, .biCompression=BI_RGB, .biSizeImage=bytes};
    BYTE *data = malloc(header.bfSize);
    if (!data) return NULL;
    memcpy(data, &header, sizeof header);
    memcpy(data + sizeof header, &image, sizeof image);
    BYTE *dst = data + header.bfOffBits;
    for (UINT32 i=0; i<bytes; i+=4) {
        dst[i]=rgba[i+2]; dst[i+1]=rgba[i+1]; dst[i+2]=rgba[i]; dst[i+3]=255;
    }
    IStream *memory = SHCreateMemStream(data, header.bfSize);
    free(data);
    if (!memory) return NULL;
    Stream *stream = NULL;
    HRESULT hr = CreateRandomAccessStreamOverStream(memory, BSOS_DEFAULT, &id_stream, (void **)&stream);
    IStream_Release(memory);
    if (FAILED(hr)) return NULL;
    HSTRING name = string(L"Windows.Storage.Streams.RandomAccessStreamReference");
    ReferenceFactory *factory = NULL;
    Reference *cover = NULL;
    hr = RoGetActivationFactory(name, &id_factory, (void **)&factory);
    WindowsDeleteString(name);
    if (SUCCEEDED(hr)) {
        factory->lpVtbl->CreateFromStream(factory, stream, &cover);
        factory->lpVtbl->Release(factory);
    }
    stream->lpVtbl->Release(stream);
    return cover;
}

void bl_art(const uint8_t *rgba, uint64_t bytes, uint32_t side) {
    Display *d = session.display;
    if (!d || !session.active) return;
    if (side > 512 || bytes != side*side*4 || (side && !rgba)) return;
    Reference *cover = side ? cover_reference(rgba, side) : NULL;
    if (cover || !side) {
        d->lpVtbl->put_Thumbnail(d, cover);
        // Clearing happens immediately before the new song's metadata.
        if (cover) d->lpVtbl->Update(d);
    }
    if (cover) cover->lpVtbl->Release(cover);
}
