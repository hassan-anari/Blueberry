/* Provider-independent semantic analysis: native WordPiece tokenizer, ShenavaSanj plugin loader, rule-based and
 * frequency-based scorers, sentence/phrase/line grouping, emphasis and highlight selection, readability metrics.
 * Semantic importance is kept separate from acoustic confidence (words[].asr_conf) and visual emphasis. */
#include "bbsi.h"
#include "bb_platform.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ================================================================ WordPiece (BERT uncased) */
struct bbsi_wordpiece { char **tok; int n; int *tab; int tabn; int unk, cls, sep; };
static uint32_t fnv(const char *s, size_t n) { uint32_t h = 2166136261u; for (size_t i = 0; i < n; i++) { h ^= (unsigned char)s[i]; h *= 16777619u; } return h; }
static int wp_lookup(const bbsi_wordpiece *wp, const char *s, size_t n) {
    uint32_t h = fnv(s, n) & (uint32_t)(wp->tabn - 1);
    for (;;) { int i = wp->tab[h]; if (i < 0) return -1; if (strlen(wp->tok[i]) == n && !memcmp(wp->tok[i], s, n)) return i; h = (h + 1) & (uint32_t)(wp->tabn - 1); }
}
bbsi_wordpiece *bbsi_wp_load(const char *path, bbsi_err *e) {
    size_t len; char *s = bb_read_file(path, &len);
    if (!s) { bbsi_seterr(e, BBSI_EIO, "cannot read vocab %s", path); return NULL; }
    bbsi_wordpiece *wp = (bbsi_wordpiece *)calloc(1, sizeof *wp);
    int cap = 1024; wp->tok = (char **)malloc(sizeof(char *) * (size_t)cap);
    for (char *p = s; *p;) {
        char *q = strchr(p, '\n'); if (q) *q = 0;
        size_t l = strlen(p); if (l && p[l - 1] == '\r') p[l - 1] = 0;
        if (wp->n == cap) { cap *= 2; wp->tok = (char **)realloc(wp->tok, sizeof(char *) * (size_t)cap); }
        wp->tok[wp->n] = (char *)malloc(strlen(p) + 1); strcpy(wp->tok[wp->n], p); wp->n++;
        if (!q) break; p = q + 1;
    }
    free(s);
    wp->tabn = 1; while (wp->tabn < wp->n * 2) wp->tabn <<= 1;
    wp->tab = (int *)malloc(sizeof(int) * (size_t)wp->tabn); for (int i = 0; i < wp->tabn; i++) wp->tab[i] = -1;
    for (int i = 0; i < wp->n; i++) { uint32_t h = fnv(wp->tok[i], strlen(wp->tok[i])) & (uint32_t)(wp->tabn - 1); while (wp->tab[h] >= 0) h = (h + 1) & (uint32_t)(wp->tabn - 1); wp->tab[h] = i; }
    wp->unk = wp_lookup(wp, "[UNK]", 5); wp->cls = wp_lookup(wp, "[CLS]", 5); wp->sep = wp_lookup(wp, "[SEP]", 5);
    if (wp->unk < 0 || wp->cls < 0 || wp->sep < 0) { bbsi_seterr(e, BBSI_ESCHEMA, "vocab lacks special tokens"); bbsi_wp_free(wp); return NULL; }
    return wp;
}
void bbsi_wp_free(bbsi_wordpiece *wp) { if (!wp) return; for (int i = 0; i < wp->n; i++) free(wp->tok[i]); free(wp->tok); free(wp->tab); free(wp); }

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
static int wp_word(const bbsi_wordpiece *wp, const char *s, size_t n, int32_t *ids, int cap, int k) {
    if (bbsi_utf8_len(s) > 100) { if (k < cap) ids[k] = wp->unk; return k + 1; }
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
int bbsi_wp_encode(const bbsi_wordpiece *wp, const char *const *words, int n, int max_len, int32_t *ids, int *word_of, int cap) {
    int k = 0;
    if (k < cap) { ids[k] = wp->cls; word_of[k] = -1; } k++;
    char norm[2048];
    for (int wi = 0; wi < n; wi++) {
        /* normalise */
        int nl = 0; const char *p = words[wi]; uint32_t c; int b;
        while ((b = bbsi_utf8_next(p, &c)) > 0 && nl < (int)sizeof norm - 8) {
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
            uint32_t cc; int bb = bbsi_utf8_next(norm + i, &cc);
            if (cc == ' ') { i += bb; continue; }
            int j = i;
            if (is_punct(cc)) j = i + bb;
            else { while (j < nl) { uint32_t c2; int b2 = bbsi_utf8_next(norm + j, &c2); if (c2 == ' ' || is_punct(c2)) break; j += b2; } }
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

/* ================================================================ ShenavaSanj plugin */
typedef int (*abi_fn)(void);
typedef void *(*open_fn)(const char *, int, char *, int);
typedef int (*run_fn)(void *, const int64_t *, int, float *, char *, int);
typedef void (*close_fn)(void *);
typedef const char *(*info_fn)(void);
struct bbsi_sem_model { void *lib, *h; run_fn run; close_fn close; bbsi_wordpiece *wp; double load_ms; char info[512]; };

bbsi_sem_model *bbsi_sem_model_load(const char *plugin, const char *model, const char *vocab, int threads, bbsi_err *e) {
    double t0 = bb_now(); char err[512] = {0};
    void *lib = bb_dl_open(plugin, err, sizeof err);
    if (!lib) { bbsi_seterr(e, BBSI_EMISSING, "plugin %s: %s", plugin, err); return NULL; }
    abi_fn abi = (abi_fn)bb_dl_sym(lib, "bbss_abi_version"); open_fn op = (open_fn)bb_dl_sym(lib, "bbss_open");
    run_fn rn = (run_fn)bb_dl_sym(lib, "bbss_run"); close_fn cl = (close_fn)bb_dl_sym(lib, "bbss_close"); info_fn inf = (info_fn)bb_dl_sym(lib, "bbss_info");
    if (!abi || !op || !rn || !cl || abi() != 1) { bbsi_seterr(e, BBSI_ECAP, "plugin ABI mismatch"); bb_dl_close(lib); return NULL; }
    bbsi_wordpiece *wp = bbsi_wp_load(vocab, e);
    if (!wp) { bb_dl_close(lib); return NULL; }
    void *h = op(model, threads, err, sizeof err);
    if (!h) { bbsi_seterr(e, BBSI_EIO, "model open failed: %s", err); bbsi_wp_free(wp); bb_dl_close(lib); return NULL; }
    bbsi_sem_model *m = (bbsi_sem_model *)calloc(1, sizeof *m);
    m->lib = lib; m->h = h; m->run = rn; m->close = cl; m->wp = wp; m->load_ms = (bb_now() - t0) * 1000;
    snprintf(m->info, sizeof m->info, "%s", inf ? inf() : "shenavasanj plugin");
    return m;
}
void bbsi_sem_model_free(bbsi_sem_model *m) { if (!m) return; m->close(m->h); bbsi_wp_free(m->wp); bb_dl_close(m->lib); free(m); }
double bbsi_sem_model_load_ms(const bbsi_sem_model *m) { return m ? m->load_ms : 0; }
const char *bbsi_sem_model_info(const bbsi_sem_model *m) { return m ? m->info : ""; }

/* windows of whole words: <= 62 sub-words per window; consecutive windows overlap by >= 16 sub-words of left context.
 * a word takes its score from the first window in which it is not inside the left-context overlap. */
int bbsi_sem_model_score(bbsi_sem_model *m, const char *const *words, int n, double *out, bbsi_err *e) {
    for (int i = 0; i < n; i++) out[i] = -1;
    int cap = 4096; int32_t *ids = (int32_t *)malloc(sizeof(int32_t) * (size_t)cap); int *wof = (int *)malloc(sizeof(int) * (size_t)cap);
    int64_t *ids64 = (int64_t *)malloc(sizeof(int64_t) * 64); float *sc = (float *)malloc(sizeof(float) * 64);
    /* per-word sub-word counts */
    int *cnt = (int *)calloc((size_t)(n ? n : 1), sizeof(int));
    for (int i = 0; i < n; i++) { int k = bbsi_wp_encode(m->wp, words + i, 1, 0, ids, wof, cap); cnt[i] = k - 2; if (cnt[i] < 1) cnt[i] = 1; }
    int start = 0, firstnew = 0, rc = 0; char err[256];
    while (firstnew < n) {
        int end = start, tok = 0;
        while (end < n && tok + cnt[end] <= 62) { tok += cnt[end]; end++; }
        if (end == start) end = start + 1;   /* single very long word: truncated */
        int k = bbsi_wp_encode(m->wp, words + start, end - start, 64, ids, wof, cap);
        for (int t = 0; t < k; t++) ids64[t] = ids[t];
        if (m->run(m->h, ids64, k, sc, err, sizeof err)) { bbsi_seterr(e, BBSI_EIO, "inference: %s", err); rc = BBSI_EIO; break; }
        int seen = -1;
        for (int t = 0; t < k; t++) { int w = wof[t]; if (w < 0 || w == seen) continue; seen = w; int gw = start + w; if (gw >= firstnew && out[gw] < 0) out[gw] = sc[t]; }
        firstnew = end;
        if (end >= n) break;
        /* next window starts so that >= 16 sub-words of left context precede firstnew */
        int ctx = 0, ns = end; while (ns > start + 1 && ctx < 16) { ns--; ctx += cnt[ns]; }
        start = ns;
    }
    for (int i = 0; i < n; i++) if (out[i] < 0) out[i] = 0;
    free(ids); free(wof); free(ids64); free(sc); free(cnt);
    return rc;
}

/* ================================================================ rule / frequency scorers */
static double rule_score(const char *w, uint32_t t, int len) {
    double s;
    if (t & BBSI_TAG_FILLER) s = 0.06;
    else if (t & BBSI_TAG_STOP) s = 0.16;
    else s = 0.42 + 0.05 * (len > 8 ? 4 : len > 5 ? 3 : len > 3 ? 2 : 1);
    if (t & BBSI_TAG_NUMBER) s = s < 0.82 ? 0.82 : s;
    if (t & (BBSI_TAG_PRICE)) s += 0.08;
    if (t & BBSI_TAG_CURRENCY) s = s < 0.7 ? 0.7 : s;
    if (t & BBSI_TAG_PERCENT) s = s < 0.72 ? 0.72 : s;
    if (t & BBSI_TAG_NAME) s = s < 0.8 ? 0.8 : s;
    if ((t & BBSI_TAG_LATIN) && !(t & BBSI_TAG_STOP)) s = s < 0.72 ? 0.72 : s;
    if (t & BBSI_TAG_QUESTION) s = s < 0.62 ? 0.62 : s;
    if (t & BBSI_TAG_NEGATION) s += 0.1;
    if (t & BBSI_TAG_CTA) s += 0.12;
    if (t & BBSI_TAG_INTENSIFIER) s = 0.45;
    if (t & BBSI_TAG_TIME_UNIT) s = s > 0.6 ? s : 0.6;
    (void)w;
    return s > 1 ? 1 : s;
}
/* frequency baseline: TF-IDF style. idf table optional (set by bbsi_sem_freq_set_idf); otherwise a stopword + length prior */
static struct { char **k; double *v; int n; double def; } g_idf;
void bbsi_sem_freq_set_idf(char **keys, double *vals, int n, double def) { g_idf.k = keys; g_idf.v = vals; g_idf.n = n; g_idf.def = def; }
static double idf_of(const char *key) { for (int i = 0; i < g_idf.n; i++) if (!strcmp(g_idf.k[i], key)) return g_idf.v[i]; return g_idf.def; }

int bbsi_sem_score_words(bbsi_sem_kind kind, bbsi_sem_model *m, const char *const *words, int n, double *out, bbsi_err *e) {
    if (n <= 0) return 0;
    uint32_t *tags = (uint32_t *)calloc((size_t)n, sizeof(uint32_t)); char key[512];
    for (int i = 0; i < n; i++) tags[i] = bbsi_fa_tags(words[i]);
    /* price context: number within 2 words before a currency/percent word */
    for (int i = 0; i < n; i++) if (tags[i] & (BBSI_TAG_CURRENCY | BBSI_TAG_PERCENT)) for (int j = i - 1; j >= 0 && j >= i - 3; j--) if (tags[j] & BBSI_TAG_NUMBER) { tags[j] |= BBSI_TAG_PRICE; tags[i] |= BBSI_TAG_PRICE; }
    int rc = 0;
    if (kind == BBSI_SEM_RULES) {
        for (int i = 0; i < n; i++) { bbsi_fa_key(words[i], key, sizeof key); out[i] = rule_score(words[i], tags[i], bbsi_utf8_len(key)); }
    } else if (kind == BBSI_SEM_FREQ) {
        double mx = 0;
        for (int i = 0; i < n; i++) {
            bbsi_fa_key(words[i], key, sizeof key);
            int tf = 0; char k2[512]; for (int j = 0; j < n; j++) { bbsi_fa_key(words[j], k2, sizeof k2); if (!strcmp(key, k2)) tf++; }
            double idf = g_idf.n ? idf_of(key) : ((tags[i] & (BBSI_TAG_STOP | BBSI_TAG_FILLER)) ? 0.3 : 1.0 + 0.1 * bbsi_utf8_len(key));
            out[i] = (1.0 + log((double)tf)) * idf; if (out[i] > mx) mx = out[i];
        }
        for (int i = 0; i < n; i++) out[i] = mx > 0 ? out[i] / mx : 0;
    } else if (kind == BBSI_SEM_MODEL || kind == BBSI_SEM_HYBRID) {
        if (!m) { bbsi_seterr(e, BBSI_EMISSING, "semantic model not loaded"); free(tags); return BBSI_EMISSING; }
        rc = bbsi_sem_model_score(m, words, n, out, e);
        if (!rc && kind == BBSI_SEM_HYBRID)
            for (int i = 0; i < n; i++) {
                /* model score, with deterministic floors for classes the creator use-case must not miss */
                if (tags[i] & BBSI_TAG_PRICE) out[i] = out[i] < 0.85 ? 0.85 : out[i];
                if (tags[i] & BBSI_TAG_FILLER) out[i] *= 0.5;
            }
    }
    free(tags);
    return rc;
}

/* ================================================================ document analysis */
void bbsi_analysis_defaults(bbsi_analysis_opts *o) {
    memset(o, 0, sizeof *o); o->kind = BBSI_SEM_RULES; o->sentence_pause_us = 700000; o->phrase_pause_us = 280000;
    o->max_chars_per_line = 26; o->max_lines = 2; o->highlight_threshold = 0.62; o->max_highlight_ratio = 0.34; o->suppress_fillers = 1;
}
static int vis(const bbsi_doc *d, int i) { return !d->w[i].deleted; }

void bbsi_doc_group(bbsi_doc *d, const bbsi_analysis_opts *o) {
    int sent = 0, phr = 0, line = 0, prev = -1, line_chars = 0, phrase_lines = 1;
    for (int i = 0; i < d->nw; i++) {
        bbsi_word *w = &d->w[i]; if (!vis(d, i)) { w->line = w->phrase = w->sentence = -1; continue; }
        w->tags = (w->tags & (BBSI_TAG_PRICE)) | bbsi_fa_tags(w->text);
        int len = bbsi_utf8_len(w->text);
        if (prev >= 0) {
            bbsi_word *p = &d->w[prev];
            int64_t gap = w->start_us - p->end_us;
            int new_sent = (p->tags & BBSI_TAG_PUNCT_END) || gap >= o->sentence_pause_us || strcmp(p->seg, w->seg) != 0;
            int keep_together = (p->tags & BBSI_TAG_NUMBER) && (w->tags & (BBSI_TAG_NUMBER | BBSI_TAG_CURRENCY | BBSI_TAG_PERCENT | BBSI_TAG_TIME_UNIT));
            int new_phrase = new_sent || (!keep_together && ((p->tags & BBSI_TAG_PUNCT_COMMA) || gap >= o->phrase_pause_us));
            int new_line = 0;
            if (!new_phrase && line_chars + 1 + len > o->max_chars_per_line && !keep_together) {
                if (phrase_lines >= o->max_lines) new_phrase = 1; else new_line = 1;
            }
            if (new_sent) sent++;
            if (new_phrase) { phr++; line++; line_chars = 0; phrase_lines = 1; }
            else if (new_line) { line++; line_chars = 0; phrase_lines++; }
        }
        w->sentence = sent; w->phrase = phr; w->line = line;
        line_chars += (line_chars ? 1 : 0) + len;
        prev = i;
    }
    /* move a dangling function word at the end of a line to the next line of the same phrase */
    for (int i = 0; i + 1 < d->nw; i++) {
        bbsi_word *w = &d->w[i]; if (!vis(d, i)) continue;
        int j = i + 1; while (j < d->nw && !vis(d, j)) j++;
        if (j >= d->nw) break;
        if (d->w[j].phrase == w->phrase && d->w[j].line != w->line && (w->tags & BBSI_TAG_STOP) && !(w->tags & BBSI_TAG_PUNCT_COMMA)) {
            int k = i - 1; while (k >= 0 && !vis(d, k)) k--;
            if (k >= 0 && d->w[k].line == w->line) w->line = d->w[j].line;
        }
    }
    /* emphasis & highlight per phrase */
    for (int i = 0; i < d->nw; i++) {
        bbsi_word *w = &d->w[i]; if (!vis(d, i)) { w->emphasis = 0; w->highlight = 0; continue; }
        double s = w->semantic >= 0 ? w->semantic : 0.3;
        if (o->suppress_fillers && (w->tags & BBSI_TAG_FILLER)) s *= 0.3;
        w->emphasis = w->ov_emphasis >= 0 ? w->ov_emphasis : (s > 1 ? 1 : s);
        w->highlight = 0;
    }
    int a = 0;
    while (a < d->nw) {
        while (a < d->nw && !vis(d, a)) a++;
        if (a >= d->nw) break;
        int ph = d->w[a].phrase, b = a, nv = 0;
        while (b < d->nw && (!vis(d, b) || d->w[b].phrase == ph)) { if (vis(d, b)) nv++; b++; }
        int allow = (int)floor(o->max_highlight_ratio * nv + 1e-9); if (allow < 1) allow = 1;
        for (int k = 0; k < allow; k++) {
            int best = -1;
            for (int i = a; i < b; i++) if (vis(d, i) && !d->w[i].highlight && d->w[i].ov_highlight < 0 && d->w[i].emphasis >= o->highlight_threshold &&
                                            !(o->suppress_fillers && (d->w[i].tags & BBSI_TAG_FILLER)) && (best < 0 || d->w[i].emphasis > d->w[best].emphasis)) best = i;
            if (best < 0) break;
            d->w[best].highlight = 1;
        }
        for (int i = a; i < b; i++) if (d->w[i].ov_highlight >= 0) d->w[i].highlight = d->w[i].ov_highlight;
        a = b;
    }
}

int bbsi_doc_analyze(bbsi_doc *d, const bbsi_analysis_opts *o, bbsi_err *e) {
    int n = 0; const char **words = (const char **)malloc(sizeof(char *) * (size_t)(d->nw + 1)); int *map = (int *)malloc(sizeof(int) * (size_t)(d->nw + 1));
    for (int i = 0; i < d->nw; i++) if (vis(d, i)) { map[n] = i; words[n++] = d->w[i].text; }
    double *sc = (double *)malloc(sizeof(double) * (size_t)(n + 1));
    double t0 = bb_now();
    int rc = bbsi_sem_score_words(o->kind, o->model, words, n, sc, e);
    d->sem_ms = (bb_now() - t0) * 1000;
    if (!rc) {
        static const char *names[] = {"rules", "frequency", "shenavasanj", "shenavasanj+rules"};
        snprintf(d->sem_provider, sizeof d->sem_provider, "%s", names[o->kind]);
        snprintf(d->sem_provider_version, sizeof d->sem_provider_version, "%s", o->kind >= BBSI_SEM_MODEL && o->model ? "ShenavaSanj-v1.0@c1f2c77" : "bbsi-" BBSI_VERSION);
        for (int k = 0; k < n; k++) {
            bbsi_word *w = &d->w[map[k]]; w->semantic = sc[k]; snprintf(w->sem_provider, sizeof w->sem_provider, "%s", names[o->kind]);
        }
        /* price tags are contextual: recompute here and keep in tags */
        for (int k = 0; k < n; k++) {
            uint32_t t = bbsi_fa_tags(words[k]);
            if (t & (BBSI_TAG_CURRENCY | BBSI_TAG_PERCENT)) for (int j = k - 1; j >= 0 && j >= k - 3; j--) if (bbsi_fa_tags(words[j]) & BBSI_TAG_NUMBER) { d->w[map[j]].tags |= BBSI_TAG_PRICE; d->w[map[k]].tags |= BBSI_TAG_PRICE; }
        }
        bbsi_doc_group(d, o);
        char det[256]; snprintf(det, sizeof det, "{\"provider\":\"%s\",\"version\":\"%s\",\"words\":%d,\"ms\":%.1f}", d->sem_provider, d->sem_provider_version, n, d->sem_ms);
        bbsi_doc_add_rev(d, "analyze", "system", det);
    }
    free(words); free(map); free(sc);
    return rc;
}

void bbsi_doc_readability(const bbsi_doc *d, int max_chars, bbsi_readability *r) {
    memset(r, 0, sizeof *r);
    int nl = 0, nh = 0, nv = 0; double sum = 0;
    int i = 0;
    while (i < d->nw) {
        while (i < d->nw && d->w[i].deleted) i++;
        if (i >= d->nw) break;
        int ln = d->w[i].phrase, j = i, chars = 0, first = 1; int64_t s = d->w[i].start_us, en = d->w[i].end_us;
        int line = d->w[i].line, lc = 0;
        while (j < d->nw && (d->w[j].deleted || d->w[j].phrase == ln)) {
            if (!d->w[j].deleted) {
                int l = bbsi_utf8_len(d->w[j].text);
                if (d->w[j].line != line) { if (lc > max_chars) r->lines_over_chars++; line = d->w[j].line; lc = 0; r->lines++; }
                lc += (lc ? 1 : 0) + l; chars += (first ? 0 : 1) + l; first = 0; en = d->w[j].end_us; nv++; nh += d->w[j].highlight;
            }
            j++;
        }
        if (lc > max_chars) r->lines_over_chars++;
        r->lines++;
        double dur = (en - s) / 1e6; if (dur < 0.05) dur = 0.05;
        double cps = chars / dur; sum += cps; nl++;
        if (cps > r->max_cps) r->max_cps = cps;
        if (dur < 0.7) r->cues_too_short++;
        if (cps > 20) r->cues_too_fast++;
        i = j;
    }
    r->mean_cps = nl ? sum / nl : 0; r->highlight_density = nv ? (double)nh / nv : 0;
}

/* Merge semantic results computed on a snapshot back into the live document (Lab worker -> UI thread).
 * Only analysis fields are copied (semantic, tags, provider); words, timestamps and user overrides are never touched.
 * A word is merged only when it still exists with identical text and is not deleted; everything else is counted stale
 * and keeps "not analysed" (semantic < 0) so the UI can show that the scores are out of date. */
int bbsi_doc_merge_semantic(bbsi_doc *dst, const bbsi_doc *src, const bbsi_analysis_opts *o, int *merged, int *stale, bbsi_err *e) {
    int m = 0, s = 0;
    if (strcmp(dst->document_id, src->document_id)) {
        if (merged) *merged = 0; if (stale) *stale = src->nw;
        bbsi_seterr(e, BBSI_EINTEGRITY, "semantic result belongs to another document (%s): discarded", src->document_id); return BBSI_EINTEGRITY;
    }
    for (int i = 0; i < src->nw; i++) {
        const bbsi_word *sw = &src->w[i]; if (sw->deleted || sw->semantic < 0) continue;
        int j = bbsi_doc_find(dst, sw->id);
        if (j < 0 || dst->w[j].deleted || strcmp(dst->w[j].text, sw->text)) { s++; if (j >= 0 && !dst->w[j].deleted && strcmp(dst->w[j].text, sw->text)) dst->w[j].semantic = -1; continue; }
        bbsi_word *dw = &dst->w[j]; dw->semantic = sw->semantic; dw->tags = sw->tags; snprintf(dw->sem_provider, sizeof dw->sem_provider, "%s", sw->sem_provider); m++;
    }
    snprintf(dst->sem_provider, sizeof dst->sem_provider, "%s", src->sem_provider);
    snprintf(dst->sem_provider_version, sizeof dst->sem_provider_version, "%s", src->sem_provider_version); dst->sem_ms = src->sem_ms;
    if (o) bbsi_doc_group(dst, o);
    char det[256]; snprintf(det, sizeof det, "{\"provider\":\"%s\",\"merged\":%d,\"stale\":%d}", src->sem_provider, m, s);
    bbsi_doc_add_rev(dst, "analyze.merge", "system", det);
    if (merged) *merged = m; if (stale) *stale = s;
    return 0;
}
bbsi_doc *bbsi_doc_clone(const bbsi_doc *d, bbsi_err *e) {
    char *s = bbsi_doc_serialize(d); if (!s) { bbsi_seterr(e, BBSI_EIO, "serialize failed"); return NULL; }
    bbsi_doc *c = bbsi_doc_parse(s, e); free(s); return c;
}
