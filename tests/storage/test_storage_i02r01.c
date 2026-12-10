/* PH03-W02-I02-R01 — targeted regression suite for the QA02 blockers B-1..B-3 (FINAL-CONTENT-DOMAIN-I02-VERDICT).
 * Each QA probe QP-01..QP-03 (QA PR #83 @ 241fa0b, probes/qa_i02_probe.c) is reproduced here and must now be refused.
 *
 *  RV-*  conflict-resolution stage vectors (tests/storage/fixtures/content_resolution_vectors.json, also run by the server
 *        suite against stage_policy.resolution_gate): every row equals bb_stage_resolution_gate; file fresh
 *  R1-*  B-1 conflict resolution: a third stage no side chose and a move the server would refuse are refused with the
 *        head, outbox, conflict row, conflicting op and cached remote revision unchanged (atomic rollback of the adopt);
 *        a local side's stage reachable by a client edge, the remote stage, take_remote and merged stay valid
 *  R2-*  B-2 authority: reserved namespace refused by the public bbf_ws_setting_set (reads and app settings unaffected); link =
 *        unknown until /me; reclaim needs the unlink binding (workspace, account, device) and consent, a forged record
 *        is never honoured; future-dated set refused and a future-dated record fails closed; clock rollback fails
 *        closed until a live confirmation; a restored backup never revives an earlier authority
 *  R3-*  B-3 linked approvals: legacy and 1.4.0 grant refused, legacy and 1.4.0 check never valid
 *        (linked_approval_unavailable), approval entity create refused, history kept (no row deleted, revoke works),
 *        unlinked behaviour unchanged */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bb_stg_sync_internal.h"
#include "bb_stg_policy.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_storage_ext.h"
#include <stdlib.h>
#include <string.h>

#ifndef BB_STG_FIXTURES
#define BB_STG_FIXTURES "tests/storage/fixtures"
#endif
#ifndef BB_REPO_ROOT
#define BB_REPO_ROOT "."
#endif
#define ACC "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define ACC2 "9e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define TEN "2f3a4b5c-6d7e-4f2a-8b3c-4d5e6f7a8b9c"
#define DEV "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7a"
#define DEV2 "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7b"

static char *q1(bbf_store *s, const char *sql, const char *a) { return bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), sql, "s", a); }
static long long qi(bbf_store *s, const char *sql, const char *a) {
    char *t = q1(s, sql, a);
    long long v = t ? atoll(t) : -1;
    bbf_free(t);
    return v;
}
static void head(bbf_store *s, const char *kind, const char *id, bb_rev_ref *r) {
    bb_stg_head h;
    bb_stg_head_load(s, kind, id, &h);
    memset(r, 0, sizeof *r);
    r->rev = h.rev;
    bbf_strlcpy(r->sha256, h.sha256, sizeof r->sha256);
    bb_stg_head_free(&h);
}
static int stage_is(bbf_store *s, const char *cid, const char *want) {
    char *t = q1(s, "SELECT json_extract(data,'$.stage') FROM entity_head WHERE id=?1", cid);
    int ok = t && !strcmp(t, want);
    if (!ok) printf("  stage %s want %s\n", t ? t : "(null)", want);
    bbf_free(t);
    return ok;
}
static char *authority(bbf_store *s) { bbf_error e; return bb_store_authority_json(s, &e); }
static int auth_has(bbf_store *s, const char *needle) {
    char *j = authority(s);
    int ok = j && stg_contains(j, needle);
    if (!ok) printf("  authority %s lacks %s\n", j ? j : "(null)", needle);
    bbf_free(j);
    return ok;
}
static bbf_store *fresh(stg_env *v, const char *name, char ws[37], char b1[37], bbf_scope *s1) {
    bbf_error e;
    bbf_store *s;
    if (bbf_store_create_workspace(&v->cfg, name, ws, &e)) return NULL;
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "A", "fa", b1, &e)) return NULL;
    stg_scope(s, b1, s1);
    return s;
}
static int link_as(bbf_store *s, const char *role) {
    bbf_error e;
    if (bbf_sync_link(s, ACC, TEN, DEV, &e)) { printf("link: %s\n", e.message); return 0; }
    return bb_store_set_authority(s, role, 1, ACC, 0, &e) == BBF_OK;
}
static int ack_all(bbf_store *s, const bbf_scope *sc, int64_t *seq) {
    bbf_error e;
    char *body = bb_sync_push_begin(s, sc, bbf_unix_ms(), 100, &e);
    bb_json *j;
    const bb_json *ops;
    size_t i;
    int n = 0;
    if (!body) return 0;
    j = bb_json_parse(body, strlen(body), NULL, 0);
    ops = bb_json_get(j, "ops");
    for (i = 0; ops && i < ops->n; i++) {
        const bb_json *op = ops->v[i];
        const char *sha = bb_json_get_str(op, "sha256");
        int64_t rev = 0;
        char res[400], st[16];
        bb_json_get_int(op, "entity_rev", &rev);
        snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"accepted\",\"acked_rev\":%lld,\"acked_sha256\":%s%s%s,\"server_seq\":%lld,\"duplicate\":false}",
                 bb_json_get_str(op, "op_id"), (long long)rev, sha ? "\"" : "", sha ? sha : "null", sha ? "\"" : "", (long long)++*seq);
        if (bb_sync_push_result(s, sc, bb_json_get_str(op, "op_id"), res, bbf_unix_ms(), 0, st, &e) == BBF_OK) n++;
    }
    bb_json_free(j);
    bbf_free(body);
    return n;
}

/* ================================================================ RV: resolution vectors */
static void test_vectors(void) {
    char path[BB_STG_PATH_MAX], pol[BB_STG_PATH_MAX], sha[65], *text = NULL;
    size_t len = 0, i, n = 0, bad = 0;
    bb_json *j;
    const bb_json *g;
    bb_stg_join(path, sizeof path, BB_STG_FIXTURES, "content_resolution_vectors.json");
    CHECK(bb_stg_read_file(path, &text, &len, 1 << 20) == BBF_OK);
    j = text ? bb_json_parse(text, len, NULL, 0) : NULL;
    CHECK(j != NULL);
    if (!j) { bbf_free(text); return; }
    bb_stg_join(pol, sizeof pol, BB_REPO_ROOT, "contracts/v1/policy/state-machines.v1.json");
    CHECK(bb_stg_sha256_file(pol, sha, NULL) == BBF_OK && !strcmp(sha, bb_json_get_str(j, "policy_sha256")));   /* RV-01 fresh */
    g = bb_json_get(j, "resolution");
    for (i = 0; g && i < g->n; i++) {   /* RV-02 every row */
        const bb_json *r = g->v[i];
        const char *local, *got;
        if (!r || r->t != BB_JARR || r->n != 5) { bad++; continue; }
        local = r->v[1]->t == BB_JSTR ? r->v[1]->s : NULL;
        got = bb_stage_resolution_gate(r->v[0]->s, local, r->v[2]->s, (int)atoll(r->v[3]->num));
        if (strcmp(got, r->v[4]->s) && bad++ < 5) printf("  resolution %s/%s->%s: %s want %s\n", r->v[0]->s, local ? local : "null", r->v[2]->s, got, r->v[4]->s);
        n++;
    }
    printf("EVIDENCE RV-02 resolution vectors: %u rows, %u mismatches\n", (unsigned)n, (unsigned)bad);
    CHECK(n == 4732 && bad == 0);
    bb_json_free(j);
    bbf_free(text);
}

/* ================================================================ R1: conflict resolution (B-1, QP-01) */
typedef struct {
    bbf_store *s;
    bbf_scope sc;
    char ws[37], b1[37], cid[37], op1[37], conflict[37];
} cfx;

/* a linked item acknowledged at rev 1 (draft); the local op (rev 2) is `local_doc` written by entity update, or, when
 * local_stage is set, a canonical stage_set to it; the server answers conflict with rev 2 = remote_doc */
static int conflict_fixture(stg_env *v, cfx *c, const char *name, const char *local_doc, const char *local_stage, const char *remote_doc) {
    bbf_error e;
    bb_rev_ref r1, r2;
    char st[16], res[3000], sha[65], *cl, *b;
    int64_t seq = 0;
    memset(c, 0, sizeof *c);
    c->s = fresh(v, name, c->ws, c->b1, &c->sc);
    if (!c->s || !link_as(c->s, "owner")) return 0;
    if (bb_entity_create(c->s, &c->sc, "content_item", NULL, "{\"title\":\"base\",\"stage\":\"draft\",\"tags\":[]}", c->cid, &r1, NULL, &e)) return 0;
    ack_all(c->s, &c->sc, &seq);
    if (local_stage) {
        if (bb_content_stage_set(c->s, &c->sc, c->cid, r1.rev, r1.sha256, local_stage, &r2, c->op1, &e)) { printf("stage_set: %s\n", e.message); return 0; }
    } else if (bb_entity_update(c->s, &c->sc, "content_item", c->cid, r1.rev, r1.sha256, local_doc, &r2, c->op1, &e)) { printf("update: %s\n", e.message); return 0; }
    b = bb_sync_push_begin(c->s, &c->sc, bbf_unix_ms(), 1, &e);
    bbf_free(b);
    bb_jcs_sha256(remote_doc, sha);
    snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"conflict\",\"reason\":\"stale_base\",\"server_head\":{\"kind\":\"content_item\",\"id\":\"%s\",\"workspace_id\":\"%s\","
             "\"brand_id\":\"%s\",\"rev\":2,\"parent_rev\":1,\"sha256\":\"%s\",\"created_at\":\"2026-12-09T09:00:00Z\",\"updated_at\":\"2026-12-09T09:00:00.5Z\",\"deleted_at\":null,"
             "\"origin_device_id\":null,\"data\":%s},\"merge\":null}", c->op1, c->cid, c->ws, c->b1, sha, remote_doc);
    if (bb_sync_push_result(c->s, &c->sc, c->op1, res, bbf_unix_ms(), 0, st, &e) || strcmp(st, "conflict")) { printf("push_result: %s %s\n", st, e.message); return 0; }
    cl = bb_conflict_list_json(c->s, &c->sc, 0, &e);
    {
        bb_json *j = cl ? bb_json_parse(cl, strlen(cl), NULL, 0) : NULL;
        bbf_strlcpy(c->conflict, j && j->n ? bb_json_get_str(j->v[0], "id") : "", 37);
        bb_json_free(j);
    }
    bbf_free(cl);
    return c->conflict[0] != 0;
}

/* every durable record a refused resolution must leave untouched */
static char *snapshot(cfx *c) {
    return stg_sql_text(c->s, "SELECT (SELECT rev || ':' || sha256 || ':' || json_extract(data,'$.stage') FROM entity_head WHERE kind='content_item')"
                              " || '|' || (SELECT count(*) FROM entity_revision) || '|' || (SELECT group_concat(op_id || ':' || state || ':' || COALESCE(resolution,'-'), ',')"
                              " FROM (SELECT * FROM pending_operation ORDER BY seq)) || '|' || (SELECT group_concat(id || ':' || COALESCE(resolved_ms,0) || ':'"
                              " || remote_rev || ':' || remote_sha256, ',') FROM conflict) || '|' || (SELECT count(*) FROM remote_revision)");
}

static void refused_unchanged(cfx *c, const char *resolution, const char *doc, const char *code, const char *label) {
    bbf_error e;
    bb_rev_ref out;
    char nop[37] = "x", *before = snapshot(c), *after;
    int rc = bb_conflict_resolve(c->s, &c->sc, c->conflict, resolution, doc, &out, nop, &e);
    after = snapshot(c);
    printf("EVIDENCE %s: rc=%d %s\n", label, rc, rc ? e.message : "ACCEPTED");
    CHECK(rc != BBF_OK && (!code[0] || (rc == BBF_E_STATE && stg_contains(e.message, code))) && nop[0] == 0);
    CHECK(before && after && !strcmp(before, after));
    if (before && after && strcmp(before, after)) printf("  before %s\n  after  %s\n", before, after);
    bbf_free(before);
    bbf_free(after);
}

static void test_resolution(stg_env *v) {
    bbf_error e;
    bb_rev_ref out;
    char nop[37];
    cfx c;
    /* R1-01 (QP-01a/b): both sides draft; a resolution document that is approved, or review (a third stage) */
    if (!conflict_fixture(v, &c, "r1-01", "{\"title\":\"mine\",\"stage\":\"draft\",\"tags\":[]}", NULL, "{\"title\":\"base\",\"stage\":\"draft\",\"tags\":[\"x\"]}")) { CHECK(0); return; }
    CHECK(stage_is(c.s, c.cid, "draft"));
    refused_unchanged(&c, "keep_local", "{\"title\":\"mine\",\"stage\":\"approved\",\"tags\":[]}", "approval_required", "R1-01a QP-01a keep_local -> approved");
    refused_unchanged(&c, "keep_local", "{\"title\":\"mine\",\"stage\":\"review\",\"tags\":[]}", "not_an_edge", "R1-01b QP-01b keep_local document stage review (both sides draft)");
    refused_unchanged(&c, "keep_local", "{\"title\":\"mine\",\"stage\":\"scripting\",\"tags\":[]}", "not_an_edge", "R1-01c keep_local document stage scripting (an edge, but no side's stage)");
    refused_unchanged(&c, "merged", "{\"title\":\"mine\",\"stage\":\"planned\",\"tags\":[\"x\"]}", "", "R1-01d merged with a third stage");
    /* both records survive the refusals: the same conflict then resolves validly (keep_local, remote stage kept) */
    CHECK(bb_conflict_resolve(c.s, &c.sc, c.conflict, "keep_local", "{\"title\":\"mine\",\"stage\":\"draft\",\"tags\":[]}", &out, nop, &e) == BBF_OK && strlen(nop) == 36);
    CHECK(stage_is(c.s, c.cid, "draft") && out.rev == 3);
    CHECK(qi(c.s, "SELECT count(*) FROM conflict WHERE id=?1 AND resolved_ms IS NOT NULL AND resolution='keep_local'", c.conflict) == 1);
    bbf_store_close(c.s);

    /* R1-02 the local side moved draft -> scripting (canonical edge), the server changed a tag: keeping the local stage
     * is a client edge from the remote stage (draft -> scripting) and is accepted, by default and with a document */
    if (!conflict_fixture(v, &c, "r1-02", NULL, "scripting", "{\"title\":\"base\",\"stage\":\"draft\",\"tags\":[\"x\"]}")) { CHECK(0); return; }
    CHECK(bb_conflict_resolve(c.s, &c.sc, c.conflict, "keep_local", NULL, &out, nop, &e) == BBF_OK && stage_is(c.s, c.cid, "scripting"));
    CHECK(qi(c.s, "SELECT count(*) FROM pending_operation WHERE op_id=?1 AND base_rev=2 AND state='pending'", nop) == 1);
    printf("EVIDENCE R1-02 keep_local (local scripting, remote draft): rc=0 head stage scripting, new op based on remote rev 2\n");
    bbf_store_close(c.s);
    if (!conflict_fixture(v, &c, "r1-02b", NULL, "scripting", "{\"title\":\"base\",\"stage\":\"draft\",\"tags\":[\"x\"]}")) { CHECK(0); return; }
    CHECK(bb_conflict_resolve(c.s, &c.sc, c.conflict, "keep_local", "{\"title\":\"base\",\"stage\":\"scripting\",\"tags\":[\"x\"]}", &out, nop, &e) == BBF_OK);
    CHECK(stage_is(c.s, c.cid, "scripting"));
    bbf_store_close(c.s);

    /* R1-03 not representable: the server moved the item to editing while the local op kept draft. editing -> draft is no
     * client edge: the server would refuse the resolution op (not_an_edge), so it is refused natively before anything is
     * written (the adopt of the remote head is rolled back with it); take_remote stays valid */
    if (!conflict_fixture(v, &c, "r1-03", "{\"title\":\"mine\",\"stage\":\"draft\",\"tags\":[]}", NULL, "{\"title\":\"base\",\"stage\":\"editing\",\"tags\":[]}")) { CHECK(0); return; }
    refused_unchanged(&c, "keep_local", NULL, "not_an_edge", "R1-03a keep_local default (local draft, remote editing)");
    refused_unchanged(&c, "keep_local", "{\"title\":\"mine\",\"stage\":\"draft\",\"tags\":[]}", "not_an_edge", "R1-03b keep_local document draft (remote editing)");
    refused_unchanged(&c, "keep_local", "{\"title\":\"mine\",\"stage\":\"review\",\"tags\":[]}", "not_an_edge", "R1-03c keep_local document review (third stage, edge from editing)");
    CHECK(bb_conflict_resolve(c.s, &c.sc, c.conflict, "keep_local", "{\"title\":\"mine\",\"stage\":\"editing\",\"tags\":[]}", &out, nop, &e) == BBF_OK);
    CHECK(stage_is(c.s, c.cid, "editing"));
    bbf_store_close(c.s);
    if (!conflict_fixture(v, &c, "r1-03b", "{\"title\":\"mine\",\"stage\":\"draft\",\"tags\":[]}", NULL, "{\"title\":\"base\",\"stage\":\"editing\",\"tags\":[]}")) { CHECK(0); return; }
    CHECK(bb_conflict_resolve(c.s, &c.sc, c.conflict, "take_remote", NULL, &out, nop, &e) == BBF_OK && stage_is(c.s, c.cid, "editing") && out.rev == 2);
    bbf_store_close(c.s);

    /* R1-04 a later local revision (the local head) is a local side too: op rev 2 draft->planned conflicts, the user then
     * moved planned -> scripting locally (rev 3, unsent); keep_local keeps scripting, a client edge from the remote draft */
    if (!conflict_fixture(v, &c, "r1-04", NULL, "planned", "{\"title\":\"base\",\"stage\":\"draft\",\"tags\":[\"x\"]}")) { CHECK(0); return; }
    {
        bb_rev_ref h;
        head(c.s, "content_item", c.cid, &h);
        CHECK(bb_content_stage_set(c.s, &c.sc, c.cid, h.rev, h.sha256, "scripting", &h, NULL, &e) == BBF_OK);
    }
    CHECK(bb_conflict_resolve(c.s, &c.sc, c.conflict, "keep_local", NULL, &out, nop, &e) == BBF_OK && stage_is(c.s, c.cid, "scripting"));
    bbf_store_close(c.s);
}

/* ================================================================ R2: authority integrity (B-2, QP-02) */
static void test_authority(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], cid[37], rec[600], *j, path[BB_STG_PATH_MAX];
    bbf_scope s1;
    bb_rev_ref r, o2;
    long long n0;
    bbf_store *s = fresh(v, "r2", ws, b1, &s1);
    if (!s) { CHECK(0); return; }
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"x\",\"stage\":\"draft\"}", cid, &r, NULL, &e) == BBF_OK);
    /* R2-01 link alone: unknown/read-only until /me (awaiting_membership) */
    CHECK(bbf_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(auth_has(s, "\"reason\":\"awaiting_membership\"") && auth_has(s, "\"actions\":[\"read\"]"));
    head(s, "content_item", cid, &r);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, r.rev, r.sha256, "{\"title\":\"early\",\"stage\":\"draft\"}", &o2, NULL, &e) == BBF_E_FORBIDDEN);
    CHECK(bb_store_set_authority(s, "viewer", 0, ACC, 0, &e) == BBF_OK);
    /* R2-02 (QP-02a) the public setting writer refuses the reserved namespace; the record is unchanged */
    j = q1(s, "SELECT v FROM workspace_setting WHERE k=?1", "authority/v1");
    snprintf(rec, sizeof rec, "{\"account_id\":\"%s\",\"tenant_id\":\"%s\",\"device_id\":\"%s\",\"role\":\"owner\",\"basis\":\"linked_cached\",\"as_of_ms\":%lld}",
             ACC, TEN, DEV, (long long)bbf_unix_ms() + 3650LL * 86400000LL);
    {
        int rc = bbf_ws_setting_set(s, "authority/v1", rec, &e);
        printf("EVIDENCE R2-02 QP-02a viewer bbf_ws_setting_set(authority/v1, owner +10y): rc=%d %s\n", rc, e.message);
        CHECK(rc == BBF_E_FORBIDDEN && stg_contains(e.message, "reserved_setting"));
    }
    CHECK(bbf_ws_setting_set(s, "authority/clock", "{\"hw_ms\":1}", &e) == BBF_E_FORBIDDEN);
    CHECK(bbf_ws_setting_set(s, "authority/", "x", &e) == BBF_E_FORBIDDEN);
    {
        char *k = q1(s, "SELECT v FROM workspace_setting WHERE k=?1", "authority/v1");
        CHECK(j && k && !strcmp(j, k));
        bbf_free(k);
    }
    bbf_free(j);
    CHECK(auth_has(s, "\"role\":\"viewer\""));
    head(s, "content_item", cid, &r);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, r.rev, r.sha256, "{\"title\":\"forged\",\"stage\":\"draft\"}", &o2, NULL, &e) == BBF_E_FORBIDDEN);
    CHECK(bbf_ws_setting_set(s, "app.default_brand", b1, &e) == BBF_OK);   /* Phase 02 app settings: behaviour unchanged (G-02 O-1) */
    CHECK(bbf_ws_setting_set(s, "Authority/v1", "x", &e) == BBF_OK);       /* a different key: never read as authority */
    CHECK(auth_has(s, "\"role\":\"viewer\""));
    {   /* R2-02b reads stay public and unchanged: the reserved record is readable, only writes are reserved */
        char *g = bbf_ws_setting_get(s, "authority/v1", NULL);
        CHECK(g && stg_contains(g, "\"role\":\"viewer\"") && stg_contains(g, ACC));
        bbf_free(g);
    }

    /* R2-03 future-dated: refused when set; a future-dated record (written outside storage) fails closed */
    CHECK(bb_store_set_authority(s, "owner", 0, ACC, bbf_unix_ms() + 3600000, &e) == BBF_E_ARG && stg_contains(e.message, "future_dated"));
    CHECK(auth_has(s, "\"role\":\"viewer\""));
    CHECK(bb_store_set_authority(s, "owner", 0, ACC, 0, &e) == BBF_OK);
    snprintf(rec, sizeof rec, "UPDATE workspace_setting SET v=json_set(v,'$.as_of_ms',%lld) WHERE k='authority/v1'", (long long)bbf_unix_ms() + 86400000LL);
    CHECK(stg_sql_exec(s, rec) == 0);
    CHECK(auth_has(s, "\"reason\":\"future_dated\""));
    head(s, "content_item", cid, &r);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, r.rev, r.sha256, "{\"title\":\"f\",\"stage\":\"draft\"}", &o2, NULL, &e) == BBF_E_FORBIDDEN && stg_contains(e.message, "future_dated"));
    printf("EVIDENCE R2-03 future-dated record: %s\n", e.message);

    /* R2-04 clock rollback: the device clock now reads a day before a time it already reported with this cached authority */
    CHECK(bb_store_set_authority(s, "owner", 0, ACC, 0, &e) == BBF_OK);
    head(s, "content_item", cid, &r);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, r.rev, r.sha256, "{\"title\":\"cached\",\"stage\":\"draft\"}", &r, NULL, &e) == BBF_OK);
    CHECK(qi(s, "SELECT json_extract(v,'$.hw_ms') > 0 FROM workspace_setting WHERE k=?1", "authority/clock") == 1);
    snprintf(rec, sizeof rec, "UPDATE workspace_setting SET v=json_set(v,'$.hw_ms',%lld) WHERE k='authority/clock'", (long long)bbf_unix_ms() + 86400000LL);
    CHECK(stg_sql_exec(s, rec) == 0);
    n0 = stg_sql_int(s, "SELECT count(*) FROM entity_revision");
    CHECK(bb_entity_update(s, &s1, "content_item", cid, r.rev, r.sha256, "{\"title\":\"rolled\",\"stage\":\"draft\"}", &o2, NULL, &e) == BBF_E_FORBIDDEN && stg_contains(e.message, "clock_rollback"));
    printf("EVIDENCE R2-04 clock rollback: %s\n", e.message);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM entity_revision") == n0);
    CHECK(bb_store_set_authority(s, "owner", 0, ACC, 0, &e) == BBF_OK && auth_has(s, "\"reason\":\"clock_rollback\""));   /* a cached re-set does not clear it */
    CHECK(bb_store_set_authority(s, "owner", 1, ACC, 0, &e) == BBF_OK);   /* a live server confirmation re-anchors */
    CHECK(bb_entity_update(s, &s1, "content_item", cid, r.rev, r.sha256, "{\"title\":\"live\",\"stage\":\"draft\"}", &r, NULL, &e) == BBF_OK);
    bbf_store_close(s);
    s = bbf_store_open(&v->cfg, ws, &e);   /* new session: cached again, clock consistent */
    if (!s) { CHECK(0); return; }
    CHECK(auth_has(s, "\"basis\":\"linked_cached\""));

    /* R2-05 a restored backup never revives an earlier authority */
    CHECK(bb_stg_join(path, sizeof path, v->root, "r2-backup.db") == 0);
    CHECK(bbf_store_backup(s, path, &e) == BBF_OK);   /* backup taken while owner */
    CHECK(bb_store_set_authority(s, "viewer", 1, ACC, 0, &e) == BBF_OK);   /* later demoted */
    bbf_store_close(s);
    CHECK(bbf_store_restore(&v->cfg, ws, path, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    CHECK(auth_has(s, "\"basis\":\"unknown\"") && auth_has(s, "\"reason\":\"no_authority\""));
    CHECK(qi(s, "SELECT count(*) FROM workspace_setting WHERE substr(k,1,10)=?1", "authority/") == 0);
    CHECK(qi(s, "SELECT count(*) FROM workspace_setting WHERE k=?1", "app.default_brand") == 1);   /* nothing else changes */
    printf("EVIDENCE R2-05 restored backup: authority unknown/no_authority (not the backup's owner)\n");

    /* R2-06 (QP-02b) unlinked: the public writer cannot reclaim; a forged or mis-bound record is never honoured; the
     * reclaim needs the unlinked account on its device and consent */
    CHECK(stg_sql_exec(s, "UPDATE sync_state SET link_state='unlinked'") == 0);
    CHECK(bbf_ws_setting_set(s, "authority/v1", "{\"basis\":\"local_owner_reclaimed\"}", &e) == BBF_E_FORBIDDEN);
    CHECK(auth_has(s, "\"reason\":\"unlink_unconfirmed\""));
    CHECK(stg_sql_exec(s, "INSERT OR REPLACE INTO workspace_setting VALUES('authority/v1','{\"basis\":\"local_owner_reclaimed\"}',1)") == 0);
    CHECK(auth_has(s, "\"reason\":\"unlink_unconfirmed\""));   /* QP-02b record without binding */
    CHECK(bb_store_authority_reclaim_local(s, ACC2, DEV, 1, &e) == BBF_E_FORBIDDEN);
    CHECK(bb_store_authority_reclaim_local(s, ACC, DEV2, 1, &e) == BBF_E_FORBIDDEN);
    CHECK(bb_store_authority_reclaim_local(s, ACC, DEV, 0, &e) == BBF_E_STATE);
    CHECK(auth_has(s, "\"reason\":\"unlink_unconfirmed\""));
    CHECK(bb_store_authority_reclaim_local(s, ACC, DEV, 1, &e) == BBF_OK);
    CHECK(auth_has(s, "\"basis\":\"local_owner\""));
    CHECK(stg_sql_exec(s, "UPDATE workspace_setting SET v=json_set(v,'$.workspace_id','00000000-0000-4000-8000-000000000000') WHERE k='authority/v1'") == 0);
    CHECK(auth_has(s, "\"reason\":\"unlink_unconfirmed\""));   /* another workspace's consent is not this one's */
    CHECK(bb_store_authority_reclaim_local(s, ACC, DEV, 1, &e) == BBF_OK);
    CHECK(stg_sql_exec(s, "UPDATE sync_state SET device_id='" DEV2 "'") == 0);
    CHECK(auth_has(s, "\"reason\":\"unlink_unconfirmed\""));   /* binding re-validated against the unlink record */
    CHECK(stg_sql_exec(s, "UPDATE sync_state SET device_id='" DEV "'") == 0);
    head(s, "content_item", cid, &r);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, r.rev, r.sha256, "{\"title\":\"mine again\",\"stage\":\"draft\"}", &o2, NULL, &e) == BBF_OK);
    printf("EVIDENCE R2-06 QP-02b reclaim: only bound + consented\n");
    bbf_store_close(s);
}

/* ================================================================ R3: linked approvals (B-3, QP-03) */
static void test_linked_approval(stg_env *v) {
    static const char *const TO_REVIEW[] = {"scripting", "pre_production", "filming", "editing", "review", NULL};
    bbf_error e;
    char ws[37], b1[37], cid[37], aid[37], aid2[37], eid[37], *j, *hist0, *hist1;
    bbf_scope s1;
    bb_rev_ref r;
    bbf_rev_ref rr, bound;
    int i, rc;
    int64_t crev;
    bbf_store *s = fresh(v, "r3", ws, b1, &s1);
    if (!s) { CHECK(0); return; }
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"x\",\"stage\":\"draft\"}", cid, &r, NULL, &e) == BBF_OK);
    for (i = 0; TO_REVIEW[i]; i++) { head(s, "content_item", cid, &r); CHECK(bb_content_stage_set(s, &s1, cid, r.rev, r.sha256, TO_REVIEW[i], &r, NULL, &e) == BBF_OK); }
    /* R3-01 (QP-03a) unlinked: unchanged provenance-primitive semantics */
    head(s, "content_item", cid, &r);
    memset(&rr, 0, sizeof rr); rr.abi = 1; rr.size = sizeof rr; rr.rev = r.rev; bbf_strlcpy(rr.sha256, r.sha256, sizeof rr.sha256);
    memset(&bound, 0, sizeof bound); bound.abi = 1; bound.size = sizeof bound;
    CHECK(bbf_approval_grant_ref(s, &s1, cid, &rr, "owner", aid, &e) == BBF_OK && bbf_approval_check_ref(s, &s1, aid, &bound, &e) == BBF_OK);
    crev = qi(s, "SELECT rev FROM content_item WHERE id=?1", cid);
    CHECK(bbf_approval_check(s, &s1, aid, &e) == BBF_OK);
    /* R3-02 linked (as admin, who holds approve): every grant refused, nothing written or queued */
    CHECK(link_as(s, "admin"));
    hist0 = stg_sql_text(s, "SELECT group_concat(id || ':' || COALESCE(revoked_ms,0), ',') FROM approval");
    {
        long long ops0 = stg_sql_int(s, "SELECT count(*) FROM pending_operation");
        rc = bbf_approval_grant_ref(s, &s1, cid, &rr, "admin", aid2, &e);
        printf("EVIDENCE R3-02 QP-03b linked bbf_approval_grant_ref: rc=%d %s\n", rc, e.message);
        CHECK(rc == BBF_E_UNSUPPORTED && stg_contains(e.message, "linked_approval_unavailable") && aid2[0] == 0);
        rc = bbf_approval_grant(s, &s1, cid, crev, "admin", aid2, &e);
        printf("EVIDENCE R3-02 QP-03c linked legacy bbf_approval_grant: rc=%d %s\n", rc, e.message);
        CHECK(rc == BBF_E_UNSUPPORTED && stg_contains(e.message, "linked_approval_unavailable") && aid2[0] == 0);
        {
            char doc[400];
            snprintf(doc, sizeof doc, "{\"target\":{\"kind\":\"content_item\",\"id\":\"%s\",\"rev\":%lld,\"sha256\":\"%s\"},\"approver\":{\"label\":\"Owner\"},"
                                      "\"granted_at\":\"2026-12-10T17:00:00Z\",\"revoked_at\":null}", cid, (long long)r.rev, r.sha256);
            rc = bbf_entity_create(s, &s1, "approval", NULL, doc, eid, &rr, NULL, &e);
            printf("EVIDENCE R3-02 linked approval entity create: rc=%d %s\n", rc, e.message);
            CHECK(rc == BBF_E_UNSUPPORTED && stg_contains(e.message, "linked_approval_unavailable"));
            rr.rev = r.rev; bbf_strlcpy(rr.sha256, r.sha256, sizeof rr.sha256);
        }
        CHECK(stg_sql_int(s, "SELECT count(*) FROM pending_operation") == ops0);
    }
    /* R3-03 the existing approval is never valid while linked, through either check; its bound ref is still reported */
    rc = bbf_approval_check_ref(s, &s1, aid, &bound, &e);
    printf("EVIDENCE R3-03 linked bbf_approval_check_ref(existing): rc=%d %s bound rev %lld\n", rc, e.message, (long long)bound.rev);
    CHECK(rc == BBF_E_UNSUPPORTED && stg_contains(e.message, "linked_approval_unavailable") && bound.rev == r.rev);
    rc = bbf_approval_check(s, &s1, aid, &e);
    printf("EVIDENCE R3-03 linked legacy bbf_approval_check(existing): rc=%d %s\n", rc, e.message);
    CHECK(rc == BBF_E_UNSUPPORTED && stg_contains(e.message, "linked_approval_unavailable"));
    j = bb_content_approval_state_json(s, &s1, cid, &e);
    printf("EVIDENCE R3-03 approval_state %s\n", j ? j : "?");
    CHECK(j && stg_contains(j, "\"effective\":false") && stg_contains(j, "\"state\":\"linked_approval_unavailable\"") && stg_contains(j, aid));
    bbf_free(j);
    /* R3-04 history preserved: no approval deleted; revocation remains available and recorded */
    hist1 = stg_sql_text(s, "SELECT group_concat(id || ':' || COALESCE(revoked_ms,0), ',') FROM approval");
    CHECK(hist0 && hist1 && !strcmp(hist0, hist1) && stg_contains(hist1, aid));
    bbf_free(hist0); bbf_free(hist1);
    CHECK(bbf_approval_revoke(s, &s1, aid, &e) == BBF_OK);
    CHECK(qi(s, "SELECT count(*) FROM approval WHERE id=?1 AND revoked_ms IS NOT NULL", aid) == 1);
    j = bb_content_approval_state_json(s, &s1, cid, &e);
    CHECK(j && stg_contains(j, "\"state\":\"revoked\""));
    bbf_free(j);
    bbf_store_close(s);
}

int main(int argc, char **argv) {
    stg_env v;
    (void)argc; (void)argv;
    bb_stg_test_set_target_schema(0);
    stg_env_init(&v, "i02r01");
    test_vectors();
    test_resolution(&v);
    test_authority(&v);
    test_linked_approval(&v);
    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_i02r01");
}
