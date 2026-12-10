/* PH03-W03-A-R01 CAL-06 regression (owner: B-UI): the explicit ui.calendar choice is independent of the interface
 * language, locale and text direction (QA #102 CAL-06-B1), and Settings > Calendar and the Calendar toolbar use one
 * semantic segment order (CAL-06-F2). Headless native shell over the REAL storage (SQLite WAL) and the REAL settings
 * file (bbf_settings_open); every calendar choice is a POINTER CLICK on the drawn segment, located through the
 * accessibility tree and mirrored by text direction; what is asserted is what is drawn (accessibility tree) plus the
 * persisted value and the stored calendar_entry dates.
 *
 *  CAL06-R01 first run, no ui.calendar: EN -> Gregorian, FA -> Jalali (initial default only); language switches
 *            follow the default while unset and never write ui.calendar
 *  CAL06-R02 one semantic order: on both controls, in LTR and RTL, the visual position of each system is the same and
 *            the value mapping is right (LTR Gregorian | Jalali, RTL mirrored Jalali | Gregorian from the left)
 *  CAL06-R03 every look (EN/FA x Light/Dark) x every system x every control (Settings, Calendar) x Month/Week/List:
 *            rendered primary label of 10 Dec 2026, segment value, setting, persisted value, selected day, entries
 *  CAL06-R04 every language/calendar combination with repeated language changes (6 switches): the choice, the
 *            persisted value, the rendered label, the selected day and the stored Gregorian dates never change
 *  CAL06-R05 application restart (shell destroyed, settings file closed and reopened) for every combination, after a
 *            language change: restored language + chosen calendar, rendered, entries intact; a language change after
 *            the restart still keeps it */
#include "bb_ui_testkit.h"
#include "bb_content.h"
#include "bb_calendar.h"
#include "bb_shell_calendar.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_settings.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include <cJSON.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MKDIR(p) mkdir(p, 0755)
#endif

#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif
#ifndef BB_UI_EVIDENCE
#define BB_UI_EVIDENCE "."
#endif

static bb_ui_state st;
static bb_shell *sh;
static bbf_ui_services svc;
static bbf_ui_context ctx;
static bbf_store_config sc;
static bbf_settings *set;
static bbf_store *wa;
static bbf_scope s1;
static int d_dec10, d_dec21, d_mar20;
static char snapshot0[3][64];   /* stored start/end of each entry at setup */

static void snap(const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/W03A_CAL06_%s.png", BB_UI_EVIDENCE, name);
    bb_shell_write_png(sh, path);
}
static int tree_has(const char *needle) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++) {
        if (t->nodes[i].rect.w <= 0) continue;
        if (t->nodes[i].name && strstr(t->nodes[i].name, needle)) return 1;
        if (t->nodes[i].value && strstr(t->nodes[i].value, needle)) return 1;
    }
    return 0;
}
/* the calendar-system control on the current page: the TAB node named set.calendar */
static int cal_node(cui_rect *r, const char **value) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    const char *nm = bb_t(sh, "set.calendar");
    int i;
    for (i = 0; t && i < t->count; i++) {
        if (t->nodes[i].rect.w <= 0 || (int)t->nodes[i].role != (int)CUI_A11Y_TAB || !t->nodes[i].name || strcmp(t->nodes[i].name, nm)) continue;
        if (r) *r = t->nodes[i].rect;
        if (value) *value = t->nodes[i].value ? t->nodes[i].value : "";
        return 1;
    }
    return 0;
}
static char *persisted(void) {   /* the value in the real settings file ("" when unset) */
    static char buf[32];
    char *v = bbf_settings_get(set, "ui.calendar", "");
    snprintf(buf, sizeof buf, "%s", v ? v : "");
    bbf_free(v);
    return buf;
}
/* click the visual half (0 left, 1 right) of the drawn control; returns the drawn value afterwards */
static const char *click_half(int right) {
    cui_rect r;
    const char *v = NULL;
    if (!cal_node(&r, NULL)) return NULL;
    tk_click_at(sh, r.x + (right ? r.w * 0.75f : r.w * 0.25f), r.y + r.h / 2);
    tk_frames(sh, 3);
    cal_node(NULL, &v);
    return v;
}
/* the semantic segment for jalali is at the end in reading order: right in LTR, left in RTL */
static int click_system(int jalali) {
    int rtl = st.locale == BBF_LOCALE_FA;
    const char *v = click_half(jalali ? !rtl : rtl);
    return v && !strcmp(v, bb_t(sh, jalali ? "set.jalali" : "set.gregorian"));
}
static void look(int fa, int light) {
    bb_theme_cancel(&st.theme);
    bb_theme_set_mode(&st.theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(&st, NULL);
    bb_ui_state_set_locale(&st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
    tk_frames(sh, 3);
}
static void go_cal(void) { bbf_error e; bb_router_navigate_path(&st.router, "work/calendar", &e); tk_frames(sh, 6); }
static void go_set(void) { bbf_error e; bb_router_navigate_id(&st.router, "SET-01", NULL, 0, &e); tk_frames(sh, 6); }
/* localized "D Month YYYY" for 10 Dec 2026 in a system, built from the reference triple (not from the converter) */
static void expect_dec10(int jal, char *out, size_t cap) {
    char k[32], raw[96];
    snprintf(k, sizeof k, jal ? "cal.jm.%d" : "cal.gm.%d", jal ? 8 : 11);
    snprintf(raw, sizeof raw, "%d %s %d", jal ? 19 : 10, bb_t(sh, k), jal ? 1405 : 2026);
    bb_digits(st.locale, st.digits, raw, out, cap);
}
static int shows(int jal) {   /* the selected day's label in that system is drawn */
    char a[128];
    expect_dec10(jal, a, sizeof a);
    return tree_has(a);
}
static int cmp64(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }
static void stored_dates(char out[3][64]) {
    bbf_error e;
    char *j = bbf_entity_list_json(wa, &s1, "calendar_entry", 0, &e);
    bb_cal_entry *x = NULL;
    int n = bb_cal_rows_all(j, &x), i;
    for (i = 0; i < 3; i++) out[i][0] = 0;
    for (i = 0; i < n && i < 3; i++) {
        char a[11], b[11];
        bb_cal_date_fmt(x[i].start_day, a);
        bb_cal_date_fmt(x[i].end_day, b);
        snprintf(out[i], 64, "%.40s|%.10s|%.10s", x[i].has_title ? x[i].title : "", a, b);
    }
    bb_cal_entries_free(x, n > 0 ? n : 0);
    bbf_free(j);
    qsort(out, 3, 64, cmp64);
}
static int dates_unchanged(void) {
    char now[3][64];
    int i;
    stored_dates(now);
    for (i = 0; i < 3; i++) if (strcmp(now[i], snapshot0[i])) return 0;
    return snapshot0[0][0] != 0;
}
static void start_shell(void) {
    bbf_error e;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);   /* the appearance locale in the settings file wins */
    st.reduce_motion = 1;
    st.reduce_motion_follow_os = 0;
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    cui_a11y_enable(tk_ui(sh), true);
    go_cal();
    bb_cal_t_select_day(d_dec10);
    bb_cal_t_view(BB_CALV_MONTH);
    tk_frames(sh, 6);
}
static void restart(void) {
    bbf_error e;
    bb_shell_destroy(sh);
    bbf_settings_close(set);
    set = bbf_settings_open(sc.user_root, &e);
    CHECK(set != NULL);
    svc.settings = set;
    bb_cal_t_reset();
    start_shell();
}

int main(void) {
    bbf_error e;
    bbf_paths p;
    char root[600], ws[37], b1[37], tag[160];
    int fa, light, jal, view, ctl, k, n;

    setvbuf(stdout, NULL, _IONBF, 0);
    MKDIR(BB_UI_EVIDENCE);
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/ui-calendar-pref-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
    CHECK(bbf_mkdirs(root) == BBF_OK);
    CHECK(bbf_paths_init(&p, root, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER);
    sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS);
    sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    set = bbf_settings_open(sc.user_root, &e);
    CHECK(set != NULL);
    if (!set) return CHECK_DONE("test_ui_calendar_pref");
    BBF_STRUCT_INIT_HEADER(ctx, bbf_ui_context, 1);
    ctx.generation = 1;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.context = &ctx;
    svc.settings = set;
    bb_services_bind(&ctx);
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "CAL-06 regression", ws, &e), BBF_OK);
    wa = bbf_store_open(&sc, ws, &e);
    CHECK(wa != NULL);
    if (!wa) return CHECK_DONE("test_ui_calendar_pref");
    CHECK_EQ_INT(bbf_brand_create(wa, "Kooch Travel", "fa", b1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, b1, &s1, &e), BBF_OK);
    ctx.workspace = wa;
    ctx.scope = s1;
    ctx.generation++;
    CHECK_EQ_INT(bb_cal_date_parse("2026-12-10", &d_dec10), BBF_OK);
    CHECK_EQ_INT(bb_cal_date_parse("2026-12-21", &d_dec21), BBF_OK);
    CHECK_EQ_INT(bb_cal_date_parse("2026-03-20", &d_mar20), BBF_OK);

    /* ---- CAL06-R01 first run: no ui.calendar, the language default is only an initial value */
    start_shell();
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_calendar_pref");
    CHECK_EQ_INT(st.locale, BBF_LOCALE_EN);
    CHECK_EQ_INT(st.calendar_jalali, 0);
    CHECK_EQ_INT(st.calendar_explicit, 0);
    CHECK(!strcmp(persisted(), ""));
    /* populated through the page's own create (Gregorian dates are what is stored) */
    CHECK_EQ_INT(bb_cal_t_create(sh, BB_CALK_FILMING, NULL, "Film 10 Dec", d_dec10, 1, NULL), BBF_OK);
    CHECK_EQ_INT(bb_cal_t_create(sh, BB_CALK_EDITING, NULL, "Edit Azar-Dey 21-23 Dec", d_dec21, 3, NULL), BBF_OK);
    CHECK_EQ_INT(bb_cal_t_create(sh, BB_CALK_APPROVAL, NULL, "Approve Nowruz 20-21 Mar", d_mar20, 2, NULL), BBF_OK);
    bb_cal_t_select_day(d_dec10);
    tk_frames(sh, 6);
    CHECK_EQ_INT(bb_cal_t_entries(), 3);
    stored_dates(snapshot0);
    printf("stored: %s ; %s ; %s\n", snapshot0[0], snapshot0[1], snapshot0[2]);
    CHECK(shows(0));
    snap("before_en-dark_unset_month");
    for (k = 0; k < 4; k++) {   /* unset: follows the language, never writes */
        look(k % 2 == 0, 0);
        CHECK_EQ_INT(st.calendar_jalali, k % 2 == 0);
        CHECK(shows(k % 2 == 0));
        CHECK(!strcmp(persisted(), ""));
        CHECK_EQ_INT(st.calendar_explicit, 0);
        if (k == 0) snap("before_fa-dark_unset_month");
    }
    printf("CAL06-R01 done\n");

    /* ---- CAL06-R02 one semantic order, mirrored by direction, on both controls */
    for (ctl = 0; ctl < 2; ctl++)
        for (fa = 0; fa < 2; fa++) {
            const char *left, *right;
            look(fa, 0);
            if (ctl) go_set(); else go_cal();
            left = click_half(0);
            CHECK(left != NULL);
            left = left ? (!strcmp(left, bb_t(sh, "set.jalali")) ? "jalali" : !strcmp(left, bb_t(sh, "set.gregorian")) ? "gregorian" : "?") : "?";
            right = click_half(1);
            CHECK(right != NULL);
            right = right ? (!strcmp(right, bb_t(sh, "set.jalali")) ? "jalali" : !strcmp(right, bb_t(sh, "set.gregorian")) ? "gregorian" : "?") : "?";
            printf("CAL06-R02 %s %s: left=%s right=%s\n", ctl ? "settings" : "calendar", fa ? "fa(rtl)" : "en(ltr)", left, right);
            CHECK(!strcmp(left, fa ? "jalali" : "gregorian"));
            CHECK(!strcmp(right, fa ? "gregorian" : "jalali"));
            CHECK_EQ_INT(st.calendar_jalali, fa ? 0 : 1);   /* the last click (right half) is what is set */
            CHECK(!strcmp(persisted(), fa ? "gregorian" : "jalali"));
            snprintf(tag, sizeof tag, "order_%s_%s", ctl ? "settings" : "calendar", fa ? "fa" : "en");
            snap(tag);
        }
    go_cal();
    printf("CAL06-R02 done\n");

    /* ---- CAL06-R03 every look x system x control x view, by clicks */
    n = 0;
    for (fa = 0; fa < 2; fa++)
        for (light = 0; light < 2; light++)
            for (ctl = 0; ctl < 2; ctl++)
                for (jal = 0; jal < 2; jal++) {
                    int clicked;
                    look(fa, light);
                    /* start from the other system so every click is a real change */
                    go_cal();
                    click_system(!jal);
                    if (ctl) go_set();
                    clicked = click_system(jal);
                    CHECK(clicked);
                    CHECK_EQ_INT(st.calendar_jalali, jal);
                    CHECK(!strcmp(persisted(), jal ? "jalali" : "gregorian"));
                    go_cal();
                    {
                        const char *v = NULL;
                        CHECK(cal_node(NULL, &v) && v && !strcmp(v, bb_t(sh, jal ? "set.jalali" : "set.gregorian")));
                    }
                    bb_cal_t_select_day(d_dec10);
                    for (view = 0; view < BB_CALV_COUNT; view++) {
                        int ok;
                        bb_cal_t_view(view);
                        tk_frames(sh, 4);
                        ok = shows(jal) && bb_cal_t_selected_day() == d_dec10 && bb_cal_t_entries() == 3;
                        CHECK(ok);
                        n += ok;
                        snprintf(tag, sizeof tag, "%s-%s_%s-click-%s_%s", fa ? "fa" : "en", light ? "light" : "dark",
                                 ctl ? "settings" : "calendar", jal ? "jalali" : "gregorian",
                                 view == BB_CALV_MONTH ? "month" : view == BB_CALV_WEEK ? "week" : "list");
                        printf("CAL06-R03 %-48s %s\n", tag, ok ? "PASS" : "FAIL");
                        if (ctl == 0) snap(tag);
                    }
                    bb_cal_t_view(BB_CALV_MONTH);
                }
    CHECK(dates_unchanged());
    printf("CAL06-R03 done: %d/48 rendered\n", n);

    /* ---- CAL06-R04 every language/calendar combination, repeated language changes */
    for (fa = 0; fa < 2; fa++)
        for (jal = 0; jal < 2; jal++) {
            int sw, ok = 1;
            look(fa, 0);
            go_cal();
            click_system(!jal);
            CHECK(click_system(jal));
            bb_cal_t_select_day(d_dec10);
            for (sw = 0; sw < 6; sw++) {
                bb_ui_state_set_locale(&st, (fa + sw + 1) % 2 ? BBF_LOCALE_FA : BBF_LOCALE_EN);
                tk_frames(sh, 4);
                for (view = 0; view < BB_CALV_COUNT; view++) {
                    bb_cal_t_view(view);
                    tk_frames(sh, 3);
                    if (!(st.calendar_jalali == jal && shows(jal) && bb_cal_t_selected_day() == d_dec10 && bb_cal_t_entries() == 3)) ok = 0;
                }
                bb_cal_t_view(BB_CALV_MONTH);
                if (strcmp(persisted(), jal ? "jalali" : "gregorian")) ok = 0;
                {
                    const char *v = NULL;
                    if (!cal_node(NULL, &v) || !v || strcmp(v, bb_t(sh, jal ? "set.jalali" : "set.gregorian"))) ok = 0;
                }
            }
            printf("CAL06-R04 start %s chose %s, 6 language switches: %s\n", fa ? "FA" : "EN", jal ? "Jalali" : "Gregorian", ok ? "PASS" : "FAIL");
            CHECK(ok);
            snprintf(tag, sizeof tag, "after_start-%s_chose-%s_6-switches_%s", fa ? "fa" : "en", jal ? "jalali" : "gregorian",
                     st.locale == BBF_LOCALE_FA ? "fa" : "en");
            snap(tag);
        }
    CHECK(dates_unchanged());
    printf("CAL06-R04 done\n");

    /* ---- CAL06-R05 restart for every combination, after a language change */
    for (fa = 0; fa < 2; fa++)
        for (jal = 0; jal < 2; jal++) {
            int want_loc = fa ? BBF_LOCALE_EN : BBF_LOCALE_FA, ok;
            look(fa, 1);
            go_cal();
            click_system(!jal);
            CHECK(click_system(jal));
            bb_ui_state_set_locale(&st, want_loc);   /* change language, then close the application */
            tk_frames(sh, 3);
            restart();
            ok = st.locale == want_loc && st.calendar_jalali == jal && st.calendar_explicit && shows(jal) && bb_cal_t_entries() == 3 &&
                 !strcmp(persisted(), jal ? "jalali" : "gregorian");
            printf("CAL06-R05 start %s chose %s -> %s -> restart: locale %s jalali=%d %s\n", fa ? "FA" : "EN", jal ? "Jalali" : "Gregorian",
                   want_loc == BBF_LOCALE_FA ? "FA" : "EN", st.locale == BBF_LOCALE_FA ? "FA" : "EN", st.calendar_jalali, ok ? "PASS" : "FAIL");
            CHECK(ok);
            /* and a language change after the restart still keeps it */
            bb_ui_state_set_locale(&st, want_loc == BBF_LOCALE_FA ? BBF_LOCALE_EN : BBF_LOCALE_FA);
            tk_frames(sh, 4);
            CHECK_EQ_INT(st.calendar_jalali, jal);
            CHECK(shows(jal));
            snprintf(tag, sizeof tag, "restart_start-%s_chose-%s", fa ? "fa" : "en", jal ? "jalali" : "gregorian");
            snap(tag);
        }
    CHECK(dates_unchanged());
    printf("CAL06-R05 done\n");

    bb_shell_destroy(sh);
    bb_services_bind(NULL);
    bbf_settings_close(set);
    bbf_store_close(wa);
    return CHECK_DONE("test_ui_calendar_pref");
}
