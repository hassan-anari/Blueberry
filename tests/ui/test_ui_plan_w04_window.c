/* PH03-W04-I01 populated PLAN-01 / PLAN-04 on the REAL Win32 window (Windows only; engineering evidence, not G-OWNER).
 * The shipped shell runs its BB_UI_SELFTEST loop with a never-linked local workspace OPEN on the real C storage. The
 * records are written through the engineering-candidate Content Domain forms the product calls (bbf_content_stage_set,
 * bbf_content_approve, bbf_entity_restore) plus labelled fixture writes (titles, tags, device-local image assets). Each
 * capture is a frame the Win32 backend presented; an in-process UIA client walks the flagged ones. Output:
 * $BB_UI_WINDOW_EVIDENCE/{W04-*.png,manifest.tsv,uia_*.tsv}. */
#include "bb_ui_testkit.h"
#include "bb_content.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_content_policy.h"
#include "bbf/bbf_storage_revision.h"
#include "w04_fixture.h"
#include <direct.h>
#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif
#ifndef BB_UI_WINDOW_EVIDENCE
#define BB_UI_WINDOW_EVIDENCE "ui-window-w04"
#endif

static void ref_of(bbf_store *s, const bbf_scope *sc, const char *id, bbf_rev_ref *r) {
    bbf_error e;
    char *j = bbf_entity_get_json(s, sc, "content_item", id, &e);
    cJSON *o = j ? cJSON_Parse(j) : NULL, *rv = o ? cJSON_GetObjectItem(o, "rev") : NULL, *h = o ? cJSON_GetObjectItem(o, "sha256") : NULL;
    BBF_STRUCT_INIT_HEADER(*r, bbf_rev_ref, 1);
    r->rev = cJSON_IsNumber(rv) ? (int64_t)rv->valuedouble : 0;
    if (cJSON_IsString(h)) bbf_strlcpy(r->sha256, h->valuestring, sizeof r->sha256);
    cJSON_Delete(o);
    bbf_free(j);
}
/* labelled fixture: a draft with title/format/tag, then the canonical edges up to stage (approved: the atomic approval) */
static void item(bbf_store *s, const bbf_scope *sc, const char *title, const char *tag, const char *format, const char *stage, char id[37]) {
    static const char *const path[] = { "planned", "scripting", "pre_production", "filming", "editing", "review", NULL };
    cJSON *d = cJSON_CreateObject(), *tags = cJSON_CreateArray();
    char *t, op[37], appr[37];
    bbf_rev_ref r, out;
    bbf_error e;
    int i;
    cJSON_AddStringToObject(d, "title", title);
    cJSON_AddStringToObject(d, "stage", "draft");
    if (format) cJSON_AddStringToObject(d, "format", format);
    if (tag) { cJSON_AddItemToArray(tags, cJSON_CreateString(tag)); cJSON_AddItemToObject(d, "tags", tags); } else cJSON_Delete(tags);
    t = cJSON_PrintUnformatted(d);
    cJSON_Delete(d);
    BBF_STRUCT_INIT_HEADER(out, bbf_rev_ref, 1);
    CHECK_EQ_INT(bbf_entity_create(s, sc, "content_item", NULL, t, id, &out, op, &e), BBF_OK);
    cJSON_free(t);
    for (i = 0; path[i] && strcmp(stage, "draft"); i++) {
        ref_of(s, sc, id, &r);
        CHECK_EQ_INT(bbf_content_stage_set(s, sc, id, &r, path[i], &out, op, &e), BBF_OK);
        if (!strcmp(stage, path[i])) return;
    }
    if (!strcmp(stage, "approved")) {
        ref_of(s, sc, id, &r);
        CHECK_EQ_INT(bbf_content_approve(s, sc, id, &r, "Hassan (local owner)", &out, appr, op, &e), BBF_OK);
    }
}
static void retitle(bbf_store *s, const bbf_scope *sc, const char *id, const char *title) {
    char *j, *t, op[37];
    cJSON *o, *d;
    bbf_rev_ref r, out;
    bbf_error e;
    j = bbf_entity_get_json(s, sc, "content_item", id, &e);
    o = j ? cJSON_Parse(j) : NULL;
    d = cJSON_Duplicate(cJSON_GetObjectItem(o, "data"), 1);
    cJSON_ReplaceItemInObject(d, "title", cJSON_CreateString(title));
    t = cJSON_PrintUnformatted(d);
    ref_of(s, sc, id, &r);
    BBF_STRUCT_INIT_HEADER(out, bbf_rev_ref, 1);
    CHECK_EQ_INT(bbf_entity_update(s, sc, "content_item", id, r.rev, r.sha256, t, &out, op, &e), BBF_OK);
    cJSON_free(t);
    cJSON_Delete(d);
    cJSON_Delete(o);
    bbf_free(j);
}

static char r_approved[64], r_restored[64];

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
    char root[600], wsa[37], a1[37], id[37], promo[37], desert[37], forest[37], bazaar[37], tea[37], rooftops[37];
    int rc;

    setvbuf(stdout, NULL, _IONBF, 0);
    crc_init();
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/ui-plan-w04-window-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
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
    if (!wa) return CHECK_DONE("test_ui_plan_w04_window");
    CHECK_EQ_INT(bbf_brand_create(wa, "Kooch Travel", "fa", a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a1, &s1, &e), BBF_OK);
    ctx.workspace = wa;
    ctx.scope = s1;
    {   /* PH03-W04-R01: workspace / brand display names as the composition root provides them */
        static bbf_ui_workspace_ops wsops;
        static w04_ws_ops_user wsu;
        w04_ws_ops_init(&wsops, &wsu, &sc, wa);
        ctx.workspace_ops = &wsops;
    }
    ctx.generation++;

    /* a never-linked studio across the workflow (EN + FA), with device-local pictures on the produced items */
    item(wa, &s1, "Best tea houses on the Chalus road", "Culture & food", NULL, "draft", tea);
    item(wa, &s1, "5 mistakes on your first desert night", "Prep & safety", NULL, "planned", id);
    item(wa, &s1, "\xD9\x82\xD8\xB4\xD9\x85: \xD8\xB3\xD9\x81\xD8\xB1 \xD8\xB2\xD9\x85\xD8\xB3\xD8\xAA\xD8\xA7\xD9\x86\xDB\x8C", "Nature spots", "reel", "draft", id);
    item(wa, &s1, "Forest Walk: silence of the Hyrcanian", "Nature spots", "reel", "scripting", forest);
    item(wa, &s1, "What to pack for a 2-day tour", "Prep & safety", NULL, "scripting", id);
    item(wa, &s1, "Bazaar Story: Tajrish at noon", "Culture & food", "reel", "filming", bazaar);
    item(wa, &s1, "Desert Road at dusk", "Nature spots", "reel", "filming", desert);
    item(wa, &s1, "Zereshk polo with a guide's mom", "Culture & food", "carousel", "editing", id);
    item(wa, &s1, "Shorts: balloon morning", "Nature spots", "reel", "review", id);
    item(wa, &s1, "Tehran rooftops before the tour", "Behind the tour", "reel", "review", rooftops);
    item(wa, &s1, "Travel Promo: the journey", "Behind the tour", "reel", "editing", promo);
    CHECK_EQ_INT(add_image(wa, &s1, root, forest, 3), BBF_OK);
    CHECK_EQ_INT(add_image(wa, &s1, root, bazaar, 4), BBF_OK);
    CHECK_EQ_INT(add_image(wa, &s1, root, desert, 2), BBF_OK);
    CHECK_EQ_INT(add_image(wa, &s1, root, promo, 1), BBF_OK);
    CHECK_EQ_INT(add_image(wa, &s1, root, rooftops, 5), BBF_OK);
    {
        bbf_rev_ref r, out;
        char op[37], appr[37];
        ref_of(wa, &s1, rooftops, &r);
        BBF_STRUCT_INIT_HEADER(out, bbf_rev_ref, 1);   /* the out ref is size/abi-gated (N-7..N-13) */
        CHECK_EQ_INT(bbf_content_approve(wa, &s1, rooftops, &r, "Hassan (local owner)", &out, appr, op, &e), BBF_OK);   /* approved with its media */
    }
    {   /* restore provenance on the promo: a title change, then the earlier title restored as a new revision */
        bbf_rev_ref src, base, out;
        char op[37];
        char *j;
        cJSON *a;
        retitle(wa, &s1, promo, "Travel Promo: the journey (draft cut)");
        j = bbf_entity_history_ex_json(wa, &s1, "content_item", promo, &e);
        a = j ? cJSON_Parse(j) : NULL;
        ref_of(wa, &s1, promo, &base);
        BBF_STRUCT_INIT_HEADER(src, bbf_rev_ref, 1);
        {   /* the revision just before the retitle (editing, original title), by its exact rev + sha256 */
            cJSON *it;
            cJSON_ArrayForEach(it, a) {
                if ((int64_t)cJSON_GetObjectItem(it, "rev")->valuedouble != base.rev - 1) continue;
                src.rev = base.rev - 1;
                bbf_strlcpy(src.sha256, cJSON_GetObjectItem(it, "sha256")->valuestring, sizeof src.sha256);
            }
        }
        CHECK(src.rev > 0);
        cJSON_Delete(a);
        bbf_free(j);
        BBF_STRUCT_INIT_HEADER(out, bbf_rev_ref, 1);
        rc = bbf_entity_restore(wa, &s1, "content_item", promo, &src, &base, "Hassan (local owner)", &out, op, &e);
        if (rc) printf("restore: %s\n", e.message);
        CHECK_EQ_INT(rc, BBF_OK);
    }
    snprintf(r_approved, sizeof r_approved, "work/content/%s", rooftops);
    snprintf(r_restored, sizeof r_restored, "work/content/%s", promo);
    {
        static bb_selftest_shot shots[] = {
            { "PLAN-01", 0, 0, 1600, 1000, 0, 0, 1, "W04-PLAN-01_board" },
            { "PLAN-01", 1, 0, 1600, 1000, 0, 0, 0, "W04-PLAN-01_board" },
            { "PLAN-01", 0, 1, 1600, 1000, 0, 0, 0, "W04-PLAN-01_board" },
            { "PLAN-01", 1, 1, 1600, 1000, 0, 0, 0, "W04-PLAN-01_board" },
            { "PLAN-01", 0, 0, 1280, 720, 0, 0, 0, "W04-PLAN-01_board" },
            { NULL, 0, 0, 1600, 1000, 0, 0, 1, "W04-PLAN-04_approved" },
            { NULL, 1, 0, 1600, 1000, 0, 0, 0, "W04-PLAN-04_approved" },
            { NULL, 0, 1, 1600, 1000, 0, 0, 0, "W04-PLAN-04_approved" },
            { NULL, 1, 1, 1600, 1000, 0, 0, 0, "W04-PLAN-04_approved" },
            { NULL, 0, 0, 1600, 1000, 0, 0, 1, "W04-PLAN-04_restored" },
            { NULL, 0, 1, 1280, 720, 0, 0, 0, "W04-PLAN-04_restored" },
            { NULL, 0, 1, 1600, 1000, 0, 0, 0, "W04-PLAN-04_restored" },   /* PH03-W04-R01: FA restored page */
            { "PLAN-01", 0, 1, 1280, 720, 0, 0, 0, "W04-PLAN-01_board" },   /* PH03-W04-R01: FA overflow at 1280 */
        };
        char dir[600];
        int k;
        for (k = 5; k <= 8; k++) shots[k].route = r_approved;
        shots[9].route = shots[10].route = shots[11].route = r_restored;
        snprintf(dir, sizeof dir, "%s", BB_UI_WINDOW_EVIDENCE);
        _mkdir(dir);
        _putenv_s("BB_UI_SELFTEST", "1");
        _putenv_s("BB_UI_SELFTEST_DIR", dir);
        bb_shell_selftest_shots(shots, (int)(sizeof shots / sizeof shots[0]));
        sh = bb_shell_create(&st, &e);
        CHECK(sh != NULL);
        if (!sh) return CHECK_DONE("test_ui_plan_w04_window");
        rc = bb_shell_run(sh, &e);
        printf("ui_plan_w04_window rc=%s %s dir=%s real_storage=1 fixture=0 server=none\n", bbf_status_name(rc), e.message, dir);
        CHECK_EQ_INT(rc, BBF_OK);
        bb_shell_destroy(sh);
        bb_shell_selftest_shots(NULL, 0);
    }
    bb_services_bind(NULL);
    bb_content_reset_view();
    bbf_store_close(wa);
    return CHECK_DONE("test_ui_plan_w04_window");
}
