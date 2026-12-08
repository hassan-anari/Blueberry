/* C-STORAGE file and OS helpers: forwards to the shared platform (CR-C-04, INTEGRATION_ENABLEMENT.md).
 *
 * Forwarded (one implementation of UTF-8 -> UTF-16 W APIs, error mapping and fault injection, owned by A):
 *   join -> bbf_path_join; exists/mkdirs/remove/rename -> bbf_exists/bbf_mkdirs/bbf_remove/bbf_rename;
 *   read -> bbf_read_file (+ C's max_bytes guard); atomic write -> bbf_write_file_atomic ("<path>.tmp", flush, rename,
 *   BBF_E_DISK_FULL, crash point fs.atomic.before_rename); sha256 -> bbf_sha256_file; random/uuid/id check ->
 *   bbf_random_bytes/bbf_uuid_v4/bbf_uuid_is_canonical; disk-full injection -> bbf_fault_set (BBF_FAULT_INJECTION).
 * Private by the CR-C-04 table (no contract equivalent): stat, list_dir, copy_file, rmdir.
 * Long-path shim (CR-C-05, A): the platform helpers pass paths to Win32 without the \\?\ prefix and bbf_mkdirs uses
 * a 1024-byte buffer, so a path at or beyond MAX_PATH fails there. For a Windows drive path of >= BB_STG_LONG bytes
 * only, storage uses its own \\?\-prefixed W API calls below (same semantics, same error mapping). Every shorter path,
 * and every path on POSIX, goes to the platform. The shim is removed when A's helpers accept long paths. */
#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bb_stg_internal.h"
#include "bbf/bbf_crypto.h"
#if defined(__GNUC__)
#define BB_STG_LP static __attribute__((unused))
#else
#define BB_STG_LP static
#endif
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>
#else
#include <dirent.h>
#include <errno.h>
#include <sys/file.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#define BB_STG_LONG 240   /* UTF-8 bytes; >= the UTF-16 length, so every path the platform cannot take lands here */
#if defined(_WIN32)
static int is_long(const char *p) {
    return p && strlen(p) >= BB_STG_LONG && p[0] && p[1] == ':' && (p[2] == '\\' || p[2] == '/');
}
#else
#define is_long(p) 0
#endif

#if defined(_WIN32)
/* UTF-8 -> UTF-16 with \\?\ prefix for absolute drive paths that would exceed MAX_PATH. Owned (free). */
static wchar_t *wpath(const char *p) {
    int n, extra = 0, i;
    wchar_t *w;
    size_t len;
    if (!p) return NULL;
    len = strlen(p);
    if (len >= 200 && ((p[0] && p[1] == ':' && (p[2] == '\\' || p[2] == '/')))) extra = 4;
    n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, p, -1, NULL, 0);
    if (n <= 0) return NULL;
    w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)(n + extra));
    if (!w) return NULL;
    if (extra) { w[0] = L'\\'; w[1] = L'\\'; w[2] = L'?'; w[3] = L'\\'; }
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, p, -1, w + extra, n);
    if (extra) for (i = extra; w[i]; i++) if (w[i] == L'/') w[i] = L'\\';   /* \\?\ disables / translation */
    return w;
}
static int werr(DWORD e) {
    if (e == ERROR_DISK_FULL || e == ERROR_HANDLE_DISK_FULL) return BBF_E_DISK_FULL;
    if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) return BBF_E_NOT_FOUND;
    if (e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION) return BBF_E_BUSY;
    return BBF_E_IO;
}
#else
static int perr(int e) {
    if (e == ENOSPC || e == EDQUOT) return BBF_E_DISK_FULL;
    if (e == ENOENT || e == ENOTDIR) return BBF_E_NOT_FOUND;
    if (e == EBUSY) return BBF_E_BUSY;
    return BBF_E_IO;
}
#endif

BB_STG_LP int lp_exists(const char *path) {
#if defined(_WIN32)
    wchar_t *w = wpath(path);
    DWORD a;
    if (!w) return 0;
    a = GetFileAttributesW(w);
    free(w);
    if (a == INVALID_FILE_ATTRIBUTES) return 0;
    return (a & FILE_ATTRIBUTE_DIRECTORY) ? 2 : 1;
#else
    struct stat st;
    if (!path || stat(path, &st) != 0) return 0;
    return S_ISDIR(st.st_mode) ? 2 : 1;
#endif
}

BB_STG_LP int lp_mkdirs(const char *path) {
    char buf[BB_STG_PATH_MAX];
    size_t i, n;
    if (!path || !path[0]) return BBF_E_ARG;
    n = strlen(path);
    if (n >= sizeof buf) return BBF_E_ARG;
    memcpy(buf, path, n + 1);
    for (i = 1; i <= n; i++) {
        if (buf[i] == '/' || buf[i] == '\\' || buf[i] == 0) {
            char c = buf[i];
            if (i == 2 && buf[1] == ':') continue;     /* "C:" drive */
            buf[i] = 0;
            if (buf[0] && !lp_exists(buf)) {
#if defined(_WIN32)
                wchar_t *w = wpath(buf);
                BOOL ok = w ? CreateDirectoryW(w, NULL) : FALSE;
                DWORD e = GetLastError();
                free(w);
                if (!ok && e != ERROR_ALREADY_EXISTS) return werr(e);
#else
                if (mkdir(buf, 0700) != 0 && errno != EEXIST) return perr(errno);
#endif
            }
            buf[i] = c;
        }
    }
    return lp_exists(path) == 2 ? BBF_OK : BBF_E_IO;
}

BB_STG_LP int lp_remove(const char *path) {
#if defined(_WIN32)
    wchar_t *w = wpath(path);
    BOOL ok;
    DWORD e;
    if (!w) return BBF_E_ARG;
    ok = DeleteFileW(w);
    e = GetLastError();
    free(w);
    return ok ? BBF_OK : werr(e);
#else
    if (!path) return BBF_E_ARG;
    return unlink(path) == 0 ? BBF_OK : perr(errno);
#endif
}

BB_STG_LP int lp_rename(const char *src, const char *dst) {
#if defined(_WIN32)
    wchar_t *a = wpath(src), *b = wpath(dst);
    BOOL ok = (a && b) ? MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) : FALSE;
    DWORD e = GetLastError();
    free(a); free(b);
    return ok ? BBF_OK : werr(e);
#else
    if (!src || !dst) return BBF_E_ARG;
    return rename(src, dst) == 0 ? BBF_OK : perr(errno);
#endif
}

int bb_stg_stat(const char *path, uint64_t *size, int64_t *mtime_ms) {
#if defined(_WIN32)
    WIN32_FILE_ATTRIBUTE_DATA d;
    wchar_t *w = wpath(path);
    BOOL ok;
    DWORD e;
    if (!w) return BBF_E_ARG;
    ok = GetFileAttributesExW(w, GetFileExInfoStandard, &d);
    e = GetLastError();
    free(w);
    if (!ok) return werr(e);
    if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return BBF_E_NOT_FOUND;
    if (size) *size = ((uint64_t)d.nFileSizeHigh << 32) | d.nFileSizeLow;
    if (mtime_ms) {
        uint64_t t = ((uint64_t)d.ftLastWriteTime.dwHighDateTime << 32) | d.ftLastWriteTime.dwLowDateTime;
        *mtime_ms = (int64_t)(t / 10000ULL) - 11644473600000LL;
    }
    return BBF_OK;
#else
    struct stat st;
    if (!path) return BBF_E_ARG;
    if (stat(path, &st) != 0) return perr(errno);
    if (S_ISDIR(st.st_mode)) return BBF_E_NOT_FOUND;
    if (size) *size = (uint64_t)st.st_size;
    if (mtime_ms) *mtime_ms = (int64_t)st.st_mtim.tv_sec * 1000 + st.st_mtim.tv_nsec / 1000000;
    return BBF_OK;
#endif
}

BB_STG_LP int lp_read_file(const char *path, char **data, size_t *len, size_t max_bytes) {
    uint64_t sz = 0;
    char *buf;
    size_t got = 0;
    int rc;
    if (data) *data = NULL;
    if (len) *len = 0;
    if (!path || !data) return BBF_E_ARG;
    rc = bb_stg_stat(path, &sz, NULL);
    if (rc) return rc;
    if (max_bytes && sz > max_bytes) return BBF_E_FORMAT;
    buf = (char *)bbf_alloc((size_t)sz + 1);
    if (!buf) return BBF_E_INTERNAL;
#if defined(_WIN32)
    {
        wchar_t *w = wpath(path);
        HANDLE h = w ? CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                                   FILE_ATTRIBUTE_NORMAL, NULL) : INVALID_HANDLE_VALUE;
        free(w);
        if (h == INVALID_HANDLE_VALUE) { bbf_free(buf); return werr(GetLastError()); }
        while (got < (size_t)sz) {
            DWORD r = 0;
            if (!ReadFile(h, buf + got, (DWORD)((size_t)sz - got > 1u << 30 ? 1u << 30 : (size_t)sz - got), &r, NULL) || r == 0) break;
            got += r;
        }
        CloseHandle(h);
    }
#else
    {
        int fd = open(path, O_RDONLY);
        if (fd < 0) { bbf_free(buf); return perr(errno); }
        while (got < (size_t)sz) {
            ssize_t r = read(fd, buf + got, (size_t)sz - got);
            if (r <= 0) break;
            got += (size_t)r;
        }
        close(fd);
    }
#endif
    buf[got] = 0;
    *data = buf;
    if (len) *len = got;
    return got == (size_t)sz ? BBF_OK : BBF_E_IO;
}

/* long paths only: write <path>.tmp, flush to disk, rename over path (same contract as bbf_write_file_atomic). */
BB_STG_LP int lp_write_file_atomic(const char *path, const void *data, size_t len) {
    char tmp[BB_STG_PATH_MAX];
    int rc = BBF_OK;
    if (!path || (!data && len)) return BBF_E_ARG;
    if (strlen(path) + 7 >= sizeof tmp) return BBF_E_ARG;
    snprintf(tmp, sizeof tmp, "%s.tmp", path);   /* same temp name as bbf_write_file_atomic */
#if defined(_WIN32)
    {
        wchar_t *w = wpath(tmp);
        HANDLE h = w ? CreateFileW(w, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL) : INVALID_HANDLE_VALUE;
        size_t off = 0;
        free(w);
        if (h == INVALID_HANDLE_VALUE) return werr(GetLastError());
        while (off < len && rc == BBF_OK) {
            DWORD wr = 0;
            DWORD chunk = (DWORD)(len - off > (1u << 30) ? (1u << 30) : len - off);
            if (!WriteFile(h, (const char *)data + off, chunk, &wr, NULL) || wr == 0) rc = werr(GetLastError());
            off += wr;
        }
        if (rc == BBF_OK && !FlushFileBuffers(h)) rc = werr(GetLastError());
        CloseHandle(h);
    }
#else
    {
        int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        size_t off = 0;
        if (fd < 0) return perr(errno);
        while (off < len && rc == BBF_OK) {
            ssize_t wr = write(fd, (const char *)data + off, len - off);
            if (wr <= 0) rc = perr(errno);
            else off += (size_t)wr;
        }
        if (rc == BBF_OK && fsync(fd) != 0) rc = perr(errno);
        close(fd);
    }
#endif
    if (rc == BBF_OK) { bbf_crash_point("fs.atomic.before_rename"); rc = lp_rename(tmp, path); }
    if (rc != BBF_OK) lp_remove(tmp);
    return rc;
}

int bb_stg_copy_file(const char *src, const char *dst) {
    char *d = NULL;
    size_t n = 0;
    int rc = bb_stg_read_file(src, &d, &n, 0);
    if (rc == BBF_OK) rc = bb_stg_write_file_atomic(dst, d, n);
    bbf_free(d);
    return rc;
}

BB_STG_LP int lp_sha256_file(const char *path, char out[65], uint64_t *bytes) {
    bbf_sha256_ctx c;
    uint8_t dig[32];
    static const char hx[] = "0123456789abcdef";
    uint64_t total = 0;
    int i, rc = BBF_OK;
    char *buf;
    if (out) out[0] = 0;
    if (!path || !out) return BBF_E_ARG;
    buf = (char *)bbf_alloc(1 << 16);
    if (!buf) return BBF_E_INTERNAL;
    bbf_sha256_init(&c);
#if defined(_WIN32)
    {
        wchar_t *w = wpath(path);
        HANDLE h = w ? CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                                   FILE_FLAG_SEQUENTIAL_SCAN, NULL) : INVALID_HANDLE_VALUE;
        free(w);
        if (h == INVALID_HANDLE_VALUE) rc = werr(GetLastError());
        else {
            for (;;) {
                DWORD r = 0;
                if (!ReadFile(h, buf, 1 << 16, &r, NULL)) { rc = BBF_E_IO; break; }
                if (r == 0) break;
                bbf_sha256_update(&c, buf, r);
                total += r;
            }
            CloseHandle(h);
        }
    }
#else
    {
        int fd = open(path, O_RDONLY);
        if (fd < 0) rc = perr(errno);
        else {
            for (;;) {
                ssize_t r = read(fd, buf, 1 << 16);
                if (r < 0) { rc = BBF_E_IO; break; }
                if (r == 0) break;
                bbf_sha256_update(&c, buf, (size_t)r);
                total += (uint64_t)r;
            }
            close(fd);
        }
    }
#endif
    bbf_free(buf);
    if (rc) return rc;
    bbf_sha256_final(&c, dig);
    for (i = 0; i < 32; i++) { out[2 * i] = hx[dig[i] >> 4]; out[2 * i + 1] = hx[dig[i] & 15]; }
    out[64] = 0;
    if (bytes) *bytes = total;
    return BBF_OK;
}

int bb_stg_list_dir(const char *dir, bb_stg_dir_cb cb, void *user) {
#if defined(_WIN32)
    char pat[BB_STG_PATH_MAX];
    wchar_t *w;
    WIN32_FIND_DATAW fd;
    HANDLE h;
    if (!dir || !cb) return BBF_E_ARG;
    if (bb_stg_join(pat, sizeof pat, dir, "*")) return BBF_E_ARG;
    w = wpath(pat);
    if (!w) return BBF_E_ARG;
    h = FindFirstFileW(w, &fd);
    free(w);
    if (h == INVALID_HANDLE_VALUE) return werr(GetLastError());
    do {
        char name[780];
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        if (WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, (int)sizeof name, NULL, NULL) <= 0) continue;
        cb(name, (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? 1 : 0, user);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return BBF_OK;
#else
    DIR *d;
    struct dirent *e;
    if (!dir || !cb) return BBF_E_ARG;
    d = opendir(dir);
    if (!d) return perr(errno);
    while ((e = readdir(d)) != NULL) {
        char p[BB_STG_PATH_MAX];
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (bb_stg_join(p, sizeof p, dir, e->d_name)) continue;
        cb(e->d_name, bb_stg_exists(p) == 2, user);
    }
    closedir(d);
    return BBF_OK;
#endif
}

int bb_stg_rmdir(const char *path) {
#if defined(_WIN32)
    wchar_t *w = wpath(path);
    BOOL ok;
    DWORD e;
    if (!w) return BBF_E_ARG;
    ok = RemoveDirectoryW(w);
    e = GetLastError();
    free(w);
    return ok ? BBF_OK : werr(e);
#else
    if (!path) return BBF_E_ARG;
    return rmdir(path) == 0 ? BBF_OK : perr(errno);
#endif
}


/* ---------------------------------------------------------------- forwards (CR-C-04) */
int bb_stg_join(char *out, size_t cap, const char *a, const char *b) { return bbf_path_join(out, cap, a, b); }

int bb_stg_exists(const char *path) {
    if (!path || !path[0]) return 0;
    if (is_long(path)) return lp_exists(path);
    if (!bbf_exists(path)) return 0;
    {
        uint64_t sz;
        int rc = bb_stg_stat(path, &sz, NULL);   /* private stat: tells a file (BBF_OK) from a directory */
        return rc == BBF_OK ? 1 : 2;
    }
}

int bb_stg_mkdirs(const char *path) {
    if (!path || !path[0]) return BBF_E_ARG;
    return is_long(path) ? lp_mkdirs(path) : bbf_mkdirs(path);
}

int bb_stg_remove(const char *path) {
    if (!path || !path[0]) return BBF_E_ARG;
    return is_long(path) ? lp_remove(path) : bbf_remove(path);
}

int bb_stg_rename(const char *src, const char *dst) {
    if (!src || !dst) return BBF_E_ARG;
    return (is_long(src) || is_long(dst)) ? lp_rename(src, dst) : bbf_rename(src, dst);
}

int bb_stg_read_file(const char *path, char **data, size_t *len, size_t max_bytes) {
    uint64_t sz = 0;
    int rc;
    if (data) *data = NULL;
    if (len) *len = 0;
    if (!path || !data) return BBF_E_ARG;
    if (is_long(path)) return lp_read_file(path, data, len, max_bytes);
    rc = bb_stg_stat(path, &sz, NULL);            /* C keeps the max_bytes guard before reading (CR-C-04) */
    if (rc) return rc;
    if (max_bytes && sz > max_bytes) return BBF_E_FORMAT;
    rc = bbf_read_file(path, data, len);
    if (rc == BBF_OK && max_bytes && len && *len > max_bytes) { bbf_free(*data); *data = NULL; *len = 0; return BBF_E_FORMAT; }
    return rc;
}

int bb_stg_write_file_atomic(const char *path, const void *data, size_t len) {
    if (!path || (!data && len)) return BBF_E_ARG;
    return is_long(path) ? lp_write_file_atomic(path, data, len) : bbf_write_file_atomic(path, data, len);
}

int bb_stg_sha256_file(const char *path, char out[65], uint64_t *bytes) {
    if (out) out[0] = 0;
    if (!path || !out) return BBF_E_ARG;
    if (is_long(path)) return lp_sha256_file(path, out, bytes);
    {
        int rc = bbf_sha256_file(path, out, bytes);
#if defined(_WIN32)
        /* CR-C-05 finding: bbf_sha256_file reports every open failure as BBF_E_IO. Storage must tell a sharing violation
         * (BBF_E_BUSY: retry later, nothing is wrong with the file) from a real I/O error, so on BBF_E_IO it re-opens
         * the file once, read-only with full sharing, and maps the Win32 error. Removed when A maps it. */
        if (rc == BBF_E_IO) {
            wchar_t *w = wpath(path);
            HANDLE h = w ? CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                                       FILE_ATTRIBUTE_NORMAL, NULL) : INVALID_HANDLE_VALUE;
            DWORD e = GetLastError();
            free(w);
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
            else rc = werr(e);
            if (rc != BBF_OK && out) out[0] = 0;
        }
#endif
        return rc;
    }
}

int bb_stg_random(void *buf, size_t n) { return bbf_random_bytes(buf, n); }
int bb_stg_uuid(char out[37]) {
    int rc;
    if (!out) return BBF_E_ARG;
    rc = bbf_uuid_v4(out);
    return (rc == BBF_OK && bbf_uuid_is_canonical(out)) ? BBF_OK : (rc ? rc : BBF_E_INTERNAL);
}
int bb_stg_valid_id(const char *s) { return s && bbf_uuid_is_canonical(s); }

/* ---------------------------------------------------------------- workspace lock (F-18.3, cross-process exclusion)
 * <workspace dir>/workspace.lock, never deleted. Every bbf_store_open holds a SHARED lock for the life of the handle;
 * restore/downgrade take it EXCLUSIVELY. Both never wait: a lock that is not immediately available is BBF_E_BUSY.
 * Windows: LockFileEx on byte 0 (LOCKFILE_FAIL_IMMEDIATELY), per handle, so two handles in one process also exclude
 * each other. POSIX: flock(LOCK_NB), per open file description (same property). The OS drops the lock when the
 * holding process ends, however it ends. */
#define BB_STG_LOCK_NAME "workspace.lock"
int bb_stg_lock_acquire(const char *ws_dir, int exclusive, bb_stg_lock *out) {
    char p[BB_STG_PATH_MAX];
    if (!out) return BBF_E_ARG;
    out->held = 0;
    if (!ws_dir || bb_stg_join(p, sizeof p, ws_dir, BB_STG_LOCK_NAME)) return BBF_E_ARG;
#if defined(_WIN32)
    {
        wchar_t *w = wpath(p);
        HANDLE h;
        OVERLAPPED ov;
        DWORD e;
        if (!w) return BBF_E_ARG;
        h = CreateFileW(w, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        e = GetLastError();
        free(w);
        if (h == INVALID_HANDLE_VALUE) return werr(e);
        memset(&ov, 0, sizeof ov);
        if (!LockFileEx(h, LOCKFILE_FAIL_IMMEDIATELY | (exclusive ? LOCKFILE_EXCLUSIVE_LOCK : 0), 0, 1, 0, &ov)) {
            e = GetLastError();
            CloseHandle(h);
            return (e == ERROR_LOCK_VIOLATION || e == ERROR_IO_PENDING || e == ERROR_SHARING_VIOLATION) ? BBF_E_BUSY : werr(e);
        }
        out->h = (intptr_t)h;
    }
#else
    {
        int fd = open(p, O_RDWR | O_CREAT, 0600);
        if (fd < 0) return perr(errno);
        if (flock(fd, (exclusive ? LOCK_EX : LOCK_SH) | LOCK_NB) != 0) {
            int e = errno;
            close(fd);
            return e == EWOULDBLOCK ? BBF_E_BUSY : perr(e);
        }
        out->h = (intptr_t)fd;
    }
#endif
    out->held = 1;
    return BBF_OK;
}

void bb_stg_lock_release(bb_stg_lock *l) {
    if (!l || !l->held) return;
#if defined(_WIN32)
    {
        OVERLAPPED ov;
        memset(&ov, 0, sizeof ov);
        UnlockFileEx((HANDLE)l->h, 0, 1, 0, &ov);
        CloseHandle((HANDLE)l->h);
    }
#else
    flock((int)l->h, LOCK_UN);
    close((int)l->h);
#endif
    l->held = 0;
}
