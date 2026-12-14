/* PH04-DISC-I01 Discovery research workspace acceptance (owner: B-UI). Headless native shell on the REAL C storage
 * (SQLite WAL store, schema step 10, PROPOSED bbf_storage_research.h) bound through bbf_ui_context exactly as the
 * composition root binds it: no fixture, no mock, no provider. Setup writes a user could not make on these pages (a
 * concurrent edit from a second store handle) go through the same public storage API and are labelled "setup".
 *
 *  DT-01 model: source document (user-entered metrics with Persian digits, tags, basis), canonical identity, search
 *        folding (Arabic yeh / kaf, ZWNJ, case), finding / session documents, missing values refused
 *  DT-02 no context / no workspace: honest unavailable state; the G01 notice is still stated
 *  DT-03 loading, empty states; live research modes and live sources are disabled with the G01 reason (UIA state)
 *  DT-04 create / reopen / archive sessions; add references (page action); findings by topic and content intent
 *  DT-05 source identity: the same page under another spelling is refused with the existing reference; other brand ok
 *  DT-06 workspace and brand isolation: another brand / workspace sees none of it; a foreign reference id is "not found"
 *  DT-07 exact-base conflict: a second handle edits first; the page's save and delete are refused, nothing overwritten
 *  DT-08 missing data: a cited reference deleted later is shown as deleted; unknown metrics are "—", never 0
 *  DT-09 planning handoff: prepare -> apply to the content item's brief (exact base), existing text kept, stale brief
 *        refused, http links and deleted citations not added
 *  DT-10 restart recovery: close the store, reopen a new handle, the pages show the same records
 *  DT-11 captures: DISC-01 / 02 / 03 EN/FA x dark/light at 1600x1000, 1280x800 and 1280x720 (real storage) */
#include "bb_ui_testkit.h"
#include "bb_content.h"
#include "bb_discovery.h"
#include "bb_shell_discovery.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_storage_research.h"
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

#define FA_SESSION "\xd9\xbe\xdb\x8c\xd8\xa7\xd8\xaf\xd9\x87\xe2\x80\x8c\xd8\xb1\xd9\x88\xdb\x8c \xd8\xac\xd9\x86\xda\xaf\xd9\x84 \xd9\x87\xdb\x8c\xd8\xb1\xda\xa9\xd8\xa7\xd9\x86\xdb\x8c"   /* پیاده‌روی جنگل هیرکانی */
#define FA_REF "\xd8\xb3\xd9\x87 \xd8\xaf\xd9\x82\xdb\x8c\xd9\x82\xd9\x87 \xd8\xb3\xda\xa9\xd9\x88\xd8\xaa \xd8\xaf\xd8\xb1 \xd8\xac\xd9\x86\xda\xaf\xd9\x84"   /* سه دقیقه سکوت در جنگل */

static int snap(bb_shell *sh, const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/DISC_%s.png", BB_UI_EVIDENCE, name);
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
    CHECK_EQ_INT(bb_router_navigate_path(&st->router, path, &e), BBF_OK);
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
static unsigned state_of(bb_shell *sh, const char *name) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i = tk_find(sh, name, NULL);
    return i >= 0 ? t->nodes[i].state : 0xFFFFFFFFu;
}
/* a control exposed to UI Automation as disabled under this name (any node of that name) */
static int disabled_named(bb_shell *sh, const char *name) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].name && !strcmp(t->nodes[i].name, name) && (t->nodes[i].state & CUI_A11Y_DISABLED)) return 1;
    return 0;
}
static void bump(bbf_ui_context *ctx) { ctx->generation++; }
static long long research_head(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, char sha[65], char *data, size_t cap) {
    bbf_error e;
    char *j = bbf_research_get_json(s, sc, kind, id, &e);
    cJSON *o = j ? cJSON_Parse(j) : NULL;
    long long rev = -1;
    if (o) {
        cJSON *r = cJSON_GetObjectItem(o, "rev"), *h = cJSON_GetObjectItem(o, "sha256"), *d = cJSON_GetObjectItem(o, "data");
        rev = cJSON_IsNumber(r) ? (long long)r->valuedouble : -1;
        if (cJSON_IsString(cJSON_GetObjectItem(o, "deleted_at"))) rev = -2;
        if (sha) bbf_strlcpy(sha, cJSON_IsString(h) ? h->valuestring : "", 65);
        if (data && cJSON_IsObject(d)) { char *t = cJSON_PrintUnformatted(d); bbf_strlcpy(data, t ? t : "", cap); cJSON_free(t); }
    }
    cJSON_Delete(o);
    bbf_free(j);
    return rev;
}

static void dt01_model(void) {
    bbf_error e;
    bb_rs_source_in in;
    char *d;
    memset(&in, 0, sizeof in);
    /* user-entered metrics: Persian digits and thousands separators; tags; basis user_provided */
    in.url = "  https://www.instagram.com/reel/ABC123/?igsh=x  ";
    in.label = FA_REF;
    in.author = "@jangal.gard";
    in.views = "\xdb\xb1\xdb\xb8\xdb\xb2\xd9\xac\xdb\xb4\xdb\xb0\xdb\xb0";   /* ۱۸۲٬۴۰۰ */
    in.likes = "";
    in.tags = "#hook silence #hook";
    in.media = BB_RS_MEDIA_REEL;
    d = bb_rs_source_new(&in, "2026-12-06", &e);
    CHECK(d && strstr(d, "\"views\":182400") && strstr(d, "\"likes\":null") && strstr(d, "\"metrics_basis\":\"user_entered\"")
          && strstr(d, "\"basis\":\"user_provided\"") && strstr(d, "\"tags\":[\"hook\",\"silence\"]") && strstr(d, "\"observed_on\":\"2026-12-06\"")
          && strstr(d, "\"url\":\"https://www.instagram.com/reel/ABC123/?igsh=x\"") && strstr(d, "\"availability\":\"not_checked\""));
    bbf_free(d);
    in.views = "12k";   /* not a whole number: refused, never guessed */
    CHECK(bb_rs_source_new(&in, "2026-12-06", &e) == NULL && e.code == BBF_E_ARG);
    in.views = "";
    d = bb_rs_source_new(&in, "2026-12-06", &e);   /* no metric: no metrics member, no basis, no observed date */
    CHECK(d && !strstr(d, "metrics") && !strstr(d, "observed_on"));
    bbf_free(d);
    in.url = "ftp://x";
    CHECK(bb_rs_source_new(&in, NULL, &e) == NULL && e.code == BBF_E_ARG);
    in.url = "https://example.com/a";
    in.label = "   ";
    CHECK(bb_rs_source_new(&in, NULL, &e) == NULL && e.code == BBF_E_ARG);
    CHECK(bb_rs_finding_data(NULL, "not-a-session", "t", BB_RS_INTENT_HOOK, "x", 0, NULL, 0, &e) == NULL);
    CHECK(bb_rs_finding_data(NULL, "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b", "t", BB_RS_INTENT_HOOK, "  ", 0, NULL, 0, &e) == NULL);
    d = bb_rs_session_data(NULL, "S", "", 0, NULL, NULL, NULL, &e);
    CHECK(d && !strcmp(d, "{\"title\":\"S\",\"status\":\"open\"}"));
    bbf_free(d);
    CHECK(bb_rs_intent_of("cta") == BB_RS_INTENT_CTA && bb_rs_intent_of("trend") == BB_RS_INTENT_OTHER);
    {   /* local search folding */
        bb_rs_source s;
        memset(&s, 0, sizeof s);
        bbf_strlcpy(s.label, "\xda\xa9\xd8\xa7\xd9\x81\xd9\x87 \xdb\x8c\xd9\x84\xd8\xaf\xd8\xa7", sizeof s.label);   /* کافه یلدا */
        bbf_strlcpy(s.tags, "#Hook", sizeof s.tags);
        s.note = (char *)"";
        CHECK(bb_rs_source_matches(&s, "\xd9\x83\xd8\xa7\xd9\x81\xd9\x87"));            /* كافه (Arabic kaf) */
        CHECK(bb_rs_source_matches(&s, "\xd9\x8a\xd9\x84\xd8\xaf\xd8\xa7"));            /* يلدا (Arabic yeh) */
        CHECK(bb_rs_source_matches(&s, "#hook") && bb_rs_source_matches(&s, ""));
        CHECK(!bb_rs_source_matches(&s, "tehran"));
    }
    printf("DT-01 done\n");
}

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
    char root[600], wsa[37], wsb[37], a1[37], a2[37], b1[37], path[200];
    char sess[37] = "", sess2[37] = "", r_silence[37] = "", r_bazaar[37] = "", r_http[37] = "", r_desert[37] = "", f1[37] = "", f2[37] = "", f3[37] = "";
    char content[37] = "", sha[65], data[8192];
    int ns, nr, nf, fa, light;
    long long rev;

    setvbuf(stdout, NULL, _IONBF, 0);
    MKDIR(BB_UI_EVIDENCE);
    bbf_platform_init(NULL);
    dt01_model();
    snprintf(root, sizeof root, "%s/ui-discovery-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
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
    if (!sh) return CHECK_DONE("test_ui_discovery");
    cui_a11y_enable(tk_ui(sh), true);

    /* ---- DT-02 unbound / no workspace */
    bb_services_bind(NULL);
    go(sh, &st, "discovery");
    CHECK(!bb_content_svc()->available);
    CHECK(tree_has(sh, bb_t(sh, "cnt.not_connected")));
    bb_services_bind(&ctx);
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "cnt.no_workspace")) && tree_has(sh, bb_t(sh, "disc.g01_title")));
    snap(sh, "DISC-01_no-workspace_en-dark_1600x1000");
    printf("DT-02 done\n");

    /* ---- real stores: workspace A (brands A1, A2), workspace B (brand B1) */
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Kooch Travel Studio", wsa, &e), BBF_OK);
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Studio Beta", wsb, &e), BBF_OK);
    wa = bbf_store_open(&sc, wsa, &e);
    wb = bbf_store_open(&sc, wsb, &e);
    CHECK(wa != NULL && wb != NULL);
    if (!wa || !wb) return CHECK_DONE("test_ui_discovery");
    CHECK_EQ_INT(bbf_store_schema_version(wa), BBF_STORAGE_SCHEMA_RESEARCH);
    CHECK_EQ_INT(bbf_brand_create(wa, "Kooch Travel", "fa", a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(wa, "Alpha Tea", "en", a2, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(wb, "Beta Travel", "fa", b1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a1, &s_a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a2, &s_a2, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wb, b1, &s_b1, &e), BBF_OK);
    ctx.workspace = wa;
    ctx.scope = s_a1;
    bump(&ctx);

    /* ---- DT-03 loading, empty, unavailable live research */
    {
        int before = bb_disc_t_loading();
        bbf_error ne;
        bb_router_navigate_path(&st.router, "discovery", &ne);
        tk_frames(sh, 1);
        CHECK(bb_disc_t_loading() == before + 1 && tree_has(sh, bb_t(sh, "disc.loading")));
        tk_frames(sh, 5);
    }
    CHECK(bb_disc_t_counts(&ns, &nr, &nf) == 0 && ns == 0 && nr == 0 && nf == 0);
    CHECK(tree_has(sh, bb_t(sh, "disc.empty")) && tree_has(sh, bb_t(sh, "disc.g01_title")));
    CHECK(state_of(sh, bb_t(sh, "disc.mode.hashtag")) != 0xFFFFFFFFu);
    CHECK(disabled_named(sh, bb_t(sh, "disc.mode.topic")) && disabled_named(sh, bb_t(sh, "disc.mode.hashtag")));
    CHECK(disabled_named(sh, bb_t(sh, "disc.mode.watchlist")) && disabled_named(sh, bb_t(sh, "disc.mode.web")));
    CHECK(disabled_named(sh, bb_t(sh, "disc.src.public_reels")) && disabled_named(sh, bb_t(sh, "disc.src.watchlist")));
    CHECK(disabled_named(sh, bb_t(sh, "disc.src.my_posts")) && disabled_named(sh, bb_t(sh, "disc.src.web")));
    snap(sh, "DISC-01_empty_en-dark_1600x1000");
    go(sh, &st, "discovery/saved");
    CHECK(tree_has(sh, bb_t(sh, "disc.lib_empty")) && tree_has(sh, bb_t(sh, "disc.nothing_scraped")));
    printf("DT-03 done\n");

    /* ---- DT-04 sessions, references, findings */
    go(sh, &st, "discovery");
    CHECK_EQ_INT(bb_disc_t_create_session(sh, FA_SESSION, "\xd8\xb3\xda\xa9\xd9\x88\xd8\xaa \xd8\xac\xd9\x86\xda\xaf\xd9\x84", sess), BBF_OK);
    CHECK_EQ_INT(bb_disc_t_create_session(sh, "Yalda bazaar stories", "Yalda", sess2), BBF_OK);
    CHECK_EQ_INT(bb_disc_t_create_session(sh, "   ", NULL, NULL), BBF_E_ARG);   /* missing title: refused, nothing written */
    CHECK(bb_disc_t_select_session(sess) == 0);
    {
        bb_rs_source_in in;
        memset(&in, 0, sizeof in);
        in.url = "https://www.instagram.com/reel/ABC123/?igsh=xyz";
        in.label = FA_REF;
        in.author = "@jangal.gard";
        in.note = "Silence as the hook. Try it on our Hyrcanian route.";
        in.views = "182400";
        in.likes = "9410";
        in.tags = "#hook #silence";
        in.media = BB_RS_MEDIA_REEL;
        CHECK_EQ_INT(bb_disc_t_add_source(sh, &in, sess, r_silence), BBF_OK);
        memset(&in, 0, sizeof in);
        in.url = "https://example-news.ir/yalda/bazaars";
        in.label = "How Tehran's bazaars plan for Yalda";
        in.author = "example-news.ir";
        in.note = "Repurpose as a carousel; cite the article.";
        in.tags = "#Yalda";
        in.media = BB_RS_MEDIA_ARTICLE;
        CHECK_EQ_INT(bb_disc_t_add_source(sh, &in, sess2, r_bazaar), BBF_OK);
        memset(&in, 0, sizeof in);
        in.url = "http://old-blog.example.org/desert-night";
        in.label = "Old blog: first night in the desert";
        in.media = BB_RS_MEDIA_ARTICLE;
        CHECK_EQ_INT(bb_disc_t_add_source(sh, &in, sess, r_http), BBF_OK);
        memset(&in, 0, sizeof in);
        in.url = "https://www.instagram.com/reel/KAVIR9/";
        in.label = "\xd8\xa7\xd9\x88\xd9\x84\xdb\x8c\xd9\x86 \xd8\xb4\xd8\xa8 \xda\xa9\xd9\x88\xdb\x8c\xd8\xb1";   /* اولین شب کویر */
        in.author = "@kavir.nights";
        in.likes = "3800";
        in.tags = "#list";
        in.media = BB_RS_MEDIA_REEL;
        CHECK_EQ_INT(bb_disc_t_add_source(sh, &in, sess, r_desert), BBF_OK);
        /* DT-05 source identity: same reel, other spelling -> refused with the existing reference */
        memset(&in, 0, sizeof in);
        in.url = "http://instagram.com/reel/ABC123#comments";
        in.label = "dup";
        CHECK_EQ_INT(bb_disc_t_add_source(sh, &in, NULL, NULL), BBF_E_CONFLICT);
        CHECK(!strcmp(bb_disc_t_duplicate_of(), r_silence) && !strcmp(bb_disc_t_message(), bb_t(sh, "disc.duplicate")));
    }
    CHECK(bb_disc_t_select_session(sess) == 0);
    CHECK_EQ_INT(bb_disc_t_add_finding(sh, "Opening", BB_RS_INTENT_HOOK, "Opens with on-screen text and no speech for 3 s.", 1, r_silence, f1), BBF_OK);
    CHECK_EQ_INT(bb_disc_t_add_finding(sh, "Opening", BB_RS_INTENT_OBSERVATION, "Ambient forest sound carries the first 20 s.", 0, r_silence, f2), BBF_OK);
    CHECK_EQ_INT(bb_disc_t_add_finding(sh, "Ending", BB_RS_INTENT_CTA, "Save for a stressful day; DM \"tour\".", 1, r_desert, f3), BBF_OK);
    CHECK_EQ_INT(bb_disc_t_add_finding(sh, "", BB_RS_INTENT_FACT, "x", 1, NULL, NULL), BBF_E_ARG);   /* missing topic */
    CHECK_EQ_INT(bb_disc_t_finding_ready(sh, f2, 1), BBF_OK);
    CHECK(bb_disc_t_counts(&ns, &nr, &nf) == 0 && ns == 2 && nr == 4 && nf == 3);
    tk_frames(sh, 4);
    CHECK(tree_has(sh, "Opening") && tree_has(sh, bb_t(sh, "disc.intent.hook")) && tree_has(sh, bb_t(sh, "disc.intent.cta")));
    bb_disc_t_query("\xd8\xb3\xda\xa9\xd9\x88\xd8\xaa");   /* سکوت */
    CHECK_EQ_INT(bb_disc_t_results(), 1);
    bb_disc_t_query("#yalda");
    CHECK_EQ_INT(bb_disc_t_results(), 1);
    bb_disc_t_query("");
    /* archive / reopen */
    CHECK(bb_disc_t_select_session(sess2) == 0);
    CHECK_EQ_INT(bb_disc_t_save_session(sh, NULL, NULL, NULL, 1), BBF_OK);
    CHECK_EQ_INT(bb_disc_t_save_session(sh, NULL, NULL, NULL, 0), BBF_OK);   /* rev 2 was the reference added with it */
    CHECK(research_head(wa, &s_a1, "research_session", sess2, sha, data, sizeof data) == 4 && strstr(data, "\"status\":\"open\""));
    CHECK(bb_disc_t_select_session(sess) == 0);
    printf("DT-04/05 done\n");

    /* ---- DT-06 isolation */
    ctx.scope = s_a2;   /* another brand of the same workspace */
    bump(&ctx);
    go(sh, &st, "discovery/saved");
    CHECK(bb_disc_t_counts(&ns, &nr, &nf) == 0 && ns == 0 && nr == 0 && nf == 0);
    snprintf(path, sizeof path, "discovery/ref/%s", r_silence);
    go(sh, &st, path);
    CHECK(tree_has(sh, bb_t(sh, "disc.ref_missing")));
    {   /* storage refuses brand A2 writing on A1's reference (FORBIDDEN) */
        bbf_rev_ref out;
        BBF_STRUCT_INIT_HEADER(out, bbf_rev_ref, 1);
        CHECK(research_head(wa, &s_a1, "research_source", r_silence, sha, data, sizeof data) == 1);
        CHECK_EQ_INT(bbf_research_update(wa, &s_a2, "research_source", r_silence, 1, sha, data, &out, &e), BBF_E_FORBIDDEN);
    }
    ctx.workspace = wb;   /* another workspace */
    ctx.scope = s_b1;
    bump(&ctx);
    go(sh, &st, "discovery");
    CHECK(bb_disc_t_counts(&ns, &nr, &nf) == 0 && ns == 0 && nr == 0 && nf == 0);
    go(sh, &st, path);
    CHECK(tree_has(sh, bb_t(sh, "disc.ref_missing")));
    ctx.workspace = wa;
    ctx.scope = s_a1;
    bump(&ctx);
    go(sh, &st, "discovery");
    CHECK(bb_disc_t_counts(&ns, &nr, &nf) == 0 && ns == 2 && nr == 4 && nf == 3);
    printf("DT-06 done\n");

    /* ---- DT-07 exact-base conflict: setup edit from a second handle, then the page's save / delete */
    wa2 = bbf_store_open(&sc, wsa, &e);
    CHECK(wa2 != NULL);
    if (wa2) {
        bbf_rev_ref out;
        char before[8192];
        BBF_STRUCT_INIT_HEADER(out, bbf_rev_ref, 1);
        CHECK(bb_disc_t_select_session(sess) == 0);
        rev = research_head(wa2, &s_a1, "research_session", sess, sha, data, sizeof data);
        CHECK(rev >= 1);
        {   /* setup: rename from the second handle (another window of this device) */
            cJSON *d = cJSON_Parse(data);
            char *t;
            cJSON_ReplaceItemInObject(d, "title", cJSON_CreateString("Renamed in another window"));
            t = cJSON_PrintUnformatted(d);
            CHECK_EQ_INT(bbf_research_update(wa2, &s_a1, "research_session", sess, rev, sha, t, &out, &e), BBF_OK);
            cJSON_free(t);
            cJSON_Delete(d);
        }
        research_head(wa2, &s_a1, "research_session", sess, sha, before, sizeof before);
        CHECK_EQ_INT(bb_disc_t_save_session(sh, "My title from the stale page", NULL, NULL, -1), BBF_E_CONFLICT);
        CHECK(!strcmp(bb_disc_t_message(), bb_t(sh, "disc.stale")));
        CHECK(research_head(wa2, &s_a1, "research_session", sess, sha, data, sizeof data) == rev + 1 && !strcmp(data, before));
        /* the page re-read the head: the next save is based on it and succeeds */
        CHECK_EQ_INT(bb_disc_t_save_session(sh, FA_SESSION, NULL, NULL, -1), BBF_OK);
        /* a stale delete of a reference */
        rev = research_head(wa2, &s_a1, "research_source", r_desert, sha, data, sizeof data);
        {
            cJSON *d = cJSON_Parse(data);
            char *t;
            cJSON_ReplaceItemInObject(d, "label", cJSON_CreateString("First desert night (edited elsewhere)"));
            t = cJSON_PrintUnformatted(d);
            CHECK_EQ_INT(bbf_research_update(wa2, &s_a1, "research_source", r_desert, rev, sha, t, &out, &e), BBF_OK);
            cJSON_free(t);
            cJSON_Delete(d);
        }
        CHECK_EQ_INT(bb_disc_t_delete_source(sh, r_desert), BBF_E_CONFLICT);
        CHECK(research_head(wa2, &s_a1, "research_source", r_desert, NULL, NULL, 0) == rev + 1);   /* not deleted */
    }
    printf("DT-07 done\n");

    /* ---- DT-09 planning handoff (and DT-08 missing data on the way) */
    CHECK_EQ_INT(bb_content_create(bb_content_svc(), "Travel promo: forest silence", content, &e), BBF_OK);
    go(sh, &st, "discovery");
    CHECK(bb_disc_t_select_session(sess) == 0);
    {
        bb_rs_handoff_report rep;
        CHECK_EQ_INT(bb_disc_t_prepare_handoff(sh, &rep), BBF_E_STATE);   /* no planning target yet */
        CHECK_EQ_INT(bb_disc_t_save_session(sh, NULL, NULL, content, -1), BBF_OK);
        CHECK_EQ_INT(bb_disc_t_prepare_handoff(sh, &rep), BBF_OK);
        CHECK(rep.ready_findings == 3 && rep.filled == 2 /* topic + hook */ + 1 /* cta */ && rep.refs_added == 2 && rep.refs_skipped_http == 1);
        tk_frames(sh, 3);
        CHECK(tree_has(sh, bb_t(sh, "disc.apply_brief")));
        snap(sh, "DISC-01_handoff-preview_en-dark_1600x1000");
        CHECK_EQ_INT(bb_disc_t_apply_handoff(sh), BBF_OK);
        {
            char *j = bb_brief_list_json(bb_content_svc(), &e);
            bb_brief *b = (bb_brief *)malloc(sizeof *b);
            CHECK(b && bb_brief_find(j, content, b) == 0 && b->present && b->live_count == 1);
            if (b && b->present) {
                CHECK(strstr(b->data_json, "\"hook\":\"Opens with on-screen text") != NULL);
                CHECK(strstr(b->data_json, "\"cta\":\"Save for a stressful day") != NULL);
                CHECK(strstr(b->data_json, "https://www.instagram.com/reel/ABC123/?igsh=xyz") != NULL);
                CHECK(strstr(b->data_json, "old-blog.example.org") == NULL);   /* http: not added */
                CHECK(b->refs == 2);
            }
            /* setup: the user writes their own hook in Content detail (second handle) -> the earlier preview is stale */
            CHECK_EQ_INT(bb_disc_t_prepare_handoff(sh, &rep), BBF_OK);
            CHECK(rep.filled == 0 && rep.kept == 3 && rep.refs_present >= 2 && rep.refs_added == 0);
            if (b && b->present && wa2) {
                bbf_rev_ref out;
                char *nd;
                cJSON *d = cJSON_Parse(b->data_json);
                BBF_STRUCT_INIT_HEADER(out, bbf_rev_ref, 1);
                cJSON_ReplaceItemInObject(d, "hook", cJSON_CreateString("My own hook, written by hand"));
                nd = cJSON_PrintUnformatted(d);
                CHECK_EQ_INT(bbf_entity_update(wa2, &s_a1, "brief", b->id, b->rev, b->sha256, nd, &out, NULL, &e), BBF_OK);
                cJSON_free(nd);
                cJSON_Delete(d);
            }
            CHECK_EQ_INT(bb_disc_t_apply_handoff(sh), BBF_E_CONFLICT);
            CHECK(!strcmp(bb_disc_t_message(), bb_t(sh, "disc.handoff_stale")));
            bbf_free(j);
            if (b) bb_brief_free(b);
            free(b);
            j = bb_brief_list_json(bb_content_svc(), &e);
            b = (bb_brief *)malloc(sizeof *b);
            CHECK(b && bb_brief_find(j, content, b) == 0 && strstr(b->data_json, "My own hook, written by hand"));
            if (b) bb_brief_free(b);
            free(b);
            bbf_free(j);
        }
        /* DT-08: delete a cited reference; the finding shows it as deleted; the handoff reports it, never adds it */
        CHECK_EQ_INT(bb_disc_t_delete_source(sh, r_silence), BBF_OK);
        tk_frames(sh, 3);
        CHECK(tree_has(sh, bb_t(sh, "disc.cited_removed")) && tree_has(sh, bb_t(sh, "disc.session_ref_removed")));
        CHECK_EQ_INT(bb_disc_t_prepare_handoff(sh, &rep), BBF_OK);
        CHECK(rep.refs_skipped_missing >= 1);
        snprintf(path, sizeof path, "discovery/ref/%s", r_silence);
        go(sh, &st, path);
        CHECK(tree_has(sh, bb_t(sh, "disc.ref_deleted_body")));
        snprintf(path, sizeof path, "discovery/ref/%s", r_bazaar);
        go(sh, &st, path);
        CHECK(tree_has(sh, bb_t(sh, "disc.not_provided")) && tree_has(sh, bb_t(sh, "disc.outlier_unavailable"))
              && tree_has(sh, bb_t(sh, "disc.analysis_unavailable")));
        CHECK_EQ_INT(bb_disc_t_edit_source(sh, r_bazaar, BB_RS_AVAIL_UNREACHABLE, 1, "Link stopped opening on 2 Dec."), BBF_OK);
        CHECK(research_head(wa, &s_a1, "research_source", r_bazaar, NULL, data, sizeof data) == 2 && strstr(data, "user_reported_unreachable")
              && strstr(data, "user_verified") && strstr(data, "\"checked_on\":\""));
    }
    printf("DT-08/09 done\n");

    /* ---- DT-10 restart recovery: a new store handle, the same records */
    {
        int s0, r0, f0;
        bb_disc_t_counts(&s0, &r0, &f0);
        bbf_store_close(wa);
        ctx.workspace = NULL;
        bump(&ctx);
        tk_frames(sh, 3);
        wa = bbf_store_open(&sc, wsa, &e);
        CHECK(wa != NULL);
        if (!wa) return CHECK_DONE("test_ui_discovery");
        CHECK_EQ_INT(bbf_scope_for(wa, a1, &s_a1, &e), BBF_OK);
        ctx.workspace = wa;
        ctx.scope = s_a1;
        bump(&ctx);
        bb_disc_t_reset();
        go(sh, &st, "discovery");
        CHECK(bb_disc_t_counts(&ns, &nr, &nf) == 0 && ns == s0 && nr == r0 && nf == f0 && ns == 2 && nr == 3);
        CHECK(research_head(wa, &s_a1, "research_session", sess, NULL, data, sizeof data) >= 1 && strstr(data, content));
        CHECK(bb_disc_t_select_session(sess) == 0);
    }
    printf("DT-10 done\n");

    /* ---- DT-11 captures on the real storage */
    tk_frames(sh, 3);
    for (fa = 0; fa < 2; fa++)
        for (light = 0; light < 2; light++) {
            char nm[120];
            const char *look = fa ? (light ? "fa-light" : "fa-dark") : (light ? "en-light" : "en-dark");
            set_look(&st, fa, light);
            CHECK(bb_disc_t_select_session(sess) == 0);
            go(sh, &st, "discovery");
            tk_frames(sh, 4);
            snprintf(nm, sizeof nm, "DISC-01_research_%s_1600x1000", look);
            CHECK(snap(sh, nm) == 0);
            go(sh, &st, "discovery/saved");
            tk_frames(sh, 4);
            snprintf(nm, sizeof nm, "DISC-02_library_%s_1600x1000", look);
            CHECK(snap(sh, nm) == 0);
            snprintf(path, sizeof path, "discovery/ref/%s", r_bazaar);
            go(sh, &st, path);
            tk_frames(sh, 4);
            snprintf(nm, sizeof nm, "DISC-03_reference_%s_1600x1000", look);
            CHECK(snap(sh, nm) == 0);
        }
    {   /* the other supported window sizes: 1280x800 (design-system minimum frame) and 1280x720, every look, every page */
        static const int sz[2][2] = { { 1280, 800 }, { 1280, 720 } };
        int k;
        for (k = 0; k < 2; k++) {
            CHECK(bb_shell_resize(sh, sz[k][0], sz[k][1], 1.0f) == 0);
            for (fa = 0; fa < 2; fa++)
                for (light = 0; light < 2; light++) {
                    char nm[120];
                    const char *look = fa ? (light ? "fa-light" : "fa-dark") : (light ? "en-light" : "en-dark");
                    set_look(&st, fa, light);
                    go(sh, &st, "discovery");
                    tk_frames(sh, 4);
                    snprintf(nm, sizeof nm, "DISC-01_research_%s_%dx%d", look, sz[k][0], sz[k][1]);
                    CHECK(snap(sh, nm) == 0);
                    go(sh, &st, "discovery/saved");
                    tk_frames(sh, 4);
                    snprintf(nm, sizeof nm, "DISC-02_library_%s_%dx%d", look, sz[k][0], sz[k][1]);
                    CHECK(snap(sh, nm) == 0);
                    snprintf(path, sizeof path, "discovery/ref/%s", r_bazaar);
                    go(sh, &st, path);
                    tk_frames(sh, 4);
                    snprintf(nm, sizeof nm, "DISC-03_reference_%s_%dx%d", look, sz[k][0], sz[k][1]);
                    CHECK(snap(sh, nm) == 0);
                }
        }
    }
    CHECK(bb_tr_missing_count() == 0);
    printf("DT-11 done (requests run %u)\n", bb_disc_t_requests_run());

    bb_disc_t_reset();
    bb_services_bind(NULL);
    bb_shell_destroy(sh);
    bbf_store_close(wa);
    bbf_store_close(wa2);
    bbf_store_close(wb);
    return CHECK_DONE("test_ui_discovery");
}
