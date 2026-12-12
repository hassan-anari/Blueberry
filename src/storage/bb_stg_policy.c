/* PH03-W02-I02: canonical content-stage policy (D-01/D-02), atomic content approval (D-03), local authority (P-01) and
 * one-live-brief-per-content enforcement (Issue #79). Storage-private (`bb_`); no public header or contract changes.
 *
 * One gate, one table: the edge table below is contracts/v1/policy/state-machines.v1.json#machines.content_stage
 * verbatim; tests/storage/fixtures/content_stage_vectors.json (generated from that file, policy sha256 recorded) is run
 * against bb_stage_gate by test_storage_stage and against the Python twin (server/blueberry_server/stage_policy.py) by
 * the server suite, so the native and server semantics are proven identical.
 *
 * Enforcement point: bb_stg_policy_write (called by bb_stg_entity_write, the one local writer, inside its write
 * transaction for every origin except an adopted remote revision). Every local path that changes an entity passes
 * there: bbf_entity_create/update/delete, the Phase 02 bbf_content_* bridge, autosave commit, restore, undo and conflict
 * resolution. Nothing is written and no op is queued when it refuses (the caller's transaction rolls back). */
#include "bb_stg_sync_internal.h"
#include "bb_stg_policy.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* D-1 (owner, 2026-12-10): the cached-authority ceiling is exactly seven days; a build that changes it does not compile */
typedef char bb_d1_authority_ceiling_is_7_days[(BB_AUTHORITY_MAX_AGE_MS == 604800000LL) ? 1 : -1];

/* ------------------------------------------------------------------ the content_stage machine (policy file verbatim) */
typedef struct { const char *from, *to, *on; } edge_t;
static const edge_t EDGES[] = {
    {"draft", "planned", "user"}, {"draft", "scripting", "user"}, {"planned", "draft", "user"}, {"planned", "scripting", "user"},
    {"scripting", "planned", "user"}, {"scripting", "pre_production", "user"}, {"pre_production", "scripting", "user"},
    {"pre_production", "filming", "user"}, {"filming", "pre_production", "user"}, {"filming", "editing", "user"},
    {"editing", "filming", "user"}, {"editing", "post_production", "user"}, {"editing", "review", "user"},
    {"post_production", "editing", "user"}, {"post_production", "review", "user"}, {"review", "editing", "user"},
    {"review", "post_production", "user"}, {"review", "approved", "approval_granted"},
    {"approved", "review", "approval_revoked_or_edited"}, {"approved", "scheduled", "publication_scheduled"},
    {"approved", "published", "server_publication"}, {"scheduled", "approved", "publication_cancelled"},
    {"scheduled", "published", "server_publication"}, {"draft", "archived", "user"}, {"planned", "archived", "user"},
    {"scripting", "archived", "user"}, {"pre_production", "archived", "user"}, {"filming", "archived", "user"},
    {"editing", "archived", "user"}, {"post_production", "archived", "user"}, {"review", "archived", "user"},
    {"approved", "archived", "user"}, {"scheduled", "archived", "user"}, {"published", "archived", "user"},
    {"archived", "draft", "user_restore"}, {NULL, NULL, NULL}};
static const char *const INITIAL[] = {"draft", NULL};

const char *bb_stage_edge_event(const char *from, const char *to) {
    int i;
    if (!from || !to) return NULL;
    for (i = 0; EDGES[i].from; i++)
        if (!strcmp(EDGES[i].from, from) && !strcmp(EDGES[i].to, to)) return EDGES[i].on;
    return NULL;
}

static int server_event(const char *on) {
    return !strcmp(on, "publication_scheduled") || !strcmp(on, "publication_cancelled") || !strcmp(on, "server_publication");
}

const char *bb_stage_gate(const char *from, const char *to, const char *via, int linked) {
    const char *on;
    if (!bb_stg_stage_valid(from) || !bb_stg_stage_valid(to)) return "unknown_stage";
    on = bb_stage_edge_event(from, to);
    if (!strcmp(from, to) || !on) return "not_an_edge";
    if (server_event(on)) return "event_not_client";
    if (!via || !strcmp(via, "direct")) return "direct_stage_write";
    if (!strcmp(on, "approval_granted")) {
        if (linked) return "linked_approval_unavailable";
        return !strcmp(via, "approve") ? "ok" : "approval_required";
    }
    if (!strcmp(via, "approve")) return "not_an_edge";
    if (!strcmp(on, "approval_revoked_or_edited")) return "ok";
    return !strcmp(via, "demotion") ? "not_an_edge" : "ok";
}

/* PH03-W02-I02-R01 B-1: the stage a conflict resolution may write. The resolution op is an ordinary update based on the
 * remote revision (the server applies it with gate(remote, resolved, sync_op), stage_policy.check_content_op), so the
 * resolved stage is either the remote stage, or a stage some local revision of the conflict held AND reachable from the
 * remote stage by a client edge. Anything else is a third stage no side chose (not_an_edge) or a resolution the admitted
 * sync contract cannot represent (the edge's refusal code): refused before anything is written. Twin:
 * server/blueberry_server/stage_policy.py resolution_gate; vectors tests/storage/fixtures/content_resolution_vectors.json. */
const char *bb_stage_resolution_gate(const char *remote, const char *local, const char *resolved, int linked) {
    if (remote && resolved && !strcmp(remote, resolved)) return "ok";
    if (!bb_stg_stage_valid(resolved)) return "unknown_stage";
    if (!strcmp(resolved, "approved")) return "approval_required";
    if (!strcmp(resolved, "scheduled") || !strcmp(resolved, "published")) return "event_not_client";
    if (!local || strcmp(local, resolved)) return "not_an_edge";
    return bb_stage_gate(remote, resolved, "sync_op", linked);
}

const char *bb_stage_create_gate(const char *stage) {
    int i;
    if (!bb_stg_stage_valid(stage)) return "unknown_stage";
    for (i = 0; INITIAL[i]; i++) if (!strcmp(INITIAL[i], stage)) return "ok";
    return "not_initial";
}

/* ------------------------------------------------------------------ authority (P-01) */
/* contracts/v1/policy/roles.v1.json 1.0.0 (storage-relevant actions; checked against the file by test_storage_stage) */
typedef struct { const char *role; const char *actions; } role_t;
static const role_t ROLES[] = {
    {"owner", " read write delete approve link_workspace manage_members manage_brand agent_use memory_approve publish export delete_account "},
    {"admin", " read write delete approve link_workspace manage_members manage_brand agent_use memory_approve publish export "},
    {"editor", " read write delete agent_use export "},
    {"reviewer", " read approve agent_use "},
    {"viewer", " read "},
    {NULL, NULL}};

const char *bb_role_actions(const char *role) {
    int i;
    if (role && !strcmp(role, "contributor")) role = "editor";   /* OD-PO-01: Contributor is the UI label of editor */
    for (i = 0; role && ROLES[i].role; i++) if (!strcmp(ROLES[i].role, role)) return ROLES[i].actions;
    return NULL;
}

static int role_has(const char *role, const char *action) {
    const char *a = bb_role_actions(role);
    char k[40];
    if (!a || !action) return 0;
    snprintf(k, sizeof k, " %s ", action);
    return strstr(a, k) != NULL;
}

static char *setting_get(bbf_store *s, const char *k) {
    return bb_stg_query_json(s->db, "SELECT v FROM workspace_setting WHERE k=?", "s", k);
}
static int setting_put(bbf_store *s, const char *k, const char *v, bbf_error *err) {
    int rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO workspace_setting VALUES(?,?,?) ON CONFLICT(k) DO UPDATE SET v=excluded.v,"
                                                 " updated_ms=excluded.updated_ms", "ssI", k, v, bbf_unix_ms()));
    return rc ? bb_stg_map(s->db, rc, err, "authority") : BBF_OK;
}

#define AUTH_KEY BB_AUTHORITY_NS "v1"
#define CLOCK_KEY BB_AUTHORITY_NS "clock"   /* R01 B-2: highest device time seen with a cached authority (rollback detection) */

/* "authority/" (R01 B-2) and, PH07-PUB-INT01, "pubown/" (publication ownership + recovery records, bb_storage_pub.h)
 * are managed only by storage's own entry points */
int bb_stg_setting_reserved(const char *key) {
    return key && (!strncmp(key, BB_AUTHORITY_NS, strlen(BB_AUTHORITY_NS)) || !strncmp(key, "pubown/", 7));
}

static void jstr(sqlite3 *db, const char *json, const char *path, char *out, size_t cap) {
    char *v = bb_stg_query_json(db, "SELECT json_extract(?1, ?2)", "ss", json, path);
    out[0] = 0;
    if (v) { bbf_strlcpy(out, v, cap); bbf_free(v); }
}

static int64_t clock_hw(bbf_store *s) {
    char *v = setting_get(s, CLOCK_KEY), n[32] = "";
    if (v) { jstr(s->db, v, "$.hw_ms", n, sizeof n); bbf_free(v); }
    return n[0] ? (int64_t)atoll(n) : 0;
}
static int clock_put(bbf_store *s, int64_t hw, bbf_error *err) {
    char v[64];
    snprintf(v, sizeof v, "{\"hw_ms\":%lld}", (long long)hw);
    return setting_put(s, CLOCK_KEY, v, err);
}

typedef struct { char ls[16], acc[37], ten[37], dev[37], paused[64]; } link_row;
static void link_load(bbf_store *s, link_row *l) {
    sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT link_state, COALESCE(account_id,''), COALESCE(tenant_id,''), COALESCE(device_id,''),"
                                          " COALESCE(paused_reason,'') FROM sync_state WHERE workspace_id=?", "s", s->id);
    memset(l, 0, sizeof *l);
    if (st && sqlite3_step(st) == SQLITE_ROW) {
        bbf_strlcpy(l->ls, bb_stg_col(st, 0), sizeof l->ls); bbf_strlcpy(l->acc, bb_stg_col(st, 1), sizeof l->acc);
        bbf_strlcpy(l->ten, bb_stg_col(st, 2), sizeof l->ten); bbf_strlcpy(l->dev, bb_stg_col(st, 3), sizeof l->dev);
        bbf_strlcpy(l->paused, bb_stg_col(st, 4), sizeof l->paused);
    }
    sqlite3_finalize(st);
}

int bb_store_authority(bbf_store *s, bb_authority *a) {
    link_row l;
    char *rec;
    memset(a, 0, sizeof *a);
    bbf_strlcpy(a->basis, "unknown", sizeof a->basis);
    if (s->schema < BB_STG_SCHEMA_SYNC) { bbf_strlcpy(a->basis, "local_owner", sizeof a->basis); bbf_strlcpy(a->role, "owner", sizeof a->role); return BBF_OK; }
    link_load(s, &l);
    if (!l.ls[0] || !strcmp(l.ls, "local")) {   /* never linked: the device owner (offline, unchanged behaviour) */
        bbf_strlcpy(a->basis, "local_owner", sizeof a->basis); bbf_strlcpy(a->role, "owner", sizeof a->role);
        return BBF_OK;
    }
    rec = setting_get(s, AUTH_KEY);
    if (!strcmp(l.ls, "unlinked")) {
        /* OD-PO-04 / R01 B-2: local owner again only after a confirmed unlink AND the user's consent, recorded by
         * bb_store_authority_reclaim_local for THIS workspace and the former link's account and device */
        char basis[32] = "", rws[64] = "", racc[64] = "", rdev[64] = "";
        if (rec) {
            jstr(s->db, rec, "$.basis", basis, sizeof basis); jstr(s->db, rec, "$.workspace_id", rws, sizeof rws);
            jstr(s->db, rec, "$.account_id", racc, sizeof racc); jstr(s->db, rec, "$.device_id", rdev, sizeof rdev);
        }
        bbf_free(rec);
        if (!strcmp(basis, "local_owner_reclaimed") && !strcmp(rws, s->id) && l.acc[0] && !strcmp(racc, l.acc) && l.dev[0] && !strcmp(rdev, l.dev)) {
            bbf_strlcpy(a->basis, "local_owner", sizeof a->basis); bbf_strlcpy(a->role, "owner", sizeof a->role);
        } else bbf_strlcpy(a->reason, "unlink_unconfirmed", sizeof a->reason);
        return BBF_OK;
    }
    /* linked or paused: a server-confirmed role bound to this link's account, tenant and device, else fail closed */
    bbf_strlcpy(a->account_id, l.acc, sizeof a->account_id);
    if (!strcmp(l.paused, "logged_out")) { bbf_free(rec); bbf_strlcpy(a->reason, "signed_out", sizeof a->reason); return BBF_OK; }
    if (!rec) { bbf_strlcpy(a->reason, "no_authority", sizeof a->reason); return BBF_OK; }
    {
        char racc[64], rten[64], rdev[64], role[24], basis[32], asof[32];
        long long as_of;
        int64_t now = bbf_unix_ms();
        jstr(s->db, rec, "$.account_id", racc, sizeof racc); jstr(s->db, rec, "$.tenant_id", rten, sizeof rten);
        jstr(s->db, rec, "$.device_id", rdev, sizeof rdev); jstr(s->db, rec, "$.role", role, sizeof role);
        jstr(s->db, rec, "$.basis", basis, sizeof basis); jstr(s->db, rec, "$.as_of_ms", asof, sizeof asof);
        bbf_free(rec);
        as_of = asof[0] ? atoll(asof) : 0;
        a->as_of_ms = as_of;
        if (strcmp(racc, l.acc) || strcmp(rten, l.ten) || strcmp(rdev, l.dev)) { bbf_strlcpy(a->reason, "other_account", sizeof a->reason); return BBF_OK; }
        /* R01 B-2 (D-2 fail-closed): linked, but no verified /me membership yet -> unknown/read-only */
        if (!strcmp(basis, "pending_membership")) { bbf_strlcpy(a->reason, "awaiting_membership", sizeof a->reason); return BBF_OK; }
        if (!bb_role_actions(role)) { bbf_strlcpy(a->reason, "no_authority", sizeof a->reason); return BBF_OK; }
        if (s->auth_live_ms && !strcmp(s->auth_live_account, l.acc)) bbf_strlcpy(a->basis, "linked_live", sizeof a->basis);
        else if (as_of <= 0) { bbf_strlcpy(a->reason, "stale", sizeof a->reason); return BBF_OK; }
        else if (as_of > now + BB_AUTHORITY_CLOCK_SKEW_MS) { bbf_strlcpy(a->reason, "future_dated", sizeof a->reason); return BBF_OK; }
        else if (clock_hw(s) > now + BB_AUTHORITY_CLOCK_SKEW_MS) { bbf_strlcpy(a->reason, "clock_rollback", sizeof a->reason); return BBF_OK; }
        else if (now - as_of > BB_AUTHORITY_MAX_AGE_MS) { bbf_strlcpy(a->reason, "stale", sizeof a->reason); return BBF_OK; }
        else bbf_strlcpy(a->basis, "linked_cached", sizeof a->basis);
        bbf_strlcpy(a->role, !strcmp(role, "contributor") ? "editor" : role, sizeof a->role);
    }
    return BBF_OK;
}

int bb_stg_authz(bbf_store *s, const char *action, bbf_error *err) {
    bb_authority a;
    bb_store_authority(s, &a);
    if (!strcmp(a.basis, "unknown"))
        return bbf_err(err, BBF_E_FORBIDDEN, "storage", "permission_unknown: %s needs a confirmed role (%s)", action, a.reason[0] ? a.reason : "unknown");
    if (!role_has(a.role, action)) return bbf_err(err, BBF_E_FORBIDDEN, "storage", "forbidden:%s (role %s)", action, a.role);
    if (!strcmp(a.basis, "linked_cached")) {
        /* R01 B-2: advance the clock high-water mark a cached authority is judged against (at most once a minute; joins the
         * caller's transaction when one is open). A later device time far below it is a clock rollback: fail closed. */
        int64_t now = bbf_unix_ms(), hw = clock_hw(s);
        if (now > hw + 60000) (void)clock_put(s, now, NULL);
    }
    return BBF_OK;
}

int bb_store_set_authority(bbf_store *s, const char *role, int live, const char *account_id, int64_t as_of_ms, bbf_error *err) {
    link_row l;
    char *rec = NULL;
    int rc;
    int64_t now;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if (s->schema < BB_STG_SCHEMA_SYNC) return bbf_err(err, BBF_E_STATE, "storage", "authority requires schema 5");
    if (role && !bb_role_actions(role)) return bbf_err(err, BBF_E_ARG, "storage", "unknown role");
    now = bbf_unix_ms();
    if (as_of_ms > now) return bbf_err(err, BBF_E_ARG, "storage", "future_dated: an authority record cannot be dated after the device clock");
    link_load(s, &l);
    if (strcmp(l.ls, "linked") && strcmp(l.ls, "paused")) return bbf_err(err, BBF_E_STATE, "storage", "authority is set only for a linked workspace");
    if (!account_id || strcmp(account_id, l.acc)) return bbf_err(err, BBF_E_FORBIDDEN, "storage", "authority belongs to the linked account only");
    if (role) {
        rec = bb_stg_query_json(s->db, "SELECT json_object('account_id',?1,'tenant_id',?2,'device_id',?3,'role',?4,'basis','linked_cached','as_of_ms',?5)",
                                "ssssI", l.acc, l.ten, l.dev, role, as_of_ms > 0 ? as_of_ms : now);
        if (!rec) return bbf_err(err, BBF_E_DB, "storage", "authority record");
    }
    if ((rc = bb_stg_wbegin(s, err))) { bbf_free(rec); return rc; }
    rc = rec ? setting_put(s, AUTH_KEY, rec, err)
             : (bb_stg_step_done(bb_stg_prep(s->db, "DELETE FROM workspace_setting WHERE k=?", "s", AUTH_KEY)) ? bbf_err(err, BBF_E_DB, "storage", "authority") : BBF_OK);
    /* a server confirmation re-anchors the clock high-water mark; a cached one only advances it */
    if (!rc && rec) { int64_t hw = clock_hw(s); if (live || now > hw) rc = clock_put(s, now, err); }
    rc = bb_stg_wend(s, rc, err);
    bbf_free(rec);
    if (rc) return rc;
    s->auth_live_ms = (role && live) ? now : 0;
    bbf_strlcpy(s->auth_live_account, (role && live) ? l.acc : "", sizeof s->auth_live_account);
    return BBF_OK;
}

int bb_stg_authority_on_link(bbf_store *s, bbf_error *err) {
    /* R01 B-2 (owner decision D-2, fail-closed option): the link proves the server accepted it, but the role is unknown
     * until the composition root confirms the exact /me membership role (bb_store_set_authority); until then the
     * workspace is unknown/read-only (reason awaiting_membership). Bound to the link; inside the caller's transaction. */
    sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT json_object('account_id',account_id,'tenant_id',tenant_id,'device_id',device_id,"
                                          "'basis','pending_membership','as_of_ms',?2) FROM sync_state WHERE workspace_id=?1",
                                   "sI", s->id, bbf_unix_ms());
    int rc = BBF_OK;
    if (st && sqlite3_step(st) == SQLITE_ROW) rc = setting_put(s, AUTH_KEY, bb_stg_col(st, 0), err);
    sqlite3_finalize(st);
    s->auth_live_ms = 0;
    s->auth_live_account[0] = 0;
    return rc;
}

int bb_store_authority_reclaim_local(bbf_store *s, const char *account_id, const char *device_id, int user_consent, bbf_error *err) {
    link_row l;
    char *rec;
    int rc;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if (s->schema < BB_STG_SCHEMA_SYNC) return bbf_err(err, BBF_E_STATE, "storage", "authority requires schema 5");
    link_load(s, &l);
    if (strcmp(l.ls, "unlinked")) return bbf_err(err, BBF_E_STATE, "storage", "local-owner authority returns only after a confirmed unlink");
    if (!bb_stg_valid_id(l.acc) || !bb_stg_valid_id(l.dev))
        return bbf_err(err, BBF_E_STATE, "storage", "the unlink has no recorded account/device binding");
    if (!account_id || !device_id || strcmp(account_id, l.acc) || strcmp(device_id, l.dev))
        return bbf_err(err, BBF_E_FORBIDDEN, "storage", "local-owner authority is reclaimed only by the unlinked account on its device");
    if (!user_consent) return bbf_err(err, BBF_E_STATE, "storage", "local-owner authority needs the user's explicit consent");
    rec = bb_stg_query_json(s->db, "SELECT json_object('basis','local_owner_reclaimed','workspace_id',?1,'account_id',?2,'device_id',?3,'consent_ms',?4)",
                            "sssI", s->id, l.acc, l.dev, bbf_unix_ms());
    if (!rec) return bbf_err(err, BBF_E_DB, "storage", "authority record");
    if ((rc = bb_stg_wbegin(s, err))) { bbf_free(rec); return rc; }
    rc = setting_put(s, AUTH_KEY, rec, err);
    bbf_free(rec);
    return bb_stg_wend(s, rc, err);
}

char *bb_store_authority_json(bbf_store *s, bbf_error *err) {
    bb_authority a;
    char arr[512] = "[", w[40], *out;
    const char *p;
    int n = 0, off;
    if (!s) { bbf_err(err, BBF_E_ARG, "storage", "NULL handle"); return NULL; }
    bb_store_authority(s, &a);
    /* actions in roles.v1 order; an unknown authority may only read local data (export is never blocked: SPEC 7) */
    p = strcmp(a.basis, "unknown") ? bb_role_actions(a.role) : " read ";
    while (p && sscanf(p, " %39s%n", w, &off) == 1) {
        size_t l = strlen(arr);
        snprintf(arr + l, sizeof arr - l, "%s\"%s\"", n++ ? "," : "", w);
        p += off;
    }
    bbf_strlcpy(arr + strlen(arr), "]", sizeof arr - strlen(arr));
    out = bb_stg_query_json(s->db, "SELECT json_object('basis',?1,'role',NULLIF(?2,''),'account_id',NULLIF(?3,''),'as_of_ms',NULLIF(?4,0),"
                                   "'reason',NULLIF(?5,''),'actions',json(?6))", "sssIss", a.basis, strcmp(a.basis, "unknown") ? a.role : "",
                            a.account_id, a.as_of_ms, a.reason, arr);
    if (!out) bbf_err(err, BBF_E_DB, "storage", "authority");
    return out;
}

/* ------------------------------------------------------------------ the write hook */
static char *stage_of(sqlite3 *db, const char *json) {
    return json ? bb_stg_query_json(db, "SELECT json_extract(?1,'$.stage')", "s", json) : NULL;
}

static int is_child_kind(const char *kind) { return !strcmp(kind, "brief") || !strcmp(kind, "document") || !strcmp(kind, "asset"); }

/* the content item a child (brief/document/asset) belongs to; "" when none */
static void child_content_id(bbf_store *s, const char *data_json, const char *head_data, char out[37]) {
    char *v = NULL;
    out[0] = 0;
    if (data_json) v = bb_stg_query_json(s->db, "SELECT json_extract(?1,'$.content_id')", "s", data_json);
    if (!v && head_data) v = bb_stg_query_json(s->db, "SELECT json_extract(?1,'$.content_id')", "s", head_data);
    if (v && bb_stg_valid_id(v)) bbf_strlcpy(out, v, 37);
    bbf_free(v);
}

/* an approved head is demoted to review (event approval_revoked_or_edited) in a new revision of its own; used for
 * children of approved content and by revoke. Inside the caller's transaction. */
int bb_stg_demote(bbf_store *s, const bbf_scope *sc, const char *content_id, bbf_error *err) {
    bb_stg_head h;
    char *doc = NULL;
    const char *prev;
    int rc = BBF_OK;
    bb_stg_head_load(s, "content_item", content_id, &h);
    if (h.found && !h.deleted && h.data && !strcmp(h.workspace_id, sc->workspace_id) && !strcmp(h.brand_id, sc->brand_id)) {
        doc = bb_stg_query_json(s->db, "SELECT CASE WHEN json_extract(?1,'$.stage')='approved' THEN json_set(?1,'$.stage','review') END", "s", h.data);
        if (doc) {
            prev = s->stage_via;
            s->stage_via = "demotion";
            rc = bb_stg_entity_write(s, sc, "content_item", content_id, "update", doc, h.rev, h.sha256, "local", 1, 1, NULL, NULL, err);
            s->stage_via = prev;
        }
    }
    bbf_free(doc);
    bb_stg_head_free(&h);
    return rc;
}

static int refuse(bbf_error *err, int code, const char *reason, const char *detail) {
    return bbf_err(err, code, "storage", "%s: %s", reason, detail);
}

/* ------------------------------------------------------------------ PH07-PUB-I02 publication local-only boundary */
static int q_exists(bbf_store *s, const char *sql, const char *fmt, const char *a, const char *b, const char *c, const char *d) {
    sqlite3_stmt *st = bb_stg_prep(s->db, sql, fmt, a, b, c, d);
    int found = st && sqlite3_step(st) == SQLITE_ROW;
    sqlite3_finalize(st);
    return found;
}
static int json_ok(bbf_store *s, const char *json) {
    char *v = bb_stg_query_json(s->db, "SELECT json_valid(?1)", "s", json);
    int yes = v && !strcmp(v, "1");
    bbf_free(v);
    return yes;
}
static int data_is_pub_draft(bbf_store *s, const char *json) {
    char *v = json ? bb_stg_query_json(s->db, "SELECT json_extract(?1,'$.schema')", "s", json) : NULL;
    int yes = v && !strcmp(v, BB_STG_PUB_DRAFT_SCHEMA);
    bbf_free(v);
    return yes;
}
int bb_stg_local_only(bbf_store *s, const char *kind, const char *id, const char *data_json) {
    if (!s || !kind || !id || s->schema < BB_STG_SCHEMA_SYNC) return 0;
    if (!strcmp(kind, "document"))
        return data_is_pub_draft(s, data_json) ||
               q_exists(s, "SELECT 1 FROM entity_revision WHERE kind='document' AND id=?1 AND json_extract(data,'$.schema')=?2 LIMIT 1",
                        "ss", id, BB_STG_PUB_DRAFT_SCHEMA, NULL, NULL);
    if (!strcmp(kind, "asset"))   /* INT01: the stored publication ownership marker, never the registry row alone */
        return q_exists(s, "SELECT 1 FROM workspace_setting WHERE k='pubown/asset/'||?1", "s", id, NULL, NULL, NULL);
    return 0;
}
/* a synchronisable revision must not REFERENCE a local-only entity (it would dangle on every other device). INT01:
 * structural (BB_STG_REF_TREE / BB_STG_REF_COND over the schemas' reference fields), never a substring search */
static int references_local_only(bbf_store *s, const char *self_id, const char *data_json) {
    sqlite3_stmt *st;
    int rc;
    if (!data_json || !json_ok(s, data_json)) return 0;   /* malformed data is refused by validation, not here */
    st = bb_stg_prep(s->db, "SELECT 1 FROM" BB_STG_REF_TREE("?3", "rt") "JOIN entity_head lo ON lo.id=rt.atom"
                            " WHERE " BB_STG_REF_COND("?3", "rt") " AND lo.workspace_id=?1 AND lo.id<>?2 AND "
                            BB_STG_LOCAL_ONLY_SQL("lo.kind", "lo.id", "lo.workspace_id") " LIMIT 1",
                     "sss", s->id, self_id ? self_id : "", data_json);
    rc = st ? sqlite3_step(st) : SQLITE_ERROR;
    sqlite3_finalize(st);
    return rc != SQLITE_DONE;   /* a reference, or a query that cannot answer: fail closed */
}
int bb_stg_local_dependency_check(bbf_store *s, bbf_error *err) {
    sqlite3_stmt *st;
    char hit[200];
    int rc;
    if (!s || s->schema < BB_STG_SCHEMA_SYNC) return BBF_OK;
    /* INT01: STRUCTURAL references only (the schemas' reference fields), never a substring of the body */
    st = bb_stg_prep(s->db,
        "SELECT x.kind||' '||x.id||' references '||lo.kind||' '||lo.id FROM entity_head x"
        " JOIN entity_revision xr ON xr.kind=x.kind AND xr.id=x.id AND xr.data IS NOT NULL AND json_valid(xr.data)"
        " JOIN" BB_STG_REF_TREE("xr.data", "rt")
        " JOIN entity_head lo ON lo.workspace_id=x.workspace_id AND lo.id<>x.id AND lo.id=rt.atom"
        " WHERE x.workspace_id=?1 AND x.synced_rev IS NULL AND x.deleted_ms IS NULL AND " BB_STG_REF_COND("xr.data", "rt")
        " AND NOT " BB_STG_LOCAL_ONLY_SQL("x.kind", "x.id", "x.workspace_id")
        " AND " BB_STG_LOCAL_ONLY_SQL("lo.kind", "lo.id", "lo.workspace_id") " LIMIT 1", "s", s->id);
    rc = st ? sqlite3_step(st) : SQLITE_ERROR;
    hit[0] = 0;
    if (rc == SQLITE_ROW) bbf_strlcpy(hit, bb_stg_col(st, 0), sizeof hit);
    sqlite3_finalize(st);
    if (rc == SQLITE_DONE) return BBF_OK;
    if (rc != SQLITE_ROW) return refuse(err, BBF_E_DB, "publication_local_dependency", "the reference check could not run");
    return refuse(err, BBF_E_STATE, "publication_local_dependency", hit);
}
/* PH07-PUB-INT02: a live asset whose publication ownership is unresolved (bb_stg_policy.h) is neither transmitted nor
 * adopted: the link waits for the user's explicit resolution (bb_stg_pub_resolve_asset) */
int bb_stg_pub_unresolved_check(bbf_store *s, bbf_error *err) {
    sqlite3_stmt *st;
    char hit[200];
    int rc;
    if (!s || s->schema < BB_STG_SCHEMA_SYNC) return BBF_OK;
    st = bb_stg_prep(s->db, "SELECT 'asset '||x.id||' is referenced by a local publication draft' FROM entity_head x"
                            " WHERE x.workspace_id=?1 AND x.kind='asset' AND x.deleted_ms IS NULL AND "
                            BB_STG_PUB_UNRESOLVED_SQL("x.kind", "x.id", "x.workspace_id") " ORDER BY x.created_ms, x.id LIMIT 1", "s", s->id);
    rc = st ? sqlite3_step(st) : SQLITE_ERROR;
    hit[0] = 0;
    if (rc == SQLITE_ROW) bbf_strlcpy(hit, bb_stg_col(st, 0), sizeof hit);
    sqlite3_finalize(st);
    if (rc == SQLITE_DONE) return BBF_OK;
    if (rc != SQLITE_ROW) return refuse(err, BBF_E_DB, "publication_asset_unresolved", "the ownership check could not run");
    return refuse(err, BBF_E_STATE, "publication_asset_unresolved", hit);
}
char *bb_stg_local_only_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    char *out;
    if (!s) { bbf_err(err, BBF_E_ARG, "storage", "NULL handle"); return NULL; }
    if (bb_stg_check_scope(s, sc, err)) return NULL;
    if (s->schema < BB_STG_SCHEMA_SYNC) return bbf_strdup("[]");
    out = bb_stg_query_json(s->db,
        "SELECT COALESCE(json_group_array(json_object('kind',e.kind,'id',e.id,'content_id',json_extract(e.data,'$.content_id'),"
        " 'deleted',json(CASE WHEN e.deleted_ms IS NULL THEN 'false' ELSE 'true' END),"
        " 'held_ops',(SELECT count(*) FROM pending_operation p WHERE p.entity=e.kind AND p.entity_id=e.id AND p.state<>'succeeded'))),'[]')"
        " FROM (SELECT * FROM entity_head e WHERE e.workspace_id=?1 AND e.brand_id=?2 AND "
        BB_STG_LOCAL_ONLY_SQL("e.kind", "e.id", "e.workspace_id") " ORDER BY e.created_ms, e.id) e", "ss", sc->workspace_id, sc->brand_id);
    if (!out) bbf_err(err, BBF_E_DB, "storage", "local-only list");
    return out;
}

/* the write side: refuses (nothing written) or BBF_OK. Runs for every local write (not for remote/adopt revisions). */
static int pub_boundary(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const char *op, const bb_stg_head *h,
                        const char *data_json, bbf_error *err) {
    int create = !strcmp(op, "create"), del = !strcmp(op, "delete"), lo = 0, linked = bb_stg_sync_active(s);
    char cid[37];
    if (!strcmp(kind, "document")) {
        int was = create ? 0 : bb_stg_local_only(s, kind, id, NULL), now = data_is_pub_draft(s, data_json);
        if (!create && !del && was != now)
            return refuse(err, BBF_E_ARG, "publication_schema_immutable", "a document does not change into or out of the local publication draft schema");
        lo = create ? now : was;
    } else if (!strcmp(kind, "asset")) lo = bb_stg_local_only(s, kind, id, NULL);
    if (!lo) {
        if (linked && !del && references_local_only(s, id, data_json))
            return refuse(err, BBF_E_STATE, "publication_local_dependency", "the data references a local-only publication draft or asset");
        return BBF_OK;
    }
    if (linked) return refuse(err, BBF_E_UNSUPPORTED, "publication_local_only",
                              "local publication drafts and their attached exports are not synchronised (PUB-CR-01/02 not admitted)");
    if (del) return BBF_OK;
    child_content_id(s, data_json, h->data, cid);
    {
        bb_stg_head ch;
        int rc = BBF_OK;
        if (!cid[0]) return refuse(err, BBF_E_ARG, "publication_content_missing", "a publication draft / attached export names its content item");
        bb_stg_head_load(s, "content_item", cid, &ch);
        if (!ch.found || strcmp(ch.workspace_id, sc->workspace_id)) rc = refuse(err, BBF_E_NOT_FOUND, "publication_content_missing", "no such content item");
        else if (strcmp(ch.brand_id, sc->brand_id)) rc = refuse(err, BBF_E_FORBIDDEN, "publication_content_scope", "the content item belongs to another brand");
        else if (ch.deleted) rc = refuse(err, BBF_E_STATE, "publication_content_deleted", "the content item is deleted");
        bb_stg_head_free(&ch);
        if (rc) return rc;
    }
    if (!strcmp(kind, "asset") && create) {
        /* PUB-CR-02: the entity binds the registry row with the same id: same scope, same content, same file fingerprint */
        if (!q_exists(s, "SELECT 1 FROM asset WHERE id=?1 AND workspace_id=?2 AND brand_id=?3 AND content_id=?4", "ssss", id, sc->workspace_id,
                      sc->brand_id, cid) ||
            !q_exists(s, "SELECT 1 FROM asset WHERE id=?1 AND sha256=json_extract(?2,'$.sha256')", "ss", id, data_json, NULL, NULL))
            return refuse(err, BBF_E_ARG, "publication_asset_binding", "the registry record with this id is of another scope, content or file");
    }
    if (!strcmp(kind, "document") && create &&
        q_exists(s, "SELECT 1 FROM entity_head WHERE kind='document' AND deleted_ms IS NULL AND workspace_id=?1 AND brand_id=?2"
                    " AND json_extract(data,'$.content_id')=?3 AND json_extract(data,'$.schema')='" BB_STG_PUB_DRAFT_SCHEMA "' AND id<>?4 LIMIT 1",
                 "ssss", sc->workspace_id, sc->brand_id, cid, id))
        /* QA-M1: one live publication draft per content item, decided inside this write transaction (BEGIN IMMEDIATE holds
         * the workspace write lock: a second handle or process cannot interleave between this check and the insert) */
        return refuse(err, BBF_E_CONFLICT, "publication_draft_exists", "the content item already has a live publication draft");
    return BBF_OK;
}

int bb_stg_policy_write(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const char *op, const char *origin,
                        const bb_stg_head *h, const char *data_json, char **out_data, bbf_error *err) {
    int rc;
    *out_data = NULL;
    if (s->schema < BB_STG_SCHEMA_SYNC || !strcmp(origin, "remote") || !strcmp(origin, "adopt")) return BBF_OK;

#ifdef BB_STG_TEST_HOOKS
    if (s->stage_via && !strcmp(s->stage_via, "legacy_fixture")) return BBF_OK;   /* test fixtures: history of a pre-I02 writer */
#endif
    if ((rc = pub_boundary(s, sc, kind, id, op, h, data_json, err)) != BBF_OK) return rc;   /* PH07-PUB-I02 */
    if (!strcmp(kind, "content_item")) {
        char *old = (!strcmp(op, "create") || !h->data) ? NULL : stage_of(s->db, h->data);
        char *neu = data_json ? stage_of(s->db, data_json) : NULL;
        const char *via = s->stage_via;
        int linked = bb_stg_sync_active(s);
        rc = BBF_OK;
        if (!strcmp(op, "create")) {
            const char *g = bb_stage_create_gate(neu);
            if (strcmp(g, "ok")) rc = refuse(err, BBF_E_STATE, g, "a content item is created as draft (planned: bb_content_create_staged)");
        } else if (old && (!strcmp(old, "scheduled") || !strcmp(old, "published")) &&
                   !(via && !strcmp(via, "stage_set") && neu && !strcmp(neu, "archived"))) {
            rc = refuse(err, BBF_E_STATE, !strcmp(old, "scheduled") ? "publication_active" : "published_content_protected",
                        "scheduled/published content changes only through the publication service (archive is allowed)");
        } else if (!strcmp(op, "update") && old && neu) {
            if (!strcmp(old, "approved") && !strcmp(neu, "approved") && !(via && !strcmp(via, "approve"))) {
                /* D-03 / OD-CD-04: an edit of approved content never keeps an approval it was not granted: the same
                 * revision demotes to review (edge approved -> review, approval_revoked_or_edited) */
                *out_data = bb_stg_query_json(s->db, "SELECT json_set(?1,'$.stage','review')", "s", data_json);
                if (!*out_data) rc = bbf_err(err, BBF_E_DB, "storage", "demotion");
            } else if (strcmp(old, neu) && via && !strcmp(via, "resolve")) {
                /* conflict resolution chooses between two revisions that were each valid (CONTENT_DOMAIN 3.2): never an
                 * approval or a publication state, never a third stage, never a move the server would refuse (B-1) */
                const char *g = bb_stage_resolution_gate(old, s->resolve_sides[0][0] ? s->resolve_sides[0] : NULL, neu, linked);
                if (strcmp(g, "ok") && s->resolve_sides[1][0] && !strcmp(bb_stage_resolution_gate(old, s->resolve_sides[1], neu, linked), "ok")) g = "ok";
                if (strcmp(g, "ok"))
                    rc = refuse(err, BBF_E_STATE, g, "a resolution keeps the remote stage or a local revision's stage reachable from it by a client edge");
            } else if (strcmp(old, neu) && !bb_stg_stage_valid(neu)) {
                /* an unknown (future) target: data validation refuses it (BBF_E_ARG, compat reader profile) */
            } else if (strcmp(old, neu)) {
                const char *g = bb_stage_gate(old, neu, via ? via : "direct", linked);
                if (strcmp(g, "ok")) rc = refuse(err, BBF_E_STATE, g, "use bb_content_stage_set / bb_content_approve for /stage");
            }
        }
        bbf_free(old); bbf_free(neu);
        return rc;
    }
    if (!strcmp(kind, "approval") && !strcmp(op, "create") && bb_stg_sync_active(s))
        /* R01 B-3: an approval entity created on a linked store would be pushed as a client assertion of approval (QA O-2) */
        return refuse(err, BBF_E_UNSUPPORTED, "linked_approval_unavailable", "approval of linked content needs server-authoritative approval (W-5)");
    if (is_child_kind(kind)) {
        char cid[37];
        child_content_id(s, data_json, h->data, cid);
        if (cid[0]) {
            bb_stg_head ch;
            char *cst = NULL;
            bb_stg_head_load(s, "content_item", cid, &ch);
            if (ch.found && !ch.deleted && ch.data) cst = stage_of(s->db, ch.data);
            rc = BBF_OK;
            if (cst && (!strcmp(cst, "scheduled") || !strcmp(cst, "published")))
                rc = refuse(err, BBF_E_STATE, !strcmp(cst, "scheduled") ? "publication_active" : "published_content_protected",
                            "the deliverable of scheduled/published content is not changed silently");
            else if (cst && !strcmp(cst, "approved"))   /* OD-CD-04 (amended): a deliverable change invalidates approval */
                rc = bb_stg_demote(s, sc, cid, err);
            bbf_free(cst);
            bb_stg_head_free(&ch);
            if (rc) return rc;
        }
        /* Issue #79: one live brief per content item, decided inside this write transaction (BEGIN IMMEDIATE holds the
         * workspace write lock, so a second handle or process cannot interleave between the check and the insert) */
        if (!strcmp(kind, "brief") && !strcmp(op, "create") && cid[0]) {
            sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT id FROM entity_head WHERE kind='brief' AND deleted_ms IS NULL AND workspace_id=? AND brand_id=?"
                                                  " AND json_extract(data,'$.content_id')=? AND id<>? LIMIT 1",
                                           "ssss", sc->workspace_id, sc->brand_id, cid, id);
            int dup = st && sqlite3_step(st) == SQLITE_ROW;
            sqlite3_finalize(st);
            if (dup) return refuse(err, BBF_E_CONFLICT, "brief_exists", "the content item already has a live brief");
        }
    }
    return BBF_OK;
}

/* ------------------------------------------------------------------ transitions */
static int sha_ok(const char *x) {
    size_t i;
    if (!x || strlen(x) != 64) return 0;
    for (i = 0; i < 64; i++) if (!((x[i] >= '0' && x[i] <= '9') || (x[i] >= 'a' && x[i] <= 'f'))) return 0;
    return 1;
}

static int enter(bbf_store *s, const bbf_scope *sc, const char *id, int64_t base_rev, const char *base_sha, bbf_error *err) {
    int rc;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if ((rc = bb_stg_check_scope(s, sc, err))) return rc;
    if (s->schema < BB_STG_SCHEMA_SYNC) return bbf_err(err, BBF_E_STATE, "storage", "stage transitions require schema 5");
    if (!bb_stg_valid_id(id) || base_rev < 1 || !sha_ok(base_sha))
        return bbf_err(err, BBF_E_ARG, "storage", "the base is (rev >= 1, sha256 = 64 lowercase hex)");
    return BBF_OK;
}

/* inside a write transaction: head == base, live, in scope; out_doc = head data with /stage = to */
static int transition_doc(bbf_store *s, const bbf_scope *sc, const char *id, int64_t base_rev, const char *base_sha, const char *to,
                          const char *via, char **out_doc, bbf_error *err) {
    bb_stg_head h;
    char *from = NULL;
    const char *g;
    int rc;
    *out_doc = NULL;
    bb_stg_head_load(s, "content_item", id, &h);
    if ((rc = bb_stg_head_scope(&h, "content_item", sc, err))) { bb_stg_head_free(&h); return rc; }
    if (h.deleted || !h.data) { bb_stg_head_free(&h); return refuse(err, BBF_E_STATE, "tombstoned", "the content item is deleted"); }
    if (h.rev != base_rev || strcmp(h.sha256, base_sha)) {
        rc = bbf_err(err, BBF_E_CONFLICT, "storage", "stale_revision: base rev %lld, head rev %lld", (long long)base_rev, (long long)h.rev);
        bb_stg_head_free(&h);
        return rc;
    }
    from = stage_of(s->db, h.data);
    g = bb_stage_gate(from, to, via, bb_stg_sync_active(s));
    if (strcmp(g, "ok")) rc = refuse(err, BBF_E_STATE, g, "not a permitted transition");
    if (!rc) {
        *out_doc = bb_stg_query_json(s->db, "SELECT json_set(?1,'$.stage',?2)", "ss", h.data, to);
        if (!*out_doc) rc = bbf_err(err, BBF_E_DB, "storage", "transition document");
    }
    bbf_free(from);
    bb_stg_head_free(&h);
    return rc;
}

static int write_transition(bbf_store *s, const bbf_scope *sc, const char *id, int64_t base_rev, const char *base_sha, const char *to,
                            const char *via, bb_rev_ref *out, char out_op_id[37], bbf_error *err) {
    char *doc = NULL;
    const char *prev = s->stage_via;
    int rc = transition_doc(s, sc, id, base_rev, base_sha, to, via, &doc, err);
    if (!rc) {
        s->stage_via = via;
        rc = bb_stg_entity_write(s, sc, "content_item", id, "update", doc, base_rev, base_sha, "local", 1, 1, out, out_op_id, err);
        s->stage_via = prev;
    }
    bbf_free(doc);
    return rc;
}

/* the authority a transition needs: approve for review -> approved and for approved -> review (a revocation), write otherwise */
static const char *transition_action(bbf_store *s, const char *id, const char *to) {
    bb_stg_head h;
    char *from;
    const char *a = "write";
    bb_stg_head_load(s, "content_item", id, &h);
    from = h.data ? stage_of(s->db, h.data) : NULL;
    if (to && !strcmp(to, "approved")) a = "approve";
    else if (from && !strcmp(from, "approved") && to && !strcmp(to, "review")) a = "approve";
    bbf_free(from);
    bb_stg_head_free(&h);
    return a;
}

int bb_content_stage_set(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t base_rev, const char *base_sha256,
                         const char *to_stage, bb_rev_ref *out, char out_op_id[37], bbf_error *err) {
    int rc;
    char bsha[65] = "";
    if (base_sha256) { bbf_strlcpy(bsha, base_sha256, sizeof bsha); base_sha256 = bsha; }   /* out may alias the base */
    if (out) memset(out, 0, sizeof *out);
    if (out_op_id) out_op_id[0] = 0;
    if ((rc = enter(s, sc, content_id, base_rev, base_sha256, err))) return rc;
    if (!to_stage) return bbf_err(err, BBF_E_ARG, "storage", "to_stage is required");
    if ((rc = bb_stg_authz(s, transition_action(s, content_id, to_stage), err))) return rc;
    if ((rc = bb_stg_wbegin(s, err))) return rc;
    rc = write_transition(s, sc, content_id, base_rev, base_sha256, to_stage, "stage_set", out, out_op_id, err);
    rc = bb_stg_wend(s, rc, err);
    if (rc) { if (out) memset(out, 0, sizeof *out); if (out_op_id) out_op_id[0] = 0; }
    return rc;
}

char *bb_content_stage_check_json(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t base_rev, const char *base_sha256,
                                  const char *to_stage, bbf_error *err) {
    bb_stg_head h;
    char *from = NULL, *out;
    const char *reason = "ok", *on;
    bbf_error ae;
    if (enter(s, sc, content_id, base_rev, base_sha256, err)) return NULL;
    bb_stg_head_load(s, "content_item", content_id, &h);
    if (bb_stg_head_scope(&h, "content_item", sc, err)) { bb_stg_head_free(&h); return NULL; }
    memset(&ae, 0, sizeof ae);
    if (bb_stg_authz(s, transition_action(s, content_id, to_stage), &ae))
        reason = strncmp(ae.message, "permission_unknown", 18) ? "forbidden" : "permission_unknown";
    else if (h.deleted || !h.data) reason = "tombstoned";
    else if (h.rev != base_rev || strcmp(h.sha256, base_sha256)) reason = "stale_revision";
    else {
        from = stage_of(s->db, h.data);
        reason = bb_stage_gate(from, to_stage, (to_stage && !strcmp(to_stage, "approved")) ? "approve" : "stage_set", bb_stg_sync_active(s));
    }
    if (!from && h.data) from = stage_of(s->db, h.data);
    on = bb_stage_edge_event(from, to_stage);
    out = bb_stg_query_json(s->db, "SELECT json_object('allowed',json(CASE WHEN ?1='ok' THEN 'true' ELSE 'false' END),'from',?2,'to',?3,'event',?4,"
                                   "'via',CASE WHEN ?1<>'ok' THEN NULL WHEN ?3='approved' THEN 'approve' ELSE 'stage_set' END,"
                                   "'head',json_object('rev',?5,'sha256',?6),'reasons',CASE WHEN ?1='ok' THEN json_array() ELSE json_array(json_object('code',?1)) END)",
                            "ssssIs", reason, from, to_stage, on, h.rev, h.sha256);
    if (!out) bbf_err(err, BBF_E_DB, "storage", "stage check");
    bbf_free(from);
    bb_stg_head_free(&h);
    return out;
}

int bb_content_create_staged(bbf_store *s, const bbf_scope *sc, const char *data_json, const char *to_stage, char out_id[37],
                             bb_rev_ref *out, bbf_error *err) {
    char id[37], *draft = NULL, op[37];
    bb_rev_ref r1;
    int rc;
    if (out_id) out_id[0] = 0;
    if (out) memset(out, 0, sizeof *out);
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if ((rc = bb_stg_check_scope(s, sc, err))) return rc;
    if (s->schema < BB_STG_SCHEMA_SYNC) return bbf_err(err, BBF_E_STATE, "storage", "entities require schema 5");
    if (!data_json || !to_stage) return bbf_err(err, BBF_E_ARG, "storage", "data and to_stage are required");
    if ((rc = bb_stg_authz(s, "write", err))) return rc;
    if (bb_stg_uuid(id)) return bbf_err(err, BBF_E_INTERNAL, "storage", "no OS randomness for ids");
    draft = bb_stg_query_json(s->db, "SELECT CASE WHEN json_valid(?1) AND json_type(?1)='object' THEN json_set(?1,'$.stage','draft') END", "s", data_json);
    if (!draft) return bbf_err(err, BBF_E_FORMAT, "storage", "data must be a JSON object");
    /* OD-CD-02 (B): draft revision, then the planned (or other draft-reachable) transition, ONE transaction */
    if ((rc = bb_stg_wbegin(s, err))) { bbf_free(draft); return rc; }
    memset(&r1, 0, sizeof r1);
    rc = bb_stg_entity_write(s, sc, "content_item", id, "create", draft, 0, NULL, "local", 1, 1, &r1, op, err);
    if (!rc) bbf_crash_point("storage.create_staged.after_draft");
    if (!rc && strcmp(to_stage, "draft")) rc = write_transition(s, sc, id, r1.rev, r1.sha256, to_stage, "stage_set", out, NULL, err);
    else if (!rc && out) *out = r1;
    rc = bb_stg_wend(s, rc, err);
    bbf_free(draft);
    if (rc) { if (out) memset(out, 0, sizeof *out); return rc; }
    if (out_id) bbf_strlcpy(out_id, id, 37);
    return BBF_OK;
}

int bb_content_approve(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t displayed_rev, const char *displayed_sha256,
                       const char *approver, bb_rev_ref *out, char out_approval_id[37], char out_op_id[37], bbf_error *err) {
    bb_rev_ref r;
    int rc;
    char dsha[65] = "";
    if (displayed_sha256) { bbf_strlcpy(dsha, displayed_sha256, sizeof dsha); displayed_sha256 = dsha; }   /* out may alias */
    if (out) memset(out, 0, sizeof *out);
    if (out_approval_id) out_approval_id[0] = 0;
    if (out_op_id) out_op_id[0] = 0;
    if ((rc = enter(s, sc, content_id, displayed_rev, displayed_sha256, err))) return rc;
    if (!approver || !approver[0] || strlen(approver) > 200 || !out_approval_id) return bbf_err(err, BBF_E_ARG, "storage", "invalid approval");
    if ((rc = bb_stg_authz(s, "approve", err))) return rc;
    /* OD-PL-04: a linked workspace has no server-authoritative approval yet: unavailable, never a client assertion */
    if (bb_stg_sync_active(s)) return refuse(err, BBF_E_UNSUPPORTED, "linked_approval_unavailable", "approval of linked content needs server-authoritative approval");
    if ((rc = bb_stg_wbegin(s, err))) return rc;
    memset(&r, 0, sizeof r);
    rc = write_transition(s, sc, content_id, displayed_rev, displayed_sha256, "approved", "approve", &r, out_op_id, err);
    if (!rc) bbf_crash_point("storage.approve.after_revision");
    if (!rc) { s->authz_checked = 1; rc = bb_approval_grant_ref(s, sc, content_id, r.rev, r.sha256, approver, out_approval_id, err); s->authz_checked = 0; }
    rc = bb_stg_wend(s, rc, err);
    if (rc) {
        if (out_approval_id) out_approval_id[0] = 0;
        if (out_op_id) out_op_id[0] = 0;
        return rc;
    }
    if (out) *out = r;
    return BBF_OK;
}

/* inside the revoke transaction: when no effective approval remains on an approved head, demote it */
int bb_stg_after_revoke(bbf_store *s, const bbf_scope *sc, const char *content_id, bbf_error *err) {
    sqlite3_stmt *st;
    int left = 0;
    if (s->schema < BB_STG_SCHEMA_SYNC) return BBF_OK;
    st = bb_stg_prep(s->db, "SELECT count(*) FROM approval a JOIN approval_binding b ON b.approval_id=a.id JOIN entity_head h ON h.kind='content_item'"
                            " AND h.id=a.content_id WHERE a.content_id=? AND a.revoked_ms IS NULL AND b.entity_rev=h.rev AND b.entity_sha256=h.sha256",
                     "s", content_id);
    if (st && sqlite3_step(st) == SQLITE_ROW) left = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return left ? BBF_OK : bb_stg_demote(s, sc, content_id, err);
}

char *bb_content_approval_state_json(bbf_store *s, const bbf_scope *sc, const char *content_id, bbf_error *err) {
    bb_stg_head h;
    char *out, *stage = NULL;
    int linked;
    if (!s) { bbf_err(err, BBF_E_ARG, "storage", "NULL handle"); return NULL; }
    if (bb_stg_check_scope(s, sc, err)) return NULL;
    if (s->schema < 6) { bbf_err(err, BBF_E_STATE, "storage", "approval state requires schema 6"); return NULL; }
    if (!bb_stg_valid_id(content_id)) { bbf_err(err, BBF_E_ARG, "storage", "invalid content id"); return NULL; }
    bb_stg_head_load(s, "content_item", content_id, &h);
    if (bb_stg_head_scope(&h, "content_item", sc, err)) { bb_stg_head_free(&h); return NULL; }
    stage = h.data ? stage_of(s->db, h.data) : NULL;
    linked = bb_stg_sync_active(s);
    /* per approval: effective only when unrevoked, bound to the CURRENT head (rev AND sha256), payload present, head live
     * with stage approved, and the workspace is not linked (OD-PL-04); otherwise the first failing reason. R01 B-3: on a
     * linked store every live, bound approval reads linked_approval_unavailable, as the admitted check APIs report */
    out = bb_stg_query_json(s->db,
        "WITH x AS (SELECT a.id, a.approver, a.granted_ms, a.revoked_ms, b.entity_rev AS brev, b.entity_sha256 AS bsha,"
        "  EXISTS (SELECT 1 FROM content_revision_meta m WHERE m.content_id=a.content_id AND m.rev=a.content_rev AND m.payload_purged=1) AS purged"
        "  FROM approval a LEFT JOIN approval_binding b ON b.approval_id=a.id WHERE a.content_id=?1 AND a.workspace_id=?2 AND a.brand_id=?3),"
        " y AS (SELECT x.*, CASE WHEN revoked_ms IS NOT NULL THEN 'revoked' WHEN brev IS NULL THEN 'unbound' WHEN purged THEN 'purged'"
        "  WHEN ?7 THEN 'deleted' WHEN ?8 THEN 'linked_approval_unavailable' WHEN brev<>?4 OR bsha<>?5 THEN 'stale'"
        "  WHEN ?6 IS NOT 'approved' THEN 'stage_not_approved' ELSE 'effective' END AS state FROM x)"
        " SELECT json_object('content_id',?1,'head',json_object('rev',?4,'sha256',?5,'stage',?6,'deleted',json(CASE WHEN ?7 THEN 'true' ELSE 'false' END)),"
        "  'effective',json(CASE WHEN EXISTS (SELECT 1 FROM y WHERE state='effective') THEN 'true' ELSE 'false' END),"
        "  'stage_claims_approved_without_approval',json(CASE WHEN ?6='approved' AND NOT EXISTS (SELECT 1 FROM y WHERE state='effective') THEN 'true' ELSE 'false' END),"
        "  'approvals',json((SELECT json_group_array(json_object('id',id,'approver',approver,'granted_at',bb_utc(granted_ms),'revoked_at',bb_utc(revoked_ms),"
        "   'bound',CASE WHEN brev IS NULL THEN NULL ELSE json_object('rev',brev,'sha256',bsha) END,'state',state)) FROM (SELECT * FROM y ORDER BY granted_ms, id))))",
        "sssIssII", content_id, sc->workspace_id, sc->brand_id, h.rev, h.sha256, stage, (int64_t)(h.deleted || !h.data), (int64_t)linked);
    if (!out) bbf_err(err, BBF_E_DB, "storage", "approval state");
    bbf_free(stage);
    bb_stg_head_free(&h);
    return out;
}

/* Issue #79: duplicates that exist (pre-existing data, or a second brief that arrived by sync) are kept and reported,
 * never discarded: [{"content_id","briefs":[{"id","rev","sha256","origin"}...]}] for every content item with > 1 live brief */
char *bb_brief_duplicates_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    char *out;
    if (!s) { bbf_err(err, BBF_E_ARG, "storage", "NULL handle"); return NULL; }
    if (bb_stg_check_scope(s, sc, err)) return NULL;
    if (s->schema < BB_STG_SCHEMA_SYNC) return bbf_strdup("[]");
    out = bb_stg_query_json(s->db,
        "WITH b AS (SELECT id, rev, sha256, origin, created_ms, json_extract(data,'$.content_id') AS cid FROM entity_head WHERE kind='brief'"
        "  AND deleted_ms IS NULL AND workspace_id=?1 AND brand_id=?2), d AS (SELECT cid FROM b GROUP BY cid HAVING count(*) > 1)"
        " SELECT COALESCE(json_group_array(json_object('content_id',d.cid,'briefs',json((SELECT json_group_array(json_object('id',id,'rev',rev,'sha256',sha256,"
        "  'origin',origin)) FROM (SELECT * FROM b WHERE b.cid=d.cid ORDER BY created_ms, id))))),'[]') FROM (SELECT cid FROM d ORDER BY cid) d",
        "ss", sc->workspace_id, sc->brand_id);
    if (!out) bbf_err(err, BBF_E_DB, "storage", "brief duplicates");
    return out;
}

#ifdef BB_STG_TEST_HOOKS
/* test-only: write fixture history the way a pre-I02 writer (or another build) could have, to exercise data that exists */
void bb_stg_test_legacy_stage_writes(bbf_store *s, int on) { if (s) s->stage_via = on ? "legacy_fixture" : NULL; }
#endif
