/* C-STORAGE package-version pins: content/brand/workspace/template holders reference an EXACT package version.
 * D's garbage collector asks bbf_store_package_referenced() before removing a version; the answer covers every
 * workspace and fails closed when any workspace cannot be read. Pins are released, never deleted (history).
 * Provenance: content_pin table from PR #9 src/core/bbf_project.c migration v1->v2 @ e078bf7, generalised to typed
 * holders with release semantics (DEC-011: D persists through C's API, no private package DB handle).
 * Identity (v1.1.0 F-13/F-18.4): a pin names exactly one version. version must satisfy bbf_version_package_valid()
 * (canonical SemVer 2.0.0 without build metadata), else BBF_E_ARG; matching is byte-exact (BINARY collation on a STRICT
 * TEXT column, the same rule as bbf_version_identical), never precedence-equal and never a range. */
/* DEC-011 pin protocol (bbf_pkgreg.h "pinner", CR-002 r2 D11-2/D11-3/D11-9), storage-owned part:
 *   P0 fresh fence probe (bb_stg_fence_probe: new connection, new read transaction): fenced or unknown -> refuse, no pin;
 *   P1 commit the pin with state 'pending' and the epoch read at P0 (its own durable transaction: synchronous=FULL;
 *      bbf_pin_add refuses inside an explicit transaction, whose commit would come after P2, BBF_E_STATE);
 *   P2 fresh fence probe AFTER the P1 commit returned;
 *   P3 fenced, unknown, or the epoch changed since P0 (a fence was set or cleared, or packages.db was restored, while the
 *      pin was being committed: an absent fence alone never proves the version is installed) -> release the pin with a
 *      recorded reason and fail (BBF_E_STATE, or BBF_E_BUSY / BBF_E_UNAVAILABLE when the state cannot be read);
 *   P4 otherwise mark it verified (delete its state row) and succeed.
 * A crash between P1 and P3/P4 leaves a 'pending' pin: it still counts as a reference (fail-safe), is listed with
 * "state":"unverified" and can be released (D11-9); nothing is collected silently.
 * Documented guarantee (contract v1.3.0, CR-C-06): bbf_pin_add never establishes installation; it cannot tell a version
 * removed completely before P0 (fence set and cleared) or never installed from an installed one. Holders that need an
 * installed package use bbf_pin_add_verified (installed-version membership, V0..V4, below). */
#include "bb_stg_internal.h"
#include <string.h>

#if defined(BB_STG_TEST_HOOKS)
static void (*g_pin_hook)(void *);
static void *g_pin_hook_user;
void bb_stg_test_set_pin_hook(void (*fn)(void *user), void *user) { g_pin_hook = fn; g_pin_hook_user = user; }
#define PIN_HOOK() do { if (g_pin_hook) g_pin_hook(g_pin_hook_user); } while (0)
#else
#define PIN_HOOK() do { } while (0)
#endif

static int pkg_id_ok(const char *p) {
    size_t i, n = p ? strlen(p) : 0;
    if (n < 1 || n > 128) return 0;
    for (i = 0; i < n; i++) if (!((p[i] >= 'a' && p[i] <= 'z') || (p[i] >= '0' && p[i] <= '9') || p[i] == '.' || p[i] == '_' || p[i] == '-')) return 0;
    return 1;
}

/* scope, identity and holder checks shared by bbf_pin_add and bbf_pin_add_verified (nothing written) */
static int pin_validate(bbf_store *s, const bbf_scope *sc, const char *holder_kind, const char *holder_id, const char *package_id,
                        const char *version, char out_pin_id[37], bbf_error *err) {
    int rc = bb_stg_check_scope(s, sc, err);
    if (rc) return rc;
    if (s->schema < 2) return bbf_err(err, BBF_E_STATE, "storage", "pins require schema 2");
    if (!out_pin_id || !holder_kind || !bb_stg_valid_id(holder_id) || !pkg_id_ok(package_id) || !bbf_version_package_valid(version))
        return bbf_err(err, BBF_E_ARG, "storage", "invalid pin (package id a-z0-9._-, canonical SemVer without build metadata)");
    if (!strcmp(holder_kind, "content")) {
        sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT 1 FROM content_item WHERE id=? AND workspace_id=? AND brand_id=?", "sss",
                                       holder_id, sc->workspace_id, sc->brand_id);
        int ok = st && sqlite3_step(st) == SQLITE_ROW;
        sqlite3_finalize(st);
        if (!ok) return bbf_err(err, BBF_E_FORBIDDEN, "storage", "pin holder is not a content item of this brand");
    } else if (!strcmp(holder_kind, "brand")) {
        if (strcmp(holder_id, sc->brand_id) != 0) return bbf_err(err, BBF_E_FORBIDDEN, "storage", "pin holder is another brand");
    } else if (!strcmp(holder_kind, "workspace")) {
        if (strcmp(holder_id, sc->workspace_id) != 0) return bbf_err(err, BBF_E_FORBIDDEN, "storage", "pin holder is another workspace");
    } else if (strcmp(holder_kind, "template") != 0) {
        return bbf_err(err, BBF_E_ARG, "storage", "unknown holder kind");
    }
    if (s->tx_depth) return bbf_err(err, BBF_E_STATE, "storage", "a pin commits on its own: finish the explicit transaction first (D11-3)");
    if (s->schema < 3) return bbf_err(err, BBF_E_STATE, "storage", "pins require schema 3");
    return BBF_OK;
}

/* record a released pin (P3/V3): the pin stays listed with its reason; nothing is deleted */
static void pin_release_reason(bbf_store *s, const char *pin_id, const char *why) {
    int r3 = bb_stg_wbegin(s, NULL);
    if (!r3) r3 = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE package_pin SET released_ms=? WHERE id=? AND released_ms IS NULL", "Is", bbf_unix_ms(), pin_id));
    if (!r3) r3 = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE package_pin_state SET state='released', reason=?, updated_ms=? WHERE pin_id=?", "sIs", why, bbf_unix_ms(), pin_id));
    r3 = bb_stg_wend(s, r3 ? bb_stg_map(s->db, r3, NULL, "release") : BBF_OK, NULL);
    if (r3) bbf_log(BBF_LOG_WARN, "storage", "pin %s stays unverified (release failed: %s); it is listed and can be released", pin_id, bbf_status_name(r3));
}

/* P1/V1: the pin and its 'pending' state with the epoch read at P0/V0, one durable transaction */
static int pin_commit_pending(bbf_store *s, const bbf_scope *sc, const char *holder_kind, const char *holder_id, const char *package_id,
                              const char *version, const char *epoch, char out_pin_id[37], bbf_error *err) {
    int rc;
    if (bb_stg_uuid(out_pin_id)) { out_pin_id[0] = 0; return bbf_err(err, BBF_E_INTERNAL, "storage", "no OS randomness for ids"); }
    rc = bb_stg_wbegin(s, err);
    if (rc) { out_pin_id[0] = 0; return rc; }
    rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO package_pin(id,workspace_id,brand_id,holder_kind,holder_id,package_id,version,created_ms)"
                                             " VALUES(?,?,?,?,?,?,?,?)", "sssssssI", out_pin_id, sc->workspace_id, sc->brand_id, holder_kind,
                                      holder_id, package_id, version, bbf_unix_ms()));
    if (!rc) rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO package_pin_state(pin_id,state,epoch,reason,updated_ms) VALUES(?,'pending',?,NULL,?)",
                                               "ssI", out_pin_id, epoch, bbf_unix_ms()));
    if (rc) rc = bb_stg_map(s->db, rc, err, "pin");
    rc = bb_stg_wend(s, rc, err);
    if (rc) out_pin_id[0] = 0;
    return rc;
}

int bbf_pin_add(bbf_store *s, const bbf_scope *sc, const char *holder_kind, const char *holder_id, const char *package_id,
               const char *version, char out_pin_id[37], bbf_error *err) {
    int rc;
    if (out_pin_id) out_pin_id[0] = 0;
    rc = pin_validate(s, sc, holder_kind, holder_id, package_id, version, out_pin_id, err);
    if (rc) return rc;
    {
        int fenced = 1;
        char e0[80], e1[80];
        const char *why = NULL;
        rc = bb_stg_fence_probe(package_id, version, &fenced, e0, err);                       /* P0 */
        if (rc) return rc;
        if (fenced) return bbf_err(err, BBF_E_STATE, "storage", "%s %s is being removed (fenced): pin refused", package_id, version);
        rc = pin_commit_pending(s, sc, holder_kind, holder_id, package_id, version, e0, out_pin_id, err);   /* P1 */
        if (rc) return rc;
        bbf_crash_point("storage.pin.after_commit");
        PIN_HOOK();
        {
            bbf_error e2;
            int prc = bb_stg_fence_probe(package_id, version, &fenced, e1, &e2);                /* P2 */
            if (prc) { why = "fence_unreadable"; rc = prc; if (err) *err = e2; }
            else if (fenced) { why = "fenced"; rc = bbf_err(err, BBF_E_STATE, "storage", "%s %s was fenced while the pin was committed: pin released", package_id, version); }
            else if (strcmp(e0, e1) != 0) { why = "fence_changed"; rc = bbf_err(err, BBF_E_STATE, "storage", "%s %s: the removal state changed while the pin was committed: pin released, retry after checking the registry", package_id, version); }
        }
        bbf_crash_point("storage.pin.after_probe");
        if (why) {                                                                           /* P3 */
            pin_release_reason(s, out_pin_id, why);
            out_pin_id[0] = 0;
            return rc;
        }
        rc = bb_stg_wbegin(s, err);                                                           /* P4 */
        if (!rc) {
            rc = bb_stg_step_done(bb_stg_prep(s->db, "DELETE FROM package_pin_state WHERE pin_id=? AND state='pending'", "s", out_pin_id));
            if (rc) rc = bb_stg_map(s->db, rc, err, "pin verify");
            rc = bb_stg_wend(s, rc, err);
        }
        if (rc) {   /* verified but not recorded: the pin stays 'pending' (listed unverified, still counted); caller sees the error */
            out_pin_id[0] = 0;
            return rc;
        }
        return BBF_OK;
    }
}

/* v1.3.0 (PH02-CR-003, resolves CR-C-06): pin a version the registry's authoritative membership says is INSTALLED.
 *   V0 fresh membership probe (new connection, new read transaction): valid set, member, not fenced -> else BBF_E_STATE
 *      (BBF_E_UNAVAILABLE / BBF_E_BUSY when it cannot be read), nothing written;
 *   V1 commit the pin 'pending' with the V0 registry epoch (durable, refused inside an explicit transaction: D11-3);
 *   V2 AFTER V1 returned: a second fresh probe; the incarnation and the whole epoch (every fence and membership event of
 *      ANY version) must be unchanged and the version still a valid, unfenced member;
 *   V3 otherwise release it with the reason (registry_changed for a new incarnation or any event, membership_invalid,
 *      fenced, not_installed, registry_unreadable) and fail; out_pin_id cleared, the released pin stays listed;
 *   V4 mark it verified and record the historical installed proof (package_pin_installed) in ONE transaction.
 * No caller observation is an input: storage decides only from its own fresh reads (S10). A crash between V1 and V3/V4
 * leaves a 'pending' pin: listed unverified with "installed": false, counted, releasable (S13, D11-9). */
int bbf_pin_add_verified(bbf_store *s, const bbf_scope *sc, const char *holder_kind, const char *holder_id, const char *package_id,
                         const char *version, char out_pin_id[37], bbf_error *err) {
    bb_stg_member_state v0, v2;
    const char *why = NULL;
    int rc;
    if (out_pin_id) out_pin_id[0] = 0;
    rc = pin_validate(s, sc, holder_kind, holder_id, package_id, version, out_pin_id, err);
    if (rc) return rc;
    if (s->schema < 4) return bbf_err(err, BBF_E_STATE, "storage", "verified pins require workspace schema 4");
    rc = bb_stg_member_probe(package_id, version, &v0, err);                                  /* V0 */
    if (rc) return rc;
    if (!v0.valid) return bbf_err(err, BBF_E_STATE, "storage", "installed-version membership is not verified yet (INVALID): %s %s cannot be pinned", package_id, version);
    if (v0.fenced) return bbf_err(err, BBF_E_STATE, "storage", "%s %s is being removed (fenced): pin refused", package_id, version);
    if (!v0.member) return bbf_err(err, BBF_E_STATE, "storage", "%s %s is not installed: pin refused", package_id, version);
    rc = pin_commit_pending(s, sc, holder_kind, holder_id, package_id, version, v0.epoch, out_pin_id, err);   /* V1 */
    if (rc) return rc;
    bbf_crash_point("storage.pinv.after_commit");
    PIN_HOOK();
    {
        bbf_error e2;
        int prc = bb_stg_member_probe(package_id, version, &v2, &e2);                       /* V2 */
        if (prc) { why = "registry_unreadable"; rc = prc; if (err) *err = e2; }
        else if (strcmp(v0.incarnation, v2.incarnation) != 0) why = "registry_changed";
        else if (!v2.valid) why = "membership_invalid";
        else if (v2.fenced) why = "fenced";
        else if (!v2.member) why = "not_installed";
        else if (strcmp(v0.epoch, v2.epoch) != 0) why = "registry_changed";
        if (why && !prc)
            rc = bbf_err(err, BBF_E_STATE, "storage", "%s %s: %s while the pin was committed: pin released", package_id, version,
                         !strcmp(why, "registry_changed") ? "the registry changed" : !strcmp(why, "membership_invalid") ? "membership became unverified" :
                         !strcmp(why, "fenced") ? "the version was fenced" : "the version was removed");
    }
    bbf_crash_point("storage.pinv.after_probe");
    if (why) {                                                                               /* V3 */
        pin_release_reason(s, out_pin_id, why);
        out_pin_id[0] = 0;
        return rc;
    }
    rc = bb_stg_wbegin(s, err);                                                               /* V4 */
    if (!rc) {
        rc = bb_stg_step_done(bb_stg_prep(s->db, "DELETE FROM package_pin_state WHERE pin_id=? AND state='pending'", "s", out_pin_id));
        if (!rc && sqlite3_changes(s->db) != 1) rc = SQLITE_CONSTRAINT;
        if (!rc) rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO package_pin_installed(pin_id, epoch, verified_ms) VALUES(?,?,?)", "ssI",
                                                   out_pin_id, v2.epoch, bbf_unix_ms()));
        if (rc) rc = bb_stg_map(s->db, rc, err, "pin verify");
        rc = bb_stg_wend(s, rc, err);
    }
    if (rc) { out_pin_id[0] = 0; return rc; }   /* not recorded: stays 'pending' (listed unverified, counted) */
    return BBF_OK;
}

int bbf_pin_release(bbf_store *s, const bbf_scope *sc, const char *pin_id, bbf_error *err) {
    int rc = bb_stg_check_scope(s, sc, err);
    if (rc) return rc;
    if (!bb_stg_valid_id(pin_id)) return bbf_err(err, BBF_E_ARG, "storage", "invalid pin id");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE package_pin SET released_ms=? WHERE id=? AND workspace_id=? AND brand_id=? AND released_ms IS NULL",
                                      "Isss", bbf_unix_ms(), pin_id, sc->workspace_id, sc->brand_id));
    if (rc) rc = bb_stg_map(s->db, rc, err, "release pin");
    else if (sqlite3_changes(s->db) != 1) rc = bbf_err(err, BBF_E_NOT_FOUND, "storage", "pin not found in this scope or already released");
    else if (s->schema >= 3) {   /* an unverified / restored pin released by its holder (D11-9): state recorded, not deleted */
        rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE package_pin_state SET state='released', reason='released_by_holder', updated_ms=? WHERE pin_id=?",
                                          "Is", bbf_unix_ms(), pin_id));
        if (rc) rc = bb_stg_map(s->db, rc, err, "release pin");
    }
    return bb_stg_wend(s, rc, err);
}

/* D11-9: every pin is listed with its verification state and, for an unreleased pin, whether its version is fenced now:
 *   additive keys (contract keys unchanged): "state": "verified" | "unverified" (P1 committed, P2 never finished) |
 *   "restored" (came back with a restored workspace, never verified against the current registry, D11-6) | "released";
 *   "fenced": true | false | null (registry not bound or unreadable: unknown); "released_reason": null | "fenced" |
 *   "fence_changed" | "fence_unreadable" | "released_by_holder". Stale pins are reported, never collected. */
typedef struct fence_cache { char id[130], ver[70]; int f; } fence_cache;
char *bbf_pin_list_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    sqlite3_stmt *st;
    bb_stg_buf b;
    int first = 1, n = 0;
    fence_cache fc[16];
    if (bb_stg_check_scope(s, sc, err)) return NULL;
    {
        static const char *const Q4 =
            "SELECT p.id,p.holder_kind,p.holder_id,p.package_id,p.version,p.created_ms,p.released_ms,"
            " CASE WHEN p.released_ms IS NOT NULL THEN 'released' WHEN ps.state='pending' THEN 'unverified' WHEN ps.state='restored' THEN 'restored'"
            " ELSE 'verified' END, ps.reason, pi.pin_id IS NOT NULL FROM package_pin p LEFT JOIN package_pin_state ps ON ps.pin_id=p.id"
            " LEFT JOIN package_pin_installed pi ON pi.pin_id=p.id WHERE p.workspace_id=? AND p.brand_id=? ORDER BY p.created_ms, p.id";
        static const char *const Q3 =
            "SELECT p.id,p.holder_kind,p.holder_id,p.package_id,p.version,p.created_ms,p.released_ms,"
            " CASE WHEN p.released_ms IS NOT NULL THEN 'released' WHEN ps.state='pending' THEN 'unverified' WHEN ps.state='restored' THEN 'restored'"
            " ELSE 'verified' END, ps.reason, 0 FROM package_pin p LEFT JOIN package_pin_state ps ON ps.pin_id=p.id"
            " WHERE p.workspace_id=? AND p.brand_id=? ORDER BY p.created_ms, p.id";
        static const char *const Q2 =
            "SELECT id,holder_kind,holder_id,package_id,version,created_ms,released_ms, CASE WHEN released_ms IS NULL THEN 'verified'"
            " ELSE 'released' END, NULL, 0 FROM package_pin WHERE workspace_id=? AND brand_id=? ORDER BY created_ms, id";
        st = bb_stg_prep(s->db, s->schema >= 4 ? Q4 : s->schema >= 3 ? Q3 : Q2, "ss", sc->workspace_id, sc->brand_id);
    }
    if (!st) { bbf_err(err, BBF_E_DB, "storage", "pin list failed"); return NULL; }
    memset(&b, 0, sizeof b);
    bb_stg_buf_add(&b, "[");
    for (;;) {
        int rc = sqlite3_step(st), i, f = -1;
        const char *pkg, *ver;
        if (rc == SQLITE_DONE) break;
        if (rc != SQLITE_ROW) { sqlite3_finalize(st); bbf_free(bb_stg_buf_take(&b)); bb_stg_map(s->db, rc, err, "pin list"); return NULL; }
        pkg = bb_stg_col(st, 3);
        ver = bb_stg_col(st, 4);
        if (sqlite3_column_type(st, 6) == SQLITE_NULL) {   /* fresh fence read per (id, version), at most 16 cached per call */
            for (i = 0; i < n; i++) if (!strcmp(fc[i].id, pkg) && !strcmp(fc[i].ver, ver)) { f = fc[i].f; break; }
            if (i == n) {
                int fenced = 0;
                char ep[80];
                f = bb_stg_fence_probe(pkg, ver, &fenced, ep, NULL) == BBF_OK ? fenced : -1;
                if (n < 16) { bbf_strlcpy(fc[n].id, pkg, sizeof fc[n].id); bbf_strlcpy(fc[n].ver, ver, sizeof fc[n].ver); fc[n].f = f; n++; }
            }
        }
        bb_stg_buf_add(&b, first ? "{\"id\":" : ",{\"id\":");
        first = 0;
        bb_stg_buf_json_str(&b, bb_stg_col(st, 0));
        bb_stg_buf_add(&b, ",\"holder_kind\":"); bb_stg_buf_json_str(&b, bb_stg_col(st, 1));
        bb_stg_buf_add(&b, ",\"holder_id\":"); bb_stg_buf_json_str(&b, bb_stg_col(st, 2));
        bb_stg_buf_add(&b, ",\"package_id\":"); bb_stg_buf_json_str(&b, pkg);
        bb_stg_buf_add(&b, ",\"version\":"); bb_stg_buf_json_str(&b, ver);
        bb_stg_buf_fmt(&b, ",\"created_ms\":%lld", (long long)sqlite3_column_int64(st, 5));
        if (sqlite3_column_type(st, 6) == SQLITE_NULL) bb_stg_buf_add(&b, ",\"released_ms\":null");
        else bb_stg_buf_fmt(&b, ",\"released_ms\":%lld", (long long)sqlite3_column_int64(st, 6));
        bb_stg_buf_add(&b, ",\"state\":"); bb_stg_buf_json_str(&b, bb_stg_col(st, 7));
        bb_stg_buf_add(&b, f < 0 ? ",\"fenced\":null" : f ? ",\"fenced\":true" : ",\"fenced\":false");
        if (sqlite3_column_type(st, 8) == SQLITE_NULL) bb_stg_buf_add(&b, ",\"released_reason\":null");
        else { bb_stg_buf_add(&b, ",\"released_reason\":"); bb_stg_buf_json_str(&b, bb_stg_col(st, 8)); }
        /* v1.3.0 "installed": historical proof recorded at V4 of bbf_pin_add_verified (CR3-03: never current installation) */
        bb_stg_buf_add(&b, sqlite3_column_int(st, 9) ? ",\"installed\":true}" : ",\"installed\":false}");
    }
    sqlite3_finalize(st);
    bb_stg_buf_add(&b, "]");
    {
        char *out = bb_stg_buf_take(&b);
        if (!out) bbf_err(err, BBF_E_INTERNAL, "storage", "out of memory");
        return out;
    }
}

typedef struct ref_ctx { const bbf_store_config *cfg; const char *pkg, *ver; int count, bad; bbf_error *err; } ref_ctx;
static void ref_one(const char *name, int is_dir, void *u) {
    ref_ctx *c = (ref_ctx *)u;
    char dir[BB_STG_PATH_MAX], dbp[BB_STG_PATH_MAX];
    sqlite3 *db = NULL;
    sqlite3_stmt *st;
    int schema;
    if (!is_dir || !bb_stg_valid_id(name) || c->bad) return;
    bb_stg_lock lk;
    int lrc;
    if (bb_stg_ws_dir(c->cfg, name, dir, sizeof dir) || bb_stg_join(dbp, sizeof dbp, dir, BB_STG_DB_NAME)) { c->bad = BBF_E_ARG; return; }
    if (bb_stg_exists(dbp) != 1) { c->bad = bbf_err(c->err, BBF_E_DB, "storage", "workspace %s has no database: not safe to collect", name); return; }
    lrc = bb_stg_lock_acquire(dir, 0, &lk);   /* a restore/downgrade in progress: unknown pins, fail closed */
    if (lrc) { c->bad = bbf_err(c->err, lrc, "storage", "workspace %s is locked (%s): not safe to collect", name, bbf_status_name(lrc)); return; }
    if (bb_stg_sqlite_open(dbp, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        sqlite3_close(db);
        bb_stg_lock_release(&lk);
        c->bad = bbf_err(c->err, BBF_E_DB, "storage", "workspace %s unreadable: not safe to collect", name);
        return;
    }
    sqlite3_busy_timeout(db, 2000);
    schema = bb_stg_read_schema(db);
    if (schema < 0 || schema > bb_stg_latest_schema()) {
        c->bad = bbf_err(c->err, schema < 0 ? BBF_E_DB : BBF_E_INCOMPATIBLE, "storage", "workspace %s schema not readable by this build", name);
    } else if (schema >= 2) {
        st = bb_stg_prep(db, "SELECT count(*) FROM package_pin WHERE package_id=? AND version=? AND released_ms IS NULL", "ss", c->pkg, c->ver);
        if (st && sqlite3_step(st) == SQLITE_ROW) c->count += sqlite3_column_int(st, 0);
        else c->bad = bbf_err(c->err, BBF_E_DB, "storage", "pin query failed in %s", name);
        sqlite3_finalize(st);
    }
    sqlite3_close(db);
    bb_stg_lock_release(&lk);
}

/* D11-1: "all workspaces" is a defined, persistent set: every workspace directory under <user_root>/workspaces PLUS every
 * workspace ever recorded in <user_root>/workspace-set/ (a marker written when a workspace is created or first opened,
 * never removed by storage). A recorded workspace whose directory or database is gone, locked (restore/downgrade in
 * progress), unreadable or of an unknown schema makes the whole answer an error: the remover must fail closed. */
typedef struct known_ctx { ref_ctx *rc; const char *base; } known_ctx;
static void known_one(const char *name, int is_dir, void *u) {
    known_ctx *k = (known_ctx *)u;
    char dir[BB_STG_PATH_MAX];
    if (is_dir || k->rc->bad) return;
    if (!bb_stg_valid_id(name)) return;   /* not a marker (e.g. an atomic-write temp) */
    if (bb_stg_ws_dir(k->rc->cfg, name, dir, sizeof dir) || bb_stg_exists(dir) != 2) {
        k->rc->bad = bbf_err(k->rc->err, BBF_E_NOT_FOUND, "storage", "known workspace %s is missing: references cannot be counted, not safe to collect", name);
    }
}
static void mark_one(const char *name, int is_dir, void *u) {
    const bbf_store_config *cfg = (const bbf_store_config *)u;
    if (is_dir && bb_stg_valid_id(name)) bb_stg_ws_mark_known(cfg, name);
}

int bb_stg_ws_mark_known(const bbf_store_config *cfg, const char *id) {
    char dir[BB_STG_PATH_MAX], p[BB_STG_PATH_MAX];
    int rc;
    if (!cfg || !bb_stg_valid_id(id)) return BBF_E_ARG;
    if (bb_stg_join(dir, sizeof dir, cfg->user_root, "workspace-set") || bb_stg_join(p, sizeof p, dir, id)) return BBF_E_ARG;
    if (bb_stg_exists(p) == 1) return BBF_OK;
    rc = bb_stg_mkdirs(dir);
    if (!rc) rc = bb_stg_write_file_atomic(p, "1\n", 2);   /* flushed + renamed: durable before the caller continues */
    return rc;
}

int bbf_store_package_referenced(const bbf_store_config *cfg, const char *package_id, const char *version, int *count, bbf_error *err) {
    char base[BB_STG_PATH_MAX], set[BB_STG_PATH_MAX];
    ref_ctx c;
    int rc = bb_stg_cfg_ok(cfg, err), have_base, have_set;
    if (count) *count = 0;
    if (rc) return rc;
    if (!count || !pkg_id_ok(package_id) || !bbf_version_package_valid(version))
        return bbf_err(err, BBF_E_ARG, "storage", "invalid package reference query (canonical SemVer without build metadata)");
    memset(&c, 0, sizeof c);
    c.cfg = cfg; c.pkg = package_id; c.ver = version; c.err = err;
    if (bb_stg_join(base, sizeof base, cfg->user_root, "workspaces") || bb_stg_join(set, sizeof set, cfg->user_root, "workspace-set"))
        return bbf_err(err, BBF_E_ARG, "storage", "path too long");
    have_base = bb_stg_exists(base);
    have_set = bb_stg_exists(set);
    if ((have_base && have_base != 2) || (have_set && have_set != 2))
        return bbf_err(err, BBF_E_IO, "storage", "workspace set is not a directory: not safe to collect");
    if (have_base == 2) {
        rc = bb_stg_list_dir(base, mark_one, (void *)cfg);   /* record pre-existing workspaces in the persistent set */
        if (!rc) rc = bb_stg_list_dir(base, ref_one, &c);
        if (rc) return bbf_err(err, rc, "storage", "cannot enumerate workspaces: not safe to collect");
    }
    if (c.bad) return c.bad;
    if (bb_stg_exists(set) == 2) {
        known_ctx k;
        k.rc = &c; k.base = base;
        rc = bb_stg_list_dir(set, known_one, &k);
        if (rc) return bbf_err(err, rc, "storage", "cannot enumerate the known workspace set: not safe to collect");
    }
    if (c.bad) return c.bad;
    *count = c.count;
    return BBF_OK;
}
