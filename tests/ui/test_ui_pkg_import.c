/* PRV-R02 acceptance probe (PRV-004 / PRV-008 / central PRV-002 UI): the Packages page driven through its accessible
 * controls (CUI input + accessibility tree, the same path the Win32 backend feeds) on a REAL package manager bound
 * through bbf_ui_context exactly as the composition root binds it. Packages are REAL signed fixture packages
 * (tests/packages/pkg_fixture.c: test-* keys from fixed seeds, never production trust).
 *
 * Part 1 (every configuration): fresh registry -> empty state WITH the visible import entry; plan of a folder.
 * Part 2 (TEST-trust package manager: the engineering configurations, where bb_packages is BBF_PKG_TEST_TRUST): import
 *   through the UI in dependency order on one Job Center job; the list refreshes with no restart (PRV-008); a package
 *   signed by an untrusted key is refused by the import service (registry unchanged); missing dependency refused in the
 *   plan; duplicate re-import is "already installed"; remove refused while a dependent exists (the registry names it),
 *   then remove in order; an external module-specific install path (what the Director / Subtitle kits do: bbf_pkg_import
 *   on their own job) is reflected only through bb_pkg_notify_changed - reproduces the owner's stale list and proves the
 *   fix. In a production-trust configuration the same import is refused (UNTRUSTED) and nothing is installed.
 * Part 3 (labelled fixture service): a list read in flight while a mutation ends is re-read; a batch import cancelled
 *   inside a package ends CANCELLED, notifies the registry change and says what was imported before the cancel.
 * Evidence: SET-02 PNGs EN/FA x dark/light of the empty state with the import entry and of a plan. */
#include "bb_ui_testkit.h"
#include "bb_services.h"
#include "bb_pkg_import.h"
#include "bbf_check.h"
#include "pkg_fixture.h"
#include "bbf/bbf_net.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include <stdlib.h>

#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif
enum { K_LIST = 0, K_IMPORT = 4, K_SCAN = 5, K_REMOVE = 6 };

static int wait_done(bb_shell *sh, int kind, int ms) {
    int t;
    for (t = 0; t < ms; t += 10) {
        bb_shell_frame(sh, 1.0 / 60);
        if (bb_op_state(kind) != BB_PEND_PENDING && bb_op_state(kind) != BB_PEND_IDLE) return 1;
        bbf_sleep_ms(10);
    }
    return 0;
}
/* the registry list as shown: wait until the list read finished (it restarts on its own after a change) */
static int list_settled(bb_shell *sh) {
    int t;
    for (t = 0; t < 1000; t++) {
        bb_shell_frame(sh, 1.0 / 60);
        if (bb_op_state(K_LIST) == BB_PEND_DONE) { tk_frames(sh, 2); return 1; }
        bbf_sleep_ms(10);
    }
    return 0;
}
static int row_shown(bb_shell *sh, const char *id, const char *ver) {
    char nm[200];
    snprintf(nm, sizeof nm, "%s: %s %s", bb_t(sh, "pkg.remove"), id, ver);
    return tk_find(sh, nm, NULL) >= 0;
}
static void png(bb_shell *sh, const char *name) {
    char path[600];
    snprintf(path, sizeof path, "%s/%s.png", BB_UI_EVIDENCE, name);
    CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);
}
static void looks(bb_shell *sh, bb_ui_state *st, const char *what) {
    int theme, loc;
    for (theme = 0; theme < 2; theme++)
        for (loc = 0; loc < 2; loc++) {
            char name[160];
            bb_theme_cancel(&st->theme);
            bb_theme_set_mode(&st->theme, theme ? BBF_THEME_LIGHT : BBF_THEME_DARK);
            bb_ui_state_apply_theme(st, NULL);
            bb_ui_state_set_locale(st, loc ? BBF_LOCALE_FA : BBF_LOCALE_EN);
            tk_frames(sh, 20);
            snprintf(name, sizeof name, "SET-02_%s-%s_1600x1800_%s", loc ? "fa" : "en", theme ? "light" : "dark", what);
            png(sh, name);
        }
    bb_theme_cancel(&st->theme);
    bb_theme_set_mode(&st->theme, BBF_THEME_DARK);
    bb_ui_state_apply_theme(st, NULL);
    bb_ui_state_set_locale(st, BBF_LOCALE_EN);
    tk_frames(sh, 5);
}

/* ---------------- part 3 fixtures */
static volatile int fx_hold_list, fx_list_calls, fx_import_calls, fx_block_import;
static int fx_installed;   /* what the fixture registry "holds": 0 nothing, 1 one package */
static char *fx_list(void *pm, bbf_error *e) {
    int mine = fx_installed;   /* snapshot when the read starts: a later change is not in this result */
    (void)pm; (void)e;
    fx_list_calls++;
    while (fx_hold_list) bbf_sleep_ms(2);
    return bbf_strdup(mine ? "{\"packages\":[{\"id\":\"bb.fx.one\",\"version\":\"1.0.0\",\"state\":\"installed\",\"active\":true,\"kind\":\"font\"}]}"
                           : "{\"packages\":[]}");
}
static int fx_import(void *pm, const char *dir, const char *id, const char *v, const bbf_progress *pr, bbf_error *e) {
    (void)pm; (void)dir; (void)v;
    fx_import_calls++;
    if (pr && pr->report) pr->report(pr->user, 0.5, "half");
    if (fx_block_import && !strcmp(id, "bb.fx.two")) {
        while (!(pr && pr->cancel && *pr->cancel)) bbf_sleep_ms(2);
        return bbf_err(e, BBF_CANCELLED, "pkg", "cancelled");
    }
    return BBF_OK;
}
static int fx_dummy_pm = 1;

int main(void) {
    bbf_error e;
    bbf_jobs_config jc;
    bbf_jobs *js;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bbf_paths p;
    bbf_store_config sc;
    bbf_pkg_config pc;
    bbf_pkgmgr *pm;
    fx_key kd, krogue;
    char root[600], repo[800], d[900], msha[65], *list;
    int test_trust;
    static const char font_ttf[] = "fixture font bytes", tpl_json[] = "{\"template\":1}";
    fx_entry ff[1] = { { "fonts/a.ttf", font_ttf, sizeof font_ttf - 1 } };
    fx_entry ft[1] = { { "tpl/a.json", tpl_json, sizeof tpl_json - 1 } };

    setvbuf(stdout, NULL, _IONBF, 0);
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/ui-pkgi-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
    CHECK(bbf_mkdirs(root) == BBF_OK);
    CHECK(bbf_paths_init(&p, root, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER);
    sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS);
    sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    BBF_STRUCT_INIT_HEADER(pc, bbf_pkg_config, 1);
    pc.packages_root = bbf_root(&p, BBF_ROOT_PACKAGES);
    pc.temp_root = sc.temp_root;
    pc.platform = bbf_platform_tag();
    pc.core_api = BBF_CORE_API_VERSION;
    CHECK_EQ_INT(bbf_pkgreg_bind_storage(pc.packages_root, &e), BBF_OK);
    pm = bbf_pkg_open(&pc, &e);
    CHECK(pm != NULL);
    if (pm) CHECK_EQ_INT(bbf_pkg_bind_storage(pm, &sc, &e), BBF_OK);
    list = pm ? bbf_pkg_list_json(pm, &e) : NULL;
    test_trust = list && strstr(list, "\"trust_mode\":\"test-fixture\"") != NULL;
    bbf_free(list);
    printf("package manager trust: %s\n", test_trust ? "engineering TEST trust" : "production");

    /* real signed fixture packages. Folder names sort the dependent FIRST, so the order is the planner's work */
    fx_key_make(&kd, "test-ui-import", 41);
    fx_key_make(&krogue, "test-ui-rogue", 42);
    snprintf(repo, sizeof repo, "%s/repo", root);
    snprintf(d, sizeof d, "%s/good/a-template", repo); bbf_mkdirs(d);
    CHECK_EQ_INT(fx_package(d, &kd, "bb.tpl.ui", "1.0.0", "template-pack", "\"dependencies\":[{\"id\":\"bb.font.ui\",\"version\":\"^1.0.0\"}],", ft, 1, msha), BBF_OK);
    snprintf(d, sizeof d, "%s/good/b-font", repo); bbf_mkdirs(d);
    CHECK_EQ_INT(fx_package(d, &kd, "bb.font.ui", "1.0.0", "font", "", ff, 1, msha), BBF_OK);
    snprintf(d, sizeof d, "%s/rogue", repo); bbf_mkdirs(d);
    CHECK_EQ_INT(fx_package(d, &krogue, "bb.rogue.ui", "1.0.0", "font", "", ff, 1, msha), BBF_OK);   /* untrusted signer */
    snprintf(d, sizeof d, "%s/missing", repo); bbf_mkdirs(d);
    CHECK_EQ_INT(fx_package(d, &kd, "bb.miss.ui", "1.0.0", "font", "\"dependencies\":[{\"id\":\"bb.nowhere\",\"version\":\"^1.0.0\"}],", ff, 1, msha), BBF_OK);
    snprintf(d, sizeof d, "%s/external", repo); bbf_mkdirs(d);
    CHECK_EQ_INT(fx_package(d, &kd, "bb.kit.ui", "1.0.0", "font", "", ff, 1, msha), BBF_OK);

    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 2;
    js = bbf_jobs_new(&jc, &e);
    BBF_STRUCT_INIT_HEADER(ctx, bbf_ui_context, 1);
    ctx.pkgmgr = pm;
    ctx.generation = 1;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.jobs = js;
    svc.context = &ctx;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    bb_services_bind(st.svc.context);
    st.reduce_motion = 1;
    st.reduce_motion_follow_os = 0;
    sh = bb_shell_create_headless(&st, 1600, 1800, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh || !pm || !js) return CHECK_DONE("test_ui_pkg_import");
    cui_a11y_enable(tk_ui(sh), true);

    /* ================= part 1: fresh registry, the import entry is visible in the empty state */
    bb_router_navigate_id(&st.router, "SET-02", NULL, 0, &e);
    CHECK(list_settled(sh));
    CHECK(tk_find(sh, bb_t(sh, "pkg.none"), NULL) >= 0);
    CHECK(tk_find_ex(sh, bb_t(sh, "pkgi.title"), 0, 1, NULL) >= 0);
    CHECK(tk_find(sh, bb_t(sh, "pkgi.path"), NULL) >= 0);
    CHECK(tk_find(sh, bb_t(sh, "pkgi.check"), NULL) >= 0);
    CHECK_EQ_INT(sh->pkg_rows_shown, 0);
    looks(sh, &st, "empty-import-entry");

    snprintf(d, sizeof d, "%s/good", repo);
    bb_pkg_import_set_path(d);
    tk_frames(sh, 2);
    CHECK(tk_click(sh, bb_t(sh, "pkgi.check")));
    CHECK(wait_done(sh, K_SCAN, 10000));
    CHECK_EQ_INT(bb_op_state(K_SCAN), BB_PEND_DONE);
    tk_frames(sh, 3);
    CHECK_EQ_INT(sh->pkg_plan_ready, 2);
    CHECK_EQ_INT(sh->pkg_plan_refused, 0);
    looks(sh, &st, "plan");

    if (test_trust) {
        uint64_t rev0;
        /* the fixture signer is trusted the way an engineering key is (the central import adds only the PINNED
         * engineering keys itself; this fixture key is not one of them, so the test grants it explicitly) */
        CHECK_EQ_INT(bbf_pkg_trust_add(pm, kd.id, kd.pub, "data,model,asset", &e), BBF_OK);
        /* ================= part 2: import through the UI */
        rev0 = bb_pkg_registry_revision();
        CHECK(tk_click(sh, bb_t(sh, "pkgi.import")));
        CHECK(wait_done(sh, K_IMPORT, 30000));
        CHECK_EQ_INT(bb_op_state(K_IMPORT), BB_PEND_DONE);
        CHECK(bb_pkg_registry_revision() > rev0);                       /* the import ended: registry change notified */
        CHECK(!strcmp(bb_pkg_last_change_origin(), "central-import"));
        CHECK_EQ_INT(bbf_pkg_active(pm, "bb.font.ui", NULL, 0, NULL, 0), 1);
        CHECK_EQ_INT(bbf_pkg_active(pm, "bb.tpl.ui", NULL, 0, NULL, 0), 1);
        CHECK(list_settled(sh));                                        /* PRV-008: same session, no restart */
        CHECK(row_shown(sh, "bb.font.ui", "1.0.0"));
        CHECK(row_shown(sh, "bb.tpl.ui", "1.0.0"));
        CHECK_EQ_INT(sh->pkg_rows_shown, 2);
        CHECK(tk_find_ex(sh, bb_t(sh, "pkgi.done"), 0, 1, NULL) >= 0);
        png(sh, "SET-02_en-dark_1600x1800_imported");
        printf("imported through the UI: bb.font.ui 1.0.0, bb.tpl.ui 1.0.0 (dependency first); list refreshed in-session\n");

        /* duplicate: planning the same folder again says already installed, nothing to import */
        CHECK(tk_click(sh, bb_t(sh, "pkgi.check_again")));
        CHECK(wait_done(sh, K_SCAN, 10000));
        tk_frames(sh, 3);
        CHECK_EQ_INT(sh->pkg_plan_ready, 0);
        CHECK(tk_find_ex(sh, "bb.font.ui 1.0.0", 0, 0, NULL) >= 0);

        /* untrusted signature: the plan cannot know, the verified import service refuses; nothing is installed */
        snprintf(d, sizeof d, "%s/rogue", repo);
        bb_pkg_import_set_path(d);
        CHECK(tk_click(sh, bb_t(sh, "pkgi.check")));
        CHECK(wait_done(sh, K_SCAN, 10000));
        tk_frames(sh, 3);
        CHECK_EQ_INT(sh->pkg_plan_ready, 1);
        CHECK(tk_click(sh, bb_t(sh, "pkgi.import")));
        CHECK(wait_done(sh, K_IMPORT, 30000));
        CHECK_EQ_INT(bb_op_state(K_IMPORT), BB_PEND_FAILED);
        printf("untrusted signer refused: %s\n", bb_op_message(K_IMPORT));
        CHECK(strstr(bb_op_message(K_IMPORT), "bb.rogue.ui") != NULL);
        CHECK_EQ_INT(bbf_pkg_active(pm, "bb.rogue.ui", NULL, 0, NULL, 0), 0);
        CHECK(tk_find_ex(sh, bb_t(sh, "pkgi.failed"), 0, 1, NULL) >= 0);
        CHECK(tk_find(sh, bb_t(sh, "path.retry"), NULL) >= 0);           /* retry = plan again, then import */
        CHECK(list_settled(sh));
        CHECK_EQ_INT(sh->pkg_rows_shown, 2);

        /* missing dependency: refused in the plan with the dependency named; Import stays disabled */
        snprintf(d, sizeof d, "%s/missing", repo);
        bb_pkg_import_set_path(d);
        CHECK(tk_click(sh, bb_t(sh, "pkgi.check")));
        CHECK(wait_done(sh, K_SCAN, 10000));
        tk_frames(sh, 3);
        CHECK_EQ_INT(sh->pkg_plan_ready, 0);
        CHECK_EQ_INT(sh->pkg_plan_refused, 1);
        CHECK(tk_click(sh, bb_t(sh, "pkgi.import")));                  /* disabled: nothing starts */
        tk_frames(sh, 3);
        CHECK_EQ_INT(bb_op_state(K_IMPORT), BB_PEND_IDLE);

        /* remove: the font is needed by the template -> the registry refuses and names the dependent */
        {
            char nm[200];
            snprintf(nm, sizeof nm, "%s: bb.font.ui 1.0.0", bb_t(sh, "pkg.remove"));
            CHECK(tk_click(sh, nm));
            tk_frames(sh, 2);
            CHECK(tk_click(sh, bb_t(sh, "pkg.remove_yes")));
            CHECK(wait_done(sh, K_REMOVE, 20000));
            printf("remove font while the template needs it: refused (%s)\n", bb_op_message(K_REMOVE));
            CHECK_EQ_INT(bb_op_state(K_REMOVE), BB_PEND_FAILED);
            CHECK_EQ_INT(bbf_pkg_active(pm, "bb.font.ui", NULL, 0, NULL, 0), 1);
            tk_frames(sh, 3);
            CHECK(tk_find_ex(sh, bb_t(sh, "pkg.op_refused"), 0, 1, NULL) >= 0);
            /* the template first, then the font: both rows disappear without a restart */
            snprintf(nm, sizeof nm, "%s: bb.tpl.ui 1.0.0", bb_t(sh, "pkg.remove"));
            CHECK(list_settled(sh));
            CHECK(tk_click(sh, nm));
            tk_frames(sh, 2);
            CHECK(tk_click(sh, bb_t(sh, "pkg.remove_yes")));
            CHECK(wait_done(sh, K_REMOVE, 20000));
            CHECK_EQ_INT(bb_op_state(K_REMOVE), BB_PEND_DONE);
            CHECK(list_settled(sh));
            CHECK(!row_shown(sh, "bb.tpl.ui", "1.0.0"));
            CHECK_EQ_INT(bbf_pkg_active(pm, "bb.tpl.ui", NULL, 0, NULL, 0), 0);
            CHECK_EQ_INT(sh->pkg_rows_shown, 1);
        }

        /* PRV-008 reproduction: a module-specific install path (the kits call bbf_pkg_import on their own job) changes
         * the registry while SET-02 shows a finished list. Without a notification the list keeps the old snapshot
         * (the owner's observation); bb_pkg_notify_changed - which the kits now call - re-reads it at once. */
        {
            int before = sh->pkg_rows_shown, k;
            snprintf(d, sizeof d, "%s/external", repo);
            CHECK(list_settled(sh));
            CHECK_EQ_INT(bbf_pkg_import(pm, d, "bb.kit.ui", "1.0.0", NULL, &e), BBF_OK);
            for (k = 0; k < 30; k++) { bb_shell_frame(sh, 1.0 / 60); bbf_sleep_ms(5); }
            CHECK_EQ_INT(sh->pkg_rows_shown, before);                   /* the stale snapshot (baseline behaviour) */
            CHECK(!row_shown(sh, "bb.kit.ui", "1.0.0"));
            bb_pkg_notify_changed("director-kit");
            CHECK(list_settled(sh));
            CHECK(row_shown(sh, "bb.kit.ui", "1.0.0"));
            CHECK_EQ_INT(sh->pkg_rows_shown, before + 1);
            printf("external kit install: stale without notification (%d rows), refreshed after notify (%d rows)\n", before, sh->pkg_rows_shown);
        }
    } else {
        /* production trust: fixture signers are never trusted; the import is refused and nothing is installed */
        CHECK(tk_click(sh, bb_t(sh, "pkgi.import")));
        CHECK(wait_done(sh, K_IMPORT, 30000));
        CHECK_EQ_INT(bb_op_state(K_IMPORT), BB_PEND_FAILED);
        CHECK_EQ_INT(bbf_pkg_active(pm, "bb.font.ui", NULL, 0, NULL, 0), 0);
        printf("production trust: import refused (%s); real-import section NOT RUN in this configuration\n", bb_op_message(K_IMPORT));
    }

    /* ================= part 3: labelled fixture service (race and cancel are timing paths the real manager is too fast for) */
    {
        bb_pkg_service fx;
        int calls;
        uint64_t rev;
        CHECK_EQ_INT(bb_ops_quiesce(5000), BBF_OK);
        memset(&fx, 0, sizeof fx);
        fx.pm = &fx_dummy_pm;
        fx.fixture = "Test fixture - not a real package registry";
        fx.list_json = fx_list;
        fx.import_dir = fx_import;
        bb_services_set(&fx, NULL);
        tk_frames(sh, 3);
        /* a list read in flight while a mutation ends: its pre-change result is replaced by a fresh read */
        CHECK(list_settled(sh));
        fx_hold_list = 1;
        bb_pkg_notify_changed("test-before");
        tk_frames(sh, 3);
        CHECK_EQ_INT(bb_op_state(K_LIST), BB_PEND_PENDING);
        calls = fx_list_calls;
        fx_installed = 1;                       /* the mutation lands while the read holds the old snapshot */
        bb_pkg_notify_changed("test-mutation");
        fx_hold_list = 0;
        CHECK(list_settled(sh));
        tk_frames(sh, 5);
        CHECK(list_settled(sh));
        CHECK(fx_list_calls >= calls + 1);      /* re-read after the stale one */
        CHECK_EQ_INT(sh->pkg_rows_shown, 1);
        printf("in-flight list: re-read after a mutation ended during the read (%d reads)\n", fx_list_calls);

        /* a batch import cancelled inside its second package */
        {
            char dd[900];
            snprintf(dd, sizeof dd, "%s/fx", repo);
            bbf_mkdirs(dd);
            CHECK_EQ_INT(fx_package(dd, &kd, "bb.fx.two", "1.0.0", "font", "\"dependencies\":[{\"id\":\"bb.fx.zero\",\"version\":\"^1.0.0\"}],", ff, 1, msha), BBF_OK);
            CHECK_EQ_INT(fx_package(dd, &kd, "bb.fx.zero", "1.0.0", "font", "", ff, 1, msha), BBF_OK);
            bb_pkg_import_set_path(dd);
            tk_frames(sh, 2);
            if (tk_find(sh, bb_t(sh, "pkgi.check"), NULL) < 0) {   /* diagnostics: what the page exposes */
                const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
                int q;
                for (q = 0; t && q < t->count; q++) if (t->nodes[q].name) fprintf(stderr, "  a11y: %s [%.0f,%.0f %.0fx%.0f]\n", t->nodes[q].name, t->nodes[q].rect.x, t->nodes[q].rect.y, t->nodes[q].rect.w, t->nodes[q].rect.h);
            }
            CHECK(tk_click(sh, bb_t(sh, "pkgi.check")));
            CHECK(wait_done(sh, K_SCAN, 10000));
            tk_frames(sh, 3);
            CHECK_EQ_INT(sh->pkg_plan_ready, 2);
            fx_block_import = 1;
            rev = bb_pkg_registry_revision();
            CHECK(tk_click(sh, bb_t(sh, "pkgi.import")));
            {
                int t;
                for (t = 0; t < 500 && fx_import_calls < 2; t++) { bb_shell_frame(sh, 1.0 / 60); bbf_sleep_ms(5); }
            }
            CHECK_EQ_INT(bb_op_state(K_IMPORT), BB_PEND_PENDING);
            {   /* the pending surface wakes the headless shell on its own cadence: give it real time */
                int t;
                for (t = 0; t < 60; t++) { bb_shell_frame(sh, 1.0 / 60); bbf_sleep_ms(10); }
            }
            if (getenv("BB_TEST_DUMP")) {
                const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
                int q;
                fprintf(stderr, "scan state %d\n", bb_op_state(K_SCAN));
                for (q = 0; t && q < t->count; q++) if (t->nodes[q].name) fprintf(stderr, "  a11y: %s\n", t->nodes[q].name);
            }
            CHECK(tk_find_ex(sh, bb_t(sh, "pkgi.importing"), 0, 1, NULL) >= 0);   /* progress names the package being imported */
            png(sh, "SET-02_en-dark_1600x1800_importing");
            CHECK(tk_click(sh, bb_t(sh, "common.cancel")));
            CHECK(wait_done(sh, K_IMPORT, 10000));
            {
                int t;   /* the cancelled job still reports its end: wait until it is collected */
                for (t = 0; t < 500 && bb_pkg_registry_revision() == rev; t++) { bb_shell_frame(sh, 1.0 / 60); bbf_sleep_ms(5); }
            }
            CHECK_EQ_INT(bb_op_state(K_IMPORT), BB_PEND_CANCELLED);
            CHECK(bb_pkg_registry_revision() > rev);                  /* a cancelled mutation still notifies */
            tk_frames(sh, 3);
            CHECK(tk_find_ex(sh, bb_t(sh, "pkgi.cancelled_after"), 0, 1, NULL) >= 0);
            printf("cancel inside the second package: CANCELLED, change notified, imported before cancel shown\n");
            fx_block_import = 0;
        }
        bb_services_set(NULL, NULL);
    }

    CHECK_EQ_INT(bb_ops_quiesce(5000), BBF_OK);
    bb_shell_destroy(sh);
    bb_services_bind(NULL);
    bbf_jobs_free(js);
    bbf_pkg_close(pm);
    bbf_rmtree(root);
    return CHECK_DONE("test_ui_pkg_import");
}
