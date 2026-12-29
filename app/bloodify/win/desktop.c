// The Blood UI host owns the message loop and the swap chain. Only its UI
// thread touches the HWND, tray icon, file dialog and media command queue.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0a00
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <dwmapi.h>
#include <psapi.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "media.h"

extern uint64_t blood_ui_post_event(uint64_t, uint64_t, uint64_t, int64_t, int64_t);
static _Atomic uint64_t handle;
static _Atomic int pending, visible = 1;
static HWND window;
static HANDLE singleton;
static UINT trayRestart;
static NOTIFYICONDATAW tray;
static HICON icon;
static int playing, full, inTray;
static WINDOWPLACEMENT saved;
static LONG_PTR style;
static PWSTR picked;
static UINT_PTR sleepTimer;
static ULONGLONG sleepUntil;
static int endTimer;
static int actions[64];
static double values[64];
static unsigned head, tail;

enum { TRAY = WM_APP + 84, SHOW = WM_APP + 85, TIMER = 9341 };
static WCHAR *wide(const uint8_t *s, uint64_t n) {
    if (!n || n > 131072 || memchr(s, 0, (size_t)n)) return NULL;
    WCHAR *r = calloc(n+1, sizeof(WCHAR));
    if (r && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char*)s, (int)n, r, (int)n)) return r;
    free(r);
    return NULL;
}
static uint64_t utf8(const WCHAR *w, uint8_t *out, uint64_t room) {
    if (!w || !*w || !room) return 0;
    return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, w, (int)wcslen(w),
                                (char*)out, (int)room, NULL, NULL);
}
void bl_host(uint64_t h) { atomic_store(&handle,h); }
void bl_wake(void) {
    uint64_t h=atomic_load(&handle);
    if (h && !atomic_exchange(&pending,1) && !blood_ui_post_event(h,0x5001,0,0,0)) atomic_store(&pending,0);
}
void bl_awake(void) { atomic_store(&pending,0); }
int32_t bl_visible(void) { return atomic_load(&visible); }
static void post_value(int action, double value) {
    if (tail-head < 64) {
        values[tail % 64] = value;
        actions[tail++ % 64] = action;
    }
    bl_wake();
}
static void post(int action) { post_value(action, 0); }
int32_t bl_next(double *v) {
    *v=0;
    if (head == tail) return 0;
    *v=values[head % 64];
    return actions[head++ % 64];
}
static void show(void) {
    ShowWindow(window, IsIconic(window) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(window);
    bl_wake();
}
static void add_tray(void) { inTray=Shell_NotifyIconW(NIM_ADD,&tray); }
static void timer(int minutes) {
    if (sleepTimer) KillTimer(window,sleepTimer);
    sleepTimer=0;
    sleepUntil=0;
    if (minutes > 0) {
        sleepTimer=SetTimer(window,TIMER,60000U*minutes,NULL);
        if (sleepTimer) sleepUntil=GetTickCount64()+60000ULL*minutes;
    }
}
// Blood owns the track boundary. The tray owns wall-clock timers.
void bl_end_timer(int32_t mode) {
    endTimer=mode;
    if (mode==2) timer(0);
}
static void menu(void) {
    HMENU m=CreatePopupMenu();
    if (!m) return;
    AppendMenuW(m,MF_STRING,100,L"Show Bloodify");
    AppendMenuW(m,MF_STRING,41,L"Toggle mini player\tCtrl+M");
    AppendMenuW(m,MF_SEPARATOR,0,NULL);
    AppendMenuW(m,MF_STRING,3,L"Previous");
    AppendMenuW(m,MF_STRING,1,playing?L"Pause":L"Play");
    AppendMenuW(m,MF_STRING,2,L"Next");
    HMENU t=CreatePopupMenu();
    WCHAR text[80]=L"Sleep timer";
    if (sleepTimer) {
        ULONGLONG now=GetTickCount64();
        unsigned left=(unsigned)(sleepUntil>now ? (sleepUntil-now+59999)/60000 : 0);
        swprintf_s(text,80,L"Sleep timer (%u min left)",left);
        AppendMenuW(t,MF_STRING,200,L"Cancel timer");
        AppendMenuW(t,MF_SEPARATOR,0,NULL);
    }
    if (endTimer) {
        if (endTimer==2) wcscpy_s(text,80,L"Sleep timer (end of track)");
        AppendMenuW(t,MF_STRING,endTimer==2?44:43,endTimer==2?L"Cancel end-of-track timer":L"Stop after this track");
        AppendMenuW(t,MF_SEPARATOR,0,NULL);
    }
    AppendMenuW(t,MF_STRING,215,L"15 minutes");
    AppendMenuW(t,MF_STRING,230,L"30 minutes");
    AppendMenuW(t,MF_STRING,245,L"45 minutes");
    AppendMenuW(t,MF_STRING,260,L"1 hour");
    AppendMenuW(m,MF_POPUP,(UINT_PTR)t,text);
    AppendMenuW(m,MF_SEPARATOR,0,NULL);
    AppendMenuW(m,MF_STRING,101,L"Hide to tray\tCtrl+Shift+M");
    AppendMenuW(m,MF_STRING,102,L"Quit");
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(window);
    UINT c=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON|TPM_NONOTIFY,p.x,p.y,0,window,NULL);
    DestroyMenu(m);
    PostMessageW(window,WM_NULL,0,0);
    if (c==100) show();
    else if (c==101 && inTray) ShowWindow(window,SW_HIDE);
    else if (c==102) PostMessageW(window,WM_CLOSE,0,0);
    else if (c>=200) {
        if (endTimer==2) post(44);
        timer((int)c-200);
    }
    else if (c) { if (c==41) show(); post((int)c); }
}
static void cleanup(void) {
    media_close();
    timer(0);
    if (inTray) Shell_NotifyIconW(NIM_DELETE,&tray);
    inTray=0;
    bl_host(0);
    if (picked) { CoTaskMemFree(picked); picked=NULL; }
    if (icon) { DestroyIcon(icon); icon=NULL; }
}
// The player uses its existing navigation row for the title. Keep WS_THICKFRAME
// and WS_SYSMENU so Windows still owns resize, system commands and Snap.
static int integrated, maxHot, maxPressed;
static double buttonRatio, heightRatio;
static void change_frame(void) {
    SetWindowPos(window,NULL,0,0,0,0,SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED|SWP_NOMOVE|SWP_NOSIZE);
}
int32_t bl_frame(int32_t enable,double width,double button,double height) {
    if (!window) return 0;
    // Blood's logical width includes UI zoom as well as monitor DPI.
    if (width>0) { buttonRatio=button/width; heightRatio=height/width; }
    if (integrated!=enable) {
        integrated=enable;
        maxHot=0;
        if (!full) change_frame();
    }
    return (full?1:0) | (IsZoomed(window)?2:0) | (maxHot?4:0);
}
void bl_minimize(void) {
    if (window) PostMessageW(window,WM_SYSCOMMAND,SC_MINIMIZE,0);
}
static LRESULT frame_hit(HWND h,POINT pt) {
    RECT r;
    if (!GetClientRect(h,&r)) return HTCLIENT;
    if (!IsZoomed(h)) {
        UINT dpi=GetDpiForWindow(h);
        int edge=GetSystemMetricsForDpi(SM_CXSIZEFRAME,dpi)+GetSystemMetricsForDpi(SM_CXPADDEDBORDER,dpi);
        int left=pt.x<edge, right=pt.x>=r.right-edge;
        if (pt.y<edge) return left?HTTOPLEFT:right?HTTOPRIGHT:HTTOP;
        if (pt.y>=r.bottom-edge) return left?HTBOTTOMLEFT:right?HTBOTTOMRIGHT:HTBOTTOM;
        if (left || right) return left?HTLEFT:HTRIGHT;
    }
    double dx=r.right-pt.x, w=r.right*buttonRatio;
    if (pt.y>=0 && pt.y<r.right*heightRatio && dx>w && dx<=2*w) return HTMAXBUTTON;
    return HTCLIENT;
}
static void max_hover(int hot) {
    if (hot==maxHot) return;
    maxHot=hot;
    if (hot) {
        TRACKMOUSEEVENT t={sizeof t,TME_LEAVE|TME_NONCLIENT,window,0};
        TrackMouseEvent(&t);
    }
    bl_wake();
}
static LRESULT CALLBACK hook(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
    (void)data;
    if (trayRestart && msg==trayRestart) { add_tray(); return 0; }
    switch (msg) {
    case SHOW: show(); return 0;
    case WM_NCCALCSIZE:
        if (integrated && !full) {
            // The maximized frame extends beyond the work area on all sides.
            // Retain Windows' invisible borders and remove only its caption.
            if (IsZoomed(h)) {
                RECT *r=(RECT*)lp;
                RECT outer=*r;
                DefSubclassProc(h,msg,wp,lp);
                r->top=outer.top+(r->left-outer.left);
            }
            return 0;
        }
        break;
    case WM_NCHITTEST:
        if (integrated && !full) {
            POINT pt={(short)LOWORD(lp),(short)HIWORD(lp)};
            if (ScreenToClient(h,&pt)) return frame_hit(h,pt);
        }
        break;
    case WM_NCMOUSEMOVE:
        if (integrated && !full) max_hover(wp==HTMAXBUTTON);
        break;
    // Let Windows see HTMAXBUTTON for Snap, but track the press against the
    // drawn button. The system caption would use its own unscaled rectangle.
    case WM_NCLBUTTONDOWN: case WM_NCLBUTTONDBLCLK:
        if (integrated && !full && wp==HTMAXBUTTON) {
            SetCapture(h);
            maxPressed=GetCapture()==h;
            return 0;
        }
        break;
    case WM_MOUSEMOVE: case WM_LBUTTONUP:
        if (maxPressed) {
            POINT pt={(short)LOWORD(lp),(short)HIWORD(lp)};
            int inside=integrated && !full && frame_hit(h,pt)==HTMAXBUTTON;
            if (msg==WM_LBUTTONUP) {
                maxPressed=0;
                ReleaseCapture();
                max_hover(0);
                if (inside) PostMessageW(h,WM_SYSCOMMAND,IsZoomed(h)?SC_RESTORE:SC_MAXIMIZE,0);
            } else max_hover(inside);
            return 0;
        }
        if (maxHot) max_hover(0);
        break;
    case WM_CAPTURECHANGED: case WM_CANCELMODE:
        maxPressed=0;
        max_hover(0);
        break;
    case WM_NCMOUSELEAVE:
        if (!maxPressed) max_hover(0);
        break;
    case WM_TIMER:
        if (sleepTimer && wp==sleepTimer && GetTickCount64()>=sleepUntil) {
            timer(0); post(5); return 0;
        }
        break;
    case TRAY:
        if (lp==WM_LBUTTONUP) show();
        if (lp==WM_RBUTTONUP || lp==WM_CONTEXTMENU) menu();
        return 0;
    case WM_KEYDOWN:
        if (wp=='M' && (GetKeyState(VK_CONTROL)&0x8000) && !(GetKeyState(VK_MENU)&0x8000)) {
            if (!(lp & (1L<<30))) {
                if (GetKeyState(VK_SHIFT)&0x8000) { if (inTray) ShowWindow(window,SW_HIDE); }
                else post(41);
            }
            return 0;
        }
        if (wp==VK_F11) { if (!(lp&(1L<<30))) post(42); return 0; }
        break;
    case BLOODIFY_TRANSPORT: {
        double seconds = 0;
        int action = media_command(wp, lp, &seconds);
        if (action) post_value(action, seconds);
        return 0;
    }
    case WM_APPCOMMAND:
        switch (GET_APPCOMMAND_LPARAM(lp)) {
            case APPCOMMAND_MEDIA_PLAY_PAUSE:post(1);return TRUE;
            case APPCOMMAND_MEDIA_NEXTTRACK:post(2);return TRUE;
            case APPCOMMAND_MEDIA_PREVIOUSTRACK:post(3);return TRUE;
            case APPCOMMAND_MEDIA_PLAY:post(4);return TRUE;
            case APPCOMMAND_MEDIA_STOP:
            case APPCOMMAND_MEDIA_PAUSE:post(5);return TRUE;
        }
        break;
    case WM_SIZE: case WM_SHOWWINDOW:
        atomic_store(&visible,msg==WM_SIZE ? wp!=SIZE_MINIMIZED && IsWindowVisible(h) : wp!=0);
        if (bl_visible()) bl_wake();
        break;
    case WM_NCDESTROY:
        cleanup();
        RemoveWindowSubclass(h,hook,id);
        window=NULL;
        break;
    }
    return DefSubclassProc(h,msg,wp,lp);
}
static BOOL CALLBACK find(HWND h, LPARAM param) {
    WCHAR cls[128];
    if (GetClassNameW(h,cls,128) && !wcscmp(cls,L"BloodUiWindowClass") && !GetWindow(h,GW_OWNER)) {
        *(HWND*)param=h;return FALSE;
    }
    return TRUE;
}
int32_t bl_setup(uint64_t h) {
    bl_host(h);
    EnumThreadWindows(GetCurrentThreadId(),find,(LPARAM)&window);
    if (!window || !SetWindowSubclass(window,hook,1,0)) return 0;
    BOOL dark=TRUE;
    DwmSetWindowAttribute(window,20,&dark,sizeof dark);
    WCHAR path[32768];
    DWORD len=GetModuleFileNameW(NULL,path,32768);
    if (len>0 && len<32768-14) {
        WCHAR *slash=wcsrchr(path,L'\\');
        if (slash) {
            wcscpy_s(slash+1,32768-(slash+1-path),L"Bloodify.ico");
            icon=LoadImageW(NULL,path,IMAGE_ICON,0,0,LR_LOADFROMFILE|LR_DEFAULTSIZE);
        }
    }
    if (icon) {
        SendMessageW(window,WM_SETICON,ICON_SMALL,(LPARAM)icon);
        SendMessageW(window,WM_SETICON,ICON_BIG,(LPARAM)icon);
    }
    trayRestart=RegisterWindowMessageW(L"TaskbarCreated");
    tray.cbSize=sizeof tray;
    tray.hWnd=window;
    tray.uID=1;
    tray.uFlags=NIF_ICON|NIF_TIP|NIF_MESSAGE;
    tray.uCallbackMessage=TRAY;
    tray.hIcon=icon?icon:LoadIconW(NULL,IDI_APPLICATION);
    wcscpy_s(tray.szTip,128,L"Bloodify");
    add_tray();
    bl_awake(); bl_wake();
    return 1;
}
int32_t bl_alone(void) {
    singleton=CreateMutexW(NULL,FALSE,L"Local\\Bloodify.Windows.Player.v1");
    if (singleton && GetLastError()==ERROR_ALREADY_EXISTS) {
        HWND other=FindWindowW(L"BloodUiWindowClass",L"Bloodify");
        if (other) { PostMessageW(other,SHOW,0,0); CloseHandle(singleton); return 0; }
    }
    return 1;
}
void bl_leave(void) {
    if (window) cleanup();
    if (singleton) { CloseHandle(singleton); singleton=NULL; }
}
void bl_before(void) { }
int32_t bl_follow(void) { return 0; }
int32_t bl_live(void) { return 0; }
void bl_size(double *w,double *h) {
    // Runner.on_change owns the size, including fractional DPI and UI zoom.
    *w=0; *h=0;
}
void bl_system_media(int32_t on) {
    if (!on) media_close();
    else if (FAILED(media_open(window))) post(45);
}
void bl_now(const uint8_t *name,uint64_t nn,const uint8_t *by,uint64_t bn,const uint8_t *album,uint64_t an,double length,double at,int32_t state) {
    WCHAR *n=wide(name,nn), *b=wide(by,bn), *a=wide(album,an);
    media_track(n,b,a,length,at,state);
    free(a);
    playing=state==1;
    if (n) swprintf_s(tray.szTip,128,L"%.53ls  ·  %.50ls%s",n,b?b:L"",playing?L"":L" (paused)");
    else wcscpy_s(tray.szTip,128,L"Bloodify");
    free(n);free(b);
    if (inTray) Shell_NotifyIconW(NIM_MODIFY,&tray);
}
void bl_fullscreen(void) {
    if (!window) return;
    if (!full) {
        MONITORINFO m={.cbSize=sizeof m};
        if (!GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&m)) return;
        saved.length=sizeof saved;
        GetWindowPlacement(window,&saved);
        full=1; maxHot=0;
        style=GetWindowLongPtrW(window,GWL_STYLE);
        SetWindowLongPtrW(window,GWL_STYLE,style&~WS_OVERLAPPEDWINDOW);
        SetWindowPos(window,NULL,m.rcMonitor.left,m.rcMonitor.top,m.rcMonitor.right-m.rcMonitor.left,m.rcMonitor.bottom-m.rcMonitor.top,SWP_NOZORDER|SWP_FRAMECHANGED);
    } else {
        full=0;
        SetWindowLongPtrW(window,GWL_STYLE,style);
        SetWindowPlacement(window,&saved);
        change_frame();
    }
    bl_wake();
}
void bl_drag(int32_t twice) {
    if (!window || full) return;
    if (twice) ShowWindow(window,IsZoomed(window)?SW_RESTORE:SW_MAXIMIZE);
    else { ReleaseCapture(); PostMessageW(window,WM_NCLBUTTONDOWN,HTCAPTION,GetMessagePos()); }
}
void bl_folder(void) {
    IFileOpenDialog *dialog=NULL;
    if (FAILED(CoCreateInstance(&CLSID_FileOpenDialog,NULL,CLSCTX_INPROC_SERVER,&IID_IFileOpenDialog,(void**)&dialog))) return;
    DWORD options=0;
    IFileOpenDialog_GetOptions(dialog,&options);
    IFileOpenDialog_SetOptions(dialog,options|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST|FOS_DONTADDTORECENT);
    if (SUCCEEDED(IFileOpenDialog_Show(dialog,window))) {
        IShellItem *item=NULL;
        if (SUCCEEDED(IFileOpenDialog_GetResult(dialog,&item))) {
            if (picked) {CoTaskMemFree(picked);picked=NULL;}
            if (SUCCEEDED(IShellItem_GetDisplayName(item,SIGDN_FILESYSPATH,&picked))) post(40);
            IShellItem_Release(item);
        }
    }
    IFileOpenDialog_Release(dialog);
}
uint64_t bl_path(uint8_t *out,uint64_t room) {
    uint64_t n=utf8(picked,out,room);
    if (picked) { CoTaskMemFree(picked); picked=NULL; }
    return n;
}
// Mirror the Windows Animation effects setting for cover and banner fades.
int32_t bl_still(void) {
    BOOL enabled = TRUE;
    return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0) && !enabled;
}
void bl_copy(const uint8_t *s,uint64_t n) {
    WCHAR *w=wide(s,n);
    if (!w) return;
    size_t size=(wcslen(w)+1)*sizeof(WCHAR);
    HGLOBAL mem=GlobalAlloc(GMEM_MOVEABLE,size);
    void *p=mem?GlobalLock(mem):NULL;
    if (p) {
        memcpy(p,w,size);GlobalUnlock(mem);
        if (OpenClipboard(window)) {
            if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,mem)) mem=NULL;
            CloseClipboard();
        }
    }
    if (mem) GlobalFree(mem);
    free(w);
}
void bl_browse(const uint8_t *s,uint64_t n) {
    WCHAR *w=wide(s,n);
    if (w && !_wcsnicmp(w,L"https://",8)) ShellExecuteW(NULL,L"open",w,NULL,NULL,SW_SHOWNORMAL);
    free(w);
}
void bl_reveal(const uint8_t *s,uint64_t n) {
    WCHAR *w=wide(s,n);
    if (w) {
        for (WCHAR *p=w; *p; ++p) if (*p=='/') *p=L'\\';
        if (w[0] && w[1]==':' && w[2]==L'\\') {
            DWORD a=GetFileAttributesW(w);
            if (a!=INVALID_FILE_ATTRIBUTES && (a&FILE_ATTRIBUTE_DIRECTORY)) ShellExecuteW(window,L"open",w,NULL,NULL,SW_SHOWNORMAL);
            else { PIDLIST_ABSOLUTE item=ILCreateFromPathW(w); if(item){SHOpenFolderAndSelectItems(item,0,NULL,0);ILFree(item);} }
        }
        free(w);
    }
}
uint64_t bl_resources(uint8_t *out,uint64_t room) {
    WCHAR buf[32768];
    DWORD n=GetModuleFileNameW(NULL,buf,32768);
    if (!n || n>=32768) return 0;
    WCHAR *slash=wcsrchr(buf,L'\\');
    if (!slash) return 0;
    *slash=0;
    return utf8(buf,out,room);
}
int32_t bl_pid(void) { return (int32_t)GetCurrentProcessId(); }
void bl_busy(int32_t on) { SetThreadExecutionState(ES_CONTINUOUS|(on?ES_SYSTEM_REQUIRED:0)); }
void bl_hide_pointer(void) { SetCursor(NULL); }
void bl_details(const uint8_t *why,uint64_t n) { bl_copy(why,n); }
double bl_memory(void) {
    PROCESS_MEMORY_COUNTERS c={0};
    return GetProcessMemoryInfo(GetCurrentProcess(),&c,sizeof c)?c.WorkingSetSize/1048576.0:0;
}
double bl_cpu(void) {
    FILETIME create,exit,k,u;
    if (!GetProcessTimes(GetCurrentProcess(),&create,&exit,&k,&u)) return 0;
    return ((k.dwHighDateTime+0.0)*4294967296.0+k.dwLowDateTime+(u.dwHighDateTime+0.0)*4294967296.0+u.dwLowDateTime)/1e7;
}
void bl_give_back(void) { HeapCompact(GetProcessHeap(),0); }
