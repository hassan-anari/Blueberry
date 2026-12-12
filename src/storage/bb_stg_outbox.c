/* C-STORAGE transactional outbox: enqueue (joins the caller's transaction), durable FIFO claim with per-entity ordering,
 * exact acknowledgement, typed failure outcomes, explicit conflicts, reconciliation of unknown outcomes.
 * Network sync is NOT live in Phase 02 (TB-009 is Phase 03): these primitives are exercised only against the
 * deterministic fake remote adapter in tests/storage.
 * Provenance: states, idempotency-key scheme and in_flight -> unknown recovery from PR #9 src/core/bbf_sync.c @ e078bf7;
 * the fixture server stays in tests. Changes: idempotent re-enqueue of an identical payload, durable seq ordering,
 * exact-revision ack, per-entity head-of-line blocking, scope on every statement. */
#include "bb_stg_internal.h"
#include "bb_stg_sync_internal.h"
#include "bb_stg_anl.h"
#include "bb_stg_emit.h"   /* BB-SYNC-I01 canonical emission boundary */
#include <string.h>

static int valid_token(const char *s, size_t max) {
    size_t i, n;
    if (!s) return 0;
    n = strlen(s);
    if (n < 1 || n > max) return 0;
    for (i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')) return 0;
    }
    return 1;
}

int bbf_outbox_enqueue(bbf_store *s, const bbf_scope *sc, const char *entity, const char *entity_id, int64_t entity_rev,
                       const char *kind, const char *payload_json, char out_op_id[37], bbf_error *err) {
    char key[192], existing[37] = "";
    int existing_payload_same = 0;
    sqlite3_stmt *st;
    int rc, valid = 0;
    int64_t now = bbf_unix_ms();
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if (out_op_id) out_op_id[0] = 0;
    rc = bb_stg_check_scope(s, sc, err);
    if (rc) return rc;
    if (s->schema < 2) return bbf_err(err, BBF_E_STATE, "storage", "outbox requires schema 2");
    if (!out_op_id || !valid_token(entity, 31) || !bb_stg_valid_id(entity_id) || entity_rev < 1 || !valid_token(kind, 63))
        return bbf_err(err, BBF_E_ARG, "storage", "invalid outbox operation");
    if (!payload_json) payload_json = "{}";
    st = bb_stg_prep(s->db, "SELECT json_valid(?)", "s", payload_json);
    if (st && sqlite3_step(st) == SQLITE_ROW) valid = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    if (!valid) return bbf_err(err, BBF_E_FORMAT, "storage", "payload must be JSON");
    /* idempotency key = stable identity of the intended effect: same kind + entity revision => same key */
    snprintf(key, sizeof key, "%s:%s:%s:%lld", kind, entity, entity_id, (long long)entity_rev);
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    /* BB-SYNC-I01: a local-only entity never enters the outbox, whatever the entry point */
    if ((rc = bb_stg_emit_enqueue_check(s, entity, entity_id, payload_json, err))) return bb_stg_wend(s, rc, err);
    st = bb_stg_prep(s->db, "SELECT op_id, payload = json(?), workspace_id=? AND brand_id=? FROM pending_operation WHERE idempotency_key=?",
                     "ssss", payload_json, sc->workspace_id, sc->brand_id, key);
    if (st && sqlite3_step(st) == SQLITE_ROW) {
        bbf_strlcpy(existing, bb_stg_col(st, 0), sizeof existing);
        existing_payload_same = sqlite3_column_int(st, 1) && sqlite3_column_int(st, 2);
    }
    sqlite3_finalize(st);
    if (existing[0]) {
        if (existing_payload_same) { bbf_strlcpy(out_op_id, existing, 37); return bb_stg_wend(s, BBF_OK, err); }   /* idempotent */
        return bb_stg_wend(s, bbf_err(err, BBF_E_CONFLICT, "storage", "idempotency key %s already queued with a different payload", key), err);
    }
    if (bb_stg_uuid(out_op_id)) return bb_stg_wend(s, bbf_err(err, BBF_E_INTERNAL, "storage", "no OS randomness for ids"), err);
    rc = bb_stg_step_done(bb_stg_prep(s->db,
        "INSERT INTO pending_operation(op_id,seq,workspace_id,brand_id,entity,entity_id,entity_rev,kind,idempotency_key,payload,state,"
        "created_ms,updated_ms) VALUES(?,(SELECT COALESCE(MAX(seq),0)+1 FROM pending_operation),?,?,?,?,?,?,?,json(?),'pending',?,?)",
        "sssssIsssII", out_op_id, sc->workspace_id, sc->brand_id, entity, entity_id, entity_rev, kind, key,
        payload_json, now, now));
    if (rc) rc = bb_stg_map(s->db, rc, err, "enqueue");
    rc = bb_stg_wend(s, rc, err);
    if (rc) out_op_id[0] = 0;
    return rc;
}

char *bbf_outbox_list_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    char *out;
    if (!s) { bbf_err(err, BBF_E_ARG, "storage", "NULL handle"); return NULL; }
    if (bb_stg_check_scope(s, sc, err)) return NULL;
    if (s->schema < 2) return bbf_strdup("[]");
    out = bb_stg_query_json(s->db, "SELECT COALESCE(json_group_array(json_object('op',op_id,'seq',seq,'entity',entity,'entity_id',entity_id,"
                                   "'rev',entity_rev,'kind',kind,'key',idempotency_key,'state',state,'attempts',attempts,'last_error',last_error,"
                                   "'remote_ref',remote_ref,'acked_rev',acked_rev)),'[]') FROM (SELECT * FROM pending_operation"
                                   " WHERE workspace_id=? AND brand_id=? ORDER BY seq)", "ss", sc->workspace_id, sc->brand_id);
    if (!out) bbf_err(err, BBF_E_DB, "storage", "outbox list failed");
    return out;
}

char *bbf_outbox_get_json(bbf_store *s, const bbf_scope *sc, const char *op_id, bbf_error *err) {
    char *out;
    if (bb_stg_check_scope(s, sc, err)) return NULL;
    if (!bb_stg_valid_id(op_id)) { bbf_err(err, BBF_E_ARG, "storage", "invalid op id"); return NULL; }
    out = bb_stg_query_json(s->db, "SELECT json_object('op',op_id,'seq',seq,'entity',entity,'entity_id',entity_id,'rev',entity_rev,"
                                   "'kind',kind,'key',idempotency_key,'payload',json(payload),'state',state,'attempts',attempts,"
                                   "'last_error',last_error,'remote_ref',remote_ref,'acked_rev',acked_rev,'next_attempt_ms',next_attempt_ms)"
                                   " FROM pending_operation WHERE op_id=? AND workspace_id=? AND brand_id=?",
                            "sss", op_id, sc->workspace_id, sc->brand_id);
    if (!out) bbf_err(err, BBF_E_NOT_FOUND, "storage", "operation not found in this scope");
    return out;
}

/* current state of an op inside the scope; NOT_FOUND outside it (existence is not leaked across brands) */
static int op_state(bbf_store *s, const bbf_scope *sc, const char *op_id, char state[16], int64_t *rev, bbf_error *err) {
    sqlite3_stmt *st;
    int found = 0;
    if (!bb_stg_valid_id(op_id)) return bbf_err(err, BBF_E_ARG, "storage", "invalid op id");
    st = bb_stg_prep(s->db, "SELECT state, entity_rev FROM pending_operation WHERE op_id=? AND workspace_id=? AND brand_id=?",
                     "sss", op_id, sc->workspace_id, sc->brand_id);
    if (st && sqlite3_step(st) == SQLITE_ROW) { found = 1; bbf_strlcpy(state, bb_stg_col(st, 0), 16); if (rev) *rev = sqlite3_column_int64(st, 1); }
    sqlite3_finalize(st);
    return found ? BBF_OK : bbf_err(err, BBF_E_NOT_FOUND, "storage", "operation not found in this scope");
}

static int set_state(bbf_store *s, const bbf_scope *sc, const char *op_id, const char *from, const char *to, const char *reason,
                     const char *ref, int64_t acked, int64_t next_ms, int inc, bbf_error *err) {
    int rc;
    if (s->schema >= BB_STG_SCHEMA_SYNC)
        /* schema 5: a Phase 02 acknowledgement of an op that carries a revision identity acknowledges exactly that digest (the
         * caller verified the server's acked_rev and acked_sha256 before calling bbf_outbox_ack, SPEC §4.2) */
        rc = bb_stg_step_done(bb_stg_prep(s->db,
            "UPDATE pending_operation SET state=?, last_error=?, remote_ref=COALESCE(?,remote_ref), acked_rev=CASE WHEN ?>0 THEN ? ELSE acked_rev END,"
            " acked_sha256=CASE WHEN ?>0 AND op_kind IS NOT NULL THEN sha256 ELSE acked_sha256 END,"
            " next_attempt_ms=?, attempts=attempts+?, updated_ms=? WHERE op_id=? AND workspace_id=? AND brand_id=? AND state=?",
            "sssIIIIiIssss", to, reason, ref, acked, acked, acked, next_ms, inc, bbf_unix_ms(), op_id, sc->workspace_id, sc->brand_id, from));
    else
        rc = bb_stg_step_done(bb_stg_prep(s->db,
            "UPDATE pending_operation SET state=?, last_error=?, remote_ref=COALESCE(?,remote_ref), acked_rev=CASE WHEN ?>0 THEN ? ELSE acked_rev END,"
            " next_attempt_ms=?, attempts=attempts+?, updated_ms=? WHERE op_id=? AND workspace_id=? AND brand_id=? AND state=?",
            "sssIIIiIssss", to, reason, ref, acked, acked, next_ms, inc, bbf_unix_ms(), op_id, sc->workspace_id, sc->brand_id, from));
    if (rc) return bb_stg_map(s->db, rc, err, "outbox state");
    if (sqlite3_changes(s->db) != 1) return bbf_err(err, BBF_E_STATE, "storage", "operation is no longer %s", from);
    return BBF_OK;
}

/* schema 5: the entity revision of an acknowledged op is the agreed (synced) state */
static int mark_op_synced(bbf_store *s, const char *op_id, bbf_error *err) {
    sqlite3_stmt *st;
    char kind[32] = "", id[37] = "", sha[65] = "";
    int64_t rev = 0;
    if (s->schema < BB_STG_SCHEMA_SYNC) return BBF_OK;
    st = bb_stg_prep(s->db, "SELECT entity, entity_id, entity_rev, CASE WHEN op_kind='delete' THEN '" BB_JCS_NULL_SHA256 "' ELSE sha256 END"
                            " FROM pending_operation WHERE op_id=? AND op_kind IS NOT NULL", "s", op_id);
    if (st && sqlite3_step(st) == SQLITE_ROW) {
        bbf_strlcpy(kind, bb_stg_col(st, 0), sizeof kind); bbf_strlcpy(id, bb_stg_col(st, 1), sizeof id);
        rev = sqlite3_column_int64(st, 2); bbf_strlcpy(sha, bb_stg_col(st, 3), sizeof sha);
    }
    sqlite3_finalize(st);
    return kind[0] ? bb_stg_mark_synced(s, kind, id, rev, sha, err) : BBF_OK;
}

int bbf_outbox_claim(bbf_store *s, const bbf_scope *sc, int64_t now_ms, bbf_outbox_op *out, bbf_error *err) {
    sqlite3_stmt *st;
    char sql[1600];
    int rc, found = 0;
    if (!out || out->abi != 1 || out->size < sizeof(bbf_outbox_op)) return bbf_err(err, BBF_E_ARG, "storage", "invalid bbf_outbox_op");
    rc = bb_stg_check_scope(s, sc, err);
    if (!rc && s->schema >= BB_STG_SCHEMA_SYNC) rc = bb_stg_anl_emission_check(s, "push", err);   /* PH08-ANL-I02 F01 */
    if (rc) return rc;
    if (s->schema < 2) return bbf_err(err, BBF_E_STATE, "storage", "outbox requires schema 2");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    if ((rc = bb_stg_emit_prepare(s, err))) return bb_stg_wend(s, rc, err);   /* BB-SYNC-I01 A-D1: fail closed */
    /* oldest sendable op whose entity has no EARLIER op still open: preserves per-entity order across retries/restarts */
    snprintf(sql, sizeof sql,
        "SELECT o.op_id, o.entity, o.entity_id, o.entity_rev, o.kind, o.idempotency_key, o.attempts, o.seq FROM pending_operation o"
        " WHERE o.workspace_id=?1 AND o.brand_id=?2 AND (o.state='pending' OR (o.state='retry_wait' AND o.next_attempt_ms<=?3))"
        /* Phase 03 claim predicate (state-machines.v1 outbox_op, since_phase 3): an earlier op of the entity blocks while it is
         * open; a conflict stops blocking once it is resolved (its op then moves conflict -> failed), and an op made obsolete by
         * a resolution never blocks. Phase 02 behaviour is unchanged for every other state. */
        " AND NOT EXISTS (SELECT 1 FROM pending_operation p WHERE p.entity=o.entity AND p.entity_id=o.entity_id AND p.seq<o.seq"
        "   AND (p.state IN ('pending','retry_wait','in_flight','unknown')"
        "        OR (p.state='blocked' AND %s)"
        "        OR (p.state='conflict' AND (NOT EXISTS (SELECT 1 FROM conflict c WHERE c.op_id=p.op_id)"
        "                                    OR EXISTS (SELECT 1 FROM conflict c WHERE c.op_id=p.op_id AND c.resolved_ms IS NULL)))))"
        /* BB-SYNC-I01: the canonical emission boundary's held ops are never claimed (same set as bb_sync_push_begin) */
        BB_STG_EMIT_NOT_HELD("o")
        " ORDER BY o.seq LIMIT 1", s->schema >= BB_STG_SCHEMA_SYNC ? "p.resolution IS NOT 'obsolete'" : "1");
    st = bb_stg_prep(s->db, sql, "ssI", sc->workspace_id, sc->brand_id, now_ms);
    if (st && sqlite3_step(st) == SQLITE_ROW) {
        found = 1;
        bbf_strlcpy(out->op_id, bb_stg_col(st, 0), sizeof out->op_id);
        bbf_strlcpy(out->entity, bb_stg_col(st, 1), sizeof out->entity);
        bbf_strlcpy(out->entity_id, bb_stg_col(st, 2), sizeof out->entity_id);
        out->entity_rev = sqlite3_column_int64(st, 3);
        bbf_strlcpy(out->kind, bb_stg_col(st, 4), sizeof out->kind);
        bbf_strlcpy(out->idempotency_key, bb_stg_col(st, 5), sizeof out->idempotency_key);
        out->attempts = sqlite3_column_int(st, 6) + 1;
        out->seq = sqlite3_column_int64(st, 7);
    }
    sqlite3_finalize(st);
    if (!found) return bb_stg_wend(s, bbf_err(err, BBF_E_NOT_FOUND, "storage", "nothing to send"), err);
    /* durable BEFORE the request leaves: a crash after this point is recovered as 'unknown', never resent blindly */
    rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE pending_operation SET state='in_flight', attempts=attempts+1, updated_ms=?"
                                             " WHERE op_id=? AND state IN ('pending','retry_wait')", "Is", bbf_unix_ms(), out->op_id));
    if (rc) rc = bb_stg_map(s->db, rc, err, "claim");
    return bb_stg_wend(s, rc, err);
}

int bbf_outbox_ack(bbf_store *s, const bbf_scope *sc, const char *op_id, int64_t acked_rev, const char *remote_ref, bbf_error *err) {
    char state[16];
    int64_t rev = 0;
    int rc = bb_stg_check_scope(s, sc, err);
    if (rc) return rc;
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = op_state(s, sc, op_id, state, &rev, err);
    if (!rc && s->schema >= BB_STG_SCHEMA_SYNC) {
        /* O-4: once the workspace is linked to Phase 03 sync, an op with a revision identity is a synced op and is
         * acknowledged only through the exact path with both acked_rev and acked_sha256 (bb_outbox_ack_exact /
         * bb_sync_push_result). This legacy entry point keeps serving legacy-only use: ops without revision identity, and the
         * Phase 02 transport of a local (never linked) workspace, whose wire carries no digest. */
        sqlite3_stmt *k = bb_stg_prep(s->db, "SELECT o.op_kind IS NOT NULL AND EXISTS (SELECT 1 FROM sync_state y WHERE y.workspace_id=o.workspace_id"
                                             " AND y.link_state <> 'local') FROM pending_operation o WHERE o.op_id=?", "s", op_id);
        if (k && sqlite3_step(k) == SQLITE_ROW && sqlite3_column_int(k, 0))
            rc = bbf_err(err, BBF_E_STATE, "storage", "revision-aware operation: acknowledge with its exact revision and digest");
        sqlite3_finalize(k);
    }
    if (!rc && acked_rev != rev)
        rc = bbf_err(err, BBF_E_CONFLICT, "storage", "ack for rev %lld does not match operation rev %lld", (long long)acked_rev, (long long)rev);
    if (!rc && strcmp(state, "in_flight") != 0 && strcmp(state, "unknown") != 0)
        rc = bbf_err(err, BBF_E_STATE, "storage", "cannot acknowledge an operation in state %s", state);
    if (!rc) rc = set_state(s, sc, op_id, state, "succeeded", NULL, remote_ref, acked_rev, 0, 0, err);
    if (!rc) rc = mark_op_synced(s, op_id, err);
    return bb_stg_wend(s, rc, err);
}

int bbf_outbox_fail(bbf_store *s, const bbf_scope *sc, const char *op_id, int outcome, const char *reason, int64_t retry_at_ms,
                   bbf_error *err) {
    char state[16];
    const char *to;
    int rc = bb_stg_check_scope(s, sc, err);
    if (rc) return rc;
    switch (outcome) {
    case BBF_OUTBOX_RETRY: to = "retry_wait"; break;
    case BBF_OUTBOX_FAILED: to = "failed"; break;
    case BBF_OUTBOX_UNKNOWN: to = "unknown"; break;
    case BBF_OUTBOX_BLOCKED: to = "blocked"; break;
    default: return bbf_err(err, BBF_E_ARG, "storage", "invalid outcome");
    }
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = op_state(s, sc, op_id, state, NULL, err);
    if (!rc && strcmp(state, "in_flight") != 0 && !(outcome == BBF_OUTBOX_BLOCKED && !strcmp(state, "pending")))
        rc = bbf_err(err, BBF_E_STATE, "storage", "operation is %s, not in_flight", state);
    if (!rc) rc = set_state(s, sc, op_id, state, to, reason ? reason : to, NULL, 0, outcome == BBF_OUTBOX_RETRY ? retry_at_ms : 0, 0, err);
    return bb_stg_wend(s, rc, err);
}

int bbf_outbox_conflict(bbf_store *s, const bbf_scope *sc, const char *op_id, int64_t remote_rev, const char *detail,
                       char out_conflict_id[37], bbf_error *err) {
    char state[16];
    int64_t rev = 0;
    int rc;
    if (out_conflict_id) out_conflict_id[0] = 0;
    rc = bb_stg_check_scope(s, sc, err);
    if (rc) return rc;
    if (!out_conflict_id) return bbf_err(err, BBF_E_ARG, "storage", "out_conflict_id is required");
    if (bb_stg_uuid(out_conflict_id)) return bbf_err(err, BBF_E_INTERNAL, "storage", "no OS randomness for ids");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = op_state(s, sc, op_id, state, &rev, err);
    if (!rc && strcmp(state, "in_flight") != 0 && strcmp(state, "unknown") != 0)
        rc = bbf_err(err, BBF_E_STATE, "storage", "operation is %s", state);
    if (!rc) rc = set_state(s, sc, op_id, state, "conflict", "remote revision diverged", NULL, 0, 0, 0, err);
    if (!rc) {
        rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO conflict(id,op_id,workspace_id,brand_id,entity,entity_id,local_rev,remote_rev,detail,created_ms)"
                                                 " SELECT ?, op_id, workspace_id, brand_id, entity, entity_id, entity_rev, ?, ?, ? FROM pending_operation WHERE op_id=?",
                                          "sIsIs", out_conflict_id, remote_rev, detail, bbf_unix_ms(), op_id));
        if (rc) rc = bb_stg_map(s->db, rc, err, "record conflict");
    }
    rc = bb_stg_wend(s, rc, err);
    if (rc) out_conflict_id[0] = 0;
    return rc;
}

int bbf_outbox_reconcile(bbf_store *s, const bbf_scope *sc, const char *op_id, int remote_applied, const char *remote_ref,
                        bbf_error *err) {
    char state[16];
    int64_t rev = 0;
    int rc = bb_stg_check_scope(s, sc, err);
    if (rc) return rc;
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = op_state(s, sc, op_id, state, &rev, err);
    if (!rc && strcmp(state, "unknown") != 0) rc = bbf_err(err, BBF_E_STATE, "storage", "only unknown operations are reconciled (is %s)", state);
    if (!rc) rc = remote_applied ? set_state(s, sc, op_id, "unknown", "succeeded", "reconciled: remote had applied it", remote_ref, rev, 0, 0, err)
                                 : set_state(s, sc, op_id, "unknown", "pending", "reconciled: remote never applied it", NULL, 0, 0, 0, err);
    if (!rc && remote_applied) rc = mark_op_synced(s, op_id, err);
    return bb_stg_wend(s, rc, err);
}
