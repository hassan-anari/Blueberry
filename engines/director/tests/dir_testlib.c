#include "dir_testlib.h"
#include "../src/core/bb3d_sys.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#include <psapi.h>
#include <shellapi.h>
#else
#include <time.h>
#include <dirent.h>
#include <sys/stat.h>
#endif
int t_pass, t_fail;
FILE *t_log;
void t_open_log(const char *path) { t_log = bb3d_fopen(path, "w"); }
int t_case(const char *name, int ok, const char *fmt, ...) {
    char m[1024]; va_list ap; m[0] = 0;
    if (fmt) { va_start(ap, fmt); vsnprintf(m, sizeof m, fmt, ap); va_end(ap); }
    printf("CASE %-48s %s %s\n", name, ok ? "PASS" : "FAIL", m);
    if (t_log) { fprintf(t_log, "CASE %s %s %s\n", name, ok ? "PASS" : "FAIL", m); fflush(t_log); }
    fflush(stdout);
    if (ok) t_pass++; else t_fail++;
    return ok;
}
char *t_read(const char *path, size_t *len) { size_t l; char *p = bb3d_read_file(path, &l, 64u << 20); if (len) *len = l; return p; }
int t_write(const char *path, const char *text) { return bb3d_write_file(path, text, strlen(text)); }
double t_now_ms(void) { return bb3d_now_ms(); }
double t_cpu_ms(void) { return bb3d_cpu_ms(); }
int t_exists(const char *path) { FILE *f = bb3d_fopen(path, "rb"); if (f) fclose(f); return f != NULL; }
double t_rss_mb(void) { return bb3d_rss_mb(0); }
double t_private_mb(void) {
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS_EX pmc;
    if (!GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pmc, sizeof pmc)) return -1;
    return (double)pmc.PrivateUsage / (1024.0 * 1024.0);
#else
    FILE *f = fopen("/proc/self/status", "r"); char line[256]; double v = -1;
    if (!f) return -1;
    while (fgets(line, sizeof line, f)) if (!strncmp(line, "VmData:", 7)) { v = atof(line + 7) / 1024.0; break; }
    fclose(f); return v;
#endif
}
void t_sleep_ms(int ms) {
#if defined(_WIN32)
    Sleep((DWORD)ms);
#else
    struct timespec ts; ts.tv_sec = ms / 1000; ts.tv_nsec = (long)(ms % 1000) * 1000000L; nanosleep(&ts, NULL);
#endif
}
int t_png_dims(const char *path, int *w, int *h) {
    unsigned char b[24]; FILE *f = bb3d_fopen(path, "rb"); size_t n;
    if (!f) return -1;
    n = fread(b, 1, 24, f); fclose(f);
    if (n != 24 || memcmp(b, "\x89PNG\r\n\x1a\n", 8) || memcmp(b + 12, "IHDR", 4)) return -1;
    *w = (b[16] << 24) | (b[17] << 16) | (b[18] << 8) | b[19];
    *h = (b[20] << 24) | (b[21] << 16) | (b[22] << 8) | b[23];
    return 0;
}
int t_summary(const char *suite) {
    printf("SUMMARY %s pass=%d fail=%d\n", suite, t_pass, t_fail);
    if (t_log) { fprintf(t_log, "SUMMARY %s pass=%d fail=%d\n", suite, t_pass, t_fail); fclose(t_log); t_log = NULL; }
    return t_fail ? 1 : 0;
}

void t_utf8_args(int *argc, char ***argv) {
#if defined(_WIN32)
    int n = 0, i; LPWSTR *w = CommandLineToArgvW(GetCommandLineW(), &n); char **a;
    if (!w || n < 1) return;
    a = (char **)calloc((size_t)n + 1, sizeof *a);
    if (!a) { LocalFree(w); return; }
    for (i = 0; i < n; i++) if (!(a[i] = bb3d_wide_to_utf8(w[i]))) { LocalFree(w); return; }
    LocalFree(w);
    *argc = n; *argv = a;   /* process lifetime */
#else
    (void)argc; (void)argv;
#endif
}

int t_copy_tree(const char *src, const char *dst) {
    char a[1200], b[1200]; int rc = 0;
    bb3d_mkdirs(dst);
#if defined(_WIN32)
    { char pat[1200]; WIN32_FIND_DATAW fd; HANDLE h; wchar_t *w;
      snprintf(pat, sizeof pat, "%s\\*", src);
      if (!(w = bb3d_utf8_to_wide(pat))) return -1;
      h = FindFirstFileW(w, &fd); free(w);
      if (h == INVALID_HANDLE_VALUE) return -1;
      do {
          char *u; if (fd.cFileName[0] == L'.' && (!fd.cFileName[1] || (fd.cFileName[1] == L'.' && !fd.cFileName[2]))) continue;
          if (!(u = bb3d_wide_to_utf8(fd.cFileName))) { rc = -1; continue; }
          snprintf(a, sizeof a, "%s/%s", src, u); snprintf(b, sizeof b, "%s/%s", dst, u); free(u);
          if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (t_copy_tree(a, b)) rc = -1; }
          else { size_t n; char *d = bb3d_read_file(a, &n, 256u << 20); if (!d || bb3d_write_file(b, d, n)) rc = -1; free(d); }
      } while (FindNextFileW(h, &fd));
      FindClose(h); }
#else
    { DIR *d = opendir(src); struct dirent *e; struct stat st;
      if (!d) return -1;
      while ((e = readdir(d)) != NULL) {
          if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
          snprintf(a, sizeof a, "%s/%s", src, e->d_name); snprintf(b, sizeof b, "%s/%s", dst, e->d_name);
          if (stat(a, &st)) { rc = -1; continue; }
          if (S_ISDIR(st.st_mode)) { if (t_copy_tree(a, b)) rc = -1; }
          else { size_t n; char *x = bb3d_read_file(a, &n, 256u << 20); if (!x || bb3d_write_file(b, x, n)) rc = -1; free(x); }
      }
      closedir(d); }
#endif
    return rc;
}

int t_gl_module(char *out, size_t cap) {
    if (cap) out[0] = 0;
#if defined(_WIN32)
    { HMODULE m = GetModuleHandleW(L"opengl32.dll"); wchar_t w[1024]; DWORD n; char *u;
      if (!m) return 0;
      n = GetModuleFileNameW(m, w, 1023); if (!n) return 1; w[n] = 0;
      if ((u = bb3d_wide_to_utf8(w)) != NULL) { snprintf(out, cap, "%s", u); free(u); }
      return 1; }
#else
    return 0;
#endif
}
