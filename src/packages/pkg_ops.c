/* Public package operations built on the verified install engine. Owner: D-PACKAGES.
 * Provenance: see pkg_install.c (PR #9 bbf_pkg.c @ e078bf7). */
#include "pkg_internal.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_caps.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_crypto.h"
#include <stdio.h>
#include <string.h>

static int fetch_manifest(bbf_pkgmgr *pm, const cJSON *e, char **mb, size_t *mn, char **sb, bbf_error *err) {
    char url[PKG_PATH_MAX], surl[PKG_PATH_MAX + 8], h[65];
    size_t sn = 0;
    const cJSON *mf = cJSON_GetObjectItemCaseSensitive(e, "manifest"), *ms = cJSON_GetObjectItemCaseSensitive(e, "manifest_sha256");
    int rc;
    *mb = *sb = NULL;
    if ((rc = pkg_url_join(pm->catalog_base, mf->valuestring, url, sizeof url)) != BBF_OK) return bbf_err(err, rc, "pkg", "manifest URL rejected");
    if ((rc = bbf_net_url_policy(url, err)) != BBF_OK) return rc;
    snprintf(surl, sizeof surl, "%s.sig", url);
    if ((rc = pkg_net_get_small(pm->transport, url, PKG_MAX_MANIFEST_BYTES, mb, mn, err)) != BBF_OK) return rc;
    bbf_sha256_hex(*mb, *mn, h);
    if (strcmp(h, ms->valuestring)) { bbf_free(*mb); *mb = NULL; return bbf_err(err, BBF_E_VERIFY, "pkg", "manifest does not match the catalogue hash (substitution/replay)"); }
    if ((rc = pkg_net_get_small(pm->transport, surl, PKG_MAX_SIG_BYTES, sb, &sn, err)) != BBF_OK) { bbf_free(*mb); *mb = NULL; return rc; }
    if (!*sb || memchr(*sb, 0, sn)) { bbf_free(*mb); bbf_free(*sb); *mb = *sb = NULL; return bbf_err(err, BBF_E_FORMAT, "pkg", "bad signature document"); }
    return BBF_OK;
}

/* the manifest must be exactly the package the catalogue announced (unexpected package id / kind / dependencies) */
static int manifest_matches_entry(const char *mb, size_t mn, const cJSON *e, bbf_error *err) {
    pkg_manifest m;
    int rc = pkg_manifest_parse(mb, mn, &m, err), i = 0;
    const cJSON *deps, *d;
    if (rc != BBF_OK) return rc;
    if (strcmp(m.id, cJSON_GetObjectItemCaseSensitive(e, "id")->valuestring) ||
        strcmp(m.version, cJSON_GetObjectItemCaseSensitive(e, "version")->valuestring) ||
        strcmp(m.kind, cJSON_GetObjectItemCaseSensitive(e, "kind")->valuestring)) {
        rc = bbf_err(err, BBF_E_VERIFY, "pkg", "manifest %s@%s (%s) is not the package the catalogue announced", m.id, m.version, m.kind);
        goto out;
    }
    deps = cJSON_GetObjectItemCaseSensitive(e, "dependencies");
    cJSON_ArrayForEach(d, deps) {
        const char *di = cJSON_GetObjectItemCaseSensitive(d, "id")->valuestring, *dv = cJSON_GetObjectItemCaseSensitive(d, "version")->valuestring;
        int k, found = 0;
        for (k = 0; k < m.ndeps; k++) if (!strcmp(m.deps[k].id, di) && !strcmp(m.deps[k].constraint, dv)) found = 1;
        if (!found) { rc = bbf_err(err, BBF_E_VERIFY, "pkg", "manifest dependencies differ from the catalogue"); goto out; }
        i++;
    }
    if (i != m.ndeps) rc = bbf_err(err, BBF_E_VERIFY, "pkg", "manifest dependencies differ from the catalogue");
out:
    pkg_manifest_free(&m);
    return rc;
}

static int remove_version(bbf_pkgmgr *pm, const char *id, const char *ver, char *impact, size_t icap, bbf_error *err);

int pkg_u_install(bbf_pkgmgr *pm, const char *id, const char *constraint, const bbf_progress *pr, bbf_error *err) {
    pkg_plan p;
    int rc, i, k;
    uint64_t freeb = 0;
    char fresh[64][PKG_ID_MAX + PKG_VER_MAX + 2];
    int nfresh = 0;
    if (!pkg_handle_live(pm)) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
    if (!pm->catalog) return bbf_err(err, BBF_E_STATE, "pkg", "no verified catalogue: fetch it on explicit request first");
    if ((rc = pkg_lease_busy(pm, id, err)) != BBF_OK) return rc;   /* R2/O6: the active version of a loaded module never changes */
    if (pm->catalog_stale) return bbf_err(err, BBF_E_VERIFY, "pkg", "catalogue expired: refresh before installing (freeze protection)");
    if ((rc = pkg_resolve(pm, id, constraint, &p, err)) != BBF_OK) return rc;
    if (pkg_free_bytes(pm, pm->root, &freeb) == BBF_OK && freeb < p.disk + p.download + PKG_DISK_MARGIN_BYTES)
        return bbf_err(err, BBF_E_DISK_FULL, "pkg", "closure needs %llu bytes free, %llu available",
                       (unsigned long long)(p.disk + p.download + PKG_DISK_MARGIN_BYTES), (unsigned long long)freeb);
    for (i = 0; i < p.n; i++) {
        char *mb = NULL, *sb = NULL;
        size_t mn = 0;
        bbf_progress sub;
        if (p.items[i].installed) continue;
        if (pkg_cancelled(pr)) { rc = bbf_err(err, BBF_CANCELLED, "pkg", "cancelled"); break; }
        if ((rc = fetch_manifest(pm, p.items[i].entry, &mb, &mn, &sb, err)) != BBF_OK) break;
        if ((rc = manifest_matches_entry(mb, mn, p.items[i].entry, err)) != BBF_OK) { bbf_free(mb); bbf_free(sb); break; }
        sub.user = pr ? pr->user : NULL; sub.report = pr ? pr->report : NULL; sub.cancel = pr ? pr->cancel : NULL;
        rc = pkg_install_verified(pm, mb, mn, sb, NULL, "catalog", pr ? &sub : NULL, err);
        bbf_free(mb);
        bbf_free(sb);
        if (rc != BBF_OK) break;
        snprintf(fresh[nfresh++], sizeof fresh[0], "%s@%s", p.items[i].id, p.items[i].version);
    }
    if (rc != BBF_OK) {
        /* no partial activation: undo every version this call added, newest first */
        bbf_error ignore;
        for (k = nfresh - 1; k >= 0; k--) {
            char *at = strchr(fresh[k], '@');
            *at = 0;
            remove_version(pm, fresh[k], at + 1, NULL, 0, &ignore);   /* full protocol: a concurrent pin keeps it */
        }
    }
    return rc;
}

int pkg_u_import(bbf_pkgmgr *pm, const char *dir, const char *id, const char *version, const bbf_progress *pr, bbf_error *err) {
    char name[PKG_ID_MAX + PKG_VER_MAX + 32], mp[PKG_PATH_MAX], sp[PKG_PATH_MAX + 8], ap[PKG_PATH_MAX], *mb = NULL, *sb = NULL;
    size_t mn = 0, sn = 0;
    pkg_manifest m;
    int rc;
    if (!pkg_handle_live(pm)) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
    if (!dir) return bbf_err(err, BBF_E_ARG, "pkg", "no import folder");
    if ((rc = pkg_path_local(dir, "offline import folder", err)) != BBF_OK) return rc;   /* F-09: never SMB implicitly */
    if (!pkg_id_valid(id) || !bbf_version_package_valid(version)) return bbf_err(err, BBF_E_ARG, "pkg", "import needs a valid id and canonical version");
    if ((rc = pkg_lease_busy(pm, id, err)) != BBF_OK) return rc;   /* R2/O6: the active version of a loaded module never changes */
    snprintf(name, sizeof name, "%s-%s.manifest.json", id, version);
    if (bbf_path_join(mp, sizeof mp, dir, name) != BBF_OK) return bbf_err(err, BBF_E_ARG, "pkg", "path too long");
    if (!bbf_exists(mp)) bbf_path_join(mp, sizeof mp, dir, "manifest.json");
    if ((rc = bbf_read_file(mp, &mb, &mn)) != BBF_OK) return bbf_err(err, BBF_E_NOT_FOUND, "pkg", "offline import needs %s (+ .sig) in the folder", name);
    snprintf(sp, sizeof sp, "%s.sig", mp);
    if (bbf_read_file(sp, &sb, &sn) != BBF_OK || !sb || memchr(sb, 0, sn)) {
        bbf_free(mb); bbf_free(sb);
        return bbf_err(err, BBF_E_UNTRUSTED, "pkg", "offline import of an unsigned package refused");
    }
    if ((rc = pkg_manifest_parse(mb, mn, &m, err)) != BBF_OK) goto out;
    if (strcmp(m.id, id) || !bbf_version_identical(m.version, version)) {
        rc = bbf_err(err, BBF_E_VERIFY, "pkg", "folder holds %s@%s, not the requested %s@%s", m.id, m.version, id, version);
        pkg_manifest_free(&m);
        goto out;
    }
    ap[0] = 0;
    if (m.cls != BBF_PKG_PLACEHOLDER) {
        const char *base = strrchr(m.archive_url, '/');
        base = base ? base + 1 : m.archive_url;
        if (!bbf_path_component_safe(base) || bbf_path_join(ap, sizeof ap, dir, base) != BBF_OK) {
            rc = bbf_err(err, BBF_E_UNSAFE, "pkg", "archive name rejected");
            pkg_manifest_free(&m);
            goto out;
        }
    }
    pkg_manifest_free(&m);
    rc = pkg_install_verified(pm, mb, mn, sb, ap[0] ? ap : NULL, "offline-import", pr, err);
out:
    bbf_free(mb);
    bbf_free(sb);
    return rc;
}

/* installed packages whose dependency on id would no longer be satisfiable without ver */
static int dependents(bbf_pkgmgr *pm, const char *id, const char *ver, char *out, size_t cap) {
    cJSON *pk = cJSON_GetObjectItemCaseSensitive(pm->reg, "packages"), *p;
    int count = 0;
    if (out && cap) out[0] = 0;
    cJSON_ArrayForEach(p, pk) {
        cJSON *vs = cJSON_GetObjectItemCaseSensitive(p, "versions"), *v;
        if (!strcmp(p->string, id)) continue;
        cJSON_ArrayForEach(v, vs) {
            const cJSON *d;
            cJSON_ArrayForEach(d, cJSON_GetObjectItemCaseSensitive(v, "dependencies")) {
                const char *di = cJSON_GetObjectItemCaseSensitive(d, "id")->valuestring, *dc = cJSON_GetObjectItemCaseSensitive(d, "version")->valuestring;
                cJSON *ovs, *ov;
                int other = 0;
                if (strcmp(di, id) || (ver && !bbf_version_satisfies(ver, dc))) continue;
                ovs = cJSON_GetObjectItemCaseSensitive(pkg_reg_pkg(pm, id, 0), "versions");
                cJSON_ArrayForEach(ov, ovs) if ((!ver || !bbf_version_identical(ov->string, ver)) && ver && bbf_version_satisfies(ov->string, dc)) other = 1;
                if (other) continue;
                if (out && cap) { size_t l = strlen(out); snprintf(out + l, cap - l, "%s%s@%s", l ? ", " : "", p->string, v->string); }
                count++;
            }
        }
    }
    return count;
}

/* Reference count for R2: D's registry pins plus every workspace through the reference provider (C's
 * bbf_store_package_referenced: all workspaces under the user root; any unreadable workspace = error). In the PKGREG
 * configuration a provider is REQUIRED: without one the count is unknown and the removal is refused (D11-1). */
static int count_refs(bbf_pkgmgr *pm, const char *id, const char *ver, int *count, char *why, size_t wcap, bbf_error *err) {
    int local = pkg_reg_pinned(pm, id, ver, NULL, 0), ext = 0, rc;
    pkg_refs r = pm->refs;
    *count = -1;
#if defined(BBF_PKG_HAVE_STORAGE_EXT) && BBF_PKG_HAVE_STORAGE_EXT
    if (!r.referenced && pm->storage_bound) bbf_pkg__bound_refs(pm, &r);   /* REQ D-09 binding: C's reference count */
#endif
    if (r.referenced) {
        bbf_error re;
        bbf_err_clear(&re);
        rc = r.referenced(r.user, id, ver, &ext, &re);
        if (rc != BBF_OK || ext < 0) {
            if (why && wcap) snprintf(why, wcap, "reference check unavailable: %s", re.message);
            return bbf_err(err, BBF_E_BUSY, "pkg", "%s@%s: reference check failed (%s); not removed (fail-closed)", id, ver, bbf_status_name(rc ? rc : BBF_E_STATE));
        }
    } else if (!pm->storage_bound) {
        /* bbf_pkg.h (v1.3.0, REQ D-09): until bbf_pkg_bind_storage, every removal fails closed, nothing deleted */
        if (why && wcap) snprintf(why, wcap, "reference check unavailable: storage not bound (bbf_pkg_bind_storage)");
        return bbf_err(err, BBF_E_UNAVAILABLE, "pkg", "%s@%s: workspace references cannot be counted (storage not bound: bbf_pkg_bind_storage); not removed", id, ver);
    }
    /* bound, and the tree has no storage implementation at all (interim configuration): no workspace database and
     * therefore no workspace pin can exist; only D's registry pins count */
    *count = local + ext;
    if (*count > 0 && why && wcap) snprintf(why, wcap, "referenced by %d pin(s)", *count);
    return BBF_OK;
}

static int remove_version(bbf_pkgmgr *pm, const char *id, const char *ver, char *impact, size_t icap, bbf_error *err) {
    pkg_tx tx;
    pkg_commit c;
    cJSON *p = pkg_reg_pkg(pm, id, 0), *vs, *undo, *v;
    const char *act;
    int rc, count = -1;
    int member;
    if (!p || !(v = pkg_reg_ver(pm, id, ver))) return bbf_err(err, BBF_E_NOT_FOUND, "pkg", "%s@%s is not installed", id, ver);
    if (pkg_reg_fenced(pm, id, ver) != 0) return bbf_err(err, BBF_E_STATE, "pkg", "%s@%s: a removal is already in progress", id, ver);
    if (pkg_is_indet(pm, id, ver)) return bbf_err(err, BBF_E_STATE, "pkg", "%s@%s: verification pending (trust not ready): not removable", id, ver);
    member = pkg_member(pm, id, ver);
    if (member < 0) return bbf_err(err, BBF_E_STATE, "pkg", "%s@%s: installed-version membership cannot be read; not removed", id, ver);
    p = pkg_reg_pkg(pm, id, 0);
    v = pkg_reg_ver(pm, id, ver);
    if (!p || !v) return bbf_err(err, BBF_E_NOT_FOUND, "pkg", "%s@%s is not installed", id, ver);
    memset(&tx, 0, sizeof tx);
    pkg_new_txid(tx.txid);
    bbf_strlcpy(tx.op, "remove", sizeof tx.op);
    bbf_strlcpy(tx.id, id, sizeof tx.id);
    bbf_strlcpy(tx.version, ver, sizeof tx.version);
    bbf_strlcpy(tx.state, "removing:fenced", sizeof tx.state);
    pkg_store_dir(pm, id, ver, tx.target, sizeof tx.target);
    undo = cJSON_CreateObject();   /* what R2e restores */
    {
        cJSON *a = cJSON_GetObjectItemCaseSensitive(p, "active"), *pv = cJSON_GetObjectItemCaseSensitive(p, "previous"),
              *st = cJSON_GetObjectItemCaseSensitive(v, "state");
        cJSON_AddStringToObject(undo, "active", cJSON_IsString(a) ? a->valuestring : "");
        cJSON_AddStringToObject(undo, "previous", cJSON_IsString(pv) ? pv->valuestring : "");
        cJSON_AddStringToObject(undo, "state", cJSON_IsString(st) ? st->valuestring : "installed");
        cJSON_AddBoolToObject(undo, "member", member == 1);   /* R2e re-adds the membership only when it existed */
    }
    tx.undo = undo;
    /* R1: the version becomes inactive (never selected again) and fenced, in one commit */
    vs = cJSON_GetObjectItemCaseSensitive(p, "versions");
    act = pkg_reg_active(pm, id);
    if (act && bbf_version_identical(act, ver)) {
        /* active removed: fall back to the previous version when still installed, else the highest remaining */
        const cJSON *pv = cJSON_GetObjectItemCaseSensitive(p, "previous"), *w;
        char next[PKG_VER_MAX] = "";
        if (cJSON_IsString(pv) && pv->valuestring[0] && !bbf_version_identical(pv->valuestring, ver) && cJSON_GetObjectItemCaseSensitive(vs, pv->valuestring))
            bbf_strlcpy(next, pv->valuestring, sizeof next);
        else cJSON_ArrayForEach(w, vs) if (!bbf_version_identical(w->string, ver) && (!next[0] || bbf_version_cmp(w->string, next) > 0)) bbf_strlcpy(next, w->string, sizeof next);
        cJSON_ReplaceItemInObjectCaseSensitive(p, "active", cJSON_CreateString(next));
        cJSON_ReplaceItemInObjectCaseSensitive(p, "previous", cJSON_CreateString(""));
    } else {
        const cJSON *pv = cJSON_GetObjectItemCaseSensitive(p, "previous");
        if (cJSON_IsString(pv) && bbf_version_identical(pv->valuestring, ver)) cJSON_ReplaceItemInObjectCaseSensitive(p, "previous", cJSON_CreateString(""));
    }
    cJSON_ReplaceItemInObjectCaseSensitive(v, "state", cJSON_CreateString("removing"));
    memset(&c, 0, sizeof c);
    c.doc = 1; c.jput = &tx; c.fset_id = id; c.fset_ver = ver; c.fset_txid = tx.txid;
    if (member == 1) { c.mrem_id = id; c.mrem_ver = ver; }   /* R1: fence_set and membership removal, one commit */
    if ((rc = pkg_reg_commit(pm, &c, err)) != BBF_OK) { cJSON_Delete(undo); return rc; }
    bbf_crash_point("pkg.remove.fenced");
    /* R2: count AFTER the fence is durable (a later pin sees the fence; an earlier one is counted here) */
    rc = count_refs(pm, id, ver, &count, impact, icap, err);
    if (pm->test_after_fence) pm->test_after_fence(pm->test_user, id, ver);
    if (rc != BBF_OK || count != 0) {
        bbf_error e2;
        int r2 = pkg_removal_revert(pm, &tx, undo, &e2);
        cJSON_Delete(undo);
        if (r2 != BBF_OK) return bbf_err(err, r2, "pkg", "%s@%s: removal refused and its revert failed (%s): fence kept, recovered at next start", id, ver, e2.message);
        if (rc != BBF_OK) return rc;
        return bbf_err(err, BBF_E_BUSY, "pkg", "%s@%s is referenced (%d): never removed automatically", id, ver, count);
    }
    /* R3: drop the version from the document; fence kept */
    cJSON_DeleteItemFromObjectCaseSensitive(cJSON_GetObjectItemCaseSensitive(pkg_reg_pkg(pm, id, 0), "versions"), ver);
    /* the downgrade floor is kept even when every version is removed (replay of an old version stays refused) */
    bbf_strlcpy(tx.state, "removing:committed", sizeof tx.state);
    tx.undo = NULL;
    cJSON_Delete(undo);
    memset(&c, 0, sizeof c);
    c.doc = 1; c.jput = &tx;
    if ((rc = pkg_reg_commit(pm, &c, err)) != BBF_OK) {
        /* the R1 state is durable: recovery reverts it at the next open (it was never committed as removed) */
        return rc;
    }
    bbf_crash_point("pkg.remove.committed");
    /* R4 */
    return pkg_removal_finish(pm, &tx, err);
}

int pkg_u_remove(bbf_pkgmgr *pm, const char *id, const char *version, int force, char *impact, size_t icap, bbf_error *err) {
    char who[512], deps[512], vers[32][PKG_VER_MAX];
    int nv = 0, i, rc;
    cJSON *p, *v;
    const char *act;
    if (impact && icap) impact[0] = 0;
    if (!pkg_handle_live(pm)) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
    if (!pkg_id_valid(id) || (version && *version && !bbf_version_package_valid(version))) return bbf_err(err, BBF_E_ARG, "pkg", "invalid id/version");
    if (!(p = pkg_reg_pkg(pm, id, 0))) return bbf_err(err, BBF_E_NOT_FOUND, "pkg", "%s is not installed", id);
    if ((rc = pkg_lease_busy(pm, id, err)) != BBF_OK) {   /* R2: activation in progress / loaded */
        if (impact && icap) snprintf(impact, icap, "loaded: %s is being activated or is in use (activation lease)", id);
        return rc;
    }
    if (!pm->storage_bound && !pm->refs.referenced)   /* REQ D-09: unbound -> refused before anything is changed */
        return bbf_err(err, BBF_E_UNAVAILABLE, "pkg", "%s: workspace references cannot be counted (storage not bound: bbf_pkg_bind_storage); nothing removed", id);
    cJSON_ArrayForEach(v, cJSON_GetObjectItemCaseSensitive(p, "versions"))
        if ((!version || !*version || bbf_version_identical(v->string, version)) && nv < 32) bbf_strlcpy(vers[nv++], v->string, PKG_VER_MAX);
    if (!nv) return bbf_err(err, BBF_E_NOT_FOUND, "pkg", "%s@%s is not installed", id, version ? version : "*");
    for (i = 0; i < nv; i++) if ((rc = pkg_indet_gate(pm, id, vers[i], err)) != BBF_OK && rc != BBF_E_VERIFY) return rc;
    act = pkg_reg_active(pm, id);
    /* checks first, all-or-nothing; force overrides dependents only — never pins and never a loaded module */
    for (i = 0; i < nv; i++) {
        int is_act = act && bbf_version_identical(act, vers[i]);
        if (is_act && pm->is_loaded && pm->is_loaded(pm->loaded_user, id)) {
            if (impact && icap) snprintf(impact, icap, "loaded: %s@%s is in use", id, vers[i]);
            return bbf_err(err, BBF_E_BUSY, "pkg", "%s is loaded: unload it first (never deleted while in use)", id);
        }
        if (pkg_reg_pinned(pm, id, vers[i], who, sizeof who)) {
            if (impact && icap) snprintf(impact, icap, "pinned by: %s", who);
            return bbf_err(err, BBF_E_BUSY, "pkg", "%s@%s is pinned by projects (%s): release the pins or migrate explicitly", id, vers[i], who);
        }
        if (dependents(pm, id, (version && *version) ? vers[i] : NULL, deps, sizeof deps) && !force) {
            if (impact && icap) snprintf(impact, icap, "required by: %s", deps);
            return bbf_err(err, BBF_E_DEPENDENCY, "pkg", "%s@%s is required by %s", id, vers[i], deps);
        }
    }
    /* workspace references are counted inside the protocol, after the fence (R2) — never before it */
    for (i = 0; i < nv; i++) if ((rc = remove_version(pm, id, vers[i], impact, icap, err)) != BBF_OK) return rc;
    return BBF_OK;
}

int pkg_u_rollback(bbf_pkgmgr *pm, const char *id, bbf_error *err) {
    cJSON *p;
    const cJSON *pv;
    char act[PKG_VER_MAX], prev[PKG_VER_MAX], dir[PKG_PATH_MAX], payload[PKG_PATH_MAX];
    pkg_manifest m;
    int rc;
    if (!pkg_handle_live(pm)) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
    if (!id || !(p = pkg_reg_pkg(pm, id, 0)) || !pkg_reg_active(pm, id)) return bbf_err(err, BBF_E_NOT_FOUND, "pkg", "%s is not installed", id ? id : "");
    bbf_strlcpy(act, pkg_reg_active(pm, id), sizeof act);
    pv = cJSON_GetObjectItemCaseSensitive(p, "previous");
    if (!cJSON_IsString(pv) || !pv->valuestring[0] || !pkg_reg_ver(pm, id, pv->valuestring))
        return bbf_err(err, BBF_E_STATE, "pkg", "%s has no retained previous version to roll back to", id);
    bbf_strlcpy(prev, pv->valuestring, sizeof prev);
    if (pm->is_loaded && pm->is_loaded(pm->loaded_user, id)) return bbf_err(err, BBF_E_BUSY, "pkg", "%s is loaded: unload before rollback", id);
    if (pkg_lease_busy(pm, id, err) != BBF_OK) return BBF_E_BUSY;   /* R2 */
    if (pkg_reg_fenced(pm, id, prev) != 0) return bbf_err(err, BBF_E_STATE, "pkg", "%s@%s is being removed: rollback refused", id, prev);
    if ((rc = pkg_indet_gate(pm, id, prev, err)) != BBF_OK) return rc;
    /* the rollback target is re-verified (signature against the current trust store + inventory) before activation,
     * with the three CR3-02 outcomes: proven invalid -> broken (membership removed); undecidable -> refused, untouched */
    (void)m; (void)dir; (void)payload;
    {
        int o = pkg_verify3(pm, id, prev, err);
        if (o == PKG_V_INVALID) { pkg_set_state(pm, id, prev, "broken"); return err && err->code ? err->code : BBF_E_VERIFY; }
        if (o == PKG_V_INDETERMINATE) return bbf_err(err, BBF_E_STATE, "pkg", "%s@%s cannot be verified now (%s): rollback refused", id, prev, err ? err->message : "");
    }
    cJSON_ReplaceItemInObjectCaseSensitive(p, "active", cJSON_CreateString(prev));
    cJSON_ReplaceItemInObjectCaseSensitive(p, "previous", cJSON_CreateString(act));
    return pkg_reg_save(pm, err);
}

int pkg_verify_version(bbf_pkgmgr *pm, const char *id, const char *ver, bbf_error *err) {
    char dir[PKG_PATH_MAX], payload[PKG_PATH_MAX];
    pkg_manifest m;
    int rc = pkg_load_installed(pm, id, ver, &m, dir, sizeof dir, err);   /* re-verifies the signature (current trust) */
    if (rc != BBF_OK) return rc;
    bbf_path_join(payload, sizeof payload, dir, "payload");
    rc = pkg_verify_inventory(&m, payload, 1, err);
    pkg_manifest_free(&m);
    return rc;
}

int pkg_u_verify(bbf_pkgmgr *pm, const char *id, bbf_error *err) {
    char ver[PKG_VER_MAX];
    int o;
    if (!pkg_handle_live(pm)) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
    if (!id || !pkg_reg_active(pm, id)) return bbf_err(err, BBF_E_NOT_FOUND, "pkg", "%s is not installed", id ? id : "");
    bbf_strlcpy(ver, pkg_reg_active(pm, id), sizeof ver);
    if (pkg_is_indet(pm, id, ver)) return pkg_indet_gate(pm, id, ver, err);
    o = pkg_verify3(pm, id, ver, err);
    if (o == PKG_V_VERIFIED) { pkg_set_state(pm, id, ver, "installed"); return BBF_OK; }
    if (o == PKG_V_INVALID) { pkg_set_state(pm, id, ver, "broken"); return err && err->code ? err->code : BBF_E_VERIFY; }
    /* INDETERMINATE (trust not ready / transient I/O): never marked broken, nothing touched; reported as such */
    return err && err->code ? err->code : BBF_E_UNTRUSTED;
}

/* ------------------------------------------------------------------ PH03 A03 R1/R2: activation leases */
static void lease_clear(pkg_lease *l) {
    int i;
    for (i = 0; i < l->nh; i++) bbf_file_close(l->h[i]);
    memset(l, 0, sizeof *l);
}
void pkg_lease_release_files(bbf_pkgmgr *pm, const char *id) {
    int i, k;
    for (i = 0; i < PKG_LEASE_MAX; i++)
        if (pm->leases[i].id[0] && (!id || !strcmp(pm->leases[i].id, id))) {
            for (k = 0; k < pm->leases[i].nh; k++) bbf_file_close(pm->leases[i].h[k]);
            pm->leases[i].nh = 0;
            if (!pm->is_loaded) lease_clear(&pm->leases[i]);   /* no host relationship: nothing to reserve */
        }
}
void pkg_lease_drop_all(bbf_pkgmgr *pm) {
    int i;
    for (i = 0; i < PKG_LEASE_MAX; i++) if (pm->leases[i].id[0]) lease_clear(&pm->leases[i]);
}
static void lease_sweep(bbf_pkgmgr *pm) {   /* the host no longer reports the module loaded: failure/cancel/unload */
    int i;
    for (i = 0; i < PKG_LEASE_MAX; i++)
        if (pm->leases[i].id[0] && pm->is_loaded && !pm->is_loaded(pm->loaded_user, pm->leases[i].id)) lease_clear(&pm->leases[i]);
}
void pkg_lease_sweep(bbf_pkgmgr *pm) { lease_sweep(pm); }
int pkg_lease_busy(bbf_pkgmgr *pm, const char *id, bbf_error *err) {
    int i;
    if (!id) return BBF_OK;
    lease_sweep(pm);
    if (pkg_leases_busy(pm, id))   /* 1.5.0 (CR-002 I01): runtime and asset leases (pkg_lease.c) */
        return bbf_err(err, BBF_E_BUSY, "pkg", "%s is in use (runtime or asset lease held by a loaded module): unload it first; nothing changed", id);
    if (!pm->is_loaded) return BBF_OK;
    for (i = 0; i < PKG_LEASE_MAX; i++)
        if (pm->leases[i].id[0] && !strcmp(pm->leases[i].id, id))
            return bbf_err(err, BBF_E_BUSY, "pkg", "%s@%s is being activated or is loaded (activation lease): unload it first; nothing changed", id, pm->leases[i].version);
    return BBF_OK;
}

static int is_binary_name(const char *p) {
    size_t n = strlen(p);
    const char *ext[] = { ".dll", ".so", ".dylib" };
    int i;
    for (i = 0; i < 3; i++) {
        size_t k = strlen(ext[i]), j;
        int eq = n > k;
        for (j = 0; eq && j < k; j++) { char c = p[n - k + j]; if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); if (c != ext[i][j]) eq = 0; }
        if (eq) return 1;
    }
    return strstr(p, ".so.") != NULL;
}

/* opens path read-only (Windows: FILE_SHARE_READ only, final component never followed), hashes THROUGH THAT HANDLE */
static int hash_open(const char *path, bbf_file **out, char hex[65], uint64_t *n, bbf_error *err) {
    bbf_file *f = NULL;
    bbf_sha256_ctx c;
    uint8_t dg[32], buf[65536];
    size_t got = 0;
    uint64_t total = 0;
    int rc;
    *out = NULL;
    hex[0] = 0;
    if ((rc = bbf_file_open(path, BBF_FILE_READ, 0, &f, err)) != BBF_OK) return rc;
    bbf_sha256_init(&c);
    while ((rc = bbf_file_read(f, buf, sizeof buf, &got, err)) == BBF_OK && got) { bbf_sha256_update(&c, buf, got); total += got; }
    if (rc != BBF_OK) { bbf_file_close(f); return rc; }
    bbf_sha256_final(&c, dg);
    bbf_hex_encode(dg, 32, hex);
    if (n) *n = total;
    *out = f;
    return BBF_OK;
}

/* lease: 0 = legacy (verify, close every handle); 1 = activation (keep the handles in a lease, append the signed hash) */
static int native_entry_impl(bbf_pkgmgr *pm, const char *id, char *dll_path, size_t cap, int lease, bbf_error *err) {
    int nrt = 0;
    char ver[PKG_VER_MAX], dir[PKG_PATH_MAX], payload[PKG_PATH_MAX], p[PKG_PATH_MAX], h[65], esha[65] = "";
    pkg_manifest m;
    uint64_t n = 0, ebytes = 0;
    int rc, i, nh = 0;
    bbf_file *held[PKG_LEASE_FILES];
    cJSON *v, *st;
    if (!pkg_handle_live(pm)) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");   /* outputs untouched on a NULL handle */
    if (dll_path && cap) dll_path[0] = 0;
    if (!dll_path || !cap) return bbf_err(err, BBF_E_ARG, "pkg", "no output buffer");
    if (!id || !pkg_reg_active(pm, id)) return bbf_err(err, BBF_E_UNAVAILABLE, "pkg", "%s is not installed", id ? id : "");
    bbf_strlcpy(ver, pkg_reg_active(pm, id), sizeof ver);
    if ((rc = pkg_indet_gate(pm, id, ver, err)) != BBF_OK) return rc;   /* INDETERMINATE: not loadable */
    v = pkg_reg_ver(pm, id, ver);
    st = cJSON_GetObjectItemCaseSensitive(v, "state");
    if (!cJSON_IsString(st) || strcmp(st->valuestring, "installed")) return bbf_err(err, BBF_E_VERIFY, "pkg", "%s@%s is marked broken", id, ver);
    if ((rc = pkg_load_installed(pm, id, ver, &m, dir, sizeof dir, err)) != BBF_OK) return rc;   /* signature now */
    if (m.cls != BBF_PKG_NATIVE) { pkg_manifest_free(&m); return bbf_err(err, BBF_E_UNTRUSTED, "pkg", "%s is a data-only package: no code may be loaded from it", id); }
    if (pkg_is_runtime_kind(m.kind)) { pkg_manifest_free(&m); return bbf_err(err, BBF_E_INCOMPATIBLE, "pkg", "%s is a runtime library package: it is never loaded as a module (only the host maps it under a runtime lease, CR-002)", id); }
    if ((rc = pkg_manifest_compatible(&m, pm->platform, pm->core_api, err)) != BBF_OK) { pkg_manifest_free(&m); return rc; }
    bbf_path_join(payload, sizeof payload, dir, "payload");
    bbf_path_join(p, sizeof p, payload, m.entry);
    rc = pkg_path_local(p, "native entry", err);
    /* R1: the entry and every other binary of the signed inventory are hashed through handles that stay open (and, on
     * Windows, deny write/delete/rename sharing) for the whole verification-to-load interval of a lease */
    if (rc == BBF_OK) {
        bbf_file *f = NULL;
        rc = hash_open(p, &f, h, &n, err);
        if (rc == BBF_OK) held[nh++] = f;
        else if (rc != BBF_E_FORBIDDEN) rc = BBF_E_NOT_FOUND;
    }
    for (i = 0; rc == BBF_OK && i < m.nfiles; i++)
        if (!strcmp(m.files[i].path, m.entry)) {
            if (n != m.files[i].bytes || strcmp(h, m.files[i].sha256)) rc = bbf_err(err, BBF_E_VERIFY, "pkg", "%s: entry binary does not match the signed inventory", id);
            else { bbf_strlcpy(esha, h, sizeof esha); ebytes = n; }
        }
    if (rc == BBF_OK && !esha[0]) rc = bbf_err(err, BBF_E_VERIFY, "pkg", "%s: entry binary is not in the signed inventory", id);
    for (i = 0; rc == BBF_OK && i < m.nfiles; i++) {   /* package-local dependencies the loader may resolve */
        char q[PKG_PATH_MAX], hh[65];
        uint64_t nn = 0;
        bbf_file *f = NULL;
        if (!strcmp(m.files[i].path, m.entry) || !is_binary_name(m.files[i].path)) continue;
        if (nh >= PKG_LEASE_FILES) { rc = bbf_err(err, BBF_E_UNSAFE, "pkg", "%s: too many native binaries in one package", id); break; }
        bbf_path_join(q, sizeof q, payload, m.files[i].path);
        if ((rc = hash_open(q, &f, hh, &nn, err)) != BBF_OK) { rc = bbf_err(err, BBF_E_VERIFY, "pkg", "%s: native file %s missing", id, m.files[i].path); break; }
        held[nh++] = f;
        if (nn != m.files[i].bytes || strcmp(hh, m.files[i].sha256)) rc = bbf_err(err, BBF_E_VERIFY, "pkg", "%s: native file %s does not match the signed inventory", id, m.files[i].path);
    }
    if (rc == BBF_OK) {   /* N-12: signed engine manifest + dependency resolution + immutable bindings */
        pkg_engine eng;
        int erc = pkg_engine_load(&m, payload, &eng, err);
        if (erc == BBF_OK) erc = pkg_engine_resolve(pm, &m, &eng, err);
        if (erc != BBF_OK) {
            pkg_manifest_free(&m);
            for (i = 0; i < nh; i++) bbf_file_close(held[i]);
            if (erc == BBF_E_VERIFY) pkg_set_state(pm, id, ver, "broken");
            return erc;
        }
    }
    if (rc == BBF_OK) {   /* 1.5.0 (CR-002 I01): how many load-time runtime dependencies the host must lease first */
        int d;
        for (d = 0; d < m.ndeps; d++) {
            const char *a = pkg_reg_active(pm, m.deps[d].id);
            pkg_manifest dm;
            char dd[PKG_PATH_MAX];
            if (a && pkg_load_installed(pm, m.deps[d].id, a, &dm, dd, sizeof dd, NULL) == BBF_OK) { nrt += pkg_is_runtime_kind(dm.kind); pkg_manifest_free(&dm); }
        }
    }
    pkg_manifest_free(&m);
    if (rc != BBF_OK) {
        for (i = 0; i < nh; i++) bbf_file_close(held[i]);
        if (rc == BBF_E_FORBIDDEN) return rc;   /* path policy refusal is not a package defect */
        pkg_set_state(pm, id, ver, "broken");
        return rc == BBF_E_VERIFY ? rc : bbf_err(err, BBF_E_VERIFY, "pkg", "%s: entry binary missing", id);
    }
    /* output: "<entry path>" NUL "sha256=<hex>;bytes=<n>" NUL - the second string is read by a v1.4 host, which re-hashes
     * the entry through the handle it loads from (R1); a caller reading a C string sees the path only */
    {
        char tail[128];
        size_t lp = strlen(p);
        snprintf(tail, sizeof tail, "sha256=%s;bytes=%llu;runtimes=%d", esha, (unsigned long long)ebytes, nrt);
        if (lp + 1 + (lease ? strlen(tail) + 1 : 0) > cap) { for (i = 0; i < nh; i++) bbf_file_close(held[i]); return bbf_err(err, BBF_E_ARG, "pkg", "output buffer too small"); }
        memcpy(dll_path, p, lp + 1);
        if (lease) memcpy(dll_path + lp + 1, tail, strlen(tail) + 1);
    }
    if (!lease) { for (i = 0; i < nh; i++) bbf_file_close(held[i]); return BBF_OK; }
    {
        int slot = -1;
        lease_sweep(pm);
        for (i = 0; i < PKG_LEASE_MAX; i++) if (pm->leases[i].id[0] && !strcmp(pm->leases[i].id, id)) { lease_clear(&pm->leases[i]); slot = i; break; }
        for (i = 0; slot < 0 && i < PKG_LEASE_MAX; i++) if (!pm->leases[i].id[0]) slot = i;
        if (slot < 0) { for (i = 0; i < nh; i++) bbf_file_close(held[i]); dll_path[0] = 0; return bbf_err(err, BBF_E_BUSY, "pkg", "too many concurrent activations"); }
        bbf_strlcpy(pm->leases[slot].id, id, sizeof pm->leases[slot].id);
        bbf_strlcpy(pm->leases[slot].version, ver, sizeof pm->leases[slot].version);
        /* the entry itself is bound by the host (it re-opens it without write/delete sharing, re-hashes it through that
         * handle against the signed hash appended above and loads exactly that open file); the lease keeps the
         * package-local dependency binaries the loader may resolve from the same folder */
        bbf_file_close(held[0]);
        for (i = 1; i < nh; i++) pm->leases[slot].h[i - 1] = held[i];
        pm->leases[slot].nh = nh - 1;
    }
    return BBF_OK;
}

int pkg_u_native_entry(bbf_pkgmgr *pm, const char *id, char *dll_path, size_t cap, bbf_error *err) { return native_entry_impl(pm, id, dll_path, cap, 0, err); }
int pkg_u_native_entry_lease(bbf_pkgmgr *pm, const char *id, char *dll_path, size_t cap, bbf_error *err) { return native_entry_impl(pm, id, dll_path, cap, 1, err); }

/* D-05 (v1.2.0): the host trust gate is A's public bbf_pkg_trust_gate (src/app/bbf_pkg_gate.c), a pure adapter over
 * bbf_pkg_native_entry + bbf_pkg_active. D's former private bbf_pkg__trust_gate was removed. */

int bbf_pkg__unpin_project(bbf_pkgmgr *pm, const char *project_id) {
    cJSON *pins;
    int i, n;
    if (!pkg_handle_live(pm) || !project_id) return BBF_E_ARG;
    pins = cJSON_GetObjectItemCaseSensitive(pm->reg, "pins");
    n = cJSON_GetArraySize(pins);
    for (i = n - 1; i >= 0; i--) {
        const cJSON *pp = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(pins, i), "project");
        if (cJSON_IsString(pp) && !strcmp(pp->valuestring, project_id)) cJSON_DeleteItemFromArray(pins, i);
    }
    return pkg_reg_save(pm, NULL);
}
