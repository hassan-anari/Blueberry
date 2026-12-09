/* J2: deterministic Rules provider (default, offline, no model / runtime / network).
 *
 * Base importance = PR #8 rule_score() and price context, recovered byte-for-byte in behaviour from
 * spikes/subtitle_intelligence/src/semantic.c @ 62cd866b592a4f49ebb7b83bdc9583dce03d8d0a (verified against the PR #8
 * Windows output pr8_win_rules.jsonl, run 47663681173). J2 adds documented, deterministic context rules on top:
 *   R1 repetition: an immediate repeat of the same analysis key (stutter "من من") is flagged REPEAT and its importance
 *      halved; the first occurrence keeps its score. Words are never dropped.
 *   R2 quantity: a number followed within two words by a unit / currency / percent word marks both QUANTITY
 *      (meaningful quantity, kept together by the boundary rule).
 *   R3 intensifier target: the first non-function word after an intensifier ("خیلی مهم") gains +0.08.
 *   R4 negation keeps PR #8's +0.10; question words keep the 0.62 floor; "!" and a final "؟/?" are flagged
 *      (EXCLAMATION / QUESTION_END) as emphasis indicators for the composer, without changing scores.
 * Confidence of a rules recommendation is a fixed per-class certainty (uncalibrated, see SEMANTIC_ENGINE.md). */
#include "bbsem_internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

double bbsem_rules_base_score(uint32_t t, int key_len);
double bbsem_rules_base_score(uint32_t t, int len) {
    double s;
    if (t & BBSEM_F_FILLER) s = 0.06;
    else if (t & BBSEM_F_FUNCTION) s = 0.16;
    else s = 0.42 + 0.05 * (len > 8 ? 4 : len > 5 ? 3 : len > 3 ? 2 : 1);
    if (t & BBSEM_F_NUMBER) s = s < 0.82 ? 0.82 : s;
    if (t & BBSEM_F_PRICE) s += 0.08;
    if (t & BBSEM_F_CURRENCY) s = s < 0.7 ? 0.7 : s;
    if (t & BBSEM_F_PERCENT) s = s < 0.72 ? 0.72 : s;
    if (t & BBSEM_F_NAME) s = s < 0.8 ? 0.8 : s;
    if ((t & BBSEM_F_LATIN) && !(t & BBSEM_F_FUNCTION)) s = s < 0.72 ? 0.72 : s;
    if (t & BBSEM_F_QUESTION_WORD) s = s < 0.62 ? 0.62 : s;
    if (t & BBSEM_F_NEGATION) s += 0.1;
    if (t & BBSEM_F_CTA) s += 0.12;
    if (t & BBSEM_F_INTENSIFIER) s = 0.45;
    if (t & BBSEM_F_UNIT) s = s > 0.6 ? s : 0.6;
    return s > 1 ? 1 : s;
}

void bbsem_rules_flags(const bbsem_input *in, uint32_t *flags) {
    int n = in->n, i, j;
    char a[512], b[512];
    for (i = 0; i < n; i++) flags[i] = bbsem_fa_flags(in->w[i].text);
    /* PR #8 price context: number within 3 words before a currency/percent word */
    for (i = 0; i < n; i++)
        if (flags[i] & (BBSEM_F_CURRENCY | BBSEM_F_PERCENT))
            for (j = i - 1; j >= 0 && j >= i - 3; j--)
                if (flags[j] & BBSEM_F_NUMBER) { flags[j] |= BBSEM_F_PRICE; flags[i] |= BBSEM_F_PRICE; }
    /* R2 quantity */
    for (i = 0; i < n; i++)
        if (flags[i] & BBSEM_F_NUMBER)
            for (j = i + 1; j < n && j <= i + 2; j++)
                if (flags[j] & (BBSEM_F_UNIT | BBSEM_F_CURRENCY | BBSEM_F_PERCENT)) { flags[i] |= BBSEM_F_QUANTITY; flags[j] |= BBSEM_F_QUANTITY; break; }
    /* R1 immediate repetition (same key, same segment, no sentence end between) */
    for (i = 1; i < n; i++) {
        if (strcmp(in->w[i].segment_id, in->w[i - 1].segment_id) || (flags[i - 1] & BBSEM_F_SENTENCE_END)) continue;
        bbsem_fa_key(in->w[i].text, a, sizeof a); bbsem_fa_key(in->w[i - 1].text, b, sizeof b);
        if (a[0] && !strcmp(a, b)) flags[i] |= BBSEM_F_REPEAT;
    }
}

static double rules_conf(uint32_t t) {
    if (t & (BBSEM_F_FILLER | BBSEM_F_PRICE | BBSEM_F_NUMBER | BBSEM_F_CURRENCY | BBSEM_F_PERCENT)) return 0.8;
    if (t & (BBSEM_F_FUNCTION | BBSEM_F_REPEAT)) return 0.7;
    if (t & (BBSEM_F_NAME | BBSEM_F_LATIN | BBSEM_F_NEGATION | BBSEM_F_QUESTION_WORD | BBSEM_F_CTA)) return 0.6;
    return 0.4; /* plain content word: length prior only */
}

void bbsem_rules_scores(const bbsem_input *in, const uint32_t *flags, double *score, double *conf) {
    int n = in->n, i, j;
    char key[512];
    for (i = 0; i < n; i++) {
        bbsem_fa_key(in->w[i].text, key, sizeof key);
        score[i] = bbsem_rules_base_score(flags[i], bbsem_utf8_len(key));
        if (conf) conf[i] = rules_conf(flags[i]);
    }
    for (i = 0; i < n; i++) {
        if (flags[i] & BBSEM_F_REPEAT) score[i] *= 0.5;                        /* R1 */
        if (flags[i] & BBSEM_F_INTENSIFIER)                                     /* R3 */
            for (j = i + 1; j < n && j <= i + 2; j++) {
                if (flags[j] & (BBSEM_F_FUNCTION | BBSEM_F_FILLER | BBSEM_F_INTENSIFIER)) continue;
                score[j] += 0.08; if (score[j] > 1) score[j] = 1;
                break;
            }
    }
}

void bbsem_rules_breaks(const bbsem_input *in, const uint32_t *flags, const bbsem_options *o, bbsem_break *brk) {
    int n = in->n, i;
    for (i = 0; i < n; i++) {
        const bbsem_word *p = &in->w[i];
        int64_t gap;
        int keep_together, sent, phr;
        if (i + 1 >= n) { brk[i] = BBSEM_BREAK_SENTENCE; continue; }
        gap = in->w[i + 1].start_us - p->end_us; /* read-only timing; never modified */
        sent = (flags[i] & BBSEM_F_SENTENCE_END) || gap >= o->sentence_pause_us || strcmp(p->segment_id, in->w[i + 1].segment_id) != 0;
        keep_together = (flags[i] & BBSEM_F_NUMBER) && (flags[i + 1] & (BBSEM_F_NUMBER | BBSEM_F_CURRENCY | BBSEM_F_PERCENT | BBSEM_F_UNIT));
        phr = !keep_together && ((flags[i] & BBSEM_F_COMMA) || gap >= o->phrase_pause_us);
        brk[i] = sent ? BBSEM_BREAK_SENTENCE : phr ? BBSEM_BREAK_PHRASE : BBSEM_BREAK_NONE;
    }
}
