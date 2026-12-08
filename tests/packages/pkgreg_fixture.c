/* TEST-ONLY FIXTURE implementation of the bbf_pkgreg contract (include/bbf/bbf_pkgreg.h, v1.2.0). Owner: D-PACKAGES.
 *
 * NOT a database and NOT production code: it exists so D's PKGREG adapter (src/packages/pkg_registry.c built with
 * BBF_PKG_REGISTRY_PKGREG=1) can be exercised before C-STORAGE ships the real implementation. It is linked only into
 * tests/packages executables together with bb_packages_testtrust_pkgreg. Results obtained with it are FIXTURE evidence
 * and never real registry integration acceptance.
 *
 * Model (mirrors the header): one JSON state file <packages_root>/packages.db.fixture.json, rewritten atomically on
 * every commit (bbf_write_file_atomic), re-read on every call (each call sees a fresh state, like a new read
 * transaction). CAS on rev, journal in first-put order, fences, one-time legacy import with the journal.json guard,
 * backup/restore with handle exclusion. Fault knobs for tests are in pkgreg_fixture.h.
 * v1.3.0 (CR-003) additions, still FIXTURE ONLY: installed-version membership with its validity bit, the "no fenced
 * member" invariant, an epoch over fence/membership events and restores, schema 3 with re-migration of an older-schema
 * state (S19), and a minimal storage-extension emulation (bbf_pin_add / bbf_pin_add_verified V0..V4 / bbf_pin_release /
 * bbf_pin_list_json / bbf_store_package_referenced) over a JSON pin list in <user_root>/fx-pins.json. It mirrors the
 * header text so D's logic can be exercised; it proves nothing about C's implementation. */
#include "pkgreg_fixture.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_platform.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>

struct bbf_pkgreg { char root[1024]; char path[1100]; };
static bbf_pkgreg *g_fx_open[64];   /* storage's exclusive lock is per packages.db: restore refuses while one is open */

int g_fx_reg_fail_commit;          /* > 0: the next commit fails with this status (nothing changed) */
int g_fx_reg_fence_unknown;        /* 1: bbf_pkgreg_fenced cannot establish the state */
int g_fx_reg_open_handles;
int g_fx_reg_commits;
char g_fx_bound_root[1024];

int g_fx_reg_migrated;
void (*g_fx_pin_between)(void *user);   /* called between V1 and V2 of bbf_pin_add_verified (race injection) */
void *g_fx_pin_between_user;
int g_fx_refs_fail;                     /* > 0: bbf_store_package_referenced fails with this status */
static void fx_bump(cJSON *s) {
    const cJSON *e = cJSON_GetObjectItemCaseSensitive(s, "epoch");
    double v = cJSON_IsNumber(e) ? e->valuedouble + 1 : 2;
    cJSON_DeleteItemFromObjectCaseSensitive(s, "epoch");
    cJSON_AddNumberToObject(s, "epoch", v);
}
static void state_path(const char *root, char *out, size_t cap) { snprintf(out, cap, "%s/packages.db.fixture.json", root); }

static cJSON *load(const char *path) {
    char *d = NULL;
    size_t n = 0;
    cJSON *s = NULL;
    if (bbf_read_file(path, &d, &n) == BBF_OK && n) s = cJSON_ParseWithLength(d, n);
    bbf_free(d);
    return s;
}
static int store(const char *path, cJSON *s) {
    char *t = cJSON_PrintUnformatted(s);
    int rc = t ? bbf_write_file_atomic(path, t, strlen(t)) : BBF_E_INTERNAL;
    cJSON_free(t);
    return rc;
}
static const char *str(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : "";
}
static int txid_ok(const char *t) {
    size_t i, n = t ? strlen(t) : 0;
    if (!n || n > 64) return 0;
    for (i = 0; i < n; i++) {
        char c = t[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')) return 0;
    }
    return 1;
}

bbf_pkgreg *bbf_pkgreg_open(const char *packages_root, bbf_pkgreg_info *info, bbf_error *err) {
    bbf_pkgreg *r;
    cJSON *s;
    int imported = 0;
    if (!packages_root || !*packages_root) { bbf_err(err, BBF_E_ARG, "pkgreg-fixture", "no root"); return NULL; }
    r = (bbf_pkgreg *)bbf_alloc(sizeof *r);
    if (!r) { bbf_err(err, BBF_E_INTERNAL, "pkgreg-fixture", "oom"); return NULL; }
    memset(r, 0, sizeof *r);
    bbf_strlcpy(r->root, packages_root, sizeof r->root);
    state_path(packages_root, r->path, sizeof r->path);
    bbf_mkdirs(packages_root);
    s = load(r->path);
    if (!s) {
        s = cJSON_CreateObject();
        cJSON_AddNumberToObject(s, "rev", 0);
        cJSON_AddStringToObject(s, "doc", "{}");
        cJSON_AddItemToObject(s, "journal", cJSON_CreateArray());
        cJSON_AddItemToObject(s, "fences", cJSON_CreateArray());
        cJSON_AddBoolToObject(s, "imported", 0);
        cJSON_AddItemToObject(s, "members", cJSON_CreateArray());
        cJSON_AddBoolToObject(s, "valid", 0);          /* INVALID in a new database */
        cJSON_AddNumberToObject(s, "epoch", 1);
        cJSON_AddNumberToObject(s, "schema", 3);
    }
    {   /* S19: an older-schema state (written by a build without membership) is re-migrated: set INVALID */
        const cJSON *sc = cJSON_GetObjectItemCaseSensitive(s, "schema");
        if (!cJSON_IsNumber(sc) || sc->valuedouble < 3) {
            cJSON_DeleteItemFromObjectCaseSensitive(s, "members");
            cJSON_AddItemToObject(s, "members", cJSON_CreateArray());
            cJSON_DeleteItemFromObjectCaseSensitive(s, "valid");
            cJSON_AddBoolToObject(s, "valid", 0);
            cJSON_DeleteItemFromObjectCaseSensitive(s, "schema");
            cJSON_AddNumberToObject(s, "schema", 3);
            fx_bump(s);
            g_fx_reg_migrated++;
        }
    }
    if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(s, "imported"))) {
        char p[1100], *d = NULL;
        size_t n = 0;
        snprintf(p, sizeof p, "%s/journal.json", packages_root);
        if (bbf_read_file(p, &d, &n) == BBF_OK && n && !(n == 2 && !memcmp(d, "[]", 2))) {
            bbf_free(d);
            cJSON_Delete(s);
            bbf_free(r);
            bbf_err(err, BBF_E_STATE, "pkgreg-fixture", "legacy journal.json not empty: D's recovery must run first");
            return NULL;
        }
        bbf_free(d);
        snprintf(p, sizeof p, "%s/registry.json", packages_root);
        d = NULL;
        if (bbf_read_file(p, &d, &n) == BBF_OK && n) {
            cJSON *legacy = cJSON_ParseWithLength(d, n);
            if (cJSON_IsObject(legacy)) {
                char *t = cJSON_PrintUnformatted(legacy);
                cJSON_ReplaceItemInObjectCaseSensitive(s, "doc", cJSON_CreateString(t));
                cJSON_ReplaceItemInObjectCaseSensitive(s, "rev", cJSON_CreateNumber(1));
                cJSON_ReplaceItemInObjectCaseSensitive(s, "valid", cJSON_CreateBool(0));   /* INVALID after legacy import */
                cJSON_free(t);
                imported = 1;
            }
            else if (!legacy) {   /* storage refuses a legacy registry.json that is not JSON (nothing imported) */
                bbf_free(d);
                cJSON_Delete(s);
                bbf_free(r);
                bbf_err(err, BBF_E_FORMAT, "pkgreg-fixture", "legacy registry.json is not JSON: not imported");
                return NULL;
            }
            cJSON_Delete(legacy);
        }
        bbf_free(d);
        cJSON_ReplaceItemInObjectCaseSensitive(s, "imported", cJSON_CreateBool(1));
    }
    if (store(r->path, s) != BBF_OK) { cJSON_Delete(s); bbf_free(r); bbf_err(err, BBF_E_IO, "pkgreg-fixture", "write"); return NULL; }
    if (info) {
        info->schema_version = 3;
        info->legacy_imported = imported;
        info->journal_entries = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(s, "journal"));
        info->fences = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(s, "fences"));
        info->rev = (int64_t)cJSON_GetObjectItemCaseSensitive(s, "rev")->valuedouble;
        info->report[0] = 0;
        if (imported) snprintf(info->report, sizeof info->report, "FIXTURE registry; legacy registry.json imported (membership INVALID)");
    }
    cJSON_Delete(s);
    g_fx_reg_open_handles++;
    { int i; for (i = 0; i < 64; i++) if (!g_fx_open[i]) { g_fx_open[i] = r; break; } }
    bbf_err_clear(err);
    return r;
}

void bbf_pkgreg_close(bbf_pkgreg *r) {
    int i;
    if (!r) return;
    g_fx_reg_open_handles--;
    for (i = 0; i < 64; i++) if (g_fx_open[i] == r) g_fx_open[i] = NULL;
    bbf_free(r);
}
static int open_on(const char *root) { int i; for (i = 0; i < 64; i++) if (g_fx_open[i] && !strcmp(g_fx_open[i]->root, root)) return 1; return 0; }

char *bbf_pkgreg_get(bbf_pkgreg *r, int64_t *rev, bbf_error *err) {
    cJSON *s;
    char *o;
    if (!r) { bbf_err(err, BBF_E_ARG, "pkgreg-fixture", "NULL"); return NULL; }
    s = load(r->path);
    if (!s) { bbf_err(err, BBF_E_IO, "pkgreg-fixture", "unreadable"); return NULL; }
    if (rev) *rev = (int64_t)cJSON_GetObjectItemCaseSensitive(s, "rev")->valuedouble;
    o = bbf_strdup(str(s, "doc"));
    cJSON_Delete(s);
    return o;
}

static int fence_index(cJSON *fences, const char *id, const char *ver) {
    cJSON *x;
    int i = 0;
    cJSON_ArrayForEach(x, fences) {
        if (!strcmp(str(x, "package_id"), id) && !strcmp(str(x, "version"), ver)) return i;
        i++;
    }
    return -1;
}

static int member_index(cJSON *m, const char *id, const char *ver) {
    cJSON *x;
    int i = 0;
    cJSON_ArrayForEach(x, m) {
        if (!strcmp(str(x, "package_id"), id) && !strcmp(str(x, "version"), ver)) return i;
        i++;
    }
    return -1;
}
static int commit_impl(bbf_pkgreg *r, const bbf_pkgreg_commit_req *q, const bbf_pkgreg_installed_change *mc, int64_t *new_rev, bbf_error *err) {
    cJSON *s, *j, *f, *x, *mem;
    int64_t rev;
    int i, rc;
    if (!r || !q) return bbf_err(err, BBF_E_ARG, "pkgreg-fixture", "NULL");
    if (g_fx_reg_fail_commit) { rc = g_fx_reg_fail_commit; g_fx_reg_fail_commit = 0; return bbf_err(err, rc, "pkgreg-fixture", "injected commit failure"); }
    s = load(r->path);
    if (!s) return bbf_err(err, BBF_E_IO, "pkgreg-fixture", "unreadable");
    rev = (int64_t)cJSON_GetObjectItemCaseSensitive(s, "rev")->valuedouble;
    if (rev != q->expected_rev) { cJSON_Delete(s); return bbf_err(err, BBF_E_CONFLICT, "pkgreg-fixture", "rev %lld != expected %lld", (long long)rev, (long long)q->expected_rev); }
    j = cJSON_GetObjectItemCaseSensitive(s, "journal");
    f = cJSON_GetObjectItemCaseSensitive(s, "fences");
    if (q->doc) {
        cJSON *d = cJSON_Parse(q->doc);
        int ok = cJSON_IsObject(d) && strlen(q->doc) <= BBF_PKGREG_DOC_MAX;
        cJSON_Delete(d);
        if (!ok) { cJSON_Delete(s); return bbf_err(err, BBF_E_FORMAT, "pkgreg-fixture", "doc is not a JSON object"); }
    }
    if ((q->journal_put_txid && (!txid_ok(q->journal_put_txid) || !q->journal_put_entry)) || (q->journal_retire_txid && !txid_ok(q->journal_retire_txid)) ||
        (q->fence_set_id && (!q->fence_set_version || !bbf_version_package_valid(q->fence_set_version) || !txid_ok(q->fence_txid))) ||
        (q->fence_clear_id && (!q->fence_clear_version || !bbf_version_package_valid(q->fence_clear_version)))) {
        cJSON_Delete(s);
        return bbf_err(err, BBF_E_ARG, "pkgreg-fixture", "bad txid/id/version");
    }
    if (q->journal_retire_txid) {
        int found = -1;
        i = 0;
        cJSON_ArrayForEach(x, j) { if (!strcmp(str(x, "txid"), q->journal_retire_txid)) found = i; i++; }
        if (found < 0 && !(q->journal_put_txid && !strcmp(q->journal_put_txid, q->journal_retire_txid))) { cJSON_Delete(s); return bbf_err(err, BBF_E_NOT_FOUND, "pkgreg-fixture", "no such journal entry"); }
    }
    if (q->fence_clear_id && fence_index(f, q->fence_clear_id, q->fence_clear_version) < 0 &&
        !(q->fence_set_id && !strcmp(q->fence_set_id, q->fence_clear_id))) { cJSON_Delete(s); return bbf_err(err, BBF_E_NOT_FOUND, "pkgreg-fixture", "no such fence"); }
    /* apply */
    if (q->doc) cJSON_ReplaceItemInObjectCaseSensitive(s, "doc", cJSON_CreateString(q->doc));
    if (q->journal_put_txid) {
        cJSON *e = cJSON_Parse(q->journal_put_entry), *o;
        int found = -1;
        i = 0;
        cJSON_ArrayForEach(x, j) { if (!strcmp(str(x, "txid"), q->journal_put_txid)) found = i; i++; }
        o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "txid", q->journal_put_txid);
        cJSON_AddItemToObject(o, "entry", cJSON_IsObject(e) ? e : (cJSON_Delete(e), cJSON_CreateObject()));
        cJSON_AddNumberToObject(o, "updated_ms", (double)bbf_unix_ms());
        if (found >= 0) cJSON_ReplaceItemInArray(j, found, o); else cJSON_AddItemToArray(j, o);
    }
    if (q->journal_retire_txid) {
        i = 0;
        cJSON_ArrayForEach(x, j) { if (!strcmp(str(x, "txid"), q->journal_retire_txid)) { cJSON_DeleteItemFromArray(j, i); break; } i++; }
    }
    if (q->fence_set_id && fence_index(f, q->fence_set_id, q->fence_set_version) < 0) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "package_id", q->fence_set_id);
        cJSON_AddStringToObject(o, "version", q->fence_set_version);
        cJSON_AddStringToObject(o, "txid", q->fence_txid);
        cJSON_AddNumberToObject(o, "created_ms", (double)bbf_unix_ms());
        cJSON_AddItemToArray(f, o);
    }
    if (q->fence_clear_id) {
        int k = fence_index(f, q->fence_clear_id, q->fence_clear_version);
        if (k >= 0) cJSON_DeleteItemFromArray(f, k);
        fx_bump(s);
    }
    /* membership, in the header's application order (reset, remove, add; fence set is applied above in this fixture,
     * which is equivalent for the final-state invariant check below; mark_valid last) */
    mem = cJSON_GetObjectItemCaseSensitive(s, "members");
    if (!mem) mem = cJSON_AddArrayToObject(s, "members");
    if (q->fence_set_id) fx_bump(s);
    if (mc) {
        if (mc->reset) { cJSON_DeleteItemFromObjectCaseSensitive(s, "members"); mem = cJSON_AddArrayToObject(s, "members"); cJSON_ReplaceItemInObjectCaseSensitive(s, "valid", cJSON_CreateBool(0)); fx_bump(s); }
        if (mc->remove_id) {
            int k = mc->remove_version ? member_index(mem, mc->remove_id, mc->remove_version) : -1;
            if (k < 0) { cJSON_Delete(s); return bbf_err(err, BBF_E_NOT_FOUND, "pkgreg-fixture", "membership remove of a non-member"); }
            cJSON_DeleteItemFromArray(mem, k);
            fx_bump(s);
        }
        if (mc->add_id) {
            cJSON *o;
            if (!mc->add_version || !bbf_version_package_valid(mc->add_version)) { cJSON_Delete(s); return bbf_err(err, BBF_E_ARG, "pkgreg-fixture", "bad member version"); }
            if (member_index(mem, mc->add_id, mc->add_version) >= 0) { cJSON_Delete(s); return bbf_err(err, BBF_E_CONFLICT, "pkgreg-fixture", "already a member"); }
            o = cJSON_CreateObject();
            cJSON_AddStringToObject(o, "package_id", mc->add_id);
            cJSON_AddStringToObject(o, "version", mc->add_version);
            cJSON_AddNumberToObject(o, "since_rev", (double)(rev + 1));
            cJSON_AddItemToArray(mem, o);
            fx_bump(s);
        }
        if (mc->mark_valid) cJSON_ReplaceItemInObjectCaseSensitive(s, "valid", cJSON_CreateBool(1));
    }
    cJSON_ArrayForEach(x, mem)   /* invariant: a member is never fenced (nothing changed when violated) */
        if (fence_index(f, str(x, "package_id"), str(x, "version")) >= 0) { cJSON_Delete(s); return bbf_err(err, BBF_E_STATE, "pkgreg-fixture", "a member is never fenced"); }
    cJSON_ReplaceItemInObjectCaseSensitive(s, "rev", cJSON_CreateNumber((double)(rev + 1)));
    rc = store(r->path, s);
    cJSON_Delete(s);
    if (rc != BBF_OK) return bbf_err(err, rc, "pkgreg-fixture", "write failed");
    if (new_rev) *new_rev = rev + 1;
    g_fx_reg_commits++;
    bbf_err_clear(err);
    return BBF_OK;
}

int bbf_pkgreg_commit(bbf_pkgreg *r, const bbf_pkgreg_commit_req *q, int64_t *new_rev, bbf_error *err) {
    return commit_impl(r, q, NULL, new_rev, err);
}
int bbf_pkgreg_commit_ex(bbf_pkgreg *r, const bbf_pkgreg_commit_req *q, const bbf_pkgreg_installed_change *m, int64_t *new_rev, bbf_error *err) {
    if (m && (m->abi != 1 || m->size < (uint32_t)sizeof *m)) return bbf_err(err, BBF_E_INCOMPATIBLE, "pkgreg-fixture", "membership change abi/size");
    return commit_impl(r, q, m, new_rev, err);
}
static int installed_in(cJSON *s, const char *id, const char *ver) {
    if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(s, "valid"))) return BBF_E_STATE;
    return member_index(cJSON_GetObjectItemCaseSensitive(s, "members"), id, ver) >= 0 &&
           fence_index(cJSON_GetObjectItemCaseSensitive(s, "fences"), id, ver) < 0 ? 1 : 0;
}
int bbf_pkgreg_installed(bbf_pkgreg *r, const char *package_id, const char *version) {
    cJSON *s;
    int v;
    if (!r || !package_id || !version) return BBF_E_ARG;
    if (!(s = load(r->path))) return BBF_E_IO;
    v = installed_in(s, package_id, version);
    cJSON_Delete(s);
    return v;
}
char *bbf_pkgreg_membership_json(bbf_pkgreg *r, bbf_error *err) {
    cJSON *s, *o;
    char *t, *res;
    if (!r) { bbf_err(err, BBF_E_ARG, "pkgreg-fixture", "NULL"); return NULL; }
    if (!(s = load(r->path))) { bbf_err(err, BBF_E_IO, "pkgreg-fixture", "unreadable"); return NULL; }
    o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "valid", cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(s, "valid")));
    cJSON_AddNumberToObject(o, "rev", cJSON_GetObjectItemCaseSensitive(s, "rev")->valuedouble);
    cJSON_AddItemToObject(o, "installed", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(s, "members"), 1));
    t = cJSON_PrintUnformatted(o);
    res = bbf_strdup(t ? t : "{}");
    cJSON_free(t);
    cJSON_Delete(o);
    cJSON_Delete(s);
    return res;
}

static char *array_json(bbf_pkgreg *r, const char *key, bbf_error *err) {
    cJSON *s;
    char *t, *o;
    if (!r) { bbf_err(err, BBF_E_ARG, "pkgreg-fixture", "NULL"); return NULL; }
    s = load(r->path);
    if (!s) { bbf_err(err, BBF_E_IO, "pkgreg-fixture", "unreadable"); return NULL; }
    t = cJSON_PrintUnformatted(cJSON_GetObjectItemCaseSensitive(s, key));
    o = bbf_strdup(t ? t : "[]");
    cJSON_free(t);
    cJSON_Delete(s);
    return o;
}
char *bbf_pkgreg_journal_json(bbf_pkgreg *r, bbf_error *err) { return array_json(r, "journal", err); }
char *bbf_pkgreg_fences_json(bbf_pkgreg *r, bbf_error *err) { return array_json(r, "fences", err); }

int bbf_pkgreg_fenced(bbf_pkgreg *r, const char *package_id, const char *version) {
    cJSON *s;
    int k;
    if (!r || !package_id || !version) return BBF_E_ARG;
    if (g_fx_reg_fence_unknown) return BBF_E_IO;
    s = load(r->path);
    if (!s) return BBF_E_IO;
    k = fence_index(cJSON_GetObjectItemCaseSensitive(s, "fences"), package_id, version);
    cJSON_Delete(s);
    return k >= 0 ? 1 : 0;
}

int bbf_pkgreg_backup(bbf_pkgreg *r, const char *dest_path, bbf_error *err) {
    char *d = NULL;
    size_t n = 0;
    int rc;
    if (!r || !dest_path) return bbf_err(err, BBF_E_ARG, "pkgreg-fixture", "NULL");
    if (bbf_exists(dest_path)) return bbf_err(err, BBF_E_CONFLICT, "pkgreg-fixture", "backup exists");
    if ((rc = bbf_read_file(r->path, &d, &n)) != BBF_OK) return bbf_err(err, rc, "pkgreg-fixture", "read");
    rc = bbf_write_file_atomic(dest_path, d, n);
    bbf_free(d);
    return rc;
}

int bbf_pkgreg_restore(const char *packages_root, const char *backup_path, bbf_error *err) {
    char path[1100], keep[1200], *d = NULL;
    size_t n = 0;
    cJSON *s;
    int rc;
    if (!packages_root || !backup_path) return bbf_err(err, BBF_E_ARG, "pkgreg-fixture", "NULL");
    if (open_on(packages_root)) return bbf_err(err, BBF_E_BUSY, "pkgreg-fixture", "packages.db is open (this or another process): close every handle first");
    if ((rc = bbf_read_file(backup_path, &d, &n)) != BBF_OK) return bbf_err(err, rc, "pkgreg-fixture", "backup unreadable");
    s = cJSON_ParseWithLength(d, n);
    bbf_free(d);
    if (!cJSON_IsObject(s) || !cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(s, "rev"))) { cJSON_Delete(s); return bbf_err(err, BBF_E_VERIFY, "pkgreg-fixture", "not a registry backup"); }
    {   /* restored membership is INVALID; the incarnation (epoch) is renewed beyond both states */
        cJSON *cur;
        double e = 0;
        state_path(packages_root, path, sizeof path);
        cur = load(path);
        if (cur && cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(cur, "epoch"))) e = cJSON_GetObjectItemCaseSensitive(cur, "epoch")->valuedouble;
        cJSON_Delete(cur);
        if (cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(s, "epoch")) && cJSON_GetObjectItemCaseSensitive(s, "epoch")->valuedouble > e) e = cJSON_GetObjectItemCaseSensitive(s, "epoch")->valuedouble;
        cJSON_DeleteItemFromObjectCaseSensitive(s, "epoch");
        cJSON_AddNumberToObject(s, "epoch", e + 1);
        cJSON_DeleteItemFromObjectCaseSensitive(s, "valid");
        cJSON_AddBoolToObject(s, "valid", 0);
    }
    snprintf(keep, sizeof keep, "%s.replaced-%lld", path, (long long)bbf_unix_ms());
    if (bbf_exists(path)) bbf_rename(path, keep);
    rc = store(path, s);
    cJSON_Delete(s);
    return rc;
}

int bbf_pkgreg_bind_storage(const char *packages_root, bbf_error *err) {
    if (!packages_root || !*packages_root) return bbf_err(err, BBF_E_ARG, "pkgreg-fixture", "NULL");
    if (g_fx_bound_root[0] && strcmp(g_fx_bound_root, packages_root)) return bbf_err(err, BBF_E_STATE, "pkgreg-fixture", "bound to another path");
    bbf_strlcpy(g_fx_bound_root, packages_root, sizeof g_fx_bound_root);
    return BBF_OK;
}
void fx_reg_unbind(void) { g_fx_bound_root[0] = 0; }   /* TEST-ONLY: storage has no unbind (one process, many cases) */

/* the storage side of the removal protocol (P1..P3 of bbf_pin_add), for race tests: a pin "commits" first, then reads
 * the fence in a fresh read; fenced or unknown -> the pin is released again and refused */
int fx_storage_pin_add(const char *packages_root, const char *id, const char *ver, int *pins) {
    bbf_pkgreg *r;
    int f;
    (*pins)++;                                  /* P1: committed in the workspace database */
    r = bbf_pkgreg_open(packages_root, NULL, NULL);
    f = r ? bbf_pkgreg_fenced(r, id, ver) : BBF_E_UNAVAILABLE;   /* P2: fresh read */
    bbf_pkgreg_close(r);
    if (f != 0) { (*pins)--; return f < 0 ? BBF_E_UNAVAILABLE : BBF_E_STATE; }   /* P3 */
    return BBF_OK;
}

/* ------------------------------------------------------------------ TEST-ONLY storage-extension emulation (v1.3.0) */
struct bbf_store { char user_root[1024]; char pins[1100]; };
bbf_store *fx_store_open(const char *user_root) {
    bbf_store *s = (bbf_store *)bbf_alloc(sizeof *s);
    if (!s) return NULL;
    memset(s, 0, sizeof *s);
    bbf_strlcpy(s->user_root, user_root, sizeof s->user_root);
    bbf_mkdirs(user_root);
    snprintf(s->pins, sizeof s->pins, "%s/fx-pins.json", user_root);
    return s;
}
void fx_store_close(bbf_store *s) { bbf_free(s); }
static cJSON *pins_load(const char *path) { cJSON *a = load(path); if (!cJSON_IsArray(a)) { cJSON_Delete(a); a = cJSON_CreateArray(); } return a; }
static unsigned g_uuid;
static void new_uuid(char out[37]) { snprintf(out, 37, "00000000-0000-4000-8000-%012x", ++g_uuid + (unsigned)(bbf_unix_ms() & 0xffff) * 65536u); }
static cJSON *pin_find(cJSON *a, const char *id) { cJSON *x; cJSON_ArrayForEach(x, a) if (!strcmp(str(x, "id"), id)) return x; return NULL; }
static void pin_set(cJSON *x, const char *k, cJSON *v) { cJSON_DeleteItemFromObjectCaseSensitive(x, k); cJSON_AddItemToObject(x, k, v); }
static int pin_release_reason(bbf_store *s, const char *pin_id, const char *why) {
    cJSON *a = pins_load(s->pins), *x = pin_find(a, pin_id);
    int rc = BBF_E_NOT_FOUND;
    if (x) {
        pin_set(x, "released_ms", cJSON_CreateNumber((double)bbf_unix_ms()));
        pin_set(x, "state", cJSON_CreateString("released"));
        pin_set(x, "released_reason", cJSON_CreateString(why));
        rc = store(s->pins, a);
    }
    cJSON_Delete(a);
    return rc;
}
static int pin_commit(bbf_store *s, const char *hk, const char *hid, const char *id, const char *ver, char out[37]) {
    cJSON *a = pins_load(s->pins), *o = cJSON_CreateObject();
    int rc;
    new_uuid(out);
    cJSON_AddStringToObject(o, "id", out);
    cJSON_AddStringToObject(o, "holder_kind", hk ? hk : "");
    cJSON_AddStringToObject(o, "holder_id", hid ? hid : "");
    cJSON_AddStringToObject(o, "package_id", id);
    cJSON_AddStringToObject(o, "version", ver);
    cJSON_AddNumberToObject(o, "created_ms", (double)bbf_unix_ms());
    cJSON_AddNullToObject(o, "released_ms");
    cJSON_AddStringToObject(o, "state", "unverified");
    cJSON_AddNullToObject(o, "fenced");
    cJSON_AddNullToObject(o, "released_reason");
    cJSON_AddBoolToObject(o, "installed", 0);
    cJSON_AddItemToArray(a, o);
    rc = store(s->pins, a);
    cJSON_Delete(a);
    return rc;
}
static int pin_mark_verified(bbf_store *s, const char *pin_id, int installed) {
    cJSON *a = pins_load(s->pins), *x = pin_find(a, pin_id);
    int rc = BBF_E_NOT_FOUND;
    if (x) { pin_set(x, "state", cJSON_CreateString("verified")); pin_set(x, "installed", cJSON_CreateBool(installed)); rc = store(s->pins, a); }
    cJSON_Delete(a);
    return rc;
}
static cJSON *bound_state(void) {
    char p[1100];
    if (!g_fx_bound_root[0]) return NULL;
    state_path(g_fx_bound_root, p, sizeof p);
    return load(p);
}
int bbf_pin_add(bbf_store *s, const bbf_scope *sc, const char *hk, const char *hid, const char *id, const char *ver, char out[37], bbf_error *err) {
    cJSON *st;
    int f;
    (void)sc;
    if (out) out[0] = 0;
    if (!s || !id || !ver || !out || !bbf_version_package_valid(ver)) return bbf_err(err, BBF_E_ARG, "storage-fixture", "bad pin");
    if (!g_fx_bound_root[0]) return bbf_err(err, BBF_E_UNAVAILABLE, "storage-fixture", "registry not bound");
    if (pin_commit(s, hk, hid, id, ver, out) != BBF_OK) return bbf_err(err, BBF_E_IO, "storage-fixture", "pin write");   /* P1 */
    st = bound_state();                                                                                                      /* P2 */
    f = st ? fence_index(cJSON_GetObjectItemCaseSensitive(st, "fences"), id, ver) >= 0 : -1;
    cJSON_Delete(st);
    if (f != 0) { pin_release_reason(s, out, f < 0 ? "fence_unreadable" : "fenced"); out[0] = 0; return bbf_err(err, f < 0 ? BBF_E_UNAVAILABLE : BBF_E_STATE, "storage-fixture", "fenced"); }
    pin_mark_verified(s, out, 0);
    return BBF_OK;
}
int bbf_pin_add_verified(bbf_store *s, const bbf_scope *sc, const char *hk, const char *hid, const char *id, const char *ver, char out[37], bbf_error *err) {
    cJSON *st;
    double e0;
    int v;
    const char *why = NULL;
    (void)sc;
    if (out) out[0] = 0;
    if (!s || !id || !ver || !out || !bbf_version_package_valid(ver)) return bbf_err(err, BBF_E_ARG, "storage-fixture", "bad pin");
    if (!g_fx_bound_root[0]) return bbf_err(err, BBF_E_UNAVAILABLE, "storage-fixture", "registry not bound");
    st = bound_state();                                                                                                     /* V0 */
    if (!st) return bbf_err(err, BBF_E_UNAVAILABLE, "storage-fixture", "registry unreadable");
    v = installed_in(st, id, ver);
    e0 = cJSON_GetObjectItemCaseSensitive(st, "epoch")->valuedouble;
    cJSON_Delete(st);
    if (v != 1) return bbf_err(err, BBF_E_STATE, "storage-fixture", "V0: %s", v == BBF_E_STATE ? "membership invalid" : "not installed");
    if (pin_commit(s, hk, hid, id, ver, out) != BBF_OK) return bbf_err(err, BBF_E_IO, "storage-fixture", "pin write");      /* V1 */
    if (g_fx_pin_between) g_fx_pin_between(g_fx_pin_between_user);
    st = bound_state();                                                                                                     /* V2 */
    if (!st) why = "registry_unreadable";
    else {
        v = installed_in(st, id, ver);
        if (v == BBF_E_STATE) why = "membership_invalid";
        else if (fence_index(cJSON_GetObjectItemCaseSensitive(st, "fences"), id, ver) >= 0) why = "fenced";
        else if (v != 1) why = "not_installed";
        else if (cJSON_GetObjectItemCaseSensitive(st, "epoch")->valuedouble != e0) why = "registry_changed";
    }
    cJSON_Delete(st);
    if (why) { pin_release_reason(s, out, why); out[0] = 0; return bbf_err(err, BBF_E_STATE, "storage-fixture", "V3: %s", why); }   /* V3 */
    pin_mark_verified(s, out, 1);                                                                                           /* V4 */
    return BBF_OK;
}
int bbf_pin_release(bbf_store *s, const bbf_scope *sc, const char *pin_id, bbf_error *err) {
    (void)sc;
    if (!s || !pin_id) return bbf_err(err, BBF_E_ARG, "storage-fixture", "NULL");
    return pin_release_reason(s, pin_id, "released_by_holder") == BBF_OK ? BBF_OK : bbf_err(err, BBF_E_NOT_FOUND, "storage-fixture", "no such pin");
}
char *bbf_pin_list_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    cJSON *a;
    char *t, *o;
    (void)sc;
    if (!s) { bbf_err(err, BBF_E_ARG, "storage-fixture", "NULL"); return NULL; }
    a = pins_load(s->pins);
    t = cJSON_PrintUnformatted(a);
    o = bbf_strdup(t ? t : "[]");
    cJSON_free(t);
    cJSON_Delete(a);
    return o;
}
/* TEST-ONLY: a workspace restore brings pins back as "restored" (D11-6) */
int fx_store_mark_restored(bbf_store *s) {
    cJSON *a = pins_load(s->pins), *x;
    int rc;
    cJSON_ArrayForEach(x, a) if (cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(x, "released_ms"))) pin_set(x, "state", cJSON_CreateString("restored"));
    rc = store(s->pins, a);
    cJSON_Delete(a);
    return rc;
}
int bbf_store_package_referenced(const bbf_store_config *cfg, const char *package_id, const char *version, int *count, bbf_error *err) {
    char p[1100];
    cJSON *a, *x;
    int n = 0;
    if (count) *count = 0;
    if (!cfg || !cfg->user_root || !package_id || !version || !count || !bbf_version_package_valid(version)) return bbf_err(err, BBF_E_ARG, "storage-fixture", "bad arguments");
    if (g_fx_refs_fail) return bbf_err(err, g_fx_refs_fail, "storage-fixture", "injected reference-count failure");
    snprintf(p, sizeof p, "%s/fx-pins.json", cfg->user_root);
    a = pins_load(p);
    cJSON_ArrayForEach(x, a)
        if (cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(x, "released_ms")) && !strcmp(str(x, "package_id"), package_id) && !strcmp(str(x, "version"), version)) n++;
    cJSON_Delete(a);
    *count = n;
    return BBF_OK;
}
