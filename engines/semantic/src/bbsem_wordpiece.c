/* J4: native BERT WordPiece tokenizer (HF BertTokenizer, do_lower_case, strip_accents, tokenize_chinese_chars off for
 * the scripts Blueberry handles) with token-to-word mapping. Recovered from PR #8 semantic.c @ 62cd866 (115/115 id and
 * word-map parity with the upstream HF tokenizer on Windows run 47663681173). Production changes (PH06-J01):
 *   - vocab load is bounded (64 MiB, 1M entries), rejects empty/duplicate-free-of-specials vocabularies as CORRUPT,
 *     checks allocation failures;
 *   - bbsem_wp_size() exposed for compatibility checks.
 * Normalisation is used only to choose token ids; it never changes the stored word text. */
#include "bbsem_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ================================================================ WordPiece (BERT uncased) */
struct bbsem_wordpiece { char **tok; int n; int *tab; int tabn; int unk, cls, sep; };
static uint32_t fnv(const char *s, size_t n) { uint32_t h = 2166136261u; for (size_t i = 0; i < n; i++) { h ^= (unsigned char)s[i]; h *= 16777619u; } return h; }
static int wp_lookup(const bbsem_wordpiece *wp, const char *s, size_t n) {
    uint32_t h = fnv(s, n) & (uint32_t)(wp->tabn - 1);
    for (;;) { int i = wp->tab[h]; if (i < 0) return -1; if (strlen(wp->tok[i]) == n && !memcmp(wp->tok[i], s, n)) return i; h = (h + 1) & (uint32_t)(wp->tabn - 1); }
}
bbsem_wordpiece *bbsem_wp_load(const char *path, bbsem_err *e) {
    size_t len; char *s = bbsem_read_file(path, &len, 64u << 20), *p;
    bbsem_wordpiece *wp; int cap = 1024, i;
    if (!s) { bbsem_seterr(e, BBSEM_E_MISSING, "cannot read vocab %s", path); return NULL; }
    if (!len || !bbsem_utf8_valid(s, len)) { free(s); bbsem_seterr(e, BBSEM_E_CORRUPT, "vocab is empty or not UTF-8"); return NULL; }
    wp = (bbsem_wordpiece *)calloc(1, sizeof *wp);
    if (!wp || !(wp->tok = (char **)malloc(sizeof(char *) * (size_t)cap))) { free(wp); free(s); bbsem_seterr(e, BBSEM_E_NOMEM, "out of memory"); return NULL; }
    for (p = s; *p;) {
        char *q = strchr(p, '\n'); size_t l;
        if (q) *q = 0;
        l = strlen(p); if (l && p[l - 1] == '\r') p[--l] = 0;
        if (wp->n == cap) {
            char **nt;
            if (cap >= (1 << 20)) { free(s); bbsem_wp_free(wp); bbsem_seterr(e, BBSEM_E_CORRUPT, "vocab exceeds 1M entries"); return NULL; }
            nt = (char **)realloc(wp->tok, sizeof(char *) * (size_t)cap * 2);
            if (!nt) { free(s); bbsem_wp_free(wp); bbsem_seterr(e, BBSEM_E_NOMEM, "out of memory"); return NULL; }
            wp->tok = nt; cap *= 2;
        }
        if (!(wp->tok[wp->n] = (char *)malloc(l + 1))) { free(s); bbsem_wp_free(wp); bbsem_seterr(e, BBSEM_E_NOMEM, "out of memory"); return NULL; }
        memcpy(wp->tok[wp->n], p, l + 1); wp->n++;
        if (!q) break;
        p = q + 1;
    }
    free(s);
    wp->tabn = 1; while (wp->tabn < wp->n * 2) wp->tabn <<= 1;
    if (!(wp->tab = (int *)malloc(sizeof(int) * (size_t)wp->tabn))) { bbsem_wp_free(wp); bbsem_seterr(e, BBSEM_E_NOMEM, "out of memory"); return NULL; }
    for (i = 0; i < wp->tabn; i++) wp->tab[i] = -1;
    for (i = 0; i < wp->n; i++) {
        uint32_t h = fnv(wp->tok[i], strlen(wp->tok[i])) & (uint32_t)(wp->tabn - 1);
        while (wp->tab[h] >= 0) h = (h + 1) & (uint32_t)(wp->tabn - 1);
        wp->tab[h] = i;
    }
    wp->unk = wp_lookup(wp, "[UNK]", 5); wp->cls = wp_lookup(wp, "[CLS]", 5); wp->sep = wp_lookup(wp, "[SEP]", 5);
    if (wp->unk < 0 || wp->cls < 0 || wp->sep < 0) { bbsem_seterr(e, BBSEM_E_CORRUPT, "vocab lacks [UNK]/[CLS]/[SEP]"); bbsem_wp_free(wp); return NULL; }
    return wp;
}
void bbsem_wp_free(bbsem_wordpiece *wp) { int i; if (!wp) return; for (i = 0; i < wp->n; i++) free(wp->tok[i]); free(wp->tok); free(wp->tab); free(wp); }

static int put8(char *o, int n, uint32_t c) {
    if (c < 0x80) { o[n++] = (char)c; }
    else if (c < 0x800) { o[n++] = (char)(0xC0 | (c >> 6)); o[n++] = (char)(0x80 | (c & 0x3F)); }
    else if (c < 0x10000) { o[n++] = (char)(0xE0 | (c >> 12)); o[n++] = (char)(0x80 | ((c >> 6) & 0x3F)); o[n++] = (char)(0x80 | (c & 0x3F)); }
    else { o[n++] = (char)(0xF0 | (c >> 18)); o[n++] = (char)(0x80 | ((c >> 12) & 0x3F)); o[n++] = (char)(0x80 | ((c >> 6) & 0x3F)); o[n++] = (char)(0x80 | (c & 0x3F)); }
    return n;
}
/* BertNormalizer(clean_text, strip_accents (NFD + drop Mn), lowercase) restricted to the scripts Blueberry handles */
static int is_ctrl(uint32_t c) { if (c == '\t' || c == '\n' || c == '\r') return 0; return c < 0x20 || (c >= 0x7F && c < 0xA0) || c == 0x200B || c == 0x200C || c == 0x200D || c == 0x200E || c == 0x200F || c == 0xFEFF || (c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069) || c == 0x00AD || c == 0x061C; }
static int is_mn(uint32_t c) { return (c >= 0x0300 && c <= 0x036F) || (c >= 0x064B && c <= 0x065F) || c == 0x0670 || (c >= 0x06D6 && c <= 0x06DC) || (c >= 0x06DF && c <= 0x06E4) || c == 0x06E7 || c == 0x06E8 || (c >= 0x06EA && c <= 0x06ED); }
static uint32_t nfd_base(uint32_t c) {
    switch (c) { case 0x0622: case 0x0623: case 0x0625: return 0x0627; case 0x0624: return 0x0648; case 0x0626: return 0x064A;
    case 0x06C0: return 0x06D5; case 0x06C2: return 0x06C1; case 0x06D3: return 0x06D2; }
    if (c >= 0xC0 && c <= 0xFF) { static const char *m = "AAAAAA?CEEEEIIII?NOOOOO?OUUUUY??aaaaaa?ceeeeiiii?nooooo?ouuuuy?y"; char b = m[c - 0xC0]; if (b != '?') return (uint32_t)b; }
    return c;
}
static int is_punct(uint32_t c) {
    if ((c >= 33 && c <= 47) || (c >= 58 && c <= 64) || (c >= 91 && c <= 96) || (c >= 123 && c <= 126)) return 1;
    return c == 0x060C || c == 0x061B || c == 0x061F || c == 0x066A || c == 0x066B || c == 0x066C || c == 0x06D4 || c == 0x00AB || c == 0x00BB ||
           (c >= 0x2010 && c <= 0x2027) || (c >= 0x2030 && c <= 0x205E) || c == 0x00A1 || c == 0x00BF || c == 0x00B7 || c == 0x00A7 || c == 0x00B6 || (c >= 0x3000 && c <= 0x303F) || c == 0xFD3E || c == 0xFD3F;
}
static int wp_word(const bbsem_wordpiece *wp, const char *s, size_t n, int32_t *ids, int cap, int k) {
    if (bbsem_utf8_len(s) > 100) { if (k < cap) ids[k] = wp->unk; return k + 1; }
    size_t st = 0; int start_k = k; char buf[512];
    while (st < n) {
        size_t en = n; int cur = -1;
        while (en > st) {
            size_t bl = 0; if (st > 0) { memcpy(buf, "##", 2); bl = 2; }
            if (bl + (en - st) >= sizeof buf) { en--; continue; }
            memcpy(buf + bl, s + st, en - st); bl += en - st;
            cur = wp_lookup(wp, buf, bl);
            if (cur >= 0) break;
            do { en--; } while (en > st && ((unsigned char)s[en] & 0xC0) == 0x80);
        }
        if (cur < 0) { k = start_k; if (k < cap) ids[k] = wp->unk; return k + 1; }
        if (k < cap) ids[k] = cur;
        k++; st = en;
    }
    return k;
}
int bbsem_wp_encode(const bbsem_wordpiece *wp, const char *const *words, int n, int max_len, int32_t *ids, int *word_of, int cap) {
    int k = 0;
    if (k < cap) { ids[k] = wp->cls; word_of[k] = -1; } k++;
    char norm[2048];
    for (int wi = 0; wi < n; wi++) {
        /* normalise */
        int nl = 0; const char *p = words[wi]; uint32_t c; int b;
        while ((b = bbsem_utf8_next(p, &c)) > 0 && nl < (int)sizeof norm - 8) {
            p += b;
            if (c == 0 || c == 0xFFFD || is_ctrl(c)) continue;
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == 0xA0) c = ' ';
            c = nfd_base(c);
            if (is_mn(c)) continue;
            if (c >= 'A' && c <= 'Z') c += 32;
            nl = put8(norm, nl, c);
        }
        norm[nl] = 0;
        /* pre-tokenise: whitespace + every punctuation char separately */
        int i = 0;
        while (i < nl) {
            uint32_t cc; int bb = bbsem_utf8_next(norm + i, &cc);
            if (cc == ' ') { i += bb; continue; }
            int j = i;
            if (is_punct(cc)) j = i + bb;
            else { while (j < nl) { uint32_t c2; int b2 = bbsem_utf8_next(norm + j, &c2); if (c2 == ' ' || is_punct(c2)) break; j += b2; } }
            int k0 = k;
            k = wp_word(wp, norm + i, (size_t)(j - i), ids, cap, k);
            for (int t = k0; t < k && t < cap; t++) word_of[t] = wi;
            i = j;
        }
    }
    if (max_len > 0 && k > max_len - 1) k = max_len - 1;   /* truncation keeps [CLS] + first tokens, then [SEP] */
    if (k < cap) { ids[k] = wp->sep; word_of[k] = -1; } k++;
    return k;
}

int bbsem_wp_size(const bbsem_wordpiece *wp) { return wp ? wp->n : 0; }
