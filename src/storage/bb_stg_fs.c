/* C-STORAGE file and OS helpers (interim seam).
 *
 * Why this exists: at contract v1.0.0 the shared filesystem/RNG functions in bbf_platform.h / bbf_crypto.h are
 * BBF_E_NOT_IMPLEMENTED until A1 lands. Storage needs real UTF-8 path I/O, fsync'd atomic writes and an OS CSPRNG now,
 * so this file provides storage-private equivalents (static, prefixed bb_stg_). When A1 publishes the platform
 * implementations these become thin forwards; no public symbol duplicates an A-owned one.
 * Windows: UTF-8 -> UTF-16 and W APIs only (Unicode, spaces); paths longer than MAX_PATH get the \\?\ prefix.
 * POSIX: used for cheap local contract checks only (never a Windows PASS). SHA-256 uses A's bbf_sha256_* (FIPS 180-4).
 */
#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bb_stg_internal.h"
#include "bbf/bbf_crypto.h"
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
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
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

int bb_stg_join(char *out, size_t cap, const char *a, const char *b) {
    size_t la, lb;
    int sep;
    if (!out || !cap || !a || !b) return BBF_E_ARG;
    la = strlen(a); lb = strlen(b);
#if defined(_WIN32)
    sep = la && a[la - 1] != '\\' && a[la - 1] != '/';
#else
    sep = la && a[la - 1] != '/';
#endif
    if (la + (size_t)sep + lb + 1 > cap) { out[0] = 0; return BBF_E_ARG; }
    memcpy(out, a, la);
#if defined(_WIN32)
    if (sep) out[la++] = '\\';
#else
    if (sep) out[la++] = '/';
#endif
    memcpy(out + la, b, lb + 1);
    return BBF_OK;
}

int bb_stg_exists(const char *path) {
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

int bb_stg_mkdirs(const char *path) {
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
            if (buf[0] && !bb_stg_exists(buf)) {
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
    return bb_stg_exists(path) == 2 ? BBF_OK : BBF_E_IO;
}

int bb_stg_remove(const char *path) {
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

int bb_stg_rename(const char *src, const char *dst) {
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

int bb_stg_read_file(const char *path, char **data, size_t *len, size_t max_bytes) {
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

static void bb_stg_test_partial_tmp(const char *tmp, const void *data, size_t len);
static volatile int g_fail_writes;   /* tests only: next N atomic writes fail with BBF_E_DISK_FULL */
void bb_stg_test_fail_writes(int n) { g_fail_writes = n; }

/* write <path>.bbtmp, flush to disk, rename over path. On failure the original file is untouched and the temp is
 * removed. "*.bbtmp" files left by a crash are swept by recovery (bb_stg_recover / settings open). */
int bb_stg_write_file_atomic(const char *path, const void *data, size_t len) {
    char tmp[BB_STG_PATH_MAX];
    int rc = BBF_OK;
    if (!path || (!data && len)) return BBF_E_ARG;
    if (strlen(path) + 7 >= sizeof tmp) return BBF_E_ARG;
    snprintf(tmp, sizeof tmp, "%s.bbtmp", path);
    if (g_fail_writes > 0) {   /* controlled disk-full injection: a partial temp is written then discarded, like a real ENOSPC */
        g_fail_writes--;
        bb_stg_test_partial_tmp(tmp, data, len);
        bb_stg_remove(tmp);       /* same cleanup as the real failure path below */
        return BBF_E_DISK_FULL;
    }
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
    if (rc == BBF_OK) rc = bb_stg_rename(tmp, path);
    if (rc != BBF_OK) bb_stg_remove(tmp);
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

int bb_stg_sha256_file(const char *path, char out[65], uint64_t *bytes) {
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

int bb_stg_random(void *buf, size_t n) {
    if (!buf) return BBF_E_ARG;
#if defined(_WIN32)
    return BCryptGenRandom(NULL, (PUCHAR)buf, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0 ? BBF_OK : BBF_E_INTERNAL;
#else
    {
        int fd = open("/dev/urandom", O_RDONLY);
        size_t got = 0;
        if (fd < 0) return BBF_E_INTERNAL;
        while (got < n) {
            ssize_t r = read(fd, (char *)buf + got, n - got);
            if (r <= 0) break;
            got += (size_t)r;
        }
        close(fd);
        return got == n ? BBF_OK : BBF_E_INTERNAL;
    }
#endif
}

int bb_stg_uuid(char out[37]) {
    uint8_t b[16];
    static const char hx[] = "0123456789abcdef";
    int i, k = 0;
    if (!out) return BBF_E_ARG;
    out[0] = 0;
    if (bbf_uuid_v4(out) == BBF_OK && bbf_uuid_is_canonical(out)) return BBF_OK;   /* A's implementation once present */
    if (bb_stg_random(b, sizeof b)) return BBF_E_INTERNAL;
    b[6] = (uint8_t)((b[6] & 0x0f) | 0x40);
    b[8] = (uint8_t)((b[8] & 0x3f) | 0x80);
    for (i = 0; i < 16; i++) {
        if (i == 4 || i == 6 || i == 8 || i == 10) out[k++] = '-';
        out[k++] = hx[b[i] >> 4];
        out[k++] = hx[b[i] & 15];
    }
    out[36] = 0;
    return BBF_OK;
}

int bb_stg_valid_id(const char *s) { return s && bbf_uuid_is_canonical(s); }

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

/* half of the payload lands in <path>.bbtmp, then the "disk is full"; the final file is never touched */
static void bb_stg_test_partial_tmp(const char *tmp, const void *data, size_t len) {
#if defined(_WIN32)
    wchar_t *w = wpath(tmp);
    HANDLE h = w ? CreateFileW(w, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL) : INVALID_HANDLE_VALUE;
    DWORD wr = 0;
    free(w);
    if (h == INVALID_HANDLE_VALUE) return;
    WriteFile(h, data, (DWORD)(len / 2), &wr, NULL);
    CloseHandle(h);
#else
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) return;
    if (write(fd, data, len / 2) < 0) { /* best effort */ }
    close(fd);
#endif
}
