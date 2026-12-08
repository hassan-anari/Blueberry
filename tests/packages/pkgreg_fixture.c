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
 * backup/restore with handle exclusion. Fault knobs for tests are in pkgreg_fixture.h. */
#include "pkgreg_fixture.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf/bbf_platform.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>

struct bbf_pkgreg { char root[1024]; char path[1100]; };

int g_fx_reg_fail_commit;          /* > 0: the next commit fails with this status (nothing changed) */
int g_fx_reg_fence_unknown;        /* 1: bbf_pkgreg_fenced cannot establish the state */
int g_fx_reg_open_handles;
int g_fx_reg_commits;
char g_fx_bound_root[1024];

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
                cJSON_free(t);
                imported = 1;
            }
            cJSON_Delete(legacy);
        }
        bbf_free(d);
        cJSON_ReplaceItemInObjectCaseSensitive(s, "imported", cJSON_CreateBool(1));
    }
    if (store(r->path, s) != BBF_OK) { cJSON_Delete(s); bbf_free(r); bbf_err(err, BBF_E_IO, "pkgreg-fixture", "write"); return NULL; }
    if (info) {
        info->schema_version = 1;
        info->legacy_imported = imported;
        info->journal_entries = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(s, "journal"));
        info->fences = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(s, "fences"));
        info->rev = (int64_t)cJSON_GetObjectItemCaseSensitive(s, "rev")->valuedouble;
        snprintf(info->report, sizeof info->report, "FIXTURE registry%s", imported ? "; legacy registry.json imported" : "");
    }
    cJSON_Delete(s);
    g_fx_reg_open_handles++;
    bbf_err_clear(err);
    return r;
}

void bbf_pkgreg_close(bbf_pkgreg *r) {
    if (!r) return;
    g_fx_reg_open_handles--;
    bbf_free(r);
}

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

int bbf_pkgreg_commit(bbf_pkgreg *r, const bbf_pkgreg_commit_req *q, int64_t *new_rev, bbf_error *err) {
    cJSON *s, *j, *f, *x;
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
    }
    cJSON_ReplaceItemInObjectCaseSensitive(s, "rev", cJSON_CreateNumber((double)(rev + 1)));
    rc = store(r->path, s);
    cJSON_Delete(s);
    if (rc != BBF_OK) return bbf_err(err, rc, "pkgreg-fixture", "write failed");
    if (new_rev) *new_rev = rev + 1;
    g_fx_reg_commits++;
    bbf_err_clear(err);
    return BBF_OK;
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
    if (g_fx_reg_open_handles > 0) return bbf_err(err, BBF_E_BUSY, "pkgreg-fixture", "handles open");
    if ((rc = bbf_read_file(backup_path, &d, &n)) != BBF_OK) return bbf_err(err, rc, "pkgreg-fixture", "backup unreadable");
    s = cJSON_ParseWithLength(d, n);
    if (!cJSON_IsObject(s) || !cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(s, "rev"))) { cJSON_Delete(s); bbf_free(d); return bbf_err(err, BBF_E_VERIFY, "pkgreg-fixture", "not a registry backup"); }
    cJSON_Delete(s);
    state_path(packages_root, path, sizeof path);
    snprintf(keep, sizeof keep, "%s.replaced-%lld", path, (long long)bbf_unix_ms());
    if (bbf_exists(path)) bbf_rename(path, keep);
    rc = bbf_write_file_atomic(path, d, n);
    bbf_free(d);
    return rc;
}

int bbf_pkgreg_bind_storage(const char *packages_root, bbf_error *err) {
    if (!packages_root) return bbf_err(err, BBF_E_ARG, "pkgreg-fixture", "NULL");
    bbf_strlcpy(g_fx_bound_root, packages_root, sizeof g_fx_bound_root);
    return BBF_OK;
}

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
