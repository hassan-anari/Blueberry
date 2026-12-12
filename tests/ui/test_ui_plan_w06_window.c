/* PH03-W06-I01 PLAN-03 Plan Builder on the REAL Win32 window with REAL storage (Windows only; engineering evidence, not
 * G-OWNER). The shipped shell runs its BB_UI_SELFTEST loop on a never-linked local workspace. An in-process UI
 * Automation client (bb_uia_selftest_win32.c, opt-in invoke) walks the window and INVOKES "Apply plan" through
 * IUIAutomationInvokePattern exactly as an external client would; a later shot invokes the first created item's
 * "Open ..." link. After the window closes, the test checks storage directly (not through the page):
 *  - exactly the confirmed items exist: one content item per default publishing day (Mon, Wed, Thu, Sat) in the 30-day
 *    horizon starting today, each at rev 2 in stage "planned" (draft r1 + the planned transition, OD-CD-02 B);
 *  - the labelled pre-existing items are untouched (rev 1, draft);
 *  - one plan record whose PlanItems reference exactly those items on exactly those dates;
 *  - Content Detail (PLAN-04) is open on the exact UUID of the first created item (router path), and both invokes
 *    are recorded OK in the UIA TSVs.
 * Captures: PLAN-03 review / applied and PLAN-04 created, FA/EN x Dark/Light at 1600x1000 and 1280x720.
 * Output: $BB_UI_WINDOW_EVIDENCE/{W06-*.png,manifest.tsv,uia_*.tsv,w06_window_storage.txt}. */
#include "bb_ui_testkit.h"
#include "bb_content.h"
#include "bb_plan.h"
#include "bb_calendar.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_sync.h"
#include "w04_fixture.h"
#include <cJSON.h>
#include <direct.h>
#include <time.h>
#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif
#ifndef BB_UI_WINDOW_EVIDENCE
#define BB_UI_WINDOW_EVIDENCE "ui-window-w06"
#endif
#define MAXN 64

static int today(void) {
    struct tm t;
    bb_localtime(time(NULL), &t);
    return bb_days_from_civil(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
}
/* independent expectation: default publishing days (bit 0 = Monday: Mon, Wed, Thu, Sat) in [t, t + 29], no blocked dates */
static int expected_dates(int t, char out[][11]) {
    int d, n = 0;
    for (d = t; d <= t + 29; d++) {
        int wd = ((d % 7) + 7 + 3) % 7;   /* 1970-01-01 (day 0) was a Thursday; 0 = Monday */
        if (wd == 0 || wd == 2 || wd == 3 || wd == 5) bb_cal_date_fmt(d, out[n++]);
    }
    return n;
}
static int file_has(const char *path, const char *needle) {
    FILE *f = fopen(path, "rb");
    static char buf[1 << 20];
    size_t n;
    if (!f) return 0;
    n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    return strstr(buf, needle) != NULL;
}
static int create_draft(bbf_store *s, const bbf_scope *sc, const char *title, char id[37]) {   /* labelled pre-existing item */
    bbf_error e;
    bbf_rev_ref r;
    char op[37], d[300];
    snprintf(d, sizeof d, "{\"title\":\"%s\",\"stage\":\"draft\",\"format\":\"carousel\"}", title);
    BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
    return bbf_entity_create(s, sc, "content_item", NULL, d, id, &r, op, &e);
}

int main(void) {
    static const char *const shots_invoke[20] = { [6] = "Apply plan", [13] = "Open Reel for*" };
    static bb_selftest_shot shots[] = {
        { "PLAN-03", 0, 0, 1600, 1000, 0, 0, 1, "W06-PLAN-03_review" },          /* 0 walk */
        { "PLAN-03", 0, 1, 1600, 1000, 0, 0, 0, "W06-PLAN-03_review" },
        { "PLAN-03", 1, 0, 1600, 1000, 0, 0, 0, "W06-PLAN-03_review" },
        { "PLAN-03", 1, 1, 1600, 1000, 0, 0, 0, "W06-PLAN-03_review" },
        { "PLAN-03", 0, 0, 1280, 720, 0, 0, 0, "W06-PLAN-03_review" },
        { "PLAN-03", 1, 1, 1280, 720, 0, 0, 0, "W06-PLAN-03_review" },
        { "PLAN-03", 0, 0, 1600, 1000, 0, 0, 1, "W06-PLAN-03_apply-invoke" },    /* 6 walk + INVOKE "Apply plan" */
        { NULL, 0, 0, 1600, 1000, 0, 0, 1, "W06-PLAN-03_applied" },              /* 7 walk of the result */
        { NULL, 0, 1, 1600, 1000, 0, 0, 0, "W06-PLAN-03_applied" },
        { NULL, 1, 0, 1600, 1000, 0, 0, 0, "W06-PLAN-03_applied" },
        { NULL, 1, 1, 1600, 1000, 0, 0, 0, "W06-PLAN-03_applied" },
        { NULL, 0, 0, 1280, 720, 0, 0, 0, "W06-PLAN-03_applied" },
        { NULL, 1, 1, 1280, 720, 0, 0, 0, "W06-PLAN-03_applied" },
        { NULL, 0, 0, 1600, 1000, 0, 0, 1, "W06-PLAN-03_open-invoke" },          /* 13 walk + INVOKE "Open Reel for ..." */
        { NULL, 0, 0, 1600, 1000, 0, 0, 1, "W06-PLAN-04_created" },              /* 14 walk of Content Detail */
        { NULL, 0, 1, 1600, 1000, 0, 0, 0, "W06-PLAN-04_created" },
        { NULL, 1, 0, 1600, 1000, 0, 0, 0, "W06-PLAN-04_created" },
        { NULL, 1, 1, 1600, 1000, 0, 0, 0, "W06-PLAN-04_created" },
        { NULL, 0, 0, 1280, 720, 0, 0, 0, "W06-PLAN-04_created" },
        { NULL, 1, 1, 1280, 720, 0, 0, 0, "W06-PLAN-04_created" },
    };
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bbf_paths p;
    bbf_store_config sc;
    bbf_store *wa;
    bbf_scope s1;
    char root[600], dir[600], path[700], wsa[37], a1[37], pre1[37], pre2[37], zone[BB_PLAN_ZONE_BUF], why[32];
    char exp[MAXN][11], ids[MAXN][37], dates[MAXN][11], first_id[37] = "", first_date[11] = "";
    int rc, t0, t1, nexp, k, nitems = 0, nplans = 0, zone_override = 0;
    FILE *ev;

    setvbuf(stdout, NULL, _IONBF, 0);
    (void)add_image;   /* shared fixture header: this test writes no image assets */
    crc_init();
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/ui-plan-w06-window-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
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
    if (!wa) return CHECK_DONE("test_ui_plan_w06_window");
    CHECK_EQ_INT(bbf_brand_create(wa, "Kooch Travel", "fa", a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a1, &s1, &e), BBF_OK);
    ctx.workspace = wa;
    ctx.scope = s1;
    {
        static bbf_ui_workspace_ops wsops;
        static w04_ws_ops_user wsu;
        w04_ws_ops_init(&wsops, &wsu, &sc, wa);
        ctx.workspace_ops = &wsops;
    }
    ctx.generation++;
    /* labelled pre-existing board items (not on the plan): they must stay exactly as they are */
    CHECK_EQ_INT(create_draft(wa, &s1, "Best tea houses on the Chalus road", pre1), BBF_OK);
    CHECK_EQ_INT(create_draft(wa, &s1, "What to pack for a 2-day tour", pre2), BBF_OK);
    /* OD-PL-01: the system time zone; a CI host without a resolvable IANA zone gets a labelled override */
    if (bb_plan_system_zone(zone, why) != BBF_OK) { bb_plan_set_zone_override("Asia/Tehran"); zone_override = 1; }

    t0 = today();
    nexp = expected_dates(t0, exp);
    snprintf(dir, sizeof dir, "%s", BB_UI_WINDOW_EVIDENCE);
    _mkdir(dir);
    _putenv_s("BB_UI_SELFTEST", "1");
    _putenv_s("BB_UI_SELFTEST_DIR", dir);
    bb_shell_selftest_shots(shots, (int)(sizeof shots / sizeof shots[0]));
    bb_shell_selftest_invokes(shots_invoke, (int)(sizeof shots / sizeof shots[0]));
    sh = bb_shell_create(&st, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_plan_w06_window");
    rc = bb_shell_run(sh, &e);
    printf("ui_plan_w06_window rc=%s %s dir=%s real_storage=1 fixture=0 server=none zone_override=%d\n", bbf_status_name(rc), e.message, dir,
           zone_override);
    CHECK_EQ_INT(rc, BBF_OK);
    t1 = today();
    {   /* where the window ended: Content Detail on an exact UUID */
        const bb_location *loc = bb_router_current(&st.router);
        const char *pre = "work/content/";
        if (loc && !strncmp(loc->path, pre, strlen(pre))) bbf_strlcpy(first_id, loc->path + strlen(pre), sizeof first_id);
        printf("W06-WIN final route %s\n", loc ? loc->path : "(none)");
    }
    bb_shell_destroy(sh);
    bb_shell_selftest_invokes(NULL, 0);
    bb_shell_selftest_shots(NULL, 0);

    /* ---- storage, read directly */
    {
        char *j = bbf_entity_list_json(wa, &s1, "plan", 0, &e);
        cJSON *a = j ? cJSON_Parse(j) : NULL, *pl = cJSON_GetArrayItem(a, 0), *it;
        nplans = a ? cJSON_GetArraySize(a) : -1;
        cJSON_ArrayForEach(it, cJSON_GetObjectItem(cJSON_GetObjectItem(pl, "data"), "items")) {
            cJSON *c = cJSON_GetObjectItem(it, "content_id"), *d = cJSON_GetObjectItem(it, "slot_date");
            if (nitems >= MAXN || !cJSON_IsString(c) || !cJSON_IsString(d)) { nitems = MAXN + 1; break; }
            bbf_strlcpy(ids[nitems], c->valuestring, 37);
            bbf_strlcpy(dates[nitems], d->valuestring, 11);
            nitems++;
        }
        cJSON_Delete(a);
        bbf_free(j);
    }
    if (t1 != t0) nexp = expected_dates(t1, exp);   /* a run across local midnight: the page re-read "today" (later day) */
    CHECK_EQ_INT(nplans, 1);
    CHECK_EQ_INT(nitems, nexp);
    CHECK(nexp >= 16 && nexp <= 18);
    {
        int i, j, ok_dates = 1, ok_items = 1, n_items = 0;
        for (i = 0; i < nitems && i < nexp; i++) {   /* exactly the expected dates, each once */
            int hit = 0;
            for (j = 0; j < nitems; j++) hit += !strcmp(exp[i], dates[j]);
            if (hit != 1) { ok_dates = 0; printf("W06-WIN date %s on the plan %d times\n", exp[i], hit); }
        }
        CHECK(ok_dates);
        for (i = 0; i < nitems; i++) {   /* each referenced item: rev 2, planned, a title */
            char *g = bbf_entity_get_json(wa, &s1, "content_item", ids[i], &e);
            cJSON *o = g ? cJSON_Parse(g) : NULL, *d = cJSON_GetObjectItem(o, "data");
            cJSON *rv = cJSON_GetObjectItem(o, "rev"), *stg = cJSON_GetObjectItem(d, "stage"), *ti = cJSON_GetObjectItem(d, "title"),
                  *h = cJSON_GetObjectItem(o, "sha256");
            int good = cJSON_IsNumber(rv) && (long long)rv->valuedouble == 2 && cJSON_IsString(stg) && !strcmp(stg->valuestring, "planned") &&
                       cJSON_IsString(ti) && ti->valuestring[0] && cJSON_IsString(h);
            if (!good) { ok_items = 0; printf("W06-WIN item %s not exactly planned r2\n", ids[i]); }
            if (!first_date[0] || strcmp(dates[i], first_date) < 0) bbf_strlcpy(first_date, dates[i], sizeof first_date);
            cJSON_Delete(o);
            bbf_free(g);
        }
        CHECK(ok_items);
        {   /* the board holds exactly the confirmed items plus the two pre-existing ones */
            char *l = bbf_entity_list_json(wa, &s1, "content_item", 0, &e);
            cJSON *a = l ? cJSON_Parse(l) : NULL;
            n_items = a ? cJSON_GetArraySize(a) : -1;
            cJSON_Delete(a);
            bbf_free(l);
        }
        CHECK_EQ_INT(n_items, nexp + 2);
        for (k = 0; k < 2; k++) {
            const char *pid = k ? pre2 : pre1;
            char *g = bbf_entity_get_json(wa, &s1, "content_item", pid, &e);
            cJSON *o = g ? cJSON_Parse(g) : NULL;
            CHECK(o && (long long)cJSON_GetObjectItem(o, "rev")->valuedouble == 1 &&
                  !strcmp(cJSON_GetObjectItem(cJSON_GetObjectItem(o, "data"), "stage")->valuestring, "draft"));
            cJSON_Delete(o);
            bbf_free(g);
        }
        /* Content Detail opened the first created item (earliest slot) by its exact UUID */
        CHECK(bb_uuid_valid(first_id));
        {
            int found = 0;
            for (i = 0; i < nitems; i++) if (!strcmp(ids[i], first_id)) { found = 1; CHECK(!strcmp(dates[i], first_date)); }
            CHECK(found);
        }
    }
    snprintf(path, sizeof path, "%s/uia_W06-PLAN-03_apply-invoke_en-dark.tsv", dir);
    CHECK(file_has(path, "# invoke\tApply plan\tApply plan\tOK"));
    snprintf(path, sizeof path, "%s/uia_W06-PLAN-03_open-invoke_en-dark.tsv", dir);
    CHECK(file_has(path, "\tOK\n") && file_has(path, "# invoke\tOpen Reel for*\tOpen Reel for "));
    snprintf(path, sizeof path, "%s/w06_window_storage.txt", dir);
    if ((ev = fopen(path, "wb")) != NULL) {
        int i;
        fprintf(ev, "PH03-W06-I01 test_ui_plan_w06_window storage facts (read directly after the window closed)\n");
        fprintf(ev, "time_zone_override=%d plans=%d plan_items=%d expected=%d board_items=%d+2 pre-existing\n", zone_override, nplans, nitems, nexp,
                nitems);
        fprintf(ev, "content_detail_open=%s earliest_slot=%s\n", first_id, first_date);
        for (i = 0; i < nitems; i++) fprintf(ev, "item %s slot %s stage planned rev 2\n", ids[i], dates[i]);
        fclose(ev);
    }
    bb_services_bind(NULL);
    bb_content_reset_view();
    bbf_store_close(wa);
    return CHECK_DONE("test_ui_plan_w06_window");
}
