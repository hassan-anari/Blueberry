/* Signed package catalogue: explicit fetch, anti-replay, offline cache. Owner: D-PACKAGES.
 * Provenance: PR #9 spikes/unified_foundation/src/core/bbf_pkg.c load_catalog_bytes/bbf_pkg_catalog_fetch/
 * bbf_pkg_catalog_load_cached/cat_best/url_join @ e078bf7 (catalog.json + .sig, serial check, cached copy for offline
 * views). Phase 02 changes: schema 1 with strict entry validation, domain-separated signature by a key allowed to
 * sign "catalog", serial must strictly increase (equal serial only for byte-identical content), mandatory expiry
 * (freeze attack: an expired catalogue can be viewed offline but not installed from), signed key revocations,
 * network only through A's URL policy + an injected transport, never at open/startup.
 * Schema documentation: packaging/manifests/package-catalog.v1.md. */
#include "pkg_internal.h"
#include <stdio.h>
#include <string.h>

int pkg_url_join(const char *base, const char *rel, char *out, size_t cap) {
    size_t bl;
    if (!rel || !*rel || !out) return BBF_E_ARG;
    if (strstr(rel, "://")) { if (strlen(rel) >= cap) return BBF_E_ARG; bbf_strlcpy(out, rel, cap); return BBF_OK; }
    /* relative references must be plain safe relative paths: no traversal, query, fragment or backslash */
    if (strchr(rel, '\\') || strchr(rel, '?') || strchr(rel, '#') || strchr(rel, '%') || !bbf_path_component_safe(rel)) return BBF_E_UNSAFE;
    if (!base || !*base) return BBF_E_ARG;
    bl = strlen(base);
    if (bl + 1 + strlen(rel) + 1 > cap) return BBF_E_ARG;
    memcpy(out, base, bl);
    if (base[bl - 1] != '/' && base[bl - 1] != '\\') out[bl++] = strstr(base, "://") ? '/' : (base[0] && strchr(base, '\\') ? '\\' : '/');
    bbf_strlcpy(out + bl, rel, cap - bl);
    return BBF_OK;
}

static void url_dir(const char *url, char *out, size_t cap) {
    const char *s = strrchr(url, '/'), *b = strrchr(url, '\\');
    size_t n;
    if (b > s) s = b;
    n = s ? (size_t)(s - url) : 0;
    if (n >= cap) n = cap - 1;
    memcpy(out, url, n);
    out[n] = 0;
}

static int validate_catalog(const cJSON *c, bbf_error *err) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(c, "schema"), *pk, *e, *e2;
    if (!cJSON_IsNumber(v) || v->valuedouble != 1.0) return bbf_err(err, BBF_E_FORMAT, "pkg", "catalogue: unsupported schema");
    v = cJSON_GetObjectItemCaseSensitive(c, "serial");
    if (!cJSON_IsNumber(v) || v->valuedouble < 1 || v->valuedouble != (double)(int64_t)v->valuedouble) return bbf_err(err, BBF_E_FORMAT, "pkg", "catalogue: serial must be a positive integer");
    v = cJSON_GetObjectItemCaseSensitive(c, "expires_ms");
    if (!cJSON_IsNumber(v) || v->valuedouble <= 0) return bbf_err(err, BBF_E_FORMAT, "pkg", "catalogue: expires_ms required");
    v = cJSON_GetObjectItemCaseSensitive(c, "revoked_keys");
    if (v) { const cJSON *r; if (!cJSON_IsArray(v)) return bbf_err(err, BBF_E_FORMAT, "pkg", "catalogue: revoked_keys must be an array");
             cJSON_ArrayForEach(r, v) if (!cJSON_IsString(r) || !r->valuestring[0] || strlen(r->valuestring) >= 64) return bbf_err(err, BBF_E_FORMAT, "pkg", "catalogue: bad revoked key id"); }
    pk = cJSON_GetObjectItemCaseSensitive(c, "packages");
    if (!cJSON_IsArray(pk) || cJSON_GetArraySize(pk) > 4096) return bbf_err(err, BBF_E_FORMAT, "pkg", "catalogue: packages must be an array");
    cJSON_ArrayForEach(e, pk) {
        const cJSON *id = cJSON_GetObjectItemCaseSensitive(e, "id"), *ver = cJSON_GetObjectItemCaseSensitive(e, "version"),
                    *kind = cJSON_GetObjectItemCaseSensitive(e, "kind"), *mf = cJSON_GetObjectItemCaseSensitive(e, "manifest"),
                    *ms = cJSON_GetObjectItemCaseSensitive(e, "manifest_sha256"), *pl = cJSON_GetObjectItemCaseSensitive(e, "platforms"),
                    *deps = cJSON_GetObjectItemCaseSensitive(e, "dependencies"), *d;
        if (!cJSON_IsObject(e) || !cJSON_IsString(id) || !pkg_id_valid(id->valuestring) || !cJSON_IsString(ver) ||
            !bbf_version_package_valid(ver->valuestring) || !cJSON_IsString(kind) || bbf_pkg_class_of(kind->valuestring) == BBF_PKG_UNKNOWN ||
            !cJSON_IsString(mf) || !cJSON_IsString(ms) || !pkg_sha256_hex_valid(ms->valuestring) || !cJSON_IsArray(pl))
            return bbf_err(err, BBF_E_FORMAT, "pkg", "catalogue: invalid entry (id/version/kind/manifest/manifest_sha256/platforms)");
        if (deps) {
            if (!cJSON_IsArray(deps)) return bbf_err(err, BBF_E_FORMAT, "pkg", "catalogue: dependencies must be an array");
            cJSON_ArrayForEach(d, deps) {
                const cJSON *di = cJSON_GetObjectItemCaseSensitive(d, "id"), *dv = cJSON_GetObjectItemCaseSensitive(d, "version");
                if (!cJSON_IsString(di) || !pkg_id_valid(di->valuestring) || !cJSON_IsString(dv) || !bbf_version_range_valid(dv->valuestring))
                    return bbf_err(err, BBF_E_FORMAT, "pkg", "catalogue: bad dependency of %s", id->valuestring);
            }
        }
        for (e2 = e->next; e2; e2 = e2->next) {
            const cJSON *i2 = cJSON_GetObjectItemCaseSensitive(e2, "id"), *v2 = cJSON_GetObjectItemCaseSensitive(e2, "version");
            if (cJSON_IsString(i2) && cJSON_IsString(v2) && !strcmp(i2->valuestring, id->valuestring) && bbf_version_identical(v2->valuestring, ver->valuestring))
                return bbf_err(err, BBF_E_FORMAT, "pkg", "catalogue: duplicate entry %s@%s", id->valuestring, ver->valuestring);
        }
    }
    return BBF_OK;
}

int pkg_catalog_accept(bbf_pkgmgr *pm, const char *data, size_t n, const char *sig, int from_cache, bbf_error *err) {
    char signer[64], hex[65];
    cJSON *c;
    int64_t serial, expires;
    int rc;
    const cJSON *rk;
    if (!data || !n || n > PKG_MAX_CATALOG_BYTES || !sig) return bbf_err(err, BBF_E_FORMAT, "pkg", "catalogue empty, oversized or unsigned");
    if ((rc = pkg_trust_verify(&pm->trust, PKG_DOMAIN_CATALOG, data, n, sig, PKG_ALLOW_CATALOG, signer, sizeof signer, err)) != BBF_OK) return rc;
    c = cJSON_ParseWithLength(data, n);
    if (!cJSON_IsObject(c)) { cJSON_Delete(c); return bbf_err(err, BBF_E_FORMAT, "pkg", "catalogue is not a JSON object"); }
    if ((rc = validate_catalog(c, err)) != BBF_OK) { cJSON_Delete(c); return rc; }
    serial = (int64_t)cJSON_GetObjectItemCaseSensitive(c, "serial")->valuedouble;
    expires = (int64_t)cJSON_GetObjectItemCaseSensitive(c, "expires_ms")->valuedouble;
    bbf_sha256_hex(data, n, hex);
    {
        const cJSON *ch = cJSON_GetObjectItemCaseSensitive(pm->reg, "catalog_sha256");
        int same = cJSON_IsString(ch) && !strcmp(ch->valuestring, hex);
        if (serial < pm->catalog_serial || (serial == pm->catalog_serial && !same)) {
            cJSON_Delete(c);
            return bbf_err(err, BBF_E_VERIFY, "pkg", "catalogue serial %lld is not newer than %lld (replay/rollback refused)",
                           (long long)serial, (long long)pm->catalog_serial);
        }
    }
    if (!from_cache && bbf_unix_ms() > expires) {
        cJSON_Delete(c);
        return bbf_err(err, BBF_E_VERIFY, "pkg", "catalogue expired (freeze/replay protection)");
    }
    /* signed revocations accumulate and are persisted; they can never be withdrawn by a later catalogue */
    rk = cJSON_GetObjectItemCaseSensitive(c, "revoked_keys");
    if (rk) {
        const cJSON *r;
        cJSON *stored = cJSON_GetObjectItemCaseSensitive(pm->reg, "revoked_keys");
        if (!stored) stored = cJSON_AddArrayToObject(pm->reg, "revoked_keys");
        cJSON_ArrayForEach(r, rk) {
            const cJSON *s;
            int have = 0;
            pkg_trust_revoke(&pm->trust, r->valuestring);
            cJSON_ArrayForEach(s, stored) if (cJSON_IsString(s) && !strcmp(s->valuestring, r->valuestring)) have = 1;
            if (!have) cJSON_AddItemToArray(stored, cJSON_CreateString(r->valuestring));
        }
    }
    cJSON_Delete(pm->catalog);
    pm->catalog = c;
    pm->catalog_serial = serial;
    pm->catalog_stale = bbf_unix_ms() > expires;
    if (cJSON_GetObjectItemCaseSensitive(pm->reg, "catalog_sha256")) cJSON_ReplaceItemInObjectCaseSensitive(pm->reg, "catalog_sha256", cJSON_CreateString(hex));
    else cJSON_AddStringToObject(pm->reg, "catalog_sha256", hex);
    return pkg_reg_save(pm, err);
}

int bbf_pkg_catalog_fetch(bbf_pkgmgr *pm, const char *url, bbf_error *err) {
    char sigurl[PKG_PATH_MAX + 8], *data = NULL, *sig = NULL, p[PKG_PATH_MAX];
    size_t n = 0, sn = 0;
    int rc;
    if (!pm) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
    if (!url || !*url || strlen(url) >= PKG_PATH_MAX) return bbf_err(err, BBF_E_ARG, "pkg", "catalogue URL missing or too long");
    if ((rc = bbf_net_url_policy(url, err)) != BBF_OK) return rc;            /* F-02: scheme/host/UNC policy (A) */
    if (!pm->transport) return bbf_err(err, BBF_E_UNAVAILABLE, "pkg", "no network transport available to the package manager (REQ D-01)");
    snprintf(sigurl, sizeof sigurl, "%s.sig", url);
    if ((rc = pm->transport->get_small(pm->transport->user, url, PKG_MAX_CATALOG_BYTES, &data, &n, err)) != BBF_OK) goto done;
    if ((rc = pm->transport->get_small(pm->transport->user, sigurl, PKG_MAX_SIG_BYTES, &sig, &sn, err)) != BBF_OK) goto done;
    if (!sig || memchr(sig, 0, sn)) { rc = bbf_err(err, BBF_E_FORMAT, "pkg", "bad signature document"); goto done; }
    if ((rc = pkg_catalog_accept(pm, data, n, sig, 0, err)) != BBF_OK) goto done;
    url_dir(url, pm->catalog_base, sizeof pm->catalog_base);
    /* cache verified bytes for offline views (re-verified on every load) */
    bbf_path_join(p, sizeof p, pm->cache, "catalog.json");
    if ((rc = bbf_write_file_atomic(p, data, n)) != BBF_OK) { rc = bbf_err(err, rc, "pkg", "cache write failed"); goto done; }
    bbf_path_join(p, sizeof p, pm->cache, "catalog.json.sig");
    if ((rc = bbf_write_file_atomic(p, sig, sn)) != BBF_OK) { rc = bbf_err(err, rc, "pkg", "cache write failed"); goto done; }
    bbf_path_join(p, sizeof p, pm->cache, "base.txt");
    rc = bbf_write_file_atomic(p, pm->catalog_base, strlen(pm->catalog_base));
    if (rc != BBF_OK) rc = bbf_err(err, rc, "pkg", "cache write failed");
done:
    bbf_free(data);
    bbf_free(sig);
    return rc;
}

int bbf_pkg_catalog_load_cached(bbf_pkgmgr *pm, bbf_error *err) {
    char p[PKG_PATH_MAX], *data = NULL, *sig = NULL, *base = NULL;
    size_t n = 0, sn = 0, bn = 0;
    int rc;
    if (!pm) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
    bbf_path_join(p, sizeof p, pm->cache, "catalog.json");
    if ((rc = bbf_read_file(p, &data, &n)) != BBF_OK) return bbf_err(err, BBF_E_NOT_FOUND, "pkg", "no cached catalogue");
    bbf_path_join(p, sizeof p, pm->cache, "catalog.json.sig");
    if ((rc = bbf_read_file(p, &sig, &sn)) != BBF_OK) { bbf_free(data); return bbf_err(err, BBF_E_UNTRUSTED, "pkg", "cached catalogue has no signature"); }
    rc = pkg_catalog_accept(pm, data, n, sig, 1, err);
    if (rc == BBF_OK) {
        bbf_path_join(p, sizeof p, pm->cache, "base.txt");
        if (bbf_read_file(p, &base, &bn) == BBF_OK) bbf_strlcpy(pm->catalog_base, base, sizeof pm->catalog_base);
    }
    bbf_free(data);
    bbf_free(sig);
    bbf_free(base);
    return rc;
}

char *bbf_pkg_catalog_json(bbf_pkgmgr *pm, bbf_error *err) {
    cJSON *o, *arr;
    const cJSON *e;
    char *s, *r;
    if (!pm) { bbf_err(err, BBF_E_ARG, "pkg", "NULL handle"); return NULL; }
    if (!pm->catalog) { bbf_err(err, BBF_E_NOT_FOUND, "pkg", "no verified catalogue loaded"); return NULL; }
    o = cJSON_CreateObject();
    cJSON_AddNumberToObject(o, "serial", (double)pm->catalog_serial);
    cJSON_AddBoolToObject(o, "stale", pm->catalog_stale);
    arr = cJSON_AddArrayToObject(o, "packages");
    cJSON_ArrayForEach(e, cJSON_GetObjectItemCaseSensitive(pm->catalog, "packages")) {
        cJSON *x = cJSON_Duplicate(e, 1);
        const cJSON *id = cJSON_GetObjectItemCaseSensitive(e, "id"), *ver = cJSON_GetObjectItemCaseSensitive(e, "version");
        cJSON *rv = pkg_reg_ver(pm, id->valuestring, ver->valuestring);
        const char *act = pkg_reg_active(pm, id->valuestring);
        /* typed UI state for SET-02 / OV-05: available | installed | active | incompatible */
        const cJSON *pl = cJSON_GetObjectItemCaseSensitive(e, "platforms"), *q;
        int compat = 0;
        cJSON_ArrayForEach(q, pl) if (cJSON_IsString(q) && (!strcmp(q->valuestring, pm->platform) || !strcmp(q->valuestring, "any"))) compat = 1;
        cJSON_AddStringToObject(x, "state", !compat ? "incompatible" : act && bbf_version_identical(act, ver->valuestring) ? "active" : rv ? "installed" : "available");
        cJSON_AddItemToArray(arr, x);
    }
    s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    r = s ? bbf_strdup(s) : NULL;
    cJSON_free(s);
    return r;
}
