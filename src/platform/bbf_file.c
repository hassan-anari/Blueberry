/* Bounded streaming file access + link detection (PH02-CR-002 D-02). Owner: A-CORE.
 * Win32: CreateFileW with FILE_FLAG_OPEN_REPARSE_POINT (the final component is never followed), attribute + file-type
 * checks on the opened handle, CREATE_NEW for exclusive creation. POSIX: O_NOFOLLOW | O_CLOEXEC, fstat regular-file
 * check. Every path first passes bbf_path_is_local (no network, no NT namespace, no network-targeted links). */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#include "bbf/bbf_file.h"
#include "bbf/bbf_platform.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif
#endif

struct bbf_file {
#if defined(_WIN32)
    HANDLE h;
#else
    int fd;
#endif
    int mode;
    uint64_t size, max_bytes;
};

#if defined(_WIN32)
static wchar_t *fwide8(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    wchar_t *w;
    if (n <= 0) return NULL;
    w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)n);
    if (w && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n) <= 0) { free(w); w = NULL; }
    return w;
}
static int fmap(DWORD e) {
    switch (e) {
    case ERROR_FILE_NOT_FOUND: case ERROR_PATH_NOT_FOUND: return BBF_E_NOT_FOUND;
    case ERROR_FILE_EXISTS: case ERROR_ALREADY_EXISTS: return BBF_E_CONFLICT;
    case ERROR_DISK_FULL: case ERROR_HANDLE_DISK_FULL: return BBF_E_DISK_FULL;
    case ERROR_SHARING_VIOLATION: case ERROR_LOCK_VIOLATION: return BBF_E_BUSY;
    case ERROR_ACCESS_DENIED: return BBF_E_FORBIDDEN;
    default: return BBF_E_IO;
    }
}
#else
static int fmap(int e) {
    switch (e) {
    case ENOENT: case ENOTDIR: return BBF_E_NOT_FOUND;
    case EEXIST: return BBF_E_CONFLICT;
    case ENOSPC: return BBF_E_DISK_FULL;
    case ELOOP: case EACCES: case EPERM: return BBF_E_FORBIDDEN;
    default: return BBF_E_IO;
    }
}
#endif

int bbf_path_is_link(const char *path) {
    if (!path || !*path) return BBF_E_ARG;
#if defined(_WIN32)
    {
        wchar_t *w = fwide8(path);
        DWORD a;
        if (!w) return BBF_E_ARG;
        a = GetFileAttributesW(w);
        if (a == INVALID_FILE_ATTRIBUTES) {
            DWORD e = GetLastError();
            free(w);
            return (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) ? BBF_E_NOT_FOUND : BBF_E_IO;
        }
        free(w);
        return (a & FILE_ATTRIBUTE_REPARSE_POINT) ? 1 : 0;
    }
#else
    {
        struct stat st;
        if (lstat(path, &st) != 0) return errno == ENOENT || errno == ENOTDIR ? BBF_E_NOT_FOUND : BBF_E_IO;
        return S_ISLNK(st.st_mode) ? 1 : 0;
    }
#endif
}

int bbf_file_open(const char *path, int mode, uint64_t max_bytes, bbf_file **out, bbf_error *err) {
    bbf_file *f;
    int rc;
    if (out) *out = NULL;
    if (!path || !*path || !out) return bbf_err(err, BBF_E_ARG, "file", "NULL path or out");
    if (mode < BBF_FILE_READ || mode > BBF_FILE_TRUNCATE) return bbf_err(err, BBF_E_ARG, "file", "unknown mode %d", mode);
    if (mode != BBF_FILE_READ && max_bytes == 0) return bbf_err(err, BBF_E_ARG, "file", "writers must state max_bytes");
    if ((rc = bbf_path_is_local(path, err)) != BBF_OK) return rc;
    f = (bbf_file *)calloc(1, sizeof *f);
    if (!f) return bbf_err(err, BBF_E_INTERNAL, "file", "out of memory");
    f->mode = mode;
    f->max_bytes = max_bytes;
#if defined(_WIN32)
    {
        wchar_t *w = fwide8(path);
        DWORD acc, share, disp, e;
        BY_HANDLE_FILE_INFORMATION bi;
        LARGE_INTEGER sz;
        if (!w) { free(f); return bbf_err(err, BBF_E_ARG, "file", "path is not valid UTF-8"); }
        acc = mode == BBF_FILE_READ ? GENERIC_READ : (GENERIC_READ | GENERIC_WRITE);
        share = mode == BBF_FILE_READ ? FILE_SHARE_READ : FILE_SHARE_READ;
        disp = mode == BBF_FILE_READ ? OPEN_EXISTING : mode == BBF_FILE_CREATE_NEW ? CREATE_NEW : OPEN_ALWAYS;
        f->h = CreateFileW(w, acc, share, NULL, disp, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        e = GetLastError();
        free(w);
        if (f->h == INVALID_HANDLE_VALUE) { free(f); return bbf_err(err, fmap(e), "file", "cannot open %s (%lu)", path, (unsigned long)e); }
        if (GetFileType(f->h) != FILE_TYPE_DISK || !GetFileInformationByHandle(f->h, &bi) ||
            (bi.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE))) {
            CloseHandle(f->h); free(f);
            return bbf_err(err, BBF_E_FORBIDDEN, "file", "%s is a link, reparse point, directory or device: refused", path);
        }
        if (mode == BBF_FILE_TRUNCATE) {
            LARGE_INTEGER z;
            z.QuadPart = 0;
            if (!SetFilePointerEx(f->h, z, NULL, FILE_BEGIN) || !SetEndOfFile(f->h)) {
                e = GetLastError(); CloseHandle(f->h); free(f);
                return bbf_err(err, fmap(e), "file", "cannot truncate %s", path);
            }
        }
        if (!GetFileSizeEx(f->h, &sz)) { e = GetLastError(); CloseHandle(f->h); free(f); return bbf_err(err, fmap(e), "file", "size query failed"); }
        f->size = (uint64_t)sz.QuadPart;
        if (mode == BBF_FILE_APPEND) {
            LARGE_INTEGER z;
            z.QuadPart = 0;
            if (!SetFilePointerEx(f->h, z, NULL, FILE_END)) { e = GetLastError(); CloseHandle(f->h); free(f); return bbf_err(err, fmap(e), "file", "seek failed"); }
        }
    }
#else
    {
        struct stat st;
        int fl = O_NOFOLLOW | O_CLOEXEC;
        fl |= mode == BBF_FILE_READ ? O_RDONLY : O_RDWR;
        if (mode == BBF_FILE_CREATE_NEW) fl |= O_CREAT | O_EXCL;
        if (mode == BBF_FILE_APPEND) fl |= O_CREAT | O_APPEND;
        if (mode == BBF_FILE_TRUNCATE) fl |= O_CREAT;
#ifdef O_NONBLOCK
        if (mode == BBF_FILE_READ) fl |= O_NONBLOCK;   /* a FIFO must not block the open; refused below */
#endif
        f->fd = open(path, fl, 0644);
        if (f->fd < 0) {
            int e = errno;
            free(f);
            return bbf_err(err, fmap(e), "file", "cannot open %s (%d)", path, e);
        }
        if (fstat(f->fd, &st) != 0 || !S_ISREG(st.st_mode)) {
            close(f->fd); free(f);
            return bbf_err(err, BBF_E_FORBIDDEN, "file", "%s is not a regular file: refused", path);
        }
#ifdef O_NONBLOCK
        if (mode == BBF_FILE_READ) fcntl(f->fd, F_SETFL, fcntl(f->fd, F_GETFL) & ~O_NONBLOCK);
#endif
        if (mode == BBF_FILE_TRUNCATE && ftruncate(f->fd, 0) != 0) {
            int e = errno;
            close(f->fd); free(f);
            return bbf_err(err, fmap(e), "file", "cannot truncate %s", path);
        }
        f->size = mode == BBF_FILE_TRUNCATE ? 0 : (uint64_t)st.st_size;
    }
#endif
    if (mode != BBF_FILE_READ && f->size > max_bytes) {
        bbf_file_close(f);
        return bbf_err(err, BBF_E_UNSAFE, "file", "existing file already exceeds max_bytes");
    }
    *out = f;
    bbf_err_clear(err);
    return BBF_OK;
}

int bbf_file_read(bbf_file *f, void *buf, size_t cap, size_t *got, bbf_error *err) {
    if (got) *got = 0;
    if (!f || !buf || !got) return bbf_err(err, BBF_E_ARG, "file", "NULL argument");
    if (cap == 0) return BBF_OK;
#if defined(_WIN32)
    {
        DWORD n = 0, want = cap > 0x40000000u ? 0x40000000u : (DWORD)cap;
        if (!ReadFile(f->h, buf, want, &n, NULL)) return bbf_err(err, fmap(GetLastError()), "file", "read failed");
        *got = n;
    }
#else
    {
        ssize_t n;
        do { n = read(f->fd, buf, cap > 0x40000000u ? 0x40000000u : cap); } while (n < 0 && errno == EINTR);
        if (n < 0) return bbf_err(err, fmap(errno), "file", "read failed");
        *got = (size_t)n;
    }
#endif
    return BBF_OK;
}

int bbf_file_write(bbf_file *f, const void *buf, size_t n, bbf_error *err) {
    const unsigned char *p = (const unsigned char *)buf;
    if (!f || (!buf && n)) return bbf_err(err, BBF_E_ARG, "file", "NULL argument");
    if (f->mode == BBF_FILE_READ) return bbf_err(err, BBF_E_STATE, "file", "opened read-only");
    if ((uint64_t)n > f->max_bytes || f->size > f->max_bytes - (uint64_t)n)
        return bbf_err(err, BBF_E_UNSAFE, "file", "write would exceed the stated bound (%llu bytes)",
                       (unsigned long long)f->max_bytes);
    while (n) {
#if defined(_WIN32)
        DWORD w = 0, want = n > 0x40000000u ? 0x40000000u : (DWORD)n;
        if (!WriteFile(f->h, p, want, &w, NULL) || w == 0) return bbf_err(err, fmap(GetLastError()), "file", "write failed");
#else
        ssize_t w;
        do { w = write(f->fd, p, n > 0x40000000u ? 0x40000000u : n); } while (w < 0 && errno == EINTR);
        if (w <= 0) return bbf_err(err, w < 0 ? fmap(errno) : BBF_E_IO, "file", "write failed");
#endif
        p += (size_t)w;
        n -= (size_t)w;
        f->size += (uint64_t)w;
    }
    return BBF_OK;
}

int bbf_file_size(bbf_file *f, uint64_t *size) {
    if (!f || !size) return BBF_E_ARG;
    *size = f->size;
    return BBF_OK;
}

int bbf_file_flush(bbf_file *f, bbf_error *err) {
    if (!f) return bbf_err(err, BBF_E_ARG, "file", "NULL file");
    if (f->mode == BBF_FILE_READ) return BBF_OK;
#if defined(_WIN32)
    if (!FlushFileBuffers(f->h)) return bbf_err(err, fmap(GetLastError()), "file", "flush failed");
#else
    if (fsync(f->fd) != 0) return bbf_err(err, fmap(errno), "file", "fsync failed");
#endif
    return BBF_OK;
}

int bbf_file_close(bbf_file *f) {
    int rc = BBF_OK;
    if (!f) return BBF_OK;
#if defined(_WIN32)
    if (!CloseHandle(f->h)) rc = BBF_E_IO;
#else
    if (close(f->fd) != 0) rc = BBF_E_IO;
#endif
    free(f);
    return rc;
}
