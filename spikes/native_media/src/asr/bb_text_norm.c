#include "bb_text_norm.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static int dec(const unsigned char *s, uint32_t *cp) {
    if (s[0] < 0x80) { *cp = s[0]; return 1; }
    if ((s[0] & 0xE0) == 0xC0 && s[1]) { *cp = ((uint32_t)(s[0] & 0x1F) << 6) | (s[1] & 0x3F); return 2; }
    if ((s[0] & 0xF0) == 0xE0 && s[1] && s[2]) { *cp = ((uint32_t)(s[0] & 0x0F) << 12) | ((uint32_t)(s[1] & 0x3F) << 6) | (s[2] & 0x3F); return 3; }
    if ((s[0] & 0xF8) == 0xF0 && s[1] && s[2] && s[3]) { *cp = ((uint32_t)(s[0] & 0x07) << 18) | ((uint32_t)(s[1] & 0x3F) << 12) | ((uint32_t)(s[2] & 0x3F) << 6) | (s[3] & 0x3F); return 4; }
    *cp = 0xFFFD; return 1;
}
static int enc(uint32_t c, char *o) {
    if (c < 0x80) { o[0] = (char)c; return 1; }
    if (c < 0x800) { o[0] = (char)(0xC0 | (c >> 6)); o[1] = (char)(0x80 | (c & 0x3F)); return 2; }
    if (c < 0x10000) { o[0] = (char)(0xE0 | (c >> 12)); o[1] = (char)(0x80 | ((c >> 6) & 0x3F)); o[2] = (char)(0x80 | (c & 0x3F)); return 3; }
    o[0] = (char)(0xF0 | (c >> 18)); o[1] = (char)(0x80 | ((c >> 12) & 0x3F)); o[2] = (char)(0x80 | ((c >> 6) & 0x3F)); o[3] = (char)(0x80 | (c & 0x3F)); return 4;
}
static int is_punct(uint32_t c) {
    if (c < 0x80) return !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == ' ');
    return c == 0x060C || c == 0x061B || c == 0x061F || c == 0x00AB || c == 0x00BB || c == 0x2026 || c == 0x066B ||
           c == 0x066C || c == 0x066A || c == 0x2013 || c == 0x2014 || c == 0x201C || c == 0x201D || c == 0x2018 ||
           c == 0x2019 || c == 0x06D4 || c == 0x00A0;
}

int bb_norm_fa(const char *in, char *out, size_t cap) {
    size_t o = 0; int space = 1;
    for (const unsigned char *p = (const unsigned char *)in; *p && o + 5 < cap;) {
        uint32_t c; p += dec(p, &c);
        if (c == 0x064A || c == 0x0649) c = 0x06CC;
        else if (c == 0x0643) c = 0x06A9;
        else if (c == 0x0629) c = 0x0647;
        if ((c >= 0x064B && c <= 0x065F) || c == 0x0670 || c == 0x0640) continue;
        if (c == 0x200C || c == '\t' || c == '\n' || c == '\r') c = ' ';
        else if (c == 0x200B || c == 0x200D || c == 0x200E || c == 0x200F || (c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069) || c == 0xFEFF) continue;
        if (c >= 0x06F0 && c <= 0x06F9) c = '0' + (c - 0x06F0);
        else if (c >= 0x0660 && c <= 0x0669) c = '0' + (c - 0x0660);
        if (c == 0x066C) continue;   /* Persian thousands separator joins digits */
        if (is_punct(c)) c = ' ';
        if (c >= 'A' && c <= 'Z') c += 32;
        if (c == ' ') { if (!space) { out[o++] = ' '; space = 1; } continue; }
        o += (size_t)enc(c, out + o); space = 0;
    }
    if (o && out[o - 1] == ' ') o--;
    out[o] = 0;
    return (int)o;
}

static int lev(const uint32_t *a, int n, const uint32_t *b, int m) {
    int *prev = malloc(sizeof(int) * (size_t)(m + 1)), *cur = malloc(sizeof(int) * (size_t)(m + 1));
    for (int j = 0; j <= m; j++) prev[j] = j;
    for (int i = 1; i <= n; i++) {
        cur[0] = i;
        for (int j = 1; j <= m; j++) {
            int c = prev[j - 1] + (a[i - 1] != b[j - 1]);
            if (prev[j] + 1 < c) c = prev[j] + 1;
            if (cur[j - 1] + 1 < c) c = cur[j - 1] + 1;
            cur[j] = c;
        }
        int *t = prev; prev = cur; cur = t;
    }
    int d = prev[m]; free(prev); free(cur);
    return d;
}

/* words hashed to 32-bit ids (FNV-1a); collisions are astronomically unlikely at this scale */
static int words(const char *s, uint32_t *ids, int cap) {
    int n = 0;
    while (*s && n < cap) {
        while (*s == ' ') s++;
        if (!*s) break;
        uint32_t h = 2166136261u;
        while (*s && *s != ' ') { h ^= (unsigned char)*s++; h *= 16777619u; }
        ids[n++] = h;
    }
    return n;
}
static int chars(const char *s, uint32_t *cps, int cap) {
    int n = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p && n < cap;) { uint32_t c; p += dec(p, &c); if (c != ' ') cps[n++] = c; }
    return n;
}

int bb_wer(const char *r, const char *h, int *edits, int *ref_words) {
    static uint32_t a[4096], b[4096];
    int n = words(r, a, 4096), m = words(h, b, 4096);
    *edits = lev(a, n, b, m); *ref_words = n;
    return 0;
}
int bb_cer(const char *r, const char *h, int *edits, int *ref_chars) {
    static uint32_t a[16384], b[16384];
    int n = chars(r, a, 16384), m = chars(h, b, 16384);
    *edits = lev(a, n, b, m); *ref_chars = n;
    return 0;
}
