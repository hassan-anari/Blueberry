/* PH03-W01 Content Workspace acceptance (owner: B-UI). Headless native shell on the REAL C storage (SQLite WAL store,
 * bbf_storage_sync 1.4.0) bound through bbf_ui_context exactly as the composition root binds it: no fixture, no
 * adapter, no mock. Every record the pages show was written by storage; setup writes (stage/format of seeded items,
 * a concurrent edit from a second handle, the sync ACK) go through the same public storage API and are labelled.
 *
 *  W01-T01 no context / no workspace: honest unavailable state
 *  W01-T02 empty board of a real brand scope
 *  W01-T03 quick add + New content create real content_items (ids from storage); populated board; columns by stage
 *  W01-T04 brand isolation: A1 never shows A2's items; switching scope re-reads
 *  W01-T05 exact-ID opening from the board card; identity line = storage id + rev + digest
 *  W01-T06 wrong scope (other brand) / unknown id / malformed id / other workspace: reported, nothing read
 *  W01-T07 brief create + update through the revision-aware path; history shows b1, b2
 *  W01-T08 stale update refused (concurrent second-handle edit): draft kept, storage head untouched
 *  W01-T09 close / reopen persistence (new store handle)
 *  W01-T10 offline edit on a LINKED workspace: outbox op + "Sync pending"; storage-level exact ACK (push_begin +
 *          push_result accepted, driven by this test, NO server) -> "Synced up to revision"
 *  W01-T11 unavailable actions are disabled with their reason (Director, Subtitles, Share for review, stage
 *          change, Video Editor V2, compare/restore, stage settings, pillar/assignee/due filters); Publish is enabled
 *          since PH07-PUB-I01 (opens SOC-03 on the exact content id)
 *  W01-T12 filters (stage, format, text, archived)
 *  W01-T13 keyboard focus reaches the board controls; EN/FA x dark/light, 1600x1000 and 1280x720 snapshots */
#include "bb_ui_testkit.h"
#include "bb_content.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "../../src/storage/bb_stg_policy.h"   /* PH03-W02-I02 test migration: fixture stages via the one transition path */
#include <cJSON.h>
#include <stdlib.h>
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
    snprintf(path, sizeof path, "%s/W01_%s.png", BB_UI_EVIDENCE, name);
    return bb_shell_write_png(sh, path);
}
static void set_look(bb_ui_state *st, int fa, int light) {
    bb_theme_cancel(&st->theme);
    bb_theme_set_mode(&st->theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(st, NULL);
    bb_ui_state_set_locale(st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
}
static void go(bb_shell *sh, bb_ui_state *st, const char *path) {
    bbf_error e;
    bb_router_navigate_path(&st->router, path, &e);
    tk_frames(sh, 6);
}
static void go_content(bb_shell *sh, bb_ui_state *st, const char *id) {
    char p[96];
    snprintf(p, sizeof p, "work/content/%s", id);
    go(sh, st, p);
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
static unsigned state_of(bb_shell *sh, const char *name) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i = tk_find(sh, name, NULL);
    return i >= 0 ? t->nodes[i].state : 0xFFFFFFFFu;
}
/* accessible name of the control that has keyboard focus (CUI_A11Y_FOCUSED from the tree), "" none */
static const char *focused(bb_shell *sh) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++)
        if ((t->nodes[i].state & CUI_A11Y_FOCUSED) && t->nodes[i].name) return t->nodes[i].name;
    return "";
}
static int count_kind(bbf_store *s, const bbf_scope *sc, const char *kind) {
    bbf_error e;
    char *j = bbf_entity_list_json(s, sc, kind, 0, &e);
    cJSON *a = j ? cJSON_Parse(j) : NULL;
    int n = a ? cJSON_GetArraySize(a) : -1;
    cJSON_Delete(a);
    bbf_free(j);
    return n;
}
/* head of (kind,id): rev + sha; returns rev or -1 */
static long long head(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, char sha[65], char *data_out, size_t cap) {
    bbf_error e;
    char *j = bbf_entity_get_json(s, sc, kind, id, &e);
    cJSON *o = j ? cJSON_Parse(j) : NULL;
    long long rev = -1;
    if (o) {
        cJSON *r = cJSON_GetObjectItem(o, "rev"), *h = cJSON_GetObjectItem(o, "sha256"), *d = cJSON_GetObjectItem(o, "data");
        rev = cJSON_IsNumber(r) ? (long long)r->valuedouble : -1;
        if (sha) bbf_strlcpy(sha, cJSON_IsString(h) ? h->valuestring : "", 65);
        if (data_out && d) { char *t = cJSON_PrintUnformatted(d); bbf_strlcpy(data_out, t ? t : "", cap); cJSON_free(t); }
    }
    cJSON_Delete(o);
    bbf_free(j);
    return rev;
}
/* the brief id bound to content_id (first live), "" none */
static void brief_of(bbf_store *s, const bbf_scope *sc, const char *cid, char out[37]) {
    bbf_error e;
    char *j = bbf_entity_list_json(s, sc, "brief", 0, &e);
    bb_brief b;
    out[0] = 0;
    if (j && bb_brief_find(j, cid, &b) == 0 && b.present) bbf_strlcpy(out, b.id, 37);
    bb_brief_free(&b);
    bbf_free(j);
}
/* setup write (labelled): set stage / format of a seeded item through the public revision-aware update */
static int set_meta(bbf_store *s, const bbf_scope *sc, const char *id, const char *title, const char *stage, const char *format) {
    /* PH03-W02-I02 (D-02) test migration: /stage is no longer written by bbf_entity_update; the fixture first writes the
     * other members with the stage unchanged, then walks the canonical user edges with bb_content_stage_set */
    static const char *const path[] = {"scripting", "pre_production", "filming", "editing", NULL};
    char sha[65], data[1200], op[37], cur[32];
    bbf_rev_ref ref;
    bb_rev_ref r;
    bbf_error e;
    int rc, i;
    long long rev = head(s, sc, "content_item", id, sha, NULL, 0);
    if (format) snprintf(data, sizeof data, "{\"title\":\"%s\",\"stage\":\"draft\",\"format\":\"%s\"}", title, format);
    else snprintf(data, sizeof data, "{\"title\":\"%s\",\"stage\":\"draft\"}", title);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    if ((rc = bbf_entity_update(s, sc, "content_item", id, rev, sha, data, &ref, op, &e)) != BBF_OK) return rc;
    r.rev = ref.rev;
    bbf_strlcpy(r.sha256, ref.sha256, sizeof r.sha256);
    bbf_strlcpy(cur, "draft", sizeof cur);
    if (!strcmp(stage, "archived") || !strcmp(stage, "planned"))
        return bb_content_stage_set(s, sc, id, r.rev, r.sha256, stage, &r, NULL, &e);
    for (i = 0; path[i] && strcmp(cur, stage); i++) {
        if ((rc = bb_content_stage_set(s, sc, id, r.rev, r.sha256, path[i], &r, NULL, &e)) != BBF_OK) return rc;
        bbf_strlcpy(cur, path[i], sizeof cur);
    }
    return strcmp(cur, stage) ? BBF_E_ARG : BBF_OK;
}
static void bump(bbf_ui_context *ctx) { ctx->generation++; }

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bbf_paths p;
    bbf_store_config sc;
    bbf_store *wa = NULL, *wb = NULL, *wa2 = NULL;
    bbf_scope s_a1, s_a2, s_b1;
    char root[600], wsa[37], wsb[37], a1[37], a2[37], b1[37];
    char id_first[37] = "", id_new[37] = "", id_other_brand[37] = "", id_b[37] = "", brief_id[37], sha[65], data[2048];
    int i, fa, light;
    long long rev;

    setvbuf(stdout, NULL, _IONBF, 0);
    MKDIR(BB_UI_EVIDENCE);
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/ui-content-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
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
    if (!sh) return CHECK_DONE("test_ui_content");
    cui_a11y_enable(tk_ui(sh), true);

    /* ---- W01-T01 unbound (no context) and no workspace: honest unavailable, nothing invented */
    bb_services_bind(NULL);
    go(sh, &st, "work/board");
    CHECK(!bb_content_svc()->available);
    CHECK(tree_has(sh, bb_t(sh, "cnt.not_connected")));
    bb_services_bind(&ctx);
    tk_frames(sh, 3);
    CHECK(!bb_content_svc()->available);
    CHECK(tree_has(sh, bb_t(sh, "cnt.no_workspace")));
    CHECK(tree_has(sh, bb_t(sh, "cnt.choose_workspace")));
    CHECK(bb_content_svc()->fixture == NULL);
    snap(sh, "PLAN-01_no-workspace_en-dark_1600x1000");
    printf("W01-T01 done\n");

    /* ---- real stores: workspace A (brands A1, A2) and workspace B (brand B1) */
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Studio Alpha", wsa, &e), BBF_OK);
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Studio Beta", wsb, &e), BBF_OK);
    wa = bbf_store_open(&sc, wsa, &e);
    wb = bbf_store_open(&sc, wsb, &e);
    CHECK(wa != NULL && wb != NULL);
    if (!wa || !wb) return CHECK_DONE("test_ui_content");
    CHECK_EQ_INT(bbf_brand_create(wa, "Alpha Coffee", "en", a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(wa, "Alpha Tea", "fa", a2, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(wb, "Beta Travel", "fa", b1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a1, &s_a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a2, &s_a2, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wb, b1, &s_b1, &e), BBF_OK);
    ctx.workspace = wa;
    ctx.scope = s_a1;
    bump(&ctx);

    /* ---- W01-T02 empty board of a real scope */
    go(sh, &st, "home");
    go(sh, &st, "work/board");
    CHECK(bb_content_svc()->available);
    CHECK_EQ_INT(count_kind(wa, &s_a1, "content_item"), 0);
    CHECK(tree_has(sh, bb_t(sh, "cnt.empty")));
    CHECK(tree_has(sh, bb_t(sh, "cnt.sync_local")));
    snap(sh, "PLAN-01_empty_en-dark_1600x1000");
    printf("W01-T02 done\n");

    /* ---- W01-T03 creation through the page (typed quick add + Enter) and the shell hook; real ids */
    {
        cui_rect r = { 0, 0, 0, 0 };
        CHECK(tk_find(sh, bb_t(sh, "cnt.quick_add"), &r) >= 0);
        tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
        cui_input_text(tk_ui(sh), "Best tea houses on the Chalus road");
        tk_frames(sh, 2);
        tk_key(sh, CUI_KEY_ENTER, 0);
        tk_frames(sh, 3);
    }
    CHECK_EQ_INT(bb_content_creates(), 1);
    CHECK_EQ_INT(count_kind(wa, &s_a1, "content_item"), 1);
    CHECK_EQ_INT(bb_content_quick_add(sh, "Forest Walk: silence of the Hyrcanian"), BBF_OK);
    CHECK_EQ_INT(bb_content_quick_add(sh, "Bazaar Story: Tajrish at noon"), BBF_OK);
    CHECK_EQ_INT(bb_content_quick_add(sh, "Travel Promo: the journey"), BBF_OK);
    CHECK_EQ_INT(bb_content_quick_add(sh, "جاده جایی تموم می‌شه که سفر شروع می‌شه"), BBF_OK);
    CHECK_EQ_INT(bb_content_quick_add(sh, "Old archive reel"), BBF_OK);
    CHECK_EQ_INT(bb_content_quick_add(sh, ""), BBF_E_ARG);   /* refused before storage, nothing written */
    CHECK_EQ_INT(count_kind(wa, &s_a1, "content_item"), 6);
    {   /* setup writes (labelled): stages and formats of the seeded items through the public update */
        char *j = bbf_entity_list_json(wa, &s_a1, "content_item", 0, &e);
        bb_cnt_row rows[16];
        int n = bb_cnt_rows(j, rows, 16);
        bbf_free(j);
        CHECK_EQ_INT(n, 6);
        for (i = 0; i < n; i++) {
            const char *t = rows[i].title;
            CHECK(bb_uuid_valid(rows[i].id) && rows[i].rev == 1 && !strcmp(rows[i].stage, "draft"));
            if (strstr(t, "Chalus")) bbf_strlcpy(id_first, rows[i].id, sizeof id_first);
            else if (strstr(t, "Forest")) CHECK_EQ_INT(set_meta(wa, &s_a1, rows[i].id, t, "scripting", "reel"), BBF_OK);
            else if (strstr(t, "Bazaar")) CHECK_EQ_INT(set_meta(wa, &s_a1, rows[i].id, t, "filming", "reel"), BBF_OK);
            else if (strstr(t, "Travel")) CHECK_EQ_INT(set_meta(wa, &s_a1, rows[i].id, t, "editing", "carousel"), BBF_OK);
            else if (strstr(t, "archive")) CHECK_EQ_INT(set_meta(wa, &s_a1, rows[i].id, t, "archived", NULL), BBF_OK);
        }
    }
    go(sh, &st, "home");
    go(sh, &st, "work/board");   /* re-entry re-reads */
    CHECK(tree_has(sh, "Travel Promo: the journey"));
    CHECK(tree_has(sh, bb_t(sh, "cnt.col.filming")));
    CHECK(!tree_has(sh, "Old archive reel"));              /* archived hidden until asked for */
    snap(sh, "PLAN-01_populated_en-dark_1600x1000");
    /* New content: create + open on the id storage returned */
    CHECK(tk_click(sh, bb_t(sh, "home.new_content")));
    tk_frames(sh, 3);
    {
        cui_rect r = { 0, 0, 0, 0 };
        CHECK(tk_find(sh, bb_t(sh, "cnt.title_placeholder"), &r) >= 0);
        tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
        cui_input_text(tk_ui(sh), "Saffron tea ritual");
        tk_frames(sh, 2);
        CHECK(tk_click(sh, bb_t(sh, "cnt.create_open")));
        tk_frames(sh, 4);
    }
    {
        const bb_location *l = bb_router_current(&st.router);
        CHECK_EQ_INT(l->index, bb_router_find_id("PLAN-04"));
        CHECK(l->nparams == 1 && bb_uuid_valid(l->val[0]));
        bbf_strlcpy(id_new, l->val[0], sizeof id_new);
        CHECK_EQ_INT(head(wa, &s_a1, "content_item", id_new, NULL, NULL, 0), 1);   /* the page shows a record storage holds */
        CHECK(tree_has(sh, "Saffron tea ritual"));
        CHECK(tree_has(sh, id_new));
    }
    printf("W01-T03 done\n");

    /* ---- W01-T04 brand isolation */
    {
        char op[37];
        bbf_rev_ref ref;
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_create(wa, &s_a2, "content_item", NULL, "{\"title\":\"Tea brand only\",\"stage\":\"draft\"}",
                                       id_other_brand, &ref, op, &e), BBF_OK);
        CHECK_EQ_INT(bbf_entity_create(wb, &s_b1, "content_item", NULL, "{\"title\":\"Beta workspace item\",\"stage\":\"draft\"}",
                                       id_b, &ref, op, &e), BBF_OK);
    }
    go(sh, &st, "work/board");
    CHECK(!tree_has(sh, "Tea brand only"));
    CHECK(!tree_has(sh, "Beta workspace item"));
    ctx.scope = s_a2;               /* the root switches brand (same workspace) */
    bump(&ctx);
    tk_frames(sh, 4);
    CHECK(tree_has(sh, "Tea brand only"));
    CHECK(!tree_has(sh, "Travel Promo: the journey"));
    ctx.workspace = wb;             /* another workspace */
    ctx.scope = s_b1;
    bump(&ctx);
    tk_frames(sh, 4);
    CHECK(tree_has(sh, "Beta workspace item"));
    CHECK(!tree_has(sh, "Tea brand only") && !tree_has(sh, "Travel Promo"));
    snap(sh, "PLAN-01_workspace-B_en-dark_1600x1000");
    ctx.workspace = wa;
    ctx.scope = s_a1;
    bump(&ctx);
    tk_frames(sh, 4);
    printf("W01-T04 done\n");

    /* ---- W01-T05 exact-ID opening from the card */
    go(sh, &st, "work/board");
    {
        char nm[300];
        snprintf(nm, sizeof nm, "%s %s", bb_t(sh, "cnt.open"), "Travel Promo: the journey");
        CHECK(tk_click(sh, nm));
        tk_frames(sh, 4);
    }
    {
        const bb_location *l = bb_router_current(&st.router);
        char line[200], sha_h[65];
        CHECK_EQ_INT(l->index, bb_router_find_id("PLAN-04"));
        rev = head(wa, &s_a1, "content_item", l->val[0], sha_h, NULL, 0);
        CHECK(rev >= 2);   /* PH03-W02-I02: the fixture reaches "editing" through the canonical edges (several revisions) */
        snprintf(line, sizeof line, "%s \xC2\xB7 r%lld \xC2\xB7 %.12s", l->val[0], rev, sha_h);
        CHECK(tree_has(sh, line));                     /* identity line = storage id + head rev + digest */
        CHECK(tree_has(sh, bb_t(sh, "cnt.stage.editing")));
        bbf_strlcpy(id_first, l->val[0], sizeof id_first);   /* the item used for the brief tests */
    }
    CHECK(bb_router_back(&st.router));
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_router_current(&st.router)->index, bb_router_find_id("PLAN-01"));
    printf("W01-T05 done\n");

    /* ---- W01-T06 wrong scope / unknown / malformed / other workspace */
    go_content(sh, &st, id_other_brand);
    CHECK(tree_has(sh, bb_t(sh, "cnt.wrong_scope")));
    CHECK(!tree_has(sh, "Tea brand only"));
    snap(sh, "PLAN-04_wrong-scope_en-dark_1600x1000");
    go_content(sh, &st, "0b8c6f8e-2d1c-4a7e-9a8f-1c2d3e4f5a6b");
    CHECK(tree_has(sh, bb_t(sh, "cnt.not_found")));
    go(sh, &st, "work/content/c42");
    CHECK(tree_has(sh, bb_t(sh, "cnt.bad_id")));
    go_content(sh, &st, id_b);      /* an item of workspace B while A is open */
    CHECK(tree_has(sh, bb_t(sh, "cnt.not_found")));
    CHECK(!tree_has(sh, "Beta workspace item"));
    printf("W01-T06 done\n");

    /* ---- W01-T07 brief create + update (revision-aware) */
    go_content(sh, &st, id_first);
    CHECK(tree_has(sh, bb_t(sh, "cnt.brief_none")));
    CHECK(tk_click(sh, bb_t(sh, "cnt.add_brief")));
    tk_frames(sh, 3);
    CHECK(bb_content_editing());
    bb_content_draft_set(BB_BRIEF_TOPIC, "A hike that changes perspective");
    bb_content_draft_set(BB_BRIEF_GOAL, "Fill spring forest tours");
    bb_content_draft_set(BB_BRIEF_HOOK, "جاده جایی تموم می‌شه که سفر شروع می‌شه");
    tk_frames(sh, 2);
    CHECK(tk_click(sh, bb_t(sh, "cnt.save_revision")));
    tk_frames(sh, 4);
    CHECK_EQ_INT(bb_content_saves(), 1);
    CHECK(!bb_content_editing());
    brief_of(wa, &s_a1, id_first, brief_id);
    CHECK(bb_uuid_valid(brief_id));
    CHECK_EQ_INT(head(wa, &s_a1, "brief", brief_id, sha, data, sizeof data), 1);
    CHECK(strstr(data, "\"content_id\":\"") && strstr(data, id_first) && strstr(data, "Fill spring forest tours"));
    CHECK(tree_has(sh, "Fill spring forest tours"));
    /* second revision; a member this page does not edit (references) is preserved verbatim */
    {
        char op[37], d2[1024];
        bbf_rev_ref ref;
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        snprintf(d2, sizeof d2, "{\"content_id\":\"%s\",\"topic\":\"A hike that changes perspective\",\"goal\":\"Fill spring forest tours\","
                                "\"references\":[{\"label\":\"REF-031\"}]}", id_first);
        CHECK_EQ_INT(bbf_entity_update(wa, &s_a1, "brief", brief_id, 1, sha, d2, &ref, op, &e), BBF_OK);   /* setup (labelled) */
    }
    go(sh, &st, "work/board");
    go_content(sh, &st, id_first);
    bb_content_edit_now();
    bb_content_draft_set(BB_BRIEF_AUDIENCE, "Weekend escaper");
    CHECK_EQ_INT(bb_content_save_now(sh), BBF_OK);
    tk_frames(sh, 3);
    CHECK_EQ_INT(head(wa, &s_a1, "brief", brief_id, sha, data, sizeof data), 3);
    CHECK(strstr(data, "REF-031") && strstr(data, "Weekend escaper"));
    CHECK(tree_has(sh, "b3"));
    bb_content_rev_tab(1);                                    /* PH03-W04-I01: brief history is the Revisions panel's Brief tab */
    tk_frames(sh, 3);
    CHECK(tree_has(sh, "b2") && tree_has(sh, "b1"));          /* history rows */
    snap(sh, "PLAN-04_brief_en-dark_1600x1000");
    printf("W01-T07 done\n");

    /* ---- W01-T08 stale update refused: a second handle (another window / device path) edits after this edit began */
    bb_content_edit_now();
    bb_content_draft_set(BB_BRIEF_CTA, "DM tour for spring dates");
    {
        bbf_store *other = bbf_store_open(&sc, wsa, &e);
        char op[37], d3[1024], sha3[65];
        bbf_rev_ref ref;
        CHECK(other != NULL);
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        head(other, &s_a1, "brief", brief_id, sha3, NULL, 0);
        snprintf(d3, sizeof d3, "{\"content_id\":\"%s\",\"topic\":\"Changed elsewhere\"}", id_first);
        CHECK_EQ_INT(bbf_entity_update(other, &s_a1, "brief", brief_id, 3, sha3, d3, &ref, op, &e), BBF_OK);
        bbf_store_close(other);
    }
    CHECK_EQ_INT(bb_content_save_now(sh), BBF_E_CONFLICT);
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_content_refusals(), 1);
    CHECK(bb_content_editing());                                /* draft kept */
    CHECK_EQ_INT(head(wa, &s_a1, "brief", brief_id, NULL, data, sizeof data), 4);   /* nothing overwritten */
    CHECK(strstr(data, "Changed elsewhere") && !strstr(data, "DM tour"));
    CHECK(tree_has(sh, bb_t(sh, "cnt.discard_reload")));
    snap(sh, "PLAN-04_stale-refused_en-dark_1600x1000");
    CHECK(tk_click(sh, bb_t(sh, "cnt.discard_reload")));
    tk_frames(sh, 3);
    CHECK(!bb_content_editing());
    CHECK(tree_has(sh, "Changed elsewhere"));
    printf("W01-T08 done\n");

    /* ---- W01-T09 close / reopen persistence */
    bbf_store_close(wa);
    ctx.workspace = NULL;
    bump(&ctx);
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "cnt.no_workspace")));
    wa2 = bbf_store_open(&sc, wsa, &e);
    CHECK(wa2 != NULL);
    wa = wa2;
    ctx.workspace = wa;
    bump(&ctx);
    tk_frames(sh, 4);
    CHECK(tree_has(sh, "Changed elsewhere"));
    CHECK(tree_has(sh, "b4"));
    CHECK_EQ_INT(count_kind(wa, &s_a1, "content_item"), 7);
    printf("W01-T09 done\n");

    /* ---- W01-T10 offline edit on a linked workspace, then the storage-level exact ACK (no server) */
    CHECK_EQ_INT(bbf_sync_link(wa, "0a0a0a0a-0000-4000-8000-0000000000a1", "0b0b0b0b-0000-4000-8000-0000000000b1", "0d0d0d0d-0000-4000-8000-0000000000d1", &e), BBF_OK);
    CHECK_EQ_INT(bb_store_set_authority(wa, "admin", 1, "0a0a0a0a-0000-4000-8000-0000000000a1", 0, &e), BBF_OK);   /* R01 B-2: link alone = unknown until /me; the composition root's role */
    bb_content_edit_now();
    bb_content_draft_set(BB_BRIEF_CTA, "DM tour for spring dates");
    CHECK_EQ_INT(bb_content_save_now(sh), BBF_OK);
    tk_frames(sh, 3);
    {
        char *ob = bbf_outbox_list_json(wa, &s_a1, &e);
        CHECK(ob && strstr(ob, brief_id) && strstr(ob, "\"pending\""));
        bbf_free(ob);
    }
    CHECK(tree_has(sh, bb_t(sh, "cnt.pending_badge")));
    go(sh, &st, "work/board");
    CHECK(tree_has(sh, bb_t(sh, "cnt.sync_pending_n")));
    snap(sh, "PLAN-01_sync-pending_en-dark_1600x1000");
    {   /* storage-level ACK driven by this test (the sync engine's role; no server, no network): every round claims the
         * sendable ops (push_begin) and settles each with an exact accepted result for the op's own revision */
        int acked = 0, total = 0, round, seq = 1;
        for (round = 0; round < 20; round++) {
            char *req = bbf_sync_push_begin(wa, &s_a1, bbf_unix_ms(), 25, &e);
            cJSON *rq = req ? cJSON_Parse(req) : NULL, *ops = rq ? cJSON_GetObjectItem(rq, "ops") : NULL, *op;
            if (!req) { bbf_free(req); break; }   /* BBF_E_NOT_FOUND: nothing left to send */
            cJSON_ArrayForEach(op, ops) {
                cJSON *oid = cJSON_GetObjectItem(op, "op_id"), *er = cJSON_GetObjectItem(op, "entity_rev"),
                      *esha = cJSON_GetObjectItem(op, "sha256");
                char res[400], st8[16];
                if (!cJSON_IsString(oid) || !cJSON_IsNumber(er)) continue;
                total++;
                snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"accepted\",\"acked_rev\":%lld,\"acked_sha256\":%s%s%s,\"server_seq\":%d,\"duplicate\":false}",
                         oid->valuestring, (long long)er->valuedouble, cJSON_IsString(esha) ? "\"" : "", cJSON_IsString(esha) ? esha->valuestring : "null",
                         cJSON_IsString(esha) ? "\"" : "", seq++);
                if (bbf_sync_push_result(wa, &s_a1, oid->valuestring, res, bbf_unix_ms(), 0, st8, &e) == BBF_OK && !strcmp(st8, "succeeded")) acked++;
            }
            cJSON_Delete(rq);
            bbf_free(req);
        }
        printf("W01-T10 storage-level ack: ops=%d acked=%d (driven by test; no server)\n", total, acked);
        CHECK(total >= 1);
        CHECK_EQ_INT(acked, total);
    }
    go(sh, &st, "work/board");
    go_content(sh, &st, id_first);
    CHECK(tree_has(sh, bb_t(sh, "cnt.item_synced")));
    CHECK(!tree_has(sh, bb_t(sh, "cnt.pending_badge")));
    snap(sh, "PLAN-04_synced_en-dark_1600x1000");
    printf("W01-T10 done\n");

    /* ---- W01-T11 unavailable actions: disabled, with their reason */
    {
        /* PH03-W04-I01: stage change, approval and compare are real controls now (test_ui_plan_w04); modules that are
         * not part of this build stay disabled with their reason. PH07-PUB-I01: "Publish" opens the Post Composer (SOC-03)
         * and is enabled */
        static const char *const keys[] = { "cnt.open_director", "cnt.open_subtitles", "cnt.open_media",
                                            "cnt.video_editor", "cnt.register_external", "cnt.export_bundle" };
        /* BB-PRODUCT-I01 (W04 O-6): a module entry is an exact-UUID launch when its module is in this build
         * (engineering configurations, test_ui_product_nav); only then is it enabled */
        static const char *const module_route[] = { "DIR-03", "SUB-01", "MEDIA-01", NULL, NULL, NULL, NULL };
        for (i = 0; i < (int)(sizeof keys / sizeof keys[0]); i++) {
            unsigned s8 = state_of(sh, bb_t(sh, keys[i]));
            if (module_route[i] && st.router.state[bb_router_find_id(module_route[i])] == BBF_ROUTE_AVAILABLE) {
                CHECK(s8 != 0xFFFFFFFFu && !(s8 & CUI_A11Y_DISABLED));
                continue;
            }
            CHECK(s8 != 0xFFFFFFFFu && (s8 & CUI_A11Y_DISABLED));
            if (s8 == 0xFFFFFFFFu || !(s8 & CUI_A11Y_DISABLED)) printf("not disabled: %s\n", keys[i]);
        }
        CHECK(state_of(sh, bb_t(sh, "cnt.change_stage")) != 0xFFFFFFFFu && !(state_of(sh, bb_t(sh, "cnt.change_stage")) & CUI_A11Y_DISABLED));
        {
            unsigned sp = state_of(sh, bb_t(sh, "cnt.open_publish"));
            CHECK(sp != 0xFFFFFFFFu && !(sp & CUI_A11Y_DISABLED));
        }
        CHECK(tree_has(sh, bb_t(sh, "cnt.checklist_why")));
        go(sh, &st, "work/board");
        CHECK(state_of(sh, bb_t(sh, "cnt.stage_settings")) & CUI_A11Y_DISABLED);
        /* PH03-W04-I01 (UX01 PLAN-01-4): no pseudo filter; stage moves are real (per-card menu) and explained */
        CHECK(state_of(sh, bb_t(sh, "cnt.filter_more")) == 0xFFFFFFFFu);
        CHECK(tree_has(sh, bb_t(sh, "cnt.moves_help")));
        CHECK(state_of(sh, bb_t(sh, "cnt.attention")) != 0xFFFFFFFFu && !(state_of(sh, bb_t(sh, "cnt.attention")) & CUI_A11Y_DISABLED));
    }
    printf("W01-T11 done\n");

    /* ---- W01-T12 filters */
    bb_content_board_filters(0, 0, 1, "");
    tk_frames(sh, 3);
    CHECK(tree_has(sh, "Old archive reel"));
    bb_content_board_filters(1 + BB_STAGE_FILMING, 0, 0, "");
    tk_frames(sh, 3);
    CHECK(tree_has(sh, "Bazaar Story") && !tree_has(sh, "Forest Walk"));
    bb_content_board_filters(0, 2 /* reel */, 0, "");
    tk_frames(sh, 3);
    CHECK(tree_has(sh, "Bazaar Story") && tree_has(sh, "Forest Walk") && !tree_has(sh, "Travel Promo"));
    bb_content_board_filters(0, 0, 0, "saffron");
    tk_frames(sh, 3);
    CHECK(tree_has(sh, "Saffron tea ritual") && !tree_has(sh, "Bazaar Story"));
    bb_content_board_filters(0, 0, 0, "zzzz-nothing");
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "cnt.no_match")));
    bb_content_board_filters(0, 0, 0, "");
    tk_frames(sh, 3);
    printf("W01-T12 done\n");

    /* ---- W01-T13 keyboard focus, locales, themes, sizes */
    go(sh, &st, "home");
    go(sh, &st, "work/board");
    {
        int reached_open = 0, reached_filter = 0;
        for (i = 0; i < 60; i++) {
            const char *f;
            tk_key(sh, CUI_KEY_TAB, 0);
            f = focused(sh);
            if (f && !strcmp(f, bb_t(sh, "cnt.filter_placeholder"))) reached_filter = 1;
            if (f && !strncmp(f, bb_t(sh, "cnt.open"), strlen(bb_t(sh, "cnt.open"))) && strlen(f) > strlen(bb_t(sh, "cnt.open"))) reached_open = 1;
        }
        printf("W01-T13 focus filter=%d open=%d\n", reached_filter, reached_open);
        CHECK(reached_filter);
        CHECK(reached_open);
    }
    for (fa = 0; fa < 2; fa++)
        for (light = 0; light < 2; light++) {
            char nm[120];
            set_look(&st, fa, light);
            go(sh, &st, "work/board");
            tk_frames(sh, 10);
            snprintf(nm, sizeof nm, "PLAN-01_%s-%s_1600x1000", fa ? "fa" : "en", light ? "light" : "dark");
            CHECK_EQ_INT(snap(sh, nm), BBF_OK);
            go_content(sh, &st, id_first);
            tk_frames(sh, 10);
            snprintf(nm, sizeof nm, "PLAN-04_%s-%s_1600x1000", fa ? "fa" : "en", light ? "light" : "dark");
            CHECK_EQ_INT(snap(sh, nm), BBF_OK);
            CHECK(tree_has(sh, bb_t(sh, "cnt.brief")));
        }
    CHECK_EQ_INT(bb_shell_resize(sh, 1280, 720, 1.0f), BBF_OK);
    for (fa = 0; fa < 2; fa++) {
        char nm[120];
        set_look(&st, fa, 0);
        go(sh, &st, "work/board");
        tk_frames(sh, 10);
        snprintf(nm, sizeof nm, "PLAN-01_%s-dark_1280x720", fa ? "fa" : "en");
        CHECK_EQ_INT(snap(sh, nm), BBF_OK);
        go_content(sh, &st, id_first);
        tk_frames(sh, 10);
        snprintf(nm, sizeof nm, "PLAN-04_%s-dark_1280x720", fa ? "fa" : "en");
        CHECK_EQ_INT(snap(sh, nm), BBF_OK);
    }
    set_look(&st, 0, 0);
    printf("W01-T13 done\n");

    printf("ui_content=checked real_storage=1 fixture=0\n");
    bb_shell_destroy(sh);
    bb_services_bind(NULL);
    bb_content_reset_view();
    bbf_store_close(wa);
    bbf_store_close(wb);
    return CHECK_DONE("test_ui_content");
}
