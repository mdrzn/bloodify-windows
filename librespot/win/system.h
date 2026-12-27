#ifndef BLOODIFY_WIN_SYSTEM_H
#define BLOODIFY_WIN_SYSTEM_H
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <stdio.h>

// Blood's FFI passes slices, not terminated C strings. Reject embedded NULs
// rather than silently truncating file names, URLs or header values.
static inline wchar_t *bm_text(const uint8_t *p, size_t n) {
    if (!p || !n || n > INT_MAX || memchr(p, 0, n)) return NULL;
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)p, (int)n, NULL, 0);
    if (!count) return NULL;
    wchar_t *text = calloc((size_t)count + 1, sizeof(*text));
    if (text && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)p, (int)n, text, count)) {
        free(text);
        return NULL;
    }
    return text;
}

static inline void bm_erase(void *p, size_t n) {
    if (p) SecureZeroMemory(p, n);
    free(p);
}
#endif
