#pragma once
#include <windows.h>

// All calls run on the window thread. WinRT sends commands back via this HWND.
enum { BLOODIFY_TRANSPORT = WM_APP + 86 };
HRESULT media_open(HWND window);
void media_close(void);
void media_track(const WCHAR *name, const WCHAR *artist, const WCHAR *album,
                 double length, double position, int state);
int media_command(WPARAM tag, LPARAM param, double *value);
