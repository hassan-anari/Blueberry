/* Persian normalisation (identical for reference and hypothesis) + WER/CER with S/D/I.
 * Base rules (Phase 01A): Arabic ي ى ك ة -> Persian ی ی ک ه; drop diacritics/tatweel; ZWNJ -> space; drop other
 * zero-width/bidi controls; Persian/Arabic-Indic digits -> ASCII; punctuation -> space; ASCII lower-case; collapse spaces.
 * BB_NORM_ITN additionally rewrites spoken Persian cardinals (incl. هزار/میلیون/میلیارد and «و» between number words)
 * to ASCII digits. "raw" metrics in the reports use no normalisation at all (whitespace split only). */
#ifndef BB_TEXT_H
#define BB_TEXT_H
#include <stddef.h>
#define BB_NORM_ITN 1
typedef struct bb_errs { int sub, del, ins, ref, hyp; } bb_errs;
int bb_norm_fa(const char *in, char *out, size_t cap, int flags);
int bb_wer(const char *ref_norm, const char *hyp_norm, bb_errs *e);
int bb_cer(const char *ref_norm, const char *hyp_norm, bb_errs *e);
double bb_errs_rate(const bb_errs *e);
#endif
