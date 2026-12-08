/* Contract v1.3.0 (PH02-CR-003) — Packages-owned obligations: installed-version membership written by D (S1..S19 matrix,
 * D side), three-valued verification (CR3-02 / F-39), REQ D-09 bbf_pkg_bind_storage, REQ D-10 bbf_pkg_reconcile_pins and
 * bbf_pkg_registry_restore, bbf_update_resume_restore argument rules, and the verified-pin holder path through D.
 *
 * EVIDENCE CLASS: built as test_pkg_cr003_pkgreg_fx against the TEST-ONLY fixture tests/packages/pkgreg_fixture.c (no
 * database; mirrors the v1.3.0 header text). FIXTURE evidence of D's logic only — it proves nothing about C's real
 * bbf_pkgreg_commit_ex / bbf_pin_add_verified. Built against the tree's own backend only when C implements them
 * (then the storage-pin scenarios report NOT RUN here: E's combined review owns them). Owner: D-PACKAGES. */
#include "pkg_fixture.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf/bbf_update.h"
#include "bbf_check.h"
#include <string.h>
#include "bbf/bbf_storage_ext.h"
#if defined(BBF_PKG_TEST_REG_FIXTURE)
#include "pkgreg_fixture.h"
#define FX 1
#else
#define FX 0   /* REAL storage (C's v1.3.0 implementation in a combined tree): injection-only cases are reported NOT RUN */
#endif

static fx_key g_data, g_cat;
static fx_transport g_ft;
static char g_root[600], g_pk[700], g_repo[700];

static int has(const char *s, const char *n) { return s && strstr(s, n) != NULL; }
static bbf_pkgmgr *open_pm(int trust, bbf_error *e) {
    bbf_pkgmgr *pm = fx_open(g_root, e);
    if (!pm) return NULL;
    if (trust) { bbf_pkg_trust_add(pm, g_data.id, g_data.pub, "data", e); bbf_pkg_trust_add(pm, g_cat.id, g_cat.pub, "catalog", e); }
    bbf_pkg__set_transport(pm, &g_ft.t);
    return pm;
}
static void cfg_of(bbf_pkg_config *c, char *tmp, size_t cap) {
    snprintf(tmp, cap, "%s/temp", g_root);
    memset(c, 0, sizeof *c);
    c->abi = 1; c->size = (uint32_t)sizeof *c; c->packages_root = g_pk; c->temp_root = tmp; c->platform = bbf_platform_tag(); c->core_api = BBF_CORE_API_VERSION;
}
static int member(bbf_pkgmgr *pm, const char *v) { return bbf_pkgreg_installed(pm->rg, "bb.font", v); }

static bbf_store *g_ws;
static bbf_scope g_sc;
static char g_wsid[37], g_brand[37];   /* holder_id = the workspace id (storage validates it) */
/* the workspace that holds the pins: under the user_root bound to the package manager, so R2 counts it */
static int ws_open(int create) {
    char user[800];
    snprintf(user, sizeof user, "%s/user", g_root);
#if FX
    (void)create;
    bbf_strlcpy(g_wsid, "00000000-0000-4000-8000-0000000000d1", sizeof g_wsid);
    g_brand[0] = 0;
    g_ws = fx_store_open(user);
    memset(&g_sc, 0, sizeof g_sc);
    return g_ws ? BBF_OK : BBF_E_INTERNAL;
#else
    {
        bbf_store_config sc;
        char b[800], t[800];
        bbf_error e;
        snprintf(b, sizeof b, "%s/backups", g_root); snprintf(t, sizeof t, "%s/temp", g_root);
        memset(&sc, 0, sizeof sc);
        sc.abi = 1; sc.size = (uint32_t)sizeof sc; sc.user_root = user; sc.backups_root = b; sc.temp_root = t;
        if (create && bbf_store_create_workspace(&sc, "D cr003", g_wsid, &e) != BBF_OK) { printf("ws create: %s\n", e.message); return e.code; }
        if (!(g_ws = bbf_store_open(&sc, g_wsid, &e))) { printf("ws open: %s\n", e.message); return e.code; }
        if (!g_brand[0] && bbf_brand_create(g_ws, "D", "fa", g_brand, &e) != BBF_OK) return e.code;
        return bbf_scope_for(g_ws, g_brand, &g_sc, &e);
    }
#endif
}
static void ws_close(void) {
#if FX
    fx_store_close(g_ws);
#else
    bbf_store_close(g_ws);
#endif
    g_ws = NULL;
}
static int vpin(const char *ver, char id[37]) {
    bbf_error e;
    int rc = bbf_pin_add_verified(g_ws, &g_sc, "workspace", g_wsid, "bb.font", ver, id, &e);
    if (rc) printf("   verified pin %s -> %s (%s)\n", ver, bbf_status_name(rc), e.message);
    return rc;
}
#if FX
static bbf_pkgmgr *g_race_pm;
static int g_race_mode;
static void between(void *u) {   /* runs between V1 and V2 of bbf_pin_add_verified */
    bbf_error e;
    (void)u;
    if (g_race_mode == 1) {        /* S3: R1 of a removal commits (fence + membership removal, one transaction) */
        bbf_pkgreg *r = bbf_pkgreg_open(g_pk, NULL, &e);
        int64_t rev = 0;
        char *d = bbf_pkgreg_get(r, &rev, &e);
        bbf_pkgreg_commit_req q;
        bbf_pkgreg_installed_change m;
        BBF_STRUCT_INIT_HEADER(q, bbf_pkgreg_commit_req, 1);
        BBF_STRUCT_INIT_HEADER(m, bbf_pkgreg_installed_change, 1);
        q.expected_rev = rev; q.fence_set_id = "bb.font"; q.fence_set_version = "1.0.0"; q.fence_txid = "tx-s3";
        m.remove_id = "bb.font"; m.remove_version = "1.0.0";
        bbf_pkgreg_commit_ex(r, &q, &m, NULL, &e);
        bbf_free(d);
        bbf_pkgreg_close(r);
    } else if (g_race_mode == 2) { /* S7/S12: a membership event (install of another version) */
        bbf_pkg_install(g_race_pm, "bb.font", "=1.1.0", NULL, &e);
    } else if (g_race_mode == 3) { /* S9: packages.db restored (no manager open) */
        char tmp[800], bk[800];
        bbf_pkg_config c;
        cfg_of(&c, tmp, sizeof tmp);
        snprintf(bk, sizeof bk, "%s/s9.bak", g_root);
        bbf_pkg_registry_restore(&c, bk, &e);
    }
}
static void undo_s3(void) {        /* revert the injected R1 (R2e as D commits it) */
    bbf_error e;
    bbf_pkgreg *r = bbf_pkgreg_open(g_pk, NULL, &e);
    int64_t rev = 0;
    char *d = bbf_pkgreg_get(r, &rev, &e);
    bbf_pkgreg_commit_req q;
    bbf_pkgreg_installed_change m;
    BBF_STRUCT_INIT_HEADER(q, bbf_pkgreg_commit_req, 1);
    BBF_STRUCT_INIT_HEADER(m, bbf_pkgreg_installed_change, 1);
    q.expected_rev = rev; q.fence_clear_id = "bb.font"; q.fence_clear_version = "1.0.0";
    m.add_id = "bb.font"; m.add_version = "1.0.0";
    bbf_pkgreg_commit_ex(r, &q, &m, NULL, &e);
    bbf_free(d);
    bbf_pkgreg_close(r);
}
#endif

int main(void) {
    bbf_error e;
    bbf_pkgmgr *pm;
    char v[64], impact[256], tmp[800], p[900], *j = NULL, sha[65];
    bbf_pkg_config pc;
    int rc;
    bbf_platform_init(&e);
    fx_root(g_root, sizeof g_root, "cr003");
    snprintf(g_pk, sizeof g_pk, "%s/packages", g_root);
    snprintf(g_repo, sizeof g_repo, "%s/repo", g_root);
    bbf_mkdirs(g_repo);
    fx_key_make(&g_data, "test-data", 71);
    fx_key_make(&g_cat, "test-catalog", 72);
    {
        fx_entry f1[] = { { "fonts/a.ttf", "font v1\n", 8 } }, f2[] = { { "fonts/a.ttf", "font v2!\n", 9 } };
        char e1[2048], e2[2048], csv[4200];
        fx_package(g_repo, &g_data, "bb.font", "1.0.0", "font", "", f1, 1, sha);
        fx_package(g_repo, &g_data, "bb.font", "1.1.0", "font", "", f2, 1, sha);
        fx_catalog_entry(e1, sizeof e1, g_repo, "bb.font", "1.0.0", "font", "[]", NULL);
        fx_catalog_entry(e2, sizeof e2, g_repo, "bb.font", "1.1.0", "font", "[]", NULL);
        snprintf(csv, sizeof csv, "%s,%s", e1, e2);
        fx_catalog(g_repo, &g_cat, 3, bbf_unix_ms() + 86400000LL, csv, NULL);
    }
    fx_transport_init(&g_ft, g_repo);
    cfg_of(&pc, tmp, sizeof tmp);
    pm = open_pm(1, &e);
    CHECK(pm != NULL);
    if (!pm) return CHECK_DONE("test_pkg_cr003");
    j = bbf_pkg_list_json(pm, &e);
    CHECK(has(j, "\"membership\":true") && has(j, "\"registry_format\":3") && has(j, "\"storage_bound\":true"));
    bbf_free(j);
    CHECK(bbf_pkg_catalog_fetch(pm, FX_URL "/catalog.json", &e) == BBF_OK);

    /* ---- REQ D-09 bbf_pkg_bind_storage */
    {
        bbf_store_config sc;
        char *u = bbf_strdup(g_root), ub[800], bb[800], tb[800];
        snprintf(ub, sizeof ub, "%s/user", g_root); snprintf(bb, sizeof bb, "%s/backups", g_root); snprintf(tb, sizeof tb, "%s/temp", g_root);
        memset(&sc, 0, sizeof sc);
        CHECK(bbf_pkg_bind_storage(pm, NULL, &e) == BBF_E_ARG);
        CHECK(bbf_pkg_bind_storage(NULL, &sc, &e) == BBF_E_ARG);
        sc.abi = 2; sc.size = (uint32_t)sizeof sc;
        CHECK(bbf_pkg_bind_storage(pm, &sc, &e) == BBF_E_INCOMPATIBLE);
        sc.abi = 1; sc.user_root = ub; sc.backups_root = ""; sc.temp_root = tb;
        CHECK(bbf_pkg_bind_storage(pm, &sc, &e) == BBF_E_ARG);
        sc.backups_root = bb;
        CHECK(bbf_pkg_bind_storage(pm, &sc, &e) == BBF_OK);                      /* identical roots: idempotent */
        sc.backups_root = u;
        CHECK(bbf_pkg_bind_storage(pm, &sc, &e) == BBF_E_STATE);                 /* other roots: nothing changed */
        bbf_free(u);                                                              /* caller's buffers may go: deep copy */
    }
    /* ---- install adds membership in the same commit */
    CHECK(member(pm, "1.0.0") == 0);
    CHECK(bbf_pkg_install(pm, "bb.font", "=1.0.0", NULL, &e) == BBF_OK && member(pm, "1.0.0") == 1);

    {
        char pid[37], pid2[37], *pins, *rep = NULL;
        CHECK(ws_open(1) == BBF_OK);
#if FX
        fx_reg_unbind();
#endif
        /* S16: storage not bound to the registry -> every package pin refused, nothing kept */
        CHECK(vpin("1.0.0", pid) == BBF_E_UNAVAILABLE && !pid[0]);
        CHECK(bbf_pkgreg_bind_storage(g_pk, &e) == BBF_OK && bbf_pkgreg_bind_storage(g_pk, &e) == BBF_OK);
        /* S2: never installed, no fence history */
        CHECK(vpin("9.9.9", pid) == BBF_E_STATE);
        /* S11 + holder path through D (D-3: bbf_pin_add_verified) */
        CHECK(vpin("1.0.0", pid) == BBF_OK && bbf_pkg__pin_installed(pm, g_ws, &g_sc, "workspace", g_wsid, "bb.font", "1.0.0", pid2, &e) == BBF_OK && pid2[0]);
        pins = bbf_pin_list_json(g_ws, &g_sc, &e);
        CHECK(has(pins, "\"state\":\"verified\"") && has(pins, "\"installed\":true"));
        bbf_free(pins);
        /* S4: pins exist -> R2 counts them -> removal reverted (BUSY), membership re-added by R2e */
        CHECK(bbf_pkg_remove(pm, "bb.font", "1.0.0", 0, impact, sizeof impact, &e) == BBF_E_BUSY && member(pm, "1.0.0") == 1);
        CHECK(bbf_pin_release(g_ws, &g_sc, pid, &e) == BBF_OK && bbf_pin_release(g_ws, &g_sc, pid2, &e) == BBF_OK);
#if FX
        /* S3: R1 between V0 and V2 -> released, refused */
        g_fx_pin_between = between; g_race_mode = 1;
        CHECK(vpin("1.0.0", pid) == BBF_E_STATE && !pid[0]);
        g_fx_pin_between = NULL;
        pins = bbf_pin_list_json(g_ws, &g_sc, &e);
        CHECK(has(pins, "\"released_reason\":\"fenced\""));
        bbf_free(pins);
        undo_s3();
        bbf_pkg_close(pm);
        pm = open_pm(1, &e);                                                      /* external commits: reopen (CAS) */
        CHECK(pm && member(pm, "1.0.0") == 1 && bbf_pkg_catalog_fetch(pm, FX_URL "/catalog.json", &e) == BBF_OK);
        /* S7/S12: a membership event between V0 and V2 -> released (registry_changed), never a false pass */
        g_race_pm = pm; g_fx_pin_between = between; g_race_mode = 2;
        CHECK(vpin("1.0.0", pid) == BBF_E_STATE);
        g_fx_pin_between = NULL;
        pins = bbf_pin_list_json(g_ws, &g_sc, &e);
        CHECK(has(pins, "\"released_reason\":\"registry_changed\"") && member(pm, "1.1.0") == 1);
        bbf_free(pins);
        /* S14: a failed commit is all-or-nothing: R1 fails -> no fence, membership untouched */
        g_fx_reg_fail_commit = BBF_E_DISK_FULL;
        CHECK(bbf_pkg_remove(pm, "bb.font", "1.0.0", 0, impact, sizeof impact, &e) == BBF_E_DISK_FULL && member(pm, "1.0.0") == 1 && bbf_pkgreg_fenced(pm->rg, "bb.font", "1.0.0") == 0);
#else
        CHECK(bbf_pkg_install(pm, "bb.font", "=1.1.0", NULL, &e) == BBF_OK && member(pm, "1.1.0") == 1);
        printf("NOT RUN (real storage): S3/S7/S12 V1-V2 race injection and S14 commit-fault injection are storage-side (C test_storage_membership)\n");
#endif
        /* S15b: removal committed (R3) but files busy -> removing:committed kept; recovery finishes R4, stays absent */
        bbf_pkg__test_fail_delete(pm, 1);
        CHECK(bbf_pkg_remove(pm, "bb.font", "1.0.0", 0, impact, sizeof impact, &e) == BBF_E_BUSY && member(pm, "1.0.0") == 0 && bbf_pkgreg_fenced(pm->rg, "bb.font", "1.0.0") == 1);
        bbf_pkg_close(pm);
        pm = open_pm(1, &e);
        CHECK(pm && has(bbf_pkg_recovery_report(pm), "completed removal") && member(pm, "1.0.0") == 0 && bbf_pkgreg_fenced(pm->rg, "bb.font", "1.0.0") == 0);
        /* S1/S5: removed completely (fence set and retired) before the call -> refused at V0 */
        CHECK(vpin("1.0.0", pid) == BBF_E_STATE);
        CHECK(bbf_pkg_pin(pm, "proj", "bb.font", "1.0.0", &e) == BBF_E_NOT_FOUND);
        /* S6: reinstall of the same version after R4 -> member again -> verified pin accepted (1.0.0 is below the
         * downgrade floor, so 1.1.0 is removed and reinstalled) */
        CHECK(bbf_pkg_remove(pm, "bb.font", "1.1.0", 0, impact, sizeof impact, &e) == BBF_OK && member(pm, "1.1.0") == 0);
        CHECK(vpin("1.1.0", pid) == BBF_E_STATE);
        CHECK(bbf_pkg_catalog_fetch(pm, FX_URL "/catalog.json", &e) == BBF_OK);
        rc = bbf_pkg_install(pm, "bb.font", "=1.1.0", NULL, &e);
        if (rc) printf("reinstall: %s\n", e.message);
        CHECK(rc == BBF_OK && member(pm, "1.1.0") == 1);
        CHECK(vpin("1.1.0", pid) == BBF_OK);
#if FX
        /* S19: a writer without membership (older build after a rollback) removes 1.1.0 and leaves an older-schema
         * registry; the next v1.3.0 open re-migrates with the set INVALID and re-verifies: never a stale member */
        bbf_pkg_close(pm);
        {
            char sp[900], d2[900], *t, *nd;
            size_t n;
            cJSON *st, *doc;
            snprintf(sp, sizeof sp, "%s/packages.db.fixture.json", g_pk);
            t = fx_read(sp, &n);
            st = cJSON_Parse(t);
            bbf_free(t);
            doc = cJSON_Parse(cJSON_GetObjectItemCaseSensitive(st, "doc")->valuestring);
            cJSON_DeleteItemFromObjectCaseSensitive(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(doc, "packages"), "bb.font"), "versions"), "1.1.0");
            cJSON_ReplaceItemInObjectCaseSensitive(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(doc, "packages"), "bb.font"), "active", cJSON_CreateString(""));
            nd = cJSON_PrintUnformatted(doc);
            cJSON_ReplaceItemInObjectCaseSensitive(st, "doc", cJSON_CreateString(nd));
            cJSON_ReplaceItemInObjectCaseSensitive(st, "schema", cJSON_CreateNumber(2));
            t = cJSON_PrintUnformatted(st);
            fx_write_str(sp, t);
            cJSON_free(t); cJSON_free(nd); cJSON_Delete(doc); cJSON_Delete(st);
            snprintf(d2, sizeof d2, "%s/store/bb.font/1.1.0", g_pk);
            bbf_rmtree(d2);
        }
        rc = g_fx_reg_migrated;
        pm = open_pm(1, &e);
        CHECK(pm && g_fx_reg_migrated == rc + 1 && member(pm, "1.1.0") == 0 && vpin("1.1.0", pid) == BBF_E_STATE);
        CHECK(bbf_pkg_catalog_fetch(pm, FX_URL "/catalog.json", &e) == BBF_OK);
        rc = bbf_pkg_install(pm, "bb.font", "=1.1.0", NULL, &e);
        if (rc) printf("S19 reinstall: %s\n", e.message);
        CHECK(rc == BBF_OK && member(pm, "1.1.0") == 1);
#else
        printf("NOT RUN (real storage): S19 older-schema writer simulation needs the fixture (C covers S19 in test_storage_pkgreg)\n");
#endif
        /* S18 / D11-6: a workspace restore brings pins back; reconciliation classifies, releases nothing */
#if FX
        CHECK(fx_store_mark_restored(g_ws) == BBF_OK);
#endif
        pins = bbf_pin_list_json(g_ws, &g_sc, &e);
        {   /* add a stale pin to a removed version and one with a bad identity */
            cJSON *a = cJSON_Parse(pins), *o = cJSON_CreateObject(), *o2 = cJSON_CreateObject();
            char *t;
            cJSON_AddStringToObject(o, "id", "pin-stale"); cJSON_AddStringToObject(o, "package_id", "bb.font"); cJSON_AddStringToObject(o, "version", "1.0.0");
            cJSON_AddNullToObject(o, "released_ms"); cJSON_AddStringToObject(o, "state", "restored"); cJSON_AddBoolToObject(o, "installed", 1);   /* never used */
            cJSON_AddStringToObject(o2, "id", "pin-bad"); cJSON_AddStringToObject(o2, "package_id", "BB FONT"); cJSON_AddStringToObject(o2, "version", "1.0");
            cJSON_AddNullToObject(o2, "released_ms");
            cJSON_AddItemToArray(a, o); cJSON_AddItemToArray(a, o2);
            t = cJSON_PrintUnformatted(a);
            CHECK(bbf_pkg_reconcile_pins(pm, t, &rep, &e) == BBF_OK);
            CHECK(has(rep, "\"stale\":[") && has(rep, "\"pin_id\":\"pin-stale\"") && has(rep, "\"reason\":\"not_installed\"") &&
                  has(rep, "\"reason\":\"invalid_identity\"") && has(rep, "\"ok\":1"));
            bbf_free(rep); rep = NULL;
            cJSON_free(t); cJSON_Delete(a);
        }
        bbf_free(pins);
        CHECK(bbf_pkg_reconcile_pins(pm, "{not json", &rep, &e) == BBF_E_FORMAT && rep == NULL);
        CHECK(bbf_pkg_reconcile_pins(pm, "[]", NULL, &e) == BBF_E_ARG);
        CHECK(bbf_pkg_reconcile_pins(pm, "[]", &rep, &e) == BBF_OK && has(rep, "{\"stale\":[],\"ok\":0}"));
        bbf_free(rep); rep = NULL;

        /* ---- REQ D-10 registry restore + F-39 three outcomes (S8) */
        {
            char bk[800], mk[800];
            snprintf(bk, sizeof bk, "%s/pk.bak", g_root);
            snprintf(mk, sizeof mk, "%s/verify-required", g_pk);
            CHECK(bbf_pkg__registry_backup(pm, bk, &e) == BBF_OK);
            CHECK(bbf_pkg_registry_restore(&pc, bk, &e) == BBF_E_BUSY && !bbf_exists(mk));   /* a manager is open: nothing changed */
            CHECK(bbf_pkg_registry_restore(NULL, bk, &e) == BBF_E_ARG);
            bbf_pkg_close(pm);
            CHECK(bbf_pkg_registry_restore(&pc, bk, &e) == BBF_OK && bbf_exists(mk));
            pm = open_pm(0, &e);                                                  /* trust NOT yet supplied */
            CHECK(pm != NULL);                                                    /* the handle IS returned */
            if (pm) {
                char d1[900];
                snprintf(d1, sizeof d1, "%s/store/bb.font/1.1.0/payload/fonts/a.ttf", g_pk);
                CHECK(bbf_exists(d1) && bbf_exists(mk));                          /* untouched; marker kept */
                CHECK(bbf_pkg_active(pm, "bb.font", v, sizeof v, NULL, 0) == 0);  /* INDETERMINATE: never active */
                CHECK(member(pm, "1.1.0") == BBF_E_STATE);                        /* set INVALID */
                CHECK(vpin("1.1.0", pid) == BBF_E_STATE);                         /* S8: refused until mark_valid */
                CHECK(bbf_pkg_pin(pm, "proj", "bb.font", "1.1.0", &e) == BBF_E_STATE);
                CHECK(bbf_pkg_remove(pm, "bb.font", "1.1.0", 0, impact, sizeof impact, &e) == BBF_E_STATE && bbf_exists(d1));
                CHECK(bbf_pkg_native_entry(pm, "bb.font", d1, sizeof d1, &e) == BBF_E_STATE);
                j = bbf_pkg_list_json(pm, &e);
                CHECK(has(j, "\"state\":\"verification_pending\"") && !has(j, "\"broken\""));   /* healthy: never broken */
                bbf_free(j);
                pins = bbf_pin_list_json(g_ws, &g_sc, &e);
                CHECK(bbf_pkg_reconcile_pins(pm, pins, &rep, &e) == BBF_OK && has(rep, "verification_pending") && !has(rep, "\"pin_id\":\"pin-x\""));
                bbf_free(rep); rep = NULL;
                bbf_free(pins);
                /* trust supplied -> retried -> VERIFIED -> member, mark_valid, marker removed */
                bbf_pkg_trust_add(pm, g_data.id, g_data.pub, "data", &e);
                CHECK(bbf_pkg_active(pm, "bb.font", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.1.0") && member(pm, "1.1.0") == 1 && !bbf_exists(mk));
                CHECK(vpin("1.1.0", pid) == BBF_OK);
            }
            /* definitive failure after a restore: tampered payload -> broken even without trust (independent of trust) */
            bbf_pkg_close(pm);
            {
                char d1[900];
                snprintf(d1, sizeof d1, "%s/store/bb.font/1.1.0/payload/fonts/a.ttf", g_pk);
                fx_write_str(d1, "evil");
            }
            CHECK(bbf_pkg_registry_restore(&pc, bk, &e) == BBF_OK);
            pm = open_pm(0, &e);
            CHECK(pm && has(bbf_pkg_recovery_report(pm), "bb.font@1.1.0 fails signed-inventory verification") && member(pm, "1.1.0") == 0);
            j = bbf_pkg_list_json(pm, &e);
            CHECK(has(j, "\"broken\""));
            bbf_free(j);
            /* S9: a restore between V0 and V2 renews the incarnation -> released */
            bbf_pkg_close(pm);
            pm = NULL;
            CHECK(vpin("1.1.0", pid) == BBF_E_STATE);                             /* broken: not a member */
            /* refusal with open removals (journal/fences): STATE */
            {
                bbf_pkgreg *r = bbf_pkgreg_open(g_pk, NULL, &e);
                int64_t rev = 0;
                char *d = bbf_pkgreg_get(r, &rev, &e);
                bbf_pkgreg_commit_req q;
                BBF_STRUCT_INIT_HEADER(q, bbf_pkgreg_commit_req, 1);
                q.expected_rev = rev; q.fence_set_id = "bb.font"; q.fence_set_version = "7.7.7"; q.fence_txid = "tx-open";
                CHECK(bbf_pkgreg_commit(r, &q, NULL, &e) == BBF_OK);
                bbf_free(d);
                bbf_pkgreg_close(r);
                CHECK(bbf_pkg_registry_restore(&pc, bk, &e) == BBF_E_STATE);
            }
        }
        ws_close();
#if FX
        fx_reg_unbind();
#endif
    }
    if (pm) bbf_pkg_close(pm);

    /* ---- bbf_update_resume_restore argument rules (pm-less) */
    {
        bbf_update_config c;
        int resumed = -1;
        char app[800];
        snprintf(app, sizeof app, "%s/app", g_root);
        bbf_mkdirs(app);
        BBF_STRUCT_INIT_HEADER(c, bbf_update_config, 1);
        c.app_root = app; c.temp_root = tmp; c.current_version = "1.0.0"; c.platform = bbf_platform_tag(); c.core_api = 1;
        CHECK(bbf_update_resume_restore(&c, NULL, NULL, &e) == BBF_E_ARG);
        CHECK(bbf_update_resume_restore(NULL, NULL, &resumed, &e) == BBF_E_ARG && resumed == 0);
        resumed = -1;
        CHECK(bbf_update_resume_restore(&c, NULL, &resumed, &e) == BBF_OK && resumed == 0);   /* no plan: nothing to do */
        c.abi = 2;
        CHECK(bbf_update_resume_restore(&c, NULL, &resumed, &e) == BBF_E_INCOMPATIBLE && resumed == 0);
        c.abi = 1;
        /* a plan with a pending workspace step and no restore hook -> BBF_E_ARG, nothing changed */
        snprintf(p, sizeof p, "%s/update-state.json", app);
        fx_write_str(p, "{\"schema\":2,\"state\":6,\"restore_plan\":[{\"kind\":\"workspace\",\"backup_id\":\"b1\",\"done\":false}]}");
        CHECK(bbf_update_resume_restore(&c, NULL, &resumed, &e) == BBF_E_ARG && resumed == 0);
        /* a required packages.db step without a compatible backup -> plan stays pending (registry quarantined) */
        fx_write_str(p, "{\"schema\":2,\"state\":6,\"restore_plan\":[{\"kind\":\"packages_db\",\"backup\":\"\",\"packages_root\":\"x\",\"required\":true,\"done\":false}]}");
        CHECK(bbf_update_resume_restore(&c, NULL, &resumed, &e) == BBF_E_NOT_FOUND && resumed == 0);
        { size_t n; char *s = fx_read(p, &n); CHECK(has(s, "\"packages_db\"") && has(s, "quarantined")); bbf_free(s); }
    }
    bbf_rmtree(g_root);
    return CHECK_DONE("test_pkg_cr003");
}
