/* A-CORE private RFC 8785 (JCS) canonical form over bj_val (see bbf_jcs.h). PH03-CR002-I01. */
#include "bbf_jcs.h"
#include "bbf/bbf_core.h"
#include "bbf/bbf_crypto.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct jbuf { char *p; size_t n, cap; int bad; } jbuf;

static void put(jbuf *b, const char *s, size_t n) {
    if (b->bad) return;
    if (b->n + n + 1 > b->cap) {
        size_t nc = b->cap ? b->cap : 256;
        char *np;
        while (nc < b->n + n + 1) nc *= 2;
        np = (char *)bbf_alloc(nc);
        if (!np) { b->bad = BBF_E_INTERNAL; return; }
        if (b->p) { memcpy(np, b->p, b->n); bbf_free(b->p); }
        b->p = np; b->cap = nc;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}
static void puts_(jbuf *b, const char *s) { put(b, s, strlen(s)); }

static void jstr(jbuf *b, const char *s, size_t n) {
    size_t i, start = 0;
    char esc[8];
    put(b, "\"", 1);
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        const char *r = NULL;
        if (c == '"') r = "\\\"";
        else if (c == '\\') r = "\\\\";
        else if (c == '\b') r = "\\b";
        else if (c == '\t') r = "\\t";
        else if (c == '\n') r = "\\n";
        else if (c == '\f') r = "\\f";
        else if (c == '\r') r = "\\r";
        else if (c < 0x20) { snprintf(esc, sizeof esc, "\\u%04x", c); r = esc; }
        if (r) { put(b, s + start, i - start); puts_(b, r); start = i + 1; }
    }
    put(b, s + start, n - start);
    put(b, "\"", 1);
}

/* ECMAScript Number::toString of a finite double (RFC 8785 §3.2.2.3) */
static void esnum(jbuf *b, double x) {
    char e[40], ds[24], out[64];
    int prec, k = 0, n, exp10, i;
    char *p;
    if (!(x == x) || x > 1.7976931348623157e308 || x < -1.7976931348623157e308) { b->bad = BBF_E_FORMAT; return; }
    if (x == 0) { puts_(b, "0"); return; }
    if (x < 0) { puts_(b, "-"); x = -x; }
    for (prec = 0; prec < 17; prec++) {
        snprintf(e, sizeof e, "%.*e", prec, x);
        if (strtod(e, NULL) == x) break;
    }
    for (p = e; *p && *p != 'e'; p++) if (*p >= '0' && *p <= '9' && k < 22) ds[k++] = *p;
    ds[k] = 0;
    exp10 = atoi(p + 1);
    while (k > 1 && ds[k - 1] == '0') ds[--k] = 0;
    n = exp10 + 1;
    if (k <= n && n <= 21) {
        snprintf(out, sizeof out, "%s", ds);
        for (i = k; i < n; i++) strcat(out, "0");
    } else if (0 < n && n <= 21) {
        memcpy(out, ds, (size_t)n); out[n] = '.'; strcpy(out + n + 1, ds + n);
    } else if (-6 < n && n <= 0) {
        strcpy(out, "0.");
        for (i = 0; i < -n; i++) strcat(out, "0");
        strcat(out, ds);
    } else {
        int ee = n - 1;
        out[0] = ds[0]; out[1] = 0;
        if (k > 1) { strcat(out, "."); strcat(out, ds + 1); }
        snprintf(out + strlen(out), sizeof out - strlen(out), "e%c%d", ee >= 0 ? '+' : '-', ee >= 0 ? ee : -ee);
    }
    puts_(b, out);
}

static int u8len(const unsigned char *p, const unsigned char *end) {
    if (p >= end) return 0;
    if (p[0] < 0x80) return 1;
    if ((p[0] & 0xE0) == 0xC0) return end - p >= 2 ? 2 : 1;
    if ((p[0] & 0xF0) == 0xE0) return end - p >= 3 ? 3 : 1;
    if ((p[0] & 0xF8) == 0xF0) return end - p >= 4 ? 4 : 1;
    return 1;
}
static unsigned cp_at(const unsigned char *p, int l) {
    return l == 1 ? p[0] : l == 2 ? ((p[0] & 0x1Fu) << 6) | (p[1] & 0x3Fu)
         : l == 3 ? ((p[0] & 0x0Fu) << 12) | ((p[1] & 0x3Fu) << 6) | (p[2] & 0x3Fu)
                  : ((p[0] & 0x07u) << 18) | ((p[1] & 0x3Fu) << 12) | ((p[2] & 0x3Fu) << 6) | (p[3] & 0x3Fu);
}
/* UTF-16 code-unit order of two UTF-8 strings */
static int u16cmp(const char *a, size_t al, const char *b, size_t bl) {
    size_t i = 0, j = 0;
    while (i < al && j < bl) {
        const unsigned char *pa = (const unsigned char *)a + i, *pb = (const unsigned char *)b + j;
        int la = u8len(pa, (const unsigned char *)a + al), lb = u8len(pb, (const unsigned char *)b + bl), na, nb, x;
        unsigned ca = cp_at(pa, la), cb = cp_at(pb, lb), ua[2], ub[2];
        if (ca >= 0x10000) { ua[0] = 0xD800 + ((ca - 0x10000) >> 10); ua[1] = 0xDC00 + ((ca - 0x10000) & 0x3FF); na = 2; } else { ua[0] = ca; na = 1; }
        if (cb >= 0x10000) { ub[0] = 0xD800 + ((cb - 0x10000) >> 10); ub[1] = 0xDC00 + ((cb - 0x10000) & 0x3FF); nb = 2; } else { ub[0] = cb; nb = 1; }
        for (x = 0; x < na && x < nb; x++) if (ua[x] != ub[x]) return ua[x] < ub[x] ? -1 : 1;
        if (na != nb) return na < nb ? -1 : 1;
        i += (size_t)la; j += (size_t)lb;
    }
    if (i < al) return 1;
    if (j < bl) return -1;
    return 0;
}

static int is_int_literal(const char *s, size_t n) {
    size_t i;
    for (i = 0; i < n; i++) if (s[i] == '.' || s[i] == 'e' || s[i] == 'E') return 0;
    return 1;
}

static void canon(jbuf *b, const bj_val *v, int depth) {
    const bj_val *c;
    if (b->bad) return;
    if (depth > 128) { b->bad = BBF_E_FORMAT; return; }
    switch (v->type) {
    case BJ_NULL: puts_(b, "null"); return;
    case BJ_TRUE: puts_(b, "true"); return;
    case BJ_FALSE: puts_(b, "false"); return;
    case BJ_STR: jstr(b, v->s, v->n); return;
    case BJ_NUM: {
        const char *s = v->raw ? v->raw : v->s;
        size_t n = v->raw ? v->rawlen : v->n;
        char tmp[512];
        if (is_int_literal(s, n)) {
            if (n == 2 && s[0] == '-' && s[1] == '0') puts_(b, "0");
            else put(b, s, n);
        } else {
            if (n >= sizeof tmp) { b->bad = BBF_E_FORMAT; return; }
            memcpy(tmp, s, n); tmp[n] = 0;
            esnum(b, strtod(tmp, NULL));
        }
        return;
    }
    case BJ_ARR:
        puts_(b, "[");
        for (c = v->child; c; c = c->next) { if (c != v->child) puts_(b, ","); canon(b, c, depth + 1); }
        puts_(b, "]");
        return;
    case BJ_OBJ: {
        size_t cnt = 0, i, a;
        const bj_val **ord;
        for (c = v->child; c; c = c->next) cnt++;
        ord = (const bj_val **)bbf_alloc((cnt ? cnt : 1) * sizeof *ord);
        if (!ord) { b->bad = BBF_E_INTERNAL; return; }
        for (i = 0, c = v->child; c; c = c->next) ord[i++] = c;
        for (a = 1; a < cnt; a++) {
            const bj_val *t = ord[a];
            size_t k = a;
            while (k > 0 && u16cmp(ord[k - 1]->key, ord[k - 1]->keylen, t->key, t->keylen) > 0) { ord[k] = ord[k - 1]; k--; }
            ord[k] = t;
        }
        puts_(b, "{");
        for (i = 0; i < cnt; i++) {
            if (i) puts_(b, ",");
            jstr(b, ord[i]->key, ord[i]->keylen);
            puts_(b, ":");
            canon(b, ord[i], depth + 1);
        }
        puts_(b, "}");
        bbf_free((void *)ord);
        return;
    }
    default: b->bad = BBF_E_FORMAT; return;
    }
}

char *bbf_jcs_text(const bj_val *v) {
    jbuf b;
    memset(&b, 0, sizeof b);
    if (!v) return NULL;
    put(&b, "", 0);
    canon(&b, v, 0);
    if (b.bad) { bbf_free(b.p); return NULL; }
    return b.p;
}

int bbf_jcs_sha256(const bj_val *v, char out[65]) {
    jbuf b;
    out[0] = 0;
    if (!v) return BBF_E_ARG;
    memset(&b, 0, sizeof b);
    put(&b, "", 0);
    canon(&b, v, 0);
    if (b.bad) { bbf_free(b.p); return b.bad; }
    bbf_sha256_hex(b.p, b.n, out);
    bbf_free(b.p);
    return BBF_OK;
}

int bbf_jcs_equal(const bj_val *a, const bj_val *b) {
    char *x, *y;
    int eq;
    if (!a || !b) return 0;
    x = bbf_jcs_text(a); y = bbf_jcs_text(b);
    eq = x && y && !strcmp(x, y);
    bbf_free(x); bbf_free(y);
    return eq;
}
