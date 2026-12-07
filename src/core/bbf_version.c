/* SemVer 2.0 precedence and constraint matching.
 * Owner: A-CORE. Provenance: PR #9 spikes/unified_foundation/src/core/bbf_util.c @ e078bf7 (sv_parse, pre_cmp,
 * bbf_version_cmp, clause_ok, bbf_version_satisfies). Adaptation: strtok replaced by a re-entrant tokenizer so the
 * functions are safe on any thread. Parsing/precedence behaviour is otherwise identical to PR #9. */
#include "bbf/bbf_core.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct sv { long m[3]; char pre[64]; int ok; } sv;

static sv sv_parse(const char *s) {
    sv v;
    int i;
    const char *p = s;
    memset(&v, 0, sizeof v);
    if (!s || !*s) return v;
    if (*p == 'v') p++;
    for (i = 0; i < 3; i++) {
        char *e;
        if (!isdigit((unsigned char)*p)) { if (i == 0) return v; break; }
        v.m[i] = strtol(p, &e, 10);
        p = e;
        if (*p == '.') { p++; continue; }
        break;
    }
    if (*p == '-') {
        size_t l = strcspn(p + 1, "+");
        if (l >= sizeof v.pre || l == 0) return v;
        memcpy(v.pre, p + 1, l);
        v.pre[l] = 0;
        p += 1 + l;
    }
    if (*p == '+') p += strlen(p);
    if (*p) return v;
    v.ok = 1;
    return v;
}

int bbf_version_valid(const char *v) { return sv_parse(v).ok; }

static int pre_cmp(const char *a, const char *b) {
    char x[64], y[64];
    char *ta, *tb;
    if (!*a && !*b) return 0;
    if (!*a) return 1;              /* no prerelease > any prerelease */
    if (!*b) return -1;
    bbf_strlcpy(x, a, sizeof x);
    bbf_strlcpy(y, b, sizeof y);
    ta = x;
    tb = y;
    for (;;) {
        char *sa = ta, *sb = tb;
        int na, nb, c;
        if (!sa && !sb) return 0;
        if (!sa) return -1;
        if (!sb) return 1;
        ta = strchr(sa, '.'); if (ta) *ta++ = 0;
        tb = strchr(sb, '.'); if (tb) *tb++ = 0;
        na = sa[strspn(sa, "0123456789")] == 0;
        nb = sb[strspn(sb, "0123456789")] == 0;
        if (na && nb) { long u = atol(sa), w = atol(sb); if (u != w) return u < w ? -1 : 1; }
        else if (na) return -1;
        else if (nb) return 1;
        else if ((c = strcmp(sa, sb)) != 0) return c < 0 ? -1 : 1;
    }
}

int bbf_version_cmp(const char *a, const char *b) {
    sv x = sv_parse(a), y = sv_parse(b);
    int i;
    if (!x.ok || !y.ok) return x.ok - y.ok;   /* invalid sorts lowest */
    for (i = 0; i < 3; i++) if (x.m[i] != y.m[i]) return x.m[i] < y.m[i] ? -1 : 1;
    return pre_cmp(x.pre, y.pre);
}

static int clause_ok(const char *ver, const char *cl) {
    char op[3] = { 0, 0, 0 };
    const char *v = cl;
    int c;
    sv base;
    if (!*cl || !strcmp(cl, "*")) return 1;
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
