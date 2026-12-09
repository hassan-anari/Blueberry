/* PH03-INT-QA02 (E-QA) independent probe of schema 7 (O-OD2, m0007): can an op whose effect is uncertain reach
 * failed/obsolete through MULTI-STEP raw SQL (forge the evidence first, then obsolete), or through the unknown state
 * directly? The author suite (test_storage_m0007.c) covers single-statement forms; this probe adds two-step and
 * state-detour forms. Reuses the accepted m0006 harness helpers by textual inclusion, exactly as test_storage_m0007.c does (its main
 * renamed; nothing modified); the store opens at the latest schema (7).
 * E-QA owned; not part of the product build. Markers: QA-M7 <id> PASS|FAIL, QA-SUMMARY. */
#define main m0006_main_unused
#include "../../../../../tests/storage/test_storage_m0006.c"
#undef main

static int q_pass, q_fail;
#define QA(id, cond) do { int ok_ = (cond) ? 1 : 0; printf("QA-M7 %s %s\n", id, ok_ ? "PASS" : "FAIL"); if (ok_) q_pass++; else q_fail++; } while (0)

static int raw_rc(bbf_store *s, const char *fmt, const char *op) {
    char sql[300];
    snprintf(sql, sizeof sql, fmt, op);
    return stg_sql_exec(s, sql) & 0xff;
}

static void qa_probe(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], cid[37], opA[37], got[37], *body;
    bbf_store *s;
    bbf_scope s1;
    bb_rev_ref r1, r2;
    int64_t seq = 0;
    if (bbf_store_create_workspace(&v->cfg, "qa m7 probe", ws, &e) != BBF_OK || !(s = bbf_store_open(&v->cfg, ws, &e)) ||
        bbf_brand_create(s, "A", "fa", b1, &e)) { QA("setup", 0); return; }
    stg_scope(s, b1, &s1);
    QA("P-00 store is schema 7", qi(s, "SELECT max(version) FROM schema_migration WHERE ?1=?1", "x") == 7);
    QA("P-01 link", bb_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    bb_entity_create(s, &s1, "plan", NULL, "{\"title\":\"p\",\"status\":\"draft\",\"items\":[]}", cid, &r1, NULL, &e);
    drain(s, &s1, &seq);
    bb_entity_update(s, &s1, "plan", cid, 1, r1.sha256, "{\"title\":\"q\",\"status\":\"draft\",\"items\":[]}", &r2, opA, &e);
    body = claim(s, &s1, 1, got); bbf_free(body);
    bbf_outbox_fail(s, &s1, opA, BBF_OUTBOX_UNKNOWN, "lost response", 0, &e);
    QA("P-02 op is unknown/uncertain", qs(s, "SELECT state||'/'||effect FROM pending_operation WHERE op_id=?1", opA, "unknown/uncertain"));

    /* Each probe runs inside SAVEPOINT ... ROLLBACK TO so it starts from unknown/uncertain. */
#define ISO(id, expect_refused, fmt1, fmt2) do { int r1_, r2_ = SQLITE_OK; stg_sql_exec(s, "SAVEPOINT qa"); \
        r1_ = raw_rc(s, fmt1, opA); if (r1_ == SQLITE_OK && (fmt2)) r2_ = raw_rc(s, fmt2, opA); \
        printf("QA-M7-OBS %s step1=%d step2=%d\n", id, r1_, r2_); \
        QA(id, (expect_refused) ? (r1_ == SQLITE_CONSTRAINT || r2_ == SQLITE_CONSTRAINT) : (r1_ == SQLITE_OK && r2_ == SQLITE_OK)); \
        stg_sql_exec(s, "ROLLBACK TO qa"); stg_sql_exec(s, "RELEASE qa"); } while (0)
    /* single statement forms (author coverage, re-run independently): refused */
    ISO("P-03 unknown -> failed/obsolete (one statement) refused", 1, "UPDATE pending_operation SET state='failed', resolution='obsolete' WHERE op_id='%s'", NULL);
    ISO("P-04 unknown -> failed (one statement, not a policy edge) refused [QA02-F1 if FAIL]", 1, "UPDATE pending_operation SET state='failed' WHERE op_id='%s'", NULL);
    /* P-04b: what the accepted m0006 AFTER trigger pending_operation_effect_none derives from that raw edge */
    stg_sql_exec(s, "SAVEPOINT qa");
    if (raw_rc(s, "UPDATE pending_operation SET state='failed' WHERE op_id='%s'", opA) == SQLITE_OK) {
        char *st_ = q1(s, "SELECT state||'/'||effect||'/'||COALESCE(resolution,'-') FROM pending_operation WHERE op_id=?1", opA);
        printf("QA-M7-OBS P-04b raw unknown->failed leaves %s\n", st_ ? st_ : "(null)");
        QA("P-04b raw unknown->failed must not derive no_effect [QA02-F1 if FAIL]", st_ && strcmp(st_, "failed/no_effect/-") != 0);
        bbf_free(st_);
    } else QA("P-04b raw unknown->failed must not derive no_effect [QA02-F1 if FAIL]", 1);
    stg_sql_exec(s, "ROLLBACK TO qa"); stg_sql_exec(s, "RELEASE qa");
    ISO("P-05 effect forged + obsolete in one statement refused", 1, "UPDATE pending_operation SET state='failed', resolution='obsolete', effect='no_effect' WHERE op_id='%s'", NULL);
    /* multi-step raw SQL: the first step is indistinguishable at trigger level from a legitimate evidence write
     * (reconcile not_applied / earlier_op_unresolved record no_effect; reconcile_not_applied is unknown -> pending),
     * so the DB accepts the chain. OBSERVATION (expected by design, not a product path): the guarantee for unknown ops
     * is the API (reconcile requires revision evidence), the triggers only bind obsolete to the RECORDED evidence. */
    ISO("P-06 OBS two-step: effect:=no_effect then unknown->pending accepted at raw-SQL level (legitimate-evidence shape)", 0,
        "UPDATE pending_operation SET effect='no_effect' WHERE op_id='%s'", "UPDATE pending_operation SET state='pending' WHERE op_id='%s'");
    ISO("P-07 effect uncertain->unsent refused (unsent is never re-acquired)", 1, "UPDATE pending_operation SET effect='unsent' WHERE op_id='%s'", NULL);
    QA("P-08 after rollbacks the op is still unknown/uncertain, no resolution",
       qs(s, "SELECT state||'/'||effect||'/'||COALESCE(resolution,'-') FROM pending_operation WHERE op_id=?1", opA, "unknown/uncertain/-"));
        bbf_store_close(s);
}

int main(int argc, char **argv) {
    stg_env v;
    g_self = stg_arg(argc, argv, 0) ? stg_arg(argc, argv, 0) : argv[0];
    if (argc == 3) return child(argc, argv);
    stg_env_init(&v, "qa_m7");
    qa_probe(&v);
    stg_rmtree(v.root);
    printf("QA-SUMMARY suite=qa_int02_m0007_probe pass=%d fail=%d\n", q_pass, q_fail);
    return q_fail ? 1 : 0;
}
