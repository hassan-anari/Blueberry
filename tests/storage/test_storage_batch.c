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
 *  BA-09 durability: after close + reopen, the committed application is exactly there */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bb_stg_sync_internal.h"
#include "bb_stg_policy.h"
#include "bb_stg_batch.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_content_policy.h"
#include "bbf/bbf_content_batch.h"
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
static void batch_init(bbf_content_batch *b, size_t n, size_t off) {
    BBF_STRUCT_INIT_HEADER(*b, bbf_content_batch, 1);
    b->n = n;
    b->data_json = DATA + off;
    b->slot_dates = DATES + off;
    b->to_stage = "planned";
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
        static const long ks[] = { 0, 1, 3, 5, 6 };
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
                printf("EVIDENCE BA-05 inject k=%ld of n=6%s: rc=BBF_E_IO failed_index=%ld created=%lu content_items %lld->%lld revisions %lld->%lld"
                       " plan_revisions %lld->%lld ops %lld->%lld\n", ks[k], ks[k] == 6 ? " (plan record write)" : ks[k] == 5 ? " (last item)" :
                       ks[k] == 0 ? " (first item)" : "", r.failed_index, (unsigned long)r.created, s0.items, s1.items, s0.revs, s1.revs, s0.plan_revs,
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
        b.n = 4; b.data_json = bad; b.to_stage = "planned";
        CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) != BBF_OK && r.failed_index == 2);
        CHECK(unchanged(s, &s0) && ids_cleared(ids, 4));
        printf("EVIDENCE BA-06 invalid item 2 of 4: %s failed_index=%ld\n", e.message, r.failed_index);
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
        CHECK(items(s) == n_items && revs(s) == n_revs);
        snprintf(q, sizeof q, "SELECT json_array_length(data,'$.items') FROM entity_head WHERE kind='plan' AND id='%s'", plan);
        CHECK(stg_sql_int(s, q) == 14);
    }
    printf("BA-09 done\n");
    bbf_free(pd);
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
    /* BA-07 unknown authority (awaiting /me): read only */
    s0 = take(s);
    batch_init(&b, 3, 0);
    b.plan_data_json = PLAN0;
    res_init(&r);
    CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_FORBIDDEN && stg_contains(e.message, "permission_unknown"));
    CHECK(unchanged(s, &s0) && ids_cleared(ids, 3));
    printf("EVIDENCE BA-07 linked unknown: %s\n", e.message);
    CHECK(bbf_store_set_authority(s, "viewer", 1, ACC, 0, &e) == BBF_OK);
    CHECK(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e) == BBF_E_FORBIDDEN && stg_contains(e.message, "forbidden"));
    CHECK(unchanged(s, &s0));
    printf("EVIDENCE BA-07 linked viewer: %s\n", e.message);
    CHECK(bbf_store_set_authority(s, "editor", 1, ACC, 0, &e) == BBF_OK);
    CHECK_EQ_INT(bbf_content_create_staged_batch(s, &sc, &b, ids, &r, &e), BBF_OK);
    CHECK(items(s) == s0.items + 3 && ops(s) > s0.ops);
    head_of(s, "plan", r.plan_id, &pref);
    CHECK(bbf_store_set_authority(s, "admin", 1, ACC, 0, &e) == BBF_OK);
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
    bbf_store_close(s);
}

int main(void) {
    stg_env v;
    setvbuf(stdout, NULL, _IONBF, 0);
    bb_stg_test_set_target_schema(0);
    stg_env_init(&v, "plan_batch");
    test_local(&v);
    test_linked(&v);
    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_batch");
}
