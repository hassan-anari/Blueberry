#include "bbf/bbf_sync.h"
#include "cJSON.h"
#include "sqlite3.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct bbf_fixture_server { sqlite3 *db; bbf_fault fault; };

static int sexec(sqlite3 *db, const char *sql) { return sqlite3_exec(db, sql, NULL, NULL, NULL); }
static const char *c(sqlite3_stmt *st, int i) { const unsigned char *t = sqlite3_column_text(st, i); return t ? (const char *)t : ""; }

int bbf_outbox_enqueue(bbf_ws *ws, const bbf_scope *sc, const char *entity, const char *eid, int64_t rev, const char *kind,
                       const char *approval_id, const char *payload, char out_op[37], bbf_error *err) {
    sqlite3 *db = (sqlite3 *)bbf_ws_sqlite(ws); sqlite3_stmt *st; char key[128]; int64_t now = bbf_unix_ms(); int rc;
    if (strcmp(sc->workspace_id, bbf_ws_id(ws))) return bbf_err(err, BBF_E_FORBIDDEN, "sync", "scope mismatch");
    bbf_uuid_v4(out_op);
    /* idempotency key = stable identity of the intended effect: same entity revision + kind => same key */
    snprintf(key, sizeof key, "%s:%s:%s:%lld", kind, entity, eid, (long long)rev);
    sqlite3_prepare_v2(db, "INSERT INTO pending_operation(op_id, workspace_id, brand_id, entity, entity_id, entity_rev, kind, idempotency_key, approval_id, payload, state, created_ms, updated_ms)"
                           " VALUES(?,?,?,?,?,?,?,?,?,?, 'pending', ?, ?)", -1, &st, NULL);
    sqlite3_bind_text(st, 1, out_op, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, sc->workspace_id, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 3, sc->brand_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 4, entity, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 5, eid, -1, SQLITE_TRANSIENT); sqlite3_bind_int64(st, 6, rev);
    sqlite3_bind_text(st, 7, kind, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 8, key, -1, SQLITE_TRANSIENT);
    if (approval_id) sqlite3_bind_text(st, 9, approval_id, -1, SQLITE_TRANSIENT); else sqlite3_bind_null(st, 9);
    sqlite3_bind_text(st, 10, payload ? payload : "{}", -1, SQLITE_TRANSIENT); sqlite3_bind_int64(st, 11, now); sqlite3_bind_int64(st, 12, now);
    rc = sqlite3_step(st); sqlite3_finalize(st);
    if (rc == SQLITE_CONSTRAINT) return bbf_err(err, BBF_E_CONFLICT, "sync", "operation already queued (%s)", key);
    if (rc != SQLITE_DONE) return bbf_err(err, BBF_E_DB, "sync", "%s", sqlite3_errmsg(db));
    return BBF_OK;
}
/* ---------------------------------------------------------------- transactional outbox (local change + op, one tx) */
int bbf_content_update_synced(bbf_ws *ws, const bbf_scope *sc, const char *cid, int64_t base_rev, const char *title, const char *status,
                              const char *kind, const char *payload, int64_t *new_rev, char out_op[37], bbf_error *err) {
    sqlite3 *db = (sqlite3 *)bbf_ws_sqlite(ws); int64_t r = base_rev; int rc;
    if (sqlite3_exec(db, "BEGIN IMMEDIATE", NULL, NULL, NULL) != SQLITE_OK) return bbf_err(err, BBF_E_DB, "sync", "begin: %s", sqlite3_errmsg(db));
    rc = bbf_content_update(ws, sc, cid, base_rev, title, status, &r, err);
    if (!rc) bbf_crash_point("sync.atomic.after_change");
    if (!rc) rc = bbf_outbox_enqueue(ws, sc, "content_item", cid, r, kind ? kind : "metadata.update", NULL, payload, out_op, err);
    if (!rc) bbf_crash_point("sync.atomic.after_enqueue");
    if (!rc && sqlite3_exec(db, "COMMIT", NULL, NULL, NULL) != SQLITE_OK) rc = bbf_err(err, BBF_E_DB, "sync", "commit: %s", sqlite3_errmsg(db));
    if (rc) { sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL); return rc; }
    if (new_rev) *new_rev = r;
    return BBF_OK;
}
int bbf_content_delete_synced(bbf_ws *ws, const bbf_scope *sc, const char *cid, int64_t base_rev, char out_op[37], bbf_error *err) {
    sqlite3 *db = (sqlite3 *)bbf_ws_sqlite(ws); int rc;
    if (sqlite3_exec(db, "SAVEPOINT cds", NULL, NULL, NULL) != SQLITE_OK) return bbf_err(err, BBF_E_DB, "sync", "savepoint");
    rc = bbf_content_delete_in_tx(ws, sc, cid, base_rev, err);
    if (!rc) rc = bbf_outbox_enqueue(ws, sc, "content_item", cid, base_rev + 1, "content.delete", NULL, "{}", out_op, err);
    sqlite3_exec(db, rc ? "ROLLBACK TO cds; RELEASE cds" : "RELEASE cds", NULL, NULL, NULL);
    return rc;
}
char *bbf_outbox_list_json(bbf_ws *ws, const bbf_scope *sc) {
    sqlite3 *db = (sqlite3 *)bbf_ws_sqlite(ws); sqlite3_stmt *st; cJSON *a = cJSON_CreateArray(); char *s;
    sqlite3_prepare_v2(db, "SELECT op_id, kind, entity_id, entity_rev, state, attempts, COALESCE(last_error,''), idempotency_key FROM pending_operation WHERE brand_id=? ORDER BY created_ms", -1, &st, NULL);
    sqlite3_bind_text(st, 1, sc->brand_id, -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "op", c(st, 0)); cJSON_AddStringToObject(o, "kind", c(st, 1)); cJSON_AddStringToObject(o, "entity_id", c(st, 2));
        cJSON_AddNumberToObject(o, "rev", (double)sqlite3_column_int64(st, 3)); cJSON_AddStringToObject(o, "state", c(st, 4));
        cJSON_AddNumberToObject(o, "attempts", sqlite3_column_int(st, 5)); cJSON_AddStringToObject(o, "last_error", c(st, 6)); cJSON_AddStringToObject(o, "key", c(st, 7));
        cJSON_AddItemToArray(a, o);
    }
    sqlite3_finalize(st);
    s = cJSON_PrintUnformatted(a); cJSON_Delete(a); return s;
}

/* ---------------------------------------------------------------- fixture server */
bbf_fixture_server *bbf_fixture_open(const char *path, bbf_error *err) {
    bbf_fixture_server *s = (bbf_fixture_server *)calloc(1, sizeof *s);
    if (sqlite3_open(path, &s->db) != SQLITE_OK) { bbf_err(err, BBF_E_DB, "sync", "fixture db"); free(s); return NULL; }
    sexec(s->db, "PRAGMA journal_mode=WAL; PRAGMA synchronous=FULL;"
                 "CREATE TABLE IF NOT EXISTS effect(idempotency_key TEXT PRIMARY KEY, brand_id TEXT, kind TEXT, entity_id TEXT, applied_ms INTEGER, remote_ref TEXT);"
                 "CREATE TABLE IF NOT EXISTS effect_log(n INTEGER PRIMARY KEY AUTOINCREMENT, idempotency_key TEXT, delivered_ms INTEGER, outcome TEXT);"
                 "CREATE TABLE IF NOT EXISTS entity(entity_id TEXT PRIMARY KEY, brand_id TEXT NOT NULL, rev INTEGER NOT NULL, title TEXT, deleted INTEGER DEFAULT 0);");
    return s;
}
void bbf_fixture_close(bbf_fixture_server *s) { if (s) { sqlite3_close(s->db); free(s); } }
void bbf_fixture_set_fault(bbf_fixture_server *s, bbf_fault f) { s->fault = f; }
int bbf_fixture_effect_count(bbf_fixture_server *s, const char *key) {
    sqlite3_stmt *st; int n = 0;
    sqlite3_prepare_v2(s->db, "SELECT COUNT(*) FROM effect WHERE idempotency_key=?", -1, &st, NULL);
    sqlite3_bind_text(st, 1, key, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return n;
}
int bbf_fixture_effects_total(bbf_fixture_server *s) {
    sqlite3_stmt *st; int n = 0;
    sqlite3_prepare_v2(s->db, "SELECT COUNT(*) FROM effect", -1, &st, NULL);
    if (sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    return n;
}
int64_t bbf_fixture_remote_rev(bbf_fixture_server *s, const char *eid) {
    sqlite3_stmt *st; int64_t r = 0;
    sqlite3_prepare_v2(s->db, "SELECT rev FROM entity WHERE entity_id=?", -1, &st, NULL);
    sqlite3_bind_text(st, 1, eid, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) r = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    return r;
}
int bbf_fixture_remote_edit(bbf_fixture_server *s, const char *brand, const char *eid, int64_t rev, const char *title) {
    sqlite3_stmt *st; int rc;
    sqlite3_prepare_v2(s->db, "INSERT INTO entity VALUES(?,?,?,?,0) ON CONFLICT(entity_id) DO UPDATE SET rev=excluded.rev, title=excluded.title", -1, &st, NULL);
    sqlite3_bind_text(st, 1, eid, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, brand, -1, SQLITE_TRANSIENT); sqlite3_bind_int64(st, 3, rev); sqlite3_bind_text(st, 4, title, -1, SQLITE_TRANSIENT);
    rc = sqlite3_step(st); sqlite3_finalize(st);
    return rc == SQLITE_DONE ? 0 : -1;
}
/* the server's request handler: HTTP-like status codes. Dedupes on idempotency key, enforces tenant (brand) ownership
 * and optimistic concurrency on metadata (base_rev must equal the server's rev). */
static int server_handle(bbf_fixture_server *s, const char *brand, const char *kind, const char *eid, int64_t rev, const char *key, char *ref, size_t rcap) {
    sqlite3_stmt *st; int64_t srev = -1; char owner[64] = ""; int deleted = 0;
    sqlite3_prepare_v2(s->db, "SELECT remote_ref FROM effect WHERE idempotency_key=?", -1, &st, NULL);
    sqlite3_bind_text(st, 1, key, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) {               /* already applied: idempotent replay, no second effect */
        bbf_strlcpy(ref, c(st, 0), rcap); sqlite3_finalize(st);
        sqlite3_prepare_v2(s->db, "INSERT INTO effect_log(idempotency_key, delivered_ms, outcome) VALUES(?,?,'duplicate')", -1, &st, NULL);
        sqlite3_bind_text(st, 1, key, -1, SQLITE_TRANSIENT); sqlite3_bind_int64(st, 2, bbf_unix_ms()); sqlite3_step(st); sqlite3_finalize(st);
        return 208;
    }
    sqlite3_finalize(st);
    sqlite3_prepare_v2(s->db, "SELECT rev, brand_id, deleted FROM entity WHERE entity_id=?", -1, &st, NULL);
    sqlite3_bind_text(st, 1, eid, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) { srev = sqlite3_column_int64(st, 0); bbf_strlcpy(owner, c(st, 1), sizeof owner); deleted = sqlite3_column_int(st, 2); }
    sqlite3_finalize(st);
    if (owner[0] && strcmp(owner, brand)) return 403;                       /* cross-tenant mutation */
    if (deleted && strcmp(kind, "entity.delete")) return 410;              /* tombstoned remotely */
    if (!strcmp(kind, "metadata.update") || !strcmp(kind, "entity.delete")) {
        /* client sends rev = new local rev; base = rev-1 must match the server unless the server has never seen it */
        if (srev >= 0 && srev != rev - 1) return 409;
    }
    sexec(s->db, "BEGIN IMMEDIATE");
    snprintf(ref, rcap, "remote-%.8s-%lld", eid, (long long)rev);
    sqlite3_prepare_v2(s->db, "INSERT INTO effect VALUES(?,?,?,?,?,?)", -1, &st, NULL);
    sqlite3_bind_text(st, 1, key, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, brand, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 3, kind, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 4, eid, -1, SQLITE_TRANSIENT); sqlite3_bind_int64(st, 5, bbf_unix_ms()); sqlite3_bind_text(st, 6, ref, -1, SQLITE_TRANSIENT);
    sqlite3_step(st); sqlite3_finalize(st);
    if (!strcmp(kind, "metadata.update") || !strcmp(kind, "entity.delete")) {
        sqlite3_prepare_v2(s->db, "INSERT INTO entity VALUES(?,?,?,NULL,?) ON CONFLICT(entity_id) DO UPDATE SET rev=excluded.rev, deleted=excluded.deleted", -1, &st, NULL);
        sqlite3_bind_text(st, 1, eid, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, brand, -1, SQLITE_TRANSIENT); sqlite3_bind_int64(st, 3, rev);
        sqlite3_bind_int(st, 4, !strcmp(kind, "entity.delete")); sqlite3_step(st); sqlite3_finalize(st);
    }
    sqlite3_prepare_v2(s->db, "INSERT INTO effect_log(idempotency_key, delivered_ms, outcome) VALUES(?,?,'applied')", -1, &st, NULL);
    sqlite3_bind_text(st, 1, key, -1, SQLITE_TRANSIENT); sqlite3_bind_int64(st, 2, bbf_unix_ms()); sqlite3_step(st); sqlite3_finalize(st);
    sexec(s->db, "COMMIT");
    return 201;
}
/* transport: returns status, or 0 = no response (timeout after send), -1 = could not connect */
static int transport(bbf_fixture_server *s, const char *brand, const char *kind, const char *eid, int64_t rev, const char *key, char *ref, size_t rcap) {
    bbf_fault f = s->fault; int code;
    s->fault = BBF_FAULT_NONE;
    if (f == BBF_FAULT_DROP_REQUEST) return -1;
    if (f == BBF_FAULT_SERVER_503) return 503;
    code = server_handle(s, brand, kind, eid, rev, key, ref, rcap);
    if (f == BBF_FAULT_DUPLICATE) code = server_handle(s, brand, kind, eid, rev, key, ref, rcap) == 208 ? code : code;
    if (f == BBF_FAULT_DROP_RESPONSE) return 0;
    return code;
}
static void set_state(sqlite3 *db, const char *op, const char *state, const char *errtxt, const char *ref, int inc) {
    sqlite3_stmt *st;
    sqlite3_prepare_v2(db, "UPDATE pending_operation SET state=?, last_error=?, remote_ref=COALESCE(?, remote_ref), attempts=attempts+?, updated_ms=? WHERE op_id=?", -1, &st, NULL);
    sqlite3_bind_text(st, 1, state, -1, SQLITE_TRANSIENT);
    if (errtxt) sqlite3_bind_text(st, 2, errtxt, -1, SQLITE_TRANSIENT); else sqlite3_bind_null(st, 2);
    if (ref) sqlite3_bind_text(st, 3, ref, -1, SQLITE_TRANSIENT); else sqlite3_bind_null(st, 3);
    sqlite3_bind_int(st, 4, inc); sqlite3_bind_int64(st, 5, bbf_unix_ms()); sqlite3_bind_text(st, 6, op, -1, SQLITE_TRANSIENT);
    sqlite3_step(st); sqlite3_finalize(st);
}
static int cloud_kind(const char *k) { return !strncmp(k, "publish.", 8) || !strncmp(k, "asset.upload", 12) || !strncmp(k, "metadata.", 9) || !strncmp(k, "entity.", 7) || !strncmp(k, "ai.", 3); }
int bbf_sync_run(bbf_ws *ws, const bbf_scope *sc, bbf_fixture_server *srv, int offline, bbf_sync_stats *stt, bbf_error *err) {
    sqlite3 *db = (sqlite3 *)bbf_ws_sqlite(ws); sqlite3_stmt *st; bbf_sync_stats z; int n = 0;
    typedef struct opr { char op[37], kind[64], eid[37], key[160], appr[37], brand[37]; int64_t rev; } opr;
    opr *ops = NULL; int nops = 0, cap = 0, i;
    if (!stt) stt = &z;
    memset(stt, 0, sizeof *stt);
    sqlite3_prepare_v2(db, "SELECT op_id, kind, entity_id, idempotency_key, COALESCE(approval_id,''), brand_id, entity_rev FROM pending_operation"
                           " WHERE workspace_id=? AND brand_id=? AND state IN ('pending','retry_wait') ORDER BY created_ms", -1, &st, NULL);
    sqlite3_bind_text(st, 1, sc->workspace_id, -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, sc->brand_id, -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) {
        if (nops == cap) { cap = cap ? cap * 2 : 16; ops = (opr *)realloc(ops, sizeof *ops * (size_t)cap); }
        bbf_strlcpy(ops[nops].op, c(st, 0), 37); bbf_strlcpy(ops[nops].kind, c(st, 1), 64); bbf_strlcpy(ops[nops].eid, c(st, 2), 37);
        bbf_strlcpy(ops[nops].key, c(st, 3), 160); bbf_strlcpy(ops[nops].appr, c(st, 4), 37); bbf_strlcpy(ops[nops].brand, c(st, 5), 37);
        ops[nops].rev = sqlite3_column_int64(st, 6); nops++;
    }
    sqlite3_finalize(st);
    for (i = 0; i < nops; i++) {
        opr *o = &ops[i]; char ref[128] = ""; int code;
        if (offline && cloud_kind(o->kind)) { stt->offline_skipped++; continue; }   /* stays pending; UI shows "waiting for connection" */
        if (o->appr[0]) {
            bbf_error ae;
            if (bbf_approval_check(ws, sc, o->appr, &ae)) { set_state(db, o->op, BBF_OP_BLOCKED, ae.message, NULL, 0); stt->blocked++; continue; }
        } else if (!strncmp(o->kind, "publish.", 8)) { set_state(db, o->op, BBF_OP_BLOCKED, "publishing requires an approval", NULL, 0); stt->blocked++; continue; }
        set_state(db, o->op, BBF_OP_IN_FLIGHT, NULL, NULL, 1);                   /* durable BEFORE the request leaves */
        bbf_crash_point("sync.in_flight");
        code = transport(srv, o->brand, o->kind, o->eid, o->rev, o->key, ref, sizeof ref);
        stt->sent++; n++;
        if (code == 201) { set_state(db, o->op, BBF_OP_SUCCEEDED, NULL, ref, 0); stt->succeeded++; }
        else if (code == 208) { set_state(db, o->op, BBF_OP_SUCCEEDED, "already applied (idempotent replay)", ref, 0); stt->succeeded++; stt->deduplicated++; }
        else if (code == -1 || code == 503) { set_state(db, o->op, BBF_OP_RETRY, code == -1 ? "connect failed before send" : "503 before effect", NULL, 0); stt->retry++; }
        else if (code == 0) { set_state(db, o->op, BBF_OP_UNKNOWN, "no response after send: outcome unknown", NULL, 0); stt->unknown++; }
        else if (code == 409 || code == 410) {
            char cid[37], det[200]; sqlite3_stmt *q;
            set_state(db, o->op, BBF_OP_CONFLICT, code == 409 ? "remote revision diverged" : "entity deleted remotely", NULL, 0); stt->conflict++;
            bbf_uuid_v4(cid); snprintf(det, sizeof det, "server rev %lld, local base %lld", (long long)bbf_fixture_remote_rev(srv, o->eid), (long long)(o->rev - 1));
            sqlite3_prepare_v2(db, "INSERT INTO conflict VALUES(?,?, 'content_item', ?, ?, ?, ?, ?)", -1, &q, NULL);
            sqlite3_bind_text(q, 1, cid, -1, SQLITE_TRANSIENT); sqlite3_bind_text(q, 2, o->op, -1, SQLITE_TRANSIENT); sqlite3_bind_text(q, 3, o->eid, -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(q, 4, o->rev); sqlite3_bind_int64(q, 5, bbf_fixture_remote_rev(srv, o->eid)); sqlite3_bind_text(q, 6, det, -1, SQLITE_TRANSIENT); sqlite3_bind_int64(q, 7, bbf_unix_ms());
            sqlite3_step(q); sqlite3_finalize(q);
        }
        else { char m[64]; snprintf(m, sizeof m, "rejected by server (%d)", code); set_state(db, o->op, BBF_OP_FAILED, m, NULL, 0); stt->failed++; }
    }
    free(ops);
    (void)err;
    return n;
}
int bbf_sync_reconcile(bbf_ws *ws, const bbf_scope *sc, bbf_fixture_server *srv, int *resolved, bbf_error *err) {
    sqlite3 *db = (sqlite3 *)bbf_ws_sqlite(ws); sqlite3_stmt *st; int n = 0;
    char ops[64][37], keys[64][160]; int k = 0, i;
    sqlite3_prepare_v2(db, "SELECT op_id, idempotency_key FROM pending_operation WHERE brand_id=? AND state='unknown' LIMIT 64", -1, &st, NULL);
    sqlite3_bind_text(st, 1, sc->brand_id, -1, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) { bbf_strlcpy(ops[k], c(st, 0), 37); bbf_strlcpy(keys[k], c(st, 1), 160); k++; }
    sqlite3_finalize(st);
    for (i = 0; i < k; i++) {
        /* a read-only status query by idempotency key (GET /operations/{key}); it never re-applies anything */
        if (bbf_fixture_effect_count(srv, keys[i]) > 0) set_state(db, ops[i], BBF_OP_SUCCEEDED, "reconciled: server had applied it", NULL, 0);
        else set_state(db, ops[i], BBF_OP_PENDING, "reconciled: server never applied it, safe to send", NULL, 0);
        n++;
    }
    if (resolved) *resolved = n;
    (void)err;
    return BBF_OK;
}
