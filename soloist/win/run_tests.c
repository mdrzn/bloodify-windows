// Standalone native test. Run in a writable build directory on Windows.
// The process tests spawn this test binary. No Spotify login or keys.
#include "run.c"
#include <assert.h>
#include <stdio.h>

static int wait_for_child(int pid) {
    for (int i = 0; i < 500; i++) {
        int result = so_ended(pid);
        if (result >= 0) return result;
        Sleep(10);
    }
    return -1;
}

static void check_pipes(const WCHAR *self, const char *path) {
    static const char args[] = "test.exe\0pipe\0a b\0\0a\\\"b\0C:\\folder name\\\0a&b\0\xce\xbb";
    WCHAR *cmd = command_line((const uint8_t *)args, sizeof(args));
    assert(cmd);
    int fd = -1;
    int pid = spawn(self, cmd, &fd);
    free(cmd);
    assert(pid > 0 && fd > 0);
    uint8_t s[128] = {0};
    assert(so_read(fd, s, sizeof(s)) == 0);
    assert(so_ended(pid) == -1);
    assert(so_runs(pid, (const uint8_t *)path, strlen(path)));
    assert(!so_runs(pid, (const uint8_t *)"other.exe", 9));
    assert(so_write(fd, (const uint8_t *)"dummy-input\n", 12));
    assert(!so_write(fd, (const uint8_t *)"ignored", 7));
    assert(wait_for_child(pid) == 10);
    assert(so_read(fd, s, 3) == 3);
    assert(so_read(fd, s + 3, sizeof(s)-3) == 9);
    assert(!strcmp((char *)s, "ok:stdout:ok"));
    assert(!so_read(fd, s, sizeof(s)));
    so_close(fd);
    assert(!so_read(fd, s, sizeof(s)));
    assert(so_ended(pid) == 255);
    so_close(fd);
}

static void check_cleanup(const WCHAR *self, int force) {
    WCHAR cmd[] = L"test.exe sleep";
    int fd = -1, pid = spawn(self, cmd, &fd);
    assert(pid > 0);
    HANDLE monitor = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)pid);
    assert(monitor);
    if (force) {
        so_kill(pid, 9);
        assert(wait_for_child(pid) == 1);
    }
    so_close(fd);
    assert(WaitForSingleObject(monitor, 5000) == WAIT_OBJECT_0);
    CloseHandle(monitor);
}

int wmain(int argc, WCHAR **argv) {
    if (argc > 1 && !wcscmp(argv[1], L"pipe")) {
        if (argc != 8 || wcscmp(argv[2], L"a b") || wcscmp(argv[3], L"") ||
            wcscmp(argv[4], L"a\\\"b") || wcscmp(argv[5], L"C:\\folder name\\") ||
            wcscmp(argv[6], L"a&b") || wcscmp(argv[7], L"\x03bb")) return 5;
        char line[128];
        if (!fgets(line, sizeof(line), stdin) || strcmp(line, "dummy-input\n") || fgetc(stdin) != EOF) return 7;
        fputs("ok:stdout", stdout);
        fflush(stdout);
        fputs(":ok", stderr);
        return 10;
    }
    if (argc > 1 && !wcscmp(argv[1], L"sleep")) { Sleep(60000); return 1; }
    WCHAR self[2048];
    char path[8192];
    assert(GetModuleFileNameW(NULL, self, ARRAYSIZE(self)) < ARRAYSIZE(self));
    assert(WideCharToMultiByte(CP_UTF8, 0, self, -1, path, sizeof(path), NULL, NULL));
    assert(!command_line((const uint8_t *)"abc", 3));
    assert(!command_line((const uint8_t *)"", 1));
    assert(!command_line((const uint8_t *)"\xff", 2));
    int fd;
    assert(so_start((const uint8_t *)path, strlen(path)+1, &fd) == -1);
    HANDLE file = CreateFileW(self, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    assert(file != INVALID_HANDLE_VALUE);
    assert(!spotify_signature(file, self));
    CloseHandle(file);
    DWORD initial, final;
    check_pipes(self, path); // warm the Windows process creation machinery first
    assert(GetProcessHandleCount(GetCurrentProcess(), &initial));
    for (int i = 0; i < 8; i++) check_pipes(self, path);
    check_cleanup(self, 0);
    check_cleanup(self, 1);
    assert(GetProcessHandleCount(GetCurrentProcess(), &final));
    assert(final <= initial + 2);
    puts("PASS: argv, Unicode, pipes, process ownership, exit status, job cleanup and unsigned rejection");
    return 0;
}
