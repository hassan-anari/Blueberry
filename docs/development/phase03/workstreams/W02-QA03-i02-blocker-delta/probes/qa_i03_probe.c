/* PH03-W02-QA03 negative controls (QA02 probes QP-01..QP-04 against the corrected candidate) + QX checks (QA-only, not part of the reviewed implementation). */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bb_stg_sync_internal.h"
#include "bb_stg_policy.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_storage_ext.h"
#include <stdlib.h>
#include <string.h>
void bb_stg_test_linked_approval_primitives(bbf_store *s, int on);
#define ACC "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define TEN "2f3a4b5c-6d7e-4f2a-8b3c-4d5e6f7a8b9c"
#define DEV "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7a"
static char *q1(bbf_store *s, const char *sql, const char *a) { return bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), sql, "s", a); }
static void head(bbf_store *s, const char *kind, const char *id, bb_rev_ref *r) {
    bb_stg_head h; bb_stg_head_load(s, kind, id, &h); memset(r, 0, sizeof *r); r->rev = h.rev; bbf_strlcpy(r->sha256, h.sha256, sizeof r->sha256); bb_stg_head_free(&h);
}
static char *stage(bbf_store *s, const char *cid) { return q1(s, "SELECT json_extract(data,'$.stage') FROM entity_head WHERE id=?1", cid); }
static bbf_store *fresh(stg_env *v, char ws[37], char b1[37], bbf_scope *s1) {
    bbf_error e; bbf_store *s;
    if (bbf_store_create_workspace(&v->cfg, "qa02", ws, &e)) return NULL;
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "A", "fa", b1, &e)) return NULL;
    stg_scope(s, b1, s1); return s;
}
static int ack_all(bbf_store *s, const bbf_scope *sc, int64_t *seq) {
    bbf_error e; char *body = bb_sync_push_begin(s, sc, bbf_unix_ms(), 100, &e); bb_json *j; const bb_json *ops; size_t i; int n = 0;
    if (!body) return 0;
    j = bb_json_parse(body, strlen(body), NULL, 0); ops = bb_json_get(j, "ops");
    for (i = 0; ops && i < ops->n; i++) {
        const bb_json *op = ops->v[i]; const char *sha = bb_json_get_str(op, "sha256"); int64_t rev = 0; char res[400], st[16];
        bb_json_get_int(op, "entity_rev", &rev);
        snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"accepted\",\"acked_rev\":%lld,\"acked_sha256\":%s%s%s,\"server_seq\":%lld,\"duplicate\":false}",
                 bb_json_get_str(op, "op_id"), (long long)rev, sha ? "\"" : "", sha ? sha : "null", sha ? "\"" : "", (long long)++*seq);
        if (bb_sync_push_result(s, sc, bb_json_get_str(op, "op_id"), res, bbf_unix_ms(), 0, st, &e) == BBF_OK) n++;
    }
    bb_json_free(j); bbf_free(body); return n;
}
static const char *const TO_REVIEW[] = {"scripting", "pre_production", "filming", "editing", "review", NULL};
static void walk(bbf_store *s, const bbf_scope *sc, const char *cid, const char *const *p) {
    bbf_error e; bb_rev_ref r; int i;
    for (i = 0; p[i]; i++) { head(s, "content_item", cid, &r); if (bb_content_stage_set(s, sc, cid, r.rev, r.sha256, p[i], &r, NULL, &e)) printf("walk %s\n", e.message); }
}

/* QP-01: conflict resolution keep_local with a caller-supplied document: non-edge stage move */
static void qp01(stg_env *v) {
    bbf_error e; char ws[37], b1[37], cid[37], op1[37], st[16], res[3000], sha[65], data[200], cl_id[37], nop[37], *cl, *sg;
    bbf_scope s1; bb_rev_ref r1, r2, rr; int64_t seq = 0; int rc;
    bbf_store *s = fresh(v, ws, b1, &s1);
    CHECK(s && bbf_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(bb_store_set_authority(s, "owner", 1, ACC, 0, &e) == BBF_OK);
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"base\",\"stage\":\"draft\",\"tags\":[]}", cid, &r1, NULL, &e) == BBF_OK);
    ack_all(s, &s1, &seq);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, 1, r1.sha256, "{\"title\":\"mine\",\"stage\":\"draft\",\"tags\":[]}", &r2, op1, &e) == BBF_OK);
    { char *b = bb_sync_push_begin(s, &s1, bbf_unix_ms(), 1, &e); if(!b) printf("push_begin: %s\n", e.message); else printf("claimed %.120s\n", b); bbf_free(b); }
    snprintf(data, sizeof data, "{\"title\":\"base\",\"stage\":\"draft\",\"tags\":[\"x\"]}"); bb_jcs_sha256(data, sha);
    snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"conflict\",\"reason\":\"stale_base\",\"server_head\":{\"kind\":\"content_item\",\"id\":\"%s\",\"workspace_id\":\"%s\","
             "\"brand_id\":\"%s\",\"rev\":2,\"parent_rev\":1,\"sha256\":\"%s\",\"created_at\":\"2026-12-09T09:00:00Z\",\"updated_at\":\"2026-12-09T09:00:00.5Z\",\"deleted_at\":null,"
             "\"origin_device_id\":null,\"data\":%s},\"merge\":null}", op1, cid, ws, b1, sha, data);
    rc = bb_sync_push_result(s, &s1, op1, res, bbf_unix_ms(), 0, st, &e);
    printf("push_result rc=%d st=%s %s\n", rc, st, rc ? e.message : ""); { char *pe = q1(s, "SELECT state||' '||COALESCE(last_error,'') FROM pending_operation WHERE op_id=?1", op1); printf("op: %s\n", pe); bbf_free(pe); }
    CHECK(rc == BBF_OK && !strcmp(st, "conflict"));
    cl = bb_conflict_list_json(s, &s1, 0, &e);
    { bb_json *j = cl ? bb_json_parse(cl, strlen(cl), NULL, 0) : NULL; bbf_strlcpy(cl_id, j && j->n ? bb_json_get_str(j->v[0], "id") : "", 37); bb_json_free(j); }
    bbf_free(cl);
    /* approved via resolve: must be refused */
    rc = bb_conflict_resolve(s, &s1, cl_id, "keep_local", "{\"title\":\"mine\",\"stage\":\"approved\",\"tags\":[]}", &rr, nop, &e);
    printf("EVIDENCE QP-01a keep_local -> approved: rc=%d %s\n", rc, rc ? e.message : "");
    CHECK(rc != BBF_OK);
    /* draft (both sides) -> review: not an edge; neither side's stage */
    rc = bb_conflict_resolve(s, &s1, cl_id, "keep_local", "{\"title\":\"mine\",\"stage\":\"review\",\"tags\":[]}", &rr, nop, &e);
    sg = stage(s, cid);
    printf("EVIDENCE QP-01b keep_local with document stage review (both sides draft): rc=%d %s head stage=%s\n", rc, rc ? e.message : "", sg ? sg : "?");
    printf("OBSERVATION QP-01b %s\n", rc == BBF_OK ? "ACCEPTED (non-edge draft->review written locally by conflict resolution)" : "refused");
    bbf_free(sg);
    bbf_store_close(s);
}

static void qx06(stg_env *v) {
    bbf_error e; char ws[37], b1[37], cid[37], op1[37], st[16], res[3000], sha[65], data[200], cl_id[37], nop[37], *cl, *sg;
    bbf_scope s1; bb_rev_ref r1, r2, rr; int64_t seq = 0; int rc;
    bbf_store *s = fresh(v, ws, b1, &s1);
    CHECK(s && bbf_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(bb_store_set_authority(s, "owner", 1, ACC, 0, &e) == BBF_OK);
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"base\",\"stage\":\"draft\",\"tags\":[]}", cid, &r1, NULL, &e) == BBF_OK);
    ack_all(s, &s1, &seq);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, 1, r1.sha256, "{\"title\":\"mine\",\"stage\":\"draft\",\"tags\":[]}", &r2, op1, &e) == BBF_OK);
    { char *b = bb_sync_push_begin(s, &s1, bbf_unix_ms(), 1, &e); if(!b) printf("push_begin: %s\n", e.message); else printf("claimed %.120s\n", b); bbf_free(b); }
    snprintf(data, sizeof data, "{\"title\":\"base\",\"stage\":\"scheduled\",\"tags\":[\"x\"]}"); bb_jcs_sha256(data, sha);
    snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"conflict\",\"reason\":\"stale_base\",\"server_head\":{\"kind\":\"content_item\",\"id\":\"%s\",\"workspace_id\":\"%s\","
             "\"brand_id\":\"%s\",\"rev\":2,\"parent_rev\":1,\"sha256\":\"%s\",\"created_at\":\"2026-12-09T09:00:00Z\",\"updated_at\":\"2026-12-09T09:00:00.5Z\",\"deleted_at\":null,"
             "\"origin_device_id\":null,\"data\":%s},\"merge\":null}", op1, cid, ws, b1, sha, data);
    rc = bb_sync_push_result(s, &s1, op1, res, bbf_unix_ms(), 0, st, &e);
    printf("push_result rc=%d st=%s %s\n", rc, st, rc ? e.message : ""); { char *pe = q1(s, "SELECT state||' '||COALESCE(last_error,'') FROM pending_operation WHERE op_id=?1", op1); printf("op: %s\n", pe); bbf_free(pe); }
    CHECK(rc == BBF_OK && !strcmp(st, "conflict"));
    cl = bb_conflict_list_json(s, &s1, 0, &e);
    { bb_json *j = cl ? bb_json_parse(cl, strlen(cl), NULL, 0) : NULL; bbf_strlcpy(cl_id, j && j->n ? bb_json_get_str(j->v[0], "id") : "", 37); bb_json_free(j); }
    bbf_free(cl);
    { char *b0 = stg_sql_text(s, "SELECT (SELECT rev||':'||sha256 FROM entity_head WHERE kind='content_item')||'|'||(SELECT count(*) FROM entity_revision)||'|'||(SELECT group_concat(state,',') FROM pending_operation)||'|'||(SELECT COALESCE(resolved_ms,0) FROM conflict)");
      rc = bb_conflict_resolve(s, &s1, cl_id, "keep_local", NULL, &rr, nop, &e);
      { char *b1x = stg_sql_text(s, "SELECT (SELECT rev||':'||sha256 FROM entity_head WHERE kind='content_item')||'|'||(SELECT count(*) FROM entity_revision)||'|'||(SELECT group_concat(state,',') FROM pending_operation)||'|'||(SELECT COALESCE(resolved_ms,0) FROM conflict)");
        printf("EVIDENCE QX-06 remote scheduled, keep_local: rc=%d %s; unchanged=%d\n", rc, rc ? e.message : "ACCEPTED", b0 && b1x && !strcmp(b0, b1x));
        CHECK(rc != BBF_OK && b0 && b1x && !strcmp(b0, b1x)); bbf_free(b1x); }
      bbf_free(b0); }
    rc = bb_conflict_resolve(s, &s1, cl_id, "keep_local", "{\"title\":\"mine\",\"stage\":\"scheduled\",\"tags\":[\"x\"]}", &rr, nop, &e);
    printf("EVIDENCE QX-06 remote scheduled, keep_local doc scheduled: rc=%d %s\n", rc, rc ? e.message : "ACCEPTED"); CHECK(rc != BBF_OK);
    rc = bb_conflict_resolve(s, &s1, cl_id, "take_remote", NULL, &rr, nop, &e);
    sg = stage(s, cid); printf("EVIDENCE QX-06 take_remote: rc=%d stage=%s\n", rc, sg); CHECK(rc == BBF_OK); bbf_free(sg);
    bbf_store_close(s);
}


/* QP-02: public bbf_ws_setting_set writes the reserved authority record */
static void qp02(stg_env *v) {
    bbf_error e; char ws[37], b1[37], cid[37], rec[400], *j; bbf_scope s1; bb_rev_ref r; int rc;
    bbf_store *s = fresh(v, ws, b1, &s1);
    CHECK(s && bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"x\",\"stage\":\"draft\"}", cid, &r, NULL, &e) == BBF_OK);
    CHECK(bbf_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(bb_store_set_authority(s, "viewer", 0, ACC, 0, &e) == BBF_OK);
    head(s, "content_item", cid, &r);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, r.rev, r.sha256, "{\"title\":\"v\",\"stage\":\"draft\"}", &r, NULL, &e) == BBF_E_FORBIDDEN);
    snprintf(rec, sizeof rec, "{\"account_id\":\"%s\",\"tenant_id\":\"%s\",\"device_id\":\"%s\",\"role\":\"owner\",\"basis\":\"linked_cached\",\"as_of_ms\":%lld}",
             ACC, TEN, DEV, (long long)bbf_unix_ms() + 3650LL * 86400000LL);
    rc = bbf_ws_setting_set(s, "authority/v1", rec, &e);
    j = bb_store_authority_json(s, &e);
    printf("EVIDENCE QP-02a viewer calls public bbf_ws_setting_set(authority/v1, owner, as_of +10y): rc=%d authority=%s\n", rc, j ? j : "?");
    bbf_free(j);
    head(s, "content_item", cid, &r);
    rc = bb_entity_update(s, &s1, "content_item", cid, r.rev, r.sha256, "{\"title\":\"forged\",\"stage\":\"draft\"}", &r, NULL, &e);
    printf("OBSERVATION QP-02a write after forged record: rc=%d %s\n", rc, rc ? e.message : "ACCEPTED");
    /* unlinked without consent */
    stg_sql_exec(s, "UPDATE sync_state SET link_state='unlinked'");
    rc = bbf_ws_setting_set(s, "authority/v1", "{\"basis\":\"local_owner_reclaimed\"}", &e);
    j = bb_store_authority_json(s, &e);
    printf("EVIDENCE QP-02b unlinked, no consent, bbf_ws_setting_set(local_owner_reclaimed): rc=%d authority=%s\n", rc, j ? j : "?");
    bbf_free(j);
    bbf_store_close(s);
}

/* QP-03: admitted 1.4.0 approval ABI on a linked store, and stage-independent check */
static void qp03(stg_env *v) {
    bbf_error e; char ws[37], b1[37], cid[37], aid[37], aid2[37], *j, *pc; bbf_scope s1; bb_rev_ref r; int rc; bbf_rev_ref rr, bound;
    bbf_store *s = fresh(v, ws, b1, &s1);
    CHECK(s && bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"x\",\"stage\":\"draft\"}", cid, &r, NULL, &e) == BBF_OK);
    walk(s, &s1, cid, TO_REVIEW);
    /* unlinked, stage review: grant_ref + check_ref */
    head(s, "content_item", cid, &r);
    memset(&rr, 0, sizeof rr); rr.abi = 1; rr.size = sizeof rr; rr.rev = r.rev; bbf_strlcpy(rr.sha256, r.sha256, sizeof rr.sha256);
    rc = bbf_approval_grant_ref(s, &s1, cid, &rr, "owner", aid, &e);
    memset(&bound, 0, sizeof bound); bound.abi = 1; bound.size = sizeof bound;
    { int c = rc ? -1 : bbf_approval_check_ref(s, &s1, aid, &bound, &e); j = bb_content_approval_state_json(s, &s1, cid, &e); pc = stage(s, cid);
      printf("EVIDENCE QP-03a unlinked, stage=%s: grant_ref rc=%d, check_ref rc=%d; approval_state=%s\n", pc, rc, c, j ? j : "?"); bbf_free(j); bbf_free(pc); }
    /* linked */
    CHECK(bbf_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    { char *aj = bb_store_authority_json(s, &e); printf("EVIDENCE QX-01 authority right after link (before /me): %s\n", aj); bbf_free(aj); }
    head(s, "content_item", cid, &r); rr.rev = r.rev; bbf_strlcpy(rr.sha256, r.sha256, sizeof rr.sha256);
    rc = bbf_approval_grant_ref(s, &s1, cid, &rr, "admin", aid2, &e); printf("EVIDENCE QX-02 grant_ref before /me: rc=%d %s\n", rc, e.message);
    CHECK(bb_store_set_authority(s, "admin", 1, ACC, 0, &e) == BBF_OK);
    { char *n0 = q1(s, "SELECT count(*) FROM pending_operation WHERE entity='approval' AND ?1 IS NOT NULL", "x");
      head(s, "content_item", cid, &r);
      rr.rev = r.rev; bbf_strlcpy(rr.sha256, r.sha256, sizeof rr.sha256);
      rc = bbf_approval_grant_ref(s, &s1, cid, &rr, "admin", aid2, &e);
      { int c = rc ? -1 : bbf_approval_check_ref(s, &s1, aid2, &bound, &e); char *n1 = q1(s, "SELECT count(*) FROM pending_operation WHERE entity='approval' AND ?1 IS NOT NULL", "x");
        j = bb_content_approval_state_json(s, &s1, cid, &e);
        printf("EVIDENCE QP-03b LINKED: bbf_approval_grant_ref rc=%d %s; bbf_approval_check_ref rc=%d; approval ops queued %s->%s; approval_state=%s\n",
               rc, rc ? e.message : "", c, n0, n1, j ? j : "?");
        bbf_free(j); bbf_free(n1); }
      bbf_free(n0); }
    { int64_t crev = 0; char *cr = q1(s, "SELECT rev FROM content_item WHERE id=?1", cid); crev = cr ? atoll(cr) : 0; bbf_free(cr);
      rc = bbf_approval_grant(s, &s1, cid, crev, "admin", aid2, &e);
      printf("EVIDENCE QP-03c LINKED: legacy bbf_approval_grant rc=%d %s; bbf_approval_check rc=%d\n", rc, rc ? e.message : "", rc ? -1 : bbf_approval_check(s, &s1, aid2, &e)); }
    bbf_store_close(s);
}

/* QP-04: Phase 02 non-entity writers under viewer / unknown authority */
static void qp04(stg_env *v) {
    bbf_error e; char ws[37], b1[37], cid[37], pid[37], rid[37]; bbf_scope s1; bb_rev_ref r; int rc;
    bbf_store *s = fresh(v, ws, b1, &s1);
    CHECK(s && bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"x\",\"stage\":\"draft\"}", cid, &r, NULL, &e) == BBF_OK);
    CHECK(bbf_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(bb_store_set_authority(s, "viewer", 0, ACC, 0, &e) == BBF_OK);
    rc = bbf_pin_add(s, &s1, "workspace", ws, "bb.test", "1.0.0", pid, &e);
    printf("EVIDENCE QP-04a viewer bbf_pin_add rc=%d %s\n", rc, rc ? e.message : "accepted");
    rc = bbf_ws_setting_set(s, "app.default_brand", b1, &e);
    printf("EVIDENCE QP-04b viewer bbf_ws_setting_set(app.default_brand) rc=%d\n", rc);
    { char *cr = q1(s, "SELECT rev FROM content_item WHERE id=?1", cid); int64_t crev = cr ? atoll(cr) : 1; bbf_free(cr);
      rc = bbf_content_ref_add(s, &s1, cid, crev, "transcript", "5e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b", 1, rid, &e);
      printf("EVIDENCE QP-04c viewer bbf_content_ref_add rc=%d %s\n", rc, rc ? e.message : "accepted"); }
    { char *n = q1(s, "SELECT count(*) FROM pending_operation WHERE ?1 IS NOT NULL AND entity NOT IN ('workspace','brand','brand_profile','content_item')", "x");
      printf("EVIDENCE QP-04d non-content ops queued by those writes: %s\n", n); bbf_free(n); }
    bb_sync_logout(s, &e);
    rc = bbf_pin_add(s, &s1, "workspace", ws, "bb.test2", "1.0.0", pid, &e);
    printf("EVIDENCE QP-04e signed-out bbf_pin_add rc=%d\n", rc);
    bbf_store_close(s);
}


static void qx(stg_env *v) {
    bbf_error e; char ws[37], b1[37], cid[37], aid[37], *j; bbf_scope s1; bb_rev_ref r; int rc; bbf_rev_ref rr, bound;
    bbf_store *s = fresh(v, ws, b1, &s1);
    CHECK(s && bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"x\",\"stage\":\"draft\"}", cid, &r, NULL, &e) == BBF_OK);
    walk(s, &s1, cid, TO_REVIEW);
    CHECK(bbf_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK && bb_store_set_authority(s, "owner", 1, ACC, 0, &e) == BBF_OK);
    head(s, "content_item", cid, &r);
    memset(&rr, 0, sizeof rr); rr.abi = 1; rr.size = sizeof rr; rr.rev = r.rev; bbf_strlcpy(rr.sha256, r.sha256, sizeof rr.sha256);
    memset(&bound, 0, sizeof bound); bound.abi = 1; bound.size = sizeof bound;
    bb_stg_test_linked_approval_primitives(s, 1);   /* a record a pre-R01 build could have written on this linked store */
    CHECK(bbf_approval_grant_ref(s, &s1, cid, &rr, "owner", aid, &e) == BBF_OK);
    bb_stg_test_linked_approval_primitives(s, 0);
    { long long n0 = stg_sql_int(s, "SELECT (SELECT count(*) FROM approval)*1000+(SELECT count(*) FROM pending_operation)");
      rc = bbf_approval_check_ref(s, &s1, aid, &bound, &e); printf("EVIDENCE QX-03 linked check_ref(existing): rc=%d %s\n", rc, e.message); CHECK(rc == BBF_E_UNSUPPORTED);
      rc = bbf_approval_check(s, &s1, aid, &e); printf("EVIDENCE QX-03 linked check(existing): rc=%d %s\n", rc, e.message); CHECK(rc == BBF_E_UNSUPPORTED);
      { char aid3[37]; char *cr = q1(s, "SELECT rev FROM content_item WHERE id=?1", cid); int64_t crev = cr ? atoll(cr) : 1; bbf_free(cr);
        rc = bbf_approval_grant(s, &s1, cid, crev, "owner", aid3, &e); printf("EVIDENCE QX-03 linked legacy grant: rc=%d\n", rc); CHECK(rc == BBF_E_UNSUPPORTED); }
      { bb_rev_ref o; char a2[37], op[37]; rc = bb_content_approve(s, &s1, cid, r.rev, r.sha256, "owner", &o, a2, op, &e); printf("EVIDENCE QX-03 linked bb_content_approve: rc=%d %s\n", rc, e.message); CHECK(rc == BBF_E_UNSUPPORTED); }
      j = bb_content_stage_check_json(s, &s1, cid, r.rev, r.sha256, "approved", &e); printf("EVIDENCE QX-03 linked stage_check ->approved: %s\n", j); CHECK(j && stg_contains(j, "linked_approval_unavailable")); bbf_free(j);
      { char nid[37]; bb_rev_ref o; char ad[400];
        snprintf(ad, sizeof ad, "{\"target\":{\"kind\":\"content_item\",\"id\":\"%s\",\"rev\":%lld,\"sha256\":\"%s\"},\"approver\":{\"account_id\":\"%s\",\"label\":\"o\"},\"granted_at\":\"2026-12-10T13:30:00Z\",\"revoked_at\":null}", cid, (long long)r.rev, r.sha256, ACC);
        rc = bb_entity_create(s, &s1, "approval", NULL, ad, nid, &o, NULL, &e); printf("EVIDENCE QX-03 linked approval entity create: rc=%d %s\n", rc, e.message); CHECK(rc != BBF_OK); }
      j = bb_content_approval_state_json(s, &s1, cid, &e); printf("EVIDENCE QX-03 approval_state %s\n", j); CHECK(j && stg_contains(j, "\"effective\":false") && stg_contains(j, "linked_approval_unavailable")); bbf_free(j);
      CHECK(stg_sql_int(s, "SELECT (SELECT count(*) FROM approval)*1000+(SELECT count(*) FROM pending_operation)") == n0);
      rc = bbf_approval_revoke(s, &s1, aid, &e); printf("EVIDENCE QX-04 linked revoke(existing): rc=%d %s\n", rc, rc ? e.message : ""); CHECK(rc == BBF_OK); }
    /* viewer: authority checked before the linked refusal (no information leak, fail closed) */
    CHECK(bb_store_set_authority(s, "viewer", 1, ACC, 0, &e) == BBF_OK);
    rc = bbf_approval_grant_ref(s, &s1, cid, &rr, "v", aid, &e); printf("EVIDENCE QX-05 viewer grant_ref: rc=%d %s\n", rc, e.message); CHECK(rc == BBF_E_FORBIDDEN);
    bbf_store_close(s);
}

int main(int argc, char **argv) {
    stg_env v; (void)argc; (void)argv;
    bb_stg_test_set_target_schema(0);
    stg_env_init(&v, "qa03");
    qp01(&v); qp02(&v); qp03(&v); qp04(&v); qx(&v); qx06(&v);
    stg_rmtree(v.root);
    return CHECK_DONE("qa_i03_probe");
}
