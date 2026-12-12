/* Blueberry setup — directory walk, file copy, self path (PH09-REL-I01). Windows: wide-character APIs only (UTF-8 at
 * the interface, like bbf_fs.c); reparse points (symlinks, junctions) are refused, never followed. */
#if defined(_WIN32)
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <tlhelp32.h>
#include <wctype.h>
#else
#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include "setup.h"
#if defined(__GNUC__) && !defined(__clang__)
/* diagnostic texts (why/detail buffers) are deliberately bounded: a truncated message is acceptable, an overflow is
 * impossible (snprintf). GCC's constant-propagated -Wformat-truncation estimates are not defects here. */
#pragma GCC diagnostic ignored "-Wformat-truncation"
#endif
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
static wchar_t *widen(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    wchar_t *w;
    if (n <= 0) return NULL;
    w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)n);
    if (w && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n) <= 0) { free(w); w = NULL; }
    return w;
}
static int narrow(const wchar_t *w, char *out, size_t cap) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL);
    return n > 0 ? BBF_OK : BBF_E_FORMAT;
}
#endif

static int walk_rec(const char *root, const char *rel, st_walk_fn fn, void *user, int depth, bbf_error *err) {
    int recurse = depth >= 0;
    if (depth < 0) depth = 0;
    char dir[ST_PATH];
    int rc = BBF_OK;
    if (depth > 32) return bbf_err(err, BBF_E_UNSAFE, "setup", "directory nesting too deep");
    if (rel[0]) { if (bbf_path_join(dir, sizeof dir, root, rel) != BBF_OK) return bbf_err(err, BBF_E_ARG, "setup", "path too long"); }
    else bbf_strlcpy(dir, root, sizeof dir);
#if defined(_WIN32)
    {
        char pat[ST_PATH + 4];
        wchar_t *wp;
        WIN32_FIND_DATAW fd;
        HANDLE h;
        snprintf(pat, sizeof pat, "%s\\*", dir);
        wp = widen(pat);
        if (!wp) return bbf_err(err, BBF_E_FORMAT, "setup", "path not UTF-8");
        h = FindFirstFileW(wp, &fd);
        free(wp);
        if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND ? BBF_OK : bbf_err(err, BBF_E_IO, "setup", "cannot list %s", dir);
        do {
            char name[600], child[ST_PATH];
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            if (narrow(fd.cFileName, name, sizeof name) != BBF_OK) { rc = bbf_err(err, BBF_E_FORMAT, "setup", "file name not representable"); break; }
            if (snprintf(child, sizeof child, "%s%s%s", rel, rel[0] ? "/" : "", name) >= (int)sizeof child) { rc = bbf_err(err, BBF_E_ARG, "setup", "path too long"); break; }
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) { rc = bbf_err(err, BBF_E_UNSAFE, "setup", "link/reparse point refused: %s", child); break; }
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if ((rc = fn(user, child, 1, err)) != BBF_OK) break;
                if (recurse && (rc = walk_rec(root, child, fn, user, depth + 1, err)) != BBF_OK) break;
            } else if ((rc = fn(user, child, 0, err)) != BBF_OK) break;
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
#else
    {
        DIR *d = opendir(dir);
        struct dirent *e;
        if (!d) return bbf_err(err, BBF_E_IO, "setup", "cannot list %s", dir);
        while ((e = readdir(d)) != NULL) {
            char child[ST_PATH], full[ST_PATH];
            struct stat st;
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            if (snprintf(child, sizeof child, "%s%s%s", rel, rel[0] ? "/" : "", e->d_name) >= (int)sizeof child ||
                bbf_path_join(full, sizeof full, root, child) != BBF_OK) { rc = bbf_err(err, BBF_E_ARG, "setup", "path too long"); break; }
            if (lstat(full, &st) != 0) { rc = bbf_err(err, BBF_E_IO, "setup", "cannot stat %s", child); break; }
            if (S_ISLNK(st.st_mode)) { rc = bbf_err(err, BBF_E_UNSAFE, "setup", "link refused: %s", child); break; }
            if (S_ISDIR(st.st_mode)) {
                if ((rc = fn(user, child, 1, err)) != BBF_OK) break;
                if (recurse && (rc = walk_rec(root, child, fn, user, depth + 1, err)) != BBF_OK) break;
            } else if (S_ISREG(st.st_mode)) {
                if ((rc = fn(user, child, 0, err)) != BBF_OK) break;
            } else { rc = bbf_err(err, BBF_E_UNSAFE, "setup", "special file refused: %s", child); break; }
        }
        closedir(d);
    }
#endif
    return rc;
}

int st_walk(const char *root, st_walk_fn fn, void *user, bbf_error *err) { return walk_rec(root, "", fn, user, 0, err); }
int st_list(const char *dir, st_walk_fn fn, void *user, bbf_error *err) { return walk_rec(dir, "", fn, user, -1, err); }

int st_copy_file(const char *src, const char *dst, bbf_error *err) {
    char *d = NULL;
    size_t n = 0;
    int rc;
    if ((rc = bbf_read_file(src, &d, &n)) != BBF_OK) return bbf_err(err, rc, "setup", "cannot read %s (%s)", src, bbf_status_name(rc));
    rc = bbf_write_file_atomic(dst, d, n);
    bbf_free(d);
    if (rc != BBF_OK) return bbf_err(err, rc, "setup", "cannot write %s (%s)", dst, bbf_status_name(rc));
#if !defined(_WIN32)
    {   /* local POSIX contract checks only: keep the executable bit */
        struct stat st;
        if (stat(src, &st) == 0 && (st.st_mode & S_IXUSR)) chmod(dst, 0755);
    }
#endif
    return BBF_OK;
}

int st_files_equal(const char *a, const char *b) {
    char *x = NULL, *y = NULL;
    size_t nx = 0, ny = 0;
    int eq;
    if (bbf_read_file(a, &x, &nx) != BBF_OK) return 0;
    if (bbf_read_file(b, &y, &ny) != BBF_OK) { bbf_free(x); return 0; }
    eq = nx == ny && !memcmp(x, y, nx);
    bbf_free(x);
    bbf_free(y);
    return eq;
}

int st_rename_dir(const char *src, const char *dst) {
#if defined(_WIN32)
    return bbf_rename_noreplace(src, dst);   /* MoveFileExW without REPLACE_EXISTING: atomic on one volume */
#else
    if (bbf_exists(dst)) return BBF_E_CONFLICT;
    return bbf_rename(src, dst);
#endif
}

static int count_any(void *user, const char *rel, int is_dir, bbf_error *err) { (void)rel; (void)is_dir; (void)err; (*(int *)user)++; return BBF_E_CONFLICT; }
int st_dir_empty(const char *dir) {
    int n = 0;
    bbf_error e;
    if (!bbf_exists(dir)) return 0;
    memset(&e, 0, sizeof e);
    walk_rec(dir, "", count_any, &n, 0, &e);
    return n == 0;
}

int st_self_path(char *out, size_t cap) {
#if defined(_WIN32)
    wchar_t w[1024];
    DWORD n = GetModuleFileNameW(NULL, w, 1024);
    if (n == 0 || n >= 1024) return BBF_E_IO;
    return narrow(w, out, cap);
#else
    ssize_t n = readlink("/proc/self/exe", out, cap - 1);
    if (n <= 0) return BBF_E_IO;
    out[n] = 0;
    return BBF_OK;
#endif
}

int st_temp_dir(char *out, size_t cap) {
#if defined(_WIN32)
    wchar_t w[600];
    DWORD n = GetTempPathW(600, w);
    if (n == 0 || n >= 600) return BBF_E_IO;
    while (n > 0 && (w[n - 1] == L'\\' || w[n - 1] == L'/')) w[--n] = 0;
    return narrow(w, out, cap);
#else
    const char *t = getenv("TMPDIR");
    bbf_strlcpy(out, t && *t ? t : "/tmp", cap);
    return BBF_OK;
#endif
}

/* In-use fence for uninstall (PH09-REL-I01, made fail-closed in PH09-REL-I02 / N2). Two independent Windows checks,
 * either one is enough to refuse:
 *  1. process scan: any process (other than this one) whose image path lies below the install prefix
 *     (CreateToolhelp32Snapshot + QueryFullProcessImageNameW, compared case-insensitively on long paths);
 *  2. image-section probe: an .exe/.dll below the prefix that cannot be opened for write access while sharing
 *     everything is mapped as a running image (ERROR_SHARING_VIOLATION / ERROR_USER_MAPPED_FILE).
 * Windows 10+ does not keep an open file handle on a running image, so an exclusive read open succeeds and renaming
 * the parent directory succeeds too; neither is a valid fence (CI run 48814758840, S9).
 * Fail-closed (N2): a probe that cannot decide reports "in use" with its reason: the snapshot or the prefix cannot be
 * resolved, the tree cannot be listed completely (link, unreadable directory), an image file cannot be opened for any
 * reason other than "not found", or a process named like a Blueberry binary cannot be queried. A refusal is always
 * recoverable (close the app, retry); a wrong "not in use" could remove a running installation. */
#if defined(_WIN32)
static int ends_with_ci(const char *s, size_t n, const char *suf) {
    size_t m = strlen(suf);
    return n >= m && _stricmp(s + n - m, suf) == 0;
}
#endif
typedef struct iu_ctx { const char *root; int hit; char *why; size_t cap; } iu_ctx;
static int in_use_one(void *user, const char *rel, int is_dir, bbf_error *err) {
    iu_ctx *c = (iu_ctx *)user;
    size_t n = strlen(rel);
    (void)err;
    if (is_dir || n < 4) return BBF_OK;
#if defined(_WIN32)
    if (ends_with_ci(rel, n, ".exe") || ends_with_ci(rel, n, ".dll")) {
        char full[ST_PATH];
        wchar_t *w;
        HANDLE h;
        if (bbf_path_join(full, sizeof full, c->root, rel) != BBF_OK || !(w = widen(full))) {
            c->hit = 1; snprintf(c->why, c->cap, "cannot probe %s (path)", rel); return BBF_E_BUSY;
        }
        h = CreateFileW(w, FILE_WRITE_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                        FILE_ATTRIBUTE_NORMAL, NULL);
        free(w);
        if (h == INVALID_HANDLE_VALUE) {
            DWORD le = GetLastError();
            if (le == ERROR_FILE_NOT_FOUND || le == ERROR_PATH_NOT_FOUND) return BBF_OK;   /* vanished: not running */
            c->hit = 1;
            snprintf(c->why, c->cap, "%s %s (Windows error %lu)", rel,
                     (le == ERROR_SHARING_VIOLATION || le == ERROR_USER_MAPPED_FILE || le == ERROR_LOCK_VIOLATION) ? "is mapped as a running image" : "cannot be probed",
                     (unsigned long)le);
            return BBF_E_BUSY;
        }
        CloseHandle(h);
    }
#else
    (void)c;
#endif
    return BBF_OK;
}
#if defined(_WIN32)
/* canonical long absolute path with a trailing backslash; 0 on failure */
static int canon_dir_w(const wchar_t *in, wchar_t *out, DWORD cap) {
    wchar_t tmp[ST_PATH];
    DWORD n = GetFullPathNameW(in, ST_PATH, tmp, NULL);
    DWORD m;
    if (n == 0 || n >= ST_PATH) return 0;
    m = GetLongPathNameW(tmp, out, cap);
    if (m == 0 || m >= cap) { if (n >= cap) return 0; wcscpy(out, tmp); m = n; }
    if (m + 1 >= cap) return 0;
    if (out[m - 1] != L'\\') { out[m] = L'\\'; out[m + 1] = 0; }
    return 1;
}
static int product_image_name(const wchar_t *exe) {
    return !_wcsicmp(exe, L"blueberry.exe") || !_wcsicmp(exe, L"blueberry-launcher.exe");
}
/* dir NULL: any Blueberry process anywhere. Returns 1 (hit or undecidable) with why, else 0. */
static int process_scan(const char *dir, char *why, size_t cap) {
    wchar_t pre[ST_PATH];
    HANDLE snap;
    PROCESSENTRY32W pe;
    DWORD self = GetCurrentProcessId();
    size_t pl = 0;
    int hit = 0;
    if (dir) {
        wchar_t *wd = widen(dir);
        if (!wd || !canon_dir_w(wd, pre, ST_PATH)) { free(wd); snprintf(why, cap, "cannot resolve %s for the process scan", dir); return 1; }
        free(wd);
        pl = wcslen(pre);
    }
    snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) { snprintf(why, cap, "process snapshot unavailable (%lu)", (unsigned long)GetLastError()); return 1; }
    pe.dwSize = sizeof pe;
    if (!Process32FirstW(snap, &pe)) { CloseHandle(snap); snprintf(why, cap, "process enumeration failed"); return 1; }
    do {
        HANDLE ph;
        wchar_t img[ST_PATH], limg[ST_PATH];
        DWORD cap2 = ST_PATH, ln;
        if (pe.th32ProcessID == self || pe.th32ProcessID == 0) continue;
        if (!dir) {
            if (product_image_name(pe.szExeFile)) { hit = 1; snprintf(why, cap, "a Blueberry process (pid %lu) is running", (unsigned long)pe.th32ProcessID); }
            continue;
        }
        ph = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
        if (!ph) {
            /* protected/other-user processes cannot be queried: only a Blueberry-named one is undecidable */
            if (product_image_name(pe.szExeFile)) { hit = 1; snprintf(why, cap, "Blueberry process %lu cannot be queried", (unsigned long)pe.th32ProcessID); }
            continue;
        }
        if (QueryFullProcessImageNameW(ph, 0, img, &cap2)) {
            ln = GetLongPathNameW(img, limg, ST_PATH);
            if (ln == 0 || ln >= ST_PATH) { wcscpy(limg, img); ln = cap2; }
            if ((size_t)ln > pl && CompareStringOrdinal(limg, (int)pl, pre, (int)pl, TRUE) == CSTR_EQUAL) {
                hit = 1; snprintf(why, cap, "process %lu runs from the install folder", (unsigned long)pe.th32ProcessID);
            }
        } else if (product_image_name(pe.szExeFile)) {
            hit = 1; snprintf(why, cap, "Blueberry process %lu image path unavailable", (unsigned long)pe.th32ProcessID);
        }
        CloseHandle(ph);
    } while (!hit && Process32NextW(snap, &pe));
    CloseHandle(snap);
    return hit;
}
#endif
#if !defined(_WIN32)
/* POSIX supplement (local contract runs; Windows is the supported platform): /proc/<pid>/exe below dir, or any
 * process named blueberry* when dir is NULL. No /proc at all = undecidable = in use (fail-closed). */
static int proc_scan_posix(const char *dir, char *why, size_t cap) {
    DIR *d = opendir("/proc");
    struct dirent *de;
    int hit = 0;
    long self = (long)getpid();
    if (!d) { snprintf(why, cap, "process list unavailable (/proc)"); return 1; }
    while (!hit && (de = readdir(d)) != NULL) {
        char lp[64], exe[ST_PATH], cp[64], comm[64] = "";
        ssize_t n;
        FILE *f;
        const char *q = de->d_name;
        while (*q >= '0' && *q <= '9') q++;
        if (*q || !de->d_name[0] || atol(de->d_name) == self) continue;
        snprintf(cp, sizeof cp, "/proc/%s/comm", de->d_name);
        if ((f = fopen(cp, "r")) != NULL) { if (!fgets(comm, sizeof comm, f)) comm[0] = 0; fclose(f); }
        if (!dir) {
            if (!strncmp(comm, "blueberry", 9) && strncmp(comm, "blueberry-setup", 15) && strncmp(comm, "blueberry-unins", 15)) {
                hit = 1; snprintf(why, cap, "a Blueberry process (pid %s) is running", de->d_name);
            }
            continue;
        }
        snprintf(lp, sizeof lp, "/proc/%s/exe", de->d_name);
        n = readlink(lp, exe, sizeof exe - 1);
        if (n <= 0) continue;   /* another user's process: not ours to run from a per-user folder */
        exe[n] = 0;
        if (st_path_below(exe, dir)) { hit = 1; snprintf(why, cap, "process %s runs from the install folder", de->d_name); }
    }
    closedir(d);
    return hit;
}
#endif

int st_tree_in_use(const char *dir, char *why, size_t cap) {
    iu_ctx c;
    bbf_error e;
    int rc;
    char dummy[8];
    if (!why) { why = dummy; cap = sizeof dummy; }
    why[0] = 0;
    memset(&e, 0, sizeof e);
#if defined(_WIN32)
    if (process_scan(dir, why, cap)) return 1;
#else
    if (proc_scan_posix(dir, why, cap)) return 1;
#endif
    c.root = dir; c.hit = 0; c.why = why; c.cap = cap;
    rc = walk_rec(dir, "", in_use_one, &c, 0, &e);
    if (c.hit) return 1;
    if (rc != BBF_OK) { snprintf(why, cap, "install folder cannot be probed completely: %s", e.message); return 1; }
    return 0;
}

int st_any_product_running(char *why, size_t cap) {
    if (why && cap) why[0] = 0;
#if defined(_WIN32)
    return process_scan(NULL, why, cap);
#else
    return proc_scan_posix(NULL, why, cap);
#endif
}

/* ------------------------------------------------------------------ canonical path comparison (B2/B3 containment) */
static void canon(const char *in, char *out, size_t cap) {
#if defined(_WIN32)
    wchar_t *w = widen(in), full[ST_PATH], lng[ST_PATH];
    DWORD n, m;
    out[0] = 0;
    if (!w) return;
    n = GetFullPathNameW(w, ST_PATH, full, NULL);
    free(w);
    if (n == 0 || n >= ST_PATH) return;
    m = GetLongPathNameW(full, lng, ST_PATH);
    if (m == 0 || m >= ST_PATH) wcscpy(lng, full);
    m = (DWORD)wcslen(lng);
    while (m > 3 && (lng[m - 1] == L'\\' || lng[m - 1] == L'/')) lng[--m] = 0;
    for (n = 0; n < m; n++) if (lng[n] == L'/') lng[n] = L'\\';
    for (n = 0; n < m; n++) lng[n] = (wchar_t)towupper(lng[n]);   /* C runtime only (no USER32 import) */
    if (narrow(lng, out, cap) != BBF_OK) out[0] = 0;
#else
    char tmp[ST_PATH], rest[ST_PATH] = "", *cut;
    size_t m;
    bbf_strlcpy(tmp, in, sizeof tmp);
    out[0] = 0;
    for (;;) {   /* realpath of the longest existing ancestor, then the non-existing remainder */
        char r[4096];
        if (realpath(tmp, r)) {
            snprintf(out, cap, "%s%s%s", r, rest[0] ? "/" : "", rest);
            break;
        }
        cut = strrchr(tmp, '/');
        if (!cut || cut == tmp) { bbf_strlcpy(out, in, cap); break; }
        {
            char nr[ST_PATH];
            snprintf(nr, sizeof nr, "%s%s%s", cut + 1, rest[0] ? "/" : "", rest);
            bbf_strlcpy(rest, nr, sizeof rest);
        }
        *cut = 0;
    }
    m = strlen(out);
    while (m > 1 && out[m - 1] == '/') out[--m] = 0;
#endif
}
int st_same_path(const char *a, const char *b) {
    char x[ST_PATH * 2], y[ST_PATH * 2];
    canon(a, x, sizeof x);
    canon(b, y, sizeof y);
    return x[0] && y[0] && !strcmp(x, y);
}
int st_path_below(const char *child, const char *parent) {
    char x[ST_PATH * 2], y[ST_PATH * 2];
    size_t n;
    canon(child, x, sizeof x);
    canon(parent, y, sizeof y);
    n = strlen(y);
    if (!x[0] || !n || strlen(x) <= n || strncmp(x, y, n)) return 0;
    return x[n] == '/' || x[n] == '\\' || y[n - 1] == '/' || y[n - 1] == '\\';
}
