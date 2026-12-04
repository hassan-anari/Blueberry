/* Persian/English text normalisation and WER/CER (Phase 01A, G09).
 *
 * Documented normalisation applied identically to reference and hypothesis:
 *   1. Arabic letter variants -> Persian: U+064A ي -> U+06CC ی, U+0649 ى -> ی, U+0643 ك -> U+06A9 ک,
 *      U+0629 ة -> U+0647 ه, U+0623/0625/0622 kept (alef variants are meaningful in Persian spelling)
 *   2. remove diacritics U+064B..U+065F, U+0670, tatweel U+0640
 *   3. ZWNJ U+200C -> space (half-space vs space vs joined is a spelling-style choice, scored separately
 *      by bb_zwnj_stats); other zero-width / bidi controls removed
 *   4. Persian (U+06F0..9) and Arabic-Indic (U+0660..9) digits -> ASCII digits
 *   5. punctuation -> space (Latin punctuation, ، ؛ ؟ « » … and the Persian thousands separator ٬)
 *   6. ASCII letters lower-cased; whitespace collapsed
 * WER: word-level Levenshtein / reference words. CER: code-point Levenshtein (spaces removed) / reference chars.
 */
#ifndef BB_TEXT_NORM_H
#define BB_TEXT_NORM_H
#include <stddef.h>

int bb_norm_fa(const char *in, char *out, size_t cap);
/* edit distance and reference length; returns 0 on success */
int bb_wer(const char *ref_norm, const char *hyp_norm, int *edits, int *ref_words);
int bb_cer(const char *ref_norm, const char *hyp_norm, int *edits, int *ref_chars);

#endif
