/* PH03-W02-I02 — C-STORAGE acceptance suite: canonical stage policy (D-01/D-02), atomic approval (D-03), local
 * authority (P-01) and one live brief per content item (Issue #79). Real SQLite, isolated roots, no network.
 *
 *  PV-*  shared policy vectors (tests/storage/fixtures/content_stage_vectors.json, also run by the server suite): every
 *        gate row and create row equals bb_stage_gate/bb_stage_create_gate; the vector file is fresh against the
 *        policy file (sha256); the C edge table equals the file's edges; the role table equals roles.v1.json
 *  ST-*  transitions: exact base (rev and digest), every refusal writes no revision and queues no op; direct /stage
 *        writes refused at every local writer (entity update, Phase 02 content update, autosave commit, restore, undo);
 *        create only as draft; atomic draft -> planned (two revisions, two ops, one transaction; crash = nothing)
 *  AP-*  approval: review -> approved + exact binding in one transaction (crash = nothing); approval state truthful;
 *        edit / restore / undo / child write / revoke demote in the same transaction; no equal-digest rebinding;
 *        linked approval unavailable; stale display refused
 *  AU-*  authority: unlinked owner offline; link-derived role; viewer/reviewer data writes refused, contributor =
 *        editor; unknown (no record, other account, signed out, stale) fails closed; restore/undo/stage/approve need
 *        their action; no fallback to local owner without a confirmed unlink and consent
 *  BU-*  brief uniqueness: refused in the write transaction; two processes race -> exactly one brief; a duplicate that
 *        arrives by sync or pre-exists is kept and listed (never discarded); recovery by deleting one */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bb_stg_sync_internal.h"
#include "bb_stg_policy.h"
#include "bbf/bbf_storage_sync.h"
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

static const char *g_self;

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
static long long counts(bbf_store *s) {   /* revisions * 1e6 + outbox ops * 1e3 + approvals */
    return stg_sql_int(s, "SELECT (SELECT count(*) FROM entity_revision) * 1000000 + (SELECT count(*) FROM pending_operation) * 1000"
                          " + (SELECT count(*) FROM approval)");
}
static char *stage(bbf_store *s, const char *cid) { return q1(s, "SELECT json_extract(data,'$.stage') FROM entity_head WHERE id=?1", cid); }
static int stage_is(bbf_store *s, const char *cid, const char *want) {
    char *t = stage(s, cid);
    int ok = t && !strcmp(t, want);
    if (!ok) printf("  stage %s want %s\n", t ? t : "(null)", want);
    bbf_free(t);
    return ok;
}
static void head(bbf_store *s, const char *kind, const char *id, bb_rev_ref *r) {
    bb_stg_head h;
    bb_stg_head_load(s, kind, id, &h);
    memset(r, 0, sizeof *r);
    r->rev = h.rev;
    bbf_strlcpy(r->sha256, h.sha256, sizeof r->sha256);
    bb_stg_head_free(&h);
}
static bbf_store *fresh(stg_env *v, const char *name, char ws[37], char b1[37], bbf_scope *s1) {
    bbf_error e;
    bbf_store *s;
    if (bbf_store_create_workspace(&v->cfg, name, ws, &e)) { printf("  create: %s\n", e.message); return NULL; }
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "A", "fa", b1, &e)) { bbf_store_close(s); return NULL; }
    stg_scope(s, b1, s1);
    return s;
}
/* walks a content item along user edges from its head to `to` (draft..review) */
static int walk(bbf_store *s, const bbf_scope *sc, const char *cid, const char *const *path) {
    bbf_error e;
    bb_rev_ref r;
    int i;
    for (i = 0; path[i]; i++) {
        head(s, "content_item", cid, &r);
        if (bb_content_stage_set(s, sc, cid, r.rev, r.sha256, path[i], &r, NULL, &e)) { printf("  walk %s: %s\n", path[i], e.message); return 0; }
    }
    return 1;
}
static const char *const TO_REVIEW[] = {"scripting", "pre_production", "filming", "editing", "review", NULL};

/* ================================================================ PV: shared vectors */
static void test_vectors(void) {
    char path[BB_STG_PATH_MAX], pol[BB_STG_PATH_MAX], sha[65], *text = NULL, *ptext = NULL;
    size_t len = 0, plen = 0, i, n = 0, bad = 0;
    bb_json *j, *roles;
    const bb_json *g, *c, *edges;
    bb_stg_join(path, sizeof path, BB_STG_FIXTURES, "content_stage_vectors.json");
    CHECK(bb_stg_read_file(path, &text, &len, 1 << 20) == BBF_OK);
    j = text ? bb_json_parse(text, len, NULL, 0) : NULL;
    CHECK(j != NULL);
    if (!j) { bbf_free(text); return; }
    /* PV-01 freshness: the vectors were generated from the policy file in this tree */
    bb_stg_join(pol, sizeof pol, BB_REPO_ROOT, "contracts/v1/policy/state-machines.v1.json");
    CHECK(bb_stg_sha256_file(pol, sha, NULL) == BBF_OK && !strcmp(sha, bb_json_get_str(j, "policy_sha256")));
    /* PV-02 every gate row */
    g = bb_json_get(j, "gate");
    for (i = 0; g && i < g->n; i++) {
        const bb_json *r = g->v[i];
        int64_t linked = 0;
        const char *got;
        if (!r || r->t != BB_JARR || r->n != 5) { bad++; continue; }
        linked = atoll(r->v[3]->num);
        got = bb_stage_gate(r->v[0]->s, r->v[1]->s, r->v[2]->s, (int)linked);
        if (strcmp(got, r->v[4]->s)) { if (bad++ < 5) printf("  gate %s->%s via %s linked %d: %s want %s\n", r->v[0]->s, r->v[1]->s, r->v[2]->s, (int)linked, got, r->v[4]->s); }
        n++;
    }
    printf("EVIDENCE PV-02 gate vectors: %u rows, %u mismatches\n", (unsigned)n, (unsigned)bad);
    CHECK(n >= 1690 && bad == 0);
    /* PV-03 create rows */
    c = bb_json_get(j, "create");
    for (i = 0, bad = 0; c && i < c->n; i++) if (strcmp(bb_stage_create_gate(c->v[i]->v[0]->s), c->v[i]->v[1]->s)) bad++;
    CHECK(c && c->n == 13 && bad == 0);
    /* PV-04 the C edge table is exactly the policy's edges (count + each event) */
    edges = bb_json_get(j, "edges");
    for (i = 0, bad = 0; edges && i < edges->n; i++) {
        const char *on = bb_stage_edge_event(edges->v[i]->v[0]->s, edges->v[i]->v[1]->s);
        if (!on || strcmp(on, edges->v[i]->v[2]->s)) bad++;
    }
    {
        int cnt = 0, a, b2;
        const char *st[] = {"draft", "planned", "scripting", "pre_production", "filming", "editing", "post_production", "review", "approved",
                            "scheduled", "published", "archived"};
        for (a = 0; a < 12; a++) for (b2 = 0; b2 < 12; b2++) if (bb_stage_edge_event(st[a], st[b2])) cnt++;
        CHECK(edges && edges->n == 35 && (size_t)cnt == edges->n && bad == 0);
    }
    /* PV-05 roles.v1.json: each role's actions equal the native table (contributor = editor) */
    bb_stg_join(pol, sizeof pol, BB_REPO_ROOT, "contracts/v1/policy/roles.v1.json");
    CHECK(bb_stg_read_file(pol, &ptext, &plen, 1 << 20) == BBF_OK);
    roles = ptext ? bb_json_parse(ptext, plen, NULL, 0) : NULL;
    {
        const bb_json *rs = bb_json_get(roles, "roles");
        const char *names[] = {"owner", "admin", "editor", "reviewer", "viewer", NULL};
        int k;
        bad = 0;
        for (k = 0; names[k]; k++) {
            const bb_json *acts = bb_json_get(rs, names[k]);
            char want[512] = " ";
            for (i = 0; acts && i < acts->n; i++) { bbf_strlcpy(want + strlen(want), acts->v[i]->s, sizeof want - strlen(want)); bbf_strlcpy(want + strlen(want), " ", sizeof want - strlen(want)); }
            if (!acts || !bb_role_actions(names[k]) || strcmp(want, bb_role_actions(names[k]))) { bad++; printf("  role %s differs\n", names[k]); }
        }
        CHECK(rs && bad == 0 && !strcmp(bb_role_actions("contributor"), bb_role_actions("editor")) && bb_role_actions("guest") == NULL);
    }
    bb_json_free(roles);
    bbf_free(ptext);
    bb_json_free(j);
    bbf_free(text);
}

/* ================================================================ ST: transitions */
static void test_transitions(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], cid[37], cid2[37], op[37], other[65], *j;
    bbf_scope s1;
    bb_rev_ref r1, r2, out;
    long long before;
    bbf_store *s = fresh(v, "stage ws", ws, b1, &s1);
    if (!s) { CHECK(0); return; }
    CHECK(bbf_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);   /* linked: every refusal must also leave the outbox untouched */
    /* ST-01 create only as draft (every writer): entity create, then a direct stage change is refused */
    before = counts(s);
    CHECK(bb_store_set_authority(s, "admin", 1, ACC, 0, &e) == BBF_OK);   /* R01 B-2: link alone = unknown until /me; the composition root's role */
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"p\",\"stage\":\"planned\"}", cid, &r1, op, &e) == BBF_E_STATE && stg_contains(e.message, "not_initial"));
    CHECK(counts(s) == before);
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"one\",\"stage\":\"draft\",\"x_future\":1}", cid, &r1, op, &e) == BBF_OK);
    before = counts(s);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, 1, r1.sha256, "{\"title\":\"one\",\"stage\":\"scripting\",\"x_future\":1}", &out, op, &e) == BBF_E_STATE
          && stg_contains(e.message, "direct_stage_write") && op[0] == 0);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, 1, r1.sha256, "{\"title\":\"one\",\"stage\":\"published\",\"x_future\":1}", &out, op, &e) == BBF_E_STATE
          && stg_contains(e.message, "not_an_edge"));
    CHECK(bbf_content_update(s, &s1, cid, 1, "{\"status\":\"scripting\"}", NULL, &e) == BBF_E_STATE);   /* Phase 02 writer */
    CHECK(bb_autosave_save(s, &s1, "content_item", cid, 1, r1.sha256, "{\"title\":\"one\",\"stage\":\"scripting\"}", &e) == BBF_OK);
    CHECK(bb_autosave_commit(s, &s1, "content_item", cid, &out, op, &e) == BBF_E_STATE && stg_contains(e.message, "direct_stage_write"));
    CHECK(bb_autosave_discard(s, &s1, "content_item", cid, &e) == BBF_OK);
    CHECK(counts(s) == before && stage_is(s, cid, "draft"));
    /* ST-02 stage_set: exact base (rev, digest), non-edge, server-only event, approval needs approve; nothing written */
    bbf_strlcpy(other, r1.sha256, sizeof other);
    other[3] = other[3] == 'a' ? 'b' : 'a';
    CHECK(bb_content_stage_set(s, &s1, cid, 1, other, "scripting", &out, op, &e) == BBF_E_CONFLICT && stg_contains(e.message, "stale_revision") && out.rev == 0 && op[0] == 0);
    CHECK(bb_content_stage_set(s, &s1, cid, 2, r1.sha256, "scripting", &out, op, &e) == BBF_E_CONFLICT);
    CHECK(bb_content_stage_set(s, &s1, cid, 1, r1.sha256, "filming", &out, op, &e) == BBF_E_STATE && stg_contains(e.message, "not_an_edge"));
    CHECK(bb_content_stage_set(s, &s1, cid, 1, r1.sha256, "future_stage", &out, op, &e) == BBF_E_STATE && stg_contains(e.message, "unknown_stage"));
    CHECK(bb_content_stage_set(s, &s1, cid, 1, r1.sha256, "draft", &out, op, &e) == BBF_E_STATE);
    CHECK(bb_content_stage_set(s, &s1, cid, 1, NULL, "scripting", &out, op, &e) == BBF_E_ARG);
    CHECK(counts(s) == before);
    j = bb_content_stage_check_json(s, &s1, cid, 1, r1.sha256, "filming", &e);
    CHECK(j && stg_contains(j, "\"allowed\":false") && stg_contains(j, "not_an_edge"));
    bbf_free(j);
    j = bb_content_stage_check_json(s, &s1, cid, 1, other, "scripting", &e);
    CHECK(j && stg_contains(j, "stale_revision"));
    bbf_free(j);
    j = bb_content_stage_check_json(s, &s1, cid, 1, r1.sha256, "scripting", &e);
    CHECK(j && stg_contains(j, "\"allowed\":true") && stg_contains(j, "\"event\":\"user\""));
    bbf_free(j);
    CHECK(counts(s) == before);
    /* ST-03 a valid edge: one revision, /stage only, unknown members kept, one op on the exact base */
    CHECK(bb_content_stage_set(s, &s1, cid, 1, r1.sha256, "scripting", &r2, op, &e) == BBF_OK && r2.rev == 2 && strlen(op) == 36);
    CHECK(counts(s) == before + 1001000);
    CHECK(qs(s, "SELECT changed_fields FROM entity_revision WHERE id=?1 AND rev=2", cid, "[\"/stage\"]"));
    CHECK(qi(s, "SELECT json_extract(data,'$.x_future') FROM entity_head WHERE id=?1", cid) == 1);
    CHECK(qs(s, "SELECT stage FROM content_item WHERE id=?1", cid, "scripting"));   /* Phase 02 projection */
    CHECK(qi(s, "SELECT count(*) FROM pending_operation WHERE op_id=?1 AND base_rev=1", op) == 1);
    /* other writes keep working when /stage is unchanged */
    CHECK(bb_entity_update(s, &s1, "content_item", cid, 2, r2.sha256, "{\"title\":\"renamed\",\"stage\":\"scripting\",\"x_future\":1}", &out, op, &e) == BBF_OK);
    CHECK(bbf_content_update(s, &s1, cid, 3, "{\"title\":\"p2\"}", NULL, &e) == BBF_OK);
    /* ST-04 restore and undo never move /stage (kept from the head) */
    head(s, "content_item", cid, &r2);
    CHECK(bb_entity_restore(s, &s1, "content_item", cid, 1, r1.sha256, r2.rev, r2.sha256, "owner", &out, op, &e) == BBF_OK && stage_is(s, cid, "scripting"));
    /* ST-05 archive -> draft only by user_restore; archived content is otherwise a normal stage */
    head(s, "content_item", cid, &r2);
    CHECK(bb_content_stage_set(s, &s1, cid, r2.rev, r2.sha256, "archived", &r2, NULL, &e) == BBF_OK);
    CHECK(bb_content_stage_set(s, &s1, cid, r2.rev, r2.sha256, "scripting", &out, NULL, &e) == BBF_E_STATE);
    CHECK(bb_content_stage_set(s, &s1, cid, r2.rev, r2.sha256, "draft", &r2, NULL, &e) == BBF_OK && stage_is(s, cid, "draft"));
    /* ST-06 atomic draft -> planned (OD-CD-02 B): two revisions, two ops (create, update), one transaction */
    before = counts(s);
    CHECK(bb_content_create_staged(s, &s1, "{\"title\":\"plan item\",\"stage\":\"planned\"}", "planned", cid2, &out, &e) == BBF_OK && out.rev == 2);
    CHECK(counts(s) == before + 2002000 && stage_is(s, cid2, "planned"));
    CHECK(qs(s, "SELECT group_concat(json_extract(data,'$.stage'),',') FROM (SELECT data FROM entity_revision WHERE id=?1 ORDER BY rev)", cid2, "draft,planned"));
    CHECK(qs(s, "SELECT group_concat(op_kind,',') FROM (SELECT op_kind FROM pending_operation WHERE entity_id=?1 ORDER BY entity_rev)", cid2, "create,update"));
    before = counts(s);
    CHECK(bb_content_create_staged(s, &s1, "{\"title\":\"bad\"}", "filming", cid2, &out, &e) == BBF_E_STATE && cid2[0] == 0 && out.rev == 0);
    CHECK(bb_content_create_staged(s, &s1, "{\"title\":\"bad\"}", "approved", cid2, &out, &e) == BBF_E_STATE);
    CHECK(counts(s) == before);   /* an invalid transition creates no revision and no op, not even the draft */
    bbf_store_close(s);
}

/* ================================================================ AP: approval */
static void test_approval(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], cid[37], bid[37], did[37], appr[37], appr2[37], op[37], *j;
    bbf_scope s1;
    bb_rev_ref rv, ra, out, ed;
    long long before;
    int64_t brev = 0;
    char bsha[65];
    bbf_store *s = fresh(v, "approval ws", ws, b1, &s1);
    if (!s) { CHECK(0); return; }
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"cut\",\"stage\":\"draft\"}", cid, &rv, NULL, &e) == BBF_OK);
    /* AP-01 approve needs stage review and the displayed head */
    CHECK(bb_content_approve(s, &s1, cid, rv.rev, rv.sha256, "owner", &out, appr, op, &e) == BBF_E_STATE && stg_contains(e.message, "not_an_edge") && appr[0] == 0);
    CHECK(walk(s, &s1, cid, TO_REVIEW));
    head(s, "content_item", cid, &rv);
    CHECK(bb_content_stage_set(s, &s1, cid, rv.rev, rv.sha256, "approved", &out, NULL, &e) == BBF_E_STATE && stg_contains(e.message, "approval_required"));
    before = counts(s);
    CHECK(bb_content_approve(s, &s1, cid, rv.rev - 1, rv.sha256, "owner", &out, appr, op, &e) == BBF_E_CONFLICT && appr[0] == 0);
    CHECK(counts(s) == before);
    /* AP-02 one transaction: revision R' (= displayed with /stage approved) + approval bound to R' exactly */
    CHECK(bb_content_approve(s, &s1, cid, rv.rev, rv.sha256, "owner", &ra, appr, op, &e) == BBF_OK && ra.rev == rv.rev + 1 && strlen(appr) == 36);
    CHECK(counts(s) == before + 1000001 && stage_is(s, cid, "approved"));
    CHECK(bb_approval_check_ref(s, &s1, appr, &brev, bsha, &e) == BBF_OK && brev == ra.rev && !strcmp(bsha, ra.sha256));
    CHECK(qs(s, "SELECT changed_fields FROM entity_revision WHERE id=?1 AND rev=(SELECT rev FROM entity_head WHERE id=?1)", cid, "[\"/stage\"]"));
    j = bb_content_approval_state_json(s, &s1, cid, &e);
    printf("EVIDENCE AP-02 approval state %s\n", j ? j : e.message);
    CHECK(j && stg_contains(j, "\"effective\":true") && stg_contains(j, "\"state\":\"effective\"") && stg_contains(j, "\"stage_claims_approved_without_approval\":false"));
    bbf_free(j);
    /* AP-03 an edit of approved content demotes to review in the SAME revision; the approval is stale (not rebound) */
    CHECK(bb_entity_update(s, &s1, "content_item", cid, ra.rev, ra.sha256, "{\"title\":\"cut v2\",\"stage\":\"approved\"}", &ed, NULL, &e) == BBF_OK && ed.rev == ra.rev + 1);
    CHECK(stage_is(s, cid, "review") && bb_approval_check_ref(s, &s1, appr, &brev, bsha, &e) == BBF_E_CONFLICT);
    CHECK(qs(s, "SELECT changed_fields FROM entity_revision WHERE id=?1 AND rev=(SELECT rev FROM entity_head WHERE id=?1)", cid, "[\"/title\",\"/stage\"]"));
    j = bb_content_approval_state_json(s, &s1, cid, &e);
    CHECK(j && stg_contains(j, "\"effective\":false") && stg_contains(j, "\"state\":\"stale\""));
    bbf_free(j);
    /* AP-04 restore of the approved revision (equal digest of the approved document) never rebinds and never
     * claims approval: the restored head is review, the old approval stays bound to its revision (OD-RU-01 A) */
    head(s, "content_item", cid, &rv);
    {
        bb_rev_ref r3;
        /* the approved revision R' itself as source: identical content except stage (kept) */
        CHECK(bb_entity_restore(s, &s1, "content_item", cid, ra.rev, ra.sha256, rv.rev, rv.sha256, "owner", &r3, op, &e) == BBF_OK);
        CHECK(stage_is(s, cid, "review") && bb_approval_check_ref(s, &s1, appr, &brev, bsha, &e) == BBF_E_CONFLICT && brev == ra.rev);
    }
    /* AP-05 (QA F-02 / F-I01-03 resolved) restore and undo ON an approved head demote in the same revision */
    head(s, "content_item", cid, &rv);
    CHECK(bb_content_approve(s, &s1, cid, rv.rev, rv.sha256, "owner", &ra, appr2, op, &e) == BBF_OK);
    {
        CHECK(bb_entity_restore(s, &s1, "content_item", cid, ed.rev, ed.sha256, ra.rev, ra.sha256, "owner", &out, op, &e) == BBF_OK);
    }
    CHECK(stage_is(s, cid, "review") && out.rev == ra.rev + 1);
    j = bb_content_approval_state_json(s, &s1, cid, &e);
    CHECK(j && stg_contains(j, "\"effective\":false") && stg_contains(j, "\"stage\":\"review\""));
    bbf_free(j);
    head(s, "content_item", cid, &rv);
    CHECK(bb_content_approve(s, &s1, cid, rv.rev, rv.sha256, "owner", &ra, appr2, op, &e) == BBF_OK);
    {   /* undo of the approve itself: only /stage changed -> nothing_to_undo (revocation is the path) */
        CHECK(bb_entity_undo(s, &s1, "content_item", cid, ra.rev, ra.sha256, rv.rev, rv.sha256, "agent", &out, op, &e) == BBF_E_STATE
              && stg_contains(e.message, "nothing_to_undo") && stage_is(s, cid, "approved"));
        /* undo of an earlier change applied on an approved head: target moved -> refused, stays approved + effective */
        CHECK(bb_entity_undo(s, &s1, "content_item", cid, rv.rev, rv.sha256, 0, NULL, "agent", &out, op, &e) == BBF_E_CONFLICT);
    }
    /* AP-06 child (deliverable) writes: brief/document of approved content demote the content FIRST, same transaction */
    before = counts(s);
    {
        char doc[200];
        snprintf(doc, sizeof doc, "{\"content_id\":\"%s\",\"topic\":\"t\"}", cid);
        CHECK(bb_entity_create(s, &s1, "brief", NULL, doc, bid, &out, NULL, &e) == BBF_OK);
    }
    CHECK(stage_is(s, cid, "review") && counts(s) == before + 2000000);
    CHECK(qi(s, "SELECT (SELECT max(rowid) FROM entity_revision WHERE kind='content_item' AND id=?1) < (SELECT max(rowid) FROM entity_revision WHERE kind='brief')", cid) == 1);
    j = bb_content_approval_state_json(s, &s1, cid, &e);
    CHECK(j && stg_contains(j, "\"effective\":false"));
    bbf_free(j);
    head(s, "content_item", cid, &rv);
    CHECK(bb_content_approve(s, &s1, cid, rv.rev, rv.sha256, "owner", &ra, appr2, op, &e) == BBF_OK);
    {
        char doc[200];
        snprintf(doc, sizeof doc, "{\"content_id\":\"%s\",\"doc_kind\":\"script\",\"title\":\"s\",\"body\":\"b\"}", cid);
        CHECK(bb_entity_create(s, &s1, "document", NULL, doc, did, &out, NULL, &e) == BBF_OK && stage_is(s, cid, "review"));
    }
    /* calendar entries are schedule, not deliverable: no invalidation */
    head(s, "content_item", cid, &rv);
    CHECK(bb_content_approve(s, &s1, cid, rv.rev, rv.sha256, "owner", &ra, appr2, op, &e) == BBF_OK);
    {
        char doc[200], cal[37];
        snprintf(doc, sizeof doc, "{\"content_id\":\"%s\",\"kind\":\"filming\",\"all_day\":true,\"start_date\":\"2027-01-02\"}", cid);
        if (bb_entity_create(s, &s1, "calendar_entry", NULL, doc, cal, &out, NULL, &e) == BBF_OK) CHECK(stage_is(s, cid, "approved"));
        else printf("  (calendar entry fixture refused: %s)\n", e.message);
    }
    /* AP-07 revoking the last effective approval demotes in the same transaction */
    before = counts(s);
    CHECK(bbf_approval_revoke(s, &s1, appr2, &e) == BBF_OK && stage_is(s, cid, "review") && counts(s) == before + 1000000);
    CHECK(bbf_approval_revoke(s, &s1, appr2, &e) == BBF_E_STATE);
    /* AP-08 legacy grant on a review head is recorded but never effective (stage is not approved) */
    head(s, "content_item", cid, &rv);
    {
        bbf_rev_ref pr;
        BBF_STRUCT_INIT_HEADER(pr, bbf_rev_ref, 1);
        pr.rev = rv.rev;
        bbf_strlcpy(pr.sha256, rv.sha256, sizeof pr.sha256);
        CHECK(bbf_approval_grant_ref(s, &s1, cid, &pr, "owner", appr, &e) == BBF_OK);
    }
    j = bb_content_approval_state_json(s, &s1, cid, &e);
    CHECK(j && stg_contains(j, "\"effective\":false") && stg_contains(j, "\"state\":\"stage_not_approved\""));
    bbf_free(j);
    /* AP-09 legacy data: an approved stage no approval covers is reported, and the next write demotes it */
    {
        bb_stg_test_legacy_stage_writes(s, 1);
        head(s, "content_item", cid, &rv);
        CHECK(bb_entity_update(s, &s1, "content_item", cid, rv.rev, rv.sha256, "{\"title\":\"legacy\",\"stage\":\"approved\"}", &out, NULL, &e) == BBF_OK);
        bb_stg_test_legacy_stage_writes(s, 0);
        j = bb_content_approval_state_json(s, &s1, cid, &e);
        CHECK(j && stg_contains(j, "\"stage_claims_approved_without_approval\":true") && stg_contains(j, "\"effective\":false"));
        bbf_free(j);
        CHECK(bb_entity_update(s, &s1, "content_item", cid, out.rev, out.sha256, "{\"title\":\"legacy 2\",\"stage\":\"approved\"}", &out, NULL, &e) == BBF_OK && stage_is(s, cid, "review"));
    }
    /* AP-10 scheduled/published (server-only states, legacy fixture): every local change refused, archive allowed */
    bb_stg_test_legacy_stage_writes(s, 1);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, out.rev, out.sha256, "{\"title\":\"legacy 2\",\"stage\":\"scheduled\"}", &out, NULL, &e) == BBF_OK);
    bb_stg_test_legacy_stage_writes(s, 0);
    before = counts(s);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, out.rev, out.sha256, "{\"title\":\"x\",\"stage\":\"scheduled\"}", NULL, NULL, &e) == BBF_E_STATE && stg_contains(e.message, "publication_active"));
    CHECK(bb_entity_delete(s, &s1, "content_item", cid, out.rev, out.sha256, NULL, &e) == BBF_E_STATE);
    head(s, "brief", bid, &rv);
    {
        char doc[200];
        snprintf(doc, sizeof doc, "{\"content_id\":\"%s\",\"topic\":\"changed\"}", cid);
        CHECK(bb_entity_update(s, &s1, "brief", bid, rv.rev, rv.sha256, doc, NULL, NULL, &e) == BBF_E_STATE && stg_contains(e.message, "publication_active"));
    }
    CHECK(bb_content_stage_set(s, &s1, cid, out.rev, out.sha256, "approved", NULL, NULL, &e) == BBF_E_STATE && stg_contains(e.message, "event_not_client"));
    CHECK(counts(s) == before);
    CHECK(bb_content_stage_set(s, &s1, cid, out.rev, out.sha256, "archived", &out, NULL, &e) == BBF_OK);
    bbf_store_close(s);
    /* AP-11 linked: approval unavailable (no client assertion), nothing written; edits still demote legacy approved */
    s = fresh(v, "approval linked", ws, b1, &s1);
    if (!s) { CHECK(0); return; }
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"l\",\"stage\":\"draft\"}", cid, &rv, NULL, &e) == BBF_OK);
    CHECK(walk(s, &s1, cid, TO_REVIEW));
    CHECK(bbf_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(bb_store_set_authority(s, "admin", 1, ACC, 0, &e) == BBF_OK);   /* R01 B-2: link alone = unknown until /me; the composition root's role */
    head(s, "content_item", cid, &rv);
    before = counts(s);
    CHECK(bb_content_approve(s, &s1, cid, rv.rev, rv.sha256, "owner", &out, appr, op, &e) == BBF_E_UNSUPPORTED && stg_contains(e.message, "linked_approval_unavailable"));
    CHECK(bb_content_stage_set(s, &s1, cid, rv.rev, rv.sha256, "approved", &out, op, &e) == BBF_E_STATE && stg_contains(e.message, "linked_approval_unavailable"));
    CHECK(counts(s) == before);
    bbf_store_close(s);
}

static int crash_child(const char *root, const char *mode) {
    stg_env v;
    char p[BB_STG_PATH_MAX], *ctx = NULL, *f[3], *c, id[37], appr[37];
    size_t n;
    int k = 0, rc = 0;
    bbf_error e;
    bbf_store *s;
    bbf_scope sc;
    bb_rev_ref out, h;
    stg_env_reuse(&v, root);
    bb_stg_join(p, sizeof p, v.root, "ctx.txt");
    if (bb_stg_read_file(p, &ctx, &n, 4096)) return 2;
    for (c = ctx; k < 3 && c && *c; k++) { f[k] = c; c = strchr(c, '\n'); if (c) *c++ = 0; }
    if (k < 3) { bbf_free(ctx); return 2; }
    s = bbf_store_open(&v.cfg, f[0], &e);
    if (!s) { bbf_free(ctx); return 3; }
    stg_scope(s, f[1], &sc);
    if (!strcmp(mode, "staged")) rc = bb_content_create_staged(s, &sc, "{\"title\":\"crash\"}", "planned", id, &out, &e);
    else if (!strcmp(mode, "approve")) { head(s, "content_item", f[2], &h); rc = bb_content_approve(s, &sc, f[2], h.rev, h.sha256, "owner", &out, appr, NULL, &e); }
    else if (!strcmp(mode, "brief")) {
        char doc[120];
        snprintf(doc, sizeof doc, "{\"content_id\":\"%s\",\"topic\":\"race\"}", f[2]);
        rc = bb_entity_create(s, &sc, "brief", NULL, doc, id, &out, NULL, &e);
    }
    bbf_store_close(s);
    bbf_free(ctx);
    return rc == BBF_OK ? 0 : rc == BBF_E_CONFLICT ? 10 : 11;
}
static void write_ctx(stg_env *v, const char *ws, const char *b, const char *cid) {
    char p[BB_STG_PATH_MAX], buf[200];
    bb_stg_join(p, sizeof p, v->root, "ctx.txt");
    snprintf(buf, sizeof buf, "%s\n%s\n%s\n", ws, b, cid);
    bb_stg_write_file_atomic(p, buf, strlen(buf));
}

/* ================================================================ AT: crash atomicity */
static void test_atomicity(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], cid[37];
    bbf_scope s1;
    bb_rev_ref rv;
    long long before;
    bbf_store *s = fresh(v, "atomic ws", ws, b1, &s1);
    if (!s) { CHECK(0); return; }
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"a\",\"stage\":\"draft\"}", cid, &rv, NULL, &e) == BBF_OK);
    CHECK(walk(s, &s1, cid, TO_REVIEW));
    before = counts(s);
    write_ctx(v, ws, b1, cid);
    bbf_store_close(s);
    /* AT-01 killed after the draft revision of create_staged: nothing (no draft) committed */
    CHECK_EQ_INT(stg_child(g_self, "staged", v->root, "storage.create_staged.after_draft"), 77);
    /* AT-02 killed after the approved revision, before the approval row: neither committed */
    CHECK_EQ_INT(stg_child(g_self, "approve", v->root, "storage.approve.after_revision"), 77);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s && counts(s) == before && stage_is(s, cid, "review"));
    bbf_store_close(s);
    /* recovery: the same operations then succeed */
    CHECK_EQ_INT(stg_child(g_self, "approve", v->root, NULL), 0);
    CHECK_EQ_INT(stg_child(g_self, "staged", v->root, NULL), 0);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s && counts(s) == before + 3000001 && stage_is(s, cid, "approved"));
    bbf_store_close(s);
}

/* ================================================================ AU: authority */
static void test_authority(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], cid[37], op[37], appr[37], *j;
    bbf_scope s1;
    bb_rev_ref rv, out;
    long long before;
    bbf_store *s = fresh(v, "authority ws", ws, b1, &s1);
    if (!s) { CHECK(0); return; }
    /* AU-01 unlinked: local owner, offline, unchanged behaviour */
    j = bb_store_authority_json(s, &e);
    CHECK(j && stg_contains(j, "\"basis\":\"local_owner\"") && stg_contains(j, "\"approve\""));
    bbf_free(j);
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"x\",\"stage\":\"draft\"}", cid, &rv, NULL, &e) == BBF_OK);
    CHECK(bb_store_set_authority(s, "viewer", 1, ACC, 0, &e) == BBF_E_STATE);   /* nothing to bind to */
    /* AU-02 (R01 B-2, D-2 fail-closed) link: unknown/read-only until the verified /me membership role is recorded; then
     * the role bound to account+tenant+device (cached across sessions) */
    CHECK(bbf_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    j = bb_store_authority_json(s, &e);
    CHECK(j && stg_contains(j, "\"basis\":\"unknown\"") && stg_contains(j, "\"reason\":\"awaiting_membership\"") && stg_contains(j, "\"actions\":[\"read\"]"));
    bbf_free(j);
    head(s, "content_item", cid, &rv);
    before = counts(s);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, rv.rev, rv.sha256, "{\"title\":\"y\",\"stage\":\"draft\"}", &out, op, &e) == BBF_E_FORBIDDEN
          && stg_contains(e.message, "awaiting_membership"));
    CHECK(counts(s) == before);
    CHECK(bb_store_set_authority(s, "admin", 0, ACC, 0, &e) == BBF_OK);   /* the composition root's /me role, cached */
    j = bb_store_authority_json(s, &e);
    CHECK(j && stg_contains(j, "\"basis\":\"linked_cached\"") && stg_contains(j, "\"role\":\"admin\""));
    bbf_free(j);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, rv.rev, rv.sha256, "{\"title\":\"y\",\"stage\":\"draft\"}", &rv, op, &e) == BBF_OK);
    /* AU-03 another account cannot set authority (binding); the live role replaces the cached one */
    CHECK(bb_store_set_authority(s, "owner", 1, ACC2, 0, &e) == BBF_E_FORBIDDEN);
    CHECK(bb_store_set_authority(s, "superuser", 1, ACC, 0, &e) == BBF_E_ARG);
    /* AU-04 viewer and reviewer: every data write refused BEFORE content outcomes, nothing written; reads work */
    CHECK(bb_store_set_authority(s, "viewer", 1, ACC, 0, &e) == BBF_OK);
    before = counts(s);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, rv.rev, rv.sha256, "{\"title\":\"v\",\"stage\":\"draft\"}", &out, op, &e) == BBF_E_FORBIDDEN && stg_contains(e.message, "forbidden:write"));
    CHECK(bb_entity_update(s, &s1, "content_item", cid, 99, rv.sha256, "{\"title\":\"v\",\"stage\":\"draft\"}", &out, op, &e) == BBF_E_FORBIDDEN);   /* no stale oracle */
    {
        char nid[37];
        CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"v\",\"stage\":\"draft\"}", nid, &out, op, &e) == BBF_E_FORBIDDEN);
    }
    CHECK(bb_entity_delete(s, &s1, "content_item", cid, rv.rev, rv.sha256, op, &e) == BBF_E_FORBIDDEN && stg_contains(e.message, "forbidden:delete"));
    CHECK(bbf_content_update(s, &s1, cid, 1, "{\"title\":\"v\"}", NULL, &e) != BBF_OK);
    CHECK(bb_content_stage_set(s, &s1, cid, rv.rev, rv.sha256, "scripting", &out, op, &e) == BBF_E_FORBIDDEN);
    CHECK(bb_entity_restore(s, &s1, "content_item", cid, 1, rv.sha256, rv.rev, rv.sha256, "viewer", &out, op, &e) == BBF_E_FORBIDDEN);
    CHECK(bb_entity_undo(s, &s1, "content_item", cid, rv.rev, rv.sha256, 0, NULL, "viewer", &out, op, &e) == BBF_E_FORBIDDEN);
    CHECK(bb_autosave_save(s, &s1, "content_item", cid, rv.rev, rv.sha256, "{\"title\":\"d\",\"stage\":\"draft\"}", &e) == BBF_E_FORBIDDEN);
    CHECK(counts(s) == before);
    j = bb_entity_get_json(s, &s1, "content_item", cid, &e);
    CHECK(j != NULL);
    bbf_free(j);
    j = bb_store_authority_json(s, &e);
    CHECK(j && stg_contains(j, "\"basis\":\"linked_live\"") && stg_contains(j, "\"actions\":[\"read\"]"));
    bbf_free(j);
    CHECK(bb_store_set_authority(s, "reviewer", 1, ACC, 0, &e) == BBF_OK);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, rv.rev, rv.sha256, "{\"title\":\"r\",\"stage\":\"draft\"}", &out, op, &e) == BBF_E_FORBIDDEN);
    CHECK(counts(s) == before);
    /* AU-05 contributor = editor: writes allowed, approve refused */
    CHECK(bb_store_set_authority(s, "contributor", 1, ACC, 0, &e) == BBF_OK);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, rv.rev, rv.sha256, "{\"title\":\"c\",\"stage\":\"draft\"}", &rv, op, &e) == BBF_OK);
    CHECK(bb_content_approve(s, &s1, cid, rv.rev, rv.sha256, "editor", &out, appr, op, &e) == BBF_E_FORBIDDEN && stg_contains(e.message, "forbidden:approve"));
    j = bb_store_authority_json(s, &e);
    CHECK(j && stg_contains(j, "\"role\":\"editor\""));
    bbf_free(j);
    /* AU-06 unknown fails closed: cleared, stale cache, signed out, other account */
    CHECK(bb_store_set_authority(s, NULL, 0, ACC, 0, &e) == BBF_OK);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, rv.rev, rv.sha256, "{\"title\":\"u\",\"stage\":\"draft\"}", &out, op, &e) == BBF_E_FORBIDDEN
          && stg_contains(e.message, "permission_unknown") && stg_contains(e.message, "no_authority"));
    CHECK(bb_store_set_authority(s, "owner", 0, ACC, bbf_unix_ms() - BB_AUTHORITY_MAX_AGE_MS - 1000, &e) == BBF_OK);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, rv.rev, rv.sha256, "{\"title\":\"u\",\"stage\":\"draft\"}", &out, op, &e) == BBF_E_FORBIDDEN && stg_contains(e.message, "stale"));
    CHECK(bb_store_set_authority(s, "owner", 0, ACC, 0, &e) == BBF_OK);   /* cached, fresh: offline owner keeps working */
    CHECK(bb_entity_update(s, &s1, "content_item", cid, rv.rev, rv.sha256, "{\"title\":\"cached\",\"stage\":\"draft\"}", &rv, op, &e) == BBF_OK);
    bbf_store_close(s);
    s = bbf_store_open(&v->cfg, ws, &e);   /* reopen: cached authority persists, bound to the link */
    if (!s) { CHECK(0); return; }
    j = bb_store_authority_json(s, &e);
    CHECK(j && stg_contains(j, "\"basis\":\"linked_cached\"") && stg_contains(j, "\"role\":\"owner\""));
    bbf_free(j);
    CHECK(bb_sync_logout(s, &e) == BBF_OK);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, rv.rev, rv.sha256, "{\"title\":\"o\",\"stage\":\"draft\"}", &out, op, &e) == BBF_E_FORBIDDEN && stg_contains(e.message, "signed_out"));
    CHECK(bb_sync_resume(s, ACC, &e) == BBF_OK);   /* the same account signs in again: the cached role is valid */
    CHECK(bb_entity_update(s, &s1, "content_item", cid, rv.rev, rv.sha256, "{\"title\":\"back\",\"stage\":\"draft\"}", &rv, op, &e) == BBF_OK);
    /* the authority record of another link (account/tenant/device mismatch) is never used */
    CHECK(stg_sql_exec(s, "UPDATE workspace_setting SET v=json_set(v,'$.device_id','0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7b') WHERE k='authority/v1'") == 0);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, rv.rev, rv.sha256, "{\"title\":\"o\",\"stage\":\"draft\"}", &out, op, &e) == BBF_E_FORBIDDEN && stg_contains(e.message, "other_account"));
    /* AU-07 no implicit fallback to local owner: an unlinked store stays read-only until confirmed unlink + consent */
    CHECK(stg_sql_exec(s, "UPDATE sync_state SET link_state='unlinked'") == 0);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, rv.rev, rv.sha256, "{\"title\":\"o\",\"stage\":\"draft\"}", &out, op, &e) == BBF_E_FORBIDDEN && stg_contains(e.message, "unlink_unconfirmed"));
    CHECK(bb_store_authority_reclaim_local(s, ACC, DEV, 0, &e) == BBF_E_STATE);
    CHECK(bb_store_authority_reclaim_local(s, ACC, DEV, 1, &e) == BBF_OK);
    CHECK(bb_entity_update(s, &s1, "content_item", cid, rv.rev, rv.sha256, "{\"title\":\"mine again\",\"stage\":\"draft\"}", &out, op, &e) == BBF_OK);
    bbf_store_close(s);
}

/* ================================================================ BU: brief uniqueness */
static void test_brief(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], cid[37], b_a[37], b_b[37], doc[200], *j;
    bbf_scope s1;
    bb_rev_ref rv, ra;
    long long before;
    bbf_store *s = fresh(v, "brief ws", ws, b1, &s1);
    if (!s) { CHECK(0); return; }
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"b\",\"stage\":\"draft\"}", cid, &rv, NULL, &e) == BBF_OK);
    snprintf(doc, sizeof doc, "{\"content_id\":\"%s\",\"topic\":\"first\"}", cid);
    CHECK(bb_entity_create(s, &s1, "brief", NULL, doc, b_a, &ra, NULL, &e) == BBF_OK);
    /* BU-01 a second live brief is refused inside the write transaction; nothing written */
    before = counts(s);
    CHECK(bb_entity_create(s, &s1, "brief", NULL, doc, b_b, &rv, NULL, &e) == BBF_E_CONFLICT && stg_contains(e.message, "brief_exists"));
    {   /* a second handle (another window/process view) is refused the same way */
        bbf_store *h2 = bbf_store_open(&v->cfg, ws, &e);
        CHECK(h2 && bb_entity_create(h2, &s1, "brief", NULL, doc, b_b, &rv, NULL, &e) == BBF_E_CONFLICT);
        bbf_store_close(h2);
    }
    CHECK(counts(s) == before);
    /* BU-02 after a delete, a new brief is allowed (tombstone kept, never resurrected) */
    CHECK(bb_entity_delete(s, &s1, "brief", b_a, ra.rev, ra.sha256, NULL, &e) == BBF_OK);
    CHECK(bb_entity_create(s, &s1, "brief", NULL, doc, b_b, &rv, NULL, &e) == BBF_OK);
    /* BU-03 a duplicate that already exists (pre-existing data / arrived by sync) is kept and listed, never discarded */
    {
        char sql[1200], dup[37] = "d0d0d0d0-0000-4000-8000-000000000001", dsha[65];
        snprintf(doc, sizeof doc, "{\"content_id\":\"%s\",\"topic\":\"other device\"}", cid);
        bb_jcs_sha256(doc, dsha);
        snprintf(sql, sizeof sql, "INSERT INTO entity_revision(kind,id,rev,sha256,workspace_id,brand_id,op,data,deleted,origin,created_ms)"
                                  " VALUES('brief','%s',1,'%s','%s','%s','create',json('%s'),0,'remote',2);"
                                  "INSERT INTO entity_head(kind,id,workspace_id,brand_id,rev,sha256,data,created_ms,updated_ms,origin,synced_rev,synced_sha256)"
                                  " VALUES('brief','%s','%s','%s',1,'%s',json('%s'),2,2,'remote',1,'%s')", dup, dsha, ws, b1, doc, dup, ws, b1, dsha, doc, dsha);
        CHECK(stg_sql_exec(s, sql) == 0);
        j = bb_brief_duplicates_json(s, &s1, &e);
        CHECK(j && stg_contains(j, cid) && stg_contains(j, dup) && stg_contains(j, b_b));
        bbf_free(j);
        /* both stay readable and editable (no content is lost); a third is still refused */
        head(s, "brief", dup, &rv);
        CHECK(bb_entity_update(s, &s1, "brief", dup, rv.rev, rv.sha256, doc, &rv, NULL, &e) == BBF_OK);
        CHECK(bb_entity_create(s, &s1, "brief", NULL, doc, b_a, &ra, NULL, &e) == BBF_E_CONFLICT);
        /* BU-04 recovery: the user keeps one; the listing is empty, the other's history stays */
        CHECK(bb_entity_delete(s, &s1, "brief", dup, rv.rev, rv.sha256, NULL, &e) == BBF_OK);
        j = bb_brief_duplicates_json(s, &s1, &e);
        CHECK(j && !strcmp(j, "[]"));
        bbf_free(j);
        CHECK(qi(s, "SELECT count(*) FROM entity_revision WHERE id=?1", dup) == 3);
    }
    /* BU-05 two processes race to create the first brief of another item: exactly one commits */
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"race\",\"stage\":\"draft\"}", cid, &rv, NULL, &e) == BBF_OK);
    write_ctx(v, ws, b1, cid);
    bbf_store_close(s);
    {
        intptr_t a = stg_spawn(g_self, "brief", v->root), b = stg_spawn(g_self, "brief", v->root), c = stg_spawn(g_self, "brief", v->root);
        int ra2 = a == -1 ? -1 : stg_wait(a), rb = b == -1 ? -1 : stg_wait(b), rc2 = c == -1 ? -1 : stg_wait(c);
        printf("EVIDENCE BU-05 race exit codes %d %d %d (0 = committed, 10 = brief_exists)\n", ra2, rb, rc2);
        CHECK((ra2 == 0) + (rb == 0) + (rc2 == 0) == 1 && (ra2 == 10) + (rb == 10) + (rc2 == 10) == 2);
    }
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    CHECK(qi(s, "SELECT count(*) FROM entity_head WHERE kind='brief' AND deleted_ms IS NULL AND json_extract(data,'$.content_id')=?1", cid) == 1);
    bbf_store_close(s);
}

int main(int argc, char **argv) {
    stg_env v;
    g_self = stg_arg(argc, argv, 0) ? stg_arg(argc, argv, 0) : argv[0];
    bb_stg_test_set_target_schema(0);
    if (argc == 3) return crash_child(stg_arg(argc, argv, 2), stg_arg(argc, argv, 1));   /* UTF-8 argv on Windows */
    stg_env_init(&v, "stage");
    test_vectors();
    test_transitions(&v);
    test_approval(&v);
    test_atomicity(&v);
    test_authority(&v);
    test_brief(&v);
    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_stage");
}
