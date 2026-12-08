/* Registry persistence, write-ahead journal, removal fences and crash recovery. Owner: D-PACKAGES.
 *
 * D owns the MEANING of the registry document (packages/versions/states, active/previous, downgrade floor, catalogue
 * serial, revoked keys, D's legacy project pins) and of journal entries; persistence is a backend:
 *
 *   PKGREG (PH02-DEC-011, contract v1.2.0 bbf_pkgreg.h) — selected at build time when C's storage implements
 *     bbf_pkgreg (BBF_PKG_REGISTRY_PKGREG=1). <packages_root>/packages.db is opened ONLY through bbf_pkgreg; D never
 *     opens SQLite. Every change is ONE bbf_pkgreg_commit: CAS on rev + document + journal put/retire + fence set/clear
 *     atomically. Before packages.db is opened, D's legacy file journal (journal.json) is recovered and emptied, so
 *     storage's one-time legacy import of registry.json sees a consistent document (idempotent: storage imports once).
 *     There is NO JSON write path for the registry in this configuration and no fallback to it.
 *   INTERIM JSON (pre-DEC-011 builds only, i.e. while no storage implementation of bbf_pkgreg exists in the tree):
 *     registry.json + journal.json written with bbf_write_file_atomic in the order journal -> document -> retire;
 *     fences live in the document. Selected at build time, reported in bbf_pkg_list_json ("registry_backend"), never
 *     chosen at run time.
 *
 * Removal protocol (bbf_pkgreg.h, D11-1..D11-5): R1 commit {fence, journal "removing:fenced", version inactive};
 * R2 count references (registry pins + every workspace via the reference provider; any error = revert, fail closed);
 * R3 commit {version dropped, journal "removing:committed"} with the fence kept; R4 delete files, confirm they are gone,
 * then commit {retire, fence clear}. A failed/partial delete keeps journal + fence; recovery repeats R4. */
#include "pkg_internal.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#if PKG_BACKEND_PKGREG
#include "bbf/bbf_pkgreg.h"
#endif

void pkg_report(bbf_pkgmgr *pm, const char *fmt, ...) {
    size_t l = strlen(pm->report);
    va_list ap;
    if (l + 2 >= sizeof pm->report) return;
    if (l) { pm->report[l++] = ';'; pm->report[l++] = ' '; pm->report[l] = 0; }
    va_start(ap, fmt);
    vsnprintf(pm->report + l, sizeof pm->report - l, fmt, ap);
    va_end(ap);
}

void pkg_store_dir(const bbf_pkgmgr *pm, const char *id, const char *ver, char *out, size_t cap) {
    char a[PKG_PATH_MAX];
    if (bbf_path_join(a, sizeof a, pm->store, id) != BBF_OK || bbf_path_join(out, cap, a, ver) != BBF_OK) out[0] = 0;
}

const char *pkg_reg_backend_name(void) { return PKG_BACKEND_PKGREG ? "pkgreg" : "interim-json"; }

static cJSON *new_registry(void) {
    cJSON *r = cJSON_CreateObject();
    cJSON_AddNumberToObject(r, "schema", 1);
    cJSON_AddNumberToObject(r, "catalog_serial", 0);
    cJSON_AddItemToObject(r, "packages", cJSON_CreateObject());
    cJSON_AddItemToObject(r, "pins", cJSON_CreateArray());
    return r;
}

static int doc_valid(const cJSON *r) {
    return cJSON_IsObject(r) && cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(r, "packages")) &&
           cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(r, "pins"));
}

static int adopt_doc(bbf_pkgmgr *pm, const char *d, size_t n, bbf_error *err) {
    cJSON *r;
    if (!d || !n || (n == 2 && !memcmp(d, "{}", 2))) r = new_registry();
    else r = cJSON_ParseWithLength(d, n);
    if (!doc_valid(r)) {
        cJSON_Delete(r);
        /* never silently reset: a corrupt registry is preserved for diagnosis and the manager refuses to open */
        return bbf_err(err, BBF_E_FORMAT, "pkg", "registry document is corrupt; refusing to guess (kept for recovery)");
    }
    cJSON_Delete(pm->reg);
    pm->reg = r;
    {
        const cJSON *s = cJSON_GetObjectItemCaseSensitive(r, "catalog_serial");
        pm->catalog_serial = cJSON_IsNumber(s) ? (int64_t)s->valuedouble : 0;
    }
    return BBF_OK;
}

static char *doc_text(bbf_pkgmgr *pm) {
    cJSON_ReplaceItemInObjectCaseSensitive(pm->reg, "catalog_serial", cJSON_CreateNumber((double)pm->catalog_serial));
    return cJSON_PrintUnformatted(pm->reg);
}

static cJSON *entry_of(const pkg_tx *tx) {
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "op", tx->op);
    cJSON_AddStringToObject(o, "id", tx->id);
    cJSON_AddStringToObject(o, "version", tx->version);
    cJSON_AddStringToObject(o, "state", tx->state);
    cJSON_AddStringToObject(o, "stage", tx->stage);
    cJSON_AddStringToObject(o, "target", tx->target);
    cJSON_AddNumberToObject(o, "ts", (double)bbf_unix_ms());
    if (tx->undo) cJSON_AddItemToObject(o, "undo", cJSON_Duplicate(tx->undo, 1));
    return o;
}

/* ------------------------------------------------------------------ legacy file journal (read side shared) */
static int g_journal_corrupt;   /* set by file_journal_load: the file exists but is not a JSON array */
static cJSON *file_journal_load(bbf_pkgmgr *pm) {
    char *d = NULL;
    size_t n = 0;
    cJSON *j = NULL;
    g_journal_corrupt = 0;
    if (bbf_read_file(pm->journal_path, &d, &n) == BBF_OK && n) {
        j = cJSON_ParseWithLength(d, n);
        if (!cJSON_IsArray(j)) g_journal_corrupt = 1;
    }
    bbf_free(d);
    if (!cJSON_IsArray(j)) { cJSON_Delete(j); j = cJSON_CreateArray(); }
    return j;
}
static int file_journal_store(bbf_pkgmgr *pm, cJSON *j) {
    char *s = cJSON_PrintUnformatted(j);
    int rc;
    if (!s) return BBF_E_INTERNAL;
    rc = bbf_write_file_atomic(pm->journal_path, s, strlen(s));
    cJSON_free(s);
    return rc;
}

/* a journal path is only ever acted on when it lies inside our own staging/store roots (defence against a tampered
 * journal pointing rmtree elsewhere) */
static int inside(const char *path, const char *root) {
    size_t i, n = strlen(root);
    if (!path[0] || strlen(path) <= n) return 0;
    for (i = 0; i < n; i++) {   /* separator-insensitive prefix ('/' and '\\' are the same on Windows) */
        char a = path[i] == '\\' ? '/' : path[i], b = root[i] == '\\' ? '/' : root[i];
        if (a != b) return 0;
    }
    return (path[n] == '/' || path[n] == '\\') && !strstr(path + n, "..");
}
static const char *js(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : "";
}

#if PKG_BACKEND_PKGREG
/* D11-8 / migration: legacy journal recovery BEFORE packages.db is opened. Only file operations inside our roots; the
 * legacy registry.json is never written in this configuration (storage imports it as-is, once). */
static int legacy_recover_files(bbf_pkgmgr *pm, bbf_error *err) {
    cJSON *j = file_journal_load(pm), *e, *legacy = NULL;
    int handled = 0, rc;
    char *d = NULL;
    size_t n = 0;
    if (g_journal_corrupt) {   /* never discard an unreadable write-ahead log: no migration until it is inspected */
        cJSON_Delete(j);
        return bbf_err(err, BBF_E_FORMAT, "pkg", "legacy journal.json is unreadable; packages.db not opened (kept for recovery)");
    }
    if (!cJSON_GetArraySize(j)) { cJSON_Delete(j); return BBF_OK; }
    if (bbf_read_file(pm->reg_path, &d, &n) == BBF_OK && n) legacy = cJSON_ParseWithLength(d, n);
    bbf_free(d);
    cJSON_ArrayForEach(e, j) {
        const char *o = js(e, "op"), *s = js(e, "state"), *pid = js(e, "id"), *pv = js(e, "version"), *sg = js(e, "stage"), *tg = js(e, "target");
        cJSON *vs = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(legacy, "packages"), pid), "versions");
        int in_reg = cJSON_GetObjectItemCaseSensitive(vs, pv) != NULL;
        if (sg[0] && inside(sg, pm->staging)) bbf_rmtree(sg);
        if (!strcmp(o, "install") && !strcmp(s, "moving") && !in_reg && tg[0] && inside(tg, pm->store)) bbf_rmtree(tg);
        if (!strcmp(o, "remove") && !in_reg && tg[0] && inside(tg, pm->store)) bbf_rmtree(tg);
        handled++;
    }
    cJSON_Delete(j);
    cJSON_Delete(legacy);
    {   /* the legacy journal is retired by emptying it ("[]"), which storage reads as "recovery finished" */
        cJSON *empty = cJSON_CreateArray();
        rc = file_journal_store(pm, empty);
        cJSON_Delete(empty);
    }
    if (rc != BBF_OK) return bbf_err(err, rc, "pkg", "cannot retire the legacy journal; packages.db not opened");
    pkg_report(pm, "legacy journal recovered (%d entr%s) before migration", handled, handled == 1 ? "y" : "ies");
    return BBF_OK;
}
#endif

/* ------------------------------------------------------------------ load / commit */
int pkg_reg_load(bbf_pkgmgr *pm, bbf_error *err) {
#if PKG_BACKEND_PKGREG
    bbf_pkgreg_info info;
    char *d;
    int64_t rev = 0;
    int rc;
    if (!pm->rg) {
        if ((rc = legacy_recover_files(pm, err)) != BBF_OK) return rc;
        BBF_STRUCT_INIT_HEADER(info, bbf_pkgreg_info, 1);
        pm->rg = bbf_pkgreg_open(pm->root, &info, err);
        if (!pm->rg) return err && err->code ? err->code : BBF_E_UNAVAILABLE;   /* no fallback to JSON */
        if (info.legacy_imported) pm->legacy_imported_now = 1;
        pm->schema_version = info.schema_version;
        if (info.report[0]) pkg_report(pm, "packages.db: %s", info.report);
    }
    d = bbf_pkgreg_get(pm->rg, &rev, err);
    if (!d) return err && err->code ? err->code : BBF_E_IO;
    rc = adopt_doc(pm, d, strlen(d), err);
    bbf_free(d);
    if (rc == BBF_OK) pm->rev = rev;
    return rc;
#else
    char *d = NULL;
    size_t n = 0;
    int rc = bbf_read_file(pm->reg_path, &d, &n);
    if (rc == BBF_E_NOT_FOUND || (rc == BBF_OK && n == 0)) { bbf_free(d); return adopt_doc(pm, NULL, 0, err); }
    if (rc != BBF_OK) return bbf_err(err, rc, "pkg", "cannot read registry");
    rc = adopt_doc(pm, d, n, err);
    bbf_free(d);
    return rc;
#endif
}

void pkg_reg_close(bbf_pkgmgr *pm) {
#if PKG_BACKEND_PKGREG
    if (pm->rg) bbf_pkgreg_close(pm->rg);
    pm->rg = NULL;
#endif
    cJSON_Delete(pm->reg);
    pm->reg = NULL;
}

#if !PKG_BACKEND_PKGREG
static cJSON *doc_fences(bbf_pkgmgr *pm, int create) {
    cJSON *f = cJSON_GetObjectItemCaseSensitive(pm->reg, "fences");
    if (!f && create) f = cJSON_AddArrayToObject(pm->reg, "fences");
    return f;
}
static int doc_fence_index(bbf_pkgmgr *pm, const char *id, const char *ver) {
    cJSON *f = doc_fences(pm, 0), *x;
    int i = 0;
    cJSON_ArrayForEach(x, f) {
        if (!strcmp(js(x, "package_id"), id) && bbf_version_identical(js(x, "version"), ver)) return i;
        i++;
    }
    return -1;
}
#endif

/* All-or-nothing in the PKGREG backend. On ANY failure the in-memory document is reloaded from the durable copy, so
 * memory never runs ahead of disk (callers mutate pm->reg first, then commit). BBF_E_CONFLICT = another handle or
 * process committed first (CAS); the caller's operation is abandoned and may be retried by the user. */
int pkg_reg_commit(bbf_pkgmgr *pm, const pkg_commit *c, bbf_error *err) {
    char *doc = NULL, *entry = NULL;
    int rc;
    if (c->doc && !(doc = doc_text(pm))) return bbf_err(err, BBF_E_INTERNAL, "pkg", "registry serialisation failed");
    if (c->jput) {
        cJSON *o = entry_of(c->jput);
        entry = cJSON_PrintUnformatted(o);
        cJSON_Delete(o);
    }
#if PKG_BACKEND_PKGREG
    {
        bbf_pkgreg_commit_req q;
        int64_t nr = 0;
        BBF_STRUCT_INIT_HEADER(q, bbf_pkgreg_commit_req, 1);
        q.expected_rev = pm->rev;
        q.doc = doc;
        q.journal_put_txid = c->jput ? c->jput->txid : NULL;
        q.journal_put_entry = entry;
        q.journal_retire_txid = c->jretire;
        q.fence_set_id = c->fset_id; q.fence_set_version = c->fset_ver; q.fence_txid = c->fset_id ? c->fset_txid : NULL;
        q.fence_clear_id = c->fclear_id; q.fence_clear_version = c->fclear_ver;
#if PKG_MEMBERSHIP
        if (c->m_reset || c->m_valid || c->mrem_id || c->madd_id) {
            bbf_pkgreg_installed_change m;   /* same transaction as the document / journal / fence change (CR-003) */
            BBF_STRUCT_INIT_HEADER(m, bbf_pkgreg_installed_change, 1);
            m.reset = c->m_reset;
            m.remove_id = c->mrem_id; m.remove_version = c->mrem_id ? c->mrem_ver : NULL;
            m.add_id = c->madd_id; m.add_version = c->madd_id ? c->madd_ver : NULL;
            m.mark_valid = c->m_valid;
            rc = bbf_pkgreg_commit_ex(pm->rg, &q, &m, &nr, err);
            if (rc == BBF_OK && c->m_valid) pm->membership_valid = 1;
            if (rc == BBF_OK && c->m_reset && !c->m_valid) pm->membership_valid = 0;
        } else
#endif
        rc = bbf_pkgreg_commit(pm->rg, &q, &nr, err);
        if (rc == BBF_OK) pm->rev = nr;
    }
#else
    rc = BBF_OK;
    if (c->jput) {   /* journal first (write-ahead) */
        cJSON *j = file_journal_load(pm), *e, *o = entry_of(c->jput);
        int i = 0, found = -1;
        cJSON_AddStringToObject(o, "txid", c->jput->txid);
        cJSON_ArrayForEach(e, j) { if (!strcmp(js(e, "txid"), c->jput->txid)) found = i; i++; }
        if (found >= 0) cJSON_ReplaceItemInArray(j, found, o); else cJSON_AddItemToArray(j, o);
        rc = file_journal_store(pm, j);
        cJSON_Delete(j);
        if (rc != BBF_OK) rc = bbf_err(err, rc, "pkg", "journal write failed (%s)", bbf_status_name(rc));
    }
    if (rc == BBF_OK && (c->fset_id || c->fclear_id || c->doc)) {
        if (c->fset_id && doc_fence_index(pm, c->fset_id, c->fset_ver) < 0) {
            cJSON *x = cJSON_CreateObject();
            cJSON_AddStringToObject(x, "package_id", c->fset_id);
            cJSON_AddStringToObject(x, "version", c->fset_ver);
            cJSON_AddStringToObject(x, "txid", c->fset_txid ? c->fset_txid : "");
            cJSON_AddNumberToObject(x, "created_ms", (double)bbf_unix_ms());
            cJSON_AddItemToArray(doc_fences(pm, 1), x);
        }
        if (c->fclear_id) {
            int k = doc_fence_index(pm, c->fclear_id, c->fclear_ver);
            if (k >= 0) cJSON_DeleteItemFromArray(doc_fences(pm, 0), k);
        }
        cJSON_free(doc);
        doc = doc_text(pm);
        rc = doc ? bbf_write_file_atomic(pm->reg_path, doc, strlen(doc)) : BBF_E_INTERNAL;
        if (rc != BBF_OK) rc = bbf_err(err, rc, "pkg", "registry write failed (%s)", bbf_status_name(rc));
    }
    if (rc == BBF_OK && c->jretire) {
        cJSON *j = file_journal_load(pm), *e;
        int i = 0;
        cJSON_ArrayForEach(e, j) { if (!strcmp(js(e, "txid"), c->jretire)) { cJSON_DeleteItemFromArray(j, i); break; } i++; }
        rc = file_journal_store(pm, j);
        cJSON_Delete(j);
    }
#endif
    cJSON_free(doc);
    cJSON_free(entry);
    if (rc != BBF_OK) {
        bbf_error e2;
        if (pkg_reg_load(pm, &e2) != BBF_OK && !pm->reg) pm->reg = new_registry();
    }
    return rc;
}

int pkg_reg_save(bbf_pkgmgr *pm, bbf_error *err) {
    pkg_commit c;
    memset(&c, 0, sizeof c);
    c.doc = 1;
    return pkg_reg_commit(pm, &c, err);
}

int pkg_journal_put(bbf_pkgmgr *pm, const pkg_tx *tx, bbf_error *err) {
    pkg_commit c;
    memset(&c, 0, sizeof c);
    c.jput = tx;
    return pkg_reg_commit(pm, &c, err);
}

int pkg_journal_del(bbf_pkgmgr *pm, const char *txid) {
    pkg_commit c;
    memset(&c, 0, sizeof c);
    c.jretire = txid;
    return pkg_reg_commit(pm, &c, NULL);
}

/* 1 fenced, 0 not, < 0 unknown (callers treat as fenced: fail closed) */
int pkg_reg_fenced(bbf_pkgmgr *pm, const char *id, const char *ver) {
#if PKG_BACKEND_PKGREG
    return bbf_pkgreg_fenced(pm->rg, id, ver);
#else
    return doc_fence_index(pm, id, ver) >= 0;
#endif
}

char *pkg_reg_fences_json(bbf_pkgmgr *pm, bbf_error *err) {
#if PKG_BACKEND_PKGREG
    return bbf_pkgreg_fences_json(pm->rg, err);
#else
    cJSON *f = doc_fences(pm, 0);
    char *s = f ? cJSON_PrintUnformatted(f) : NULL, *o;
    (void)err;
    o = bbf_strdup(s ? s : "[]");
    cJSON_free(s);
    return o;
#endif
}

/* journal as [ {"txid", "entry":{...}} ] in first-put order */
static cJSON *journal_list(bbf_pkgmgr *pm, bbf_error *err) {
#if PKG_BACKEND_PKGREG
    char *s = bbf_pkgreg_journal_json(pm->rg, err);
    cJSON *j = s ? cJSON_Parse(s) : NULL;
    bbf_free(s);
    if (!cJSON_IsArray(j)) { cJSON_Delete(j); return NULL; }
    return j;
#else
    cJSON *f = file_journal_load(pm), *out = cJSON_CreateArray(), *e;
    (void)err;
    cJSON_ArrayForEach(e, f) {
        cJSON *x = cJSON_CreateObject();
        cJSON_AddStringToObject(x, "txid", js(e, "txid"));
        cJSON_AddItemToObject(x, "entry", cJSON_Duplicate(e, 1));
        cJSON_AddItemToArray(out, x);
    }
    cJSON_Delete(f);
    return out;
#endif
}

cJSON *pkg_reg_pkg(bbf_pkgmgr *pm, const char *id, int create) {
    cJSON *pk = cJSON_GetObjectItemCaseSensitive(pm->reg, "packages"), *p = cJSON_GetObjectItemCaseSensitive(pk, id);
    if (!p && create) {
        p = cJSON_CreateObject();
        cJSON_AddStringToObject(p, "active", "");
        cJSON_AddStringToObject(p, "previous", "");
        cJSON_AddStringToObject(p, "floor", "");
        cJSON_AddItemToObject(p, "versions", cJSON_CreateObject());
        cJSON_AddItemToObject(pk, id, p);
    }
    return p;
}

cJSON *pkg_reg_ver(bbf_pkgmgr *pm, const char *id, const char *ver) {
    cJSON *p = pkg_reg_pkg(pm, id, 0);
    return p ? cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(p, "versions"), ver) : NULL;
}

const char *pkg_reg_active(bbf_pkgmgr *pm, const char *id) {
    cJSON *p = pkg_reg_pkg(pm, id, 0), *a = p ? cJSON_GetObjectItemCaseSensitive(p, "active") : NULL;
    return cJSON_IsString(a) && a->valuestring[0] ? a->valuestring : NULL;
}

int pkg_reg_pinned(bbf_pkgmgr *pm, const char *id, const char *ver, char *who, size_t cap) {
    const cJSON *pins = cJSON_GetObjectItemCaseSensitive(pm->reg, "pins"), *p;
    int count = 0;
    if (who && cap) who[0] = 0;
    cJSON_ArrayForEach(p, pins) {
        const cJSON *pi = cJSON_GetObjectItemCaseSensitive(p, "id"), *pv = cJSON_GetObjectItemCaseSensitive(p, "version"),
                    *pp = cJSON_GetObjectItemCaseSensitive(p, "project");
        if (!cJSON_IsString(pi) || strcmp(pi->valuestring, id)) continue;
        if (ver && (!cJSON_IsString(pv) || !bbf_version_identical(pv->valuestring, ver))) continue;
        if (who && cap && cJSON_IsString(pp)) {
            size_t l = strlen(who);
            snprintf(who + l, cap - l, "%s%s@%s", l ? ", " : "", pp->valuestring, cJSON_IsString(pv) ? pv->valuestring : "?");
        }
        count++;
    }
    return count;
}

/* ------------------------------------------------------------------ removal protocol helpers (also used by recovery) */
static void restore_undo(bbf_pkgmgr *pm, const char *id, const char *ver, const cJSON *undo) {
    cJSON *p = pkg_reg_pkg(pm, id, 0), *v = pkg_reg_ver(pm, id, ver);
    if (!p || !undo) return;
    cJSON_ReplaceItemInObjectCaseSensitive(p, "active", cJSON_CreateString(js(undo, "active")));
    cJSON_ReplaceItemInObjectCaseSensitive(p, "previous", cJSON_CreateString(js(undo, "previous")));
    if (v) cJSON_ReplaceItemInObjectCaseSensitive(v, "state", cJSON_CreateString(js(undo, "state")[0] ? js(undo, "state") : "installed"));
}

/* R2e: revert a fenced (not yet committed) removal: restore the document, retire the entry, clear the fence and, when
 * the version was a member before R1 (journal undo "member"), re-add its membership in the same commit (CR-003) */
int pkg_removal_revert(bbf_pkgmgr *pm, const pkg_tx *tx, const cJSON *undo, bbf_error *err) {
    pkg_commit c;
    restore_undo(pm, tx->id, tx->version, undo);
    memset(&c, 0, sizeof c);
    c.doc = 1;
    c.jretire = tx->txid;
    c.fclear_id = tx->id;
    c.fclear_ver = tx->version;
    if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(undo, "member")) && pkg_member(pm, tx->id, tx->version) == 0) {
        c.madd_id = tx->id;
        c.madd_ver = tx->version;
    }
    return pkg_reg_commit(pm, &c, err);
}

/* R4: delete the files; the fence + committed entry are retired only once nothing of the version is left */
int pkg_removal_finish(bbf_pkgmgr *pm, const pkg_tx *tx, bbf_error *err) {
    pkg_commit c;
    if (tx->target[0] && inside(tx->target, pm->store)) {
#ifdef BBF_PKG_TEST_TRUST
        if (pm->test_fail_delete > 0) {   /* simulated sharing violation: nothing is deleted */
            pm->test_fail_delete--;
            return bbf_err(err, BBF_E_BUSY, "pkg", "%s@%s: some files could not be deleted (in use?); removal stays committed and is retried at the next start", tx->id, tx->version);
        }
#endif
        bbf_rmtree(tx->target);
        if (bbf_exists(tx->target))
            return bbf_err(err, BBF_E_BUSY, "pkg", "%s@%s: some files could not be deleted (in use?); removal stays committed and is retried at the next start", tx->id, tx->version);
    }
    bbf_crash_point("pkg.remove.deleted");
    memset(&c, 0, sizeof c);
    c.jretire = tx->txid;
    c.fclear_id = tx->id;
    c.fclear_ver = tx->version;
    return pkg_reg_commit(pm, &c, err);
}

static void tx_from_entry(pkg_tx *tx, const char *txid, const cJSON *e) {
    memset(tx, 0, sizeof *tx);
    bbf_strlcpy(tx->txid, txid, sizeof tx->txid);
    bbf_strlcpy(tx->op, js(e, "op"), sizeof tx->op);
    bbf_strlcpy(tx->id, js(e, "id"), sizeof tx->id);
    bbf_strlcpy(tx->version, js(e, "version"), sizeof tx->version);
    bbf_strlcpy(tx->state, js(e, "state"), sizeof tx->state);
    bbf_strlcpy(tx->stage, js(e, "stage"), sizeof tx->stage);
    bbf_strlcpy(tx->target, js(e, "target"), sizeof tx->target);
}

/* ------------------------------------------------------------------ recovery at open */
static int mark_broken(bbf_pkgmgr *pm, const char *id, const char *ver, const char *why) {
    cJSON *v = pkg_reg_ver(pm, id, ver), *st = v ? cJSON_GetObjectItemCaseSensitive(v, "state") : NULL;
    if (!v || (cJSON_IsString(st) && !strcmp(st->valuestring, "broken"))) return 0;
    cJSON_ReplaceItemInObjectCaseSensitive(v, "state", cJSON_CreateString("broken"));
    pkg_report(pm, "%s@%s %s: marked not installed (broken)", id, ver, why);
    return 1;
}

int pkg_recover(bbf_pkgmgr *pm) {
    bbf_error e2;
    cJSON *j = journal_list(pm, &e2), *x;
    int handled = 0, broken = 0;
    if (!j) { pkg_report(pm, "journal unreadable (%s): recovery deferred", e2.message); j = cJSON_CreateArray(); }
    cJSON_ArrayForEach(x, j) {
        const cJSON *e = cJSON_GetObjectItemCaseSensitive(x, "entry");
        pkg_tx tx;
        int in_reg;
        tx_from_entry(&tx, js(x, "txid"), e);
        in_reg = pkg_reg_ver(pm, tx.id, tx.version) != NULL;
        if (tx.stage[0] && inside(tx.stage, pm->staging)) bbf_rmtree(tx.stage);
        if (!strcmp(tx.op, "install")) {
            if (!strcmp(tx.state, "moving") && !in_reg && tx.target[0] && inside(tx.target, pm->store)) {
                bbf_rmtree(tx.target);
                pkg_report(pm, "rolled back interrupted install %s@%s", tx.id, tx.version);
            } else if (!strcmp(tx.state, "begin") || !strcmp(tx.state, "staged")) {
                pkg_report(pm, "discarded interrupted staging %s@%s", tx.id, tx.version);
            } else {
                pkg_report(pm, "completed install %s@%s", tx.id, tx.version);
            }
            pkg_journal_del(pm, tx.txid);
        } else if (!strcmp(tx.op, "remove")) {
            if (!strcmp(tx.state, "removing:fenced")) {           /* references were never proven absent: revert */
                if (pkg_removal_revert(pm, &tx, cJSON_GetObjectItemCaseSensitive(e, "undo"), &e2) == BBF_OK)
                    pkg_report(pm, "reverted interrupted removal %s@%s (references not counted)", tx.id, tx.version);
                else pkg_report(pm, "removal %s@%s revert failed (%s): fence kept", tx.id, tx.version, e2.message);
            } else {                                              /* committed (or legacy "removing"): finish R4 */
                if (in_reg) {   /* legacy entry whose registry write never happened: abandon, keep the version */
                    pkg_tx t2 = tx;
                    t2.target[0] = 0;
                    pkg_removal_finish(pm, &t2, &e2);
                    pkg_report(pm, "abandoned removal of %s@%s", tx.id, tx.version);
                } else if (pkg_removal_finish(pm, &tx, &e2) == BBF_OK) pkg_report(pm, "completed removal of %s@%s", tx.id, tx.version);
                else pkg_report(pm, "removal of %s@%s still pending: %s", tx.id, tx.version, e2.message);
            }
        } else pkg_journal_del(pm, tx.txid);
        handled++;
    }
    cJSON_Delete(j);
    /* consistency: every registered version must still have its signed manifest. A missing manifest is a DEFINITIVE
     * failure (missing files, CR3-02): broken, membership removed in the same commit. The signed-inventory pass that
     * decides membership (adoption, migration, post-restore: pkg_membership_pass) runs after recovery, in bbf_pkg_open. */
    {
        cJSON *pk = cJSON_GetObjectItemCaseSensitive(pm->reg, "packages"), *p, *rm = cJSON_CreateArray(), *bx;
        cJSON_ArrayForEach(p, pk) {
            cJSON *vs = cJSON_GetObjectItemCaseSensitive(p, "versions"), *v;
            cJSON_ArrayForEach(v, vs) {
                char dir[PKG_PATH_MAX], mf[PKG_PATH_MAX];
                pkg_store_dir(pm, p->string, v->string, dir, sizeof dir);
                if ((bbf_path_join(mf, sizeof mf, dir, "manifest.json") != BBF_OK || !bbf_exists(mf)) && mark_broken(pm, p->string, v->string, "missing on disk")) {
                    cJSON *o = cJSON_CreateArray();
                    cJSON_AddItemToArray(o, cJSON_CreateString(p->string));
                    cJSON_AddItemToArray(o, cJSON_CreateString(v->string));
                    cJSON_AddItemToArray(rm, o);
                    broken++;
                }
            }
        }
        if (broken) {   /* first commit: document (+ first membership removal); then one removal per commit */
            int first = 1;
            cJSON_ArrayForEach(bx, rm) {
                pkg_commit c;
                const char *xi = cJSON_GetArrayItem(bx, 0)->valuestring, *xv = cJSON_GetArrayItem(bx, 1)->valuestring;
                int mem = pkg_member(pm, xi, xv);
                memset(&c, 0, sizeof c);
                c.doc = first;
                if (mem == 1) { c.mrem_id = xi; c.mrem_ver = xv; }
                if ((first || c.mrem_id) && pkg_reg_commit(pm, &c, &e2) != BBF_OK) {
                    pkg_report(pm, "recording broken versions failed (%s)", e2.message);
                    break;
                }
                first = 0;
            }
        }
        cJSON_Delete(rm);
    }
    /* staging root is ours alone: anything left there without a journal entry is garbage */
    if (bbf_exists(pm->staging)) bbf_rmtree(pm->staging);
    bbf_mkdirs(pm->staging);
    if (!pm->report[0]) pkg_report(pm, "clean (no interrupted transactions)");
    return handled;
}
