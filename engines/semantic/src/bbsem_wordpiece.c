/* J4: native BERT WordPiece tokenizer (HF BertTokenizer, do_lower_case, strip_accents, tokenize_chinese_chars off for
 * the scripts Blueberry handles) with token-to-word mapping. Recovered from PR #8 semantic.c @ 62cd866 (115/115 id and
 * word-map parity with the upstream HF tokenizer on Windows run 47663681173). Production changes (PH06-J01):
 *   - vocab load is bounded (64 MiB, 1M entries), rejects empty/duplicate-free-of-specials vocabularies as CORRUPT,
 *     checks allocation failures;
 *   - bbsem_wp_size() exposed for compatibility checks.
 * PH06-J02 (QA F1): the hand-written normaliser subset is replaced by the exact upstream behaviour table (see below).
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
    size_t len; char *s = bbsem_read_file(path, &len, 64u << 20);
    if (!s) { bbsem_seterr(e, BBSEM_E_MISSING, "cannot read vocab %s", path); return NULL; }
    return bbsem_wp_load_buf(s, len, e);
}
/* parse a vocabulary already in memory (takes ownership of s, NUL-terminated); used by the model loader so the vocab
 * is parsed from exactly the bytes whose SHA-256 was verified (PH06-J02, QA F10) */
bbsem_wordpiece *bbsem_wp_load_buf(char *s, size_t len, bbsem_err *e) {
    char *p; bbsem_wordpiece *wp; int cap = 1024, i;
    if (len > (64u << 20)) { free(s); bbsem_seterr(e, BBSEM_E_CORRUPT, "vocab too large"); return NULL; }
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

/* ---------------------------------------------------------------- upstream BertNormalizer + BertPreTokenizer (PH06-J02 R1)
 * Exact per-code-point behaviour of the pinned upstream tokenizer (tokenizer.json 7ee3c3a8..., HF tokenizers 0.23.3),
 * generated by tools/gen_bertnorm_table.py from an exhaustive probe of every Unicode scalar value (QA finding F1):
 * clean_text (U+0000, U+FFFD, Cc/Cf/Cn/Co/Cs removed, White_Space -> ' '), handle_chinese_chars (isolated),
 * NFD + nonspacing-mark removal, per-character lowercase, canonical reordering of retained non-starters, BERT
 * punctuation/whitespace pre-tokenisation. Normalisation only chooses token ids; stored word text is never changed. */
#include "bbsem_bertnorm_table.h"
#define BN_BARRIER 0xFFFFFFFFu
static int bn_in(const uint32_t (*r)[2], int n, uint32_t c) {
    int lo = 0, hi = n - 1;
    while (lo <= hi) { int m = (lo + hi) / 2; if (c < r[m][0]) hi = m - 1; else if (c > r[m][1]) lo = m + 1; else return 1; }
    return 0;
}
static int bn_map(uint32_t c) {
    int lo = 0, hi = BN_MAP_N - 1;
    while (lo <= hi) { int m = (lo + hi) / 2; if (c < BN_MAP[m].cp) hi = m - 1; else if (c > BN_MAP[m].cp) lo = m + 1; else return m; }
    return -1;
}
static int bn_ccc(uint32_t c) {
    int lo = 0, hi = BN_CCC_N - 1;
    if (c == BN_BARRIER) return 0;
    while (lo <= hi) { int m = (lo + hi) / 2; if (c < BN_CCC[m].cp) hi = m - 1; else if (c > BN_CCC[m].cp) lo = m + 1; else return BN_CCC[m].ccc; }
    return 0;
}
typedef struct { uint32_t *v; int n, cap; int fail; } cpbuf;
static void cp_push(cpbuf *b, uint32_t c) {
    if (b->fail) return;
    if (b->n == b->cap) {
        int nc = b->cap ? b->cap * 2 : 256; uint32_t *nv = (uint32_t *)realloc(b->v, sizeof(uint32_t) * (size_t)nc);
        if (!nv) { b->fail = 1; return; }
        b->v = nv; b->cap = nc;
    }
    b->v[b->n++] = c;
}
/* normalised code points of one word (appended to b) */
static void bn_normalize(const char *w, cpbuf *b) {
    uint32_t c; int k, start = b->n, i, j;
    while ((k = bbsem_utf8_next(w, &c)) > 0) {
        w += k;
        if (bn_in(BN_DEL, BN_DEL_N, c)) { if (bn_in(BN_BAR, BN_BAR_N, c)) cp_push(b, BN_BARRIER); continue; }
        if (c >= 0xAC00 && c <= 0xD7A3) { /* Hangul syllable: canonical decomposition */
            uint32_t s = c - 0xAC00, t = 0x11A7 + s % 28;
            cp_push(b, 0x1100 + s / 588); cp_push(b, 0x1161 + (s % 588) / 28); if (t != 0x11A7) cp_push(b, t);
            continue;
        }
        {
            int iso = bn_in(BN_ISO, BN_ISO_N, c), m = bn_map(c);
            if (iso) cp_push(b, ' ');
            if (m < 0) cp_push(b, c);
            else {
                const char *p = (const char *)BN_BLOB + BN_MAP[m].off, *e = p + BN_MAP[m].len; uint32_t d;
                while (p < e && (k = bbsem_utf8_next(p, &d)) > 0) { cp_push(b, d); p += k; }
            }
            if (iso) cp_push(b, ' ');
        }
    }
    /* canonical ordering of retained non-starters (stable, as NFD) */
    for (i = start + 1; i < b->n && !b->fail; i++) {
        uint32_t x = b->v[i]; int cx = bn_ccc(x);
        if (!cx) continue;
        for (j = i; j > start && bn_ccc(b->v[j - 1]) > cx; j--) b->v[j] = b->v[j - 1];
        b->v[j] = x;
    }
    for (i = j = start; i < b->n && !b->fail; i++) if (b->v[i] != BN_BARRIER) b->v[j++] = b->v[i];
    if (!b->fail) b->n = j;
}

/* WordPiece for one pre-token of nc code points (greedy longest match, "##" continuation, >100 chars -> [UNK]) */
static int wp_word(const bbsem_wordpiece *wp, const uint32_t *cp, int nc, int32_t *ids, int cap, int k) {
    char buf[8 + 4 * 100]; int st = 0, start_k = k;
    if (nc > 100) { if (k < cap) ids[k] = wp->unk; return k + 1; }
    while (st < nc) {
        int en = nc, cur = -1;
        while (en > st) {
            int bl = 0, i;
            if (st > 0) { buf[0] = '#'; buf[1] = '#'; bl = 2; }
            for (i = st; i < en; i++) bl = put8(buf, bl, cp[i]);
            cur = wp_lookup(wp, buf, (size_t)bl);
            if (cur >= 0) break;
            en--;
        }
        if (cur < 0) { k = start_k; if (k < cap) ids[k] = wp->unk; return k + 1; }
        if (k < cap) ids[k] = cur;
        k++; st = en;
    }
    return k;
}
int bbsem_wp_encode(const bbsem_wordpiece *wp, const char *const *words, int n, int max_len, int32_t *ids, int *word_of, int cap) {
    int k = 0, wi; cpbuf b = {0};
    if (k < cap) { ids[k] = wp->cls; word_of[k] = -1; } k++;
    for (wi = 0; wi < n; wi++) {
        int i = 0;
        b.n = 0;
        bn_normalize(words[wi], &b);
        if (b.fail) break; /* allocation failure: the caller sees no tokens for the remaining words */
        while (i < b.n) {
            int j = i, k0 = k, t;
            uint32_t cc = b.v[i];
            if (bn_in(BN_SPC, BN_SPC_N, cc)) { i++; continue; }
            if (bn_in(BN_PUN, BN_PUN_N, cc)) j = i + 1;
            else while (j < b.n && !bn_in(BN_SPC, BN_SPC_N, b.v[j]) && !bn_in(BN_PUN, BN_PUN_N, b.v[j])) j++;
            k = wp_word(wp, b.v + i, j - i, ids, cap, k);
            for (t = k0; t < k && t < cap; t++) word_of[t] = wi;
            i = j;
        }
    }
    free(b.v);
    if (max_len > 0 && k > max_len - 1) k = max_len - 1;   /* truncation keeps [CLS] + first tokens, then [SEP] */
    if (k < cap) { ids[k] = wp->sep; word_of[k] = -1; } k++;
    return k;
}

const char *bbsem_wp_normalizer_source(void) { return BBSEM_BERTNORM_SOURCE; }
int bbsem_wp_size(const bbsem_wordpiece *wp) { return wp ? wp->n : 0; }
