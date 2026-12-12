/* BB-SYNC-QA01 — independent focused probes of the canonical emission boundary (QA branch only; not an implementation
 * change). Real storage, real SQLite, separate store handles on the same workspace, real threads.
 *
 *  QB-1 concurrent push (bb_sync_push_begin, handle 1) and Phase 02 claim (bbf_outbox_claim, handle 2), no compatible
 *       evidence: every ordinary op is emitted exactly once across both paths; no version-gated op and no dependant is
 *       ever claimed; every held row is byte-identical afterwards
 *  QB-2 capability downgrade (QB-2a) / invalidation (QB-2b) by another handle racing emission on the recording handle:
 *       a gated op claimed by a call that STARTED after the downgrade/invalidation committed is a violation; ops claimed
 *       by calls that started before it are reported as legitimately in flight
 *  QB-3 ownership marker (local-only class, marker classification) committed by a third connection racing push and
 *       claim: no op of a marked entity is claimed by a call that started after the marker commit
 *  QB-4 structural dependency + same-entity order (deterministic), a held op cannot be acknowledged through any ack
 *       entry point, a legitimately-in-flight op put back to retry_wait after a downgrade is held on its retry
 *  QB-5 fail closed: the held-set computation is made to fail on one connection (temp object shadowing); push and claim
 *       claim nothing on that connection, nothing changes state; another connection keeps synchronising
 *  QC-1 Publishing INT02 unresolved-ownership shape on #119's registry: an unmarked entity referenced BY a local-only
 *       draft is not held by any registrable class (reported, not a failure of #119 itself)
 * Every check prints EVIDENCE lines; violations print VIOLATION. */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bb_stg_sync_internal.h"
#include "bb_stg_policy.h"
#include "bb_stg_emit.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_storage_ext.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ACC "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define TEN "2f3a4b5c-6d7e-4f2a-8b3c-4d5e6f7a8b9c"
#define DEV "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7a"
#define ORIGIN "https://a.blueberry.test"
#define PLAN_NEW "{\"title\":\"P%d\",\"status\":\"draft\",\"horizon\":{\"start_date\":\"2026-12-09\",\"end_date\":\"2027-01-07\"," \
                 "\"time_zone\":\"Asia/Tehran\"},\"items\":[],\"horizon_kind\":\"30_days\",\"publishing_days\":[\"mon\"]}"
#define PLAN_OLD "{\"title\":\"%s\",\"status\":\"draft\",\"horizon\":{\"start_date\":\"2026-12-09\",\"end_date\":\"2026-12-15\"," \
                 "\"time_zone\":\"Asia/Tehran\"},\"items\":[]%s}"

typedef struct w_t { bbf_store *s; char ws[37], brand[37]; bbf_scope sc; } w_t;
static stg_env V;

static int open_w(w_t *w, const char *name) {
    bbf_error e;
    memset(w, 0, sizeof *w);
    memset(&e, 0, sizeof e);
    if (bbf_store_create_workspace(&V.cfg, name, w->ws, &e)) return 0;
    w->s = bbf_store_open(&V.cfg, w->ws, &e);
    if (!w->s || bbf_brand_create(w->s, "A", "en", w->brand, &e)) return 0;
    stg_scope(w->s, w->brand, &w->sc);
    if (bbf_sync_link(w->s, ACC, TEN, DEV, &e)) { printf("link: %s\n", e.message); return 0; }
    if (bb_store_set_authority(w->s, "admin", 1, ACC, 0, &e)) { printf("authority: %s\n", e.message); return 0; }
    return 1;
}
static int open_peer(const w_t *w, w_t *p) {
    bbf_error e;
    *p = *w;
    p->s = bbf_store_open(&V.cfg, w->ws, &e);
    if (p->s) stg_scope(p->s, w->brand, &p->sc);
    return p->s != NULL;
}
static long long qi(bbf_store *s, const char *sql, const char *a) {
    char *t = bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), sql, "s", a ? a : "");
    long long v = t ? atoll(t) : -1;
    bbf_free(t);
    return v;
}
static char *qs(bbf_store *s, const char *sql, const char *a) { return bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), sql, "s", a ? a : ""); }
static void mk(w_t *w, const char *kind, const char *data, char id[37], bbf_rev_ref *r) {
    bbf_error e;
    BBF_STRUCT_INIT_HEADER(*r, bbf_rev_ref, 1);
    memset(&e, 0, sizeof e);
    if (bbf_entity_create(w->s, &w->sc, kind, NULL, data, id, r, NULL, &e) != BBF_OK) { printf("  create %s: %s\n", kind, e.message); id[0] = 0; }
}
static int ack_push(bbf_store *s, const bbf_scope *sc, const char *op_id, int64_t rev, const char *sha, int64_t *seq) {
    char res[400], st[16];
    bbf_error e;
    memset(&e, 0, sizeof e);
    snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"accepted\",\"acked_rev\":%lld,\"acked_sha256\":%s%s%s,\"server_seq\":%lld,\"duplicate\":false}",
             op_id, (long long)rev, sha ? "\"" : "", sha ? sha : "null", sha ? "\"" : "", (long long)++*seq);
    return bbf_sync_push_result(s, sc, op_id, res, bbf_unix_ms(), 0, st, &e) == BBF_OK && !strcmp(st, "succeeded");
}
/* drains the workspace with one handle; returns ops pushed, ids in out */
static int drain(w_t *w, char *out, size_t cap) {
    static int64_t seq = 1000000;
    bbf_scope scs[2];
    int n = 0, g, k;
    memset(&scs[0], 0, sizeof scs[0]);
    bbf_strlcpy(scs[0].workspace_id, w->ws, sizeof scs[0].workspace_id);
    scs[1] = w->sc;
    if (out) out[0] = 0;
    for (g = 0; g < 400; g++) {
        int any = 0;
        for (k = 0; k < 2; k++) {
            bbf_error e;
            char *body;
            bb_json *j;
            const bb_json *ops;
            size_t i;
            memset(&e, 0, sizeof e);
            body = bbf_sync_push_begin(w->s, &scs[k], bbf_unix_ms(), 50, &e);
            if (!body) continue;
            j = bb_json_parse(body, strlen(body), NULL, 0);
            ops = bb_json_get(j, "ops");
            for (i = 0; ops && i < ops->n; i++) {
                int64_t rev = 0;
                bb_json_get_int(ops->v[i], "entity_rev", &rev);
                if (out && strlen(out) + 40 < cap) { if (out[0]) strcat(out, ","); strcat(out, bb_json_get_str(ops->v[i], "entity_id")); }
                if (ack_push(w->s, &scs[k], bb_json_get_str(ops->v[i], "op_id"), rev, bb_json_get_str(ops->v[i], "sha256"), &seq)) n++;
                any = 1;
            }
            bb_json_free(j);
            bbf_free(body);
        }
        if (!any) break;
    }
    return n;
}

/* ------------------------------------------------------------------ concurrent emission harness */
#define MAXLOG 4096
typedef struct claim_rec { char op_id[37], entity_id[37]; int gen_at_start; int path; } claim_rec;
static pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
static claim_rec g_log[MAXLOG];
static int g_nlog;
static volatile int g_gen;          /* bumped by a racer AFTER its change committed */
static volatile int g_stop;
static volatile int g_claims;       /* claims so far (racers wait on it) */
static int g_errors;

static void log_claim(const char *op, const char *ent, int gen, int path) {
    pthread_mutex_lock(&g_mx);
    if (g_nlog < MAXLOG) {
        bbf_strlcpy(g_log[g_nlog].op_id, op, 37);
        bbf_strlcpy(g_log[g_nlog].entity_id, ent, 37);
        g_log[g_nlog].gen_at_start = gen;
        g_log[g_nlog].path = path;
        g_nlog++;
    }
    g_claims++;
    pthread_mutex_unlock(&g_mx);
}
typedef struct worker { w_t w; int path; /* 1 push_begin, 2 bbf_outbox_claim */ int64_t seq; } worker;

static void *worker_main(void *arg) {
    worker *k = (worker *)arg;
    int idle = 0, it;
    for (it = 0; it < 20000 && idle < 60; it++) {
        if (it) stg_sleep_ms(2);   /* the request/response time of one transport round: gives racers a window */
        bbf_error e;
        int gen = g_gen;   /* read BEFORE the call starts: anything decided after this point must see a change made before it */
        memset(&e, 0, sizeof e);
        if (k->path == 1) {
            char *body = bbf_sync_push_begin(k->w.s, &k->w.sc, bbf_unix_ms(), 1, &e);
            bb_json *j;
            const bb_json *ops;
            size_t i;
            if (!body) {
                if (e.code != BBF_E_NOT_FOUND && e.code != BBF_E_BUSY) { pthread_mutex_lock(&g_mx); g_errors++; pthread_mutex_unlock(&g_mx); printf("  push error %d %s\n", e.code, e.message); }
                if (g_stop) idle++;
                stg_sleep_ms(1);
                continue;
            }
            idle = 0;
            j = bb_json_parse(body, strlen(body), NULL, 0);
            ops = bb_json_get(j, "ops");
            for (i = 0; ops && i < ops->n; i++) {
                int64_t rev = 0;
                bb_json_get_int(ops->v[i], "entity_rev", &rev);
                log_claim(bb_json_get_str(ops->v[i], "op_id"), bb_json_get_str(ops->v[i], "entity_id"), gen, 1);
                if (!ack_push(k->w.s, &k->w.sc, bb_json_get_str(ops->v[i], "op_id"), rev, bb_json_get_str(ops->v[i], "sha256"), &k->seq)) {
                    pthread_mutex_lock(&g_mx); g_errors++; pthread_mutex_unlock(&g_mx);
                }
            }
            bb_json_free(j);
            bbf_free(body);
        } else {
            bbf_outbox_op op;
            int rc;
            memset(&op, 0, sizeof op);
            op.abi = 1; op.size = sizeof op;
            rc = bbf_outbox_claim(k->w.s, &k->w.sc, bbf_unix_ms(), &op, &e);
            if (rc) {
                if (rc != BBF_E_NOT_FOUND && rc != BBF_E_BUSY) { pthread_mutex_lock(&g_mx); g_errors++; pthread_mutex_unlock(&g_mx); printf("  claim error %d %s\n", rc, e.message); }
                if (g_stop) idle++;
                stg_sleep_ms(1);
                continue;
            }
            idle = 0;
            log_claim(op.op_id, op.entity_id, gen, 2);
            memset(&e, 0, sizeof e);
            {   /* revision-aware ops are acknowledged with their exact revision and digest (as the real transport does) */
                char *sha = qs(k->w.s, "SELECT sha256 FROM pending_operation WHERE op_id=?1", op.op_id);
                if (sha && sha[0] == '"') { memmove(sha, sha + 1, strlen(sha)); if (strchr(sha, '"')) *strchr(sha, '"') = 0; }
                rc = bbf_outbox_ack_exact(k->w.s, &k->w.sc, op.op_id, op.entity_rev, sha, ++k->seq + 500000, &e);
                bbf_free(sha);
            }
            if (rc != BBF_OK) {
                pthread_mutex_lock(&g_mx); g_errors++; pthread_mutex_unlock(&g_mx); printf("  ack error %s\n", e.message);
            }
        }
    }
    return NULL;
}
static void reset_log(void) { g_nlog = 0; g_gen = 0; g_stop = 0; g_claims = 0; g_errors = 0; }
static int claimed_n(const char *entity_id, int min_gen) {
    int i, n = 0;
    for (i = 0; i < g_nlog; i++) if (!strcmp(g_log[i].entity_id, entity_id) && g_log[i].gen_at_start >= min_gen) n++;
    return n;
}
#define ROWSQL "SELECT json_array(op_id,seq,entity,entity_id,entity_rev,op_kind,sha256,idempotency_key,payload,base_rev,base_sha256,state,attempts,changed_fields)" \
               " AS j FROM pending_operation WHERE entity_id=?1 ORDER BY seq"
static char *rows_of(bbf_store *s, const char *id) {
    return qs(s, "SELECT COALESCE(group_concat(j, '|'), '') FROM (" ROWSQL ")", id);
}

/* ------------------------------------------------------------------ QB-1 */
#define N_C 30
#define N_P 15
static void qb1(void) {
    w_t w, h2;
    worker a, b;
    pthread_t ta, tb;
    char c[N_C][37], p[N_P][37], d[5][37], buf[900], sent[8192];
    char *before[N_P + 5];
    bbf_rev_ref r;
    int i, ok_c = 1, viol = 0, unchanged = 1;
    CHECK(open_w(&w, "qb1"));
    if (!w.s) return;
    drain(&w, sent, sizeof sent);
    for (i = 0; i < N_C; i++) { snprintf(buf, sizeof buf, "{\"title\":\"c%d\",\"format\":\"reel\",\"stage\":\"draft\"}", i); mk(&w, "content_item", buf, c[i], &r); }
    for (i = 0; i < N_P; i++) {
        bbf_rev_ref rp;
        snprintf(buf, sizeof buf, PLAN_NEW, i);
        mk(&w, "plan", buf, p[i], &rp);
        if (i < 5) {   /* a 1.1-shaped plan derived_from the gated one: dependency */
            char df[300];
            snprintf(df, sizeof df, ",\"derived_from\":{\"kind\":\"plan\",\"id\":\"%s\",\"rev\":%lld,\"sha256\":\"%s\"}", p[i], (long long)rp.rev, rp.sha256);
            snprintf(buf, sizeof buf, PLAN_OLD, "dep", df);
            mk(&w, "plan", buf, d[i], &r);
        }
    }
    for (i = 0; i < N_P; i++) before[i] = rows_of(w.s, p[i]);
    for (i = 0; i < 5; i++) before[N_P + i] = rows_of(w.s, d[i]);
    CHECK(open_peer(&w, &h2));
    reset_log();
    memset(&a, 0, sizeof a); memset(&b, 0, sizeof b);
    a.w = w; a.path = 1; b.w = h2; b.path = 2;
    g_stop = 1;
    pthread_create(&ta, NULL, worker_main, &a);
    pthread_create(&tb, NULL, worker_main, &b);
    pthread_join(ta, NULL);
    pthread_join(tb, NULL);
    for (i = 0; i < N_C; i++) if (claimed_n(c[i], 0) != 1) { ok_c = 0; printf("VIOLATION QB-1 content %s claimed %d times\n", c[i], claimed_n(c[i], 0)); }
    for (i = 0; i < N_P; i++) if (claimed_n(p[i], 0)) { viol++; printf("VIOLATION QB-1 gated plan %s claimed\n", p[i]); }
    for (i = 0; i < 5; i++) if (claimed_n(d[i], 0)) { viol++; printf("VIOLATION QB-1 dependant %s claimed\n", d[i]); }
    for (i = 0; i < N_P + 5; i++) {
        char *now = rows_of(w.s, i < N_P ? p[i] : d[i - N_P]);
        if (!now || !before[i] || strcmp(now, before[i])) unchanged = 0;
        bbf_free(now);
        bbf_free(before[i]);
    }
    {
        int np = 0, nc = 0;
        for (i = 0; i < g_nlog; i++) { if (g_log[i].path == 1) np++; else nc++; }
        printf("EVIDENCE QB-1 two handles, push x claim: %d ops emitted (push %d, claim %d), errors %d; content each exactly once: %s; gated/dependant claimed: %d; held rows byte-identical: %s\n",
               g_nlog, np, nc, g_errors, ok_c ? "yes" : "NO", viol, unchanged ? "yes" : "NO");
    }
    CHECK(ok_c && viol == 0 && unchanged && g_errors == 0);
    CHECK(qi(w.s, "SELECT count(*) FROM pending_operation WHERE entity='plan' AND state='pending'", NULL) == N_P + 5);
    bbf_store_close(h2.s);
    bbf_store_close(w.s);
}

/* ------------------------------------------------------------------ QB-2 */
#define N_G 80
typedef struct racer { w_t w; int mode; /* 1 downgrade record, 2 invalidate, 3 ownership marker */ int after; const char (*ids)[37]; int nids; } racer;
static void *racer_main(void *arg) {
    racer *r = (racer *)arg;
    bbf_error e;
    int rc = -1, t;
    memset(&e, 0, sizeof e);
    for (t = 0; t < 20000 && g_claims < r->after; t++) stg_sleep_ms(1);
    if (r->mode == 1) rc = bb_sync_capability_record(r->w.s, ORIGIN, "1.1.0", ACC, TEN, &e);
    else if (r->mode == 2) rc = bb_sync_capability_invalidate(r->w.s, "capabilities_failed", &e);
    else {
        int i;
        rc = stg_sql_exec(r->w.s, "BEGIN IMMEDIATE");
        for (i = 0; i < r->nids && !rc; i++) {
            char sql[200];
            snprintf(sql, sizeof sql, "INSERT INTO workspace_setting VALUES('qaown/doc/%s','{\"by\":\"qa\"}',0)", r->ids[i]);
            rc = stg_sql_exec(r->w.s, sql);
        }
        if (!rc) rc = stg_sql_exec(r->w.s, "COMMIT");
        else stg_sql_exec(r->w.s, "ROLLBACK");
    }
    if (rc) printf("  racer mode %d failed: %d %s\n", r->mode, rc, e.message);
    g_gen = 1;   /* the change is committed */
    g_stop = 1;
    return NULL;
}
static void qb2(int mode) {
    w_t w, h2;
    worker a;
    racer rr;
    pthread_t ta, tr;
    char p[N_G][37], c[20][37], buf[900], sent[8192];
    bbf_rev_ref r;
    int i, inflight = 0, viol = 0, okc = 1, still = 0;
    CHECK(open_w(&w, mode == 1 ? "qb2a" : "qb2b"));
    if (!w.s) return;
    CHECK(bb_sync_capability_record(w.s, ORIGIN, "1.2.0", ACC, TEN, &(bbf_error){0}) == BBF_OK);
    drain(&w, sent, sizeof sent);
    for (i = 0; i < N_G; i++) {
        snprintf(buf, sizeof buf, PLAN_NEW, i);
        mk(&w, "plan", buf, p[i], &r);
        if (i % 4 == 0) { snprintf(buf, sizeof buf, "{\"title\":\"c%d\",\"format\":\"reel\",\"stage\":\"draft\"}", i); mk(&w, "content_item", buf, c[i / 4], &r); }
    }
    CHECK(open_peer(&w, &h2));
    reset_log();
    memset(&a, 0, sizeof a);
    a.w = w; a.path = 1;
    memset(&rr, 0, sizeof rr);
    rr.w = h2; rr.mode = mode; rr.after = 12;
    pthread_create(&ta, NULL, worker_main, &a);
    pthread_create(&tr, NULL, racer_main, &rr);
    pthread_join(tr, NULL);
    pthread_join(ta, NULL);
    for (i = 0; i < N_G; i++) {
        int n0 = claimed_n(p[i], 0), n1 = claimed_n(p[i], 1);
        if (n1) { viol++; printf("VIOLATION QB-2 plan %s claimed by a call that started after the %s committed\n", p[i], mode == 1 ? "downgrade" : "invalidation"); }
        else if (n0) inflight++;
        else if (qi(w.s, "SELECT count(*) FROM pending_operation WHERE entity_id=?1 AND state='pending'", p[i]) == 1) still++;
    }
    for (i = 0; i < 20; i++) if (claimed_n(c[i], 0) != 1) okc = 0;
    printf("EVIDENCE QB-2%c %s by another handle after %d claims: legitimately in flight before it %d, claimed after it %d (violations), held pending %d of %d; ordinary content each once: %s; errors %d\n",
           mode == 1 ? 'a' : 'b', mode == 1 ? "same-origin downgrade 1.2.0->1.1.0" : "invalidation (capabilities_failed)", rr.after, inflight, viol, still, N_G,
           okc ? "yes" : "NO", g_errors);
    CHECK(viol == 0 && inflight >= 1 && inflight + still == N_G && okc && g_errors == 0);
    bbf_store_close(h2.s);
    bbf_store_close(w.s);
}

/* ------------------------------------------------------------------ QB-3 ownership marker racing claim */
static const bb_emit_class QA_MARK = { "qa_owned_doc", "BB-SYNC-QA01", "document", NULL, "qaown/doc/", NULL };
#define N_D 60
static void qb3(void) {
    w_t w, h2, h3;
    worker a, b;
    racer rr;
    pthread_t ta, tb, tr;
    char d[N_D][37], cc[37], o[20][37], buf[900], sent[8192];
    bbf_rev_ref r, rc;
    int i, viol = 0, inflight = 0, still = 0, oko = 1;
    CHECK(open_w(&w, "qb3"));
    if (!w.s) return;
    drain(&w, sent, sizeof sent);
    mk(&w, "content_item", "{\"title\":\"host\",\"format\":\"reel\",\"stage\":\"draft\"}", cc, &rc);
    drain(&w, sent, sizeof sent);
    for (i = 0; i < N_D; i++) {
        snprintf(buf, sizeof buf, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"title\":\"n%d\",\"body\":{}}", cc, i);
        mk(&w, "document", buf, d[i], &r);
        if (i % 3 == 0) { snprintf(buf, sizeof buf, "{\"title\":\"o%d\",\"format\":\"reel\",\"stage\":\"draft\"}", i); mk(&w, "content_item", buf, o[i / 3], &r); }
    }
    bb_stg_test_emit_class(&QA_MARK);
    CHECK(open_peer(&w, &h2) && open_peer(&w, &h3));
    reset_log();
    memset(&a, 0, sizeof a); memset(&b, 0, sizeof b);
    a.w = w; a.path = 1; b.w = h2; b.path = 2;
    memset(&rr, 0, sizeof rr);
    rr.w = h3; rr.mode = 3; rr.after = 15; rr.ids = (const char (*)[37])d; rr.nids = N_D;
    pthread_create(&ta, NULL, worker_main, &a);
    pthread_create(&tb, NULL, worker_main, &b);
    pthread_create(&tr, NULL, racer_main, &rr);
    pthread_join(tr, NULL);
    pthread_join(ta, NULL);
    pthread_join(tb, NULL);
    for (i = 0; i < N_D; i++) {
        if (claimed_n(d[i], 1)) { viol++; printf("VIOLATION QB-3 marked doc %s claimed after the marker commit\n", d[i]); }
        else if (claimed_n(d[i], 0)) inflight++;
        else if (qi(w.s, "SELECT count(*) FROM pending_operation WHERE entity_id=?1 AND state='pending'", d[i]) == 1) still++;
    }
    for (i = 0; i < 20; i++) if (claimed_n(o[i], 0) != 1) oko = 0;
    printf("EVIDENCE QB-3 ownership markers committed by a third connection after %d claims: in flight before %d, claimed after %d (violations), held pending %d of %d; unrelated content each once: %s; errors %d\n",
           rr.after, inflight, viol, still, N_D, oko ? "yes" : "NO", g_errors);
    CHECK(viol == 0 && inflight + still == N_D && still >= 1 && oko && g_errors == 0);
    bb_stg_test_emit_class(NULL);
    bbf_store_close(h2.s);
    bbf_store_close(h3.s);
    bbf_store_close(w.s);
}

/* ------------------------------------------------------------------ QB-4 deterministic dependency / order / ack / retry */
static void qb4(void) {
    w_t w;
    bbf_error e;
    bbf_rev_ref rx1, rx2, rx3, ry, rz, rq;
    char x[37], y[37], z[37], q[37], buf[1200], df[300], sent[8192];
    char *hx;
    memset(&e, 0, sizeof e);
    CHECK(open_w(&w, "qb4"));
    if (!w.s) return;
    drain(&w, sent, sizeof sent);   /* no evidence at all */
    snprintf(buf, sizeof buf, PLAN_OLD, "X 1.1", "");
    mk(&w, "plan", buf, x, &rx1);                                              /* X seq1: sendable */
    snprintf(df, sizeof df, ",\"derived_from\":{\"kind\":\"plan\",\"id\":\"%s\",\"rev\":%lld,\"sha256\":\"%s\"}", x, (long long)rx1.rev, rx1.sha256);
    snprintf(buf, sizeof buf, PLAN_OLD, "Y from X rev1", df);
    mk(&w, "plan", buf, y, &ry);                                               /* Y seq2: references X rev1 */
    snprintf(buf, sizeof buf, PLAN_NEW, 7);
    BBF_STRUCT_INIT_HEADER(rx2, bbf_rev_ref, 1);
    CHECK(bbf_entity_update(w.s, &w.sc, "plan", x, rx1.rev, rx1.sha256, buf, &rx2, NULL, &e) == BBF_OK);   /* X seq3: gated */
    snprintf(buf, sizeof buf, PLAN_OLD, "X back to 1.1", "");
    BBF_STRUCT_INIT_HEADER(rx3, bbf_rev_ref, 1);
    CHECK(bbf_entity_update(w.s, &w.sc, "plan", x, rx2.rev, rx2.sha256, buf, &rx3, NULL, &e) == BBF_OK);   /* X seq4: same-entity order */
    snprintf(df, sizeof df, ",\"derived_from\":{\"kind\":\"plan\",\"id\":\"%s\",\"rev\":%lld,\"sha256\":\"%s\"}", x, (long long)rx3.rev, rx3.sha256);
    snprintf(buf, sizeof buf, PLAN_OLD, "Z from X rev3", df);
    mk(&w, "plan", buf, z, &rz);                                               /* Z seq5: references a held entity */
    snprintf(buf, sizeof buf, "{\"title\":\"plain\",\"format\":\"reel\",\"stage\":\"draft\"}");
    mk(&w, "content_item", buf, q, &rq);
    hx = rows_of(w.s, x);
    CHECK(drain(&w, sent, sizeof sent) >= 3);
    printf("EVIDENCE QB-4 emitted (in order): %s\n", sent);
    CHECK(stg_contains(sent, y) && stg_contains(sent, q) && !stg_contains(sent, z));
    CHECK(qi(w.s, "SELECT count(*) FROM pending_operation WHERE entity_id=?1 AND state='succeeded'", x) == 1);
    CHECK(qi(w.s, "SELECT count(*) FROM pending_operation WHERE entity_id=?1 AND state='pending'", x) == 2);
    CHECK(strstr(sent, x) && strstr(sent, x) < strstr(sent, y));
    {   /* a held op can be acknowledged through no entry point */
        char *opx = qs(w.s, "SELECT op_id FROM pending_operation WHERE entity_id=?1 AND state='pending' ORDER BY seq LIMIT 1", x);
        char *before = rows_of(w.s, x), *after;
        char res[400], st[16];
        int64_t sseq = 9000;
        int r1, r2, r3;
        snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"accepted\",\"acked_rev\":%lld,\"acked_sha256\":\"%s\",\"server_seq\":1,\"duplicate\":false}", opx, (long long)rx2.rev, rx2.sha256);
        r1 = bbf_sync_push_result(w.s, &w.sc, opx, res, bbf_unix_ms(), 0, st, &e);
        r2 = bbf_outbox_ack(w.s, &w.sc, opx, rx2.rev, "forged", &e);
        r3 = bbf_outbox_ack_exact(w.s, &w.sc, opx, rx2.rev, rx2.sha256, ++sseq, &e);
        after = rows_of(w.s, x);
        if (!(before && after && !strcmp(before, after))) printf("  before %s\n  after  %s\n", before, after);
        printf("EVIDENCE QB-4 ack of a held pending op: push_result rc %d, outbox_ack rc %d, ack_exact rc %d; rows unchanged: %s\n", r1, r2, r3,
               before && after && !strcmp(before, after) ? "yes" : "NO");
        CHECK(r1 != BBF_OK && r2 != BBF_OK && r3 != BBF_OK && before && after && !strcmp(before, after));
        bbf_free(opx); bbf_free(before); bbf_free(after);
    }
    (void)hx; bbf_free(hx);
    /* upgrade: X seq3, X seq4, then Z */
    CHECK(bb_sync_capability_record(w.s, ORIGIN, "1.2.0", ACC, TEN, &e) == BBF_OK);
    CHECK(drain(&w, sent, sizeof sent) == 3);
    CHECK(strstr(sent, x) && strstr(sent, z) && strstr(sent, x) < strstr(sent, z));
    printf("EVIDENCE QB-4 after 1.2.0 evidence: %s\n", sent);

    {   /* legitimately in flight, then retry after a downgrade: held on retry */
        bbf_rev_ref rp;
        char pp[37];
        char *body;
        bbf_outbox_op op;
        snprintf(buf, sizeof buf, PLAN_NEW, 99);
        mk(&w, "plan", buf, pp, &rp);
        body = bbf_sync_push_begin(w.s, &w.sc, bbf_unix_ms(), 1, &e);
        CHECK(body && stg_contains(body, pp));
        bbf_free(body);
        {
            char *opid = qs(w.s, "SELECT op_id FROM pending_operation WHERE entity_id=?1", pp);
            char st[16];
            char res[200];
            snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"retry\",\"error\":{\"code\":\"unavailable\"}}", opid);
            CHECK(bbf_outbox_fail(w.s, &w.sc, opid, BBF_OUTBOX_RETRY, "transient before any effect", bbf_unix_ms() - 1, &e) == BBF_OK);
            (void)st; (void)res;
            bbf_free(opid);
        }
        CHECK(qi(w.s, "SELECT count(*) FROM pending_operation WHERE entity_id=?1 AND state='retry_wait'", pp) == 1);
        CHECK(bb_sync_capability_record(w.s, ORIGIN, "1.1.0", ACC, TEN, &e) == BBF_OK);
        CHECK(drain(&w, sent, sizeof sent) == 0);
        memset(&op, 0, sizeof op); op.abi = 1; op.size = sizeof op;
        CHECK(bbf_outbox_claim(w.s, &w.sc, bbf_unix_ms(), &op, &e) == BBF_E_NOT_FOUND);
        printf("EVIDENCE QB-4 op in flight under 1.2.0, retried after the downgrade: held (state %s)\n",
               qi(w.s, "SELECT count(*) FROM pending_operation WHERE entity_id=?1 AND state='retry_wait'", pp) == 1 ? "retry_wait" : "CHANGED");
    }
    bbf_store_close(w.s);
}

/* ------------------------------------------------------------------ QB-5 fail closed */
static void qb5(void) {
    w_t w, h2;
    bbf_error e;
    bbf_rev_ref r;
    char c[37], p[37], sent[4096], buf[600];
    char *body;
    bbf_outbox_op op;
    long long inflight;
    int k;
    const char *shadow[2] = { "CREATE TEMP VIEW bb_emit_held AS SELECT NULL AS op_id, NULL AS reason, NULL AS root WHERE 0",
                              "CREATE TEMP VIEW bb_emit_lo AS SELECT NULL AS kind, NULL AS id, NULL AS cls WHERE 0" };
    CHECK(open_w(&w, "qb5"));
    if (!w.s) return;
    drain(&w, sent, sizeof sent);
    mk(&w, "content_item", "{\"title\":\"ordinary\",\"format\":\"reel\",\"stage\":\"draft\"}", c, &r);
    snprintf(buf, sizeof buf, PLAN_NEW, 5);
    mk(&w, "plan", buf, p, &r);
    for (k = 0; k < 2; k++) {
        CHECK(open_peer(&w, &h2));
        CHECK(stg_sql_exec(h2.s, shadow[k]) == 0);
        memset(&e, 0, sizeof e);
        body = bbf_sync_push_begin(h2.s, &h2.sc, bbf_unix_ms(), 50, &e);
        CHECK(body == NULL && e.code == BBF_E_DB);
        printf("EVIDENCE QB-5.%d push_begin with the held set uncomputable (%s): rc %d \"%s\"\n", k + 1, k ? "bb_emit_lo" : "bb_emit_held", e.code, e.message);
        bbf_free(body);
        memset(&op, 0, sizeof op); op.abi = 1; op.size = sizeof op;
        memset(&e, 0, sizeof e);
        CHECK(bbf_outbox_claim(h2.s, &h2.sc, bbf_unix_ms(), &op, &e) == BBF_E_DB);
        printf("EVIDENCE QB-5.%d outbox_claim: rc %d \"%s\"\n", k + 1, e.code, e.message);
        inflight = qi(w.s, "SELECT count(*) FROM pending_operation WHERE state<>'pending' AND state<>'succeeded'", NULL);
        CHECK(inflight == 0 && qi(w.s, "SELECT count(*) FROM pending_operation WHERE entity_id=?1 AND state='pending'", c) == 1);
        bbf_store_close(h2.s);
    }
    /* another connection keeps synchronising: the ordinary op goes, the gated op stays held */
    CHECK(drain(&w, sent, sizeof sent) == 1 && stg_contains(sent, c) && !stg_contains(sent, p));
    printf("EVIDENCE QB-5 a healthy connection afterwards: ordinary op sent, gated op held\n");
    bbf_store_close(w.s);
}

/* ------------------------------------------------------------------ QC-1 Publishing INT02 shape */
static const bb_emit_class QA_DRAFT = { "qa_publication_draft", "BB-SYNC-QA01", "document", "blueberry.publication_draft.v1", NULL, "publication_local_dependency" };
static void qc1(void) {
    if (BB_STG_EMIT_NCLASSES) { printf("EVIDENCE QC-1 skipped: registry carries product rows\n"); return; }
    w_t w;
    bbf_error e;
    bbf_rev_ref r;
    char cc[37], legacy[37], draft[37], buf[900], sent[8192];
    char *held;
    memset(&e, 0, sizeof e);
    CHECK(open_w(&w, "qc1"));
    if (!w.s) return;
    drain(&w, sent, sizeof sent);
    /* an older build: the legacy entity (the export a pre-INT01 attach left unmarked) and the draft using it, both queued */
    mk(&w, "content_item", "{\"title\":\"host\",\"format\":\"reel\",\"stage\":\"draft\"}", cc, &r);
    snprintf(buf, sizeof buf, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"title\":\"legacy export\",\"body\":{}}", cc);
    mk(&w, "document", buf, legacy, &r);
    snprintf(buf, sizeof buf, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"schema\":\"blueberry.publication_draft.v1\",\"media\":[{\"document_id\":\"%s\"}],\"body\":{}}", cc, legacy);
    {
        /* as the older build wrote it (before the class existed) */
        mk(&w, "document", buf, draft, &r);
    }
    bb_stg_test_emit_class(&QA_DRAFT);   /* the schema class, as Publishing registers it */
    held = bb_stg_emit_held_json(w.s, &w.sc, &e);
    CHECK(drain(&w, sent, sizeof sent) >= 1);
    printf("EVIDENCE QC-1 held set: %s\n", held ? held : "(null)");
    printf("EVIDENCE QC-1 emitted: %s\n", sent);
    printf("EVIDENCE QC-1 unmarked entity referenced BY the local-only draft is %s (draft %s)\n",
           stg_contains(sent, legacy) ? "EMITTED: no registrable class holds it" : "held", stg_contains(sent, draft) ? "EMITTED" : "held");
    CHECK(!stg_contains(sent, draft));
    bbf_free(held);
    bb_stg_test_emit_class(NULL);
    bbf_store_close(w.s);
}


#ifdef BB_EMIT_UNRESOLVED
/* ------------------------------------------------------------------ QC-2 proposed extension (hold_cond), validated with the
 * Publishing rows registered in bb_stg_emit_classes.c (stand-in kind document for asset). Runs only when the registry
 * carries a class named publication_asset_unresolved. */
static const bb_emit_class *find_cls(const char *n) {
    size_t i;
    for (i = 0; i < BB_STG_EMIT_NCLASSES; i++) if (BB_STG_EMIT_CLASSES[i].name && !strcmp(BB_STG_EMIT_CLASSES[i].name, n)) return &BB_STG_EMIT_CLASSES[i];
    return NULL;
}
static void qc2_one(int choice /* 0 unresolved, 1 keep, 2 allow */) {
    w_t w;
    bbf_error e;
    bbf_rev_ref r, rl, rl2;
    char cc[37], legacy[37], draft[37], buf[900], sent[8192], *held;
    long long ops0;
    int lr;
    memset(&e, 0, sizeof e);
    memset(&w, 0, sizeof w);
    CHECK(bbf_store_create_workspace(&V.cfg, "qc2", w.ws, &e) == BBF_OK);
    w.s = bbf_store_open(&V.cfg, w.ws, &e);
    CHECK(w.s && bbf_brand_create(w.s, "A", "en", w.brand, &e) == BBF_OK);
    stg_scope(w.s, w.brand, &w.sc);
    mk(&w, "content_item", "{\"title\":\"host\",\"format\":\"reel\",\"stage\":\"draft\"}", cc, &r);
    snprintf(buf, sizeof buf, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"title\":\"legacy export\",\"body\":{}}", cc);
    mk(&w, "document", buf, legacy, &rl);
    snprintf(buf, sizeof buf, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"schema\":\"blueberry.publication_draft.v1\",\"media\":[{\"document_id\":\"%s\"}],\"body\":{}}", cc, legacy);
    mk(&w, "document", buf, draft, &r);
    lr = bbf_sync_link(w.s, ACC, TEN, DEV, &e);
    printf("EVIDENCE QC-2.%d link while unresolved: rc %d \"%s\"\n", choice, lr, e.message);
    CHECK(lr == BBF_E_STATE && stg_contains(e.message, "publication_asset_unresolved: ") && stg_sql_int(w.s, "SELECT count(*) FROM pending_operation") == 0);
    /* a linked workspace from before the upgrade: the legacy entity's op was queued by the older build */
    w.s->stage_via = "legacy_fixture";
    CHECK(stg_sql_exec(w.s, "UPDATE sync_state SET link_state='linked', account_id='" ACC "', tenant_id='" TEN "', device_id='" DEV "'") == 0);
    BBF_STRUCT_INIT_HEADER(rl2, bbf_rev_ref, 1);
    snprintf(buf, sizeof buf, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"title\":\"legacy export v2\",\"body\":{}}", cc);
    w.s->stage_via = NULL;
    CHECK(bb_store_set_authority(w.s, "admin", 1, ACC, 0, &e) == BBF_OK);
    ops0 = stg_sql_int(w.s, "SELECT count(*) FROM pending_operation");
    CHECK(bbf_entity_update(w.s, &w.sc, "document", legacy, rl.rev, rl.sha256, buf, &rl2, NULL, &e) == BBF_OK);   /* NOT refused */
    CHECK(stg_sql_int(w.s, "SELECT count(*) FROM pending_operation") == ops0 + 1);
    if (choice == 1) { char sql[200]; snprintf(sql, sizeof sql, "INSERT INTO workspace_setting VALUES('pubown/asset/%s','{\"by\":\"user_resolution\"}',0)", legacy); CHECK(stg_sql_exec(w.s, sql) == 0); }
    if (choice == 2) { char sql[200]; snprintf(sql, sizeof sql, "INSERT INTO workspace_setting VALUES('pubown/resolution/%s','{\"choice\":\"allow\"}',0)", legacy); CHECK(stg_sql_exec(w.s, sql) == 0); }
    held = bb_stg_emit_held_json(w.s, &w.sc, &e);
    drain(&w, sent, sizeof sent);
    printf("EVIDENCE QC-2.%d (%s) held: %s\n", choice, choice == 0 ? "unresolved" : choice == 1 ? "Keep on this device" : "Allow it to sync", held ? held : "(null)");
    printf("EVIDENCE QC-2.%d legacy entity %s; draft %s\n", choice, stg_contains(sent, legacy) ? "SENT" : "held", stg_contains(sent, draft) ? "SENT" : "held");
    CHECK(!stg_contains(sent, draft));
    if (choice == 0) CHECK(!stg_contains(sent, legacy) && held && stg_contains(held, "\"reason\":\"ownership_unresolved\"") && stg_sql_int(w.s, "SELECT count(*) FROM pending_operation WHERE state='pending' AND entity='document'") == 1);
    if (choice == 1) CHECK(!stg_contains(sent, legacy) && held && stg_contains(held, "\"reason\":\"local_only\"") && !stg_contains(held, "ownership_unresolved"));
    if (choice == 2) CHECK(stg_contains(sent, legacy) && stg_sql_int(w.s, "SELECT count(*) FROM pending_operation WHERE state='pending' AND entity='document'") == 0);
    bbf_free(held);
    bbf_store_close(w.s);
}
static void qc2(void) {
    if (!find_cls("publication_asset_unresolved")) { printf("EVIDENCE QC-2 skipped: registry has no publication_asset_unresolved row\n"); return; }
    qc2_one(0); qc2_one(1); qc2_one(2);
}
#else
static void qc2(void) { printf("EVIDENCE QC-2 skipped: canonical boundary without the hold_cond extension\n"); }
#endif

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    setvbuf(stdout, NULL, _IONBF, 0);
    stg_env_init(&V, "qa_sync_qa01");
    qb1();
    qb2(1);
    qb2(2);
    qb3();
    qb4();
    qb5();
    qc1();
    qc2();
    stg_rmtree(V.root);
    return CHECK_DONE("qa_sync_qa01_probe");
}
