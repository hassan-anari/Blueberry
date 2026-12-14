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
#include "bbf_platform_internal.h"
#include <errno.h>
#include <stdio.h>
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

#if defined(_WIN32)
/* F-32: the opened object must live on a local volume. GetFinalPathNameByHandleW reports where the handle really points
 * after every link and intermediate component was resolved by the OS: "\\?\UNC\..." (a share) is refused; "\\?\X:\..."
 * needs a local drive type; an object on a volume without a drive letter is checked by its volume GUID root. Any failure
 * to establish this is a refusal (fail closed). */
static wchar_t *final_path(HANDLE h, DWORD flags) {
    DWORD n = GetFinalPathNameByHandleW(h, NULL, 0, flags), m;
    wchar_t *b;
    if (n == 0 || n > 32768) return NULL;
    b = (wchar_t *)malloc(sizeof(wchar_t) * (n + 1));
    if (!b) return NULL;
    m = GetFinalPathNameByHandleW(h, b, n + 1, flags);
    if (m == 0 || m > n) { free(b); return NULL; }
    return b;
}
static int handle_is_local(HANDLE h) {
    wchar_t root[64], *p = final_path(h, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    UINT dt;
    if (!p) {                                              /* no DOS name: a local volume mounted in a folder? */
        p = final_path(h, FILE_NAME_NORMALIZED | VOLUME_NAME_GUID);
        if (!p) return BBF_E_FORBIDDEN;
        if (wcsncmp(p, L"\\\\?\\Volume{", 11) != 0 || wcslen(p) < 49 || p[48] != L'\\') { free(p); return BBF_E_FORBIDDEN; }
        memcpy(root, p, 49 * sizeof(wchar_t));
        root[49] = 0;
    } else {
        if (!_wcsnicmp(p, L"\\\\?\\UNC\\", 8) || wcsncmp(p, L"\\\\?\\", 4) != 0 || wcslen(p) < 7 || p[5] != L':' || p[6] != L'\\') {
            free(p);
            return BBF_E_FORBIDDEN;
        }
        root[0] = p[4]; root[1] = L':'; root[2] = L'\\'; root[3] = 0;
    }
    free(p);
    dt = GetDriveTypeW(root);
    return (dt == DRIVE_REMOTE || dt == DRIVE_UNKNOWN || dt == DRIVE_NO_ROOT_DIR) ? BBF_E_FORBIDDEN : BBF_OK;
}
#endif

int bbf_path_is_link(const char *path) {
    if (!path || !*path) return BBF_E_ARG;
#if defined(_WIN32)
    {
        wchar_t *w = bbf__wpath(path);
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

static int file_open(const char *path, int mode, uint64_t max_bytes, int coop, bbf_file **out, bbf_error *err) {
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
        wchar_t *w = bbf__wpath(path);                    /* CR-C-05: long local paths */
        DWORD acc, share, disp, e;
        BY_HANDLE_FILE_INFORMATION bi;
        LARGE_INTEGER sz;
        int created;
        if (!w) { free(f); return bbf_err(err, BBF_E_ARG, "file", "path is not valid UTF-8"); }
        acc = mode == BBF_FILE_READ ? GENERIC_READ : (GENERIC_READ | GENERIC_WRITE | DELETE);
        share = mode == BBF_FILE_READ ? FILE_SHARE_READ : FILE_SHARE_READ;
        if (coop) share = FILE_SHARE_READ | FILE_SHARE_WRITE;   /* A03/A04: observer (see bbf__file_open_observer) */
        disp = mode == BBF_FILE_READ ? OPEN_EXISTING : mode == BBF_FILE_CREATE_NEW ? CREATE_NEW : OPEN_ALWAYS;
        f->h = CreateFileW(w, acc, share, NULL, disp, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        e = GetLastError();
        free(w);
        if (f->h == INVALID_HANDLE_VALUE) { free(f); return bbf_err(err, fmap(e), "file", "cannot open %s (%lu)", path, (unsigned long)e); }
        created = mode == BBF_FILE_CREATE_NEW || (mode != BBF_FILE_READ && e != ERROR_ALREADY_EXISTS);
        /* every check below runs on the OPENED HANDLE and before any truncation or write */
        if (GetFileType(f->h) != FILE_TYPE_DISK || !GetFileInformationByHandle(f->h, &bi) ||
            (bi.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE))) {
            CloseHandle(f->h); free(f);
            return bbf_err(err, BBF_E_FORBIDDEN, "file", "%s is a link, reparse point, directory or device: refused", path);
        }
        if (mode != BBF_FILE_READ && bi.nNumberOfLinks != 1) {         /* F-26: never write through a hard link */
            CloseHandle(f->h); free(f);
            return bbf_err(err, BBF_E_FORBIDDEN, "file", "%s has %lu hard links: a writer never modifies a shared file",
                           path, (unsigned long)bi.nNumberOfLinks);
        }
        if ((rc = handle_is_local(f->h)) != BBF_OK) {                  /* F-32: post-open locality of the object itself */
            if (created) {
                FILE_DISPOSITION_INFO di;
                di.DeleteFile = TRUE;
                SetFileInformationByHandle(f->h, FileDispositionInfo, &di, sizeof di);
            }
            CloseHandle(f->h); free(f);
            return bbf_err(err, BBF_E_FORBIDDEN, "file", "%s resolved to a non-local volume after opening: refused", path);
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
        if (mode != BBF_FILE_READ && st.st_nlink != 1) {               /* F-26: never write through a hard link */
            close(f->fd); free(f);
            return bbf_err(err, BBF_E_FORBIDDEN, "file", "%s has %lu hard links: a writer never modifies a shared file",
                           path, (unsigned long)st.st_nlink);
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

int bbf_file_open(const char *path, int mode, uint64_t max_bytes, bbf_file **out, bbf_error *err) {
    return file_open(path, mode, max_bytes, 0, out, err);
}

/* PH03 A03/A04 (internal, not public ABI): read-only open for OBSERVERS of a file set other processes' SQLite
 * connections use (bbf_sqlite_peek, the N-13 diagnosis). Windows sharing FILE_SHARE_READ|FILE_SHARE_WRITE, deliberately
 * WITHOUT FILE_SHARE_DELETE:
 *  - WRITE sharing: SQLite (os_win.c winOpen) opens the database and -wal read-write with FILE_SHARE_READ|WRITE. A held
 *    handle that does not share WRITE makes that CreateFile fail with a sharing violation, and winOpen then does NOT
 *    retry: winAccess(READ) reports the existing file readable, the loop breaks and the file is reopened READ-ONLY; the
 *    peer's next write fails SQLITE_READONLY ("attempt to write a readonly database") - QA-D-2.
 *  - no DELETE sharing: with delete sharing, SQLite's DeleteFile of -wal/-shm on its last close succeeds while this
 *    handle is open and leaves the name DELETE-PENDING; a peer's CreateFile of that name then fails ACCESS_DENIED and is
 *    likewise reopened read-only. Without it the delete fails with a sharing violation, which SQLite's winDelete retries
 *    (winRetryIoerr, 25 ms steps), and the handle here lives for microseconds. A failed WAL delete is benign for SQLite.
 * Same link/device/locality refusals as BBF_FILE_READ. POSIX: identical to BBF_FILE_READ (no mandatory sharing). Never
 * used to bind a verified file (R1 keeps BBF_FILE_READ: no write/delete sharing). */
int bbf__file_open_observer(const char *path, bbf_file **out, bbf_error *err) {
    return file_open(path, BBF_FILE_READ, 0, 1, out, err);
}

/* PH03 A04 (internal): size of a regular file by path WITHOUT opening it (no handle, so no sharing interaction with
 * peers at all). Returns 1 with *size, 0 when nothing exists, BBF_E_FORBIDDEN for a link/reparse point/directory/device,
 * another negative status when it cannot be inspected. Used for -shm/-journal, whose contents an observer never reads. */
int bbf__path_size(const char *path, uint64_t *size) {
    if (size) *size = 0;
    if (!path || !*path) return BBF_E_ARG;
#if defined(_WIN32)
    {
        wchar_t *w = bbf__wpath(path);
        WIN32_FILE_ATTRIBUTE_DATA a;
        BOOL ok;
        DWORD e;
        if (!w) return BBF_E_ARG;
        ok = GetFileAttributesExW(w, GetFileExInfoStandard, &a);
        e = GetLastError();
        free(w);
        if (!ok) return (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) ? 0 : fmap(e);
        if (a.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE)) return BBF_E_FORBIDDEN;
        if (size) *size = ((uint64_t)a.nFileSizeHigh << 32) | a.nFileSizeLow;
        return 1;
    }
#else
    {
        struct stat st;
        if (lstat(path, &st) != 0) return (errno == ENOENT || errno == ENOTDIR) ? 0 : fmap(errno);
        if (!S_ISREG(st.st_mode)) return BBF_E_FORBIDDEN;
        if (size) *size = (uint64_t)st.st_size;
        return 1;
    }
#endif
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

/* ------------------------------------------------------------------ advisory cross-process lock (PH03 CR-D1) */
#if !defined(_WIN32)
#include <sys/file.h>
#endif
struct bbf_file_lock {
#if defined(_WIN32)
    HANDLE h;
#else
    int fd;
#endif
};

int bbf_file_lock_acquire(const char *lock_path, int shared, bbf_file_lock **out, bbf_error *err) {
    bbf_file_lock *l;
    if (out) *out = NULL;
    if (!lock_path || !*lock_path || !out) return bbf_err(err, BBF_E_ARG, "file", "lock path and output required");
    {
        int prc = bbf_path_is_local(lock_path, err);
        if (prc != BBF_OK) return prc;
    }
    if (bbf_path_is_link(lock_path) == 1) return bbf_err(err, BBF_E_FORBIDDEN, "file", "lock file is a link (refused)");
    l = (bbf_file_lock *)calloc(1, sizeof *l);
    if (!l) return bbf_err(err, BBF_E_INTERNAL, "file", "out of memory");
#if defined(_WIN32)
    {
        wchar_t *w = bbf__wpath(lock_path);
        OVERLAPPED ov;
        int rc;
        if (!w) { free(l); return bbf_err(err, BBF_E_ARG, "file", "bad lock path"); }
        l->h = CreateFileW(w, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS,   /* O4: no delete sharing */
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        free(w);
        if (l->h == INVALID_HANDLE_VALUE) {
            DWORD e = GetLastError();
            free(l);
            return bbf_err(err, fmap(e), "file", "cannot open lock file (%lu)", (unsigned long)e);
        }
        if ((rc = handle_is_local(l->h)) != BBF_OK) { CloseHandle(l->h); free(l); return bbf_err(err, rc, "file", "lock file is not on a local volume"); }
        memset(&ov, 0, sizeof ov);
        if (!LockFileEx(l->h, LOCKFILE_FAIL_IMMEDIATELY | (shared ? 0 : LOCKFILE_EXCLUSIVE_LOCK), 0, 1, 0, &ov)) {
            DWORD e = GetLastError();
            CloseHandle(l->h);
            free(l);
            return bbf_err(err, BBF_E_BUSY, "file", "lock held elsewhere (%lu)", (unsigned long)e);
        }
    }
#else
    l->fd = open(lock_path, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (l->fd < 0) { int e = errno; free(l); return bbf_err(err, fmap(e), "file", "cannot open lock file (errno %d)", e); }
    if (flock(l->fd, (shared ? LOCK_SH : LOCK_EX) | LOCK_NB) != 0) {
        int e = errno;
        close(l->fd);
        free(l);
        return bbf_err(err, e == EWOULDBLOCK ? BBF_E_BUSY : BBF_E_IO, "file", "lock held elsewhere (errno %d)", e);
    }
#endif
    *out = l;
    bbf_err_clear(err);
    return BBF_OK;
}

void bbf_file_unlock(bbf_file_lock *l) {
    if (!l) return;
#if defined(_WIN32)
    {
        OVERLAPPED ov;
        memset(&ov, 0, sizeof ov);
        UnlockFileEx(l->h, 0, 1, 0, &ov);
        CloseHandle(l->h);
    }
#else
    flock(l->fd, LOCK_UN);
    close(l->fd);
#endif
    free(l);
}

/* ------------------------------------------------------------------ PH03 A03 R1: identity of an opened file */
int bbf_file_identity(bbf_file *f, uint64_t *volume, uint64_t *file_id) {
    if (volume) *volume = 0;
    if (file_id) *file_id = 0;
    if (!f) return BBF_E_ARG;
#if defined(_WIN32)
    {
        BY_HANDLE_FILE_INFORMATION bi;
        if (!GetFileInformationByHandle(f->h, &bi)) return BBF_E_IO;
        if (volume) *volume = bi.dwVolumeSerialNumber;
        if (file_id) *file_id = ((uint64_t)bi.nFileIndexHigh << 32) | bi.nFileIndexLow;
    }
#else
    {
        struct stat st;
        if (fstat(f->fd, &st) != 0) return BBF_E_IO;
        if (volume) *volume = (uint64_t)st.st_dev;
        if (file_id) *file_id = (uint64_t)st.st_ino;
    }
#endif
    return BBF_OK;
}

int bbf_file_rewind(bbf_file *f) {
    if (!f) return BBF_E_ARG;
#if defined(_WIN32)
    {
        LARGE_INTEGER z;
        z.QuadPart = 0;
        return SetFilePointerEx(f->h, z, NULL, FILE_BEGIN) ? BBF_OK : BBF_E_IO;
    }
#else
    return lseek(f->fd, 0, SEEK_SET) == 0 ? BBF_OK : BBF_E_IO;
#endif
}

int bbf_file_seek(bbf_file *f, uint64_t offset) {
    if (!f || offset > (uint64_t)INT64_MAX) return BBF_E_ARG;
#if defined(_WIN32)
    {
        LARGE_INTEGER z;
        z.QuadPart = (LONGLONG)offset;
        return SetFilePointerEx(f->h, z, NULL, FILE_BEGIN) ? BBF_OK : BBF_E_IO;
    }
#else
    return lseek(f->fd, (off_t)offset, SEEK_SET) == (off_t)offset ? BBF_OK : BBF_E_IO;
#endif
}

/* the path a loader must use to load exactly this open file:
 *   Windows: the canonical final path of the handle (every alias, junction and 8.3 name resolved by the OS; "\\?\" of a
 *            drive path stripped). The handle's sharing (FILE_SHARE_READ only) forbids writing, deleting, renaming or
 *            replacing the file - and renaming a directory above it - while it is held, so that path names this file.
 *   Linux:   /proc/self/fd/<n>: the loader maps the held inode itself, whatever happens to the name.
 *   other:   BBF_E_NOT_IMPLEMENTED (fail closed). */
int bbf_file_load_path(bbf_file *f, char *out, size_t cap) {
    if (!f || !out || cap < 32) return BBF_E_ARG;
    out[0] = 0;
#if defined(_WIN32)
    {
        wchar_t *p = final_path(f->h, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
        const wchar_t *q;
        int n;
        if (!p) return BBF_E_IO;
        q = p;
        if (!wcsncmp(p, L"\\\\?\\", 4) && p[5] == L':') q = p + 4;   /* \\?\C:\... -> C:\... (UNC refused at open) */
        n = WideCharToMultiByte(CP_UTF8, 0, q, -1, out, (int)cap, NULL, NULL);
        free(p);
        if (n <= 0) { out[0] = 0; return BBF_E_ARG; }
        return BBF_OK;
    }
#elif defined(__linux__)
    {
        struct stat a, b;
        char p[64];
        snprintf(p, sizeof p, "/proc/self/fd/%d", f->fd);
        if (fstat(f->fd, &a) != 0 || stat(p, &b) != 0 || a.st_ino != b.st_ino || a.st_dev != b.st_dev) return BBF_E_NOT_IMPLEMENTED;
        if (strlen(p) >= cap) return BBF_E_ARG;
        memcpy(out, p, strlen(p) + 1);
        return BBF_OK;
    }
#else
    return BBF_E_NOT_IMPLEMENTED;
#endif
}

/* identity of the file a path names now (opened read-only, never followed at its final component) */
int bbf_path_identity(const char *path, uint64_t *volume, uint64_t *file_id) {
    bbf_file *f = NULL;
    bbf_error e;
    int rc;
#if defined(__linux__)
    if (path && !strncmp(path, "/proc/self/fd/", 14)) {   /* the loader's own name for a held descriptor */
        struct stat st;
        if (stat(path, &st) != 0) return BBF_E_NOT_FOUND;
        if (volume) *volume = (uint64_t)st.st_dev;
        if (file_id) *file_id = (uint64_t)st.st_ino;
        return BBF_OK;
    }
#endif
    if ((rc = bbf_file_open(path, BBF_FILE_READ, 0, &f, &e)) != BBF_OK) return rc;
    rc = bbf_file_identity(f, volume, file_id);
    bbf_file_close(f);
    return rc;
}
