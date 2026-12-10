/* RFC 8785 JSON Canonicalization Scheme, UTF-8 helpers and the proposal digest (owner: L-AGENT-UI).
 * Input is parsed with the Core strict reader (src/net/bbf_json.h: UTF-8 validated, duplicate names refused). Output:
 * members sorted by their names' UTF-16 code units, no insignificant whitespace, strings with the minimal JCS escapes
 * (", \, and control characters as \b \t \n \f \r or \u00xx lowercase), numbers in the ECMAScript Number serialisation. */
#include "bb_agent.h"
#include "bbf_json.h"
#include "bbf/bbf_crypto.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int bb_ag_utf8_valid(const char *s, size_t n) { return bj_utf8_valid(s, n); }

int bb_ag_utf8_boundary(const char *s, size_t n, size_t off) {
    if (off == 0 || off == n) return 1;
    if (off > n) return 0;
    return (((unsigned char)s[off]) & 0xC0) != 0x80;
}

/* strict: the Agent action / proposal number domain (PH04-AB-M1-R01 R3, QA-M1-F04): an integer literal outside the
 * IEEE-754 safe range |v| <= 2^53-1 is refused (unsafe = 1) instead of being canonicalised as the nearest double, since the
 * server keeps such integers exact and the two representations would disagree. */
typedef struct jb { char *p; size_t n, cap; int bad; int strict, unsafe; } jb;

static void put(jb *b, const char *s, size_t n) {
    if (b->bad) return;
    if (b->n + n + 1 > b->cap) {
        size_t c = b->cap ? b->cap : 256;
        char *q;
        while (c < b->n + n + 1) c *= 2;
        q = (char *)realloc(b->p, c);
        if (!q) { b->bad = 1; return; }
        b->p = q;
        b->cap = c;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}
static void puts_(jb *b, const char *s) { put(b, s, strlen(s)); }

static void put_str(jb *b, const char *s, size_t n) {
    size_t i, start = 0;
    put(b, "\"", 1);
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        const char *esc = NULL;
        char u[8];
        if (c == '"') esc = "\\\"";
        else if (c == '\\') esc = "\\\\";
        else if (c == '\b') esc = "\\b";
        else if (c == '\t') esc = "\\t";
        else if (c == '\n') esc = "\\n";
        else if (c == '\f') esc = "\\f";
        else if (c == '\r') esc = "\\r";
        else if (c < 0x20) { snprintf(u, sizeof u, "\\u%04x", c); esc = u; }
        if (esc) {
            put(b, s + start, i - start);
            puts_(b, esc);
            start = i + 1;
        }
    }
    put(b, s + start, n - start);
    put(b, "\"", 1);
}

/* ECMAScript Number::toString for a finite double (RFC 8785 §3.2.2.3) */
int bb_ag_num_unsafe_int(const char *raw, size_t n);
int bb_ag_num_unsafe_int(const char *raw, size_t n) {
    size_t i, start = 0, nd;
    if (!raw || !n) return 0;
    for (i = 0; i < n; i++) if (raw[i] == '.' || raw[i] == 'e' || raw[i] == 'E') return 0;   /* not an integer literal */
    if (raw[0] == '-') start = 1;
    while (start < n && raw[start] == '0' && start + 1 < n) start++;
    nd = n - start;
    if (nd < 16) return 0;                       /* < 10^15 */
    if (nd > 16) return 1;                       /* >= 10^16 > 2^53-1 */
    return memcmp(raw + start, "9007199254740991", 16) > 0;
}

static int put_num(jb *b, const bj_val *v) {
    int64_t iv;
    char buf[64], digits[32];
    double d;
    int prec, k, n, e, i;
    if (b->strict && bb_ag_num_unsafe_int(v->raw, v->rawlen)) { b->unsafe = 1; return 0; }
    if (bj_int(v, &iv) && (iv <= 9007199254740991LL && iv >= -9007199254740991LL)) {
        snprintf(buf, sizeof buf, "%lld", (long long)iv);
        puts_(b, buf);
        return 1;
    }
    {
        char tmp[64];
        size_t l = v->rawlen < sizeof tmp - 1 ? v->rawlen : sizeof tmp - 1;
        memcpy(tmp, v->raw, l);
        tmp[l] = 0;
        d = strtod(tmp, NULL);
    }
    if (!isfinite(d)) return 0;
    if (d == 0) { puts_(b, "0"); return 1; }
    if (d < 0) { put(b, "-", 1); d = -d; }
    /* shortest round-trip digits */
    for (prec = 1; prec <= 17; prec++) {
        snprintf(buf, sizeof buf, "%.*e", prec - 1, d);
        if (strtod(buf, NULL) == d) break;
    }
    /* buf = "D.DDDDe[+-]XX" -> digits and exponent */
    n = 0;
    for (i = 0; buf[i] && buf[i] != 'e'; i++) if (buf[i] >= '0' && buf[i] <= '9') digits[n++] = buf[i];
    digits[n] = 0;
    while (n > 1 && digits[n - 1] == '0') digits[--n] = 0;
    e = atoi(strchr(buf, 'e') + 1);
    k = n;
    n = e + 1;   /* ES: value = digits x 10^(n-k) */
    if (k <= n && n <= 21) {
        put(b, digits, (size_t)k);
        for (i = 0; i < n - k; i++) put(b, "0", 1);
    } else if (0 < n && n <= 21) {
        put(b, digits, (size_t)n);
        put(b, ".", 1);
        put(b, digits + n, (size_t)(k - n));
    } else if (-6 < n && n <= 0) {
        put(b, "0.", 2);
        for (i = 0; i < -n; i++) put(b, "0", 1);
        put(b, digits, (size_t)k);
    } else {
        put(b, digits, 1);
        if (k > 1) { put(b, ".", 1); put(b, digits + 1, (size_t)(k - 1)); }
        snprintf(buf, sizeof buf, "e%c%d", n - 1 >= 0 ? '+' : '-', n - 1 >= 0 ? n - 1 : -(n - 1));
        puts_(b, buf);
    }
    return 1;
}

/* UTF-16 code unit comparison of two UTF-8 strings */
static unsigned next_cp(const unsigned char **p, const unsigned char *end) {
    const unsigned char *s = *p;
    unsigned c = *s;
    int extra = c < 0x80 ? 0 : c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
    unsigned cp = extra == 0 ? c : extra == 1 ? (c & 0x1F) : extra == 2 ? (c & 0x0F) : (c & 0x07);
    int i;
    for (i = 1; i <= extra && s + i < end; i++) cp = (cp << 6) | (s[i] & 0x3F);
    *p = s + 1 + extra;
    return cp;
}
static int cmp16(const char *a, size_t an, const char *b, size_t bn) {
    const unsigned char *pa = (const unsigned char *)a, *ea = pa + an, *pb = (const unsigned char *)b, *eb = pb + bn;
    unsigned qa[2], qb[2];
    int na = 0, nb = 0, ia = 0, ib = 0;
    for (;;) {
        unsigned ua, ub;
        if (ia >= na) {
            if (pa >= ea) { na = -1; } else {
                unsigned cp = next_cp(&pa, ea);
                if (cp >= 0x10000) { cp -= 0x10000; qa[0] = 0xD800 + (cp >> 10); qa[1] = 0xDC00 + (cp & 0x3FF); na = 2; }
                else { qa[0] = cp; na = 1; }
                ia = 0;
            }
        }
        if (ib >= nb) {
            if (pb >= eb) { nb = -1; } else {
                unsigned cp = next_cp(&pb, eb);
                if (cp >= 0x10000) { cp -= 0x10000; qb[0] = 0xD800 + (cp >> 10); qb[1] = 0xDC00 + (cp & 0x3FF); nb = 2; }
                else { qb[0] = cp; nb = 1; }
                ib = 0;
            }
        }
        if (na < 0 || nb < 0) return na < 0 ? (nb < 0 ? 0 : -1) : 1;
        ua = qa[ia++];
        ub = qb[ib++];
        if (ua != ub) return ua < ub ? -1 : 1;
    }
}

static int emit(jb *b, const bj_val *v, int depth) {
    if (depth > 64) return 0;
    switch (v->type) {
        case BJ_NULL: puts_(b, "null"); return 1;
        case BJ_TRUE: puts_(b, "true"); return 1;
        case BJ_FALSE: puts_(b, "false"); return 1;
        case BJ_NUM: return put_num(b, v);
        case BJ_STR: put_str(b, v->s, v->n); return 1;
        case BJ_ARR: {
            const bj_val *c;
            int first = 1;
            put(b, "[", 1);
            for (c = v->child; c; c = c->next) {
                if (!first) put(b, ",", 1);
                first = 0;
                if (!emit(b, c, depth + 1)) return 0;
            }
            put(b, "]", 1);
            return 1;
        }
        case BJ_OBJ: {
            const bj_val *c, *m[512];
            int n = 0, i, j;
            for (c = v->child; c; c = c->next) { if (n >= 512) return 0; m[n++] = c; }
            for (i = 1; i < n; i++) {   /* insertion sort by UTF-16 code units (n is small) */
                const bj_val *x = m[i];
                for (j = i - 1; j >= 0 && cmp16(m[j]->key, m[j]->keylen, x->key, x->keylen) > 0; j--) m[j + 1] = m[j];
                m[j + 1] = x;
            }
            put(b, "{", 1);
            for (i = 0; i < n; i++) {
                if (i) put(b, ",", 1);
                put_str(b, m[i]->key, m[i]->keylen);
                put(b, ":", 1);
                if (!emit(b, m[i], depth + 1)) return 0;
            }
            put(b, "}", 1);
            return 1;
        }
        default: return 0;
    }
}

static char *jcs_val_ex(const bj_val *v, size_t *out_len, int strict, int *unsafe) {
    jb b = { 0, 0, 0, 0, 0, 0 };
    b.strict = strict;
    if (!emit(&b, v, 0) || b.bad || !b.p) { if (unsafe) *unsafe = b.unsafe; free(b.p); return NULL; }
    if (out_len) *out_len = b.n;
    return b.p;
}
static char *jcs_val(const bj_val *v, size_t *out_len) { return jcs_val_ex(v, out_len, 0, NULL); }

char *bb_ag_jcs(const char *in, size_t n, size_t *out_len) {
    bbf_error e;
    bj_doc *d = bj_parse(in, n, 64, &e);
    char *r;
    if (!d) return NULL;
    r = jcs_val(bj_root(d), out_len);
    bj_free(d);
    return r;
}

int bb_ag_jcs_sha256(const char *in, size_t n, char out[BB_AG_SHA]) {
    size_t l = 0;
    char *c = bb_ag_jcs(in, n, &l);
    if (!c) return -1;
    bbf_sha256_hex(c, l, out);
    free(c);
    return 0;
}

int bb_ag_jcs_sha256_agent(const char *in, size_t n, char out[BB_AG_SHA]) {
    bbf_error e;
    bj_doc *d = bj_parse(in, n, 64, &e);
    size_t l = 0;
    int unsafe = 0;
    char *c;
    if (!d) return -1;
    c = jcs_val_ex(bj_root(d), &l, 1, &unsafe);
    bj_free(d);
    if (!c) return unsafe ? -2 : -1;
    bbf_sha256_hex(c, l, out);
    free(c);
    return 0;
}

int bb_ag_proposal_digest(const char *json, size_t n, char out[BB_AG_SHA]) {
    bbf_error e;
    bj_doc *d = bj_parse(json, n, 64, &e);
    const bj_val *root, *scope, *tool, *ops, *exp;
    jb b = { 0, 0, 0, 0, 1, 0 };   /* proposal path: strict Agent number domain */
    int ok;
    if (!d) return -1;
    root = bj_root(d);
    scope = bj_get(root, "scope");
    tool = bj_get(root, "tool");
    ops = bj_get(root, "ops");
    exp = bj_get(root, "expires_at");
    ok = scope && tool && ops && exp && bj_is(scope, BJ_OBJ) && bj_is(tool, BJ_STR) && bj_is(ops, BJ_ARR) && bj_is(exp, BJ_STR);
    /* keys in UTF-16 order: expires_at, ops, scope, tool */
    if (ok) {
        put(&b, "{\"expires_at\":", 14);
        ok &= emit(&b, exp, 1);
        puts_(&b, ",\"ops\":");
        ok &= emit(&b, ops, 1);
        puts_(&b, ",\"scope\":");
        ok &= emit(&b, scope, 1);
        puts_(&b, ",\"tool\":");
        ok &= emit(&b, tool, 1);
        put(&b, "}", 1);
    }
    bj_free(d);
    if (!ok || b.bad || !b.p) { free(b.p); return b.unsafe ? -2 : -1; }
    bbf_sha256_hex(b.p, b.n, out);
    free(b.p);
    return 0;
}

/* SHA-256(JCS(value)) of an already parsed value (model use) */
int bb_ag__jcs_val_sha(const void *val, char out[BB_AG_SHA]);
int bb_ag__jcs_val_sha(const void *val, char out[BB_AG_SHA]) {
    size_t l = 0;
    char *c = jcs_val((const bj_val *)val, &l);
    if (!c) return -1;
    bbf_sha256_hex(c, l, out);
    free(c);
    return 0;
}
char *bb_ag__jcs_val(const void *val, size_t *out_len);
char *bb_ag__jcs_val(const void *val, size_t *out_len) { return jcs_val((const bj_val *)val, out_len); }
