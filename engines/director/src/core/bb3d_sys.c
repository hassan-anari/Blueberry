#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bb3d_sys.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <direct.h>
#else
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
#endif
#include <pthread.h>

/* ---- verified-bytes mounts (see bb3d_sys.h) */
#define VFS_MAX 128
static struct { unsigned seq; bb3d_vfs_read_fn fn; void *ctx; } g_vfs[VFS_MAX];
static unsigned g_vfs_seq;
static pthread_mutex_t g_vfs_mu = PTHREAD_MUTEX_INITIALIZER;
/* module unload (FreeLibrary): a statically linked winpthreads mutex owns Win32 objects that outlive the image unless it
 * is destroyed; reset to the static initializer so a later load starts clean (PH05-DS-I01, L005) */
void bb3d_sys_unload(void) { pthread_mutex_destroy(&g_vfs_mu); { pthread_mutex_t z = PTHREAD_MUTEX_INITIALIZER; g_vfs_mu = z; } }
int bb3d_vfs_is_path(const char *path) { return path && !strncmp(path, BB3D_VFS_PREFIX, sizeof BB3D_VFS_PREFIX - 1); }
int bb3d_vfs_mount(bb3d_vfs_read_fn fn, void *ctx, char *root, size_t cap) {
    int i, r = -1;
    if (!fn || !root || cap < 24) return -1;
    pthread_mutex_lock(&g_vfs_mu);
    for (i = 0; i < VFS_MAX; i++) if (!g_vfs[i].fn) {
        if (++g_vfs_seq == 0) g_vfs_seq = 1;          /* sequences are not reused while the process lives (2^32) */
        g_vfs[i].seq = g_vfs_seq; g_vfs[i].fn = fn; g_vfs[i].ctx = ctx;
        snprintf(root, cap, "%s%u", BB3D_VFS_PREFIX, g_vfs_seq);
        r = 0; break;
    }
    pthread_mutex_unlock(&g_vfs_mu);
    return r;
}
static unsigned vfs_seq_of(const char *p, const char **rel) {
    unsigned long v = 0; const char *q = p + sizeof BB3D_VFS_PREFIX - 1;
    if (*q < '1' || *q > '9') return 0;
    while (*q >= '0' && *q <= '9') { v = v * 10 + (unsigned long)(*q - '0'); if (v > 0xFFFFFFFFul) return 0; q++; }
    if (rel) { if (*q != '/' && *q != '\\') return 0; *rel = q + 1; }
    else if (*q) return 0;
    return (unsigned)v;
}
void bb3d_vfs_unmount(const char *root) {
    unsigned s; int i;
    if (!bb3d_vfs_is_path(root) || !(s = vfs_seq_of(root, NULL))) return;
    pthread_mutex_lock(&g_vfs_mu);
    for (i = 0; i < VFS_MAX; i++) if (g_vfs[i].fn && g_vfs[i].seq == s) { g_vfs[i].fn = NULL; g_vfs[i].ctx = NULL; g_vfs[i].seq = 0; }
    pthread_mutex_unlock(&g_vfs_mu);
}
int bb3d_vfs_count(void) {
    int i, n = 0;
    pthread_mutex_lock(&g_vfs_mu);
    for (i = 0; i < VFS_MAX; i++) if (g_vfs[i].fn) n++;
    pthread_mutex_unlock(&g_vfs_mu);
    return n;
}
/* -1: not a mount path (use the file system); 0: served; 1: mount path that failed (missing / refused / unsafe) */
static int vfs_read(const char *path, size_t max, char **data, size_t *len) {
    const char *rel = NULL; char r[600]; unsigned s; int i, rc; bb3d_vfs_read_fn fn = NULL; void *ctx = NULL; size_t k;
    if (!bb3d_vfs_is_path(path)) return -1;
    *data = NULL; *len = 0;
    if (!(s = vfs_seq_of(path, &rel)) || strlen(rel) >= sizeof r) return 1;
    for (k = 0; rel[k]; k++) r[k] = rel[k] == '\\' ? '/' : rel[k];
    r[k] = 0;
    if (!bb3d_safe_relpath(r)) return 1;
    pthread_mutex_lock(&g_vfs_mu);
    for (i = 0; i < VFS_MAX; i++) if (g_vfs[i].fn && g_vfs[i].seq == s) { fn = g_vfs[i].fn; ctx = g_vfs[i].ctx; }
    pthread_mutex_unlock(&g_vfs_mu);
    if (!fn) return 1;
    rc = fn(ctx, r, max, data, len);
    if (rc) { free(*data); *data = NULL; *len = 0; return 1; }
    return 0;
}

/* ---- UTF-8 paths (PH05-M02 F1). Every path crossing the module ABI is UTF-8 (bbf_contract.h). On Windows the narrow CRT /
 * Win32 "A" functions interpret char strings in the ANSI code page, so non-ANSI names (Persian user profiles, packages
 * roots) failed. All file-system and DLL operations go through these wrappers, which convert strict UTF-8 to UTF-16 and
 * call the wide API. Invalid UTF-8 (overlong, surrogates, truncated) is refused like a missing file (NULL / -1), so path
 * validation and error semantics are unchanged. POSIX builds pass the bytes through. */
#ifdef _WIN32
wchar_t *bb3d_utf8_to_wide(const char *s) {
    int n; wchar_t *w;
    if (!s) return NULL;
    if (!s[0]) { w = (wchar_t *)calloc(1, sizeof(wchar_t)); return w; }
    n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    if (n <= 0) return NULL;
    w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)n);
    if (!w) return NULL;
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n) != n) { free(w); return NULL; }
    return w;
}
char *bb3d_wide_to_utf8(const wchar_t *w) {
    int n; char *s;
    if (!w) return NULL;
    n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return NULL;
    s = (char *)malloc((size_t)n);
    if (!s) return NULL;
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, w, -1, s, n, NULL, NULL) != n) { free(s); return NULL; }
    return s;
}
#endif
FILE *bb3d_fopen(const char *path, const char *mode) {
#ifdef _WIN32
    wchar_t *wp, wm[8]; FILE *f; size_t i;
    if (!path || !mode || strlen(mode) >= 8) return NULL;
    for (i = 0; mode[i]; i++) wm[i] = (wchar_t)(unsigned char)mode[i];
    wm[i] = 0;
    if (!(wp = bb3d_utf8_to_wide(path))) return NULL;
    f = _wfopen(wp, wm);
    free(wp);
    return f;
#else
    return path && mode ? fopen(path, mode) : NULL;
#endif
}
int bb3d_remove(const char *path) {
#ifdef _WIN32
    wchar_t *wp = bb3d_utf8_to_wide(path); int r;
    if (!wp) return -1;
    r = _wremove(wp); free(wp); return r ? -1 : 0;
#else
    return path && !remove(path) ? 0 : -1;
#endif
}
int bb3d_replace_file(const char *from, const char *to) {
#ifdef _WIN32
    wchar_t *wf = bb3d_utf8_to_wide(from), *wt = bb3d_utf8_to_wide(to); int r = -1;
    if (wf && wt && MoveFileExW(wf, wt, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) r = 0;
    free(wf); free(wt); return r;
#else
    return from && to && !rename(from, to) ? 0 : -1;
#endif
}
int bb3d_mkdir1(const char *path) {
#ifdef _WIN32
    wchar_t *wp = bb3d_utf8_to_wide(path); int r;
    if (!wp) return -1;
    r = _wmkdir(wp); free(wp); return r ? -1 : 0;
#else
    return path && !mkdir(path, 0755) ? 0 : -1;
#endif
}
void *bb3d_dl_open(const char *path) {
#ifdef _WIN32
    wchar_t *wp = bb3d_utf8_to_wide(path); HMODULE h;
    if (!wp) return NULL;
    h = LoadLibraryExW(wp, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    free(wp); return (void *)h;
#else
    return NULL;   /* POSIX callers use dlopen directly (byte paths) */
#endif
}

char *bb3d_read_file(const char *path, size_t *len, size_t max_bytes) {
    FILE *f; long n; char *buf; size_t vn;
    switch (vfs_read(path, max_bytes, &buf, &vn)) { case 0: if (len) *len = vn; return buf; case 1: return NULL; default: break; }
    f = bb3d_fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) || (n = ftell(f)) < 0 || fseek(f, 0, SEEK_SET)) { fclose(f); return NULL; }
    if ((size_t)n > max_bytes) { fclose(f); return NULL; }
    buf = (char *)malloc((size_t)n + 1);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return NULL; }
    fclose(f); buf[n] = 0; if (len) *len = (size_t)n;
    return buf;
}
int bb3d_write_file(const char *path, const void *data, size_t len) {
    char tmp[1024]; FILE *f;
    if (strlen(path) + 6 >= sizeof tmp) return -1;
    snprintf(tmp, sizeof tmp, "%s.part", path);
    f = bb3d_fopen(tmp, "wb");
    if (!f) return -1;
    if (len && fwrite(data, 1, len, f) != len) { fclose(f); bb3d_remove(tmp); return -1; }
    if (fclose(f)) { bb3d_remove(tmp); return -1; }
    if (bb3d_replace_file(tmp, path)) { bb3d_remove(tmp); return -1; }   /* atomic publication (MoveFileExW / rename) */
    return 0;
}
long long bb3d_file_size(const char *path) {
    FILE *f; long n; char *vb; size_t vn;
    switch (vfs_read(path, (size_t)1 << 30, &vb, &vn)) { case 0: free(vb); return (long long)vn; case 1: return -1; default: break; }
    f = bb3d_fopen(path, "rb");
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END)) { fclose(f); return -1; }
    n = ftell(f); fclose(f); return n;
}
int bb3d_mkdirs(const char *path) {
    char buf[1024]; size_t i, n = strlen(path);
    if (n >= sizeof buf) return -1;
    memcpy(buf, path, n + 1);
    for (i = 1; i <= n; i++) {
        if (buf[i] == '/' || buf[i] == '\\' || buf[i] == 0) {
            char c = buf[i]; buf[i] = 0;
            if (!(i == 2 && buf[1] == ':')) {
                bb3d_mkdir1(buf);
            }
            buf[i] = c;
        }
    }
    return 0;
}
double bb3d_now_ms(void) {
#ifdef _WIN32
    LARGE_INTEGER f, c; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
#else
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
#endif
}
double bb3d_cpu_ms(void) {
#ifdef _WIN32
    FILETIME c, e, k, u; ULARGE_INTEGER a, b;
    if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return 0;
    a.LowPart = k.dwLowDateTime; a.HighPart = k.dwHighDateTime; b.LowPart = u.dwLowDateTime; b.HighPart = u.dwHighDateTime;
    return (double)(a.QuadPart + b.QuadPart) / 10000.0;
#else
    struct rusage r; getrusage(RUSAGE_SELF, &r);
    return r.ru_utime.tv_sec * 1000.0 + r.ru_utime.tv_usec / 1000.0 + r.ru_stime.tv_sec * 1000.0 + r.ru_stime.tv_usec / 1000.0;
#endif
}
double bb3d_rss_mb(int peak) {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc;
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc)) return -1;
    return (double)(peak ? pmc.PeakWorkingSetSize : pmc.WorkingSetSize) / (1024.0 * 1024.0);
#else
    FILE *f = fopen("/proc/self/status", "r"); char line[256]; double v = -1;
    if (!f) return -1;
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, peak ? "VmHWM:" : "VmRSS:", 6)) { v = atof(line + 6) / 1024.0; break; }
    }
    fclose(f); return v;
#endif
}

/* ---- SHA-256 (FIPS 180-4), compact reference implementation ---- */
typedef struct { uint32_t h[8]; uint64_t len; unsigned char buf[64]; size_t n; } sha_ctx;
static const uint32_t K[64] = {
 0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,
 0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
 0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,
 0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
 0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,
 0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
static void sha_block(sha_ctx *c, const unsigned char *p) {
    uint32_t w[64], a, b, d, e, f, g, h, cc; int i;
    for (i = 0; i < 16; i++) w[i] = (uint32_t)p[i * 4] << 24 | (uint32_t)p[i * 4 + 1] << 16 | (uint32_t)p[i * 4 + 2] << 8 | p[i * 4 + 3];
    for (i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3), s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = c->h[0]; b = c->h[1]; cc = c->h[2]; d = c->h[3]; e = c->h[4]; f = c->h[5]; g = c->h[6]; h = c->h[7];
    for (i = 0; i < 64; i++) {
        uint32_t S1 = ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25), ch = (e & f) ^ (~e & g), t1 = h + S1 + ch + K[i] + w[i];
        uint32_t S0 = ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22), mj = (a & b) ^ (a & cc) ^ (b & cc), t2 = S0 + mj;
        h = g; g = f; f = e; e = d + t1; d = cc; cc = b; b = a; a = t1 + t2;
    }
    c->h[0] += a; c->h[1] += b; c->h[2] += cc; c->h[3] += d; c->h[4] += e; c->h[5] += f; c->h[6] += g; c->h[7] += h;
}
static void sha_init(sha_ctx *c) {
    static const uint32_t iv[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    memcpy(c->h, iv, sizeof iv); c->len = 0; c->n = 0;
}
static void sha_update(sha_ctx *c, const void *data, size_t n) {
    const unsigned char *p = (const unsigned char *)data;
    c->len += n;
    while (n) {
        size_t k = 64 - c->n; if (k > n) k = n;
        memcpy(c->buf + c->n, p, k); c->n += k; p += k; n -= k;
        if (c->n == 64) { sha_block(c, c->buf); c->n = 0; }
    }
}
static void sha_final(sha_ctx *c, char hex[65]) {
    uint64_t bits = c->len * 8; unsigned char pad = 0x80, z = 0, l[8]; int i;
    sha_update(c, &pad, 1);
    while (c->n != 56) sha_update(c, &z, 1);
    for (i = 0; i < 8; i++) l[i] = (unsigned char)(bits >> (56 - 8 * i));
    sha_update(c, l, 8);
    for (i = 0; i < 8; i++) snprintf(hex + i * 8, 9, "%08x", c->h[i]);
}
void bb3d_sha256(const void *data, size_t n, char hex_out[65]) { sha_ctx c; sha_init(&c); sha_update(&c, data, n); sha_final(&c, hex_out); }
int bb3d_sha256_file(const char *path, char hex_out[65]) {
    FILE *f; unsigned char buf[65536]; size_t n; sha_ctx c; char *vb; size_t vn;
    switch (vfs_read(path, (size_t)1 << 30, &vb, &vn)) { case 0: bb3d_sha256(vb, vn, hex_out); free(vb); return 0; case 1: return -1; default: break; }
    f = bb3d_fopen(path, "rb");
    if (!f) return -1;
    sha_init(&c);
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) sha_update(&c, buf, n);
    fclose(f); sha_final(&c, hex_out); return 0;
}
int bb3d_safe_relpath(const char *rel) {
    const char *p; size_t n = strlen(rel);
    if (!n || n > 120 || rel[0] == '/' || rel[0] == '.') return 0;
    for (p = rel; *p; p++) {
        char c = *p;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.' || c == '/')) return 0;
    }
    if (strstr(rel, "..") || strstr(rel, "//") || strstr(rel, "/.")) return 0;
    return 1;
}
void bb3d_join(char *out, size_t cap, const char *dir, const char *rel) {
    size_t n = dir ? strlen(dir) : 0;
    if (!n) snprintf(out, cap, "%s", rel);
    else snprintf(out, cap, "%s%s%s", dir, (dir[n - 1] == '/' || dir[n - 1] == '\\') ? "" : "/", rel);
}
void bb3d_dirname(char *out, size_t cap, const char *path) {
    const char *a = strrchr(path, '/'), *b = strrchr(path, '\\'), *s = a > b ? a : b;
    if (!s) { snprintf(out, cap, "."); return; }
    snprintf(out, cap, "%.*s", (int)(s - path), path);
}
