/* PH03-W03-A populated PLAN-02 Calendar on the REAL Win32 window (Windows only; owner: B-UI).
 * Engineering evidence, not an owner GUI test (G-OWNER stays open): the shipped shell runs its BB_UI_SELFTEST loop on a
 * hidden native window (Win32 backend) with a local workspace OPEN on the real C storage. Content items and calendar
 * entries are written through the public storage API with data built by the calendar model (bb_cal_build_new, the
 * page's own create path); nothing is a fixture. Each capture is a frame the Win32 backend presented; an in-process
 * UIA client walks the first one. The window runs at the CI machine's DPI (100 %): 125 % / 150 % physical scaling is
 * NOT exercised here (the headless suite renders those scales; physical monitors stay an owner check).
 * Output: $BB_UI_WINDOW_EVIDENCE/{*.png,manifest.tsv,uia_*.tsv}. */
#include "bb_ui_testkit.h"
#include "bb_content.h"
#include "bb_calendar.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include <cJSON.h>
#include <stdlib.h>
#include <time.h>
#include <direct.h>
#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif
#ifndef BB_UI_WINDOW_EVIDENCE
#define BB_UI_WINDOW_EVIDENCE "ui-window-w03a"
#endif

static void item(bbf_store *s, const bbf_scope *sc, const char *title, char id[37]) {
    char op[37];
    bbf_rev_ref ref;
    bbf_error e;
    cJSON *d = cJSON_CreateObject();
    char *t;
    cJSON_AddStringToObject(d, "title", title);
    cJSON_AddStringToObject(d, "stage", "draft");
    t = cJSON_PrintUnformatted(d);
    cJSON_Delete(d);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    CHECK_EQ_INT(bbf_entity_create(s, sc, "content_item", NULL, t, id, &ref, op, &e), BBF_OK);
    cJSON_free(t);
}
static void entry(bbf_store *s, const bbf_scope *sc, int kind, const char *cid, const char *title, int start, int days, const char *dep,
                  char out[37]) {
    char op[37], *d;
    bbf_rev_ref ref;
    bbf_error e;
    const char *deps[1];
    deps[0] = dep;
    d = bb_cal_build_new(kind, cid, title, start, start + days - 1, deps, dep ? 1 : 0, &e);
    CHECK(d != NULL);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    CHECK_EQ_INT(bbf_entity_create(s, sc, "calendar_entry", NULL, d, out, &ref, op, &e), BBF_OK);
    bbf_free(d);
}

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bbf_paths p;
    bbf_store_config sc;
    bbf_store *wa;
    bbf_scope s1;
    char root[600], wsa[37], a1[37], c1[37], c2[37], c3[37], c4[37], f1[37], x[37];
    int rc, t0, mon;
    struct tm tmv;

    setvbuf(stdout, NULL, _IONBF, 0);
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/ui-calendar-window-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
    CHECK(bbf_mkdirs(root) == BBF_OK);
    CHECK(bbf_paths_init(&p, root, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER);
    sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS);
    sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    BBF_STRUCT_INIT_HEADER(ctx, bbf_ui_context, 1);
    ctx.generation = 1;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.context = &ctx;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    st.reduce_motion = 1;
    st.reduce_motion_follow_os = 0;
    bb_services_bind(&ctx);
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Kooch Travel Studio", wsa, &e), BBF_OK);
    wa = bbf_store_open(&sc, wsa, &e);
    CHECK(wa != NULL);
    if (!wa) return CHECK_DONE("test_ui_calendar_window");
    CHECK_EQ_INT(bbf_brand_create(wa, "Kooch Travel", "fa", a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a1, &s1, &e), BBF_OK);
    ctx.workspace = wa;
    ctx.scope = s1;
    ctx.generation++;

    /* a realistic month around today (EN + FA titles, multi-day filming, a dependency) */
    bb_localtime(time(NULL), &tmv);
    t0 = bb_days_from_civil(tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
    mon = bb_week_first_day(t0, BBF_LOCALE_EN);
    item(wa, &s1, "Bazaar Story: Tajrish at noon", c1);
    item(wa, &s1, "Travel Promo: the journey", c2);
    item(wa, &s1, "\xD8\xAC\xD8\xA7\xD8\xAF\xD9\x87\xD9\x94 \xDA\xA9\xD9\x88\xDB\x8C\xD8\xB1 (Desert Road)", c3);
    item(wa, &s1, "Saffron tea ritual", c4);
    entry(wa, &s1, BB_CALK_FILMING, c1, "Film: Bazaar Story", mon, 2, NULL, f1);
    entry(wa, &s1, BB_CALK_EDITING, c1, "Edit due: Bazaar Story", mon + 3, 1, f1, x);
    entry(wa, &s1, BB_CALK_APPROVAL, c1, "Approve: Bazaar Story", mon + 4, 1, NULL, x);
    entry(wa, &s1, BB_CALK_FILMING, c3, "\xD9\x81\xDB\x8C\xD9\x84\xD9\x85\xE2\x80\x8C\xD8\xA8\xD8\xB1\xD8\xAF\xD8\xA7\xD8\xB1\xDB\x8C: \xD8\xAC\xD8\xA7\xD8\xAF\xD9\x87\xD9\x94 \xDA\xA9\xD9\x88\xDB\x8C\xD8\xB1", mon + 5, 1, NULL, x);
    entry(wa, &s1, BB_CALK_EDITING, c2, NULL, mon + 1, 1, NULL, x);
    entry(wa, &s1, BB_CALK_FILMING, c4, "Film: Saffron tea", mon + 9, 1, NULL, x);
    entry(wa, &s1, BB_CALK_EDITING, c4, "Edit due: Saffron tea", mon + 11, 1, NULL, x);
    entry(wa, &s1, BB_CALK_APPROVAL, c2, "Approve: Travel Promo", mon + 14, 1, NULL, x);
    entry(wa, &s1, BB_CALK_FILMING, NULL, "Pack list day", mon - 3, 1, NULL, x);
    {
        /* R02: every look at 1600x1000, 1280x800 (sidebar expanded and collapsed: the design-system minimum frame) and
         * 1280x720; the window switches Month -> Week by itself where Month cells would be < 120 x 96 (PLAN-02 spec) */
        static bb_selftest_shot shots[] = {
            { "PLAN-02", 0, 0, 1600, 1000, 0, 0, 1, "W03A-PLAN-02_populated" },
            { "PLAN-02", 1, 0, 1600, 1000, 0, 0, 0, "W03A-PLAN-02_populated" },
            { "PLAN-02", 0, 1, 1600, 1000, 0, 0, 0, "W03A-PLAN-02_populated" },
            { "PLAN-02", 1, 1, 1600, 1000, 0, 0, 0, "W03A-PLAN-02_populated" },
            { "PLAN-02", 0, 0, 1280, 800, 0, 0, 0, "W03A-PLAN-02_populated" },
            { "PLAN-02", 1, 0, 1280, 800, 0, 0, 0, "W03A-PLAN-02_populated" },
            { "PLAN-02", 0, 1, 1280, 800, 0, 0, 0, "W03A-PLAN-02_populated" },
            { "PLAN-02", 1, 1, 1280, 800, 0, 0, 0, "W03A-PLAN-02_populated" },
            { "PLAN-02", 0, 0, 1280, 800, 1, 0, 0, "W03A-PLAN-02_populated" },
            { "PLAN-02", 1, 0, 1280, 800, 1, 0, 0, "W03A-PLAN-02_populated" },
            { "PLAN-02", 0, 1, 1280, 800, 1, 0, 0, "W03A-PLAN-02_populated" },
            { "PLAN-02", 1, 1, 1280, 800, 1, 0, 0, "W03A-PLAN-02_populated" },
            { "PLAN-02", 0, 0, 1280, 720, 0, 0, 0, "W03A-PLAN-02_populated" },
            { "PLAN-02", 1, 0, 1280, 720, 0, 0, 0, "W03A-PLAN-02_populated" },
            { "PLAN-02", 0, 1, 1280, 720, 0, 0, 0, "W03A-PLAN-02_populated" },
            { "PLAN-02", 1, 1, 1280, 720, 0, 0, 1, "W03A-PLAN-02_populated" },
        };
        char dir[600];
        snprintf(dir, sizeof dir, "%s", BB_UI_WINDOW_EVIDENCE);
        _mkdir(dir);
        _putenv_s("BB_UI_SELFTEST", "1");
        _putenv_s("BB_UI_SELFTEST_DIR", dir);
        bb_shell_selftest_shots(shots, (int)(sizeof shots / sizeof shots[0]));
        sh = bb_shell_create(&st, &e);
        CHECK(sh != NULL);
        if (!sh) return CHECK_DONE("test_ui_calendar_window");
        rc = bb_shell_run(sh, &e);
        printf("ui_calendar_window rc=%s %s dir=%s real_storage=1 fixture=0 server=none dpi=ci-default\n", bbf_status_name(rc), e.message, dir);
        CHECK_EQ_INT(rc, BBF_OK);
        bb_shell_destroy(sh);
        bb_shell_selftest_shots(NULL, 0);
    }
    bb_services_bind(NULL);
    bbf_store_close(wa);
    return CHECK_DONE("test_ui_calendar_window");
}
