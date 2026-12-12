/* BB-SYNC-I01 — the canonical storage emission boundary (src/storage/bb_stg_emit.h) on the REAL storage paths: link,
 * enqueue, Phase 03 push claim (bbf_sync_push_begin), Phase 02 claim (bbf_outbox_claim), with capability evidence
 * recorded through storage's own entry points (never a settings write). Closes ADMISSION04 A-D1 at the storage layer;
 * the composition paths (sign-in, sync round, link, workspace switch, reconnect, downgrade) are exercised against real
 * servers by tests/e2e/test_e2e_sync_emit.c.
 *
 *  EM-01 already-queued S-W06-1 plan ops + downgrade 1.2.0 -> 1.1.0: held (not sent, not dropped, counted), ordinary
 *        ops of the same round still pushed and acknowledged; back on 1.2.0 the held ops go, in order
 *  EM-02 structural dependency: a later update of a held plan, a plan derived_from it (RevisionRef) and one derived
 *        from that (transitive) are held; free text holding the same id is not a reference and is sent
 *  EM-03 Phase 02 claim (bbf_outbox_claim) never claims a held op
 *  EM-04 restart / re-open: the durable record survives but establishes nothing until the next real read
 *  EM-05 two workspaces on two servers (switching): each decides on its own evidence only
 *  EM-06 tenant / account of the evidence != the workspace's linked identity: held
 *  EM-07 two handles: a newer record (an older server) by another handle supersedes this handle's session
 *  EM-08 failed capability negotiation (invalidate): held; durable never lost
 *  EM-09 local-only class (test registry row): never queued by link, local write refused when linked (nothing written),
 *        an op queued before classification held, dependants held, link refused on a reference, free text not
 *  EM-10 diagnostics: held list / summary are exact and the outbox keeps every held op 'pending'
 *  EM-11 ordinary admitted synchronisation unchanged: no gate, no class -> push body identical with and without
 *        evidence */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bb_stg_sync_internal.h"
#include "bb_stg_policy.h"
#include "bb_stg_emit.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_storage_ext.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ACC "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define TEN "2f3a4b5c-6d7e-4f2a-8b3c-4d5e6f7a8b9c"
#define TEN_B "3a4b5c6d-7e8f-4a3b-9c4d-5e6f7a8b9c0d"
#define ACC_B "4b5c6d7e-8f9a-4b4c-8d5e-6f7a8b9c0d1e"
#define DEV "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7a"
#define ORIGIN_A "https://a.blueberry.test"
#define ORIGIN_B "https://b.blueberry.test"

#define PLAN_NEW "{\"title\":\"PLAN-03 plan\",\"status\":\"draft\",\"horizon\":{\"start_date\":\"2026-12-09\",\"end_date\":\"2027-01-07\"," \
                 "\"time_zone\":\"Asia/Tehran\"},\"items\":[],\"horizon_kind\":\"30_days\",\"publishing_days\":[\"mon\",\"thu\"]}"
#define PLAN_NEW2 "{\"title\":\"PLAN-03 plan v2\",\"status\":\"draft\",\"horizon\":{\"start_date\":\"2026-12-09\",\"end_date\":\"2027-01-07\"," \
                  "\"time_zone\":\"Asia/Tehran\"},\"items\":[],\"horizon_kind\":\"30_days\",\"publishing_days\":[\"mon\"]}"
#define PLAN_OLD_FMT "{\"title\":\"%s\",\"status\":\"draft\",\"horizon\":{\"start_date\":\"2026-12-09\",\"end_date\":\"2026-12-15\"," \
                     "\"time_zone\":\"Asia/Tehran\"},\"items\":[]%s}"

typedef struct w_t { bbf_store *s; char ws[37], brand[37]; bbf_scope sc; } w_t;

static int open_w(stg_env *v, w_t *w, const char *name, int link, const char *ten) {
    bbf_error e;
    memset(w, 0, sizeof *w);
    if (bbf_store_create_workspace(&v->cfg, name, w->ws, &e)) return 0;
    w->s = bbf_store_open(&v->cfg, w->ws, &e);
    if (!w->s || bbf_brand_create(w->s, "A", "en", w->brand, &e)) return 0;
    stg_scope(w->s, w->brand, &w->sc);
    if (link && bbf_sync_link(w->s, ACC, ten, DEV, &e)) { printf("link: %s\n", e.message); return 0; }
    if (link && bb_store_set_authority(w->s, "admin", 1, ACC, 0, &e)) { printf("authority: %s\n", e.message); return 0; }
    return 1;
}
static long long qi(bbf_store *s, const char *sql, const char *a) {
    char *t = bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), sql, "s", a);
    long long v = t ? atoll(t) : -1;
    bbf_free(t);
    return v;
}
static long long pending_of(bbf_store *s, const char *id) {
    return qi(s, "SELECT count(*) FROM pending_operation WHERE entity_id=?1 AND state='pending'", id);
}
static long long ops_of(bbf_store *s, const char *id) { return qi(s, "SELECT count(*) FROM pending_operation WHERE entity_id=?1", id); }
static long long ops_all(bbf_store *s) { return stg_sql_int(s, "SELECT count(*) FROM pending_operation"); }

/* one push round of the in-test server: every claimed op is acknowledged exactly. out: the pushed entity ids joined
 * with ',' (the first `cap` bytes). Returns the number of ops pushed (0 nothing to send, -1 error). */
static int push_round(w_t *w, const bbf_scope *sc, char *out, size_t cap, int64_t *server_seq) {
    bbf_error e;
    char *body;
    bb_json *j;
    const bb_json *ops;
    size_t i;
    int n = 0;
    if (out && cap) out[0] = 0;
    memset(&e, 0, sizeof e);
    body = bbf_sync_push_begin(w->s, sc, bbf_unix_ms(), 100, &e);
    if (!body) return e.code == BBF_E_NOT_FOUND ? 0 : -1;
    j = bb_json_parse(body, strlen(body), NULL, 0);
    ops = bb_json_get(j, "ops");
    for (i = 0; ops && i < ops->n; i++) {
        const bb_json *op = ops->v[i];
        const char *sha = bb_json_get_str(op, "sha256");
        int64_t rev = 0;
        char res[400], st[16];
        bb_json_get_int(op, "entity_rev", &rev);
        if (out && cap && strlen(out) + 40 < cap) { if (out[0]) strcat(out, ","); strcat(out, bb_json_get_str(op, "entity_id")); }
        snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"accepted\",\"acked_rev\":%lld,\"acked_sha256\":%s%s%s,\"server_seq\":%lld,\"duplicate\":false}",
                 bb_json_get_str(op, "op_id"), (long long)rev, sha ? "\"" : "", sha ? sha : "null", sha ? "\"" : "", (long long)++*server_seq);
        if (bbf_sync_push_result(w->s, sc, bb_json_get_str(op, "op_id"), res, bbf_unix_ms(), 0, st, &e) == BBF_OK && !strcmp(st, "succeeded")) n++;
        else n = -1000;
    }
    bb_json_free(j);
    bbf_free(body);
    return n;
}
/* pushes every scope until nothing is sent; all pushed ids in `out` */
static int drain(w_t *w, char *out, size_t cap, int64_t *seq) {
    bbf_scope ws_scope;
    char part[4096];
    int n = 0, k, guard;
    memset(&ws_scope, 0, sizeof ws_scope);
    bbf_strlcpy(ws_scope.workspace_id, w->ws, sizeof ws_scope.workspace_id);
    if (out && cap) out[0] = 0;
    for (guard = 0; guard < 20; guard++) {
        int a = push_round(w, &ws_scope, part, sizeof part, seq), b;
        if (a > 0 && out && strlen(out) + strlen(part) + 2 < cap) { if (out[0]) strcat(out, ","); strcat(out, part); }
        b = push_round(w, &w->sc, part, sizeof part, seq);
        if (b > 0 && out && strlen(out) + strlen(part) + 2 < cap) { if (out[0]) strcat(out, ","); strcat(out, part); }
        if (a < 0 || b < 0) return -1;
        k = a + b;
        if (!k) break;
        n += k;
    }
    return n;
}
static char *mk(w_t *w, const char *kind, const char *data, char id[37], bbf_rev_ref *r) {
    bbf_error e;
    BBF_STRUCT_INIT_HEADER(*r, bbf_rev_ref, 1);
    memset(&e, 0, sizeof e);
    if (bbf_entity_create(w->s, &w->sc, kind, NULL, data, id, r, NULL, &e) != BBF_OK) { printf("  create %s: %s\n", kind, e.message); id[0] = 0; }
    return id;
}
static char *plan_from(char *buf, size_t cap, const char *title, const char *kind, const char *id, const bbf_rev_ref *r) {
    char df[300];
    if (id) snprintf(df, sizeof df, ",\"derived_from\":{\"kind\":\"%s\",\"id\":\"%s\",\"rev\":%lld,\"sha256\":\"%s\"}", kind, id, (long long)r->rev, r->sha256);
    else df[0] = 0;
    snprintf(buf, cap, PLAN_OLD_FMT, title, df);
    return buf;
}
static int held_reason(bbf_store *s, const char *entity_id, const char *reason) {
    char *sum = bb_stg_emit_summary_json(s, NULL), *t;   /* (re)computes the held set */
    long long n;
    bbf_free(sum);
    t = bb_stg_query_json((sqlite3 *)bb_stg_test_sqlite(s), "SELECT count(*) FROM temp.bb_emit_held h JOIN pending_operation o ON o.op_id=h.op_id"
                          " WHERE o.entity_id=?1 AND h.reason=?2", "ss", entity_id, reason);
    n = t ? atoll(t) : -1;
    bbf_free(t);
    return n > 0;
}

/* ---------------------------------------------------------------- EM-01 / EM-02 / EM-03 / EM-10 */
static void test_downgrade(stg_env *v) {
    w_t w;
    bbf_error e;
    bbf_rev_ref rp, rp2, rq, rr, rc, rt, ru;
    char p[37], q[37], qq[37], c[37], t[37], u[37], buf[1200], sent[8192];
    int64_t seq = 0;
    int n;
    CHECK(open_w(v, &w, "downgrade", 1, TEN));
    if (!w.s) return;
    CHECK(bb_sync_capability_record(w.s, ORIGIN_A, "1.2.0", ACC, TEN, &e) == BBF_OK);
    CHECK(drain(&w, sent, sizeof sent, &seq) >= 1);   /* the link's workspace/brand ops */
    /* queued while the server advertised 1.2.0: a PLAN-03 plan and an ordinary content item */
    mk(&w, "plan", PLAN_NEW, p, &rp);
    mk(&w, "content_item", "{\"title\":\"Saffron tea ritual\",\"format\":\"carousel\",\"stage\":\"draft\"}", c, &rc);
    CHECK(p[0] && c[0] && pending_of(w.s, p) == 1 && pending_of(w.s, c) == 1);
    /* reconnect: the same origin now advertises 1.1.0 (server downgrade) */
    CHECK(bb_sync_capability_record(w.s, ORIGIN_A, "1.1.0", ACC, TEN, &e) == BBF_OK);
    /* EM-02: more work after the downgrade: a later update of the held plan, a 1.1-shaped plan derived_from it (structural
     * reference), one derived from THAT (transitive), and a plan whose title merely contains the held id (free text) */
    BBF_STRUCT_INIT_HEADER(rp2, bbf_rev_ref, 1);
    CHECK(bbf_entity_update(w.s, &w.sc, "plan", p, rp.rev, rp.sha256, PLAN_NEW2, &rp2, NULL, &e) == BBF_OK);
    {   /* a third revision WITHOUT the members (1.1-shaped): readable by 1.1.0, but it must not overtake rev 1/2 */
        bbf_rev_ref rp3;
        BBF_STRUCT_INIT_HEADER(rp3, bbf_rev_ref, 1);
        CHECK(bbf_entity_update(w.s, &w.sc, "plan", p, rp2.rev, rp2.sha256, plan_from(buf, sizeof buf, "PLAN-03 plan, 1.1 shape", NULL, NULL, NULL),
                                &rp3, NULL, &e) == BBF_OK);
        rp2 = rp3;
    }
    mk(&w, "plan", plan_from(buf, sizeof buf, "derived", "plan", p, &rp2), q, &rq);
    mk(&w, "plan", plan_from(buf, sizeof buf, "derived again", "plan", q, &rq), qq, &rr);
    {
        char title[120];
        snprintf(title, sizeof title, "notes about %s", p);
        mk(&w, "plan", plan_from(buf, sizeof buf, title, NULL, NULL, NULL), t, &rt);
    }
    mk(&w, "content_item", "{\"title\":\"Night bus to the Kavir\",\"format\":\"reel\",\"stage\":\"draft\"}", u, &ru);
    CHECK(q[0] && qq[0] && t[0] && u[0]);
    n = drain(&w, sent, sizeof sent, &seq);
    CHECK(n == 3 && stg_contains(sent, c) && stg_contains(sent, u) && stg_contains(sent, t));   /* ordinary ops go */
    CHECK(!stg_contains(sent, p) && !stg_contains(sent, q) && !stg_contains(sent, qq));      /* held ops never */
    CHECK(pending_of(w.s, p) == 3 && pending_of(w.s, q) == 1 && pending_of(w.s, qq) == 1);    /* durable, untouched */
    CHECK(held_reason(w.s, p, BB_EMIT_VERSION_GATED) && held_reason(w.s, q, BB_EMIT_DEPENDENCY) && held_reason(w.s, qq, BB_EMIT_DEPENDENCY));
    printf("EVIDENCE EM-01 downgrade 1.2.0->1.1.0: pushed %d ordinary ops (content x2, free-text plan); held: plan rev1+rev2 (members: version_gated),"
           " plan rev3 without members (same-entity order: dependency), derived plan (dependency), derived-again plan (transitive dependency); all still pending\n", n);
    {
        char *hl = bb_stg_emit_held_json(w.s, &w.sc, &e), *sm = bb_stg_emit_summary_json(w.s, &e);
        CHECK(hl && stg_contains(hl, "\"reason\":\"version_gated\"") && stg_contains(hl, "\"reason\":\"dependency\""));
        CHECK(sm && stg_contains(sm, "\"held\":5") && stg_contains(sm, "\"version_gated\":2") && stg_contains(sm, "\"dependency\":3") &&
              stg_contains(sm, "\"state\":\"incompatible\""));
        printf("EVIDENCE EM-10 summary: %s\n", sm ? sm : "(null)");
        bbf_free(hl);
        bbf_free(sm);
    }
    {   /* EM-03: the Phase 02 claim never claims a held op either */
        bbf_outbox_op op;
        memset(&op, 0, sizeof op);
        op.abi = 1; op.size = sizeof op;
        memset(&e, 0, sizeof e);
        CHECK(bbf_outbox_claim(w.s, &w.sc, bbf_unix_ms(), &op, &e) == BBF_E_NOT_FOUND);
        CHECK(pending_of(w.s, p) == 3);
        printf("EVIDENCE EM-03 Phase 02 claim with only held ops left: %s\n", e.message);
    }
    /* repeated rounds keep them: never discarded, never failed */
    CHECK(drain(&w, sent, sizeof sent, &seq) == 0 && drain(&w, sent, sizeof sent, &seq) == 0);
    CHECK(ops_of(w.s, p) == 3 && pending_of(w.s, p) == 3 && qi(w.s, "SELECT count(*) FROM pending_operation WHERE state IN ('failed','blocked')", "") == 0);
    /* back on a 1.2.0 server: everything goes, in order (rev 1 before rev 2, the plan before what derives from it) */
    CHECK(bb_sync_capability_record(w.s, ORIGIN_A, "1.2.0", ACC, TEN, &e) == BBF_OK);
    n = drain(&w, sent, sizeof sent, &seq);
    CHECK(n == 5 && pending_of(w.s, p) == 0 && pending_of(w.s, q) == 0 && pending_of(w.s, qq) == 0);
    CHECK(strstr(sent, p) && strstr(sent, q) && strstr(sent, p) < strstr(sent, q) && strstr(sent, q) < strstr(sent, qq));
    printf("EVIDENCE EM-01 upgrade back to 1.2.0: %d held ops sent in dependency order\n", n);
    bbf_store_close(w.s);
}

/* ---------------------------------------------------------------- EM-04 / EM-08 restart, failed negotiation */
static void test_restart(stg_env *v) {
    w_t w;
    bbf_error e;
    bbf_rev_ref rp, rc;
    char p[37], c[37], sent[4096];
    int64_t seq = 0;
    CHECK(open_w(v, &w, "restart", 1, TEN));
    if (!w.s) return;
    CHECK(bb_sync_capability_record(w.s, ORIGIN_A, "1.2.0", ACC, TEN, &e) == BBF_OK);
    drain(&w, sent, sizeof sent, &seq);
    mk(&w, "plan", PLAN_NEW, p, &rp);
    /* restart before the round: close and re-open (no session); the durable record still says 1.2.0 */
    bbf_store_close(w.s);
    w.s = bbf_store_open(&v->cfg, w.ws, &e);
    CHECK(w.s != NULL);
    if (!w.s) return;
    mk(&w, "content_item", "{\"title\":\"Gear check\",\"format\":\"reel\",\"stage\":\"draft\"}", c, &rc);
    {
        char *cj = bb_sync_capability_json(w.s, &e);
        CHECK(cj && stg_contains(cj, "\"record\":\"bound\"") && stg_contains(cj, "\"session\":false") && stg_contains(cj, "\"state\":\"unknown\""));
        printf("EVIDENCE EM-04 after re-open: %s\n", cj ? cj : "(null)");
        bbf_free(cj);
    }
    CHECK(drain(&w, sent, sizeof sent, &seq) == 1 && stg_contains(sent, c) && !stg_contains(sent, p) && pending_of(w.s, p) == 1);
    printf("EVIDENCE EM-04 restart: ordinary op sent, plan op held until a real capabilities read\n");
    /* EM-08: the read fails -> invalidated; still held; then a good read releases it */
    CHECK(bb_sync_capability_record(w.s, ORIGIN_A, "1.2.0", ACC, TEN, &e) == BBF_OK);
    CHECK(bb_sync_capability_invalidate(w.s, "capabilities_failed", &e) == BBF_OK);
    CHECK(drain(&w, sent, sizeof sent, &seq) == 0 && pending_of(w.s, p) == 1);
    {
        char *cj = bb_sync_capability_json(w.s, &e);
        CHECK(cj && stg_contains(cj, "\"record\":\"invalidated\"") && stg_contains(cj, "capabilities_failed"));
        printf("EVIDENCE EM-08 failed negotiation: %s\n", cj ? cj : "(null)");
        bbf_free(cj);
    }
    CHECK(bb_sync_capability_record(w.s, ORIGIN_A, "1.2.0", ACC, TEN, &e) == BBF_OK);
    CHECK(drain(&w, sent, sizeof sent, &seq) == 1 && stg_contains(sent, p) && pending_of(w.s, p) == 0);
    printf("EVIDENCE EM-08 a good read after the failure releases the plan op\n");
    bbf_store_close(w.s);
}

/* ---------------------------------------------------------------- EM-05 / EM-06 / EM-07 identity and handles */
static void test_identity(stg_env *v) {
    w_t a, b;
    bbf_error e;
    bbf_rev_ref ra, rb;
    char pa[37], pb[37], sent[4096];
    int64_t seq = 0;
    bbf_store *h2;
    /* EM-05 two workspaces, two servers: A on a 1.2.0 server, B on a 1.1.0 server; each decides on its own evidence */
    CHECK(open_w(v, &a, "switch A", 1, TEN) && open_w(v, &b, "switch B", 1, TEN));
    if (!a.s || !b.s) return;
    CHECK(bb_sync_capability_record(a.s, ORIGIN_A, "1.2.0", ACC, TEN, &e) == BBF_OK);
    CHECK(bb_sync_capability_record(b.s, ORIGIN_B, "1.1.0", ACC, TEN, &e) == BBF_OK);
    drain(&a, sent, sizeof sent, &seq);
    drain(&b, sent, sizeof sent, &seq);
    mk(&a, "plan", PLAN_NEW, pa, &ra);
    mk(&b, "plan", PLAN_NEW, pb, &rb);
    CHECK(drain(&a, sent, sizeof sent, &seq) == 1 && stg_contains(sent, pa));
    CHECK(drain(&b, sent, sizeof sent, &seq) == 0 && pending_of(b.s, pb) == 1);
    printf("EVIDENCE EM-05 workspace A (1.2.0 server) sent its plan; workspace B (1.1.0 server) holds its plan\n");
    /* switch: close B and re-open it (as bbf_app_workspace_open does): unknown until read for B's server */
    bbf_store_close(b.s);
    b.s = bbf_store_open(&v->cfg, b.ws, &e);
    CHECK(b.s && drain(&b, sent, sizeof sent, &seq) == 0 && pending_of(b.s, pb) == 1);
    /* EM-06: evidence bound to another tenant / account than the workspace's link: held */
    CHECK(bb_sync_capability_record(b.s, ORIGIN_A, "1.2.0", ACC, TEN_B, &e) == BBF_OK);
    CHECK(drain(&b, sent, sizeof sent, &seq) == 0 && pending_of(b.s, pb) == 1);
    CHECK(bb_sync_capability_record(b.s, ORIGIN_A, "1.2.0", ACC_B, TEN, &e) == BBF_OK);
    CHECK(drain(&b, sent, sizeof sent, &seq) == 0 && pending_of(b.s, pb) == 1);
    printf("EVIDENCE EM-06 1.2.0 evidence of another tenant, then of another account: held\n");
    /* EM-07 two handles: this handle reads 1.2.0, another handle then records an older server: superseded */
    CHECK(bb_sync_capability_record(b.s, ORIGIN_A, "1.2.0", ACC, TEN, &e) == BBF_OK);
    h2 = bbf_store_open(&v->cfg, b.ws, &e);
    CHECK(h2 != NULL);
    if (h2) {
        CHECK(bb_sync_capability_record(h2, ORIGIN_A, "1.1.0", ACC, TEN, &e) == BBF_OK);
        CHECK(drain(&b, sent, sizeof sent, &seq) == 0 && pending_of(b.s, pb) == 1);
        {
            char why[96], ver[24];
            CHECK(bb_sync_capability_check(b.s, "1.2.0", NULL, NULL, why, ver) == BB_EMIT_CAP_UNKNOWN && !strcmp(why, "superseded"));
            printf("EVIDENCE EM-07 another handle recorded %s: this handle's session is %s\n", ver, why);
        }
        bbf_store_close(h2);
    }
    CHECK(bb_sync_capability_record(b.s, ORIGIN_A, "1.2.0", ACC, TEN, &e) == BBF_OK);
    CHECK(drain(&b, sent, sizeof sent, &seq) == 1 && stg_contains(sent, pb));
    bbf_store_close(a.s);
    bbf_store_close(b.s);
}

/* ---------------------------------------------------------------- EM-09 local-only class */
static const bb_emit_class TEST_CLASS = { "test_local_note", "BB-SYNC-I01-TEST", "document", "blueberry.test_local.v1", NULL, "test_local_dependency", NULL };
static void test_local_only(stg_env *v) {
    w_t w;
    bbf_error e;
    bbf_rev_ref rc, rd, rd2, rx, ry;
    char c[37], d[37], x[37], y[37], buf[600], sent[4096];
    int64_t seq = 0;
    long long ops0;
    /* local: a content item, a local-only note on it, and a plan whose derived_from REFERENCES the note */
    bb_stg_test_emit_class(&TEST_CLASS);
    CHECK(open_w(v, &w, "local only", 0, TEN));
    if (!w.s) return;
    mk(&w, "content_item", "{\"title\":\"Saffron\",\"format\":\"reel\",\"stage\":\"draft\"}", c, &rc);
    snprintf(buf, sizeof buf, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"schema\":\"blueberry.test_local.v1\",\"body\":{}}", c);
    mk(&w, "document", buf, d, &rd);
    mk(&w, "plan", plan_from(sent, sizeof sent, "refers to the note", "document", d, &rd), x, &rx);
    CHECK(c[0] && d[0] && x[0]);
    CHECK(bbf_sync_link(w.s, ACC, TEN, DEV, &e) == BBF_E_STATE && stg_contains(e.message, "test_local_dependency: ") && stg_contains(e.message, "(local_dependency") && ops_all(w.s) == 0);
    printf("EVIDENCE EM-09 link refused (structural reference to a local-only entity): %s\n", e.message);
    CHECK(bbf_entity_delete(w.s, &w.sc, "plan", x, rx.rev, rx.sha256, NULL, &e) == BBF_OK);
    /* free text naming the note is not a reference */
    {
        char title[120];
        snprintf(title, sizeof title, "see %s", d);
        mk(&w, "plan", plan_from(buf, sizeof buf, title, NULL, NULL, NULL), y, &ry);
    }
    CHECK(bbf_sync_link(w.s, ACC, TEN, DEV, &e) == BBF_OK && bb_store_set_authority(w.s, "admin", 1, ACC, 0, &e) == BBF_OK);
    CHECK(ops_of(w.s, d) == 0 && ops_of(w.s, c) >= 1 && ops_of(w.s, y) == 1);
    printf("EVIDENCE EM-09 link: local-only note never queued; content and the free-text plan queued\n");
    /* linked: a local write of the local-only note is refused and nothing is written */
    ops0 = ops_all(w.s);
    snprintf(buf, sizeof buf, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"schema\":\"blueberry.test_local.v1\",\"title\":\"edited\",\"body\":{}}", c);
    BBF_STRUCT_INIT_HEADER(rd2, bbf_rev_ref, 1);
    CHECK(bbf_entity_update(w.s, &w.sc, "document", d, rd.rev, rd.sha256, buf, &rd2, NULL, &e) == BBF_E_UNSUPPORTED && stg_contains(e.message, "local_only"));
    CHECK(ops_all(w.s) == ops0 && qi(w.s, "SELECT rev FROM entity_head WHERE id=?1", d) == 1);
    printf("EVIDENCE EM-09 linked write of the local-only note: %s (nothing written)\n", e.message);
    CHECK(drain(&w, sent, sizeof sent, &seq) >= 2 && stg_contains(sent, y) && !stg_contains(sent, d));
    bbf_store_close(w.s);

    /* an op queued BEFORE the class existed (an older build): held, and a later dependant is held too */
    bb_stg_test_emit_class(NULL);
    CHECK(open_w(v, &w, "local only pre", 1, TEN));
    if (!w.s) return;
    drain(&w, sent, sizeof sent, &seq);
    mk(&w, "content_item", "{\"title\":\"Tea\",\"format\":\"reel\",\"stage\":\"draft\"}", c, &rc);
    snprintf(buf, sizeof buf, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"schema\":\"blueberry.test_local.v1\",\"body\":{}}", c);
    mk(&w, "document", buf, d, &rd);
    CHECK(pending_of(w.s, d) == 1);
    bb_stg_test_emit_class(&TEST_CLASS);
    mk(&w, "plan", plan_from(sent, sizeof sent, "depends on the note", "document", d, &rd), x, &rx);
    CHECK(drain(&w, sent, sizeof sent, &seq) == 1 && stg_contains(sent, c) && !stg_contains(sent, d) && !stg_contains(sent, x));
    CHECK(pending_of(w.s, d) == 1 && pending_of(w.s, x) == 1 && held_reason(w.s, d, BB_EMIT_LOCAL_ONLY) && held_reason(w.s, x, BB_EMIT_DEPENDENCY));
    printf("EVIDENCE EM-09 pre-classification op held (local_only), its dependant held (dependency); content sent\n");
    bb_stg_test_emit_class(NULL);
    bbf_store_close(w.s);
}

/* ---------------------------------------------------------------- EM-11 ordinary sync unchanged */
static void test_ordinary(stg_env *v) {
    w_t w;
    bbf_error e;
    bbf_rev_ref r1, r2;
    char c1[37], p1[37], sent[4096], buf[600];
    int64_t seq = 0;
    CHECK(open_w(v, &w, "ordinary", 1, TEN));
    if (!w.s) return;
    mk(&w, "content_item", "{\"title\":\"One\",\"format\":\"reel\",\"stage\":\"draft\"}", c1, &r1);
    mk(&w, "plan", plan_from(buf, sizeof buf, "1.1 plan", NULL, NULL, NULL), p1, &r2);
    /* no evidence at all: nothing version-gated, nothing local-only -> everything is sent exactly as before */
    CHECK(drain(&w, sent, sizeof sent, &seq) >= 4 && stg_contains(sent, c1) && stg_contains(sent, p1));
    CHECK(stg_sql_int(w.s, "SELECT count(*) FROM pending_operation WHERE state<>'succeeded'") == 0);
    printf("EVIDENCE EM-11 no evidence, no gated members, no class: every op sent (%s)\n", "ordinary admitted synchronisation");
    (void)e;
    bbf_store_close(w.s);
}

int main(int argc, char **argv) {
    stg_env v;
    (void)argc; (void)argv;
    setvbuf(stdout, NULL, _IONBF, 0);
    stg_env_init(&v, "emit");
    test_downgrade(&v);
    test_restart(&v);
    test_identity(&v);
    test_local_only(&v);
    test_ordinary(&v);
    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_emit");
}
