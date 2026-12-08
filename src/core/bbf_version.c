/* SemVer 2.0.0 precedence and constraint matching. Owner: A-CORE.
 * Provenance: PR #9 spikes/unified_foundation/src/core/bbf_util.c @ e078bf7 (clause_ok, bbf_version_satisfies,
 * constraint grammar). Contract v1.1.0 (F-08): parsing is strict canonical SemVer 2.0.0 — PR #9 accepted "v1.2.3",
 * "01.2.3" and "1.2" and treated them as equal to "1.2.3"; those are now invalid. Re-entrant, any thread. */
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

/* Constraint operands may be partial ("1", "1.2" = 1.0.0, 1.2.0), as in common range syntax; each present numeric
 * part must still be canonical (no "v", no leading zeros). Writes the completed canonical version to out. */
static int complete_operand(const char *v, char *out, size_t cap) {
    int dots = 0;
    const char *p;
    if (sv_parse(v).ok) { bbf_strlcpy(out, v, cap); return 1; }
    for (p = v; *p; p++) {
        if (*p == '.') dots++;
        else if (*p < '0' || *p > '9') return 0;     /* partial operands are plain numbers only */
    }
    if (dots > 1 || strlen(v) + 5 > cap) return 0;
    snprintf(out, cap, "%s%s", v, dots == 0 ? ".0.0" : ".0");
    return sv_parse(out).ok;
}

static int clause_ok(const char *ver, const char *cl) {
    char op[3] = { 0, 0, 0 };
    char vbuf[96];
    const char *v = cl;
    int c;
    sv base;
    if (!*cl || !strcmp(cl, "*")) return 1;
    if (v[0] == '>' || v[0] == '<' || v[0] == '=' || v[0] == '^' || v[0] == '~') {
        op[0] = v[0]; v++;
        if (*v == '=') { op[1] = '='; v++; }
    } else op[0] = '=';
    if (!complete_operand(v, vbuf, sizeof vbuf)) return 0;
    v = vbuf;
    base = sv_parse(v);
    if (!base.ok) return 0;
    c = bbf_version_cmp(ver, v);
    if (!strcmp(op, "=") || !strcmp(op, "==")) return c == 0;
    if (!strcmp(op, ">")) return c > 0;
    if (!strcmp(op, ">=")) return c >= 0;
    if (!strcmp(op, "<")) return c < 0;
    if (!strcmp(op, "<=")) return c <= 0;
    if (op[0] == '^' || op[0] == '~') {
        sv x = sv_parse(ver);
        char upper[64];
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

/* all space-separated clauses of [s, e) must hold */
static int all_clauses(const char *version, const char *s, const char *e) {
    while (s < e) {
        char tok[96];
        size_t n;
        while (s < e && *s == ' ') s++;
        if (s >= e) break;
        n = 0;
        while (s + n < e && s[n] != ' ') n++;
        if (n >= sizeof tok) return 0;
        memcpy(tok, s, n);
        tok[n] = 0;
        if (!clause_ok(version, tok)) return 0;
        s += n;
    }
    return 1;
}

int bbf_version_satisfies(const char *version, const char *constraint) {
    const char *p;
    if (!bbf_version_valid(version)) return 0;
    if (!constraint || !*constraint) return 1;
    p = constraint;
    for (;;) {
        const char *bar = strstr(p, "||");
        const char *end = bar ? bar : p + strlen(p);
        if (all_clauses(version, p, end)) return 1;
        if (!bar) return 0;
        p = bar + 2;
    }
}
