/* File policy and verified output writes for subtitle@1 (UTF-8 paths; Windows wide-character API). I-SUBTITLE, PH06-I01.
 * Output contract (operations.v1.json OutputFile): written to a temporary name in the destination directory, verified
 * (size + SHA-256 re-read from disk), renamed over the final name; sha256/size describe the final file. Cancellation,
 * deadline expiry or any failure leaves nothing under the final name and removes the temporary file. */
#include "bbs_internal.h"
#include "bbs_sha256.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#ifdef _WIN32
static wchar_t *wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    if (n <= 0) return NULL;
    wchar_t *w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)n);
    if (w && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n) <= 0) { free(w); return NULL; }
    return w;
}
static FILE *u8open(const char *p, const char *m) { wchar_t *a = wide(p), *b = wide(m); FILE *f = (a && b) ? _wfopen(a, b) : NULL; free(a); free(b); return f; }
static DWORD attrs(const char *p) { wchar_t *w = wide(p); DWORD a = w ? GetFileAttributesW(w) : INVALID_FILE_ATTRIBUTES; free(w); return a; }
int bbs_is_file(const char *p) { DWORD a = attrs(p); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
int bbs_is_dir(const char *p) { DWORD a = attrs(p); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
static int u8remove(const char *p) { wchar_t *w = wide(p); int r = w && DeleteFileW(w) ? 0 : -1; free(w); return r; }
static int u8rename(const char *a, const char *b) {
    wchar_t *x = wide(a), *y = wide(b);
    int r = x && y && MoveFileExW(x, y, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? 0 : -1;
    free(x); free(y); return r;
}
#else
static FILE *u8open(const char *p, const char *m) { return fopen(p, m); }
int bbs_is_file(const char *p) { struct stat st; return stat(p, &st) == 0 && S_ISREG(st.st_mode); }
int bbs_is_dir(const char *p) { struct stat st; return stat(p, &st) == 0 && S_ISDIR(st.st_mode); }
static int u8remove(const char *p) { return unlink(p); }
static int u8rename(const char *a, const char *b) { return rename(a, b); }
#endif

void bbs_join(char *out, size_t cap, const char *a, const char *b) {
    size_t n = strlen(a);
    char sep = '/';
#ifdef _WIN32
    sep = '\\';
#endif
    if (!n) snprintf(out, cap, "%s", b);
    else if (a[n - 1] == '/' || a[n - 1] == '\\') snprintf(out, cap, "%s%s", a, b);
    else snprintf(out, cap, "%s%c%s", a, sep, b);
}

static int split_dir(const char *path, char *dir, size_t cap, const char **name) {
    const char *s1 = strrchr(path, '/'), *s2 = strrchr(path, '\\'), *s = s1 > s2 ? s1 : s2;
    if (!s) return -1;
    size_t n = (size_t)(s - path);
    if (n == 0) n = 1;                         /* "/file" */
#ifdef _WIN32
    if (n == 2 && path[1] == ':') n = 3;       /* "C:\file" */
#endif
    if (n >= cap) return -1;
    memcpy(dir, path, n); dir[n] = 0; *name = s + 1;
    return 0;
}

static int common_checks(const char *p, char *err, size_t cap) {
    if (!p || !*p) { bbs_err(err, cap, "empty path"); return BBF_E_ARG; }
    if (strlen(p) >= 1000) { bbs_err(err, cap, "path too long"); return BBF_E_ARG; }
    if (!bbs_utf8_valid(p)) { bbs_err(err, cap, "path is not valid UTF-8"); return BBF_E_ARG; }
    for (const unsigned char *u = (const unsigned char *)p; *u; u++) if (*u < 0x20) { bbs_err(err, cap, "control character in path"); return BBF_E_ARG; }
    if ((p[0] == '\\' || p[0] == '/') && (p[1] == '\\' || p[1] == '/')) { bbs_err(err, cap, "UNC/device paths are not allowed"); return BBF_E_FORBIDDEN; }
#ifdef _WIN32
    if (!(((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':' && (p[2] == '\\' || p[2] == '/'))) {
        bbs_err(err, cap, "path must be absolute with a drive letter"); return BBF_E_FORBIDDEN; }
    if (strchr(p + 2, ':')) { bbs_err(err, cap, "alternate data streams / device suffixes are not allowed"); return BBF_E_FORBIDDEN; }
#else
    if (p[0] != '/') { bbs_err(err, cap, "path must be absolute"); return BBF_E_FORBIDDEN; }
#endif
    /* no "." / ".." segments */
    const char *s = p;
    while (*s) {
        const char *e = s; while (*e && *e != '/' && *e != '\\') e++;
        size_t n = (size_t)(e - s);
        if ((n == 1 && s[0] == '.') || (n == 2 && s[0] == '.' && s[1] == '.')) { bbs_err(err, cap, "relative segments ('.', '..') are not allowed"); return BBF_E_FORBIDDEN; }
        s = *e ? e + 1 : e;
    }
    return BBF_OK;
}

int bbs_output_path_check(const char *p, const char *ext, char *err, size_t cap) {
    int rc = common_checks(p, err, cap);
    if (rc) return rc;
    char dir[1024]; const char *name;
    if (split_dir(p, dir, sizeof dir, &name) || !*name) { bbs_err(err, cap, "output path has no file name"); return BBF_E_ARG; }
    if (!bbs_pat_safe_name(name)) { bbs_err(err, cap, "output file name is not a safe file name"); return BBF_E_FORBIDDEN; }
    size_t nl = strlen(name), el = strlen(ext);
    int ok = nl > el;
    for (size_t i = 0; ok && i < el; i++) { char c = name[nl - el + i]; if (c >= 'A' && c <= 'Z') c = (char)(c + 32); if (c != ext[i]) ok = 0; }
    if (!ok) { bbs_err(err, cap, "output file name must end with %s", ext); return BBF_E_FORBIDDEN; }
    if (!bbs_is_dir(dir)) { bbs_err(err, cap, "output directory does not exist"); return BBF_E_NOT_FOUND; }
    if (bbs_is_dir(p)) { bbs_err(err, cap, "output path is a directory"); return BBF_E_ARG; }
    return BBF_OK;
}

int bbs_input_path_check(const char *p, char *err, size_t cap) {
    int rc = common_checks(p, err, cap);
    if (rc) return rc;
    if (!bbs_is_file(p)) { bbs_err(err, cap, "input file not found"); return BBF_E_NOT_FOUND; }
    return BBF_OK;
}

char *bbs_read_all(const char *path, size_t max, size_t *len, char *err, size_t cap) {
    FILE *f = u8open(path, "rb");
    if (!f) { bbs_err(err, cap, "cannot open input file"); return NULL; }
    size_t n = 0, c = 0; char *b = NULL, tmp[65536]; size_t k;
    while ((k = fread(tmp, 1, sizeof tmp, f)) > 0) {
        if (n + k > max) { fclose(f); free(b); bbs_err(err, cap, "input file larger than %zu bytes", max); return NULL; }
        if (n + k + 1 > c) { size_t nc = (n + k + 1) * 2; if (nc > max + 1) nc = max + 1; char *nb = (char *)realloc(b, nc); if (!nb) { fclose(f); free(b); bbs_err(err, cap, "out of memory"); return NULL; } b = nb; c = nc; }
        memcpy(b + n, tmp, k); n += k;
    }
    int bad = ferror(f); fclose(f);
    if (bad) { free(b); bbs_err(err, cap, "read error"); return NULL; }
    if (!b) { b = (char *)malloc(1); if (!b) return NULL; }
    b[n] = 0; *len = n;
    return b;
}

int bbs_write_verified(bbs_ctx *c, const char *path, const void *data, size_t len, char sha[65], char *err, size_t cap) {
    char tmp[1100];
    static int seq;
    snprintf(tmp, sizeof tmp, "%s.bbs-%d-%d.part", path, (int)(bbs_now() * 1000) & 0xFFFFF, BBS_AINC(&seq));
    FILE *f = u8open(tmp, "wb");
    if (!f) { bbs_err(err, cap, "cannot create temporary output file"); return BBF_E_IO; }
    const unsigned char *p = (const unsigned char *)data; size_t off = 0; int st = BBF_OK;
    while (off < len) {
        size_t chunk = len - off > (1u << 20) ? (1u << 20) : len - off;
        if (fwrite(p + off, 1, chunk, f) != chunk) { st = BBF_E_IO; bbs_err(err, cap, "write failed (disk full?)"); break; }
        off += chunk;
        if ((st = bbs_ctx_stop(c))) break;
    }
    if (fflush(f) && !st) { st = BBF_E_IO; bbs_err(err, cap, "flush failed"); }
    if (fclose(f) && !st) { st = BBF_E_IO; bbs_err(err, cap, "close failed"); }
    if (!st) {
        /* verify what is on disk: size and SHA-256 of the temporary file must equal the produced bytes */
        size_t got = 0; char e2[128];
        char *back = bbs_read_all(tmp, len + 1, &got, e2, sizeof e2);
        char h1[65], h2[65];
        bb_sha256_hex(data, len, h1);
        if (!back || got != len) { st = BBF_E_IO; bbs_err(err, cap, "verification read-back failed"); }
        else { bb_sha256_hex(back, got, h2); if (strcmp(h1, h2)) { st = BBF_E_VERIFY; bbs_err(err, cap, "verification hash mismatch"); } }
        free(back);
        if (!st) memcpy(sha, h1, 65);
    }
    if (!st && (st = bbs_ctx_stop(c)) == 0) {
        if (u8rename(tmp, path)) { st = BBF_E_IO; bbs_err(err, cap, "cannot rename the verified output into place"); }
        else return BBF_OK;
    }
    u8remove(tmp);
    if (st == BBF_CANCELLED) bbs_err(err, cap, "cancelled");
    else if (st == BBF_E_TIMEOUT) bbs_err(err, cap, "deadline expired");
    return st;
}

static int cmp_name(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }
int bbs_list_dir(const char *dir, char (*names)[256], int cap) {
    int n = 0;
#ifdef _WIN32
    char pat[1100]; bbs_join(pat, sizeof pat, dir, "*");
    wchar_t *w = wide(pat); if (!w) return 0;
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(w, &fd); free(w);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
        if (n < cap && WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, names[n], 256, NULL, NULL) > 0) n++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
#else
    DIR *d = opendir(dir); if (!d) return 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[1400]; bbs_join(p, sizeof p, dir, e->d_name);
        if (bbs_is_dir(p) && n < cap && strlen(e->d_name) < 256) snprintf(names[n++], 256, "%s", e->d_name);
    }
    closedir(d);
#endif
    qsort(names, (size_t)n, 256, cmp_name);
    return n;
}
