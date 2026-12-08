/* Dependency closure: shared resolution, deduplication, cycle / missing / incompatible / conflict / downgrade
 * detection, incremental size. Owner: D-PACKAGES.
 * Provenance: PR #9 spikes/unified_foundation/src/core/bbf_pkg.c resolve/plan_has/cat_best/bbf_pkg_plan @ e078bf7
 * (depth-first, dependencies first, installed versions reused). Phase 02 changes: explicit visiting stack (cycle
 * error names the chain), a dependency already chosen in this plan must satisfy every later constraint (otherwise a
 * conflict, never a second copy), downgrade floor, strict SemVer on every version considered, incremental download
 * size excludes reused installed versions and valid cached archives. */
#include "pkg_internal.h"
#include <stdio.h>
#include <string.h>

static int entry_platform_ok(const bbf_pkgmgr *pm, const cJSON *e) {
    const cJSON *pl = cJSON_GetObjectItemCaseSensitive(e, "platforms"), *q;
    int native = bbf_pkg_class_of(cJSON_GetObjectItemCaseSensitive(e, "kind")->valuestring) == BBF_PKG_NATIVE;
    cJSON_ArrayForEach(q, pl) if (cJSON_IsString(q) && (!strcmp(q->valuestring, pm->platform) || (!native && !strcmp(q->valuestring, "any")))) return 1;
    return 0;
}
static int entry_api_ok(const bbf_pkgmgr *pm, const cJSON *e) {
    const cJSON *mn = cJSON_GetObjectItemCaseSensitive(e, "core_api_min"), *mx = cJSON_GetObjectItemCaseSensitive(e, "core_api_max");
    if (cJSON_IsNumber(mn) && (double)pm->core_api < mn->valuedouble) return 0;
    if (cJSON_IsNumber(mx) && (double)pm->core_api > mx->valuedouble) return 0;
    return 1;
}

const cJSON *pkg_catalog_best(bbf_pkgmgr *pm, const char *id, const char *constraint) {
    const cJSON *e, *best = NULL;
    if (!pm->catalog) return NULL;
    cJSON_ArrayForEach(e, cJSON_GetObjectItemCaseSensitive(pm->catalog, "packages")) {
        const char *eid = cJSON_GetObjectItemCaseSensitive(e, "id")->valuestring, *ev = cJSON_GetObjectItemCaseSensitive(e, "version")->valuestring;
        if (strcmp(eid, id) || !bbf_version_package_valid(ev) || !entry_platform_ok(pm, e) || !entry_api_ok(pm, e)) continue;
        if (constraint && *constraint && !bbf_version_satisfies(ev, constraint)) continue;
        if (!best || bbf_version_cmp(ev, cJSON_GetObjectItemCaseSensitive(best, "version")->valuestring) > 0) best = e;
    }
    return best;
}

static int catalog_has_id(bbf_pkgmgr *pm, const char *id) {
    const cJSON *e;
    if (!pm->catalog) return 0;
    cJSON_ArrayForEach(e, cJSON_GetObjectItemCaseSensitive(pm->catalog, "packages"))
        if (!strcmp(cJSON_GetObjectItemCaseSensitive(e, "id")->valuestring, id)) return 1;
    return 0;
}

static uint64_t jbytes(const cJSON *e, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(e, k);
    return cJSON_IsNumber(v) && v->valuedouble > 0 ? (uint64_t)v->valuedouble : 0;
}

typedef struct rstate { char stack[16][PKG_ID_MAX]; int depth; } rstate;

static int resolve_rec(bbf_pkgmgr *pm, const char *id, const char *constraint, pkg_plan *p, rstate *rs, int root, bbf_error *err) {
    int i, rc;
    const char *act;
    const cJSON *e, *deps, *d;
    pkg_plan_item *it;
    for (i = 0; i < rs->depth; i++) if (!strcmp(rs->stack[i], id)) {
        char chain[512] = "";
        int k;
        for (k = i; k < rs->depth; k++) { strncat(chain, rs->stack[k], sizeof chain - strlen(chain) - 1); strncat(chain, " -> ", sizeof chain - strlen(chain) - 1); }
        strncat(chain, id, sizeof chain - strlen(chain) - 1);
        return bbf_err(err, BBF_E_DEPENDENCY, "pkg", "dependency cycle: %s", chain);
    }
    for (i = 0; i < p->n; i++) if (!strcmp(p->items[i].id, id)) {     /* deduplicated: one version per id per closure */
        if (constraint && *constraint && !bbf_version_satisfies(p->items[i].version, constraint))
            return bbf_err(err, BBF_E_DEPENDENCY, "pkg", "conflicting requirements on %s: %s already chosen, \"%s\" required", id, p->items[i].version, constraint);
        return BBF_OK;
    }
    if (rs->depth >= 16) return bbf_err(err, BBF_E_DEPENDENCY, "pkg", "dependency chain deeper than 16 at %s", id);
    if (p->n >= (int)(sizeof p->items / sizeof p->items[0])) return bbf_err(err, BBF_E_DEPENDENCY, "pkg", "closure larger than 64 packages");
    act = pkg_reg_active(pm, id);
    if (act && !root && (!constraint || !*constraint || bbf_version_satisfies(act, constraint))) {
        /* shared dependency installed once: reuse the active installed version */
        it = &p->items[p->n++];
        memset(it, 0, sizeof *it);
        bbf_strlcpy(it->id, id, sizeof it->id);
        bbf_strlcpy(it->version, act, sizeof it->version);
        it->installed = 1;
        return BBF_OK;
    }
    e = pkg_catalog_best(pm, id, constraint);
    if (!e) {
        if (act && root && (!constraint || !*constraint || bbf_version_satisfies(act, constraint))) {
            it = &p->items[p->n++];
            memset(it, 0, sizeof *it);
            bbf_strlcpy(it->id, id, sizeof it->id);
            bbf_strlcpy(it->version, act, sizeof it->version);
            it->installed = 1;
            return BBF_OK;
        }
        if (catalog_has_id(pm, id))
            return bbf_err(err, BBF_E_INCOMPATIBLE, "pkg", "no version of %s satisfying \"%s\" supports %s / core API %u", id,
                           constraint && *constraint ? constraint : "*", pm->platform, pm->core_api);
        return bbf_err(err, root ? BBF_E_NOT_FOUND : BBF_E_DEPENDENCY, "pkg", "%s %s is not in the verified catalogue",
                       root ? "package" : "missing dependency", id);
    }
    {
        const char *ev = cJSON_GetObjectItemCaseSensitive(e, "version")->valuestring;
        cJSON *pk = pkg_reg_pkg(pm, id, 0), *fl = pk ? cJSON_GetObjectItemCaseSensitive(pk, "floor") : NULL;
        if (act && root && bbf_version_identical(ev, act)) {
            it = &p->items[p->n++];
            memset(it, 0, sizeof *it);
            bbf_strlcpy(it->id, id, sizeof it->id);
            bbf_strlcpy(it->version, act, sizeof it->version);
            it->installed = 1;
            return BBF_OK;
        }
        if (cJSON_IsString(fl) && fl->valuestring[0] && bbf_version_cmp(ev, fl->valuestring) < 0 && !pkg_reg_ver(pm, id, ev))
            return bbf_err(err, BBF_E_CONFLICT, "pkg", "%s@%s is a downgrade below %s (refused; use explicit rollback)", id, ev, fl->valuestring);
    }
    bbf_strlcpy(rs->stack[rs->depth++], id, PKG_ID_MAX);
    deps = cJSON_GetObjectItemCaseSensitive(e, "dependencies");
    cJSON_ArrayForEach(d, deps) {
        rc = resolve_rec(pm, cJSON_GetObjectItemCaseSensitive(d, "id")->valuestring, cJSON_GetObjectItemCaseSensitive(d, "version")->valuestring, p, rs, 0, err);
        if (rc != BBF_OK) return rc;
    }
    rs->depth--;
    for (i = 0; i < p->n; i++) if (!strcmp(p->items[i].id, id)) return bbf_err(err, BBF_E_DEPENDENCY, "pkg", "dependency cycle through %s", id);
    it = &p->items[p->n++];
    memset(it, 0, sizeof *it);
    bbf_strlcpy(it->id, id, sizeof it->id);
    bbf_strlcpy(it->version, cJSON_GetObjectItemCaseSensitive(e, "version")->valuestring, sizeof it->version);
    it->entry = e;
    it->installed = pkg_reg_ver(pm, id, it->version) != NULL;
    if (!it->installed) {
        const cJSON *as = cJSON_GetObjectItemCaseSensitive(e, "archive_sha256");
        char cached[PKG_PATH_MAX];
        it->disk = jbytes(e, "unpacked_bytes");
        it->download = jbytes(e, "archive_bytes");
        if (cJSON_IsString(as) && pkg_sha256_hex_valid(as->valuestring) && bbf_path_join(cached, sizeof cached, pm->dl, as->valuestring) == BBF_OK &&
            bbf_exists(cached)) it->download = 0;   /* already cached valid content is reused (re-verified on use) */
        p->download += it->download;
        p->disk += it->disk;
    }
    return BBF_OK;
}

int pkg_resolve(bbf_pkgmgr *pm, const char *id, const char *constraint, pkg_plan *p, bbf_error *err) {
    rstate rs;
    memset(p, 0, sizeof *p);
    memset(&rs, 0, sizeof rs);
    if (!pkg_id_valid(id)) return bbf_err(err, BBF_E_ARG, "pkg", "invalid package id");
    if (constraint && *constraint && !bbf_version_range_valid(constraint)) return bbf_err(err, BBF_E_ARG, "pkg", "constraint \"%s\" is not a valid range (bbf_version_range_valid)", constraint);
    if (!pm->catalog && !pkg_reg_active(pm, id)) return bbf_err(err, BBF_E_STATE, "pkg", "no verified catalogue loaded (fetch on explicit request, or load the cached copy)");
    return resolve_rec(pm, id, constraint, p, &rs, 1, err);
}

int bbf_pkg_plan(bbf_pkgmgr *pm, const char *id, const char *constraint, char **plan_json, bbf_error *err) {
    pkg_plan p;
    int rc, i;
    if (plan_json) *plan_json = NULL;
    if (!pkg_handle_live(pm)) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
    rc = pkg_resolve(pm, id, constraint, &p, err);
    if (rc == BBF_OK && plan_json) {
        cJSON *o = cJSON_CreateObject(), *a = cJSON_AddArrayToObject(o, "items");
        char *s;
        for (i = 0; i < p.n; i++) {
            cJSON *x = cJSON_CreateObject();
            cJSON_AddStringToObject(x, "id", p.items[i].id);
            cJSON_AddStringToObject(x, "version", p.items[i].version);
            cJSON_AddStringToObject(x, "action", p.items[i].installed ? "reuse" : "install");
            cJSON_AddNumberToObject(x, "download_bytes", (double)p.items[i].download);
            cJSON_AddNumberToObject(x, "disk_bytes", (double)p.items[i].disk);
            cJSON_AddItemToArray(a, x);
        }
        cJSON_AddNumberToObject(o, "download_bytes", (double)p.download);
        cJSON_AddNumberToObject(o, "disk_bytes", (double)p.disk);
        cJSON_AddBoolToObject(o, "catalogue_stale", pm->catalog_stale);
        s = cJSON_PrintUnformatted(o);
        cJSON_Delete(o);
        *plan_json = s ? bbf_strdup(s) : NULL;
        cJSON_free(s);
    }
    return rc;
}
