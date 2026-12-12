/* PH03-W06-I01 — engineering candidate N-14..N-16 (include/bbf/bbf_content_batch.h): atomic plan application and exact
 * local plan approval. Real SQLite, isolated roots, no network, no mocks. Every "nothing written" claim is checked on the
 * storage tables directly (entity_head, entity_revision, pending_operation), not through the API under test.
 *  BA-01 guards: abi/size, n = 0, n > max, NULL data, bad slot date, plan_id without base -> BBF_E_ARG, nothing written
 *  BA-02 success: n items through the per-item staged path (draft r1 + planned r2 each), one new plan record with one
 *        PlanItem {content_id, slot_date} per created item; identical history shape to bbf_content_create_staged
 *  BA-03 plan update on the exact base appends; stale plan base -> stale_base, nothing written
 *  BA-04 expected heads: other-writer change (rev AND sha), deletion, "absent" that exists -> stale_base, nothing written
 *  BA-05 failure injection on item k of n (k = 0 first, 1, 3, n-1 last) and on the plan write (k = n): the whole
 *        application rolls back: 0 created items, 0 revisions, no plan revision, no queued op, outs cleared
 *  BA-06 the per-item policy refuses mid-batch (invalid title on item 2; a stage not reachable from draft): 0 created
 *  BA-07 authority: linked + unknown -> permission_unknown (forbidden), nothing written; linked + verified editor -> applies
 *        (ops queued); a plan approval on a linked store -> linked_approval_unavailable (OD-PL-04)
 *  BA-08 exact local plan approval (OD-PL-02): approve the exact plan revision -> effective; apply reusing it; the applied
 *        plan revision makes it stale; reuse on the new base -> approval_not_exact; stale approve -> stale_base; revoked
 *  BA-09 durability: after close + reopen, the committed application is exactly there
 * PH03-W06-I02 (QA01 B-1..B-4: the independent QA probes made permanent; board digest precondition):
 *  BA-05 now injects at EVERY k = 0..n (n = 6), local; BA-07L every k = 0..n on a linked verified-editor store (queued ops)
 *  BA-10 board digest: canonical form recomputed independently by the test (kind, id, rev, sha256, deleted, count, scope),
 *        deterministic, moves on content / plan create, update, delete; not on approvals or another brand; digest required
 *  BA-11 concurrent changes after the preview by a SECOND connection: creation, revision change, deletion of a content
 *        item, a plan created -> stale_base, zero writes, with NO per-row heads (the digest alone); one-char digest -> stale
 *  BA-12 duplicate first Apply from one preview: two sessions (connections) sequentially, then two PROCESSES released
 *        together -> exactly one application commits (1 plan, n items), the other stale_base
 *  BA-13 a separate legitimate plan from a fresh preview commits (no one-plan-per-workspace rule)
 *  BA-14 real SQLITE_FULL (max_page_count at page_count + 0..3): refused, nothing written, transaction state clean; commits
 *        once space exists
 *  BA-15 process death (BBF_CRASH_AT, child exits 77) at after_preconditions / after_draft / after_item / after_plan /
 *        tx.before_commit, then restart: nothing survives, integrity ok; the same application then commits
 *  BA-16 board bound: exactly BBF_BOARD_MAX heads -> snapshot + apply ok; one more (live or deleted) -> board_too_large in
 *        the snapshot and in the application, zero writes; an expected-head inventory past the bound -> board_too_large
 *  BA-17 preview / digest snapshot consistency: another connection commits INSIDE the snapshot (test hook between the
 *        digest and the list reads): the snapshot's rows and digest still describe the same state; the application
 *        made from it is refused stale_base
 * PH03-W06-I03 (QA02 AC-2):
 *  BA-18 link gate: a never-acknowledged local plan carrying a PLAN-03 member (domain.v1 x-since 1.2.0) and a recorded
 *        server version that is absent, empty, older or not a version -> bbf_sync_link refused plan_schema_unsupported:
 *        still local, no op queued, no authority written, plan unchanged; recorded 1.2.0 -> linked, plan op queued; a
 *        workspace without such a plan (a 1.1 plan, a deleted PLAN-03 plan) links exactly as before */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bb_stg_sync_internal.h"
#include "bb_stg_policy.h"
#include "bb_stg_batch.h"
#include "bb_stg_emit.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_content_policy.h"
#include "bbf/bbf_content_batch.h"
#include "bbf/bbf_crypto.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ACC "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define TEN "2f3a4b5c-6d7e-4f2a-8b3c-4d5e6f7a8b9c"
#define DEV "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7a"
#define NMAX 8

static long long items(bbf_store *s) { return stg_sql_int(s, "SELECT count(*) FROM entity_head WHERE kind='content_item'"); }
static long long revs(bbf_store *s) { return stg_sql_int(s, "SELECT count(*) FROM entity_revision"); }
static long long ops(bbf_store *s) { return stg_sql_int(s, "SELECT count(*) FROM pending_operation"); }
static long long plan_revs(bbf_store *s) { return stg_sql_int(s, "SELECT count(*) FROM entity_revision WHERE kind='plan'"); }
static void ref_init(bbf_rev_ref *r) { BBF_STRUCT_INIT_HEADER(*r, bbf_rev_ref, 1); }
static void head_of(bbf_store *s, const char *kind, const char *id, bbf_rev_ref *r) {
    bb_stg_head h;
    bb_stg_head_load(s, kind, id, &h);
    ref_init(r);
    r->rev = h.rev;
    bbf_strlcpy(r->sha256, h.sha256, sizeof r->sha256);
    bb_stg_head_free(&h);
}
static bbf_store *fresh(stg_env *v, const char *name, char b1[37], bbf_scope *sc) {
    bbf_error e;
    char ws[37];
    bbf_store *s;
    if (bbf_store_create_workspace(&v->cfg, name, ws, &e)) return NULL;
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "A", "fa", b1, &e)) { bbf_store_close(s); return NULL; }
    stg_scope(s, b1, sc);
    return s;
}
typedef struct snap { long long items, revs, ops, plan_revs; } snap;
static snap take(bbf_store *s) { snap x; x.items = items(s); x.revs = revs(s); x.ops = ops(s); x.plan_revs = plan_revs(s); return x; }
static int unchanged(bbf_store *s, const snap *a) {
    snap b = take(s);
    int ok = a->items == b.items && a->revs == b.revs && a->ops == b.ops && a->plan_revs == b.plan_revs;
    if (!ok) printf("  CHANGED: items %lld->%lld revs %lld->%lld ops %lld->%lld plan_revs %lld->%lld\n", a->items, b.items, a->revs, b.revs,
                    a->ops, b.ops, a->plan_revs, b.plan_revs);
    return ok;
}
static int ids_cleared(char (*ids)[37], size_t n) {
    size_t i;
    for (i = 0; i < n; i++) if (ids[i][0]) return 0;
    return 1;
}

static const char *const DATA[NMAX] = {
    "{\"title\":\"Saffron tea ritual\",\"format\":\"carousel\",\"tags\":[\"Culture & food\"]}",
    "{\"title\":\"Gear check in 60 seconds\",\"format\":\"reel\"}",
    "{\"title\":\"\\u06cc\\u0644\\u062f\\u0627: \\u0645\\u06cc\\u0632 \\u0686\\u0627\\u06cc\",\"format\":\"carousel\"}",
    "{\"title\":\"Night bus to the Kavir\",\"format\":\"reel\"}",
    "{\"title\":\"What to pack for 2 days\",\"format\":\"reel\"}",
    "{\"title\":\"Desert Road at dusk\",\"format\":\"reel\"}",
    "{\"title\":\"Forest Walk\",\"format\":\"reel\"}",
    "{\"title\":\"Tehran cafes for planners\",\"format\":\"carousel\"}",
};
static const char *const DATES[NMAX] = { "2026-12-12", "2026-12-14", "2026-12-16", "2026-12-19", "2026-12-21", "2026-12-23",
                                          "2026-12-26", "2026-12-28" };
#define PLAN0 "{\"title\":\"Plan 9 Dec 2026 - 7 Jan 2027\",\"status\":\"draft\",\"horizon\":{\"start_date\":\"2026-12-09\",\"end_date\":\"2027-01-07\",\"time_zone\":\"Asia/Tehran\"},\"items\":[],\"blocked_dates\":[{\"start_date\":\"2026-12-28\",\"end_date\":\"2026-12-30\",\"kind\":\"crew_unavailable\",\"note\":\"Reza\"}]}"

/* the plan head's data (the document a preview read; the caller passes it back with its own changes) */
static char *plan_data(bbf_store *s, const char *plan) {
    char q[200];
    snprintf(q, sizeof q, "SELECT data FROM entity_head WHERE kind='plan' AND id='%s'", plan);
    return stg_sql_text(s, q);
}
/* the "preview" of every batch below: the current board digest of the store/scope in use (as a preview would read it) */
static const char *g_self;
static bbf_store *g_s;
static bbf_scope g_sc;
static char g_dg[65];
static void use(bbf_store *s, const bbf_scope *sc) { g_s = s; g_sc = *sc; }
static const char *digest_now(bbf_store *s, const bbf_scope *sc, char out[65]) {
    bbf_error e;
    int64_t n = 0;
    if (bbf_board_digest(s, sc, out, &n, &e) != BBF_OK) out[0] = 0;
    return out;
}
static void batch_init(bbf_content_batch *b, size_t n, size_t off) {
    BBF_STRUCT_INIT_HEADER(*b, bbf_content_batch, 1);
    b->n = n;
    b->data_json = DATA + off;
    b->slot_dates = DATES + off;
    b->to_stage = "planned";
    b->board_digest = g_s ? digest_now(g_s, &g_sc, g_dg) : NULL;
}
static void res_init(bbf_content_batch_result *r) { BBF_STRUCT_INIT_HEADER(*r, bbf_content_batch_result, 1); }

/* the stage of a content item's head and its revision count */
static int stage_is(bbf_store *s, const char *id, const char *stage, long long nrev) {
    char q[300], *st;
    int ok;
    snprintf(q, sizeof q, "SELECT json_extract(data,'$.stage') FROM entity_head WHERE kind='content_item' AND id='%s'", id);
    st = stg_sql_text(s, q);
    snprintf(q, sizeof q, "SELECT count(*) FROM entity_revision WHERE kind='content_item' AND id='%s'", id);
    ok = st && !strcmp(st, stage) && stg_sql_int(s, q) == nrev;
    if (!ok) printf("  %s: stage %s revs %lld\n", id, st ? st : "(none)", stg_sql_int(s, q));
    bbf_free(st);
    return ok;
}

static void test_local(stg_env *v) {
    bbf_error e;
    char b1[37], ids[NMAX][37], plan[37], one[37], appr[37], appr2[37], q[400], *t, *pd = NULL;
    bbf_scope sc;
    bbf_content_batch b;
    bbf_content_batch_result r;
    bbf_rev_ref pref, out, cref;
    bbf_batch_expect x[4];
    snap s0;
    size_t i;
    int k;
    bbf_store *s = fresh(v, "plan batch local", b1, &sc);
    CHECK(s != NULL);
    if (!s) return;
    use(s, &sc);

    /* ---- BA-01 guards */
    s0 = take(s);
    batch_init(&b, 3, 0);
    res_init(&r);
    r.abi = 2;
    CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_ARG);
    res_init(&r);
    b.size = 8;
    strcpy(ids[0], "x");
    CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_ARG && ids[0][0] == 0 && r.created == 0);
    batch_init(&b, 0, 0);
    CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_ARG && stg_contains(e.message, "batch_invalid"));
    batch_init(&b, BBF_CONTENT_BATCH_MAX + 1, 0);
    CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_ARG);
    {
        const char *bad_dates[2] = { "2026-12-12", "2026-02-30" };
        batch_init(&b, 2, 0);
        b.slot_dates = bad_dates;
        CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_ARG && stg_contains(e.message, "slot date"));
    }
    batch_init(&b, 2, 0);
    b.plan_id = "00000000-0000-4000-8000-000000000001";
    CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_ARG);
    batch_init(&b, 2, 0);   /* I02: the preview's board digest is required */
    b.board_digest = NULL;
    CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_ARG && stg_contains(e.message, "board digest"));
    b.board_digest = "not a digest";
    CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_ARG && stg_contains(e.message, "batch_invalid"));
    CHECK(unchanged(s, &s0));
    printf("BA-01 done\n");

    /* ---- BA-02 success: 4 items + a new plan record, one transaction */
    s0 = take(s);
    batch_init(&b, 4, 0);
    b.plan_data_json = PLAN0;
    res_init(&r);
    CHECK_EQ_INT(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e), BBF_OK);
    CHECK(r.created == 4 && r.failed_index == -1 && bb_stg_valid_id(r.plan_id) && r.plan_ref.rev == 1);
    CHECK(items(s) == s0.items + 4 && revs(s) == s0.revs + 9 && plan_revs(s) == s0.plan_revs + 1);
    for (i = 0; i < 4; i++) CHECK(bb_stg_valid_id(ids[i]) && stage_is(s, ids[i], "planned", 2));
    bbf_strlcpy(plan, r.plan_id, sizeof plan);
    snprintf(q, sizeof q, "SELECT json_array_length(data,'$.items') || '|' || json_extract(data,'$.items[0].content_id') || '|' ||"
                          " json_extract(data,'$.items[3].slot_date') || '|' || json_extract(data,'$.blocked_dates[0].kind')"
                          " FROM entity_head WHERE kind='plan' AND id='%s'", plan);
    t = stg_sql_text(s, q);
    {
        char want[200];
        snprintf(want, sizeof want, "4|%s|%s|crew_unavailable", ids[0], DATES[3]);
        CHECK(t && !strcmp(t, want));
        printf("EVIDENCE BA-02 plan items %s\n", t ? t : "(null)");
    }
    bbf_free(t);
    /* same history shape as the per-item public form */
    ref_init(&out);
    CHECK_EQ_INT(bbf_content_create_staged(s, &sc, DATA[7], "planned", one, &out, &e), BBF_OK);
    CHECK(stage_is(s, one, "planned", 2) && out.rev == 2);
    printf("BA-02 done\n");

    /* ---- BA-03 plan update on the exact base; stale plan base */
    head_of(s, "plan", plan, &pref);
    s0 = take(s);
    batch_init(&b, 2, 4);
    b.plan_id = plan;
    b.plan_base = &pref;
    pd = plan_data(s, plan);
    b.plan_data_json = pd;   /* the caller's full document (the head it read); storage appends the created items */
    CHECK_EQ_INT(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e), BBF_OK);
    CHECK(r.created == 2 && !strcmp(r.plan_id, plan) && r.plan_ref.rev == pref.rev + 1);
    CHECK(items(s) == s0.items + 2 && plan_revs(s) == s0.plan_revs + 1);
    s0 = take(s);
    CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_CONFLICT && stg_contains(e.message, "stale_base"));   /* pref is now stale */
    CHECK(unchanged(s, &s0) && ids_cleared(ids, 2) && r.created == 0);
    printf("BA-03 done\n");

    /* ---- BA-04 expected heads */
    head_of(s, "content_item", one, &cref);
    {
        char op[37], d[300];
        bbf_rev_ref o2;
        ref_init(&o2);
        snprintf(d, sizeof d, "{\"title\":\"Tehran cafes for planners (v2)\",\"stage\":\"planned\",\"format\":\"carousel\"}");
        CHECK_EQ_INT(bbf_entity_update(s, &sc, "content_item", one, cref.rev, cref.sha256, d, &o2, op, &e), BBF_OK);   /* labelled other writer */
    }
    s0 = take(s);
    x[0].kind = "content_item"; x[0].id = one; x[0].rev = cref.rev; x[0].sha256 = cref.sha256;   /* what the preview read */
    batch_init(&b, 3, 0);
    b.expect = x; b.nexpect = 1;
    CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_CONFLICT && stg_contains(e.message, "stale_base"));
    CHECK(unchanged(s, &s0) && ids_cleared(ids, 3));
    printf("EVIDENCE BA-04 stale %s\n", e.message);
    head_of(s, "content_item", one, &cref);   /* same rev number, other sha: a different revision is still stale */
    x[0].rev = cref.rev; x[0].sha256 = "0000000000000000000000000000000000000000000000000000000000000000";
    CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_CONFLICT && stg_contains(e.message, "stale_base"));
    x[0].rev = 0;                                /* "absent" but it exists */
    CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_CONFLICT && stg_contains(e.message, "stale_base"));
    x[0].rev = cref.rev; x[0].sha256 = cref.sha256;
    {
        char op[37];
        CHECK_EQ_INT(bbf_entity_delete(s, &sc, "content_item", one, cref.rev, cref.sha256, op, &e), BBF_OK);
    }
    s0 = take(s);
    CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_CONFLICT && stg_contains(e.message, "deleted"));
    CHECK(unchanged(s, &s0));
    printf("BA-04 done\n");

    /* ---- BA-05 failure injection on item k of n (n = 6) and on the plan write (k = n) */
    head_of(s, "plan", plan, &pref);
    bbf_free(pd);
    pd = plan_data(s, plan);
    {
        static const long ks[] = { 0, 1, 2, 3, 4, 5, 6 };   /* I02: every k = 0..n (QA01 added k = 2, 4) */
        for (k = 0; k < (int)(sizeof ks / sizeof ks[0]); k++) {
            s0 = take(s);
            batch_init(&b, 6, 0);
            b.plan_id = plan; b.plan_base = &pref; b.plan_data_json = pd;
            bb_stg_test_batch_fail_at(ks[k]);
            res_init(&r);
            memset(ids, 'x', sizeof ids);
            CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_IO && stg_contains(e.message, "injected_failure"));
            bb_stg_test_batch_fail_at(-1);
            CHECK(r.created == 0 && r.failed_index == ks[k] && r.plan_id[0] == 0 && r.plan_ref.rev == 0 && ids_cleared(ids, 6));
            CHECK(unchanged(s, &s0));
            {
                snap s1 = take(s);
                printf("EVIDENCE BA-05 inject k=%ld of n=6%s: rc=BBF_E_IO failed_index=%lld created=%lu content_items %lld->%lld revisions %lld->%lld"
                       " plan_revisions %lld->%lld ops %lld->%lld\n", ks[k], ks[k] == 6 ? " (plan record write)" : ks[k] == 5 ? " (last item)" :
                       ks[k] == 0 ? " (first item)" : "", (long long)r.failed_index, (unsigned long)r.created, s0.items, s1.items, s0.revs, s1.revs, s0.plan_revs,
                       s1.plan_revs, s0.ops, s1.ops);
            }
        }
        /* the same application without injection commits all of it */
        s0 = take(s);
        CHECK_EQ_INT(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e), BBF_OK);
        CHECK(items(s) == s0.items + 6 && plan_revs(s) == s0.plan_revs + 1 && r.created == 6);
    }
    printf("BA-05 done\n");

    /* ---- BA-06 per-item policy refusals mid-batch */
    {
        const char *bad[4] = { DATA[0], DATA[1], "{\"title\":\"\",\"format\":\"reel\"}", DATA[3] };
        s0 = take(s);
        BBF_STRUCT_INIT_HEADER(b, bbf_content_batch, 1);
        b.n = 4; b.data_json = bad; b.to_stage = "planned"; b.board_digest = digest_now(s, &sc, g_dg);
        CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) != BBF_OK && r.failed_index == 2);
        CHECK(unchanged(s, &s0) && ids_cleared(ids, 4));
        printf("EVIDENCE BA-06 invalid item 2 of 4: %s failed_index=%lld\n", e.message, (long long)r.failed_index);
        batch_init(&b, 3, 0);
        b.to_stage = "filming";   /* not reachable from draft by one user transition: the per-item policy refuses item 0 */
        CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_STATE && r.failed_index == 0);
        CHECK(unchanged(s, &s0));
        b.to_stage = "approved";
        CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_STATE);
        CHECK(unchanged(s, &s0));
    }
    printf("BA-06 done\n");

    /* ---- BA-08 exact local plan approval (OD-PL-02) */
    head_of(s, "plan", plan, &pref);
    CHECK_EQ_INT(bbf_plan_approve(s, &sc, plan, &pref, "Hassan (local owner)", appr, &e), BBF_OK);
    CHECK(bb_stg_valid_id(appr));
    t = bbf_plan_approval_state_json(s, &sc, plan, &e);
    CHECK(t && stg_contains(t, "\"effective\":true") && stg_contains(t, "\"state\":\"effective\"") && stg_contains(t, "\"linked\":false"));
    printf("EVIDENCE BA-08 approval state %s\n", t ? t : "(null)");
    bbf_free(t);
    {
        bbf_rev_ref stale = pref;
        stale.rev = pref.rev - 1;
        CHECK(bbf_plan_approve(s, &sc, plan, &stale, "Hassan", appr2, &e) == BBF_E_CONFLICT && appr2[0] == 0 && stg_contains(e.message, "stale_base"));
    }
    s0 = take(s);
    bbf_free(pd);
    pd = plan_data(s, plan);
    batch_init(&b, 2, 6);
    b.plan_id = plan; b.plan_base = &pref; b.plan_data_json = pd; b.plan_approval_id = appr;
    CHECK_EQ_INT(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e), BBF_OK);   /* reuses the exact approval */
    CHECK(items(s) == s0.items + 2);
    t = bbf_plan_approval_state_json(s, &sc, plan, &e);   /* the applied plan revision is a new revision: approval stale */
    CHECK(t && stg_contains(t, "\"effective\":false") && stg_contains(t, "\"state\":\"stale\""));
    bbf_free(t);
    head_of(s, "plan", plan, &pref);
    s0 = take(s);
    CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_STATE && stg_contains(e.message, "approval_not_exact"));
    CHECK(unchanged(s, &s0));
    b.plan_approval_id = "00000000-0000-4000-8000-0000000000ff";
    CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_STATE && stg_contains(e.message, "approval_not_exact"));
    {   /* revoked: the approval entity's only allowed change */
        char op[37], *d;
        bbf_rev_ref ar, o2;
        CHECK_EQ_INT(bbf_plan_approve(s, &sc, plan, &pref, "Hassan (local owner)", appr2, &e), BBF_OK);
        head_of(s, "approval", appr2, &ar);
        snprintf(q, sizeof q, "SELECT json_set(data,'$.revoked_at','2026-12-11T10:00:00.000Z') FROM entity_head WHERE kind='approval' AND id='%s'", appr2);
        d = stg_sql_text(s, q);
        ref_init(&o2);
        CHECK_EQ_INT(bbf_entity_update(s, &sc, "approval", appr2, ar.rev, ar.sha256, d, &o2, op, &e), BBF_OK);
        bbf_free(d);
        t = bbf_plan_approval_state_json(s, &sc, plan, &e);
        CHECK(t && stg_contains(t, "\"state\":\"revoked\"") && stg_contains(t, "\"effective\":false"));
        bbf_free(t);
        s0 = take(s);
        b.plan_approval_id = appr2;
        CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_STATE && stg_contains(e.message, "approval_not_exact"));
        CHECK(unchanged(s, &s0));
    }
    printf("BA-08 done\n");

    /* ---- BA-09 durability across close + reopen */
    {
        long long n_items = items(s), n_revs = revs(s);
        char ws[37];
        bbf_strlcpy(ws, s->id, sizeof ws);
        bbf_store_close(s);
        s = bbf_store_open(&v->cfg, ws, &e);
        CHECK(s != NULL);
        if (!s) return;
        use(s, &sc);
        CHECK(items(s) == n_items && revs(s) == n_revs);
        snprintf(q, sizeof q, "SELECT json_array_length(data,'$.items') FROM entity_head WHERE kind='plan' AND id='%s'", plan);
        CHECK(stg_sql_int(s, q) == 14);
    }
    printf("BA-09 done\n");
    bbf_free(pd);
    g_s = NULL;
    bbf_store_close(s);
}

static void test_linked(stg_env *v) {
    bbf_error e;
    char b1[37], ids[NMAX][37], appr[37], *t;
    bbf_scope sc;
    bbf_content_batch b;
    bbf_content_batch_result r;
    bbf_rev_ref pref;
    snap s0;
    bbf_store *s = fresh(v, "plan batch linked", b1, &sc);
    CHECK(s != NULL);
    if (!s) return;
    CHECK(bbf_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    use(s, &sc);
    /* BA-07 unknown authority (awaiting /me): read only */
    s0 = take(s);
    batch_init(&b, 3, 0);
    b.plan_data_json = PLAN0;
    res_init(&r);
    CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_FORBIDDEN && stg_contains(e.message, "permission_unknown"));
    CHECK(unchanged(s, &s0) && ids_cleared(ids, 3));
    printf("EVIDENCE BA-07 linked unknown: %s\n", e.message);
    CHECK(bb_store_set_authority(s, "viewer", 1, ACC, 0, &e) == BBF_OK);
    CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_FORBIDDEN && stg_contains(e.message, "forbidden"));
    CHECK(unchanged(s, &s0));
    printf("EVIDENCE BA-07 linked viewer: %s\n", e.message);
    CHECK(bb_store_set_authority(s, "editor", 1, ACC, 0, &e) == BBF_OK);
    {   /* BA-07L (I02, QA01): every k = 0..n on a LINKED verified-editor store, where every write also queues sync ops */
        long k;
        for (k = 0; k <= 3; k++) {
            snap a;
            batch_init(&b, 3, 0);
            b.plan_data_json = PLAN0;
            a = take(s);
            bb_stg_test_batch_fail_at(k);
            CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_IO && r.failed_index == k && ids_cleared(ids, 3));
            bb_stg_test_batch_fail_at(-1);
            CHECK(unchanged(s, &a));
            printf("EVIDENCE BA-07L linked inject k=%ld of n=3: items %lld revisions %lld plan_revisions %lld ops %lld (unchanged)\n", k, a.items, a.revs,
                   a.plan_revs, a.ops);
        }
        batch_init(&b, 3, 0);
        b.plan_data_json = PLAN0;
    }
    CHECK_EQ_INT(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e), BBF_OK);
    CHECK(items(s) == s0.items + 3 && ops(s) > s0.ops);
    head_of(s, "plan", r.plan_id, &pref);
    CHECK(bb_store_set_authority(s, "admin", 1, ACC, 0, &e) == BBF_OK);
    CHECK(bbf_plan_approve(s, &sc, r.plan_id, &pref, "admin", appr, &e) == BBF_E_UNSUPPORTED && stg_contains(e.message, "linked_approval_unavailable"));
    t = bbf_plan_approval_state_json(s, &sc, r.plan_id, &e);
    CHECK(t && stg_contains(t, "\"linked\":true") && stg_contains(t, "\"effective\":false"));
    bbf_free(t);
    {
        char plan[37];
        bbf_strlcpy(plan, r.plan_id, sizeof plan);
        s0 = take(s);
        batch_init(&b, 2, 3);
        b.plan_id = plan; b.plan_base = &pref; b.plan_data_json = PLAN0;
        b.plan_approval_id = "00000000-0000-4000-8000-0000000000aa";
        CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_UNSUPPORTED && stg_contains(e.message, "linked_approval_unavailable"));
        CHECK(unchanged(s, &s0));
    }
    printf("BA-07 done\n");
    g_s = NULL;
    bbf_store_close(s);
}

/* ======================================================================== PH03-W06-I02 permanent QA01 probes */
static char *jx(bbf_store *s, const char *json, const char *path) {   /* json_extract on the store's SQLite; owned */
    return bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), "SELECT json_extract(?1, ?2)", "ss", json, path);
}
static long long plans(bbf_store *s) { return stg_sql_int(s, "SELECT count(*) FROM entity_head WHERE kind='plan'"); }
/* the canonical form of bb_stg_batch.h, built independently in SQL and hashed here */
static void digest_independent(bbf_store *s, const bbf_scope *sc, char out[65]) {
    char q[1600], *t;
    snprintf(q, sizeof q,
             "SELECT 'bb.board_digest.v1'||char(10)||'scope'||char(9)||'%s'||char(9)||'%s'||char(10)||"
             " COALESCE((SELECT group_concat(l,'') FROM (SELECT kind||char(9)||id||char(9)||rev||char(9)||sha256||char(9)||"
             "  (CASE WHEN deleted_ms IS NULL THEN 0 ELSE 1 END)||char(10) AS l FROM entity_head WHERE workspace_id='%s' AND brand_id='%s'"
             "  AND kind IN ('content_item','plan') ORDER BY kind, id)),'')||'count'||char(9)||(SELECT count(*) FROM entity_head"
             "  WHERE workspace_id='%s' AND brand_id='%s' AND kind IN ('content_item','plan'))||char(10)",
             sc->workspace_id, sc->brand_id, sc->workspace_id, sc->brand_id, sc->workspace_id, sc->brand_id);
    t = stg_sql_text(s, q);
    out[0] = 0;
    if (t) bbf_sha256_hex(t, strlen(t), out);
    bbf_free(t);
}
static int apply_new_plan(bbf_store *s, const bbf_scope *sc, size_t n, const char *digest, char (*ids)[37], bbf_content_batch_result *r, bbf_error *e) {
    bbf_content_batch b;
    BBF_STRUCT_INIT_HEADER(b, bbf_content_batch, 1);
    b.n = n; b.data_json = DATA; b.slot_dates = DATES; b.to_stage = "planned";
    b.plan_data_json = PLAN0;
    b.board_digest = digest;
    res_init(r);
    return bbf_content_create_staged_batch(s, sc, &b, ids, r, e);
}
static int write_fx(stg_env *v, const char *ws, const char *brand, const char *digest) {
    char p[BB_STG_PATH_MAX], t[200];
    bb_stg_join(p, sizeof p, v->root, "fx.txt");
    snprintf(t, sizeof t, "%s %s %s", ws, brand, digest ? digest : "-");
    return stg_write_text(p, t);
}

/* child processes: "<self> apply|crash <root>": apply = wait for <root>/go, then one plan application with the digest
 * of fx.txt (exit 0 ok, 3 stale_base, 4 busy, 5 other); crash = one plan application on a fresh preview (BBF_CRASH_AT
 * set by the parent exits 77 inside it) */
static int child(const char *mode, const char *root) {
    stg_env w;
    char p[BB_STG_PATH_MAX], *txt = NULL, ws[37], brand[37], dg[80], ids[NMAX][37];
    size_t n;
    bbf_error e;
    bbf_store *s;
    bbf_scope sc;
    bbf_content_batch_result r;
    int rc;
    if (!root) return 9;
    stg_env_reuse(&w, root);
    bb_stg_join(p, sizeof p, w.root, "fx.txt");
    if (bb_stg_read_file(p, &txt, &n, 400) || sscanf(txt, "%36s %36s %79s", ws, brand, dg) != 3) { bbf_free(txt); return 2; }
    bbf_free(txt);
    s = bbf_store_open(&w.cfg, ws, &e);
    if (!s || bbf_scope_for(s, brand, &sc, &e)) return 6;
    if (!strcmp(mode, "apply")) {
        bb_stg_join(p, sizeof p, w.root, "go");
        if (!stg_wait_file(p, 20000)) return 7;
    } else digest_now(s, &sc, dg);
    rc = apply_new_plan(s, &sc, 3, dg, ids, &r, &e);
    bbf_store_close(s);
    if (rc == BBF_OK) return 0;
    if (rc == BBF_E_CONFLICT && stg_contains(e.message, "stale_base")) return 3;
    if (rc == BBF_E_BUSY) return 4;
    fprintf(stderr, "child %s: %s\n", mode, e.message);
    return 5;
}

/* BA-10 canonical board digest */
static void test_digest(stg_env *v) {
    bbf_error e;
    char b1[37], b2[37], ws[37], d0[65], d1[65], ind[65], id[37], op[37], plan[37], appr[37], *snapj, *t;
    bbf_scope sc, sc2;
    bbf_rev_ref r, pref;
    int64_t heads = -1;
    bbf_store *s = fresh(v, "digest", b1, &sc);
    ref_init(&pref);
    CHECK(s != NULL);
    if (!s) return;
    bbf_strlcpy(ws, s->id, sizeof ws);
    CHECK_EQ_INT(bbf_board_digest(s, &sc, d0, &heads, &e), BBF_OK);
    digest_independent(s, &sc, ind);
    CHECK(heads == 0 && strlen(d0) == 64 && !strcmp(d0, ind));
    printf("EVIDENCE BA-10 empty board digest %s heads 0 (independent %s)\n", d0, ind);
    ref_init(&r);
    CHECK_EQ_INT(bbf_content_create_staged(s, &sc, DATA[0], "planned", id, &r, &e), BBF_OK);
    CHECK_EQ_INT(bbf_board_digest(s, &sc, d1, &heads, &e), BBF_OK);
    digest_independent(s, &sc, ind);
    CHECK(heads == 1 && strcmp(d0, d1) && !strcmp(d1, ind));
    bbf_strlcpy(d0, d1, sizeof d0);
    CHECK_EQ_INT(bbf_board_digest(s, &sc, d1, &heads, &e), BBF_OK);
    CHECK(!strcmp(d0, d1));                                                       /* deterministic */
    {   /* revision change */
        char d[200];
        bbf_rev_ref o2;
        ref_init(&o2);
        snprintf(d, sizeof d, "{\"title\":\"Saffron tea ritual (v2)\",\"stage\":\"planned\",\"format\":\"carousel\"}");
        CHECK_EQ_INT(bbf_entity_update(s, &sc, "content_item", id, r.rev, r.sha256, d, &o2, op, &e), BBF_OK);
        r = o2;
    }
    CHECK_EQ_INT(bbf_board_digest(s, &sc, d1, &heads, &e), BBF_OK);
    digest_independent(s, &sc, ind);
    CHECK(heads == 1 && strcmp(d0, d1) && !strcmp(d1, ind));
    bbf_strlcpy(d0, d1, sizeof d0);
    CHECK_EQ_INT(bbf_entity_create(s, &sc, "plan", NULL, PLAN0, plan, &pref, op, &e), BBF_OK);   /* a plan head */
    CHECK_EQ_INT(bbf_board_digest(s, &sc, d1, &heads, &e), BBF_OK);
    digest_independent(s, &sc, ind);
    CHECK(heads == 2 && strcmp(d0, d1) && !strcmp(d1, ind));
    bbf_strlcpy(d0, d1, sizeof d0);
    CHECK_EQ_INT(bbf_plan_approve(s, &sc, plan, &pref, "Hassan", appr, &e), BBF_OK);   /* approvals are not board heads */
    CHECK_EQ_INT(bbf_brand_create(s, "B", "en", b2, &e), BBF_OK);                       /* another brand of the workspace */
    stg_scope(s, b2, &sc2);
    {
        char other[37];
        bbf_rev_ref o;
        ref_init(&o);
        CHECK_EQ_INT(bbf_content_create_staged(s, &sc2, DATA[1], "planned", other, &o, &e), BBF_OK);
    }
    CHECK_EQ_INT(bbf_board_digest(s, &sc, d1, &heads, &e), BBF_OK);
    CHECK(heads == 2 && !strcmp(d0, d1));
    CHECK_EQ_INT(bbf_entity_delete(s, &sc, "content_item", id, r.rev, r.sha256, op, &e), BBF_OK);   /* deletion state */
    CHECK_EQ_INT(bbf_board_digest(s, &sc, d1, &heads, &e), BBF_OK);
    digest_independent(s, &sc, ind);
    CHECK(heads == 2 && strcmp(d0, d1) && !strcmp(d1, ind));                         /* the tombstone stays counted */
    /* the snapshot carries the same digest and the live rows */
    snapj = bbf_board_snapshot_json(s, &sc, &e);
    CHECK(snapj != NULL);
    t = snapj ? jx(s, snapj, "$.board_digest") : NULL;
    CHECK(t && !strcmp(t, d1));
    bbf_free(t);
    t = snapj ? jx(s, snapj, "$.heads") : NULL;
    CHECK(t && !strcmp(t, "2"));
    bbf_free(t);
    t = snapj ? bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), "SELECT json_array_length(?1,'$.content_items') || '|' || json_array_length(?1,'$.plans')"
                                  " || '|' || json_extract(?1,'$.format')", "s", snapj) : NULL;
    CHECK(t && !strcmp(t, "0|1|bb.board_digest.v1"));
    printf("EVIDENCE BA-10 snapshot rows|plans|format %s digest %s\n", t ? t : "(null)", d1);
    bbf_free(t);
    bbf_free(snapj);
    CHECK(bbf_store_tx_depth(s) == 0 && sqlite3_get_autocommit((sqlite3 *)bb_stg_test_sqlite(s)));
    printf("BA-10 done\n");
    bbf_store_close(s);
}

/* BA-11 concurrent changes after the preview; BA-12 duplicate first Apply; BA-13 separate legitimate plan */
static void test_concurrent(stg_env *v) {
    bbf_error e;
    char b1[37], ws[37], d0[65], ids[NMAX][37], ids2[NMAX][37], a[37], c[37], op[37], pl[37];
    bbf_scope sc;
    bbf_content_batch_result r;
    bbf_rev_ref ra, rc_, rp;
    snap s0;
    bbf_store *s2, *s = fresh(v, "concurrent", b1, &sc);
    CHECK(s != NULL);
    if (!s) return;
    bbf_strlcpy(ws, s->id, sizeof ws);
    s2 = bbf_store_open(&v->cfg, ws, &e);   /* the other writer: a second connection (another session) */
    CHECK(s2 != NULL);
    if (!s2) { bbf_store_close(s); return; }
    ref_init(&ra); ref_init(&rc_); ref_init(&rp);
    CHECK_EQ_INT(bbf_content_create_staged(s, &sc, DATA[6], "planned", a, &ra, &e), BBF_OK);
    CHECK_EQ_INT(bbf_content_create_staged(s, &sc, DATA[7], "planned", c, &rc_, &e), BBF_OK);
    /* (i) creation after the preview (QA01 P6 / B-1) */
    digest_now(s, &sc, d0);
    {
        char x[37];
        bbf_rev_ref rx;
        ref_init(&rx);
        CHECK_EQ_INT(bbf_content_create_staged(s2, &sc, DATA[5], "planned", x, &rx, &e), BBF_OK);
    }
    s0 = take(s);
    CHECK(apply_new_plan(s, &sc, 6, d0, ids, &r, &e) == BBF_E_CONFLICT && stg_contains(e.message, "stale_base") && r.created == 0 && ids_cleared(ids, 6));
    CHECK(unchanged(s, &s0));
    printf("EVIDENCE BA-11 created after preview: %s\n", e.message);
    /* (ii) a revision change after the preview */
    digest_now(s, &sc, d0);
    {
        char d[200];
        bbf_rev_ref o2;
        ref_init(&o2);
        snprintf(d, sizeof d, "{\"title\":\"Forest Walk (other writer)\",\"stage\":\"planned\",\"format\":\"reel\"}");
        CHECK_EQ_INT(bbf_entity_update(s2, &sc, "content_item", a, ra.rev, ra.sha256, d, &o2, op, &e), BBF_OK);
    }
    s0 = take(s);
    CHECK(apply_new_plan(s, &sc, 6, d0, ids, &r, &e) == BBF_E_CONFLICT && stg_contains(e.message, "stale_base"));
    CHECK(unchanged(s, &s0));
    printf("EVIDENCE BA-11 revision changed after preview: %s\n", e.message);
    /* (iii) a deletion after the preview */
    digest_now(s, &sc, d0);
    CHECK_EQ_INT(bbf_entity_delete(s2, &sc, "content_item", c, rc_.rev, rc_.sha256, op, &e), BBF_OK);
    s0 = take(s);
    CHECK(apply_new_plan(s, &sc, 6, d0, ids, &r, &e) == BBF_E_CONFLICT && stg_contains(e.message, "stale_base"));
    CHECK(unchanged(s, &s0));
    printf("EVIDENCE BA-11 deleted after preview: %s\n", e.message);
    /* (iv) a plan created after the preview */
    digest_now(s, &sc, d0);
    CHECK_EQ_INT(bbf_entity_create(s2, &sc, "plan", NULL, PLAN0, pl, &rp, op, &e), BBF_OK);
    s0 = take(s);
    CHECK(apply_new_plan(s, &sc, 6, d0, ids, &r, &e) == BBF_E_CONFLICT && stg_contains(e.message, "stale_base"));
    CHECK(unchanged(s, &s0));
    /* (v) one character of the digest */
    digest_now(s, &sc, d0);
    d0[0] = d0[0] == '0' ? '1' : '0';
    CHECK(apply_new_plan(s, &sc, 6, d0, ids, &r, &e) == BBF_E_CONFLICT && stg_contains(e.message, "stale_base"));
    CHECK(unchanged(s, &s0));
    printf("BA-11 done\n");

    /* BA-12 duplicate first Apply from ONE preview, two sessions */
    {
        char b9[37];
        bbf_scope s9;
        bbf_store *t1 = fresh(v, "duplicate first apply", b9, &s9), *t2;
        long long n0;
        CHECK(t1 != NULL);
        if (t1) {
            t2 = bbf_store_open(&v->cfg, t1->id, &e);
            CHECK(t2 != NULL);
            digest_now(t1, &s9, d0);                                       /* the one preview both sessions show */
            CHECK(plans(t1) == 0);
            CHECK_EQ_INT(apply_new_plan(t1, &s9, 4, d0, ids, &r, &e), BBF_OK);
            s0 = take(t1);
            n0 = plans(t1);
            CHECK(t2 && apply_new_plan(t2, &s9, 4, d0, ids2, &r, &e) == BBF_E_CONFLICT && stg_contains(e.message, "stale_base") && ids_cleared(ids2, 4));
            CHECK(unchanged(t1, &s0) && plans(t1) == 1 && n0 == 1 && items(t1) == 4);
            printf("EVIDENCE BA-12 duplicate first apply, second session: %s (plans %lld items %lld)\n", e.message, plans(t1), items(t1));
            /* BA-13 a separate legitimate plan from a FRESH preview */
            digest_now(t2, &s9, d0);
            CHECK(t2 && apply_new_plan(t2, &s9, 2, d0, ids2, &r, &e) == BBF_OK);
            CHECK(plans(t1) == 2 && items(t1) == 6 && strcmp(r.plan_id, "") && r.plan_ref.rev == 1);
            printf("EVIDENCE BA-13 separate plan from a fresh preview: plans %lld items %lld\n", plans(t1), items(t1));
            bbf_store_close(t2);
            bbf_store_close(t1);
        }
    }
    /* BA-12 two PROCESSES released together with the same preview */
    {
        char b9[37], p[BB_STG_PATH_MAX];
        bbf_scope s9;
        bbf_store *t1 = fresh(v, "duplicate first apply processes", b9, &s9);
        intptr_t c1, c2;
        int x1, x2;
        CHECK(t1 != NULL);
        if (t1) {
            digest_now(t1, &s9, d0);
            CHECK_EQ_INT(write_fx(v, t1->id, b9, d0), BBF_OK);
            bb_stg_join(p, sizeof p, v->root, "go");
            bb_stg_remove(p);
            c1 = stg_spawn(g_self, "apply", v->root);
            c2 = stg_spawn(g_self, "apply", v->root);
            CHECK(c1 != -1 && c2 != -1);
            stg_sleep_ms(300);
            CHECK_EQ_INT(stg_write_text(p, "go"), BBF_OK);
            x1 = c1 != -1 ? stg_wait(c1) : -1;
            x2 = c2 != -1 ? stg_wait(c2) : -1;
            printf("EVIDENCE BA-12 two processes, one preview: exits %d and %d, plans %lld items %lld\n", x1, x2, plans(t1), items(t1));
            CHECK((x1 == 0 && x2 == 3) || (x1 == 3 && x2 == 0));
            CHECK(plans(t1) == 1 && items(t1) == 3);
            bb_stg_remove(p);
            bbf_store_close(t1);
        }
    }
    printf("BA-12 done\nBA-13 done\n");
    bbf_store_close(s2);
    bbf_store_close(s);
}

/* BA-14 real SQLITE_FULL */
static void test_full(stg_env *v) {
    bbf_error e;
    char b1[37], d0[65], ids[NMAX][37], q[120];
    bbf_scope sc;
    bbf_content_batch_result r;
    snap s0;
    long long pc;
    int k, rc;
    bbf_store *s = fresh(v, "sqlite full", b1, &sc);
    CHECK(s != NULL);
    if (!s) return;
    stg_sql_exec(s, "PRAGMA wal_checkpoint(TRUNCATE)");
    /* the database may grow by page_count + k pages only; k rises until the application fits. Every attempt that hits
     * the real SQLITE_FULL must leave nothing behind; the first that fits commits whole. */
    {
        int refused = 0, committed = 0;
        for (k = 0; k <= 64 && !committed; k++) {
            s0 = take(s);
            pc = stg_sql_int(s, "PRAGMA page_count");
            snprintf(q, sizeof q, "PRAGMA max_page_count=%lld", pc + k);
            stg_sql_exec(s, q);
            digest_now(s, &sc, d0);
            memset(&e, 0, sizeof e);
            rc = apply_new_plan(s, &sc, 6, d0, ids, &r, &e);
            stg_sql_exec(s, "PRAGMA max_page_count=1073741823");
            CHECK(bbf_store_tx_depth(s) == 0 && sqlite3_get_autocommit((sqlite3 *)bb_stg_test_sqlite(s)));
            if (rc == BBF_OK) {
                committed = 1;
                CHECK(items(s) == s0.items + 6 && plans(s) == 1 && r.created == 6);
                printf("EVIDENCE BA-14 max_page_count=page_count+%d: committed whole (items %lld->%lld)\n", k, s0.items, items(s));
            } else {
                refused++;
                CHECK(rc == BBF_E_DISK_FULL && r.created == 0 && ids_cleared(ids, 6));
                CHECK(unchanged(s, &s0));
                printf("EVIDENCE BA-14 SQLITE_FULL max_page_count=page_count+%d: rc=%s failed_index=%lld (%s); items %lld revisions %lld plan_revisions %lld"
                       " ops %lld unchanged\n", k, bbf_status_name(rc), (long long)r.failed_index, e.message, s0.items, s0.revs, s0.plan_revs, s0.ops);
            }
        }
        CHECK(refused >= 2 && committed);
    }
    printf("BA-14 done\n");
    bbf_store_close(s);
}

/* BA-15 process death inside the application, then restart */
static void test_crash(stg_env *v) {
    static const char *const pts[] = { "storage.create_staged_batch.after_preconditions", "storage.create_staged.after_draft",
                                       "storage.create_staged_batch.after_item", "storage.create_staged_batch.after_plan", "storage.tx.before_commit" };
    bbf_error e;
    char b1[37], ws[37];
    bbf_scope sc;
    snap s0, s1;
    size_t i;
    bbf_store *s = fresh(v, "crash", b1, &sc);
    CHECK(s != NULL);
    if (!s) return;
    bbf_strlcpy(ws, s->id, sizeof ws);
    CHECK_EQ_INT(write_fx(v, ws, b1, NULL), BBF_OK);
    for (i = 0; i < sizeof pts / sizeof pts[0]; i++) {
        int x;
        s0 = take(s);
        bbf_store_close(s);
        x = stg_child(g_self, "crash", v->root, pts[i]);
        s = bbf_store_open(&v->cfg, ws, &e);                                  /* restart */
        CHECK(s != NULL);
        if (!s) return;
        s1 = take(s);
        CHECK(x == 77 && unchanged(s, &s0));
        CHECK(stg_sql_int(s, "SELECT count(*) FROM pragma_integrity_check WHERE integrity_check='ok'") == 1);
        printf("EVIDENCE BA-15 crash at %s: exit %d, after restart items %lld->%lld revisions %lld->%lld plans %lld->%lld ops %lld->%lld\n", pts[i], x,
               s0.items, s1.items, s0.revs, s1.revs, s0.plan_revs, s1.plan_revs, s0.ops, s1.ops);
    }
    bbf_store_close(s);
    CHECK_EQ_INT(stg_child(g_self, "crash", v->root, NULL), 0);             /* the same application without a crash */
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s != NULL);
    if (!s) return;
    CHECK(items(s) == 3 && plans(s) == 1);
    printf("BA-15 done\n");
    bbf_store_close(s);
}

/* clones the (kind, tmpl) revision rows and head row n times under ids 00000001-0000-4000-8000-000000000001...; SQLite rc */
static int clone_heads(bbf_store *s, const char *kind, const char *tmpl, int n) {
    static const char *const tabs[2] = { "entity_revision", "entity_head" };
    char cols[2000], sel[2400], q[8192], *names;
    int t, rc = SQLITE_OK;
    for (t = 0; t < 2 && rc == SQLITE_OK; t++) {
        snprintf(q, sizeof q, "SELECT group_concat(name, ',') FROM pragma_table_info('%s')", tabs[t]);
        names = stg_sql_text(s, q);
        if (!names) return SQLITE_ERROR;
        snprintf(cols, sizeof cols, "%s", names);
        {   /* the same list with id replaced by the generated id */
            char *tok, buf[2000];
            sel[0] = 0;
            snprintf(buf, sizeof buf, "%s", names);
            for (tok = strtok(buf, ","); tok; tok = strtok(NULL, ",")) {
                if (sel[0]) strncat(sel, ",", sizeof sel - strlen(sel) - 1);
                strncat(sel, strcmp(tok, "id") ? tok : "printf('%08x-0000-4000-8000-%012x', c.i, c.i)", sizeof sel - strlen(sel) - 1);
            }
        }
        bbf_free(names);
        snprintf(q, sizeof q, "WITH RECURSIVE c(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM c WHERE i < %d)"
                              " INSERT INTO %s(%s) SELECT %s FROM %s, c WHERE kind='%s' AND id='%s'", n, tabs[t], cols, sel, tabs[t], kind, tmpl);
        rc = stg_sql_exec(s, q);
        if (rc != SQLITE_OK) printf("  clone %s: %s\n", tabs[t], sqlite3_errmsg((sqlite3 *)bb_stg_test_sqlite(s)));
    }
    return rc;
}

/* BA-16 the board bound */
static void test_bound(stg_env *v) {
    bbf_error e;
    char b1[37], d0[65], dz[65], ids[NMAX][37], id[37], op[37], pl[37], *j;
    bbf_scope sc;
    bbf_content_batch_result r;
    bbf_rev_ref rr, rp;
    snap s0;
    int64_t heads = 0;
    int i, ok = 1;
    double t0;
    bbf_store *s = fresh(v, "board bound", b1, &sc);
    CHECK(s != NULL);
    if (!s) return;
    ref_init(&rr);
    ref_init(&rp);
    t0 = stg_now();
    /* fixture fill (labelled): one content item and one plan through the API, then their revision + head rows cloned
     * under new ids in SQL, so the board holds exactly BBF_BOARD_MAX heads in seconds (10 000 API creates take minutes
     * on slow CI disks; the digest reads exactly these tables either way) */
    ok = bbf_content_create_staged(s, &sc, DATA[0], "draft", id, &rr, &e) == BBF_OK;
    if (ok) ok = bbf_entity_create(s, &sc, "plan", NULL, PLAN0, pl, &rp, op, &e) == BBF_OK;
    if (ok) ok = clone_heads(s, "content_item", id, BBF_BOARD_MAX - 2) == SQLITE_OK;
    CHECK(ok);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM pragma_integrity_check WHERE integrity_check='ok'") == 1);
    (void)i;
    printf("EVIDENCE BA-16 filled %lld content items + %lld plan (fixture clone) in %.2fs\n", items(s), plans(s), stg_now() - t0);
    /* exactly at the bound: the snapshot and the application work */
    j = bbf_board_snapshot_json(s, &sc, &e);
    CHECK(j != NULL);
    bbf_free(j);
    CHECK_EQ_INT(bbf_board_digest(s, &sc, d0, &heads, &e), BBF_OK);
    CHECK(heads == BBF_BOARD_MAX);
    t0 = stg_now();
    CHECK_EQ_INT(apply_new_plan(s, &sc, 1, d0, ids, &r, &e), BBF_OK);   /* board 10000 -> 10002 (1 item + 1 plan) */
    printf("EVIDENCE BA-16 at the bound: heads %lld, apply ok in %.2fs\n", (long long)heads, stg_now() - t0);
    /* past the bound: refused, never truncated */
    CHECK(bbf_board_digest(s, &sc, dz, &heads, &e) == BBF_E_STATE && stg_contains(e.message, "board_too_large") && dz[0] == 0 && heads == BBF_BOARD_MAX + 2);
    CHECK(bbf_board_snapshot_json(s, &sc, &e) == NULL && stg_contains(e.message, "board_too_large"));
    CHECK(bbf_store_tx_depth(s) == 0 && sqlite3_get_autocommit((sqlite3 *)bb_stg_test_sqlite(s)));
    printf("EVIDENCE BA-16 past the bound: %s\n", e.message);
    s0 = take(s);
    CHECK(apply_new_plan(s, &sc, 2, d0, ids, &r, &e) == BBF_E_STATE && stg_contains(e.message, "board_too_large") && ids_cleared(ids, 2));
    CHECK(unchanged(s, &s0));
    {   /* a deleted head still counts: deleting does not bring the board under the bound */
        bbf_rev_ref h;
        head_of(s, "content_item", id, &h);
        CHECK_EQ_INT(bbf_entity_delete(s, &sc, "content_item", id, h.rev, h.sha256, op, &e), BBF_OK);
        CHECK(bbf_board_digest(s, &sc, dz, &heads, &e) == BBF_E_STATE && heads == BBF_BOARD_MAX + 2);
    }
    {   /* an expected-head inventory past the bound is refused as a whole */
        size_t nx = (size_t)BBF_BOARD_MAX + BBF_CONTENT_BATCH_MAX * 3;
        bbf_batch_expect *x = (bbf_batch_expect *)calloc(nx, sizeof *x);
        bbf_content_batch b;
        size_t q;
        CHECK(x != NULL);
        if (x) {
            for (q = 0; q < nx; q++) { x[q].kind = "content_item"; x[q].id = id; x[q].rev = 0; }
            BBF_STRUCT_INIT_HEADER(b, bbf_content_batch, 1);
            b.n = 1; b.data_json = DATA; b.to_stage = "planned"; b.board_digest = d0; b.nexpect = nx; b.expect = x;
            res_init(&r);
            s0 = take(s);
            CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_STATE && stg_contains(e.message, "board_too_large"));
            CHECK(unchanged(s, &s0));
            free(x);
        }
    }
    printf("BA-16 done\n");
    bbf_store_close(s);
}

/* BA-17 preview / digest snapshot consistency */
static bbf_store *g_other;
static bbf_scope g_other_sc;
static int g_hook_rc = -100;
static void other_writer(void *u) {
    char x[37];
    bbf_rev_ref rx;
    bbf_error e;
    (void)u;
    ref_init(&rx);
    g_hook_rc = bbf_content_create_staged(g_other, &g_other_sc, DATA[4], "planned", x, &rx, &e);
}
static void test_snapshot(stg_env *v) {
    bbf_error e;
    char b1[37], d0[65], dnow[65], ids[NMAX][37], x[37], *j, *t;
    bbf_scope sc;
    bbf_content_batch_result r;
    bbf_rev_ref rx;
    snap s0;
    bbf_store *s = fresh(v, "snapshot", b1, &sc);
    CHECK(s != NULL);
    if (!s) return;
    g_other = bbf_store_open(&v->cfg, s->id, &e);
    g_other_sc = sc;
    CHECK(g_other != NULL);
    if (!g_other) { bbf_store_close(s); return; }
    ref_init(&rx);
    CHECK_EQ_INT(bbf_content_create_staged(s, &sc, DATA[0], "planned", x, &rx, &e), BBF_OK);
    CHECK_EQ_INT(bbf_content_create_staged(s, &sc, DATA[1], "planned", x, &rx, &e), BBF_OK);
    digest_now(s, &sc, d0);
    bb_stg_test_snapshot_hook(other_writer, NULL);   /* another connection commits INSIDE the preview's read */
    j = bbf_board_snapshot_json(s, &sc, &e);
    bb_stg_test_snapshot_hook(NULL, NULL);
    CHECK(j != NULL && g_hook_rc == BBF_OK);
    t = j ? bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), "SELECT json_extract(?1,'$.board_digest') || '|' || json_array_length(?1,'$.content_items')"
                              " || '|' || json_extract(?1,'$.heads')", "s", j) : NULL;
    {
        char want[100];
        snprintf(want, sizeof want, "%s|2|2", d0);
        CHECK(t && !strcmp(t, want));   /* rows and digest describe the same state: the one before the concurrent commit */
    }
    printf("EVIDENCE BA-17 snapshot with a concurrent commit inside it: digest|rows|heads %s; store now holds %lld items\n", t ? t : "(null)", items(s));
    CHECK(items(s) == 3 && strcmp(digest_now(s, &sc, dnow), d0));
    s0 = take(s);
    CHECK(apply_new_plan(s, &sc, 2, d0, ids, &r, &e) == BBF_E_CONFLICT && stg_contains(e.message, "stale_base"));   /* made from it: stale */
    CHECK(unchanged(s, &s0));
    bbf_free(t);
    bbf_free(j);
    CHECK(bbf_store_tx_depth(s) == 0 && sqlite3_get_autocommit((sqlite3 *)bb_stg_test_sqlite(s)));
    {   /* control: two separate reads (as the I01 preview did) straddling a commit describe two different states */
        char *l;
        long long n;
        digest_now(s, &sc, d0);
        other_writer(NULL);
        l = bbf_entity_list_json(s, &sc, "content_item", 0, &e);
        t = l ? bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), "SELECT json_array_length(?1)", "s", l) : NULL;
        n = t ? atoll(t) : -1;
        CHECK(n == 4 && strcmp(digest_now(s, &sc, dnow), d0));
        printf("EVIDENCE BA-17 control: separate reads give rows=%lld with a digest of the 3-row state\n", n);
        bbf_free(t);
        bbf_free(l);
    }
    printf("BA-17 done\n");
    bbf_store_close(g_other);
    g_other = NULL;
    bbf_store_close(s);
}

/* ---- BA-18 PH03-W06-I03 (QA02 AC-2) as closed by BB-SYNC-I01 (A-D2): the link of never-acknowledged plans that carry
 *      the PLAN-03 members is decided by the canonical emission boundary on capability evidence bound to origin, account
 *      and tenant, recorded through storage's own entry point (never a setting a caller can write). */
static long long linked_rows(bbf_store *s) { return stg_sql_int(s, "SELECT count(*) FROM sync_state WHERE link_state <> 'local'"); }
static long long auth_rows(bbf_store *s) { return stg_sql_int(s, "SELECT count(*) FROM workspace_setting WHERE substr(k,1,10)='authority/'"); }
#define ORIGIN_A "https://a.blueberry.test"
#define TEN_B "3a4b5c6d-7e8f-4a3b-9c4d-5e6f7a8b9c0d"
static void test_link_gate(stg_env *v) {
    bbf_error e;
    char b1[37], pid[37], op[37], *d0, *d1;
    bbf_scope sc;
    bbf_rev_ref r;
    snap s0;
    long long a0;
    /* every evidence that must NOT establish 1.2.0: none, unbound, no/old/unparsable version, another tenant/account,
     * invalidated, superseded by an older server, and a restart (session lost) */
    enum { NONE, UNBOUND, EMPTY, OLD, OLD9, SHORT, VPFX, RC, OTHER_TENANT, OTHER_ACC, INVALIDATED, DOWNGRADED, RESTART, NCASE };
    static const char *const NAMES[NCASE] = { "none", "unbound", "\"\"", "1.1.0", "1.1.9", "1.2", "v1.2.0", "1.2.0-rc1", "other tenant",
                                               "other account", "invalidated", "1.2.0 then 1.1.0", "restart" };
    int k;
    bbf_store *s = fresh(v, "link gate", b1, &sc);
    CHECK(!strcmp(BB_STG_PLAN_MEMBERS_SINCE, "1.2.0"));
    CHECK(s != NULL);
    if (!s) return;
    /* A-D3: no caller can set compatibility by writing a setting (the I03 key and the evidence key are reserved) */
    CHECK(bbf_ws_setting_set(s, BB_STG_EMIT_LEGACY_VERSION_KEY, "1.2.0", &e) == BBF_E_FORBIDDEN && stg_contains(e.message, "reserved_setting"));
    CHECK(bbf_ws_setting_set(s, BB_STG_EMIT_CAP_KEY, "{\"state\":\"bound\",\"domain_version\":\"1.2.0\"}", &e) == BBF_E_FORBIDDEN);
    printf("EVIDENCE BA-18 settings cannot establish compatibility: %s\n", e.message);
    ref_init(&r);
    CHECK(bbf_entity_create(s, &sc, "plan", NULL, PLAN0, pid, &r, op, &e) == BBF_OK);   /* local: blocked_dates member */
    d0 = plan_data(s, pid);
    for (k = 0; k < NCASE; k++) {
        bb_sync_capability_invalidate(s, "test_reset", NULL);
        switch (k) {
        case NONE: break;
        case UNBOUND: CHECK(bb_sync_capability_record(s, ORIGIN_A, "1.2.0", NULL, NULL, &e) == BBF_OK); break;
        case EMPTY: CHECK(bb_sync_capability_record(s, ORIGIN_A, "", ACC, TEN, &e) == BBF_OK); break;
        case OLD: CHECK(bb_sync_capability_record(s, ORIGIN_A, "1.1.0", ACC, TEN, &e) == BBF_OK); break;
        case OLD9: CHECK(bb_sync_capability_record(s, ORIGIN_A, "1.1.9", ACC, TEN, &e) == BBF_OK); break;
        case SHORT: CHECK(bb_sync_capability_record(s, ORIGIN_A, "1.2", ACC, TEN, &e) == BBF_OK); break;
        case VPFX: CHECK(bb_sync_capability_record(s, ORIGIN_A, "v1.2.0", ACC, TEN, &e) == BBF_OK); break;
        case RC: CHECK(bb_sync_capability_record(s, ORIGIN_A, "1.2.0-rc1", ACC, TEN, &e) == BBF_OK); break;
        case OTHER_TENANT: CHECK(bb_sync_capability_record(s, ORIGIN_A, "1.2.0", ACC, TEN_B, &e) == BBF_OK); break;
        case OTHER_ACC: CHECK(bb_sync_capability_record(s, ORIGIN_A, "1.2.0", DEV, TEN, &e) == BBF_OK); break;
        case INVALIDATED:
            CHECK(bb_sync_capability_record(s, ORIGIN_A, "1.2.0", ACC, TEN, &e) == BBF_OK);
            CHECK(bb_sync_capability_invalidate(s, "capabilities_failed", &e) == BBF_OK);
            break;
        case DOWNGRADED:
            CHECK(bb_sync_capability_record(s, ORIGIN_A, "1.2.0", ACC, TEN, &e) == BBF_OK);
            CHECK(bb_sync_capability_record(s, ORIGIN_A, "1.1.0", ACC, TEN, &e) == BBF_OK);
            break;
        case RESTART:
            CHECK(bb_sync_capability_record(s, ORIGIN_A, "1.2.0", ACC, TEN, &e) == BBF_OK);
            bb_stg_test_emit_forget_session(s);   /* a process restart: the durable record stays, the session is gone */
            break;
        }
        s0 = take(s);
        a0 = auth_rows(s);
        memset(&e, 0, sizeof e);
        CHECK(bbf_sync_link(s, ACC, TEN, DEV, &e) == BBF_E_INCOMPATIBLE && stg_contains(e.message, "plan_schema_unsupported") &&
              stg_contains(e.message, BB_EMIT_VERSION_GATED));
        CHECK(unchanged(s, &s0) && ops(s) == 0 && linked_rows(s) == 0 && auth_rows(s) == a0);   /* nothing linked or queued */
        d1 = plan_data(s, pid);
        CHECK(d0 && d1 && !strcmp(d0, d1));
        bbf_free(d1);
        printf("EVIDENCE BA-18 link refused (evidence %s): %s\n", NAMES[k], e.message);
    }
    CHECK(bb_sync_capability_record(s, ORIGIN_A, "1.2.0", ACC, TEN, &e) == BBF_OK);
    CHECK(bbf_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(linked_rows(s) == 1 && stg_sql_int(s, "SELECT count(*) FROM pending_operation WHERE entity='plan'") == 1);
    printf("EVIDENCE BA-18 link with 1.2.0 evidence bound to this account/tenant: linked, plan op queued (ops %lld)\n", ops(s));
    bbf_free(d0);
    bbf_store_close(s);
    {   /* no behaviour change for a workspace without such a plan: a 1.1 plan, and a deleted PLAN-03 plan, link with no evidence */
        char p2[37], p3[37];
        bbf_rev_ref r3;
        s = fresh(v, "link gate control", b1, &sc);
        CHECK(s != NULL);
        if (!s) return;
        ref_init(&r);
        ref_init(&r3);
        CHECK(bbf_entity_create(s, &sc, "plan", NULL, "{\"title\":\"1.1 plan\",\"status\":\"draft\",\"horizon\":{\"start_date\":\"2026-12-09\","
                                "\"end_date\":\"2026-12-15\",\"time_zone\":\"Asia/Tehran\"},\"items\":[]}", p2, &r, op, &e) == BBF_OK);
        CHECK(bbf_entity_create(s, &sc, "plan", NULL, PLAN0, p3, &r3, op, &e) == BBF_OK);
        CHECK(bbf_entity_delete(s, &sc, "plan", p3, r3.rev, r3.sha256, op, &e) == BBF_OK);
        CHECK(bbf_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
        CHECK(linked_rows(s) == 1);
        printf("EVIDENCE BA-18 control: 1.1 plan + deleted PLAN-03 plan, no capability evidence: linked as before\n");
        bbf_store_close(s);
    }
    printf("BA-18 done\n");
}

/* ---- BA-ABI BB-SYNC-I01 (ADMISSION04 A-C1/A-C2): the candidate layout as THIS compiler lays it out, at run time (MSVC
 *      on windows-2022, clang/gcc + sanitizers on Linux). The compile-time twin is tools/contracts/native_abi_test.c. */
static void test_abi(void) {
    CHECK(sizeof(void *) == 8);   /* the built targets */
    CHECK(sizeof(bbf_batch_expect) == 32 && offsetof(bbf_batch_expect, rev) == 16 && offsetof(bbf_batch_expect, sha256) == 24);
    CHECK(sizeof(bbf_content_batch) == 96 && offsetof(bbf_content_batch, nexpect) == 40 && offsetof(bbf_content_batch, plan_base) == 64 &&
          offsetof(bbf_content_batch, board_digest) == 88);
    CHECK(sizeof(bbf_content_batch_result) == 152 && offsetof(bbf_content_batch_result, created) == 8 &&
          offsetof(bbf_content_batch_result, failed_index) == 16 && sizeof(((bbf_content_batch_result *)0)->failed_index) == 8 &&
          offsetof(bbf_content_batch_result, plan_id) == 24 && offsetof(bbf_content_batch_result, plan_ref) == 64);
    CHECK(sizeof(bbf_rev_ref) == 88);
    {   /* a value past 32 bits survives the member (int64_t, not a platform-width long) */
        bbf_content_batch_result r;
        memset(&r, 0, sizeof r);
        r.failed_index = (int64_t)1 << 40;
        CHECK(r.failed_index == ((int64_t)1 << 40));
    }
    printf("EVIDENCE BA-ABI sizeof expect=%u batch=%u result=%u rev_ref=%u; result.failed_index @%u (%u B), plan_id @%u, plan_ref @%u;"
           " batch.board_digest @%u\n", (unsigned)sizeof(bbf_batch_expect), (unsigned)sizeof(bbf_content_batch), (unsigned)sizeof(bbf_content_batch_result),
           (unsigned)sizeof(bbf_rev_ref), (unsigned)offsetof(bbf_content_batch_result, failed_index),
           (unsigned)sizeof(((bbf_content_batch_result *)0)->failed_index), (unsigned)offsetof(bbf_content_batch_result, plan_id),
           (unsigned)offsetof(bbf_content_batch_result, plan_ref), (unsigned)offsetof(bbf_content_batch, board_digest));
}

int main(int argc, char **argv) {
    stg_env v;
    setvbuf(stdout, NULL, _IONBF, 0);
    bb_stg_test_set_target_schema(0);
    g_self = stg_arg(argc, argv, 0) ? stg_arg(argc, argv, 0) : argv[0];
    if (argc == 3) return child(argv[1], stg_arg(argc, argv, 2));
    stg_env_init(&v, "plan_batch");
    test_abi();
    test_local(&v);
    test_linked(&v);
    test_digest(&v);
    test_concurrent(&v);
    test_full(&v);
    test_crash(&v);
    test_bound(&v);
    test_snapshot(&v);
    test_link_gate(&v);
    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_batch");
}
