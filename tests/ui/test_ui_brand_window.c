/* PH03-W05-I01 populated BRAND-01 / AUTH-04 on the REAL Win32 window (Windows only; owner: B-UI).
 * Engineering evidence, not an owner GUI test (G-OWNER stays open): the shipped shell runs its BB_UI_SELFTEST loop on a
 * hidden native window with a workspace OPEN on the real C storage. The brand profile is written section by section
 * through the product model (bb_brand_build + bb_brand_save: validation, exact base, untouched members kept); content
 * items referencing the pillars are ordinary storage writes. Nothing is a fixture. Each capture is a frame the Win32
 * backend presented; an in-process UIA client walks the first one. Output: $BB_UI_WINDOW_EVIDENCE/{*.png,manifest.tsv,uia_*.tsv}. */
#include "bb_ui_testkit.h"
#include "bb_brand.h"
#include "bb_content.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_sync.h"
#include <cJSON.h>
#include <stdlib.h>
#include <string.h>
#include <direct.h>
#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif
#ifndef BB_UI_WINDOW_EVIDENCE
#define BB_UI_WINDOW_EVIDENCE "ui-window-w05"
#endif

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

static int save_with(void (*fill)(bb_brand_profile *), int sec) {
    static bb_brand_profile p;
    bbf_error e;
    char *d, op[37], sha[65];
    long long nrev;
    bb_br_issue is;
    int rc;
    memset(&e, 0, sizeof e);
    if ((rc = bb_brand_load(bb_content_svc(), &p, &e)) != BBF_OK) return rc;
    fill(&p);
    d = bb_brand_build(p.present ? p.data_json : NULL, &p, 1u << sec, &is, &e);
    if (!d) { bb_brand_free(&p); return e.code ? e.code : BBF_E_ARG; }
    rc = bb_brand_save(bb_content_svc(), p.present ? p.rev : 0, p.sha256, d, &nrev, sha, op, &e);
    bbf_free(d);
    bb_brand_free(&p);
    return rc;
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
    bbf_scope s1, s2;
    char root[600], wsa[37], a1[37], a2[37];
    int i, rc;

    setvbuf(stdout, NULL, _IONBF, 0);
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/ui-brand-window-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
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
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Kooch Studio", wsa, &e), BBF_OK);
    wa = bbf_store_open(&sc, wsa, &e);
    CHECK(wa != NULL);
    if (!wa) return CHECK_DONE("test_ui_brand_window");
    CHECK_EQ_INT(bbf_brand_create(wa, "Kooch Travel Studio", "fa", a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(wa, "Kooch Second Brand", "en", a2, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a1, &s1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a2, &s2, &e), BBF_OK);
    ctx.workspace = wa;
    ctx.scope = s1;
    ctx.generation++;

    /* the populated brand: every section through the product model */
    CHECK_EQ_INT(save_with(f_profile, BB_BR_PROFILE), BBF_OK);
    CHECK_EQ_INT(save_with(f_goals, BB_BR_GOALS), BBF_OK);
    CHECK_EQ_INT(save_with(f_audience, BB_BR_AUDIENCE), BBF_OK);
    CHECK_EQ_INT(save_with(f_voice, BB_BR_VOICE), BBF_OK);
    CHECK_EQ_INT(save_with(f_visual, BB_BR_VISUAL), BBF_OK);
    CHECK_EQ_INT(save_with(f_pillars, BB_BR_PILLARS), BBF_OK);
    CHECK_EQ_INT(save_with(f_offers, BB_BR_OFFERS), BBF_OK);
    CHECK_EQ_INT(save_with(f_constraints, BB_BR_CONSTRAINTS), BBF_OK);
    {   /* content items that reference the pillars (the "plan" share): 4 / 3 / 2 / 1 */
        static bb_brand_profile pr;
        static const int per[4] = { 4, 3, 2, 1 };
        int k, n = 0;
        CHECK_EQ_INT(bb_brand_load(bb_content_svc(), &pr, &e), BBF_OK);
        for (k = 0; k < 4 && k < pr.npillars; k++)
            for (i = 0; i < per[k]; i++) {
                char doc[300], id[37], op[37];
                bbf_rev_ref ref;
                snprintf(doc, sizeof doc, "{\"title\":\"Episode %d\",\"stage\":\"draft\",\"pillar_id\":\"%s\"}", ++n, pr.pillars[k].id);
                BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
                CHECK_EQ_INT(bbf_entity_create(wa, &s1, "content_item", NULL, doc, id, &ref, op, &e), BBF_OK);
            }
        bb_brand_free(&pr);
    }
    {
        static bb_selftest_shot shots[] = {
            { "BRAND-01", 0, 0, 1600, 1000, 0, 0, 1, "W05-BRAND-01_overview" },
            { "BRAND-01", 1, 0, 1600, 1000, 0, 0, 0, "W05-BRAND-01_overview" },
            { "BRAND-01", 0, 1, 1600, 1000, 0, 0, 0, "W05-BRAND-01_overview" },
            { "BRAND-01", 1, 1, 1600, 1000, 0, 0, 0, "W05-BRAND-01_overview" },
            { "BRAND-01", 0, 0, 1280, 720, 0, 0, 0, "W05-BRAND-01_overview" },
            { "BRAND-01", 1, 0, 1280, 720, 0, 0, 0, "W05-BRAND-01_overview" },
            { "BRAND-01", 0, 1, 1280, 720, 0, 0, 0, "W05-BRAND-01_overview" },
            { "BRAND-01", 1, 1, 1280, 720, 0, 0, 1, "W05-BRAND-01_overview" },
            { "AUTH-04", 0, 0, 1600, 1000, 0, 0, 0, "W05-AUTH-04_business" },
            { "AUTH-04", 1, 1, 1600, 1000, 0, 0, 0, "W05-AUTH-04_business" },
            { "AUTH-04", 0, 1, 1280, 720, 0, 0, 0, "W05-AUTH-04_business" },
            { "AUTH-04", 1, 0, 1280, 720, 0, 0, 0, "W05-AUTH-04_business" },
        };
        char dir[600];
        snprintf(dir, sizeof dir, "%s", BB_UI_WINDOW_EVIDENCE);
        _mkdir(dir);
        _putenv_s("BB_UI_SELFTEST", "1");
        _putenv_s("BB_UI_SELFTEST_DIR", dir);
        bb_shell_selftest_shots(shots, (int)(sizeof shots / sizeof shots[0]));
        sh = bb_shell_create(&st, &e);
        CHECK(sh != NULL);
        if (!sh) return CHECK_DONE("test_ui_brand_window");
        rc = bb_shell_run(sh, &e);
        printf("ui_brand_window rc=%s %s dir=%s real_storage=1 fixture=0 server=none\n", bbf_status_name(rc), e.message, dir);
        CHECK_EQ_INT(rc, BBF_OK);
        bb_shell_destroy(sh);
        bb_shell_selftest_shots(NULL, 0);
    }
    bb_services_bind(NULL);
    bb_brand_reset_view();
    bbf_store_close(wa);
    return CHECK_DONE("test_ui_brand_window");
}
