#include "bb3d_json.h"
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>

typedef struct {
    bj_doc *doc; const char *p, *end; int line, depth; bj_limits lim;
} bj_parser;

void bj_default_limits(bj_limits *l) { l->max_bytes = 1u << 20; l->max_depth = 32; l->max_nodes = 65536; l->max_string = 4096; }

static int fail(bj_parser *ps, const char *fmt, ...) {
    va_list ap; char msg[200];
    va_start(ap, fmt); vsnprintf(msg, sizeof msg, fmt, ap); va_end(ap);
    if (!ps->doc->error[0]) snprintf(ps->doc->error, sizeof ps->doc->error, "line %d: %s", ps->line, msg);
    return -1;
}
static int new_node(bj_parser *ps, bj_type t) {
    bj_doc *d = ps->doc;
    if (d->n_nodes >= ps->lim.max_nodes) return fail(ps, "too many JSON values (limit %d)", ps->lim.max_nodes);
    if (d->n_nodes == d->cap_nodes) {
        int nc = d->cap_nodes ? d->cap_nodes * 2 : 256;
        bj_node *nn = (bj_node *)realloc(d->nodes, (size_t)nc * sizeof *nn);
        if (!nn) return fail(ps, "out of memory");
        d->nodes = nn; d->cap_nodes = nc;
    }
    memset(&d->nodes[d->n_nodes], 0, sizeof(bj_node));
    d->nodes[d->n_nodes].type = t; d->nodes[d->n_nodes].first = -1; d->nodes[d->n_nodes].next = -1;
    d->nodes[d->n_nodes].line = ps->line;
    return d->n_nodes++;
}
/* strings are stored as offsets during parsing (buffer may move), fixed up at the end */
static long push_bytes(bj_parser *ps, const char *s, size_t n) {
    bj_doc *d = ps->doc; long off;
    if (d->n_strings + n + 1 > d->cap_strings) {
        size_t nc = d->cap_strings ? d->cap_strings * 2 : 4096;
        char *nb;
        while (nc < d->n_strings + n + 1) nc *= 2;
        nb = (char *)realloc(d->strings, nc);
        if (!nb) return -1;
        d->strings = nb; d->cap_strings = nc;
    }
    off = (long)d->n_strings;
    memcpy(d->strings + d->n_strings, s, n); d->n_strings += n; d->strings[d->n_strings++] = 0;
    return off;
}
static void skip_ws(bj_parser *ps) {
    while (ps->p < ps->end) {
        char c = *ps->p;
        if (c == '\n') { ps->line++; ps->p++; }
        else if (c == ' ' || c == '\t' || c == '\r') ps->p++;
        else break;
    }
}
static int utf8_encode(unsigned cp, char *o) {
    if (cp < 0x80) { o[0] = (char)cp; return 1; }
    if (cp < 0x800) { o[0] = (char)(0xC0 | (cp >> 6)); o[1] = (char)(0x80 | (cp & 63)); return 2; }
    if (cp < 0x10000) { o[0] = (char)(0xE0 | (cp >> 12)); o[1] = (char)(0x80 | ((cp >> 6) & 63)); o[2] = (char)(0x80 | (cp & 63)); return 3; }
    o[0] = (char)(0xF0 | (cp >> 18)); o[1] = (char)(0x80 | ((cp >> 12) & 63)); o[2] = (char)(0x80 | ((cp >> 6) & 63)); o[3] = (char)(0x80 | (cp & 63)); return 4;
}
static int hex4(const char *p, unsigned *out) {
    unsigned v = 0; int i;
    for (i = 0; i < 4; i++) {
        char c = p[i]; v <<= 4;
        if (c >= '0' && c <= '9') v |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') v |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= (unsigned)(c - 'A' + 10);
        else return -1;
    }
    *out = v; return 0;
}
/* parse a string at ps->p (which points at '"'); returns string offset or -1 */
static long parse_string(bj_parser *ps) {
    char *tmp; size_t n = 0, cap = 64; long off;
    ps->p++;
    tmp = (char *)malloc(cap);
    if (!tmp) { fail(ps, "out of memory"); return -1; }
    for (;;) {
        unsigned char c;
        if (ps->p >= ps->end) { free(tmp); fail(ps, "unterminated string"); return -1; }
        c = (unsigned char)*ps->p;
        if (n + 8 > cap) { char *nt = (char *)realloc(tmp, cap * 2); if (!nt) { free(tmp); fail(ps, "out of memory"); return -1; } tmp = nt; cap *= 2; }
        if ((int)n > ps->lim.max_string) { free(tmp); fail(ps, "string longer than %d bytes", ps->lim.max_string); return -1; }
        if (c == '"') { ps->p++; break; }
        if (c < 0x20) { free(tmp); fail(ps, "control character in string"); return -1; }
        if (c == '\\') {
            char e;
            if (ps->p + 1 >= ps->end) { free(tmp); fail(ps, "bad escape"); return -1; }
            e = ps->p[1]; ps->p += 2;
            switch (e) {
            case '"': tmp[n++] = '"'; break; case '\\': tmp[n++] = '\\'; break; case '/': tmp[n++] = '/'; break;
            case 'b': tmp[n++] = '\b'; break; case 'f': tmp[n++] = '\f'; break; case 'n': tmp[n++] = '\n'; break;
            case 'r': tmp[n++] = '\r'; break; case 't': tmp[n++] = '\t'; break;
            case 'u': {
                unsigned cp, lo;
                if (ps->end - ps->p < 4 || hex4(ps->p, &cp)) { free(tmp); fail(ps, "bad \\u escape"); return -1; }
                ps->p += 4;
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    if (ps->end - ps->p < 6 || ps->p[0] != '\\' || ps->p[1] != 'u' || hex4(ps->p + 2, &lo) || lo < 0xDC00 || lo > 0xDFFF) { free(tmp); fail(ps, "unpaired surrogate"); return -1; }
                    ps->p += 6; cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                } else if (cp >= 0xDC00 && cp <= 0xDFFF) { free(tmp); fail(ps, "unpaired surrogate"); return -1; }
                if (cp == 0) { free(tmp); fail(ps, "NUL in string"); return -1; }
                n += (size_t)utf8_encode(cp, tmp + n);
                break; }
            default: free(tmp); fail(ps, "bad escape"); return -1;
            }
            continue;
        }
        /* validate UTF-8 sequence */
        if (c < 0x80) { tmp[n++] = (char)c; ps->p++; continue; }
        {
            int len = (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0, i;
            unsigned cp = len == 2 ? (c & 0x1Fu) : len == 3 ? (c & 0x0Fu) : (c & 0x07u);
            if (!len || ps->end - ps->p < len) { free(tmp); fail(ps, "invalid UTF-8"); return -1; }
            for (i = 1; i < len; i++) { unsigned char cc = (unsigned char)ps->p[i]; if ((cc & 0xC0) != 0x80) { free(tmp); fail(ps, "invalid UTF-8"); return -1; } cp = (cp << 6) | (cc & 0x3Fu); }
            if ((len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) || (len == 4 && (cp < 0x10000 || cp > 0x10FFFF)) || (cp >= 0xD800 && cp <= 0xDFFF)) { free(tmp); fail(ps, "invalid UTF-8"); return -1; }
            memcpy(tmp + n, ps->p, (size_t)len); n += (size_t)len; ps->p += len;
        }
    }
    off = push_bytes(ps, tmp, n);
    free(tmp);
    if (off < 0) fail(ps, "out of memory");
    return off;
}
static int parse_value(bj_parser *ps);
static int parse_number(bj_parser *ps) {
    const char *s = ps->p; char buf[64]; size_t n; int id; char *endp;
    if (ps->p < ps->end && *ps->p == '-') ps->p++;
    if (ps->p >= ps->end) return fail(ps, "bad number");
    if (*ps->p == '0') ps->p++;
    else if (*ps->p >= '1' && *ps->p <= '9') { while (ps->p < ps->end && *ps->p >= '0' && *ps->p <= '9') ps->p++; }
    else return fail(ps, "bad number");
    if (ps->p < ps->end && *ps->p == '.') { ps->p++; if (ps->p >= ps->end || *ps->p < '0' || *ps->p > '9') return fail(ps, "bad number"); while (ps->p < ps->end && *ps->p >= '0' && *ps->p <= '9') ps->p++; }
    if (ps->p < ps->end && (*ps->p == 'e' || *ps->p == 'E')) { ps->p++; if (ps->p < ps->end && (*ps->p == '+' || *ps->p == '-')) ps->p++; if (ps->p >= ps->end || *ps->p < '0' || *ps->p > '9') return fail(ps, "bad number"); while (ps->p < ps->end && *ps->p >= '0' && *ps->p <= '9') ps->p++; }
    n = (size_t)(ps->p - s);
    if (n >= sizeof buf) return fail(ps, "number too long");
    memcpy(buf, s, n); buf[n] = 0;
    id = new_node(ps, BJ_NUM); if (id < 0) return -1;
    ps->doc->nodes[id].num = strtod(buf, &endp);
    if (!isfinite(ps->doc->nodes[id].num)) return fail(ps, "number out of range");
    return id;
}
static int lit(bj_parser *ps, const char *w) { size_t n = strlen(w); if ((size_t)(ps->end - ps->p) < n || memcmp(ps->p, w, n)) return 0; ps->p += n; return 1; }
static int parse_value(bj_parser *ps) {
    int id; char c;
    skip_ws(ps);
    if (ps->p >= ps->end) return fail(ps, "unexpected end of input");
    c = *ps->p;
    if (c == '{' || c == '[') {
        int is_obj = c == '{', last = -1;
        if (++ps->depth > ps->lim.max_depth) return fail(ps, "nesting deeper than %d", ps->lim.max_depth);
        id = new_node(ps, is_obj ? BJ_OBJ : BJ_ARR); if (id < 0) return -1;
        ps->p++; skip_ws(ps);
        if (ps->p < ps->end && *ps->p == (is_obj ? '}' : ']')) { ps->p++; ps->depth--; return id; }
        for (;;) {
            long key = -1; int ch;
            skip_ws(ps);
            if (is_obj) {
                if (ps->p >= ps->end || *ps->p != '"') return fail(ps, "expected member name");
                key = parse_string(ps); if (key < 0) return -1;
                skip_ws(ps);
                if (ps->p >= ps->end || *ps->p != ':') return fail(ps, "expected ':'");
                ps->p++;
            }
            ch = parse_value(ps); if (ch < 0) return -1;
            ps->doc->nodes[ch].key = (const char *)(size_t)(key + 1); /* offset+1, 0 = none; fixed later */
            if (is_obj) { /* duplicate-key check (strings still offsets) */
                int k = ps->doc->nodes[id].first;
                while (k >= 0) {
                    if (!strcmp(ps->doc->strings + ((size_t)ps->doc->nodes[k].key - 1), ps->doc->strings + key)) return fail(ps, "duplicate key \"%s\"", ps->doc->strings + key);
                    k = ps->doc->nodes[k].next;
                }
            }
            if (last < 0) ps->doc->nodes[id].first = ch; else ps->doc->nodes[last].next = ch;
            last = ch; ps->doc->nodes[id].count++;
            skip_ws(ps);
            if (ps->p < ps->end && *ps->p == ',') { ps->p++; continue; }
            if (ps->p < ps->end && *ps->p == (is_obj ? '}' : ']')) { ps->p++; break; }
            return fail(ps, is_obj ? "expected ',' or '}'" : "expected ',' or ']'");
        }
        ps->depth--;
        return id;
    }
    if (c == '"') { long off = parse_string(ps); if (off < 0) return -1; id = new_node(ps, BJ_STR); if (id < 0) return -1; ps->doc->nodes[id].str = (const char *)(size_t)(off + 1); return id; }
    if (c == '-' || (c >= '0' && c <= '9')) return parse_number(ps);
    if (lit(ps, "true")) { id = new_node(ps, BJ_BOOL); if (id >= 0) ps->doc->nodes[id].boolean = 1; return id; }
    if (lit(ps, "false")) return new_node(ps, BJ_BOOL);
    if (lit(ps, "null")) return new_node(ps, BJ_NULL);
    return fail(ps, "unexpected character '%c'", c);
}
int bj_parse(bj_doc *doc, const char *text, size_t len, const bj_limits *lim) {
    bj_parser ps; int root, i;
    memset(doc, 0, sizeof *doc);
    memset(&ps, 0, sizeof ps);
    ps.doc = doc; ps.p = text; ps.end = text + len; ps.line = 1;
    if (lim) ps.lim = *lim; else bj_default_limits(&ps.lim);
    if (len > ps.lim.max_bytes) { snprintf(doc->error, sizeof doc->error, "input is %lu bytes, limit %lu", (unsigned long)len, (unsigned long)ps.lim.max_bytes); return -1; }
    if (len >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) ps.p += 3; /* tolerate BOM */
    root = parse_value(&ps);
    if (root < 0) return -1;
    skip_ws(&ps);
    if (ps.p != ps.end) { fail(&ps, "trailing characters after JSON value"); return -1; }
    for (i = 0; i < doc->n_nodes; i++) {
        if (doc->nodes[i].key) doc->nodes[i].key = doc->strings + ((size_t)doc->nodes[i].key - 1);
        if (doc->nodes[i].str) doc->nodes[i].str = doc->strings + ((size_t)doc->nodes[i].str - 1);
    }
    return 0;
}
void bj_free(bj_doc *doc) { free(doc->nodes); free(doc->strings); memset(doc, 0, sizeof *doc); }
const bj_node *bj_root(const bj_doc *doc) { return doc->n_nodes ? &doc->nodes[0] : NULL; }
const bj_node *bj_at(const bj_doc *doc, int index) { return index >= 0 && index < doc->n_nodes ? &doc->nodes[index] : NULL; }
const bj_node *bj_get(const bj_doc *doc, const bj_node *obj, const char *key) {
    int k;
    if (!obj || obj->type != BJ_OBJ) return NULL;
    for (k = obj->first; k >= 0; k = doc->nodes[k].next) if (!strcmp(doc->nodes[k].key, key)) return &doc->nodes[k];
    return NULL;
}
const bj_node *bj_child(const bj_doc *doc, const bj_node *arr, int i) {
    int k, n = 0;
    if (!arr || (arr->type != BJ_ARR && arr->type != BJ_OBJ)) return NULL;
    for (k = arr->first; k >= 0; k = doc->nodes[k].next, n++) if (n == i) return &doc->nodes[k];
    return NULL;
}

/* ------------------------------------------------------------------ writer */
static void wput(bj_writer *w, const char *s, size_t n) {
    if (w->failed) return;
    if (w->len + n + 1 > w->cap) {
        size_t nc = w->cap ? w->cap * 2 : 4096; char *nb;
        while (nc < w->len + n + 1) nc *= 2;
        nb = (char *)realloc(w->buf, nc);
        if (!nb) { w->failed = 1; return; }
        w->buf = nb; w->cap = nc;
    }
    memcpy(w->buf + w->len, s, n); w->len += n; w->buf[w->len] = 0;
}
static void wputs(bj_writer *w, const char *s) { wput(w, s, strlen(s)); }
static void windent(bj_writer *w) { int i; wputs(w, "\n"); for (i = 0; i < w->depth; i++) wputs(w, "  "); }
static void wescaped(bj_writer *w, const char *s) {
    wputs(w, "\"");
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s; char e[8];
        if (c == '"') wputs(w, "\\\""); else if (c == '\\') wputs(w, "\\\\");
        else if (c == '\n') wputs(w, "\\n"); else if (c == '\t') wputs(w, "\\t");
        else if (c < 0x20) { snprintf(e, sizeof e, "\\u%04x", c); wputs(w, e); }
        else wput(w, (const char *)&c, 1);
    }
    wputs(w, "\"");
}
static void wprefix(bj_writer *w, const char *key) {
    if (w->depth > 0) { if (w->need_comma[w->depth]) wputs(w, ","); windent(w); w->need_comma[w->depth] = 1; }
    if (key) { wescaped(w, key); wputs(w, ": "); }
}
void bjw_init(bj_writer *w) { memset(w, 0, sizeof *w); }
void bjw_free(bj_writer *w) { free(w->buf); memset(w, 0, sizeof *w); }
static void begin(bj_writer *w, const char *key, const char *o) { wprefix(w, key); wputs(w, o); if (w->depth < 63) w->depth++; w->need_comma[w->depth] = 0; }
static void end(bj_writer *w, const char *c) { int had = w->need_comma[w->depth]; w->depth--; if (had) windent(w); wputs(w, c); if (w->depth == 0) wputs(w, "\n"); }
void bjw_obj_begin(bj_writer *w, const char *key) { begin(w, key, "{"); }
void bjw_obj_end(bj_writer *w) { end(w, "}"); }
void bjw_arr_begin(bj_writer *w, const char *key) { begin(w, key, "["); }
void bjw_arr_end(bj_writer *w) { end(w, "]"); }
void bjw_str(bj_writer *w, const char *key, const char *v) { wprefix(w, key); wescaped(w, v ? v : ""); }
void bjw_num(bj_writer *w, const char *key, double v) {
    char b[48]; double r;
    wprefix(w, key);
    /* fixed 4-decimal rounding keeps output byte-stable and human readable (sub-millimetre) */
    r = floor(v * 10000.0 + 0.5) / 10000.0;
    if (r == 0) r = 0; /* no -0 */
    snprintf(b, sizeof b, "%.4f", r);
    { size_t n = strlen(b); while (n > 1 && b[n - 1] == '0') b[--n] = 0; if (b[n - 1] == '.') b[--n] = 0; }
    if (!strcmp(b, "-0")) strcpy(b, "0");
    wputs(w, b);
}
void bjw_int(bj_writer *w, const char *key, long long v) { char b[32]; wprefix(w, key); snprintf(b, sizeof b, "%lld", v); wputs(w, b); }
void bjw_bool(bj_writer *w, const char *key, int v) { wprefix(w, key); wputs(w, v ? "true" : "false"); }
void bjw_vec3(bj_writer *w, const char *key, const float v[3]) {
    int d = w->depth, i; char b[48];
    wprefix(w, key); wputs(w, "[");
    for (i = 0; i < 3; i++) {
        bj_writer t; bjw_init(&t); t.depth = 0; bjw_num(&t, NULL, v[i]);
        snprintf(b, sizeof b, "%s%s", i ? ", " : "", t.buf ? t.buf : "0"); bjw_free(&t);
        wputs(w, b);
    }
    wputs(w, "]"); (void)d;
}
void bjw_raw(bj_writer *w, const char *s) { wputs(w, s); }
