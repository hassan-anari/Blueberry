/* Transactional install / offline import / remove / rollback / verify / native entry. Owner: D-PACKAGES.
 * Provenance: PR #9 spikes/unified_foundation/src/core/bbf_pkg.c verify_inventory/fetch_blob/install_from_manifest/
 * bbf_pkg_install/bbf_pkg_import/dependents/pins_of/bbf_pkg_remove/bbf_pkg_rollback/bbf_pkg_verify/
 * bbf_pkg_native_entry @ e078bf7. Phase 02 changes: single archive per package verified by SHA-256 + size before
 * extraction (PR #9 fetched loose blobs), extraction count/size must equal the signed inventory exactly, disk-space
 * preflight, cooperative cancel at every stage, write-ahead journal around the store move, downgrade floor,
 * immutable store/<id>/<version> (an installed version is never modified, only added or removed whole),
 * dependents + pins + loaded checks before removal, failed closure rolled back (no partial activation),
 * signature re-check against the current trust store (revocation) on verify and native entry. */
#include "pkg_internal.h"
#include "bbf/bbf_host.h"
#include <stdio.h>
#include <string.h>

int pkg_verify_inventory(const pkg_manifest *m, const char *payload_dir, int exact, bbf_error *err) {
    int i;
    (void)exact;
    for (i = 0; i < m->nfiles; i++) {
        char p[PKG_PATH_MAX], h[65];
        uint64_t n = 0;
        int rc;
        if (bbf_path_join(p, sizeof p, payload_dir, m->files[i].path) != BBF_OK) return bbf_err(err, BBF_E_ARG, "pkg", "path too long");
        if ((rc = pkg_path_local(p, "installed file", err)) != BBF_OK) return rc;
        rc = bbf_sha256_file(p, h, &n);
        if (rc != BBF_OK) return bbf_err(err, BBF_E_VERIFY, "pkg", "%s@%s: %s missing (%s)", m->id, m->version, m->files[i].path, bbf_status_name(rc));
        if (n != m->files[i].bytes || strcmp(h, m->files[i].sha256))
            return bbf_err(err, BBF_E_VERIFY, "pkg", "%s@%s: %s does not match the signed inventory", m->id, m->version, m->files[i].path);
    }
    return BBF_OK;
}

int pkg_load_installed(bbf_pkgmgr *pm, const char *id, const char *ver, pkg_manifest *m, char *dir, size_t dcap, bbf_error *err) {
    char d[PKG_PATH_MAX], p[PKG_PATH_MAX], *mb = NULL, *sb = NULL;
    size_t mn = 0, sn = 0;
    int rc;
    unsigned need;
    pkg_store_dir(pm, id, ver, d, sizeof d);
    if (dir) bbf_strlcpy(dir, d, dcap);
    bbf_path_join(p, sizeof p, d, "manifest.json");
    if ((rc = bbf_read_file(p, &mb, &mn)) != BBF_OK) return bbf_err(err, BBF_E_VERIFY, "pkg", "%s@%s: manifest missing", id, ver);
    bbf_path_join(p, sizeof p, d, "manifest.sig");
    if ((rc = bbf_read_file(p, &sb, &sn)) != BBF_OK) { bbf_free(mb); return bbf_err(err, BBF_E_VERIFY, "pkg", "%s@%s: signature missing", id, ver); }
    rc = pkg_manifest_parse(mb, mn, m, err);
    if (rc == BBF_OK && (strcmp(m->id, id) || !bbf_version_identical(m->version, ver))) { pkg_manifest_free(m); rc = bbf_err(err, BBF_E_VERIFY, "pkg", "installed manifest identity mismatch"); }
    if (rc == BBF_OK) {
        need = pkg_allow_bit_for_class(m->cls);
        rc = pkg_trust_verify(&pm->trust, PKG_DOMAIN_MANIFEST, mb, mn, sb, need, NULL, 0, err);
        if (rc != BBF_OK) pkg_manifest_free(m);
    }
    bbf_free(mb);
    bbf_free(sb);
    return rc;
}

/* state change + membership in ONE commit (CR-003): "broken" removes the version from the installed set, "installed"
 * (re-verified) adds it back when it is not fenced */
int pkg_set_state(bbf_pkgmgr *pm, const char *id, const char *ver, const char *state) {
    cJSON *v = pkg_reg_ver(pm, id, ver);
    pkg_commit c;
    int mem;
    if (!v) return BBF_E_NOT_FOUND;
    cJSON_ReplaceItemInObjectCaseSensitive(v, "state", cJSON_CreateString(state));
    memset(&c, 0, sizeof c);
    c.doc = 1;
    mem = pkg_member(pm, id, ver);
    if (!strcmp(state, "installed")) { if (mem == 0 && pkg_reg_fenced(pm, id, ver) == 0) { c.madd_id = id; c.madd_ver = ver; } }
    else if (mem == 1) { c.mrem_id = id; c.mrem_ver = ver; }
    return pkg_reg_commit(pm, &c, NULL);
}

/* fetch (or reuse) the archive into the content-addressed download cache and verify it */
static int obtain_archive(bbf_pkgmgr *pm, const pkg_manifest *m, const char *base, const bbf_progress *pr, char *out, size_t cap, bbf_error *err) {
    char part[PKG_PATH_MAX + 8], url[PKG_PATH_MAX], h[65];
    uint64_t n = 0;
    int rc;
    if (bbf_path_join(out, cap, pm->dl, m->archive_sha256) != BBF_OK) return bbf_err(err, BBF_E_ARG, "pkg", "path too long");
    if ((rc = pkg_path_local(out, "download cache", err)) != BBF_OK) return rc;
    if (bbf_exists(out)) {
        if (bbf_sha256_file(out, h, &n) == BBF_OK && n == m->archive_bytes && !strcmp(h, m->archive_sha256)) return BBF_OK;  /* cached valid */
        bbf_remove(out);
    }
    if ((rc = pkg_url_join(base, m->archive_url, url, sizeof url)) != BBF_OK) return bbf_err(err, rc, "pkg", "archive URL rejected");
    if ((rc = bbf_net_url_policy(url, err)) != BBF_OK) return rc;
    snprintf(part, sizeof part, "%s.part", out);
    {
        volatile int never = 0;
        volatile int *cancel = pr && pr->cancel ? pr->cancel : &never;
        rc = pkg_net_download(pm->transport, url, part, bbf_exists(part), cancel, m->archive_bytes, err);
    }
    if (rc == BBF_CANCELLED || pkg_cancelled(pr)) { return bbf_err(err, BBF_CANCELLED, "pkg", "download cancelled (partial kept for resume)"); }
    if (rc != BBF_OK) return rc;   /* .part kept: an interrupted transfer resumes on explicit retry */
    if ((rc = bbf_sha256_file(part, h, &n)) != BBF_OK) return bbf_err(err, rc, "pkg", "cannot hash download");
    if (n != m->archive_bytes || strcmp(h, m->archive_sha256)) {
        bbf_remove(part);
        return bbf_err(err, BBF_E_VERIFY, "pkg", "%s@%s: downloaded archive does not match the signed hash/size", m->id, m->version);
    }
    if ((rc = bbf_rename(part, out)) != BBF_OK) return bbf_err(err, rc, "pkg", "cache rename failed");
    return BBF_OK;
}

static void reg_record(bbf_pkgmgr *pm, const pkg_manifest *m, const char *source, const char *msha, const char *signer) {
    cJSON *p = pkg_reg_pkg(pm, m->id, 1), *vs = cJSON_GetObjectItemCaseSensitive(p, "versions"), *v = cJSON_CreateObject(), *a;
    const char *act = pkg_reg_active(pm, m->id);
    cJSON *fl = cJSON_GetObjectItemCaseSensitive(p, "floor");
    int i;
    cJSON_AddStringToObject(v, "state", "installed");
    cJSON_AddStringToObject(v, "class", bbf_pkg_class_name(m->cls));
    cJSON_AddStringToObject(v, "kind", m->kind);
    cJSON_AddStringToObject(v, "source", source);
    cJSON_AddStringToObject(v, "manifest_sha256", msha);
    cJSON_AddStringToObject(v, "signer", signer);
    cJSON_AddNumberToObject(v, "disk_bytes", (double)m->unpacked_bytes);
    cJSON_AddNumberToObject(v, "installed_ms", (double)bbf_unix_ms());
    a = cJSON_AddArrayToObject(v, "capabilities");
    for (i = 0; i < m->ncaps; i++) cJSON_AddItemToArray(a, cJSON_CreateString(m->caps[i]));
    a = cJSON_AddArrayToObject(v, "dependencies");
    for (i = 0; i < m->ndeps; i++) {
        cJSON *d = cJSON_CreateObject();
        cJSON_AddStringToObject(d, "id", m->deps[i].id);
        cJSON_AddStringToObject(d, "version", m->deps[i].constraint);
        {   /* N-12 immutable binding: the exact dependency version this version was installed and verified against */
            const char *b = pkg_reg_active(pm, m->deps[i].id);
            if (b) cJSON_AddStringToObject(d, "bound", b);
        }
        cJSON_AddItemToArray(a, d);
    }
    cJSON_DeleteItemFromObjectCaseSensitive(vs, m->version);
    cJSON_AddItemToObject(vs, m->version, v);
    /* activation: a newer version becomes active; the previous stays installed (immutable, rollback target) */
    if (!act || bbf_version_cmp(m->version, act) > 0) {
        cJSON_ReplaceItemInObjectCaseSensitive(p, "previous", cJSON_CreateString(act ? act : ""));
        cJSON_ReplaceItemInObjectCaseSensitive(p, "active", cJSON_CreateString(m->version));
    }
    if (!cJSON_IsString(fl) || !fl->valuestring[0] || bbf_version_cmp(m->version, fl->valuestring) > 0)
        cJSON_ReplaceItemInObjectCaseSensitive(p, "floor", cJSON_CreateString(m->version));
}

int pkg_install_verified(bbf_pkgmgr *pm, const char *mbytes, size_t mlen, const char *sig, const char *archive_src,
                         const char *source, const bbf_progress *pr, bbf_error *err) {
    pkg_manifest m;
    pkg_tx tx;
    char signer[64], msha[65], archive[PKG_PATH_MAX], payload[PKG_PATH_MAX], p[PKG_PATH_MAX], storeid[PKG_PATH_MAX];
    int rc, i, journaled = 0;
    uint64_t freeb = 0, need;
    uint32_t nf = 0;
    uint64_t nb = 0;
    bbf_extract_limits lim;
    if ((rc = pkg_manifest_parse(mbytes, mlen, &m, err)) != BBF_OK) return rc;
    if (!sig) { pkg_manifest_free(&m); return bbf_err(err, BBF_E_UNTRUSTED, "pkg", "%s@%s is unsigned", m.id, m.version); }
    /* 1. publisher authenticity for the manifest's own class (native vs data trust are separate permissions) */
    if ((rc = pkg_trust_verify(&pm->trust, PKG_DOMAIN_MANIFEST, mbytes, mlen, sig, pkg_allow_bit_for_class(m.cls), signer, sizeof signer, err)) != BBF_OK) goto out;
    /* 2. compatibility */
    if ((rc = pkg_manifest_compatible(&m, pm->platform, pm->core_api, err)) != BBF_OK) goto out;
    /* 3. immutability / idempotence / downgrade */
    if (pkg_reg_ver(pm, m.id, m.version) && pkg_is_indet(pm, m.id, m.version) && (rc = pkg_indet_gate(pm, m.id, m.version, err)) != BBF_OK && rc != BBF_E_VERIFY)
        goto out;   /* CR3-02: install over an INDETERMINATE version is refused (BBF_E_STATE) */
    if (pkg_reg_ver(pm, m.id, m.version)) {
        cJSON *v = pkg_reg_ver(pm, m.id, m.version), *ms = cJSON_GetObjectItemCaseSensitive(v, "manifest_sha256");
        bbf_sha256_hex(mbytes, mlen, msha);
        if (cJSON_IsString(ms) && strcmp(ms->valuestring, msha))
            rc = bbf_err(err, BBF_E_CONFLICT, "pkg", "%s@%s is installed with different content: versions are immutable", m.id, m.version);
        else rc = BBF_OK;
        goto out;
    }
    /* D11-5: never (re)install a version that is being removed (fence). Unknown fence state = fenced. */
    {
        int f = pkg_reg_fenced(pm, m.id, m.version);
        if (f != 0) { rc = bbf_err(err, BBF_E_STATE, "pkg", "%s@%s is being removed (fenced%s): install refused until the removal completes", m.id, m.version, f < 0 ? ", state unknown" : ""); goto out; }
    }
    {
        cJSON *pk = pkg_reg_pkg(pm, m.id, 0), *fl = pk ? cJSON_GetObjectItemCaseSensitive(pk, "floor") : NULL;
        if (cJSON_IsString(fl) && fl->valuestring[0] && bbf_version_cmp(m.version, fl->valuestring) < 0) {
            rc = bbf_err(err, BBF_E_CONFLICT, "pkg", "%s@%s is below the installed floor %s: unauthorised downgrade refused", m.id, m.version, fl->valuestring);
            goto out;
        }
    }
    /* 4. dependencies must already be installed (the plan installs them first) */
    for (i = 0; i < m.ndeps; i++) {
        const char *a = pkg_reg_active(pm, m.deps[i].id);
        if (!a || !bbf_version_satisfies(a, m.deps[i].constraint)) {
            rc = bbf_err(err, BBF_E_DEPENDENCY, "pkg", "%s@%s needs %s %s (not installed)", m.id, m.version, m.deps[i].id, m.deps[i].constraint);
            goto out;
        }
    }
    if (pkg_cancelled(pr)) { rc = bbf_err(err, BBF_CANCELLED, "pkg", "cancelled"); goto out; }
    /* 5. disk-space preflight: payload + archive (when not already present) + margin */
    need = m.unpacked_bytes + PKG_DISK_MARGIN_BYTES;
    if (m.cls != BBF_PKG_PLACEHOLDER && !archive_src) {
        char c[PKG_PATH_MAX];
        if (bbf_path_join(c, sizeof c, pm->dl, m.archive_sha256) != BBF_OK || !bbf_exists(c)) need += m.archive_bytes;
    }
    if ((rc = pkg_free_bytes(pm, pm->root, &freeb)) != BBF_OK) { rc = bbf_err(err, rc, "pkg", "cannot query free space"); goto out; }
    if (freeb < need) {
        rc = bbf_err(err, BBF_E_DISK_FULL, "pkg", "%s@%s needs %llu bytes free, %llu available", m.id, m.version,
                     (unsigned long long)need, (unsigned long long)freeb);
        goto out;
    }
    /* 6. archive */
    pkg_progress(pr, 0.05, "download");
    if (m.cls != BBF_PKG_PLACEHOLDER) {
        if (archive_src) {
            char h[65];
            if ((rc = pkg_path_local(archive_src, "import archive", err)) != BBF_OK) goto out;
            uint64_t n = 0;
            if ((rc = bbf_sha256_file(archive_src, h, &n)) != BBF_OK) { rc = bbf_err(err, BBF_E_NOT_FOUND, "pkg", "archive missing"); goto out; }
            if (n != m.archive_bytes || strcmp(h, m.archive_sha256)) { rc = bbf_err(err, BBF_E_VERIFY, "pkg", "%s@%s: archive does not match the signed hash/size", m.id, m.version); goto out; }
            bbf_strlcpy(archive, archive_src, sizeof archive);
        } else if ((rc = obtain_archive(pm, &m, pm->catalog_base, pr, archive, sizeof archive, err)) != BBF_OK) goto out;
    }
    if (pkg_cancelled(pr)) { rc = bbf_err(err, BBF_CANCELLED, "pkg", "cancelled"); goto out; }
    /* 7. stage (journaled) */
    memset(&tx, 0, sizeof tx);
    pkg_new_txid(tx.txid);
    bbf_strlcpy(tx.op, "install", sizeof tx.op);
    bbf_strlcpy(tx.id, m.id, sizeof tx.id);
    bbf_strlcpy(tx.version, m.version, sizeof tx.version);
    bbf_strlcpy(tx.state, "begin", sizeof tx.state);
    bbf_path_join(tx.stage, sizeof tx.stage, pm->staging, tx.txid);
    pkg_store_dir(pm, m.id, m.version, tx.target, sizeof tx.target);
    if (!tx.target[0]) { rc = bbf_err(err, BBF_E_ARG, "pkg", "store path too long"); goto out; }
    if ((rc = pkg_path_local(tx.stage, "staging", err)) != BBF_OK || (rc = pkg_path_local(tx.target, "package store", err)) != BBF_OK) goto out;
    if ((rc = pkg_journal_put(pm, &tx, err)) != BBF_OK) goto out;
    journaled = 1;
    if ((rc = bbf_mkdirs(tx.stage)) != BBF_OK) { rc = bbf_err(err, rc, "pkg", "cannot create staging"); goto rollback; }
    bbf_path_join(payload, sizeof payload, tx.stage, "payload");
    pkg_progress(pr, 0.4, "extract");
    if (m.cls != BBF_PKG_PLACEHOLDER) {
        lim.max_total_bytes = m.unpacked_bytes;
        lim.max_file_bytes = 0;
        for (i = 0; i < m.nfiles; i++) if (m.files[i].bytes > lim.max_file_bytes) lim.max_file_bytes = m.files[i].bytes;
        if (!lim.max_file_bytes) lim.max_file_bytes = 1;
        if (!lim.max_total_bytes) lim.max_total_bytes = 1;
        lim.max_files = (uint32_t)m.nfiles * 2u + 64u;   /* files + their directories */
        lim.max_ratio = 1000;
        if ((rc = pkg_extract(archive, payload, &lim, m.cls == BBF_PKG_NATIVE, pr, &nf, &nb, err)) != BBF_OK) goto rollback;
        if (nf != (uint32_t)m.nfiles || nb != m.unpacked_bytes) {
            rc = bbf_err(err, BBF_E_VERIFY, "pkg", "%s@%s: archive holds %u files / %llu bytes, signed inventory %d / %llu (unexpected content)",
                         m.id, m.version, nf, (unsigned long long)nb, m.nfiles, (unsigned long long)m.unpacked_bytes);
            goto rollback;
        }
        if ((rc = pkg_verify_inventory(&m, payload, 1, err)) != BBF_OK) goto rollback;
        if (m.cls == BBF_PKG_NATIVE && pkg_is_runtime_kind(m.kind)) {   /* 1.5.0: runtime library package (CR-002) */
            pkg_runtime *rt = (pkg_runtime *)bbf_alloc(sizeof *rt);
            if (!rt) { rc = bbf_err(err, BBF_E_INTERNAL, "pkg", "out of memory"); goto rollback; }
            rc = pkg_runtime_load(pm, &m, payload, rt, err);
            bbf_free(rt);
            if (rc != BBF_OK) goto rollback;
        } else if (m.cls == BBF_PKG_NATIVE) {   /* N-12: a native package without a valid signed engine manifest never enters the store */
            pkg_engine eng;
            if ((rc = pkg_engine_load(&m, payload, &eng, err)) != BBF_OK) goto rollback;
        }
    } else if ((rc = bbf_mkdirs(payload)) != BBF_OK) goto rollback;
    bbf_path_join(p, sizeof p, tx.stage, "manifest.json");
    if ((rc = bbf_write_file_atomic(p, mbytes, mlen)) != BBF_OK) { rc = bbf_err(err, rc, "pkg", "staging write failed (%s)", bbf_status_name(rc)); goto rollback; }
    bbf_path_join(p, sizeof p, tx.stage, "manifest.sig");
    if ((rc = bbf_write_file_atomic(p, sig, strlen(sig))) != BBF_OK) { rc = bbf_err(err, rc, "pkg", "staging write failed (%s)", bbf_status_name(rc)); goto rollback; }
    if (pkg_cancelled(pr)) { rc = bbf_err(err, BBF_CANCELLED, "pkg", "cancelled before activation"); goto rollback; }
    bbf_strlcpy(tx.state, "staged", sizeof tx.state);
    if ((rc = pkg_journal_put(pm, &tx, err)) != BBF_OK) goto rollback;
    bbf_crash_point("pkg.install.staged");
    /* 8. move into the immutable store (journaled before it happens) */
    bbf_strlcpy(tx.state, "moving", sizeof tx.state);
    if ((rc = pkg_journal_put(pm, &tx, err)) != BBF_OK) goto rollback;
    bbf_path_join(storeid, sizeof storeid, pm->store, m.id);
    if ((rc = bbf_mkdirs(storeid)) != BBF_OK) { rc = bbf_err(err, rc, "pkg", "cannot create store"); goto rollback; }
    if ((rc = pkg_path_local(tx.target, "package store", err)) != BBF_OK) goto rollback;   /* immediately before the move */
    if (bbf_exists(tx.target)) bbf_rmtree(tx.target);   /* not in the registry (checked above): stale leftover */
    if ((rc = bbf_rename(tx.stage, tx.target)) != BBF_OK) { rc = bbf_err(err, rc, "pkg", "activation move failed (%s)", bbf_status_name(rc)); goto rollback; }
    bbf_crash_point("pkg.install.moved");
    /* 9. commit: registry first, then retire the journal entry */
    pkg_progress(pr, 0.9, "activate");
    bbf_sha256_hex(mbytes, mlen, msha);
    reg_record(pm, &m, source, msha, signer);
    {   /* registry + journal retirement in ONE commit (PKGREG: atomic; the commit reloads memory on failure) */
        pkg_commit c;
        memset(&c, 0, sizeof c);
        c.doc = 1;
        c.jretire = tx.txid;
        if (pkg_member(pm, m.id, m.version) != 1) { c.madd_id = m.id; c.madd_ver = m.version; }   /* installed now: member */
        if ((rc = pkg_reg_commit(pm, &c, err)) != BBF_OK) {
            bbf_rmtree(tx.target);
            goto rollback;
        }
        journaled = 0;
    }
    bbf_crash_point("pkg.install.committed");
    pkg_progress(pr, 1.0, "done");
    rc = BBF_OK;
    goto out;
rollback:
    if (bbf_exists(tx.stage)) bbf_rmtree(tx.stage);
    if (journaled) pkg_journal_del(pm, tx.txid);
out:
    pkg_manifest_free(&m);
    return rc;
}
