/* BB-PRODUCT-I01 — integrated content workflow navigation on the REAL C storage (headless shell, no fixture service).
 * Navigation only: the engine / Foundation acceptance suites are not repeated here. Output: PNG evidence in
 * $BB_UI_EVIDENCE (I01_*.png).
 *  N01 PLAN-04 module entries: in the build -> enabled, open the module on THIS exact UUID (?cnt), never the newest item;
 *      not in the build -> disabled with "not in this build"; Publish stays Phase 07
 *  N02 return path: every module page names the exact item and "Back to content" opens work/content/<that uuid>
 *  N03 deleted item: no module entry; a module route for it states the deletion, nothing is opened in its place
 *  N04 another brand's item (unauthorized scope) and an unknown UUID: stated, never resolved to another item
 *  N05 malformed / foreign query: the router refuses it (nothing guessed)
 *  N06 restart recovery: the saved route restores the exact module + item (Director with or without a scene)
 *  N07 brand / workspace switch: scoped history (entity params and ?cnt) is dropped; an item read under the new scope is
 *      stated as another brand's, not substituted
 *  N08 module availability: each module route's state matches this configuration; the content resolver's states
 *  N09 (BB-PRODUCT-I02, QA01-F1) Subtitle Studio / Export tabs under ?cnt: a deleted, unknown or other-brand origin stops
 *      the page on every tab (nothing of any project is opened or shown under it); a live origin and the standalone
 *      route are unchanged; the SUB-02 route with ?cnt survives a restart. The engine-backed F1 cases (clean and dirty
 *      project of another item on the Studio and Export tabs, restart reopen / refusal, Back to content) run on the
 *      accepted engines in test_ui_product_live (L06, Windows CI) */
#include "bb_ui_testkit.h"
#include "bb_content.h"
#include "bb_nav.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include <stdio.h>
#include <string.h>
#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif
#ifndef BB_UI_EVIDENCE
#define BB_UI_EVIDENCE "."
#endif

#if defined(BB_ENG_DIRECTOR_STUDIO)
#define DIR_ROUTE "DIR-03"
#else
#define DIR_ROUTE "DIR-01"
#endif

static void snap(bb_shell *sh, const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/I01_%s.png", BB_UI_EVIDENCE, name);
    bb_shell_write_png(sh, path);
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
static const char *cur_id(bb_ui_state *st) { return bb_router_id(bb_router_current(&st->router)->index); }
static const bb_location *cur(bb_ui_state *st) { return bb_router_current(&st->router); }
static void bump(bbf_ui_context *ctx) { ctx->generation++; }

/* open PLAN-04 of id, press the module entry label, and expect the exact module route for id */
static void entry(bb_shell *sh, bb_ui_state *st, const char *id, const char *label_key, const char *route_id, int in_build, const char *title, const char *newest) {
    char p[96];
    snprintf(p, sizeof p, "work/content/%s", id);
    go(sh, st, "work/board");
    go(sh, st, p);
    CHECK(tree_has(sh, bb_t(sh, label_key)));
    if (!in_build) {
        CHECK(state_of(sh, bb_t(sh, label_key)) & CUI_A11Y_DISABLED);
        CHECK(tree_has(sh, bb_t(sh, "cnt.module_not_in_build")));
        return;
    }
    CHECK(!(state_of(sh, bb_t(sh, label_key)) & CUI_A11Y_DISABLED));
    CHECK(tk_click(sh, bb_t(sh, label_key)));
    tk_frames(sh, 6);
    CHECK(!strcmp(cur_id(st), route_id));
    CHECK(!strcmp(cur(st)->cnt, id));                                    /* the exact UUID is carried */
    if (!strcmp(route_id, "DIR-03")) CHECK(!strcmp(cur(st)->val[0], id));   /* Director's content key is the same item */
    CHECK(tree_has(sh, bb_t(sh, "nav.ctx.for")));
    CHECK(tree_has(sh, title));
    CHECK(!tree_has(sh, newest));                                         /* never the newest item in its place */
    CHECK(tree_has(sh, id));                                              /* the bar's accessible value is the UUID */
    /* N02 return path */
    CHECK(tk_click(sh, bb_t(sh, "nav.ctx.back")));
    tk_frames(sh, 6);
    CHECK(!strcmp(cur_id(st), "PLAN-04"));
    CHECK(!strcmp(cur(st)->val[0], id));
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
    bbf_scope sa, sb;
    char root[600], ws[37], ba[37], bbr[37], x[37], y[37], z[37], w[37], path[200], saved[256];
    int64_t rev;
    int dir_in = 0, media_in = 0, sub_in = 0;
    bb_nav_item it;

    setvbuf(stdout, NULL, _IONBF, 0);
    bbf_platform_init(NULL);
    bbf_mkdirs(BB_UI_EVIDENCE);
    snprintf(root, sizeof root, "%s/ui-product-nav-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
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
    if (!sh) return CHECK_DONE("test_ui_product_nav");
    cui_a11y_enable(tk_ui(sh), true);
    bb_services_bind(&ctx);

    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Kooch Travel Studio", ws, &e), BBF_OK);
    wa = bbf_store_open(&sc, ws, &e);
    CHECK(wa != NULL);
    if (!wa) return CHECK_DONE("test_ui_product_nav");
    CHECK_EQ_INT(bbf_brand_create(wa, "Kooch Travel", "fa", ba, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(wa, "Second Brand", "en", bbr, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, ba, &sa, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, bbr, &sb, &e), BBF_OK);
    /* x is the chosen item; y is created AFTER it (the newest); z is deleted; w is another brand's */
    CHECK_EQ_INT(bbf_content_create(wa, &sa, "Chalus road tea houses", x, &rev, &e), BBF_OK);
    CHECK_EQ_INT(bbf_content_create(wa, &sa, "Newest item on the board", y, &rev, &e), BBF_OK);
    CHECK_EQ_INT(bbf_content_create(wa, &sa, "Deleted desert reel", z, &rev, &e), BBF_OK);
    CHECK_EQ_INT(bbf_content_delete(wa, &sa, z, rev, &e), BBF_OK);
    CHECK_EQ_INT(bbf_content_create(wa, &sb, "Other brand item", w, &rev, &e), BBF_OK);
    ctx.workspace = wa;
    ctx.scope = sa;
    bump(&ctx);
    go(sh, &st, "work/board");

    /* ---- N08 module availability of this configuration */
    dir_in = bb_nav_module_available(sh, DIR_ROUTE);
    media_in = bb_nav_module_available(sh, "MEDIA-01");
    sub_in = bb_nav_module_available(sh, "SUB-01");
#ifdef BB_ENG_DIRECTOR_STUDIO
    CHECK(dir_in);
#else
    CHECK(!dir_in);
#endif
#ifdef BB_ENG_MEDIA_WORKFLOW
    CHECK(media_in);
#else
    CHECK(!media_in);
#endif
#ifdef BB_ENG_SUBTITLE_STUDIO
    CHECK(sub_in);
#else
    CHECK(!sub_in);
#endif
    printf("I01 configuration: director=%d media=%d subtitle=%d\n", dir_in, media_in, sub_in);
    /* the resolver: exact states, never another item */
    CHECK_EQ_INT(bb_nav_resolve(x, 1, &it), BB_NAV_LIVE);
    CHECK(!strcmp(it.id, x) && !strcmp(it.title, "Chalus road tea houses"));
    CHECK_EQ_INT(bb_nav_resolve(z, 1, &it), BB_NAV_DELETED);
    CHECK_EQ_INT(bb_nav_resolve(w, 1, &it), BB_NAV_OTHER_SCOPE);
    CHECK_EQ_INT(bb_nav_resolve("0b8c6f8e-2d1c-4a7e-9a8f-1c2d3e4f5a6b", 1, &it), BB_NAV_NOT_FOUND);
    CHECK_EQ_INT(bb_nav_resolve("0B8C6F8E-2D1C-4A7E-9A8F-1C2D3E4F5A6B", 1, &it), BB_NAV_INVALID);
    CHECK_EQ_INT(bb_nav_resolve("", 1, &it), BB_NAV_NONE);
    printf("I01-N08 done\n");

    /* ---- N01 / N02 entries and return paths */
    entry(sh, &st, x, "cnt.open_director", DIR_ROUTE, dir_in, "Chalus road tea houses", "Newest item on the board");
    if (dir_in) snap(sh, "PLAN-04_after_director_return");
    entry(sh, &st, x, "cnt.open_media", "MEDIA-01", media_in, "Chalus road tea houses", "Newest item on the board");
    entry(sh, &st, x, "cnt.open_subtitles", "SUB-01", sub_in, "Chalus road tea houses", "Newest item on the board");
    snprintf(path, sizeof path, "work/content/%s", x);
    go(sh, &st, path);
    {   /* BB-PRODUCT-INT05: Publishing (#120) is part of the product; "Publish" opens the Post Composer (SOC-03) on this
         * exact live item (bb_publish_request), so it is enabled here (it was the disabled Phase 07 entry before) */
        unsigned sp = state_of(sh, bb_t(sh, "cnt.open_publish"));
        CHECK(sp != 0xFFFFFFFFu && !(sp & CUI_A11Y_DISABLED));
    }
    snap(sh, "PLAN-04_entries");
    if (media_in) {
        snprintf(path, sizeof path, "media?cnt=%s", x);
        go(sh, &st, path);
        CHECK(tree_has(sh, "Chalus road tea houses"));
        CHECK(tree_has(sh, bb_t(sh, "ma.nohost.title")));               /* availability state stated with the item */
        snap(sh, "MEDIA-01_for_item");
    }
    if (sub_in) {
        snprintf(path, sizeof path, "subtitles?cnt=%s", x);
        go(sh, &st, path);
        snap(sh, "SUB-01_for_item");
    }
    if (dir_in) {
        snprintf(path, sizeof path, "director/%s/scene/:scene?cnt=%s", x, x);
        go(sh, &st, path);
        snap(sh, "DIR-03_for_item");
    }
    printf("I01-N01/N02 done\n");

    /* ---- N03 deleted item */
    snprintf(path, sizeof path, "work/content/%s", z);
    go(sh, &st, path);
    if (media_in) {
        /* PLAN-04 of a deleted item offers no enabled module entry (disabled with the reason, or no entry at all) */
        CHECK(state_of(sh, bb_t(sh, "cnt.open_media")) == 0xFFFFFFFFu || (state_of(sh, bb_t(sh, "cnt.open_media")) & CUI_A11Y_DISABLED));
        snap(sh, "PLAN-04_deleted_item");
        snprintf(path, sizeof path, "media?cnt=%s", z);
        go(sh, &st, path);
        CHECK(tree_has(sh, bb_t(sh, "nav.ctx.deleted")));
        CHECK(!tree_has(sh, bb_t(sh, "ma.ctx.all")));                  /* no library, no import for it */
        CHECK(!tree_has(sh, "Newest item on the board"));
        snap(sh, "MEDIA-01_deleted_item");
    }
    if (dir_in) {
        snprintf(path, sizeof path, "director/%s/scene/:scene?cnt=%s", z, z);
        go(sh, &st, path);
        CHECK(tree_has(sh, bb_t(sh, "nav.ctx.deleted")));
        CHECK(!tree_has(sh, bb_t(sh, "ds.new_scene")));                /* nothing is created for a deleted item */
    }
    if (sub_in) {
        snprintf(path, sizeof path, "subtitles?cnt=%s", z);
        go(sh, &st, path);
        CHECK(tree_has(sh, bb_t(sh, "nav.ctx.deleted")));
    }
    printf("I01-N03 done\n");

    /* ---- N04 unauthorized scope and unknown id */
    if (media_in || sub_in || dir_in) {
        const char *probe = media_in ? "media?cnt=%s" : sub_in ? "subtitles?cnt=%s" : NULL;
        if (probe) {
            snprintf(path, sizeof path, probe, w);
            go(sh, &st, path);
            CHECK(tree_has(sh, bb_t(sh, "nav.ctx.other_scope")));
            CHECK(!tree_has(sh, "Other brand item"));                  /* another brand's data is not shown */
            CHECK(tree_has(sh, bb_t(sh, "cnt.to_board")));
            snprintf(path, sizeof path, probe, "0b8c6f8e-2d1c-4a7e-9a8f-1c2d3e4f5a6b");
            go(sh, &st, path);
            CHECK(tree_has(sh, bb_t(sh, "nav.ctx.not_found")));
            CHECK(!tree_has(sh, "Newest item on the board"));
            snap(sh, "module_not_found_item");
        }
        if (dir_in) {
            snprintf(path, sizeof path, "director/%s/scene/:scene?cnt=%s", w, w);
            go(sh, &st, path);
            CHECK(tree_has(sh, bb_t(sh, "nav.ctx.other_scope")));
        }
    }
    printf("I01-N04 done\n");

    /* ---- N09 (I02 F1) Subtitle Studio / Export tabs: a non-live origin stops the page; live and standalone unchanged */
    if (sub_in) {
        static const char *const tabs[2] = { "subtitles/%s?cnt=%s", "subtitles/%s/export?cnt=%s" };
        const char *bad[3], *why[3];
        const char *proj = "5d0c1a2b-3c4d-4e5f-8a6b-7c8d9e0f1a2b";   /* names no stored project */
        int t, b;
        bad[0] = z; why[0] = "nav.ctx.deleted";
        bad[1] = w; why[1] = "nav.ctx.other_scope";
        bad[2] = "0b8c6f8e-2d1c-4a7e-9a8f-1c2d3e4f5a6b"; why[2] = "nav.ctx.not_found";
        for (t = 0; t < 2; t++) {
            for (b = 0; b < 3; b++) {
                snprintf(path, sizeof path, tabs[t], proj, bad[b]);
                go(sh, &st, path);
                CHECK(!strcmp(cur_id(&st), t ? "SUB-04" : "SUB-02"));
                CHECK(!strcmp(cur(&st)->cnt, bad[b]));
                CHECK(tree_has(sh, bb_t(sh, why[b])));                     /* the item is stated */
                CHECK(!tree_has(sh, bb_t(sh, "ss.nohost.title")));         /* and the page stops there (every tab) */
                CHECK(!tree_has(sh, "Newest item on the board"));
                CHECK(!tree_has(sh, "Other brand item"));
            }
            snprintf(path, sizeof path, tabs[t], proj, x);                /* a live origin: the module's own state follows */
            go(sh, &st, path);
            CHECK(tree_has(sh, "Chalus road tea houses"));
            CHECK(tree_has(sh, bb_t(sh, "ss.nohost.title")));
            if (!t) snap(sh, "SUB-02_for_item");
        }
        snprintf(path, sizeof path, "subtitles/%s/export?cnt=%s", proj, z);
        go(sh, &st, path);
        snap(sh, "SUB-04_deleted_item");
        snprintf(path, sizeof path, "subtitles/%s", proj);               /* standalone (no ?cnt): unchanged */
        go(sh, &st, path);
        CHECK(tree_has(sh, bb_t(sh, "ss.nohost.title")));
        CHECK(!tree_has(sh, bb_t(sh, "nav.ctx.for")));
        {   bb_router r2;                                                   /* restart: the Studio route keeps its item */
            snprintf(path, sizeof path, "subtitles/%s?cnt=%s", proj, x);
            go(sh, &st, path);
            CHECK(bb_router_save(&st.router, saved, sizeof saved) > 0);
            bb_router_init(&r2, BBF_LOCALE_EN);
            CHECK_EQ_INT(bb_router_restore(&r2, saved, &e), BBF_OK);
            CHECK(!strcmp(bb_router_id(bb_router_current(&r2)->index), "SUB-02"));
            CHECK(!strcmp(bb_router_current(&r2)->cnt, x));
            CHECK(!strcmp(bb_router_current(&r2)->val[0], proj));
        }
    }
    printf("I02-N09 done\n");

    /* ---- N05 router: only ?cnt=<canonical uuid> */
    {
        bb_location l;
        snprintf(path, sizeof path, "media?cnt=%s", x);
        CHECK_EQ_INT(bb_router_match(path, &l), BBF_OK);
        CHECK(!strcmp(l.cnt, x));
        CHECK_EQ_INT(bb_router_match("media?cnt=not-a-uuid", &l), BBF_E_NOT_FOUND);
        CHECK_EQ_INT(bb_router_match("media?cnt=0B8C6F8E-2D1C-4A7E-9A8F-1C2D3E4F5A6B", &l), BBF_E_NOT_FOUND);
        snprintf(path, sizeof path, "media?asset=%s", x);
        CHECK_EQ_INT(bb_router_match(path, &l), BBF_E_NOT_FOUND);
        CHECK_EQ_INT(bb_router_match("media", &l), BBF_OK);
        CHECK(!l.cnt[0]);
        CHECK(bb_router_navigate_ctx(&st.router, "MEDIA-01", NULL, 0, "nope", &e) == BBF_E_ARG);
    }
    printf("I01-N05 done\n");

    /* ---- N06 restart recovery: the saved ui.route value restores the exact module + item */
    {
        static const char *const pats[] = { "director/%s/scene/:scene?cnt=%s", "media?cnt=%s", "subtitles?cnt=%s" };
        const int in[] = { dir_in && !strcmp(DIR_ROUTE, "DIR-03"), media_in, sub_in };
        int k;
        for (k = 0; k < 3; k++) {
            bb_router r2;
            if (!in[k]) continue;
            snprintf(path, sizeof path, pats[k], x, x);
            go(sh, &st, path);
            CHECK(bb_router_save(&st.router, saved, sizeof saved) > 0);
            CHECK(strstr(saved, x) != NULL);
            bb_router_init(&r2, BBF_LOCALE_EN);
            CHECK_EQ_INT(bb_router_restore(&r2, saved, &e), BBF_OK);
            CHECK(!strcmp(bb_router_current(&r2)->cnt, x));
            CHECK(!strcmp(bb_router_current(&r2)->path, path));
            /* the restored route renders the exact item */
            CHECK_EQ_INT(bb_router_restore(&st.router, saved, &e), BBF_OK);
            tk_frames(sh, 6);
            CHECK(tree_has(sh, "Chalus road tea houses"));
            CHECK(!tree_has(sh, "Newest item on the board"));
        }
        if (dir_in && !strcmp(DIR_ROUTE, "DIR-03")) {   /* a scene route of a stored scene restores too; an unknown scene is stated */
            bb_router r2;
            snprintf(path, sizeof path, "director/%s/scene/%s?cnt=%s", x, y, x);   /* y is not a scene of x */
            snprintf(saved, sizeof saved, "bb-route/1|en|/%s", path);
            bb_router_init(&r2, BBF_LOCALE_EN);
            CHECK_EQ_INT(bb_router_restore(&r2, saved, &e), BBF_OK);
            CHECK(!strcmp(bb_router_current(&r2)->val[1], y));
            /* a partial route without the content key is not restorable (nothing to resolve) */
            CHECK(bb_router_restore(&r2, "bb-route/1|en|/director/:id/scene/:scene", &e) != BBF_OK);
        }
    }
    printf("I01-N06 done\n");

    /* ---- N07 brand switch: scoped history dropped; an old item under the new scope is stated, not substituted */
    {
        bb_location keep;
        int k, reach = 0;
        go(sh, &st, "home");
        snprintf(path, sizeof path, "work/content/%s", x);
        go(sh, &st, path);
        if (media_in) { snprintf(path, sizeof path, "media?cnt=%s", x); go(sh, &st, path); }
        CHECK_EQ_INT(bb_router_match("home", &keep), BBF_OK);
        CHECK(bb_router_drop_scoped(&st.router, &keep) >= 1);
        for (k = 0; k < st.router.count; k++) if (strstr(st.router.hist[k].path, x)) reach++;
        CHECK_EQ_INT(reach, 0);
        ctx.scope = sb;
        bump(&ctx);
        CHECK_EQ_INT(bb_nav_resolve(x, 1, &it), BB_NAV_OTHER_SCOPE);
        CHECK_EQ_INT(bb_nav_resolve(w, 1, &it), BB_NAV_LIVE);
        if (media_in) {
            snprintf(path, sizeof path, "media?cnt=%s", x);
            go(sh, &st, path);
            CHECK(tree_has(sh, bb_t(sh, "nav.ctx.other_scope")));
            CHECK(!tree_has(sh, "Other brand item"));
            snap(sh, "MEDIA-01_after_brand_switch");
        }
        ctx.scope = sa;
        bump(&ctx);
    }
    printf("I01-N07 done\n");

    ctx.workspace = NULL;
    bump(&ctx);
    tk_frames(sh, 2);
    bb_shell_destroy(sh);
    bbf_store_close(wa);
    printf("ui_product_nav=checked real_storage=1 fixture=0 server=none director=%d media=%d subtitle=%d\n", dir_in, media_in, sub_in);
    return CHECK_DONE("test_ui_product_nav");
}
