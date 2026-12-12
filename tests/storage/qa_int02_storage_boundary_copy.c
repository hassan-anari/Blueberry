/* PH03-INT02 targeted copy of the independent combined QA boundary checks (PR #61, head 650bc2e, file
 * qa/phase03/combined-integration/tests/qa_int_storage_boundary.c). Copied VERBATIM except this header and the include
 * path of the accepted harness; PR #61 and its branch are not modified. Expected after R1: 20 PASS, 0 FAIL
 * (QA's run 48399946718 on 7ab4fbf: 19 PASS, 1 FAIL OD1-05 = F-INT-01). */
/* PH03-E-QA-INT01 independent combined-head checks at the 1.4.0 storage boundary (OD-1 / OD-4). E-QA owned; not part
 * of the product build. Reuses the accepted storage harness helpers by textual inclusion of tests/storage/test_storage_sync.c
 * (its main is renamed, nothing in it is modified). Build: see ../RUN.md. Markers: QA-INT <id> PASS|FAIL. */
#define main qa_unused_sync_main
#include "test_storage_sync.c"
#undef main
#include "bbf/bbf_storage_sync.h"
#include <sqlite3.h>

static int g_fail, g_pass;
#define QA(id, cond) do { int ok_ = (cond) ? 1 : 0; printf("QA-INT %s %s\n", id, ok_ ? "PASS" : "FAIL"); if (ok_) g_pass++; else g_fail++; } while (0)

static void new_content(w_t *w, const bbf_scope *sc, char cid[37], bbf_rev_ref *r) {
    bbf_error e; char op[37];
    BBF_STRUCT_INIT_HEADER(*r, bbf_rev_ref, 1);
    if (bbf_entity_create(w->s, sc, "content_item", NULL, "{\"title\":\"qa\",\"stage\":\"draft\"}", cid, r, op, &e)) printf("create: %s\n", e.message);
}

/* ---- OD-4: exact RevisionRef identity and negative controls */
static void qa_od4(stg_env *v) {
    w_t w; bbf_error e; char cid[37], cid2[37], appr[37], legacy[37], op[37];
    bbf_rev_ref r1, r2, x, bound; long long n0; int64_t crev1;
    if (!mk(v, &w, 1)) { QA("OD4-setup", 0); return; }
    bb_stg_test_linked_approval_primitives(w.s, 1);   /* PH03-W02-I02-R01 B-3 test migration: OD-4 binding layer on a linked fixture */
    new_content(&w, &w.sc, cid, &r1);
    BBF_STRUCT_INIT_HEADER(bound, bbf_rev_ref, 1);
    /* identity is byte-exact: the same digest in upper case is another RevisionRef */
    x = r1; { char *p; for (p = x.sha256; *p; p++) if (*p >= 'a' && *p <= 'f') *p = (char)(*p - 32); }
    appr[0] = 'x';
    QA("OD4-01 uppercase digest refused (CONFLICT), out_id cleared",
       strcmp(x.sha256, r1.sha256) != 0 && bbf_approval_grant_ref(w.s, &w.sc, cid, &x, "qa", appr, &e) == BBF_E_CONFLICT && appr[0] == 0);
    /* unterminated digest buffer is rejected before any read past the array */
    x = r1; memset(x.sha256, 'a', sizeof x.sha256);
    n0 = qi(w.s, "SELECT count(*) FROM approval WHERE ?1=?1", "x");
    QA("OD4-02 unterminated sha256 -> BBF_E_ARG, no row", bbf_approval_grant_ref(w.s, &w.sc, cid, &x, "qa", appr, &e) == BBF_E_ARG &&
       qi(w.s, "SELECT count(*) FROM approval WHERE ?1=?1", "x") == n0);
    /* size-gate on the input ref: abi 2 and short size refused */
    x = r1; x.abi = 2;
    QA("OD4-03 ref abi=2 -> BBF_E_ARG", bbf_approval_grant_ref(w.s, &w.sc, cid, &x, "qa", appr, &e) == BBF_E_ARG);
    x = r1; x.size = 16;
    QA("OD4-04 ref short size -> BBF_E_ARG", bbf_approval_grant_ref(w.s, &w.sc, cid, &x, "qa", appr, &e) == BBF_E_ARG);
    QA("OD4-05 exact head grant OK", bbf_approval_grant_ref(w.s, &w.sc, cid, &r1, "qa", appr, &e) == BBF_OK && strlen(appr) == 36);
    /* check_ref output gate: short out_bound -> ARG, out not written */
    { bbf_rev_ref sm = bound; sm.size = 12; sm.rev = 99;
      QA("OD4-06 check_ref short out_bound -> ARG, untouched", bbf_approval_check_ref(w.s, &w.sc, appr, &sm, &e) == BBF_E_ARG && sm.rev == 99); }
    /* brand isolation on check */
    QA("OD4-07 check_ref from the other brand is refused", bbf_approval_check_ref(w.s, &w.sc2, appr, &bound, &e) != BBF_OK);
    /* legacy counter approval of the CURRENT content revision binds to the head (not a bypass) ... */
    crev1 = qi(w.s, "SELECT rev FROM content_item WHERE id=?1", cid);
    QA("OD4-08 legacy counter grant at head binds to the head ref (passes check_ref)",
       bbf_approval_grant(w.s, &w.sc, cid, crev1, "qa", legacy, &e) == BBF_OK && bbf_approval_check_ref(w.s, &w.sc, legacy, &bound, &e) == BBF_OK &&
       bound.rev == r1.rev && !strcmp(bound.sha256, r1.sha256));
    /* ... and goes stale with every other exact approval once the head moves */
    BBF_STRUCT_INIT_HEADER(r2, bbf_rev_ref, 1);
    /* PH03-W02-I02 test migration: the head move keeps /stage (a direct draft->review write is refused by D-02) */
    if (bbf_entity_update(w.s, &w.sc, "content_item", cid, r1.rev, r1.sha256, "{\"title\":\"qa2\",\"stage\":\"draft\"}", &r2, op, &e)) printf("upd: %s\n", e.message);
    QA("OD4-09 head moved: exact and legacy approvals both CONFLICT",
       bbf_approval_check_ref(w.s, &w.sc, appr, &bound, &e) == BBF_E_CONFLICT && bbf_approval_check_ref(w.s, &w.sc, legacy, &bound, &e) == BBF_E_CONFLICT);
    QA("OD4-10 grant on an older ref after the move -> CONFLICT", bbf_approval_grant_ref(w.s, &w.sc, cid, &r1, "qa", appr, &e) == BBF_E_CONFLICT);
    /* tombstone */
    new_content(&w, &w.sc, cid2, &r1);
    QA("OD4-11 grant before delete OK", bbf_approval_grant_ref(w.s, &w.sc, cid2, &r1, "qa", appr, &e) == BBF_OK);
    QA("OD4-12 delete content", bbf_entity_delete(w.s, &w.sc, "content_item", cid2, r1.rev, r1.sha256, op, &e) == BBF_OK);
    QA("OD4-13 check_ref after delete -> STATE (not OK)", bbf_approval_check_ref(w.s, &w.sc, appr, &bound, &e) == BBF_E_STATE);
    { char a2[37]; QA("OD4-14 grant_ref on tombstone -> STATE or CONFLICT, never OK", bbf_approval_grant_ref(w.s, &w.sc, cid2, &r1, "qa", a2, &e) != BBF_OK && a2[0] == 0); }
    bbf_store_close(w.s);
}

/* ---- OD-1: "out-parameters cleared on EVERY path, failure included" (bbf_storage_sync.h) */
static void qa_od1_outs(stg_env *v) {
    w_t w; bbf_error e; char st[16]; int applied = 7, rc; bbf_pull_stats ps;
    const char *nb = "9d9d9d9d-1111-4222-8333-444455556666";
    char *it[2], *page, *br;
    if (!mk(v, &w, 1)) { QA("OD1-setup", 0); return; }
    memcpy(st, "garbage", 8);
    QA("OD1-01 push_result unknown op: failure and out_state cleared",
       bbf_sync_push_result(w.s, &w.sc, "00000000-0000-4000-8000-000000000000", "{}", bbf_unix_ms(), 0, st, &e) != BBF_OK && st[0] == 0);
    /* two content items depending on an unknown brand -> quarantined; the brand arrives; retry fails on the 2nd row */
    it[0] = entity_json("content_item", "9e9e9e9e-1111-4222-8333-444455556661", w.ws, nb, 1, "{\"title\":\"d1\",\"stage\":\"draft\"}", NULL);
    it[1] = entity_json("content_item", "9e9e9e9e-1111-4222-8333-444455556662", w.ws, nb, 1, "{\"title\":\"d2\",\"stage\":\"draft\"}", NULL);
    page = page_of((const char **)it, 2, "c1");
    BBF_STRUCT_INIT_HEADER(ps, bbf_pull_stats, 1);
    rc = bbf_sync_apply_changes(w.s, page, &ps, &e);
    QA("OD1-02 setup: two items quarantined", rc == BBF_OK && ps.quarantined == 2);
    bbf_free(page);
    br = entity_json("brand", nb, w.ws, nb, 1, "{\"name\":\"rb\",\"locale\":\"en\",\"archived_at\":null}", NULL);
    page = page_of((const char **)&br, 1, "c2");
    rc = bbf_sync_apply_changes(w.s, page, &ps, &e);
    bbf_free(page);
    /* negative control first: without the fault, retry applies both */
    {
        sqlite3 *db = (sqlite3 *)bb_stg_test_sqlite(w.s);
        char *msg = NULL;
        int trc = sqlite3_exec(db, "CREATE TEMP TRIGGER qa_fault BEFORE UPDATE OF state ON main.sync_quarantine WHEN NEW.state='applied' AND "
                                   "(SELECT count(*) FROM main.sync_quarantine WHERE state='applied' AND source IS NOT NULL) >= "
                                   "(SELECT count(*) FROM main.sync_quarantine WHERE state='applied' AND source IS NOT NULL) "
                                   "AND (SELECT count(*) FROM temp.qa_seen) >= 1 BEGIN SELECT RAISE(ABORT,'qa fault'); END;", NULL, NULL, &msg);
        if (trc) { printf("trigger: %s\n", msg ? msg : "?"); sqlite3_free(msg); }
        /* qa_seen counts rows already moved to applied in this attempt (second row raises) */
        sqlite3_exec(db, "CREATE TEMP TABLE IF NOT EXISTS qa_seen(x)", NULL, NULL, NULL);
        sqlite3_exec(db, "CREATE TEMP TRIGGER qa_mark AFTER UPDATE OF state ON main.sync_quarantine WHEN NEW.state='applied' BEGIN INSERT INTO temp.qa_seen VALUES(1); END;",
                     NULL, NULL, NULL);
        applied = 7;
        rc = bbf_sync_quarantine_retry(w.s, &applied, &e);
        printf("qa: quarantine_retry rc=%d applied=%d msg=%s\n", rc, applied, e.message);
        QA("OD1-03 fault injected mid-retry: call fails", rc != BBF_OK);
        QA("OD1-04 nothing committed (both rows still quarantined)",
           qi(w.s, "SELECT count(*) FROM sync_quarantine WHERE state='applied' AND ?1=?1", "x") == 0);
        QA("OD1-05 *applied cleared on failure (header: outs cleared on every path)", applied == 0);
        sqlite3_exec(db, "DROP TRIGGER temp.qa_fault; DROP TRIGGER temp.qa_mark; DELETE FROM temp.qa_seen;", NULL, NULL, NULL);
        applied = 7;
        QA("OD1-06 control: without the fault retry applies both", bbf_sync_quarantine_retry(w.s, &applied, &e) == BBF_OK && applied == 2);
    }
    bbf_free(it[0]); bbf_free(it[1]); bbf_free(br);
    bbf_store_close(w.s);
}

int main(int argc, char **argv) {
    stg_env v;
    (void)argc; (void)argv;
    stg_env_init(&v, "qa_int");
    qa_od4(&v);
    qa_od1_outs(&v);
    stg_rmtree(v.root);
    printf("QA-SUMMARY suite=qa_int_storage_boundary pass=%d fail=%d\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
