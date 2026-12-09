/* Core update manager (public bbf_update.h, v1.2.0) against controlled GitHub Releases fixtures (loopback transport;
 * NO live GitHub, NO release publication) and Core's activation record (bbf_activation.h) driven as the launcher
 * would (bbf_activation_select), with fixture version directories. No process is replaced or restarted: every result
 * here is a FIXTURE result, not production integration evidence (REQ D-08 Windows evidence). Owner: D-PACKAGES. */
#include "pkg_fixture.h"
#include "bbf/bbf_net.h"
#include "bbf_update_internal.h"
#include "bbf/bbf_activation.h"
#include "bbf_check.h"
#include <string.h>

static fx_key k_upd, k_data;
static char g_root[600];
static int g_jobs;
static int g_backups, g_restores, g_backup_fail;

static int g_use_hook, g_in_use_130;
static int hk_in_use(void *u, const char *v) { (void)u; return g_in_use_130 && !strcmp(v, "1.3.0"); }
static int hk_jobs(void *u) { (void)u; return g_jobs; }
static int hk_save(void *u, bbf_error *e) { (void)u; (void)e; return BBF_OK; }
static int hk_backup(void *u, const char *from, const char *to, char *id, size_t cap, bbf_error *e) {
    char a[800], b[800], *d; size_t n;
    (void)u; (void)from;
    if (g_backup_fail) return bbf_err(e, BBF_E_DISK_FULL, "storage", "fixture: backup failed");
    snprintf(a, sizeof a, "%s/data.db", g_root); snprintf(b, sizeof b, "%s/data.db.bak-%s", g_root, to);
    d = fx_read(a, &n); fx_write(b, d, n); bbf_free(d);
    snprintf(id, cap, "bak-%s", to);
    g_backups++;
    return BBF_OK;
}
static int hk_restore(void *u, const char *id, bbf_error *e) {
    char a[800], b[800], *d; size_t n;
    (void)u; (void)e;
    snprintf(a, sizeof a, "%s/data.db", g_root); snprintf(b, sizeof b, "%s/data.db.%s", g_root, id);
    d = fx_read(b, &n); if (!d) return BBF_E_NOT_FOUND; fx_write(a, d, n); bbf_free(d);
    g_restores++;
    return BBF_OK;
}

/* the composition root's restart sequence (CR-003 §6 step 1): every package manager closed, the persisted restore plan
 * resumed WITHOUT a package manager (packages.db first), then the package manager opened again */
static char g_pmroot[700];
static bbf_pkgmgr *reopen_pm(bbf_pkgmgr *pm, const char *root, int *resumed, int *rrc);
static const char EXE[] = "MZ fixture core executable (not a real PE)";

/* release v<ver> with signed manifest; mode: 0 ok, 1 tamper manifest after signing, 2 sign with data key,
 * 3 manifest version != tag, 4 wrong platform, 5 foreign asset host, 6 corrupt payload, 7 migration */
static void release(const char *repo, const char *ver, int mode, char *json, size_t cap) {
    char zp[900], mp[900], sp[920], z[200], m[4096], *sig, zsha[65], h1[65], h2[65];
    uint64_t zb = 0;
    const char *lib = "core library v";
    fx_entry f[2];
    f[0].name = BBF_ACTIVATION_ENTRY; f[0].data = EXE; f[0].len = sizeof EXE - 1;
    f[1].name = "lib/core.txt"; f[1].data = lib; f[1].len = strlen(lib);
    snprintf(z, sizeof z, "Blueberry-core-%s-%s.zip", bbf_platform_tag(), ver);
    snprintf(zp, sizeof zp, "%s/%s", repo, z);
    fx_zip(zp, f, 2);
    bbf_sha256_file(zp, zsha, &zb);
    bbf_sha256_hex(EXE, sizeof EXE - 1, h1);
    bbf_sha256_hex(lib, strlen(lib), h2);
    snprintf(m, sizeof m, "{\"schema\":1,\"product\":\"blueberry-core\",\"version\":\"%s\",\"platform\":\"%s\",\"channel\":\"stable\",\"core_api\":1,"
             "\"entry\":\"%s\",\"data_migration\":%s,\"registry_format\":%d,\"payload\":{\"name\":\"%s\",\"sha256\":\"%s\",\"bytes\":%llu,\"unpacked_bytes\":%u},"
             "\"files\":[{\"path\":\"%s\",\"sha256\":\"%s\",\"bytes\":%u},{\"path\":\"lib/core.txt\",\"sha256\":\"%s\",\"bytes\":%u}]}",
             mode == 3 ? "7.7.7" : ver, mode == 4 ? "macos-arm64" : bbf_platform_tag(), BBF_ACTIVATION_ENTRY, mode == 7 ? "true" : "false", PKG_REGISTRY_FORMAT, z, zsha,
             (unsigned long long)zb, (unsigned)(sizeof EXE - 1 + strlen(lib)), BBF_ACTIVATION_ENTRY, h1, (unsigned)(sizeof EXE - 1), h2, (unsigned)strlen(lib));
    snprintf(mp, sizeof mp, "%s/blueberry-update-%s-%s.json", repo, bbf_platform_tag(), ver);
    snprintf(sp, sizeof sp, "%s.sig", mp);
    sig = fx_sign(mode == 2 ? &k_data : &k_upd, PKG_DOMAIN_UPDATE, m, strlen(m));
    if (mode == 1) m[strlen(m) - 3] = 'X';
    fx_write_str(mp, m);
    fx_write_str(sp, sig);
    bbf_free(sig);
    if (mode == 6) { size_t n; char *d = fx_read(zp, &n); d[n / 2] ^= 0x77; fx_write(zp, d, n); bbf_free(d); }
    snprintf(json, cap, "{\"tag_name\":\"v%s\",\"name\":\"Blueberry %s\",\"draft\":false,\"prerelease\":false,\"body\":\"notes %s\","
             "\"assets\":[{\"name\":\"blueberry-update-%s.json\",\"browser_download_url\":\"%s/blueberry-update-%s-%s.json\"},"
             "{\"name\":\"blueberry-update-%s.json.sig\",\"browser_download_url\":\"%s/blueberry-update-%s-%s.json.sig\"},"
             "{\"name\":\"%s\",\"browser_download_url\":\"%s/%s\"}]}",
             ver, ver, ver, bbf_platform_tag(), FX_URL, bbf_platform_tag(), ver, bbf_platform_tag(), FX_URL, bbf_platform_tag(), ver, z,
             mode == 5 ? "https://evil.example.com/x" : FX_URL, z);
}

/* the originally installed core: versions/<cur>/<entry> exists (installer's job), so Core can create the record */
static void base_install(const char *root, const char *cur) {
    char d[900], f[1000];
    snprintf(d, sizeof d, "%s/app/versions/%s", root, cur);
    snprintf(f, sizeof f, "%s/%s", d, BBF_ACTIVATION_ENTRY);
    if (!bbf_exists(f)) { bbf_mkdirs(d); fx_write_str(f, "MZ original core"); }
}

static bbf_update *open_u(const char *root, const char *running, bbf_pkgmgr *pm, fx_transport *ft, bbf_error *e) {
    bbf_update_config c;
    bbf_update_hooks h;
    bbf_update *u;
    char app[800], tmp[800];
    snprintf(app, sizeof app, "%s/app", root);
    snprintf(tmp, sizeof tmp, "%s/tmp", root);
    base_install(root, "1.0.0");
    BBF_STRUCT_INIT_HEADER(c, bbf_update_config, 1);
    c.app_root = app; c.temp_root = tmp; c.current_version = running; c.platform = bbf_platform_tag(); c.core_api = 1;
    c.releases_url = FX_URL "/releases.json";
    BBF_STRUCT_INIT_HEADER(h, bbf_update_hooks, 1);
    h.active_jobs = hk_jobs; h.save_work = hk_save; h.backup_data = hk_backup; h.restore_data = hk_restore;
    if (g_use_hook) h.version_in_use = hk_in_use;
    u = bbf_update_open(&c, &h, pm, e);
    if (u && ft) bbf_update__set_transport(u, &ft->t);
    return u;
}

/* the launcher (Core): chooses and counts; returns the version it would start */
static const char *launch(const char *root, int *trial) {
    static char v[64];
    char app[800];
    bbf_error e;
    int t = 0;
    snprintf(app, sizeof app, "%s/app", root);
    if (bbf_activation_select(app, v, sizeof v, &t, &e) != BBF_OK) { printf("select: %s\n", e.message); v[0] = 0; }
    if (trial) *trial = t;
    return v;
}

static void write_releases(const char *repo, const char *items) {
    char p[900], b[65536];
    snprintf(p, sizeof p, "%s/releases.json", repo);
    snprintf(b, sizeof b, "[%s]", items);
    fx_write_str(p, b);
}

static int st_has(bbf_update *u, const char *needle) { char *s = bbf_update_status_json(u); int r = s && strstr(s, needle); if (!r) printf("status: %s\n", s ? s : "(null)"); bbf_free(s); return r; }

/* scenario: one release with the given mode; returns bbf_update_check status */
static int scenario(bbf_pkgmgr *pm, const char *tag, int mode, int *found) {
    char root[700], repo[800], rel[4096];
    fx_transport ft;
    bbf_update *u;
    bbf_error e;
    int rc;
    fx_root(root, sizeof root, tag);
    snprintf(repo, sizeof repo, "%s/repo", root);
    bbf_mkdirs(repo);
    release(repo, "1.2.0", mode, rel, sizeof rel);
    write_releases(repo, rel);
    fx_transport_init(&ft, repo);
    u = open_u(root, "1.0.0", pm, &ft, &e);
    rc = bbf_update_check(u, 1, found, &e);
    if (rc == BBF_OK && *found && mode == 6) rc = bbf_update_download_and_stage(u, NULL, &e);
    bbf_update_close(u);
    bbf_rmtree(root);
    return rc;
}

static bbf_pkgmgr *reopen_pm(bbf_pkgmgr *pm, const char *root, int *resumed, int *rrc) {
    bbf_update_config c;
    bbf_update_hooks h;
    bbf_error e;
    char app[800], tmp[800];
    bbf_pkg_close(pm);
    snprintf(app, sizeof app, "%s/app", root);
    snprintf(tmp, sizeof tmp, "%s/tmp", root);
    BBF_STRUCT_INIT_HEADER(c, bbf_update_config, 1);
    c.app_root = app; c.temp_root = tmp; c.current_version = "1.0.0"; c.platform = bbf_platform_tag(); c.core_api = 1;
    BBF_STRUCT_INIT_HEADER(h, bbf_update_hooks, 1);
    h.restore_data = hk_restore;
    *rrc = bbf_update_resume_restore(&c, &h, resumed, &e);
    if (*rrc) printf("resume_restore: %s\n", e.message);
    pm = fx_open(g_pmroot, &e);
    bbf_pkg_trust_add(pm, k_upd.id, k_upd.pub, "update", &e);
    bbf_pkg_trust_add(pm, k_data.id, k_data.pub, "data", &e);
    return pm;
}

int main(void) {
    bbf_error e;
    char pmroot[600], repo[800], rels[16384], r1[4096], r2[4096], r3[4096], dp[900];
    bbf_pkgmgr *pm, *empty;
    fx_transport ft;
    bbf_update *u;
    int found = 0, rc;
    bbf_platform_init(&e);
    fx_key_make(&k_upd, "test-update", 31);
    fx_key_make(&k_data, "test-data", 32);
    fx_root(pmroot, sizeof pmroot, "upd-pm");
    empty = fx_open(pmroot, &e);                          /* trust store with no keys (production shape) */
    {
        fx_root(g_pmroot, sizeof g_pmroot, "upd-pm2"); pm = fx_open(g_pmroot, &e);
        bbf_pkg_trust_add(pm, k_upd.id, k_upd.pub, "update", &e);
        bbf_pkg_trust_add(pm, k_data.id, k_data.pub, "data", &e);
    }
    fx_root(g_root, sizeof g_root, "upd");
    snprintf(repo, sizeof repo, "%s/repo", g_root);
    bbf_mkdirs(repo);
    snprintf(dp, sizeof dp, "%s/data.db", g_root);
    fx_write_str(dp, "user data v1");

    /* ---- release list: stable 1.1.0 and 1.2.0; 1.10.0 pre-release, 9.0.0 draft, junk tags ignored */
    release(repo, "1.1.0", 0, r1, sizeof r1);
    release(repo, "1.2.0", 7, r2, sizeof r2);
    release(repo, "1.10.0", 0, r3, sizeof r3);
    { char *p = strstr(r3, "\"prerelease\":false"); memcpy(p, "\"prerelease\":true ", 18); }
    snprintf(rels, sizeof rels, "%s,%s,%s,{\"tag_name\":\"v9.0.0\",\"draft\":true,\"prerelease\":false,\"assets\":[]},"
             "{\"tag_name\":\"latest\",\"draft\":false,\"prerelease\":false,\"assets\":[]},{\"tag_name\":\"v1.3\",\"draft\":false,\"prerelease\":false,\"assets\":[]},"
             "{\"tag_name\":\"v1.4.0-rc.1\",\"draft\":false,\"prerelease\":false,\"assets\":[]}", r1, r2, r3);
    write_releases(repo, rels);
    fx_transport_init(&ft, repo);

    /* no network at open; production path (bbf_net) without the user's authorization -> FORBIDDEN, no backoff */
    u = open_u(g_root, "1.0.0", pm, NULL, &e);
    CHECK(u != NULL && bbf_update_state_get(u) == BBF_UPD_IDLE && ft.requests == 0);
    CHECK(bbf_net_authorized() == 0 && bbf_update_check(u, 1, &found, &e) == BBF_E_FORBIDDEN && !found);
    bbf_update_close(u);
    {   /* pre-release channel is a future opt-in; strict versions; a package manager is required */
        bbf_update_config c; BBF_STRUCT_INIT_HEADER(c, bbf_update_config, 1); c.app_root = g_root; c.temp_root = g_root; c.current_version = "1.0.0"; c.platform = "x"; c.allow_prerelease = 1;
        CHECK(bbf_update_open(&c, NULL, pm, &e) == NULL && e.code == BBF_E_UNSUPPORTED);
        c.allow_prerelease = 0; c.current_version = "v1.0";
        CHECK(bbf_update_open(&c, NULL, pm, &e) == NULL && e.code == BBF_E_ARG);   /* F-08 */
        c.current_version = "1.0.0";
        CHECK(bbf_update_open(&c, NULL, NULL, &e) == NULL && e.code == BBF_E_ARG);
        CHECK(bbf_update_state_get(NULL) == BBF_E_ARG && !strcmp(bbf_update_state_name(BBF_UPD_TRIAL), "trial"));
    }
    /* empty (production-shaped) trust store: nothing is ever offered */
    {
        char r[700]; bbf_update *u0; fx_root(r, sizeof r, "upd-empty");
        u0 = open_u(r, "1.0.0", empty, &ft, &e);
        CHECK(bbf_update_check(u0, 1, &found, &e) == BBF_E_UNTRUSTED && !found);
        bbf_update_close(u0); bbf_rmtree(r);
    }
    /* network down -> bounded backoff honoured even by a manual check; rate limit -> >= 1 h */
    {
        char r[700]; bbf_update *u0; fx_transport f2; fx_root(r, sizeof r, "upd-net");
        fx_transport_init(&f2, repo);
        f2.fail_mode = 1;
        u0 = open_u(r, "1.0.0", pm, &f2, &e);
        CHECK(bbf_update_check(u0, 1, &found, &e) == BBF_E_NETWORK);
        f2.fail_mode = 0;
        CHECK(bbf_update_check(u0, 1, &found, &e) == BBF_E_BUSY && f2.requests == 1);      /* no retry storm */
        bbf_update_close(u0); bbf_rmtree(r);
        fx_root(r, sizeof r, "upd-rate");
        f2.fail_mode = 3;
        u0 = open_u(r, "1.0.0", pm, &f2, &e);
        CHECK(bbf_update_check(u0, 1, &found, &e) == BBF_E_BUSY);
        CHECK(st_has(u0, "\"next_check_ms\":"));
        bbf_update_close(u0); bbf_rmtree(r);
    }
    /* ---- negative releases (each in isolation) */
    CHECK(scenario(pm, "u-tamper", 1, &found) == BBF_E_VERIFY && !found);
    CHECK(scenario(pm, "u-class", 2, &found) == BBF_E_UNTRUSTED && !found);          /* data key cannot sign core */
    CHECK(scenario(pm, "u-ver", 3, &found) == BBF_E_VERIFY && !found);               /* tag != signed version */
    CHECK(scenario(pm, "u-plat", 4, &found) == BBF_E_INCOMPATIBLE && !found);
    CHECK(scenario(pm, "u-host", 5, &found) == BBF_E_FORBIDDEN && !found);           /* asset URL from metadata, GitHub hosts only */
    CHECK(scenario(pm, "u-payload", 6, &found) == BBF_E_VERIFY);                     /* payload hash mismatch at stage */

    /* ---- happy path: discover 1.2.0 (not 1.10.0 pre-release, not the draft, not lexicographic) */
    u = open_u(g_root, "1.0.0", pm, &ft, &e);
    rc = bbf_update_check(u, 1, &found, &e);
    if (rc) printf("check: %s\n", e.message);
    CHECK(rc == BBF_OK && found && bbf_update_state_get(u) == BBF_UPD_AVAILABLE && st_has(u, "\"available\":\"1.2.0\""));
    CHECK(bbf_update_check(u, 0, &found, &e) == BBF_OK && !found);                        /* interval: no automatic re-check */
    CHECK(bbf_update_apply(u, &e) == BBF_E_STATE);                                         /* nothing staged yet */
    {   /* interrupted download, then cancellation, then success (resume path) */
        volatile int cancel = 0;
        bbf_progress pr;
        pr.user = NULL; pr.report = NULL; pr.cancel = &cancel;
        ft.fail_mode = 2;
        CHECK(bbf_update_download_and_stage(u, NULL, &e) == BBF_E_INTERRUPTED && bbf_update_state_get(u) == BBF_UPD_AVAILABLE);
        cancel = 1;
        CHECK(bbf_update_download_and_stage(u, &pr, &e) == BBF_CANCELLED && bbf_update_state_get(u) == BBF_UPD_AVAILABLE);
        cancel = 0;
        rc = bbf_update_download_and_stage(u, &pr, &e);
        if (rc) printf("stage: %s\n", e.message);
        CHECK(rc == BBF_OK && bbf_update_state_get(u) == BBF_UPD_STAGED);
    }
    {
        char x[900];
        snprintf(x, sizeof x, "%s/app/versions/1.2.0/%s", g_root, BBF_ACTIVATION_ENTRY);
        CHECK(bbf_exists(x));
        snprintf(x, sizeof x, "%s/app/versions/1.0.0/%s", g_root, BBF_ACTIVATION_ENTRY);
        { size_t n; char *d = fx_read(x, &n); CHECK(d && !strcmp(d, "MZ original core")); bbf_free(d); }   /* running version untouched */
    }
    /* active jobs defer the restart; postponement respected; failed backup leaves everything staged */
    g_jobs = 2;
    CHECK(bbf_update_apply(u, &e) == BBF_E_BUSY && bbf_update_state_get(u) == BBF_UPD_STAGED);
    g_jobs = 0;
    bbf_update_postpone(u, bbf_unix_ms() + 3600000);
    CHECK(bbf_update_apply(u, &e) == BBF_E_STATE);
    bbf_update_postpone(u, 0);
    g_backup_fail = 1;
    CHECK(bbf_update_apply(u, &e) == BBF_E_DISK_FULL && bbf_update_state_get(u) == BBF_UPD_STAGED);
    g_backup_fail = 0;
    CHECK(bbf_update_apply(u, &e) == BBF_OK && bbf_update_state_get(u) == BBF_UPD_PENDING_RESTART && g_backups == 1 && st_has(u, "\"restart_required\":true"));
    bbf_update_close(u);

    /* ---- launcher (Core) counts trial boots durably; never healthy -> Core rolls back, D restores data, no retry loop */
    {
        int trial = 0;
        CHECK(!strcmp(launch(g_root, &trial), "1.2.0") && trial == 1);
        u = open_u(g_root, "1.2.0", pm, &ft, &e);                                   /* the trial process starts... */
        CHECK(bbf_update_state_get(u) == BBF_UPD_TRIAL);
        fx_write_str(dp, "user data MIGRATED by 1.2.0 then crashed");             /* ...touches data and crashes */
        bbf_update_close(u);
        CHECK(!strcmp(launch(g_root, &trial), "1.2.0") && trial == 1);             /* attempt 2 of 2 */
        CHECK(!strcmp(launch(g_root, &trial), "1.0.0") && trial == 0);             /* exhausted -> known-good */
        {   /* F-38: the packages.db step needs storage's exclusive lock, so it never runs while a package manager is open;
             * the old app's startup resumes the plan pm-less first (bbf_update_resume_restore), packages.db first */
            int resumed = -1, rrc = -1;
            pm = reopen_pm(pm, g_root, &resumed, &rrc);
            CHECK(rrc == BBF_OK && resumed == (PKG_BACKEND_PKGREG ? 2 : 1) && pm != NULL);
            pm = reopen_pm(pm, g_root, &resumed, &rrc);
            CHECK(rrc == BBF_OK && resumed == 0);                                      /* idempotent: nothing pending */
        }
        u = open_u(g_root, "1.0.0", pm, &ft, &e);                                   /* old app: plan already done */
        CHECK(bbf_update_state_get(u) == BBF_UPD_ROLLED_BACK && g_restores == 1 && st_has(u, "\"restore_pending\":false"));
        { size_t n; char *d = fx_read(dp, &n); CHECK(d && n == 12 && !memcmp(d, "user data v1", 12)); bbf_free(d); }   /* old data intact */
        CHECK(st_has(u, "\"bad_versions\":[\"1.2.0\"]"));
        CHECK(bbf_update_check(u, 1, &found, &e) == BBF_OK && found && st_has(u, "\"available\":\"1.1.0\""));   /* 1.2.0 never auto-retried */
        bbf_update_close(u);
        u = open_u(g_root, "1.0.0", pm, &ft, &e);                                   /* restore is not repeated */
        CHECK(g_restores == 1);
        bbf_update_close(u);
    }

    {   /* restart recovery: a staging directory left by a killed process is discarded at the next start */
        char r[700], rp[800], a[4096], x[900];
        bbf_update *w;
        fx_transport f5;
        fx_root(r, sizeof r, "upd-crash");
        snprintf(rp, sizeof rp, "%s/repo", r);
        bbf_mkdirs(rp);
        release(rp, "1.2.0", 0, a, sizeof a);
        write_releases(rp, a);
        fx_transport_init(&f5, rp);
        w = open_u(r, "1.0.0", pm, &f5, &e);
        CHECK(bbf_update_check(w, 1, &found, &e) == BBF_OK && found);
        bbf_update_close(w);
        snprintf(x, sizeof x, "%s/app/versions/1.2.0.staging/%s", r, BBF_ACTIVATION_ENTRY);
        { char d[900]; snprintf(d, sizeof d, "%s/app/versions/1.2.0.staging", r); bbf_mkdirs(d); }
        fx_write_str(x, "MZ partial");
        w = open_u(r, "1.0.0", pm, &f5, &e);
        CHECK(!bbf_exists(x) && bbf_update_state_get(w) == BBF_UPD_AVAILABLE && st_has(w, "interrupted staging"));
        CHECK(bbf_update_download_and_stage(w, NULL, &e) == BBF_OK);
        bbf_update_close(w);
        bbf_rmtree(r);
    }
    /* ---- healthy update path, then a second update, explicit failure, and last-known-good recovery */
    {
        char r[700], rp[800], a[4096], b[4096], list[9000];
        bbf_update *w;
        fx_transport f3;
        int trial;
        fx_root(r, sizeof r, "upd-ok");
        snprintf(rp, sizeof rp, "%s/repo", r);
        bbf_mkdirs(rp);
        release(rp, "1.2.0", 0, a, sizeof a);
        write_releases(rp, a);
        fx_transport_init(&f3, rp);
        w = open_u(r, "1.0.0", pm, &f3, &e);
        CHECK(bbf_update_health_ok(w, &e) == BBF_OK && bbf_update_state_get(w) == BBF_UPD_IDLE);   /* no trial: no-op */
        CHECK(bbf_update_health_failed(w, "x", &e) == BBF_E_STATE);
        CHECK(bbf_update_check(w, 1, &found, &e) == BBF_OK && found);
        CHECK(bbf_update_download_and_stage(w, NULL, &e) == BBF_OK && bbf_update_apply(w, &e) == BBF_OK);
        CHECK(bbf_update_check(w, 1, &found, &e) == BBF_E_STATE);                  /* pending: no new check */
        bbf_update_close(w);
        CHECK(!strcmp(launch(r, &trial), "1.2.0") && trial == 1);
        w = open_u(r, "1.2.0", pm, &f3, &e);
        CHECK(bbf_update_state_get(w) == BBF_UPD_TRIAL);
        CHECK(bbf_update_health_ok(w, &e) == BBF_OK && !strcmp(bbf_update_current(w), "1.2.0") && st_has(w, "\"known_good\":\"1.0.0\""));
        CHECK(bbf_update_health_ok(w, &e) == BBF_OK);                              /* idempotent */
        CHECK(!strcmp(launch(r, &trial), "1.2.0") && trial == 0);
        CHECK(bbf_update_check(w, 1, &found, &e) == BBF_OK && !found);             /* replay of current: nothing */
        /* signed downgrade offered by the server is ignored (floor) */
        release(rp, "1.1.0", 0, b, sizeof b);
        write_releases(rp, b);
        CHECK(bbf_update_check(w, 1, &found, &e) == BBF_OK && !found);
        /* 1.3.0: explicit health failure -> immediate rollback to 1.2.0 */
        release(rp, "1.3.0", 0, b, sizeof b);
        snprintf(list, sizeof list, "%s,%s", a, b);
        write_releases(rp, list);
        CHECK(bbf_update_check(w, 1, &found, &e) == BBF_OK && found && bbf_update_download_and_stage(w, NULL, &e) == BBF_OK && bbf_update_apply(w, &e) == BBF_OK);
        bbf_update_close(w);
        CHECK(!strcmp(launch(r, &trial), "1.3.0") && trial == 1);
        w = open_u(r, "1.3.0", pm, &f3, &e);
        CHECK(bbf_update_health_failed(w, "fixture: health probe failed", &e) == BBF_E_STATE && !strcmp(bbf_update_current(w), "1.2.0"));
        bbf_update_close(w);
        CHECK(!strcmp(launch(r, &trial), "1.2.0") && trial == 0);
        w = open_u(r, "1.2.0", pm, &f3, &e);
        CHECK(bbf_update_state_get(w) == BBF_UPD_ROLLED_BACK);
        CHECK(bbf_update_check(w, 1, &found, &e) == BBF_OK && !found);             /* failed 1.3.0 not offered again */
        /* explicit last-known-good recovery to the retained 1.0.0: original core has no signed update manifest */
        CHECK(bbf_update_recover_last_known_good(w, &e) == BBF_E_VERIFY);
        bbf_update_close(w);
        bbf_rmtree(r);
    }
    {   /* last-known-good recovery between two signed updates; DEC-011 boundary; retention */
        char r[700], rp[800], a[4096], b[4096], list[9000];
        bbf_update *w;
        fx_transport f4;
        int trial;
        fx_root(r, sizeof r, "upd-lkg");
        snprintf(rp, sizeof rp, "%s/repo", r);
        bbf_mkdirs(rp);
        release(rp, "1.2.0", 0, a, sizeof a);
        write_releases(rp, a);
        fx_transport_init(&f4, rp);
        w = open_u(r, "1.0.0", pm, &f4, &e);
        bbf_update_check(w, 1, &found, &e); bbf_update_download_and_stage(w, NULL, &e); bbf_update_apply(w, &e); bbf_update_close(w);
        launch(r, &trial);
        w = open_u(r, "1.2.0", pm, &f4, &e); bbf_update_health_ok(w, &e);
        release(rp, "1.3.0", 0, b, sizeof b);
        snprintf(list, sizeof list, "%s,%s", a, b);
        write_releases(rp, list);
        bbf_update_check(w, 1, &found, &e); bbf_update_download_and_stage(w, NULL, &e); bbf_update_apply(w, &e); bbf_update_close(w);
        launch(r, &trial);
        w = open_u(r, "1.3.0", pm, &f4, &e);
        CHECK(bbf_update_health_ok(w, &e) == BBF_OK && !strcmp(bbf_update_current(w), "1.3.0"));
#if PKG_REGISTRY_FORMAT == 1
        /* D11-8: an installation migrated to packages.db never recovers to a build that predates it */
        cJSON_AddNumberToObject(pm->reg, "registry_format", 2);
        CHECK(bbf_update_recover_last_known_good(w, &e) == BBF_E_INCOMPATIBLE && !strcmp(bbf_update_current(w), "1.3.0"));
        cJSON_DeleteItemFromObjectCaseSensitive(pm->reg, "registry_format");
        CHECK(bbf_update_recover_last_known_good(w, &e) == BBF_OK && !strcmp(bbf_update_current(w), "1.2.0"));
#else
        {   /* CR3-01: the installation's registry is one schema newer than the known-good build: recovery is allowed only
             * with the compatible pre-update packages.db (taken when 1.2.0 -> 1.3.0 was applied) restored FIRST, pm-less */
            int resumed = -1, rrc = -1;
            cJSON_DeleteItemFromObjectCaseSensitive(pm->reg, "registry_format");
            cJSON_AddNumberToObject(pm->reg, "registry_format", PKG_REGISTRY_FORMAT + 1);
            CHECK(bbf_update_recover_last_known_good(w, &e) == BBF_OK && !strcmp(bbf_update_current(w), "1.2.0"));
            CHECK(st_has(w, "\"registry_restore_pending\":true"));                   /* quarantined until resumed */
            bbf_update_close(w);
            pm = reopen_pm(pm, r, &resumed, &rrc);
            CHECK(rrc == BBF_OK && resumed == 1 && pm != NULL);
            w = open_u(r, "1.2.0", pm, &f4, &e);
            CHECK(w && st_has(w, "\"restore_pending\":false"));
        }
#endif
        CHECK(!strcmp(launch(r, &trial), "1.2.0") && trial == 0);
        CHECK(bbf_update_recover_last_known_good(w, &e) == BBF_E_STATE);           /* Core keeps no second step back */
        bbf_update_close(w);
        {   /* 1.4.0 from 1.2.0 makes 1.3.0 collectable: kept while in use / without a hook, removed otherwise */
            char c[4096], list3[14000], x[900];
            int removed = -1;
            release(rp, "1.4.0", 0, c, sizeof c);
            snprintf(list3, sizeof list3, "%s,%s,%s", a, b, c);
            write_releases(rp, list3);
            w = open_u(r, "1.2.0", pm, &f4, &e);
            CHECK(bbf_update_check(w, 1, &found, &e) == BBF_OK && found && bbf_update_download_and_stage(w, NULL, &e) == BBF_OK && bbf_update_apply(w, &e) == BBF_OK);
            bbf_update_close(w);
            launch(r, &trial);
            w = open_u(r, "1.4.0", pm, &f4, &e);
            CHECK(bbf_update_health_ok(w, &e) == BBF_OK && !strcmp(bbf_update_current(w), "1.4.0"));
            CHECK(bbf_update__gc(w, &removed, &e) == BBF_E_UNAVAILABLE && removed == 0);       /* no in-use hook: keep */
            bbf_update_close(w);
            g_use_hook = 1; g_in_use_130 = 1;
            w = open_u(r, "1.4.0", pm, &f4, &e);
            CHECK(bbf_update__gc(w, &removed, &e) == BBF_OK && removed == 0);                    /* mapped: keep */
            g_in_use_130 = 0;
            CHECK(bbf_update__gc(w, &removed, &e) == BBF_OK && removed == 1);
            snprintf(x, sizeof x, "%s/app/versions/1.3.0", r);
            CHECK(!bbf_exists(x));
            snprintf(x, sizeof x, "%s/app/versions/1.2.0/%s", r, BBF_ACTIVATION_ENTRY);
            CHECK(bbf_exists(x));                                                                /* known-good kept */
            snprintf(x, sizeof x, "%s/app/versions/1.0.0/%s", r, BBF_ACTIVATION_ENTRY);
            CHECK(bbf_exists(x));                                                                /* never D's to delete */
            g_use_hook = 0;
        }
        {   /* tampered retained version is refused */
            char x[900];
            snprintf(x, sizeof x, "%s/app/versions/1.2.0/lib/core.txt", r);
            fx_write_str(x, "tampered");
            CHECK(bbf_update_recover_last_known_good(w, &e) == BBF_E_VERIFY && !strcmp(bbf_update_current(w), "1.4.0"));
        }
        bbf_update_close(w);
        bbf_rmtree(r);
    }
    printf("NOT RUN (BLOCKED): real process replacement/restart through the launcher, signed distribution, Authenticode, elevated install, live GitHub Releases\n");
    bbf_pkg_close(pm);
    bbf_pkg_close(empty);
    bbf_rmtree(g_root);
    bbf_rmtree(pmroot);
    return CHECK_DONE("test_upd_update");
}
