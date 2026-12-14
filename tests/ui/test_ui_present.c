/* BB-UX02 shared presentation foundation (bb_present.c): statuses, display names, local time, numbers, durations,
 * user-content preservation and bidi isolation. Portable; owner: BB-UX02. */
#include "bb_present.h"
#include "bb_ui_core.h"
#include "bbf_check.h"
#include <string.h>

#define FA_1 "\xDB\xB1"
static int contains(const char *s, const char *sub) { return s && sub && strstr(s, sub) != NULL; }

int main(void) {
    char out[512];
    long long t;
    int code;
    static const int all[] = { BBF_OK, BBF_CANCELLED, BBF_E_ARG, BBF_E_IO, BBF_E_NOT_FOUND, BBF_E_FORMAT, BBF_E_VERIFY,
                               BBF_E_UNTRUSTED, BBF_E_INCOMPATIBLE, BBF_E_DEPENDENCY, BBF_E_UNSAFE, BBF_E_BUSY, BBF_E_STATE,
                               BBF_E_NETWORK, BBF_E_INTERRUPTED, BBF_E_CONFLICT, BBF_E_FORBIDDEN, BBF_E_OFFLINE,
                               BBF_E_UNKNOWN_OUTCOME, BBF_E_DB, BBF_E_MODULE, BBF_E_UNSUPPORTED, BBF_E_TIMEOUT,
                               BBF_E_DISK_FULL, BBF_E_NOT_IMPLEMENTED, BBF_E_UNAVAILABLE, BBF_E_INTERNAL };
    size_t i;

    /* S-01: every status has a localized title and (except OK) a recovery sentence; no BBF_ text in either */
    for (i = 0; i < sizeof all / sizeof all[0]; i++) {
        code = all[i];
        CHECK(*bb_status_text(BBF_LOCALE_EN, code) && *bb_status_text(BBF_LOCALE_FA, code));
        CHECK(!contains(bb_status_text(BBF_LOCALE_EN, code), "BBF_") && !contains(bb_status_text(BBF_LOCALE_EN, code), "status."));
        CHECK(!contains(bb_status_text(BBF_LOCALE_FA, code), "status."));
        if (code != BBF_OK) CHECK(*bb_status_action(BBF_LOCALE_EN, code) && !contains(bb_status_action(BBF_LOCALE_FA, code), "status."));
        bb_status_sentence(BBF_LOCALE_EN, code, out, sizeof out);
        CHECK(!contains(out, "BBF_"));
    }
    CHECK(!strcmp(bb_status_text(BBF_LOCALE_EN, BBF_E_INTERRUPTED), "Interrupted"));
    CHECK(!strcmp(bb_status_text(BBF_LOCALE_EN, -77), bb_status_text(BBF_LOCALE_EN, BBF_E_INTERNAL)));   /* unknown */
    bb_status_detail(BBF_E_INTERRUPTED, out, sizeof out);                 /* Details only: code kept, LTR isolated */
    CHECK(contains(out, "BBF_E_INTERRUPTED (-13)") && !strncmp(out, "\xE2\x81\xA6", 3));
    CHECK(!strcmp(bb_health_text(BBF_LOCALE_EN, BBF_OK), "Running"));
    CHECK(!strcmp(bb_health_text(BBF_LOCALE_EN, BBF_E_UNAVAILABLE), "Not available"));
    CHECK_EQ_INT(bb_tr_missing_count(), 0);

    /* S-02: names byte-exact; empty name -> localized Untitled; never an id */
    bb_display_name(BBF_LOCALE_EN, BB_NAME_WORKSPACE, "Kooch Travel Studio", out, sizeof out);
    CHECK(!strcmp(out, "Kooch Travel Studio"));
    bb_display_name(BBF_LOCALE_EN, BB_NAME_WORKSPACE, "", out, sizeof out);
    CHECK(!strcmp(out, "Untitled workspace"));
    bb_display_name(BBF_LOCALE_FA, BB_NAME_BRAND, NULL, out, sizeof out);
    CHECK(bb_text_has_rtl(out));
    bb_humanize_key("table_coffee_round", out, sizeof out);
    CHECK(!strcmp(out, "Table coffee round"));
    CHECK(bb_looks_like_id("76af5fd2-928b-4b10-aeab-2735789fc24e") && bb_looks_like_id("768bf01b"));
    CHECK(bb_looks_like_id("w000008") && bb_looks_like_id("bb.animated-pill@1.0.0"));
    CHECK(!bb_looks_like_id("Travel Promo") && !bb_looks_like_id("sofa") && !bb_looks_like_id("2026"));

    /* S-03: ISO parsing with Z and offsets; local presentation, relative wording, no "UTC" text */
    CHECK(bb_parse_iso("2026-12-10T08:37:00Z", &t) == 0);
    CHECK_EQ_INT((int)(t % 86400), 8 * 3600 + 37 * 60);
    { long long t2; CHECK(bb_parse_iso("2026-12-10T12:07:00+03:30", &t2) == 0 && t2 == t); }
    CHECK(bb_parse_iso("yesterday", &t) == -1);
    bb_parse_iso("2026-12-10T08:37:00Z", &t);
    bb_fmt_datetime(BBF_LOCALE_EN, BB_DIGITS_FOLLOW, BB_CAL_GREGORIAN, t, t + 600, 210, BB_DT_RELATIVE, out, sizeof out);
    CHECK(!strcmp(out, "10 min ago"));
    bb_fmt_datetime(BBF_LOCALE_EN, BB_DIGITS_FOLLOW, BB_CAL_GREGORIAN, t, t + 4 * 3600, 210, BB_DT_RELATIVE, out, sizeof out);
    CHECK(!strcmp(out, "Today 12:07"));                                    /* Tehran local, not 08:37 UTC */
    bb_fmt_datetime(BBF_LOCALE_EN, BB_DIGITS_FOLLOW, BB_CAL_GREGORIAN, t, t + 3 * 86400, 210, BB_DT_RELATIVE, out, sizeof out);
    CHECK(!strcmp(out, "10 December 2026, 12:07") && !contains(out, "UTC"));
    bb_fmt_datetime(BBF_LOCALE_FA, BB_DIGITS_FOLLOW, BB_CAL_FOLLOW_LOCALE, t, t + 3 * 86400, 210, BB_DT_DATE_ONLY, out, sizeof out);
    CHECK(contains(out, "\xDB\xB1\xDB\xB9 ") && contains(out, "\xDB\xB1\xDB\xB4\xDB\xB0\xDB\xB5"));   /* ۱۹ آذر ۱۴۰۵ */
    bb_fmt_datetime(BBF_LOCALE_EN, BB_DIGITS_FOLLOW, BB_CAL_GREGORIAN, t, t + 3 * 86400, 210, BB_DT_WITH_ZONE, out, sizeof out);
    CHECK(contains(out, "(UTC+03:30)"));                                   /* only when asked for */

    /* numbers and durations: grouping; UI digits follow locale; one duration style per context */
    bb_fmt_number(BBF_LOCALE_EN, BB_DIGITS_FOLLOW, 2000000, out, sizeof out);
    CHECK(!strcmp(out, "2,000,000"));
    bb_fmt_number(BBF_LOCALE_FA, BB_DIGITS_FOLLOW, 321, out, sizeof out);
    CHECK(!strcmp(out, "\xDB\xB3\xDB\xB2\xDB\xB1"));
    bb_fmt_number(BBF_LOCALE_EN, BB_DIGITS_FOLLOW, -1234, out, sizeof out);
    CHECK(!strcmp(out, "-1,234"));
    bb_fmt_duration(BBF_LOCALE_EN, BB_DIGITS_FOLLOW, 121000, BB_DUR_CLOCK, out, sizeof out);
    CHECK(!strcmp(out, "2:01"));
    bb_fmt_duration(BBF_LOCALE_EN, BB_DIGITS_FOLLOW, 3723000, BB_DUR_CLOCK, out, sizeof out);
    CHECK(!strcmp(out, "1:02:03"));
    bb_fmt_duration(BBF_LOCALE_EN, BB_DIGITS_FOLLOW, 2900, BB_DUR_PRECISE, out, sizeof out);
    CHECK(!strcmp(out, "00:02.900"));
    bb_fmt_bytes(BBF_LOCALE_EN, BB_DIGITS_FOLLOW, 1840000000ULL, out, sizeof out);
    CHECK(!strcmp(out, "1.8 GB"));

    /* S-04: user content preserved byte-exact (no digit shaping), paths LTR-isolated, names FSI-isolated */
    {
        const char *name = "\xD9\x85\xD8\xB5\xD8\xA7\xD8\xAD\xD8\xA8\xD9\x87 interview (1).wav";
        const char *path = "D:\\a\\_temp\\ss-root\\\xD9\xBE\xD9\x88\xD8\xB4\xD9\x87 \xD8\xAE\xD8\xB1\xD9\x88\xD8\xAC\xDB\x8C\\exports";
        bb_fmt_user_name(name, out, sizeof out);
        CHECK(!strncmp(out, "\xE2\x81\xA8", 3) && !strncmp(out + 3, name, strlen(name)) && !contains(out, FA_1));
        bb_fmt_path(path, out, sizeof out);
        CHECK(!strncmp(out, "\xE2\x81\xA6", 3) && !strncmp(out + 3, path, strlen(path)));
        CHECK(!strcmp(out + strlen(out) - 3, "\xE2\x81\xA9"));
        CHECK_EQ_INT(bb_text_auto_dir(name), 1);            /* first strong is Persian */
        CHECK_EQ_INT(bb_text_auto_dir("Excel \xD8\xAA\xD8\xB3\xD8\xAA"), 0);
        CHECK_EQ_INT(bb_text_auto_dir("12:30 - (1)"), -1);
    }
    CHECK_EQ_INT(bb_tr_missing_count(), 0);
    return CHECK_DONE("test_ui_present");
}
