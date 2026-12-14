/* File helpers for the compositor (fonts and template files are opened by UTF-8 path). I-SUBTITLE, PH06-I01. */
#include "bbsc_legacy.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static wchar_t *wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    if (n <= 0) return NULL;
    wchar_t *w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)n);
    if (w && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n) <= 0) { free(w); return NULL; }
    return w;
}
static FILE *u8open(const char *path, const char *mode) {
    wchar_t *p = wide(path), *m = wide(mode); FILE *f = (p && m) ? _wfopen(p, m) : NULL;
    free(p); free(m); return f;
}
int bb_file_exists(const char *path) {
    wchar_t *p = wide(path); DWORD a = p ? GetFileAttributesW(p) : INVALID_FILE_ATTRIBUTES; free(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
#else
#include <sys/stat.h>
static FILE *u8open(const char *path, const char *mode) { return fopen(path, mode); }
int bb_file_exists(const char *path) { struct stat st; return stat(path, &st) == 0 && S_ISREG(st.st_mode); }
#endif
char *bb_read_file(const char *path, size_t *len) {
    FILE *f = u8open(path, "rb"); if (!f) return NULL;
    char *buf = NULL; size_t n = 0, cap = 0, k;
    char tmp[65536];
    while ((k = fread(tmp, 1, sizeof tmp, f)) > 0) {
        if (n + k + 1 > cap) { size_t nc = (n + k + 1) * 2; char *nb = (char *)realloc(buf, nc); if (!nb) { free(buf); fclose(f); return NULL; } buf = nb; cap = nc; }
        memcpy(buf + n, tmp, k); n += k;
    }
    fclose(f);
    if (!buf) { buf = (char *)malloc(1); if (!buf) return NULL; }
    buf[n] = 0; if (len) *len = n;
    return buf;
}
void bb_path_join(char *out, size_t cap, const char *a, const char *b) {
    size_t n = strlen(a);
    if (!n) { snprintf(out, cap, "%s", b); return; }
    char last = a[n - 1];
#ifdef _WIN32
    snprintf(out, cap, "%s%s%s", a, (last == '/' || last == '\\') ? "" : "\\", b);
#else
    snprintf(out, cap, "%s%s%s", a, last == '/' ? "" : "/", b);
#endif
}
