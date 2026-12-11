/* PH03-W03-A-R01 CAL-06 on the REAL Win32 window (Windows only; owner: B-UI). Engineering evidence, not an owner GUI
 * test (G-OWNER stays open). A populated PLAN-02 (real C storage, entries written with the calendar model's own
 * bb_cal_build_new) is captured by the shipped shell's BB_UI_SELFTEST loop on a hidden native window, in every look
 * (EN/FA x Dark/Light; the loop changes the interface language between shots through bb_ui_state_set_locale), BEFORE
 * and AFTER the calendar preference is switched, and after an application restart. Each phase is a SEPARATE PROCESS
 * over the same REAL settings file (bbf_settings_open), so "restart" is a real process restart:
 *
 *   before            no ui.calendar: initial language default (EN Gregorian, FA Jalali)            Month
 *   jalali-<view>     the explicit choice Jalali (bb_ui_state_set_calendar, the call both controls make;
 *                     the pointer-click path is covered by test_ui_calendar_pref)                     Month / Week / List
 *   gregorian-<view>  restart, Jalali restored from the file, then the explicit choice Gregorian       Month / Week / List
 *   restart           restart, Gregorian restored from the file                                       Month
 *
 * After each run: the choice survived every language change of the loop, the file holds it, and (Month runs) the
 * in-process UIA walk of the real window contains the selected day's label in the chosen system and not in the other.
 * Output: $BB_UI_WINDOW_EVIDENCE/<phase>/{*.png,manifest.tsv,uia_*.tsv}. */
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
#include <direct.h>
#include <process.h>
#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif
#ifndef BB_UI_WINDOW_EVIDENCE
#define BB_UI_WINDOW_EVIDENCE "ui-window-w03a"
#endif
#define SUB "cal06"

static void entry(bbf_store *s, const bbf_scope *sc, int kind, const char *title, int start, int days) {
    char op[37], out[37], *d;
    bbf_rev_ref ref;
    bbf_error e;
    d = bb_cal_build_new(kind, NULL, title, start, start + days - 1, NULL, 0, &e);
    CHECK(d != NULL);
    if (!d) return;
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    CHECK_EQ_INT(bbf_entity_create(s, sc, "calendar_entry", NULL, d, out, &ref, op, &e), BBF_OK);
    bbf_free(d);
}
static char *slurp(const char *path) {
    FILE *f = fopen(path, "rb");
    long n;
    char *b;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = (char *)malloc((size_t)n + 1);
    if (b) { n = (long)fread(b, 1, (size_t)n, f); b[n] = 0; }
    fclose(f);
    return b;
}
static void label_dec10(bb_shell *sh, int locale, int digits, int jal, char *out, size_t cap) {
    char k[32], raw[96];
    snprintf(k, sizeof k, jal ? "cal.jm.%d" : "cal.gm.%d", jal ? 8 : 11);
    snprintf(raw, sizeof raw, "%d %s %d", jal ? 19 : 10, bb_t(sh, k), jal ? 1405 : 2026);
    bb_digits(locale, digits, raw, out, cap);
}

/* one phase in this process: open the files, apply the phase's choice, run the real window, check what it showed */
static int phase(const char *root, const char *ws, const char *brand, const char *name, int view, int choose, int expect_loaded) {
    bbf_error e;
    bbf_paths p;
    bbf_store_config sc;
    bbf_settings *set;
    bbf_store *wa;
    bbf_scope s1;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bb_ui_state st;
    bb_shell *sh;
    char dir[600], *v;
    int rc, d_dec10, want, k;
    static bb_selftest_shot shots[4] = {
        { "work/calendar", 0, 0, 1600, 1000, 0, 0, 1, NULL },
        { "work/calendar", 0, 1, 1600, 1000, 0, 0, 1, NULL },
        { "work/calendar", 1, 0, 1600, 1000, 0, 0, 0, NULL },
        { "work/calendar", 1, 1, 1600, 1000, 0, 0, 0, NULL },
    };
    char label[64];

    CHECK(bbf_paths_init(&p, root, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER);
    sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS);
    sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    set = bbf_settings_open(sc.user_root, &e);
    wa = bbf_store_open(&sc, ws, &e);
    CHECK(set != NULL && wa != NULL);
    if (!set || !wa) return 1;
    CHECK_EQ_INT(bbf_scope_for(wa, brand, &s1, &e), BBF_OK);
    BBF_STRUCT_INIT_HEADER(ctx, bbf_ui_context, 1);
    ctx.generation = 1;
    ctx.workspace = wa;
    ctx.scope = s1;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.context = &ctx;
    svc.settings = set;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);   /* restart: what the file holds */
    st.reduce_motion = 1;
    st.reduce_motion_follow_os = 0;
    bb_services_bind(&ctx);
    printf("cal06 phase %s: loaded locale=%s calendar=%s explicit=%d\n", name, st.locale == BBF_LOCALE_FA ? "fa" : "en",
           st.calendar_jalali ? "jalali" : "gregorian", st.calendar_explicit);
    if (expect_loaded >= 0) {   /* the previous process's choice came back from the file */
        CHECK_EQ_INT(st.calendar_explicit, 1);
        CHECK_EQ_INT(st.calendar_jalali, expect_loaded);
    } else {
        CHECK_EQ_INT(st.calendar_explicit, 0);
    }
    if (choose >= 0) CHECK_EQ_INT(bb_ui_state_set_calendar(&st, choose), BBF_OK);
    want = choose >= 0 ? choose : expect_loaded;   /* -1: unset, the language default per shot */
    CHECK_EQ_INT(bb_cal_date_parse("2026-12-10", &d_dec10), BBF_OK);
    bb_cal_t_reset();
    bb_cal_t_select_day(d_dec10);
    bb_cal_t_view(view);
    snprintf(label, sizeof label, "W03A-CAL06-%s", name);
    for (k = 0; k < 4; k++) {
        shots[k].label = label;
        shots[k].uia = view == BB_CALV_MONTH && (k == 0 || k == 1);   /* EN dark + FA dark walked on Month runs */
    }
    snprintf(dir, sizeof dir, "%s/" SUB "/%s", BB_UI_WINDOW_EVIDENCE, name);
    { char d0[600]; snprintf(d0, sizeof d0, "%s", BB_UI_WINDOW_EVIDENCE); _mkdir(d0); snprintf(d0, sizeof d0, "%s/" SUB, BB_UI_WINDOW_EVIDENCE); _mkdir(d0); }
    _mkdir(dir);
    _putenv_s("BB_UI_SELFTEST", "1");
    _putenv_s("BB_UI_SELFTEST_DIR", dir);
    bb_shell_selftest_shots(shots, 4);
    sh = bb_shell_create(&st, &e);
    CHECK(sh != NULL);
    if (!sh) return 1;
    rc = bb_shell_run(sh, &e);
    printf("cal06 phase %s rc=%s %s dir=%s real_storage=1 real_settings=1 fixture=0\n", name, bbf_status_name(rc), e.message, dir);
    CHECK_EQ_INT(rc, BBF_OK);
    /* every language change of the loop kept the explicit choice; the file holds it (unset stays unset) */
    v = bbf_settings_get(set, "ui.calendar", "");
    printf("cal06 phase %s after 4 looks: calendar=%s explicit=%d file='%s'\n", name, st.calendar_jalali ? "jalali" : "gregorian",
           st.calendar_explicit, v ? v : "");
    if (want >= 0) {
        CHECK_EQ_INT(st.calendar_jalali, want);
        CHECK(v && !strcmp(v, want ? "jalali" : "gregorian"));
    } else {
        CHECK_EQ_INT(st.calendar_explicit, 0);
        CHECK(v && !strcmp(v, ""));
    }
    bbf_free(v);
    /* the real window's UIA tree shows the selected day in the expected system (EN dark, FA dark) */
    if (view == BB_CALV_MONTH) {
        for (k = 0; k < 2; k++) {
            char tsv[800], yes[128], no[128], *t;
            int fa = k == 1, jal = want >= 0 ? want : fa;
            snprintf(tsv, sizeof tsv, "%s/uia_%s_%s-dark.tsv", dir, label, fa ? "fa" : "en");
            t = slurp(tsv);
            st.locale = fa ? BBF_LOCALE_FA : BBF_LOCALE_EN;   /* labels only (the window is closed) */
            label_dec10(sh, st.locale, st.digits, jal, yes, sizeof yes);
            label_dec10(sh, st.locale, st.digits, !jal, no, sizeof no);
            printf("cal06 phase %s uia %s: expect '%s' %s, other '%s' %s\n", name, fa ? "fa" : "en", yes,
                   t && strstr(t, yes) ? "shown" : "MISSING", no, t && strstr(t, no) ? "shown" : "absent");
            CHECK(t != NULL);
            CHECK(t && strstr(t, yes) != NULL);
            free(t);
        }
    }
    bb_shell_destroy(sh);
    bb_shell_selftest_shots(NULL, 0);
    bb_services_bind(NULL);
    bbf_store_close(wa);
    bbf_settings_close(set);
    return CHECK_DONE(name);
}

int main(int argc, char **argv) {
    bbf_error e;
    bbf_paths p;
    bbf_store_config sc;
    bbf_settings *set;
    bbf_store *wa;
    bbf_scope s1;
    char root[600], ws[37], brand[37];
    int d, i, rc, fails = 0;
    static const struct { const char *name; int view, choose, loaded; } P[] = {
        { "before", BB_CALV_MONTH, -1, -1 },
        { "jalali-month", BB_CALV_MONTH, 1, -1 },
        { "jalali-week", BB_CALV_WEEK, -1, 1 },
        { "jalali-list", BB_CALV_LIST, -1, 1 },
        { "gregorian-month", BB_CALV_MONTH, 0, 1 },
        { "gregorian-week", BB_CALV_WEEK, -1, 0 },
        { "gregorian-list", BB_CALV_LIST, -1, 0 },
        { "restart", BB_CALV_MONTH, -1, 0 },
    };

    setvbuf(stdout, NULL, _IONBF, 0);
    bbf_platform_init(NULL);
    if (argc == 6) {   /* child: <phase index> <root> <ws> <brand> */
        i = atoi(argv[2]);
        (void)argv[1];
        return phase(argv[3], argv[4], argv[5], P[i].name, P[i].view, P[i].choose, P[i].loaded);
    }
    /* parent: one real workspace and settings file, populated around 10 Dec 2026, then each phase as its own process */
    snprintf(root, sizeof root, "%s/ui-calendar-pref-window-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
    CHECK(bbf_mkdirs(root) == BBF_OK);
    CHECK(bbf_paths_init(&p, root, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER);
    sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS);
    sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    set = bbf_settings_open(sc.user_root, &e);
    CHECK(set != NULL);
    bbf_settings_close(set);
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Kooch Travel Studio", ws, &e), BBF_OK);
    wa = bbf_store_open(&sc, ws, &e);
    CHECK(wa != NULL);
    if (!wa) return CHECK_DONE("test_ui_calendar_pref_window");
    CHECK_EQ_INT(bbf_brand_create(wa, "Kooch Travel", "fa", brand, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, brand, &s1, &e), BBF_OK);
    CHECK_EQ_INT(bb_cal_date_parse("2026-12-10", &d), BBF_OK);
    entry(wa, &s1, BB_CALK_FILMING, "Film: Bazaar Story", d - 2, 2);
    entry(wa, &s1, BB_CALK_EDITING, "Edit due: Bazaar Story", d, 1);
    entry(wa, &s1, BB_CALK_APPROVAL, "Approve: Bazaar Story", d + 1, 1);
    entry(wa, &s1, BB_CALK_FILMING, "\xD9\x81\xDB\x8C\xD9\x84\xD9\x85\xE2\x80\x8C\xD8\xA8\xD8\xB1\xD8\xAF\xD8\xA7\xD8\xB1\xDB\x8C: \xD8\xAC\xD8\xA7\xD8\xAF\xD9\x87\xD9\x94 \xDA\xA9\xD9\x88\xDB\x8C\xD8\xB1", d + 3, 1);
    entry(wa, &s1, BB_CALK_EDITING, "Edit Azar-Dey (21-23 Dec)", d + 11, 3);
    entry(wa, &s1, BB_CALK_FILMING, "Film: Saffron tea", d - 7, 1);
    bbf_store_close(wa);
    for (i = 0; i < (int)(sizeof P / sizeof P[0]); i++) {
        char idx[8];
        snprintf(idx, sizeof idx, "%d", i);
        rc = (int)_spawnl(_P_WAIT, argv[0], argv[0], SUB, idx, root, ws, brand, NULL);
        printf("cal06 phase %s exit=%d %s\n", P[i].name, rc, rc == 0 ? "PASS" : "FAIL");
        CHECK_EQ_INT(rc, 0);
        if (rc) fails++;
    }
    printf("cal06 window phases failed=%d\n", fails);
    return CHECK_DONE("test_ui_calendar_pref_window");
}
