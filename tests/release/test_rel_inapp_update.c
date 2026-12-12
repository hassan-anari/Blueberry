/* PH09-REL-I01 — in-app update of a REAL installed engineering build through the EXISTING core update manager
 * (bbf_update, D-PACKAGES; unchanged) using CONTROLLED GitHub-Releases-shaped fixture metadata generated from the real
 * N and N+1 bundles (tools/release/bbrel.py fixture). Loopback fixture transport only: no live GitHub, no publication.
 * The update manifest is signed HERE with the fixed-seed TEST key (tests/packages fixtures, "test-*", never trusted by
 * the production verifier); the shipped binary's production trust store is empty, so this proves the mechanism with
 * real artifacts, not release authenticity. Test-trust executable: never staged, never shipped (F-04).
 *
 * usage: test_rel_inapp_update <fixture_dir> <app_root> <running_version> <expected_version> <user_data_dir> <work_dir>
 * Order: refusals first (unsigned manifest, empty trust store, interrupted then corrupted download), each leaving no
 * pending version; then the real update: check -> download_and_stage -> apply => activation pending = expected. The
 * trial confirmation is the real app's own health check, started by CI through the launcher afterwards.
 * Prints "inapp_update=checked" and exits 0 when every check passed. */
#include "pkg_fixture.h"
#include "bbf_update_internal.h"
#include "bbf/bbf_activation.h"
#include "bbf/bbf_net.h"
#include <stdio.h>
#include <string.h>

static int g_fail, g_backups;
static char g_data[700], g_work[700];
#define T(cond, ...) do { if (cond) { printf("[PASS] "); } else { printf("[FAIL] "); g_fail++; } printf(__VA_ARGS__); printf("\n"); fflush(stdout); } while (0)

static int hk_jobs(void *u) { (void)u; return 0; }
static int hk_save(void *u, bbf_error *e) { (void)u; (void)e; return BBF_OK; }
/* fixture data hooks: copy the user's fixture notes file aside / back (the real app's hooks back up workspaces) */
static int hk_backup(void *u, const char *from, const char *to, char *id, size_t cap, bbf_error *e) {
    char a[900], b[900], *d; size_t n;
    (void)u; (void)from;
    snprintf(a, sizeof a, "%s/notes.txt", g_data);
    snprintf(b, sizeof b, "%s/backup-notes-%s.txt", g_work, to);
    if (!(d = fx_read(a, &n))) return bbf_err(e, BBF_E_NOT_FOUND, "fixture", "no user data to back up");
    fx_write(b, d, n); bbf_free(d);
    snprintf(id, cap, "ph09-%s", to);
    g_backups++;
    return BBF_OK;
}
static int hk_restore(void *u, const char *id, bbf_error *e) { (void)u; (void)id; (void)e; return BBF_OK; }

static bbf_update *open_u(const char *app_root, const char *running, bbf_pkgmgr *pm, fx_transport *ft, bbf_error *e) {
    bbf_update_config c;
    bbf_update_hooks h;
    bbf_update *u;
    char tmp[800];
    snprintf(tmp, sizeof tmp, "%s/tmp", g_work);
    bbf_mkdirs(tmp);
    BBF_STRUCT_INIT_HEADER(c, bbf_update_config, 1);
    c.app_root = app_root; c.temp_root = tmp; c.current_version = running; c.platform = bbf_platform_tag(); c.core_api = 1;
    c.releases_url = FX_URL "/releases.json";
    BBF_STRUCT_INIT_HEADER(h, bbf_update_hooks, 1);
    h.active_jobs = hk_jobs; h.save_work = hk_save; h.backup_data = hk_backup; h.restore_data = hk_restore;
    u = bbf_update_open(&c, &h, pm, e);
    if (u) bbf_update__set_transport(u, &ft->t);
    return u;
}

static int pending_is_empty(const char *app_root) {
    bbf_activation a;
    BBF_STRUCT_INIT_HEADER(a, bbf_activation, 1);
    return bbf_activation_read(app_root, &a, NULL) == BBF_OK && !a.pending[0];
}

int main(int argc, char **argv) {
    const char *fx, *app_root, *running, *expect;
    char mp[900], sp[920], *m, pmroot[800], pmroot0[800];
    size_t mn = 0;
    fx_key k_upd;
    bbf_pkgmgr *pm, *empty;
    fx_transport ft;
    bbf_update *u;
    bbf_error e;
    int found = 0, rc;
    if (argc != 7) { fprintf(stderr, "usage: %s <fixture_dir> <app_root> <running> <expected> <user_data_dir> <work_dir>\n", argv[0]); return 2; }
    fx = argv[1]; app_root = argv[2]; running = argv[3]; expect = argv[4];
    bbf_strlcpy(g_data, argv[5], sizeof g_data);
    bbf_strlcpy(g_work, argv[6], sizeof g_work);
    memset(&e, 0, sizeof e);
    bbf_platform_init(&e);
    bbf_mkdirs(g_work);
    fx_key_make(&k_upd, "test-update", 31);
    snprintf(pmroot, sizeof pmroot, "%s/pm", g_work);
    snprintf(pmroot0, sizeof pmroot0, "%s/pm-empty", g_work);
    pm = fx_open(pmroot, &e);
    bbf_pkg_trust_add(pm, k_upd.id, k_upd.pub, "update", &e);
    empty = fx_open(pmroot0, &e);                    /* production-shaped: no update key */
    fx_transport_init(&ft, fx);
    snprintf(mp, sizeof mp, "%s/v%s/blueberry-update-%s.json", fx, expect, bbf_platform_tag());
    snprintf(sp, sizeof sp, "%s.sig", mp);
    m = fx_read(mp, &mn);
    T(m != NULL, "fixture update manifest for %s present (%s)", expect, mp);
    if (!m) return 1;
    bbf_remove(sp);

    /* 1. unsigned engineering manifest: never offered */
    u = open_u(app_root, running, pm, &ft, &e);
    rc = bbf_update_check(u, 1, &found, &e);
    T(rc != BBF_OK && pending_is_empty(app_root), "unsigned manifest refused (%s: %s)", bbf_status_name(rc), e.message);
    bbf_update_close(u);

    {   /* sign the exact bytes the installer verified with the fixed-seed TEST key */
        char *sig = fx_sign(&k_upd, PKG_DOMAIN_UPDATE, m, mn);
        fx_write_str(sp, sig);
        bbf_free(sig);
    }
    /* 2. production-shaped trust store (no keys): test-signed manifest never offered */
    u = open_u(app_root, running, empty, &ft, &e);
    found = 0;
    rc = bbf_update_check(u, 1, &found, &e);
    T(!(rc == BBF_OK && found) && pending_is_empty(app_root), "empty trust store: nothing offered (%s, found=%d)", bbf_status_name(rc), found);
    bbf_update_close(u);

    /* 3. trusted fixture: check finds exactly the expected stable release (drafts / pre-releases / junk tags ignored) */
    u = open_u(app_root, running, pm, &ft, &e);
    found = 0;
    rc = bbf_update_check(u, 1, &found, &e);
    {
        char *s = bbf_update_status_json(u);
        T(rc == BBF_OK && found && s && strstr(s, expect), "check: %s available (%s)", expect, rc == BBF_OK ? "ok" : e.message);
        bbf_free(s);
    }
    /* 4. interrupted download, then corrupted download: verification refuses, nothing staged or pending */
    ft.fail_mode = 2;
    rc = bbf_update_download_and_stage(u, NULL, &e);
    T(rc != BBF_OK && pending_is_empty(app_root), "interrupted download not staged (%s)", bbf_status_name(rc));
    ft.fail_mode = 0;
    ft.corrupt_download = 1;
    rc = bbf_update_download_and_stage(u, NULL, &e);
    T(rc == BBF_E_VERIFY && pending_is_empty(app_root), "corrupted payload refused by SHA-256 (%s)", bbf_status_name(rc));
    ft.corrupt_download = 0;
    bbf_update_close(u);

    /* 5. the real update: download + verify + stage into versions/<v>, apply (data backup) -> pending trial */
    u = open_u(app_root, running, pm, &ft, &e);
    found = 0;
    rc = bbf_update_check(u, 1, &found, &e);
    if (rc == BBF_OK && found) rc = bbf_update_download_and_stage(u, NULL, &e);
    T(rc == BBF_OK && bbf_update_state_get(u) == BBF_UPD_STAGED, "download_and_stage %s (%s)", expect, rc == BBF_OK ? "staged" : e.message);
    rc = bbf_update_apply(u, &e);
    {
        bbf_activation a;
        BBF_STRUCT_INIT_HEADER(a, bbf_activation, 1);
        bbf_activation_read(app_root, &a, NULL);
        T(rc == BBF_OK && !strcmp(a.pending, expect) && !strcmp(a.current, running),
          "apply: current=%s pending=%s data_backup_hook_calls=%d (manifest data_migration=false) (%s)", a.current, a.pending, g_backups, rc == BBF_OK ? "ok" : e.message);
    }
    {
        char ex[900];
        snprintf(ex, sizeof ex, "%s/versions/%s/%s", app_root, expect, BBF_ACTIVATION_ENTRY);
        T(bbf_exists(ex), "versions/%s/%s staged by the update manager", expect, BBF_ACTIVATION_ENTRY);
    }
    bbf_update_close(u);
    bbf_free(m);
    bbf_pkg_close(pm);
    bbf_pkg_close(empty);
    printf("inapp_update=%s failures=%d\n", g_fail ? "FAILED" : "checked", g_fail);
    return g_fail ? 1 : 0;
}
