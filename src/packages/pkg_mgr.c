/* Package manager lifecycle and queries. Owner: D-PACKAGES.
 * Provenance: PR #9 spikes/unified_foundation/src/core/bbf_pkg.c bbf_pkg_open/close/active/list_json/provider/pin
 * @ e078bf7, adapted to the contract v1.0.0 signatures (config struct, err out-params) and the JSON registry seam. */
#include "pkg_internal.h"
#include "bbf/bbf_file.h"
#include "bbf_update_internal.h"
#if PKG_BACKEND_PKGREG
#include "bbf/bbf_pkgreg.h"
#endif
#include <stdio.h>
#include <string.h>

/* F-02/F-09/F-14 (contract v1.1.0): every local-only path goes through A's bbf_path_is_local (UNC, device and
 * NT-namespace forms, mapped/SUBST/remote drives, links/junctions resolving to shares, unsupported reparse tags incl.
 * cloud placeholders -> BBF_E_FORBIDDEN). D has no lexical copy of that policy any more. */
int pkg_path_local(const char *path, const char *what, bbf_error *err) {
    bbf_error e2;
    int rc;
    if (!path || !*path) return bbf_err(err, BBF_E_ARG, "pkg", "%s: empty path", what);
    rc = bbf_path_is_local(path, &e2);
    if (rc == BBF_OK) return BBF_OK;
    return bbf_err(err, rc, "pkg", "%s is not a local path (%s)", what, e2.message);
}

int pkg_new_txid(char out[40]) {
    uint8_t r[12];
    int rc = bbf_random_bytes(r, sizeof r);
    if (rc != BBF_OK) {   /* CSPRNG unavailable: still unique within the process, never security-relevant */
        static unsigned seq;
        snprintf(out, 40, "tx-%lld-%u", (long long)bbf_unix_ms(), ++seq);
        return BBF_OK;
    }
    memcpy(out, "tx-", 3);
    bbf_hex_encode(r, sizeof r, out + 3);
    out[3 + 24] = 0;
    return BBF_OK;
}

int pkg_free_bytes(bbf_pkgmgr *pm, const char *path, uint64_t *out) {
    if (pm->test_free_bytes >= 0) { *out = (uint64_t)pm->test_free_bytes; return BBF_OK; }
    return bbf_disk_free_bytes(path, out);
}

int pkg_cancelled(const bbf_progress *pr) { return pr && pr->cancel && *pr->cancel; }
void pkg_progress(const bbf_progress *pr, double f, const char *stage) { if (pr && pr->report) pr->report(pr->user, f, stage); }

#ifdef BBF_PKG_TEST_TRUST
int bbf_pkg__test_after_fence(bbf_pkgmgr *pm, void (*fn)(void *user, const char *id, const char *ver), void *user) {
    if (!pkg_handle_live(pm)) return BBF_E_ARG;
    pm->test_after_fence = fn;
    pm->test_user = user;
    return BBF_OK;
}
int bbf_pkg__test_fail_delete(bbf_pkgmgr *pm, int times) {
    if (!pkg_handle_live(pm)) return BBF_E_ARG;
    pm->test_fail_delete = times;
    return BBF_OK;
}
/* test-trust library only: loopback fixture transport (production uses bbf_net exclusively, pkg_net.c) */
int bbf_pkg__set_transport(bbf_pkgmgr *pm, const bbf_transport *t) {
    if (!pkg_handle_live(pm)) return BBF_E_ARG;
    if (t && (t->abi != 1 || t->size < (uint32_t)sizeof(bbf_transport) || !t->get_small || !t->download)) return BBF_E_INCOMPATIBLE;
    pm->transport = t;
    return BBF_OK;
}
#endif

int bbf_pkg__set_refs(bbf_pkgmgr *pm, const pkg_refs *refs) {
    if (!pkg_handle_live(pm)) return BBF_E_ARG;
    if (refs && !refs->referenced) return BBF_E_ARG;
    if (refs) pm->refs = *refs; else memset(&pm->refs, 0, sizeof pm->refs);
    return BBF_OK;
}

/* Live-handle registry: entry points reached through foreign adapters (trust gate, host) refuse a pointer that is not
 * an open manager (closed, foreign or fake) instead of dereferencing it. Managers are opened/closed on the owner
 * thread (bbf_pkg.h), so the table needs no lock. */
#define PKG_LIVE_MAX 64
static bbf_pkgmgr *g_live[PKG_LIVE_MAX];
static int live_add(bbf_pkgmgr *pm) { int i; for (i = 0; i < PKG_LIVE_MAX; i++) if (!g_live[i]) { g_live[i] = pm; return 1; } return 0; }
void pkg_live_del(bbf_pkgmgr *pm) { int i; for (i = 0; i < PKG_LIVE_MAX; i++) if (g_live[i] == pm) g_live[i] = NULL; }
int pkg_live_on_root(const char *root) { int i; for (i = 0; i < PKG_LIVE_MAX; i++) if (g_live[i] && root && !strcmp(g_live[i]->root, root)) return 1; return 0; }
int pkg_live_any(void) { int i; for (i = 0; i < PKG_LIVE_MAX; i++) if (g_live[i]) return 1; return 0; }
int pkg_handle_live(const bbf_pkgmgr *pm) { int i; if (!pm) return 0; for (i = 0; i < PKG_LIVE_MAX; i++) if (g_live[i] == pm) return 1; return 0; }

bbf_pkgmgr *bbf_pkg_open(const bbf_pkg_config *cfg, bbf_error *err) {
    bbf_pkgmgr *pm;
    int diverged = 0, rc;
    if (!cfg) { bbf_err(err, BBF_E_ARG, "pkg", "NULL config"); return NULL; }
    if (cfg->abi != 1 || cfg->size < (uint32_t)sizeof(bbf_pkg_config)) { bbf_err(err, BBF_E_INCOMPATIBLE, "pkg", "config abi/size"); return NULL; }
    if (!cfg->packages_root || !cfg->temp_root || !*cfg->packages_root || !*cfg->temp_root || !cfg->platform || !cfg->core_api) { bbf_err(err, BBF_E_ARG, "pkg", "config incomplete"); return NULL; }
    if (pkg_path_local(cfg->packages_root, "packages_root", err) != BBF_OK || pkg_path_local(cfg->temp_root, "temp_root", err) != BBF_OK)
        return NULL;
    if (strlen(cfg->packages_root) > 700 || strlen(cfg->temp_root) > 700 || strlen(cfg->platform) >= 32) {
        bbf_err(err, BBF_E_ARG, "pkg", "root path too long");
        return NULL;
    }
    /* PH03 A03 R4/R6: refuse a blocking registry (foreign/newer/corrupt/incomplete/unknown, orphan companions, an
     * unfinished set-aside) BEFORE anything is created, locked or opened through SQLite: it stays byte-identical */
    if (bbf_exists(cfg->packages_root) && pkg_diag_open_gate(cfg->packages_root, err)) {
        if (err && err->code != BBF_E_BUSY) pkg_diag_annotate(cfg->packages_root, err);
        return NULL;
    }
    pkg_owner_init();
    pm = (bbf_pkgmgr *)bbf_alloc(sizeof *pm);
    if (!pm) { bbf_err(err, BBF_E_INTERNAL, "pkg", "out of memory"); return NULL; }
    memset(pm, 0, sizeof *pm);
    pm->test_free_bytes = -1;
    pm->core_api = cfg->core_api;
    bbf_strlcpy(pm->platform, cfg->platform, sizeof pm->platform);
    bbf_strlcpy(pm->root, cfg->packages_root, sizeof pm->root);
    bbf_strlcpy(pm->temp, cfg->temp_root, sizeof pm->temp);
    bbf_path_join(pm->store, sizeof pm->store, pm->root, "store");
    bbf_path_join(pm->staging, sizeof pm->staging, pm->root, ".staging");
    bbf_path_join(pm->cache, sizeof pm->cache, pm->root, "cache");
    bbf_path_join(pm->dl, sizeof pm->dl, pm->temp, "pkg-dl");
    bbf_path_join(pm->reg_path, sizeof pm->reg_path, pm->root, "registry.json");
    bbf_path_join(pm->journal_path, sizeof pm->journal_path, pm->root, "journal.json");
    if (bbf_mkdirs(pm->root) != BBF_OK || bbf_mkdirs(pm->store) != BBF_OK || bbf_mkdirs(pm->cache) != BBF_OK ||
        bbf_mkdirs(pm->dl) != BBF_OK) {
        bbf_err(err, BBF_E_IO, "pkg", "cannot create package roots");
        bbf_free(pm);
        return NULL;
    }
    {   /* CR-D1: shared registry lock for the handle's lifetime. An exclusive holder (a registry set-aside or restore,
         * in this or another process) makes the open fail BUSY instead of racing it; nothing is touched. */
        char lp[PKG_PATH_MAX];
        bbf_error le;
        bbf_err_clear(&le);
        bbf_path_join(lp, sizeof lp, pm->root, PKG_ROOT_LOCK_NAME);
        if (bbf_file_lock_acquire(lp, 1, &pm->root_lock, &le) != BBF_OK) {
            bbf_err(err, le.code == BBF_E_BUSY ? BBF_E_BUSY : le.code, "pkg", "package registry is held exclusively (a recovery or restore is in progress): %s", le.message);
            bbf_free(pm);
            return NULL;
        }
        /* authoritative re-check under the shared lock (a set-aside holds it exclusively, so none can run now) */
        if (pkg_diag_open_gate(pm->root, err)) {
            pkg_diag_annotate(pm->root, err);
            bbf_file_unlock(pm->root_lock);
            bbf_free(pm);
            return NULL;
        }
    }
    pkg_trust_init_production(&pm->trust);
    if (pkg_reg_load(pm, err) != BBF_OK) {
        /* N-13: name which artifact refused and why (read-only; nothing is reset, migrated or deleted here) */
        if (err && err->code != BBF_E_BUSY) pkg_diag_annotate(pm->root, err);
        pkg_reg_close(pm);
        bbf_file_unlock(pm->root_lock); bbf_free(pm);
        return NULL;
    }
#if PKG_BACKEND_PKGREG
    {   /* D11-8: remember what was migrated; a later change of registry.json means an older build ran after migration */
        char h[65];
        uint64_t n = 0;
        const cJSON *rec = cJSON_GetObjectItemCaseSensitive(pm->reg, "legacy_import_sha256");
        int have = bbf_exists(pm->reg_path) && bbf_sha256_file(pm->reg_path, h, &n) == BBF_OK;
        const cJSON *rf = cJSON_GetObjectItemCaseSensitive(pm->reg, "registry_format");
        if (pm->legacy_imported_now || !rf || (cJSON_IsNumber(rf) && (int)rf->valuedouble < PKG_REGISTRY_FORMAT)) {
            cJSON_DeleteItemFromObjectCaseSensitive(pm->reg, "registry_format");
            cJSON_AddNumberToObject(pm->reg, "registry_format", PKG_REGISTRY_FORMAT);
            cJSON_DeleteItemFromObjectCaseSensitive(pm->reg, "legacy_import_sha256");
            cJSON_AddStringToObject(pm->reg, "legacy_import_sha256", have ? h : "");
            pkg_reg_save(pm, NULL);
        } else if (cJSON_IsString(rec) && have && strcmp(rec->valuestring, h) &&
                   strcmp(h, cJSON_IsString(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(pm->reg, "legacy_divergence"), "registry_json_sha256"))
                                 ? cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(pm->reg, "legacy_divergence"), "registry_json_sha256")->valuestring : "")) {
            /* a NEW divergence (not the one already recorded): record it once and reset + re-populate membership */
            cJSON *d = cJSON_CreateObject();
            cJSON_AddStringToObject(d, "registry_json_sha256", h);
            cJSON_AddNumberToObject(d, "detected_ms", (double)bbf_unix_ms());
            cJSON_DeleteItemFromObjectCaseSensitive(pm->reg, "legacy_divergence");
            cJSON_AddItemToObject(pm->reg, "legacy_divergence", d);
            pkg_reg_save(pm, NULL);
            pkg_report(pm, "registry.json changed after the packages.db migration (a pre-DEC-011 build ran): NOT imported; "
                           "packages it installed are not registered and are verified/marked on use");
            diverged = 1;   /* D11-8 (v1.3.0): reset + re-populate + mark_valid */
        }
    }
#endif
    {   /* signed revocations seen earlier stay in force across restarts */
        const cJSON *r;
        cJSON_ArrayForEach(r, cJSON_GetObjectItemCaseSensitive(pm->reg, "revoked_keys"))
            if (cJSON_IsString(r)) pkg_trust_revoke(&pm->trust, r->valuestring);
    }
    pkg_recover(pm);
    /* CR3-02 / D11-7 / adoption: signed-inventory verification that decides membership. A failure to RECORD outcomes
     * fails the open (marker kept); INDETERMINATE outcomes do not: the handle is returned so trust can be supplied. */
    if ((rc = pkg_membership_pass(pm, diverged, err)) != BBF_OK) {
        pkg_reg_close(pm);
        cJSON_Delete(pm->indet);
        bbf_file_unlock(pm->root_lock); bbf_free(pm);
        return NULL;
    }
#ifdef BBF_PKG_TEST_TRUST
    pkg_report(pm, "TEST TRUST LIBRARY (fixture keys only; never a production build)");
#endif
    if (!live_add(pm)) { pkg_reg_close(pm); cJSON_Delete(pm->indet); bbf_file_unlock(pm->root_lock); bbf_free(pm); bbf_err(err, BBF_E_BUSY, "pkg", "too many open package managers"); return NULL; }
    return pm;
}

void bbf_pkg_close(bbf_pkgmgr *pm) {
    if (!pkg_handle_live(pm)) return;
    if (pkg_owner_close(pm) != BBF_OK) return;   /* N-12: waits for the current owner, retires the handle, wakes waiters;
                                                    * refused re-entrant or already retired by a concurrent close */
    pkg_lease_drop_all(pm);   /* PH03 A03 R2 */
    pkg_leases_drop_all(pm);  /* 1.5.0: runtime/asset leases are detached (their handles stay until released) */
    pkg_reg_close(pm);
    cJSON_Delete(pm->catalog);
    cJSON_Delete(pm->indet);
    bbf_file_unlock(pm->root_lock);   /* after the storage handle released its own shared lock */
    bbf_free(pm);
}

const char *bbf_pkg_recovery_report(bbf_pkgmgr *pm) { return pm ? pm->report : ""; }

void pkg_u_set_loaded_query(bbf_pkgmgr *pm, int (*is_loaded)(void *user, const char *id), void *user) {
    if (!pkg_handle_live(pm)) return;
    pkg_lease_drop_all(pm);   /* PH03 A03: a new host relationship never inherits reservations */
    pm->is_loaded = is_loaded;
    pm->loaded_user = user;
}

int pkg_u_active(bbf_pkgmgr *pm, const char *id, char *version, size_t vcap, char *dir, size_t dcap) {
    const char *a;
    cJSON *v, *st;
    if (version && vcap) version[0] = 0;
    if (dir && dcap) dir[0] = 0;
    if (!pkg_handle_live(pm) || !id || !(a = pkg_reg_active(pm, id))) return 0;
    if (pkg_is_indet(pm, id, a)) return 0;   /* CR3-02: INDETERMINATE is never active */
    v = pkg_reg_ver(pm, id, a);
    st = v ? cJSON_GetObjectItemCaseSensitive(v, "state") : NULL;
    if (!cJSON_IsString(st) || strcmp(st->valuestring, "installed")) return 0;
    if (version && vcap) bbf_strlcpy(version, a, vcap);
    if (dir && dcap) {
        char d[PKG_PATH_MAX];
        pkg_store_dir(pm, id, a, d, sizeof d);
        if (bbf_path_join(dir, dcap, d, "payload") != BBF_OK) return 0;
    }
    return 1;
}

char *pkg_u_list_json(bbf_pkgmgr *pm, bbf_error *err) {
    cJSON *out, *arr, *pk, *p;
    char *s;
    if (!pkg_handle_live(pm)) { bbf_err(err, BBF_E_ARG, "pkg", "NULL handle"); return NULL; }
    out = cJSON_CreateObject();
    cJSON_AddStringToObject(out, "trust_mode", pkg_trust_is_test_build() ? "test-fixture" : "production");
    cJSON_AddNumberToObject(out, "trusted_keys", pm->trust.nkeys);
    cJSON_AddStringToObject(out, "registry_backend", pkg_reg_backend_name());
    cJSON_AddNumberToObject(out, "registry_format", PKG_REGISTRY_FORMAT);
    cJSON_AddBoolToObject(out, "membership", PKG_MEMBERSHIP);
    cJSON_AddBoolToObject(out, "storage_bound", pm->storage_bound);
    cJSON_AddNumberToObject(out, "verification_pending", pm->indet ? cJSON_GetArraySize(pm->indet) : 0);
    {
        char *f = pkg_reg_fences_json(pm, NULL);
        cJSON *fj = f ? cJSON_Parse(f) : NULL;
        bbf_free(f);
        cJSON_AddItemToObject(out, "fences", cJSON_IsArray(fj) ? fj : (cJSON_Delete(fj), cJSON_CreateArray()));
    }
    arr = cJSON_AddArrayToObject(out, "packages");
    pk = cJSON_GetObjectItemCaseSensitive(pm->reg, "packages");
    cJSON_ArrayForEach(p, pk) {
        const char *act = pkg_reg_active(pm, p->string);
        cJSON *vs = cJSON_GetObjectItemCaseSensitive(p, "versions"), *v;
        cJSON_ArrayForEach(v, vs) {
            cJSON *o = cJSON_Duplicate(v, 1);
            char who[256];
            cJSON_AddStringToObject(o, "id", p->string);
            cJSON_AddStringToObject(o, "version", v->string);
            if (pkg_is_indet(pm, p->string, v->string)) cJSON_ReplaceItemInObjectCaseSensitive(o, "state", cJSON_CreateString("verification_pending"));
            cJSON_AddBoolToObject(o, "active", act && bbf_version_identical(act, v->string) && !pkg_is_indet(pm, p->string, v->string));
            /* installed != loaded: loaded status comes from the host query, never from installation */
            cJSON_AddBoolToObject(o, "loaded", pm->is_loaded && pm->is_loaded(pm->loaded_user, p->string) && act && !strcmp(act, v->string));
            cJSON_AddNumberToObject(o, "pins", pkg_reg_pinned(pm, p->string, v->string, who, sizeof who));
            cJSON_AddItemToArray(arr, o);
        }
    }
    s = cJSON_PrintUnformatted(out);
    cJSON_Delete(out);
    if (!s) { bbf_err(err, BBF_E_INTERNAL, "pkg", "serialisation failed"); return NULL; }
    { char *r = bbf_strdup(s); cJSON_free(s); return r; }
}

int pkg_u_provider(bbf_pkgmgr *pm, const char *cap_id, char *package_id, size_t cap) {
    cJSON *pk, *p;
    if (package_id && cap) package_id[0] = 0;
    if (!pkg_handle_live(pm) || !cap_id) return BBF_E_ARG;
    pk = cJSON_GetObjectItemCaseSensitive(pm->reg, "packages");
    cJSON_ArrayForEach(p, pk) {
        const char *act = pkg_reg_active(pm, p->string);
        cJSON *v = act ? pkg_reg_ver(pm, p->string, act) : NULL, *caps, *c, *st;
        if (!v || pkg_is_indet(pm, p->string, act)) continue;
        st = cJSON_GetObjectItemCaseSensitive(v, "state");
        if (!cJSON_IsString(st) || strcmp(st->valuestring, "installed")) continue;
        caps = cJSON_GetObjectItemCaseSensitive(v, "capabilities");
        cJSON_ArrayForEach(c, caps) if (cJSON_IsString(c) && !strcmp(c->valuestring, cap_id)) {
            if (package_id && cap) bbf_strlcpy(package_id, p->string, cap);
            return BBF_OK;
        }
    }
    return BBF_E_UNAVAILABLE;
}

/* Exact-version pin. Interim registry-local pins until C's package_pin API (C PR #15, CR-C-01) is a published
 * contract (REQ D-03); the semantics already match C's: exact version only, a pinned version is never removed. */
int pkg_u_pin(bbf_pkgmgr *pm, const char *project_id, const char *id, const char *version, bbf_error *err) {
    cJSON *pins, *o;
    if (!pkg_handle_live(pm)) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
    if (!project_id || !*project_id || strlen(project_id) > 128 || !pkg_id_valid(id) || !bbf_version_package_valid(version))
        return bbf_err(err, BBF_E_ARG, "pkg", "pin needs project id, package id and an exact canonical version");
    if (!pkg_reg_ver(pm, id, version)) return bbf_err(err, BBF_E_NOT_FOUND, "pkg", "%s@%s is not installed", id, version);
    {   /* CR-003: a pin names an INSTALLED version: never INDETERMINATE, broken or fenced, and (membership builds) a member of
         * a VALID set in a FRESH read; the pin itself is committed into the same packages.db with CAS on the revision
         * read here, so no fence/membership event can slip in between check and commit (a same-database V0..V2). */
        int rc, mem;
        const cJSON *st = cJSON_GetObjectItemCaseSensitive(pkg_reg_ver(pm, id, version), "state");
        if ((rc = pkg_indet_gate(pm, id, version, err)) != BBF_OK) return rc == BBF_E_VERIFY ? bbf_err(err, BBF_E_STATE, "pkg", "%s@%s is broken: not pinnable", id, version) : rc;
        st = cJSON_GetObjectItemCaseSensitive(pkg_reg_ver(pm, id, version), "state");
        if (!cJSON_IsString(st) || strcmp(st->valuestring, "installed")) return bbf_err(err, BBF_E_STATE, "pkg", "%s@%s is not installed (%s): not pinnable", id, version, cJSON_IsString(st) ? st->valuestring : "?");
        if (pkg_reg_fenced(pm, id, version) != 0) return bbf_err(err, BBF_E_STATE, "pkg", "%s@%s is being removed: not pinnable", id, version);
#if PKG_MEMBERSHIP
        mem = bbf_pkgreg_installed(pm->rg, id, version);
        if (mem != 1) return bbf_err(err, BBF_E_STATE, "pkg", "%s@%s is not an installed member of a valid registry set (%d): not pinnable", id, version, mem);
#else
        (void)mem;
#endif
    }
    if (pkg_reg_pinned(pm, id, version, NULL, 0)) {
        const cJSON *p;
        cJSON_ArrayForEach(p, cJSON_GetObjectItemCaseSensitive(pm->reg, "pins")) {
            const cJSON *pp = cJSON_GetObjectItemCaseSensitive(p, "project"), *pi = cJSON_GetObjectItemCaseSensitive(p, "id"),
                        *pv = cJSON_GetObjectItemCaseSensitive(p, "version");
            if (cJSON_IsString(pp) && !strcmp(pp->valuestring, project_id) && !strcmp(pi->valuestring, id) && bbf_version_identical(pv->valuestring, version))
                return BBF_OK;   /* idempotent */
        }
    }
    pins = cJSON_GetObjectItemCaseSensitive(pm->reg, "pins");
    o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "project", project_id);
    cJSON_AddStringToObject(o, "id", id);
    cJSON_AddStringToObject(o, "version", version);
    cJSON_AddItemToArray(pins, o);
    return pkg_reg_save(pm, err);
}

/* the update manager verifies with the same (production: empty) trust store as packages */
const pkg_trust *pkg_mgr_trust(bbf_pkgmgr *pm) { return pm ? &pm->trust : NULL; }

/* ------------------------------------------------------------------ D11-7 packages.db backup / restore */
int bbf_pkg__registry_backup(bbf_pkgmgr *pm, const char *dest_path, bbf_error *err) {
    if (!pkg_handle_live(pm) || !dest_path) return bbf_err(err, BBF_E_ARG, "pkg", "bad arguments");
#if PKG_BACKEND_PKGREG
    return bbf_pkgreg_backup(pm->rg, dest_path, err);
#else
    return bbf_err(err, BBF_E_UNSUPPORTED, "pkg", "registry backup needs packages.db (DEC-011 storage implementation not in this build)");
#endif
}

