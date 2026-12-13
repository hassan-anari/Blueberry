/* Calendar-aware date-only input (PRV-R05 / PRV-010; owner: R05, reusable by every date field; consumers do not co-edit).
 *
 * Portable (bb_ui_core, no CUI). Built ONLY on the existing shared calendar converters (bb_ui_core.h: bb_to_jalali /
 * bb_from_jalali / bb_days_from_civil / bb_civil_from_days) and the shared digit rule (bb_digits); it adds no second
 * calendar algorithm. Storage stays the canonical Gregorian date-only ISO "YYYY-MM-DD" (common.v1 Date): Jalali, the "/"
 * separator and Persian digits are presentation and input only.
 *
 * Input rules (bb_date_input_parse):
 *  - surrounding spaces and bidi controls (LRM, RLM, ALM, LRE..RLO, LRI..PDI) are ignored;
 *  - digits: ASCII, Extended Arabic-Indic (Persian, U+06F0..U+06F9) and Arabic-Indic (U+0660..U+0669), freely mixed;
 *  - shape: YEAR SEP MONTH SEP DAY, year 4 digits, month and day 1..2 digits, one separator kind used twice:
 *    "/", "-", ".", U+066B (Arabic decimal separator, what the shared digit rule writes for "."), U+2215, U+2044, U+FF0F;
 *  - calendar: the caller's EXPLICIT preference (BB_CAL_GREGORIAN or BB_CAL_JALALI; nothing is guessed from the text);
 *  - compatibility: a year 1900..2999 is always the canonical Gregorian year (old stored / typed ISO values keep working
 *    in a Jalali UI). Jalali input years are 1279..1899, so the two ranges cannot overlap: one text, one meaning;
 *  - validity: Gregorian proleptic leap rules; Jalali month lengths (31 x 6, 30 x 5, Esfand 29/30) from the shared
 *    converter, accepted only when the Gregorian result maps back to the same Jalali date (exact round trip);
 *  - result: canonical ISO with Gregorian year 1900..2999 (the Brand editor's admitted range), else refused. */
#ifndef BB_DATE_INPUT_H
#define BB_DATE_INPUT_H
#include <stddef.h>

enum {
    BB_DIN_OK = 0,
    BB_DIN_EMPTY = 1,            /* nothing but spaces / bidi controls: the field is cleared (callers decide if allowed) */
    BB_DIN_FORMAT = -1,          /* not YEAR/MONTH/DAY with one separator kind and digits only */
    BB_DIN_INVALID = -2,         /* the shape is right but no such day (month 13, 31 Mehr, 30 Esfand of a common year) */
    BB_DIN_RANGE = -3,           /* a real date outside 1900-01-01 .. 2999-12-31 Gregorian (e.g. a Jalali year typed in a
                                  * Gregorian UI: the caller can say so; the text is never reinterpreted) */
};

/* calendars: the values of bb_present.h BB_CAL_GREGORIAN (0) / BB_CAL_JALALI (1) */
#define BB_DIN_GREGORIAN 0
#define BB_DIN_JALALI 1
#define BB_DIN_ISO_YMIN 1900
#define BB_DIN_ISO_YMAX 2999
#define BB_DIN_TEXT_CAP 48       /* enough for "YYYY/MM/DD" in Persian digits plus slack */

/* 1 when iso is exactly "YYYY-MM-DD", a real Gregorian date, year 1900..2999 */
int bb_date_iso_valid(const char *iso);
/* text in `calendar` -> canonical "YYYY-MM-DD" in iso_out (11 bytes; "" on anything but BB_DIN_OK). Returns BB_DIN_* */
int bb_date_input_parse(const char *text, int calendar, char iso_out[11]);
/* canonical ISO -> editable text "YYYY/MM/DD" in `calendar` with UI digits (locale BBF_LOCALE_*, digits_pref BB_DIGITS_*).
 * No bidi controls are added (the text goes into an input buffer). "" -> "". Not a canonical date -> copied as is (never
 * reinterpreted) and 0 returned; else the length written. */
size_t bb_date_input_format(const char *iso, int calendar, int locale, int digits_pref, char *out, size_t cap);
/* 1 when text parses (BB_DIN_OK) to exactly iso, or both are empty: the field still holds the stored value */
int bb_date_input_same(const char *text, int calendar, const char *iso);
/* Jalali / Gregorian month of a canonical day: y m (in `calendar`), first day (days since 1970-01-01) and length. 0 ok */
int bb_date_month(int calendar, int y, int m, int *first_day, int *length);
/* days since epoch -> y m d in `calendar` */
void bb_date_ymd(int calendar, int days, int *y, int *m, int *d);
#endif
