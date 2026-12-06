#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
/* Errors, logging, hashing/signatures, version policy, data roots. */
#include "bbf/bbf_core.h"
#include "bb_sha256.h"              /* reused unchanged from PR #7 @ 03a0212 (spikes/persian_asr/src/bb_sha256.c) */
#include "monocypher.h"
#include "monocypher-ed25519.h"     /* Monocypher 4.0.2 optional RFC 8032 Ed25519 (SHA-512) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <ctype.h>
#include <time.h>

/* ------------------------------------------------------------------ errors */
const char *bbf_status_name(int c) {
    switch (c) {
    case BBF_OK: return "OK"; case BBF_CANCELLED: return "CANCELLED"; case BBF_E_ARG: return "E_ARG";
    case BBF_E_IO: return "E_IO"; case BBF_E_NOT_FOUND: return "E_NOT_FOUND"; case BBF_E_FORMAT: return "E_FORMAT";
    case BBF_E_VERIFY: return "E_VERIFY"; case BBF_E_UNTRUSTED: return "E_UNTRUSTED"; case BBF_E_INCOMPATIBLE: return "E_INCOMPATIBLE";
    case BBF_E_DEPENDENCY: return "E_DEPENDENCY"; case BBF_E_UNSAFE: return "E_UNSAFE"; case BBF_E_BUSY: return "E_BUSY";
    case BBF_E_STATE: return "E_STATE"; case BBF_E_NETWORK: return "E_NETWORK"; case BBF_E_INTERRUPTED: return "E_INTERRUPTED";
    case BBF_E_CONFLICT: return "E_CONFLICT"; case BBF_E_FORBIDDEN: return "E_FORBIDDEN"; case BBF_E_OFFLINE: return "E_OFFLINE";
    case BBF_E_UNKNOWN_OUTCOME: return "E_UNKNOWN_OUTCOME"; case BBF_E_DB: return "E_DB"; case BBF_E_MODULE: return "E_MODULE";
    case BBF_E_UNSUPPORTED: return "E_UNSUPPORTED"; default: return "E_INTERNAL";
    }
}
int bbf_err(bbf_error *err, int code, const char *domain, const char *fmt, ...) {
    if (err) {
        va_list ap;
        err->code = code;
        bbf_strlcpy(err->domain, domain ? domain : "", sizeof err->domain);
        va_start(ap, fmt); vsnprintf(err->message, sizeof err->message, fmt, ap); va_end(ap);
    }
    return code;
}
void bbf_err_clear(bbf_error *err) { if (err) { err->code = 0; err->domain[0] = 0; err->message[0] = 0; } }

/* ------------------------------------------------------------------ logging */
#define LOG_RING 200
static bbf_mutex *g_log_mu;
static FILE *g_log_f;
static char g_ring[LOG_RING][256];
static int g_ring_n, g_ring_head;
void bbf_log_open(const char *path) {
    if (!g_log_mu) g_log_mu = bbf_mutex_new();
    bbf_mutex_lock(g_log_mu);
    if (g_log_f) { fclose(g_log_f); g_log_f = NULL; }
    if (path) { extern FILE *bbf_fopen(const char *, const char *); g_log_f = bbf_fopen(path, "ab"); }
    bbf_mutex_unlock(g_log_mu);
}
void bbf_log_close(void) {
    if (!g_log_mu) return;
    bbf_mutex_lock(g_log_mu);
    if (g_log_f) fclose(g_log_f);
    g_log_f = NULL;
    bbf_mutex_unlock(g_log_mu);
}
void bbf_log(bbf_log_level lv, const char *domain, const char *fmt, ...) {
    static const char *names[] = { "DEBUG", "INFO", "WARN", "ERROR" };
    char msg[1024], line[1200]; va_list ap; int64_t ms = bbf_unix_ms(); time_t t = (time_t)(ms / 1000); struct tm tmv;
    va_start(ap, fmt); vsnprintf(msg, sizeof msg, fmt, ap); va_end(ap);
#ifdef _WIN32
    gmtime_s(&tmv, &t);
#else
    gmtime_r(&t, &tmv);
#endif
    snprintf(line, sizeof line, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ %-5s [%s] %s", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
             tmv.tm_hour, tmv.tm_min, tmv.tm_sec, (int)(ms % 1000), names[lv & 3], domain ? domain : "-", msg);
    if (!g_log_mu) g_log_mu = bbf_mutex_new();
    bbf_mutex_lock(g_log_mu);
    if (g_log_f) { fprintf(g_log_f, "%s\n", line); fflush(g_log_f); }
    if (lv >= BBF_LOG_WARN || getenv("BBF_LOG_STDERR")) fprintf(stderr, "%s\n", line);
    bbf_strlcpy(g_ring[g_ring_head], line, sizeof g_ring[0]);
    g_ring_head = (g_ring_head + 1) % LOG_RING;
    if (g_ring_n < LOG_RING) g_ring_n++;
    bbf_mutex_unlock(g_log_mu);
}
int bbf_log_tail(char *buf, size_t cap, int max_lines) {
    int i, n, start; size_t used = 0;
    if (cap) buf[0] = 0;
    if (!g_log_mu) return 0;
    bbf_mutex_lock(g_log_mu);
    n = g_ring_n < max_lines ? g_ring_n : max_lines;
    start = (g_ring_head - n + LOG_RING) % LOG_RING;
    for (i = 0; i < n; i++) {
        const char *l = g_ring[(start + i) % LOG_RING]; size_t len = strlen(l);
        if (used + len + 2 >= cap) break;
        memcpy(buf + used, l, len); used += len; buf[used++] = '\n'; buf[used] = 0;
    }
    bbf_mutex_unlock(g_log_mu);
    return n;
}

/* ------------------------------------------------------------------ SHA-256 (PR #7 implementation) */
/* shim: the reused PR #7 bb_sha256.c calls bb_fopen from PR #7 bb_platform.c, which the core does not link */
extern FILE *bbf_fopen(const char *path, const char *mode);
FILE *bb_fopen(const char *path, const char *mode) { return bbf_fopen(path, mode); }
typedef char sha_ctx_fits[sizeof(bbf_sha256_ctx) >= sizeof(bb_sha256_ctx) ? 1 : -1];
void bbf_sha256_init(bbf_sha256_ctx *c) { bb_sha256_init((bb_sha256_ctx *)(void *)c); }
void bbf_sha256_update(bbf_sha256_ctx *c, const void *d, size_t n) { bb_sha256_update((bb_sha256_ctx *)(void *)c, d, n); }
void bbf_sha256_final(bbf_sha256_ctx *c, uint8_t out[32]) { bb_sha256_final((bb_sha256_ctx *)(void *)c, out); }
void bbf_sha256_hex(const void *d, size_t n, char out[65]) {
    bbf_sha256_ctx c; uint8_t h[32];
    bbf_sha256_init(&c); bbf_sha256_update(&c, d, n); bbf_sha256_final(&c, h); bbf_hex_encode(h, 32, out);
}
int bbf_sha256_file(const char *path, char out[65], uint64_t *bytes) {
    extern FILE *bbf_fopen(const char *, const char *);
    FILE *f = bbf_fopen(path, "rb"); bbf_sha256_ctx c; uint8_t h[32]; static unsigned char buf[1 << 16]; size_t n; uint64_t tot = 0;
    if (!f) return -1;
    bbf_sha256_init(&c);
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) { bbf_sha256_update(&c, buf, n); tot += n; }
    fclose(f);
    bbf_sha256_final(&c, h); bbf_hex_encode(h, 32, out);
    if (bytes) *bytes = tot;
    return 0;
}

/* ------------------------------------------------------------------ Ed25519 */
int bbf_ed25519_verify(const char *pub_hex, const void *msg, size_t n, const char *sig_hex) {
    uint8_t pk[32], sig[64];
    if (bbf_hex_decode(pub_hex, pk, 32) || bbf_hex_decode(sig_hex, sig, 64)) return -1;
    return crypto_ed25519_check(sig, pk, (const uint8_t *)msg, n) == 0 ? 0 : -1;
}
int bbf_ed25519_pub_from_seed(const char *seed_hex, char pub_hex[65]) {
    uint8_t seed[32], sk[64], pk[32];
    if (bbf_hex_decode(seed_hex, seed, 32)) return -1;
    crypto_ed25519_key_pair(sk, pk, seed);
    bbf_hex_encode(pk, 32, pub_hex);
    crypto_wipe(sk, sizeof sk);
    return 0;
}
int bbf_ed25519_sign(const char *seed_hex, const void *msg, size_t n, char sig_hex[129]) {
    uint8_t seed[32], sk[64], pk[32], sig[64];
    if (bbf_hex_decode(seed_hex, seed, 32)) return -1;
    crypto_ed25519_key_pair(sk, pk, seed);
    crypto_ed25519_sign(sig, sk, (const uint8_t *)msg, n);
    crypto_wipe(sk, sizeof sk);
    bbf_hex_encode(sig, 64, sig_hex);
    return 0;
}

/* ------------------------------------------------------------------ versions (SemVer 2.0 precedence) */
typedef struct sv { long m[3]; char pre[64]; int ok; } sv;
static sv sv_parse(const char *s) {
    sv v; int i = 0; const char *p = s;
    memset(&v, 0, sizeof v);
    if (!s || !*s) return v;
    if (*p == 'v') p++;
    for (i = 0; i < 3; i++) {
        char *e; long x;
        if (!isdigit((unsigned char)*p)) { if (i == 0) return v; break; }
        x = strtol(p, &e, 10); v.m[i] = x; p = e;
        if (*p == '.') { p++; continue; }
        break;
    }
    if (*p == '-') { size_t l = strcspn(p + 1, "+"); if (l >= sizeof v.pre || l == 0) return v; memcpy(v.pre, p + 1, l); v.pre[l] = 0; p += 1 + l; }
    if (*p == '+') p += strlen(p);
    if (*p) return v;
    v.ok = 1;
    return v;
}
int bbf_version_valid(const char *v) { return sv_parse(v).ok; }
static int pre_cmp(const char *a, const char *b) {
    /* no prerelease > any prerelease; identifiers compared numerically when both numeric */
    char x[64], y[64]; char *sa, *sb, *ta, *tb;
    if (!*a && !*b) return 0;
    if (!*a) return 1;
    if (!*b) return -1;
    bbf_strlcpy(x, a, sizeof x); bbf_strlcpy(y, b, sizeof y);
    ta = x; tb = y;
    for (;;) {
        int na, nb, c;
        sa = ta; sb = tb;
        if (!sa && !sb) return 0;
        if (!sa) return -1;
        if (!sb) return 1;
        ta = strchr(sa, '.'); if (ta) *ta++ = 0;
        tb = strchr(sb, '.'); if (tb) *tb++ = 0;
        na = sa[strspn(sa, "0123456789")] == 0; nb = sb[strspn(sb, "0123456789")] == 0;
        if (na && nb) { long u = atol(sa), w = atol(sb); if (u != w) return u < w ? -1 : 1; }
        else if (na) return -1;
        else if (nb) return 1;
        else if ((c = strcmp(sa, sb)) != 0) return c < 0 ? -1 : 1;
    }
}
int bbf_version_cmp(const char *a, const char *b) {
    sv x = sv_parse(a), y = sv_parse(b); int i;
    if (!x.ok || !y.ok) return x.ok - y.ok; /* invalid sorts lowest */
    for (i = 0; i < 3; i++) if (x.m[i] != y.m[i]) return x.m[i] < y.m[i] ? -1 : 1;
    return pre_cmp(x.pre, y.pre);
}
static int clause_ok(const char *ver, const char *cl) {
    char op[3] = { 0 }; const char *v = cl; int c; sv base;
    if (!strcmp(cl, "*") || !*cl) return 1;
    if (v[0] == '>' || v[0] == '<' || v[0] == '=' || v[0] == '^' || v[0] == '~') {
        op[0] = v[0]; v++;
        if (*v == '=') { op[1] = '='; v++; }
    } else op[0] = '=';
    base = sv_parse(v);
    if (!base.ok) return 0;
    c = bbf_version_cmp(ver, v);
    if (!strcmp(op, "=") || !strcmp(op, "==")) return c == 0;
    if (!strcmp(op, ">")) return c > 0;
    if (!strcmp(op, ">=")) return c >= 0;
    if (!strcmp(op, "<")) return c < 0;
    if (!strcmp(op, "<=")) return c <= 0;
    if (op[0] == '^' || op[0] == '~') {
        sv x = sv_parse(ver); char upper[64];
        if (c < 0 || !x.ok) return 0;
        if (op[0] == '^') {
            if (base.m[0] > 0) snprintf(upper, sizeof upper, "%ld.0.0", base.m[0] + 1);
            else if (base.m[1] > 0) snprintf(upper, sizeof upper, "0.%ld.0", base.m[1] + 1);
            else snprintf(upper, sizeof upper, "0.0.%ld", base.m[2] + 1);
        } else snprintf(upper, sizeof upper, "%ld.%ld.0", base.m[0], base.m[1] + 1);
        return bbf_version_cmp(ver, upper) < 0 && (x.pre[0] == 0 || base.pre[0] != 0);
    }
    return 0;
}
int bbf_version_satisfies(const char *version, const char *constraint) {
    char buf[256]; char *alt, *save_alt;
    if (!bbf_version_valid(version)) return 0;
    if (!constraint || !*constraint) return 1;
    bbf_strlcpy(buf, constraint, sizeof buf);
    alt = buf;
    while (alt) {
        char *next = strstr(alt, "||"), *tok; int all = 1;
        if (next) { *next = 0; save_alt = next + 2; } else save_alt = NULL;
        for (tok = strtok(alt, " "); tok; tok = strtok(NULL, " ")) if (!clause_ok(version, tok)) { all = 0; }
        if (all) return 1;
        alt = save_alt;
    }
    return 0;
}

/* ------------------------------------------------------------------ data roots */
int bbf_paths_init(bbf_paths *p, const char *base, bbf_error *err) {
    static const char *sub[BBF_ROOT_COUNT] = { "", "user", "packages", "shared", "cache", "temp", "logs", "backups" };
    char b[1024]; int i;
    memset(p, 0, sizeof *p);
    if (base && *base) bbf_strlcpy(b, base, sizeof b);
    else {
        char flag[1100]; bbf_path_join(flag, sizeof flag, bbf_exe_dir(), "portable.flag");
        if (bbf_exists(flag)) { bbf_path_join(b, sizeof b, bbf_exe_dir(), "BlueberryData"); p->portable = 1; }
        else {
#ifdef _WIN32
            const char *la = getenv("LOCALAPPDATA");
            if (!la) return bbf_err(err, BBF_E_IO, "paths", "LOCALAPPDATA not set");
            bbf_path_join(b, sizeof b, la, "Blueberry");
#else
            const char *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME"); char t[1024];
            if (x) bbf_path_join(b, sizeof b, x, "blueberry");
            else { snprintf(t, sizeof t, "%s/.local/share", h ? h : "/tmp"); bbf_path_join(b, sizeof b, t, "blueberry"); }
#endif
        }
    }
    for (i = 0; i < BBF_ROOT_COUNT; i++) {
        if (i == 0) bbf_strlcpy(p->root[0], b, sizeof p->root[0]);
        else bbf_path_join(p->root[i], sizeof p->root[i], b, sub[i]);
        if (bbf_mkdirs(p->root[i])) return bbf_err(err, BBF_E_IO, "paths", "cannot create %s", p->root[i]);
    }
    return BBF_OK;
}
const char *bbf_root(const bbf_paths *p, bbf_root_kind k) { return p->root[k]; }
