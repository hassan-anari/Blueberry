/* PH03-C02 regression suite for workspace schema step 6 (owner decisions on CR-C-P03-01), real SQLite, no network:
 *  - m0006 upgrade from a populated schema-5 workspace: identity of every queued op unchanged, workspace ops moved to
 *    workspace scope, steps 1-5 checksums unchanged, evidence backfilled, foreign keys on and clean; interrupted at
 *    v6.mid / v6.before_commit -> schema 5 unchanged, the next open completes
 *  - F-3 explicit scope: no brand, several brands, archived brand, brand-restricted rejection, no synthetic brand
 *  - F-2 op-id keys for replacement ops; existing keys unchanged; a retry keeps key and canonical payload
 *  - F-1 obsolete only when proven unsent / without effect; uncertain later ops block the resolution
 *  - O-4 exact ACK (match, wrong rev, wrong digest, repeat, missing digest, after unknown), legacy ACK no bypass
 *  - O-2 legacy snapshot purge (eligible tombstones only, evidence kept, repeat, interrupted, no resurrection,
 *    derived references invalidated, retention boundary when linked)
 *  - O-3 approvals bound to the entity RevisionRef are stale after a rebase */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bb_stg_sync_internal.h"
#include "bbf/bbf_storage_sync.h"
#include <stdlib.h>
#include <string.h>
int bb_store_set_authority(bbf_store *s, const char *role, int live, const char *account_id, int64_t as_of_ms, bbf_error *err);   /* storage-private (bb_stg_policy.h) */
void bb_stg_test_linked_approval_primitives(bbf_store *s, int on);   /* BB_STG_TEST_HOOKS (bb_stg_policy.h) */

#define ACC "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define TEN "2f3a4b5c-6d7e-4f2a-8b3c-4d5e6f7a8b9c"
#define DEV "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7a"

static const char *g_self;
/* PH03-INT02 R3: this suite is the schema-6 (interim F-1) evidence and stays pinned to step 6; the m0007 amendment
 * (latest schema) is covered by test_storage_m0007 */
#define M6 6

static char *q1(bbf_store *s, const char *sql, const char *a) { return bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), sql, "s", a); }
static long long qi(bbf_store *s, const char *sql, const char *a) {
    char *t = q1(s, sql, a);
    long long v = t ? atoll(t) : -1;
    bbf_free(t);
    return v;
}
static int qs(bbf_store *s, const char *sql, const char *a, const char *want) {
    char *t = q1(s, sql, a);
    int ok = t && !strcmp(t, want);
    if (!ok) printf("  got %s want %s\n", t ? t : "(null)", want);
    bbf_free(t);
    return ok;
}
static void ws_scope(bbf_store *s, bbf_scope *sc) {   /* the workspace scope: brand_id "" */
    char *w = stg_sql_text(s, "SELECT id FROM workspace");
    memset(sc, 0, sizeof *sc);
    if (w) bbf_strlcpy(sc->workspace_id, w, sizeof sc->workspace_id);
    bbf_free(w);
}

/* a server Entity envelope (rev >= 2 has parent rev-1) */
static char *entity_json(const char *kind, const char *id, const char *ws, const char *brand, int64_t rev, const char *data) {
    char sha[65], buf[4096], parent[24];
    if (data) bb_jcs_sha256(data, sha); else bbf_strlcpy(sha, BB_JCS_NULL_SHA256, sizeof sha);
    if (rev > 1) snprintf(parent, sizeof parent, "%lld", (long long)(rev - 1)); else bbf_strlcpy(parent, "null", sizeof parent);
    snprintf(buf, sizeof buf, "{\"kind\":\"%s\",\"id\":\"%s\",\"workspace_id\":\"%s\",\"brand_id\":%s%s%s,\"rev\":%lld,\"parent_rev\":%s,\"sha256\":\"%s\","
             "\"created_at\":\"2026-12-09T09:00:00Z\",\"updated_at\":\"2026-12-09T09:00:00.5Z\",\"deleted_at\":%s,\"origin_device_id\":null,\"data\":%s}",
             kind, id, ws, brand ? "\"" : "", brand ? brand : "null", brand ? "\"" : "", (long long)rev, parent, sha,
             data ? "null" : "\"2026-12-09T09:00:01Z\"", data ? data : "null");
    return bbf_strdup(buf);
}

/* claims up to max ops; returns the body (owned) and the first op id */
static char *claim(bbf_store *s, const bbf_scope *sc, int max, char first[37]) {
    bbf_error e;
    char *b = bb_sync_push_begin(s, sc, bbf_unix_ms(), max, &e);
    bb_json *j = b ? bb_json_parse(b, strlen(b), NULL, 0) : NULL;
    const bb_json *ops = bb_json_get(j, "ops");
    if (first) first[0] = 0;
    if (first && ops && ops->n) bbf_strlcpy(first, bb_json_get_str(ops->v[0], "op_id"), 37);
    bb_json_free(j);
    return b;
}
/* ACKs every op of a push body exactly (in-test remote) */
static int ack_body(bbf_store *s, const bbf_scope *sc, const char *body, int64_t *seq) {
    bbf_error e;
    bb_json *j = body ? bb_json_parse(body, strlen(body), NULL, 0) : NULL;
    const bb_json *ops = bb_json_get(j, "ops");
    size_t i;
    int n = 0;
    for (i = 0; ops && i < ops->n; i++) {
        int64_t rev = 0;
        const char *sha = bb_json_get_str(ops->v[i], "sha256");
        bb_json_get_int(ops->v[i], "entity_rev", &rev);
        if (bb_outbox_ack_exact(s, sc, bb_json_get_str(ops->v[i], "op_id"), rev, sha, ++*seq, &e) == BBF_OK) n++;
        else printf("  ack: %s\n", e.message);
    }
    bb_json_free(j);
    return n;
}
static int drain(bbf_store *s, const bbf_scope *sc, int64_t *seq) {
    int total = 0;
    for (;;) {
        char *b = claim(s, sc, 100, NULL);
        int n;
        if (!b) break;
        n = ack_body(s, sc, b, seq);
        bbf_free(b);
        if (n <= 0) break;
        total += n;
    }
    return total;
}

/* ================================================================ m0006 upgrade */
static int make_v5(stg_env *v, char ws[37], char b1[37], char b2[37], char cid[37], char appr[37]) {
    bbf_error e;
    bbf_store *s;
    bbf_scope s1;
    int64_t rev = 0;
    char op[37], ref[37];
    bb_stg_test_set_target_schema(5);
    if (bbf_store_create_workspace(&v->cfg, "v5", ws, &e)) return 0;
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_store_schema_version(s) != 5) return 0;
    if (bbf_brand_create(s, "A", "fa", b1, &e) || bbf_brand_create(s, "B", "en", b2, &e)) return 0;
    stg_scope(s, b1, &s1);
    if (bbf_content_create(s, &s1, "item", cid, &rev, &e)) return 0;
    if (bbf_content_update(s, &s1, cid, rev, "{\"title\":\"item 2\"}", &rev, &e)) return 0;
    if (bbf_approval_grant(s, &s1, cid, rev, "owner", appr, &e)) return 0;
    if (bbf_content_ref_add(s, &s1, cid, rev, "transcript", "t-1", 0, ref, &e)) return 0;
    if (bbf_outbox_enqueue(s, &s1, "legacy_thing", cid, 1, "legacy.op", "{\"x\":1}", op, &e)) return 0;   /* legacy-only op */
    if (bb_sync_link(s, ACC, TEN, DEV, &e)) return 0;
    if (bb_store_set_authority(s, "admin", 1, ACC, 0, &e)) return 0;   /* R01 B-2: link alone = unknown until /me; the composition root's role */
    {
        bb_rev_ref r;
        bbf_scope sw = s1;
        if (bb_workspace_rename(s, &sw, 1, "v5 renamed", &r, op, &e)) { printf("rename: %s\n", e.message); return 0; }
    }
    bbf_store_close(s);
    bb_stg_test_set_target_schema(M6);
    return 1;
}

static const char *OPS_IDENTITY_SQL =
    "SELECT group_concat(op_id||'|'||seq||'|'||idempotency_key||'|'||payload||'|'||entity||'|'||entity_rev||'|'||COALESCE(sha256,'-')||'|'||state, ';')"
    " FROM (SELECT * FROM pending_operation ORDER BY seq) WHERE ?1 IS NOT NULL";
static const char *STEPS_SQL = "SELECT group_concat(version||':'||checksum, ',') FROM (SELECT * FROM schema_migration WHERE version<=5 ORDER BY version)"
                               " WHERE ?1 IS NOT NULL";

static void test_upgrade(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], b2[37], cid[37], appr[37];
    char *ops5 = NULL, *steps5 = NULL;
    bbf_store *s;
    if (!make_v5(v, ws, b1, b2, cid, appr)) { CHECK(0); bb_stg_test_set_target_schema(M6); return; }
    bb_stg_test_set_target_schema(5);
    s = bbf_store_open(&v->cfg, ws, &e);
    bb_stg_test_set_target_schema(M6);
    if (!s) { CHECK(0); return; }
    ops5 = q1(s, OPS_IDENTITY_SQL, "x");
    steps5 = q1(s, STEPS_SQL, "x");
    CHECK(qi(s, "SELECT count(*) FROM pending_operation WHERE entity='workspace' AND brand_id IS NOT NULL AND ?1 IS NOT NULL", "x") >= 2);
    bbf_store_close(s);

    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s && bbf_store_schema_version(s) == 6);
    if (!s) { bbf_free(ops5); bbf_free(steps5); return; }
    CHECK(stg_contains(bbf_store_open_report(s), "pre-migration backup written (v5 -> v6)"));
    {   /* every queued op keeps op_id, seq, key, payload and revision identity byte for byte */
        char *ops6 = q1(s, OPS_IDENTITY_SQL, "x"), *steps6 = q1(s, STEPS_SQL, "x");
        CHECK(ops5 && ops6 && !strcmp(ops5, ops6));
        CHECK(steps5 && steps6 && !strcmp(steps5, steps6));   /* accepted steps 1..5 unchanged */
        bbf_free(ops6); bbf_free(steps6);
    }
    /* F-3: synced workspace ops are in workspace scope; every other row keeps its brand; legacy rows untouched */
    CHECK(qi(s, "SELECT count(*) FROM pending_operation WHERE entity='workspace' AND op_kind IS NOT NULL AND brand_id IS NOT NULL AND ?1 IS NOT NULL", "x") == 0);
    CHECK(qi(s, "SELECT count(*) FROM pending_operation WHERE entity<>'workspace' AND brand_id IS NULL AND ?1 IS NOT NULL", "x") == 0);
    CHECK(qi(s, "SELECT brand_id=?1 FROM pending_operation WHERE entity='legacy_thing'", b1) == 1);
    /* F-1 effect backfill: nothing was ever handed to transport */
    CHECK(qs(s, "SELECT group_concat(DISTINCT effect) FROM pending_operation WHERE ?1 IS NOT NULL", "x", "unsent"));
    /* O-2/O-3 evidence: one digest row per content revision equal to the JCS digest of its snapshot; approval bound to
     * the entity revision of the approved content revision */
    CHECK(qi(s, "SELECT count(*) FROM content_revision WHERE content_id=?1", cid) == 2);
    CHECK(qi(s, "SELECT count(*) FROM content_revision c JOIN content_revision_meta m ON m.content_id=c.content_id AND m.rev=c.rev"
                " WHERE c.content_id=?1 AND m.snapshot_sha256=bb_jcs_sha256(c.snapshot) AND m.payload_purged=0", cid) == 2);
    CHECK(qi(s, "SELECT count(*) FROM approval_binding b JOIN entity_revision r ON r.kind='content_item' AND r.id=?1 AND r.rev=b.entity_rev"
                " AND r.sha256=b.entity_sha256 WHERE b.approval_id=(SELECT id FROM approval WHERE content_id=?1)", cid) == 1);
    CHECK(stg_sql_int(s, "PRAGMA foreign_keys") == 1);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM pragma_foreign_key_check") == 0);
    {   /* the approval record is kept; R01 B-3: on this linked store it is never reported valid (linked_approval_unavailable);
         * its binding still matches the unchanged content (checked through the binding layer) */
        bbf_scope s1;
        stg_scope(s, b1, &s1);
        CHECK(bbf_approval_check(s, &s1, appr, &e) == BBF_E_UNSUPPORTED && stg_contains(e.message, "linked_approval_unavailable"));
        bb_stg_test_linked_approval_primitives(s, 1);
        CHECK(bbf_approval_check(s, &s1, appr, &e) == BBF_OK);
        bb_stg_test_linked_approval_primitives(s, 0);
    }
    bbf_store_close(s);
    bbf_free(ops5); bbf_free(steps5);
}

static void test_interrupted(stg_env *v, const char *point) {
    bbf_error e;
    char ws[37], b1[37], b2[37], cid[37], appr[37], p[BB_STG_PATH_MAX], *ops5;
    bbf_store *s;
    if (!make_v5(v, ws, b1, b2, cid, appr)) { CHECK(0); bb_stg_test_set_target_schema(M6); return; }
    bb_stg_test_set_target_schema(5);
    s = bbf_store_open(&v->cfg, ws, &e);
    ops5 = s ? q1(s, OPS_IDENTITY_SQL, "x") : NULL;
    bbf_store_close(s);
    bb_stg_test_set_target_schema(M6);
    bb_stg_join(p, sizeof p, v->root, "wsid.txt");
    stg_write_text(p, ws);
    CHECK_EQ_INT(stg_child(g_self, "open", v->root, point), 77);
    bb_stg_test_set_target_schema(5);
    s = bbf_store_open(&v->cfg, ws, &e);
    bb_stg_test_set_target_schema(M6);
    CHECK(s && bbf_store_schema_version(s) == 5);   /* nothing of step 6 committed */
    if (s) {
        char *now = q1(s, OPS_IDENTITY_SQL, "x");
        CHECK(now && ops5 && !strcmp(now, ops5));
        CHECK(stg_sql_int(s, "SELECT count(*) FROM sqlite_master WHERE name IN ('content_revision_meta','approval_binding','pending_operation_v6')") == 0);
        bbf_free(now);
        bbf_store_close(s);
    }
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s && bbf_store_schema_version(s) == 6 && stg_sql_int(s, "PRAGMA foreign_keys") == 1);
    if (s) { char *now = q1(s, OPS_IDENTITY_SQL, "x"); CHECK(now && ops5 && !strcmp(now, ops5)); bbf_free(now); }
    bbf_store_close(s);
    bbf_free(ops5);
    printf("EVIDENCE m0006 interrupted at %s: schema stayed 5, reopen completed\n", point);
}

/* ================================================================ F-3 explicit scope */
static void test_scope(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], b2[37], op[37], *body, first[37];
    bbf_store *s;
    bbf_scope sw, s1, s2;
    bb_rev_ref r;
    int64_t seq = 0;
    CHECK(bbf_store_create_workspace(&v->cfg, "no brand", ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    ws_scope(s, &sw);
    /* a workspace with no brand links and syncs its own entity in workspace scope (no synthetic brand) */
    CHECK(bb_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(bb_store_set_authority(s, "admin", 1, ACC, 0, &e) == BBF_OK);   /* R01 B-2: link alone = unknown until /me; the composition root's role */
    CHECK(stg_sql_int(s, "SELECT count(*) FROM pending_operation WHERE entity='workspace' AND brand_id IS NULL") == 1);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM brand") == 0);
    body = claim(s, &sw, 10, first);
    CHECK(body && stg_contains(body, "\"brand_id\":null") && stg_contains(body, "\"entity\":\"workspace\""));
    CHECK(ack_body(s, &sw, body, &seq) == 1);
    bbf_free(body);
    CHECK(bb_workspace_rename(s, &sw, 1, "renamed", &r, op, &e) == BBF_OK && op[0]);
    CHECK(qi(s, "SELECT brand_id IS NULL FROM pending_operation WHERE op_id=?1", op) == 1);
    /* a brand scope is never empty-branded for brand data, and entity APIs refuse the workspace scope */
    {
        char cid[37];
        int64_t rev;
        CHECK(bbf_content_create(s, &sw, "x", cid, &rev, &e) == BBF_E_ARG);
        CHECK(bb_entity_create(s, &sw, "content_item", NULL, "{\"title\":\"x\",\"stage\":\"draft\"}", cid, &r, op, &e) == BBF_E_ARG);
    }
    /* the database rejects brand-less rows for anything but the workspace entity */
    CHECK((stg_sql_exec(s, "INSERT INTO pending_operation(op_id,seq,workspace_id,brand_id,entity,entity_id,entity_rev,kind,idempotency_key,payload,state,"
                           "created_ms,updated_ms,op_kind) SELECT '00000000-0000-4000-8000-00000000c001',999,id,NULL,'content_item',"
                           "'00000000-0000-4000-8000-00000000c002',1,'content_item.create','k-null-brand','{}','pending',0,0,'create' FROM workspace") & 0xff)
          == SQLITE_CONSTRAINT);
    /* brands arrive: brand ops ride in their own brand scope; a brand-scope push also carries the workspace's ops
     * (fixture 01 shape: the server takes the workspace op's scope from the op, not from PushRequest.brand_id) */
    CHECK(bbf_brand_create(s, "A", "fa", b1, &e) == BBF_OK && bbf_brand_create(s, "B", "en", b2, &e) == BBF_OK);
    stg_scope(s, b1, &s1); stg_scope(s, b2, &s2);
    CHECK(qi(s, "SELECT brand_id=?1 FROM pending_operation WHERE entity='brand' AND entity_id=?1", b1) == 1);
    body = claim(s, &s1, 10, NULL);
    CHECK(body && stg_contains(body, "\"brand_id\":\"") && stg_contains(body, "\"entity\":\"workspace\"") && stg_contains(body, b1));
    CHECK(!stg_contains(body, b2));   /* the other brand's op stays in its scope */
    CHECK(ack_body(s, &s1, body, &seq) == 2);
    bbf_free(body);
    /* the workspace op was claimed once: nothing left for the workspace scope */
    CHECK(bb_sync_push_begin(s, &sw, bbf_unix_ms(), 10, &e) == NULL && e.code == BBF_E_NOT_FOUND);
    /* brand-restricted access: the server answers not_found for B's brand op; only that op fails */
    {
        char res[300], st[16];
        body = claim(s, &s2, 10, first);
        CHECK(body && first[0]);
        snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"rejected\",\"problem\":{\"type\":\"about:blank\",\"title\":\"Not found\",\"status\":404,\"code\":\"not_found\"}}", first);
        CHECK(bb_sync_push_result(s, &s2, first, res, bbf_unix_ms(), 0, st, &e) == BBF_OK && !strcmp(st, "failed"));
        bbf_free(body);
    }
    /* archived brand: workspace ops still sync through the workspace scope */
    CHECK(bb_brand_set_archived(s, &s1, 1, NULL, op, &e) == BBF_OK);
    CHECK(bb_workspace_rename(s, &sw, 2, "renamed again", &r, op, &e) == BBF_OK);
    body = claim(s, &sw, 10, first);
    CHECK(body && !strcmp(first, op) && stg_contains(body, "\"brand_id\":null"));
    CHECK(ack_body(s, &sw, body, &seq) == 1);
    bbf_free(body);
    /* B's selectable brand listing still reflects the lifecycle (consumer: brand switcher) */
    body = bb_brand_list_json(s, &e);
    CHECK(body && stg_contains(body, "\"archived\":true") && stg_contains(body, "\"archived\":false"));
    bbf_free(body);
    bbf_store_close(s);
    {   /* selection: a workspace with no selectable brand never invents one */
        char ws2[37], wsr[37], brr[37];
        int fb = -1;
        CHECK(bbf_store_create_workspace(&v->cfg, "empty", ws2, &e) == BBF_OK);
        CHECK(bb_selection_set(&v->cfg, ws2, NULL, &e) == BBF_OK || e.code == BBF_E_ARG);
        if (bb_selection_restore(&v->cfg, wsr, brr, &fb, &e) == BBF_OK) CHECK(brr[0] == 0 || bb_stg_valid_id(brr));
    }
}

/* ================================================================ F-1 / F-2 */
static void conflict_on(bbf_store *s, const bbf_scope *sc, const char *op, const char *kind, const char *id, int64_t rrev, const char *rdata) {
    bbf_error e;
    char res[4000], st[16], *ent = entity_json(kind, id, sc->workspace_id, sc->brand_id, rrev, rdata);
    snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"conflict\",\"reason\":\"stale_base\",\"server_head\":%s,\"merge\":null}", op, ent);
    CHECK(bb_sync_push_result(s, sc, op, res, bbf_unix_ms(), 0, st, &e) == BBF_OK && !strcmp(st, "conflict"));
    bbf_free(ent);
}
static void first_conflict(bbf_store *s, const bbf_scope *sc, char out[37]) {
    bbf_error e;
    char *cl = bb_conflict_list_json(s, sc, 0, &e);
    bb_json *j = cl ? bb_json_parse(cl, strlen(cl), NULL, 0) : NULL;
    out[0] = 0;
    if (j && j->n) bbf_strlcpy(out, bb_json_get_str(j->v[j->n - 1], "id"), 37);
    bb_json_free(j);
    bbf_free(cl);
}

static void test_rebase(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], cid[37], op1[37], op2[37], got[37], cf[37], nop[37], *key2 = NULL, *body;
    bbf_store *s;
    bbf_scope s1;
    bb_rev_ref r1, r2, r3, rr;
    int64_t seq = 0;
    CHECK(bbf_store_create_workspace(&v->cfg, "rebase", ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "A", "fa", b1, &e)) { CHECK(0); return; }
    stg_scope(s, b1, &s1);
    CHECK(bb_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(bb_store_set_authority(s, "admin", 1, ACC, 0, &e) == BBF_OK);   /* R01 B-2: link alone = unknown until /me; the composition root's role */
    CHECK(bb_entity_create(s, &s1, "plan", NULL, "{\"title\":\"p\",\"status\":\"draft\",\"items\":[]}", cid, &r1, NULL, &e) == BBF_OK);
    drain(s, &s1, &seq);
    CHECK(bb_entity_update(s, &s1, "plan", cid, 1, r1.sha256, "{\"title\":\"p2\",\"status\":\"draft\",\"items\":[]}", &r2, op1, &e) == BBF_OK);
    CHECK(bb_entity_update(s, &s1, "plan", cid, 2, r2.sha256, "{\"title\":\"p3\",\"status\":\"draft\",\"items\":[]}", &r3, op2, &e) == BBF_OK);
    key2 = q1(s, "SELECT idempotency_key||'|'||payload||'|'||sha256 FROM pending_operation WHERE op_id=?1", op2);
    body = claim(s, &s1, 10, got);
    CHECK(!strcmp(got, op1));
    bbf_free(body);
    conflict_on(s, &s1, op1, "plan", cid, 2, "{\"title\":\"theirs\",\"status\":\"draft\",\"items\":[]}");
    first_conflict(s, &s1, cf);
    /* F-1: a later op that may have reached the server blocks the resolution until reconciled */
    CHECK(stg_sql_exec(s, "UPDATE pending_operation SET state='in_flight' WHERE state='pending' AND entity='plan'") == SQLITE_OK);
    CHECK(qs(s, "SELECT effect FROM pending_operation WHERE op_id=?1", op2, "uncertain"));
    CHECK(bb_conflict_resolve(s, &s1, cf, "keep_local", NULL, &rr, nop, &e) == BBF_E_STATE && stg_contains(e.message, "reconcile"));
    /* the database refuses to obsolete an uncertain op even through raw SQL */
    {
        char sql[200];
        snprintf(sql, sizeof sql, "UPDATE pending_operation SET state='blocked', resolution='obsolete' WHERE op_id='%s'", op2);
        CHECK((stg_sql_exec(s, sql) & 0xff) == SQLITE_CONSTRAINT);
    }
    /* the server answers the later op "blocked: earlier_op_unresolved" -> proven no effect -> obsolete is allowed */
    {
        char res[300], st[16];
        snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"blocked\",\"reason\":\"earlier_op_unresolved\",\"blocked_by\":\"%s\"}", op2, op1);
        CHECK(bb_sync_push_result(s, &s1, op2, res, bbf_unix_ms(), 0, st, &e) == BBF_OK && !strcmp(st, "blocked"));
        CHECK(qs(s, "SELECT effect FROM pending_operation WHERE op_id=?1", op2, "no_effect"));
    }
    CHECK(bb_conflict_resolve(s, &s1, cf, "keep_local", NULL, &rr, nop, &e) == BBF_OK && nop[0]);
    /* F-1 interim: obsolete = existing blocked edge + resolution, reason recorded; identity and evidence unchanged */
    CHECK(qs(s, "SELECT state||'/'||resolution||'/'||last_error FROM pending_operation WHERE op_id=?1", op2, "blocked/obsolete/" BB_STG_OBSOLETE_REASON));
    {
        char *k = q1(s, "SELECT idempotency_key||'|'||payload||'|'||sha256 FROM pending_operation WHERE op_id=?1", op2);
        CHECK(k && key2 && !strcmp(k, key2));
        bbf_free(k);
    }
    CHECK(bb_outbox_unblock(s, &s1, op2, &e) == BBF_E_STATE);
    {
        char sql[200];
        snprintf(sql, sizeof sql, "UPDATE pending_operation SET state='pending' WHERE op_id='%s'", op2);
        CHECK((stg_sql_exec(s, sql) & 0xff) == SQLITE_CONSTRAINT);
    }
    /* F-2: the replacement op has its own op-id key and the audit link; the conflicted op keeps its plain key */
    {
        char want[200];
        snprintf(want, sizeof want, "plan.update:plan:%s:3:%s", cid, nop);
        CHECK(qs(s, "SELECT idempotency_key FROM pending_operation WHERE op_id=?1", nop, want));
        CHECK(qs(s, "SELECT replaces_op_id FROM pending_operation WHERE op_id=?1", nop, op1));
        snprintf(want, sizeof want, "plan.update:plan:%s:2", cid);
        CHECK(qs(s, "SELECT idempotency_key FROM pending_operation WHERE op_id=?1", op1, want));
        snprintf(want, sizeof want, "UPDATE pending_operation SET replaces_op_id=NULL WHERE op_id='%s'", nop);
        CHECK((stg_sql_exec(s, want) & 0xff) == SQLITE_CONSTRAINT);
    }
    /* every retry carries the same key and canonical payload */
    {
        char *b1x, *b2x, res[300], st[16];
        bb_json *j1, *j2;
        b1x = claim(s, &s1, 10, got);
        CHECK(!strcmp(got, nop));
        snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"retry\",\"problem\":{\"type\":\"about:blank\",\"title\":\"x\",\"status\":503,\"code\":\"service_unavailable\"}}", nop);
        CHECK(bb_sync_push_result(s, &s1, nop, res, bbf_unix_ms(), 1, st, &e) == BBF_OK && !strcmp(st, "retry_wait"));
        b2x = claim(s, &s1, 10, got);
        j1 = b1x ? bb_json_parse(b1x, strlen(b1x), NULL, 0) : NULL;
        j2 = b2x ? bb_json_parse(b2x, strlen(b2x), NULL, 0) : NULL;
        CHECK(j1 && j2 && bb_json_equal(bb_json_get(j1, "ops"), bb_json_get(j2, "ops")));
        CHECK(ack_body(s, &s1, b2x, &seq) == 1);
        bb_json_free(j1); bb_json_free(j2); bbf_free(b1x); bbf_free(b2x);
    }
    bbf_free(key2);
    bbf_store_close(s);
}

/* ================================================================ O-4 exact ACK */
static void test_exact_ack(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], cid[37], op[37], got[37], bad[65], *body;
    bbf_store *s;
    bbf_scope s1;
    bb_rev_ref r1, r2;
    int64_t seq = 0;
    CHECK(bbf_store_create_workspace(&v->cfg, "ack", ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "A", "fa", b1, &e)) { CHECK(0); return; }
    stg_scope(s, b1, &s1);
    CHECK(bb_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(bb_store_set_authority(s, "admin", 1, ACC, 0, &e) == BBF_OK);   /* R01 B-2: link alone = unknown until /me; the composition root's role */
    drain(s, &s1, &seq);
    CHECK(bb_entity_create(s, &s1, "brief", NULL, "{\"title\":\"b\",\"body\":\"x\"}", cid, &r1, op, &e) == BBF_OK);
    body = claim(s, &s1, 1, got);
    CHECK(!strcmp(got, op));
    bbf_free(body);
    bbf_strlcpy(bad, r1.sha256, sizeof bad);
    bad[0] = bad[0] == 'a' ? 'b' : 'a';
    CHECK(bb_outbox_ack_exact(s, &s1, op, 2, r1.sha256, 1, &e) == BBF_E_CONFLICT);   /* wrong revision */
    CHECK(bb_outbox_ack_exact(s, &s1, op, 1, bad, 1, &e) == BBF_E_CONFLICT);         /* wrong digest */
    CHECK(bb_outbox_ack_exact(s, &s1, op, 1, NULL, 1, &e) == BBF_E_ARG);             /* missing digest */
    CHECK(qs(s, "SELECT state FROM pending_operation WHERE op_id=?1", op, "in_flight"));
    CHECK(bbf_outbox_ack(s, &s1, op, 1, "legacy", &e) == BBF_E_STATE);              /* legacy path: no bypass */
    CHECK(bb_outbox_ack_exact(s, &s1, op, 1, r1.sha256, 7, &e) == BBF_OK);
    CHECK(bb_outbox_ack_exact(s, &s1, op, 1, r1.sha256, 7, &e) == BBF_OK);           /* repeated: idempotent */
    CHECK(bb_outbox_ack_exact(s, &s1, op, 1, bad, 7, &e) == BBF_E_CONFLICT);         /* a different ack never rewrites */
    CHECK(qs(s, "SELECT state||'/'||effect||'/'||acked_rev||'/'||(acked_sha256=sha256)||'/'||server_seq FROM pending_operation WHERE op_id=?1", op,
             "succeeded/applied/1/1/7"));
    CHECK(qi(s, "SELECT synced_rev=1 AND synced_sha256=sha256 FROM entity_head WHERE id=?1", cid) == 1);
    /* recovery after an unknown outcome, then a tombstone (null digest) */
    CHECK(bb_entity_update(s, &s1, "brief", cid, 1, r1.sha256, "{\"title\":\"b2\",\"body\":\"y\"}", &r2, op, &e) == BBF_OK);
    body = claim(s, &s1, 1, got);
    bbf_free(body);
    CHECK(bbf_outbox_fail(s, &s1, op, BBF_OUTBOX_UNKNOWN, "no response", 0, &e) == BBF_OK);
    CHECK(qs(s, "SELECT state||'/'||effect FROM pending_operation WHERE op_id=?1", op, "unknown/uncertain"));
    CHECK(bb_outbox_ack_exact(s, &s1, op, 2, r2.sha256, 8, &e) == BBF_OK);
    CHECK(bb_entity_delete(s, &s1, "brief", cid, 2, r2.sha256, op, &e) == BBF_OK);
    body = claim(s, &s1, 1, got);
    bbf_free(body);
    CHECK(bb_outbox_ack_exact(s, &s1, op, 3, r2.sha256, 9, &e) == BBF_E_CONFLICT);   /* a tombstone has no data digest */
    CHECK(bb_outbox_ack_exact(s, &s1, op, 3, NULL, 9, &e) == BBF_OK);
    /* the database itself still refuses a non-exact success */
    CHECK(bb_entity_create(s, &s1, "brief", NULL, "{\"title\":\"c\",\"body\":\"z\"}", cid, &r1, op, &e) == BBF_OK);
    {
        char sql[300];
        snprintf(sql, sizeof sql, "UPDATE pending_operation SET state='succeeded', acked_rev=1, acked_sha256=NULL WHERE op_id='%s'", op);
        CHECK((stg_sql_exec(s, sql) & 0xff) == SQLITE_CONSTRAINT);
    }
    bbf_store_close(s);
    {   /* legitimate legacy-only use keeps working: a never-linked workspace's Phase 02 transport acks by revision */
        char w2[37], b[37], c[37], o2[37];
        bbf_scope sc;
        bbf_outbox_op o;
        int64_t rev;
        CHECK(bbf_store_create_workspace(&v->cfg, "legacy", w2, &e) == BBF_OK);
        s = bbf_store_open(&v->cfg, w2, &e);
        if (!s || bbf_brand_create(s, "L", "en", b, &e)) { CHECK(0); return; }
        stg_scope(s, b, &sc);
        CHECK(bbf_content_create(s, &sc, "x", c, &rev, &e) == BBF_OK);
        CHECK(bbf_outbox_enqueue(s, &sc, "content_item", c, 1, "entity.create", "{}", o2, &e) == BBF_OK);
        BBF_STRUCT_INIT_HEADER(o, bbf_outbox_op, 1);
        CHECK(bbf_outbox_claim(s, &sc, bbf_unix_ms(), &o, &e) == BBF_OK);
        CHECK(bbf_outbox_ack(s, &sc, o.op_id, o.entity_rev, "r", &e) == BBF_OK);
        bbf_store_close(s);
    }
}

/* ================================================================ O-2 legacy snapshot purge */
static void test_purge(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], cid[37], live[37], appr[37], ref[37], p[BB_STG_PATH_MAX], *hist;
    bbf_store *s;
    bbf_scope s1;
    int64_t rev = 0, lrev = 0;
    int n = -1;
    CHECK(bbf_store_create_workspace(&v->cfg, "purge", ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "A", "fa", b1, &e)) { CHECK(0); return; }
    stg_scope(s, b1, &s1);
    CHECK(bbf_content_create(s, &s1, "secret title", cid, &rev, &e) == BBF_OK);
    CHECK(bbf_content_update(s, &s1, cid, rev, "{\"title\":\"secret 2\"}", &rev, &e) == BBF_OK);
    CHECK(bbf_approval_grant(s, &s1, cid, rev, "owner", appr, &e) == BBF_OK);
    CHECK(bbf_content_ref_add(s, &s1, cid, rev, "export", "x-1", 0, ref, &e) == BBF_OK);
    CHECK(bbf_content_create(s, &s1, "live item", live, &lrev, &e) == BBF_OK);
    /* not tombstoned: nothing is eligible, and the database refuses a purge-marker write */
    CHECK(bb_purge_tombstoned_payloads(s, bbf_unix_ms() + 60000, &n, &e) == BBF_OK && n == 0);
    {
        char sql[300];
        snprintf(sql, sizeof sql, "UPDATE content_revision SET snapshot='{\"purged\":true}' WHERE content_id='%s'", live);
        CHECK((stg_sql_exec(s, sql) & 0xff) == SQLITE_CONSTRAINT);
        snprintf(sql, sizeof sql, "UPDATE content_revision_meta SET payload_purged=1, purged_ms=1 WHERE content_id='%s'", live);
        CHECK((stg_sql_exec(s, sql) & 0xff) == SQLITE_CONSTRAINT);
        snprintf(sql, sizeof sql, "UPDATE content_revision SET snapshot='{}' WHERE content_id='%s'", live);
        CHECK((stg_sql_exec(s, sql) & 0xff) == SQLITE_CONSTRAINT);
    }
    CHECK(bbf_content_delete(s, &s1, cid, rev, &e) == BBF_OK);
    /* cutoff before the deletion: retained */
    CHECK(bb_purge_tombstoned_payloads(s, 1, &n, &e) == BBF_OK && n == 0);
    bbf_store_close(s);
    /* interrupted purge: the child dies after marking evidence, before the snapshots change -> nothing changed */
    bb_stg_join(p, sizeof p, v->root, "wsid.txt");
    stg_write_text(p, ws);
    CHECK_EQ_INT(stg_child(g_self, "purge", v->root, "storage.purge.legacy_marked"), 77);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    CHECK(qi(s, "SELECT count(*) FROM content_revision_meta WHERE payload_purged=1 AND ?1 IS NOT NULL", "x") == 0);
    CHECK(qi(s, "SELECT count(*) FROM content_revision WHERE content_id=?1 AND snapshot LIKE '%secret%'", cid) == 3);
    CHECK(qi(s, "SELECT count(*) FROM derived_invalidation WHERE ?1 IS NOT NULL", "x") == 0);
    {
        char *before = q1(s, "SELECT group_concat(rev||':'||snapshot_sha256||':'||COALESCE(entity_sha256,'-'), ',') FROM content_revision_meta WHERE content_id=?1", cid);
        CHECK(bb_purge_tombstoned_payloads(s, bbf_unix_ms() + 60000, &n, &e) == BBF_OK && n >= 3);
        CHECK(qi(s, "SELECT count(*) FROM content_revision WHERE content_id=?1 AND snapshot='{\"purged\":true}'", cid) == 3);
        CHECK(qi(s, "SELECT count(*) FROM content_revision WHERE content_id=?1 AND snapshot LIKE '%secret%'", cid) == 0);
        CHECK(qi(s, "SELECT count(*) FROM entity_revision WHERE id=?1 AND data LIKE '%secret%'", cid) == 0);
        {   /* identity, digest and entity binding kept */
            char *after = q1(s, "SELECT group_concat(rev||':'||snapshot_sha256||':'||COALESCE(entity_sha256,'-'), ',') FROM content_revision_meta WHERE content_id=?1", cid);
            CHECK(before && after && !strcmp(before, after));
            bbf_free(after);
        }
        bbf_free(before);
    }
    CHECK(qi(s, "SELECT count(*) FROM content_revision WHERE content_id=?1 AND rev IN (1,2,3)", cid) == 3);
    CHECK(qi(s, "SELECT count(*) FROM content_revision WHERE content_id=?1", live) == 1);   /* live item untouched */
    CHECK(qi(s, "SELECT count(*) FROM content_revision WHERE content_id=?1 AND snapshot LIKE '%live item%'", live) == 1);
    /* derived references invalidated (rows stay as immutable provenance) */
    CHECK(qi(s, "SELECT count(*) FROM derived_invalidation WHERE subject='approval' AND subject_id=?1 AND reason='payload_purged'", appr) == 1);
    CHECK(qi(s, "SELECT count(*) FROM derived_invalidation WHERE subject='content_ref' AND subject_id=?1", ref) == 1);
    CHECK(qi(s, "SELECT count(*) FROM approval WHERE id=?1", appr) == 1);
    CHECK(bbf_approval_check(s, &s1, appr, &e) != BBF_OK);
    {
        char a2[37], r2[37];
        CHECK(bbf_approval_grant(s, &s1, cid, 2, "owner", a2, &e) == BBF_E_STATE);
        CHECK(bbf_content_ref_add(s, &s1, cid, 2, "export", "x-2", 0, r2, &e) == BBF_E_STATE);
    }
    /* repeated purge: nothing more */
    CHECK(bb_purge_tombstoned_payloads(s, bbf_unix_ms() + 60000, &n, &e) == BBF_OK && n == 0);
    /* no resurrection, no rewrite of the evidence */
    {
        char sql[300];
        snprintf(sql, sizeof sql, "UPDATE content_item SET deleted_ms=NULL WHERE id='%s'", cid);
        CHECK((stg_sql_exec(s, sql) & 0xff) == SQLITE_CONSTRAINT);
        snprintf(sql, sizeof sql, "UPDATE content_revision_meta SET snapshot_sha256='%064d' WHERE content_id='%s'", 0, cid);
        CHECK((stg_sql_exec(s, sql) & 0xff) == SQLITE_CONSTRAINT);
        snprintf(sql, sizeof sql, "UPDATE content_revision SET snapshot='{\"title\":\"back\"}' WHERE content_id='%s'", cid);
        CHECK((stg_sql_exec(s, sql) & 0xff) == SQLITE_CONSTRAINT);
        CHECK((stg_sql_exec(s, "DELETE FROM derived_invalidation") & 0xff) == SQLITE_CONSTRAINT);
        CHECK((stg_sql_exec(s, "DELETE FROM content_revision_meta") & 0xff) == SQLITE_CONSTRAINT);
    }
    /* revision evidence (digests) is still readable after the purge */
    hist = bb_entity_history_json(s, &s1, "content_item", cid, &e);
    CHECK(hist && stg_contains(hist, "\"sha256\":\"") && !stg_contains(hist, "secret"));
    bbf_free(hist);
    bbf_store_close(s);
}

/* linked: the tombstone is purged only after the server acknowledged it (retention boundary), also after an unknown
 * outcome is recovered; the queued delete op keeps its reconcile identity */
static void test_purge_linked(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], cid[37], op[37], got[37], *body, *req;
    bbf_store *s;
    bbf_scope s1;
    bb_rev_ref r1;
    int64_t seq = 0;
    int n = -1;
    CHECK(bbf_store_create_workspace(&v->cfg, "purge linked", ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "A", "fa", b1, &e)) { CHECK(0); return; }
    stg_scope(s, b1, &s1);
    CHECK(bb_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(bb_store_set_authority(s, "admin", 1, ACC, 0, &e) == BBF_OK);   /* R01 B-2: link alone = unknown until /me; the composition root's role */
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"linked secret\",\"stage\":\"draft\"}", cid, &r1, NULL, &e) == BBF_OK);
    drain(s, &s1, &seq);
    CHECK(bb_entity_delete(s, &s1, "content_item", cid, 1, r1.sha256, op, &e) == BBF_OK);
    body = claim(s, &s1, 1, got);
    bbf_free(body);
    CHECK(bbf_outbox_fail(s, &s1, op, BBF_OUTBOX_UNKNOWN, "lost response", 0, &e) == BBF_OK);
    CHECK(bb_purge_tombstoned_payloads(s, bbf_unix_ms() + 60000, &n, &e) == BBF_OK && n == 0);   /* not acknowledged: retained */
    req = bb_sync_reconcile_request(s, &s1, &e);
    CHECK(req && stg_contains(req, op) && stg_contains(req, "content_item.delete:content_item:"));
    bbf_free(req);
    CHECK(bb_outbox_ack_exact(s, &s1, op, 2, NULL, ++seq, &e) == BBF_OK);
    CHECK(bb_purge_tombstoned_payloads(s, bbf_unix_ms() + 60000, &n, &e) == BBF_OK && n >= 2);
    CHECK(qi(s, "SELECT count(*) FROM content_revision WHERE content_id=?1 AND snapshot LIKE '%secret%'", cid) == 0);
    CHECK(qi(s, "SELECT count(*) FROM entity_revision WHERE id=?1 AND length(sha256)=64", cid) == 2);
    bbf_store_close(s);
}

/* ================================================================ O-3 approval RevisionRef */
static void test_approval_rebase(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], cid[37], appr[37], op[37], got[37], cf[37], *body;
    bbf_store *s;
    bbf_scope s1;
    bb_rev_ref r1, rr;
    int64_t seq = 0, crev = 0;
    CHECK(bbf_store_create_workspace(&v->cfg, "approval", ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "A", "fa", b1, &e)) { CHECK(0); return; }
    stg_scope(s, b1, &s1);
    CHECK(bb_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(bb_store_set_authority(s, "admin", 1, ACC, 0, &e) == BBF_OK);   /* R01 B-2: link alone = unknown until /me; the composition root's role */
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"t\",\"stage\":\"draft\"}", cid, &r1, NULL, &e) == BBF_OK);
    drain(s, &s1, &seq);
    crev = qi(s, "SELECT rev FROM content_item WHERE id=?1", cid);
    /* R01 B-3: linked -> refused; the binding layer below is characterised on pre-R01 linked records (test hook) */
    CHECK(bbf_approval_grant(s, &s1, cid, crev, "owner", appr, &e) == BBF_E_UNSUPPORTED && appr[0] == 0);
    bb_stg_test_linked_approval_primitives(s, 1);
    CHECK(bbf_approval_grant(s, &s1, cid, crev, "owner", appr, &e) == BBF_OK);
    /* bound to the authoritative RevisionRef at grant */
    CHECK(qi(s, "SELECT b.entity_rev=h.rev AND b.entity_sha256=h.sha256 FROM approval_binding b, entity_head h WHERE b.approval_id=?1 AND h.kind='content_item'"
                " AND h.id=(SELECT content_id FROM approval WHERE id=?1)", appr) == 1);
    CHECK(bbf_approval_check(s, &s1, appr, &e) == BBF_OK);
    CHECK((stg_sql_exec(s, "UPDATE approval_binding SET entity_rev=entity_rev+1") & 0xff) == SQLITE_CONSTRAINT);
    /* a local edit conflicts; taking the remote revision changes the content: the approval is stale */
    CHECK(bb_entity_update(s, &s1, "content_item", cid, 1, r1.sha256, "{\"title\":\"mine\",\"stage\":\"draft\"}", NULL, op, &e) == BBF_OK);
    CHECK(bbf_approval_check(s, &s1, appr, &e) == BBF_E_CONFLICT);
    body = claim(s, &s1, 1, got);
    bbf_free(body);
    conflict_on(s, &s1, op, "content_item", cid, 2, "{\"title\":\"theirs\",\"stage\":\"draft\"}");
    first_conflict(s, &s1, cf);
    CHECK(bb_conflict_resolve(s, &s1, cf, "take_remote", NULL, &rr, op, &e) == BBF_OK && rr.rev == 2);
    CHECK(bbf_approval_check(s, &s1, appr, &e) == BBF_E_CONFLICT);
    /* a new approval binds the remote revision now on the head */
    crev = qi(s, "SELECT rev FROM content_item WHERE id=?1", cid);
    CHECK(bbf_approval_grant(s, &s1, cid, crev, "owner", appr, &e) == BBF_OK);
    CHECK(qi(s, "SELECT entity_rev=2 FROM approval_binding WHERE approval_id=?1", appr) == 1);
    CHECK(bbf_approval_check(s, &s1, appr, &e) == BBF_OK);
    bbf_store_close(s);
}


/* ================================================================ 1.4.0 public header (OD-1 size gates, OD-4 grant_ref/check_ref) */
static void test_public_od1_od4(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], b2[37], cid[37], appr[37], legacy[37], op[37], got[37], cf[37], *body, *j;
    bbf_store *s;
    bbf_scope s1, s2, sw;
    bbf_rev_ref r1, rr, bad, bound, small;
    bbf_pull_stats ps;
    int64_t seq = 0, crev;
    CHECK(bbf_store_create_workspace(&v->cfg, "public", ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "A", "fa", b1, &e) || bbf_brand_create(s, "B", "en", b2, &e)) { CHECK(0); return; }
    stg_scope(s, b1, &s1);
    stg_scope(s, b2, &s2);
    ws_scope(s, &sw);
    BBF_STRUCT_INIT_HEADER(r1, bbf_rev_ref, 1);
    BBF_STRUCT_INIT_HEADER(rr, bbf_rev_ref, 1);
    BBF_STRUCT_INIT_HEADER(bound, bbf_rev_ref, 1);
    BBF_STRUCT_INIT_HEADER(ps, bbf_pull_stats, 1);
    /* size gates: wrong abi / short size -> BBF_E_ARG, nothing written, outs cleared */
    small = r1; small.size = 8; small.rev = 77;
    cid[0] = op[0] = 'x';
    CHECK(bbf_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"t\",\"stage\":\"draft\"}", cid, &small, op, &e) == BBF_E_ARG);
    CHECK(small.rev == 77 && cid[0] == 0 && op[0] == 0);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM content_item") == 0);
    small.abi = 2; small.size = sizeof small;
    CHECK(bbf_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"t\",\"stage\":\"draft\"}", cid, &small, op, &e) == BBF_E_ARG);
    { bbf_pull_stats sp = ps; sp.size = 4; CHECK(bbf_sync_apply_changes(s, "{}", &sp, &e) == BBF_E_ARG); }
    /* the 1:1 rename behaves like bb_: workspace scope refused for brand data, accepted for sync */
    CHECK(bbf_entity_create(s, &sw, "content_item", NULL, "{\"title\":\"t\",\"stage\":\"draft\"}", cid, &r1, op, &e) == BBF_E_ARG && cid[0] == 0);
    CHECK(bbf_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(bb_store_set_authority(s, "admin", 1, ACC, 0, &e) == BBF_OK);   /* R01 B-2: link alone = unknown until /me; the composition root's role */
    CHECK(bbf_sync_account_check(s, ACC, &e) == BBF_OK && bbf_sync_account_check(s, TEN, &e) == BBF_E_FORBIDDEN);
    j = bbf_brand_list_json(s, &e);
    CHECK(j && stg_contains(j, b1) && stg_contains(j, b2));
    bbf_free(j);
    CHECK(bbf_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"t\",\"stage\":\"draft\"}", cid, &r1, op, &e) == BBF_OK);
    CHECK(r1.rev == 1 && strlen(r1.sha256) == 64 && strlen(op) == 36);
    drain(s, &s1, &seq);
    /* R01 B-3: linked -> grant_ref refused; the OD-4 binding checks below run on pre-R01 linked records (test hook) */
    CHECK(bbf_approval_grant_ref(s, &s1, cid, &r1, "owner", appr, &e) == BBF_E_UNSUPPORTED && appr[0] == 0);
    bb_stg_test_linked_approval_primitives(s, 1);
    /* OD-4 grant_ref: exact head only */
    bad = r1; bad.rev = 2;
    appr[0] = 'x';
    CHECK(bbf_approval_grant_ref(s, &s1, cid, &bad, "owner", appr, &e) == BBF_E_CONFLICT && appr[0] == 0);
    bad = r1; bad.sha256[0] = bad.sha256[0] == 'a' ? 'b' : 'a';
    CHECK(bbf_approval_grant_ref(s, &s1, cid, &bad, "owner", appr, &e) == BBF_E_CONFLICT && appr[0] == 0);
    CHECK(bbf_approval_grant_ref(s, &s2, cid, &r1, "owner", appr, &e) == BBF_E_FORBIDDEN);   /* brand isolation */
    CHECK(bbf_approval_grant_ref(s, &sw, cid, &r1, "owner", appr, &e) == BBF_E_ARG);
    CHECK(bbf_approval_grant_ref(s, &s1, cid, NULL, "owner", appr, &e) == BBF_E_ARG);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM approval") == 0);
    CHECK(bbf_approval_grant_ref(s, &s1, cid, &r1, "owner", appr, &e) == BBF_OK);
    CHECK(bbf_approval_check_ref(s, &s1, appr, &bound, &e) == BBF_OK && bound.rev == r1.rev && !strcmp(bound.sha256, r1.sha256));
    CHECK(bbf_approval_check(s, &s1, appr, &e) == BBF_OK);
    /* F-INT-05: a counter grant on schema >= 6 is bound by the m0006 trigger to this revision's exact RevisionRef, so it
     * passes check_ref while that ref is the head and goes stale with it; only an UNBOUND (pre-schema-6) approval never passes */
    crev = qi(s, "SELECT rev FROM content_item WHERE id=?1", cid);
    CHECK(bbf_approval_grant(s, &s1, cid, crev, "owner", legacy, &e) == BBF_OK);
    CHECK(bbf_approval_check_ref(s, &s1, legacy, &bound, &e) == BBF_OK);   /* m0006 trigger binds it: same ref */
    /* rebase: the head becomes another revision -> stale */
    CHECK(bbf_entity_update(s, &s1, "content_item", cid, 1, r1.sha256, "{\"title\":\"mine\",\"stage\":\"draft\"}", &rr, op, &e) == BBF_OK);
    CHECK(bbf_approval_check_ref(s, &s1, appr, &bound, &e) == BBF_E_CONFLICT && bound.rev == 1);
    body = claim(s, &s1, 1, got);
    bbf_free(body);
    conflict_on(s, &s1, op, "content_item", cid, 2, "{\"title\":\"theirs\",\"stage\":\"draft\"}");
    first_conflict(s, &s1, cf);
    CHECK(bbf_conflict_resolve(s, &s1, cf, "take_remote", NULL, &rr, op, &e) == BBF_OK && rr.rev == 2);
    /* same rev number as the local edit (2) but another digest: identity, not the counter, decides */
    CHECK(bbf_approval_check_ref(s, &s1, appr, &bound, &e) == BBF_E_CONFLICT);
    { bbf_rev_ref mine = rr; CHECK(bbf_approval_grant_ref(s, &s1, cid, &mine, "owner", appr, &e) == BBF_OK); }
    CHECK(bbf_approval_check_ref(s, &s1, appr, &bound, &e) == BBF_OK && bound.rev == 2 && !strcmp(bound.sha256, rr.sha256));
    CHECK(bbf_approval_revoke(s, &s1, appr, &e) == BBF_OK);
    CHECK(bbf_approval_check_ref(s, &s1, appr, &bound, &e) == BBF_E_STATE && bound.rev == 2);
    bbf_store_close(s);
}


/* ================================================================ F-INT-01 (PH03-INT02 R1): committed outs only
 * Origin: E-QA PH03-QA-INT01 OD1-05 (qa/phase03/combined-integration/tests/qa_int_storage_boundary.c on PR #61, run
 * 48399946718: "*applied = 1 after rollback"). Every count/state out names a committed result and is cleared when the
 * transaction rolls back or when COMMIT itself fails. COMMIT failure is forced with a deferred temp foreign key that a
 * temp trigger violates inside the transaction (the statement succeeds; COMMIT reports FOREIGN KEY constraint failed). */
static sqlite3 *dbh(bbf_store *s) { return (sqlite3 *)bb_stg_test_sqlite(s); }
static void commit_fault_on(bbf_store *s, const char *table) {
    char sql[512];
    sqlite3_exec(dbh(s), "CREATE TEMP TABLE IF NOT EXISTS f01_parent(id INTEGER PRIMARY KEY);"
                         "CREATE TEMP TABLE IF NOT EXISTS f01_child(p INTEGER REFERENCES f01_parent(id) DEFERRABLE INITIALLY DEFERRED);", NULL, NULL, NULL);
    snprintf(sql, sizeof sql, "CREATE TEMP TRIGGER f01_commit AFTER UPDATE ON main.%s BEGIN INSERT INTO f01_child VALUES(42); END;", table);
    CHECK(sqlite3_exec(dbh(s), sql, NULL, NULL, NULL) == SQLITE_OK);
}
static void commit_fault_off(bbf_store *s) {
    CHECK(sqlite3_exec(dbh(s), "DROP TRIGGER temp.f01_commit; DELETE FROM temp.f01_child;", NULL, NULL, NULL) == SQLITE_OK);
}
static char *page_of2(char **items, int n, const char *cursor) {
    bb_stg_buf b;
    int i;
    memset(&b, 0, sizeof b);
    bb_stg_buf_add(&b, "{\"changes\":[");
    for (i = 0; i < n; i++) { if (i) bb_stg_buf_add(&b, ","); bb_stg_buf_add(&b, items[i]); }
    bb_stg_buf_fmt(&b, "],\"next_cursor\":\"%s\",\"has_more\":false,\"server_time\":\"2026-12-09T09:00:02Z\"}", cursor);
    return bb_stg_buf_take(&b);
}
static void test_f_int_01(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], cid[37], op[37], got[37], st[16], *body, *it[3], *page;
    const char *nb = "9d9d9d9d-1111-4222-8333-444455556666";
    bbf_store *s;
    bbf_scope s1;
    bb_rev_ref r1;
    bbf_pull_stats ps;
    int64_t seq = 0;
    int n, rc;
    CHECK(bbf_store_create_workspace(&v->cfg, "f-int-01", ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "A", "fa", b1, &e)) { CHECK(0); return; }
    stg_scope(s, b1, &s1);
    CHECK(bbf_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(bb_store_set_authority(s, "admin", 1, ACC, 0, &e) == BBF_OK);   /* R01 B-2: link alone = unknown until /me; the composition root's role */
    drain(s, &s1, &seq);
    BBF_STRUCT_INIT_HEADER(ps, bbf_pull_stats, 1);

    /* (a) quarantine retry, OD1-05: two items wait for an unknown brand; the brand arrives; the 2nd apply raises */
    it[0] = entity_json("content_item", "9e9e9e9e-1111-4222-8333-444455556661", ws, nb, 1, "{\"title\":\"d1\",\"stage\":\"draft\"}");
    it[1] = entity_json("content_item", "9e9e9e9e-1111-4222-8333-444455556662", ws, nb, 1, "{\"title\":\"d2\",\"stage\":\"draft\"}");
    page = page_of2(it, 2, "c1");
    CHECK(bbf_sync_apply_changes(s, page, &ps, &e) == BBF_OK && ps.quarantined == 2);
    bbf_free(page);
    it[2] = entity_json("brand", nb, ws, nb, 1, "{\"name\":\"rb\",\"locale\":\"en\",\"archived_at\":null}");
    page = page_of2(&it[2], 1, "c2");
    CHECK(bbf_sync_apply_changes(s, page, &ps, &e) == BBF_OK);
    bbf_free(page);
    CHECK(sqlite3_exec(dbh(s), "CREATE TEMP TABLE f01_seen(x);"
                               "CREATE TEMP TRIGGER f01_mark AFTER UPDATE OF state ON main.sync_quarantine WHEN NEW.state='applied' BEGIN INSERT INTO temp.f01_seen VALUES(1); END;"
                               "CREATE TEMP TRIGGER f01_abort BEFORE UPDATE OF state ON main.sync_quarantine WHEN NEW.state='applied' AND"
                               " (SELECT count(*) FROM temp.f01_seen) >= 1 BEGIN SELECT RAISE(ABORT,'f01 fault'); END;", NULL, NULL, NULL) == SQLITE_OK);
    n = 7;
    memset(&e, 0, sizeof e);
    rc = bbf_sync_quarantine_retry(s, &n, &e);
    printf("  F-INT-01 quarantine retry (statement fault): rc=%d applied=%d msg=%s\n", rc, n, e.message);
    CHECK(rc != BBF_OK);
    CHECK(n == 0);                                                                     /* OD1-05 */
    CHECK(strstr(e.message, "not an error") == NULL && strstr(e.message, "f01 fault") != NULL);   /* the real cause is reported */
    CHECK(stg_sql_int(s, "SELECT count(*) FROM sync_quarantine WHERE state='applied'") == 0);
    CHECK(sqlite3_exec(dbh(s), "DROP TRIGGER temp.f01_abort; DROP TRIGGER temp.f01_mark; DELETE FROM temp.f01_seen;", NULL, NULL, NULL) == SQLITE_OK);
    /* quarantine retry, COMMIT failure */
    commit_fault_on(s, "sync_quarantine");
    n = 7;
    rc = bbf_sync_quarantine_retry(s, &n, &e);
    printf("  F-INT-01 quarantine retry (COMMIT fault): rc=%d applied=%d msg=%s\n", rc, n, e.message);
    CHECK(rc != BBF_OK && n == 0);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM sync_quarantine WHERE state='applied'") == 0);
    n = 7;
    CHECK(bb_sync_quarantine_retry(s, &n, &e) != BBF_OK && n == 0);                   /* internal layer too */
    commit_fault_off(s);
    n = 7;
    CHECK(bbf_sync_quarantine_retry(s, &n, &e) == BBF_OK && n == 2);                   /* control */

    /* (b) push result: a claimed op; COMMIT fails -> no state named, op still in_flight; control afterwards */
    CHECK(bbf_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"p\",\"stage\":\"draft\"}", cid, (bbf_rev_ref *)NULL, op, &e) == BBF_OK);
    body = claim(s, &s1, 1, got);
    bbf_free(body);
    CHECK(!strcmp(got, op));
    commit_fault_on(s, "pending_operation");
    memcpy(st, "garbage", 8);
    rc = bbf_sync_push_result(s, &s1, op, "{}", bbf_unix_ms(), 0, st, &e);
    printf("  F-INT-01 push_result (COMMIT fault): rc=%d state='%s' msg=%s\n", rc, st, e.message);
    CHECK(rc != BBF_OK && st[0] == 0);
    CHECK(qs(s, "SELECT state FROM pending_operation WHERE op_id=?1", op, "in_flight"));
    memcpy(st, "garbage", 8);
    CHECK(bb_sync_push_result(s, &s1, op, "{}", bbf_unix_ms(), 0, st, &e) != BBF_OK && st[0] == 0);
    commit_fault_off(s);
    CHECK(bbf_sync_push_result(s, &s1, op, "{}", bbf_unix_ms(), 0, st, &e) == BBF_OK && !strcmp(st, "unknown"));   /* control */

    /* (c) reconcile result: the op is unknown; a malformed answer records 'malformed'; COMMIT fails -> no state named */
    commit_fault_on(s, "pending_operation");
    memcpy(st, "garbage", 8);
    rc = bbf_sync_reconcile_result(s, &s1, op, "{}", st, &e);
    printf("  F-INT-01 reconcile_result (COMMIT fault): rc=%d state='%s' msg=%s\n", rc, st, e.message);
    CHECK(rc != BBF_OK && st[0] == 0);
    CHECK(qi(s, "SELECT count(*) FROM pending_operation WHERE op_id=?1 AND reconcile_state IS NOT NULL", op) == 0);
    memcpy(st, "garbage", 8);
    CHECK(bb_sync_reconcile_result(s, &s1, op, "{}", st, &e) != BBF_OK && st[0] == 0);
    commit_fault_off(s);
    CHECK(bbf_sync_reconcile_result(s, &s1, op, "{}", st, &e) == BBF_OK && !strcmp(st, "unknown"));   /* control */
    CHECK(qs(s, "SELECT state FROM pending_operation WHERE op_id=?1", op, "unknown"));

    /* (d) tombstone purge: a local (unlinked) workspace purges at once; COMMIT fails -> *purged 0, payload kept */
    bbf_store_close(s);
    CHECK(bbf_store_create_workspace(&v->cfg, "f-int-01 purge", ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "A", "fa", b1, &e)) { CHECK(0); return; }
    stg_scope(s, b1, &s1);
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"gone\",\"stage\":\"draft\"}", cid, &r1, NULL, &e) == BBF_OK);
    CHECK(bb_entity_delete(s, &s1, "content_item", cid, 1, r1.sha256, op, &e) == BBF_OK);
    commit_fault_on(s, "entity_revision");
    n = 7;
    rc = bbf_purge_tombstoned_payloads(s, bbf_unix_ms() + 60000, &n, &e);
    printf("  F-INT-01 purge (COMMIT fault): rc=%d purged=%d msg=%s\n", rc, n, e.message);
    CHECK(rc != BBF_OK && n == 0);
    CHECK(qi(s, "SELECT count(*) FROM entity_revision WHERE id=?1 AND data IS NOT NULL", cid) >= 1);
    n = 7;
    CHECK(bb_purge_tombstoned_payloads(s, bbf_unix_ms() + 60000, &n, &e) != BBF_OK && n == 0);
    commit_fault_off(s);
    n = 7;
    CHECK(bbf_purge_tombstoned_payloads(s, bbf_unix_ms() + 60000, &n, &e) == BBF_OK && n >= 1);   /* control */
    bbf_free(it[0]); bbf_free(it[1]); bbf_free(it[2]);
    bbf_store_close(s);
}

/* ================================================================ children */
static int child(int argc, char **argv) {
    stg_env v;
    char p[BB_STG_PATH_MAX], *ws = NULL;
    size_t n;
    bbf_error e;
    bbf_store *s;
    stg_env_reuse(&v, stg_arg(argc, argv, 2));
    bb_stg_join(p, sizeof p, v.root, "wsid.txt");
    if (bb_stg_read_file(p, &ws, &n, 64)) return 2;
    s = bbf_store_open(&v.cfg, ws, &e);
    if (!strcmp(argv[1], "open")) { bbf_store_close(s); return s ? 0 : 3; }
    if (!s) return 3;
    if (!strcmp(argv[1], "purge")) {
        int k = 0;
        int rc = bb_purge_tombstoned_payloads(s, bbf_unix_ms() + 60000, &k, &e);
        bbf_store_close(s);
        return rc ? 4 : 0;
    }
    return 5;
}

int main(int argc, char **argv) {
    stg_env v;
    g_self = stg_arg(argc, argv, 0) ? stg_arg(argc, argv, 0) : argv[0];
    bb_stg_test_set_target_schema(M6);
    if (argc == 3) return child(argc, argv);
    stg_env_init(&v, "m0006");
    test_upgrade(&v);
    test_interrupted(&v, "storage.migrate.v6.mid");
    test_interrupted(&v, "storage.migrate.v6.before_commit");
    test_scope(&v);
    test_rebase(&v);
    test_exact_ack(&v);
    test_purge(&v);
    test_purge_linked(&v);
    test_approval_rebase(&v);
    test_public_od1_od4(&v);
    test_f_int_01(&v);
    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_m0006");
}
