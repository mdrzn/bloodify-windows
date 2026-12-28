// Exercise a real hidden HWND and its own SMTC instance. Events are injected
// into the registered callbacks, never via global media keys or another app.
#include "../media.c"
#include "../desktop.c"
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"Failed at %d: %s\n",__LINE__,#x); return 1; } } while (0)
uint64_t blood_ui_post_event(uint64_t a,uint64_t b,uint64_t c,int64_t d,int64_t e) {
    (void)a; (void)b; (void)c; (void)d; (void)e;
    return 1;
}
static Button simulated;
static INT64 ticks;
static HRESULT STDMETHODCALLTYPE button(KeyArgs *self, Button *result) {
    (void)self;
    *result = simulated;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE position(PositionArgs *self, Span *result) {
    (void)self;
    result->Duration = ticks;
    return S_OK;
}
static void flush(HWND hwnd) {
    MSG msg;
    while (PeekMessageW(&msg, hwnd, BLOODIFY_TRANSPORT, BLOODIFY_TRANSPORT, PM_REMOVE)) DispatchMessageW(&msg);
}
int main(void) {
    WNDCLASSW cls = {.lpfnWndProc=DefWindowProcW, .hInstance=GetModuleHandleW(NULL), .lpszClassName=L"BloodifyTest"};
    CHECK(RegisterClassW(&cls));
    HWND hwnd = CreateWindowExW(WS_EX_NOACTIVATE, cls.lpszClassName, L"Test", WS_OVERLAPPEDWINDOW,
                                 0,0,320,240,NULL,NULL,cls.hInstance,NULL);
    CHECK(hwnd && SetWindowSubclass(hwnd,hook,1,0));
    window = hwnd;
    CHECK(FAILED(media_open(NULL)));
    CHECK(!session.controls);
    HRESULT hr = media_open(hwnd);
    if (FAILED(hr)) fprintf(stderr,"GetForWindow failed with 0x%08lx\n",hr);
    CHECK(SUCCEEDED(hr) && session.keys && session.positions);
    CHECK(!session.active);
    bl_now((uint8_t*)"Test",4,(uint8_t*)"Bloodify",8,(uint8_t*)"Local",5,15,2.0,1);
    CHECK(session.active);
    uint8_t pixels[16] = {255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255};
    bl_art(pixels, sizeof pixels, 2);
    Reference *cover = NULL;
    CHECK(SUCCEEDED(session.display->lpVtbl->get_Thumbnail(session.display, &cover)) && cover);
    cover->lpVtbl->Release(cover);
    bl_art(NULL, 0, 0);
    CHECK(SUCCEEDED(session.display->lpVtbl->get_Thumbnail(session.display, &cover)) && !cover);
    Controls *c = session.controls;
    enum __x_ABI_CWindows_CMedia_CMediaPlaybackStatus status;
    CHECK(SUCCEEDED(c->lpVtbl->get_PlaybackStatus(c,&status)) && status == MediaPlaybackStatus_Playing);
    Display *d = session.display;
    Music *m = NULL;
    HSTRING title = NULL;
    CHECK(SUCCEEDED(d->lpVtbl->get_MusicProperties(d,&m)));
    CHECK(SUCCEEDED(m->lpVtbl->get_Title(m,&title)) && !wcscmp(WindowsGetStringRawBuffer(title,NULL),L"Test"));
    WindowsDeleteString(title);
    m->lpVtbl->Release(m);
    __x_ABI_CWindows_CMedia_CISystemMediaTransportControlsButtonPressedEventArgsVtbl kv = {.get_Button=button};
    __x_ABI_CWindows_CMedia_CIPlaybackPositionChangeRequestedEventArgsVtbl pv = {.get_RequestedPlaybackPosition=position};
    KeyArgs k = {&kv};
    PositionArgs p = {&pv};
    Listener *l = session.listener;
    Button inputs[] = {SystemMediaTransportControlsButton_Next, SystemMediaTransportControlsButton_Previous,
        SystemMediaTransportControlsButton_Play, SystemMediaTransportControlsButton_Pause,
        SystemMediaTransportControlsButton_Stop, SystemMediaTransportControlsButton_Rewind};
    int expected[] = {2,3,4,5,5};
    for (size_t i=0; i<ARRAYSIZE(inputs); i++) {
        simulated = inputs[i];
        CHECK(SUCCEEDED(l->key.lpVtbl->Invoke(&l->key,c,&k)));
    }
    ticks = 123450000;
    CHECK(SUCCEEDED(l->position.lpVtbl->Invoke(&l->position,c,&p)));
    ticks = -1;
    CHECK(SUCCEEDED(l->position.lpVtbl->Invoke(&l->position,c,&p)));
    ticks = 300000000;
    CHECK(SUCCEEDED(l->position.lpVtbl->Invoke(&l->position,c,&p)));
    double value;
    CHECK(bl_next(&value)==0);
    flush(hwnd);
    for (size_t i=0; i<ARRAYSIZE(expected); i++) CHECK(bl_next(&value)==expected[i] && value==0);
    CHECK(bl_next(&value)==6 && value==12.345);
    CHECK(bl_next(&value)==6 && value==15);
    CHECK(bl_next(&value)==0);
    media_track(L"Test",L"Bloodify",NULL,15,12,2);
    CHECK(SUCCEEDED(c->lpVtbl->get_PlaybackStatus(c,&status)) && status == MediaPlaybackStatus_Paused);
    send_command(l,2,0);
    media_track(NULL,NULL,NULL,0,0,0);
    CHECK(!session.active);
    flush(hwnd);
    CHECK(bl_next(&value)==0);
    retain(l);
    bl_system_media(0);
    CHECK(!session.controls);
    bl_system_media(1);
    CHECK(session.controls);
    media_track(L"Test",NULL,NULL,15,12,2);
    send_command(l,3,0);
    drop(l);
    flush(hwnd);
    CHECK(bl_next(&value)==0);
    CHECK(DestroyWindow(hwnd));
    CHECK(!session.controls && !session.listener);
    media_close();
    puts("Windows transport passed: metadata, buttons, seek, pause, clear, stale events, teardown");
    return 0;
}
