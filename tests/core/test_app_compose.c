/* Composition root, final Phase 02 (CR-003 r2 §6, REQ-9). Owner: A-CORE.
 * One process per mode, because the registry binding is process-wide (bbf_pkgreg_bind_storage):
 *   probe       headless without a data root: probe statuses, no update manager, compose-only calls refused
 *   compose     §6 order on real roots: every service, registry bound, network none; settings and workspace state
 *               persist across a restart; workspace open/switch/close keeps the pin context right; a verified pin
 *               of a version that is not installed is refused by storage (bound registry: BBF_E_STATE); workspace
 *               restore reconciles pins; registry restore closes and reopens pm/update/host in order
 *   quarantine  an unreadable update state makes pm-less recovery fail: no registry binding, no package manager, no
 *               update manager, host without gate, every package pin refused (unbound storage: BBF_E_UNAVAILABLE)
 * Configuration-aware: in the stub configuration (no real C/D) the services report NOT_IMPLEMENTED and the
 * compose-only operations fail truthfully; nothing reports success. */
#include "../../src/core/bbf_admission.h"
#include "../../src/core/bbf_host_internal.h"   /* g_host: the composition's one host */
#include "bbf/bbf_app.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_net.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_settings.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf_check.h"
#include <stdio.h>
#include <string.h>

#ifndef BB_REAL_STORAGE
#define BB_REAL_STORAGE 0
#endif
#ifndef BB_REAL_PACKAGES
#define BB_REAL_PACKAGES 0
#endif
#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif
#define REAL (BB_REAL_STORAGE && BB_REAL_PACKAGES)

static int net_calls;
static int cnt_dl(void *u, const char *url, const char *dst, int r, volatile int *c, void (*p)(void *, uint64_t, uint64_t), void *pu, bbf_error *err) {
    (void)u; (void)url; (void)dst; (void)r; (void)c; (void)p; (void)pu; (void)err; net_calls++; return BBF_E_NETWORK;
}
static int cnt_get(void *u, const char *url, size_t m, char **d, size_t *l, bbf_error *err) { (void)u; (void)url; (void)m; (void)d; (void)l; (void)err; net_calls++; return BBF_E_NETWORK; }

static char g_root[600];
static bbf_paths g_p;
static bbf_store_config g_sc;

static bbf_app *start(void) {
    bbf_app_config c;
    bbf_error e;
    bbf_app *a;
    BBF_STRUCT_INIT_HEADER(c, bbf_app_config, 1);
    c.data_root = g_root;
    c.headless = 1;
    c.locale = BBF_LOCALE_EN;
    a = bbf_app_init(&c, &e);
    CHECK(a != NULL);
    return a;
}

static void setup(const char *mode) {
    bbf_error e;
    snprintf(g_root, sizeof g_root, "%s/app-compose-%s-%lld", BB_TEST_WORK_DIR, mode, (long long)bbf_unix_ms());
    bbf_rmtree(g_root);
    CHECK(bbf_mkdirs(g_root) == BBF_OK);
    CHECK(bbf_paths_init(&g_p, g_root, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(g_sc, bbf_store_config, 1);
    g_sc.user_root = bbf_root(&g_p, BBF_ROOT_USER);
    g_sc.backups_root = bbf_root(&g_p, BBF_ROOT_BACKUPS);
    g_sc.temp_root = bbf_root(&g_p, BBF_ROOT_TEMP);
}

static int mode_probe(void) {
    bbf_app_config c;
    bbf_error e;
    bbf_app *a;
    BBF_STRUCT_INIT_HEADER(c, bbf_app_config, 1);
    c.headless = 1;
    c.locale = -1;
    a = bbf_app_init(&c, &e);
    CHECK(a != NULL);
    CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_UPDATE), BBF_E_UNAVAILABLE);   /* a probe writes no update state */
    CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_UI), BBF_E_UNAVAILABLE);
    CHECK(strstr(bbf_app_startup_report(a), "mode      probe") != NULL);
    CHECK(strstr(bbf_app_startup_report(a), "network access: none") != NULL);
    CHECK(bbf_app_registry_quarantined(a) == 0);
    CHECK_EQ_INT(bbf_app_workspace_open(a, "00000000-0000-4000-8000-000000000000", NULL, &e), BBF_E_STATE);
    CHECK_EQ_INT(bbf_app_registry_restore(a, "x", &e), BBF_E_STATE);
    CHECK(bbf_net_authorized() == 0);
    bbf_app_shutdown(a);
    /* v1-sized config (older callers): accepted, the new fields are never read */
    memset(&c, 0, sizeof c);
    c.abi = 1;
    c.size = BBF_APP_CONFIG_V1_SIZE;
    c.headless = 1;
    c.launch_version = (const char *)1;   /* beyond the declared size: must not be dereferenced */
    a = bbf_app_init(&c, &e);
    CHECK(a != NULL);
    bbf_app_shutdown(a);
    c.size = BBF_APP_CONFIG_V1_SIZE - 1;
    CHECK(bbf_app_init(&c, &e) == NULL && e.code == BBF_E_INCOMPATIBLE);
    printf("app_probe=checked\n");
    return CHECK_DONE("test_app_compose probe");
}

static int mode_compose(void) {
    bbf_error e;
    bbf_app *a;
    char ws1[37], ws2[37], cid[37], pin[37], backup[800], regbak[800];
    int i;
    bbf_scope sc;
    setup("compose");
    a = start();
    if (!a) return CHECK_DONE("test_app_compose compose");
    printf("%s", bbf_app_startup_report(a));
    for (i = 0; i < BBF_SVC_COUNT; i++) CHECK(bbf_app_service_status(a, i) != BBF_CANCELLED);
    CHECK(strstr(bbf_app_startup_report(a), "mode      compose") != NULL);
    CHECK(strstr(bbf_app_startup_report(a), "network access: none") != NULL);
#if REAL
    CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_STORAGE), BBF_OK);
    CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_SETTINGS), BBF_OK);
    CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_PACKAGES), BBF_OK);
    CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_UPDATE), BBF_OK);
    CHECK(strstr(bbf_app_startup_report(a), "registry  bound") != NULL);
    CHECK(bbf_app_registry_quarantined(a) == 0);
    /* workspaces are never opened or created by startup */
    {
        char *l = bbf_store_list_workspaces_json(&g_sc, &e);
        CHECK(l && !strcmp(l, "[]"));
        bbf_free(l);
    }
    CHECK_EQ_INT(bbf_store_create_workspace(&g_sc, "one", ws1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_store_create_workspace(&g_sc, "two", ws2, &e), BBF_OK);
    CHECK_EQ_INT(bbf_app_workspace_open(a, ws1, NULL, &e), BBF_OK);
    CHECK(bbf_app_pin_report(a) != NULL && strstr(bbf_app_pin_report(a), "\"stale\":[]") != NULL);
    {   /* BB-CORE-RA01 (#105 A-row / PR #31): composing the app and opening (restoring) a workspace takes no resource
         * reservation, queries no OS memory, keeps no retained session and loads no module */
        bbf_adm_stats as;
        bbf_mod_info mi;
        int k, n, loaded = 0;
        memset(&as, 0, sizeof as);
        as.abi = 1; as.size = (uint32_t)sizeof as;
        CHECK(g_host != NULL && bbf_adm_stats_get(g_host, 0, &as) == BBF_OK);
        CHECK(as.probes == 0 && as.inflight_tickets == 0 && as.heavy_tickets == 0 && as.retained_sessions == 0 && as.admitted == 0);
        n = g_host ? bbf_host_count(g_host) : 0;
        for (k = 0; k < n; k++) {
            BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1);
            if (bbf_host_info(g_host, k, &mi) == BBF_OK && (mi.state == BBF_MOD_READY || mi.state == BBF_MOD_BUSY || mi.state == BBF_MOD_LOADING)) loaded++;
        }
        CHECK_EQ_INT(loaded, 0);
    }
    /* the pin context is the workspace's: a version that is not installed is refused by the bound registry */
    {
        bbf_store *s = bbf_store_open(&g_sc, ws1, &e);
        char *bid = s ? bbf_ws_setting_get(s, "app.default_brand", "") : NULL;
        CHECK(s != NULL && bid && strlen(bid) == 36);
        if (s && bid && bbf_scope_for(s, bid, &sc, &e) == BBF_OK) {
            CHECK_EQ_INT(bbf_pin_add_verified(s, &sc, "workspace", ws1, "bb.none", "1.0.0", pin, &e), BBF_E_STATE);
            { int64_t rv = 0; CHECK_EQ_INT(bbf_content_create(s, &sc, "persisted", cid, &rv, &e), BBF_OK); }
        }
        bbf_free(bid);
        bbf_store_close(s);
    }
    /* switch and close keep the context right; reopening the first again finds its brand */
    CHECK_EQ_INT(bbf_app_workspace_open(a, ws2, NULL, &e), BBF_OK);
    CHECK_EQ_INT(bbf_app_workspace_close(a), BBF_OK);
    CHECK(bbf_app_pin_report(a) == NULL);
    CHECK_EQ_INT(bbf_app_workspace_open(a, ws1, NULL, &e), BBF_OK);
    bbf_app_shutdown(a);
    /* restart: settings and workspace state persist; startup still opens no workspace */
    {
        bbf_settings *st = bbf_settings_open(g_sc.user_root, &e);
        char *v = st ? bbf_settings_get(st, "app.workspace", "") : NULL;
        CHECK(v && !strncmp(v, ws1, 36) && v[36] == '|');
        bbf_free(v);
        bbf_settings_close(st);
    }
    a = start();
    CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_STORAGE), BBF_OK);
    CHECK_EQ_INT(bbf_app_workspace_open(a, ws1, NULL, &e), BBF_OK);
    {
        bbf_store *s = bbf_store_open(&g_sc, ws1, &e);
        char *bid = s ? bbf_ws_setting_get(s, "app.default_brand", "") : NULL;
        char *c = NULL;
        if (s && bid && bbf_scope_for(s, bid, &sc, &e) == BBF_OK) c = bbf_content_get_json(s, &sc, cid, &e);
        CHECK(c && strstr(c, "persisted") != NULL);
        bbf_free(c);
        bbf_free(bid);
        /* workspace restore/import -> public pin reconciliation */
        snprintf(backup, sizeof backup, "%s/ws1.bak", bbf_root(&g_p, BBF_ROOT_BACKUPS));
        CHECK_EQ_INT(bbf_store_backup(s, backup, &e), BBF_OK);
        bbf_store_close(s);
    }
    CHECK_EQ_INT(bbf_app_workspace_restore(a, ws1, backup, &e), BBF_OK);
    CHECK(bbf_app_pin_report(a) != NULL);
    bbf_app_shutdown(a);
    /* exclusive registry restore: pm/update/host closed before, reopened after (statuses OK again) */
    {
        bbf_pkgreg *r = bbf_pkgreg_open(bbf_root(&g_p, BBF_ROOT_PACKAGES), NULL, &e);
        snprintf(regbak, sizeof regbak, "%s/packages.bak", bbf_root(&g_p, BBF_ROOT_BACKUPS));
        CHECK(r != NULL);
        CHECK_EQ_INT(bbf_pkgreg_backup(r, regbak, &e), BBF_OK);
        bbf_pkgreg_close(r);
    }
    a = start();
    CHECK_EQ_INT(bbf_app_registry_restore(a, regbak, &e), BBF_OK);
    CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_PACKAGES), BBF_OK);
    CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_UPDATE), BBF_OK);
    CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_HOST), BBF_OK);
    bbf_app_shutdown(a);
#else
    CHECK(bbf_app_service_status(a, BBF_SVC_PACKAGES) != BBF_OK);   /* stub: nothing reports success */
    CHECK(bbf_app_workspace_open(a, "00000000-0000-4000-8000-000000000000", NULL, &e) != BBF_OK);
    (void)ws1; (void)ws2; (void)cid; (void)pin; (void)backup; (void)regbak; (void)sc;
    bbf_app_shutdown(a);
#endif
    CHECK(net_calls == 0);
    CHECK(bbf_net_authorized() == 0);
    printf("app_compose=checked\n");
    return CHECK_DONE("test_app_compose compose");
}

static int mode_quarantine(void) {
    bbf_error e;
    bbf_app *a;
    char p[900], ws[37], pin[37];
    setup("quarantine");
    /* the started-directly app root is <data>/app: a corrupt update state cannot be resumed -> quarantine */
    snprintf(p, sizeof p, "%s/app", bbf_root(&g_p, BBF_ROOT_BASE));
    CHECK(bbf_mkdirs(p) == BBF_OK);
    snprintf(p, sizeof p, "%s/app/update-state.json", bbf_root(&g_p, BBF_ROOT_BASE));
    CHECK(bbf_write_file_atomic(p, "{not json", 9) == BBF_OK);
    a = start();
    if (!a) return CHECK_DONE("test_app_compose quarantine");
    printf("%s", bbf_app_startup_report(a));
#if REAL
    CHECK(bbf_app_registry_quarantined(a) == 1);
    CHECK(strstr(bbf_app_startup_report(a), "QUARANTINED") != NULL);
    CHECK(bbf_app_service_status(a, BBF_SVC_PACKAGES) != BBF_OK);
    CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_UPDATE), BBF_E_UNAVAILABLE);
    CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_HOST), BBF_OK);     /* core + UI continue, host without gate */
    CHECK_EQ_INT(bbf_app_service_status(a, BBF_SVC_STORAGE), BBF_OK);
    CHECK_EQ_INT(bbf_app_registry_restore(a, "x", &e), BBF_E_STATE);
    CHECK_EQ_INT(bbf_store_create_workspace(&g_sc, "q", ws, &e), BBF_OK);
    CHECK_EQ_INT(bbf_app_workspace_open(a, ws, NULL, &e), BBF_OK);
    CHECK(bbf_app_pin_report(a) == NULL);   /* no package manager: nothing classified, nothing offered */
    {   /* no registry binding in this process: storage refuses every package pin, verified or legacy (CR3-04) */
        bbf_store *s = bbf_store_open(&g_sc, ws, &e);
        char *bid = s ? bbf_ws_setting_get(s, "app.default_brand", "") : NULL;
        bbf_scope sc;
        if (s && bid && bbf_scope_for(s, bid, &sc, &e) == BBF_OK) {
            CHECK_EQ_INT(bbf_pin_add_verified(s, &sc, "workspace", ws, "bb.any", "1.0.0", pin, &e), BBF_E_UNAVAILABLE);
            CHECK_EQ_INT(bbf_pin_add(s, &sc, "workspace", ws, "bb.any", "1.0.0", pin, &e), BBF_E_UNAVAILABLE);
        } else {
            CHECK(0);
        }
        bbf_free(bid);
        bbf_store_close(s);
    }
    /* the update state is untouched (no recovery mutation of a plan it could not read) */
    {
        char *d = NULL;
        size_t n = 0;
        CHECK(bbf_read_file(p, &d, &n) == BBF_OK && n == 9 && !memcmp(d, "{not json", 9));
        bbf_free(d);
    }
#else
    CHECK(bbf_app_service_status(a, BBF_SVC_PACKAGES) != BBF_OK);
    (void)ws; (void)pin; (void)e;
#endif
    bbf_app_shutdown(a);
    CHECK(net_calls == 0);
    printf("app_quarantine=checked\n");
    return CHECK_DONE("test_app_compose quarantine");
}

int main(int argc, char **argv) {
    bbf_transport t;
    const char *m = argc > 1 ? argv[1] : "probe";
    memset(&t, 0, sizeof t);
    t.abi = 1;
    t.size = (uint32_t)sizeof t;
    t.name = "test-counting";
    t.download = cnt_dl;
    t.get_small = cnt_get;
    bbf_platform_init(NULL);
    bbf_net_set_transport(&t);
    if (!strcmp(m, "compose")) return mode_compose();
    if (!strcmp(m, "quarantine")) return mode_quarantine();
    return mode_probe();
}
