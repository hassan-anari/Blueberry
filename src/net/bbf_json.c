/* Minimal strict JSON reader (internal). Owner: A-CORE. PH03-CR-001. See bbf_json.h. */
#include "bbf_json.h"
#include <stdlib.h>
#include <string.h>

#define BJ_CHUNK 4096

typedef struct bj_block { struct bj_block *next; size_t used, cap; } bj_block;
struct bj_doc { bj_block *blocks; bj_val *root; };

typedef struct bj_p {
    const char *p, *end;
    int depth, max_depth;
    bj_doc *d;
    const char *why;
} bj_p;

static void *arena(bj_doc *d, size_t n) {
    bj_block *b = d->blocks;
    char *r;
    n = (n + 7) & ~(size_t)7;
    if (!b || b->cap - b->used < n) {
        size_t cap = n > BJ_CHUNK ? n : BJ_CHUNK;
        b = (bj_block *)malloc(sizeof(bj_block) + cap);
        if (!b) return NULL;
        b->used = 0;
        b->cap = cap;
        b->next = d->blocks;
        d->blocks = b;
    }
    r = (char *)(b + 1) + b->used;     /* sizeof(bj_block) is a multiple of 8 on every supported target */
    b->used += n;
    memset(r, 0, n);
    return r;
}

static void ws(bj_p *p) { while (p->p < p->end && (*p->p == ' ' || *p->p == '\t' || *p->p == '\n' || *p->p == '\r')) p->p++; }

int bj_utf8_valid(const char *s, size_t n) {
    const unsigned char *u = (const unsigned char *)s;
    size_t i = 0;
    while (i < n) {
        unsigned c = u[i];
        if (c < 0x80) { i++; continue; }
        if (c >= 0xC2 && c <= 0xDF) {
            if (i + 1 >= n || (u[i + 1] & 0xC0) != 0x80) return 0;
            i += 2;
        } else if (c >= 0xE0 && c <= 0xEF) {
            if (i + 2 >= n || (u[i + 1] & 0xC0) != 0x80 || (u[i + 2] & 0xC0) != 0x80) return 0;
            if (c == 0xE0 && u[i + 1] < 0xA0) return 0;          /* overlong */
            if (c == 0xED && u[i + 1] >= 0xA0) return 0;         /* surrogate */
            i += 3;
        } else if (c >= 0xF0 && c <= 0xF4) {
            if (i + 3 >= n || (u[i + 1] & 0xC0) != 0x80 || (u[i + 2] & 0xC0) != 0x80 || (u[i + 3] & 0xC0) != 0x80) return 0;
            if (c == 0xF0 && u[i + 1] < 0x90) return 0;
            if (c == 0xF4 && u[i + 1] >= 0x90) return 0;
            i += 4;
        } else {
            return 0;
        }
    }
    return 1;
}

static int hex4(const char *s, unsigned *out) {
    unsigned v = 0;
    int i;
    for (i = 0; i < 4; i++) {
        char c = s[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') v |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= (unsigned)(c - 'A' + 10);
        else return 0;
    }
    *out = v;
    return 1;
}

static size_t put_utf8(char *o, unsigned cp) {
    if (cp < 0x80) { o[0] = (char)cp; return 1; }
    if (cp < 0x800) { o[0] = (char)(0xC0 | (cp >> 6)); o[1] = (char)(0x80 | (cp & 0x3F)); return 2; }
    if (cp < 0x10000) { o[0] = (char)(0xE0 | (cp >> 12)); o[1] = (char)(0x80 | ((cp >> 6) & 0x3F)); o[2] = (char)(0x80 | (cp & 0x3F)); return 3; }
    o[0] = (char)(0xF0 | (cp >> 18)); o[1] = (char)(0x80 | ((cp >> 12) & 0x3F)); o[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); o[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

/* *p->p == '"' */
static int str(bj_p *p, const char **out, size_t *outn) {
    const char *s = ++p->p, *q;
    size_t n = 0;
    char *o;
    int esc = 0;
    for (q = s; q < p->end && *q != '"'; q++) {
        unsigned char c = (unsigned char)*q;
        if (c < 0x20) { p->why = "control character in string"; return 0; }
        if (c == '\\') { esc = 1; q++; if (q >= p->end) break; }
    }
    if (q >= p->end) { p->why = "unterminated string"; return 0; }
    if (!esc) {
        if (!bj_utf8_valid(s, (size_t)(q - s))) { p->why = "invalid UTF-8"; return 0; }
        o = (char *)arena(p->d, (size_t)(q - s) + 1);
        if (!o) { p->why = "out of memory"; return 0; }
        memcpy(o, s, (size_t)(q - s));
        *out = o;
        *outn = (size_t)(q - s);
        p->p = q + 1;
        return 1;
    }
    o = (char *)arena(p->d, (size_t)(q - s) + 1);
    if (!o) { p->why = "out of memory"; return 0; }
    {
        const char *r = s;
        while (r < q) {
            if (*r != '\\') {
                const char *t = r;
                while (t < q && *t != '\\') t++;
                if (!bj_utf8_valid(r, (size_t)(t - r))) { p->why = "invalid UTF-8"; return 0; }
                memcpy(o + n, r, (size_t)(t - r));
                n += (size_t)(t - r);
                r = t;
                continue;
            }
            r++;
            switch (*r) {
                case '"': o[n++] = '"'; r++; break;
                case '\\': o[n++] = '\\'; r++; break;
                case '/': o[n++] = '/'; r++; break;
                case 'b': o[n++] = '\b'; r++; break;
                case 'f': o[n++] = '\f'; r++; break;
                case 'n': o[n++] = '\n'; r++; break;
                case 'r': o[n++] = '\r'; r++; break;
                case 't': o[n++] = '\t'; r++; break;
                case 'u': {
                    unsigned cp, lo;
                    if (q - r < 5 || !hex4(r + 1, &cp)) { p->why = "bad \\u escape"; return 0; }
                    r += 5;
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        if (q - r < 6 || r[0] != '\\' || r[1] != 'u' || !hex4(r + 2, &lo) || lo < 0xDC00 || lo > 0xDFFF) { p->why = "unpaired surrogate"; return 0; }
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        r += 6;
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        p->why = "unpaired surrogate";
                        return 0;
                    }
                    n += put_utf8(o + n, cp);    /* a 6-byte escape never expands past its own length */
                    break;
                }
                default: p->why = "bad escape"; return 0;
            }
        }
    }
    o[n] = 0;
    *out = o;
    *outn = n;
    p->p = q + 1;
    return 1;
}

static int num(bj_p *p) {
    const char *s = p->p;
    if (p->p < p->end && *p->p == '-') p->p++;
    if (p->p >= p->end) return 0;
    if (*p->p == '0') p->p++;
    else if (*p->p >= '1' && *p->p <= '9') { while (p->p < p->end && *p->p >= '0' && *p->p <= '9') p->p++; }
    else return 0;
    if (p->p < p->end && *p->p == '.') {
        p->p++;
        if (p->p >= p->end || *p->p < '0' || *p->p > '9') return 0;
        while (p->p < p->end && *p->p >= '0' && *p->p <= '9') p->p++;
    }
    if (p->p < p->end && (*p->p == 'e' || *p->p == 'E')) {
        p->p++;
        if (p->p < p->end && (*p->p == '+' || *p->p == '-')) p->p++;
        if (p->p >= p->end || *p->p < '0' || *p->p > '9') return 0;
        while (p->p < p->end && *p->p >= '0' && *p->p <= '9') p->p++;
    }
    return p->p > s;
}

static bj_val *value(bj_p *p);

static int lit(bj_p *p, const char *w) {
    size_t n = strlen(w);
    if ((size_t)(p->end - p->p) < n || memcmp(p->p, w, n) != 0) return 0;
    p->p += n;
    return 1;
}

static bj_val *value(bj_p *p) {
    bj_val *v;
    ws(p);
    if (p->p >= p->end) { p->why = "unexpected end"; return NULL; }
    v = (bj_val *)arena(p->d, sizeof *v);
    if (!v) { p->why = "out of memory"; return NULL; }
    v->raw = p->p;
    switch (*p->p) {
        case '{': case '[': {
            int obj = *p->p == '{';
            bj_val **tail = &v->child;
            if (++p->depth > p->max_depth) { p->why = "nesting too deep"; return NULL; }
            v->type = obj ? BJ_OBJ : BJ_ARR;
            p->p++;
            ws(p);
            /* empty container: leave this nesting level too (PH04-AB-M1 F-M1-01 = CR-002 I01: the early break leaked one
             * depth level per empty [] / {}, so documents with many empty members were refused as "nesting too deep") */
            if (p->p < p->end && *p->p == (obj ? '}' : ']')) { p->p++; p->depth--; break; }
            for (;;) {
                bj_val *c;
                const char *k = NULL, *mstart;
                size_t kn = 0;
                ws(p);
                mstart = p->p;
                if (obj) {
                    const bj_val *it;
                    if (p->p >= p->end || *p->p != '"') { p->why = "member name expected"; return NULL; }
                    if (!str(p, &k, &kn)) return NULL;
                    for (it = v->child; it; it = it->next)
                        if (it->keylen == kn && memcmp(it->key, k, kn) == 0) { p->why = "duplicate member name"; return NULL; }
                    ws(p);
                    if (p->p >= p->end || *p->p != ':') { p->why = "':' expected"; return NULL; }
                    p->p++;
                }
                if (!(c = value(p))) return NULL;
                c->key = k;
                c->keylen = kn;
                c->member_raw = mstart;
                c->member_rawlen = (size_t)(c->raw + c->rawlen - mstart);
                *tail = c;
                tail = &c->next;
                ws(p);
                if (p->p < p->end && *p->p == ',') { p->p++; continue; }
                if (p->p < p->end && *p->p == (obj ? '}' : ']')) { p->p++; break; }
                p->why = obj ? "',' or '}' expected" : "',' or ']' expected";
                return NULL;
            }
            p->depth--;
            break;
        }
        case '"':
            v->type = BJ_STR;
            if (!str(p, &v->s, &v->n)) return NULL;
            break;
        case 't': if (!lit(p, "true")) { p->why = "bad literal"; return NULL; } v->type = BJ_TRUE; break;
        case 'f': if (!lit(p, "false")) { p->why = "bad literal"; return NULL; } v->type = BJ_FALSE; break;
        case 'n': if (!lit(p, "null")) { p->why = "bad literal"; return NULL; } v->type = BJ_NULL; break;
        default:
            if (!num(p)) { p->why = "bad value"; return NULL; }
            v->type = BJ_NUM;
            v->s = v->raw;
            v->n = (size_t)(p->p - v->raw);
            break;
    }
    v->rawlen = (size_t)(p->p - v->raw);
    return v;
}

bj_doc *bj_parse(const char *buf, size_t len, int max_depth, bbf_error *err) {
    bj_p p;
    bj_doc *d;
    if (!buf) { bbf_err(err, BBF_E_FORMAT, "json", "no input"); return NULL; }
    d = (bj_doc *)calloc(1, sizeof *d);
    if (!d) { bbf_err(err, BBF_E_INTERNAL, "json", "out of memory"); return NULL; }
    memset(&p, 0, sizeof p);
    p.p = buf;
    p.end = buf + len;
    p.max_depth = max_depth > 0 ? max_depth : 64;
    p.d = d;
    d->root = value(&p);
    if (d->root) {
        ws(&p);
        if (p.p != p.end) { d->root = NULL; p.why = "trailing data"; }
    }
    if (!d->root) {
        bbf_err(err, BBF_E_FORMAT, "json", "malformed JSON (%s at byte %ld)", p.why ? p.why : "?", (long)(p.p - buf));
        bj_free(d);
        return NULL;
    }
    return d;
}

void bj_free(bj_doc *d) {
    bj_block *b, *n;
    if (!d) return;
    for (b = d->blocks; b; b = n) { n = b->next; free(b); }
    free(d);
}

const bj_val *bj_root(const bj_doc *d) { return d ? d->root : NULL; }

const bj_val *bj_get(const bj_val *obj, const char *key) {
    const bj_val *c;
    size_t kn;
    if (!obj || obj->type != BJ_OBJ || !key) return NULL;
    kn = strlen(key);
    for (c = obj->child; c; c = c->next) if (c->keylen == kn && memcmp(c->key, key, kn) == 0) return c;
    return NULL;
}

int bj_is(const bj_val *v, int type) { return v && v->type == type; }

int bj_int(const bj_val *v, int64_t *out) {
    size_t i = 0;
    int neg = 0;
    uint64_t r = 0;
    if (!v || v->type != BJ_NUM) return 0;
    if (v->s[0] == '-') { neg = 1; i = 1; }
    for (; i < v->n; i++) {
        char c = v->s[i];
        if (c < '0' || c > '9') return 0;
        if (r > (UINT64_MAX - 9) / 10) return 0;
        r = r * 10 + (uint64_t)(c - '0');
    }
    if (!neg && r > (uint64_t)INT64_MAX) return 0;
    if (neg && r > (uint64_t)INT64_MAX + 1) return 0;
    if (out) *out = neg ? (int64_t)(0 - r) : (int64_t)r;
    return 1;
}

const char *bj_str(const bj_val *v) { return v && v->type == BJ_STR ? v->s : NULL; }

int bj_escape(char *out, size_t cap, const char *s) {
    size_t n = 0;
    static const char hx[] = "0123456789abcdef";
    if (cap < 3) return 0;
    out[n++] = '"';
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        char e = 0;
        if (c == '"') e = '"'; else if (c == '\\') e = '\\'; else if (c == '\n') e = 'n'; else if (c == '\r') e = 'r'; else if (c == '\t') e = 't';
        if (e) { if (n + 3 >= cap) return 0; out[n++] = '\\'; out[n++] = e; }
        else if (c < 0x20) { if (n + 7 >= cap) return 0; out[n++] = '\\'; out[n++] = 'u'; out[n++] = '0'; out[n++] = '0'; out[n++] = hx[c >> 4]; out[n++] = hx[c & 15]; }
        else { if (n + 2 >= cap) return 0; out[n++] = (char)c; }
    }
    if (n + 2 > cap) return 0;
    out[n++] = '"';
    out[n] = 0;
    return 1;
}

int bj_is_uuid(const char *s) { return s && bbf_uuid_is_canonical(s) && strcmp(s, "00000000-0000-0000-0000-000000000000") != 0; }
