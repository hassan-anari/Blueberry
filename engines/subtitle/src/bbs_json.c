/* JSON writing (insertion order and RFC 8785 JCS), SHA-256(JCS) and strict validation helpers. I-SUBTITLE, PH06-I01.
 * JCS follows tools/contracts/contractlib.py canonical(): objects with keys sorted by UTF-16 code units, strings with
 * the minimal JSON escapes (\" \\ \b \f \n \r \t, other C0 as \u00xx lowercase), numbers in the ECMAScript
 * Number::toString form of the shortest round-trip digits, integral values written as integers. */
#include "bbs_internal.h"
#include "bbs_sha256.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void bbs_buf_put(bbs_buf *b, const char *s, size_t n) {
    if (b->oom) return;
    if (b->n + n + 1 > b->cap) {
        size_t nc = b->cap ? b->cap : 4096;
        while (nc < b->n + n + 1) nc *= 2;
        char *p = (char *)realloc(b->p, nc);
        if (!p) { b->oom = 1; return; }
        b->p = p; b->cap = nc;
    }
    memcpy(b->p + b->n, s, n); b->n += n; b->p[b->n] = 0;
}
void bbs_buf_puts(bbs_buf *b, const char *s) { bbs_buf_put(b, s, strlen(s)); }
void bbs_buf_printf(bbs_buf *b, const char *fmt, ...) {
    char tmp[1024]; va_list ap; va_start(ap, fmt); int n = vsnprintf(tmp, sizeof tmp, fmt, ap); va_end(ap);
    if (n < 0) return;
    if ((size_t)n < sizeof tmp) { bbs_buf_put(b, tmp, (size_t)n); return; }
    char *big = (char *)malloc((size_t)n + 1); if (!big) { b->oom = 1; return; }
    va_start(ap, fmt); vsnprintf(big, (size_t)n + 1, fmt, ap); va_end(ap);
    bbs_buf_put(b, big, (size_t)n); free(big);
}
void bbs_buf_free(bbs_buf *b) { free(b->p); b->p = NULL; b->n = b->cap = 0; }

/* ECMAScript Number::toString of the shortest round-trip decimal digits of x (mirrors contractlib._es_number) */
int bbs_es_number(double x, char *out, size_t cap) {
    if (!isfinite(x)) return -1;
    if (x == 0) { snprintf(out, cap, "0"); return 0; }
    const char *sign = x < 0 ? "-" : ""; double ax = fabs(x);
    char tmp[64]; int prec;
    for (prec = 1; prec <= 17; prec++) { snprintf(tmp, sizeof tmp, "%.*e", prec - 1, ax); if (strtod(tmp, NULL) == ax) break; }
    /* tmp = d.ddddde[+-]XX */
    char digits[32]; int nd = 0; const char *p = tmp;
    for (; *p && *p != 'e'; p++) if (*p >= '0' && *p <= '9') digits[nd++] = *p;
    digits[nd] = 0;
    int e10 = atoi(p + 1);
    while (nd > 1 && digits[nd - 1] == '0') digits[--nd] = 0;
    int k = nd, n = e10 + 1;
    char body[64];
    if (k <= n && n <= 21) { snprintf(body, sizeof body, "%s%.*s", digits, n - k, "000000000000000000000"); }
    else if (0 < n && n <= 21) { snprintf(body, sizeof body, "%.*s.%s", n, digits, digits + n); }
    else if (-6 < n && n <= 0) { snprintf(body, sizeof body, "0.%.*s%s", -n, "000000", digits); }
    else { int e = n - 1; snprintf(body, sizeof body, "%c%s%s%se%c%d", digits[0], k > 1 ? "." : "", k > 1 ? digits + 1 : "", "", e >= 0 ? '+' : '-', e < 0 ? -e : e); }
    snprintf(out, cap, "%s%s", sign, body);
    return 0;
}

static void put_number(bbs_buf *b, double d) {
    char t[64];
    if (d == floor(d) && fabs(d) <= 9007199254740992.0) { snprintf(t, sizeof t, "%lld", (long long)d); bbs_buf_puts(b, t); return; }
    if (bbs_es_number(d, t, sizeof t)) { bbs_buf_puts(b, "null"); return; }
    bbs_buf_puts(b, t);
}
static void put_string(bbs_buf *b, const char *s) {
    bbs_buf_put(b, "\"", 1);
    const char *run = s;
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s; const char *esc = NULL; char u[8];
        switch (c) {
        case '"': esc = "\\\""; break; case '\\': esc = "\\\\"; break; case '\b': esc = "\\b"; break; case '\f': esc = "\\f"; break;
        case '\n': esc = "\\n"; break; case '\r': esc = "\\r"; break; case '\t': esc = "\\t"; break;
        default: if (c < 0x20) { snprintf(u, sizeof u, "\\u%04x", c); esc = u; }
        }
        if (esc) { bbs_buf_put(b, run, (size_t)(s - run)); bbs_buf_puts(b, esc); run = s + 1; }
    }
    bbs_buf_put(b, run, (size_t)(s - run));
    bbs_buf_put(b, "\"", 1);
}
/* UTF-16 code unit comparison of two UTF-8 keys */
static int next_u16(const unsigned char **p, uint16_t *pend) {
    if (*pend) { int v = *pend; *pend = 0; return v; }
    const unsigned char *u = *p; uint32_t c;
    if (!u[0]) return -1;
    if (u[0] < 0x80) { c = u[0]; *p += 1; }
    else if ((u[0] & 0xE0) == 0xC0) { c = ((uint32_t)(u[0] & 0x1F) << 6) | (u[1] & 0x3F); *p += 2; }
    else if ((u[0] & 0xF0) == 0xE0) { c = ((uint32_t)(u[0] & 0x0F) << 12) | ((uint32_t)(u[1] & 0x3F) << 6) | (u[2] & 0x3F); *p += 3; }
    else { c = ((uint32_t)(u[0] & 0x07) << 18) | ((uint32_t)(u[1] & 0x3F) << 12) | ((uint32_t)(u[2] & 0x3F) << 6) | (u[3] & 0x3F); *p += 4; }
    if (c >= 0x10000) { c -= 0x10000; *pend = (uint16_t)(0xDC00 | (c & 0x3FF)); return (int)(0xD800 | (c >> 10)); }
    return (int)c;
}
static int cmp_u16(const char *a, const char *b) {
    const unsigned char *pa = (const unsigned char *)a, *pb = (const unsigned char *)b; uint16_t ea = 0, eb = 0;
    for (;;) { int x = next_u16(&pa, &ea), y = next_u16(&pb, &eb); if (x != y) return x < y ? -1 : 1; if (x < 0) return 0; }
}
static int cmp_items(const void *a, const void *b) { return cmp_u16((*(const cJSON *const *)a)->string, (*(const cJSON *const *)b)->string); }

int bbs_json_write(bbs_buf *b, const cJSON *v, int canonical) {
    if (!v) { bbs_buf_puts(b, "null"); return 0; }
    if (cJSON_IsNull(v)) bbs_buf_puts(b, "null");
    else if (cJSON_IsTrue(v)) bbs_buf_puts(b, "true");
    else if (cJSON_IsFalse(v)) bbs_buf_puts(b, "false");
    else if (cJSON_IsNumber(v)) { if (!isfinite(v->valuedouble)) return -1; put_number(b, v->valuedouble); }
    else if (cJSON_IsString(v)) put_string(b, v->valuestring);
    else if (cJSON_IsArray(v)) {
        bbs_buf_put(b, "[", 1); int first = 1; const cJSON *x;
        cJSON_ArrayForEach(x, v) { if (!first) bbs_buf_put(b, ",", 1); first = 0; if (bbs_json_write(b, x, canonical)) return -1; }
        bbs_buf_put(b, "]", 1);
    } else if (cJSON_IsObject(v)) {
        int n = cJSON_GetArraySize(v);
        const cJSON **items = (const cJSON **)malloc(sizeof(cJSON *) * (size_t)(n + 1));
        if (!items) { b->oom = 1; return -1; }
        int i = 0; const cJSON *x; cJSON_ArrayForEach(x, v) items[i++] = x;
        if (canonical) qsort(items, (size_t)n, sizeof *items, cmp_items);
        bbs_buf_put(b, "{", 1);
        for (i = 0; i < n; i++) {
            if (i) bbs_buf_put(b, ",", 1);
            put_string(b, items[i]->string); bbs_buf_put(b, ":", 1);
            if (bbs_json_write(b, items[i], canonical)) { free(items); return -1; }
        }
        bbs_buf_put(b, "}", 1);
        free(items);
    } else return -1;
    return b->oom ? -1 : 0;
}

int bbs_jcs_sha256(const cJSON *v, char hex[65]) {
    bbs_buf b = {0};
    if (bbs_json_write(&b, v, 1) || b.oom) { bbs_buf_free(&b); return -1; }
    bb_sha256_hex(b.p ? b.p : "", b.n, hex);
    bbs_buf_free(&b);
    return 0;
}

/* ---------------------------------------------------------------- validation */
int bbs_v_fail(bbs_v *v, const char *path, const char *fmt, ...) {
    if (!v->bad && v->err && v->cap) {
        char m[400]; va_list ap; va_start(ap, fmt); vsnprintf(m, sizeof m, fmt, ap); va_end(ap);
        snprintf(v->err, v->cap, "%s: %s", path, m);
    }
    v->bad = 1;
    return -1;
}
static int in_list(const char *k, const char *const *l) { for (; l && *l; l++) if (!strcmp(k, *l)) return 1; return 0; }
int bbs_v_keys(bbs_v *v, const cJSON *o, const char *path, const char *const *req, const char *const *opt) {
    if (!cJSON_IsObject(o)) return bbs_v_fail(v, path, "must be an object");
    const cJSON *x;
    cJSON_ArrayForEach(x, o) if (!in_list(x->string, req) && !in_list(x->string, opt)) return bbs_v_fail(v, path, "unknown key '%s'", x->string);
    for (; req && *req; req++) if (!cJSON_GetObjectItemCaseSensitive(o, *req)) return bbs_v_fail(v, path, "missing required key '%s'", *req);
    /* duplicate keys: cJSON keeps both; the schema (and JCS) cannot represent them */
    cJSON_ArrayForEach(x, o) { const cJSON *y = x->next; for (; y; y = y->next) if (!strcmp(x->string, y->string)) return bbs_v_fail(v, path, "duplicate key '%s'", x->string); }
    return 0;
}
static int type_ok(const cJSON *x, int mask) {
    return ((mask & BJ_NULL) && cJSON_IsNull(x)) || ((mask & BJ_BOOL) && cJSON_IsBool(x)) || ((mask & BJ_NUM) && cJSON_IsNumber(x)) ||
           ((mask & BJ_STR) && cJSON_IsString(x)) || ((mask & BJ_ARR) && cJSON_IsArray(x)) || ((mask & BJ_OBJ) && cJSON_IsObject(x));
}
const cJSON *bbs_v_get(bbs_v *v, const cJSON *o, const char *path, const char *key, int mask) {
    const cJSON *x = cJSON_GetObjectItemCaseSensitive(o, key);
    if (!x) { bbs_v_fail(v, path, "missing '%s'", key); return NULL; }
    if (!type_ok(x, mask)) { bbs_v_fail(v, path, "'%s' has the wrong type", key); return NULL; }
    return x;
}
int bbs_v_int(bbs_v *v, const cJSON *o, const char *path, const char *key, int64_t lo, int64_t hi, int64_t *out) {
    const cJSON *x = bbs_v_get(v, o, path, key, BJ_NUM);
    if (!x) return -1;
    double d = x->valuedouble;
    if (!isfinite(d) || d != floor(d)) return bbs_v_fail(v, path, "'%s' must be an integer", key);
    if (d < (double)lo || d > (double)hi) return bbs_v_fail(v, path, "'%s' out of range [%lld, %lld]", key, (long long)lo, (long long)hi);
    if (out) *out = (int64_t)d;
    return 0;
}
int bbs_v_num(bbs_v *v, const cJSON *o, const char *path, const char *key, double lo, double hi, double *out) {
    const cJSON *x = bbs_v_get(v, o, path, key, BJ_NUM);
    if (!x) return -1;
    double d = x->valuedouble;
    if (!isfinite(d) || d < lo || d > hi) return bbs_v_fail(v, path, "'%s' out of range [%g, %g]", key, lo, hi);
    if (out) *out = d;
    return 0;
}
int bbs_utf8_valid(const char *s) {
    const unsigned char *u = (const unsigned char *)s;
    while (*u) {
        if (u[0] < 0x80) { u++; continue; }
        int n = (u[0] & 0xE0) == 0xC0 ? 2 : (u[0] & 0xF0) == 0xE0 ? 3 : (u[0] & 0xF8) == 0xF0 ? 4 : 0;
        if (!n) return 0;
        uint32_t c = u[0] & (n == 2 ? 0x1F : n == 3 ? 0x0F : 0x07);
        for (int i = 1; i < n; i++) { if ((u[i] & 0xC0) != 0x80) return 0; c = (c << 6) | (u[i] & 0x3F); }
        if ((n == 2 && c < 0x80) || (n == 3 && c < 0x800) || (n == 4 && (c < 0x10000 || c > 0x10FFFF)) || (c >= 0xD800 && c <= 0xDFFF)) return 0;
        u += n;
    }
    return 1;
}
int bbs_utf8_cps(const char *s) { int n = 0; for (const unsigned char *u = (const unsigned char *)s; *u; u++) if ((*u & 0xC0) != 0x80) n++; return n; }
const char *bbs_v_str(bbs_v *v, const cJSON *o, const char *path, const char *key, int min_cp, int max_cp, int (*pat)(const char *)) {
    const cJSON *x = bbs_v_get(v, o, path, key, BJ_STR);
    if (!x) return NULL;
    const char *s = x->valuestring;
    if (!bbs_utf8_valid(s)) { bbs_v_fail(v, path, "'%s' is not valid UTF-8", key); return NULL; }
    int n = bbs_utf8_cps(s);
    if (n < min_cp || (max_cp >= 0 && n > max_cp)) { bbs_v_fail(v, path, "'%s' length %d outside [%d, %d]", key, n, min_cp, max_cp); return NULL; }
    if (pat && !pat(s)) { bbs_v_fail(v, path, "'%s' has an invalid format", key); return NULL; }
    return s;
}

static int all_of(const char *s, size_t lo, size_t hi, const char *set) {
    size_t n = strlen(s); if (n < lo || n > hi) return 0;
    for (size_t i = 0; i < n; i++) if (!strchr(set, s[i])) return 0;
    return 1;
}
static const char HEX[] = "0123456789abcdef";
int bbs_pat_uuid(const char *s) {
    if (strlen(s) != 36) return 0;
    for (int i = 0; i < 36; i++) {
        if (i == 8 || i == 13 || i == 18 || i == 23) { if (s[i] != '-') return 0; }
        else if (!strchr(HEX, s[i]) || !s[i]) return 0;
    }
    return strcmp(s, "00000000-0000-0000-0000-000000000000") != 0;
}
int bbs_pat_sha256(const char *s) { return all_of(s, 64, 64, HEX); }
static int is_lower(char c) { return c >= 'a' && c <= 'z'; }
static int is_alnum(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }
int bbs_pat_lang(const char *s) {   /* ^[a-z]{2,3}(-[A-Za-z0-9]{2,8})?$ */
    int i = 0; while (is_lower(s[i])) i++;
    if (i < 2 || i > 3) return 0;
    if (!s[i]) return 1;
    if (s[i] != '-') return 0;
    int j = 0; i++; while (is_alnum(s[i + j])) j++;
    return j >= 2 && j <= 8 && !s[i + j];
}
static int prefixed_digits(const char *s, char p) { return s[0] == p && all_of(s + 1, 6, 9, "0123456789"); }
int bbs_pat_word_id(const char *s) { return prefixed_digits(s, 'w'); }
int bbs_pat_seg_id(const char *s) { return prefixed_digits(s, 's'); }
int bbs_pat_cue_id(const char *s) { return prefixed_digits(s, 'c'); }
int bbs_pat_color(const char *s) { return s[0] == '#' && all_of(s + 1, 8, 8, HEX); }
static const char PKG[] = "abcdefghijklmnopqrstuvwxyz0123456789._-";
int bbs_pat_pkg_id(const char *s) { return all_of(s, 1, 128, PKG); }
int bbs_pat_engine_id(const char *s) { return all_of(s, 1, 64, PKG); }
int bbs_pat_template_id(const char *s) { return all_of(s, 1, 96, PKG); }
int bbs_pat_semver(const char *s) {   /* ^[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.-]+)?$ */
    int parts = 0;
    for (;;) { int d = 0; while (*s >= '0' && *s <= '9') { s++; d++; } if (!d) return 0; parts++;
        if (parts < 3) { if (*s != '.') return 0; s++; } else break; }
    if (!*s) return 1;
    if (*s != '-' || !s[1]) return 0;
    for (s++; *s; s++) if (!is_alnum(*s) && *s != '.' && *s != '-') return 0;
    return 1;
}
int bbs_pat_utc(const char *s) {   /* YYYY-MM-DDTHH:MM:SS(.f{1,3})?Z */
    int Y, M, D, h, m, sec, n = 0;
    if (strlen(s) < 20 || sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d%n", &Y, &M, &D, &h, &m, &sec, &n) != 6 || n != 19) return 0;
    for (int i = 0; i < 19; i++) { if (i == 4 || i == 7) { if (s[i] != '-') return 0; } else if (i == 10) { if (s[i] != 'T') return 0; }
        else if (i == 13 || i == 16) { if (s[i] != ':') return 0; } else if (s[i] < '0' || s[i] > '9') return 0; }
    if (M < 1 || M > 12 || D < 1 || D > 31 || h > 23 || m > 59 || sec > 59) return 0;
    const char *p = s + 19;
    if (*p == '.') { int k = 0; p++; while (*p >= '0' && *p <= '9') { p++; k++; } if (k < 1 || k > 3) return 0; }
    return p[0] == 'Z' && !p[1];
}
int bbs_pat_safe_name(const char *s) {
    /* common.v1.json SafeFileName: 1..255 code points, none of \ / : * ? " < > | or C0 controls, no trailing dot/space,
     * not a Windows device name (CON PRN AUX NUL COM0-9 LPT0-9, optionally followed by an extension) */
    size_t n = strlen(s);
    if (!n || bbs_utf8_cps(s) > 255) return 0;
    for (const unsigned char *u = (const unsigned char *)s; *u; u++)
        if (*u < 0x20 || strchr("<>:\"/\\|?*", *u)) return 0;
    if (s[n - 1] == '.' || s[n - 1] == ' ') return 0;
    char st[5] = {0}; size_t k = 0;
    while (s[k] && s[k] != '.' && k < 4) { char c = s[k]; st[k] = (char)(c >= 'a' && c <= 'z' ? c - 32 : c); k++; }
    if (s[k] && s[k] != '.') return 1;
    if (k == 3 && (!strcmp(st, "CON") || !strcmp(st, "PRN") || !strcmp(st, "AUX") || !strcmp(st, "NUL"))) return 0;
    if (k == 4 && (!strncmp(st, "COM", 3) || !strncmp(st, "LPT", 3)) && st[3] >= '0' && st[3] <= '9') return 0;
    return 1;
}
