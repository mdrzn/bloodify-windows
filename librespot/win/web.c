// WinHTTP owns the sockets, TLS verification, proxy settings and completion threads.
// One reference belongs to Blood, one to each active asynchronous handle until
// HANDLE_CLOSING. Dropping a request may race a late completion, never a free.
#include "system.h"
#include <winhttp.h>

enum { CHUNK = 32768, MAX_MESSAGE = 16 << 20, MAX_QUEUE = 64 << 20, MAX_BODY = 128 << 20 };
typedef struct {
    uint8_t *bytes;
    size_t used, taken, length;
} Buffer;

typedef struct Message {
    struct Message *next;
    size_t length;
    uint8_t data[];
} Message;

typedef struct {
    Message *head, *tail;
    size_t bytes;
} Queue;

typedef struct {
    CRITICAL_SECTION lock;
    CONDITION_VARIABLE data;
    LONG refs;
    HINTERNET connection, request, socket;
    BOOL line, sending;
    int32_t state;
    DWORD status, error;
    wchar_t *headers;
    uint8_t *body;
    size_t body_len;
    ULONGLONG heard;
    uint64_t progress, observed;
    Queue in, out;
    Buffer buffer;
    uint8_t scratch[CHUNK];
} Transfer;

static LONG64 active;
static HINTERNET http, local;
static INIT_ONCE sessions = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK open_sessions(PINIT_ONCE once, PVOID param, PVOID *context) {
    (void)once; (void)param; (void)context;
    http = WinHttpOpen(NULL, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, NULL, NULL, WINHTTP_FLAG_ASYNC);
    local = WinHttpOpen(NULL, WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, WINHTTP_FLAG_ASYNC);
    return TRUE;
}

static BOOL push(Queue *q, const uint8_t *p, size_t n) {
    if (n > MAX_MESSAGE || q->bytes + n + sizeof(Message) > MAX_QUEUE) return FALSE;
    Message *m = malloc(sizeof(*m) + n);
    if (!m) return FALSE;
    m->next = NULL;
    m->length = n;
    if (n) memcpy(m->data, p, n);
    if (q->tail) q->tail->next = m;
    else q->head = m;
    q->tail = m;
    q->bytes += n + sizeof(*m);
    return TRUE;
}

static void pop(Queue *q) {
    Message *m = q->head;
    q->head = m->next;
    if (!q->head) q->tail = NULL;
    q->bytes -= m->length + sizeof(*m);
    free(m);
}

static BOOL append(Buffer *b, size_t limit, const void *p, size_t n) {
    if (n > limit - (b->used - b->taken)) return FALSE;
    if (b->length < b->used + n && b->taken) {
        b->used -= b->taken;
        memmove(b->bytes, b->bytes + b->taken, b->used);
        b->taken = 0;
    }
    if (b->length < b->used + n) {
        size_t next = b->length ? b->length * 2 : CHUNK;
        if (next < b->used + n) next = b->used + n;
        if (next > limit) next = limit;
        uint8_t *bytes = realloc(b->bytes, next);
        if (!bytes) return FALSE;
        b->bytes = bytes;
        b->length = next;
    }
    if (n) memcpy(b->bytes + b->used, p, n);
    b->used += n;
    return TRUE;
}

static void release(Transfer *t) {
    if (InterlockedDecrement(&t->refs)) return;
    if (t->connection) WinHttpCloseHandle(t->connection);
    while (t->in.head) pop(&t->in);
    while (t->out.head) pop(&t->out);
    free(t->headers);
    bm_erase(t->body, t->body_len);
    free(t->buffer.bytes);
    DeleteCriticalSection(&t->lock);
    free(t);
}

static void finish(Transfer *t, DWORD err) {
    if (t->state) return;
    t->error = err;
    t->state = err ? 2 : 1;
    if (!t->line) InterlockedDecrement64(&active);
    WakeAllConditionVariable(&t->data);
}

// Only one send can be pending. Its message stays in the queue until completion.
static void send_next(Transfer *t) {
    Message *m = t->out.head;
    if (!m || t->sending || !t->socket || t->state) return;
    t->sending = TRUE;
    DWORD err = WinHttpWebSocketSend(t->socket, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE, m->data, (DWORD)m->length);
    if (err) finish(t, err);
}

static void read_next(Transfer *t) {
    if (t->state) return;
    if (t->line) {
        DWORD err = WinHttpWebSocketReceive(t->socket, t->scratch, sizeof(t->scratch), NULL, NULL);
        if (err) finish(t, err);
    } else if (!WinHttpReadData(t->request, t->scratch, sizeof(t->scratch), NULL)) {
        finish(t, GetLastError());
    }
}

static void reply(Transfer *t) {
    DWORD n = sizeof(t->status);
    if (!WinHttpQueryHeaders(t->request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &t->status, &n, NULL)) {
        finish(t, GetLastError());
        return;
    }
    if (t->line) {
        if (t->status != 101) {
            finish(t, ERROR_WINHTTP_INVALID_SERVER_RESPONSE);
            return;
        }
        t->socket = WinHttpWebSocketCompleteUpgrade(t->request, (DWORD_PTR)t);
        if (!t->socket) {
            finish(t, GetLastError());
            return;
        }
        InterlockedIncrement(&t->refs);
        WinHttpCloseHandle(t->request);
        t->request = NULL;
        DWORD ms = 30000;
        WinHttpSetOption(t->socket, WINHTTP_OPTION_WEB_SOCKET_KEEPALIVE_INTERVAL, &ms, sizeof(ms));
        t->heard = GetTickCount64();
        send_next(t);
    } else {
        ++t->progress;
        WakeAllConditionVariable(&t->data);
        // Copy response headers here. Blood can ask for them even after the
        // response is exhausted or while the next read is outstanding.
        n = 0;
        WinHttpQueryHeaders(t->request, WINHTTP_QUERY_RAW_HEADERS_CRLF, NULL, NULL, &n, NULL);
        if (n && n < 1024 * 1024) {
            t->headers = calloc(1, n + sizeof(wchar_t));
            if (t->headers && !WinHttpQueryHeaders(t->request, WINHTTP_QUERY_RAW_HEADERS_CRLF, NULL, t->headers, &n, NULL)) {
                free(t->headers);
                t->headers = NULL;
            }
        }
    }
    read_next(t);
}

static void received(Transfer *t, const WINHTTP_WEB_SOCKET_STATUS *s) {
    if (s->eBufferType == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) {
        finish(t, 0);
        return;
    }
    t->heard = GetTickCount64();
    if (!append(&t->buffer, MAX_MESSAGE, t->scratch, s->dwBytesTransferred)) {
        finish(t, ERROR_BUFFER_OVERFLOW);
        return;
    }
    if (s->eBufferType == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE ||
        s->eBufferType == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE) {
        if (!push(&t->in, t->buffer.bytes, t->buffer.used)) {
            finish(t, ERROR_BUFFER_OVERFLOW);
            return;
        }
        t->buffer.used = 0;
    }
    read_next(t);
}

static void CALLBACK completed(HINTERNET h, DWORD_PTR context, DWORD event, void *info, DWORD n) {
    Transfer *t = (Transfer *)context;
    if (!t) return;
    if (event == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING) {
        release(t);
        return;
    }
    EnterCriticalSection(&t->lock);
    if (!t->state) {
        switch (event) {
        case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
            if (!WinHttpReceiveResponse(h, NULL)) finish(t, GetLastError());
            break;
        case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
            reply(t);
            break;
        case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
            if (h == t->socket) received(t, info);
            else if (!n) finish(t, 0);
            else if (!append(&t->buffer, MAX_BODY, info, n)) finish(t, ERROR_BUFFER_OVERFLOW);
            else {
                ++t->progress;
                WakeAllConditionVariable(&t->data);
                read_next(t);
            }
            break;
        case WINHTTP_CALLBACK_STATUS_WRITE_COMPLETE:
            if (h == t->socket && t->sending) {
                t->sending = FALSE;
                pop(&t->out);
                send_next(t);
            }
            break;
        case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
            finish(t, ((WINHTTP_ASYNC_RESULT *)info)->dwError);
            break;
        }
    }
    LeaveCriticalSection(&t->lock);
}

static void drop(Transfer *t) {
    if (!t) return;
    EnterCriticalSection(&t->lock);
    finish(t, ERROR_CANCELLED);
    LeaveCriticalSection(&t->lock);
    if (t->socket) WinHttpCloseHandle(t->socket);
    if (t->request) WinHttpCloseHandle(t->request);
    release(t);
}

static BOOL set_headers(HINTERNET request, wchar_t *headers, BOOL *decode) {
    for (wchar_t *p = headers; p && *p;) {
        wchar_t *end = wcschr(p, L'\n');
        if (end) *end++ = 0;
        if (!_wcsnicmp(p, L"Accept-Encoding:", 16) || !_wcsnicmp(p, L"Range:", 6)) *decode = FALSE;
        if (wcschr(p, L'\r') || !wcschr(p, L':') ||
            !WinHttpAddRequestHeaders(request, p, (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE))
            return FALSE;
        p = end;
    }
    return TRUE;
}

static uint64_t start(BOOL line, const uint8_t *method, size_t mn, const uint8_t *url, size_t un,
                      const uint8_t *headers, size_t hn, const uint8_t *body, size_t bn, uint32_t ms, int32_t gentle) {
    if (!mn || mn > 32 || !un || un > 65536 || hn > 65536 || bn > MAX_BODY || (bn && !body)) return 0;
    wchar_t *address = bm_text(url, un), *verb = bm_text(method, mn), *fields = bm_text(headers, hn);
    size_t field_bytes = fields ? wcslen(fields) * sizeof(wchar_t) : 0;
    wchar_t *host = NULL, *path = NULL, *full = address;
    Transfer *t = NULL;
    BOOL ok = FALSE;
    if (!address || !verb || (hn && !fields) || wcspbrk(address, L"\r\n\\") ||
        wcspbrk(verb, L"\r\n \t")) goto done;
    if (line) {
        BOOL tls = !_wcsnicmp(address, L"wss://", 6);
        if (!tls && _wcsnicmp(address, L"ws://", 5)) goto done;
        full = calloc(un + 4, sizeof(*full));
        if (!full) goto done;
        wcscpy_s(full, un + 4, tls ? L"https" : L"http");
        wcscat_s(full, un + 4, address + (tls ? 3 : 2));
    }
    URL_COMPONENTS c = {0};
    c.dwStructSize = sizeof(c);
    c.dwHostNameLength = c.dwUrlPathLength = c.dwExtraInfoLength = c.dwUserNameLength = c.dwPasswordLength = (DWORD)-1;
    if (!WinHttpCrackUrl(full, 0, 0, &c) || !c.dwHostNameLength || c.dwUserNameLength || c.dwPasswordLength) goto done;
    host = calloc(c.dwHostNameLength + 1, sizeof(*host));
    path = calloc(c.dwUrlPathLength + c.dwExtraInfoLength + 2, sizeof(*path));
    if (!host || !path) goto done;
    wmemcpy(host, c.lpszHostName, c.dwHostNameLength);
    if (c.dwUrlPathLength) wmemcpy(path, c.lpszUrlPath, c.dwUrlPathLength);
    else path[0] = L'/';
    if (c.dwExtraInfoLength) wmemcpy(path + wcslen(path), c.lpszExtraInfo, c.dwExtraInfoLength);
    wchar_t *fragment = wcschr(path, L'#');
    if (fragment) *fragment = 0;
    // The local test server and Soloist are the only cleartext peers.
    BOOL loopback = !wcscmp(host, L"127.0.0.1") || !wcscmp(host, L"::1") || !_wcsicmp(host, L"localhost");
    if (c.nScheme != INTERNET_SCHEME_HTTPS && !(loopback && c.nScheme == INTERNET_SCHEME_HTTP)) goto done;
    InitOnceExecuteOnce(&sessions, open_sessions, NULL, NULL);
    HINTERNET session = loopback ? local : http;
    if (!session) goto done;
    t = calloc(1, sizeof(*t));
    if (!t) goto done;
    InitializeCriticalSection(&t->lock);
    InitializeConditionVariable(&t->data);
    t->refs = 1;
    t->line = line;
    t->heard = GetTickCount64();
    if (!line) InterlockedIncrement64(&active);
    t->connection = WinHttpConnect(session, host, c.nPort, 0);
    if (!t->connection) goto done;
    DWORD flags = WINHTTP_FLAG_ESCAPE_DISABLE | (c.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    t->request = WinHttpOpenRequest(t->connection, verb, path, NULL, NULL, NULL, flags);
    HINTERNET h = t->request;
    if (!h) goto done;
    DWORD disable = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    if (!WinHttpSetOption(h, WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof(disable))) goto done;
    int timeout = ms && ms <= INT_MAX ? (int)ms : 15000;
    if (!WinHttpSetTimeouts(h, timeout, timeout, timeout, timeout)) goto done;
    BOOL decode = TRUE;
    if (!set_headers(h, fields, &decode)) goto done;
    if (line) {
        if (!WinHttpSetOption(h, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, NULL, 0)) goto done;
    } else if (decode) {
        DWORD compression = WINHTTP_DECOMPRESSION_FLAG_GZIP | WINHTTP_DECOMPRESSION_FLAG_DEFLATE;
        WinHttpSetOption(h, WINHTTP_OPTION_DECOMPRESSION, &compression, sizeof(compression));
        (void)gentle; // WinHTTP reserves WINHTTP_OPTION_REQUEST_PRIORITY for internal use.
    }
    if (bn) {
        t->body = malloc(bn);
        if (!t->body) goto done;
        memcpy(t->body, body, bn);
        t->body_len = bn;
    }
    DWORD_PTR context = (DWORD_PTR)t;
    if (!WinHttpSetOption(h, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof(context))) goto done;
    if (WinHttpSetStatusCallback(h, completed, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES,
                                 0) == WINHTTP_INVALID_STATUS_CALLBACK) goto done;
    InterlockedIncrement(&t->refs);
    EnterCriticalSection(&t->lock);
    if (!WinHttpSendRequest(h, NULL, 0, t->body, (DWORD)bn, (DWORD)bn, context)) finish(t, GetLastError());
    LeaveCriticalSection(&t->lock);
    ok = TRUE;
done:
    if (!ok) { drop(t); t = NULL; }
    if (full != address) bm_erase(full, full ? wcslen(full) * sizeof(wchar_t) : 0);
    bm_erase(address, address ? wcslen(address) * sizeof(wchar_t) : 0);
    bm_erase(fields, field_bytes);
    bm_erase(path, path ? wcslen(path) * sizeof(wchar_t) : 0);
    free(host);
    free(verb);
    return (uint64_t)t;
}

uint64_t bm_http_start(const uint8_t *method, size_t mn, const uint8_t *url, size_t un, const uint8_t *headers, size_t hn,
                       const uint8_t *body, size_t bn, uint32_t ms, int32_t gentle) {
    return start(FALSE, method, mn, url, un, headers, hn, body, bn, ms, gentle);
}

int64_t bm_http_under_way(void) { return InterlockedCompareExchange64(&active, 0, 0); }

int32_t bm_http_state(uint64_t h) {
    Transfer *t = (Transfer *)h;
    EnterCriticalSection(&t->lock);
    int32_t s = t->state;
    LeaveCriticalSection(&t->lock);
    return s;
}

int32_t bm_http_status(uint64_t h) {
    Transfer *t = (Transfer *)h;
    EnterCriticalSection(&t->lock);
    int32_t s = (int32_t)t->status;
    LeaveCriticalSection(&t->lock);
    return s;
}

size_t bm_http_header(uint64_t h, const uint8_t *name, size_t nn, uint8_t *out, size_t cap) {
    Transfer *t = (Transfer *)h;
    wchar_t *key = bm_text(name, nn);
    if (!key || !cap) { free(key); return 0; }
    size_t width = wcslen(key), result = 0;
    EnterCriticalSection(&t->lock);
    for (const wchar_t *p = t->headers; p && *p;) {
        const wchar_t *end = wcschr(p, L'\r');
        if (!end) break;
        if ((size_t)(end - p) > width && p[width] == L':' && !_wcsnicmp(p, key, width)) {
            const wchar_t *v = p + width + 1;
            while (v < end && (*v == L' ' || *v == L'\t')) ++v;
            if (v < end && cap <= INT_MAX) {
                int n = WideCharToMultiByte(CP_UTF8, 0, v, (int)(end - v), NULL, 0, NULL, NULL);
                if (n > 0 && (size_t)n < cap)
                    result = WideCharToMultiByte(CP_UTF8, 0, v, (int)(end - v), (char *)out, n, NULL, NULL);
            }
            break;
        }
        p = end + 1;
        if (*p == L'\n') ++p;
    }
    LeaveCriticalSection(&t->lock);
    free(key);
    return result;
}

size_t bm_http_why(uint64_t h, uint8_t *out, size_t cap) {
    Transfer *t = (Transfer *)h;
    EnterCriticalSection(&t->lock);
    DWORD code = t->error;
    LeaveCriticalSection(&t->lock);
    if (!code) return 0;
    char reason[96];
    const char *why = "Network error";
    if (code == ERROR_WINHTTP_TIMEOUT) why = "Request timed out";
    if (code == ERROR_WINHTTP_SECURE_FAILURE) why = "TLS verification failed";
    if (code == ERROR_WINHTTP_NAME_NOT_RESOLVED) why = "Could not resolve server";
    if (code == ERROR_WINHTTP_CANNOT_CONNECT) why = "Could not connect";
    int n = snprintf(reason, sizeof(reason), "%s (WinHTTP %lu)", why, code);
    if (n < 0 || (size_t)n >= cap || (size_t)n >= sizeof(reason)) return 0;
    memcpy(out, reason, n);
    return n;
}

size_t bm_http_take(uint64_t h, uint8_t *out, size_t cap) {
    Transfer *t = (Transfer *)h;
    EnterCriticalSection(&t->lock);
    Buffer *b = &t->buffer;
    size_t n = b->used - b->taken;
    if (n > cap) n = cap;
    if (n) memcpy(out, b->bytes + b->taken, n);
    b->taken += n;
    if (b->taken == b->used) b->taken = b->used = 0;
    LeaveCriticalSection(&t->lock);
    return n;
}

void bm_http_wait(uint64_t h, uint32_t ms) {
    Transfer *t = (Transfer *)h;
    ULONGLONG until = GetTickCount64() + ms;
    EnterCriticalSection(&t->lock);
    // Header consumers and streaming readers should wake promptly. Callers
    // waiting for an entire response leave bytes queued until the end, so
    // wake once per progress event instead of spinning on their first byte.
    while (!t->state && t->progress == t->observed) {
        ULONGLONG now = GetTickCount64();
        if (now >= until || !SleepConditionVariableCS(&t->data, &t->lock, (DWORD)(until - now))) break;
    }
    t->observed = t->progress;
    LeaveCriticalSection(&t->lock);
}

void bm_http_drop(uint64_t h) { drop((Transfer *)h); }

uint64_t bm_ws_start(const uint8_t *url, size_t un) {
    return start(TRUE, (const uint8_t *)"GET", 3, url, un, NULL, 0, NULL, 0, 15000, 0);
}

int64_t bm_ws_size(uint64_t h) {
    Transfer *t = (Transfer *)h;
    EnterCriticalSection(&t->lock);
    int64_t n = t->in.head ? (int64_t)t->in.head->length : t->state ? -2 : -1;
    LeaveCriticalSection(&t->lock);
    return n;
}

size_t bm_ws_take(uint64_t h, uint8_t *out, size_t cap) {
    Transfer *t = (Transfer *)h;
    size_t n = 0;
    EnterCriticalSection(&t->lock);
    if (t->in.head) {
        n = t->in.head->length;
        if (n > cap) n = cap;
        if (n) memcpy(out, t->in.head->data, n);
        pop(&t->in);
    }
    LeaveCriticalSection(&t->lock);
    return n;
}

void bm_ws_send(uint64_t h, const uint8_t *p, size_t n) {
    Transfer *t = (Transfer *)h;
    EnterCriticalSection(&t->lock);
    if (!t->state) {
        if (push(&t->out, p, n)) send_next(t);
        else finish(t, ERROR_BUFFER_OVERFLOW);
    }
    LeaveCriticalSection(&t->lock);
}

int64_t bm_ws_ping(uint64_t h, int32_t send) {
    Transfer *t = (Transfer *)h;
    // WinHTTP handles control frames internally. It has no public ping command
    // or pong notification. Report time since the last data frame.
    (void)send;
    EnterCriticalSection(&t->lock);
    int64_t ms = (int64_t)(GetTickCount64() - t->heard);
    LeaveCriticalSection(&t->lock);
    return ms;
}

void bm_ws_drop(uint64_t h) { drop((Transfer *)h); }
