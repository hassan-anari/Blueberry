/* PRV-R05 / PRV-010: calendar-aware date-only input (bb_date_input.c). Portable; owner: R05.
 *  D-01 the owner's failing value: Jalali 1406-12-02 / 1406/12/02 / Persian digits -> canonical 2028-02-21, and back
 *  D-02 leap Esfand: 1403/12/30 valid (2025-03-20), 1404/12/30 refused, 1408/12/30 valid; Gregorian 29 Feb rules
 *  D-03 compatibility: canonical ISO accepted in both calendars; Jalali years never read as Gregorian and vice versa
 *  D-04 refusals: shape, separators, mixed separators, inner spaces, month 13, day 32, 31 Mehr, letters, range
 *  D-05 exact round trip over every day 1900-03-21 .. 2999-12-31 in both calendars, EN and FA digits
 *  D-06 month grid helper: Jalali / Gregorian month first day and length */
#include "bb_date_input.h"
#include "bb_present.h"
#include "bb_ui_core.h"
#include "bbf_check.h"
#include <stdio.h>
#include <string.h>

#define FA(d) "\xDB" d
static int parse_is(const char *t, int cal, int want_rc, const char *want_iso) {
    char iso[11];
    int rc = bb_date_input_parse(t, cal, iso);
    if (rc != want_rc || (want_iso && strcmp(iso, want_iso))) {
        printf("FAIL parse \"%s\" cal=%d -> rc=%d iso=\"%s\" (want %d \"%s\")\n", t, cal, rc, iso, want_rc, want_iso ? want_iso : "");
        return 0;
    }
    if (rc != BB_DIN_OK && iso[0]) return 0;
    return 1;
}

int main(void) {
    char out[64], iso[11];
    int days, lo, hi, n = 0, y, m, d, first, len;
    /* ---- D-01 */
    CHECK(parse_is("1406-12-02", BB_DIN_JALALI, BB_DIN_OK, "2028-02-21"));
    CHECK(parse_is("1406/12/02", BB_DIN_JALALI, BB_DIN_OK, "2028-02-21"));
    CHECK(parse_is("1406/12/2", BB_DIN_JALALI, BB_DIN_OK, "2028-02-21"));
    CHECK(parse_is("\xDB\xB1\xDB\xB4\xDB\xB0\xDB\xB6/\xDB\xB1\xDB\xB2/\xDB\xB0\xDB\xB2", BB_DIN_JALALI, BB_DIN_OK, "2028-02-21"));   /* ۱۴۰۶/۱۲/۰۲ */
    CHECK(parse_is("\xD9\xA1\xD9\xA4\xD9\xA0\xD9\xA6/\xD9\xA1\xD9\xA2/\xD9\xA0\xD9\xA2", BB_DIN_JALALI, BB_DIN_OK, "2028-02-21"));   /* Arabic-Indic */
    CHECK(parse_is("\xE2\x81\xA6 1406/12/02 \xE2\x80\x8F", BB_DIN_JALALI, BB_DIN_OK, "2028-02-21"));   /* isolate + RLM + spaces */
    CHECK(parse_is("1406\xD9\xAB" "12\xD9\xAB" "02", BB_DIN_JALALI, BB_DIN_OK, "2028-02-21"));          /* U+066B separator */
    CHECK(parse_is("1405/09/22", BB_DIN_JALALI, BB_DIN_OK, "2026-12-13"));
    bb_date_input_format("2028-02-21", BB_DIN_JALALI, BBF_LOCALE_FA, BB_DIGITS_FOLLOW, out, sizeof out);
    CHECK(!strcmp(out, "\xDB\xB1\xDB\xB4\xDB\xB0\xDB\xB6/\xDB\xB1\xDB\xB2/\xDB\xB0\xDB\xB2"));
    bb_date_input_format("2028-02-21", BB_DIN_JALALI, BBF_LOCALE_EN, BB_DIGITS_FOLLOW, out, sizeof out);
    CHECK(!strcmp(out, "1406/12/02"));
    bb_date_input_format("2028-02-21", BB_DIN_GREGORIAN, BBF_LOCALE_EN, BB_DIGITS_FOLLOW, out, sizeof out);
    CHECK(!strcmp(out, "2028/02/21"));
    bb_date_input_format("2028-02-21", BB_DIN_GREGORIAN, BBF_LOCALE_EN, BB_DIGITS_PERSIAN, out, sizeof out);
    CHECK(!strcmp(out, "\xDB\xB2\xDB\xB0\xDB\xB2\xDB\xB8/\xDB\xB0\xDB\xB2/\xDB\xB2\xDB\xB1"));   /* EN UI, explicit Persian digits */
    bb_date_input_format("2028-02-21", BB_DIN_JALALI, BBF_LOCALE_FA, BB_DIGITS_LATIN, out, sizeof out);
    CHECK(!strcmp(out, "1406/12/02"));                                                     /* FA UI, explicit Latin digits */
    CHECK(bb_date_input_format("2026-02-30", BB_DIN_JALALI, BBF_LOCALE_FA, BB_DIGITS_FOLLOW, out, sizeof out) == 0 && !strcmp(out, "2026-02-30"));
    CHECK(bb_date_input_format("", BB_DIN_JALALI, BBF_LOCALE_FA, BB_DIGITS_FOLLOW, out, sizeof out) == 0 && !out[0]);
    printf("D-01 Jalali 1406/12/02 <-> 2028-02-21 (Latin, Persian, Arabic-Indic digits; '/', '-', U+066B)\n");

    /* ---- D-02 */
    CHECK(parse_is("1403/12/30", BB_DIN_JALALI, BB_DIN_OK, "2025-03-20"));
    CHECK(parse_is("1404/12/30", BB_DIN_JALALI, BB_DIN_INVALID, NULL));
    CHECK(parse_is("1404/12/29", BB_DIN_JALALI, BB_DIN_OK, "2026-03-20"));
    CHECK(parse_is("1408/12/30", BB_DIN_JALALI, BB_DIN_OK, "2030-03-20"));
    CHECK(parse_is("1405/12/30", BB_DIN_JALALI, BB_DIN_INVALID, NULL));
    CHECK(parse_is("2028/02/29", BB_DIN_GREGORIAN, BB_DIN_OK, "2028-02-29"));
    CHECK(parse_is("2027/02/29", BB_DIN_GREGORIAN, BB_DIN_INVALID, NULL));
    CHECK(parse_is("2100/02/29", BB_DIN_GREGORIAN, BB_DIN_INVALID, NULL));
    CHECK(parse_is("2000/02/29", BB_DIN_GREGORIAN, BB_DIN_OK, "2000-02-29"));
    CHECK(bb_date_month(BB_DIN_JALALI, 1403, 12, &first, &len) == 0 && len == 30);
    CHECK(bb_date_month(BB_DIN_JALALI, 1404, 12, &first, &len) == 0 && len == 29);
    printf("D-02 leap Esfand 1403/12/30 ok, 1404/12/30 refused, 1408/12/30 ok; Gregorian 29 Feb rules\n");

    /* ---- D-03 */
    CHECK(parse_is("2027-03-20", BB_DIN_JALALI, BB_DIN_OK, "2027-03-20"));     /* old canonical value in a Jalali UI */
    CHECK(parse_is("2027-03-20", BB_DIN_GREGORIAN, BB_DIN_OK, "2027-03-20"));
    CHECK(parse_is("1406/12/02", BB_DIN_GREGORIAN, BB_DIN_RANGE, NULL));        /* never silently reinterpreted */
    CHECK(parse_is("1899/12/29", BB_DIN_JALALI, BB_DIN_OK, NULL));              /* top of the Jalali input range */
    CHECK(parse_is("1278/12/29", BB_DIN_JALALI, BB_DIN_RANGE, NULL));
    CHECK(parse_is("3000/01/01", BB_DIN_GREGORIAN, BB_DIN_RANGE, NULL));
    CHECK(parse_is("1899/12/31", BB_DIN_GREGORIAN, BB_DIN_RANGE, NULL));
    CHECK(parse_is("", BB_DIN_JALALI, BB_DIN_EMPTY, NULL));
    CHECK(parse_is(" \xE2\x80\x8E ", BB_DIN_JALALI, BB_DIN_EMPTY, NULL));
    CHECK(bb_date_input_same("", BB_DIN_JALALI, ""));
    CHECK(bb_date_input_same("1406/12/02", BB_DIN_JALALI, "2028-02-21"));
    CHECK(bb_date_input_same("2028-02-21", BB_DIN_JALALI, "2028-02-21"));
    CHECK(!bb_date_input_same("1406/12/03", BB_DIN_JALALI, "2028-02-21"));
    CHECK(!bb_date_input_same("1406/13/02", BB_DIN_JALALI, "2028-02-21"));
    printf("D-03 canonical ISO accepted in both calendars; Jalali year in a Gregorian UI refused (range), not guessed\n");

    /* ---- D-04 */
    {
        static const char *bad_fmt[] = { "1406", "1406/12", "1406/12/02/01", "06/12/02", "14060/1/2", "1406/012/02", "1406/12/002",
                                         "1406/12-02", "1406 /12/02", "1406/ 12/02", "1406//02", "/12/02", "1406/12/", "abcd/ef/gh",
                                         "1406/12/02x", "+1406/12/02", "1406\xC3", "1406\xE2\x80/12/02", NULL };
        static const char *bad_day[] = { "1406/13/01", "1406/00/10", "1406/01/00", "1406/01/32", "1406/07/31", "1406/11/31", NULL };
        int i;
        for (i = 0; bad_fmt[i]; i++) CHECK(parse_is(bad_fmt[i], BB_DIN_JALALI, BB_DIN_FORMAT, NULL));
        for (i = 0; bad_day[i]; i++) CHECK(parse_is(bad_day[i], BB_DIN_JALALI, BB_DIN_INVALID, NULL));
        CHECK(parse_is("1406/06/31", BB_DIN_JALALI, BB_DIN_OK, NULL));            /* Shahrivar has 31 */
        CHECK(parse_is("2027/04/31", BB_DIN_GREGORIAN, BB_DIN_INVALID, NULL));
        CHECK(parse_is("2027-02-30", BB_DIN_GREGORIAN, BB_DIN_INVALID, NULL));
        CHECK(!bb_date_iso_valid("2027/02/03") && !bb_date_iso_valid("1406-12-02") && bb_date_iso_valid("2028-02-21"));
        printf("D-04 %d malformed and %d impossible inputs refused\n", (int)(sizeof bad_fmt / sizeof bad_fmt[0]) - 1,
               (int)(sizeof bad_day / sizeof bad_day[0]) - 1);
    }

    /* ---- D-05 */
    lo = bb_days_from_civil(1900, 3, 21);
    hi = bb_days_from_civil(2999, 12, 31);
    for (days = lo; days <= hi; days++) {
        bb_date g = bb_civil_from_days(days);
        char want[16], txt[64];
        int cal, loc;
        snprintf(want, sizeof want, "%04d-%02d-%02d", g.y, g.m, g.d);
        for (cal = 0; cal < 2; cal++) for (loc = 0; loc < 2; loc++) {
            int locale = loc ? BBF_LOCALE_FA : BBF_LOCALE_EN;
            if (cal == BB_DIN_JALALI) {   /* Jalali years >= 1900 are outside the Jalali input range by design */
                bb_date_ymd(cal, days, &y, &m, &d);
                if (y >= BB_DIN_ISO_YMIN) continue;
            }
            bb_date_input_format(want, cal, locale, BB_DIGITS_FOLLOW, txt, sizeof txt);
            if (bb_date_input_parse(txt, cal, iso) != BB_DIN_OK || strcmp(iso, want)) {
                printf("FAIL round trip %s cal=%d loc=%d text=%s -> %s\n", want, cal, loc, txt, iso);
                CHECK(0);
            }
            n++;
        }
    }
    printf("D-05 %d exact round trips (1900-03-21 .. 2999-12-31, Gregorian + Jalali, EN + FA digits)\n", n);

    /* ---- D-06 */
    CHECK(bb_date_month(BB_DIN_JALALI, 1405, 9, &first, &len) == 0 && len == 30);
    bb_date_ymd(BB_DIN_JALALI, first, &y, &m, &d);
    CHECK(y == 1405 && m == 9 && d == 1);
    CHECK(bb_date_month(BB_DIN_JALALI, 1405, 1, &first, &len) == 0 && len == 31);
    CHECK(bb_date_month(BB_DIN_GREGORIAN, 2028, 2, &first, &len) == 0 && len == 29);
    CHECK(bb_date_month(BB_DIN_GREGORIAN, 2028, 13, &first, &len) < 0);
    printf("D-06 month grid helper ok\n");
    return CHECK_DONE("test_ui_date_input");
}
