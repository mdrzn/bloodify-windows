// Windows storage adapter. Only the cache accepts a caller-selected directory.
// Sign-in records live in LocalAppData, sealed with the current user's DPAPI key.
#include "system.h"
#include <wincrypt.h>
#include <shlobj.h>

enum { KEY_MISSING = -25300, SECRET_LIMIT = 16384, SEALED_LIMIT = 65536, BLOCK_LIMIT = 1 << 20 };
static const DWORD share_all = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

static wchar_t *join(const wchar_t *folder, const wchar_t *name) {
    size_t dir = wcslen(folder), leaf = wcslen(name);
    if (!dir || dir + leaf + 2 > 32767) return NULL;
    wchar_t *path = malloc((dir + leaf + 2) * sizeof(*path));
    if (path) {
        wmemcpy(path, folder, dir);
        path[dir] = L'\\';
        wmemcpy(path + dir + 1, name, leaf + 1);
    }
    return path;
}

static BOOL folder_ok(const wchar_t *dir) {
    DWORD a = GetFileAttributesW(dir);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) && !(a & FILE_ATTRIBUTE_REPARSE_POINT);
}

static BOOL ensure_folder(const wchar_t *dir) {
    if (!dir) return FALSE;
    if (!folder_ok(dir)) SHCreateDirectoryExW(NULL, dir, NULL);
    return folder_ok(dir);
}

static HANDLE regular(const wchar_t *path, DWORD access, DWORD create) {
    HANDLE h = CreateFileW(path, access, share_all, NULL, create, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) return h;
    BY_HANDLE_FILE_INFORMATION stat;
    if (GetFileType(h) != FILE_TYPE_DISK || !GetFileInformationByHandle(h, &stat) ||
        (stat.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
        stat.nNumberOfLinks != 1) {
        CloseHandle(h);
        SetLastError(ERROR_ACCESS_DENIED);
        return INVALID_HANDLE_VALUE;
    }
    return h;
}

static void touch(HANDLE h) {
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    SetFileTime(h, NULL, NULL, &now);
}

static BOOL transfer(HANDLE h, BOOL write, uint64_t at, void *p, size_t n) {
    if (at > INT64_MAX || n > INT64_MAX - at) return FALSE;
    while (n) {
        DWORD ask = n > BLOCK_LIMIT ? BLOCK_LIMIT : (DWORD)n, got = 0;
        OVERLAPPED pos = {0};
        pos.Offset = (DWORD)at;
        pos.OffsetHigh = (DWORD)(at >> 32);
        if (!(write ? WriteFile(h, p, ask, &got, &pos) : ReadFile(h, p, ask, &got, &pos)) || !got) return FALSE;
        at += got;
        p = (uint8_t *)p + got;
        n -= got;
    }
    return TRUE;
}

// CREATE_NEW prevents following an existing link or truncating an existing file.
// Publish only after the whole write has succeeded.
static BOOL replace(const wchar_t *folder, const wchar_t *name, const uint8_t *p, size_t n) {
    static LONG sequence;
    wchar_t tmp[46];
    swprintf_s(tmp, 46, L"%016llx%016llx%08lx.temp", (unsigned long long)GetCurrentProcessId(),
               (unsigned long long)GetTickCount64(), (unsigned long)InterlockedIncrement(&sequence));
    wchar_t *from = join(folder, tmp), *to = join(folder, name);
    BOOL ok = FALSE;
    if (from && to) {
        HANDLE h = regular(from, GENERIC_WRITE, CREATE_NEW);
        if (h != INVALID_HANDLE_VALUE) {
            ok = transfer(h, TRUE, 0, (void *)p, n);
            CloseHandle(h);
            if (ok) ok = MoveFileExW(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
            if (!ok) DeleteFileW(from);
        }
    }
    free(from);
    free(to);
    return ok;
}

static DWORD load_file(const wchar_t *path, uint8_t *p, size_t cap, DWORD *size, BOOL refresh) {
    HANDLE h = regular(path, GENERIC_READ | (refresh ? FILE_WRITE_ATTRIBUTES : 0), OPEN_EXISTING);
    if (h == INVALID_HANDLE_VALUE) return GetLastError();
    LARGE_INTEGER n;
    DWORD status = ERROR_INVALID_DATA;
    if (GetFileSizeEx(h, &n) && n.QuadPart > 0 && (uint64_t)n.QuadPart <= cap && n.QuadPart <= MAXDWORD &&
        transfer(h, FALSE, 0, p, n.LowPart)) {
        *size = n.LowPart;
        status = ERROR_SUCCESS;
        if (refresh) touch(h);
    }
    CloseHandle(h);
    return status;
}

// Reversible encoding avoids separator, case-folding and reserved-name collisions.
// Binding the label to DPAPI also makes copying one entry over another fail.
typedef struct {
    wchar_t folder[MAX_PATH], name[240];
    DATA_BLOB label;
} Entry;

static BOOL entry(Entry *e, const uint8_t *s, size_t sn, const uint8_t *a, size_t an) {
    if (!sn || !an || sn > 110 || an > 110 || sn + an > 110) return FALSE;
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, SHGFP_TYPE_CURRENT, e->folder)) ||
        wcslen(e->folder) + 32 >= MAX_PATH) return FALSE;
    wcscat_s(e->folder, MAX_PATH, L"\\Bloodify\\Credentials");
    static const wchar_t digits[] = L"0123456789abcdef";
    size_t p = 0;
    for (size_t i = 0; i < sn + an; i++) {
        if (i == sn) e->name[p++] = L'-';
        uint8_t ch = i < sn ? s[i] : a[i - sn];
        e->name[p++] = digits[ch >> 4];
        e->name[p++] = digits[ch & 15];
    }
    wmemcpy(e->name + p, L".bin", 5);
    e->label = (DATA_BLOB){ (DWORD)(p * sizeof(wchar_t)), (BYTE *)e->name };
    return TRUE;
}

int32_t bm_key_set(const uint8_t *s, size_t sn, const uint8_t *a, size_t an, const uint8_t *d, size_t dn, int32_t quiet) {
    (void)quiet;
    Entry e;
    if (!entry(&e, s, sn, a, an) || !dn || dn > SECRET_LIMIT) return ERROR_INVALID_PARAMETER;
    if (!ensure_folder(e.folder)) return ERROR_ACCESS_DENIED;
    DATA_BLOB plain = {(DWORD)dn, (BYTE *)d}, sealed = {0};
    if (!CryptProtectData(&plain, L"Bloodify", &e.label, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &sealed))
        return (int32_t)GetLastError();
    BOOL ok = replace(e.folder, e.name, sealed.pbData, sealed.cbData);
    LocalFree(sealed.pbData);
    return ok ? ERROR_SUCCESS : ERROR_WRITE_FAULT;
}

int32_t bm_key_get(const uint8_t *s, size_t sn, const uint8_t *a, size_t an, uint8_t *out, size_t cap, uint64_t *n, int32_t quiet) {
    (void)quiet;
    *n = 0;
    Entry e;
    if (!entry(&e, s, sn, a, an)) return ERROR_INVALID_PARAMETER;
    if (!folder_ok(e.folder)) return KEY_MISSING;
    wchar_t *path = join(e.folder, e.name);
    DATA_BLOB sealed = {0, malloc(SEALED_LIMIT)}, plain = {0};
    DWORD status = path && sealed.pbData ? load_file(path, sealed.pbData, SEALED_LIMIT, &sealed.cbData, FALSE) : ERROR_NOT_ENOUGH_MEMORY;
    if (!status) {
        if (!CryptUnprotectData(&sealed, NULL, &e.label, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &plain)) {
            status = GetLastError();
        } else {
            if (plain.cbData > cap) status = ERROR_INSUFFICIENT_BUFFER;
            else {
                memcpy(out, plain.pbData, plain.cbData);
                *n = plain.cbData;
            }
            SecureZeroMemory(plain.pbData, plain.cbData);
            LocalFree(plain.pbData);
        }
    }
    free(path);
    free(sealed.pbData);
    return status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND ? KEY_MISSING : (int32_t)status;
}

int32_t bm_key_delete(const uint8_t *s, size_t sn, const uint8_t *a, size_t an, int32_t quiet) {
    (void)quiet;
    Entry e;
    if (!entry(&e, s, sn, a, an)) return ERROR_INVALID_PARAMETER;
    if (!folder_ok(e.folder)) return KEY_MISSING;
    wchar_t *path = join(e.folder, e.name);
    if (!path) return ERROR_NOT_ENOUGH_MEMORY;
    DWORD status = DeleteFileW(path) ? 0 : GetLastError();
    free(path);
    return status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND ? KEY_MISSING : (int32_t)status;
}

size_t bm_os_version(uint8_t *out, size_t cap) {
    typedef LONG (WINAPI *Version)(OSVERSIONINFOW *);
    Version version = (Version)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    OSVERSIONINFOW info = {0};
    info.dwOSVersionInfoSize = sizeof(info);
    if (!version || version(&info) != 0) return 0;
    char text[48];
    int n = snprintf(text, sizeof(text), "%lu.%lu.%lu", info.dwMajorVersion, info.dwMinorVersion, info.dwBuildNumber);
    if (n <= 0 || (size_t)n > cap || (size_t)n >= sizeof(text)) return 0;
    memcpy(out, text, n);
    return n;
}

// Only regular files with exactly the names produced by the Blood cache.
static BOOL ours(const wchar_t *name) {
    if (!name || wcslen(name) != 45 || wcsspn(name, L"0123456789abcdef") != 40) return FALSE;
    return !wcscmp(name + 40, L".song") || !wcscmp(name + 40, L".fact") || !wcscmp(name + 40, L".temp");
}

static wchar_t *directory(const uint8_t *p, size_t n) {
    wchar_t *dir = bm_text(p, n);
    if (dir) for (wchar_t *c = dir; *c; ++c) if (*c == L'/') *c = L'\\';
    return dir;
}

typedef struct File {
    struct File *next;
    wchar_t *folder, *name;
    HANDLE fd;
    uint64_t limit, reserved;
    LONG waiting, refused, refs;
} File;

// Directory enumeration on NTFS can report a stale size until the last
// writer closes its handle. Only consult live handles for the open files.
static SRWLOCK files_lock = SRWLOCK_INIT;
static File *files;

static uint64_t current_length(const wchar_t *folder, const wchar_t *name, uint64_t size) {
    AcquireSRWLockShared(&files_lock);
    for (File *f = files; f; f = f->next) {
        if (wcscmp(f->name, name) || _wcsicmp(f->folder, folder)) continue;
        FILE_STANDARD_INFO info;
        if (GetFileInformationByHandleEx(f->fd, FileStandardInfo, &info, sizeof(info)) && !info.DeletePending) {
            size = info.EndOfFile.QuadPart;
            break;
        }
    }
    ReleaseSRWLockShared(&files_lock);
    return size;
}

typedef struct {
    wchar_t name[46];
    FILETIME used;
    uint64_t size;
} Kept;

static int older(const void *x, const void *y) {
    return CompareFileTime(&((const Kept *)x)->used, &((const Kept *)y)->used);
}

static uint64_t scan(const wchar_t *folder, uint64_t limit, const wchar_t *spare, uint64_t own) {
    if (!folder || !folder_ok(folder)) return 0;
    wchar_t *glob = join(folder, L"*");
    if (!glob) return UINT64_MAX;
    WIN32_FIND_DATAW f;
    HANDLE search = FindFirstFileW(glob, &f);
    free(glob);
    if (search == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND ? 0 : UINT64_MAX;
    uint64_t sum = own;
    size_t count = 0, capacity = 0;
    Kept *all = NULL;
    do {
        if ((f.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
            !ours(f.cFileName) || (spare && !wcscmp(f.cFileName, spare))) continue;
        if (count == capacity) {
            size_t more = 64 + capacity * 2;
            Kept *a = realloc(all, more * sizeof(*a));
            if (!a) { sum = UINT64_MAX; break; }
            all = a;
            capacity = more;
        }
        Kept *k = &all[count++];
        wmemcpy(k->name, f.cFileName, 46);
        k->used = f.ftLastWriteTime;
        k->size = current_length(folder, f.cFileName, (uint64_t)f.nFileSizeHigh << 32 | f.nFileSizeLow);
        sum += k->size;
    } while (FindNextFileW(search, &f));
    FindClose(search);
    if ((sum > limit && sum != UINT64_MAX) || !limit) {
        if (count > 1) qsort(all, count, sizeof(*all), older);
        for (size_t i = 0; i < count && (sum > limit || !limit); ++i) {
            wchar_t *path = join(folder, all[i].name);
            if (path && DeleteFileW(path)) sum -= all[i].size;
            free(path);
        }
    }
    free(all);
    return sum;
}

static void release_file(File *f) {
    if (!InterlockedDecrement(&f->refs)) {
        AcquireSRWLockExclusive(&files_lock);
        File **slot = &files;
        while (*slot && *slot != f) slot = &(*slot)->next;
        if (*slot) *slot = f->next;
        CloseHandle(f->fd);
        ReleaseSRWLockExclusive(&files_lock);
        free(f->folder);
        free(f->name);
        free(f);
    }
}

uint64_t bm_disk_open(const uint8_t *folder, size_t fn, const uint8_t *name, size_t nn, uint64_t most, int32_t afresh) {
    wchar_t *dir = directory(folder, fn), *leaf = bm_text(name, nn), *path = NULL;
    File *file = NULL;
    if (!most || !ours(leaf) || !ensure_folder(dir) || !(path = join(dir, leaf))) goto done;
    if (afresh && !DeleteFileW(path) && GetLastError() != ERROR_FILE_NOT_FOUND) goto done;
    HANDLE fd = regular(path, GENERIC_READ | GENERIC_WRITE, afresh ? CREATE_NEW : OPEN_ALWAYS);
    if (fd == INVALID_HANDLE_VALUE) goto done;
    file = calloc(1, sizeof(*file));
    if (!file) { CloseHandle(fd); goto done; }
    touch(fd);
    file->refs = 1;
    file->folder = dir;
    file->name = leaf;
    file->fd = fd;
    file->limit = most;
    AcquireSRWLockExclusive(&files_lock);
    file->next = files;
    files = file;
    ReleaseSRWLockExclusive(&files_lock);
done:
    if (!file) { free(dir); free(leaf); }
    free(path);
    return (uint64_t)file;
}

uint64_t bm_disk_length(uint64_t h) {
    LARGE_INTEGER n;
    return GetFileSizeEx(((File *)h)->fd, &n) ? (uint64_t)n.QuadPart : 0;
}

int32_t bm_disk_get(uint64_t h, uint64_t at, uint8_t *out, size_t n) {
    return transfer(((File *)h)->fd, FALSE, at, out, n) ? 1 : 0;
}

// At most one pool worker drains the FIFO. Pending blocks own their file and
// their bytes even after Blood closes the handle. Clear waits behind prior writes.
typedef struct Work {
    struct Work *next;
    File *file;
    wchar_t *folder, *name;
    HANDLE barrier;
    uint64_t offset, mark_at;
    size_t bytes, marks;
    uint8_t data[];
} Work;

static SRWLOCK queue_lock = SRWLOCK_INIT;
static Work *first, *last;
static BOOL draining;

static BOOL store(Work *w) {
    File *f = w->file;
    uint64_t end = w->offset + w->bytes;
    if (end < w->mark_at + w->marks) end = w->mark_at + w->marks;
    if (end > f->reserved) {
        ULARGE_INTEGER available;
        FILE_STANDARD_INFO info;
        if (!GetDiskFreeSpaceExW(f->folder, &available, NULL, NULL) || available.QuadPart < 500000000 ||
            !GetFileInformationByHandleEx(f->fd, FileStandardInfo, &info, sizeof(info)) || info.DeletePending) return FALSE;
        uint64_t own = (uint64_t)info.EndOfFile.QuadPart;
        if (own < end) own = end;
        uint64_t margin = f->limit / 8;
        if (margin > (8 << 20)) margin = 8 << 20;
        if (own > f->limit || scan(f->folder, f->limit - margin, f->name, own) > f->limit) return FALSE;
        // Recount at least every MiB. The cache's safety margin covers small
        // writes between scans. Small caches are checked on every extension.
        f->reserved = own + (margin > BLOCK_LIMIT ? BLOCK_LIMIT : 0);
        if (f->reserved > f->limit) f->reserved = f->limit;
    }
    return transfer(f->fd, TRUE, w->offset, w->data, w->bytes) &&
           transfer(f->fd, TRUE, w->mark_at, w->data + w->bytes, w->marks);
}

static void CALLBACK drain(PTP_CALLBACK_INSTANCE instance, void *unused) {
    (void)unused;
    CallbackMayRunLong(instance);
    for (;;) {
        AcquireSRWLockExclusive(&queue_lock);
        Work *w = first;
        if (w) {
            first = w->next;
            if (!first) last = NULL;
        } else draining = FALSE;
        ReleaseSRWLockExclusive(&queue_lock);
        if (!w) break;
        if (w->barrier) {
            scan(w->folder, 0, NULL, 0);
            SetEvent(w->barrier);
        } else if (w->file) {
            File *f = w->file;
            if (!InterlockedCompareExchange(&f->refused, 0, 0) && !store(w)) InterlockedExchange(&f->refused, 1);
            InterlockedExchangeAdd(&f->waiting, -(LONG)(w->bytes + w->marks));
            release_file(f);
        } else if (ensure_folder(w->folder)) {
            replace(w->folder, w->name, w->data, w->bytes);
        }
        free(w->folder);
        free(w->name);
        free(w);
    }
}

static BOOL enqueue(Work *w) {
    AcquireSRWLockExclusive(&queue_lock);
    if (!draining && !TrySubmitThreadpoolCallback(drain, NULL, NULL)) {
        ReleaseSRWLockExclusive(&queue_lock);
        return FALSE;
    }
    draining = TRUE;
    if (last) last->next = w;
    else first = w;
    last = w;
    ReleaseSRWLockExclusive(&queue_lock);
    return TRUE;
}

int32_t bm_disk_put(uint64_t h, uint64_t at, const uint8_t *data, size_t n, uint64_t mark_at, const uint8_t *mark, size_t mn) {
    File *f = (File *)h;
    if (n > BLOCK_LIMIT || mn > BLOCK_LIMIT - n || !n || at > INT64_MAX - n || mark_at > INT64_MAX - mn ||
        InterlockedCompareExchange(&f->refused, 0, 0) || InterlockedCompareExchange(&f->waiting, 0, 0) > BLOCK_LIMIT) return 0;
    Work *w = calloc(1, sizeof(*w) + n + mn);
    if (!w) return 0;
    w->file = f;
    w->offset = at;
    w->mark_at = mark_at;
    w->bytes = n;
    w->marks = mn;
    memcpy(w->data, data, n);
    if (mn) memcpy(w->data + n, mark, mn);
    InterlockedIncrement(&f->refs);
    InterlockedExchangeAdd(&f->waiting, (LONG)(n + mn));
    if (enqueue(w)) return 1;
    InterlockedExchangeAdd(&f->waiting, -(LONG)(n + mn));
    release_file(f);
    free(w);
    return 0;
}

int32_t bm_disk_state(uint64_t h) {
    File *f = (File *)h;
    return InterlockedCompareExchange(&f->waiting, 0, 0) ? 1 : InterlockedCompareExchange(&f->refused, 0, 0) ? 2 : 0;
}

void bm_disk_close(uint64_t h) { if (h) release_file((File *)h); }

size_t bm_disk_note(const uint8_t *folder, size_t fn, const uint8_t *name, size_t nn, uint8_t *out, size_t cap) {
    wchar_t *dir = directory(folder, fn), *leaf = bm_text(name, nn);
    DWORD result = 0;
    if (dir && folder_ok(dir) && ours(leaf)) {
        wchar_t *path = join(dir, leaf);
        if (path) load_file(path, out, cap, &result, TRUE);
        free(path);
    }
    free(dir);
    free(leaf);
    return result;
}

void bm_disk_note_put(const uint8_t *folder, size_t fn, const uint8_t *name, size_t nn, const uint8_t *data, size_t n) {
    if (!n || n > SEALED_LIMIT) return;
    Work *w = calloc(1, sizeof(*w) + n);
    if (!w) return;
    w->folder = directory(folder, fn);
    w->name = bm_text(name, nn);
    w->bytes = n;
    memcpy(w->data, data, n);
    if (w->folder && ours(w->name) && enqueue(w)) return;
    free(w->folder);
    free(w->name);
    free(w);
}

uint64_t bm_disk_size(const uint8_t *folder, size_t fn) {
    wchar_t *dir = directory(folder, fn);
    uint64_t n = scan(dir, UINT64_MAX, NULL, 0);
    free(dir);
    return n == UINT64_MAX ? 0 : n;
}

void bm_disk_clear(const uint8_t *folder, size_t fn) {
    Work *w = calloc(1, sizeof(*w));
    if (!w) return;
    w->folder = directory(folder, fn);
    HANDLE done = w->barrier = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (done && w->folder && enqueue(w)) WaitForSingleObject(done, INFINITE);
    else { free(w->folder); free(w); }
    if (done) CloseHandle(done);
}
