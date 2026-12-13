/* PH03-W05-I01 Brand Profile & Strategy acceptance (owner: B-UI). Headless native shell on the REAL C storage (SQLite
 * WAL store, bbf_storage_sync) bound through bbf_ui_context exactly as the composition root binds it: no fixture, no
 * adapter, no mock. Setup writes that the page itself cannot make (a concurrent edit from a second handle, an unknown
 * member written by "another client", the workspace link and the server-confirmed role) go through the public storage
 * API or the composition-root authority writer and are labelled.
 *
 *  W05-T01 no context / no workspace: honest unavailable state
 *  W05-T02 empty brand: no profile entity, empty state with the AUTH-04 entry
 *  W05-T03 first save through the page controls creates brand_profile (id == brand_id, rev 1)
 *  W05-T04 every section saved (one revision each); stored shapes; untouched members (equipment, unknown keys) kept
 *  W05-T05 pillar allocation: warning below / above 100 (saved with warning), balanced at 100, invalid weights refused
 *  W05-T06 invalid field values refused before storage, nothing written (required, length, UTF-8, date, colour, number,
 *          choice, list size)
 *  W05-T07 stale base: a concurrent second-handle revision refuses the save; draft kept; head untouched; reload
 *  W05-T08 multiple brands / workspaces: isolation of the page and of the storage calls
 *  W05-T09 persistence and restart: new store handle, new shell; identical head and values
 *  W05-T10 AUTH-04 manual onboarding: steps save through the same path; website assist / equipment unavailable;
 *          finish hands off to BRAND-01
 *  W05-T11 unavailable actions disabled with their reason (Agent review, website facts)
 *  W05-T12 unauthorized writes: linked workspace awaiting membership, viewer, reviewer -> refused, read-only page;
 *          editor -> allowed (storage policy roles.v1 "write")
 *  W05-T13 EN/FA x dark/light, 1600x1000 and 1280x720 snapshots (headless; Windows window captures are separate) */
#include "bb_ui_testkit.h"
#include "bb_brand.h"
#include "bb_content.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "../../src/storage/bb_stg_policy.h"   /* composition-root authority writer (labelled setup, as test_storage_d1) */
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
#define ACC "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define TEN "2f3a4b5c-6d7e-4f2a-8b3c-4d5e6f7a8b9c"
#define DEV "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7a"

static int snap(bb_shell *sh, const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/W05_%s.png", BB_UI_EVIDENCE, name);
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
/* profile head in scope: rev (or -1 when absent / refused), sha, data text */
static long long head(bbf_store *s, const bbf_scope *sc, char sha[65], char *data, size_t cap, int *code) {
    bbf_error e;
    char *j;
    cJSON *o;
    long long rev = -1;
    memset(&e, 0, sizeof e);
    j = bbf_entity_get_json(s, sc, "brand_profile", sc->brand_id, &e);
    if (code) *code = j ? BBF_OK : e.code;
    o = j ? cJSON_Parse(j) : NULL;
    if (o) {
        cJSON *r = cJSON_GetObjectItem(o, "rev"), *h = cJSON_GetObjectItem(o, "sha256"), *d = cJSON_GetObjectItem(o, "data");
        rev = cJSON_IsNumber(r) ? (long long)r->valuedouble : -1;
        if (sha) bbf_strlcpy(sha, cJSON_IsString(h) ? h->valuestring : "", 65);
        if (data && d) { char *t = cJSON_PrintUnformatted(d); bbf_strlcpy(data, t ? t : "", cap); cJSON_free(t); }
    }
    cJSON_Delete(o);
    bbf_free(j);
    return rev;
}
static void bump(bbf_ui_context *ctx) { ctx->generation++; }

/* fill one section of the page's draft (the editor binds these buffers) */
static bb_brand_profile *D(void) { return bb_brand_draft(); }
static int save_section(bb_shell *sh, int sec, void (*fill)(bb_brand_profile *)) {
    bb_brand_edit_now(sec);
    if (bb_brand_editing() != sec) return -1000;
    fill(D());
    tk_frames(sh, 2);
    return bb_brand_save_now(sh);
}
static void f_goals(bb_brand_profile *p) {
    p->ngoals = 3;
    memset(p->goals, 0, sizeof p->goals[0] * 3);
    strcpy(p->goals[0].title, "Fill spring forest tours"); strcpy(p->goals[0].kpi, "Tour inquiries via DM keyword \"tour\"");
    strcpy(p->goals[0].target, "60 / mo"); strcpy(p->goals[0].due, "2027-03-20");
    strcpy(p->goals[1].title, "Grow engaged followers"); strcpy(p->goals[1].kpi, "Saves per Reel (account median)");
    strcpy(p->goals[1].target, "+25%"); strcpy(p->goals[1].due, "2027-04-30");
    strcpy(p->goals[2].title, "Build trust as guides"); strcpy(p->goals[2].kpi, "Profile visits from safety series");
    strcpy(p->goals[2].target, "1.2k / mo"); strcpy(p->goals[2].due, "2027-06-30");
}
static void f_audience(bb_brand_profile *p) {
    p->npersonas = 2;
    memset(p->personas, 0, sizeof p->personas[0] * 2);
    strcpy(p->personas[0].name, "Weekend escaper");
    strcpy(p->personas[0].description, "Office worker, Tehran, 25-38, wants low-effort nature");
    strcpy(p->personas[0].channel, "Instagram"); strcpy(p->personas[0].objection, "Is it safe for beginners?");
    strcpy(p->personas[1].name, "Family planner");
    strcpy(p->personas[1].description, "Parents with kids 6-12, Karaj & Tehran");
    strcpy(p->personas[1].channel, "Instagram"); strcpy(p->personas[1].objection, "Facilities & food");
}
static void f_voice(bb_brand_profile *p) {
    strcpy(p->tone, "Warm, calm and practical; never hype");
    strcpy(p->traits, "Warm, Calm, Practical, No hype");
    strcpy(p->sample, "«لازم نیست عجله کنی؛ جنگل منتظرت می‌ماند. فقط کفش راحت بیاور.»");
    strcpy(p->prohibited, "\"guaranteed weather\", medical claims, competitor names");
}
static void f_visual(bb_brand_profile *p) {
    strcpy(p->colors, "#2F3B2C, #C08A4B, #EFE6D8, #1F2A44, #8FA88A");
    strcpy(p->font, "Vazirmatn 700");
    strcpy(p->subtitle_preset, "Kooch Calm v2");
    strcpy(p->logo_note, "Logo light & dark, fonts licensed");
}
static void f_pillars(bb_brand_profile *p) {
    p->npillars = 4;
    memset(p->pillars, 0, sizeof p->pillars[0] * 4);
    strcpy(p->pillars[0].name, "Hidden nature spots"); strcpy(p->pillars[0].weight, "40");
    strcpy(p->pillars[1].name, "Trip prep & safety"); strcpy(p->pillars[1].weight, "25");
    strcpy(p->pillars[2].name, "Local culture & food"); strcpy(p->pillars[2].weight, "20");
    strcpy(p->pillars[3].name, "Behind the tour"); strcpy(p->pillars[3].weight, "15");
}
static void f_offers(bb_brand_profile *p) {
    p->nproducts = 3;
    memset(p->products, 0, sizeof p->products[0] * 3);
    strcpy(p->products[0].kind, "product"); strcpy(p->products[0].name, "Hyrcanian forest weekend");
    strcpy(p->products[0].description, "2 days, 8-12 people"); strcpy(p->products[0].price, "4.8M toman");
    strcpy(p->products[0].cta, "DM \"tour\""); strcpy(p->products[0].valid_until, "2099-12-30");
    strcpy(p->products[1].kind, "service"); strcpy(p->products[1].name, "Kavir night-sky trip");
    strcpy(p->products[1].description, "1 night, 10 people"); strcpy(p->products[1].cta, "link in bio");
    strcpy(p->products[2].kind, "offer"); strcpy(p->products[2].name, "Qeshm island tour");
    strcpy(p->products[2].price, "3.2M toman"); strcpy(p->products[2].valid_until, "2020-01-31");   /* expired */
}
static void f_constraints(bb_brand_profile *p) {
    strcpy(p->filming_hours_max, "6"); strcpy(p->travel_days_max, "2");
    strcpy(p->blocked_dates, "No filming 28-30 Dec");
    strcpy(p->budget_amount, "18000000"); strcpy(p->budget_currency, "IRT"); strcpy(p->budget_period, "month");
}
static void f_profile(bb_brand_profile *p) {
    strcpy(p->summary, "Small, calm weekend tours for people who want to experience Iran's nature without rush. Groups of 8 to 12.");
    strcpy(p->tagline, "Nature, without the rush"); strcpy(p->industry, "Travel, Nature tours");
    strcpy(p->website, "https://kooch.example.ir");
}
static const char *g_bad_field;
static void f_bad(bb_brand_profile *p) { (void)p; }

/* one invalid value: refused with why, nothing written */
static void refuse_case(bb_shell *sh, bbf_store *s, const bbf_scope *sc, int sec, void (*fill)(bb_brand_profile *), int why, const char *label) {
    char sha0[65], sha1[65];
    long long r0 = head(s, sc, sha0, NULL, 0, NULL), r1;
    bb_br_issue is;
    int rc;
    bb_brand_edit_now(sec);
    fill(D());
    CHECK_EQ_INT(bb_brand_validate(D(), 1u << sec, &is), why);
    rc = bb_brand_save_now(sh);
    CHECK_EQ_INT(rc, BBF_E_ARG);
    r1 = head(s, sc, sha1, NULL, 0, NULL);
    CHECK(r0 == r1 && !strcmp(sha0, sha1));
    printf("W05-T06 %s refused (why %d, field %s) head r%lld unchanged\n", label, why, is.field, r1);
    tk_frames(sh, 2);
    bb_brand_cancel_edit();
    bb_brand_reload();
}
static void bad_goal_title(bb_brand_profile *p) { f_goals(p); p->goals[1].title[0] = 0; }
static void bad_goal_date(bb_brand_profile *p) { f_goals(p); strcpy(p->goals[0].due, "2027-02-30"); }
static void bad_color(bb_brand_profile *p) { f_visual(p); strcpy(p->colors, "#2F3B2C, #12345"); }
static void bad_weight(bb_brand_profile *p) { f_pillars(p); strcpy(p->pillars[0].weight, "150"); }
static void bad_weight_text(bb_brand_profile *p) { f_pillars(p); strcpy(p->pillars[1].weight, "abc"); }
static void bad_utf8(bb_brand_profile *p) { f_profile(p); strcpy(p->tagline, "bad \xC3\x28 byte"); }
static void bad_long(bb_brand_profile *p) { int i; f_audience(p); for (i = 0; i < 201; i++) p->personas[0].name[i] = 'x'; p->personas[0].name[201] = 0; }
static void bad_hours(bb_brand_profile *p) { f_constraints(p); strcpy(p->filming_hours_max, "25"); }
static void bad_budget(bb_brand_profile *p) { f_constraints(p); strcpy(p->budget_amount, "-5"); }
static void bad_kind(bb_brand_profile *p) { f_offers(p); strcpy(p->products[1].kind, "gift"); }
static void bad_traits(bb_brand_profile *p) { f_voice(p); strcpy(p->traits, "a,b,c,d,e,f,g,h,i,j,k,l,m"); }
static void bad_price_date(bb_brand_profile *p) { f_offers(p); strcpy(p->products[0].valid_until, "30/12/2026"); }
static void bad_persona_empty(bb_brand_profile *p) { f_audience(p); p->personas[1].name[0] = 0; }
static void p90(bb_brand_profile *p) { f_pillars(p); strcpy(p->pillars[3].weight, "5"); }
static void p110(bb_brand_profile *p) { f_pillars(p); strcpy(p->pillars[3].weight, "25"); }
static void voice2(bb_brand_profile *p) { strcpy(p->tone, "Calm, practical"); }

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
    char root[600], wsa[37], wsb[37], a1[37], a2[37], b1[37], sha[65], sha2[65];
    static char data[300000], data2[300000];
    int i, fa, light, code;
    long long rev, rev2;
    (void)g_bad_field; (void)f_bad;

    setvbuf(stdout, NULL, _IONBF, 0);
    MKDIR(BB_UI_EVIDENCE);
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/ui-brand-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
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
    if (!sh) return CHECK_DONE("test_ui_brand");
    cui_a11y_enable(tk_ui(sh), true);

    /* ---- W05-T01 */
    bb_services_bind(NULL);
    go(sh, &st, "brand/profile");
    CHECK_EQ_INT(bb_router_current(&st.router)->index, bb_router_find_id("BRAND-01"));
    CHECK(tree_has(sh, bb_t(sh, "brand.unavailable_title")));
    CHECK(tree_has(sh, bb_t(sh, "cnt.not_connected")));
    bb_services_bind(&ctx);
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "cnt.no_workspace")));
    printf("W05-T01 done\n");

    /* ---- real stores: workspace A (brands A1, A2) and workspace B (brand B1) */
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Kooch Studio", wsa, &e), BBF_OK);
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Second Studio", wsb, &e), BBF_OK);
    wa = bbf_store_open(&sc, wsa, &e);
    wb = bbf_store_open(&sc, wsb, &e);
    CHECK(wa != NULL && wb != NULL);
    if (!wa || !wb) return CHECK_DONE("test_ui_brand");
    CHECK_EQ_INT(bbf_brand_create(wa, "Kooch Travel Studio", "en", a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(wa, "کافه بلوبری", "fa", a2, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(wb, "Beta Coffee", "en", b1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a1, &s_a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a2, &s_a2, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wb, b1, &s_b1, &e), BBF_OK);
    ctx.workspace = wa;
    ctx.scope = s_a1;
    bump(&ctx);

    /* ---- W05-T02 empty brand */
    go(sh, &st, "home");
    go(sh, &st, "brand/profile");
    CHECK_EQ_INT((int)head(wa, &s_a1, NULL, NULL, 0, &code), -1);
    CHECK_EQ_INT(code, BBF_E_NOT_FOUND);
    CHECK(tree_has(sh, bb_t(sh, "brand.empty_title")));
    CHECK(tree_has(sh, bb_t(sh, "brand.start_onboarding")));
    CHECK(tree_has(sh, "Kooch Travel Studio"));          /* the header title is the brand's stored name */
    snap(sh, "BRAND-01_empty_en-dark_1600x1000");
    printf("W05-T02 done\n");

    /* ---- W05-T03 first save through the page controls (tab -> Edit -> fields -> Save revision) */
    bb_brand_set_tab(1 + BB_BR_PROFILE);
    tk_frames(sh, 3);
    CHECK(tk_click(sh, bb_t(sh, "brand.edit_section")));
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_brand_editing(), BB_BR_PROFILE);
    {
        cui_rect r = { 0, 0, 0, 0 };
        char nm[96];
        snprintf(nm, sizeof nm, "%s", bb_t(sh, "brand.f.profile.tagline"));
        CHECK(tk_find(sh, nm, &r) >= 0);
        tk_click_at(sh, r.x + r.w / 2, r.y + r.h - 12);
        cui_input_text(tk_ui(sh), "Nature, without the rush");
        tk_frames(sh, 2);
    }
    f_profile(D());
    tk_frames(sh, 2);
    CHECK(tk_click(sh, bb_t(sh, "brand.save_revision")));
    tk_frames(sh, 4);
    CHECK_EQ_INT(bb_brand_last_rc(), BBF_OK);
    rev = head(wa, &s_a1, sha, data, sizeof data, NULL);
    CHECK_EQ_INT((int)rev, 1);
    CHECK(strstr(data, "\"tagline\":\"Nature, without the rush\"") != NULL);
    CHECK(strstr(data, "\"summary\":\"Small, calm weekend") != NULL);
    CHECK(tree_has(sh, "Nature, without the rush"));
    printf("W05-T03 done: brand_profile r1 sha %.12s\n", sha);

    /* ---- W05-T04 every section; untouched members kept */
    {   /* labelled setup: another client wrote equipment[] and an unknown extension member (BRAND-02 / future) */
        char op[37], nd[4096];
        bbf_rev_ref ref;
        cJSON *d = cJSON_Parse(data), *ex;
        cJSON_AddItemToObject(d, "equipment", cJSON_Parse("[{\"id\":\"7a8b9c0d-1e2f-4a3b-8c4d-5e6f7a8b9c0d\",\"name\":\"Sony FX30\"}]"));
        ex = cJSON_GetObjectItem(d, "extensions");
        cJSON_AddItemToObject(ex, "future_section", cJSON_Parse("{\"x\":1}"));
        {
            char *t = cJSON_PrintUnformatted(d);
            bbf_strlcpy(nd, t, sizeof nd);
            cJSON_free(t);
        }
        cJSON_Delete(d);
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_update(wa, &s_a1, "brand_profile", a1, rev, sha, nd, &ref, op, &e), BBF_OK);
        bb_brand_reload();
    }
    CHECK_EQ_INT(save_section(sh, BB_BR_GOALS, f_goals), BBF_OK);
    CHECK_EQ_INT(save_section(sh, BB_BR_AUDIENCE, f_audience), BBF_OK);
    CHECK_EQ_INT(save_section(sh, BB_BR_VOICE, f_voice), BBF_OK);
    CHECK_EQ_INT(save_section(sh, BB_BR_VISUAL, f_visual), BBF_OK);
    CHECK_EQ_INT(save_section(sh, BB_BR_PILLARS, f_pillars), BBF_OK);
    CHECK_EQ_INT(save_section(sh, BB_BR_OFFERS, f_offers), BBF_OK);
    CHECK_EQ_INT(save_section(sh, BB_BR_CONSTRAINTS, f_constraints), BBF_OK);
    CHECK_EQ_INT(save_section(sh, BB_BR_PROFILE, f_profile), BBF_OK);
    rev = head(wa, &s_a1, sha, data, sizeof data, NULL);
    CHECK_EQ_INT((int)rev, 10);
    CHECK(strstr(data, "\"equipment\":[{\"id\":\"7a8b9c0d-1e2f-4a3b-8c4d-5e6f7a8b9c0d\",\"name\":\"Sony FX30\"}]") != NULL);
    CHECK(strstr(data, "\"future_section\":{\"x\":1}") != NULL);
    CHECK(strstr(data, "\"traits\":[\"Warm\",\"Calm\",\"Practical\",\"No hype\"]") != NULL);
    CHECK(strstr(data, "\"budget\":{\"amount\":18000000,\"currency\":\"IRT\",\"period\":\"month\"}") != NULL);
    CHECK(strstr(data, "\"weight\":40") != NULL);
    {   /* pillars keep exactly the admitted closed shape {id,name,weight} with canonical UUID ids */
        cJSON *d = cJSON_Parse(data), *it;
        int n = 0;
        cJSON_ArrayForEach(it, cJSON_GetObjectItem(d, "pillars")) {
            CHECK_EQ_INT(cJSON_GetArraySize(it), 3);
            CHECK(bb_uuid_valid(cJSON_GetObjectItem(it, "id")->valuestring));
            n++;
        }
        CHECK_EQ_INT(n, 4);
        cJSON_Delete(d);
    }
    /* goal reorder (ranked goals): move goal 3 to the top through the editor's controls */
    bb_brand_set_tab(1 + BB_BR_GOALS);
    tk_frames(sh, 3);
    bb_brand_edit_now(BB_BR_GOALS);
    tk_frames(sh, 3);
    CHECK(tk_find_ex(sh, bb_t(sh, "brand.move_up"), 2, 0, NULL) >= 0);
    {
        cui_rect r = { 0, 0, 0, 0 };
        tk_find_ex(sh, bb_t(sh, "brand.move_up"), 2, 0, &r);
        tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
        tk_frames(sh, 2);
        tk_find_ex(sh, bb_t(sh, "brand.move_up"), 1, 0, &r);
        tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
        tk_frames(sh, 2);
    }
    CHECK(!strcmp(D()->goals[0].title, "Build trust as guides"));
    CHECK_EQ_INT(bb_brand_save_now(sh), BBF_OK);
    rev = head(wa, &s_a1, sha, data, sizeof data, NULL);
    CHECK_EQ_INT((int)rev, 11);
    CHECK(strstr(data, "\"goals\":[{\"id\"") != NULL);
    {
        char *g0 = strstr(data, "Build trust as guides"), *g1 = strstr(data, "Fill spring forest tours");
        CHECK(g0 && g1 && g0 < g1);
    }
    bb_brand_set_tab(0);
    go(sh, &st, "home");
    go(sh, &st, "brand/profile");
    CHECK(tree_has(sh, "Build trust as guides"));
    CHECK(tree_has(sh, "Hidden nature spots"));
    CHECK(tree_has(sh, bb_t(sh, "brand.price_expired")));     /* Qeshm: valid_until 2020-01-31 */
    CHECK(tree_has(sh, bb_t(sh, "brand.allocation_balanced")));
    snap(sh, "BRAND-01_overview_en-dark_1600x1000");
    printf("W05-T04 done: r%lld\n", rev);

    /* ---- W05-T05 pillar allocation */
    bb_brand_set_tab(1 + BB_BR_PILLARS);
    tk_frames(sh, 3);
    bb_brand_edit_now(BB_BR_PILLARS);
    p90(D());
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_brand_pillar_total(D()), 90);
    CHECK(bb_brand_allocation_warning(D()));
    CHECK(tree_has(sh, bb_t(sh, "brand.allocation_warning")));
    snap(sh, "BRAND-01_pillars-warning_en-dark_1600x1000");
    CHECK_EQ_INT(bb_brand_save_now(sh), BBF_OK);              /* a warning, not a refusal */
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "brand.allocation_warning")));   /* the saved allocation still warns */
    CHECK_EQ_INT(save_section(sh, BB_BR_PILLARS, p110), BBF_OK);
    CHECK_EQ_INT(bb_brand_pillar_total(bb_brand_current()), 110);
    CHECK(bb_brand_allocation_warning(bb_brand_current()));
    CHECK_EQ_INT(save_section(sh, BB_BR_PILLARS, f_pillars), BBF_OK);
    CHECK_EQ_INT(bb_brand_pillar_total(bb_brand_current()), 100);
    CHECK(!bb_brand_allocation_warning(bb_brand_current()));
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "brand.allocation_balanced")));
    refuse_case(sh, wa, &s_a1, BB_BR_PILLARS, bad_weight, BB_BR_BAD_NUMBER, "pillar weight 150");
    refuse_case(sh, wa, &s_a1, BB_BR_PILLARS, bad_weight_text, BB_BR_BAD_NUMBER, "pillar weight abc");
    {   /* the plan share comes from content items that reference a pillar (labelled setup: two items on pillar 1) */
        char cid[37], op[37];
        bbf_rev_ref ref;
        char doc[400];
        const bb_brand_profile *cp = bb_brand_current();
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        for (i = 0; i < 2; i++) {
            snprintf(doc, sizeof doc, "{\"title\":\"Forest %d\",\"stage\":\"draft\",\"pillar_id\":\"%s\"}", i, i ? cp->pillars[0].id : cp->pillars[1].id);
            CHECK_EQ_INT(bbf_entity_create(wa, &s_a1, "content_item", NULL, doc, cid, &ref, op, &e), BBF_OK);
        }
        bb_brand_set_tab(0);
        go(sh, &st, "home");
        go(sh, &st, "brand/profile");
        CHECK(tree_has(sh, "plan 50%"));
    }
    printf("W05-T05 done\n");

    /* ---- W05-T06 invalid values */
    refuse_case(sh, wa, &s_a1, BB_BR_GOALS, bad_goal_title, BB_BR_REQUIRED, "empty goal title");
    refuse_case(sh, wa, &s_a1, BB_BR_GOALS, bad_goal_date, BB_BR_BAD_DATE, "goal due 2027-02-30");
    refuse_case(sh, wa, &s_a1, BB_BR_VISUAL, bad_color, BB_BR_BAD_COLOR, "colour #12345");
    refuse_case(sh, wa, &s_a1, BB_BR_PROFILE, bad_utf8, BB_TEXT_INVALID, "invalid UTF-8 tagline");
    refuse_case(sh, wa, &s_a1, BB_BR_AUDIENCE, bad_long, BB_TEXT_TOO_LONG, "persona name 201 code points");
    refuse_case(sh, wa, &s_a1, BB_BR_AUDIENCE, bad_persona_empty, BB_BR_REQUIRED, "empty persona name");
    refuse_case(sh, wa, &s_a1, BB_BR_CONSTRAINTS, bad_hours, BB_BR_BAD_NUMBER, "filming hours 25");
    refuse_case(sh, wa, &s_a1, BB_BR_CONSTRAINTS, bad_budget, BB_BR_BAD_NUMBER, "budget -5");
    refuse_case(sh, wa, &s_a1, BB_BR_OFFERS, bad_kind, BB_BR_BAD_CHOICE, "offer kind gift");
    refuse_case(sh, wa, &s_a1, BB_BR_OFFERS, bad_price_date, BB_BR_BAD_DATE, "price date 30/12/2026");
    refuse_case(sh, wa, &s_a1, BB_BR_VOICE, bad_traits, BB_BR_TOO_MANY, "13 voice traits");
    {   /* the refused field is named on the page */
        bb_brand_set_tab(1 + BB_BR_GOALS);
        tk_frames(sh, 2);
        bb_brand_edit_now(BB_BR_GOALS);
        bad_goal_date(D());
        bb_brand_save_now(sh);
        tk_frames(sh, 3);
        CHECK(tree_has(sh, bb_t(sh, "date.v.gregorian")));   /* PRV-R05: the refusal names the user's calendar and format */
        snap(sh, "BRAND-01_invalid-date_en-dark_1600x1000");
        tk_click(sh, bb_t(sh, "common.cancel"));
        tk_frames(sh, 2);
    }
    printf("W05-T06 done\n");

    /* ---- W05-T07 stale base */
    bb_brand_reload();
    bb_brand_set_tab(1 + BB_BR_VOICE);
    tk_frames(sh, 2);
    bb_brand_edit_now(BB_BR_VOICE);
    voice2(D());
    rev = head(wa, &s_a1, sha, data, sizeof data, NULL);
    wa2 = bbf_store_open(&sc, wsa, &e);
    CHECK(wa2 != NULL);
    {   /* labelled: a concurrent edit from a second handle of the same workspace */
        char op[37];
        bbf_rev_ref ref;
        cJSON *d = cJSON_Parse(data);
        char *t;
        cJSON_ReplaceItemInObject(d, "summary", cJSON_CreateString("Edited on another device"));
        t = cJSON_PrintUnformatted(d);
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_update(wa2, &s_a1, "brand_profile", a1, rev, sha, t, &ref, op, &e), BBF_OK);
        cJSON_free(t);
        cJSON_Delete(d);
    }
    rev2 = head(wa, &s_a1, sha2, data2, sizeof data2, NULL);
    CHECK(rev2 == rev + 1);
    CHECK_EQ_INT(bb_brand_save_now(sh), BBF_E_CONFLICT);
    CHECK_EQ_INT(bb_brand_editing(), BB_BR_VOICE);                       /* draft kept */
    CHECK(!strcmp(D()->tone, "Calm, practical"));
    CHECK(head(wa, &s_a1, sha, data, sizeof data, NULL) == rev2 && !strcmp(sha, sha2));   /* head untouched */
    CHECK(strstr(data, "Edited on another device") != NULL && strstr(data, "Calm, practical") == NULL);
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "brand.err.conflict")));
    snap(sh, "BRAND-01_stale-refused_en-dark_1600x1000");
    CHECK(tk_click(sh, bb_t(sh, "cnt.discard_reload")));
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_brand_editing(), -1);
    CHECK(bb_brand_current()->rev == rev2);
    CHECK_EQ_INT(save_section(sh, BB_BR_VOICE, voice2), BBF_OK);        /* re-edit on the new head succeeds */
    CHECK(head(wa, &s_a1, NULL, NULL, 0, NULL) == rev2 + 1);
    bbf_store_close(wa2);
    printf("W05-T07 done\n");

    /* ---- W05-T08 multiple brands and workspaces */
    ctx.scope = s_a2;
    bump(&ctx);
    bb_brand_set_tab(0);
    tk_frames(sh, 4);
    CHECK(tree_has(sh, bb_t(sh, "brand.empty_title")));
    CHECK(!tree_has(sh, "Hidden nature spots") && !tree_has(sh, "Build trust as guides"));
    CHECK(tree_has(sh, "کافه بلوبری"));
    CHECK_EQ_INT(save_section(sh, BB_BR_PILLARS, f_pillars), BBF_OK);
    CHECK_EQ_INT((int)head(wa, &s_a2, NULL, NULL, 0, NULL), 1);
    {   /* storage refuses cross-brand access to A1's profile from A2's scope, and a profile whose id is not its brand */
        char *j, out[37], op[37];
        bbf_rev_ref ref;
        memset(&e, 0, sizeof e);
        j = bbf_entity_get_json(wa, &s_a2, "brand_profile", a1, &e);
        CHECK(j == NULL && e.code == BBF_E_FORBIDDEN);
        bbf_free(j);
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_create(wb, &s_b1, "brand_profile", a1, "{}", out, &ref, op, &e), BBF_E_ARG);
        memset(&e, 0, sizeof e);
        j = bbf_entity_get_json(wb, &s_b1, "brand_profile", a1, &e);
        CHECK(j == NULL && (e.code == BBF_E_NOT_FOUND || e.code == BBF_E_FORBIDDEN));
        bbf_free(j);
    }
    ctx.workspace = wb;
    ctx.scope = s_b1;
    bump(&ctx);
    tk_frames(sh, 4);
    CHECK(tree_has(sh, bb_t(sh, "brand.empty_title")));
    CHECK(tree_has(sh, "Beta Coffee"));
    CHECK(!tree_has(sh, "Hidden nature spots"));
    ctx.workspace = wa;
    ctx.scope = s_a1;
    bump(&ctx);
    tk_frames(sh, 4);
    CHECK(tree_has(sh, "Build trust as guides"));
    printf("W05-T08 done\n");

    /* ---- W05-T09 persistence and restart */
    rev = head(wa, &s_a1, sha, data, sizeof data, NULL);
    bb_services_bind(NULL);
    bb_shell_destroy(sh);
    bb_brand_reset_view();
    bbf_store_close(wa);
    wa = bbf_store_open(&sc, wsa, &e);
    CHECK(wa != NULL);
    if (!wa) return CHECK_DONE("test_ui_brand");
    ctx.workspace = wa;
    ctx.scope = s_a1;
    bump(&ctx);
    bb_services_bind(&ctx);
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_brand");
    cui_a11y_enable(tk_ui(sh), true);
    go(sh, &st, "home");
    go(sh, &st, "brand/profile");
    rev2 = head(wa, &s_a1, sha2, data2, sizeof data2, NULL);
    CHECK(rev == rev2 && !strcmp(sha, sha2) && !strcmp(data, data2));
    CHECK(bb_brand_current()->rev == rev && !strcmp(bb_brand_current()->sha256, sha));
    CHECK_EQ_INT(bb_brand_current()->ngoals, 3);
    CHECK_EQ_INT(bb_brand_current()->npillars, 4);
    CHECK_EQ_INT(bb_brand_current()->nproducts, 3);
    CHECK(tree_has(sh, "Build trust as guides") && tree_has(sh, "Kavir night-sky trip"));
    printf("W05-T09 done: reopened r%lld sha %.12s\n", rev2, sha2);

    /* ---- W05-T10 AUTH-04 manual onboarding on workspace B (empty brand) */
    ctx.workspace = wb;
    ctx.scope = s_b1;
    bump(&ctx);
    CHECK_EQ_INT(bb_shell_resize(sh, 1600, 2600, 1.0f), BBF_OK);   /* the whole step form in view: real clicks on its controls */
    go(sh, &st, "brand/profile");
    CHECK(tk_click(sh, bb_t(sh, "brand.start_onboarding")));
    tk_frames(sh, 4);
    CHECK_EQ_INT(bb_router_current(&st.router)->index, bb_router_find_id("AUTH-04"));
    CHECK_EQ_INT(bb_brand_step(), 0);
    CHECK_EQ_INT(bb_brand_editing(), BB_BR_PROFILE);
    f_profile(D());
    strcpy(D()->tagline, "Coffee you remember");
    snap(sh, "AUTH-04_business_en-dark_1600x2600");
    CHECK(tk_click(sh, bb_t(sh, "ob.save_continue")));
    tk_frames(sh, 4);
    CHECK_EQ_INT((int)head(wb, &s_b1, NULL, NULL, 0, NULL), 1);
    CHECK_EQ_INT(bb_brand_step(), 1);                                   /* website assist: unavailable, nothing fetched */
    CHECK(state_of(sh, bb_t(sh, "brand.fetch_website")) & CUI_A11Y_DISABLED);
    CHECK(tk_click(sh, bb_t(sh, "ob.continue")));
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_brand_step(), 2);
    CHECK_EQ_INT(bb_brand_editing(), BB_BR_AUDIENCE);
    f_audience(D());
    tk_frames(sh, 3);   /* the form grows by two personas: its controls move */
    CHECK(tk_click(sh, bb_t(sh, "ob.save_continue")));
    tk_frames(sh, 3);
    CHECK_EQ_INT((int)head(wb, &s_b1, NULL, NULL, 0, NULL), 2);
    CHECK(tk_click(sh, bb_t(sh, "ob.skip")));                           /* goals skipped: nothing written */
    tk_frames(sh, 3);
    CHECK_EQ_INT((int)head(wb, &s_b1, NULL, NULL, 0, NULL), 2);
    CHECK_EQ_INT(bb_brand_step(), 4);
    bb_brand_set_step(6);
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_brand_editing(), BB_BR_PILLARS);
    p90(D());
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "brand.allocation_warning")));
    snap(sh, "AUTH-04_pillars_en-dark_1600x2600");
    CHECK(tk_click(sh, bb_t(sh, "ob.save_continue")));
    tk_frames(sh, 3);
    CHECK_EQ_INT((int)head(wb, &s_b1, NULL, NULL, 0, NULL), 3);
    bb_brand_set_step(8);
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "ob.equipment_why")));
    bb_brand_set_step(10);
    tk_frames(sh, 3);
    CHECK(tree_has(sh, "Coffee you remember"));
    snap(sh, "AUTH-04_summary_en-dark_1600x2600");
    CHECK(tk_click(sh, bb_t(sh, "ob.finish")));
    tk_frames(sh, 4);
    CHECK_EQ_INT(bb_router_current(&st.router)->index, bb_router_find_id("BRAND-01"));
    CHECK(tree_has(sh, "Weekend escaper"));
    CHECK_EQ_INT(bb_shell_resize(sh, 1600, 1000, 1.0f), BBF_OK);
    printf("W05-T10 done\n");

    /* ---- W05-T11 unavailable actions */
    CHECK(state_of(sh, bb_t(sh, "brand.agent_review")) & CUI_A11Y_DISABLED);
    bb_brand_set_tab(1 + BB_BR_PROFILE);
    tk_frames(sh, 3);
    CHECK(state_of(sh, bb_t(sh, "brand.fetch_website")) & CUI_A11Y_DISABLED);
    bb_brand_set_tab(0);
    printf("W05-T11 done\n");

    /* ---- W05-T13 snapshots of the populated brand (before the authority case links workspace A) */
    ctx.workspace = wa;
    ctx.scope = s_a1;
    bump(&ctx);
    go(sh, &st, "brand/profile");
    for (fa = 0; fa < 2; fa++)
        for (light = 0; light < 2; light++) {
            char nm[96];
            set_look(&st, fa, light);
            bb_brand_set_tab(0);
            tk_frames(sh, 6);
            snprintf(nm, sizeof nm, "BRAND-01_overview_%s-%s_1600x1000", fa ? "fa" : "en", light ? "light" : "dark");
            CHECK(snap(sh, nm) == BBF_OK);
            bb_brand_set_tab(1 + BB_BR_PILLARS);
            tk_frames(sh, 4);
            snprintf(nm, sizeof nm, "BRAND-01_pillars_%s-%s_1600x1000", fa ? "fa" : "en", light ? "light" : "dark");
            CHECK(snap(sh, nm) == BBF_OK);
        }
    CHECK_EQ_INT(bb_shell_resize(sh, 1280, 720, 1.0f), BBF_OK);
    for (fa = 0; fa < 2; fa++)
        for (light = 0; light < 2; light++) {
            char nm[96];
            set_look(&st, fa, light);
            bb_brand_set_tab(0);
            tk_frames(sh, 6);
            snprintf(nm, sizeof nm, "BRAND-01_overview_%s-%s_1280x720", fa ? "fa" : "en", light ? "light" : "dark");
            CHECK(snap(sh, nm) == BBF_OK);
        }
    CHECK_EQ_INT(bb_shell_resize(sh, 1600, 1000, 1.0f), BBF_OK);
    set_look(&st, 0, 0);
    tk_frames(sh, 4);
    printf("W05-T13 done\n");

    /* ---- W05-T12 unauthorized writes (labelled setup: link + composition-root role, as test_storage_d1) */
    rev = head(wa, &s_a1, sha, NULL, 0, NULL);
    CHECK_EQ_INT(bbf_sync_link(wa, ACC, TEN, DEV, &e), BBF_OK);          /* linked, awaiting membership: read only */
    bb_brand_reload();
    CHECK_EQ_INT(save_section(sh, BB_BR_VOICE, f_voice), BBF_E_FORBIDDEN);
    CHECK(bb_brand_read_only());
    CHECK(head(wa, &s_a1, sha2, NULL, 0, NULL) == rev && !strcmp(sha, sha2));
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "brand.read_only")));
    snap(sh, "BRAND-01_read-only_en-dark_1600x1000");
    {
        static const char *const roles[] = { "viewer", "reviewer", NULL };
        for (i = 0; roles[i]; i++) {
            CHECK_EQ_INT(bb_store_set_authority(wa, roles[i], 1, ACC, 0, &e), BBF_OK);
            bump(&ctx);                       /* a new authority is a context change: the page starts editable again */
            tk_frames(sh, 3);
            CHECK(!bb_brand_read_only());
            CHECK_EQ_INT(save_section(sh, BB_BR_GOALS, f_goals), BBF_E_FORBIDDEN);
            CHECK(bb_brand_read_only());
            CHECK(head(wa, &s_a1, sha2, NULL, 0, NULL) == rev && !strcmp(sha, sha2));
            printf("W05-T12 role %s refused, head r%lld unchanged\n", roles[i], rev);
        }
        CHECK_EQ_INT(bb_store_set_authority(wa, "editor", 1, ACC, 0, &e), BBF_OK);
        bump(&ctx);
        tk_frames(sh, 3);
        CHECK_EQ_INT(save_section(sh, BB_BR_VOICE, voice2), BBF_OK);   /* roles.v1: editor has write */
        CHECK(head(wa, &s_a1, NULL, NULL, 0, NULL) == rev + 1);
    }
    printf("W05-T12 done\n");

    bb_services_bind(NULL);
    bb_shell_destroy(sh);
    bb_brand_reset_view();
    bbf_store_close(wa);
    bbf_store_close(wb);
    return CHECK_DONE("test_ui_brand");
}
