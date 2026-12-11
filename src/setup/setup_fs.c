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
#else
#define _POSIX_C_SOURCE 200809L
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include "setup.h"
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

/* In-use fence for uninstall. Two independent Windows checks, either one is enough to refuse:
 *  1. process scan: any process (other than this one) whose image path lies below the install prefix
 *     (CreateToolhelp32Snapshot + QueryFullProcessImageNameW, compared case-insensitively on long paths);
 *  2. image-section probe: an .exe/.dll below the prefix that cannot be opened for write access while sharing
 *     everything is mapped as a running image (ERROR_SHARING_VIOLATION / ERROR_USER_MAPPED_FILE).
 * Windows 10+ does not keep an open file handle on a running image, so an exclusive read open succeeds and renaming
 * the parent directory succeeds too; neither is a valid fence (CI run 48814758840, S9). */
#if defined(_WIN32)
static int ends_with_ci(const char *s, size_t n, const char *suf) {
    size_t m = strlen(suf);
    return n >= m && _stricmp(s + n - m, suf) == 0;
}
#endif
static int in_use_one(void *user, const char *rel, int is_dir, bbf_error *err) {
    const char *root = (const char *)((void **)user)[0];
    int *hit = (int *)((void **)user)[1];
    size_t n = strlen(rel);
    (void)err;
    if (is_dir || n < 4) return BBF_OK;
#if defined(_WIN32)
    if (ends_with_ci(rel, n, ".exe") || ends_with_ci(rel, n, ".dll")) {
        char full[ST_PATH];
        wchar_t *w;
        HANDLE h;
        if (bbf_path_join(full, sizeof full, root, rel) != BBF_OK || !(w = widen(full))) return BBF_OK;
        h = CreateFileW(w, FILE_WRITE_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                        FILE_ATTRIBUTE_NORMAL, NULL);
        free(w);
        if (h == INVALID_HANDLE_VALUE) {
            DWORD le = GetLastError();
            if (le == ERROR_SHARING_VIOLATION || le == ERROR_USER_MAPPED_FILE || le == ERROR_LOCK_VIOLATION) { *hit = 1; return BBF_E_BUSY; }
        } else CloseHandle(h);
    }
#else
    (void)root; (void)hit;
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
static int process_running_below(const char *dir) {
    wchar_t *wd = widen(dir), pre[ST_PATH];
    HANDLE snap;
    PROCESSENTRY32W pe;
    DWORD self = GetCurrentProcessId();
    size_t pl;
    int hit = 0;
    if (!wd) return 0;
    if (!canon_dir_w(wd, pre, ST_PATH)) { free(wd); return 0; }
    free(wd);
    pl = wcslen(pre);
    snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    pe.dwSize = sizeof pe;
    if (Process32FirstW(snap, &pe)) {
        do {
            HANDLE ph;
            wchar_t img[ST_PATH], limg[ST_PATH];
            DWORD cap = ST_PATH, ln;
            if (pe.th32ProcessID == self || pe.th32ProcessID == 0) continue;
            ph = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
            if (!ph) continue;
            if (QueryFullProcessImageNameW(ph, 0, img, &cap)) {
                ln = GetLongPathNameW(img, limg, ST_PATH);
                if (ln == 0 || ln >= ST_PATH) { wcscpy(limg, img); ln = cap; }
                if ((size_t)ln > pl && CompareStringOrdinal(limg, (int)pl, pre, (int)pl, TRUE) == CSTR_EQUAL) hit = 1;
            }
            CloseHandle(ph);
        } while (!hit && Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return hit;
}
#endif
int st_tree_in_use(const char *dir) {
    int hit = 0;
    void *ctx[2];
    bbf_error e;
    memset(&e, 0, sizeof e);
    ctx[0] = (void *)dir;
    ctx[1] = &hit;
#if defined(_WIN32)
    if (process_running_below(dir)) return 1;
#endif
    walk_rec(dir, "", in_use_one, ctx, 0, &e);
    return hit;
}
