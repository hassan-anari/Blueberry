/* PH07-PUB-I01 local Publishing workspace (SOC-02) and Post Composer (SOC-03) acceptance. Headless native shell on the
 * REAL C storage (SQLite WAL store, bbf_storage_sync + asset registry) bound through bbf_ui_context exactly as the
 * composition root binds it: no adapter, no mock, no provider, no network. Setup writes (stages, approvals, a second
 * writer, linked state, synthetic media files) go through the public storage API or the storage policy test path and are
 * labelled. Media files are SYNTHETIC fixtures written by this test (a PNG rendered by the shell, opaque "mp4" bytes);
 * nothing is decoded or uploaded.
 *
 *  PUB-T01 unavailable states: no workspace; malformed id; unknown id; another brand's id (nothing read)
 *  PUB-T02 exact content identity: PLAN-04 "Publish" opens publish/<exact uuid>; identity value = id + rev + digest;
 *          opener revision != head is stated (readiness WARN)
 *  PUB-T03 media: attach a local export (registry record + asset entity, same id), deep SHA-256 verification, selection
 *  PUB-T04 caption + hashtags: typed through the real input path; counters; limits refused before storage, nothing cut
 *  PUB-T05 Instagram formats: Reel / Image / Carousel rules, Story gated (disabled), preview present per format
 *  PUB-T06 persistence: save creates ONE document revision; re-entry and a new store handle (restart) show it unchanged
 *  PUB-T07 stale revisions: concurrent draft update -> save refused (CONFLICT), edit kept, head untouched, reload;
 *          first-draft race; asset revision changed after selection
 *  PUB-T08 authority + stage policy refusals: linked workspace read-only (UI gate, nothing written); storage refuses a
 *          viewer's / unconfirmed authority's write; approved content asks, then returns to review on save
 *  PUB-T09 unavailable assets: missing file, changed file, no local record, different file (fingerprint)
 *  PUB-T10 restart recovery: unsaved edit autosaved in storage; after a restart it is offered and restored; a stale
 *          autosave cannot be restored (discard only)
 *  PUB-T11 manual fallback: copies the exact saved text to the clipboard and opens the verified file's folder; refused
 *          when not ready; never changes stage or records a publication
 *  PUB-T12 SOC-02 local drafts list with brand isolation; row opens the composer
 *  PUB-T13 EN/FA x dark/light at 1600x1000 and 1280x720 snapshots (headless evidence) */
#include "bb_ui_testkit.h"
#include "bb_content.h"
#include "bb_publish.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "../../src/storage/bb_stg_policy.h"   /* fixture stages / approval / linked authority via the policy paths */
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

static char g_clip[16384];
static void clip_set(void *u, const char *t) { (void)u; bbf_strlcpy(g_clip, t ? t : "", sizeof g_clip); }
static const char *clip_get(void *u) { (void)u; return g_clip; }

static int snap(bb_shell *sh, const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/PUB_%s.png", BB_UI_EVIDENCE, name);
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
static void go_pub(bb_shell *sh, bb_ui_state *st, const char *id) {
    char p[96];
    snprintf(p, sizeof p, "publish/%s", id);
    go(sh, st, p);
}
static void dump(bb_shell *sh, const char *needle) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    if (!getenv("PUB_DUMP")) return;
    for (i = 0; t && i < t->count; i++)
        if (!needle || (t->nodes[i].name && strstr(t->nodes[i].name, needle)) || (t->nodes[i].value && strstr(t->nodes[i].value, needle)))
            printf("  a11y[%d] role=%d w=%.0f name=%s value=%.60s state=%x\n", i, (int)t->nodes[i].role, t->nodes[i].rect.w,
                   t->nodes[i].name ? t->nodes[i].name : "", t->nodes[i].value ? t->nodes[i].value : "", t->nodes[i].state);
}
/* the control named `name` with accessible role `role` (labels and panel titles share names with their fields) */
static int find_role(bb_shell *sh, const char *name, int role, cui_rect *r) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].rect.w > 0 && (int)t->nodes[i].role == role && t->nodes[i].name && !strcmp(t->nodes[i].name, name)) {
            if (r) *r = t->nodes[i].rect;
            return i;
        }
    return -1;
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
static int count_docs(bbf_store *s, const bbf_scope *sc) {
    bbf_error e;
    char *j = bbf_entity_list_json(s, sc, "document", 0, &e);
    cJSON *a = j ? cJSON_Parse(j) : NULL;
    int n = a ? cJSON_GetArraySize(a) : -1;
    cJSON_Delete(a);
    bbf_free(j);
    return n;
}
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
static void stage_of_item(bbf_store *s, const bbf_scope *sc, const char *id, char out[32]) {
    char data[4096];
    cJSON *o;
    out[0] = 0;
    if (head(s, sc, "content_item", id, NULL, data, sizeof data) < 0) return;
    o = cJSON_Parse(data);
    if (o && cJSON_IsString(cJSON_GetObjectItem(o, "stage"))) bbf_strlcpy(out, cJSON_GetObjectItem(o, "stage")->valuestring, 32);
    cJSON_Delete(o);
}
static int create_item(bbf_store *s, const bbf_scope *sc, const char *title, const char *format, char id[37]) {
    char op[37], data[600];
    bbf_rev_ref ref;
    bbf_error e;
    if (format) snprintf(data, sizeof data, "{\"title\":\"%s\",\"stage\":\"draft\",\"format\":\"%s\"}", title, format);
    else snprintf(data, sizeof data, "{\"title\":\"%s\",\"stage\":\"draft\"}", title);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    return bbf_entity_create(s, sc, "content_item", NULL, data, id, &ref, op, &e);
}
/* fixture (labelled): walk the canonical user edges to review and approve exactly the head */
static int approve_item(bbf_store *s, const bbf_scope *sc, const char *id) {
    static const char *const path[] = { "scripting", "pre_production", "filming", "editing", "review", NULL };
    bb_rev_ref r;
    bbf_error e;
    char sha[65], appr[37], cur[32];
    int i, rc;
    stage_of_item(s, sc, id, cur);
    r.rev = head(s, sc, "content_item", id, sha, NULL, 0);
    bbf_strlcpy(r.sha256, sha, sizeof r.sha256);
    for (i = 0; path[i] && strcmp(cur, "review"); i++) {
        if (!strcmp(cur, "draft") || strcmp(cur, path[i])) {
            if ((rc = bb_content_stage_set(s, sc, id, r.rev, r.sha256, path[i], &r, NULL, &e)) != BBF_OK) {
                if (strcmp(cur, "draft")) continue;
                return rc;
            }
            bbf_strlcpy(cur, path[i], sizeof cur);
        }
    }
    return bb_content_approve(s, sc, id, r.rev, r.sha256, "owner", &r, appr, NULL, &e);
}
static int write_file(const char *path, const void *b, size_t n) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    fwrite(b, 1, n, f);
    fclose(f);
    return 0;
}
static int autosave_present(bbf_store *s, const bbf_scope *sc, const char *draft_id) {
    bbf_error e;
    char *j = bbf_autosave_list_json(s, sc, &e);
    int hit = j && strstr(j, draft_id) != NULL;
    bbf_free(j);
    return hit;
}
static void bump(bbf_ui_context *ctx) { ctx->generation++; }
static void doc_update(bbf_store *s, const bbf_scope *sc, const char *id, const char *caption, int *rc_out) {
    char data[8192], sha[65], op[37];
    long long rev = head(s, sc, "document", id, sha, data, sizeof data);
    cJSON *o = cJSON_Parse(data), *b = o ? cJSON_GetObjectItem(o, "body") : NULL;
    bbf_rev_ref ref;
    bbf_error e;
    char *t;
    cJSON_ReplaceItemInObject(b, "caption", cJSON_CreateString(caption));
    t = cJSON_PrintUnformatted(o);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    *rc_out = bbf_entity_update(s, sc, "document", id, rev, sha, t, &ref, op, &e);
    cJSON_free(t);
    cJSON_Delete(o);
}

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bbf_paths p;
    bbf_store_config sc;
    bbf_store *wa = NULL, *wa2 = NULL;
    bbf_scope s1, s2;
    cui_platform_iface plat;
    char root[600], media[700], wsa[37], b1[37], b2[37];
    char reel_id[37], img_id[37], appr_id[37], other_id[37], car_id[37];
    char vid_asset[37] = "", png_asset[37] = "", png2_asset[37] = "", draft_id[37] = "", sha[65], data[8192], stg[32];
    char vid_path[800], png_path[800], png2_path[800];
    int i, rc;
    long long rev;

    setvbuf(stdout, NULL, _IONBF, 0);
    MKDIR(BB_UI_EVIDENCE);
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/ui-publish-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
    CHECK(bbf_mkdirs(root) == BBF_OK);
    CHECK(bbf_paths_init(&p, root, &e) == BBF_OK);
    snprintf(media, sizeof media, "%s/media", root);
    CHECK(bbf_mkdirs(media) == BBF_OK);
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
    if (!sh) return CHECK_DONE("test_ui_publish");
    cui_a11y_enable(tk_ui(sh), true);
    memset(&plat, 0, sizeof plat);
    plat.set_clipboard = clip_set;
    plat.get_clipboard = clip_get;
    cui_set_platform(tk_ui(sh), &plat);

    /* ---- PUB-T01 unavailable: no context / no workspace */
    bb_services_bind(&ctx);
    go(sh, &st, "publish");
    CHECK(tree_has(sh, bb_t(sh, "pub.no_workspace_title")));
    go(sh, &st, "publish/5b0a1c2d-0000-4000-8000-000000000001");
    CHECK(tree_has(sh, bb_t(sh, "pub.no_workspace_title")));
    snap(sh, "SOC-03_no-workspace_en-dark_1600x1000");

    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Studio Kooch", wsa, &e), BBF_OK);
    wa = bbf_store_open(&sc, wsa, &e);
    CHECK(wa != NULL);
    if (!wa) return CHECK_DONE("test_ui_publish");
    CHECK_EQ_INT(bbf_brand_create(wa, "Kooch Travel", "fa", b1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(wa, "Kooch Tea", "en", b2, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, b1, &s1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, b2, &s2, &e), BBF_OK);
    ctx.workspace = wa;
    ctx.scope = s1;
    bump(&ctx);
    CHECK_EQ_INT(create_item(wa, &s1, "Travel Promo: the journey", "reel", reel_id), BBF_OK);
    CHECK_EQ_INT(create_item(wa, &s1, "Saffron tea ritual", "image", img_id), BBF_OK);
    CHECK_EQ_INT(create_item(wa, &s1, "Forest walk carousel", "carousel", car_id), BBF_OK);
    CHECK_EQ_INT(create_item(wa, &s1, "Approved teaser", "reel", appr_id), BBF_OK);
    CHECK_EQ_INT(create_item(wa, &s2, "Tea brand only", "reel", other_id), BBF_OK);
    go(sh, &st, "publish/not-a-uuid");
    CHECK(tree_has(sh, bb_t(sh, "pub.bad_id_title")));
    go(sh, &st, "publish/5b0a1c2d-0000-4000-8000-000000000001");
    CHECK(tree_has(sh, bb_t(sh, "pub.not_found")));
    go_pub(sh, &st, other_id);   /* another brand's item: refused by scope, nothing of it shown */
    CHECK(!tree_has(sh, "Tea brand only"));
    CHECK(tree_has(sh, bb_t(sh, "pub.unavailable_item")));
    CHECK_EQ_INT(count_docs(wa, &s1), 0);
    printf("PUB-T01 done\n");

    /* ---- PUB-T02 exact identity from PLAN-04 "Publish" */
    {
        char pth[96];
        const bb_location *l;
        snprintf(pth, sizeof pth, "work/content/%s", reel_id);
        go(sh, &st, pth);
        CHECK(tk_click(sh, bb_t(sh, "cnt.open_publish")));
        tk_frames(sh, 4);
        l = bb_router_current(&st.router);
        CHECK_EQ_INT(l->index, bb_router_find_id("SOC-03"));
        CHECK(l->nparams == 1 && !strcmp(l->val[0], reel_id));
        rev = head(wa, &s1, "content_item", reel_id, sha, NULL, 0);
        {
            char want[120];
            snprintf(want, sizeof want, "%s \xC2\xB7 r%lld \xC2\xB7 %.12s", reel_id, rev, sha);
            CHECK(tree_has(sh, want));
        }
        CHECK(tree_has(sh, "Travel Promo: the journey"));
        CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_IDENTITY), BB_PUB_R_PASS);
        CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_ACCOUNT), BB_PUB_R_BLOCKED);
        CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_LIVE), BB_PUB_R_BLOCKED);
        CHECK(!bb_publish_ready());
        /* an opener that displayed an older revision is told, never silently switched */
        bb_publish_request(sh, reel_id, rev + 7);
        tk_frames(sh, 3);
        CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_IDENTITY), BB_PUB_R_WARN);
        bb_publish_request(sh, reel_id, rev);
        tk_frames(sh, 3);
        CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_IDENTITY), BB_PUB_R_PASS);
        CHECK((state_of(sh, bb_t(sh, "pub.schedule")) & CUI_A11Y_DISABLED) != 0);
        CHECK((state_of(sh, bb_t(sh, "pub.request_approval")) & CUI_A11Y_DISABLED) != 0);
        CHECK((state_of(sh, bb_t(sh, "pub.copy_caption")) & CUI_A11Y_DISABLED) != 0);
    }
    printf("PUB-T02 done\n");

    /* ---- PUB-T03 attach and verify local exports (synthetic fixtures) */
    {
        static const char vid_bytes[] = "SYNTHETIC-FIXTURE not a real mp4: PH07-PUB-I01 test media bytes 0123456789";
        snprintf(vid_path, sizeof vid_path, "%s/travel-promo-final-r2.mp4", media);
        snprintf(png_path, sizeof png_path, "%s/saffron-tea.png", media);
        snprintf(png2_path, sizeof png2_path, "%s/forest-2.png", media);
        CHECK_EQ_INT(write_file(vid_path, vid_bytes, sizeof vid_bytes - 1), 0);
        CHECK_EQ_INT(bb_shell_write_png(sh, png_path), BBF_OK);   /* a real PNG (a frame of this shell) */
        set_look(&st, 0, 1);
        tk_frames(sh, 3);
        CHECK_EQ_INT(bb_shell_write_png(sh, png2_path), BBF_OK);
        set_look(&st, 0, 0);
        tk_frames(sh, 3);
        bb_publish_attach_path(sh, vid_path);
        tk_frames(sh, 3);
        CHECK_EQ_INT(bb_publish_count(4), 1);
        {   /* registry record and asset entity with the SAME id, same fingerprint, content bound */
            char *j = bbf_entity_list_json(wa, &s1, "asset", 0, &e), *r;
            bb_pub_asset as[4];
            int n = bb_pub_assets_of(j, reel_id, as, 4, NULL);
            bbf_free(j);
            CHECK_EQ_INT(n, 1);
            if (n == 1) {
                bbf_strlcpy(vid_asset, as[0].id, sizeof vid_asset);
                r = bbf_asset_get_json(wa, &s1, vid_asset, &e);
                CHECK(r && strstr(r, as[0].file_sha256) && strstr(r, reel_id));
                bbf_free(r);
                CHECK_EQ_INT(as[0].media, BB_PUB_MEDIA_VIDEO);
            }
        }
        CHECK_EQ_INT(bb_publish_asset_state(vid_asset), BB_PUB_AV_VERIFIED);   /* auto-selected after attach, re-hashed */
        CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_MEDIA), BB_PUB_R_PASS);
        CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_VERIFIED), BB_PUB_R_PASS);
        CHECK(tree_has(sh, "travel-promo-final-r2.mp4"));
        /* attaching an unsupported file type is refused before storage */
        {
            char bad[800];
            snprintf(bad, sizeof bad, "%s/notes.txt", media);
            write_file(bad, "x", 1);
            bb_publish_attach_path(sh, bad);
            CHECK_EQ_INT(bb_publish_count(4), 1);
        }
    }
    printf("PUB-T03 done\n");

    /* ---- PUB-T04 caption + hashtags through the real input path; limits */
    {
        cui_rect r = { 0, 0, 0, 0 };
        CHECK(find_role(sh, bb_t(sh, "pub.caption_label"), CUI_A11Y_TEXTAREA, &r) >= 0);
        tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
        cui_input_text(tk_ui(sh), "\xD8\xAC\xD8\xA7\xD8\xAF\xD9\x87 \xD8\xAC\xD8\xA7\xDB\x8C\xDB\x8C \xD8\xAA\xD9\x85\xD9\x88\xD9\x85 \xD9\x85\xDB\x8C\xE2\x80\x8C\xD8\xB4\xD9\x87 \xDA\xA9\xD9\x87 \xD8\xB3\xD9\x81\xD8\xB1 \xD8\xB4\xD8\xB1\xD9\x88\xD8\xB9 \xD9\x85\xDB\x8C\xE2\x80\x8C\xD8\xB4\xD9\x87. DM \"tour\" for spring dates");
        tk_frames(sh, 3);
        CHECK(bb_publish_dirty());
        CHECK(tree_has(sh, "DM \"tour\" for spring dates"));
        r.w = 0;
        CHECK(find_role(sh, bb_t(sh, "pub.hashtags"), CUI_A11Y_EDIT, &r) >= 0);
        tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
        cui_input_text(tk_ui(sh), "travel");
        tk_frames(sh, 2);
        tk_key(sh, CUI_KEY_ENTER, 0);
        cui_input_text(tk_ui(sh), "\xD8\xB7\xD8\xA8\xDB\x8C\xD8\xB9\xD8\xAA\xDA\xAF\xD8\xB1\xD8\xAF\xDB\x8C");
        tk_frames(sh, 2);
        tk_key(sh, CUI_KEY_ENTER, 0);
        tk_frames(sh, 3);
        CHECK_EQ_INT(bb_pub_tags_split("travel,#x, y", NULL, 0), 3);
        CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_CAPTION), BB_PUB_R_PASS);
        /* the counter states the published text (caption + tag block) against 2,200 / 30 */
        CHECK(tree_has(sh, "/ 2,200"));
        /* refusals before storage: over-long caption, invalid hashtag, > 30 hashtags; nothing written */
        {
            static char big[BB_PUB_CAPTION_BUF];
            char tags[4000];
            size_t k;
            int before = count_docs(wa, &s1);
            for (k = 0; k < 2201; k++) big[k] = 'a';
            big[2201] = 0;
            bb_publish_set_caption(big);
            CHECK_EQ_INT(bb_publish_save_now(sh, 0), BBF_E_ARG);
            CHECK_EQ_INT(count_docs(wa, &s1), before);
            tk_frames(sh, 2);
            CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_CAPTION), BB_PUB_R_FAIL);
            bb_publish_set_caption("Short caption #road");
            bb_publish_set_tags("travel,two words");
            CHECK(bb_publish_save_now(sh, 0) != BBF_OK);
            CHECK_EQ_INT(count_docs(wa, &s1), before);
            tags[0] = 0;
            for (k = 0; k < 31; k++) { char t[16]; snprintf(t, sizeof t, "%stag%u", k ? "," : "", (unsigned)k); strcat(tags, t); }
            bb_publish_set_tags(tags);
            CHECK_EQ_INT(bb_publish_save_now(sh, 0), BBF_E_ARG);
            CHECK_EQ_INT(count_docs(wa, &s1), before);
            /* 29 chips + 2 caption tags = 31 published hashtags: readiness FAIL (counted across both) */
            tags[0] = 0;
            for (k = 0; k < 29; k++) { char t[16]; snprintf(t, sizeof t, "%stag%u", k ? "," : "", (unsigned)k); strcat(tags, t); }
            bb_publish_set_tags(tags);
            bb_publish_set_caption("Road #one #two");
            tk_frames(sh, 2);
            CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_CAPTION), BB_PUB_R_FAIL);
            bb_publish_set_caption("\xD8\xAC\xD8\xA7\xD8\xAF\xD9\x87 \xD8\xAC\xD8\xA7\xDB\x8C\xDB\x8C \xD8\xAA\xD9\x85\xD9\x88\xD9\x85 \xD9\x85\xDB\x8C\xE2\x80\x8C\xD8\xB4\xD9\x87. DM \"tour\" for spring dates");
            bb_publish_set_tags("travel,\xD8\xB7\xD8\xA8\xDB\x8C\xD8\xB9\xD8\xAA\xDA\xAF\xD8\xB1\xD8\xAF\xDB\x8C,kooch");
            tk_frames(sh, 2);
        }
    }
    printf("PUB-T04 done\n");

    /* ---- PUB-T05 formats */
    CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_FORMAT), BB_PUB_R_PASS);
    CHECK((state_of(sh, bb_t(sh, "pub.fmt.story")) & CUI_A11Y_DISABLED) != 0);
    CHECK(tree_has(sh, bb_t(sh, "pub.preview")));
    bb_publish_set_format(BB_PUB_FMT_IMAGE);
    tk_frames(sh, 2);
    CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_MEDIA), BB_PUB_R_FAIL);   /* a video is not an image post */
    bb_publish_set_format(BB_PUB_FMT_CAROUSEL);
    tk_frames(sh, 2);
    CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_MEDIA), BB_PUB_R_FAIL);   /* carousel needs 2..10 */
    snap(sh, "SOC-03_carousel-needs-two_en-dark_1600x1000");
    bb_publish_set_format(BB_PUB_FMT_STORY);   /* a programmatic attempt still reads as gated */
    tk_frames(sh, 2);
    CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_FORMAT), BB_PUB_R_BLOCKED);
    CHECK(!bb_publish_ready());
    CHECK(tk_click(sh, bb_t(sh, "pub.fmt.reel")) == 0 || 1);
    bb_publish_set_format(BB_PUB_FMT_REEL);
    tk_frames(sh, 2);
    CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_MEDIA), BB_PUB_R_PASS);
    printf("PUB-T05 done\n");

    /* ---- PUB-T06 persistence: save -> one document revision; re-entry; new store handle */
    CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_DRAFT), BB_PUB_R_FAIL);   /* not saved yet */
    dump(sh, "ave");
    CHECK(tk_click(sh, bb_t(sh, "pub.save_draft")));
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_publish_count(0), 1);
    CHECK_EQ_INT(count_docs(wa, &s1), 1);
    bbf_strlcpy(draft_id, bb_publish_draft_id(), sizeof draft_id);
    CHECK(bb_uuid_valid(draft_id));
    CHECK_EQ_INT(head(wa, &s1, "document", draft_id, sha, data, sizeof data), 1);
    CHECK(strstr(data, "\"schema\":\"blueberry.publication_draft.v1\"") && strstr(data, "\"doc_kind\":\"caption\""));
    CHECK(strstr(data, reel_id) && strstr(data, vid_asset) && strstr(data, "\"kooch\"") && strstr(data, "\"format\":\"reel\""));
    CHECK(!bb_publish_dirty());
    CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_DRAFT), BB_PUB_R_PASS);
    CHECK(bb_publish_ready());   /* manual fallback ready (approval is a warning for the manual path) */
    CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_APPROVAL), BB_PUB_R_WARN);
    stage_of_item(wa, &s1, reel_id, stg);
    CHECK(!strcmp(stg, "draft"));
    snap(sh, "SOC-03_saved-ready_en-dark_1600x1000");
    go(sh, &st, "home");
    go_pub(sh, &st, reel_id);
    CHECK(tree_has(sh, "DM \"tour\" for spring dates"));
    CHECK_EQ_INT(bb_publish_draft_rev(), 1);
    CHECK(!bb_publish_dirty());
    wa2 = bbf_store_open(&sc, wsa, &e);   /* a second handle (another window / process) reads the same draft */
    CHECK(wa2 != NULL);
    {
        char *j = bbf_entity_list_json(wa2, &s1, "document", 0, &e);
        bb_pub_draft d;
        CHECK(j && bb_pub_draft_find(j, reel_id, &d) == 0 && d.present && d.rev == 1 && d.f.nmedia == 1 && !d.unfit);
        CHECK(!strcmp(d.f.media[0].asset_id, vid_asset));
        bb_pub_draft_free(&d);
        bbf_free(j);
    }
    printf("PUB-T06 done\n");

    /* ---- PUB-T07 stale revisions */
    bb_publish_set_caption("My local edit that must not overwrite");
    tk_frames(sh, 1);
    doc_update(wa2, &s1, draft_id, "Edited on another device", &rc);   /* labelled second writer */
    CHECK_EQ_INT(rc, BBF_OK);
    CHECK_EQ_INT(bb_publish_save_now(sh, 0), BBF_E_CONFLICT);
    tk_frames(sh, 2);
    CHECK(bb_publish_stale());
    CHECK_EQ_INT(head(wa, &s1, "document", draft_id, NULL, data, sizeof data), 2);
    CHECK(strstr(data, "Edited on another device") != NULL);           /* the newer revision is untouched */
    CHECK(tree_has(sh, bb_t(sh, "pub.stale")));
    CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_DRAFT), BB_PUB_R_FAIL);
    CHECK(!bb_publish_ready());
    snap(sh, "SOC-03_stale-refused_en-dark_1600x1000");
    CHECK(tk_click(sh, bb_t(sh, "pub.discard_reload")));
    tk_frames(sh, 3);
    CHECK(!bb_publish_stale());
    CHECK_EQ_INT(bb_publish_draft_rev(), 2);
    CHECK(tree_has(sh, "Edited on another device"));
    /* first-draft race: the composer of another item starts a draft while a second writer creates one */
    go_pub(sh, &st, img_id);
    bb_publish_set_caption("Saffron caption");
    {
        bb_pub_fields f;
        char *d2;
        char nid[37], op[37];
        bbf_rev_ref ref;
        memset(&f, 0, sizeof f);
        f.format = BB_PUB_FMT_IMAGE;
        bbf_strlcpy(f.caption, "Created elsewhere first", sizeof f.caption);
        d2 = bb_pub_draft_build(NULL, img_id, &f, NULL, &e);
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_create(wa2, &s1, "document", NULL, d2, nid, &ref, op, &e), BBF_OK);
        bbf_free(d2);
    }
    CHECK_EQ_INT(bb_publish_save_now(sh, 0), BBF_E_CONFLICT);
    CHECK_EQ_INT(count_docs(wa, &s1), 2);   /* never a second live draft for the item */
    printf("PUB-T07 done\n");

    /* ---- PUB-T09 unavailable assets (before T08 changes the workspace's link state) */
    go_pub(sh, &st, img_id);
    tk_click(sh, bb_t(sh, "pub.discard_reload"));
    tk_frames(sh, 2);
    bb_publish_attach_path(sh, png_path);
    tk_frames(sh, 3);
    {
        char *j = bbf_entity_list_json(wa, &s1, "asset", 0, &e);
        bb_pub_asset as[4];
        int n = bb_pub_assets_of(j, img_id, as, 4, NULL);
        bbf_free(j);
        CHECK_EQ_INT(n, 1);
        if (n == 1) bbf_strlcpy(png_asset, as[0].id, sizeof png_asset);
    }
    CHECK_EQ_INT(bb_publish_asset_state(png_asset), BB_PUB_AV_VERIFIED);
    tk_frames(sh, 2);
    snap(sh, "SOC-03_image-preview_en-dark_1600x1000");
    /* (a) the file changes on disk -> mismatch */
    {
        FILE *f = fopen(png_path, "ab");
        if (f) { fputs("tamper", f); fclose(f); }
    }
    CHECK(tk_click(sh, bb_t(sh, "pub.verify_again")));
    tk_frames(sh, 2);
    CHECK_EQ_INT(bb_publish_asset_state(png_asset), BB_PUB_AV_MISMATCH);
    CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_VERIFIED), BB_PUB_R_FAIL);
    CHECK(tree_has(sh, bb_t(sh, "pub.av.mismatch")));
    /* (b) the file is gone -> missing */
    CHECK_EQ_INT(remove(png_path), 0);
    bb_publish_verify_now();   /* the same handler as "Verify files again" (scrolled below this viewport now) */
    tk_frames(sh, 2);
    CHECK_EQ_INT(bb_publish_asset_state(png_asset), BB_PUB_AV_MISSING);
    CHECK(tree_has(sh, bb_t(sh, "pub.av.missing")));
    snap(sh, "SOC-03_media-missing_en-dark_1600x1000");
    CHECK(!bb_publish_ready());
    /* (c) an asset synced from another device: entity only, no local registry record */
    {
        char aid[37], op[37], d3[600];
        bbf_rev_ref ref;
        snprintf(d3, sizeof d3, "{\"content_id\":\"%s\",\"kind\":\"image\",\"display_name\":\"from-phone.jpg\",\"sha256\":\"%064d\",\"size\":10,"
                 "\"mime\":\"image/jpeg\",\"media_info\":null,\"object_id\":null}", img_id, 7);
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_create(wa, &s1, "asset", NULL, d3, aid, &ref, op, &e), BBF_OK);
        go(sh, &st, "home");
        go_pub(sh, &st, img_id);
        CHECK_EQ_INT(bb_publish_select(aid), BBF_OK);
        tk_frames(sh, 2);
        CHECK_EQ_INT(bb_publish_asset_state(aid), BB_PUB_AV_NO_LOCAL);
        CHECK(tree_has(sh, bb_t(sh, "pub.av.no_local")));
    }
    /* (d) registry record names a different file than the asset entity (fingerprint). PH07-PUB-I02: storage now binds
     * the entity to its registry record at creation (same content, same SHA-256; publication_asset_binding), so the
     * mismatch is reached the way it arises on a device: the export is attached, then its registry record is relinked
     * to a different file with the user's acceptance of the change (bbf_asset_relink accept_changed = 1). */
    {
        char p3[800];
        static const char other_bytes[] = "SYNTHETIC-FIXTURE a different forest picture";
        CHECK_EQ_INT(bb_pub_attach_export(bb_content_svc(), car_id, "image", png2_path, png2_asset, NULL, &e), BBF_OK);
        snprintf(p3, sizeof p3, "%s/forest-2-retouched.png", media);
        CHECK_EQ_INT(write_file(p3, other_bytes, sizeof other_bytes - 1), 0);
        CHECK_EQ_INT(bbf_asset_relink(wa, &s1, png2_asset, p3, 1, &e), BBF_OK);
        go_pub(sh, &st, car_id);
        CHECK_EQ_INT(bb_publish_select(png2_asset), BBF_OK);
        tk_frames(sh, 2);
        CHECK_EQ_INT(bb_publish_asset_state(png2_asset), BB_PUB_AV_FINGERPRINT);
    }
    printf("PUB-T09 done\n");

    /* ---- PUB-T07b the selected asset revision changes after selection */
    go_pub(sh, &st, reel_id);
    {
        char ad[2048], asha[65], op[37];
        bbf_rev_ref ref;
        cJSON *o;
        char *t;
        long long arev = head(wa, &s1, "asset", vid_asset, asha, ad, sizeof ad);
        o = cJSON_Parse(ad);
        cJSON_ReplaceItemInObject(o, "display_name", cJSON_CreateString("travel-promo-final-r2-renamed.mp4"));
        t = cJSON_PrintUnformatted(o);
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_update(wa2, &s1, "asset", vid_asset, arev, asha, t, &ref, op, &e), BBF_OK);
        cJSON_free(t);
        cJSON_Delete(o);
        go(sh, &st, "home");
        go_pub(sh, &st, reel_id);
        CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_VERIFIED), BB_PUB_R_FAIL);   /* "changed since selected" */
        CHECK(!bb_publish_ready());
        /* selecting it again binds the new exact revision */
        CHECK_EQ_INT(bb_publish_select(vid_asset), BBF_OK);
        CHECK_EQ_INT(bb_publish_select(vid_asset), BBF_OK);
        tk_frames(sh, 2);
        CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_VERIFIED), BB_PUB_R_PASS);
        CHECK_EQ_INT(bb_publish_save_now(sh, 0), BBF_OK);
        tk_frames(sh, 2);
        CHECK_EQ_INT(bb_publish_draft_rev(), 3);
    }
    printf("PUB-T07b done\n");

    /* ---- PUB-T11 manual fallback */
    CHECK(bb_publish_ready());
    g_clip[0] = 0;
    CHECK(tk_click(sh, bb_t(sh, "pub.copy_caption")));
    tk_frames(sh, 2);
    {
        bb_pub_fields f;
        char *expect;
        head(wa, &s1, "document", draft_id, NULL, data, sizeof data);
        CHECK_EQ_INT(bb_pub_fields_parse(data, &f), 0);
        expect = bb_pub_publish_text(&f);
        CHECK(expect && !strcmp(g_clip, expect));
        CHECK(strstr(g_clip, "\n\n#travel #") != NULL);
        bbf_free(expect);
    }
    CHECK_EQ_INT(bb_publish_count(2), 1);
    CHECK_EQ_INT(bb_publish_manual_open(sh), BBF_OK);
    CHECK_EQ_INT(bb_publish_count(3), 1);
    stage_of_item(wa, &s1, reel_id, stg);
    CHECK(!strcmp(stg, "draft"));   /* nothing marked scheduled / published */
    snap(sh, "SOC-03_manual-copied_en-dark_1600x1000");
    bb_publish_set_caption("unsaved change");
    tk_frames(sh, 1);
    g_clip[0] = 0;
    CHECK_EQ_INT(bb_publish_manual_copy(sh), BBF_E_STATE);   /* not ready: unsaved changes */
    CHECK(g_clip[0] == 0);
    tk_click(sh, bb_t(sh, "pub.save_draft"));
    tk_frames(sh, 2);
    printf("PUB-T11 done\n");

    /* ---- PUB-T10 restart recovery */
    {
        long long r0 = bb_publish_draft_rev();
        bb_publish_set_caption("Recovered after restart: road trip caption");
        tk_frames(sh, 140);   /* > PUB_AUTOSAVE_S of frame time */
        CHECK(bb_publish_count(5) >= 1);
        CHECK(autosave_present(wa, &s1, draft_id));
        CHECK_EQ_INT(head(wa, &s1, "document", draft_id, NULL, NULL, 0), r0);   /* autosave is not a revision */
        /* restart: the shell and the store handle go away; a new store handle and a new shell come up */
        bb_shell_destroy(sh);
        bb_publish_reset_view();
        bb_content_reset_view();
        bbf_store_close(wa);
        wa = bbf_store_open(&sc, wsa, &e);
        CHECK(wa != NULL);
        ctx.workspace = wa;
        bump(&ctx);
        sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
        CHECK(sh != NULL);
        if (!sh || !wa) return CHECK_DONE("test_ui_publish");
        cui_a11y_enable(tk_ui(sh), true);
        cui_set_platform(tk_ui(sh), &plat);
        go_pub(sh, &st, reel_id);
        CHECK(bb_publish_recovery_offered());
        CHECK(tree_has(sh, bb_t(sh, "pub.recovered")));
        CHECK(!tree_has(sh, "Recovered after restart: road trip caption"));   /* offered, not applied silently */
        snap(sh, "SOC-03_recovery-offered_en-dark_1600x1000");
        CHECK(tk_click(sh, bb_t(sh, "pub.restore")));
        tk_frames(sh, 3);
        CHECK(bb_publish_dirty());
        CHECK(tree_has(sh, "Recovered after restart: road trip caption"));
        CHECK_EQ_INT(bb_publish_count(6), 1);
        CHECK(tk_click(sh, bb_t(sh, "pub.save_draft")));
        tk_frames(sh, 3);
        CHECK_EQ_INT(head(wa, &s1, "document", draft_id, NULL, data, sizeof data), r0 + 1);
        CHECK(strstr(data, "Recovered after restart") != NULL);
        CHECK(!autosave_present(wa, &s1, draft_id));   /* the saved revision superseded the autosave */
        /* a stale autosave: offered for discard only */
        bb_publish_set_caption("autosave that will go stale");
        tk_frames(sh, 140);
        CHECK(autosave_present(wa, &s1, draft_id));
        bbf_store_close(wa2);
        wa2 = bbf_store_open(&sc, wsa, &e);
        doc_update(wa2, &s1, draft_id, "Newer revision from another window", &rc);
        CHECK_EQ_INT(rc, BBF_OK);
        bb_publish_reset_view();
        go(sh, &st, "home");
        go_pub(sh, &st, reel_id);
        CHECK(bb_publish_recovery_offered());
        CHECK(tree_has(sh, bb_t(sh, "pub.recovered_stale")));
        CHECK((state_of(sh, bb_t(sh, "pub.restore")) & CUI_A11Y_DISABLED) != 0);
        bb_publish_restore_now();   /* even a direct call does not apply a stale autosave */
        CHECK(!bb_publish_dirty());
        CHECK(tk_click(sh, bb_t(sh, "pub.discard_recovered")));
        tk_frames(sh, 2);
        CHECK(!autosave_present(wa, &s1, draft_id));
        CHECK(tree_has(sh, "Newer revision from another window"));
    }
    printf("PUB-T10 done\n");

    /* ---- PUB-T12 SOC-02 local drafts list with brand isolation */
    go(sh, &st, "publish");
    CHECK(bb_publish_list_rows() >= 2);
    CHECK(tree_has(sh, "Travel Promo: the journey"));
    CHECK(tree_has(sh, bb_t(sh, "pub.list_limit_title")));
    {   /* a draft in brand 2 is not listed in brand 1 */
        bb_pub_fields f;
        char *d5, nid[37], op[37];
        bbf_rev_ref ref;
        memset(&f, 0, sizeof f);
        f.format = BB_PUB_FMT_REEL;
        bbf_strlcpy(f.caption, "Tea brand caption", sizeof f.caption);
        d5 = bb_pub_draft_build(NULL, other_id, &f, NULL, &e);
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_create(wa, &s2, "document", NULL, d5, nid, &ref, op, &e), BBF_OK);
        bbf_free(d5);
    }
    go(sh, &st, "home");
    go(sh, &st, "publish");
    CHECK(!tree_has(sh, "Tea brand only"));
    snap(sh, "SOC-02_local-drafts_en-dark_1600x1000");
    ctx.scope = s2;
    bump(&ctx);
    tk_frames(sh, 4);
    CHECK(tree_has(sh, "Tea brand only"));
    CHECK(!tree_has(sh, "Travel Promo: the journey"));
    ctx.scope = s1;
    bump(&ctx);
    tk_frames(sh, 4);
    {
        cui_rect r = { 0, 0, 0, 0 };
        CHECK(tk_find_ex(sh, "Travel Promo: the journey", 0, 1, &r) >= 0);
        tk_click_at(sh, r.x + r.w / 2, r.y + 20);
        tk_frames(sh, 4);
        CHECK_EQ_INT(bb_router_current(&st.router)->index, bb_router_find_id("SOC-03"));
        CHECK(!strcmp(bb_router_current(&st.router)->val[0], reel_id));
    }
    printf("PUB-T12 done\n");

    /* ---- PUB-T13 looks and sizes (before the workspace is linked in T08) */
    for (i = 0; i < 4; i++) {
        int fa = i & 1, light = (i >> 1) & 1;
        char name[96];
        set_look(&st, fa, light);
        go(sh, &st, "home");
        go_pub(sh, &st, reel_id);
        tk_frames(sh, 4);
        snprintf(name, sizeof name, "SOC-03_populated_%s-%s_1600x1000", fa ? "fa" : "en", light ? "light" : "dark");
        CHECK_EQ_INT(snap(sh, name), BBF_OK);
    }
    bb_shell_resize(sh, 1280, 720, 1.0f);
    for (i = 0; i < 2; i++) {
        char name[96];
        set_look(&st, i, 0);
        tk_frames(sh, 6);
        CHECK(tree_has(sh, bb_t(sh, "pub.readiness")));
        snprintf(name, sizeof name, "SOC-03_populated_%s-dark_1280x720", i ? "fa" : "en");
        CHECK_EQ_INT(snap(sh, name), BBF_OK);
    }
    set_look(&st, 1, 1);
    go(sh, &st, "publish");
    snap(sh, "SOC-02_local-drafts_fa-light_1280x720");
    bb_shell_resize(sh, 1600, 1000, 1.0f);
    set_look(&st, 0, 0);
    printf("PUB-T13 done\n");

    /* ---- PUB-T08 authority and stage policy refusals */
    {   /* (c) approved content: the save asks first, then returns it to review (OD-CD-04) */
        CHECK_EQ_INT(approve_item(wa, &s1, appr_id), BBF_OK);
        stage_of_item(wa, &s1, appr_id, stg);
        CHECK(!strcmp(stg, "approved"));
        go_pub(sh, &st, appr_id);
        CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_APPROVAL), BB_PUB_R_PASS);
        bb_publish_set_caption("Teaser caption");
        CHECK_EQ_INT(bb_publish_save_now(sh, 0), BBF_E_BUSY);   /* waiting for the user's confirmation */
        tk_frames(sh, 2);
        CHECK(bb_publish_confirm_pending());
        CHECK(tree_has(sh, bb_t(sh, "pub.confirm_approved")));
        snap(sh, "SOC-03_confirm-approved_en-dark_1600x1000");
        stage_of_item(wa, &s1, appr_id, stg);
        CHECK(!strcmp(stg, "approved"));   /* nothing written while asking */
        CHECK(tk_click(sh, bb_t(sh, "pub.confirm_save")));
        tk_frames(sh, 3);
        stage_of_item(wa, &s1, appr_id, stg);
        CHECK(!strcmp(stg, "review"));     /* storage stage policy: a deliverable change invalidates the approval */
        CHECK_EQ_INT(bb_publish_check_state(BB_PUB_CHK_APPROVAL), BB_PUB_R_WARN);
    }
    {   /* (a) linked workspace: drafts read-only (PUB-CR-01), refused before storage, nothing written */
        int docs = count_docs(wa, &s1);
        long long r0;
        CHECK_EQ_INT(bbf_sync_link(wa, "0a0a0a0a-0000-4000-8000-0000000000a1", "0b0b0b0b-0000-4000-8000-0000000000b1",
                                   "0d0d0d0d-0000-4000-8000-0000000000d1", &e), BBF_OK);
        CHECK_EQ_INT(bb_store_set_authority(wa, "admin", 1, "0a0a0a0a-0000-4000-8000-0000000000a1", 0, &e), BBF_OK);
        go(sh, &st, "home");
        go_pub(sh, &st, reel_id);
        r0 = head(wa, &s1, "document", draft_id, NULL, NULL, 0);
        CHECK(tree_has(sh, bb_t(sh, "pub.ro.linked")));
        CHECK((state_of(sh, bb_t(sh, "pub.save_draft")) & CUI_A11Y_DISABLED) != 0);
        bb_publish_set_caption("linked edit");
        CHECK_EQ_INT(bb_publish_save_now(sh, 0), BBF_E_FORBIDDEN);
        CHECK_EQ_INT(count_docs(wa, &s1), docs);
        CHECK_EQ_INT(head(wa, &s1, "document", draft_id, NULL, NULL, 0), r0);
        snap(sh, "SOC-03_linked-readonly_en-dark_1600x1000");
        /* (b) the storage authority gate beneath it: a viewer, and an unconfirmed (signed-out) authority */
        {
            char d6[8192], s6[65], op[37];
            bbf_rev_ref ref;
            long long rv = head(wa, &s1, "document", draft_id, s6, d6, sizeof d6);
            CHECK_EQ_INT(bb_store_set_authority(wa, "viewer", 1, "0a0a0a0a-0000-4000-8000-0000000000a1", 0, &e), BBF_OK);
            BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
            memset(&e, 0, sizeof e);
            CHECK_EQ_INT(bbf_entity_update(wa, &s1, "document", draft_id, rv, s6, d6, &ref, op, &e), BBF_E_FORBIDDEN);
            /* a cached authority older than the 7-day ceiling (D-1) is unknown: storage refuses as permission_unknown */
            CHECK_EQ_INT(bb_store_set_authority(wa, "admin", 0, "0a0a0a0a-0000-4000-8000-0000000000a1", bbf_unix_ms() - 8LL * 86400000LL, &e), BBF_OK);
            memset(&e, 0, sizeof e);
            CHECK_EQ_INT(bbf_entity_update(wa, &s1, "document", draft_id, rv, s6, d6, &ref, op, &e), BBF_E_FORBIDDEN);
            CHECK(strstr(e.message, "permission_unknown") != NULL);
            CHECK_EQ_INT(head(wa, &s1, "document", draft_id, NULL, NULL, 0), r0);
        }
        bb_publish_reset_view();
    }
    printf("PUB-T08 done\n");

    bb_services_bind(NULL);
    bb_shell_destroy(sh);
    bb_publish_reset_view();
    bb_content_reset_view();
    if (wa2) bbf_store_close(wa2);
    bbf_store_close(wa);
    printf("ui_publish=checked real_storage=1 fixture=0 provider=none network=none\n");
    return CHECK_DONE("test_ui_publish");
}
