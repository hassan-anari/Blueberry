/* Persian text normalisation, ITN and WER/CER for the ASR lab.
 * Provenance: steps 1-6 are Phase 01A bb_text_norm.c (PR #4 @ 1718d50, spikes/native_media/src/asr/) unchanged in
 * behaviour; Phase 01R-A adds (a) optional spoken-number ITN (cardinals -> ASCII digits) so engines that spell
 * numbers (CTC Shenava) and those that write digits are scored by one rule, and (b) S/D/I counts.
 * scripts/bb_norm.py implements the identical rules for the benchmark; CI cross-checks both. */
#include "bb_text.h"
#include <stdint.h>
#include <stdio.h>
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

static int norm_base(const char *in, char *out, size_t cap) {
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
        if (c == 0x066C) continue;
        if (is_punct(c)) c = ' ';
        if (c >= 'A' && c <= 'Z') c += 32;
        if (c == ' ') { if (!space) { out[o++] = ' '; space = 1; } continue; }
        o += (size_t)enc(c, out + o); space = 0;
    }
    if (o && out[o - 1] == ' ') o--;
    out[o] = 0;
    return (int)o;
}

/* ---- spoken cardinal ITN (after base normalisation, so ZWNJ is already a space) */
typedef struct { const char *w; long long v; int kind; } numw; /* kind 0 unit/teen/tens/hundreds, 1 scale */
static const numw NUMS[] = {
    {"صفر",0,0},{"یک",1,0},{"دو",2,0},{"سه",3,0},{"چهار",4,0},{"پنج",5,0},{"شش",6,0},{"شیش",6,0},{"هفت",7,0},{"هشت",8,0},{"نه",9,0},
    {"ده",10,0},{"یازده",11,0},{"دوازده",12,0},{"سیزده",13,0},{"چهارده",14,0},{"پانزده",15,0},{"پونزده",15,0},{"شانزده",16,0},{"شونزده",16,0},
    {"هفده",17,0},{"هیفده",17,0},{"هجده",18,0},{"هیجده",18,0},{"نوزده",19,0},
    {"بیست",20,0},{"سی",30,0},{"چهل",40,0},{"پنجاه",50,0},{"شصت",60,0},{"هفتاد",70,0},{"هشتاد",80,0},{"نود",90,0},
    {"صد",100,0},{"یکصد",100,0},{"دویست",200,0},{"سیصد",300,0},{"چهارصد",400,0},{"پانصد",500,0},{"پونصد",500,0},{"ششصد",600,0},
    {"شیشصد",600,0},{"هفتصد",700,0},{"هشتصد",800,0},{"نهصد",900,0},
    {"هزار",1000,1},{"میلیون",1000000,1},{"میلیارد",1000000000,1}};
static const numw *numlookup(const char *w, size_t n) {
    for (size_t i = 0; i < sizeof NUMS / sizeof NUMS[0]; i++) if (strlen(NUMS[i].w) == n && !memcmp(NUMS[i].w, w, n)) return &NUMS[i];
    return NULL;
}
static void itn(const char *in, char *out, size_t cap) {
    const char *ws[2048]; size_t wl[2048]; int n = 0;
    for (const char *p = in; *p && n < 2048;) {
        while (*p == ' ') p++;
        if (!*p) break;
        const char *s = p; while (*p && *p != ' ') p++;
        ws[n] = s; wl[n] = (size_t)(p - s); n++;
    }
    size_t o = 0; out[0] = 0;
    for (int i = 0; i < n;) {
        const numw *nw = numlookup(ws[i], wl[i]);
        char tok[64]; const char *t = NULL; size_t tl = 0;
        if (nw) {
            long long total = 0, cur = 0; int j = i;
            while (j < n) {
                const numw *x = numlookup(ws[j], wl[j]);
                if (x) {
                    if (x->kind == 1) { total += (cur ? cur : 1) * x->v; cur = 0; } else cur += x->v;
                    j++;
                } else if (wl[j] == 2 && !memcmp(ws[j], "و", 2) && j + 1 < n && numlookup(ws[j + 1], wl[j + 1])) j++;
                else break;
            }
            total += cur;
            snprintf(tok, sizeof tok, "%lld", total); t = tok; tl = strlen(tok); i = j;
        } else { t = ws[i]; tl = wl[i]; i++; }
        if (o + tl + 2 >= cap) break;
        if (o) out[o++] = ' ';
        memcpy(out + o, t, tl); o += tl; out[o] = 0;
    }
}

int bb_norm_fa(const char *in, char *out, size_t cap, int flags) {
    if (!(flags & BB_NORM_ITN)) return norm_base(in, out, cap);
    char *tmp = (char *)malloc(cap);
    norm_base(in, tmp, cap);
    itn(tmp, out, cap);
    free(tmp);
    return (int)strlen(out);
}

/* Levenshtein with operation counts (substitution, deletion, insertion) */
static void lev(const uint32_t *a, int n, const uint32_t *b, int m, bb_errs *e) {
    int *D = (int *)malloc(sizeof(int) * (size_t)(n + 1) * (size_t)(m + 1));
#define AT(i, j) D[(size_t)(i) * (size_t)(m + 1) + (size_t)(j)]
    for (int i = 0; i <= n; i++) AT(i, 0) = i;
    for (int j = 0; j <= m; j++) AT(0, j) = j;
    for (int i = 1; i <= n; i++)
        for (int j = 1; j <= m; j++) {
            int c = AT(i - 1, j - 1) + (a[i - 1] != b[j - 1]);
            if (AT(i - 1, j) + 1 < c) c = AT(i - 1, j) + 1;
            if (AT(i, j - 1) + 1 < c) c = AT(i, j - 1) + 1;
            AT(i, j) = c;
        }
    e->sub = e->del = e->ins = 0; e->ref = n; e->hyp = m;
    int i = n, j = m;
    while (i > 0 || j > 0) {
        if (i > 0 && j > 0 && AT(i, j) == AT(i - 1, j - 1) + (a[i - 1] != b[j - 1])) { if (a[i - 1] != b[j - 1]) e->sub++; i--; j--; }
        else if (i > 0 && AT(i, j) == AT(i - 1, j) + 1) { e->del++; i--; }
        else { e->ins++; j--; }
    }
#undef AT
    free(D);
}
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
int bb_wer(const char *r, const char *h, bb_errs *e) {
    uint32_t *a = (uint32_t *)malloc(4 * 8192), *b = (uint32_t *)malloc(4 * 8192);
    int n = words(r, a, 8192), m = words(h, b, 8192);
    lev(a, n, b, m, e); free(a); free(b);
    return 0;
}
int bb_cer(const char *r, const char *h, bb_errs *e) {
    uint32_t *a = (uint32_t *)malloc(4 * 32768), *b = (uint32_t *)malloc(4 * 32768);
    int n = chars(r, a, 32768), m = chars(h, b, 32768);
    if ((size_t)n * (size_t)m > 400000000u) { free(a); free(b); return -1; } /* > ~1.6 GB matrix: refuse */
    lev(a, n, b, m, e); free(a); free(b);
    return 0;
}
double bb_errs_rate(const bb_errs *e) { return e->ref ? (double)(e->sub + e->del + e->ins) / e->ref : 0.0; }
