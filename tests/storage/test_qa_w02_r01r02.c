/* PH03-W02-QA01 — independent QA regression set for Content Domain R-01/R-02 in native storage (QA-only; reviewed
 * candidate a41b6efd60dc278c90b6a8420205af4d6aefaf68, PR #81). Real SQLite, isolated root, no network. Complements (does
 * not replace) the author suite test_storage_revision.c; nothing in the reviewed code is changed.
 *
 *  QN-01  cross-entity digest reuse: (rev, sha256) of entity A never resolves as a source/base of entity B
 *  QN-02  undo of a restore: returns the pre-restore document; provenance chain restore -> undo exact
 *  QN-03  no overwrite of a later user change (second handle = other writer): restore and undo both refuse, nothing
 *         written, head keeps the user's edit
 *  QN-04  effective approval after restore. QA #83 characterised F-I01-03 (/stage kept "approved" on restored content);
 *         PH03-W02-I02 D-02/D-03 intentionally supersede it: a direct write of "approved" is refused, and a restore onto
 *         an approved head (pre-I02 data, written through the test hook) demotes it to "review" in the same revision;
 *         the RevisionRef-bound approval stays stale (never rebound). Re-targeted by PH03-W02-I02 (see its HANDOFF).
 *  QN-05  outbox op of a restore when linked: a plain update on the exact base, no provenance on the wire
 *         (characterisation of F-I01-05)
 *  QN-06  provenance forgery: base != parent and cross-entity source refused by trigger; nothing inserted
 *  QN-07  undo expect_prev partial forms: rev-only and digest-only expectations are checked, not ignored
 *  QN-08  restore of a tombstone revision as source / onto a tombstoned head refused; nothing written */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bb_stg_sync_internal.h"
#include "bbf/bbf_storage_sync.h"
#include "bb_stg_policy.h"   /* PH03-W02-I02: QN-04 re-target (legacy-data test hook) */
#include <stdlib.h>
#include <string.h>

#define ACC "3a4b5c6d-7e8f-4a1b-9c2d-3e4f5a6b7c8d"
#define TEN "4b5c6d7e-8f9a-4b2c-8d3e-4f5a6b7c8d9e"
#define DEV "5c6d7e8f-9a0b-4c3d-9e4f-5a6b7c8d9e0f"
#define DOCDATA(body) "{\"content_id\":\"c1c1c1c1-0000-4000-8000-000000000001\",\"doc_kind\":\"note\",\"schema\":\"blueberry.note.v1\",\"body\":" body "}"

static char *q1(bbf_store *s, const char *sql, const char *a) { return bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), sql, "s", a); }
static int qs(bbf_store *s, const char *sql, const char *a, const char *want) {
    char *t = q1(s, sql, a);
    int ok = t && !strcmp(t, want);
    if (!ok) printf("  got %s want %s\n", t ? t : "(null)", want);
    bbf_free(t);
    return ok;
}
static long long counts(bbf_store *s) {
    return stg_sql_int(s, "SELECT (SELECT count(*) FROM entity_revision) * 1000000 + (SELECT count(*) FROM pending_operation) * 1000"
                          " + (SELECT count(*) FROM entity_revision_provenance)");
}

static bbf_store *fresh(stg_env *v, const char *name, char ws[37], char b1[37], bbf_scope *s1) {
    bbf_error e;
    bbf_store *s;
    if (bbf_store_create_workspace(&v->cfg, name, ws, &e)) { printf("  create: %s\n", e.message); return NULL; }
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "QA", "fa", b1, &e)) { bbf_store_close(s); return NULL; }
    stg_scope(s, b1, s1);
    return s;
}

static void test_qa(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], ca[37], cb[37], op[37], st[16], *j;
    bbf_scope s1;
    bb_rev_ref a1, a2, b1r, b2r, rs, un, out;
    long long before;
    bbf_store *s = fresh(v, "qa w02", ws, b1, &s1);
    if (!s) { CHECK(0); return; }
    CHECK(bbf_store_schema_version(s) == 9);

    /* QN-01 cross-entity digest reuse */
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"same\",\"stage\":\"draft\"}", ca, &a1, NULL, &e) == BBF_OK);
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"other\",\"stage\":\"draft\"}", cb, &b1r, NULL, &e) == BBF_OK);
    CHECK(bb_entity_update(s, &s1, "content_item", ca, 1, a1.sha256, "{\"title\":\"a2\",\"stage\":\"draft\"}", &a2, NULL, &e) == BBF_OK);
    CHECK(bb_entity_update(s, &s1, "content_item", cb, 1, b1r.sha256, "{\"title\":\"b2\",\"stage\":\"draft\"}", &b2r, NULL, &e) == BBF_OK);
    before = counts(s);
    CHECK(bb_entity_revision_state(s, &s1, "content_item", cb, 1, a1.sha256, st, &e) == BBF_OK && !strcmp(st, "unavailable"));
    CHECK(bb_entity_restore(s, &s1, "content_item", cb, 1, a1.sha256, 2, b2r.sha256, "qa", &out, op, &e) == BBF_E_NOT_FOUND && out.rev == 0);
    CHECK(bb_entity_restore(s, &s1, "content_item", cb, 1, b1r.sha256, 2, a2.sha256, "qa", &out, op, &e) == BBF_E_CONFLICT);
    CHECK(bb_entity_undo(s, &s1, "content_item", cb, 2, a2.sha256, 0, NULL, "qa", &out, op, &e) == BBF_E_CONFLICT);
    CHECK(counts(s) == before);

    /* QN-02 undo of a restore */
    CHECK(bb_entity_restore(s, &s1, "content_item", ca, 1, a1.sha256, 2, a2.sha256, "qa", &rs, op, &e) == BBF_OK);
    CHECK(rs.rev == 3 && !strcmp(rs.sha256, a1.sha256));
    CHECK(bb_entity_undo(s, &s1, "content_item", ca, 3, rs.sha256, 2, a2.sha256, "qa", &un, op, &e) == BBF_OK);
    CHECK(un.rev == 4 && !strcmp(un.sha256, a2.sha256));
    CHECK(qs(s, "SELECT json_extract(data,'$.title') FROM entity_head WHERE id=?1", ca, "a2"));
    {
        char want[400];
        snprintf(want, sizeof want, "restore:1:%s:2:%s|undo:2:%s:3:%s", a1.sha256, a2.sha256, a2.sha256, rs.sha256);
        CHECK(qs(s, "SELECT group_concat(action||':'||source_rev||':'||source_sha256||':'||base_rev||':'||base_sha256, '|')"
                    " FROM (SELECT * FROM entity_revision_provenance WHERE id=?1 ORDER BY rev)", ca, want));
    }
    j = bb_entity_revision_get_json(s, &s1, "content_item", ca, 1, a1.sha256, &e);   /* same digest as rev 3, distinct identity */
    CHECK(j && stg_contains(j, "\"provenance\":null"));
    bbf_free(j);

    /* QN-03 a later user change on another handle is never overwritten */
    {
        bbf_store *h2 = bbf_store_open(&v->cfg, ws, &e);
        bb_rev_ref u;
        CHECK(h2 != NULL);
        if (h2) {
            CHECK(bb_entity_update(h2, &s1, "content_item", ca, 4, un.sha256, "{\"title\":\"a2\",\"stage\":\"draft\",\"tags\":[\"user\"]}", &u, NULL, &e) == BBF_OK);
            bbf_store_close(h2);
        }
        before = counts(s);
        CHECK(bb_entity_undo(s, &s1, "content_item", ca, 4, un.sha256, 3, rs.sha256, "qa", &out, op, &e) == BBF_E_CONFLICT
              && stg_contains(e.message, "target_changed_since_apply"));
        CHECK(bb_entity_restore(s, &s1, "content_item", ca, 1, a1.sha256, 4, un.sha256, "qa", &out, op, &e) == BBF_E_CONFLICT
              && stg_contains(e.message, "stale_base"));
        CHECK(bb_entity_head_check(s, &s1, "content_item", ca, 4, un.sha256, &out, &e) == BBF_E_CONFLICT && out.rev == 5);
        CHECK(counts(s) == before);
        CHECK(qs(s, "SELECT json_extract(data,'$.tags[0]') FROM entity_head WHERE id=?1", ca, "user"));
    }

    /* QN-04 effective approval after restore (F-I01-03 characterisation) */
    {
        char cid[37], appr[37], bsha[65] = "";
        bb_rev_ref c1, c2, c3;
        bbf_rev_ref pr;
        int64_t brev = 0;
        CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"draft cut\",\"stage\":\"draft\"}", cid, &c1, NULL, &e) == BBF_OK);
        CHECK(bb_entity_update(s, &s1, "content_item", cid, 1, c1.sha256, "{\"title\":\"approved cut\",\"stage\":\"approved\"}", &c2, NULL, &e) == BBF_E_STATE
              && stg_contains(e.message, "not_an_edge"));   /* I02 D-02: refused (draft -> approved is no edge), nothing written */
        bb_stg_test_legacy_stage_writes(s, 1);   /* the same history as pre-I02 data */
        CHECK(bb_entity_update(s, &s1, "content_item", cid, 1, c1.sha256, "{\"title\":\"approved cut\",\"stage\":\"approved\"}", &c2, NULL, &e) == BBF_OK);
        bb_stg_test_legacy_stage_writes(s, 0);
        BBF_STRUCT_INIT_HEADER(pr, bbf_rev_ref, 1);
        pr.rev = c2.rev;
        bbf_strlcpy(pr.sha256, c2.sha256, sizeof pr.sha256);
        CHECK(bbf_approval_grant_ref(s, &s1, cid, &pr, "owner", appr, &e) == BBF_OK);
        CHECK(bb_approval_check_ref(s, &s1, appr, &brev, bsha, &e) == BBF_OK && brev == 2);
        CHECK(bb_entity_restore(s, &s1, "content_item", cid, 1, c1.sha256, 2, c2.sha256, "qa", &c3, op, &e) == BBF_OK && c3.rev == 3);
        CHECK(qs(s, "SELECT json_extract(data,'$.title')||'|'||json_extract(data,'$.stage') FROM entity_head WHERE id=?1", cid, "draft cut|review"));
        CHECK(qs(s, "SELECT kept_fields FROM entity_revision_provenance WHERE id=?1", cid, "[\"/stage\"]"));
        brev = 0;
        CHECK(bb_approval_check_ref(s, &s1, appr, &brev, bsha, &e) == BBF_E_CONFLICT && brev == 2 && !strcmp(bsha, c2.sha256));
        printf("EVIDENCE QN-04 (I02) restored content demoted to 'review'; approval bound to rev %lld (stale, never rebound)\n", (long long)brev);
    }

    /* QN-07 undo expect_prev partial forms */
    {
        char did[37];
        bb_rev_ref d1, d2, d3;
        CHECK(bb_entity_create(s, &s1, "document", NULL, DOCDATA("{}"), did, &d1, NULL, &e) == BBF_OK);
        CHECK(bb_entity_update(s, &s1, "document", did, 1, d1.sha256, DOCDATA("{\"x\":1}"), &d2, NULL, &e) == BBF_OK);
        before = counts(s);
        CHECK(bb_entity_undo(s, &s1, "document", did, 2, d2.sha256, 0, d2.sha256, "qa", &out, op, &e) == BBF_E_CONFLICT
              && stg_contains(e.message, "previous_mismatch"));                    /* digest-only, wrong digest */
        CHECK(bb_entity_undo(s, &s1, "document", did, 2, d2.sha256, 5, "", "qa", &out, op, &e) == BBF_E_CONFLICT);   /* rev-only, wrong rev */
        CHECK(bb_entity_undo(s, &s1, "document", did, 2, d2.sha256, -1, NULL, "qa", &out, op, &e) == BBF_E_ARG);
        CHECK(counts(s) == before);
        CHECK(bb_entity_undo(s, &s1, "document", did, 2, d2.sha256, 1, "", "qa", &d3, op, &e) == BBF_OK && !strcmp(d3.sha256, d1.sha256));

        /* QN-08 tombstones: undo of the delete never resurrects; restore onto a tombstone refused */
        {
            bb_rev_ref t;
            CHECK(bb_entity_delete(s, &s1, "document", did, 3, d3.sha256, op, &e) == BBF_OK);
            before = counts(s);
            CHECK(bb_entity_revision_state(s, &s1, "document", did, 4, BB_JCS_NULL_SHA256, st, &e) == BBF_OK && !strcmp(st, "tombstone"));
            CHECK(bb_entity_undo(s, &s1, "document", did, 4, BB_JCS_NULL_SHA256, 3, d3.sha256, "qa", &t, op, &e) == BBF_E_STATE
                  && stg_contains(e.message, "not_undoable"));
            CHECK(bb_entity_restore(s, &s1, "document", did, 2, d2.sha256, 4, BB_JCS_NULL_SHA256, "qa", &t, op, &e) == BBF_E_STATE);
            CHECK(counts(s) == before);
        }
    }

    /* QN-06 provenance forgery refused by trigger (base != parent; cross-entity source) */
    {
        char sql[1200];
        long long pv = stg_sql_int(s, "SELECT count(*) FROM entity_revision_provenance");
        snprintf(sql, sizeof sql, "INSERT INTO entity_revision_provenance(kind,id,rev,sha256,workspace_id,brand_id,action,source_rev,source_sha256,"
                                  "base_rev,base_sha256,actor,kept_fields,created_ms) VALUES('content_item','%s',2,'%s','%s','%s','restore',1,'%s',1,'%s','forger','[]',1)",
                 cb, b2r.sha256, ws, b1, a1.sha256, b1r.sha256);   /* source is entity A's revision */
        CHECK(stg_sql_exec(s, sql) != 0);
        snprintf(sql, sizeof sql, "INSERT INTO entity_revision_provenance(kind,id,rev,sha256,workspace_id,brand_id,action,source_rev,source_sha256,"
                                  "base_rev,base_sha256,actor,kept_fields,created_ms) VALUES('content_item','%s',2,'%s','%s','%s','undo',1,'%s',1,'%s','forger','[]',1)",
                 cb, b2r.sha256, ws, b1, b1r.sha256, b2r.sha256);  /* base digest is not the parent of rev 2 */
        CHECK(stg_sql_exec(s, sql) != 0);
        CHECK(stg_sql_int(s, "SELECT count(*) FROM entity_revision_provenance") == pv);
    }
    bbf_store_close(s);

    /* QN-05 linked workspace: the restore's outbox op is a plain update on the exact base; no provenance on the wire */
    {
        char ws2[37], b2[37], cid[37];
        bbf_scope s2;
        bb_rev_ref c1, c2, c3;
        bbf_store *l = fresh(v, "qa w02 linked", ws2, b2, &s2);
        if (!l) { CHECK(0); return; }
        CHECK(bbf_sync_link(l, ACC, TEN, DEV, &e) == BBF_OK);
        CHECK(bb_store_set_authority(l, "admin", 1, ACC, 0, &e) == BBF_OK);   /* R01 B-2: link alone = unknown until /me; the composition root's role */
        CHECK(bb_entity_create(l, &s2, "content_item", NULL, "{\"title\":\"l1\",\"stage\":\"draft\"}", cid, &c1, NULL, &e) == BBF_OK);
        CHECK(bb_entity_update(l, &s2, "content_item", cid, 1, c1.sha256, "{\"title\":\"l2\",\"stage\":\"draft\"}", &c2, NULL, &e) == BBF_OK);
        CHECK(bb_entity_restore(l, &s2, "content_item", cid, 1, c1.sha256, 2, c2.sha256, "qa", &c3, op, &e) == BBF_OK && strlen(op) == 36);
        {
            char want[300];
            snprintf(want, sizeof want, "update|2|%s|3|%s", c2.sha256, c3.sha256);
            CHECK(qs(l, "SELECT op_kind||'|'||base_rev||'|'||base_sha256||'|'||entity_rev||'|'||sha256 FROM pending_operation WHERE op_id=?1", op, want));
        }
        /* the queued wire op carries no provenance member: the outbox row has no column for it and the PushOp is built from
         * the row (restore/undo provenance stays local evidence until W-4) */
        CHECK(stg_sql_int(l, "SELECT count(*) FROM pragma_table_info('pending_operation') WHERE name LIKE '%provenance%'") == 0);
        j = bb_sync_push_begin(l, &s2, bbf_unix_ms(), 100, &e);
        CHECK(j != NULL && !stg_contains(j, "provenance"));
        bbf_free(j);
        bbf_store_close(l);
    }
}

int main(int argc, char **argv) {
    stg_env v;
    (void)argc; (void)argv;
    /* PH04-DISC-I01: this suite pins workspace schema 9 (the W02 revision-provenance step it was written for), exactly as
     * it ran before the candidate research step 10 existed; step 10 has test_storage_research */
    bb_stg_test_set_target_schema(9);
    stg_env_init(&v, "qa w02 r01r02");
    test_qa(&v);
    stg_rmtree(v.root);
    return CHECK_DONE("test_qa_w02_r01r02");
}
