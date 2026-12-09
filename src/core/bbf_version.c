/* SemVer 2.0.0 precedence and constraint matching. Owner: A-CORE.
 * Provenance: PR #9 spikes/unified_foundation/src/core/bbf_util.c @ e078bf7 (clause_ok, bbf_version_satisfies,
 * constraint grammar). Contract v1.1.0 (F-08): parsing is strict canonical SemVer 2.0.0 — PR #9 accepted "v1.2.3",
 * "01.2.3" and "1.2" and treated them as equal to "1.2.3"; those are now invalid. Ranges are parsed and validated as a
 * whole before matching (F-15); one pre-release admission rule for all operators (F-17); package identity is the exact
 * canonical string without build metadata (F-13). Re-entrant, any thread. */
#include "bbf/bbf_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct sv { long m[3]; char pre[64]; int ok; } sv;

/* Strict canonical SemVer 2.0.0 (F-08, contract v1.1.0): MAJOR.MINOR.PATCH all present, numeric identifiers without
 * leading zeros (each at most 18 digits), no "v" prefix, no whitespace; pre-release = non-empty dot-separated
 * [0-9A-Za-z-] identifiers, numeric ones without leading zeros, at most 63 bytes; build metadata = non-empty
 * dot-separated [0-9A-Za-z-] identifiers (ignored for precedence). Anything else is invalid. */
static int ident_char(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-'; }

/* validates dot-separated identifiers in [s, e); numeric_strict: numeric identifiers must not have leading zeros */
static int idents_ok(const char *s, const char *e, int numeric_strict) {
    const char *p = s;
    if (s == e) return 0;
    while (p <= e) {
        const char *q = p;
        int all_digit = 1;
        while (q < e && *q != '.') { if (!ident_char(*q)) return 0; if (*q < '0' || *q > '9') all_digit = 0; q++; }
        if (q == p) return 0;                                   /* empty identifier */
        if (numeric_strict && all_digit && q - p > 1 && *p == '0') return 0;
        if (q == e) break;
        p = q + 1;
        if (p == e) return 0;                                   /* trailing dot */
    }
    return 1;
}

static sv sv_parse(const char *s) {
    sv v;
    int i;
    const char *p = s, *pre_end, *b;
    memset(&v, 0, sizeof v);
    if (!s || !*s) return v;
    for (i = 0; i < 3; i++) {
        const char *d = p;
        long n = 0;
        while (*p >= '0' && *p <= '9') { if (p - d >= 18) return v; n = n * 10 + (*p - '0'); p++; }
        if (p == d || (p - d > 1 && *d == '0')) return v;      /* missing or leading zero */
        v.m[i] = n;
        if (i < 2) { if (*p != '.') return v; p++; }
    }
    b = strchr(p, '+');
    pre_end = b ? b : p + strlen(p);
    if (*p == '-') {
        size_t l = (size_t)(pre_end - (p + 1));
        if (l == 0 || l >= sizeof v.pre || !idents_ok(p + 1, pre_end, 1)) return v;
        memcpy(v.pre, p + 1, l);
        v.pre[l] = 0;
    } else if (p != pre_end) return v;                           /* junk after PATCH */
    if (b && !idents_ok(b + 1, b + strlen(b), 0)) return v;
    v.ok = 1;
    return v;
}

int bbf_version_valid(const char *v) { return sv_parse(v).ok; }

/* numeric identifiers compared by length then digits (no overflow); alphanumeric by ASCII; numeric < alphanumeric */
static int pre_cmp(const char *a, const char *b) {
    const char *pa = a, *pb = b;
    if (!*a && !*b) return 0;
    if (!*a) return 1;              /* no prerelease > any prerelease */
    if (!*b) return -1;
    for (;;) {
        size_t la, lb, k;
        int na = 1, nb = 1, c;
        if (!*pa && !*pb) return 0;
        if (!*pa) return -1;        /* fewer identifiers sorts first */
        if (!*pb) return 1;
        la = strcspn(pa, ".");
        lb = strcspn(pb, ".");
        for (k = 0; k < la; k++) if (pa[k] < '0' || pa[k] > '9') na = 0;
        for (k = 0; k < lb; k++) if (pb[k] < '0' || pb[k] > '9') nb = 0;
        if (na && nb) {
            if (la != lb) return la < lb ? -1 : 1;
            c = strncmp(pa, pb, la);
            if (c) return c < 0 ? -1 : 1;
        } else if (na) return -1;
        else if (nb) return 1;
        else {
            c = strncmp(pa, pb, la < lb ? la : lb);
            if (c) return c < 0 ? -1 : 1;
            if (la != lb) return la < lb ? -1 : 1;
        }
        pa += la; if (*pa) pa++;
        pb += lb; if (*pb) pb++;
    }
}

/* total order: invalid < valid; two invalid strings order bytewise (0 only for identical strings, never "equal
 * versions"); valid ones by SemVer precedence (build metadata ignored). */
int bbf_version_cmp(const char *a, const char *b) {
    sv x = sv_parse(a), y = sv_parse(b);
    int i;
    if (!x.ok || !y.ok) {
        if (x.ok != y.ok) return x.ok - y.ok;
        {
            int c = strcmp(a ? a : "", b ? b : "");
            return c < 0 ? -1 : c > 0 ? 1 : 0;
        }
    }
    for (i = 0; i < 3; i++) if (x.m[i] != y.m[i]) return x.m[i] < y.m[i] ? -1 : 1;
    return pre_cmp(x.pre, y.pre);
}

/* ------------------------------------------------------------------ package identity (F-13) */
/* package versions: canonical SemVer 2.0.0 WITHOUT build metadata (precedence ignores build metadata, so "1.2.3+a"
 * and "1.2.3+b" would be different packages with equal precedence). Identity = exact byte equality. */
int bbf_version_package_valid(const char *v) { return sv_parse(v).ok && !strchr(v, '+'); }

int bbf_version_identical(const char *a, const char *b) {
    return bbf_version_package_valid(a) && bbf_version_package_valid(b) && strcmp(a, b) == 0;
}

/* ------------------------------------------------------------------ ranges (F-15, F-17)
 * range := alt ( "||" alt )*        alt := clause ( SP+ clause )*        (leading/trailing spaces allowed)
 * clause := "*" | OP? operand       OP := "=" "==" ">" ">=" "<" "<=" "^" "~"
 * operand: canonical version; or a partial "M" / "M.m" (canonical numbers) ONLY with ">=", "<", "^", "~".
 * The WHOLE expression is parsed and validated before any alternative is evaluated; NULL, empty, whitespace-only,
 * an empty alternative ("||", "a ||", "|| a", "a || || b"), an unknown operator, whitespace between operator and
 * operand, or any invalid operand makes the range invalid and nothing matches (fail closed).
 * Pre-release admission (one rule for every operator): a version with a pre-release satisfies an alternative only if
 * every clause holds AND at least one clause operand of that alternative has a pre-release on the same
 * MAJOR.MINOR.PATCH. Release versions are unaffected. "*" matches every release version. */
#define BBF_RANGE_MAX_CLAUSES 64
typedef struct rclause { char op[3]; sv base; sv upper; int has_upper; int any; } rclause;
typedef struct ralt { int first, count; } ralt;

static int parse_clause(const char *tok, size_t n, rclause *c) {
    char buf[96], full[96];
    const char *v;
    int parts = 1, i;
    size_t k;
    memset(c, 0, sizeof *c);
    if (n == 0 || n >= sizeof buf) return 0;
    memcpy(buf, tok, n);
    buf[n] = 0;
    if (!strcmp(buf, "*")) { c->any = 1; return 1; }
    v = buf;
    if (*v == '>' || *v == '<' || *v == '=' || *v == '^' || *v == '~') {
        c->op[0] = *v++;
        if (*v == '=' && (c->op[0] == '>' || c->op[0] == '<' || c->op[0] == '=')) c->op[1] = *v++;
    } else c->op[0] = '=';
    if (!*v) return 0;
    c->base = sv_parse(v);
    if (!c->base.ok) {
        /* partial operand: digits with at most one dot, canonical numbers, only for >= < ^ ~ */
        int dots = 0;
        if (!(!strcmp(c->op, ">=") || !strcmp(c->op, "<") || !strcmp(c->op, "^") || !strcmp(c->op, "~"))) return 0;
        for (k = 0; v[k]; k++) {
            if (v[k] == '.') dots++;
            else if (v[k] < '0' || v[k] > '9') return 0;
        }
        {
            /* explicit lengths (no snprintf): the bound is checked here, so completion can never truncate */
            const char *suffix = dots == 0 ? ".0.0" : ".0";
            size_t vl = strlen(v), sl = strlen(suffix);
            if (dots > 1 || vl + sl + 1 > sizeof full) return 0;
            memcpy(full, v, vl);
            memcpy(full + vl, suffix, sl + 1);
        }
        c->base = sv_parse(full);
        if (!c->base.ok) return 0;
        parts = dots + 1;
    } else parts = 3;
    if (c->op[0] == '^' || c->op[0] == '~') {
        long M = c->base.m[0], m = c->base.m[1], p = c->base.m[2];
        memset(&c->upper, 0, sizeof c->upper);
        c->upper.ok = 1;
        if (c->op[0] == '^') {
            if (M > 0 || parts == 1) { c->upper.m[0] = M + 1; }
            else if (m > 0 || parts == 2) { c->upper.m[1] = m + 1; }
            else { c->upper.m[2] = p + 1; }
        } else {
            if (parts == 1) c->upper.m[0] = M + 1;
            else { c->upper.m[0] = M; c->upper.m[1] = m + 1; }
        }
        c->has_upper = 1;   /* exclusive on the MAJOR.MINOR.PATCH tuple (2.0.0-alpha is outside ^1.x) */
    }
    for (i = 0; i < 3; i++) if (c->base.m[i] < 0) return 0;
    return 1;
}

static int sv_cmp(const sv *x, const sv *y) {
    int i;
    for (i = 0; i < 3; i++) if (x->m[i] != y->m[i]) return x->m[i] < y->m[i] ? -1 : 1;
    return pre_cmp(x->pre, y->pre);
}

static int clause_holds(const sv *x, const rclause *c) {
    int cmp;
    if (c->any) return 1;
    cmp = sv_cmp(x, &c->base);
    if (c->op[0] == '^' || c->op[0] == '~') {
        sv up = c->upper;
        int i, ux;
        if (cmp < 0) return 0;
        /* exclusive upper bound on the tuple: any version whose tuple reaches the upper tuple is out */
        ux = 0;
        for (i = 0; i < 3 && !ux; i++) if (x->m[i] != up.m[i]) ux = x->m[i] < up.m[i] ? -1 : 1;
        return ux < 0;
    }
    if (!strcmp(c->op, "=") || !strcmp(c->op, "==")) return cmp == 0;
    if (!strcmp(c->op, ">")) return cmp > 0;
    if (!strcmp(c->op, ">=")) return cmp >= 0;
    if (!strcmp(c->op, "<")) return cmp < 0;
    if (!strcmp(c->op, "<=")) return cmp <= 0;
    return 0;
}

/* parses the whole range; returns number of alternatives (> 0) or 0 when invalid */
static int parse_range(const char *r, rclause *cl, int *ncl, ralt *alts, int maxalt) {
    const char *p = r;
    int na = 0;
    *ncl = 0;
    if (!r) return 0;
    for (;;) {
        const char *bar = strstr(p, "||");
        const char *end = bar ? bar : p + strlen(p);
        const char *q = p;
        int count = 0;
        if (na >= maxalt) return 0;
        alts[na].first = *ncl;
        while (q < end) {
            size_t n = 0;
            while (q < end && *q == ' ') q++;
            if (q >= end) break;
            while (q + n < end && q[n] != ' ') n++;
            if (*ncl >= BBF_RANGE_MAX_CLAUSES || !parse_clause(q, n, &cl[*ncl])) return 0;
            (*ncl)++;
            count++;
            q += n;
        }
        if (count == 0) return 0;                               /* empty alternative or empty range */
        alts[na].count = count;
        na++;
        if (!bar) break;
        p = bar + 2;
    }
    return na;
}

int bbf_version_range_valid(const char *range) {
    rclause cl[BBF_RANGE_MAX_CLAUSES];
    ralt alts[BBF_RANGE_MAX_CLAUSES];
    int n;
    return parse_range(range, cl, &n, alts, BBF_RANGE_MAX_CLAUSES) > 0;
}

int bbf_version_satisfies(const char *version, const char *constraint) {
    rclause cl[BBF_RANGE_MAX_CLAUSES];
    ralt alts[BBF_RANGE_MAX_CLAUSES];
    int ncl, na, a, i;
    sv x = sv_parse(version);
    if (!x.ok) return 0;
    na = parse_range(constraint, cl, &ncl, alts, BBF_RANGE_MAX_CLAUSES);
    if (na <= 0) return 0;                                      /* validated as a whole before any matching */
    for (a = 0; a < na; a++) {
        int all = 1, admit = x.pre[0] == 0;
        for (i = alts[a].first; i < alts[a].first + alts[a].count; i++) {
            if (!clause_holds(&x, &cl[i])) { all = 0; break; }
            if (!admit && !cl[i].any && cl[i].base.pre[0] && cl[i].base.m[0] == x.m[0] && cl[i].base.m[1] == x.m[1] &&
                cl[i].base.m[2] == x.m[2])
                admit = 1;
        }
        if (all && admit) return 1;
    }
    return 0;
}
