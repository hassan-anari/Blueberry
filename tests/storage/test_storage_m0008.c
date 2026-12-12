/* PH03-C03 — C-STORAGE regression suite for workspace schema step 8 (m0008_unknown_exit), QA02-F1 of independent QA #61
 * (qa/phase03/combined-integration/delta/DELTA_REVIEW.md @ 8b99c51; probe tests/qa_int02_m0007_probe.c P-04/P-04b are the
 * regression references). Real SQLite, isolated test roots, no network, no owner database.
 *
 *  F1-*  refusal: an op in 'unknown' (effect 'uncertain') never leaves for failed (P-04), never derives no_effect (P-04b),
 *        and cannot detour through in_flight / retry_wait / blocked; identity and the uncertain effect are kept
 *  C-*   legitimate controls on schema 8: reconcile applied (exact) -> succeeded/applied, reconcile not_applied with
 *        revision evidence -> pending/no_effect, indeterminate -> conflict (never resent), same_effect -> failed,
 *        exact ACK after unknown, legacy (Phase 02) reconcile both ways, in_flight -> failed (rejected) still no_effect,
 *        obsoleted_by_resolution (pending|blocked -> failed, proven) unchanged, exact-ACK guard unchanged
 *  U-*   upgrade 7 -> 8 and 6 -> 8 (populated): pre-migration backup (sound, older schema, restorable), identity byte-equal,
 *        steps 1..7 checksums equal to the released values (pinned), step 8 identity pinned, foreign keys clean
 *  R-*   step failure rolls back (schema 7, no registry row, no trigger); interrupted at v8.mid / v8.before_commit leaves
 *        schema 7 unchanged and the next open completes; downgrade below 8 refused (irreversible), restore of the backup works
 * Markers: "EVIDENCE ..." lines for the record. */
#define main m0006_main_unused
#include "test_storage_m0006.c"
#undef main

/* released step identities (sha256 over the concatenated up statements, bb_stg_migrate.c step_sum) at ae1ebf1, derived
 * independently from the ae1ebf1 migration headers (macros expanded) and equal to the checksums the engine records */
static const char *const RELEASED_STEP_SUMS[] = {
    "637478cb05713c3cc88e3e15f13342429d14ad0f2da27ae610b6c02ae74056be",
    "d0987fc0d6f0b78e6aab17802be2c53f4ee0351e14d8c1bf284a05f73e04f308",
    "b1a9419ce691e6a4eae5d9a1cec32aed8699583404b80014a0664ab236ab0ce7",
    "792fa91cd426e174d850feaa1149e4d13e8cab0a738dc9fa240372e2262b945f",
    "8e3ff48a0bb5bb3e7ee3b0962edb7d3ad2b9232af9715547499333da82027a7e",
    "b3fc5c6037c88f58491e08eeaac4159cb976625ccca9abf11ab754c34e793038",
    "1bfab8133498f9ea199a1b9791439eef9c4f1f55ca6a5d290fcb4b6f030ab767",
};
/* step 8 identity (this change); any edit of M0008_UP must change this pin consciously */
/* PH03-W02-I01: this suite is the schema-8 evidence and stays pinned to step 8 (as m0006/m0007 are pinned to theirs);
 * step 9 (m0009 revision provenance) and the upgrade 8 -> 9 are covered by test_storage_revision */
#define M8 8
#define M0008_SUM "c23fa21bc26322697e853f7685995bc32ae6b07ee5055729365f79e5c0952bca"

static const char *IDENT8_SQL =
    "SELECT group_concat(op_id||'|'||seq||'|'||workspace_id||'|'||COALESCE(brand_id,'-')||'|'||idempotency_key||'|'||payload||'|'||entity||'|'||"
    "entity_id||'|'||entity_rev||'|'||kind||'|'||COALESCE(op_kind,'-')||'|'||COALESCE(sha256,'-')||'|'||COALESCE(base_rev,'-')||'|'||"
    "COALESCE(base_sha256,'-')||'|'||state||'|'||effect||'|'||COALESCE(resolution,'-')||'|'||COALESCE(last_error,'-')||'|'||created_ms, ';')"
    " FROM (SELECT * FROM pending_operation WHERE ?1 IS NOT NULL ORDER BY seq)";
static const char *EVID8_SQL =   /* the rest of the evidence a migration must not touch */
    "SELECT COALESCE((SELECT group_concat(id||'|'||op_id||'|'||COALESCE(resolution,'-')||'|'||COALESCE(reason,'-'), ';') FROM conflict),'-')||'#'||"
    "COALESCE((SELECT group_concat(approval_id||'|'||COALESCE(entity_rev,'-')||'|'||COALESCE(entity_sha256,'-'), ';') FROM approval_binding),'-')||'#'||"
    "COALESCE((SELECT group_concat(content_id||'|'||rev||'|'||snapshot_sha256, ';') FROM content_revision_meta),'-') WHERE ?1 IS NOT NULL";

static void rawq(bbf_store *s, const char *fmt, const char *op, int want) {
    char sql[400];
    int rc;
    snprintf(sql, sizeof sql, fmt, op);
    rc = stg_sql_exec(s, sql) & 0xff;
    if (rc != want) printf("  raw rc=%d want %d: %s\n", rc, want, sql);
    CHECK(rc == want);
}

/* a linked workspace with a synced plan and one later op claimed and lost in flight: unknown / uncertain.
 * Returns the open store (caller closes); rev/sha of the unknown op in r2. */
static bbf_store *unknown_op(stg_env *v, const char *name, char ws[37], bbf_scope *s1, char cid[37], char op[37], bb_rev_ref *r2) {
    bbf_error e;
    char b1[37], got[37], *body;
    bbf_store *s;
    bb_rev_ref r1;
    int64_t seq = 0;
    if (bbf_store_create_workspace(&v->cfg, name, ws, &e)) return NULL;
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "A", "fa", b1, &e)) { bbf_store_close(s); return NULL; }
    stg_scope(s, b1, s1);
    CHECK(bb_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(bb_store_set_authority(s, "admin", 1, ACC, 0, &e) == BBF_OK);   /* R01 B-2: link alone = unknown until /me; the composition root's role */
    CHECK(bb_entity_create(s, s1, "plan", NULL, "{\"title\":\"p\",\"status\":\"draft\",\"items\":[]}", cid, &r1, NULL, &e) == BBF_OK);
    drain(s, s1, &seq);
    CHECK(bb_entity_update(s, s1, "plan", cid, 1, r1.sha256, "{\"title\":\"q\",\"status\":\"draft\",\"items\":[]}", r2, op, &e) == BBF_OK);
    body = claim(s, s1, 1, got);
    bbf_free(body);
    CHECK(!strcmp(got, op));
    CHECK(bbf_outbox_fail(s, s1, op, BBF_OUTBOX_UNKNOWN, "lost response", 0, &e) == BBF_OK);
    if (bbf_store_schema_version(s) >= 6) CHECK(qs(s, "SELECT state||'/'||effect FROM pending_operation WHERE op_id=?1", op, "unknown/uncertain"));
    else CHECK(qs(s, "SELECT state FROM pending_operation WHERE op_id=?1", op, "unknown"));
    return s;
}

/* ================================================================ F1: refusal (P-04 / P-04b and detours) */
static void test_f1_refusal(stg_env *v) {
    bbf_error e;
    char ws[37], cid[37], op[37], *id0, *id1;
    bbf_scope s1;
    bb_rev_ref r2;
    bbf_store *s = unknown_op(v, "f1 refusal", ws, &s1, cid, op, &r2);
    if (!s) { CHECK(0); return; }
    CHECK(bbf_store_schema_version(s) == 8);
    CHECK(qi(s, "SELECT count(*) FROM sqlite_master WHERE type='trigger' AND name='pending_operation_unknown_exit' AND ?1=?1", "x") == 1);
    id0 = q1(s, IDENT8_SQL, "x");
    /* P-04: the one-statement inadmissible edge */
    rawq(s, "UPDATE pending_operation SET state='failed' WHERE op_id='%s'", op, SQLITE_CONSTRAINT);
    /* P-04b: nothing was derived (the statement was refused before any AFTER trigger) */
    CHECK(qs(s, "SELECT state||'/'||effect||'/'||COALESCE(resolution,'-') FROM pending_operation WHERE op_id=?1", op, "unknown/uncertain/-"));
    /* the same edge combined with any evidence or label in one statement */
    rawq(s, "UPDATE pending_operation SET state='failed', effect='no_effect' WHERE op_id='%s'", op, SQLITE_CONSTRAINT);
    rawq(s, "UPDATE pending_operation SET state='failed', resolution='take_remote' WHERE op_id='%s'", op, SQLITE_CONSTRAINT);
    rawq(s, "UPDATE pending_operation SET state='failed', resolution='obsolete' WHERE op_id='%s'", op, SQLITE_CONSTRAINT);
    rawq(s, "UPDATE pending_operation SET state='failed', resolution='same_effect' WHERE op_id='%s'", op, SQLITE_CONSTRAINT);
    rawq(s, "UPDATE pending_operation SET state='failed', effect='applied' WHERE op_id='%s'", op, SQLITE_CONSTRAINT);
    /* detours that would reach failed/no_effect through a later admissible-looking edge (in_flight -> failed) */
    rawq(s, "UPDATE pending_operation SET state='in_flight' WHERE op_id='%s'", op, SQLITE_CONSTRAINT);
    rawq(s, "UPDATE pending_operation SET state='retry_wait' WHERE op_id='%s'", op, SQLITE_CONSTRAINT);
    rawq(s, "UPDATE pending_operation SET state='blocked' WHERE op_id='%s'", op, SQLITE_CONSTRAINT);
    /* a multi-row statement is refused as a whole */
    rawq(s, "UPDATE pending_operation SET state='failed' WHERE state='unknown' OR op_id='%s'", op, SQLITE_CONSTRAINT);
    /* the public API keeps refusing too (unchanged: fail needs in_flight) */
    CHECK(bbf_outbox_fail(s, &s1, op, BBF_OUTBOX_FAILED, "x", 0, &e) == BBF_E_STATE);
    /* state, uncertain effect and identity are untouched by every refusal */
    id1 = q1(s, IDENT8_SQL, "x");
    CHECK(id0 && id1 && !strcmp(id0, id1));
    CHECK(qs(s, "SELECT state||'/'||effect FROM pending_operation WHERE op_id=?1", op, "unknown/uncertain"));
    /* identity of an unknown op stays immutable (accepted m0005/m0006 rules, re-checked on schema 8) */
    rawq(s, "UPDATE pending_operation SET payload='{}' WHERE op_id='%s'", op, SQLITE_CONSTRAINT);
    rawq(s, "UPDATE pending_operation SET sha256=NULL WHERE op_id='%s'", op, SQLITE_CONSTRAINT);
    rawq(s, "UPDATE pending_operation SET effect='unsent' WHERE op_id='%s'", op, SQLITE_CONSTRAINT);
    /* staying unknown (reconcile bookkeeping) is still allowed */
    rawq(s, "UPDATE pending_operation SET state='unknown', reconcile_state='in_progress' WHERE op_id='%s'", op, SQLITE_OK);
    CHECK(qs(s, "SELECT state||'/'||effect FROM pending_operation WHERE op_id=?1", op, "unknown/uncertain"));
    printf("EVIDENCE m0008 F1: unknown/uncertain op: unknown->failed refused (P-04), no no_effect derived (P-04b), detours refused, identity byte-equal\n");
    bbf_free(id0); bbf_free(id1);
    bbf_store_close(s);
}

/* ================================================================ C: legitimate controls on schema 8 */
static char *reconcile_body(const char *op, const char *key, const char *state, const char *evidence, int64_t arev, const char *asha,
                            int64_t sseq, const char *head) {
    char b[1600], ar[24], ss[24], as[80];
    if (arev) snprintf(ar, sizeof ar, "%lld", (long long)arev); else bbf_strlcpy(ar, "null", sizeof ar);
    if (sseq) snprintf(ss, sizeof ss, "%lld", (long long)sseq); else bbf_strlcpy(ss, "null", sizeof ss);
    if (asha) snprintf(as, sizeof as, "\"%s\"", asha); else bbf_strlcpy(as, "null", sizeof as);
    snprintf(b, sizeof b, "{\"idempotency_key\":\"%s\",\"op_id\":\"%s\",\"state\":\"%s\",\"evidence\":\"%s\",\"acked_rev\":%s,\"acked_sha256\":%s,"
                          "\"server_seq\":%s,\"server_head\":%s,\"same_effect\":null}", key, op, state, evidence, ar, as, ss, head ? head : "null");
    return bbf_strdup(b);
}
static char *op_key(bbf_store *s, const char *op) { return q1(s, "SELECT idempotency_key FROM pending_operation WHERE op_id=?1", op); }

static void test_controls(stg_env *v) {
    bbf_error e;
    char ws[37], cid[37], op[37], st[16], *key, *body, *id0, *id1;
    bbf_scope s1;
    bb_rev_ref r2;
    bbf_store *s;
    /* C-01 reconcile applied with the exact revision and digest -> succeeded / applied */
    s = unknown_op(v, "c01 applied", ws, &s1, cid, op, &r2);
    if (!s) { CHECK(0); return; }
    key = op_key(s, op);
    id0 = q1(s, "SELECT idempotency_key||payload||sha256||entity_rev||seq FROM pending_operation WHERE op_id=?1", op);
    body = reconcile_body(op, key, "applied", "revision_history", 2, r2.sha256, 11, NULL);
    CHECK(bb_sync_reconcile_result(s, &s1, op, body, st, &e) == BBF_OK && !strcmp(st, "succeeded"));
    CHECK(qs(s, "SELECT state||'/'||effect||'/'||acked_rev||'/'||(acked_sha256=sha256) FROM pending_operation WHERE op_id=?1", op, "succeeded/applied/2/1"));
    id1 = q1(s, "SELECT idempotency_key||payload||sha256||entity_rev||seq FROM pending_operation WHERE op_id=?1", op);
    CHECK(id0 && id1 && !strcmp(id0, id1));
    bbf_free(body); bbf_free(key); bbf_free(id0); bbf_free(id1);
    bbf_store_close(s);
    /* C-02 an "applied" with the wrong digest is never an ACK: indeterminate -> conflict (never resent, never failed) */
    s = unknown_op(v, "c02 applied wrong digest", ws, &s1, cid, op, &r2);
    if (!s) { CHECK(0); return; }
    key = op_key(s, op);
    body = reconcile_body(op, key, "applied", "revision_history", 2, "0000000000000000000000000000000000000000000000000000000000000000", 11, NULL);
    CHECK(bb_sync_reconcile_result(s, &s1, op, body, st, &e) == BBF_OK && !strcmp(st, "conflict"));
    CHECK(qs(s, "SELECT state FROM pending_operation WHERE op_id=?1", op, "conflict"));
    bbf_free(body); bbf_free(key);
    bbf_store_close(s);
    /* C-03 not_applied with revision evidence -> pending / no_effect (the only proven way back) */
    s = unknown_op(v, "c03 not applied", ws, &s1, cid, op, &r2);
    if (!s) { CHECK(0); return; }
    key = op_key(s, op);
    body = reconcile_body(op, key, "not_applied", "revision_history", 0, NULL, 0, NULL);
    CHECK(bb_sync_reconcile_result(s, &s1, op, body, st, &e) == BBF_OK && !strcmp(st, "pending"));
    CHECK(qs(s, "SELECT state||'/'||effect||'/'||reconcile_state FROM pending_operation WHERE op_id=?1", op, "pending/no_effect/not_applied"));
    bbf_free(body); bbf_free(key);
    bbf_store_close(s);
    /* C-04 not_applied WITHOUT revision evidence is never "not applied": indeterminate -> conflict, never pending */
    s = unknown_op(v, "c04 not applied no evidence", ws, &s1, cid, op, &r2);
    if (!s) { CHECK(0); return; }
    key = op_key(s, op);
    body = reconcile_body(op, key, "not_applied", "none", 0, NULL, 0, NULL);
    CHECK(bb_sync_reconcile_result(s, &s1, op, body, st, &e) == BBF_OK && !strcmp(st, "conflict"));
    CHECK(qs(s, "SELECT state FROM pending_operation WHERE op_id=?1", op, "conflict"));
    bbf_free(body); bbf_free(key);
    bbf_store_close(s);
    /* C-05 in_progress and a malformed answer keep it unknown / uncertain */
    s = unknown_op(v, "c05 in progress", ws, &s1, cid, op, &r2);
    if (!s) { CHECK(0); return; }
    key = op_key(s, op);
    body = reconcile_body(op, key, "in_progress", "none", 0, NULL, 0, NULL);
    CHECK(bb_sync_reconcile_result(s, &s1, op, body, st, &e) == BBF_OK && !strcmp(st, "unknown"));
    CHECK(qs(s, "SELECT state||'/'||effect FROM pending_operation WHERE op_id=?1", op, "unknown/uncertain"));
    bbf_free(body); bbf_free(key);
    /* malformed answer: no decision */
    CHECK(bb_sync_reconcile_result(s, &s1, op, "{}", st, &e) == BBF_OK && !strcmp(st, "unknown"));
    CHECK(qs(s, "SELECT state||'/'||effect FROM pending_operation WHERE op_id=?1", op, "unknown/uncertain"));
    bbf_store_close(s);
    /* C-06 superseded with same_effect -> conflict resolved same_effect -> failed (conflict -> failed, an admissible edge) */
    s = unknown_op(v, "c06 same effect", ws, &s1, cid, op, &r2);
    if (!s) { CHECK(0); return; }
    {
        char b[1600], *k2 = op_key(s, op);
        snprintf(b, sizeof b, "{\"idempotency_key\":\"%s\",\"op_id\":\"%s\",\"state\":\"superseded\",\"evidence\":\"revision_history\",\"acked_rev\":null,"
                              "\"acked_sha256\":null,\"server_seq\":null,\"server_head\":{\"rev\":2,\"sha256\":\"%s\",\"deleted\":false},\"same_effect\":true}",
                 k2, op, r2.sha256);
        CHECK(bb_sync_reconcile_result(s, &s1, op, b, st, &e) == BBF_OK && !strcmp(st, "failed"));
        CHECK(qs(s, "SELECT state||'/'||resolution FROM pending_operation WHERE op_id=?1", op, "failed/same_effect"));
        bbf_free(k2);
    }
    bbf_store_close(s);
    /* C-07 exact ACK after unknown -> succeeded; a wrong digest or revision is refused (guard unchanged) */
    s = unknown_op(v, "c07 exact ack", ws, &s1, cid, op, &r2);
    if (!s) { CHECK(0); return; }
    CHECK(bb_outbox_ack_exact(s, &s1, op, 2, "1111111111111111111111111111111111111111111111111111111111111111", 21, &e) == BBF_E_CONFLICT);
    CHECK(bb_outbox_ack_exact(s, &s1, op, 3, r2.sha256, 21, &e) == BBF_E_CONFLICT);
    CHECK(qs(s, "SELECT state||'/'||effect FROM pending_operation WHERE op_id=?1", op, "unknown/uncertain"));
    rawq(s, "UPDATE pending_operation SET state='succeeded' WHERE op_id='%s'", op, SQLITE_CONSTRAINT);   /* exact_ack trigger */
    CHECK(bb_outbox_ack_exact(s, &s1, op, 2, r2.sha256, 21, &e) == BBF_OK);
    CHECK(qs(s, "SELECT state||'/'||effect FROM pending_operation WHERE op_id=?1", op, "succeeded/applied"));
    bbf_store_close(s);
    printf("EVIDENCE m0008 C: reconcile applied/not_applied/indeterminate/in_progress/malformed/same_effect and exact ACK unchanged on schema 8\n");
}

/* legacy (Phase 02) outbox on a local workspace: reconcile both ways; fail(FAILED) from in_flight still no_effect */
static void test_legacy_and_rejected(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], cid[37], op1[37], op2[37], op3[37];
    bbf_store *s;
    bbf_scope sa;
    bbf_outbox_op o;
    int64_t rev = 0;
    CHECK(bbf_store_create_workspace(&v->cfg, "legacy", ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "A", "fa", b1, &e)) { CHECK(0); bbf_store_close(s); return; }
    stg_scope(s, b1, &sa);
    CHECK(bbf_content_create(s, &sa, "item", cid, &rev, &e) == BBF_OK);
    CHECK(bbf_outbox_enqueue(s, &sa, "content_item", cid, 1, "legacy.a", "{\"a\":1}", op1, &e) == BBF_OK);
    CHECK(bbf_outbox_enqueue(s, &sa, "legacy_b", cid, 1, "legacy.b", "{\"b\":1}", op2, &e) == BBF_OK);
    CHECK(bbf_outbox_enqueue(s, &sa, "legacy_c", cid, 1, "legacy.c", "{\"c\":1}", op3, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(o, bbf_outbox_op, 1);
    /* op1: unknown -> raw failed refused for a legacy op too; reconcile(applied) -> succeeded */
    CHECK(bbf_outbox_claim(s, &sa, 0, &o, &e) == BBF_OK && !strcmp(o.op_id, op1));
    CHECK(bbf_outbox_fail(s, &sa, op1, BBF_OUTBOX_UNKNOWN, "lost", 0, &e) == BBF_OK);
    rawq(s, "UPDATE pending_operation SET state='failed' WHERE op_id='%s'", op1, SQLITE_CONSTRAINT);
    CHECK(qs(s, "SELECT state||'/'||effect FROM pending_operation WHERE op_id=?1", op1, "unknown/uncertain"));
    CHECK(bbf_outbox_reconcile(s, &sa, op1, 1, "remote-1", &e) == BBF_OK);
    CHECK(qs(s, "SELECT state||'/'||effect FROM pending_operation WHERE op_id=?1", op1, "succeeded/applied"));
    /* op2: unknown -> reconcile(not applied) -> pending */
    CHECK(bbf_outbox_claim(s, &sa, 0, &o, &e) == BBF_OK && !strcmp(o.op_id, op2));
    CHECK(bbf_outbox_fail(s, &sa, op2, BBF_OUTBOX_UNKNOWN, "lost", 0, &e) == BBF_OK);
    CHECK(bbf_outbox_reconcile(s, &sa, op2, 0, NULL, &e) == BBF_OK);
    CHECK(qs(s, "SELECT state FROM pending_operation WHERE op_id=?1", op2, "pending"));
    /* op2 again: in_flight -> failed (rejected) is admissible and still derives no_effect (m0006 unchanged) */
    CHECK(bbf_outbox_claim(s, &sa, 0, &o, &e) == BBF_OK && !strcmp(o.op_id, op2));
    CHECK(bbf_outbox_fail(s, &sa, op2, BBF_OUTBOX_FAILED, "rejected", 0, &e) == BBF_OK);
    CHECK(qs(s, "SELECT state||'/'||effect FROM pending_operation WHERE op_id=?1", op2, "failed/no_effect"));
    /* op3: unknown -> conflict through the legacy API (admissible) */
    CHECK(bbf_outbox_claim(s, &sa, 0, &o, &e) == BBF_OK && !strcmp(o.op_id, op3));
    CHECK(bbf_outbox_fail(s, &sa, op3, BBF_OUTBOX_UNKNOWN, "lost", 0, &e) == BBF_OK);
    {
        char cf[37];
        CHECK(bbf_outbox_conflict(s, &sa, op3, 2, "diverged", cf, &e) == BBF_OK && cf[0]);
        CHECK(qs(s, "SELECT state FROM pending_operation WHERE op_id=?1", op3, "conflict"));
    }
    bbf_store_close(s);
    printf("EVIDENCE m0008 legacy: unknown->failed refused for legacy ops; reconcile applied/not applied, conflict, rejected unchanged\n");
}

/* obsoleted_by_resolution on schema 8: unchanged (pending|blocked -> failed, proven); uncertain later op still blocks */
static void test_obsolete_unchanged(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], cid[37], op1[37], op2[37], got[37], cf[37], nop[37], *body;
    bbf_store *s;
    bbf_scope s1;
    bb_rev_ref r1, r2, r3, rr;
    int64_t seq = 0;
    CHECK(bbf_store_create_workspace(&v->cfg, "obsolete 8", ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "A", "fa", b1, &e)) { CHECK(0); bbf_store_close(s); return; }
    stg_scope(s, b1, &s1);
    CHECK(bb_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(bb_store_set_authority(s, "admin", 1, ACC, 0, &e) == BBF_OK);   /* R01 B-2: link alone = unknown until /me; the composition root's role */
    CHECK(bb_entity_create(s, &s1, "plan", NULL, "{\"title\":\"p\",\"status\":\"draft\",\"items\":[]}", cid, &r1, NULL, &e) == BBF_OK);
    drain(s, &s1, &seq);
    CHECK(bb_entity_update(s, &s1, "plan", cid, 1, r1.sha256, "{\"title\":\"p2\",\"status\":\"draft\",\"items\":[]}", &r2, op1, &e) == BBF_OK);
    CHECK(bb_entity_update(s, &s1, "plan", cid, 2, r2.sha256, "{\"title\":\"p3\",\"status\":\"draft\",\"items\":[]}", &r3, op2, &e) == BBF_OK);
    body = claim(s, &s1, 10, got);
    bbf_free(body);
    CHECK(!strcmp(got, op1));
    conflict_on(s, &s1, op1, "plan", cid, 2, "{\"title\":\"theirs\",\"status\":\"draft\",\"items\":[]}");
    first_conflict(s, &s1, cf);
    CHECK(stg_sql_exec(s, "UPDATE pending_operation SET state='in_flight' WHERE state='pending' AND entity='plan'") == SQLITE_OK);
    CHECK(bb_conflict_resolve(s, &s1, cf, "keep_local", NULL, &rr, nop, &e) == BBF_E_STATE && stg_contains(e.message, "reconcile"));
    {
        char res[300], st[16];
        snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"blocked\",\"reason\":\"earlier_op_unresolved\",\"blocked_by\":\"%s\"}", op2, op1);
        CHECK(bb_sync_push_result(s, &s1, op2, res, bbf_unix_ms(), 0, st, &e) == BBF_OK && !strcmp(st, "blocked"));
    }
    CHECK(bb_conflict_resolve(s, &s1, cf, "keep_local", NULL, &rr, nop, &e) == BBF_OK && nop[0]);
    CHECK(qs(s, "SELECT state||'/'||resolution||'/'||last_error||'/'||effect FROM pending_operation WHERE op_id=?1", op2,
             "failed/obsolete/" BB_STG_OBSOLETE_REASON "/no_effect"));
    CHECK(qs(s, "SELECT state||'/'||resolution FROM pending_operation WHERE op_id=?1", op1, "failed/keep_local"));
    rawq(s, "UPDATE pending_operation SET state='pending' WHERE op_id='%s'", op2, SQLITE_CONSTRAINT);
    bbf_store_close(s);
    printf("EVIDENCE m0008 obsolete: obsoleted_by_resolution and conflict -> failed unchanged on schema 8\n");
}

/* ================================================================ U: upgrades */
static int steps_pinned(bbf_store *s, int upto) {
    int i, ok = 1;
    for (i = 1; i <= upto && i <= 7; i++) {
        char sql[96], *sum;
        snprintf(sql, sizeof sql, "SELECT checksum FROM schema_migration WHERE version=%d AND ?1=?1", i);
        sum = q1(s, sql, "x");
        if (!sum || strcmp(sum, RELEASED_STEP_SUMS[i - 1])) { printf("  step %d checksum %s\n", i, sum ? sum : "(null)"); ok = 0; }
        bbf_free(sum);
    }
    return ok;
}
typedef struct bk_find { char name[300]; const char *prefix; } bk_find;
static void bk_cb(const char *name, int is_dir, void *u) {
    bk_find *f = (bk_find *)u;
    if (!is_dir && !strncmp(name, f->prefix, strlen(f->prefix))) bbf_strlcpy(f->name, name, sizeof f->name);
}
static int find_bk(stg_env *v, const char *ws, const char *prefix, char *out, size_t cap) {
    char d[BB_STG_PATH_MAX];
    bk_find f;
    memset(&f, 0, sizeof f);
    f.prefix = prefix;
    bb_stg_join(d, sizeof d, v->backups, ws);
    bb_stg_list_dir(d, bk_cb, &f);
    return f.name[0] && bb_stg_join(out, cap, d, f.name) == BBF_OK;
}
static long long raw_int_at(const char *db, const char *sql) {
    sqlite3 *h = NULL;
    sqlite3_stmt *st = NULL;
    long long v = -1;
    if (sqlite3_open_v2(db, &h, SQLITE_OPEN_READONLY, NULL) == SQLITE_OK && sqlite3_prepare_v2(h, sql, -1, &st, NULL) == SQLITE_OK
        && sqlite3_step(st) == SQLITE_ROW) v = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    sqlite3_close(h);
    return v;
}

/* a populated workspace pinned at schema `at`: an unknown/uncertain op, a conflict, an approval, legacy rows */
static int populate_at(stg_env *v, int at, const char *name, char ws[37], char op[37]) {
    bbf_error e;
    char cid[37], ccid[37], appr[37], lop[37];
    bbf_scope s1;
    bb_rev_ref r2;
    bbf_store *s;
    int64_t rev = 0;
    bb_stg_test_set_target_schema(at);
    s = unknown_op(v, name, ws, &s1, cid, op, &r2);
    if (!s) { bb_stg_test_set_target_schema(M8); return 0; }
    CHECK(bbf_store_schema_version(s) == at);
    CHECK(bbf_content_create(s, &s1, "approved item", ccid, &rev, &e) == BBF_OK);
    bb_stg_test_linked_approval_primitives(s, 1);   /* R01 B-3: an approval a pre-R01 build wrote on this linked store */
    CHECK(bbf_approval_grant(s, &s1, ccid, rev, "owner", appr, &e) == BBF_OK);
    bb_stg_test_linked_approval_primitives(s, 0);
    CHECK(bbf_outbox_enqueue(s, &s1, "legacy_thing", ccid, 1, "legacy.op", "{\"x\":1}", lop, &e) == BBF_OK);
    bbf_store_close(s);
    bb_stg_test_set_target_schema(M8);
    return 1;
}

static void test_upgrade_from(stg_env *v, int from) {
    bbf_error e;
    char ws[37], op[37], nm[40], bk[BB_STG_PATH_MAX], pre[48], *id0, *ev0, rep[64];
    bbf_store *s;
    snprintf(nm, sizeof nm, "upgrade %d to 8", from);
    if (!populate_at(v, from, nm, ws, op)) { CHECK(0); return; }
    bb_stg_test_set_target_schema(from);
    s = bbf_store_open(&v->cfg, ws, &e);
    bb_stg_test_set_target_schema(M8);
    if (!s) { CHECK(0); return; }
    CHECK(bbf_store_schema_version(s) == from);
    id0 = from >= 6 ? q1(s, IDENT8_SQL, "x") : NULL;
    ev0 = from >= 6 ? q1(s, EVID8_SQL, "x") : NULL;
    CHECK(steps_pinned(s, from));
    bbf_store_close(s);

    s = bbf_store_open(&v->cfg, ws, &e);   /* latest */
    CHECK(s && bbf_store_schema_version(s) == 8);
    if (!s) { bbf_free(id0); bbf_free(ev0); return; }
    snprintf(rep, sizeof rep, "pre-migration backup written (v%d -> v8)", from);
    CHECK(stg_contains(bbf_store_open_report(s), rep));
    CHECK(stg_contains(bbf_store_open_report(s), "migrated schema 7 -> 8 (0008_unknown_exit)"));
    {
        char *id1 = q1(s, IDENT8_SQL, "x"), *ev1 = q1(s, EVID8_SQL, "x");
        if (from >= 6) {   /* 6 -> 7 -> 8 and 7 -> 8 rewrite no row of this workspace (no interim obsolete rows here) */
            CHECK(id0 && id1 && !strcmp(id0, id1));
            CHECK(ev0 && ev1 && !strcmp(ev0, ev1));
        }
        CHECK(id1 && qs(s, "SELECT state||'/'||effect FROM pending_operation WHERE op_id=?1", op, "unknown/uncertain"));
        bbf_free(id1); bbf_free(ev1);
    }
    CHECK(steps_pinned(s, 7));
    CHECK(qs(s, "SELECT checksum||'|'||name||'|'||reversible FROM schema_migration WHERE version=8 AND ?1=?1", "x", M0008_SUM "|0008_unknown_exit|0"));
    CHECK(stg_sql_int(s, "PRAGMA user_version") == 8 && stg_sql_int(s, "PRAGMA foreign_keys") == 1);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM pragma_foreign_key_check") == 0);
    {
        char ic[32];
        CHECK(bbf_store_integrity(s, ic, sizeof ic) == BBF_OK);
    }
    /* the QA02-F1 edge is now refused on the upgraded store; the uncertain op is untouched */
    rawq(s, "UPDATE pending_operation SET state='failed' WHERE op_id='%s'", op, SQLITE_CONSTRAINT);
    CHECK(qs(s, "SELECT state||'/'||effect FROM pending_operation WHERE op_id=?1", op, "unknown/uncertain"));
    bbf_store_close(s);
    /* the pre-migration backup is a sound snapshot of the older schema with the same rows */
    snprintf(pre, sizeof pre, "pre-migration-v%d-to-v8-", from);
    CHECK(find_bk(v, ws, pre, bk, sizeof bk));
    CHECK(raw_int_at(bk, "PRAGMA user_version") == from);
    CHECK(raw_int_at(bk, "SELECT count(*) FROM sqlite_schema WHERE name='pending_operation_unknown_exit'") == 0);
    CHECK(raw_int_at(bk, "SELECT count(*) FROM pending_operation WHERE state='unknown'") == 1);
    printf("EVIDENCE m0008 upgrade %d -> 8: backup v%d sound, steps 1..7 checksums = released, step 8 = %s, identity/evidence kept\n", from, from, M0008_SUM);
    bbf_free(id0); bbf_free(ev0);
}

/* ================================================================ R: rollback, interruption, downgrade, restore */
static void test_step_rollback(stg_env *v) {
    bbf_error e;
    char ws[37], op[37], *id0, *id1;
    bbf_store *s;
    if (!populate_at(v, 7, "rollback 8", ws, op)) { CHECK(0); return; }
    bb_stg_test_set_target_schema(7);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { bb_stg_test_set_target_schema(M8); CHECK(0); return; }
    /* test-only obstruction inside the isolated test database: an object with the step's trigger name makes the step's
     * CREATE TRIGGER fail after the transaction began */
    CHECK(stg_sql_exec(s, "CREATE TRIGGER pending_operation_unknown_exit AFTER UPDATE OF attempts ON pending_operation BEGIN SELECT 1; END") == SQLITE_OK);
    id0 = q1(s, IDENT8_SQL, "x");
    bbf_store_close(s);
    bb_stg_test_set_target_schema(M8);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s == NULL);   /* the step failed: the open fails closed */
    bbf_store_close(s);
    bb_stg_test_set_target_schema(7);
    s = bbf_store_open(&v->cfg, ws, &e);
    bb_stg_test_set_target_schema(M8);
    CHECK(s && bbf_store_schema_version(s) == 7);
    if (s) {
        CHECK(stg_sql_int(s, "SELECT count(*) FROM schema_migration WHERE version=8") == 0);
        CHECK(stg_sql_int(s, "PRAGMA user_version") == 7);
        id1 = q1(s, IDENT8_SQL, "x");
        CHECK(id0 && id1 && !strcmp(id0, id1));
        bbf_free(id1);
        CHECK(stg_sql_exec(s, "DROP TRIGGER pending_operation_unknown_exit") == SQLITE_OK);   /* remove the test obstruction */
        bbf_store_close(s);
    }
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s && bbf_store_schema_version(s) == 8);
    bbf_store_close(s);
    bbf_free(id0);
    printf("EVIDENCE m0008 rollback: failing step left schema 7, no registry row, rows unchanged; retry completed\n");
}

static void test_interrupted8(stg_env *v, const char *point) {
    bbf_error e;
    char ws[37], op[37], p[BB_STG_PATH_MAX], *id0;
    bbf_store *s;
    if (!populate_at(v, 7, point, ws, op)) { CHECK(0); return; }
    bb_stg_test_set_target_schema(7);
    s = bbf_store_open(&v->cfg, ws, &e);
    id0 = s ? q1(s, IDENT8_SQL, "x") : NULL;
    bbf_store_close(s);
    bb_stg_test_set_target_schema(M8);
    bb_stg_join(p, sizeof p, v->root, "wsid.txt");
    stg_write_text(p, ws);
    CHECK_EQ_INT(stg_child(g_self, "open", v->root, point), 77);
    bb_stg_test_set_target_schema(7);
    s = bbf_store_open(&v->cfg, ws, &e);
    bb_stg_test_set_target_schema(M8);
    CHECK(s && bbf_store_schema_version(s) == 7);   /* nothing of step 8 committed */
    if (s) {
        char *now = q1(s, IDENT8_SQL, "x");
        CHECK(now && id0 && !strcmp(now, id0));
        CHECK(stg_sql_int(s, "SELECT count(*) FROM sqlite_master WHERE name='pending_operation_unknown_exit'") == 0);
        bbf_free(now);
        bbf_store_close(s);
    }
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s && bbf_store_schema_version(s) == 8);
    if (s) {
        char *now = q1(s, IDENT8_SQL, "x");
        CHECK(now && id0 && !strcmp(now, id0));
        rawq(s, "UPDATE pending_operation SET state='failed' WHERE op_id='%s'", op, SQLITE_CONSTRAINT);
        bbf_free(now);
    }
    bbf_store_close(s);
    bbf_free(id0);
    printf("EVIDENCE m0008 interrupted at %s: schema stayed 7, reopen completed\n", point);
}

static void test_downgrade_restore(stg_env *v) {
    bbf_error e;
    char ws[37], op[37], bk[BB_STG_PATH_MAX], *id0;
    bbf_store *s;
    if (!populate_at(v, 7, "restore 7", ws, op)) { CHECK(0); return; }
    bb_stg_test_set_target_schema(7);
    s = bbf_store_open(&v->cfg, ws, &e);
    id0 = s ? q1(s, IDENT8_SQL, "x") : NULL;
    bbf_store_close(s);
    bb_stg_test_set_target_schema(M8);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s && bbf_store_schema_version(s) == 8);
    bbf_store_close(s);
    CHECK(bbf_store_downgrade(&v->cfg, ws, 7, &e) == BBF_E_UNSUPPORTED);   /* irreversible: restore the backup instead */
    CHECK(find_bk(v, ws, "pre-migration-v7-to-v8-", bk, sizeof bk));
    CHECK(bbf_store_restore(&v->cfg, ws, bk, &e) == BBF_OK);
    bb_stg_test_set_target_schema(7);
    s = bbf_store_open(&v->cfg, ws, &e);
    bb_stg_test_set_target_schema(M8);
    CHECK(s && bbf_store_schema_version(s) == 7);
    if (s) {
        char *now = q1(s, IDENT8_SQL, "x");
        CHECK(now && id0 && !strcmp(now, id0));
        bbf_free(now);
        bbf_store_close(s);
    }
    bbf_free(id0);
    printf("EVIDENCE m0008 downgrade refused (irreversible); verified pre-migration backup restored to schema 7 with identical rows\n");
}

int main(int argc, char **argv) {
    stg_env v;
    g_self = stg_arg(argc, argv, 0) ? stg_arg(argc, argv, 0) : argv[0];
    bb_stg_test_set_target_schema(M8);
    if (argc == 3) return child(argc, argv);
    stg_env_init(&v, "m0008");
    test_f1_refusal(&v);
    test_controls(&v);
    test_legacy_and_rejected(&v);
    test_obsolete_unchanged(&v);
    test_upgrade_from(&v, 7);
    test_upgrade_from(&v, 6);
    test_upgrade_from(&v, 5);
    test_step_rollback(&v);
    test_interrupted8(&v, "storage.migrate.v8.mid");
    test_interrupted8(&v, "storage.migrate.v8.before_commit");
    test_downgrade_restore(&v);
    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_m0008");
}
