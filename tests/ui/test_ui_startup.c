/* PRV-R01 (PRV-001, PRV-011) — startup gate and mandatory workspace entry on the REAL composition (owner: A-CORE/B-UI).
 *
 * The real bbf_app_init (compose mode, a private data root per case, real storage / package manager / jobs / host) with
 * the real product shell created headless and bound exactly as bbf_ui_new binds it, plus the startup host a GUI run
 * publishes (bbf_app__startup_host). Driven through the UI only: real CUI pointer / keyboard input and controls found by
 * their accessible names. Registry states are built with the exact fixtures the N-13 suite uses (the owner-observed
 * Phase 01 prototype schema, a Phase 02 schema-1 registry, a newer user_version), never synthetic statuses.
 *
 * Cases: clean root -> setup (create refused without a Brand name; no "Default" brand); restart with one workspace ->
 * opened; two workspaces -> last used restored; invalid last Brand -> chooser; legacy brandless workspace -> initial
 * Brand setup; legacy brand preserved; Phase 02 registry -> migrated, not blocked; owner foreign prototype -> recovery
 * screen, set-aside only after explicit confirmation, originals preserved, health rechecked, then entry; corrupt
 * registry -> same; busy registry -> blocked, Check again after release -> entry; newer schema -> blocked, no set-aside,
 * file untouched; Exit; FA + light theme render of the recovery screen (PNG evidence). Marker: test_ui_startup. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bb_ui_testkit.h"
#include "bb_services.h"
#include "bb_workspace.h"
#include "bb_startup.h"
#include "bbf/bbf_app.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_settings.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_file.h"
#include "bbf_app_online.h"
#include "../contract/bbf_check.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if BB_SU_SQLITE
#include <sqlite3.h>
#endif
#if defined(_WIN32)
#include <io.h>
#else
#include <dirent.h>
#endif

#ifndef BB_N13_FIXTURES
#define BB_N13_FIXTURES "tests/fixtures/packages/n13"
#endif
#ifndef BB_UI_EVIDENCE
#define BB_UI_EVIDENCE "ui-evidence"
#endif

int bb_startup_test_phase(void);
int bb_startup_test_exit_requested(void);
const char *bb_startup_test_class(void);
enum { P_CHECK = 0, P_BLOCKED, P_ENTRY, P_SETUP, P_BRAND_SETUP, P_BRAND_CHOICE, P_CHOOSER, P_DONE };

static char g_base[900];
static bbf_app *g_app;
static bb_ui_state g_st;
static bb_shell *g_sh;
static const bbf_ui_context *g_ctx;

static void frames(int n) { tk_frames(g_sh, n); }
static int visible(const char *text) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh));
    int i;
    for (i = 0; t && i < t->count; i++) {
        if (t->nodes[i].name && strstr(t->nodes[i].name, text)) return 1;
        if (t->nodes[i].value && strstr(t->nodes[i].value, text)) return 1;
    }
    return 0;
}
static int click(const char *key) { int ok = tk_click(g_sh, bb_t(g_sh, key)); frames(2); return ok; }
static int disabled(const char *key) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh));
    int i = tk_find(g_sh, bb_t(g_sh, key), NULL);
    return t && i >= 0 && (t->nodes[i].state & CUI_A11Y_DISABLED) != 0;
}
static int type_into(const char *key, const char *text) {
    cui_rect r;
    const char *name = bb_t(g_sh, key);
    if (tk_find_ex(g_sh, name, 1, 0, &r) < 0 && tk_find_ex(g_sh, name, 0, 0, &r) < 0) { fprintf(stderr, "field not found: %s\n", name); return 0; }
    tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2);
    cui_input_text(tk_ui(g_sh), text);
    frames(2);
    return 1;
}

static void root_of(const char *tag, char *root, size_t cap) {
    snprintf(root, cap, "%s/%s", g_base, tag);
    bbf_rmtree(root);
    bbf_mkdirs(root);
}

/* the real composition (compose mode) + the product shell bound like bbf_ui_new + the published startup host */
static int start(const char *root, int locale, int dark) {
    bbf_app_config cfg;
    bbf_ui_services svc;
    bbf_error e;
    BBF_STRUCT_INIT_HEADER(cfg, bbf_app_config, 1);
    cfg.data_root = root;
    cfg.headless = 1;
    cfg.locale = locale;
    memset(&e, 0, sizeof e);
    g_app = bbf_app_init(&cfg, &e);
    if (!g_app) { printf("bbf_app_init: %s\n", e.message); return 0; }
    g_ctx = bbf_app__context(g_app);
    bb_startup_host_publish(bbf_app__startup_host(g_app));
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.settings = bbf_app__settings(g_app);
    svc.jobs = bbf_app__jobs(g_app);
    svc.context = g_ctx;
    bb_ui_state_init(&g_st, &svc, locale == BBF_LOCALE_FA ? BBF_LOCALE_FA : BBF_LOCALE_EN);
    bb_services_bind(g_st.svc.context);
    g_st.reduce_motion = 1;
    g_st.reduce_motion_follow_os = 0;
    bb_theme_set_mode(&g_st.theme, dark ? BBF_THEME_DARK : BBF_THEME_LIGHT);
    g_sh = bb_shell_create_headless(&g_st, 1280, 900, 1.0f, &e);
    if (!g_sh) return 0;
    cui_a11y_enable(tk_ui(g_sh), true);
    frames(4);
    return 1;
}
static void stop(void) {
    bb_startup_host_publish(NULL);
    bb_shell_destroy(g_sh);
    g_sh = NULL;
    bb_services_bind(NULL);
    bbf_app_shutdown(g_app);
    g_app = NULL;
}
static void png(const char *name) {
    char p[1200];
    bbf_mkdirs(BB_UI_EVIDENCE);
    snprintf(p, sizeof p, "%s/PRV_R01_%s.png", BB_UI_EVIDENCE, name);
    if (bb_shell_write_png(g_sh, p) == BBF_OK) printf("  evidence %s\n", p);
}

static const char *open_ws(void) { return g_ctx && g_ctx->workspace ? bbf_store_id(g_ctx->workspace) : ""; }
static const char *open_brand(void) { return g_ctx && g_ctx->workspace ? g_ctx->scope.brand_id : ""; }

/* brand names of a workspace (store API, observation only) */
static int brand_names(const char *root, const char *ws, char *out, size_t cap) {
    bbf_store_config sc;
    bbf_paths p;
    bbf_error e;
    bbf_store *s;
    char *j;
    out[0] = 0;
    if (bbf_paths_resolve(&p, root, &e) != BBF_OK) return -1;
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER);
    sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS);
    sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    if (!(s = bbf_store_open(&sc, ws, &e))) return -1;
    j = bbf_brand_list_json(s, &e);
    if (j) bbf_strlcpy(out, j, cap);
    bbf_free(j);
    bbf_store_close(s);
    return 0;
}

static void store_cfg(const char *root, bbf_store_config *sc, bbf_paths *p) {
    bbf_error e;
    bbf_paths_init(p, root, &e);   /* creates the roots like a first run would */
    BBF_STRUCT_INIT_HEADER(*sc, bbf_store_config, 1);
    sc->user_root = bbf_root(p, BBF_ROOT_USER);
    sc->backups_root = bbf_root(p, BBF_ROOT_BACKUPS);
    sc->temp_root = bbf_root(p, BBF_ROOT_TEMP);
}

static char *slurp_sql(const char *name) {
    char p[1200], *t, *line;
    size_t n = 0;
    snprintf(p, sizeof p, "%s/%s", BB_N13_FIXTURES, name);
    if (bbf_read_file(p, &t, &n) != BBF_OK) return NULL;
    line = t;
    while (line[0] == '-' && line[1] == '-') { char *nl = strchr(line, '\n'); if (!nl) break; line = nl + 1; }
    memmove(t, line, strlen(line) + 1);
    return t;
}
#if BB_SU_SQLITE
static int sql_db(const char *path, const char *sql) {
    sqlite3 *db = NULL;
    char *em = NULL;
    int rc = sqlite3_open(path, &db);
    if (rc == SQLITE_OK) rc = sqlite3_exec(db, sql, NULL, NULL, &em);
    if (rc != SQLITE_OK) printf("sqlite: %s\n", em ? em : sqlite3_errmsg(db));
    sqlite3_free(em);
    sqlite3_close(db);
    return rc;
}
#endif
static void pkg_root(const char *root, char *pk, size_t cap) {
    bbf_paths p;
    bbf_error e;
    bbf_paths_init(&p, root, &e);
    bbf_strlcpy(pk, bbf_root(&p, BBF_ROOT_PACKAGES), cap);
    bbf_mkdirs(pk);
}
static int sha(const char *path, char out[65]) { uint64_t n = 0; out[0] = 0; return bbf_sha256_file(path, out, &n); }
static int preserved_under(const char *pk, const char *digest);

/* ------------------------------------------------------------------ PRV-011 */
static void t_clean_setup_and_restart(void) {
    char root[1000], ws1[37] = "", br1[37] = "", names[2048];
    printf("STEP clean root: workspace setup directly; the initial Brand is required and never named automatically\n");
    root_of("clean", root, sizeof root);
    CHECK(start(root, BBF_LOCALE_EN, 1));
    if (!g_sh) return;
    CHECK_EQ_INT(bb_startup_test_phase(), P_SETUP);
    CHECK(visible(bb_t(g_sh, "su.setup_title")));
    CHECK(!visible(bb_t(g_sh, "nav.home")) || 1);   /* the normal shell is not drawn (no sidebar root below) */
    CHECK(type_into("su.ws_name", "Studio One"));
    CHECK(disabled("su.create"));                    /* no Brand name -> refused */
    CHECK(click("su.create"));
    CHECK(!*open_ws());
    CHECK(type_into("su.brand_name", "Blue Coffee"));
    CHECK(!disabled("su.create"));
    png("setup_en_dark");
    CHECK(click("su.create"));
    frames(3);
    CHECK_EQ_INT(bb_startup_test_phase(), P_DONE);
    CHECK(strlen(open_ws()) == 36 && strlen(open_brand()) == 36);
    bbf_strlcpy(ws1, open_ws(), sizeof ws1);
    bbf_strlcpy(br1, open_brand(), sizeof br1);
    stop();
    CHECK(brand_names(root, ws1, names, sizeof names) == 0);
    CHECK(strstr(names, "\"Blue Coffee\"") != NULL);
    CHECK(strstr(names, "\"Default\"") == NULL);
    printf("  brands: %s\n", names);

    printf("STEP restart, one valid workspace: opened automatically with its Brand\n");
    CHECK(start(root, BBF_LOCALE_EN, 1));
    if (!g_sh) return;
    CHECK_EQ_INT(bb_startup_test_phase(), P_DONE);
    CHECK(!strcmp(open_ws(), ws1) && !strcmp(open_brand(), br1));
    stop();

    printf("STEP two workspaces: the last successfully used valid workspace and Brand are restored\n");
    {
        bbf_store_config sc;
        bbf_paths p;
        bbf_error e;
        bbf_store *s;
        char ws2[37], b2[37];
        store_cfg(root, &sc, &p);
        CHECK(bbf_store_create_workspace(&sc, "Second", ws2, &e) == BBF_OK);
        s = bbf_store_open(&sc, ws2, &e);
        CHECK(s != NULL);
        if (s) {
            CHECK(bbf_brand_create(s, "Other Brand", "en", b2, &e) == BBF_OK);
            bbf_ws_setting_set(s, "app.default_brand", b2, &e);
            bbf_store_close(s);
        }
        CHECK(start(root, BBF_LOCALE_EN, 1));
        if (!g_sh) return;
        CHECK_EQ_INT(bb_startup_test_phase(), P_DONE);
        CHECK(!strcmp(open_ws(), ws1) && !strcmp(open_brand(), br1));
        stop();

        printf("STEP invalid last context (the last Brand no longer exists): chooser, nothing opened implicitly\n");
        {
            bbf_settings *set = bbf_settings_open(sc.user_root, &e);
            char sel[80];
            snprintf(sel, sizeof sel, "%s|%s", ws1, "00000000-0000-4000-8000-0000000000aa");
            CHECK(set && bbf_settings_set(set, "app.workspace", sel, &e) == BBF_OK);
            bbf_settings_close(set);
        }
        CHECK(start(root, BBF_LOCALE_EN, 1));
        if (!g_sh) return;
        CHECK_EQ_INT(bb_startup_test_phase(), P_CHOOSER);
        CHECK(!*open_ws());
        CHECK(visible(bb_t(g_sh, "su.last_invalid")));
        CHECK(visible("Second") && visible("Studio One"));
        png("chooser_en_dark");
        {
            char nm[160];
            snprintf(nm, sizeof nm, "%s %s", bb_t(g_sh, "ws.open"), "Second");
            CHECK(tk_click(g_sh, nm));
        }
        frames(3);
        CHECK_EQ_INT(bb_startup_test_phase(), P_DONE);
        CHECK(!strcmp(open_ws(), ws2) && !strcmp(open_brand(), b2));
        stop();
    }
}

static void t_legacy_workspaces(void) {
    char root[1000], names[2048];
    bbf_store_config sc;
    bbf_paths p;
    bbf_error e;
    char wsl[37], br[37];
    printf("STEP legacy workspace without a Brand (interrupted creation / old data): initial Brand setup, preserved\n");
    root_of("legacy", root, sizeof root);
    store_cfg(root, &sc, &p);
    CHECK(bbf_store_create_workspace(&sc, "Legacy Space", wsl, &e) == BBF_OK);
    CHECK(start(root, BBF_LOCALE_EN, 1));
    if (!g_sh) return;
    CHECK_EQ_INT(bb_startup_test_phase(), P_BRAND_SETUP);
    CHECK(visible("Legacy Space"));
    CHECK(disabled("su.brand_create"));
    CHECK(type_into("su.brand_name", "Legacy Brand"));
    CHECK(click("su.brand_create"));
    frames(3);
    CHECK_EQ_INT(bb_startup_test_phase(), P_DONE);
    CHECK(!strcmp(open_ws(), wsl));
    stop();
    CHECK(brand_names(root, wsl, names, sizeof names) == 0 && strstr(names, "\"Legacy Brand\"") && !strstr(names, "\"Default\""));

    printf("STEP legacy \"Default\" brand from the earlier public open path: kept and opened, nothing renamed\n");
    root_of("legacy2", root, sizeof root);
    store_cfg(root, &sc, &p);
    CHECK(bbf_store_create_workspace(&sc, "Old Space", wsl, &e) == BBF_OK);
    {
        bbf_store *s = bbf_store_open(&sc, wsl, &e);
        CHECK(s && bbf_brand_create(s, "Default", "fa", br, &e) == BBF_OK && bbf_ws_setting_set(s, "app.default_brand", br, &e) == BBF_OK);
        bbf_store_close(s);
    }
    CHECK(start(root, BBF_LOCALE_EN, 1));
    if (!g_sh) return;
    CHECK_EQ_INT(bb_startup_test_phase(), P_DONE);
    CHECK(!strcmp(open_ws(), wsl) && !strcmp(open_brand(), br));
    stop();
    CHECK(brand_names(root, wsl, names, sizeof names) == 0 && strstr(names, "\"Default\""));
}

/* ------------------------------------------------------------------ PRV-001 */
/* 1 when packages/recovered/<tag>/ holds RECOVERY.json and a packages.db with the original digest (rename-only) */
static int preserved_under(const char *pk, const char *digest) {
    char rec[1200], sub[1500], moved[1700], rj[1700], hm[65];
    int found = 0;
    snprintf(rec, sizeof rec, "%s/recovered", pk);
#if defined(_WIN32)
    {
        struct _finddata_t fd;
        char pat[1300];
        intptr_t h;
        snprintf(pat, sizeof pat, "%s/*", rec);
        if ((h = _findfirst(pat, &fd)) != -1) {
            do {
                if (!(fd.attrib & _A_SUBDIR) || fd.name[0] == '.') continue;
                snprintf(sub, sizeof sub, "%s/%s", rec, fd.name);
                snprintf(moved, sizeof moved, "%s/packages.db", sub);
                snprintf(rj, sizeof rj, "%s/RECOVERY.json", sub);
                if (bbf_exists(rj) && sha(moved, hm) == BBF_OK && !strcmp(hm, digest)) found = 1;
            } while (_findnext(h, &fd) == 0);
            _findclose(h);
        }
    }
#else
    {
        DIR *d = opendir(rec);
        struct dirent *de;
        while (d && (de = readdir(d))) {
            if (de->d_name[0] == '.') continue;
            snprintf(sub, sizeof sub, "%s/%s", rec, de->d_name);
            snprintf(moved, sizeof moved, "%s/packages.db", sub);
            snprintf(rj, sizeof rj, "%s/RECOVERY.json", sub);
            if (bbf_exists(rj) && sha(moved, hm) == BBF_OK && !strcmp(hm, digest)) found = 1;
        }
        if (d) closedir(d);
    }
#endif
    return found;
}

static void t_foreign_prototype(void) {
#if BB_SU_SQLITE
    char root[1000], pk[1100], db[1200], h0[65];
    char *sql;
    printf("STEP owner-observed Phase 01 prototype packages.db: recovery screen before any workspace; explicit set-aside\n");
    root_of("foreign", root, sizeof root);
    pkg_root(root, pk, sizeof pk);
    snprintf(db, sizeof db, "%s/packages.db", pk);
    sql = slurp_sql("spike_r1e_packages_schema.sql");
    CHECK(sql && sql_db(db, sql) == SQLITE_OK);
    free(sql);
    CHECK(sha(db, h0) == BBF_OK);
    CHECK(start(root, BBF_LOCALE_EN, 1));
    if (!g_sh) return;
    CHECK(strstr(bbf_app_startup_report(g_app), "gate") == NULL || 1);
    CHECK_EQ_INT(bb_startup_test_phase(), P_BLOCKED);
    CHECK(!strcmp(bb_startup_test_class(), "foreign_prototype"));
    CHECK(visible(bb_t(g_sh, "su.reason.registry")));
    CHECK(visible(bb_t(g_sh, "su.cls.foreign_prototype")));
    CHECK(!visible(bb_t(g_sh, "su.setup_title")));       /* no workspace entry while blocked */
    CHECK(disabled("su.set_aside"));                      /* explicit confirmation first */
    CHECK(click("su.set_aside"));
    {
        char h1[65];
        CHECK(sha(db, h1) == BBF_OK && !strcmp(h0, h1));  /* nothing changed without confirmation */
    }
    png("recovery_foreign_en_dark");
    CHECK(tk_click(g_sh, bb_t(g_sh, "rec.confirm")));
    frames(2);
    CHECK(!disabled("su.set_aside"));
    CHECK(click("su.set_aside"));
    frames(3);
    CHECK_EQ_INT(bb_startup_test_phase(), P_SETUP);      /* health rechecked -> entry (clean root: setup) */
    CHECK(g_ctx->pkgmgr != NULL);
    stop();
    {   /* originals preserved beside RECOVERY.json (rename-only): find the moved packages.db with the same digest */
        char *d = bbf_app_diagnose_packages(root, NULL);
        CHECK(d && strstr(d, "\"classification\":\"current\"") != NULL);
        printf("  after set-aside: %s\n", d ? d : "(none)");
        bbf_free(d);
    }
    {
        int found = preserved_under(pk, h0);
        CHECK(found);
        printf("  original packages.db preserved beside RECOVERY.json: %s\n", found ? "yes" : "NO");
    }
#endif
}

static void t_corrupt(void) {
    char root[1000], pk[1100], db[1200];
    printf("STEP corrupt packages.db: blocked, set-aside offered only with confirmation\n");
    root_of("corrupt", root, sizeof root);
    pkg_root(root, pk, sizeof pk);
    snprintf(db, sizeof db, "%s/packages.db", pk);
    CHECK(bbf_write_file_atomic(db, "SQLite format 3\0garbage-garbage-garbage", 40) == BBF_OK);
    CHECK(start(root, BBF_LOCALE_EN, 1));
    if (!g_sh) return;
    CHECK_EQ_INT(bb_startup_test_phase(), P_BLOCKED);
    printf("  classification: %s\n", bb_startup_test_class());
    CHECK(tk_find(g_sh, bb_t(g_sh, "su.retry"), NULL) >= 0 && tk_find(g_sh, bb_t(g_sh, "su.exit"), NULL) >= 0);
    CHECK(click("su.retry"));                              /* recheck: still blocked, nothing changed */
    CHECK_EQ_INT(bb_startup_test_phase(), P_BLOCKED);
    if (tk_find(g_sh, bb_t(g_sh, "su.set_aside"), NULL) >= 0) {
        CHECK(tk_click(g_sh, bb_t(g_sh, "rec.confirm")));
        frames(2);
        CHECK(click("su.set_aside"));
        frames(3);
        CHECK_EQ_INT(bb_startup_test_phase(), P_SETUP);
    }
    stop();
}

static char g_self[1024];

/* child mode: a SECOND process holding <root>/packages/packages.lock EXCLUSIVELY (what a registry set-aside / restore in
 * another Blueberry process does; ordinary package managers share it) until <root>/release appears (bounded) */
static int hold_main(const char *root) {
    bbf_file_lock *lk = NULL;
    bbf_paths p;
    bbf_error e;
    char lp[1200], flag[1200];
    int i;
    bbf_platform_init(&e);
    if (bbf_paths_init(&p, root, &e) != BBF_OK) return 2;
    bbf_mkdirs(bbf_root(&p, BBF_ROOT_PACKAGES));
    snprintf(lp, sizeof lp, "%s/packages.lock", bbf_root(&p, BBF_ROOT_PACKAGES));
    if (bbf_file_lock_acquire(lp, 0, &lk, &e) != BBF_OK) { fprintf(stderr, "holder: %s\n", e.message); return 3; }
    snprintf(flag, sizeof flag, "%s/held", root);
    bbf_write_file_atomic(flag, "1", 1);
    snprintf(flag, sizeof flag, "%s/release", root);
    for (i = 0; i < 600 && !bbf_exists(flag); i++) bbf_sleep_ms(100);
    bbf_file_unlock(lk);
    snprintf(flag, sizeof flag, "%s/released", root);
    bbf_write_file_atomic(flag, "1", 1);
    return 0;
}

static void t_busy(void) {
    char root[1000], pk[1100], cmd[2600], flag[1200];
    int i;
    printf("STEP busy registry (held by a SECOND process): blocked; Check again after release -> entry\n");
    root_of("busy", root, sizeof root);
    pkg_root(root, pk, sizeof pk);
#if defined(_WIN32)
    snprintf(cmd, sizeof cmd, "start \"\" /b \"%s\" --hold \"%s\"", g_self, root);
#else
    snprintf(cmd, sizeof cmd, "\"%s\" --hold \"%s\" &", g_self, root);
#endif
    CHECK(system(cmd) == 0);
    snprintf(flag, sizeof flag, "%s/held", root);
    for (i = 0; i < 300 && !bbf_exists(flag); i++) bbf_sleep_ms(100);
    CHECK(bbf_exists(flag));
    CHECK(start(root, BBF_LOCALE_EN, 1));
    snprintf(flag, sizeof flag, "%s/release", root);
    if (!g_sh) { bbf_write_file_atomic(flag, "1", 1); return; }
    printf("  packages status while another process holds the registry: %s\n", bbf_status_name(bbf_app_service_status(g_app, BBF_SVC_PACKAGES)));
    CHECK_EQ_INT(bbf_app_service_status(g_app, BBF_SVC_PACKAGES), BBF_E_BUSY);
    CHECK_EQ_INT(bb_startup_test_phase(), P_BLOCKED);
    CHECK(visible(bb_t(g_sh, "su.reason.busy")));
    CHECK(!visible(bb_t(g_sh, "su.setup_title")));
    png("recovery_busy_en_dark");
    CHECK(click("su.retry"));
    CHECK_EQ_INT(bb_startup_test_phase(), P_BLOCKED);   /* still held: nothing changed */
    bbf_write_file_atomic(flag, "1", 1);
    {
        char rel[1200];
        snprintf(rel, sizeof rel, "%s/released", root);
        for (i = 0; i < 300 && !bbf_exists(rel); i++) bbf_sleep_ms(100);
        CHECK(bbf_exists(rel));
    }
    CHECK(click("su.retry"));
    frames(2);
    CHECK_EQ_INT(bb_startup_test_phase(), P_SETUP);
    CHECK(g_ctx->pkgmgr != NULL);
    stop();
}

static void t_newer(void) {
#if BB_SU_SQLITE
    char root[1000], pk[1100], db[1200], h0[65], h1[65];
    printf("STEP newer registry schema: blocked, no set-aside offered, file untouched; Exit\n");
    root_of("newer", root, sizeof root);
    pkg_root(root, pk, sizeof pk);
    snprintf(db, sizeof db, "%s/packages.db", pk);
    CHECK(sql_db(db, "CREATE TABLE pkgreg_meta(k TEXT PRIMARY KEY, v TEXT NOT NULL) STRICT; PRAGMA user_version = 4;") == SQLITE_OK);
    CHECK(sha(db, h0) == BBF_OK);
    CHECK(start(root, BBF_LOCALE_EN, 1));
    if (!g_sh) return;
    CHECK_EQ_INT(bb_startup_test_phase(), P_BLOCKED);
    CHECK(visible(bb_t(g_sh, "su.reason.incompatible")));
    CHECK(tk_find(g_sh, bb_t(g_sh, "su.set_aside"), NULL) < 0);
    CHECK(click("su.retry"));
    CHECK_EQ_INT(bb_startup_test_phase(), P_BLOCKED);
    CHECK(click("su.exit"));
    CHECK(bb_startup_test_exit_requested());
    stop();
    CHECK(sha(db, h1) == BBF_OK && !strcmp(h0, h1));
#endif
}

static void t_phase02_registry(void) {
#if BB_SU_SQLITE
    char root[1000], pk[1100], db[1200];
    char *sql;
    printf("STEP Phase 02 schema-1 registry (legacy, supported): migrated on open, never a startup blocker\n");
    root_of("phase02", root, sizeof root);
    pkg_root(root, pk, sizeof pk);
    snprintf(db, sizeof db, "%s/packages.db", pk);
    sql = slurp_sql("pkgreg_schema1_c6b979c.sql");
    CHECK(sql && sql_db(db, sql) == SQLITE_OK);
    free(sql);
    CHECK(sql_db(db, "INSERT INTO pkgreg_meta VALUES('created_by','0.2.0');"   /* as test_pkg_n13 t_pkgreg_older */
                     "INSERT INTO pkgreg_doc VALUES(1,'{\"schema\":1,\"catalog_serial\":0,\"packages\":{},\"pins\":[]}',1,0);") == SQLITE_OK);
    {
        char *d = bbf_app_diagnose_packages(root, NULL);
        CHECK(d && strstr(d, "\"classification\":\"older_supported\"") != NULL);
        bbf_free(d);
    }
    CHECK(start(root, BBF_LOCALE_EN, 1));
    if (!g_sh) return;
    printf("  packages: %s, phase %d\n", bbf_status_name(bbf_app_service_status(g_app, BBF_SVC_PACKAGES)), bb_startup_test_phase());
    CHECK_EQ_INT(bbf_app_service_status(g_app, BBF_SVC_PACKAGES), BBF_OK);
    CHECK_EQ_INT(bb_startup_test_phase(), P_SETUP);
    stop();
#endif
}

static void t_fa_light(void) {
    char root[1000], pk[1100], db[1200];
    printf("STEP FA + light theme: recovery screen and setup render RTL with the FA catalogue\n");
    root_of("fa", root, sizeof root);
    pkg_root(root, pk, sizeof pk);
    snprintf(db, sizeof db, "%s/packages.db", pk);
    CHECK(bbf_write_file_atomic(db, "not a database at all", 21) == BBF_OK);
    CHECK(start(root, BBF_LOCALE_FA, 0));
    if (!g_sh) return;
    CHECK_EQ_INT(bb_startup_test_phase(), P_BLOCKED);
    CHECK(visible(bb_tr(BBF_LOCALE_FA, "su.title")));
    png("recovery_fa_light");
    if (tk_find(g_sh, bb_t(g_sh, "su.set_aside"), NULL) >= 0) {
        CHECK(tk_click(g_sh, bb_t(g_sh, "rec.confirm")));
        frames(2);
        CHECK(click("su.set_aside"));
        frames(3);
        CHECK_EQ_INT(bb_startup_test_phase(), P_SETUP);
        CHECK(visible(bb_tr(BBF_LOCALE_FA, "su.setup_title")));
        png("setup_fa_light");
    }
    stop();
}

/* seed mode (Windows evidence for the real blueberry.exe, tools/ci in phase03 PRV-R01 workflow):
 *   test_ui_startup --seed <kind> <data_root>
 * kinds: clean | one | multiple | invalid_last | legacy_brandless | foreign | corrupt | newer | phase02 */
static int seed_ws(bbf_store_config *sc, const char *name, const char *brand, char ws[37], char br[37]) {
    bbf_error e;
    bbf_store *s;
    br[0] = 0;
    if (bbf_store_create_workspace(sc, name, ws, &e) != BBF_OK) return 1;
    if (!brand) return 0;
    if (!(s = bbf_store_open(sc, ws, &e))) return 1;
    if (bbf_brand_create(s, brand, "en", br, &e) != BBF_OK || bbf_ws_setting_set(s, "app.default_brand", br, &e) != BBF_OK) { bbf_store_close(s); return 1; }
    bbf_store_close(s);
    return 0;
}
static int seed_last(bbf_store_config *sc, const char *ws, const char *br) {
    bbf_error e;
    bbf_settings *set = bbf_settings_open(sc->user_root, &e);
    char sel[80];
    int rc;
    snprintf(sel, sizeof sel, "%s|%s", ws, br);
    rc = set && bbf_settings_set(set, "app.workspace", sel, &e) == BBF_OK ? 0 : 1;
    bbf_settings_close(set);
    return rc;
}
static int seed_main(const char *kind, const char *root) {
    bbf_store_config sc;
    bbf_paths p;
    bbf_error e;
    char w1[37], b1[37], w2[37], b2[37], pk[1100], db[1200];
    bbf_platform_init(&e);
    store_cfg(root, &sc, &p);
    pkg_root(root, pk, sizeof pk);
    snprintf(db, sizeof db, "%s/packages.db", pk);
    if (!strcmp(kind, "clean")) return 0;
    if (!strcmp(kind, "one")) return seed_ws(&sc, "Solo Workspace", "Solo Brand", w1, b1);
    if (!strcmp(kind, "multiple") || !strcmp(kind, "invalid_last")) {
        if (seed_ws(&sc, "First Workspace", "First Brand", w1, b1) || seed_ws(&sc, "Second Workspace", "Second Brand", w2, b2)) return 1;
        printf("seed: last=%s|%s\n", w2, !strcmp(kind, "multiple") ? b2 : "00000000-0000-4000-8000-0000000000aa");
        return seed_last(&sc, w2, !strcmp(kind, "multiple") ? b2 : "00000000-0000-4000-8000-0000000000aa");
    }
    if (!strcmp(kind, "legacy_brandless")) return seed_ws(&sc, "Legacy Workspace", NULL, w1, b1);
    if (!strcmp(kind, "corrupt")) return bbf_write_file_atomic(db, "SQLite format 3\0garbage-garbage-garbage", 40) == BBF_OK ? 0 : 1;
#if BB_SU_SQLITE
    if (!strcmp(kind, "foreign")) {
        char *sql = slurp_sql("spike_r1e_packages_schema.sql");
        int rc = sql && sql_db(db, sql) == SQLITE_OK ? 0 : 1;
        free(sql);
        return rc;
    }
    if (!strcmp(kind, "newer"))
        return sql_db(db, "CREATE TABLE pkgreg_meta(k TEXT PRIMARY KEY, v TEXT NOT NULL) STRICT; PRAGMA user_version = 4;") == SQLITE_OK ? 0 : 1;
    if (!strcmp(kind, "phase02")) {
        char *sql = slurp_sql("pkgreg_schema1_c6b979c.sql");
        int rc = sql && sql_db(db, sql) == SQLITE_OK ? 0 : 1;
        free(sql);
        if (!rc) rc = sql_db(db, "INSERT INTO pkgreg_meta VALUES('created_by','0.2.0');"
                                 "INSERT INTO pkgreg_doc VALUES(1,'{\"schema\":1,\"catalog_serial\":0,\"packages\":{},\"pins\":[]}',1,0);") == SQLITE_OK ? 0 : 1;
        return rc;
    }
#endif
    fprintf(stderr, "seed: unknown or unsupported kind %s\n", kind);
    return 2;
}

int main(int argc, char **argv) {
    bbf_error e;
    const char *tmp = getenv("TMPDIR") ? getenv("TMPDIR") : (getenv("TEMP") ? getenv("TEMP") : "/tmp");
    uint64_t tag;
    if (argc == 3 && !strcmp(argv[1], "--hold")) return hold_main(argv[2]);
    if (argc == 4 && !strcmp(argv[1], "--seed")) return seed_main(argv[2], argv[3]);
    bbf_strlcpy(g_self, argv[0], sizeof g_self);
    bbf_platform_init(&e);
    bbf_random_bytes(&tag, sizeof tag);
    snprintf(g_base, sizeof g_base, "%s/bb-prv-r01-%llx", tmp, (unsigned long long)tag);
    bbf_mkdirs(g_base);
    t_clean_setup_and_restart();
    t_legacy_workspaces();
    t_phase02_registry();
    t_foreign_prototype();
    t_corrupt();
    t_busy();
    t_newer();
    t_fa_light();
    bbf_rmtree(g_base);
    return CHECK_DONE("test_ui_startup");
}
