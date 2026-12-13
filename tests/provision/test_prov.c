/* PRV-R03 — provisioning service tests (fixture packages, test-trust package manager; never staged or shipped).
 *
 *   test_prov local                     plan / run / idempotent rerun / substitute / unsigned / missing source / cancel /
 *                                       rollback on a failing import / disk refusal / status / trust refusal semantics
 *   test_prov publish DIR               writes fixture packages in the PUBLIC layout DIR/pub/<id>/..., DIR/pins.json and
 *                                       DIR/index.json (base_url taken from env BB_PROV_BASE, http://127.0.0.1:<port>/)
 *   test_prov fetch DIR INDEX_URL CASE  anonymous fetch through the real bbf_net path (loopback HTTP fixture server; the
 *                                       python runner tests/provision/run_fetch.py serves DIR): CASE ok | tampered |
 *                                       unpublished | offline | cancel
 * Output: "CASE id PASS|FAIL detail" lines and "SUMMARY test_prov pass=N fail=M". */
#include "pkg_fixture.h"
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wformat-truncation"
#endif
#include "bb_provision.h"
#include "bbf/bbf_net.h"
#include "bbf/bbf_update.h"
#include "bbf/bbf_activation.h"
#include "bbf_update_internal.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

static int g_pass, g_fail;
static void t_case(const char *id, int ok, const char *fmt, ...) BBF_PRINTF(3, 4);
static void t_case(const char *id, int ok, const char *fmt, ...) {
    char d[900]; va_list ap;
    va_start(ap, fmt); vsnprintf(d, sizeof d, fmt, ap); va_end(ap);
    printf("CASE %s %s %s\n", id, ok ? "PASS" : "FAIL", d);
    fflush(stdout);
    if (ok) g_pass++; else g_fail++;
}

static fx_key g_k, g_rogue;
static char g_pub[2][65];
/* fixture set: font-like data pack A, template pack B (requires A), each with its exact pins */
static bb_prov_item g_items[2];
static bb_prov_set g_set = { "fixture-r03", g_items, 2 };
static char g_msha[2][65], g_asha[2][65];

static void hexpub(const fx_key *k, char out[65]) { snprintf(out, 65, "%s", k->pub); }

static int build(const char *dir, const fx_key *kb) {
    static const char fa[] = "font-bytes-A", tb[] = "{\"template\":\"B\"}";
    fx_entry ea[1] = { { "fonts/a.ttf", fa, sizeof fa - 1 } }, eb[1] = { { "templates/b.json", tb, sizeof tb - 1 } };
    char p[1200]; uint64_t n;
    bbf_mkdirs(dir);
    if (fx_package(dir, &g_k, "fx.font", "1.0.0", "font", "", ea, 1, g_msha[0]) != BBF_OK) return 0;
    if (fx_package(dir, kb, "fx.tpl", "1.0.0", "template-pack", "\"dependencies\":[{\"id\":\"fx.font\",\"version\":\"^1.0.0\"}],", eb, 1, g_msha[1]) != BBF_OK) return 0;
    snprintf(p, sizeof p, "%s/fx.font-1.0.0.zip", dir); bbf_sha256_file(p, g_asha[0], &n); g_items[0].archive_bytes = (int64_t)n;
    snprintf(p, sizeof p, "%s/fx.tpl-1.0.0.zip", dir); bbf_sha256_file(p, g_asha[1], &n); g_items[1].archive_bytes = (int64_t)n;
    return 1;
}
static void set_items(void) {
    int64_t b1 = g_items[1].archive_bytes;
    hexpub(&g_k, g_pub[0]);
    g_items[0].id = "fx.font"; g_items[0].version = "1.0.0"; g_items[0].group = "media"; g_items[0].essential = 1;
    g_items[0].manifest_sha256 = g_msha[0]; g_items[0].archive_sha256 = g_asha[0]; g_items[0].unpacked_bytes = 12;
    g_items[0].key_id = g_k.id; g_items[0].key_pub = g_pub[0]; g_items[0].key_allow = "data"; g_items[0].layout = "fontdir"; g_items[0].deps = "";
    g_items[1] = g_items[0];
    g_items[1].id = "fx.tpl"; g_items[1].group = "subtitle"; g_items[1].essential = 0;
    g_items[1].manifest_sha256 = g_msha[1]; g_items[1].archive_sha256 = g_asha[1]; g_items[1].unpacked_bytes = 16; g_items[1].deps = "fx.font";
    g_items[1].archive_bytes = b1;
    bb_prov__set_override(&g_set);
}
static int active(bbf_pkgmgr *pm, const char *id) { char v[64] = ""; return bbf_pkg_active(pm, id, v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.0.0"); }

static int cmd_local(void) {
    char root[700], src[800], src2[800], err[700], *plan = NULL, *rep = NULL, *st;
    bbf_pkgmgr *pm; bbf_error e; int rc; volatile int cancel = 0; bbf_progress pr;
    fx_key_make(&g_k, "test-r03-data", 31);
    fx_key_make(&g_rogue, "test-r03-rogue", 32);
    fx_root(root, sizeof root, "prov");
    snprintf(src, sizeof src, "%s/src", root);
    if (!build(src, &g_k)) { t_case("L0.fixtures", 0, "fx_package failed"); return 1; }
    set_items();
    memset(&e, 0, sizeof e);
    if (!(pm = fx_open(root, &e))) { t_case("L0.open", 0, "%s", e.message); return 1; }
    /* L1 empty selection / unknown id refused */
    rc = bb_prov_plan(pm, src, "nope.id", NULL, &plan, err, sizeof err);
    t_case("L1.unknown_id_refused", rc == BBF_E_NOT_FOUND && !plan, "%s %s", bbf_status_name(rc), err);
    /* L2 closure: selecting fx.tpl plans fx.font first */
    rc = bb_prov_plan(pm, src, "fx.tpl", NULL, &plan, err, sizeof err);
    t_case("L2.plan_closure_order", rc == BBF_OK && plan && strstr(plan, "\"ok\":true") && strstr(strstr(plan, "\"steps\""), "fx.font") < strstr(strstr(plan, "\"steps\""), "fx.tpl") &&
           strstr(plan, "\"import_count\":2"), "%s", plan ? plan : err);
    /* L3 missing source */
    { char *p2 = NULL; char miss[900]; snprintf(miss, sizeof miss, "%s/none", root);
      rc = bb_prov_plan(pm, miss, "essential", NULL, &p2, err, sizeof err);
      t_case("L3.missing_source_not_runnable", rc == BBF_OK && p2 && strstr(p2, "\"ok\":false") && strstr(p2, "\"missing\""), "%s", p2 ? p2 : err);
      bbf_free(p2); }
    /* L4 cancel before the first import: nothing installed */
    memset(&pr, 0, sizeof pr); cancel = 1; pr.cancel = &cancel;
    rc = bb_prov_run(pm, plan, &pr, &rep, err, sizeof err);
    t_case("L4.cancel_nothing_installed", rc == BBF_CANCELLED && !active(pm, "fx.font") && !active(pm, "fx.tpl"), "%s %s", bbf_status_name(rc), err);
    bbf_free(rep); rep = NULL; cancel = 0;
    /* L5 run: both installed in order, status ready */
    rc = bb_prov_run(pm, plan, &pr, &rep, err, sizeof err);
    t_case("L5.run_installs_closure", rc == BBF_OK && active(pm, "fx.font") && active(pm, "fx.tpl"), "%s %s", bbf_status_name(rc), rep ? rep : err);
    bbf_free(rep); rep = NULL; bbf_free(plan); plan = NULL;
    st = bb_prov_status_json(pm, 1, err, sizeof err);
    t_case("L6.status_ready_deep", st && strstr(st, "\"essentials_ready\":true") && !strstr(st, "damaged"), "%s", st ? st : err);
    bbf_free(st);
    t_case("L6b.essentials_ready_predicate", bb_prov_essentials_ready(pm) == 1, "metadata only");
    /* L7 idempotent rerun */
    rc = bb_prov_plan(pm, src, "all", NULL, &plan, err, sizeof err);
    t_case("L7.rerun_nothing_to_do", rc == BBF_OK && strstr(plan, "\"import_count\":0") && strstr(plan, "\"ok\":true"), "%s", plan);
    bbf_free(plan); plan = NULL;
    bbf_pkg_close(pm);
    /* fresh root for the negative controls */
    fx_root(root, sizeof root, "prov2");
    if (!(pm = fx_open(root, &e))) { t_case("L0.open2", 0, "%s", e.message); return 1; }
    /* L8 substitute: same id/version, other bytes (signed by the right key) -> refused before anything is written */
    snprintf(src2, sizeof src2, "%s/sub", root);
    {   fx_entry ea[1] = { { "fonts/a.ttf", "OTHER", 5 } }; char ms[65];
        bbf_mkdirs(src2);
        fx_package(src2, &g_k, "fx.font", "1.0.0", "font", "", ea, 1, ms); }
    rc = bb_prov_plan(pm, src2, "essential", NULL, &plan, err, sizeof err);
    t_case("L8.substitute_refused", rc == BBF_OK && strstr(plan, "refused_identity") && strstr(plan, "\"ok\":false"), "%s", plan);
    rc = bb_prov_run(pm, plan, NULL, NULL, err, sizeof err);
    t_case("L8b.unrunnable_plan_refused", rc == BBF_E_STATE && !active(pm, "fx.font"), "%s", err);
    bbf_free(plan); plan = NULL;
    /* L9 unsigned: signature removed */
    {   char sp[1200]; char cp[900]; snprintf(cp, sizeof cp, "%s/unsigned", root); build(cp, &g_k); set_items();
        snprintf(sp, sizeof sp, "%s/fx.font-1.0.0.manifest.json.sig", cp); bbf_remove(sp);
        rc = bb_prov_plan(pm, cp, "essential", NULL, &plan, err, sizeof err);
        t_case("L9.unsigned_refused", rc == BBF_OK && strstr(plan, "refused_unsigned"), "%s", plan);
        bbf_free(plan); plan = NULL; }
    /* L10 changed after planning -> CONFLICT, nothing imported */
    {   char cp[900], zp[1200]; snprintf(cp, sizeof cp, "%s/changed", root); build(cp, &g_k); set_items();
        rc = bb_prov_plan(pm, cp, "fx.tpl", NULL, &plan, err, sizeof err);
        snprintf(zp, sizeof zp, "%s/fx.tpl-1.0.0.zip", cp); fx_write_str(zp, "tampered");
        rc = bb_prov_run(pm, plan, NULL, NULL, err, sizeof err);
        t_case("L10.changed_after_plan_conflict", rc == BBF_E_CONFLICT && !active(pm, "fx.font"), "%s %s", bbf_status_name(rc), err);
        bbf_free(plan); plan = NULL; }
    /* L11 failing second import (fx.tpl signed by an untrusted key; pins match its bytes) -> fx.font rolled back */
    {   char cp[900]; snprintf(cp, sizeof cp, "%s/rogue", root); build(cp, &g_rogue); set_items();   /* pins = rogue-signed tpl */
        rc = bb_prov_plan(pm, cp, "fx.tpl", NULL, &plan, err, sizeof err);
        rc = bb_prov_run(pm, plan, NULL, &rep, err, sizeof err);
        t_case("L11.failure_rolls_back", rc != BBF_OK && rc != BBF_CANCELLED && !active(pm, "fx.font") && !active(pm, "fx.tpl") && rep && strstr(rep, "rolled_back"),
               "%s %s | %s", bbf_status_name(rc), err, rep ? rep : "");
        bbf_free(rep); rep = NULL; bbf_free(plan); plan = NULL;
        /* L12 retry after the cause is removed succeeds from the same state */
        build(cp, &g_k); set_items();
        rc = bb_prov_plan(pm, cp, "fx.tpl", NULL, &plan, err, sizeof err);
        rc = rc == BBF_OK ? bb_prov_run(pm, plan, NULL, NULL, err, sizeof err) : rc;
        t_case("L12.retry_succeeds", rc == BBF_OK && active(pm, "fx.font") && active(pm, "fx.tpl"), "%s %s", bbf_status_name(rc), err);
        bbf_free(plan); plan = NULL; }
    /* L13 disk refusal */
    {   int64_t keep = g_items[1].unpacked_bytes; char cp[900]; snprintf(cp, sizeof cp, "%s/disk", root);
        bbf_pkg_close(pm); fx_root(root, sizeof root, "prov3"); pm = fx_open(root, &e);
        build(cp, &g_k); set_items(); g_items[1].unpacked_bytes = (int64_t)1 << 60;
        rc = bb_prov_plan(pm, cp, "all", root, &plan, err, sizeof err);
        t_case("L13.disk_preflight", rc == BBF_OK && strstr(plan, "disk_full") && strstr(plan, "\"ok\":false"), "%s", plan);
        g_items[1].unpacked_bytes = keep; bbf_free(plan); plan = NULL; }
    /* L14 sizes of a selection (closure) */
    {   int64_t a = 0, u = 0; int n = 0; rc = bb_prov_selection_bytes("group:subtitle", &a, &u, &n);
        t_case("L14.selection_bytes_closure", rc == BBF_OK && n == 2 && a == g_items[0].archive_bytes + g_items[1].archive_bytes, "n=%d a=%lld", n, (long long)a); }
    /* L15 the accepted product set itself: essential = ffmpeg + media, closure of module.media includes the runtime */
    {   int64_t a = 0, u = 0; int n = 0; bb_prov__set_override(NULL);
        rc = bb_prov_selection_bytes("module.media", &a, &u, &n);
        t_case("L15.product_essential_closure", rc == BBF_OK && n == 2 && a == 7916959 + 48395, "n=%d archives=%lld unpacked=%lld", n, (long long)a, (long long)u);
        bb_prov__set_override(&g_set); }
    bbf_pkg_close(pm);
    return 0;
}

/* ---- public layout for the HTTP fixture: pub/<id>/v<ver>/<files>; index.json (URLs absolute, from BB_PROV_BASE) */
static int cmd_publish(const char *dir) {
    char p[1200], base[600], idx[6000], d[1100];
    const char *b = getenv("BB_PROV_BASE");
    fx_key_make(&g_k, "test-r03-data", 31);
    snprintf(base, sizeof base, "%s", b && *b ? b : "http://127.0.0.1:8765/");
    snprintf(d, sizeof d, "%s/pub", dir);
    if (!build(d, &g_k)) return 1;
    set_items();
    snprintf(idx, sizeof idx, "{\"schema\":\"blueberry.package_index.v1\",\"serial\":1,\"packages\":["
             "{\"id\":\"fx.font\",\"version\":\"1.0.0\",\"manifest_sha256\":\"%s\",\"archive_sha256\":\"%s\",\"archive_bytes\":%lld,"
             "\"manifest\":\"%spub/fx.font-1.0.0.manifest.json\",\"signature\":\"%spub/fx.font-1.0.0.manifest.json.sig\",\"archive\":\"%spub/fx.font-1.0.0.zip\"},"
             "{\"id\":\"fx.tpl\",\"version\":\"1.0.0\",\"manifest_sha256\":\"%s\",\"archive_sha256\":\"%s\",\"archive_bytes\":%lld,"
             "\"manifest\":\"%spub/fx.tpl-1.0.0.manifest.json\",\"signature\":\"%spub/fx.tpl-1.0.0.manifest.json.sig\",\"archive\":\"%spub/fx.tpl-1.0.0.zip\"},"
             "{\"id\":\"fx.font\",\"version\":\"9.9.9\",\"manifest_sha256\":\"%s\",\"archive_sha256\":\"%s\",\"archive_bytes\":1,"
             "\"manifest\":\"%sx\",\"signature\":\"%sx\",\"archive\":\"%sx\"}]}",
             g_msha[0], g_asha[0], (long long)g_items[0].archive_bytes, base, base, base,
             g_msha[1], g_asha[1], (long long)g_items[1].archive_bytes, base, base, base, g_msha[0], g_asha[0], base, base, base);
    snprintf(p, sizeof p, "%s/index.json", dir);
    fx_write_str(p, idx);
    snprintf(p, sizeof p, "%s/pins.json", dir);
    {   char pins[800]; snprintf(pins, sizeof pins, "{\"m0\":\"%s\",\"a0\":\"%s\",\"b0\":%lld,\"m1\":\"%s\",\"a1\":\"%s\",\"b1\":%lld}", g_msha[0], g_asha[0],
                                 (long long)g_items[0].archive_bytes, g_msha[1], g_asha[1], (long long)g_items[1].archive_bytes);
        fx_write_str(p, pins); }
    printf("PUBLISHED %s (index %s/index.json)\n", d, dir);
    return 0;
}

static void load_pins(const char *dir) {
    char p[1200], *t; size_t n; long long b0 = 0, b1 = 0;
    snprintf(p, sizeof p, "%s/pins.json", dir);
    t = fx_read(p, &n);
    fx_key_make(&g_k, "test-r03-data", 31);
    if (t && sscanf(t, "{\"m0\":\"%64[0-9a-f]\",\"a0\":\"%64[0-9a-f]\",\"b0\":%lld,\"m1\":\"%64[0-9a-f]\",\"a1\":\"%64[0-9a-f]\",\"b1\":%lld}",
                    g_msha[0], g_asha[0], &b0, g_msha[1], g_asha[1], &b1) == 6) { g_items[0].archive_bytes = b0; g_items[1].archive_bytes = b1; }
    free(t);
    set_items();
    g_items[0].archive_bytes = b0; g_items[1].archive_bytes = b1;
}

static int cmd_fetch(const char *dir, const char *url, const char *cs) {
    char root[700], st[900], err[700], *rep = NULL, *plan = NULL;
    bbf_pkgmgr *pm; bbf_error e; uint64_t grant = 0; int rc; volatile int cancel = 0; bbf_progress pr;
    load_pins(dir);
    fx_root(root, sizeof root, cs);
    memset(&e, 0, sizeof e);
    if (!(pm = fx_open(root, &e))) { t_case("F0.open", 0, "%s", e.message); return 1; }
    snprintf(st, sizeof st, "%s/staging", root);
    /* no grant: refused before any request */
    rc = bb_prov_fetch(pm, url, "fx.tpl", st, NULL, &rep, err, sizeof err);
    if (!strcmp(cs, "ok")) t_case("F1.no_grant_no_network", rc == BBF_E_FORBIDDEN, "%s %s", bbf_status_name(rc), err);
    bbf_free(rep); rep = NULL;
    bbf_net_grant_acquire("test: user download", &grant);
    memset(&pr, 0, sizeof pr); pr.cancel = &cancel;
    if (!strcmp(cs, "cancel")) cancel = 1;
    rc = bb_prov_fetch(pm, url, !strcmp(cs, "unpublished") ? "fx.font" : "fx.tpl", st, &pr, &rep, err, sizeof err);
    if (!strcmp(cs, "ok")) {
        int r2 = rc == BBF_OK ? bb_prov_plan(pm, st, "fx.tpl", root, &plan, err, sizeof err) : rc;
        r2 = r2 == BBF_OK ? bb_prov_run(pm, plan, NULL, NULL, err, sizeof err) : r2;
        t_case("F2.anonymous_fetch_verify_install", rc == BBF_OK && r2 == BBF_OK && active(pm, "fx.font") && active(pm, "fx.tpl"), "%s/%s %s | %s",
               bbf_status_name(rc), bbf_status_name(r2), err, rep ? rep : "");
        bbf_free(rep); rep = NULL;
        rc = bb_prov_fetch(pm, url, "fx.tpl", st, &pr, &rep, err, sizeof err);
        t_case("F3.refetch_installed_no_download", rc == BBF_OK && rep && !strstr(rep, "downloaded"), "%s", rep ? rep : err);
    } else if (!strcmp(cs, "tampered")) {
        t_case("F4.tampered_asset_discarded", rc == BBF_E_VERIFY && !active(pm, "fx.font"), "%s %s", bbf_status_name(rc), err);
    } else if (!strcmp(cs, "unpublished")) {
        t_case("F5.unpinned_entry_ignored_unpublished", rc == BBF_E_NOT_FOUND, "%s %s", bbf_status_name(rc), err);   /* runner drops fx.font from the index */
    } else if (!strcmp(cs, "offline")) {
        t_case("F6.offline_reported", rc != BBF_OK && rc != BBF_E_VERIFY && !active(pm, "fx.font"), "%s %s", bbf_status_name(rc), err);
    } else if (!strcmp(cs, "cancel")) {
        t_case("F7.cancel", rc == BBF_CANCELLED && !active(pm, "fx.font"), "%s %s", bbf_status_name(rc), err);
    }
    bbf_free(rep); bbf_free(plan);
    bbf_net_grant_release(grant);
    bbf_pkg_close(pm);
    return 0;
}

/* ---- D01 C: public package releases and the index can never be taken for an application update. The release list is
 * the shape GitHub returns for the real public tags (public-pkg/<id>/v<ver>, bb-packages-index-v1), deliberately NOT
 * marked prerelease and carrying an asset named like an update manifest; a v9.9.9 release without a manifest is the
 * positive control showing the list was read and a real update tag WOULD be considered. */
static int cmd_updater(void) {
    char root[700], repo[800], app[900], tmp[900], p[1000], d[1000];
    fx_transport ft; bbf_update_config c; bbf_update *u; bbf_pkgmgr *pm; bbf_error e; int found = 0, rc; uint64_t g = 0;
    const char *plat = bbf_platform_tag();
    char rel[4096];
    fx_root(root, sizeof root, "prov-upd");
    memset(&e, 0, sizeof e);
    pm = fx_open(root, &e);
    snprintf(repo, sizeof repo, "%s/repo", root); bbf_mkdirs(repo);
    snprintf(app, sizeof app, "%s/app", root); snprintf(tmp, sizeof tmp, "%s/tmp", root); bbf_mkdirs(tmp);
    snprintf(d, sizeof d, "%s/versions/1.0.0", app); bbf_mkdirs(d);
    snprintf(p, sizeof p, "%s/%s", d, BBF_ACTIVATION_ENTRY); fx_write_str(p, "MZ core");
    snprintf(rel, sizeof rel,
             "[{\"tag_name\":\"public-pkg/module.media/v1.1.1\",\"draft\":false,\"prerelease\":false,\"assets\":[{\"name\":\"blueberry-update-%s.json\",\"browser_download_url\":\"" FX_URL "/x.json\"}]},"
             "{\"tag_name\":\"bb-packages-index-v1\",\"draft\":false,\"prerelease\":false,\"assets\":[{\"name\":\"package-index.v1.json\",\"browser_download_url\":\"" FX_URL "/i.json\"}]},"
             "{\"tag_name\":\"public-pkg/bb.director/v0.8.2\",\"draft\":false,\"prerelease\":true,\"assets\":[]}]", plat);
    snprintf(p, sizeof p, "%s/releases.json", repo); fx_write_str(p, rel);
    fx_transport_init(&ft, repo);
    BBF_STRUCT_INIT_HEADER(c, bbf_update_config, 1);
    c.app_root = app; c.temp_root = tmp; c.current_version = "1.0.0"; c.platform = plat; c.core_api = 1; c.releases_url = FX_URL "/releases.json";
    u = bbf_update_open(&c, NULL, pm, &e);
    if (!u) { t_case("U0.open", 0, "%s", e.message); return 1; }
    bbf_update__set_transport(u, &ft.t);
    bbf_net_grant_acquire("test: check for updates", &g);
    rc = bbf_update_check(u, 1, &found, &e);
    t_case("U1.package_releases_never_an_update", rc == BBF_OK && !found && ft.requests == 1, "%s found=%d requests=%d %s", bbf_status_name(rc), found, ft.requests, e.message);
    bbf_update_close(u);
    /* positive control: the same list plus a real update tag without a manifest -> considered (NOT_FOUND manifest) */
    rel[strlen(rel) - 1] = 0;
    strcat(rel, ",{\"tag_name\":\"v9.9.9\",\"draft\":false,\"prerelease\":false,\"assets\":[]}]");
    fx_write_str(p, rel);
    {   char r2[700]; snprintf(r2, sizeof r2, "%s/tmp2", root); bbf_mkdirs(r2); c.temp_root = r2; }
    memset(&e, 0, sizeof e);
    u = bbf_update_open(&c, NULL, pm, &e);
    bbf_update__set_transport(u, &ft.t);
    rc = bbf_update_check(u, 1, &found, &e);
    t_case("U2.positive_control_update_tag_considered", rc == BBF_E_NOT_FOUND && !found && strstr(e.message, "9.9.9"), "%s %s", bbf_status_name(rc), e.message);
    bbf_update_close(u);
    bbf_net_grant_release(g);
    bbf_pkg_close(pm);
    return 0;
}

int main(int argc, char **argv) {
    int r = 2;
    bbf_platform_init(NULL);
    if (argc == 1 || (argc == 2 && !strcmp(argv[1], "local"))) r = cmd_local();
    else if (argc == 2 && !strcmp(argv[1], "updater")) r = cmd_updater();
    else if (argc == 3 && !strcmp(argv[1], "publish")) r = cmd_publish(argv[2]);
    else if (argc == 5 && !strcmp(argv[1], "fetch")) r = cmd_fetch(argv[2], argv[3], argv[4]);
    else { fprintf(stderr, "usage: test_prov [local] | publish DIR | fetch DIR INDEX_URL ok|tampered|unpublished|offline|cancel\n"); return 2; }
    printf("SUMMARY test_prov pass=%d fail=%d\n", g_pass, g_fail);
    return r ? r : (g_fail ? 1 : 0);
}
