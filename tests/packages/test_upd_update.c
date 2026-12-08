/* Core update manager against controlled GitHub Releases fixtures (loopback transport; NO live GitHub, NO release
 * publication). Every result here is a FIXTURE result, not production integration evidence. Owner: D-PACKAGES. */
#include "pkg_fixture.h"
#include "bbf/bbf_net.h"
#include "bbu_update.h"
#include "bbf_check.h"
#include <string.h>

static fx_key k_upd, k_data;
static char g_root[600];
static int g_jobs;
static int g_backups, g_restores, g_backup_fail;

static int g_use_hook, g_in_use_120;
static int hk_in_use(void *u, const char *v) { (void)u; return g_in_use_120 && !strcmp(v, "1.2.0"); }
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

static const char EXE[] = "MZ fixture core executable (not a real PE)";

/* release v<ver> with signed manifest; mode: 0 ok, 1 tamper manifest after signing, 2 sign with data key,
 * 3 manifest version != tag, 4 wrong platform, 5 foreign asset host, 6 corrupt payload, 7 migration */
static void release(const char *repo, const char *ver, int mode, char *json, size_t cap) {
    char zp[900], mp[900], sp[920], z[200], m[4096], *sig, zsha[65], h1[65], h2[65];
    uint64_t zb = 0;
    const char *lib = "core library v";
    fx_entry f[2];
    f[0].name = "blueberry.exe"; f[0].data = EXE; f[0].len = sizeof EXE - 1;
    f[1].name = "lib/core.txt"; f[1].data = lib; f[1].len = strlen(lib);
    snprintf(z, sizeof z, "Blueberry-core-%s-%s.zip", bbf_platform_tag(), ver);
    snprintf(zp, sizeof zp, "%s/%s", repo, z);
    fx_zip(zp, f, 2);
    bbf_sha256_file(zp, zsha, &zb);
    bbf_sha256_hex(EXE, sizeof EXE - 1, h1);
    bbf_sha256_hex(lib, strlen(lib), h2);
    snprintf(m, sizeof m, "{\"schema\":1,\"product\":\"blueberry-core\",\"version\":\"%s\",\"platform\":\"%s\",\"channel\":\"stable\",\"core_api\":1,"
             "\"entry\":\"blueberry.exe\",\"data_migration\":%s,\"payload\":{\"name\":\"%s\",\"sha256\":\"%s\",\"bytes\":%llu,\"unpacked_bytes\":%u},"
             "\"files\":[{\"path\":\"blueberry.exe\",\"sha256\":\"%s\",\"bytes\":%u},{\"path\":\"lib/core.txt\",\"sha256\":\"%s\",\"bytes\":%u}]}",
             mode == 3 ? "7.7.7" : ver, mode == 4 ? "macos-arm64" : bbf_platform_tag(), mode == 7 ? "true" : "false", z, zsha,
             (unsigned long long)zb, (unsigned)(sizeof EXE - 1 + strlen(lib)), h1, (unsigned)(sizeof EXE - 1), h2, (unsigned)strlen(lib));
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

static bbu *open_u(const char *root, const char *cur, bbf_pkgmgr *pm, fx_transport *ft, bbf_error *e) {
    bbu_config c;
    bbu_hooks h;
    char app[800], tmp[800];
    snprintf(app, sizeof app, "%s/app", root);
    snprintf(tmp, sizeof tmp, "%s/tmp", root);
    memset(&c, 0, sizeof c);
    c.app_root = app; c.temp_root = tmp; c.current_version = cur; c.platform = bbf_platform_tag(); c.core_api = 1;
    c.releases_url = FX_URL "/releases.json";
    memset(&h, 0, sizeof h);
    h.active_jobs = hk_jobs; h.save_work = hk_save; h.backup_data = hk_backup; h.restore_data = hk_restore;
    if (g_use_hook) h.version_in_use = hk_in_use;
    return bbu_open(&c, &h, pkg_mgr_trust(pm), ft ? &ft->t : NULL, e);
}

static void write_releases(const char *repo, const char *items) {
    char p[900], b[65536];
    snprintf(p, sizeof p, "%s/releases.json", repo);
    snprintf(b, sizeof b, "[%s]", items);
    fx_write_str(p, b);
}

static int st_has(bbu *u, const char *needle) { char *s = bbu_status_json(u); int r = s && strstr(s, needle); if (!r) printf("status: %s\n", s ? s : "(null)"); bbf_free(s); return r; }

/* scenario: one release with the given mode; returns bbu_check status */
static int scenario(bbf_pkgmgr *pm, const char *tag, int mode, int *found) {
    char root[700], repo[800], rel[4096];
    fx_transport ft;
    bbu *u;
    bbf_error e;
    int rc;
    fx_root(root, sizeof root, tag);
    snprintf(repo, sizeof repo, "%s/repo", root);
    bbf_mkdirs(repo);
    release(repo, "1.2.0", mode, rel, sizeof rel);
    write_releases(repo, rel);
    fx_transport_init(&ft, repo);
    u = open_u(root, "1.0.0", pm, &ft, &e);
    rc = bbu_check(u, 1, found, &e);
    if (rc == BBF_OK && *found && mode == 6) rc = bbu_download_and_stage(u, NULL, &e);
    bbu_close(u);
    bbf_rmtree(root);
    return rc;
}

int main(void) {
    bbf_error e;
    char pmroot[600], repo[800], rels[16384], r1[4096], r2[4096], r3[4096], v[64], dp[900];
    bbf_pkgmgr *pm, *empty;
    fx_transport ft;
    bbu *u;
    int found = 0, rc;
    bbf_platform_init(&e);
    fx_key_make(&k_upd, "test-update", 31);
    fx_key_make(&k_data, "test-data", 32);
    fx_root(pmroot, sizeof pmroot, "upd-pm");
    empty = fx_open(pmroot, &e);                          /* trust store with no keys (production shape) */
    {
        char r[700]; fx_root(r, sizeof r, "upd-pm2"); pm = fx_open(r, &e);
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
    CHECK(u != NULL && bbu_state_get(u) == BBU_IDLE && ft.requests == 0);
    CHECK(bbf_net_authorized() == 0 && bbu_check(u, 1, &found, &e) == BBF_E_FORBIDDEN && !found);
    bbu_close(u);
    {   /* pre-release channel is a future opt-in */
        bbu_config c; memset(&c, 0, sizeof c); c.app_root = g_root; c.temp_root = g_root; c.current_version = "1.0.0"; c.platform = "x"; c.allow_prerelease = 1;
        CHECK(bbu_open(&c, NULL, pkg_mgr_trust(pm), NULL, &e) == NULL && e.code == BBF_E_UNSUPPORTED);
        c.allow_prerelease = 0; c.current_version = "v1.0";
        CHECK(bbu_open(&c, NULL, pkg_mgr_trust(pm), NULL, &e) == NULL && e.code == BBF_E_ARG);   /* F-08 */
    }
    /* empty (production-shaped) trust store: nothing is ever offered */
    {
        char r[700]; bbu *u0; fx_root(r, sizeof r, "upd-empty");
        u0 = open_u(r, "1.0.0", empty, &ft, &e);
        CHECK(bbu_check(u0, 1, &found, &e) == BBF_E_UNTRUSTED && !found);
        bbu_close(u0); bbf_rmtree(r);
    }
    /* network down -> bounded backoff honoured even by a manual check; rate limit -> >= 1 h */
    {
        char r[700]; bbu *u0; fx_transport f2; fx_root(r, sizeof r, "upd-net");
        fx_transport_init(&f2, repo);
        f2.fail_mode = 1;
        u0 = open_u(r, "1.0.0", pm, &f2, &e);
        CHECK(bbu_check(u0, 1, &found, &e) == BBF_E_NETWORK);
        f2.fail_mode = 0;
        CHECK(bbu_check(u0, 1, &found, &e) == BBF_E_BUSY && f2.requests == 1);      /* no retry storm */
        bbu_close(u0); bbf_rmtree(r);
        fx_root(r, sizeof r, "upd-rate");
        f2.fail_mode = 3;
        u0 = open_u(r, "1.0.0", pm, &f2, &e);
        CHECK(bbu_check(u0, 1, &found, &e) == BBF_E_BUSY);
        CHECK(st_has(u0, "\"next_check_ms\":"));
        bbu_close(u0); bbf_rmtree(r);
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
    rc = bbu_check(u, 1, &found, &e);
    if (rc) printf("check: %s\n", e.message);
    CHECK(rc == BBF_OK && found && bbu_state_get(u) == BBU_AVAILABLE && st_has(u, "\"available\":\"1.2.0\""));
    CHECK(bbu_check(u, 0, &found, &e) == BBF_OK && !found);                        /* interval: no automatic re-check */
    CHECK(bbu_apply(u, &e) == BBF_E_STATE);                                         /* nothing staged yet */
    {   /* interrupted download, then cancellation, then success (resume path) */
        volatile int cancel = 0;
        bbf_progress pr;
        pr.user = NULL; pr.report = NULL; pr.cancel = &cancel;
        ft.fail_mode = 2;
        CHECK(bbu_download_and_stage(u, NULL, &e) == BBF_E_INTERRUPTED && bbu_state_get(u) == BBU_AVAILABLE);
        cancel = 1;
        CHECK(bbu_download_and_stage(u, &pr, &e) == BBF_CANCELLED && bbu_state_get(u) == BBU_AVAILABLE);
        cancel = 0;
        rc = bbu_download_and_stage(u, &pr, &e);
        if (rc) printf("stage: %s\n", e.message);
        CHECK(rc == BBF_OK && bbu_state_get(u) == BBU_STAGED);
    }
    {
        char x[900];
        snprintf(x, sizeof x, "%s/app/versions/1.2.0/blueberry.exe", g_root);
        CHECK(bbf_exists(x));
        snprintf(x, sizeof x, "%s/app/versions/1.0.0", g_root);
        CHECK(!bbf_exists(x));                                                       /* running version untouched */
    }
    /* active jobs defer the restart; postponement respected; failed backup leaves everything staged */
    g_jobs = 2;
    CHECK(bbu_apply(u, &e) == BBF_E_BUSY && bbu_state_get(u) == BBU_STAGED);
    g_jobs = 0;
    bbu_postpone(u, bbf_unix_ms() + 3600000);
    CHECK(bbu_apply(u, &e) == BBF_E_STATE);
    bbu_postpone(u, 0);
    g_backup_fail = 1;
    CHECK(bbu_apply(u, &e) == BBF_E_DISK_FULL && bbu_state_get(u) == BBU_STAGED);
    g_backup_fail = 0;
    CHECK(bbu_apply(u, &e) == BBF_OK && bbu_state_get(u) == BBU_PENDING_RESTART && g_backups == 1 && st_has(u, "\"restart_required\":true"));
    bbu_close(u);

    /* ---- launcher: trial boots counted durably; never healthy -> rollback + data restore, no retry loop */
    u = open_u(g_root, "1.0.0", pm, &ft, &e);
    CHECK(bbu_boot_select(u, v, sizeof v, &e) == BBF_OK && !strcmp(v, "1.2.0") && bbu_state_get(u) == BBU_TRIAL);
    fx_write_str(dp, "user data MIGRATED by 1.2.0 then crashed");                 /* the failed version touched data */
    bbu_close(u);
    u = open_u(g_root, "1.0.0", pm, &ft, &e);                                       /* crash: reopened by launcher */
    CHECK(bbu_boot_select(u, v, sizeof v, &e) == BBF_OK && !strcmp(v, "1.2.0"));   /* attempt 2 of 2 */
    bbu_close(u);
    u = open_u(g_root, "1.0.0", pm, &ft, &e);
    CHECK(bbu_boot_select(u, v, sizeof v, &e) == BBF_OK && !strcmp(v, "1.0.0"));   /* attempts exhausted -> old app */
    CHECK(bbu_state_get(u) == BBU_ROLLED_BACK && g_restores == 1);
    { size_t n; char *d = fx_read(dp, &n); CHECK(d && n == 12 && !memcmp(d, "user data v1", 12)); bbf_free(d); }   /* old data intact */
    CHECK(st_has(u, "\"bad_versions\":[\"1.2.0\"]"));
    CHECK(bbu_check(u, 1, &found, &e) == BBF_OK && found && st_has(u, "\"available\":\"1.1.0\""));   /* 1.2.0 never auto-retried */
    bbu_close(u);

    {   /* restart recovery: a staging directory left by a killed process is discarded at the next start */
        char r[700], rp[800], a[4096], x[900];
        bbu *w;
        fx_transport f5;
        fx_root(r, sizeof r, "upd-crash");
        snprintf(rp, sizeof rp, "%s/repo", r);
        bbf_mkdirs(rp);
        release(rp, "1.2.0", 0, a, sizeof a);
        write_releases(rp, a);
        fx_transport_init(&f5, rp);
        w = open_u(r, "1.0.0", pm, &f5, &e);
        CHECK(bbu_check(w, 1, &found, &e) == BBF_OK && found);
        bbu_close(w);
        snprintf(x, sizeof x, "%s/app/versions/1.2.0.staging/blueberry.exe", r);
        { char d[900]; snprintf(d, sizeof d, "%s/app/versions/1.2.0.staging", r); bbf_mkdirs(d); }
        fx_write_str(x, "MZ partial");
        w = open_u(r, "1.0.0", pm, &f5, &e);
        CHECK(!bbf_exists(x) && bbu_state_get(w) == BBU_AVAILABLE && st_has(w, "interrupted staging"));
        CHECK(bbu_download_and_stage(w, NULL, &e) == BBF_OK);
        bbu_close(w);
        bbf_rmtree(r);
    }
    /* ---- healthy update path, then a second update, explicit failure, and last-known-good recovery */
    {
        char r[700], rp[800], a[4096], b[4096], list[9000];
        bbu *w;
        fx_transport f3;
        fx_root(r, sizeof r, "upd-ok");
        snprintf(rp, sizeof rp, "%s/repo", r);
        bbf_mkdirs(rp);
        release(rp, "1.2.0", 0, a, sizeof a);
        write_releases(rp, a);
        fx_transport_init(&f3, rp);
        w = open_u(r, "1.0.0", pm, &f3, &e);
        CHECK(bbu_check(w, 1, &found, &e) == BBF_OK && found);
        CHECK(bbu_download_and_stage(w, NULL, &e) == BBF_OK && bbu_apply(w, &e) == BBF_OK);
        CHECK(bbu_boot_select(w, v, sizeof v, &e) == BBF_OK && !strcmp(v, "1.2.0"));
        CHECK(bbu_health_ok(w, &e) == BBF_OK && !strcmp(bbu_current(w), "1.2.0") && st_has(w, "\"known_good\":\"1.0.0\""));
        CHECK(bbu_boot_select(w, v, sizeof v, &e) == BBF_OK && !strcmp(v, "1.2.0"));
        CHECK(bbu_check(w, 1, &found, &e) == BBF_OK && !found);                   /* replay of current: nothing */
        /* signed downgrade offered by the server is ignored (floor) */
        release(rp, "1.1.0", 0, b, sizeof b);
        write_releases(rp, b);
        CHECK(bbu_check(w, 1, &found, &e) == BBF_OK && !found);
        /* 1.3.0: explicit health failure -> immediate rollback to 1.2.0 */
        release(rp, "1.3.0", 0, b, sizeof b);
        snprintf(list, sizeof list, "%s,%s", a, b);
        write_releases(rp, list);
        CHECK(bbu_check(w, 1, &found, &e) == BBF_OK && found && bbu_download_and_stage(w, NULL, &e) == BBF_OK && bbu_apply(w, &e) == BBF_OK);
        CHECK(bbu_boot_select(w, v, sizeof v, &e) == BBF_OK && !strcmp(v, "1.3.0"));
        CHECK(bbu_health_failed(w, "fixture: health probe failed", &e) == BBF_E_STATE && !strcmp(bbu_current(w), "1.2.0"));
        CHECK(bbu_boot_select(w, v, sizeof v, &e) == BBF_OK && !strcmp(v, "1.2.0"));
        CHECK(bbu_check(w, 1, &found, &e) == BBF_OK && !found);                   /* failed 1.3.0 not offered again */
        /* explicit last-known-good recovery to the retained 1.0.0: original core has no signed update manifest */
        CHECK(bbu_recover_last_known_good(w, &e) == BBF_E_VERIFY);
        bbu_close(w);
        bbf_rmtree(r);
    }
    {   /* last-known-good recovery between two signed updates */
        char r[700], rp[800], a[4096], b[4096], list[9000];
        bbu *w;
        fx_transport f4;
        fx_root(r, sizeof r, "upd-lkg");
        snprintf(rp, sizeof rp, "%s/repo", r);
        bbf_mkdirs(rp);
        release(rp, "1.2.0", 0, a, sizeof a);
        write_releases(rp, a);
        fx_transport_init(&f4, rp);
        w = open_u(r, "1.0.0", pm, &f4, &e);
        bbu_check(w, 1, &found, &e); bbu_download_and_stage(w, NULL, &e); bbu_apply(w, &e); bbu_boot_select(w, v, sizeof v, &e); bbu_health_ok(w, &e);
        release(rp, "1.3.0", 0, b, sizeof b);
        snprintf(list, sizeof list, "%s,%s", a, b);
        write_releases(rp, list);
        bbu_check(w, 1, &found, &e); bbu_download_and_stage(w, NULL, &e); bbu_apply(w, &e); bbu_boot_select(w, v, sizeof v, &e);
        CHECK(bbu_health_ok(w, &e) == BBF_OK && !strcmp(bbu_current(w), "1.3.0"));
        CHECK(bbu_recover_last_known_good(w, &e) == BBF_OK && !strcmp(bbu_current(w), "1.2.0"));
        CHECK(bbu_recover_last_known_good(w, &e) == BBF_OK && !strcmp(bbu_current(w), "1.3.0"));   /* and back */
        {   /* 1.4.0 makes 1.2.0 collectable: kept while in use / without a hook, removed otherwise */
            char c[4096], list3[14000], x[900];
            int removed = -1;
            release(rp, "1.4.0", 0, c, sizeof c);
            snprintf(list3, sizeof list3, "%s,%s,%s", a, b, c);
            write_releases(rp, list3);
            bbu_check(w, 1, &found, &e); bbu_download_and_stage(w, NULL, &e); bbu_apply(w, &e); bbu_boot_select(w, v, sizeof v, &e);
            CHECK(bbu_health_ok(w, &e) == BBF_OK && !strcmp(bbu_current(w), "1.4.0"));
            CHECK(bbu_gc(w, &removed, &e) == BBF_E_UNAVAILABLE && removed == 0);               /* no in-use hook: keep */
            bbu_close(w);
            g_use_hook = 1; g_in_use_120 = 1;
            w = open_u(r, "1.0.0", pm, &f4, &e);
            CHECK(bbu_gc(w, &removed, &e) == BBF_OK && removed == 0);                            /* mapped: keep */
            g_in_use_120 = 0;
            CHECK(bbu_gc(w, &removed, &e) == BBF_OK && removed == 1);
            snprintf(x, sizeof x, "%s/app/versions/1.2.0", r);
            CHECK(!bbf_exists(x));
            snprintf(x, sizeof x, "%s/app/versions/1.3.0/blueberry.exe", r);
            CHECK(bbf_exists(x));                                                                /* known-good kept */
            g_use_hook = 0;
        }
        {   /* tampered retained version is refused */
            char x[900];
            snprintf(x, sizeof x, "%s/app/versions/1.3.0/lib/core.txt", r);
            fx_write_str(x, "tampered");
            CHECK(bbu_recover_last_known_good(w, &e) == BBF_E_VERIFY && !strcmp(bbu_current(w), "1.4.0"));
        }
        bbu_close(w);
        bbf_rmtree(r);
    }
    printf("NOT RUN (BLOCKED): real Windows EXE/DLL replacement + restart helper (A launcher, REQ D-08); Authenticode; live GitHub Releases\n");
    bbf_pkg_close(pm);
    bbf_pkg_close(empty);
    bbf_rmtree(g_root);
    bbf_rmtree(pmroot);
    return CHECK_DONE("test_upd_update");
}
