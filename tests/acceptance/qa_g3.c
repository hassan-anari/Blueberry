/* E-QA G3 independent composition acceptance (Phase 02 final candidate, CR-004 / CR-003 r2 §6). Owner: E-QA.
 * Black-box through the public bbf_app.h / bbf_storage*.h / bbf_net.h contracts only. One process per mode, because the
 * registry binding is process-wide:
 *   probe     G3-P*: v1-sized and truncated bbf_app_config (fields beyond size never read), probe mode refuses every
 *             compose-only entry point, network stays denied, nothing is quarantined.
 *   compose   G3-C*: real roots: network denied after init and no transport call; a failed workspace switch keeps the
 *             previous context; a registry restore from a missing backup fails but reopens pm/update/host (no silent
 *             degradation, no quarantine); workspace ids validated; truncated config refused.
 *   incompat  G3-I*: packages.db with a newer schema (user_version 99) quarantines the run through the composition root:
 *             no package manager, no update manager, registry restore refused, workspaces still open, the file is
 *             byte-identical after the run (no JSON fallback, no rewrite).
 * Configuration-aware: without real C storage + real D packages every mode reports BLOCKED (exit 79, never PASS). */
#include "qa.h"
#include "bbf/bbf_app.h"
#include "bbf/bbf_net.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include <stddef.h>

#ifndef QA_REAL_COMPOSE
#define QA_REAL_COMPOSE 0
#endif

static int net_calls;
static int cnt_dl(void *u, const char *url, const char *dst, int r, volatile int *c, void (*p)(void *, uint64_t, uint64_t), void *pu, bbf_error *err) {
    (void)u; (void)url; (void)dst; (void)r; (void)c; (void)p; (void)pu; (void)err; net_calls++; return BBF_E_NETWORK;
}
static int cnt_get(void *u, const char *url, size_t m, char **d, size_t *l, bbf_error *err) { (void)u; (void)url; (void)m; (void)d; (void)l; (void)err; net_calls++; return BBF_E_NETWORK; }
static void counting_transport(void) {
    static bbf_transport t;
    memset(&t, 0, sizeof t); t.abi = 1; t.size = (uint32_t)sizeof t; t.name = "qa-g3-counting"; t.download = cnt_dl; t.get_small = cnt_get;
    bbf_net_set_transport(&t);
}

static char g_root[600];
static bbf_paths g_p;
static bbf_store_config g_sc;
static int setup(const char *tag) {
    bbf_error e;
    if (qa_tmpdir(g_root, sizeof g_root, tag) != 0 || bbf_paths_init(&g_p, g_root, &e) != BBF_OK) return -1;
    BBF_STRUCT_INIT_HEADER(g_sc, bbf_store_config, 1);
    g_sc.user_root = bbf_root(&g_p, BBF_ROOT_USER);
    g_sc.backups_root = bbf_root(&g_p, BBF_ROOT_BACKUPS);
    g_sc.temp_root = bbf_root(&g_p, BBF_ROOT_TEMP);
    return 0;
}
static bbf_app *start(bbf_error *e) {
    bbf_app_config c;
    BBF_STRUCT_INIT_HEADER(c, bbf_app_config, 1);
    c.data_root = g_root; c.headless = 1; c.locale = BBF_LOCALE_EN;
    return bbf_app_init(&c, e);
}

/* ---------------------------------------------------------------- probe */
static void mode_probe(void) {
    bbf_error e;
    bbf_app *a;
    /* a v1 caller: the struct ends at BBF_APP_CONFIG_V1_SIZE; the bytes after it are garbage and must never be read */
    union { bbf_app_config c; unsigned char raw[sizeof(bbf_app_config) + 64]; } u;
    memset(&u, 0xA5, sizeof u);
    u.c.abi = 1; u.c.size = BBF_APP_CONFIG_V1_SIZE; u.c.data_root = NULL; u.c.headless = 1; u.c.locale = -1;
    qa_expect("G3-P1", BBF_APP_CONFIG_V1_SIZE == (uint32_t)offsetof(bbf_app_config, launch_version) &&
              BBF_APP_CONFIG_V1_SIZE < (uint32_t)sizeof(bbf_app_config),
              "v1 size is the offset of the first additive field (%u < %u)", (unsigned)BBF_APP_CONFIG_V1_SIZE, (unsigned)sizeof(bbf_app_config));
    a = bbf_app_init(&u.c, &e);
    if (!a) { qa_fail("G3-P2", "v1-sized config refused (%s)", bbf_status_name(e.code)); return; }
    {
        const char *r = bbf_app_startup_report(a);
        qa_expect("G3-P2", r && strstr(r, "mode      probe") && !strstr(r, "(trial)") && strstr(r, "network access: none"),
                  "v1-sized headless config: probe mode, garbage launch_version/trial/app_root beyond size not read");
    }
    qa_expect("G3-P3", bbf_app_workspace_open(a, "00000000-0000-4000-8000-000000000000", NULL, &e) == BBF_E_STATE &&
              bbf_app_workspace_close(a) == BBF_E_STATE && bbf_app_registry_restore(a, "x", &e) == BBF_E_STATE &&
              bbf_app_workspace_restore(a, "00000000-0000-4000-8000-000000000000", "x", &e) == BBF_E_STATE &&
              bbf_app_registry_quarantined(a) == 0 && bbf_app_pin_report(a) == NULL,
              "probe mode refuses every compose-only entry point (STATE), not quarantined, no pin report");
    qa_expect("G3-P4", bbf_net_authorized() == 0 && bbf_app_service_status(a, BBF_SVC_UPDATE) == BBF_E_UNAVAILABLE &&
              bbf_app_service_status(a, BBF_SVC_UI) != BBF_OK,
              "probe: network denied, no update manager (no update state written), no UI claimed");
    bbf_app_shutdown(a);
    u.c.size = BBF_APP_CONFIG_V1_SIZE - 1;
    a = bbf_app_init(&u.c, &e);
    qa_expect("G3-P5", a == NULL && e.code == BBF_E_INCOMPATIBLE, "config smaller than v1 refused INCOMPATIBLE (%s)", a ? "accepted" : bbf_status_name(e.code));
    bbf_app_shutdown(a);
    u.c.size = (uint32_t)sizeof(bbf_app_config); u.c.abi = 2;
    a = bbf_app_init(&u.c, &e);
    qa_expect("G3-P6", a == NULL && e.code == BBF_E_INCOMPATIBLE, "unknown abi refused INCOMPATIBLE");
    bbf_app_shutdown(a);
}

/* ---------------------------------------------------------------- compose */
static void mode_compose(void) {
    bbf_error e;
    bbf_app *a;
    char ws1[37], ws2[37];
    int s;
    if (setup("g3-compose") != 0) { qa_fail("G3-C0", "temp roots"); return; }
    counting_transport();
    a = start(&e);
    if (!a) { qa_fail("G3-C1", "compose init failed (%s)", bbf_status_name(e.code)); return; }
    qa_expect("G3-C1", bbf_app_service_status(a, BBF_SVC_PACKAGES) == BBF_OK && bbf_app_service_status(a, BBF_SVC_UPDATE) == BBF_OK &&
              bbf_app_service_status(a, BBF_SVC_STORAGE) == BBF_OK && bbf_app_registry_quarantined(a) == 0 &&
              strstr(bbf_app_startup_report(a), "registry  bound") != NULL,
              "compose on real roots: pm, update, storage OK, registry bound, not quarantined");
    qa_expect("G3-C2", bbf_net_authorized() == 0 && net_calls == 0, "after compose: network denied, %d transport calls", net_calls);
    qa_expect("G3-C3", bbf_app_workspace_open(a, "short", NULL, &e) == BBF_E_ARG &&
              bbf_app_workspace_open(a, "00000000-0000-4000-8000-000000000000", "bad", &e) == BBF_E_ARG,
              "workspace/brand ids validated (ARG)");
    if (bbf_store_create_workspace(&g_sc, "g3-one", ws1, &e) != BBF_OK || bbf_store_create_workspace(&g_sc, "g3-two", ws2, &e) != BBF_OK) {
        qa_fail("G3-C4", "workspace setup (%s)", bbf_status_name(e.code));
    } else {
        const char *before;
        char keep[512];
        s = bbf_app_workspace_open(a, ws1, NULL, &e);
        before = bbf_app_pin_report(a);
        snprintf(keep, sizeof keep, "%s", before ? before : "");
        /* switching to a workspace that does not exist must fail and keep ws1 as the open context */
        {
            int s2 = bbf_app_workspace_open(a, "00000000-0000-4000-8000-0000000000ff", NULL, &e);
            const char *after = bbf_app_pin_report(a);
            qa_expect("G3-C4", s == BBF_OK && s2 != BBF_OK && before && after && !strcmp(keep, after),
                      "failed switch (%s) keeps the previous workspace context and its reconcile report", bbf_status_name(s2));
        }
        /* after a successful switch and close, the pin context is gone */
        s = bbf_app_workspace_open(a, ws2, NULL, &e);
        qa_expect("G3-C5", s == BBF_OK && bbf_app_workspace_close(a) == BBF_OK && bbf_app_pin_report(a) == NULL &&
                  bbf_app_workspace_close(a) == BBF_OK,
                  "switch then close: no pin report without a workspace; second close is a no-op");
    }
    /* a registry restore from a missing backup: refused by D, and steps 3-5 are reopened (never left without pm) */
    s = bbf_app_registry_restore(a, "/nonexistent/qa-g3-no-such-backup.db", &e);
    qa_expect("G3-C6", s != BBF_OK && bbf_app_service_status(a, BBF_SVC_PACKAGES) == BBF_OK &&
              bbf_app_service_status(a, BBF_SVC_UPDATE) == BBF_OK && bbf_app_service_status(a, BBF_SVC_HOST) == BBF_OK &&
              bbf_app_registry_quarantined(a) == 0,
              "registry restore of a missing backup -> %s; pm, update and host reopened, not quarantined", bbf_status_name(s));
    qa_expect("G3-C7", bbf_net_authorized() == 0 && net_calls == 0, "after workspace and restore operations: network denied, %d transport calls", net_calls);
    bbf_app_shutdown(a);
    qa_expect("G3-C8", bbf_net_authorized() == 0, "after shutdown: network denied");
}

/* ---------------------------------------------------------------- incompat */
static void mode_incompat(void) {
    bbf_error e;
    bbf_app *a;
    char db[900], wal[900], *b0 = NULL, *b1 = NULL;
    size_t n0 = 0, n1 = 0, wn = 0;
    if (setup("g3-incompat") != 0) { qa_fail("G3-I0", "temp roots"); return; }
    a = start(&e);   /* first run: creates packages.db through D */
    if (!a) { qa_fail("G3-I0", "first compose failed (%s)", bbf_status_name(e.code)); return; }
    bbf_app_shutdown(a);
    snprintf(db, sizeof db, "%s/packages.db", bbf_root(&g_p, BBF_ROOT_PACKAGES));
    snprintf(wal, sizeof wal, "%s/packages.db-wal", bbf_root(&g_p, BBF_ROOT_PACKAGES));
    b0 = qa_read(db, &n0);
    { char *w = qa_read(wal, &wn); free(w); }
    if (!b0 || n0 < 100 || wn > 0) {
        qa_blocked("G3-I1", "setup: packages.db not created or WAL not checkpointed by the first run (%lu bytes, wal %lu)",
                   (unsigned long)n0, (unsigned long)wn);
        free(b0);
        return;
    }
    ((unsigned char *)b0)[60] = 0; ((unsigned char *)b0)[61] = 0; ((unsigned char *)b0)[62] = 0; ((unsigned char *)b0)[63] = 99;
    qa_write(db, b0, n0);
    a = start(&e);
    if (!a) { qa_fail("G3-I1", "second compose returned NULL (%s): a quarantined run must still start", bbf_status_name(e.code)); free(b0); return; }
    printf("%s", bbf_app_startup_report(a));
    qa_expect("G3-I1", bbf_app_registry_quarantined(a) == 1 && bbf_app_service_status(a, BBF_SVC_PACKAGES) == BBF_E_INCOMPATIBLE &&
              bbf_app_service_status(a, BBF_SVC_UPDATE) == BBF_E_UNAVAILABLE && strstr(bbf_app_startup_report(a), "QUARANTINED") != NULL,
              "newer-schema packages.db: run quarantined, packages %s, update %s",
              bbf_status_name(bbf_app_service_status(a, BBF_SVC_PACKAGES)), bbf_status_name(bbf_app_service_status(a, BBF_SVC_UPDATE)));
    qa_expect("G3-I2", bbf_app_service_status(a, BBF_SVC_HOST) == BBF_OK && bbf_app_service_status(a, BBF_SVC_STORAGE) == BBF_OK &&
              bbf_app_service_status(a, BBF_SVC_SETTINGS) == BBF_OK,
              "core, storage and settings continue in the quarantined run (host fails closed without a gate)");
    qa_expect("G3-I3", bbf_app_registry_restore(a, "x", &e) == BBF_E_STATE, "registry restore refused while quarantined");
    {
        char ws[37];
        int s = bbf_store_create_workspace(&g_sc, "g3-q", ws, &e) == BBF_OK ? bbf_app_workspace_open(a, ws, NULL, &e) : -1;
        qa_expect("G3-I4", s == BBF_OK && bbf_app_pin_report(a) == NULL,
                  "a workspace still opens in the quarantined run; no package manager, so nothing is reconciled or offered");
    }
    bbf_app_shutdown(a);
    b1 = qa_read(db, &n1);
    qa_expect("G3-I5", b1 && n1 == n0 && !memcmp(b0, b1, n0), "newer-schema packages.db byte-identical after the quarantined run (no rewrite, no fallback)");
    free(b0); free(b1);
}

int main(int argc, char **argv) {
    const char *m = argc > 1 ? argv[1] : "";
    char suite[32];
    snprintf(suite, sizeof suite, "g3_%s", *m ? m : "all");
    qa_begin(suite);
    bbf_platform_init(NULL);
#if !QA_REAL_COMPOSE
    qa_blocked("G3-00", "needs the real composition (real C storage + real D packages in one tree)");
    (void)mode_probe; (void)mode_compose; (void)mode_incompat;
#else
    if (!strcmp(m, "probe")) mode_probe();
    else if (!strcmp(m, "compose")) mode_compose();
    else if (!strcmp(m, "incompat")) mode_incompat();
    else if (!*m) {   /* CTest entry: each mode in its own process (process-wide registry binding) */
        static const char *const modes[] = { "probe", "compose", "incompat" };
        int i;
        for (i = 0; i < 3; i++) {
            int code = -1, r = qa_spawn_self(argv[0], modes[i], &code);
            if (r != 0) qa_fail("G3-RUN", "mode %s terminated abnormally (%d, code %d)", modes[i], r, code);
            else if (code == 0) qa_pass("G3-RUN", "mode %s PASS", modes[i]);
            else if (code == QA_SKIP_CODE) qa_blocked("G3-RUN", "mode %s BLOCKED", modes[i]);
            else qa_fail("G3-RUN", "mode %s FAIL (exit %d)", modes[i], code);
        }
    } else qa_fail("G3-00", "usage: qa_g3 [probe|compose|incompat]");
#endif
    return qa_end();
}
