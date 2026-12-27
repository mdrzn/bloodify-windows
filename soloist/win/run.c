// The same ABI as mac/run.c. Soloist accepts setup-api-key on standard input.
// Child processes have no console and own a job that dies with Bloodify.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>
#include <stdint.h>
#include <stdlib.h>
#include <wchar.h>
#include <string.h>

static void release(HANDLE h) {
    if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h);
}

static WCHAR *wide(const uint8_t *s, size_t n) {
    if (!n || n > INT32_MAX || memchr(s, 0, n)) return NULL;
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (LPCCH)s, (int)n, NULL, 0);
    if (!count) return NULL;
    WCHAR *w = calloc((size_t)count + 1, sizeof(*w));
    if (w && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (LPCCH)s, (int)n, w, count)) {
        free(w);
        return NULL;
    }
    return w;
}

// Every argument, including argv[0], is quoted. The CRT doubles backslashes
// immediately before a closing quote or literal quote. Nothing sees a shell.
static WCHAR *command_line(const uint8_t *words, size_t n) {
    if (!words || !n || n > 32767 * 4 || words[n-1] || !words[0]) return NULL;
    char *bytes = malloc(3 * n + 1);
    if (!bytes) return NULL;
    char *p = bytes;
    for (size_t i = 0; i < n; ) {
        if (i) *p++ = ' ';
        *p++ = '"';
        for (;;) {
            size_t start = i;
            while (words[i] == '\\') i++;
            size_t count = i - start;
            if (words[i] == '"' || !words[i]) count *= 2;
            if (words[i] == '"') count++;
            memset(p, '\\', count);
            p += count;
            if (!words[i]) { i++; break; }
            *p++ = (char)words[i++];
        }
        *p++ = '"';
    }
    WCHAR *cmd = wide((const uint8_t *)bytes, (size_t)(p - bytes));
    free(bytes);
    if (cmd && wcslen(cmd) >= 32767) { free(cmd); return NULL; }
    return cmd;
}

// Use the certificate on the chain that Windows actually verified, not a
// separate certificate read from the PE. Keep the image open through spawn.
static int spotify_signature(HANDLE file, const WCHAR *path) {
    GUID policy = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    WINTRUST_FILE_INFO image = {0};
    image.cbStruct = sizeof(image);
    image.pcwszFilePath = path;
    image.hFile = file;
    WINTRUST_DATA trust = {0};
    trust.cbStruct = sizeof(trust);
    trust.dwUIChoice = WTD_UI_NONE;
    trust.fdwRevocationChecks = WTD_REVOKE_NONE;
    trust.dwUnionChoice = WTD_CHOICE_FILE;
    trust.pFile = &image;
    trust.dwStateAction = WTD_STATEACTION_VERIFY;
    trust.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL;
    int ok = 0;
    if (WinVerifyTrust(INVALID_HANDLE_VALUE, &policy, &trust) == ERROR_SUCCESS) {
        CRYPT_PROVIDER_DATA *prov = WTHelperProvDataFromStateData(trust.hWVTStateData);
        CRYPT_PROVIDER_SGNR *signer = prov ? WTHelperGetProvSignerFromChain(prov, 0, FALSE, 0) : NULL;
        CRYPT_PROVIDER_CERT *leaf = signer ? WTHelperGetProvCertFromChain(signer, 0) : NULL;
        WCHAR org[128];
        if (leaf && leaf->pCert && CertGetNameStringW(leaf->pCert, CERT_NAME_ATTR_TYPE, 0,
                (void *)szOID_ORGANIZATION_NAME, org, ARRAYSIZE(org)) == ARRAYSIZE(L"Spotify AB")) {
            ok = !wcscmp(org, L"Spotify AB");
        }
    }
    trust.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(INVALID_HANDLE_VALUE, &policy, &trust);
    return ok;
}

// fd is a generation token, never a truncated HANDLE. A PID read from disk
// does not confer ownership: every operation uses one of our live handles.
typedef struct {
    int32_t fd, pid;
    HANDLE job, process, input, output;
} Child;
static SRWLOCK lock = SRWLOCK_INIT;
static Child children[16];
static int32_t next_fd;
static Child *find(int32_t key, int by_pid) {
    if (key > 0) for (size_t i = 0; i < ARRAYSIZE(children); i++) {
        Child *c = &children[i];
        if ((by_pid ? c->pid : c->fd) == key) return c;
    }
    return NULL;
}

static int spawn(const WCHAR *program, WCHAR *cmd, int32_t *fd) {
    SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
    HANDLE to_child = NULL, from_child = NULL, child_in = NULL, child_out = NULL, job = NULL;
    STARTUPINFOEXW si = {0};
    PROCESS_INFORMATION pi = {0};
    SIZE_T size = 0;
    int initialized = 0;
    int pid = -1;
    if (!CreatePipe(&child_in, &to_child, &sa, 8192) ||
        !CreatePipe(&from_child, &child_out, &sa, 65536) ||
        !SetHandleInformation(to_child, HANDLE_FLAG_INHERIT, 0) ||
        !SetHandleInformation(from_child, HANDLE_FLAG_INHERIT, 0)) goto done;
    // Explicit inheritance avoids leaking unrelated file/pipe handles.
    HANDLE list[2] = {child_in, child_out};
    InitializeProcThreadAttributeList(NULL, 1, 0, &size);
    si.lpAttributeList = malloc(size);
    if (!si.lpAttributeList || !InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size)) goto done;
    initialized = 1;
    if (!UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                   list, sizeof(list), NULL, NULL)) goto done;
    si.StartupInfo.cb = sizeof(si);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = child_in;
    si.StartupInfo.hStdOutput = si.StartupInfo.hStdError = child_out;
    job = CreateJobObjectW(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION lim = {0};
    lim.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &lim, sizeof(lim))) goto done;
    if (!CreateProcessW(program, cmd, NULL, NULL, TRUE,
            CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT,
            NULL, NULL, &si.StartupInfo, &pi)) goto done;
    if (!pi.dwProcessId || pi.dwProcessId > INT32_MAX || !AssignProcessToJobObject(job, pi.hProcess)) goto done;
    AcquireSRWLockExclusive(&lock);
    for (size_t i = 0; i < ARRAYSIZE(children); i++) if (!children[i].pid) {
        if (ResumeThread(pi.hThread) == (DWORD)-1) break;
        do { next_fd = next_fd == INT32_MAX ? 1 : next_fd + 1; } while (find(next_fd, 0));
        *fd = next_fd;
        pid = (int32_t)pi.dwProcessId;
        children[i] = (Child){*fd, pid, job, pi.hProcess, to_child, from_child};
        job = pi.hProcess = to_child = from_child = NULL;
        break;
    }
    ReleaseSRWLockExclusive(&lock);
done:
    if (pi.hProcess) TerminateProcess(pi.hProcess, 1);
    if (initialized) DeleteProcThreadAttributeList(si.lpAttributeList);
    free(si.lpAttributeList);
    release(pi.hThread);
    release(pi.hProcess);
    release(job);
    release(child_in);
    release(child_out);
    release(to_child);
    release(from_child);
    return pid;
}

int32_t so_start(const uint8_t *words, size_t n, int32_t *fd) {
    if (!fd) return -1;
    *fd = -1;
    WCHAR *cmd = command_line(words, n);
    if (!cmd) return -1;
    WCHAR *path = wide(words, strlen((const char *)words));
    int32_t pid = -1;
    if (!path) goto done;
    for (WCHAR *s = path; *s; s++) if (*s == L'/') *s = L'\\';
    if (wcslen(path) < 4 || path[1] != L':' || path[2] != L'\\' ||
        _wcsicmp(wcsrchr(path, L'\\') + 1, L"soloist.exe")) goto done;
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                              OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (file != INVALID_HANDLE_VALUE) {
        BY_HANDLE_FILE_INFORMATION info;
        if (GetFileInformationByHandle(file, &info) &&
            !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
            spotify_signature(file, path)) pid = spawn(path, cmd, fd);
        CloseHandle(file);
    }
done:
    free(path);
    free(cmd);
    return pid;
}

size_t so_read(int32_t fd, uint8_t *out, size_t cap) {
    DWORD available = 0, got = 0;
    AcquireSRWLockExclusive(&lock);
    Child *c = find(fd, 0);
    if (c && cap && PeekNamedPipe(c->output, NULL, 0, NULL, &available, NULL) && available)
        ReadFile(c->output, out, cap < available ? (DWORD)cap : available, &got, NULL);
    ReleaseSRWLockExclusive(&lock);
    return got;
}

// setup-api-key consumes exactly one line. Closing the pipe also gives it EOF.
int32_t so_write(int32_t fd, const uint8_t *p, size_t n) {
    DWORD sent = 0;
    int ok = 0;
    AcquireSRWLockExclusive(&lock);
    Child *c = find(fd, 0);
    if (c && c->input && n > 0 && n <= 4097) {
        ok = WriteFile(c->input, p, (DWORD)n, &sent, NULL) && sent == n;
        CloseHandle(c->input);
        c->input = NULL;
    }
    ReleaseSRWLockExclusive(&lock);
    return ok;
}

int32_t so_ended(int32_t pid) {
    DWORD code = 255;
    AcquireSRWLockShared(&lock);
    Child *c = find(pid, 1);
    if (c) {
        DWORD result = WaitForSingleObject(c->process, 0);
        if (result == WAIT_TIMEOUT) code = (DWORD)-1;
        else if (result == WAIT_OBJECT_0 && (!GetExitCodeProcess(c->process, &code) || code > INT32_MAX)) code = 255;
    }
    ReleaseSRWLockShared(&lock);
    return (int32_t)code;
}

void so_close(int32_t fd) {
    AcquireSRWLockExclusive(&lock);
    Child *c = find(fd, 0);
    if (c) {
        release(c->input);
        release(c->output);
        release(c->job);
        release(c->process);
        *c = (Child){0};
    }
    ReleaseSRWLockExclusive(&lock);
}

void so_kill(int32_t pid, int32_t sig) {
    AcquireSRWLockExclusive(&lock);
    Child *c = find(pid, 1);
    if (c) {
        if (sig == 15 && c->input) {
            CloseHandle(c->input);
            c->input = NULL;
        } else if (sig == 9) TerminateJobObject(c->job, 1);
    }
    ReleaseSRWLockExclusive(&lock);
}

int32_t so_runs(int32_t pid, const uint8_t *path, size_t n) {
    WCHAR *expected = wide(path, n);
    if (!expected) return 0;
    for (WCHAR *s = expected; *s; s++) if (*s == L'/') *s = L'\\';
    WCHAR *name = malloc(32768 * sizeof(*name));
    DWORD cap = 32768;
    AcquireSRWLockShared(&lock);
    Child *c = find(pid, 1);
    int running = name && c && WaitForSingleObject(c->process, 0) == WAIT_TIMEOUT &&
        QueryFullProcessImageNameW(c->process, 0, name, &cap) && !_wcsicmp(name, expected);
    ReleaseSRWLockShared(&lock);
    free(name);
    free(expected);
    return running;
}
