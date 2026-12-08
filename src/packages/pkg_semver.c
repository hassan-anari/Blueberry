/* Strict canonical SemVer 2.0.0 gate (F-08). Owner: D-PACKAGES.
 * This is a validator only; ordering and constraint evaluation stay in the shared bbf_version_cmp /
 * bbf_version_satisfies (A). Once A ships the F-08 correction this gate stays as defence in depth (no second
 * comparator exists in D). Grammar: https://semver.org/spec/v2.0.0.html (BNF "valid semver"). */
#include "pkg_internal.h"
#include <string.h>

static int is_alnum_h(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-'; }

/* numeric identifier: "0" or [1-9][0-9]* (at most 9 digits so it fits a long on every target) */
static const char *num_id(const char *p) {
    const char *s = p;
    if (*p == '0') return (p[1] >= '0' && p[1] <= '9') ? NULL : p + 1;
    while (*p >= '0' && *p <= '9') p++;
    if (p == s || p - s > 9) return NULL;
    return p;
}

/* dot-separated identifiers; pre-release numeric identifiers must not have leading zeros */
static const char *ids(const char *p, int pre) {
    for (;;) {
        const char *s = p;
        int digits = 1;
        while (is_alnum_h(*p)) { if (!(*p >= '0' && *p <= '9')) digits = 0; p++; }
        if (p == s) return NULL;
        if (pre && digits && p - s > 1 && *s == '0') return NULL;
        if (*p != '.') return p;
        p++;
    }
}

int pkg_semver_strict(const char *v) {
    const char *p = v;
    int i;
    if (!v || !*v || strlen(v) >= PKG_VER_MAX) return 0;
    for (i = 0; i < 3; i++) {
        if (!(p = num_id(p))) return 0;
        if (i < 2) { if (*p != '.') return 0; p++; }
    }
    if (*p == '-') { if (!(p = ids(p + 1, 1))) return 0; }
    if (*p == '+') { if (!(p = ids(p + 1, 0))) return 0; }
    return *p == 0;
}

static int clause_strict(const char *s, size_t n) {
    char tok[PKG_VER_MAX + 4];
    const char *v = tok;
    if (n == 1 && s[0] == '*') return 1;
    if (n >= sizeof tok) return 0;
    memcpy(tok, s, n);
    tok[n] = 0;
    if (*v == '>' || *v == '<') { v++; if (*v == '=') v++; }
    else if (*v == '=') { v++; if (*v == '=') v++; }
    else if (*v == '^' || *v == '~') v++;
    return pkg_semver_strict(v);
}

int pkg_constraint_strict(const char *c) {
    const char *p = c;
    int any = 0;
    if (!c || !*c || strlen(c) >= 128) return 0;
    for (;;) {
        const char *bar = strstr(p, "||"), *e = bar ? bar : p + strlen(p);
        int clauses = 0;
        while (p < e) {
            size_t n = 0;
            while (p < e && *p == ' ') p++;
            if (p >= e) break;
            while (p + n < e && p[n] != ' ') n++;
            if (!clause_strict(p, n)) return 0;
            clauses++;
            p += n;
        }
        if (!clauses) return 0;     /* empty alternative ("a ||", "|| b") */
        any = 1;
        if (!bar) break;
        p = bar + 2;
    }
    return any;
}
