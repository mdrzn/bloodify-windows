// Built separately by run.py. Windows only. All traffic stays on loopback.
#include "../web.c"
#include "../storage.c"

#define BYTES(s) (const uint8_t *)(s), (sizeof(s) - 1)
#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "line %d failed: %s\n", __LINE__, #c); exit(1); } } while (0)
static uint8_t out[131072];

static void fetch_test(const char *port) {
    char url[128];
    int n = snprintf(url, sizeof(url), "http://127.0.0.1:%s/echo?a=b%%20c", port);
    REQUIRE(!bm_http_start(BYTES("GET"), BYTES("http://non-local.invalid"), NULL, 0, NULL, 0, 1000, 0));
    REQUIRE(!bm_http_start(BYTES("GET"), BYTES("http://user:pw@127.0.0.1/path"), NULL, 0, NULL, 0, 1000, 0));
    REQUIRE(!bm_http_start(BYTES("GET"), BYTES("http://127.0.0.1/\0bad"), NULL, 0, NULL, 0, 1000, 0));
    uint64_t h = bm_http_start(BYTES("POST"), (uint8_t *)url, n, BYTES("X-Test: hi\nContent-Type: application/octet-stream\n"), BYTES("bytes\0here"), 2500, 1);
    REQUIRE(h);
    while (!bm_http_state(h)) { bm_http_wait(h, 20); Sleep(1); }
    if (bm_http_state(h) != 1) {
        size_t len = bm_http_why(h, out, sizeof(out));
        fprintf(stderr, "%.*s\n", (int)len, out);
    }
    REQUIRE(bm_http_state(h) == 1 && bm_http_status(h) == 200);
    REQUIRE(bm_http_header(h, BYTES("retry-after"), out, sizeof(out)) == 1 && out[0] == '7');
    REQUIRE(!bm_http_header(h, BYTES("Retry-After"), out, 1));
    size_t read = 0, count;
    while ((count = bm_http_take(h, out + read, 113))) read += count;
    REQUIRE(read == 100000);
    for (size_t i = 0; i < read; ++i) REQUIRE(out[i] == (uint8_t)i);
    bm_http_drop(h);

    n = snprintf(url, sizeof(url), "http://127.0.0.1:%s/range", port);
    h = bm_http_start(BYTES("GET"), (uint8_t *)url, n,
                      BYTES("Range: bytes=3-5\nAccept-Encoding: identity\nAuthorization: Bearer synthetic\n"), NULL, 0, 2500, 0);
    REQUIRE(h);
    while (!bm_http_status(h) && !bm_http_state(h)) bm_http_wait(h, 500);
    REQUIRE(bm_http_status(h) == 206);
    REQUIRE(bm_http_header(h, BYTES("Content-Range"), out, sizeof(out)) == 12);
    REQUIRE(!memcmp(out, "bytes 3-5/10", 12));
    while (!bm_http_state(h)) bm_http_wait(h, 500);
    REQUIRE(bm_http_take(h, out, sizeof(out)) == 3 && !memcmp(out, "345", 3));
    bm_http_drop(h);

    n = snprintf(url, sizeof(url), "http://127.0.0.1:%s/gzip", port);
    h = bm_http_start(BYTES("GET"), (uint8_t *)url, n, NULL, 0, NULL, 0, 2500, 0);
    REQUIRE(h);
    while (!bm_http_state(h)) bm_http_wait(h, 500);
    REQUIRE(bm_http_status(h) == 200);
    REQUIRE(bm_http_take(h, out, sizeof(out)) == 7 && !memcmp(out, "decoded", 7));
    bm_http_drop(h);

    n = snprintf(url, sizeof(url), "http://127.0.0.1:%s/redirect", port);
    h = bm_http_start(BYTES("GET"), (uint8_t *)url, n, NULL, 0, NULL, 0, 2500, 0);
    REQUIRE(h);
    while (!bm_http_state(h)) { bm_http_wait(h, 20); Sleep(1); }
    REQUIRE(bm_http_status(h) == 302);
    bm_http_drop(h);

    n = snprintf(url, sizeof(url), "http://127.0.0.1:%s/stall?private=42", port);
    h = bm_http_start(BYTES("GET"), (uint8_t *)url, n, NULL, 0, NULL, 0, 100, 0);
    REQUIRE(h);
    while (!bm_http_state(h)) bm_http_wait(h, 25);
    REQUIRE(bm_http_state(h) == 2);
    size_t len = bm_http_why(h, out, sizeof(out));
    REQUIRE(len && len < sizeof(out));
    out[len] = 0;
    REQUIRE(!strstr((char *)out, "42"));
    bm_http_drop(h);
    for (int i = 0; i < 80; ++i) {
        h = bm_http_start(BYTES("GET"), (uint8_t *)url, n, NULL, 0, NULL, 0, 250, 0);
        REQUIRE(h);
        bm_http_drop(h);
    }
    REQUIRE(!bm_http_under_way());
    puts("HTTP passed");
}

static void socket_test(const char *port) {
    char url[128];
    int n = snprintf(url, sizeof(url), "ws://127.0.0.1:%s/stream", port);
    uint64_t h = bm_ws_start((uint8_t *)url, n);
    REQUIRE(h);
    bm_ws_send(h, BYTES("one"));
    bm_ws_send(h, BYTES("two"));
    for (int i = 0; i < 300 && bm_ws_size(h) == -1; ++i) Sleep(10);
    if (bm_ws_size(h) != 70000) {
        size_t len = bm_http_why(h, out, sizeof(out));
        fprintf(stderr, "WS status %d, size %lld, error %.*s\n", bm_http_status(h), (long long)bm_ws_size(h), (int)len, out);
    }
    REQUIRE(bm_ws_size(h) == 70000);
    REQUIRE(bm_ws_take(h, out, sizeof(out)) == 70000);
    REQUIRE(!memcmp(out, "aaa", 3) && out[69999] == 'b');
    for (int i = 0; i < 300 && bm_ws_size(h) == -1; ++i) Sleep(10);
    REQUIRE(bm_ws_size(h) == 6);
    REQUIRE(bm_ws_take(h, out, sizeof(out)) == 6 && !memcmp(out, "onetwo", 6));
    REQUIRE(bm_ws_ping(h, 1) < 5000);
    for (int i = 0; i < 300 && bm_ws_size(h) == -1; ++i) Sleep(10);
    REQUIRE(bm_ws_size(h) == -2);
    bm_ws_drop(h);
    puts("WebSocket passed");
}

static void key_test(void) {
    // A fresh test entry under our own user. Never access the application's entry.
    uint64_t written;
    char service[80];
    int sn = snprintf(service, sizeof(service), "Bloodify local check %lu-%llu", GetCurrentProcessId(), GetTickCount64());
    uint8_t *s = (uint8_t *)service;
    REQUIRE(bm_key_get(s, sn, BYTES("test"), out, sizeof(out), &written, 1) == KEY_MISSING);
    uint8_t sample[SECRET_LIMIT];
    memset(sample, 71, sizeof(sample));
    REQUIRE(!bm_key_set(s, sn, BYTES("test"), sample, sizeof(sample), 1));
    REQUIRE(bm_key_get(s, sn, BYTES("test"), out, 1, &written, 1) == ERROR_INSUFFICIENT_BUFFER && written == 0);
    REQUIRE(!bm_key_get(s, sn, BYTES("test"), out, sizeof(out), &written, 1));
    REQUIRE(written == sizeof(sample) && !memcmp(out, sample, written));
    REQUIRE(!bm_key_set(s, sn, BYTES("test"), BYTES("\0new"), 1));
    REQUIRE(!bm_key_get(s, sn, BYTES("test"), out, sizeof(out), &written, 1));
    REQUIRE(written == 4 && !memcmp(out, "\0new", 4));
    REQUIRE(!bm_key_delete(s, sn, BYTES("test"), 1));
    REQUIRE(bm_key_get(s, sn, BYTES("test"), out, sizeof(out), &written, 1) == KEY_MISSING);
    REQUIRE(bm_os_version(out, sizeof(out)) > 2);
    puts("DPAPI passed");
}

#define SONG "0123456789abcdef0123456789abcdef01234567.song"
#define FACT "0123456789abcdef0123456789abcdef01234567.fact"
static void disk_test(void) {
    char cwd[1024];
    wchar_t path[1024];
    REQUIRE(GetCurrentDirectoryW(1024, path) && wcslen(path) + 32 < 1024);
    wcscat_s(path, 1024, L"\\cache-\u00e8\\songs");
    int n = WideCharToMultiByte(CP_UTF8, 0, path, -1, cwd, sizeof(cwd), NULL, NULL);
    REQUIRE(n > 1);
    uint8_t *dir = (uint8_t *)cwd;
    n--;
    REQUIRE(!bm_disk_open(dir, n, BYTES("../outside"), 4096, 0));
    uint64_t h = bm_disk_open(dir, n, BYTES(SONG), 4096, 0);
    REQUIRE(h);
    REQUIRE(bm_disk_put(h, 100, BYTES("payload"), 0, BYTES("ok")));
    for (int i = 0; i < 300 && bm_disk_state(h) == 1; ++i) Sleep(10);
    REQUIRE(!bm_disk_state(h));
    REQUIRE(bm_disk_length(h) == 107);
    REQUIRE(bm_disk_get(h, 0, out, 2) && !memcmp(out, "ok", 2));
    REQUIRE(bm_disk_get(h, 100, out, 7) && !memcmp(out, "payload", 7));
    REQUIRE(!bm_disk_get(h, 100, out, 8));
    bm_disk_note_put(dir, n, BYTES(FACT), BYTES("note"));
    for (int i = 0; i < 300 && bm_disk_note(dir, n, BYTES(FACT), out, sizeof(out)) != 4; ++i) Sleep(10);
    REQUIRE(!memcmp(out, "note", 4));
    REQUIRE(!bm_disk_note(dir, n, BYTES(FACT), out, 2));
    REQUIRE(bm_disk_size(dir, n) == 111);
    REQUIRE(bm_disk_put(h, 5000, BYTES("too large"), 0, BYTES("ok")));
    for (int i = 0; i < 300 && bm_disk_state(h) == 1; ++i) Sleep(10);
    REQUIRE(bm_disk_state(h) == 2);
    bm_disk_clear(dir, n);
    REQUIRE(bm_disk_get(h, 100, out, 7));
    REQUIRE(bm_disk_size(dir, n) == 0);
    uint64_t fresh = bm_disk_open(dir, n, BYTES(SONG), 4096, 1);
    REQUIRE(fresh && !bm_disk_length(fresh));
    REQUIRE(bm_disk_get(h, 100, out, 7) && !memcmp(out, "payload", 7));
    bm_disk_close(h);
    bm_disk_close(fresh);
    bm_disk_clear(dir, n);
    REQUIRE(bm_disk_size(dir, n) == 0);
    puts("Cache passed");
}

int main(int argc, char **argv) {
    REQUIRE(argc == 2);
    fetch_test(argv[1]);
    socket_test(argv[1]);
    key_test();
    disk_test();
    return 0;
}
