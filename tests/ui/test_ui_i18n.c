/* B-UI: catalogs, digits, bidi isolation, identity, calendar. Owner: B-UI. */
#include "bb_ui_core.h"
#include "bbf_check.h"
#include <string.h>

int main(void) {
    char out[128];
    int i, jy, jm, jd, gy, gm, gd, d;

    /* catalogs: complete in both locales, sorted (binary search), no missing lookups for registered screens */
    for (i = 0; i < BB_I18N_COUNT; i++) {
        CHECK(*bb_gen_i18n[i].en && *bb_gen_i18n[i].fa);
        if (i) CHECK(strcmp(bb_gen_i18n[i - 1].key, bb_gen_i18n[i].key) < 0);
    }
    for (i = 0; i < BB_ROUTE_TOTAL; i++) {
        char key[40];
        strcpy(key, "screen.");
        strcat(key, bb_router_id(i));
        CHECK(strcmp(bb_tr(BBF_LOCALE_FA, key), key) != 0);
    }
    CHECK(!strcmp(bb_tr(BBF_LOCALE_EN, "set.apply"), "Apply"));
    CHECK(!strcmp(bb_tr(BBF_LOCALE_FA, "set.apply"), "\xD8\xA7\xD8\xB9\xD9\x85\xD8\xA7\xD9\x84"));
    CHECK_EQ_INT(bb_tr_missing_count(), 0);
    CHECK(!strcmp(bb_tr(BBF_LOCALE_EN, "no.such.key"), "no.such.key") && bb_tr_missing_count() == 1);
    CHECK(bb_text_has_rtl(bb_tr(BBF_LOCALE_FA, "nav.home")) && !bb_text_has_rtl(bb_tr(BBF_LOCALE_EN, "nav.home")));

    /* digits: Persian in FA (follow), Latin forced, separators */
    bb_digits(BBF_LOCALE_FA, BB_DIGITS_FOLLOW, "96,400.5", out, sizeof out);
    CHECK(!strcmp(out, "\xDB\xB9\xDB\xB6\xD9\xAC\xDB\xB4\xDB\xB0\xDB\xB0\xD9\xAB\xDB\xB5"));
    bb_digits(BBF_LOCALE_FA, BB_DIGITS_LATIN, "125%", out, sizeof out);
    CHECK(!strcmp(out, "125%"));
    bb_digits(BBF_LOCALE_EN, BB_DIGITS_PERSIAN, "7", out, sizeof out);
    CHECK(!strcmp(out, "\xDB\xB7"));
    CHECK(bb_digits(BBF_LOCALE_FA, 0, "123456", out, 5) <= 4);   /* never splits a UTF-8 sequence, always terminated */

    /* LTR isolation for paths/URLs inside RTL text */
    bb_bidi_isolate_ltr("C:\\media\\a.wav", out, sizeof out);
    CHECK(!memcmp(out, "\xE2\x81\xA6", 3) && !strcmp(out + strlen(out) - 3, "\xE2\x81\xA9"));

    /* identity: single owner-controlled source */
    CHECK(!strcmp(bb_identity_name(BBF_LOCALE_EN), "Blueberry"));
    CHECK(bb_text_has_rtl(bb_identity_name(BBF_LOCALE_FA)));

    /* calendar: the design's reference date Mon 7 Dec 2026 = 16 Azar 1405 */
    d = bb_days_from_civil(2026, 12, 7);
    CHECK_EQ_INT(bb_weekday(d), 0);
    bb_to_jalali(2026, 12, 7, &jy, &jm, &jd);
    CHECK(jy == 1405 && jm == 9 && jd == 16);
    bb_to_jalali(2025, 3, 21, &jy, &jm, &jd);   /* Nowruz 1404 */
    CHECK(jy == 1404 && jm == 1 && jd == 1);
    for (i = -400; i < 4000; i += 3) {          /* round trip across leap years */
        bb_date g = bb_civil_from_days(d + i);
        bb_to_jalali(g.y, g.m, g.d, &jy, &jm, &jd);
        bb_from_jalali(jy, jm, jd, &gy, &gm, &gd);
        if (gy != g.y || gm != g.m || gd != g.d) { CHECK(0); break; }
        CHECK_EQ_INT(bb_days_from_civil(g.y, g.m, g.d), d + i);
    }
    /* weeks: FA starts Saturday, EN Monday */
    CHECK_EQ_INT(bb_week_start(BBF_LOCALE_FA), 5);
    CHECK_EQ_INT(bb_week_first_day(d, BBF_LOCALE_EN), d);                 /* Mon 7 Dec */
    CHECK_EQ_INT(bb_week_first_day(d, BBF_LOCALE_FA), d - 2);             /* Sat 5 Dec */
    CHECK_EQ_INT(bb_week_first_day(d + 5, BBF_LOCALE_FA), d + 5);         /* Sat 12 Dec starts the next FA week */
    return CHECK_DONE("test_ui_i18n");
}
