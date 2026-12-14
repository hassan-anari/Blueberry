/* PRV-R05 shared calendar-aware date-only field (owner: R05; consumers call it, they do not co-edit it).
 * The text field shows and accepts the date in the user's explicit calendar preference (Settings > Calendar) as
 * YYYY/MM/DD with UI digits; Persian / Arabic-Indic / Latin digits and "/", "-", "." are accepted (bb_date_input.h). A
 * picker button opens a month grid in the same calendar (Jalali grid with Saturday-first weeks in FA, Gregorian grid
 * otherwise; Today and Clear). The bound value is always the canonical Gregorian ISO date ("" = no date). */
#ifndef BB_SHELL_DATE_H
#define BB_SHELL_DATE_H
#include "bb_shell_priv.h"
#include <stddef.h>

/* the BB_DIN_* calendar of the user's explicit preference */
int bb_date_field_calendar(const bb_shell *sh);
/* One labelled date field. iso: canonical value (in/out); text: the editable text (editor-owned buffer, in/out);
 * bad: BB_DIN_* of a refused text (0 when the text is the value). While the field is not focused and its text is the
 * value, the text follows the value and the current calendar / digit preference. error: shown under the field (NULL =
 * none). Returns 1 when iso changed this frame. */
int bb_date_field(bb_shell *sh, const char *id, const char *label, char *iso, size_t iso_cap, char *text, size_t text_cap,
                  int *bad, const char *error);
/* the localized refusal for a BB_DIN_* code in the current calendar ("" for BB_DIN_OK / BB_DIN_EMPTY) */
const char *bb_date_field_refusal(bb_shell *sh, int din);
/* tests: open / pick in the picker of field `id` without pointer input */
int bb_date_field_picker_open(void);
#endif
