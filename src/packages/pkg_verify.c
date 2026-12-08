/* Contract v1.3.0 (PH02-CR-003) adoption: installed-version membership decisions, three-valued signed-inventory
 * verification (CR3-02, fixes F-39), REQ D-09 storage binding, REQ D-10 pin reconciliation and registry restore, and
 * the holder path for verified workspace pins. Owner: D-PACKAGES.
 *
 * D never opens SQLite: membership is read and written only through bbf_pkgreg (bbf_pkgreg_commit_ex,
 * bbf_pkgreg_installed, bbf_pkgreg_membership_json), pins only through bbf_storage_ext.h.
 *
 * INDETERMINATE versions are kept in memory only (pm->indet): their files and document entries are never touched; the
 * persistent facts are "membership set INVALID" (membership builds) and the verify-required marker, so every later open
 * re-derives them. They are never active, loadable, pinnable or removable, and are retried after a successful trust
 * insertion, at the next open and before any operation on that version (pkg_indet_gate). */
#include "pkg_internal.h"
#include <stdio.h>
#include <string.h>
#if PKG_BACKEND_PKGREG
#include "bbf/bbf_pkgreg.h"
#endif
#if defined(BBF_PKG_HAVE_STORAGE_EXT) && BBF_PKG_HAVE_STORAGE_EXT
#include "bbf/bbf_storage_ext.h"
#endif

static void vkey(char *out, size_t cap, const char *id, const char *ver) { snprintf(out, cap, "%s@%s", id, ver); }
static void marker_path(const char *root, char *out, size_t cap) { if (bbf_path_join(out, cap, root, "verify-required") != BBF_OK) out[0] = 0; }

int pkg_is_indet(const bbf_pkgmgr *pm, const char *id, const char *ver) {
    char k[PKG_ID_MAX + PKG_VER_MAX + 2];
    if (!pm || !pm->indet || !id || !ver) return 0;
    vkey(k, sizeof k, id, ver);
    return cJSON_GetObjectItemCaseSensitive(pm->indet, k) != NULL;
}
static void indet_set(bbf_pkgmgr *pm, const char *id, const char *ver, const char *why) {
    char k[PKG_ID_MAX + PKG_VER_MAX + 2];
    if (!pm->indet) pm->indet = cJSON_CreateObject();
    vkey(k, sizeof k, id, ver);
    cJSON_DeleteItemFromObjectCaseSensitive(pm->indet, k);
    cJSON_AddStringToObject(pm->indet, k, why ? why : "");
}
static void indet_clear(bbf_pkgmgr *pm, const char *id, const char *ver) {
    char k[PKG_ID_MAX + PKG_VER_MAX + 2];
    if (!pm->indet) return;
    vkey(k, sizeof k, id, ver);
    cJSON_DeleteItemFromObjectCaseSensitive(pm->indet, k);
}

/* ------------------------------------------------------------------ membership reads */
#if PKG_MEMBERSHIP
static cJSON *membership(bbf_pkgmgr *pm) {
    char *s = pm->rg ? bbf_pkgreg_membership_json(pm->rg, NULL) : NULL;
    cJSON *j = s ? cJSON_Parse(s) : NULL;
    bbf_free(s);
    if (!cJSON_IsObject(j)) { cJSON_Delete(j); return NULL; }
    pm->membership_valid = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j, "valid"));
    return j;
}
#endif
int pkg_member(bbf_pkgmgr *pm, const char *id, const char *ver) {
#if PKG_MEMBERSHIP
    cJSON *j = membership(pm), *x;
    int r = 0;
    if (!j) return BBF_E_IO;
    cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(j, "installed")) {
        const cJSON *a = cJSON_GetObjectItemCaseSensitive(x, "package_id"), *b = cJSON_GetObjectItemCaseSensitive(x, "version");
        if (cJSON_IsString(a) && cJSON_IsString(b) && !strcmp(a->valuestring, id) && bbf_version_identical(b->valuestring, ver)) r = 1;
    }
    cJSON_Delete(j);
    return r;
#else
    (void)pm; (void)id; (void)ver;
    return 0;   /* no membership in this configuration: nothing to add or remove */
#endif
}
static int set_valid(bbf_pkgmgr *pm) {   /* 1 VALID, 0 INVALID, < 0 unreadable; always 1 without membership */
#if PKG_MEMBERSHIP
    cJSON *j = membership(pm);
    int v;
    if (!j) return BBF_E_IO;
    v = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j, "valid"));
    cJSON_Delete(j);
    return v;
#else
    (void)pm;
    return 1;
#endif
}

/* ------------------------------------------------------------------ three-valued verification (CR3-02) */
static int read_outcome(int rc) { return rc == BBF_E_NOT_FOUND ? PKG_V_INVALID : PKG_V_INDETERMINATE; }

static int inventory3(const pkg_manifest *m, const char *payload_dir, bbf_error *err) {
    int i;
    for (i = 0; i < m->nfiles; i++) {
        char p[PKG_PATH_MAX], h[65];
        uint64_t n = 0;
        int rc;
        if (bbf_path_join(p, sizeof p, payload_dir, m->files[i].path) != BBF_OK) { bbf_err(err, BBF_E_VERIFY, "pkg", "path too long"); return PKG_V_INVALID; }
        if ((rc = pkg_path_local(p, "installed file", err)) != BBF_OK) return rc == BBF_E_NOT_FOUND ? PKG_V_INVALID : PKG_V_INDETERMINATE;
        rc = bbf_sha256_file(p, h, &n);
        if (rc != BBF_OK) {
            bbf_err(err, rc == BBF_E_NOT_FOUND ? BBF_E_VERIFY : rc, "pkg", "%s@%s: %s %s (%s)", m->id, m->version, m->files[i].path,
                    rc == BBF_E_NOT_FOUND ? "missing" : "cannot be read now", bbf_status_name(rc));
            return read_outcome(rc);
        }
        if (n != m->files[i].bytes || strcmp(h, m->files[i].sha256)) {
            bbf_err(err, BBF_E_VERIFY, "pkg", "%s@%s: %s does not match the signed inventory", m->id, m->version, m->files[i].path);
            return PKG_V_INVALID;
        }
    }
    return PKG_V_VERIFIED;
}

int pkg_verify3(bbf_pkgmgr *pm, const char *id, const char *ver, bbf_error *err) {
    char d[PKG_PATH_MAX], p[PKG_PATH_MAX], pl[PKG_PATH_MAX], *mb = NULL, *sb = NULL;
    size_t mn = 0, sn = 0;
    pkg_manifest m;
    int rc, o = PKG_V_INVALID;
    pkg_store_dir(pm, id, ver, d, sizeof d);
    if (!d[0] || bbf_path_join(p, sizeof p, d, "manifest.json") != BBF_OK) { bbf_err(err, BBF_E_VERIFY, "pkg", "%s@%s: path too long", id, ver); return PKG_V_INVALID; }
    if ((rc = bbf_read_file(p, &mb, &mn)) != BBF_OK) {
        bbf_err(err, rc == BBF_E_NOT_FOUND ? BBF_E_VERIFY : rc, "pkg", "%s@%s: manifest %s", id, ver, rc == BBF_E_NOT_FOUND ? "missing" : "unreadable now");
        return read_outcome(rc);
    }
    bbf_path_join(p, sizeof p, d, "manifest.sig");
    if ((rc = bbf_read_file(p, &sb, &sn)) != BBF_OK || !sb || memchr(sb, 0, sn)) {
        bbf_free(mb);
        bbf_free(sb);
        if (rc == BBF_OK) { bbf_err(err, BBF_E_VERIFY, "pkg", "%s@%s: malformed signature file", id, ver); return PKG_V_INVALID; }
        bbf_err(err, rc == BBF_E_NOT_FOUND ? BBF_E_VERIFY : rc, "pkg", "%s@%s: signature %s", id, ver, rc == BBF_E_NOT_FOUND ? "missing" : "unreadable now");
        return read_outcome(rc);
    }
    rc = pkg_manifest_parse(mb, mn, &m, err);
    if (rc == BBF_OK && (strcmp(m.id, id) || !bbf_version_identical(m.version, ver))) {
        pkg_manifest_free(&m);
        rc = bbf_err(err, BBF_E_VERIFY, "pkg", "%s@%s: installed manifest identity mismatch", id, ver);
    }
    if (rc != BBF_OK) { bbf_free(mb); bbf_free(sb); return PKG_V_INVALID; }   /* malformed manifest: definitive */
    rc = pkg_trust_verify3(&pm->trust, PKG_DOMAIN_MANIFEST, mb, mn, sb, pkg_allow_bit_for_class(m.cls), NULL, 0, &o, err);
    bbf_free(mb);
    bbf_free(sb);
    bbf_path_join(pl, sizeof pl, d, "payload");
    if (rc == BBF_OK) o = inventory3(&m, pl, err);
    else if (o == PKG_V_VERIFIED) o = PKG_V_INDETERMINATE;     /* never treat an unexplained failure as success */
    else if (o == PKG_V_INDETERMINATE) {
        /* trust cannot decide now; missing/partial files or an inventory hash mismatch are still DEFINITIVE (CR3-02:
         * "proven bad independently of trust readiness") */
        bbf_error ie;
        bbf_err_clear(&ie);
        if (inventory3(&m, pl, &ie) == PKG_V_INVALID) { o = PKG_V_INVALID; if (err) *err = ie; }
    }
    pkg_manifest_free(&m);
    return o;
}

/* ------------------------------------------------------------------ membership pass */
static int finalize(bbf_pkgmgr *pm, bbf_error *err) {
    char mk[PKG_PATH_MAX];
    if (pm->indet && cJSON_GetArraySize(pm->indet) > 0) return BBF_OK;
    if (PKG_MEMBERSHIP && set_valid(pm) != 1) {
        pkg_commit c;
        int rc;
        memset(&c, 0, sizeof c);
        c.m_valid = 1;
        if ((rc = pkg_reg_commit(pm, &c, err)) != BBF_OK) return rc;
    }
    marker_path(pm->root, mk, sizeof mk);
    if (mk[0] && bbf_exists(mk)) { bbf_remove(mk); pkg_report(pm, "inventory verification complete: membership valid, marker removed (post-restore verification done)"); }
    return BBF_OK;
}

int pkg_membership_pass(bbf_pkgmgr *pm, int force_reset, bbf_error *err) {
    char mk[PKG_PATH_MAX];
    int marker, valid, nver = 0, nok = 0, nbad = 0, nind = 0, rc = BBF_OK, i;
    cJSON *pk, *p, *ok;
    if (!PKG_MEMBERSHIP) force_reset = 0;   /* D11-8 reset + re-populate concerns the membership set only */
    marker_path(pm->root, mk, sizeof mk);
    marker = mk[0] && bbf_exists(mk);
    valid = set_valid(pm);
    if (valid < 0) return bbf_err(err, BBF_E_IO, "pkg", "installed-version membership cannot be read; package manager not opened");
    if (!marker && !force_reset && valid == 1) return BBF_OK;
    cJSON_Delete(pm->indet);
    pm->indet = cJSON_CreateObject();
    ok = cJSON_CreateArray();
    pk = cJSON_GetObjectItemCaseSensitive(pm->reg, "packages");
    cJSON_ArrayForEach(p, pk) {
        cJSON *v;
        cJSON_ArrayForEach(v, cJSON_GetObjectItemCaseSensitive(p, "versions")) {
            const cJSON *st = cJSON_GetObjectItemCaseSensitive(v, "state");
            bbf_error e2;
            int o;
            nver++;
            if (!cJSON_IsString(st) || strcmp(st->valuestring, "installed")) continue;   /* broken / removing: never members */
            if (pkg_reg_fenced(pm, p->string, v->string) != 0) continue;
            bbf_err_clear(&e2);
            o = pkg_verify3(pm, p->string, v->string, &e2);
            if (o == PKG_V_VERIFIED) {
                cJSON *x = cJSON_CreateArray();
                cJSON_AddItemToArray(x, cJSON_CreateString(p->string));
                cJSON_AddItemToArray(x, cJSON_CreateString(v->string));
                cJSON_AddItemToArray(ok, x);
                nok++;
            } else if (o == PKG_V_INVALID) {
                cJSON_ReplaceItemInObjectCaseSensitive(v, "state", cJSON_CreateString("broken"));
                pkg_report(pm, "%s@%s fails signed-inventory verification (%s): marked not installed (broken)", p->string, v->string, e2.message);
                nbad++;
            } else {
                indet_set(pm, p->string, v->string, e2.message);
                pkg_report(pm, "%s@%s verification pending (%s): untouched, inactive, not a member", p->string, v->string, e2.message);
                nind++;
            }
        }
    }
    {   /* commit outcomes: first commit carries the document and the reset; then one membership add per commit */
        int n = cJSON_GetArraySize(ok), first = 1;
        if (PKG_MEMBERSHIP || nbad) {
            for (i = 0; i < (n ? n : 1); i++) {
                pkg_commit c;
                cJSON *x = n ? cJSON_GetArrayItem(ok, i) : NULL;
                memset(&c, 0, sizeof c);
                c.doc = first;
                c.m_reset = first && PKG_MEMBERSHIP;
                if (x) { c.madd_id = cJSON_GetArrayItem(x, 0)->valuestring; c.madd_ver = cJSON_GetArrayItem(x, 1)->valuestring; }
                c.m_valid = PKG_MEMBERSHIP && !nind && i == (n ? n : 1) - 1;
                if (!PKG_MEMBERSHIP) { c.madd_id = NULL; if (!first) break; }
                if ((rc = pkg_reg_commit(pm, &c, err)) != BBF_OK) break;
                first = 0;
            }
        }
    }
    cJSON_Delete(ok);
    if (rc != BBF_OK) {
        pkg_report(pm, "recording verification outcomes failed (%s): marker kept", err ? err->message : "");
        return rc;
    }
    if (!nind && marker && mk[0]) { bbf_remove(mk); pkg_report(pm, "post-restore verification done"); }
    pkg_report(pm, "inventory verification%s: %d version(s), %d verified, %d broken, %d pending%s", force_reset ? " (reset)" : "",
               nver, nok, nbad, nind, nind ? " (membership stays INVALID until trust is available)" : "");
    (void)valid;
    return BBF_OK;
}

int pkg_indet_gate(bbf_pkgmgr *pm, const char *id, const char *ver, bbf_error *err) {
    int o;
    if (!pkg_is_indet(pm, id, ver)) return BBF_OK;
    o = pkg_verify3(pm, id, ver, err);
    if (o == PKG_V_INDETERMINATE)
        return bbf_err(err, BBF_E_STATE, "pkg", "%s@%s: verification pending (%s): not usable until it can be decided", id, ver, err ? err->message : "");
    indet_clear(pm, id, ver);
    if (o == PKG_V_INVALID) {
        pkg_set_state(pm, id, ver, "broken");
        pkg_report(pm, "%s@%s proven invalid on retry: broken", id, ver);
        finalize(pm, NULL);
        return bbf_err(err, BBF_E_VERIFY, "pkg", "%s@%s fails signed-inventory verification: broken", id, ver);
    }
    if (pkg_member(pm, id, ver) == 0 && pkg_reg_fenced(pm, id, ver) == 0) {
        pkg_commit c;
        memset(&c, 0, sizeof c);
        c.madd_id = id;
        c.madd_ver = ver;
        c.m_valid = PKG_MEMBERSHIP && (!pm->indet || cJSON_GetArraySize(pm->indet) == 0);
        if (PKG_MEMBERSHIP) {
            int rc = pkg_reg_commit(pm, &c, err);
            if (rc != BBF_OK) { indet_set(pm, id, ver, "recording the outcome failed"); return bbf_err(err, BBF_E_STATE, "pkg", "%s@%s: verified, but recording it failed", id, ver); }
        }
    }
    pkg_report(pm, "%s@%s verified on retry", id, ver);
    finalize(pm, NULL);
    if (err) bbf_err_clear(err);
    return BBF_OK;
}

int pkg_trust_changed(bbf_pkgmgr *pm) {
    cJSON *keys, *k;
    if (!pm || !pm->indet || !cJSON_GetArraySize(pm->indet)) return BBF_OK;
    keys = cJSON_CreateArray();
    cJSON_ArrayForEach(k, pm->indet) cJSON_AddItemToArray(keys, cJSON_CreateString(k->string));
    cJSON_ArrayForEach(k, keys) {
        char id[PKG_ID_MAX + PKG_VER_MAX + 2], *at;
        bbf_error e2;
        bbf_strlcpy(id, k->valuestring, sizeof id);
        if (!(at = strchr(id, '@'))) continue;
        *at = 0;
        pkg_indet_gate(pm, id, at + 1, &e2);
    }
    cJSON_Delete(keys);
    return BBF_OK;
}

/* ------------------------------------------------------------------ REQ D-09 */
int bbf_pkg_bind_storage(bbf_pkgmgr *pm, const bbf_store_config *cfg, bbf_error *err) {
    const char *r[3];
    int i, rc;
    if (!pkg_handle_live(pm)) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
    if (!cfg) return bbf_err(err, BBF_E_ARG, "pkg", "NULL storage configuration");
    if (cfg->abi != 1 || cfg->size < (uint32_t)sizeof(bbf_store_config)) return bbf_err(err, BBF_E_INCOMPATIBLE, "pkg", "storage configuration abi/size");
    r[0] = cfg->user_root; r[1] = cfg->backups_root; r[2] = cfg->temp_root;
    for (i = 0; i < 3; i++) {
        if (!r[i] || !*r[i]) return bbf_err(err, BBF_E_ARG, "pkg", "storage configuration: empty root");
        if (strlen(r[i]) >= PKG_PATH_MAX) return bbf_err(err, BBF_E_ARG, "pkg", "storage configuration: root too long");
        if ((rc = pkg_path_local(r[i], "storage root", err)) != BBF_OK) return rc;
    }
    if (pm->storage_bound) {
        if (!strcmp(pm->s_user, r[0]) && !strcmp(pm->s_backups, r[1]) && !strcmp(pm->s_temp, r[2])) return BBF_OK;   /* idempotent */
        return bbf_err(err, BBF_E_STATE, "pkg", "already bound to other storage roots (nothing changed)");
    }
    bbf_strlcpy(pm->s_user, r[0], sizeof pm->s_user);
    bbf_strlcpy(pm->s_backups, r[1], sizeof pm->s_backups);
    bbf_strlcpy(pm->s_temp, r[2], sizeof pm->s_temp);
    memset(&pm->scfg, 0, sizeof pm->scfg);
    pm->scfg.abi = 1;
    pm->scfg.size = (uint32_t)sizeof pm->scfg;
    pm->scfg.user_root = pm->s_user;
    pm->scfg.backups_root = pm->s_backups;
    pm->scfg.temp_root = pm->s_temp;
    pm->storage_bound = 1;
    return BBF_OK;
}

/* ------------------------------------------------------------------ REQ D-10: pin reconciliation (D11-6/D11-9) */
const char *pkg_pin_reason(bbf_pkgmgr *pm, const char *id, const char *ver, int registry_ok) {
    const cJSON *v, *st;
    int f;
    if (!id || !ver || !pkg_id_valid(id) || !bbf_version_package_valid(ver)) return "invalid_identity";
    if (!registry_ok) return "not_installed";                      /* unreadable registry: fail closed */
    f = pkg_reg_fenced(pm, id, ver);
    if (f == 1) return "fenced";
    if (f < 0) return "not_installed";
    if (pkg_is_indet(pm, id, ver)) return "verification_pending";
    v = pkg_reg_ver(pm, id, ver);
    st = v ? cJSON_GetObjectItemCaseSensitive(v, "state") : NULL;
#if PKG_MEMBERSHIP
    {
        int r = bbf_pkgreg_installed(pm->rg, id, ver);             /* fresh read; the pin's "installed" key is never used */
        if (r == 1) return NULL;
        if (r == BBF_E_STATE) return "verification_pending";       /* INVALID set (CR3-05) */
        if (r < 0) return "not_installed";
        return v && cJSON_IsString(st) && !strcmp(st->valuestring, "broken") ? "broken" : "not_installed";
    }
#else
    {
        char mk[PKG_PATH_MAX];
        marker_path(pm->root, mk, sizeof mk);
        if (mk[0] && bbf_exists(mk)) return "verification_pending";
    }
    if (!v) return "not_installed";                                /* an absent fence proves nothing */
    if (!cJSON_IsString(st) || strcmp(st->valuestring, "installed")) return "broken";
    return NULL;
#endif
}

static int reconcile(bbf_pkgmgr *pm, const char *pins_json, cJSON **stale, int *nok, bbf_error *err) {
    cJSON *in, *x;
    int regok;
    bbf_error e2;
    *stale = NULL;
    *nok = 0;
    in = cJSON_Parse(pins_json);
    if (!cJSON_IsArray(in)) { cJSON_Delete(in); return bbf_err(err, BBF_E_FORMAT, "pkg", "pin list is not a JSON array"); }
    regok = pkg_reg_load(pm, &e2) == BBF_OK;                       /* fresh document */
    *stale = cJSON_CreateArray();
    cJSON_ArrayForEach(x, in) {
        const cJSON *pid = cJSON_GetObjectItemCaseSensitive(x, "id"), *pk = cJSON_GetObjectItemCaseSensitive(x, "package_id"),
                    *pv = cJSON_GetObjectItemCaseSensitive(x, "version"), *rel = cJSON_GetObjectItemCaseSensitive(x, "released_ms"),
                    *st = cJSON_GetObjectItemCaseSensitive(x, "state");
        const char *why;
        if (cJSON_IsObject(x) && ((rel && !cJSON_IsNull(rel)) || (cJSON_IsString(st) && !strcmp(st->valuestring, "released")))) continue;
        why = pkg_pin_reason(pm, cJSON_IsString(pk) ? pk->valuestring : NULL, cJSON_IsString(pv) ? pv->valuestring : NULL, regok);
        if (!why) { (*nok)++; continue; }
        {
            cJSON *o = cJSON_CreateObject();
            cJSON_AddStringToObject(o, "pin_id", cJSON_IsString(pid) ? pid->valuestring : "");
            cJSON_AddStringToObject(o, "package_id", cJSON_IsString(pk) ? pk->valuestring : "");
            cJSON_AddStringToObject(o, "version", cJSON_IsString(pv) ? pv->valuestring : "");
            cJSON_AddStringToObject(o, "reason", why);
            cJSON_AddItemToArray(*stale, o);
        }
    }
    cJSON_Delete(in);
    return BBF_OK;
}

int bbf_pkg_reconcile_pins(bbf_pkgmgr *pm, const char *pin_list_json, char **report_json, bbf_error *err) {
    cJSON *stale, *out;
    char *s;
    int nok, rc;
    if (report_json) *report_json = NULL;
    if (!pkg_handle_live(pm) || !pin_list_json || !report_json) return bbf_err(err, BBF_E_ARG, "pkg", "bad arguments");
    if ((rc = reconcile(pm, pin_list_json, &stale, &nok, err)) != BBF_OK) return rc;
    out = cJSON_CreateObject();
    cJSON_AddItemToObject(out, "stale", stale);
    cJSON_AddNumberToObject(out, "ok", nok);
    s = cJSON_PrintUnformatted(out);
    cJSON_Delete(out);
    if (!s) return bbf_err(err, BBF_E_INTERNAL, "pkg", "serialisation failed");
    *report_json = bbf_strdup(s);
    cJSON_free(s);
    return *report_json ? BBF_OK : bbf_err(err, BBF_E_INTERNAL, "pkg", "out of memory");
}

/* D-internal compatibility entry (E's qa_registry_real uses it): array of stale pins, reason "invalid" for a bad
 * identity, everything else as the public entry */
int bbf_pkg__reconcile_pins(bbf_pkgmgr *pm, const char *pins_json, char **stale_json, int *nstale, bbf_error *err) {
    cJSON *stale, *x;
    char *s;
    int nok, rc;
    if (stale_json) *stale_json = NULL;
    if (nstale) *nstale = 0;
    if (!pkg_handle_live(pm) || !pins_json || !stale_json) return bbf_err(err, BBF_E_ARG, "pkg", "bad arguments");
    if ((rc = reconcile(pm, pins_json, &stale, &nok, err)) != BBF_OK) return rc;
    cJSON_ArrayForEach(x, stale) {
        const cJSON *r = cJSON_GetObjectItemCaseSensitive(x, "reason");
        if (cJSON_IsString(r) && !strcmp(r->valuestring, "invalid_identity")) cJSON_ReplaceItemInObjectCaseSensitive(x, "reason", cJSON_CreateString("invalid"));
    }
    if (nstale) *nstale = cJSON_GetArraySize(stale);
    s = cJSON_PrintUnformatted(stale);
    cJSON_Delete(stale);
    *stale_json = bbf_strdup(s ? s : "[]");
    cJSON_free(s);
    return BBF_OK;
}

/* ------------------------------------------------------------------ REQ D-10: packages.db restore (D11-7, CR3-01) */
int pkg_registry_restore_root(const char *packages_root, const char *backup_path, bbf_error *err) {
#if PKG_BACKEND_PKGREG
    bbf_pkgreg *r;
    char *j, *f, mk[PKG_PATH_MAX];
    int open_items, rc;
    if (!packages_root || !*packages_root || !backup_path || !*backup_path) return bbf_err(err, BBF_E_ARG, "pkg", "bad arguments");
    if (pkg_live_on_root(packages_root)) return bbf_err(err, BBF_E_BUSY, "pkg", "a package manager is open on this registry: close it first (nothing changed)");
    r = bbf_pkgreg_open(packages_root, NULL, err);
    if (!r) return err && err->code ? err->code : BBF_E_UNAVAILABLE;
    j = bbf_pkgreg_journal_json(r, err);
    f = bbf_pkgreg_fences_json(r, err);
    open_items = !j || !f || strcmp(j, "[]") || strcmp(f, "[]");
    bbf_free(j);
    bbf_free(f);
    bbf_pkgreg_close(r);
    if (open_items) return bbf_err(err, BBF_E_STATE, "pkg", "package removals are in progress (journal/fences open): restore refused; open the package manager once to finish them");
    marker_path(packages_root, mk, sizeof mk);
    if (!mk[0]) return bbf_err(err, BBF_E_ARG, "pkg", "path too long");
    if ((rc = bbf_write_file_atomic(mk, "restore\n", 8)) != BBF_OK) return bbf_err(err, rc, "pkg", "cannot record the verification step");
    /* bbf_pkg.h: on failure the marker stays (the next open verifies anyway: harmless, never skips a verification) */
    return bbf_pkgreg_restore(packages_root, backup_path, err);
#else
    (void)packages_root; (void)backup_path;
    return bbf_err(err, BBF_E_UNSUPPORTED, "pkg", "registry restore needs packages.db (DEC-011 storage implementation not in this build)");
#endif
}

int bbf_pkg_registry_restore(const bbf_pkg_config *cfg, const char *backup_path, bbf_error *err) {
    int rc;
    if (!cfg) return bbf_err(err, BBF_E_ARG, "pkg", "NULL config");
    if (cfg->abi != 1 || cfg->size < (uint32_t)sizeof(bbf_pkg_config)) return bbf_err(err, BBF_E_INCOMPATIBLE, "pkg", "config abi/size");
    if (!cfg->packages_root || !*cfg->packages_root || strlen(cfg->packages_root) > 700 || !backup_path || !*backup_path)
        return bbf_err(err, BBF_E_ARG, "pkg", "config incomplete or no backup");
    if ((rc = pkg_path_local(cfg->packages_root, "packages_root", err)) != BBF_OK) return rc;
    if ((rc = pkg_path_local(backup_path, "registry backup", err)) != BBF_OK) return rc;
    return pkg_registry_restore_root(cfg->packages_root, backup_path, err);
}

int bbf_pkg__registry_restore(const char *packages_root, const char *backup_path, bbf_error *err) {
    return pkg_registry_restore_root(packages_root, backup_path, err);
}

/* ------------------------------------------------------------------ CR-003 D-3: verified workspace pins */
#if defined(BBF_PKG_HAVE_STORAGE_EXT) && BBF_PKG_HAVE_STORAGE_EXT
static int installed_now(bbf_pkgmgr *pm, const char *id, const char *ver) {
    bbf_error e2;
    const cJSON *v, *st;
    if (pkg_reg_load(pm, &e2) != BBF_OK || pkg_is_indet(pm, id, ver) || pkg_reg_fenced(pm, id, ver) != 0) return 0;
    v = pkg_reg_ver(pm, id, ver);
    st = v ? cJSON_GetObjectItemCaseSensitive(v, "state") : NULL;
    if (!cJSON_IsString(st) || strcmp(st->valuestring, "installed")) return 0;
#if PKG_MEMBERSHIP
    return bbf_pkgreg_installed(pm->rg, id, ver) == 1;
#else
    return 1;
#endif
}

int bbf_pkg__pin_installed(bbf_pkgmgr *pm, struct bbf_store *s, const bbf_scope *sc, const char *holder_kind,
                           const char *holder_id, const char *id, const char *ver, char out_pin_id[37], bbf_error *err) {
    int rc;
    if (out_pin_id) out_pin_id[0] = 0;
    if (!pkg_handle_live(pm) || !s || !sc || !out_pin_id || !id || !ver) return bbf_err(err, BBF_E_ARG, "pkg", "bad arguments");
    if ((rc = pkg_indet_gate(pm, id, ver, err)) != BBF_OK) return BBF_E_STATE;
    if (!installed_now(pm, id, ver)) return bbf_err(err, BBF_E_STATE, "pkg", "%s@%s is not installed: not pinnable", id, ver);
#if defined(BBF_PKG_HAVE_PIN_VERIFIED) && BBF_PKG_HAVE_PIN_VERIFIED
    return bbf_pin_add_verified(s, sc, holder_kind, holder_id, id, ver, out_pin_id, err);
#else
    /* INTERIM (only while storage lacks bbf_pin_add_verified, CR-003 D-3): legacy fence-consistent pin, then a fresh
     * registry read AFTER the durable pin commit; not installed -> release the pin again, BBF_E_STATE */
    if ((rc = bbf_pin_add(s, sc, holder_kind, holder_id, id, ver, out_pin_id, err)) != BBF_OK) { out_pin_id[0] = 0; return rc; }
    if (!installed_now(pm, id, ver)) {
        bbf_pin_release(s, sc, out_pin_id, NULL);
        out_pin_id[0] = 0;
        return bbf_err(err, BBF_E_STATE, "pkg", "%s@%s is not installed (post-pin re-check): pin released", id, ver);
    }
    return BBF_OK;
#endif
}
#endif
