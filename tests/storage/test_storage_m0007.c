/* PH03-INT02 R3 — coordinated O-OD2 amendment, storage step m0007 (schema 7): obsoleted_by_resolution is
 * pending|blocked -> failed (contracts/v1/policy/state-machines.v1.json outbox_op, since_phase 3; owner P03-D-15).
 *
 * Reuses the accepted m0006 harness helpers by textual inclusion of test_storage_m0006.c (its main is renamed; that
 * suite itself stays pinned to schema 6 as the interim evidence). Covers (OD2_F1_DELTA.md §2):
 *   - uncertain later op -> resolution refused; raw-SQL obsolete/failed of an uncertain op -> constraint;
 *   - blocked: earlier_op_unresolved proves no_effect -> obsolete allowed, now state 'failed';
 *   - identity (op_id, seq, key, payload, revision) and evidence (effect, reason) unchanged; unblock refused; raw reopen
 *     refused; an obsolete op is final; pending|blocked -> failed refused unless proven obsolete;
 *   - m0006 -> m0007 upgrade converts existing interim rows (blocked/obsolete -> failed/obsolete) and keeps identity;
 *   - interrupted step (v7.mid, v7.before_commit) leaves schema 6 and the interim rows untouched; reopen completes;
 *   - schema 6 behaviour (interim) is unchanged when the store is pinned to 6. */
#define main m0006_main_unused
#include "test_storage_m0006.c"
#undef main

/* PH03-C03: schema 8 (m0008, QA02-F1) follows; this suite stays the schema-7 evidence, pinned like m0006 pins 6 */
#define M7 7

static const char *IDENT7_SQL =
    "SELECT group_concat(op_id||'|'||seq||'|'||idempotency_key||'|'||payload||'|'||entity_rev||'|'||COALESCE(sha256,'-')||'|'||effect||'|'||"
    "COALESCE(resolution,'-')||'|'||COALESCE(last_error,'-'), ';') FROM (SELECT * FROM pending_operation WHERE ?1 IS NOT NULL ORDER BY seq)";
static const char *STEPS6_SQL = "SELECT group_concat(version||':'||checksum, ',') FROM (SELECT * FROM schema_migration WHERE version<=6 ORDER BY version)"
                                " WHERE ?1 IS NOT NULL";

/* a linked plan with op1 conflicted and op2 (later) proven no-effect by "blocked: earlier_op_unresolved"; resolves
 * keep_local at the store's current schema. Returns 1 when set up. */
static int obsolete_scenario(stg_env *v, const char *name, char ws[37], char op2[37], char nop[37], int expect_resolve_ok) {
    bbf_error e;
    char b1[37], cid[37], op1[37], got[37], cf[37], *body;
    bbf_store *s;
    bbf_scope s1;
    bb_rev_ref r1, r2, r3, rr;
    int64_t seq = 0;
    if (bbf_store_create_workspace(&v->cfg, name, ws, &e)) return 0;
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "A", "fa", b1, &e)) return 0;
    stg_scope(s, b1, &s1);
    CHECK(bb_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(bb_store_set_authority(s, "admin", 1, ACC, 0, &e) == BBF_OK);   /* R01 B-2: link alone = unknown until /me; the composition root's role */
    CHECK(bb_entity_create(s, &s1, "plan", NULL, "{\"title\":\"p\",\"status\":\"draft\",\"items\":[]}", cid, &r1, NULL, &e) == BBF_OK);
    drain(s, &s1, &seq);
    CHECK(bb_entity_update(s, &s1, "plan", cid, 1, r1.sha256, "{\"title\":\"p2\",\"status\":\"draft\",\"items\":[]}", &r2, op1, &e) == BBF_OK);
    CHECK(bb_entity_update(s, &s1, "plan", cid, 2, r2.sha256, "{\"title\":\"p3\",\"status\":\"draft\",\"items\":[]}", &r3, op2, &e) == BBF_OK);
    body = claim(s, &s1, 10, got);
    CHECK(!strcmp(got, op1));
    bbf_free(body);
    conflict_on(s, &s1, op1, "plan", cid, 2, "{\"title\":\"theirs\",\"status\":\"draft\",\"items\":[]}");
    first_conflict(s, &s1, cf);
    /* the later op may have reached the server: the resolution is refused until it is proven */
    CHECK(stg_sql_exec(s, "UPDATE pending_operation SET state='in_flight' WHERE state='pending' AND entity='plan'") == SQLITE_OK);
    CHECK(qs(s, "SELECT effect FROM pending_operation WHERE op_id=?1", op2, "uncertain"));
    CHECK(bb_conflict_resolve(s, &s1, cf, "keep_local", NULL, &rr, nop, &e) == BBF_E_STATE && stg_contains(e.message, "reconcile"));
    {
        char res[300], st[16];
        snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"blocked\",\"reason\":\"earlier_op_unresolved\",\"blocked_by\":\"%s\"}", op2, op1);
        CHECK(bb_sync_push_result(s, &s1, op2, res, bbf_unix_ms(), 0, st, &e) == BBF_OK && !strcmp(st, "blocked"));
        CHECK(qs(s, "SELECT effect FROM pending_operation WHERE op_id=?1", op2, "no_effect"));
    }
    nop[0] = 0;
    if (expect_resolve_ok) CHECK(bb_conflict_resolve(s, &s1, cf, "keep_local", NULL, &rr, nop, &e) == BBF_OK && nop[0]);
    bbf_store_close(s);
    return 1;
}

static void raw_refused(bbf_store *s, const char *fmt, const char *op) {
    char sql[300];
    snprintf(sql, sizeof sql, fmt, op);
    CHECK((stg_sql_exec(s, sql) & 0xff) == SQLITE_CONSTRAINT);
}

/* ---- schema 7: the amendment itself */
static void test_m7_transition(stg_env *v) {
    bbf_error e;
    char ws[37], op2[37], nop[37], *ident, *sj;
    bbf_store *s;
    if (!obsolete_scenario(v, "m7 transition", ws, op2, nop, 1)) { CHECK(0); return; }
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    CHECK(bbf_store_schema_version(s) == 7);
    CHECK(qs(s, "SELECT state||'/'||resolution||'/'||last_error||'/'||effect FROM pending_operation WHERE op_id=?1", op2,
             "failed/obsolete/" BB_STG_OBSOLETE_REASON "/no_effect"));
    ident = q1(s, "SELECT idempotency_key||'|'||payload||'|'||sha256||'|'||entity_rev||'|'||seq FROM pending_operation WHERE op_id=?1", op2);
    /* final: no reopen, no un-obsoleting, no re-labelling, unblock refused */
    {
        bbf_scope s1;
        char *b = stg_sql_text(s, "SELECT brand_id FROM pending_operation WHERE entity='plan' LIMIT 1");
        stg_scope(s, b, &s1);
        CHECK(bb_outbox_unblock(s, &s1, op2, &e) == BBF_E_STATE);
        bbf_free(b);
    }
    raw_refused(s, "UPDATE pending_operation SET state='pending' WHERE op_id='%s'", op2);
    raw_refused(s, "UPDATE pending_operation SET state='blocked' WHERE op_id='%s'", op2);
    raw_refused(s, "UPDATE pending_operation SET resolution=NULL WHERE op_id='%s'", op2);
    {
        char *now = q1(s, "SELECT idempotency_key||'|'||payload||'|'||sha256||'|'||entity_rev||'|'||seq FROM pending_operation WHERE op_id=?1", op2);
        CHECK(now && ident && !strcmp(now, ident));
        bbf_free(now);
    }
    /* the obsolete op no longer counts as pending work; the replacement op is claimable (nothing earlier blocks it) */
    sj = bbf_sync_state_json(s, &e);
    CHECK(sj && stg_contains(sj, "\"failed\":2"));   /* the conflicted op (resolved_by_new_revision) + the obsolete op */
    CHECK(sj && !stg_contains(sj, "\"blocked\""));
    bbf_free(sj);
    CHECK(qs(s, "SELECT state FROM pending_operation WHERE op_id=?1", nop, "pending"));
    bbf_free(ident);
    bbf_store_close(s);
}

/* ---- schema 7: the database refuses every invalid way into failed/obsolete */
static void test_m7_refusals(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], cid[37], opA[37], opB[37];
    bbf_store *s;
    bbf_scope s1;
    bb_rev_ref r1, r2;
    int64_t seq = 0;
    char *body, got[37];
    CHECK(bbf_store_create_workspace(&v->cfg, "m7 refusals", ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "A", "fa", b1, &e)) { CHECK(0); return; }
    stg_scope(s, b1, &s1);
    CHECK(bb_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(bb_store_set_authority(s, "admin", 1, ACC, 0, &e) == BBF_OK);   /* R01 B-2: link alone = unknown until /me; the composition root's role */
    CHECK(bb_entity_create(s, &s1, "plan", NULL, "{\"title\":\"p\",\"status\":\"draft\",\"items\":[]}", cid, &r1, NULL, &e) == BBF_OK);
    drain(s, &s1, &seq);
    CHECK(bb_entity_update(s, &s1, "plan", cid, 1, r1.sha256, "{\"title\":\"q\",\"status\":\"draft\",\"items\":[]}", &r2, opA, &e) == BBF_OK);
    /* opA in flight -> unknown: uncertain effect */
    body = claim(s, &s1, 1, got);
    bbf_free(body);
    CHECK(!strcmp(got, opA));
    CHECK(bbf_outbox_fail(s, &s1, opA, BBF_OUTBOX_UNKNOWN, "lost response", 0, &e) == BBF_OK);
    CHECK(qs(s, "SELECT state||'/'||effect FROM pending_operation WHERE op_id=?1", opA, "unknown/uncertain"));
    /* an uncertain op is never made obsolete, failed or no-effect without proof */
    raw_refused(s, "UPDATE pending_operation SET state='failed', resolution='obsolete' WHERE op_id='%s'", opA);
    raw_refused(s, "UPDATE pending_operation SET state='blocked', resolution='obsolete' WHERE op_id='%s'", opA);
    raw_refused(s, "UPDATE pending_operation SET resolution='obsolete' WHERE op_id='%s'", opA);
    raw_refused(s, "UPDATE pending_operation SET state='failed', resolution='obsolete', effect='no_effect' WHERE op_id='%s'", opA);
    CHECK(qs(s, "SELECT state||'/'||effect||'/'||COALESCE(resolution,'-') FROM pending_operation WHERE op_id=?1", opA, "unknown/uncertain/-"));
    /* a pending op (unsent) still cannot go to failed except as a proven obsolete op */
    CHECK(bb_entity_update(s, &s1, "plan", cid, 2, r2.sha256, "{\"title\":\"r\",\"status\":\"draft\",\"items\":[]}", &r1, opB, &e) == BBF_OK);
    CHECK(qs(s, "SELECT state||'/'||effect FROM pending_operation WHERE op_id=?1", opB, "pending/unsent"));
    raw_refused(s, "UPDATE pending_operation SET state='failed' WHERE op_id='%s'", opB);
    raw_refused(s, "UPDATE pending_operation SET state='failed', resolution='take_remote' WHERE op_id='%s'", opB);
    raw_refused(s, "UPDATE pending_operation SET state='failed', resolution='obsolete', effect='uncertain' WHERE op_id='%s'", opB);
    /* the schema-6 interim form is no longer accepted on schema 7 */
    raw_refused(s, "UPDATE pending_operation SET state='blocked', resolution='obsolete' WHERE op_id='%s'", opB);
    CHECK(qs(s, "SELECT state||'/'||effect||'/'||COALESCE(resolution,'-') FROM pending_operation WHERE op_id=?1", opB, "pending/unsent/-"));
    bbf_store_close(s);
}

/* ---- m0006 -> m0007 upgrade with existing interim rows */
static void test_m7_upgrade(stg_env *v) {
    bbf_error e;
    char ws[37], op2[37], nop[37], *id6, *steps6;
    bbf_store *s;
    bb_stg_test_set_target_schema(6);
    if (!obsolete_scenario(v, "m6 to m7", ws, op2, nop, 1)) { CHECK(0); bb_stg_test_set_target_schema(M7); return; }
    s = bbf_store_open(&v->cfg, ws, &e);
    bb_stg_test_set_target_schema(M7);
    if (!s) { CHECK(0); return; }
    CHECK(bbf_store_schema_version(s) == 6);
    CHECK(qs(s, "SELECT state||'/'||resolution||'/'||last_error FROM pending_operation WHERE op_id=?1", op2, "blocked/obsolete/" BB_STG_OBSOLETE_REASON));
    id6 = q1(s, IDENT7_SQL, "x");
    steps6 = q1(s, STEPS6_SQL, "x");
    bbf_store_close(s);

    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s && bbf_store_schema_version(s) == 7);
    if (!s) { bbf_free(id6); bbf_free(steps6); return; }
    CHECK(stg_contains(bbf_store_open_report(s), "pre-migration backup written (v6 -> v7)"));
    CHECK(qs(s, "SELECT state||'/'||resolution||'/'||last_error||'/'||effect FROM pending_operation WHERE op_id=?1", op2,
             "failed/obsolete/" BB_STG_OBSOLETE_REASON "/no_effect"));
    CHECK(qi(s, "SELECT count(*) FROM pending_operation WHERE state='blocked' AND resolution IS 'obsolete' AND ?1 IS NOT NULL", "x") == 0);
    {
        char *id7 = q1(s, IDENT7_SQL, "x"), *st7 = q1(s, STEPS6_SQL, "x");
        CHECK(id6 && id7 && !strcmp(id6, id7));            /* identity, payload, effect, resolution, reason byte-equal */
        CHECK(steps6 && st7 && !strcmp(steps6, st7));      /* accepted steps 1..6 unchanged */
        bbf_free(id7); bbf_free(st7);
    }
    CHECK(stg_sql_int(s, "PRAGMA foreign_keys") == 1 && stg_sql_int(s, "SELECT count(*) FROM pragma_foreign_key_check") == 0);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM schema_migration WHERE version=7 AND name='0007_obsolete_failed'") == 1);
    raw_refused(s, "UPDATE pending_operation SET state='pending' WHERE op_id='%s'", op2);
    bbf_store_close(s);
    bbf_free(id6); bbf_free(steps6);
    printf("EVIDENCE m0007 upgrade: interim obsolete row converted blocked->failed, identity and evidence byte-equal\n");
}

/* ---- interrupted step: schema stays 6, interim rows untouched, reopen completes */
static void test_m7_interrupted(stg_env *v, const char *point) {
    bbf_error e;
    char ws[37], op2[37], nop[37], p[BB_STG_PATH_MAX], *id6;
    bbf_store *s;
    bb_stg_test_set_target_schema(6);
    if (!obsolete_scenario(v, point, ws, op2, nop, 1)) { CHECK(0); bb_stg_test_set_target_schema(M7); return; }
    s = bbf_store_open(&v->cfg, ws, &e);
    id6 = s ? q1(s, IDENT7_SQL, "x") : NULL;
    bbf_store_close(s);
    bb_stg_test_set_target_schema(M7);
    bb_stg_join(p, sizeof p, v->root, "wsid.txt");
    stg_write_text(p, ws);
    CHECK_EQ_INT(stg_child(g_self, "open", v->root, point), 77);
    bb_stg_test_set_target_schema(6);
    s = bbf_store_open(&v->cfg, ws, &e);
    bb_stg_test_set_target_schema(M7);
    CHECK(s && bbf_store_schema_version(s) == 6);   /* nothing of step 7 committed */
    if (s) {
        char *now = q1(s, IDENT7_SQL, "x");
        CHECK(now && id6 && !strcmp(now, id6));
        CHECK(qs(s, "SELECT state FROM pending_operation WHERE op_id=?1", op2, "blocked"));
        CHECK(stg_sql_int(s, "SELECT count(*) FROM sqlite_master WHERE name='pending_operation_obsolete_edge'") == 0);
        bbf_free(now);
        bbf_store_close(s);
    }
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s && bbf_store_schema_version(s) == 7);
    if (s) {
        char *now = q1(s, IDENT7_SQL, "x");
        CHECK(now && id6 && !strcmp(now, id6));
        CHECK(qs(s, "SELECT state FROM pending_operation WHERE op_id=?1", op2, "failed"));
        bbf_free(now);
    }
    bbf_store_close(s);
    bbf_free(id6);
    printf("EVIDENCE m0007 interrupted at %s: schema stayed 6, reopen completed\n", point);
}

/* ---- the interim behaviour is unchanged on a store pinned to schema 6 */
static void test_m6_interim_kept(stg_env *v) {
    bbf_error e;
    char ws[37], op2[37], nop[37];
    bbf_store *s;
    bb_stg_test_set_target_schema(6);
    if (!obsolete_scenario(v, "m6 interim", ws, op2, nop, 1)) { CHECK(0); bb_stg_test_set_target_schema(M7); return; }
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s && bbf_store_schema_version(s) == 6);
    if (s) CHECK(qs(s, "SELECT state||'/'||resolution FROM pending_operation WHERE op_id=?1", op2, "blocked/obsolete"));
    bbf_store_close(s);
    bb_stg_test_set_target_schema(M7);
}

int main(int argc, char **argv) {
    stg_env v;
    g_self = stg_arg(argc, argv, 0) ? stg_arg(argc, argv, 0) : argv[0];
    bb_stg_test_set_target_schema(M7);
    if (argc == 3) return child(argc, argv);
    stg_env_init(&v, "m0007");
    test_m7_transition(&v);
    test_m7_refusals(&v);
    test_m7_upgrade(&v);
    test_m7_interrupted(&v, "storage.migrate.v7.mid");
    test_m7_interrupted(&v, "storage.migrate.v7.before_commit");
    test_m6_interim_kept(&v);
    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_m0007");
}
