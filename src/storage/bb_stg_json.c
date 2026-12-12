/* C-STORAGE strict JSON reader + RFC 8785 canonical serialiser (see bb_stg_json.h). New for Phase 03. */
#include "bb_stg_json.h"
#include "bb_stg_internal.h"
#include "bbf/bbf_crypto.h"
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct jp { const unsigned char *p, *end, *base; int depth; char *err; size_t errcap; } jp;

static void jerr(jp *j, const char *m) { if (j->err && j->errcap && !j->err[0]) bbf_strlcpy(j->err, m, j->errcap); }
static void ws(jp *j) { while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r')) j->p++; }

static bb_json *node(bb_json_type t) {
    bb_json *n = (bb_json *)bbf_alloc(sizeof *n);
    if (n) { memset(n, 0, sizeof *n); n->t = t; }
    return n;
}

void bb_json_free(bb_json *j) {
    size_t i;
    if (!j) return;
    for (i = 0; i < j->n; i++) { bb_json_free(j->v[i]); if (j->keys) bbf_free(j->keys[i]); }
    bbf_free(j->v); bbf_free(j->keys); bbf_free(j->klen); bbf_free(j->s); bbf_free(j->num);
    bbf_free(j);
}

static int push(bb_json *c, char *key, size_t klen, bb_json *v) {
    if (c->n == c->cap) {
        size_t nc = c->cap ? c->cap * 2 : 4;
        bb_json **nv = (bb_json **)bbf_alloc(nc * sizeof *nv);
        char **nk = NULL;
        size_t *nl = NULL;
        if (!nv) return 0;
        if (c->t == BB_JOBJ) {
            nk = (char **)bbf_alloc(nc * sizeof *nk);
            nl = (size_t *)bbf_alloc(nc * sizeof *nl);
            if (!nk || !nl) { bbf_free(nv); bbf_free(nk); bbf_free(nl); return 0; }
            if (c->n) { memcpy(nk, c->keys, c->n * sizeof *nk); memcpy(nl, c->klen, c->n * sizeof *nl); }
            bbf_free(c->keys); bbf_free(c->klen); c->keys = nk; c->klen = nl;
        }
        if (c->n) memcpy(nv, c->v, c->n * sizeof *nv);
        bbf_free(c->v); c->v = nv; c->cap = nc;
    }
    if (c->t == BB_JOBJ) { c->keys[c->n] = key; c->klen[c->n] = klen; }
    c->v[c->n++] = v;
    return 1;
}

/* ---------------------------------------------------------------- strings (UTF-8 validated, escapes decoded) */
static int hex4(jp *j, unsigned *out) {
    unsigned v = 0;
    int i;
    if (j->end - j->p < 4) return 0;
    for (i = 0; i < 4; i++) {
        unsigned c = j->p[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= c - '0';
        else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
        else return 0;
    }
    j->p += 4;
    *out = v;
    return 1;
}
static void put_utf8(bb_stg_buf *b, unsigned cp) {
    char t[5];
    if (cp < 0x80) { t[0] = (char)cp; t[1] = 0; }
    else if (cp < 0x800) { t[0] = (char)(0xC0 | (cp >> 6)); t[1] = (char)(0x80 | (cp & 0x3F)); t[2] = 0; }
    else if (cp < 0x10000) { t[0] = (char)(0xE0 | (cp >> 12)); t[1] = (char)(0x80 | ((cp >> 6) & 0x3F)); t[2] = (char)(0x80 | (cp & 0x3F)); t[3] = 0; }
    else { t[0] = (char)(0xF0 | (cp >> 18)); t[1] = (char)(0x80 | ((cp >> 12) & 0x3F)); t[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); t[3] = (char)(0x80 | (cp & 0x3F)); t[4] = 0; }
    bb_stg_buf_add(b, t);
}
/* length of one valid UTF-8 sequence at p (no overlongs, no surrogates, <= U+10FFFF), 0 when invalid */
static int utf8_len(const unsigned char *p, const unsigned char *end) {
    unsigned c = p[0];
    if (c < 0x80) return 1;
    if (c >= 0xC2 && c <= 0xDF) return (end - p >= 2 && (p[1] & 0xC0) == 0x80) ? 2 : 0;
    if (c >= 0xE0 && c <= 0xEF) {
        if (end - p < 3 || (p[1] & 0xC0) != 0x80 || (p[2] & 0xC0) != 0x80) return 0;
        if (c == 0xE0 && p[1] < 0xA0) return 0;
        if (c == 0xED && p[1] >= 0xA0) return 0;   /* UTF-16 surrogates */
        return 3;
    }
    if (c >= 0xF0 && c <= 0xF4) {
        if (end - p < 4 || (p[1] & 0xC0) != 0x80 || (p[2] & 0xC0) != 0x80 || (p[3] & 0xC0) != 0x80) return 0;
        if (c == 0xF0 && p[1] < 0x90) return 0;
        if (c == 0xF4 && p[1] >= 0x90) return 0;
        return 4;
    }
    return 0;
}
static char *pstring(jp *j, size_t *len) {
    bb_stg_buf b;
    memset(&b, 0, sizeof b);
    j->p++;   /* opening quote */
    bb_stg_buf_add(&b, "");
    while (j->p < j->end) {
        unsigned c = *j->p;
        if (c == '"') {
            char *s;
            j->p++;
            *len = b.n;
            s = bb_stg_buf_take(&b);
            if (!s) jerr(j, "out of memory");
            return s;
        }
        if (c < 0x20) { jerr(j, "control character in string"); break; }
        if (c == '\\') {
            unsigned cp, lo;
            j->p++;
            if (j->p >= j->end) break;
            c = *j->p++;
            switch (c) {
            case '"': bb_stg_buf_add(&b, "\""); break;
            case '\\': bb_stg_buf_add(&b, "\\"); break;
            case '/': bb_stg_buf_add(&b, "/"); break;
            case 'b': bb_stg_buf_add(&b, "\b"); break;
            case 'f': bb_stg_buf_add(&b, "\f"); break;
            case 'n': bb_stg_buf_add(&b, "\n"); break;
            case 'r': bb_stg_buf_add(&b, "\r"); break;
            case 't': bb_stg_buf_add(&b, "\t"); break;
            case 'u':
                if (!hex4(j, &cp)) { jerr(j, "bad \\u escape"); goto fail; }
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    if (j->end - j->p < 6 || j->p[0] != '\\' || j->p[1] != 'u') { jerr(j, "lone surrogate"); goto fail; }
                    j->p += 2;
                    if (!hex4(j, &lo) || lo < 0xDC00 || lo > 0xDFFF) { jerr(j, "lone surrogate"); goto fail; }
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                } else if (cp >= 0xDC00 && cp <= 0xDFFF) { jerr(j, "lone surrogate"); goto fail; }
                if (cp == 0) { jerr(j, "NUL in string"); goto fail; }
                put_utf8(&b, cp);
                break;
            default: jerr(j, "bad escape"); goto fail;
            }
            continue;
        }
        {
            int l = utf8_len(j->p, j->end);
            char t[5];
            if (!l) { jerr(j, "invalid UTF-8"); goto fail; }
            memcpy(t, j->p, (size_t)l); t[l] = 0;
            bb_stg_buf_add(&b, t);
            j->p += l;
        }
    }
    jerr(j, "unterminated string");
fail:
    bbf_free(b.p);
    return NULL;
}

/* ---------------------------------------------------------------- values */
static bb_json *pvalue(jp *j);

static bb_json *pnumber(jp *j) {
    const unsigned char *s = j->p;
    int is_int = 1;
    bb_json *n;
    double d;
    char tmp[400];
    if (j->p < j->end && *j->p == '-') j->p++;
    if (j->p >= j->end) { jerr(j, "bad number"); return NULL; }
    if (*j->p == '0') j->p++;
    else if (*j->p >= '1' && *j->p <= '9') while (j->p < j->end && *j->p >= '0' && *j->p <= '9') j->p++;
    else { jerr(j, "bad number"); return NULL; }
    if (j->p < j->end && *j->p == '.') {
        is_int = 0; j->p++;
        if (j->p >= j->end || *j->p < '0' || *j->p > '9') { jerr(j, "bad number"); return NULL; }
        while (j->p < j->end && *j->p >= '0' && *j->p <= '9') j->p++;
    }
    if (j->p < j->end && (*j->p == 'e' || *j->p == 'E')) {
        is_int = 0; j->p++;
        if (j->p < j->end && (*j->p == '+' || *j->p == '-')) j->p++;
        if (j->p >= j->end || *j->p < '0' || *j->p > '9') { jerr(j, "bad number"); return NULL; }
        while (j->p < j->end && *j->p >= '0' && *j->p <= '9') j->p++;
    }
    if ((size_t)(j->p - s) >= sizeof tmp) { jerr(j, "number too long"); return NULL; }
    memcpy(tmp, s, (size_t)(j->p - s)); tmp[j->p - s] = 0;
    if (!is_int) {
        d = strtod(tmp, NULL);
        if (!isfinite(d)) { jerr(j, "non-finite number"); return NULL; }
    }
    n = node(BB_JNUM);
    if (!n) return NULL;
    n->num = bbf_strdup(tmp);
    n->is_int = is_int;
    if (!n->num) { bbf_free(n); return NULL; }
    return n;
}

static bb_json *pcontainer(jp *j, int obj) {
    bb_json *c = node(obj ? BB_JOBJ : BB_JARR);
    if (!c) return NULL;
    if (++j->depth > BB_JSON_MAX_DEPTH) { jerr(j, "nesting too deep"); bbf_free(c); return NULL; }
    j->p++;
    ws(j);
    if (j->p < j->end && *j->p == (obj ? '}' : ']')) { j->p++; j->depth--; return c; }
    for (;;) {
        char *key = NULL;
        size_t klen = 0, i;
        bb_json *v;
        ws(j);
        if (obj) {
            if (j->p >= j->end || *j->p != '"') { jerr(j, "expected member name"); goto fail; }
            key = pstring(j, &klen);
            if (!key) goto fail;
            for (i = 0; i < c->n; i++)
                if (c->klen[i] == klen && !memcmp(c->keys[i], key, klen)) { jerr(j, "duplicate member name"); bbf_free(key); goto fail; }
            ws(j);
            if (j->p >= j->end || *j->p != ':') { jerr(j, "expected ':'"); bbf_free(key); goto fail; }
            j->p++;
        }
        v = pvalue(j);
        if (!v) { bbf_free(key); goto fail; }
        if (!push(c, key, klen, v)) { bbf_free(key); bb_json_free(v); jerr(j, "out of memory"); goto fail; }
        ws(j);
        if (j->p < j->end && *j->p == ',') { j->p++; continue; }
        if (j->p < j->end && *j->p == (obj ? '}' : ']')) { j->p++; j->depth--; return c; }
        jerr(j, obj ? "expected ',' or '}'" : "expected ',' or ']'");
        goto fail;
    }
fail:
    bb_json_free(c);
    return NULL;
}

static bb_json *pvalue_raw(jp *j);
static bb_json *pvalue(jp *j) {
    const unsigned char *start;
    bb_json *v;
    ws(j);
    start = j->p;
    v = pvalue_raw(j);
    if (v) { v->off = (size_t)(start - j->base); v->len = (size_t)(j->p - start); }
    return v;
}
static bb_json *pvalue_raw(jp *j) {
    if (j->p >= j->end) { jerr(j, "unexpected end"); return NULL; }
    switch (*j->p) {
    case '{': return pcontainer(j, 1);
    case '[': return pcontainer(j, 0);
    case '"': {
        bb_json *n = node(BB_JSTR);
        if (!n) return NULL;
        n->s = pstring(j, &n->slen);
        if (!n->s) { bbf_free(n); return NULL; }
        return n;
    }
    case 't': if (j->end - j->p >= 4 && !memcmp(j->p, "true", 4)) { j->p += 4; return node(BB_JTRUE); } break;
    case 'f': if (j->end - j->p >= 5 && !memcmp(j->p, "false", 5)) { j->p += 5; return node(BB_JFALSE); } break;
    case 'n': if (j->end - j->p >= 4 && !memcmp(j->p, "null", 4)) { j->p += 4; return node(BB_JNULL); } break;
    default:
        if (*j->p == '-' || (*j->p >= '0' && *j->p <= '9')) return pnumber(j);
    }
    jerr(j, "unexpected token");
    return NULL;
}

bb_json *bb_json_parse(const char *text, size_t len, char *err, size_t errcap) {
    jp j;
    bb_json *v;
    if (err && errcap) err[0] = 0;
    if (!text) { if (err && errcap) bbf_strlcpy(err, "NULL text", errcap); return NULL; }
    if (len > BB_JSON_MAX_BYTES) { if (err && errcap) bbf_strlcpy(err, "document too large", errcap); return NULL; }
    j.p = (const unsigned char *)text; j.base = j.p; j.end = j.p + len; j.depth = 0; j.err = err; j.errcap = errcap;
    if (len >= 3 && j.p[0] == 0xEF && j.p[1] == 0xBB && j.p[2] == 0xBF) { jerr(&j, "byte order mark"); return NULL; }
    v = pvalue(&j);
    if (!v) return NULL;
    ws(&j);
    if (j.p != j.end) { jerr(&j, "trailing data"); bb_json_free(v); return NULL; }
    return v;
}

/* ---------------------------------------------------------------- accessors */
const bb_json *bb_json_get(const bb_json *o, const char *key) {
    size_t i, kl;
    if (!o || o->t != BB_JOBJ || !key) return NULL;
    kl = strlen(key);
    for (i = 0; i < o->n; i++) if (o->klen[i] == kl && !memcmp(o->keys[i], key, kl)) return o->v[i];
    return NULL;
}
const char *bb_json_get_str(const bb_json *o, const char *key) {
    const bb_json *v = bb_json_get(o, key);
    return v && v->t == BB_JSTR ? v->s : NULL;
}
int bb_json_get_int(const bb_json *o, const char *key, int64_t *out) {
    const bb_json *v = bb_json_get(o, key);
    char *end = NULL;
    long long x;
    if (!v || v->t != BB_JNUM || !v->is_int || strlen(v->num) > 20) return 0;
    x = strtoll(v->num, &end, 10);
    if (!end || *end) return 0;
    if ((x == LLONG_MAX || x == LLONG_MIN) && strcmp(v->num, "9223372036854775807") && strcmp(v->num, "-9223372036854775808")) return 0;
    if (out) *out = (int64_t)x;
    return 1;
}
int bb_json_is(const bb_json *o, const char *key, bb_json_type t) {
    const bb_json *v = bb_json_get(o, key);
    if (!v) return 0;
    if (t == BB_JTRUE || t == BB_JFALSE) return v->t == BB_JTRUE || v->t == BB_JFALSE;
    return v->t == t;
}

/* ---------------------------------------------------------------- canonical form */
static void jcs_string(bb_stg_buf *b, const char *s, size_t n) {
    size_t i, start = 0;
    char esc[8];
    bb_stg_buf_add(b, "\"");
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
        if (r) {
            if (i > start) { char *t = (char *)bbf_alloc(i - start + 1); if (!t) { b->oom = 1; return; } memcpy(t, s + start, i - start); t[i - start] = 0; bb_stg_buf_add(b, t); bbf_free(t); }
            bb_stg_buf_add(b, r);
            start = i + 1;
        }
    }
    if (n > start) { char *t = (char *)bbf_alloc(n - start + 1); if (!t) { b->oom = 1; return; } memcpy(t, s + start, n - start); t[n - start] = 0; bb_stg_buf_add(b, t); bbf_free(t); }
    bb_stg_buf_add(b, "\"");
}

/* ECMAScript Number::toString of a finite double (RFC 8785 §3.2.2.3) */
static void es_number(bb_stg_buf *b, double x) {
    char e[40], ds[24], out[64];
    int prec, k = 0, n, exp10, i;
    char *p;
    if (x == 0) { bb_stg_buf_add(b, "0"); return; }
    if (x < 0) { bb_stg_buf_add(b, "-"); x = -x; }
    for (prec = 0; prec < 17; prec++) {   /* shortest round-trip digits */
        snprintf(e, sizeof e, "%.*e", prec, x);
        if (strtod(e, NULL) == x) break;
    }
    /* e = d[.ddd]e±XX */
    p = e;
    for (; *p && *p != 'e'; p++) if (*p >= '0' && *p <= '9') ds[k++] = *p;
    ds[k] = 0;
    exp10 = atoi(p + 1);
    while (k > 1 && ds[k - 1] == '0') ds[--k] = 0;
    n = exp10 + 1;   /* position of the decimal point relative to the digits */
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
    bb_stg_buf_add(b, out);
}

/* UTF-16 code-unit order of two UTF-8 strings */
static int utf16_cmp(const char *a, size_t al, const char *b, size_t bl) {
    size_t i = 0, j = 0;
    while (i < al && j < bl) {
        unsigned ca, cb, ua[2], ub[2];
        int la = utf8_len((const unsigned char *)a + i, (const unsigned char *)a + al);
        int lb = utf8_len((const unsigned char *)b + j, (const unsigned char *)b + bl);
        int na, nb, x;
        const unsigned char *pa = (const unsigned char *)a + i, *pb = (const unsigned char *)b + j;
        if (!la) la = 1;
        if (!lb) lb = 1;
        ca = la == 1 ? pa[0] : la == 2 ? ((pa[0] & 0x1Fu) << 6) | (pa[1] & 0x3Fu) : la == 3 ? ((pa[0] & 0x0Fu) << 12) | ((pa[1] & 0x3Fu) << 6) | (pa[2] & 0x3Fu)
             : ((pa[0] & 0x07u) << 18) | ((pa[1] & 0x3Fu) << 12) | ((pa[2] & 0x3Fu) << 6) | (pa[3] & 0x3Fu);
        cb = lb == 1 ? pb[0] : lb == 2 ? ((pb[0] & 0x1Fu) << 6) | (pb[1] & 0x3Fu) : lb == 3 ? ((pb[0] & 0x0Fu) << 12) | ((pb[1] & 0x3Fu) << 6) | (pb[2] & 0x3Fu)
             : ((pb[0] & 0x07u) << 18) | ((pb[1] & 0x3Fu) << 12) | ((pb[2] & 0x3Fu) << 6) | (pb[3] & 0x3Fu);
        if (ca >= 0x10000) { ua[0] = 0xD800 + ((ca - 0x10000) >> 10); ua[1] = 0xDC00 + ((ca - 0x10000) & 0x3FF); na = 2; } else { ua[0] = ca; na = 1; }
        if (cb >= 0x10000) { ub[0] = 0xD800 + ((cb - 0x10000) >> 10); ub[1] = 0xDC00 + ((cb - 0x10000) & 0x3FF); nb = 2; } else { ub[0] = cb; nb = 1; }
        for (x = 0; x < na && x < nb; x++) if (ua[x] != ub[x]) return ua[x] < ub[x] ? -1 : 1;
        if (na != nb) return na < nb ? -1 : 1;   /* cannot differ when all previous units matched; kept for safety */
        i += (size_t)la; j += (size_t)lb;
    }
    if (i < al) return 1;
    if (j < bl) return -1;
    return 0;
}

static void canon(bb_stg_buf *b, const bb_json *j) {
    size_t i;
    switch (j->t) {
    case BB_JNULL: bb_stg_buf_add(b, "null"); return;
    case BB_JTRUE: bb_stg_buf_add(b, "true"); return;
    case BB_JFALSE: bb_stg_buf_add(b, "false"); return;
    case BB_JSTR: jcs_string(b, j->s, j->slen); return;
    case BB_JNUM:
        if (j->is_int) {
            const char *d = j->num;
            if (!strcmp(d, "-0")) d = "0";
            bb_stg_buf_add(b, d);
        } else es_number(b, strtod(j->num, NULL));
        return;
    case BB_JARR:
        bb_stg_buf_add(b, "[");
        for (i = 0; i < j->n; i++) { if (i) bb_stg_buf_add(b, ","); canon(b, j->v[i]); }
        bb_stg_buf_add(b, "]");
        return;
    case BB_JOBJ: {
        size_t *ord = (size_t *)bbf_alloc((j->n ? j->n : 1) * sizeof *ord), a, c;
        if (!ord) { b->oom = 1; return; }
        for (i = 0; i < j->n; i++) ord[i] = i;
        for (a = 1; a < j->n; a++) {   /* insertion sort: member counts are small */
            size_t t = ord[a];
            c = a;
            while (c > 0 && utf16_cmp(j->keys[ord[c - 1]], j->klen[ord[c - 1]], j->keys[t], j->klen[t]) > 0) { ord[c] = ord[c - 1]; c--; }
            ord[c] = t;
        }
        bb_stg_buf_add(b, "{");
        for (i = 0; i < j->n; i++) {
            if (i) bb_stg_buf_add(b, ",");
            jcs_string(b, j->keys[ord[i]], j->klen[ord[i]]);
            bb_stg_buf_add(b, ":");
            canon(b, j->v[ord[i]]);
        }
        bb_stg_buf_add(b, "}");
        bbf_free(ord);
        return;
    }
    }
}

char *bb_json_canonical(const bb_json *j) {
    bb_stg_buf b;
    memset(&b, 0, sizeof b);
    if (!j) return NULL;
    bb_stg_buf_add(&b, "");
    canon(&b, j);
    return bb_stg_buf_take(&b);
}

int bb_jcs_sha256(const char *text, char out[65]) {
    bb_json *j;
    char *c;
    out[0] = 0;
    if (!text) return BBF_E_ARG;
    j = bb_json_parse(text, strlen(text), NULL, 0);
    if (!j) return BBF_E_FORMAT;
    c = bb_json_canonical(j);
    bb_json_free(j);
    if (!c) return BBF_E_INTERNAL;
    bbf_sha256_hex(c, strlen(c), out);
    bbf_free(c);
    return BBF_OK;
}

int bb_json_equal(const bb_json *a, const bb_json *b) {
    char *ca, *cb;
    int eq;
    if (!a || !b) return a == b;
    ca = bb_json_canonical(a); cb = bb_json_canonical(b);
    eq = ca && cb && !strcmp(ca, cb);
    bbf_free(ca); bbf_free(cb);
    return eq;
}
