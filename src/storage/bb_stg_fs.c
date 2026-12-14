/* C-STORAGE file and OS helpers: forwards to the shared platform (CR-C-04, INTEGRATION_ENABLEMENT.md).
 *
 * Forwarded (one implementation of UTF-8 -> UTF-16 W APIs, long paths, error mapping and fault injection, owned by A):
 *   join -> bbf_path_join; exists/mkdirs/remove/rename -> bbf_exists/bbf_mkdirs/bbf_remove/bbf_rename;
 *   read -> bbf_read_file (+ C's max_bytes guard); atomic write -> bbf_write_file_atomic (unique "<path>.<pid>-<n>.tmp",
 *   flush, rename, BBF_E_DISK_FULL, crash point fs.atomic.before_rename); sha256 -> bbf_sha256_file (BBF_E_BUSY on a
 *   sharing/lock violation since CR-C-05); random/uuid/id check -> bbf_random_bytes/bbf_uuid_v4/bbf_uuid_is_canonical.
 * CR-C-05 (accepted, contract v1.2.0): the platform helpers take long drive paths themselves, so storage's former
 * "\\?\" long-path shim (lp_*) and its sha256 BUSY re-classification are removed; every forwarded call goes to the
 * platform whatever the path length.
 * Private by the CR-C-04 table (no contract equivalent): stat, list_dir, copy_file, rmdir, the OS workspace lock and
 * the temp-orphan classification. Their UTF-16 conversion (wpath) applies exactly the platform rule (bbf_fs.c
 * wide()): only a drive path whose UTF-16 form reaches 240 units is normalised with GetFullPathNameW and then given
 * the "\\?\" prefix; UNC, device and other rooted forms pass verbatim (and are refused by bbf_path_is_local where a
 * caller requires locality). */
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
#include <sys/file.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <signal.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#if defined(_WIN32)
/* UTF-8 -> UTF-16 for the private W calls, the platform's long-path rule (see the file comment). Owned (free). */
static wchar_t *wpath(const char *p) {
    int n;
    wchar_t *w, *full, *o;
    DWORD need, got;
    size_t fl;
    if (!p) return NULL;
    n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, p, -1, NULL, 0);
    if (n <= 0) return NULL;                         /* invalid UTF-8 is refused, never guessed */
    w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)n);
    if (!w) return NULL;
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, p, -1, w, n) <= 0) { free(w); return NULL; }
    if (wcslen(w) < 240 || w[0] == L'\\' || w[0] == L'/') return w;   /* short, or rooted: verbatim */
    need = GetFullPathNameW(w, 0, NULL, NULL);
    if (need == 0 || need > 32767) return w;
    full = (wchar_t *)malloc(sizeof(wchar_t) * (need + 1));
    if (!full) { free(w); return NULL; }
    got = GetFullPathNameW(w, need + 1, full, NULL);
    if (got == 0 || got > need) { free(full); return w; }
    free(w);
    fl = wcslen(full);
    if (fl < 240 || !(((full[0] | 0x20) >= L'a' && (full[0] | 0x20) <= L'z') && full[1] == L':' && full[2] == L'\\')) return full;
    o = (wchar_t *)malloc(sizeof(wchar_t) * (fl + 5));
    if (!o) { free(full); return NULL; }
    wcscpy(o, L"\\\\?\\");
    wcscat(o, full);
    free(full);
    return o;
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

int bb_stg_copy_file(const char *src, const char *dst) {
    char *d = NULL;
    size_t n = 0;
    int rc = bb_stg_read_file(src, &d, &n, 0);
    if (rc == BBF_OK) rc = bb_stg_write_file_atomic(dst, d, n);
    bbf_free(d);
    return rc;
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
    if (!bbf_exists(path)) return 0;
    {
        uint64_t sz;
        int rc = bb_stg_stat(path, &sz, NULL);   /* private stat: tells a file (BBF_OK) from a directory */
        return rc == BBF_OK ? 1 : 2;
    }
}

int bb_stg_mkdirs(const char *path) { return (!path || !path[0]) ? BBF_E_ARG : bbf_mkdirs(path); }
int bb_stg_remove(const char *path) { return (!path || !path[0]) ? BBF_E_ARG : bbf_remove(path); }
int bb_stg_rename(const char *src, const char *dst) { return (!src || !dst) ? BBF_E_ARG : bbf_rename(src, dst); }

int bb_stg_read_file(const char *path, char **data, size_t *len, size_t max_bytes) {
    uint64_t sz = 0;
    int rc;
    if (data) *data = NULL;
    if (len) *len = 0;
    if (!path || !data) return BBF_E_ARG;
    rc = bb_stg_stat(path, &sz, NULL);            /* C keeps the max_bytes guard before reading (CR-C-04) */
    if (rc) return rc;
    if (max_bytes && sz > max_bytes) return BBF_E_FORMAT;
    rc = bbf_read_file(path, data, len);
    if (rc == BBF_OK && max_bytes && len && *len > max_bytes) { bbf_free(*data); *data = NULL; *len = 0; return BBF_E_FORMAT; }
    return rc;
}

/* Windows: the platform reader (bbf_read_file / bbf_sha256_file) opens without FILE_SHARE_DELETE, so the final
 * MoveFileExW of an atomic write fails (ERROR_ACCESS_DENIED -> BBF_E_BUSY) while another process is reading the same file.
 * Nothing is damaged (the temp is removed, the previous file stays); storage retries a bounded number of times
 * (BB_STG_WRITE_RETRIES x 25 ms, never an unbounded wait) and then reports BBF_E_BUSY. Reported to A (HANDOFF, F-37). */
#define BB_STG_WRITE_RETRIES 20
int bb_stg_write_file_atomic(const char *path, const void *data, size_t len) {
    int rc, i;
    if (!path || (!data && len)) return BBF_E_ARG;
    for (i = 0;; i++) {
        rc = bbf_write_file_atomic(path, data, len);
        if (rc != BBF_E_BUSY || i >= BB_STG_WRITE_RETRIES) return rc;
        bbf_sleep_ms(25);
    }
}

int bb_stg_sha256_file(const char *path, char out[65], uint64_t *bytes) {
    int rc;
    if (out) out[0] = 0;
    if (!path || !out) return BBF_E_ARG;
    rc = bbf_sha256_file(path, out, bytes);   /* CR-C-05: sharing / lock violation -> BBF_E_BUSY in the platform */
    if (rc != BBF_OK) out[0] = 0;
    return rc;
}

/* ---------------------------------------------------------------- temp orphans (F-34)
 * bbf_write_file_atomic writes "<target>.<pid hex>-<n hex>.tmp" (contract v1.2.0, CR-C-05/F-26). A temp file may be
 * removed only when it is certainly an orphan: its writer process no longer exists. Classification of a directory entry
 * `name` in `dir`:
 *   - "<target>.<pid>-<n>.tmp" (both hex, pid != 0): another process -> orphan only when that pid is not running
 *     (Windows: OpenProcess fails with ERROR_INVALID_PARAMETER, or the process has exited; POSIX: kill(pid, 0) == ESRCH).
 *     ACCESS_DENIED / EPERM means a live process we may not inspect: kept. A reused pid keeps the file (safe side).
 *     This process (pid == ours) -> a writer in another thread may be live: kept unless older than BB_STG_ORPHAN_SELF_MS.
 *   - "<target>.tmp" (pre-v1.2.0 platform name) and "<target>.bbtmp" (pre-CR-C-04 storage name): the writer cannot be
 *     identified, so only a file older than BB_STG_ORPHAN_LEGACY_MS is an orphan.
 *   - anything else: not a temp file. */
#define BB_STG_ORPHAN_SELF_MS (60LL * 60 * 1000)
#define BB_STG_ORPHAN_LEGACY_MS (10LL * 60 * 1000)

static int hexrun(const char *s, size_t n, unsigned long *v) {
    size_t i;
    unsigned long x = 0;
    if (n == 0 || n > 16) return 0;
    for (i = 0; i < n; i++) {
        char c = s[i];
        int d = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : -1;
        if (d < 0) return 0;
        x = x * 16 + (unsigned long)d;
    }
    *v = x;
    return 1;
}

int bb_stg_tmp_parse(const char *name, size_t *target_len, unsigned long *pid) {
    size_t l = name ? strlen(name) : 0, i, dash = 0, dot = 0;
    if (pid) *pid = 0;
    if (l > 6 && !strcmp(name + l - 6, ".bbtmp")) { if (target_len) *target_len = l - 6; return 2; }
    if (l < 5 || strcmp(name + l - 4, ".tmp") != 0) return 0;
    /* "<target>.<pid>-<n>.tmp": find the last '.' before ".tmp" and a '-' after it */
    for (i = l - 4; i > 0; i--) if (name[i - 1] == '.') { dot = i - 1; break; }
    if (dot > 0) {
        for (i = dot + 1; i < l - 4; i++) if (name[i] == '-') { dash = i; break; }
        if (dash) {
            unsigned long p = 0, n = 0;
            if (hexrun(name + dot + 1, dash - dot - 1, &p) && hexrun(name + dash + 1, l - 4 - dash - 1, &n) && p != 0) {
                if (target_len) *target_len = dot;
                if (pid) *pid = p;
                return 1;
            }
        }
    }
    if (target_len) *target_len = l - 4;   /* "<target>.tmp" (legacy platform name) */
    return 2;
}

static int pid_running(unsigned long pid) {
#if defined(_WIN32)
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
    DWORD code = 0;
    if (!h) return GetLastError() == ERROR_INVALID_PARAMETER ? 0 : 1;   /* access denied etc.: assume alive */
    if (GetExitCodeProcess(h, &code) && code != STILL_ACTIVE) { CloseHandle(h); return 0; }
    CloseHandle(h);
    return 1;
#else
    if (pid > 0x7fffffffUL) return 0;
    if (kill((pid_t)pid, 0) == 0) return 1;
    return errno == ESRCH ? 0 : 1;
#endif
}

unsigned long bb_stg_self_pid(void) {
#if defined(_WIN32)
    return (unsigned long)GetCurrentProcessId();
#else
    return (unsigned long)getpid();
#endif
}

int bb_stg_tmp_orphan(const char *dir, const char *name, const char *only_target) {
    size_t tl = 0;
    unsigned long pid = 0;
    int kind = bb_stg_tmp_parse(name, &tl, &pid);
    char p[BB_STG_PATH_MAX];
    int64_t mt = 0;
    if (!kind || tl == 0) return 0;
    if (only_target && (strlen(only_target) != tl || strncmp(name, only_target, tl) != 0)) return 0;
    if (bb_stg_join(p, sizeof p, dir, name) || bb_stg_stat(p, NULL, &mt) != BBF_OK) return 0;
    if (kind == 1 && pid != bb_stg_self_pid()) return !pid_running(pid);
    return bbf_unix_ms() - mt > (kind == 1 ? BB_STG_ORPHAN_SELF_MS : BB_STG_ORPHAN_LEGACY_MS);
}

int bb_stg_random(void *buf, size_t n) { return bbf_random_bytes(buf, n); }
#if defined(BB_STG_TEST_HOOKS)
/* tests only: the next generated ids are taken from this queue (contract fixtures use fixed ids) */
static char g_forced_ids[16][37];
static int g_forced_n;
void bb_stg_test_force_uuid(const char *id) {
    if (!id) { g_forced_n = 0; return; }
    if (g_forced_n < 16 && bbf_uuid_is_canonical(id)) bbf_strlcpy(g_forced_ids[g_forced_n++], id, 37);
}
#endif
int bb_stg_uuid(char out[37]) {
    int rc;
    if (!out) return BBF_E_ARG;
#if defined(BB_STG_TEST_HOOKS)
    if (g_forced_n > 0) {
        int i;
        bbf_strlcpy(out, g_forced_ids[0], 37);
        for (i = 1; i < g_forced_n; i++) memcpy(g_forced_ids[i - 1], g_forced_ids[i], 37);
        g_forced_n--;
        return BBF_OK;
    }
#endif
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
    return bb_stg_lock_named(ws_dir, BB_STG_LOCK_NAME, exclusive, out);
}

int bb_stg_lock_named(const char *dir, const char *lock_name, int exclusive, bb_stg_lock *out) {
    char p[BB_STG_PATH_MAX];
    if (!out) return BBF_E_ARG;
    out->held = 0;
    if (!dir || !lock_name || bb_stg_join(p, sizeof p, dir, lock_name)) return BBF_E_ARG;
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
