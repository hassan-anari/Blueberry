/* PRV-R07 (Issue #136 PRV-016 / PRV-018) — live Overview and plan-to-calendar continuity on the REAL C storage (headless
 * shell, no fixture service, no mocks). Content is created and moved through the Board's own paths
 * (bb_content_quick_add / bb_content_board_act: the same calls as its controls), the plan is saved, approved and
 * applied through the Plan builder's own paths (bb_plan_t_*), and every claim is checked against storage directly.
 * Other-writer changes (a second plan record, a stored publication entry, a deletion, a publication draft) are
 * labelled storage calls. Output: PNG evidence in $BB_UI_EVIDENCE (R07_*.png), EN/FA x Dark/Light.
 *  R01 empty brand: Overview counts are known zeros, no "not in this version" claim for implemented modules, online
 *      metrics / publishing stated as not connected (never 0)
 *  R02 Board: two items created; one moved to review and approved, one to review only -> Overview pipeline (Board
 *      grouping), Continue working (exact ids, newest first), Needs attention (the unapproved review)
 *  R03 PLAN-03: week horizon from today, every weekday, one blocked day; save -> approve -> ONE Apply: six items created
 *      draft r1 -> planned r2, the plan record lists them with their Gregorian slot_date; no calendar_entry written
 *  R04 PLAN-02: the six applied slots are drawn on exactly their slot dates (no drift), none on the blocked day; a slot
 *      opens PLAN-04 on its exact UUID; nothing is written by viewing
 *  R05 Overview: pipeline Ideas = 6 planned, plan panel (approval stale after apply, truthful), week strip lines
 *  R06 refresh rule: no re-read while the page stays open (no polling), one re-read per entry, after a Board mutation
 *  R07 duplicates: a second plan record with the same items and a stored publication entry of one slot's content ->
 *      no duplicate slot, the covered day not drawn twice
 *  R08 archive (Board) and delete (labelled storage) -> slots hidden with the reason counted; Overview counts follow
 *  R09 local publication draft: counted as a local draft, never as published
 *  R10 isolation: brand switch and workspace switch show only that scope; back again restores
 *  R11 restart: the store is closed and reopened (new context generation): the same data on Overview / Calendar
 *  R12 EN/FA x Dark/Light screenshots of HOME-01 and PLAN-02 */
#include "bb_ui_testkit.h"
#include "bb_content.h"
#include "bb_plan.h"
#include "bb_calendar.h"
#include "bb_publish.h"
#include "bb_shell_plan.h"
#include "bb_shell_calendar.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_ui.h"
#include <cJSON.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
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

static int snap(bb_shell *sh, const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/R07_%s.png", BB_UI_EVIDENCE, name);
    return bb_shell_write_png(sh, path);
}
static void go(bb_shell *sh, bb_ui_state *st, const char *path) {
    bbf_error e;
    bb_router_navigate_path(&st->router, path, &e);
    tk_frames(sh, 6);
}
static int tree_has(bb_shell *sh, const char *needle) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++) {
        if (t->nodes[i].rect.w <= 0) continue;
        if (t->nodes[i].name && strstr(t->nodes[i].name, needle)) return 1;
        if (t->nodes[i].value && strstr(t->nodes[i].value, needle)) return 1;
    }
    return 0;
}
static void set_look(bb_ui_state *st, int fa, int light) {
    bb_theme_cancel(&st->theme);
    bb_theme_set_mode(&st->theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(st, NULL);
    bb_ui_state_set_locale(st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
}
static void bump(bbf_ui_context *ctx) { ctx->generation++; }
static int count_kind(bbf_store *s, const bbf_scope *sc, const char *kind) {
    bbf_error e;
    char *j = bbf_entity_list_json(s, sc, kind, 0, &e);
    cJSON *a = j ? cJSON_Parse(j) : NULL;
    int n = a ? cJSON_GetArraySize(a) : -1;
    cJSON_Delete(a);
    bbf_free(j);
    return n;
}
static long long head(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, char sha[65], char *stage) {
    bbf_error e;
    char *j = bbf_entity_get_json(s, sc, kind, id, &e);
    cJSON *o = j ? cJSON_Parse(j) : NULL, *d = o ? cJSON_GetObjectItem(o, "data") : NULL;
    long long rev = -1;
    if (o) {
        cJSON *r = cJSON_GetObjectItem(o, "rev"), *h = cJSON_GetObjectItem(o, "sha256"), *st = cJSON_GetObjectItem(d, "stage");
        rev = cJSON_IsNumber(r) ? (long long)r->valuedouble : -1;
        if (sha) bbf_strlcpy(sha, cJSON_IsString(h) ? h->valuestring : "", 65);
        if (stage) bbf_strlcpy(stage, cJSON_IsString(st) ? st->valuestring : "", 32);
    }
    cJSON_Delete(o);
    bbf_free(j);
    return rev;
}
/* the plan record: id, rev, data (owned, printed) */
static long long plan_of(bbf_store *s, const bbf_scope *sc, char id[37], char **data) {
    bbf_error e;
    char *j = bbf_entity_list_json(s, sc, "plan", 0, &e);
    cJSON *a = j ? cJSON_Parse(j) : NULL, *p = cJSON_GetArrayItem(a, 0);
    long long rev = -1;
    id[0] = 0;
    if (data) *data = NULL;
    if (p) {
        bbf_strlcpy(id, cJSON_GetObjectItem(p, "id")->valuestring, 37);
        rev = (long long)cJSON_GetObjectItem(p, "rev")->valuedouble;
        if (data) *data = cJSON_PrintUnformatted(cJSON_GetObjectItem(p, "data"));
    }
    cJSON_Delete(a);
    bbf_free(j);
    return rev;
}
static int today_days(void) {
    struct tm t;
    bb_localtime(time(NULL), &t);
    return bb_days_from_civil(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
}
static void ymd(int d, char out[11]) { bb_cal_date_fmt(d, out); }
typedef struct ws_user { const bbf_store_config *cfg; bbf_store *ws; } ws_user;
static ws_user g_wsu;
static char *ws_list(void *user, bbf_error *err) { return bbf_store_list_workspaces_json(((ws_user *)user)->cfg, err); }
static char *ws_brands(void *user, bbf_error *err) { return bbf_brand_list_json(((ws_user *)user)->ws, err); }
static void ws_ops(bbf_ui_context *ctx, const bbf_store_config *cfg, bbf_store *ws) {
    static bbf_ui_workspace_ops o;
    g_wsu.cfg = cfg;
    g_wsu.ws = ws;
    BBF_STRUCT_INIT_HEADER(o, bbf_ui_workspace_ops, 1);
    o.user = &g_wsu;
    o.list_json = ws_list;
    o.brands_json = ws_brands;
    ctx->workspace_ops = &o;
}
static void scope_to(bbf_ui_context *ctx, const bbf_store_config *sc, bbf_store *ws, const bbf_scope *scope) {
    ctx->workspace = ws;
    ctx->scope = *scope;
    ws_ops(ctx, sc, ws);
    bump(ctx);
}
static int board_move(bb_shell *sh, bb_ui_state *st, const char *id, const char *to) {
    go(sh, st, "work/board");
    return bb_content_board_act(sh, "move", id, to);
}
/* Overview counts as the page read them */
typedef struct ovc { int pipe[6], pub, arc, slots, recent, attn, drafts, perf, rc; } ovc;
static ovc home_counts(bb_shell *sh, bb_ui_state *st) {
    ovc c;
    memset(&c, 0, sizeof c);
    go(sh, st, "work/board");   /* leave and (re-)enter: the Overview's re-read rule, as a user navigating back */
    go(sh, st, "home");
    c.rc = bb_home_t_counts(c.pipe, &c.pub, &c.arc, &c.slots, &c.recent, &c.attn, &c.drafts, &c.perf);
    printf("EVIDENCE R07 overview rc=%s pipe=[%d %d %d %d %d %d] published=%d archived=%d slots=%d recent=%d attention=%d drafts=%d perf=%d\n",
           bbf_status_name(c.rc), c.pipe[0], c.pipe[1], c.pipe[2], c.pipe[3], c.pipe[4], c.pipe[5], c.pub, c.arc, c.slots, c.recent,
           c.attn, c.drafts, c.perf);
    return c;
}

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bbf_paths p;
    bbf_store_config sc;
    bbf_store *wa, *wb;
    bbf_scope s1, s2, sb;
    char root[600], wsa[37], wsb[37], a1[37], a2[37], b1[37], tea[37], sky[37], plan[37], zone[72], why[32], stage[32], sha[65];
    char created[6][37], dates[7][11];
    int today, i, k, blocked_day;
    ovc c;

    setvbuf(stdout, NULL, _IONBF, 0);
    MKDIR(BB_UI_EVIDENCE);
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/ui-overview-r07-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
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
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_overview");
    cui_a11y_enable(tk_ui(sh), true);
    bb_services_bind(&ctx);
    if (bb_plan_system_zone(zone, why) != BBF_OK) bb_plan_set_zone_override("Asia/Tehran");   /* labelled: host without a zone */

    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Kooch Travel Studio", wsa, &e), BBF_OK);
    wa = bbf_store_open(&sc, wsa, &e);
    CHECK(wa != NULL);
    if (!wa) return CHECK_DONE("test_ui_overview");
    CHECK_EQ_INT(bbf_brand_create(wa, "Kooch Travel", "fa", a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(wa, "Second Brand", "en", a2, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a1, &s1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a2, &s2, &e), BBF_OK);
    scope_to(&ctx, &sc, wa, &s1);

    /* ---- R01 empty brand */
    c = home_counts(sh, &st);
    CHECK(c.rc == BBF_OK && c.slots == 0 && c.recent == 0 && c.attn == 0 && c.drafts == 0 && c.perf == 0 && c.pub == 0 && c.arc == 0);
    for (i = 0; i < 6; i++) CHECK(c.pipe[i] == 0);
    CHECK(tree_has(sh, bb_t(sh, "home.continue_none")) && tree_has(sh, bb_t(sh, "home.plan_none")) && tree_has(sh, bb_t(sh, "home.pub_drafts_none")));
    CHECK(tree_has(sh, bb_t(sh, "home.results_unavailable")) && tree_has(sh, bb_t(sh, "home.pub_online_unavailable")));
    CHECK(!tree_has(sh, "not in this version") && !tree_has(sh, "Plan builder is not"));
    snap(sh, "HOME-01_empty_en-dark_1600x1000");
    printf("R07-R01 done\n");

    /* ---- R02 Board content: create, move, approve (the Board's own paths) */
    go(sh, &st, "work/board");
    CHECK_EQ_INT(bb_content_quick_add(sh, "Saffron tea ritual"), BBF_OK);
    bbf_strlcpy(tea, bb_content_last_created(), sizeof tea);
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_content_quick_add(sh, "Desert night sky"), BBF_OK);
    bbf_strlcpy(sky, bb_content_last_created(), sizeof sky);
    CHECK(bb_uuid_valid(tea) && bb_uuid_valid(sky) && strcmp(tea, sky));
    {
        static const char *const path[] = { "scripting", "pre_production", "filming", "editing", "review" };
        for (k = 0; k < 5; k++) {
            CHECK_EQ_INT(board_move(sh, &st, tea, path[k]), BBF_OK);
            CHECK_EQ_INT(board_move(sh, &st, sky, path[k]), BBF_OK);
        }
    }
    go(sh, &st, "work/board");
    CHECK_EQ_INT(bb_content_board_act(sh, "approve", tea, NULL), BBF_OK);
    head(wa, &s1, "content_item", tea, sha, stage);
    printf("EVIDENCE R07-R02 tea stage after approval: %s; sky stage: ", stage);
    CHECK(!strcmp(stage, "approved"));
    head(wa, &s1, "content_item", sky, sha, stage);
    printf("%s\n", stage);
    CHECK(!strcmp(stage, "review"));
    c = home_counts(sh, &st);
    CHECK(c.rc == BBF_OK && c.pipe[BB_COL_APPROVAL] == 2 && c.pipe[BB_COL_IDEAS] == 0 && c.recent == 2 && c.attn == 1);
    CHECK(bb_home_t_recent_id(0) && !strcmp(bb_home_t_recent_id(0), tea));   /* newest change first (the approval) */
    CHECK(tree_has(sh, "Saffron tea ritual") && tree_has(sh, "Desert night sky") && tree_has(sh, bb_t(sh, "home.attn_approval")));
    /* exact navigation identity from a Continue card */
    {
        char nm[300];
        snprintf(nm, sizeof nm, "%s %s", bb_t(sh, "home.open_item"), "Desert night sky");
        CHECK(tk_click(sh, nm));
        tk_frames(sh, 4);
        printf("EVIDENCE R07-R02 Continue card opened %s\n", bb_router_current(&st.router)->path);
        CHECK(strstr(bb_router_current(&st.router)->path, sky) != NULL);
    }
    printf("R07-R02 done\n");

    /* ---- R03 Plan builder: week from today, every weekday, one blocked day; save -> approve -> one Apply */
    today = today_days();
    blocked_day = today + 2;
    for (i = 0; i < 7; i++) ymd(today + i, dates[i]);
    bb_plan_t_reset();
    go(sh, &st, "work/plan");
    bb_plan_t_horizon(BB_HZ_WEEK, dates[0], NULL);
    bb_plan_t_days(0x7Fu);
    CHECK_EQ_INT(bb_plan_t_add_blocked(sh, dates[2], NULL, BB_BLK_HOLIDAY, "R07"), BB_PV_OK);
    tk_frames(sh, 2);
    for (i = 0, k = 0; i < 7; i++) {
        char t[64];
        if (today + i == blocked_day) continue;
        snprintf(t, sizeof t, "Planned post %d", k + 1);
        CHECK_EQ_INT(bb_plan_t_set_title(dates[i], t), BBF_OK);
        k++;
    }
    tk_frames(sh, 3);
    {
        int nn, nu, nc, ns, nsk;
        bb_plan_t_counts(&nn, &nu, &nc, &ns, &nsk);
        printf("EVIDENCE R07-R03 preview new=%d unchanged=%d conflict=%d selected=%d skipped=%d\n", nn, nu, nc, ns, nsk);
        CHECK(nn == 6 && ns == 6 && nsk == 1);
    }
    CHECK_EQ_INT(bb_plan_t_save(sh), BBF_OK);
    tk_frames(sh, 2);
    CHECK_EQ_INT(bb_plan_t_approve(sh), BBF_OK);
    tk_frames(sh, 2);
    CHECK(bb_plan_t_approval_effective());
    CHECK_EQ_INT(bb_plan_t_apply(sh), BBF_OK);
    tk_frames(sh, 3);
    printf("EVIDENCE R07-R03 %s\n", bb_plan_t_message());
    CHECK_EQ_INT(count_kind(wa, &s1, "content_item"), 8);
    CHECK_EQ_INT(count_kind(wa, &s1, "calendar_entry"), 0);   /* the application writes no calendar entry */
    for (i = 0; i < 6; i++) {
        CHECK_EQ_INT(bb_plan_t_created(i, created[i]), BBF_OK);
        CHECK(head(wa, &s1, "content_item", created[i], NULL, stage) == 2 && !strcmp(stage, "planned"));   /* draft r1 + planned r2 */
    }
    {
        char *data = NULL;
        cJSON *d, *it;
        long long prev = plan_of(wa, &s1, plan, &data);
        int n = 0;
        d = data ? cJSON_Parse(data) : NULL;
        cJSON_ArrayForEach(it, cJSON_GetObjectItem(d, "items")) {
            const char *sd = cJSON_GetObjectItem(it, "slot_date")->valuestring;
            printf("EVIDENCE R07-R03 plan %s rev %lld item %s slot_date %s\n", plan, prev, cJSON_GetObjectItem(it, "content_id")->valuestring, sd);
            CHECK(strcmp(sd, dates[2]) != 0);   /* never the blocked day */
            n++;
        }
        CHECK(n == 6 && prev == 2);
        cJSON_Delete(d);
        if (data) cJSON_free(data);
    }
    CHECK(!bb_plan_t_approval_effective());   /* the applied revision is new: the earlier approval is kept, stale */
    printf("R07-R03 done\n");

    /* ---- R04 Calendar projection */
    bb_cal_t_reset();
    go(sh, &st, "work/calendar");
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_cal_t_slots(), 6);
    CHECK_EQ_INT(bb_cal_t_entries(), 0);
    for (i = 0; i < 6; i++) {
        char cid[37], want[11];
        int d, j, match = 0;
        CHECK_EQ_INT(bb_cal_t_slot(i, cid, &d), BBF_OK);
        ymd(d, want);
        CHECK(d != blocked_day && d >= today && d < today + 7);
        {   /* the slot date is exactly the stored slot_date of that content (no time zone, no drift) */
            char *data = NULL;
            cJSON *pd, *it;
            plan_of(wa, &s1, plan, &data);
            pd = data ? cJSON_Parse(data) : NULL;
            cJSON_ArrayForEach(it, cJSON_GetObjectItem(pd, "items"))
                if (!strcmp(cJSON_GetObjectItem(it, "content_id")->valuestring, cid) && !strcmp(cJSON_GetObjectItem(it, "slot_date")->valuestring, want)) match = 1;
            cJSON_Delete(pd);
            if (data) cJSON_free(data);
        }
        for (j = 0; j < 6; j++) if (!strcmp(created[j], cid)) match &= 1;
        CHECK(match);
    }
    CHECK(tree_has(sh, "Planned post 1") && tree_has(sh, bb_t(sh, "cal2.show.plan_slot")));
    bb_cal_t_view(BB_CALV_LIST);
    tk_frames(sh, 3);
    snap(sh, "PLAN-02_plan_slots_list_en-dark_1600x1000");
    bb_cal_t_view(BB_CALV_MONTH);
    tk_frames(sh, 3);
    snap(sh, "PLAN-02_plan_slots_month_en-dark_1600x1000");
    {
        char cid[37];
        bb_cal_t_slot(0, cid, NULL);
        CHECK_EQ_INT(bb_cal_t_open_slot(sh, cid), BBF_OK);
        tk_frames(sh, 4);
        printf("EVIDENCE R07-R04 slot opened %s\n", bb_router_current(&st.router)->path);
        CHECK(strstr(bb_router_current(&st.router)->path, cid) != NULL);
    }
    CHECK_EQ_INT(count_kind(wa, &s1, "calendar_entry"), 0);   /* viewing wrote nothing */
    printf("R07-R04 done\n");

    /* ---- R05 Overview with the plan */
    c = home_counts(sh, &st);
    CHECK(c.rc == BBF_OK && c.pipe[BB_COL_IDEAS] == 6 && c.pipe[BB_COL_APPROVAL] == 2 && c.slots == 6);
    CHECK(tree_has(sh, bb_t(sh, "home.plan_not_approved")) && tree_has(sh, bb_t(sh, "home.plan_local_note")));
    CHECK(tree_has(sh, bb_t(sh, "home.kind_plan_slot")) && tree_has(sh, "Planned post"));
    snap(sh, "HOME-01_live_en-dark_1600x1000");
    printf("R07-R05 done\n");

    /* ---- R06 refresh rule: re-read on entry only */
    {
        unsigned l0 = bb_home_t_loads();
        tk_frames(sh, 40);
        CHECK(bb_home_t_loads() == l0);                       /* the page stays open: no polling */
        CHECK_EQ_INT(board_move(sh, &st, created[0], "scripting"), BBF_OK);   /* a Board mutation */
        c = home_counts(sh, &st);
        CHECK(bb_home_t_loads() == l0 + 1);                   /* one re-read on entry */
        CHECK(c.pipe[BB_COL_IDEAS] == 5 && c.pipe[BB_COL_SCRIPTING] == 1 && c.slots == 6);   /* the slot keeps its content */
    }
    printf("R07-R06 done\n");

    /* ---- R07 duplicates: a second plan record with the same items, and a stored publication entry */
    {
        char *data = NULL, nid[37], op[37], cid[37];
        bbf_rev_ref r;
        int d, dd, dc;
        plan_of(wa, &s1, plan, &data);
        BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_create(wa, &s1, "plan", NULL, data, nid, &r, op, &e), BBF_OK);   /* labelled other writer */
        if (data) cJSON_free(data);
        bb_cal_t_slot(1, cid, &d);
        {
            char cd[400], dstr[11];
            ymd(d, dstr);
            snprintf(cd, sizeof cd, "{\"kind\":\"publication\",\"all_day\":true,\"start_date\":\"%s\",\"end_date\":\"%s\",\"content_id\":\"%s\",\"depends_on\":[]}",
                     dstr, dstr, cid);
            CHECK_EQ_INT(bbf_entity_create(wa, &s1, "calendar_entry", NULL, cd, nid, &r, op, &e), BBF_OK);   /* labelled other writer */
        }
        go(sh, &st, "work/calendar");
        tk_frames(sh, 3);
        bb_cal_t_slot_stats(NULL, NULL, &dd, &dc);
        printf("EVIDENCE R07-R07 slots=%d entries=%d duplicate=%d covered=%d\n", bb_cal_t_slots(), bb_cal_t_entries(), dd, dc);
        /* the copy repeats all six (content, day) pairs: each is decided once (six duplicates); the covered pair is never
         * drawn beside the stored publication entry */
        CHECK(bb_cal_t_slots() == 5 && bb_cal_t_entries() == 1 && dd == 6 && dc == 1);
        c = home_counts(sh, &st);
        CHECK(c.slots == 5);
    }
    printf("R07-R07 done\n");

    /* ---- R08 archive (Board) and delete (labelled storage) */
    {
        char cid[37];
        int da, dm;
        long long rev;
        CHECK_EQ_INT(board_move(sh, &st, created[2], "archived"), BBF_OK);
        rev = head(wa, &s1, "content_item", created[3], sha, NULL);
        CHECK_EQ_INT(bbf_entity_delete(wa, &s1, "content_item", created[3], rev, sha, cid, &e), BBF_OK);   /* labelled other writer */
        go(sh, &st, "work/calendar");
        tk_frames(sh, 3);
        bb_cal_t_slot_stats(&da, &dm, NULL, NULL);
        printf("EVIDENCE R07-R08 slots=%d archived_hidden=%d missing_hidden=%d\n", bb_cal_t_slots(), da, dm);
        CHECK(da == 1 && dm == 1);   /* each hidden pair counted once, whichever plan record repeats it */
        for (i = 0; i < bb_cal_t_slots(); i++) {
            bb_cal_t_slot(i, cid, NULL);
            CHECK(strcmp(cid, created[2]) && strcmp(cid, created[3]));
        }
        c = home_counts(sh, &st);
        CHECK(c.arc == 1 && c.slots == bb_cal_t_slots());
    }
    printf("R07-R08 done\n");

    /* ---- R09 local publication draft: a draft, never "published" */
    {
        bb_pub_fields f;
        char *doc, did[37], dsha[65];
        long long nrev;
        int w = 0;
        memset(&f, 0, sizeof f);
        f.format = BB_PUB_FMT_REEL;
        bbf_strlcpy(f.caption, "Saffron tea at sunset", sizeof f.caption);
        doc = bb_pub_draft_build(NULL, tea, &f, &w, &e);
        CHECK(doc != NULL);
        CHECK_EQ_INT(bb_pub_draft_save(bb_content_svc(), NULL, 0, NULL, doc, did, &nrev, dsha, &e), BBF_OK);
        bbf_free(doc);
        c = home_counts(sh, &st);
        CHECK(c.drafts == 1 && c.pub == 0);
        CHECK(tree_has(sh, "local publication drafts") && tree_has(sh, bb_t(sh, "home.pub_online_unavailable")));
        head(wa, &s1, "content_item", tea, NULL, stage);
        printf("EVIDENCE R07-R09 content stage after the local draft save: %s (accepted publishing policy: a deliverable change of approved content returns it to review)\n", stage);
        CHECK(strcmp(stage, "published") && strcmp(stage, "scheduled"));   /* saving a draft never publishes or schedules */
        CHECK(c.pipe[BB_COL_SCHEDULED] == 0);
    }
    printf("R07-R09 done\n");

    /* ---- R10 isolation: brand switch, workspace switch */
    {
        ovc before = home_counts(sh, &st);
        scope_to(&ctx, &sc, wa, &s2);
        c = home_counts(sh, &st);
        CHECK(c.rc == BBF_OK && c.slots == 0 && c.recent == 0 && c.drafts == 0 && c.pipe[BB_COL_IDEAS] == 0 && c.pipe[BB_COL_APPROVAL] == 0);
        CHECK(!strcmp(bb_home_t_scope(), a2));
        CHECK(!tree_has(sh, "Saffron tea ritual"));
        go(sh, &st, "work/calendar");
        tk_frames(sh, 3);
        CHECK_EQ_INT(bb_cal_t_slots(), 0);
        CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Other Studio", wsb, &e), BBF_OK);
        wb = bbf_store_open(&sc, wsb, &e);
        CHECK(wb != NULL);
        CHECK_EQ_INT(bbf_brand_create(wb, "Other", "en", b1, &e), BBF_OK);
        CHECK_EQ_INT(bbf_scope_for(wb, b1, &sb, &e), BBF_OK);
        scope_to(&ctx, &sc, wb, &sb);
        c = home_counts(sh, &st);
        CHECK(c.rc == BBF_OK && c.slots == 0 && c.recent == 0 && !strcmp(bb_home_t_scope(), b1));
        scope_to(&ctx, &sc, wa, &s1);
        c = home_counts(sh, &st);
        CHECK(c.slots == before.slots && c.recent == before.recent && c.drafts == before.drafts && c.pipe[BB_COL_IDEAS] == before.pipe[BB_COL_IDEAS]);
        bbf_store_close(wb);
    }
    printf("R07-R10 done\n");

    /* ---- R11 restart: close and reopen the store (new context generation) */
    {
        ovc before = home_counts(sh, &st);
        int sbefore;
        go(sh, &st, "work/calendar");
        tk_frames(sh, 3);
        sbefore = bb_cal_t_slots();
        go(sh, &st, "home");
        ctx.workspace = NULL;
        bump(&ctx);
        tk_frames(sh, 2);
        bbf_store_close(wa);
        wa = bbf_store_open(&sc, wsa, &e);
        CHECK(wa != NULL);
        if (!wa) return CHECK_DONE("test_ui_overview");
        CHECK_EQ_INT(bbf_scope_for(wa, a1, &s1, &e), BBF_OK);
        scope_to(&ctx, &sc, wa, &s1);
        c = home_counts(sh, &st);
        CHECK(c.slots == before.slots && c.recent == before.recent && c.drafts == before.drafts && c.arc == before.arc);
        for (i = 0; i < 6; i++) CHECK(c.pipe[i] == before.pipe[i]);
        go(sh, &st, "work/calendar");
        tk_frames(sh, 3);
        CHECK_EQ_INT(bb_cal_t_slots(), sbefore);
    }
    printf("R07-R11 done\n");

    /* ---- R12 EN/FA x Dark/Light */
    {
        int fa, light;
        for (fa = 0; fa < 2; fa++)
            for (light = 0; light < 2; light++) {
                char nm[120];
                set_look(&st, fa, light);
                go(sh, &st, "home");
                tk_frames(sh, 4);
                CHECK(tree_has(sh, bb_t(sh, "home.publishing")) && tree_has(sh, bb_t(sh, "home.plan_local_note")));
                CHECK(tree_has(sh, bb_t(sh, "home.results_unavailable")));
                snprintf(nm, sizeof nm, "HOME-01_live_%s-%s_1600x1000", fa ? "fa" : "en", light ? "light" : "dark");
                CHECK(snap(sh, nm) == BBF_OK);
                go(sh, &st, "work/calendar");
                tk_frames(sh, 4);
                CHECK(tree_has(sh, bb_t(sh, "cal2.show.plan_slot")));
                snprintf(nm, sizeof nm, "PLAN-02_plan_slots_%s-%s_1600x1000", fa ? "fa" : "en", light ? "light" : "dark");
                CHECK(snap(sh, nm) == BBF_OK);
            }
        set_look(&st, 0, 0);
    }
    printf("R07-R12 done\n");

    bb_services_bind(NULL);
    bb_shell_destroy(sh);
    bbf_store_close(wa);
    bb_plan_set_zone_override(NULL);
    printf("ui_overview_r07=checked real_storage=1 fixture=0 server=none\n");
    return CHECK_DONE("test_ui_overview");
}
