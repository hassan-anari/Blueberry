/* Registry state, write-ahead journal and crash recovery. Owner: D-PACKAGES.
 * Provenance: PR #9 spikes/unified_foundation/src/core/bbf_pkg.c schema/tx_state/recover @ e078bf7 (installed
 * table, txlog with staged -> moved -> committed states, recovery at open). Adaptation: PR #9 opened a private
 * SQLite database; Phase 02 forbids a second database handle (only C opens databases, PH02-DEC-011). Until C's
 * package-registry migration and the storage extension (C PR #15, CR-C-01) are published contracts, the registry is
 * persisted as two small JSON documents written with A's bbf_write_file_atomic (write tmp, fsync, rename). The seam is
 * pkg_reg_load/pkg_reg_save + pkg_journal_*; moving to C's API replaces only this file (REQ D-03).
 *
 * Durability: every directory move into store/ is recorded in journal.json BEFORE it happens ("moving"), and the
 * registry is saved BEFORE the journal entry is retired ("committed"). Recovery at open therefore decides every
 * interrupted transaction from durable state alone:
 *   begin/staged : remove staging; nothing was activated
 *   moving       : target is in the registry -> keep (commit reached disk) else remove target + staging
 *   committed    : remove staging leftovers, retire entry
 *   removing     : registry already dropped the version -> finish deleting its directory */
#include "pkg_internal.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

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

static cJSON *new_registry(void) {
    cJSON *r = cJSON_CreateObject();
    cJSON_AddNumberToObject(r, "schema", 1);
    cJSON_AddNumberToObject(r, "catalog_serial", 0);
    cJSON_AddItemToObject(r, "packages", cJSON_CreateObject());
    cJSON_AddItemToObject(r, "pins", cJSON_CreateArray());
    return r;
}

int pkg_reg_load(bbf_pkgmgr *pm, bbf_error *err) {
    char *d = NULL;
    size_t n = 0;
    int rc = bbf_read_file(pm->reg_path, &d, &n);
    cJSON *r;
    if (rc == BBF_E_NOT_FOUND || (rc == BBF_OK && n == 0)) {
        bbf_free(d);
        pm->reg = new_registry();
        return BBF_OK;
    }
    if (rc != BBF_OK) return bbf_err(err, rc, "pkg", "cannot read registry");
    r = cJSON_ParseWithLength(d, n);
    bbf_free(d);
    if (!cJSON_IsObject(r) || !cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(r, "packages")) ||
        !cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(r, "pins"))) {
        cJSON_Delete(r);
        /* never silently reset: a corrupt registry is preserved for diagnosis and the manager refuses to open */
        return bbf_err(err, BBF_E_FORMAT, "pkg", "registry.json is corrupt; refusing to guess (kept for recovery)");
    }
    pm->reg = r;
    {
        const cJSON *s = cJSON_GetObjectItemCaseSensitive(r, "catalog_serial");
        pm->catalog_serial = cJSON_IsNumber(s) ? (int64_t)s->valuedouble : 0;
    }
    return BBF_OK;
}

int pkg_reg_save(bbf_pkgmgr *pm, bbf_error *err) {
    char *s;
    int rc;
    cJSON_ReplaceItemInObjectCaseSensitive(pm->reg, "catalog_serial", cJSON_CreateNumber((double)pm->catalog_serial));
    s = cJSON_Print(pm->reg);
    if (!s) return bbf_err(err, BBF_E_INTERNAL, "pkg", "registry serialisation failed");
    rc = bbf_write_file_atomic(pm->reg_path, s, strlen(s));
    cJSON_free(s);
    if (rc != BBF_OK) return bbf_err(err, rc, "pkg", "registry write failed (%s)", bbf_status_name(rc));
    return BBF_OK;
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

/* ------------------------------------------------------------------ journal */
static cJSON *journal_load(bbf_pkgmgr *pm) {
    char *d = NULL;
    size_t n = 0;
    cJSON *j = NULL;
    if (bbf_read_file(pm->journal_path, &d, &n) == BBF_OK && n) j = cJSON_ParseWithLength(d, n);
    bbf_free(d);
    if (!cJSON_IsArray(j)) { cJSON_Delete(j); j = cJSON_CreateArray(); }
    return j;
}
static int journal_store(bbf_pkgmgr *pm, cJSON *j) {
    char *s = cJSON_PrintUnformatted(j);
    int rc;
    if (!s) return BBF_E_INTERNAL;
    rc = bbf_write_file_atomic(pm->journal_path, s, strlen(s));
    cJSON_free(s);
    return rc;
}

int pkg_journal_put(bbf_pkgmgr *pm, const pkg_tx *tx, bbf_error *err) {
    cJSON *j = journal_load(pm), *e, *o;
    int i = 0, rc;
    cJSON_ArrayForEach(e, j) {
        const cJSON *t = cJSON_GetObjectItemCaseSensitive(e, "txid");
        if (cJSON_IsString(t) && !strcmp(t->valuestring, tx->txid)) break;
        i++;
    }
    o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "txid", tx->txid);
    cJSON_AddStringToObject(o, "op", tx->op);
    cJSON_AddStringToObject(o, "id", tx->id);
    cJSON_AddStringToObject(o, "version", tx->version);
    cJSON_AddStringToObject(o, "state", tx->state);
    cJSON_AddStringToObject(o, "stage", tx->stage);
    cJSON_AddStringToObject(o, "target", tx->target);
    cJSON_AddNumberToObject(o, "ts", (double)bbf_unix_ms());
    if (e) cJSON_ReplaceItemInArray(j, i, o); else cJSON_AddItemToArray(j, o);
    rc = journal_store(pm, j);
    cJSON_Delete(j);
    if (rc != BBF_OK) return bbf_err(err, rc, "pkg", "journal write failed (%s)", bbf_status_name(rc));
    return BBF_OK;
}

int pkg_journal_del(bbf_pkgmgr *pm, const char *txid) {
    cJSON *j = journal_load(pm), *e;
    int i = 0, rc;
    cJSON_ArrayForEach(e, j) {
        const cJSON *t = cJSON_GetObjectItemCaseSensitive(e, "txid");
        if (cJSON_IsString(t) && !strcmp(t->valuestring, txid)) { cJSON_DeleteItemFromArray(j, i); break; }
        i++;
    }
    rc = journal_store(pm, j);
    cJSON_Delete(j);
    return rc;
}

/* a journal path is only ever acted on when it lies inside our own staging/store roots (defence against a tampered
 * journal pointing rmtree elsewhere) */
static int inside(const char *path, const char *root) {
    size_t n = strlen(root);
    return path[0] && !strncmp(path, root, n) && (path[n] == '/' || path[n] == '\\') && !strstr(path + n, "..");
}

int pkg_recover(bbf_pkgmgr *pm) {
    cJSON *j = journal_load(pm), *e;
    int handled = 0, broken = 0;
    cJSON_ArrayForEach(e, j) {
        const cJSON *st = cJSON_GetObjectItemCaseSensitive(e, "state"), *op = cJSON_GetObjectItemCaseSensitive(e, "op"),
                    *id = cJSON_GetObjectItemCaseSensitive(e, "id"), *ver = cJSON_GetObjectItemCaseSensitive(e, "version"),
                    *stage = cJSON_GetObjectItemCaseSensitive(e, "stage"), *target = cJSON_GetObjectItemCaseSensitive(e, "target");
        const char *s = cJSON_IsString(st) ? st->valuestring : "", *o = cJSON_IsString(op) ? op->valuestring : "",
                   *pid = cJSON_IsString(id) ? id->valuestring : "", *pv = cJSON_IsString(ver) ? ver->valuestring : "",
                   *sg = cJSON_IsString(stage) ? stage->valuestring : "", *tg = cJSON_IsString(target) ? target->valuestring : "";
        int in_reg = pkg_reg_ver(pm, pid, pv) != NULL;
        if (sg[0] && inside(sg, pm->staging)) bbf_rmtree(sg);
        if (!strcmp(o, "install")) {
            if (!strcmp(s, "moving") && !in_reg && tg[0] && inside(tg, pm->store)) {
                bbf_rmtree(tg);
                pkg_report(pm, "rolled back interrupted install %s@%s", pid, pv);
            } else if (!strcmp(s, "begin") || !strcmp(s, "staged")) {
                pkg_report(pm, "discarded interrupted staging %s@%s", pid, pv);
            } else {
                pkg_report(pm, "completed install %s@%s", pid, pv);
            }
        } else if (!strcmp(o, "remove")) {
            if (!in_reg && tg[0] && inside(tg, pm->store)) bbf_rmtree(tg);
            pkg_report(pm, "%s removal of %s@%s", in_reg ? "abandoned" : "completed", pid, pv);
        }
        handled++;
    }
    cJSON_Delete(j);
    if (handled) { cJSON *empty = cJSON_CreateArray(); journal_store(pm, empty); cJSON_Delete(empty); }
    /* consistency: every registered version must still have its signed manifest on disk */
    {
        cJSON *pk = cJSON_GetObjectItemCaseSensitive(pm->reg, "packages"), *p;
        cJSON_ArrayForEach(p, pk) {
            cJSON *vs = cJSON_GetObjectItemCaseSensitive(p, "versions"), *v;
            cJSON_ArrayForEach(v, vs) {
                char dir[PKG_PATH_MAX], mf[PKG_PATH_MAX];
                cJSON *stt = cJSON_GetObjectItemCaseSensitive(v, "state");
                pkg_store_dir(pm, p->string, v->string, dir, sizeof dir);
                if (bbf_path_join(mf, sizeof mf, dir, "manifest.json") != BBF_OK || !bbf_exists(mf)) {
                    if (!cJSON_IsString(stt) || strcmp(stt->valuestring, "broken")) {
                        cJSON_ReplaceItemInObjectCaseSensitive(v, "state", cJSON_CreateString("broken"));
                        pkg_report(pm, "%s@%s missing on disk: marked broken", p->string, v->string);
                        broken++;
                    }
                }
            }
        }
    }
    if (broken) pkg_reg_save(pm, NULL);
    /* staging root is ours alone: anything left there without a journal entry is garbage */
    if (bbf_exists(pm->staging)) { bbf_rmtree(pm->staging); }
    bbf_mkdirs(pm->staging);
    if (!pm->report[0]) pkg_report(pm, "clean (no interrupted transactions)");
    return handled;
}
