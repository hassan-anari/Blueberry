/* D's PKGREG registry adapter (PH02-DEC-011, contract v1.2.0 bbf_pkgreg.h) against the TEST-ONLY FIXTURE implementation
 * tests/packages/pkgreg_fixture.c. Covers: legacy journal recovery before packages.db opens, one-time idempotent legacy
 * import, preserved lifecycle state (active/previous/floor/catalogue serial/revocations), D11-8 divergence detection,
 * fence-then-count removal (D11-1..5), pin vs removal races (storage P1..P3 emulated by the fixture), CAS conflicts,
 * partial deletion + recovery, interrupted removals in both journal states, fenced reinstall refusal, packages.db
 * backup/restore with post-restore signed-inventory verification (D11-7), pin reconciliation (D11-6/D11-9), commit
 * failure (memory never ahead of disk). FIXTURE evidence only: not real registry integration acceptance (C-STORAGE).
 * Owner: D-PACKAGES. */
#include "pkg_fixture.h"
#include "pkgreg_fixture.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf_check.h"
#include <stdlib.h>
#include <string.h>

static char g_repo[800];
static fx_key g_data, g_cat;
static fx_transport g_ft;
static int g_refs_mode;     /* 0: count 0; 1: error (unreadable workspace); 2: one pin */
static int g_pins;          /* storage pins emulated by fx_storage_pin_add */
static char g_pkroot[900];
static char g_pkroot_json[900];   /* the same path with '/' separators, safe inside a JSON string */

static int refs(void *u, const char *id, const char *ver, int *count, bbf_error *err) {
    (void)u; (void)id; (void)ver;
    if (g_refs_mode == 1) { *count = -1; return bbf_err(err, BBF_E_IO, "storage", "fixture: workspace unreadable"); }
    *count = (g_refs_mode == 2 ? 1 : 0) + g_pins;
    return BBF_OK;
}

static int has(const char *s, const char *needle) { return s && strstr(s, needle) != NULL; }

static bbf_pkgmgr *open_pm(const char *root, bbf_error *e) {
    bbf_pkgmgr *pm = fx_open(root, e);
    pkg_refs r;
    if (!pm) return NULL;
    bbf_pkg_trust_add(pm, g_data.id, g_data.pub, "data", e);
    bbf_pkg_trust_add(pm, g_cat.id, g_cat.pub, "catalog", e);
    bbf_pkg__set_transport(pm, &g_ft.t);
    r.user = NULL; r.referenced = refs;
    bbf_pkg__set_refs(pm, &r);
    return pm;
}

static char *fixture_state(void) {
    char p[1000];
    size_t n;
    snprintf(p, sizeof p, "%s/packages.db.fixture.json", g_pkroot);
    return fx_read(p, &n);
}

/* storage P1..P3 racing with the remover: runs between R1 (fence durable) and R2 (count) */
static int g_race_rc = -999;
static void race_pin(void *u, const char *id, const char *ver) { (void)u; g_race_rc = fx_storage_pin_add(g_pkroot, id, ver, &g_pins); }

int main(void) {
    bbf_error e;
    char root[600], v[64], impact[256], *j = NULL, *st;
    char e1[2048], e2[2048], csv[4200], sha[65], p[1000];
    bbf_pkgmgr *pm;
    int rc;
    bbf_platform_init(&e);
    fx_root(root, sizeof root, "pkgreg");
    snprintf(g_repo, sizeof g_repo, "%s/repo", root);
    snprintf(g_pkroot, sizeof g_pkroot, "%s/packages", root);
    bbf_mkdirs(g_repo);
    bbf_mkdirs(g_pkroot);
    { size_t k; bbf_strlcpy(g_pkroot_json, g_pkroot, sizeof g_pkroot_json); for (k = 0; g_pkroot_json[k]; k++) if (g_pkroot_json[k] == '\\') g_pkroot_json[k] = '/'; }
    fx_key_make(&g_data, "test-data", 51);
    fx_key_make(&g_cat, "test-catalog", 52);
    {
        fx_entry f1[] = { { "fonts/a.ttf", "font v1\n", 8 } }, f2[] = { { "fonts/a.ttf", "font v2!\n", 9 } };
        fx_package(g_repo, &g_data, "bb.font", "1.0.0", "font", "", f1, 1, sha);
        fx_package(g_repo, &g_data, "bb.font", "1.1.0", "font", "", f2, 1, sha);
        fx_catalog_entry(e1, sizeof e1, g_repo, "bb.font", "1.0.0", "font", "[]", NULL);
        fx_catalog_entry(e2, sizeof e2, g_repo, "bb.font", "1.1.0", "font", "[]", NULL);
        snprintf(csv, sizeof csv, "%s,%s", e1, e2);
        fx_catalog(g_repo, &g_cat, 7, bbf_unix_ms() + 86400000LL, csv, NULL);
    }
    fx_transport_init(&g_ft, g_repo);

    /* ---- legacy migration: a pre-DEC-011 registry.json + an interrupted legacy journal entry */
    {
        char leftover[1000];
        snprintf(p, sizeof p, "%s/registry.json", g_pkroot);
        fx_write_str(p, "{\"schema\":1,\"catalog_serial\":5,\"packages\":{\"bb.old\":{\"active\":\"2.0.0\",\"previous\":\"1.0.0\",\"floor\":\"2.0.0\","
                        "\"versions\":{\"2.0.0\":{\"state\":\"installed\"},\"1.0.0\":{\"state\":\"installed\"}}}},\"pins\":[],\"revoked_keys\":[\"test-gone\"]}");
        snprintf(p, sizeof p, "%s/store/bb.old/2.0.0", g_pkroot); bbf_mkdirs(p);
        snprintf(p, sizeof p, "%s/store/bb.old/2.0.0/manifest.json", g_pkroot); fx_write_str(p, "{}");
        snprintf(p, sizeof p, "%s/store/bb.old/1.0.0", g_pkroot); bbf_mkdirs(p);
        snprintf(p, sizeof p, "%s/store/bb.old/1.0.0/manifest.json", g_pkroot); fx_write_str(p, "{}");
        snprintf(leftover, sizeof leftover, "%s/store/bb.half/1.0.0", g_pkroot_json); bbf_mkdirs(leftover);
        snprintf(p, sizeof p, "%s/journal.json", g_pkroot);
        {
            char jj[2400];
            snprintf(jj, sizeof jj, "[{\"txid\":\"tx-legacy\",\"op\":\"install\",\"id\":\"bb.half\",\"version\":\"1.0.0\",\"state\":\"moving\",\"stage\":\"\",\"target\":\"%s\"}]", leftover);
            fx_write_str(p, jj);
        }
        {   /* an unreadable legacy journal is never discarded: no migration, manager refuses to open */
            char jp[1000], *keep; size_t kn;
            snprintf(jp, sizeof jp, "%s/journal.json", g_pkroot);
            keep = fx_read(jp, &kn);
            fx_write_str(jp, "[{not json");
            CHECK(open_pm(root, &e) == NULL && e.code == BBF_E_FORMAT);
            fx_write(jp, keep, kn);
            bbf_free(keep);
        }
        {   /* storage refuses to import while the legacy journal is open (guard proven on the fixture) */
            bbf_pkgreg *r = bbf_pkgreg_open(g_pkroot, NULL, &e);
            CHECK(r == NULL && e.code == BBF_E_STATE);
        }
        pm = open_pm(root, &e);
        CHECK(pm != NULL);
        if (!pm) return CHECK_DONE("test_reg_pkgreg");
        CHECK(has(bbf_pkg_recovery_report(pm), "legacy journal recovered") && has(bbf_pkg_recovery_report(pm), "packages.db"));
        CHECK(!bbf_exists(leftover));                                           /* interrupted legacy install rolled back */
        { size_t n; char *jt; snprintf(p, sizeof p, "%s/journal.json", g_pkroot); jt = fx_read(p, &n); CHECK(jt && !strcmp(jt, "[]")); bbf_free(jt); }
        /* S17 / CR3-02: the legacy import leaves membership INVALID until D's adoption step decided every version; bb.old's
         * store holds malformed manifests ("{}"): DEFINITIVELY invalid -> broken, never active, never a member */
        CHECK(bbf_pkg_active(pm, "bb.old", v, sizeof v, NULL, 0) == 0 && has(bbf_pkg_recovery_report(pm), "bb.old@2.0.0 fails signed-inventory verification"));
        CHECK(bbf_pkgreg_installed(pm->rg, "bb.old", "2.0.0") == 0);              /* set VALID after adoption, not a member */
        j = bbf_pkg_list_json(pm, &e);
        CHECK(has(j, "\"registry_backend\":\"pkgreg\"") && has(j, "\"fences\":[]"));
        bbf_free(j);
        st = fixture_state();
        CHECK(has(st, "\\\"floor\\\":\\\"2.0.0\\\"") && has(st, "\\\"catalog_serial\\\":5") && has(st, "test-gone") && has(st, "\\\"registry_format\\\":3"));
        bbf_free(st);
        bbf_pkg_close(pm);
        /* idempotent: a second open imports nothing; an older build writing registry.json afterwards is detected */
        pm = open_pm(root, &e);
        CHECK(pm != NULL && !has(bbf_pkg_recovery_report(pm), "imported"));
        bbf_pkg_close(pm);
        snprintf(p, sizeof p, "%s/registry.json", g_pkroot);
        fx_write_str(p, "{\"schema\":1,\"catalog_serial\":9,\"packages\":{},\"pins\":[]}");
        pm = open_pm(root, &e);
        CHECK(pm != NULL && has(bbf_pkg_recovery_report(pm), "NOT imported"));
        CHECK(bbf_pkg_active(pm, "bb.old", v, sizeof v, NULL, 0) == 0 && has(bbf_pkg_recovery_report(pm), "(reset)"));   /* never re-imported; D11-8: reset + re-populate */
        st = fixture_state();
        CHECK(has(st, "legacy_divergence"));
        bbf_free(st);
    }

    /* ---- install through packages.db; one commit per state change */
    CHECK(bbf_pkg_catalog_fetch(pm, FX_URL "/catalog.json", &e) == BBF_OK);
    CHECK(bbf_pkg_install(pm, "bb.font", "=1.0.0", NULL, &e) == BBF_OK);
    rc = bbf_pkg_install(pm, "bb.font", "=1.1.0", NULL, &e);
    CHECK(rc == BBF_OK && bbf_pkg_active(pm, "bb.font", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.1.0"));
    st = fixture_state();
    CHECK(has(st, "\"journal\":[]") && has(st, "\"fences\":[]") && has(st, "\\\"previous\\\":\\\"1.0.0\\\""));
    bbf_free(st);

    /* ---- removal, fail closed: unreadable workspace -> reverted, nothing deleted, fence gone */
    g_refs_mode = 1;
    rc = bbf_pkg_remove(pm, "bb.font", "1.0.0", 0, impact, sizeof impact, &e);
    CHECK(rc == BBF_E_BUSY && has(impact, "unavailable"));
    snprintf(p, sizeof p, "%s/store/bb.font/1.0.0/manifest.json", g_pkroot);
    CHECK(bbf_exists(p));
    st = fixture_state(); CHECK(has(st, "\"journal\":[]") && has(st, "\"fences\":[]")); bbf_free(st);
    /* no reference provider bound at all -> refused (D11-1, REQ D-09): a manager never given bbf_pkg_bind_storage */
    {
        bbf_pkg_config c;
        bbf_pkgmgr *raw;
        char tmp[800];
        snprintf(tmp, sizeof tmp, "%s/temp", root);
        memset(&c, 0, sizeof c);
        c.abi = 1; c.size = (uint32_t)sizeof c; c.packages_root = g_pkroot; c.temp_root = tmp; c.platform = bbf_platform_tag(); c.core_api = BBF_CORE_API_VERSION;
        raw = bbf_pkg_open(&c, &e);
        CHECK(raw && bbf_pkg_remove(raw, "bb.font", "1.0.0", 0, impact, sizeof impact, &e) == BBF_E_UNAVAILABLE && bbf_exists(p));
        bbf_pkg_close(raw);
    }
    /* bound storage, provider fails -> R2e (BUSY), nothing deleted */
    bbf_pkg__set_refs(pm, NULL);
    g_fx_refs_fail = BBF_E_BUSY;
    rc = bbf_pkg_remove(pm, "bb.font", "1.0.0", 0, impact, sizeof impact, &e);
    if (rc != BBF_E_BUSY) printf("bound-provider failure: %d %s\n", rc, e.message);
    CHECK(rc == BBF_E_BUSY && bbf_exists(p));
    CHECK(bbf_pkgreg_installed(pm->rg, "bb.font", "1.0.0") == 1);              /* R2e re-added the membership (S15) */
    g_fx_refs_fail = 0;
    { pkg_refs r; r.user = NULL; r.referenced = refs; bbf_pkg__set_refs(pm, &r); }
    /* referenced -> refused, active version untouched */
    g_refs_mode = 2;
    CHECK(bbf_pkg_remove(pm, "bb.font", "1.1.0", 0, impact, sizeof impact, &e) == BBF_E_BUSY);
    CHECK(bbf_pkg_active(pm, "bb.font", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.1.0"));
    g_refs_mode = 0;

    /* ---- race: a pin arrives AFTER the fence (storage P2 sees the fence and refuses the pin) */
    g_pins = 0;
    bbf_pkg__test_after_fence(pm, race_pin, NULL);
    rc = bbf_pkg_remove(pm, "bb.font", "1.0.0", 0, impact, sizeof impact, &e);
    CHECK(g_race_rc == BBF_E_STATE && g_pins == 0 && rc == BBF_OK && !bbf_exists(p));
    bbf_pkg__test_after_fence(pm, NULL, NULL);
    /* race: a pin committed BEFORE the fence is counted by R2 -> removal refused */
    CHECK(fx_storage_pin_add(g_pkroot, "bb.font", "1.1.0", &g_pins) == BBF_OK && g_pins == 1);
    CHECK(bbf_pkg_remove(pm, "bb.font", "1.1.0", 0, impact, sizeof impact, &e) == BBF_E_BUSY);
    g_pins = 0;
    /* fence unknown (storage cannot read packages.db) -> treated as fenced: pin refused, install refused */
    g_fx_reg_fence_unknown = 1;
    CHECK(fx_storage_pin_add(g_pkroot, "bb.font", "1.1.0", &g_pins) == BBF_E_UNAVAILABLE && g_pins == 0);
    CHECK(bbf_pkg_remove(pm, "bb.font", "1.1.0", 0, impact, sizeof impact, &e) == BBF_E_STATE);   /* unknown = fenced */
    CHECK(bbf_pkg_active(pm, "bb.font", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.1.0"));
    g_fx_reg_fence_unknown = 0;

    /* ---- partial deletion (sharing violation): committed state + fence kept until the files are gone */
    snprintf(p, sizeof p, "%s/store/bb.font/1.1.0/manifest.json", g_pkroot);
    bbf_pkg__test_fail_delete(pm, 1);
    rc = bbf_pkg_remove(pm, "bb.font", "1.1.0", 0, impact, sizeof impact, &e);
    CHECK(rc == BBF_E_BUSY && bbf_exists(p));
    st = fixture_state(); CHECK(has(st, "removing:committed") && has(st, "\"package_id\":\"bb.font\",\"version\":\"1.1.0\"")); bbf_free(st);
    CHECK(bbf_pkg_active(pm, "bb.font", v, sizeof v, NULL, 0) == 0);           /* files still there, but not installed */
    CHECK(bbf_pkg_install(pm, "bb.font", "=1.1.0", NULL, &e) == BBF_E_STATE);    /* D11-5: fenced reinstall refused */
    bbf_pkg_close(pm);
    pm = open_pm(root, &e);                                                     /* recovery finishes R4 */
    CHECK(pm != NULL && has(bbf_pkg_recovery_report(pm), "completed removal of bb.font@1.1.0") && !bbf_exists(p));
    st = fixture_state(); CHECK(has(st, "\"journal\":[]") && has(st, "\"fences\":[]")); bbf_free(st);
    CHECK(bbf_pkg_catalog_fetch(pm, FX_URL "/catalog.json", &e) == BBF_OK);
    CHECK(bbf_pkg_install(pm, "bb.font", "=1.1.0", NULL, &e) == BBF_OK);       /* fence retired: reinstall works */
    CHECK(bbf_pkg_install(pm, "bb.font", "=1.0.0", NULL, &e) == BBF_E_CONFLICT); /* downgrade floor survived */

    /* ---- interrupted removal at R1 (crash before the count): reverted at open, version back and selectable */
    bbf_pkg_close(pm);
    {
        bbf_pkgreg *r = bbf_pkgreg_open(g_pkroot, NULL, &e);
        int64_t rev = 0;
        char *doc = bbf_pkgreg_get(r, &rev, &e), *nd, entry[1600];
        bbf_pkgreg_commit_req q;
        cJSON *d = cJSON_Parse(doc), *pk = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(d, "packages"), "bb.font"),
              *vv = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(pk, "versions"), "1.1.0");
        cJSON_ReplaceItemInObjectCaseSensitive(vv, "state", cJSON_CreateString("removing"));
        cJSON_ReplaceItemInObjectCaseSensitive(pk, "active", cJSON_CreateString(""));
        nd = cJSON_PrintUnformatted(d);
        snprintf(entry, sizeof entry, "{\"op\":\"remove\",\"id\":\"bb.font\",\"version\":\"1.1.0\",\"state\":\"removing:fenced\",\"stage\":\"\",\"target\":\"%s/store/bb.font/1.1.0\",\"undo\":{\"active\":\"1.1.0\",\"previous\":\"\",\"state\":\"installed\",\"member\":true}}", g_pkroot_json);
        BBF_STRUCT_INIT_HEADER(q, bbf_pkgreg_commit_req, 1);
        q.expected_rev = rev; q.doc = nd; q.journal_put_txid = "tx-crash-r1"; q.journal_put_entry = entry;
        q.fence_set_id = "bb.font"; q.fence_set_version = "1.1.0"; q.fence_txid = "tx-crash-r1";
        CHECK(bbf_pkgreg_commit(r, &q, NULL, &e) == BBF_E_STATE);               /* storage: a member is never fenced */
        {   /* R1 exactly as D commits it: fence_set + membership removal in ONE transaction */
            bbf_pkgreg_installed_change m;
            BBF_STRUCT_INIT_HEADER(m, bbf_pkgreg_installed_change, 1);
            m.remove_id = "bb.font"; m.remove_version = "1.1.0";
            CHECK(bbf_pkgreg_commit_ex(r, &q, &m, NULL, &e) == BBF_OK);
            CHECK(bbf_pkgreg_installed(r, "bb.font", "1.1.0") == 0);
        }
        cJSON_free(nd); cJSON_Delete(d); bbf_free(doc);
        bbf_pkgreg_close(r);
    }
    pm = open_pm(root, &e);
    CHECK(pm != NULL && has(bbf_pkg_recovery_report(pm), "reverted interrupted removal bb.font@1.1.0"));
    CHECK(bbf_exists(p) && bbf_pkg_active(pm, "bb.font", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.1.0"));
    st = fixture_state(); CHECK(has(st, "\"journal\":[]") && has(st, "\"fences\":[]")); bbf_free(st);

    /* ---- CAS: another handle commits first -> CONFLICT, memory reloaded, retry succeeds */
    {
        bbf_pkgreg *r = bbf_pkgreg_open(g_pkroot, NULL, &e);
        int64_t rev = 0;
        char *doc = bbf_pkgreg_get(r, &rev, &e);
        bbf_pkgreg_commit_req q;
        BBF_STRUCT_INIT_HEADER(q, bbf_pkgreg_commit_req, 1);
        q.expected_rev = rev;
        CHECK(bbf_pkgreg_commit(r, &q, NULL, &e) == BBF_OK);                    /* rev + 1 behind pm's back */
        bbf_free(doc);
        bbf_pkgreg_close(r);
        CHECK(bbf_pkg_pin(pm, "proj-1", "bb.font", "1.1.0", &e) == BBF_E_CONFLICT);
        CHECK(bbf_pkg_pin(pm, "proj-1", "bb.font", "1.1.0", &e) == BBF_OK);     /* reloaded document, fresh rev */
        CHECK(bbf_pkg__unpin_project(pm, "proj-1") == BBF_OK);
    }
    /* ---- commit failure: nothing changes, memory equals disk */
    g_fx_reg_fail_commit = BBF_E_DISK_FULL;
    CHECK(bbf_pkg_pin(pm, "proj-2", "bb.font", "1.1.0", &e) == BBF_E_DISK_FULL);
    j = bbf_pkg_list_json(pm, &e);
    CHECK(!has(j, "proj-2"));
    bbf_free(j);
    st = fixture_state(); CHECK(!has(st, "proj-2")); bbf_free(st);

    /* ---- D11-6/D11-9: pins restored with a workspace are reconciled, never resurrect anything */
    {
        int nst = -1;
        char *stale = NULL;
        const char *pins = "[{\"id\":\"p1\",\"package_id\":\"bb.font\",\"version\":\"1.1.0\",\"released_ms\":null},"
                           "{\"id\":\"p2\",\"package_id\":\"bb.font\",\"version\":\"0.9.0\",\"released_ms\":null},"
                           "{\"id\":\"p3\",\"package_id\":\"bb.gone\",\"version\":\"1.0.0\",\"released_ms\":null},"
                           "{\"id\":\"p4\",\"package_id\":\"bb.font\",\"version\":\"0.8.0\",\"released_ms\":123},"
                           "{\"id\":\"p5\",\"package_id\":\"bb.font\",\"version\":\"1.0.0+b\",\"released_ms\":null}]";
        CHECK(bbf_pkg__reconcile_pins(pm, pins, &stale, &nst, &e) == BBF_OK && nst == 3);
        CHECK(has(stale, "\"pin_id\":\"p2\"") && has(stale, "\"pin_id\":\"p3\"") && has(stale, "\"reason\":\"invalid\"") && !has(stale, "\"p1\"") && !has(stale, "\"p4\""));
        bbf_free(stale);
        CHECK(bbf_pkg_active(pm, "bb.gone", v, sizeof v, NULL, 0) == 0);
    }

    /* ---- D11-7: packages.db backup / restore + post-restore signed-inventory verification */
    {
        char bk[1000], tamper[1000];
        snprintf(bk, sizeof bk, "%s/pkg-backup.json", root);
        CHECK(bbf_pkg__registry_backup(pm, bk, &e) == BBF_OK);
        bbf_pkg_close(pm);
        CHECK(g_fx_reg_open_handles == 0);
        {   /* refused while a removal is open in the current database */
            bbf_pkgreg *r = bbf_pkgreg_open(g_pkroot, NULL, &e);
            int64_t rev = 0;
            char *doc = bbf_pkgreg_get(r, &rev, &e);
            bbf_pkgreg_commit_req q;
            BBF_STRUCT_INIT_HEADER(q, bbf_pkgreg_commit_req, 1);
            q.expected_rev = rev; q.fence_set_id = "bb.font"; q.fence_set_version = "9.9.9"; q.fence_txid = "tx-open";
            bbf_pkgreg_commit(r, &q, NULL, &e);
            bbf_free(doc);
            bbf_pkgreg_close(r);
            CHECK(bbf_pkg__registry_restore(g_pkroot, bk, &e) == BBF_E_STATE);
            r = bbf_pkgreg_open(g_pkroot, NULL, &e);
            doc = bbf_pkgreg_get(r, &rev, &e);
            BBF_STRUCT_INIT_HEADER(q, bbf_pkgreg_commit_req, 1);
            q.expected_rev = rev; q.fence_clear_id = "bb.font"; q.fence_clear_version = "9.9.9";
            CHECK(bbf_pkgreg_commit(r, &q, NULL, &e) == BBF_OK);
            bbf_free(doc);
            bbf_pkgreg_close(r);
        }
        snprintf(tamper, sizeof tamper, "%s/store/bb.font/1.1.0/payload/fonts/a.ttf", g_pkroot);
        fx_write_str(tamper, "evil");                                             /* partial/modified files on disk */
        CHECK(bbf_pkg__registry_restore(g_pkroot, bk, &e) == BBF_OK);
        snprintf(p, sizeof p, "%s/verify-required", g_pkroot);
        CHECK(bbf_exists(p));
        pm = open_pm(root, &e);
        CHECK(pm != NULL && has(bbf_pkg_recovery_report(pm), "inventory verification") && !bbf_exists(p));
        CHECK(has(bbf_pkg_recovery_report(pm), "bb.font@1.1.0 fails signed-inventory verification"));
        CHECK(bbf_pkg_active(pm, "bb.font", v, sizeof v, NULL, 0) == 0);        /* modified files: never active */
        j = bbf_pkg_list_json(pm, &e);
        CHECK(has(j, "\"broken\""));
        bbf_free(j);
    }
    bbf_pkg_close(pm);
    bbf_rmtree(root);
    return CHECK_DONE("test_reg_pkgreg");
}
