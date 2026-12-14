/* Host-side JSON Schema validator (native contract 1.5.0, PH03-CR-002 I01). Owner: A-CORE. See bbf_jschema.h. */
#include "bbf_jschema.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct bbf_schema_blob { const char *name; const unsigned char *data; size_t len; } bbf_schema_blob;
extern const bbf_schema_blob bbf_embedded_schemas[];
extern const int bbf_embedded_schema_count;

/* ------------------------------------------------------------------ regex (Python re subset) */
enum { RX_CHAR = 1, RX_ANY, RX_CLASS, RX_GROUP, RX_BOL, RX_EOL };
typedef struct rx_range { uint32_t lo, hi; } rx_range;
struct rx_seq;
typedef struct rx_atom {
    int type, min, max;                 /* max -1 = unbounded */
    uint32_t c;
    rx_range *ranges; int nranges, neg;
    struct rx_seq **alts; int nalts;
} rx_atom;
typedef struct rx_seq { rx_atom *a; int n, cap; } rx_seq;
typedef struct rx { const uint32_t *p; int np, i, err; } rx_parser;
typedef struct rx_m { const uint32_t *s; int n; long steps; int abort; } rx_m;

static void seq_free(rx_seq *q);
static void atom_free(rx_atom *a) {
    int i;
    free(a->ranges);
    for (i = 0; i < a->nalts; i++) seq_free(a->alts[i]);
    free(a->alts);
}
static void seq_free(rx_seq *q) {
    int i;
    if (!q) return;
    for (i = 0; i < q->n; i++) atom_free(&q->a[i]);
    free(q->a);
    free(q);
}
static rx_atom *seq_push(rx_seq *q) {
    if (q->n == q->cap) {
        int nc = q->cap ? q->cap * 2 : 8;
        rx_atom *na = (rx_atom *)realloc(q->a, sizeof(rx_atom) * (size_t)nc);
        if (!na) return NULL;
        q->a = na; q->cap = nc;
    }
    memset(&q->a[q->n], 0, sizeof(rx_atom));
    q->a[q->n].min = q->a[q->n].max = 1;
    return &q->a[q->n++];
}
static int add_range(rx_atom *a, uint32_t lo, uint32_t hi) {
    rx_range *r = (rx_range *)realloc(a->ranges, sizeof(rx_range) * (size_t)(a->nranges + 1));
    if (!r) return 0;
    a->ranges = r;
    r[a->nranges].lo = lo; r[a->nranges].hi = hi;
    a->nranges++;
    return 1;
}
static int hexv(uint32_t c) { return c >= '0' && c <= '9' ? (int)(c - '0') : c >= 'a' && c <= 'f' ? (int)(c - 'a' + 10) : c >= 'A' && c <= 'F' ? (int)(c - 'A' + 10) : -1; }
/* escape after '\': returns code point, or sets *cls for \d \w \s (1,2,3, upper-case = negated: 4,5,6) */
static int rx_escape(rx_parser *P, uint32_t *out, int *cls) {
    uint32_t c;
    *cls = 0;
    if (P->i >= P->np) return 0;
    c = P->p[P->i++];
    switch (c) {
    case 'n': *out = '\n'; return 1;
    case 't': *out = '\t'; return 1;
    case 'r': *out = '\r'; return 1;
    case 'd': *cls = 1; return 1;
    case 'w': *cls = 2; return 1;
    case 's': *cls = 3; return 1;
    case 'D': *cls = 4; return 1;
    case 'W': *cls = 5; return 1;
    case 'S': *cls = 6; return 1;
    case 'u': {
        int k, v = 0;
        for (k = 0; k < 4; k++) { int h; if (P->i >= P->np || (h = hexv(P->p[P->i])) < 0) return 0; v = v * 16 + h; P->i++; }
        *out = (uint32_t)v;
        return 1;
    }
    default:
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return 0;   /* unsupported escape */
        *out = c;
        return 1;
    }
}
static int add_cls(rx_atom *a, int cls) {
    int ok = 1;
    int base = cls > 3 ? cls - 3 : cls;
    if (cls > 3) return 0;   /* negated shorthand inside a class: not used by the contract */
    if (base == 1) ok = add_range(a, '0', '9');
    else if (base == 2) ok = add_range(a, '0', '9') && add_range(a, 'a', 'z') && add_range(a, 'A', 'Z') && add_range(a, '_', '_');
    else ok = add_range(a, ' ', ' ') && add_range(a, '\t', '\r');
    return ok;
}
static rx_seq *rx_alt(rx_parser *P);
static int rx_atom_parse(rx_parser *P, rx_seq *q) {
    uint32_t c = P->p[P->i];
    rx_atom *a;
    if (c == '(') {
        rx_seq *alt;
        P->i++;
        if (P->i + 1 < P->np && P->p[P->i] == '?' && P->p[P->i + 1] == ':') P->i += 2;   /* non-capturing */
        else if (P->i < P->np && P->p[P->i] == '?') return 0;
        if (!(a = seq_push(q))) return 0;
        a->type = RX_GROUP;
        for (;;) {
            rx_seq **na;
            alt = rx_alt(P);
            if (!alt) return 0;
            na = (rx_seq **)realloc(a->alts, sizeof(rx_seq *) * (size_t)(a->nalts + 1));
            if (!na) { seq_free(alt); return 0; }
            a->alts = na;
            a->alts[a->nalts++] = alt;
            if (P->i < P->np && P->p[P->i] == '|') { P->i++; continue; }
            break;
        }
        if (P->i >= P->np || P->p[P->i] != ')') return 0;
        P->i++;
    } else if (c == '[') {
        int first = 1;
        P->i++;
        if (!(a = seq_push(q))) return 0;
        a->type = RX_CLASS;
        if (P->i < P->np && P->p[P->i] == '^') { a->neg = 1; P->i++; }
        while (P->i < P->np && (P->p[P->i] != ']' || first)) {
            uint32_t lo, hi;
            int cls = 0;
            first = 0;
            lo = P->p[P->i++];
            if (lo == '\\') { if (!rx_escape(P, &lo, &cls)) return 0; if (cls) { if (!add_cls(a, cls)) return 0; continue; } }
            hi = lo;
            if (P->i + 1 < P->np && P->p[P->i] == '-' && P->p[P->i + 1] != ']') {
                P->i++;
                hi = P->p[P->i++];
                if (hi == '\\') { if (!rx_escape(P, &hi, &cls) || cls) return 0; }
                if (hi < lo) return 0;
            }
            if (!add_range(a, lo, hi)) return 0;
        }
        if (P->i >= P->np) return 0;
        P->i++;
    } else if (c == '.') {
        P->i++;
        if (!(a = seq_push(q))) return 0;
        a->type = RX_ANY;
    } else if (c == '^' || c == '$') {
        P->i++;
        if (!(a = seq_push(q))) return 0;
        a->type = c == '^' ? RX_BOL : RX_EOL;
        return 1;   /* no quantifier on anchors */
    } else if (c == '\\') {
        uint32_t v;
        int cls;
        P->i++;
        if (!rx_escape(P, &v, &cls)) return 0;
        if (!(a = seq_push(q))) return 0;
        if (cls) {
            a->type = RX_CLASS;
            if (cls > 3) { a->neg = 1; cls -= 3; }
            if (!add_cls(a, cls)) return 0;
        } else { a->type = RX_CHAR; a->c = v; }
    } else if (c == '*' || c == '+' || c == '?' || c == '{' || c == ')' || c == '|') {
        return 0;
    } else {
        P->i++;
        if (!(a = seq_push(q))) return 0;
        a->type = RX_CHAR;
        a->c = c;
    }
    /* quantifier */
    if (P->i < P->np) {
        uint32_t qc = P->p[P->i];
        if (qc == '*') { a->min = 0; a->max = -1; P->i++; }
        else if (qc == '+') { a->min = 1; a->max = -1; P->i++; }
        else if (qc == '?') { a->min = 0; a->max = 1; P->i++; }
        else if (qc == '{') {
            int j = P->i + 1, mn = 0, mx, digits = 0;
            while (j < P->np && P->p[j] >= '0' && P->p[j] <= '9') { mn = mn * 10 + (int)(P->p[j] - '0'); j++; digits++; if (mn > 100000) return 0; }
            if (!digits) return 0;
            mx = mn;
            if (j < P->np && P->p[j] == ',') {
                int d2 = 0;
                j++;
                mx = 0;
                while (j < P->np && P->p[j] >= '0' && P->p[j] <= '9') { mx = mx * 10 + (int)(P->p[j] - '0'); j++; d2++; if (mx > 100000) return 0; }
                if (!d2) mx = -1;
            }
            if (j >= P->np || P->p[j] != '}' || (mx >= 0 && mx < mn)) return 0;
            a->min = mn; a->max = mx;
            P->i = j + 1;
        }
        if (P->i < P->np && (P->p[P->i] == '?' || P->p[P->i] == '+')) return 0;   /* lazy/possessive: not used */
    }
    return 1;
}
static rx_seq *rx_alt(rx_parser *P) {
    rx_seq *q = (rx_seq *)calloc(1, sizeof *q);
    if (!q) return NULL;
    while (P->i < P->np && P->p[P->i] != '|' && P->p[P->i] != ')')
        if (!rx_atom_parse(P, q)) { seq_free(q); return NULL; }
    return q;
}

typedef struct rx_cont { const rx_seq *q; int i; const struct rx_cont *next; } rx_cont;   /* q NULL: group re-entry */
typedef struct grp_cont { rx_cont base; const rx_atom *a; int count, startpos; const rx_cont *k; } grp_cont;
static int m_seq(rx_m *M, const rx_seq *q, int i, int pos, const rx_cont *k);
static int m_group_rep(rx_m *M, const rx_atom *a, int count, int pos, int lastpos, const rx_cont *k);
static int m_cont(rx_m *M, const rx_cont *k, int pos) {
    if (!k) return 1;   /* search semantics: any end is fine */
    if (!k->q) {
        const grp_cont *g = (const grp_cont *)k;
        return m_group_rep(M, g->a, g->count + 1, pos, g->startpos, g->k);
    }
    return m_seq(M, k->q, k->i, pos, k->next);
}
static int one(const rx_atom *a, uint32_t c) {
    int i, in = 0;
    switch (a->type) {
    case RX_CHAR: return c == a->c;
    case RX_ANY: return c != '\n';
    case RX_CLASS:
        for (i = 0; i < a->nranges && !in; i++) if (c >= a->ranges[i].lo && c <= a->ranges[i].hi) in = 1;
        return a->neg ? !in : in;
    default: return 0;
    }
}
static int m_seq(rx_m *M, const rx_seq *q, int i, int pos, const rx_cont *k) {
    const rx_atom *a;
    if (++M->steps > 2000000) M->abort = 1;
    if (M->abort) return 0;
    if (i >= q->n) return m_cont(M, k, pos);
    a = &q->a[i];
    if (a->type == RX_BOL) return pos == 0 && m_seq(M, q, i + 1, pos, k);
    if (a->type == RX_EOL) return (pos == M->n || (pos == M->n - 1 && M->s[pos] == '\n')) && m_seq(M, q, i + 1, pos, k);
    if (a->type == RX_GROUP) {
        rx_cont rest;
        rest.q = q; rest.i = i + 1; rest.next = k;
        return m_group_rep(M, a, 0, pos, -1, &rest);
    }
    {
        int cnt = 0, j;
        int lim = a->max < 0 ? M->n - pos : a->max;
        while (cnt < lim && pos + cnt < M->n && one(a, M->s[pos + cnt])) cnt++;
        if (cnt < a->min) return 0;
        for (j = cnt; j >= a->min; j--) if (m_seq(M, q, i + 1, pos + j, k)) return 1;
        return 0;
    }
}
static int m_group_rep(rx_m *M, const rx_atom *a, int count, int pos, int lastpos, const rx_cont *k) {
    int i;
    if (M->abort) return 0;
    if ((a->max < 0 || count < a->max) && pos != lastpos) {   /* greedy: one more iteration (never a second empty one) */
        grp_cont g;
        g.base.q = NULL; g.base.i = 0; g.base.next = NULL;
        g.a = a; g.count = count; g.startpos = pos; g.k = k;
        for (i = 0; i < a->nalts; i++) if (m_seq(M, a->alts[i], 0, pos, (const rx_cont *)&g)) return 1;
    }
    if (count >= a->min) return m_cont(M, k, pos);
    return 0;
}

static int utf8_decode(const char *s, size_t n, uint32_t **out, int *cnt) {
    uint32_t *o = (uint32_t *)malloc(sizeof(uint32_t) * (n + 1));
    size_t i = 0;
    int c = 0;
    if (!o) return 0;
    while (i < n) {
        unsigned char b = (unsigned char)s[i];
        uint32_t cp;
        int l;
        if (b < 0x80) { cp = b; l = 1; }
        else if ((b & 0xE0) == 0xC0) { cp = b & 0x1F; l = 2; }
        else if ((b & 0xF0) == 0xE0) { cp = b & 0x0F; l = 3; }
        else if ((b & 0xF8) == 0xF0) { cp = b & 0x07; l = 4; }
        else { free(o); return 0; }
        if (i + (size_t)l > n) { free(o); return 0; }
        {
            int k;
            for (k = 1; k < l; k++) {
                unsigned char x = (unsigned char)s[i + (size_t)k];
                if ((x & 0xC0) != 0x80) { free(o); return 0; }
                cp = (cp << 6) | (x & 0x3F);
            }
        }
        o[c++] = cp;
        i += (size_t)l;
    }
    *out = o;
    *cnt = c;
    return 1;
}

int bbf_jschema_regex_search(const char *pattern, const char *s, size_t n) {
    uint32_t *pp = NULL, *ss = NULL;
    int np = 0, ns = 0, start, r = 0;
    rx_parser P;
    rx_seq *q;
    rx_m M;
    if (!pattern || !s) return -1;
    if (!utf8_decode(pattern, strlen(pattern), &pp, &np)) return -1;
    if (!utf8_decode(s, n, &ss, &ns)) { free(pp); return -1; }
    P.p = pp; P.np = np; P.i = 0; P.err = 0;
    q = rx_alt(&P);
    if (!q || P.i != np) {   /* top-level alternation */
        if (q && P.i < np && pp[P.i] == '|') {
            /* wrap: re-parse as a group "(...)" */
            uint32_t *w = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)(np + 2));
            seq_free(q);
            q = NULL;
            if (w) {
                w[0] = '(';
                memcpy(w + 1, pp, sizeof(uint32_t) * (size_t)np);
                w[np + 1] = ')';
                P.p = w; P.np = np + 2; P.i = 0;
                q = rx_alt(&P);
                if (q && P.i != P.np) { seq_free(q); q = NULL; }
                free(w);
            }
        } else { seq_free(q); q = NULL; }
    }
    free(pp);
    if (!q) { free(ss); return -1; }
    M.s = ss; M.n = ns; M.steps = 0; M.abort = 0;
    for (start = 0; start <= ns && !r && !M.abort; start++) r = m_seq(&M, q, 0, start, NULL);
    seq_free(q);
    free(ss);
    if (M.abort) return -2;
    return r;
}

/* ------------------------------------------------------------------ schema store */
typedef struct sdoc { const char *name; bj_doc *doc; } sdoc;
static sdoc *g_docs;
static int g_ndocs;
static volatile int g_ready;
static bbf_mutex *g_mu;

static int store_init(void) {
    int i;
    if (g_ready) return 1;
    if (!g_mu) g_mu = bbf_mutex_new();   /* first call: host creation on the main thread (bbf_host_new) */
    if (!g_mu) return 0;
    bbf_mutex_lock(g_mu);
    if (!g_ready) {
        g_docs = (sdoc *)calloc((size_t)bbf_embedded_schema_count, sizeof(sdoc));
        if (g_docs) {
            for (i = 0; i < bbf_embedded_schema_count; i++) {
                bbf_error e;
                g_docs[i].name = bbf_embedded_schemas[i].name;
                g_docs[i].doc = bj_parse((const char *)bbf_embedded_schemas[i].data, bbf_embedded_schemas[i].len, 64, &e);
            }
            g_ndocs = bbf_embedded_schema_count;
            g_ready = 1;
        }
    }
    bbf_mutex_unlock(g_mu);
    return g_ready;
}
static int doc_index(const char *name, size_t n) {
    int i;
    for (i = 0; i < g_ndocs; i++) if (strlen(g_docs[i].name) == n && !strncmp(g_docs[i].name, name, n)) return i;
    return -1;
}
/* resolves rel (file part of a $ref) against the directory of doc `cur` */
static int resolve_doc(int cur, const char *rel, size_t rn) {
    char buf[256], *parts[16];
    const char *curname = g_docs[cur].name, *slash = strrchr(curname, '/');
    size_t dl = slash ? (size_t)(slash - curname + 1) : 0;
    int np = 0, i;
    char out[256];
    size_t on = 0;
    if (dl + rn >= sizeof buf) return -1;
    memcpy(buf, curname, dl);
    memcpy(buf + dl, rel, rn);
    buf[dl + rn] = 0;
    {
        char *p = buf;
        while (p) {
            char *t = p, *sl = strchr(p, '/');
            if (sl) { *sl = 0; p = sl + 1; } else p = NULL;
            if (!*t || !strcmp(t, ".")) continue;
            if (!strcmp(t, "..")) { if (np) np--; continue; }
            if (np < 16) parts[np++] = t;
        }
    }
    for (i = 0; i < np; i++) {
        size_t l = strlen(parts[i]);
        if (on + l + 2 >= sizeof out) return -1;
        if (i) out[on++] = '/';
        memcpy(out + on, parts[i], l);
        on += l;
    }
    out[on] = 0;
    return doc_index(out, on);
}

/* JSON pointer inside a parsed document ("/$defs/X/properties/y"); NULL when absent */
static const bj_val *pointer(const bj_val *root, const char *ptr, size_t n) {
    const bj_val *v = root;
    size_t i = 0;
    if (n && ptr[0] != '/') return NULL;
    while (v && i < n) {
        char tok[160];
        size_t t = 0;
        i++;   /* '/' */
        while (i < n && ptr[i] != '/') {
            char c = ptr[i++];
            if (c == '~' && i < n) { c = ptr[i] == '1' ? '/' : '~'; i++; }
            if (t + 1 >= sizeof tok) return NULL;
            tok[t++] = c;
        }
        tok[t] = 0;
        if (v->type == BJ_OBJ) v = bj_get(v, tok);
        else if (v->type == BJ_ARR) {
            long k = strtol(tok, NULL, 10);
            const bj_val *c = v->child;
            while (c && k-- > 0) c = c->next;
            v = c;
        } else return NULL;
    }
    return v;
}

typedef struct vctx { char *msg; size_t cap; int depth; int failed; } vctx;
static int fail(vctx *c, const char *path, const char *what) {
    if (!c->failed && c->msg && c->cap) snprintf(c->msg, c->cap, "%s: %s", path[0] ? path : "$", what);
    c->failed = 1;
    return 0;
}
static double num(const bj_val *v) { return strtod(v->s, NULL); }
static int is_int(const bj_val *v) {   /* no libm: |d| >= 2^53 is always integral; below, an exact int64 round trip */
    double d;
    if (v->type != BJ_NUM) return 0;
    d = num(v);
    if (d != d || d > 1.7e308 || d < -1.7e308) return 0;
    if (d >= 9007199254740992.0 || d <= -9007199254740992.0) return 1;
    return (double)(long long)d == d;
}
static int deq(const bj_val *a, const bj_val *b) {
    int ta = a->type == BJ_TRUE || a->type == BJ_FALSE ? 100 + a->type : a->type, tb = b->type == BJ_TRUE || b->type == BJ_FALSE ? 100 + b->type : b->type;
    if (ta != tb) return 0;
    switch (a->type) {
    case BJ_NULL: case BJ_TRUE: case BJ_FALSE: return 1;
    case BJ_NUM: return num(a) == num(b);
    case BJ_STR: return a->n == b->n && !memcmp(a->s, b->s, a->n);
    case BJ_ARR: {
        const bj_val *x = a->child, *y = b->child;
        for (; x && y; x = x->next, y = y->next) if (!deq(x, y)) return 0;
        return !x && !y;
    }
    case BJ_OBJ: {
        const bj_val *x;
        int na = 0, nb = 0;
        for (x = a->child; x; x = x->next) {
            const bj_val *y = bj_get(b, x->key);
            na++;
            if (!y || !deq(x, y)) return 0;
        }
        for (x = b->child; x; x = x->next) nb++;
        return na == nb;
    }
    default: return 0;
    }
}
static size_t cps(const char *s, size_t n) {
    size_t i, c = 0;
    for (i = 0; i < n; i++) if (((unsigned char)s[i] & 0xC0) != 0x80) c++;
    return c;
}
static int type_ok(const bj_val *inst, const char *t) {
    if (!strcmp(t, "object")) return inst->type == BJ_OBJ;
    if (!strcmp(t, "array")) return inst->type == BJ_ARR;
    if (!strcmp(t, "string")) return inst->type == BJ_STR;
    if (!strcmp(t, "number")) return inst->type == BJ_NUM;
    if (!strcmp(t, "integer")) return is_int(inst);
    if (!strcmp(t, "boolean")) return inst->type == BJ_TRUE || inst->type == BJ_FALSE;
    if (!strcmp(t, "null")) return inst->type == BJ_NULL;
    return 0;
}
static void subpath(char *out, size_t cap, const char *path, const char *key, long idx) {
    if (key) snprintf(out, cap, "%s/%s", path, key);
    else snprintf(out, cap, "%s/%ld", path, idx);
}

static int validate(vctx *c, int doc, const bj_val *s, const bj_val *inst, const char *path);

/* validates without recording a failure message (used by anyOf/oneOf/not/if) */
static int probe(vctx *c, int doc, const bj_val *s, const bj_val *inst, const char *path) {
    vctx q = *c;
    q.msg = NULL; q.cap = 0; q.failed = 0;
    return validate(&q, doc, s, inst, path);
}

static int validate(vctx *c, int doc, const bj_val *s, const bj_val *inst, const char *path) {
    const bj_val *k, *x;
    char sp[512];
    int ok = 1;
    if (s->type == BJ_TRUE) return 1;
    if (s->type == BJ_FALSE) return fail(c, path, "false schema");
    if (s->type != BJ_OBJ) return fail(c, path, "schema is not an object");
    if (++c->depth > 64) { c->depth--; return fail(c, path, "schema recursion too deep"); }
    if ((k = bj_get(s, "$ref")) && k->type == BJ_STR) {
        const char *r = k->s, *h = strchr(r, '#');
        size_t fl = h ? (size_t)(h - r) : strlen(r);
        int d2 = fl ? resolve_doc(doc, r, fl) : doc;
        const bj_val *t = d2 >= 0 && g_docs[d2].doc ? pointer(bj_root(g_docs[d2].doc), h ? h + 1 : "", h ? strlen(h + 1) : 0) : NULL;
        if (!t) { c->depth--; return fail(c, path, "unresolvable $ref"); }
        if (!validate(c, d2, t, inst, path)) ok = 0;
    }
    if (ok && (k = bj_get(s, "type"))) {
        int m = 0;
        if (k->type == BJ_STR) m = type_ok(inst, k->s);
        else if (k->type == BJ_ARR) for (x = k->child; x && !m; x = x->next) if (x->type == BJ_STR && type_ok(inst, x->s)) m = 1;
        if (!m) ok = fail(c, path, "wrong type");
    }
    if (ok && (k = bj_get(s, "const")) && !deq(k, inst)) ok = fail(c, path, "const mismatch");
    if (ok && (k = bj_get(s, "enum")) && k->type == BJ_ARR) {
        int m = 0;
        for (x = k->child; x && !m; x = x->next) if (deq(x, inst)) m = 1;
        if (!m) ok = fail(c, path, "not in enum");
    }
    if (ok && inst->type == BJ_NUM) {
        double v = num(inst);
        if ((k = bj_get(s, "minimum")) && k->type == BJ_NUM && v < num(k)) ok = fail(c, path, "below minimum");
        if (ok && (k = bj_get(s, "maximum")) && k->type == BJ_NUM && v > num(k)) ok = fail(c, path, "above maximum");
        if (ok && (k = bj_get(s, "exclusiveMinimum")) && k->type == BJ_NUM && v <= num(k)) ok = fail(c, path, "not above exclusiveMinimum");
        if (ok && (k = bj_get(s, "exclusiveMaximum")) && k->type == BJ_NUM && v >= num(k)) ok = fail(c, path, "not below exclusiveMaximum");
    }
    if (ok && inst->type == BJ_STR) {
        size_t n = cps(inst->s, inst->n);
        if ((k = bj_get(s, "minLength")) && k->type == BJ_NUM && (double)n < num(k)) ok = fail(c, path, "string too short");
        if (ok && (k = bj_get(s, "maxLength")) && k->type == BJ_NUM && (double)n > num(k)) ok = fail(c, path, "string too long");
        if (ok && (k = bj_get(s, "pattern")) && k->type == BJ_STR) {
            int r = bbf_jschema_regex_search(k->s, inst->s, inst->n);
            if (r < 0) ok = fail(c, path, "pattern not supported by the host validator");
            else if (!r) ok = fail(c, path, "does not match pattern");
        }
    }
    if (ok && inst->type == BJ_ARR) {
        long n = 0;
        for (x = inst->child; x; x = x->next) n++;
        if ((k = bj_get(s, "minItems")) && k->type == BJ_NUM && (double)n < num(k)) ok = fail(c, path, "too few items");
        if (ok && (k = bj_get(s, "maxItems")) && k->type == BJ_NUM && (double)n > num(k)) ok = fail(c, path, "too many items");
        if (ok && (k = bj_get(s, "uniqueItems")) && k->type == BJ_TRUE) {
            const bj_val *y;
            for (x = inst->child; x && ok; x = x->next) for (y = x->next; y && ok; y = y->next) if (deq(x, y)) ok = fail(c, path, "items not unique");
        }
        if (ok && (k = bj_get(s, "items")) && (k->type == BJ_OBJ || k->type == BJ_TRUE || k->type == BJ_FALSE)) {
            long i = 0;
            for (x = inst->child; x && ok; x = x->next, i++) { subpath(sp, sizeof sp, path, NULL, i); if (!validate(c, doc, k, x, sp)) ok = 0; }
        }
    }
    if (ok && inst->type == BJ_OBJ) {
        const bj_val *props = bj_get(s, "properties"), *ap = bj_get(s, "additionalProperties");
        long n = 0;
        for (x = inst->child; x; x = x->next) n++;
        if ((k = bj_get(s, "minProperties")) && k->type == BJ_NUM && (double)n < num(k)) ok = fail(c, path, "too few properties");
        if (ok && (k = bj_get(s, "maxProperties")) && k->type == BJ_NUM && (double)n > num(k)) ok = fail(c, path, "too many properties");
        if (ok && (k = bj_get(s, "required")) && k->type == BJ_ARR)
            for (x = k->child; x && ok; x = x->next) if (x->type == BJ_STR && !bj_get(inst, x->s)) { subpath(sp, sizeof sp, path, x->s, 0); ok = fail(c, sp, "required member missing"); }
        for (x = inst->child; x && ok; x = x->next) {
            const bj_val *ps = props && props->type == BJ_OBJ ? bj_get(props, x->key) : NULL;
            subpath(sp, sizeof sp, path, x->key, 0);
            if (ps) { if (!validate(c, doc, ps, x, sp)) ok = 0; }
            else if (ap) { if (!validate(c, doc, ap, x, sp)) { if (ap->type == BJ_FALSE) { c->failed = 0; ok = fail(c, sp, "additional property not allowed"); } else ok = 0; } }
        }
    }
    if (ok && (k = bj_get(s, "allOf")) && k->type == BJ_ARR)
        for (x = k->child; x && ok; x = x->next) if (!validate(c, doc, x, inst, path)) ok = 0;
    if (ok && (k = bj_get(s, "anyOf")) && k->type == BJ_ARR) {
        int m = 0;
        for (x = k->child; x && !m; x = x->next) if (probe(c, doc, x, inst, path)) m = 1;
        if (!m) ok = fail(c, path, "no anyOf branch matches");
    }
    if (ok && (k = bj_get(s, "oneOf")) && k->type == BJ_ARR) {
        int m = 0;
        for (x = k->child; x; x = x->next) if (probe(c, doc, x, inst, path)) m++;
        if (m != 1) ok = fail(c, path, m ? "more than one oneOf branch matches" : "no oneOf branch matches");
    }
    if (ok && (k = bj_get(s, "not")) && probe(c, doc, k, inst, path)) ok = fail(c, path, "matches a \"not\" schema");
    if (ok && (k = bj_get(s, "if"))) {
        const bj_val *t = bj_get(s, "then"), *e = bj_get(s, "else");
        if (probe(c, doc, k, inst, path)) { if (t && !validate(c, doc, t, inst, path)) ok = 0; }
        else if (e && !validate(c, doc, e, inst, path)) ok = 0;
    }
    c->depth--;
    return ok;
}

int bbf_jschema_validate(const char *ref, const bj_val *instance, char *msg, size_t cap) {
    const char *h;
    int d;
    const bj_val *s;
    vctx c;
    if (msg && cap) msg[0] = 0;
    if (!ref || !instance) return BBF_E_ARG;
    if (!store_init()) return BBF_E_INTERNAL;
    h = strchr(ref, '#');
    d = doc_index(ref, h ? (size_t)(h - ref) : strlen(ref));
    if (d < 0 || !g_docs[d].doc) { if (msg && cap) snprintf(msg, cap, "unknown schema %s", ref); return BBF_E_NOT_FOUND; }
    s = pointer(bj_root(g_docs[d].doc), h ? h + 1 : "", h ? strlen(h + 1) : 0);
    if (!s) { if (msg && cap) snprintf(msg, cap, "unknown schema location %s", ref); return BBF_E_NOT_FOUND; }
    memset(&c, 0, sizeof c);
    c.msg = msg; c.cap = cap;
    return validate(&c, d, s, instance, "") ? BBF_OK : BBF_E_ARG;
}

int bbf_jschema_validate_text(const char *ref, const char *json, size_t len, char *msg, size_t cap) {
    bbf_error e;
    bj_doc *d;
    int r;
    if (!json) return BBF_E_ARG;
    d = bj_parse(json, len, 64, &e);
    if (!d) { if (msg && cap) snprintf(msg, cap, "not JSON: %s", e.message); return BBF_E_FORMAT; }
    r = bbf_jschema_validate(ref, bj_root(d), msg, cap);
    bj_free(d);
    return r;
}
