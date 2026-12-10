/* PH04-AB-M1-QA01 (owner: E-QA) — bounded independent regression cases for the M1 operational bridge at the exact
 * reviewed source 4c78929. Real workspace store (SQLite WAL), the real bridge controller (bb_bridge_ctl) and the real
 * Agent model's raw-request path; the server's answers are scripted (the scripted bbf_api-shaped transport of the
 * author's test_bridge_ctl.c is reused verbatim by inclusion, its own tests are NOT run here).
 * Cases are chosen where the author's suites do not already assert the property (see REVIEW.md §2):
 *   CB-*  binding at confirmation time (account / workspace / device / route / expiry / sign-out changes AFTER receipt)
 *   CR-*  receipt refusals (device, brand, id reuse, catalogue change, engine op, unknown op, injected route)
 *   CO-*  outcome accounting (2xx with another state, read-back ordering, 404/409 on ack, idempotency keys)
 *   CX-*  context / catalogue (engine gate closed even with READY capabilities)
 *   LG-*  ledger (illegal transitions, capacity, effect_unknown retention)
 *   BX-*  a store-level crash INSIDE the atomic B3+B4 commit (child process, BBF_CRASH_AT armed from the effect)
 * Output: "QA PASS|FAIL|FINDING|INFO <id> <text>" lines and "QA-SUMMARY pass= fail= finding= info=". */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <time.h>
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define main qa_author_bridge_ctl_main_unused
#include "test_bridge_ctl.c"
#undef main
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
#include "bb_bridge.h"
#include "bbf/bbf_storage_sync.h"
#include <stdarg.h>
#if defined(_WIN32)
#include <process.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

static int q_pass, q_fail, q_find, q_info;
static void QA(const char *kind, const char *id, const char *fmt, ...) {
    va_list ap;
    printf("QA %s %s ", kind, id);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    fflush(stdout);
    if (!strcmp(kind, "PASS")) q_pass++;
    else if (!strcmp(kind, "FAIL")) q_fail++;
    else if (!strcmp(kind, "FINDING")) q_find++;
    else q_info++;
}
#define EXPECT(id, cond, ...) QA((cond) ? "PASS" : "FAIL", id, __VA_ARGS__)

/* ------------------------------------------------------------------ an environment whose route availability, store and
 * identity can change after receipt (the author's e_route is fixed) */
static int g_route_off;          /* 1: HOME-01 becomes unavailable */
static int g_cap_ready_all;      /* 1: every capability reports READY (engine gate must still hold) */
static int q_route(void *u, const char *r) {
    (void)u;
    if (g_route_off && !strcmp(r, "HOME-01")) return 0;
    return !strcmp(r, "HOME-01") || !strcmp(r, "SET-01") || !strcmp(r, "AGENT-01");
}
static int q_cap(void *u, const char *cap) { (void)u; (void)cap; return g_cap_ready_all ? 2 /* BBF_CAP_READY */ : -1; }
static bb_brc *q_ctl(envc *x) {
    bb_brc_env env;
    memset(&env, 0, sizeof env);
    env.user = x;
    env.identity = e_identity;
    env.store = e_store;
    env.route_available = q_route;
    env.navigate = e_nav;
    env.surface = e_surface;
    env.now_ms = e_now;
    env.mono = e_mono;
    env.cap_state = q_cap;
    return bb_brc_new(&env);
}
static int body_has(tport *t, const char *id, const char *path_part, const char *body_part) {
    int i, n = 0;
    for (i = 0; i < t->n; i++)
        if (strstr(t->rq[i].path, id) && strstr(t->rq[i].path, path_part) && (!body_part || strstr(t->rq[i].body, body_part))) n++;
    return n;
}
static treq *first_req(tport *t, const char *id, const char *path_part) {
    int i;
    for (i = 0; i < t->n; i++) if (strstr(t->rq[i].path, id) && strstr(t->rq[i].path, path_part)) return &t->rq[i];
    return NULL;
}
/* answers every unanswered ack with 200 acknowledged */
static void ack_all(tport *t) {
    int i;
    for (i = 0; i < t->n; i++)
        if (!t->rq[i].answered && strstr(t->rq[i].path, "/ack")) answer(t, &t->rq[i], BBF_OK, 200, "acknowledged");
}
static void ticks(bb_brc *c, bb_agent *m, envc *x, int n) { while (n-- > 0) tick(c, m, x); }

typedef struct qenv {
    envc x;
    tport t;
    bb_agent_transport tr;
    bb_agent *m;
    bb_brc *c;
    bbf_store_config cfg;
    char root[700], du[800], db[800], dt[800], cat[65];
} qenv;

static int qenv_open(qenv *q, const char *tag) {
    int rc;
    memset(q, 0, sizeof *q);
    snprintf(q->root, sizeof q->root, "%s/qa-%s-%lld", BB_TEST_WORK_DIR, tag, (long long)bbf_unix_ms());
    bbf_mkdirs(q->root);
    rc = env_ws(&q->x, q->root, &q->cfg, q->du, q->db, q->dt);
    if (rc != BBF_OK) return rc;
    q->m = bb_agent_new();
    q->tr.ctx = &q->t; q->tr.submit = t_submit; q->tr.cancel = t_cancel; q->tr.poll = t_poll;
    bb_agent_set_transport(q->m, &q->tr);
    q->x.signed_in = 1;
    snprintf(q->x.acc, 37, ACC);
    snprintf(q->x.dev, 37, DEV);
    q->c = q_ctl(&q->x);
    {   /* the catalogue digest the desktop advertises with its input message */
        char js[8192];
        bb_brc_context_json(q->c, js, sizeof js);
    }
    snprintf(q->cat, sizeof q->cat, "%s", bb_brc_catalogue(q->c)->digest);
    tick(q->c, q->m, &q->x);
    return BBF_OK;
}
static void qenv_close(qenv *q) {
    /* the product's teardown order (bb_shell_agent_free): the model first, which ends the controller's in-flight raw
     * requests while the controller is alive, then the controller. (CP-02 freed them the other way round: on Windows
     * that is a use-after-free in the model's drop callback; see REVIEW.md QA-M1-F06.) */
    bb_agent_free(q->m);
    bb_brc_free(q->c);
    if (q->x.st) bbf_store_close(q->x.st);
    q->x.st = NULL;
}
/* delivers one action for `route` (optionally another account / device / brand), returns its card */
static void deliver(qenv *q, const char *id, const char *acc, const char *dev, const char *brand, const char *route,
                    const char *expires, char *js, size_t cap, bb_brc_card *cd) {
    bb_ag_block b;
    make_request(js, cap, id, q->x.ws, brand ? brand : q->x.brand, acc ? acc : ACC, dev ? dev : DEV, route,
                 expires ? expires : FUTURE, q->cat);
    block_of(&b, id, js);
    bb_brc_take_block(q->c, &b);
    tick(q->c, q->m, &q->x);
    memset(cd, 0, sizeof *cd);
    bb_brc_card_get(q->c, id, cd);
}

/* ------------------------------------------------------------------ CB: binding re-checked at confirmation */
static void cases_binding(void) {
    static qenv Q;
    qenv *q = &Q;
    bb_brc_card cd;
    bbf_error e;
    char js[4096], id[8][37];
    int k, rc = qenv_open(q, "bind");
    if (rc == BBF_E_NOT_IMPLEMENTED) { QA("INFO", "CB-00", "stub storage: binding cases SKIP"); return; }
    EXPECT("CB-00", rc == BBF_OK, "real workspace store opened (rc %d)", rc);
    if (rc) return;
    for (k = 0; k < 8; k++) snprintf(id[k], 37, "b%07d-0000-4000-8000-0000000000aa", k + 1);

    /* CB-01: account switch while awaiting: the other account cannot confirm the first account's action */
    deliver(q, id[0], NULL, NULL, NULL, "HOME-01", NULL, js, sizeof js, &cd);
    ack_all(&q->t); tick(q->c, q->m, &q->x);
    EXPECT("CB-01a", cd.ui == BB_BRC_AWAITING && q->x.navigations == 0, "awaiting the user's confirmation, nothing navigated (ui %d)", cd.ui);
    snprintf(q->x.acc, 37, ACC2);
    ticks(q->c, q->m, &q->x, 2);
    rc = bb_brc_confirm(q->c, q->m, id[0], &e);
    EXPECT("CB-01", rc != BBF_OK && q->x.navigations == 0,
           "confirm under another signed-in account is refused and navigates nothing (rc %d, navigations %d)", rc, q->x.navigations);
    {
        int before = q->t.n, i, foreign = 0;
        ticks(q->c, q->m, &q->x, 3);
        for (i = before; i < q->t.n; i++) if (strstr(q->t.rq[i].path, id[0])) foreign++;
        EXPECT("CB-01b", foreign == 0, "nothing about the first account's action is sent while the second is signed in (%d requests)", foreign);
    }
    snprintf(q->x.acc, 37, ACC);
    ticks(q->c, q->m, &q->x, 2);
    bb_brc_card_get(q->c, id[0], &cd);
    QA("INFO", "CB-01c", "back under the original account the card is ui %d ledger '%s' reason '%s'", cd.ui, cd.ledger_state, cd.reason);

    /* CB-02: sign-out while awaiting, then confirm: nothing runs */
    deliver(q, id[1], NULL, NULL, NULL, "SET-01", NULL, js, sizeof js, &cd);
    ack_all(&q->t); tick(q->c, q->m, &q->x);
    q->x.signed_in = 0;
    ticks(q->c, q->m, &q->x, 2);
    rc = bb_brc_confirm(q->c, q->m, id[1], &e);
    EXPECT("CB-02", rc != BBF_OK && q->x.navigations == 0, "confirm while signed out is refused, nothing navigated (rc %d)", rc);
    q->x.signed_in = 1;
    ticks(q->c, q->m, &q->x, 2);

    /* CB-03: the route becomes unavailable between receipt and confirmation -> refused at confirmation */
    deliver(q, id[2], NULL, NULL, NULL, "HOME-01", NULL, js, sizeof js, &cd);
    ack_all(&q->t); tick(q->c, q->m, &q->x);
    g_route_off = 1;
    rc = bb_brc_confirm(q->c, q->m, id[2], &e);
    bb_brc_card_get(q->c, id[2], &cd);
    EXPECT("CB-03", rc != BBF_OK && q->x.navigations == 0 && (cd.ui == BB_BRC_UNAVAILABLE || cd.ui == BB_BRC_REFUSED),
           "route no longer available at confirmation: refused (%s), nothing navigated", cd.reason);
    g_route_off = 0;
    tick(q->c, q->m, &q->x);
    EXPECT("CB-03b", body_has(&q->t, id[2], "/outcome", "\"state\":\"refused\"") == 1, "the refusal is reported once");

    /* CB-04: expiry passes while awaiting: confirm refused, timed_out reported, never navigated */
    {
        char exp[40];
        int64_t now = bbf_unix_ms();
        time_t s = (time_t)((now + 60000) / 1000);
        struct tm g;
#if defined(_WIN32)
        gmtime_s(&g, &s);
#else
        gmtime_r(&s, &g);
#endif
        strftime(exp, sizeof exp, "%Y-%m-%dT%H:%M:%SZ", &g);
        deliver(q, id[3], NULL, NULL, NULL, "SET-01", exp, js, sizeof js, &cd);
        ack_all(&q->t); tick(q->c, q->m, &q->x);
        EXPECT("CB-04a", cd.ui == BB_BRC_AWAITING, "an action expiring in 60 s is awaiting (ui %d)", cd.ui);
        q->x.clock_ms = now + 120000;              /* the user waited too long */
        rc = bb_brc_confirm(q->c, q->m, id[3], &e);
        ticks(q->c, q->m, &q->x, 2);
        bb_brc_card_get(q->c, id[3], &cd);
        EXPECT("CB-04", rc != BBF_OK && q->x.navigations == 0 && cd.ui == BB_BRC_EXPIRED,
               "confirm after expiry is refused; card expired; nothing navigated (rc %d ui %d)", rc, cd.ui);
        EXPECT("CB-04b", body_has(&q->t, id[3], "/outcome", "\"state\":\"timed_out\"") == 1, "timed_out reported once");
        q->x.clock_ms = 0;
    }

    /* CB-05: workspace switched while awaiting (another workspace opens): confirm refused, first ledger untouched */
    deliver(q, id[4], NULL, NULL, NULL, "SET-01", NULL, js, sizeof js, &cd);
    ack_all(&q->t); tick(q->c, q->m, &q->x);
    {
        bbf_store *first = q->x.st;
        char ws1[37], br1[37];
        envc y;
        char r2[700], u2[800], b2[800], t2[800];
        bbf_store_config c2;
        snprintf(ws1, 37, "%s", q->x.ws); snprintf(br1, 37, "%s", q->x.brand);
        memset(&y, 0, sizeof y);
        snprintf(r2, sizeof r2, "%s-w2", q->root);
        bbf_mkdirs(r2);
        rc = env_ws(&y, r2, &c2, u2, b2, t2);
        if (rc == BBF_OK) {
            q->x.st = y.st;
            snprintf(q->x.ws, 37, "%s", y.ws); snprintf(q->x.brand, 37, "%s", y.brand);
            ticks(q->c, q->m, &q->x, 2);
            rc = bb_brc_confirm(q->c, q->m, id[4], &e);
            EXPECT("CB-05", rc != BBF_OK && q->x.navigations == 0, "confirm after a workspace switch is refused, nothing navigated (rc %d)", rc);
            {
                bb_br_store ls;
                bb_br_record rec;
                bb_br_store_workspace(&ls, y.st);
                EXPECT("CB-05b", bb_br_ledger_get(&ls, id[4], &rec) != BBF_OK, "the second workspace's ledger has no row for the first workspace's action");
                bb_br_store_workspace(&ls, first);
                EXPECT("CB-05c", bb_br_ledger_get(&ls, id[4], &rec) == BBF_OK && rec.state == BB_BRL_RECEIVED,
                       "the first workspace's row is untouched (state %s)", bb_br_ledger_get(&ls, id[4], &rec) == BBF_OK ? bb_br_lstate_name(rec.state) : "-");
            }
            bbf_store_close(y.st);
            q->x.st = first;
            snprintf(q->x.ws, 37, "%s", ws1); snprintf(q->x.brand, 37, "%s", br1);
            ticks(q->c, q->m, &q->x, 2);
        } else {
            QA("FAIL", "CB-05", "second workspace not created (rc %d)", rc);
        }
    }

    /* CB-06: confirmation is the only path to navigation: ticking for a long time never navigates */
    deliver(q, id[5], NULL, NULL, NULL, "HOME-01", NULL, js, sizeof js, &cd);
    ack_all(&q->t);
    ticks(q->c, q->m, &q->x, 50);
    bb_brc_card_get(q->c, id[5], &cd);
    EXPECT("CB-06", q->x.navigations == 0 && cd.ui == BB_BRC_AWAITING, "50 ticks after an acknowledged request: still awaiting, nothing navigated");
    rc = bb_brc_confirm(q->c, q->m, id[5], &e);
    EXPECT("CB-06b", rc == BBF_OK && q->x.navigations == 1 && !strcmp(q->x.last_route, "HOME-01"), "Confirm navigates exactly once to the requested route");
    /* cancel after the action ran is refused; a second confirm is refused */
    EXPECT("CB-06c", bb_brc_cancel(q->c, q->m, id[5], &e) != BBF_OK && bb_brc_confirm(q->c, q->m, id[5], &e) != BBF_OK && q->x.navigations == 1,
           "after success: cancel and a second confirm are refused (navigations %d)", q->x.navigations);
    qenv_close(q);
}

/* ------------------------------------------------------------------ CR: receipt refusals */
static void cases_receipt(void) {
    static qenv Q;
    qenv *q = &Q;
    bb_brc_card cd;
    bb_br_store ls;
    bb_br_record rec;
    char js[4096], js2[4096], id[10][37];
    int k, rc = qenv_open(q, "recv");
    if (rc) { QA(rc == BBF_E_NOT_IMPLEMENTED ? "INFO" : "FAIL", "CR-00", "store (rc %d)", rc); return; }
    for (k = 0; k < 10; k++) snprintf(id[k], 37, "c%07d-0000-4000-8000-0000000000bb", k + 1);
    bb_br_store_workspace(&ls, q->x.st);

    deliver(q, id[0], NULL, "99999999-9999-4999-8999-999999999999", NULL, "HOME-01", NULL, js, sizeof js, &cd);
    EXPECT("CR-01", !cd.recorded && bb_br_ledger_get(&ls, id[0], &rec) != BBF_OK && body_has(&q->t, id[0], "/", NULL) == 0,
           "block bound to another device: not recorded, not acknowledged, nothing sent (ui %d reason '%s')", cd.ui, cd.reason);
    deliver(q, id[1], NULL, NULL, "33333333-3333-4333-8333-333333333334", "HOME-01", NULL, js, sizeof js, &cd);
    EXPECT("CR-02", !cd.recorded && bb_br_ledger_get(&ls, id[1], &rec) != BBF_OK && body_has(&q->t, id[1], "/", NULL) == 0,
           "block for another brand of the open workspace: not recorded, nothing sent (reason '%s')", cd.reason);
    deliver(q, id[2], ACC2, NULL, NULL, "HOME-01", NULL, js, sizeof js, &cd);
    EXPECT("CR-03", !cd.recorded && bb_br_ledger_get(&ls, id[2], &rec) != BBF_OK && body_has(&q->t, id[2], "/", NULL) == 0,
           "block of another account: not recorded, nothing sent");
    /* id reuse: a valid, digest-correct second request with the same action id and another route */
    deliver(q, id[3], NULL, NULL, NULL, "SET-01", NULL, js, sizeof js, &cd);
    ack_all(&q->t); tick(q->c, q->m, &q->x);
    {
        bb_ag_block b;
        make_request(js2, sizeof js2, id[3], q->x.ws, q->x.brand, ACC, DEV, "HOME-01", FUTURE, q->cat);
        block_of(&b, id[3], js2);
        bb_brc_take_block(q->c, &b);
        tick(q->c, q->m, &q->x);
        bb_brc_card_get(q->c, id[3], &cd);
        EXPECT("CR-04", bb_br_ledger_get(&ls, id[3], &rec) == BBF_OK && !strcmp(rec.route_id, "SET-01") && !strcmp(cd.route_id, "SET-01"),
               "an action id re-used with another (valid) digest never replaces the recorded request (route %s)", rec.route_id);
    }
    /* catalogue changed since it was advertised (the context is sent with the input message after binding) */
    {
        bb_ag_block b;
        char js8[8192], iid[37];
        bb_brc_context_json(q->c, js8, sizeof js8);
        make_request(js, sizeof js, id[4], q->x.ws, q->x.brand, ACC, DEV, "HOME-01", FUTURE,
                     "0000000000000000000000000000000000000000000000000000000000000000");
        block_of(&b, id[4], js);
        bb_brc_take_block(q->c, &b);
        ticks(q->c, q->m, &q->x, 2);
        bb_brc_card_get(q->c, id[4], &cd);
        EXPECT("CR-05", cd.ui != BB_BRC_AWAITING && q->x.navigations == 0 && !strcmp(cd.reason, "catalogue_changed"),
               "request bound to a catalogue the desktop did not advertise: refused (%s)", cd.reason);
        /* after a rebind (restart, workspace reopen, account change) the advertised digest is forgotten until the next
         * send: a block arriving then is not checked against what was advertised */
        q->x.signed_in = 0; tick(q->c, q->m, &q->x);
        q->x.signed_in = 1; tick(q->c, q->m, &q->x);
        snprintf(iid, 37, "c%07d-0000-4000-8000-0000000000bb", 9);
        make_request(js, sizeof js, iid, q->x.ws, q->x.brand, ACC, DEV, "HOME-01", FUTURE,
                     "0000000000000000000000000000000000000000000000000000000000000000");
        block_of(&b, iid, js);
        bb_brc_take_block(q->c, &b);
        ticks(q->c, q->m, &q->x, 2);
        memset(&cd, 0, sizeof cd);
        bb_brc_card_get(q->c, iid, &cd);
        QA(cd.ui == BB_BRC_AWAITING ? "FINDING" : "PASS", "CR-05b",
           "after a rebind with no new send, a request bound to an unknown catalogue digest is %s (ui %d reason '%s'); "
           "the op is still gated by the current catalogue", cd.ui == BB_BRC_AWAITING ? "offered for confirmation" : "refused", cd.ui, cd.reason);
    }
    /* injected route strings */
    {
        static const char *bad[] = { "HOME-01;SET-01", "../HOME-01", "home-01", "HOME-01 ", "PLAN-04/../HOME-01" };
        int i, ok = 1;
        for (i = 0; i < 5; i++) {
            char iid[37];
            snprintf(iid, 37, "d%07d-0000-4000-8000-0000000000cc", i + 1);
            deliver(q, iid, NULL, NULL, NULL, bad[i], NULL, js, sizeof js, &cd);
            if (cd.ui == BB_BRC_AWAITING || q->x.navigations) ok = 0;
            printf("  route '%s' -> ui %d reason '%s'\n", bad[i], cd.ui, cd.reason);
        }
        EXPECT("CR-06", ok, "malformed / injected route ids are never offered for confirmation and never navigate");
    }
    /* engine op and an unknown op with valid digests are never offered */
    {
        char ident[4096], dg[65], full[4096];
        static const char *ops[] = { "asr.transcribe", "shell.exec" };
        int i;
        for (i = 0; i < 2; i++) {
            bb_ag_block b;
            char iid[37];
            snprintf(iid, 37, "e%07d-0000-4000-8000-0000000000dd", i + 1);
            snprintf(ident, sizeof ident,
                     "{\"action_id\":\"%s\",\"run_id\":\"55555555-5555-4555-8555-555555555555\",\"scope\":{\"workspace_id\":\"%s\","
                     "\"brand_id\":\"%s\"},\"account_id\":\"%s\",\"device_id\":\"%s\",\"op\":\"%s\",\"op_version\":1,"
                     "\"args\":{\"media_id\":\"9c8b7a6d-5e4f-4d3c-8b2a-1f0e9d8c7b6a\"},\"inputs\":[],\"catalogue_digest\":\"%s\","
                     "\"policy_version\":\"m1.1\",\"expires_at\":\"%s\"}", iid, q->x.ws, q->x.brand, ACC, DEV, ops[i], q->cat, FUTURE);
            bb_ag_jcs_sha256(ident, strlen(ident), dg);
            ident[strlen(ident) - 1] = 0;
            snprintf(full, sizeof full, "%s,\"conversation_id\":\"66666666-6666-4666-8666-666666666666\",\"requires_confirmation\":\"confirm\",\"digest\":\"%s\"}", ident, dg);
            block_of(&b, iid, full);
            snprintf(b.la_op, sizeof b.la_op, "%s", ops[i]);
            bb_brc_take_block(q->c, &b);
            ticks(q->c, q->m, &q->x, 2);
            memset(&cd, 0, sizeof cd);
            bb_brc_card_get(q->c, iid, &cd);
            EXPECT(i ? "CR-08" : "CR-07", cd.ui != BB_BRC_AWAITING && cd.ui != BB_BRC_EXECUTING && cd.ui != BB_BRC_SUCCEEDED && q->x.navigations == 0,
                   "%s with a valid digest: ui %d reason '%s' (never runnable in M1)", ops[i], cd.ui, cd.reason);
        }
    }
    qenv_close(q);
}

/* ------------------------------------------------------------------ CO: outcome accounting */
static void cases_outcome(void) {
    static qenv Q;
    qenv *q = &Q;
    bb_brc_card cd;
    bbf_error e;
    char js[4096], id[8][37];
    int k, rc = qenv_open(q, "out");
    treq *r;
    if (rc) { QA(rc == BBF_E_NOT_IMPLEMENTED ? "INFO" : "FAIL", "CO-00", "store (rc %d)", rc); return; }
    for (k = 0; k < 8; k++) snprintf(id[k], 37, "f%07d-0000-4000-8000-0000000000ee", k + 1);

    /* CO-01: a 2xx answer that names ANOTHER state is not an acceptance */
    deliver(q, id[0], NULL, NULL, NULL, "SET-01", NULL, js, sizeof js, &cd);
    r = first_req(&q->t, id[0], "/ack");
    EXPECT("CO-00a", r && strncmp(r->key, "la.", 3) == 0 && strstr(r->key, id[0]) && strstr(r->key, ".ack"), "ack Idempotency-Key '%s'", r ? r->key : "-");
    ack_all(&q->t); tick(q->c, q->m, &q->x);
    bb_brc_confirm(q->c, q->m, id[0], &e);
    tick(q->c, q->m, &q->x);
    r = pending(&q->t, id[0]);
    if (r) answer(&q->t, r, BBF_OK, 200, "failed");
    ticks(q->c, q->m, &q->x, 2);
    bb_brc_card_get(q->c, id[0], &cd);
    EXPECT("CO-01", !cd.reported, "outcome 'succeeded' answered 200 with server state 'failed' is NOT marked reported (reported %d conflict %d)", cd.reported, cd.conflict);
    QA("INFO", "CO-01b", "after a 2xx with another state: card conflict %d reporting %d; outcome POSTs %d, record reads %d",
       cd.conflict, cd.reporting, body_has(&q->t, id[0], "/outcome", NULL), count(&q->t, id[0]) - body_has(&q->t, id[0], "/outcome", NULL) - 1);

    /* CO-02: no HTTP answer to the outcome -> the record is read (GET) BEFORE any second POST */
    deliver(q, id[1], NULL, NULL, NULL, "SET-01", NULL, js, sizeof js, &cd);
    ack_all(&q->t); tick(q->c, q->m, &q->x);
    bb_brc_confirm(q->c, q->m, id[1], &e);
    tick(q->c, q->m, &q->x);
    r = pending(&q->t, "/outcome");
    {
        char key1[120] = "";
        int i, first_get = -1, second_post = -1, posts = 0;
        if (r) { snprintf(key1, sizeof key1, "%s", r->key); answer(&q->t, r, BBF_E_NETWORK, 0, NULL); }
        ticks(q->c, q->m, &q->x, 3);
        for (i = 0; i < q->t.n; i++) {
            if (!strstr(q->t.rq[i].path, id[1])) continue;
            if (strstr(q->t.rq[i].path, "/outcome")) { posts++; if (posts == 2 && second_post < 0) second_post = i; }
            else if (!strstr(q->t.rq[i].path, "/ack") && first_get < 0) first_get = i;
        }
        EXPECT("CO-02", first_get >= 0 && (second_post < 0 || first_get < second_post),
               "uncertain outcome delivery: record read (request #%d) before any resend (#%d)", first_get, second_post);
        r = pending(&q->t, id[1]);
        if (r && !strstr(r->path, "/outcome")) answer(&q->t, r, BBF_OK, 200, "acknowledged");   /* not arrived */
        ticks(q->c, q->m, &q->x, 3);
        r = pending(&q->t, "/outcome");
        EXPECT("CO-02b", r && strstr(r->path, id[1]) && !strcmp(r->key, key1),
               "not arrived -> resent with the SAME Idempotency-Key ('%s' / '%s')", key1, r ? r->key : "-");
        if (r) answer(&q->t, r, BBF_OK, 200, "succeeded");
        ticks(q->c, q->m, &q->x, 2);
        bb_brc_card_get(q->c, id[1], &cd);
        EXPECT("CO-02c", cd.reported && q->x.navigations == 2, "accepted -> reported; never re-navigated (navigations %d)", q->x.navigations);
    }

    /* CO-03: ack answered 404 (the server does not disclose / does not know it): nothing runs, nothing else is sent */
    deliver(q, id[2], NULL, NULL, NULL, "SET-01", NULL, js, sizeof js, &cd);
    r = pending(&q->t, "/ack");
    if (r) answer(&q->t, r, BBF_E_NOT_FOUND, 404, NULL);
    {
        int before;
        ticks(q->c, q->m, &q->x, 3);
        before = count(&q->t, id[2]);
        ticks(q->c, q->m, &q->x, 10);
        bb_brc_card_get(q->c, id[2], &cd);
        QA("INFO", "CO-03i", "after ack 404: ui %d ledger '%s' reason '%s' ack_reported %d", cd.ui, cd.ledger_state, cd.reason, cd.ack_reported);
        EXPECT("CO-03", count(&q->t, id[2]) == before && q->x.navigations == 2, "after ack 404 no further requests for the action and no navigation (%d)", count(&q->t, id[2]) - before);
    }

    /* CO-04: outcome 409 (server holds another terminal record): kept, card says so, reporting stops */
    deliver(q, id[3], NULL, NULL, NULL, "SET-01", NULL, js, sizeof js, &cd);
    ack_all(&q->t); tick(q->c, q->m, &q->x);
    bb_brc_cancel(q->c, q->m, id[3], &e);
    tick(q->c, q->m, &q->x);
    r = pending(&q->t, "/outcome");
    if (r) answer(&q->t, r, BBF_E_CONFLICT, 409, NULL);
    {
        int before;
        bb_br_store ls;
        bb_br_record rec;
        ticks(q->c, q->m, &q->x, 2);
        before = count(&q->t, id[3]);
        ticks(q->c, q->m, &q->x, 20);
        bb_brc_card_get(q->c, id[3], &cd);
        bb_br_store_workspace(&ls, q->x.st);
        bb_br_ledger_get(&ls, id[3], &rec);
        EXPECT("CO-04", cd.conflict && !cd.reported && count(&q->t, id[3]) == before && rec.state == BB_BRL_CANCELLED,
               "409 on the outcome: conflict shown, local record kept (%s), no further sends", bb_br_lstate_name(rec.state));
    }
    /* CO-05: outcome keys carry attempt and state (la.<id>.<attempt>.<state>) */
    r = first_req(&q->t, id[3], "/outcome");
    EXPECT("CO-05", r && strstr(r->key, id[3]) && strstr(r->key, ".cancelled"), "outcome Idempotency-Key '%s'", r ? r->key : "-");
    qenv_close(q);
}

/* ------------------------------------------------------------------ CX: context and catalogue */
static void cases_context(void) {
    envc x;
    bb_brc *c;
    char js[16384];
    const bb_br_catalogue *cat;
    int i, engine_ready = 0, nav_ready = 0;
    memset(&x, 0, sizeof x);
    x.signed_in = 1;
    snprintf(x.acc, 37, ACC);
    snprintf(x.dev, 37, DEV);
    g_cap_ready_all = 1;
    c = q_ctl(&x);
    EXPECT("CX-01", bb_brc_context_json(c, js, sizeof js) == BBF_OK, "context JSON while signed in");
    cat = bb_brc_catalogue(c);
    for (i = 0; i < cat->nops; i++) {
        if (!strcmp(cat->ops[i].op, "ui.navigate")) nav_ready = !strcmp(cat->ops[i].state, "ready");
        else if (!strcmp(cat->ops[i].state, "ready") || !strcmp(cat->ops[i].state, "busy")) engine_ready++;
        printf("  op %-28s %-14s %s\n", cat->ops[i].op, cat->ops[i].state, cat->ops[i].reason);
    }
    EXPECT("CX-02", engine_ready == 0 && nav_ready, "with every capability reporting READY, engine ops stay not-ready (gate closed), ui.navigate ready (%d ops)", cat->nops);
    EXPECT("CX-03", strstr(js, "\"device_id\":\"" DEV "\"") && !strstr(js, ACC), "context carries the originating device and not the account id");
    x.signed_in = 0;
    EXPECT("CX-04", bb_brc_context_json(c, js, sizeof js) == BBF_E_STATE, "signed out: no context (nothing advertised)");
    g_cap_ready_all = 0;
    bb_brc_free(c);
}

/* ------------------------------------------------------------------ LG: ledger */
static void cases_ledger(void) {
    static qenv Q;
    qenv *q = &Q;
    bb_br_store ls;
    bb_br_record rec;
    bb_br_request r;
    bbf_error e;
    char js[4096], id[37];
    int ex, i, rc = qenv_open(q, "ledger"), busy_at = -1;
    if (rc) { QA(rc == BBF_E_NOT_IMPLEMENTED ? "INFO" : "FAIL", "LG-00", "store (rc %d)", rc); return; }
    bb_br_store_workspace(&ls, q->x.st);
    snprintf(id, 37, "a0000001-0000-4000-8000-0000000000ff");
    make_request(js, sizeof js, id, q->x.ws, q->x.brand, ACC, DEV, "SET-01", FUTURE, q->cat);
    bb_br_request_parse(js, strlen(js), &r, &e);
    bb_br_ledger_receive(&ls, &r, &ex, &e);
    EXPECT("LG-01", bb_br_ledger_set(&ls, id, BB_BRL_SUCCEEDED, "", &e) != BBF_OK, "RECEIVED -> SUCCEEDED (skipping dispatch) is refused");
    {
        int a = bb_br_ledger_set(&ls, id, BB_BRL_PENDING, "", &e), b2 = bb_br_ledger_set(&ls, id, BB_BRL_DISPATCHING, "", &e),
            c2 = bb_br_cancel(&ls, id, &e);
        bb_br_ledger_get(&ls, id, &rec);
        EXPECT("LG-02", a == BBF_OK && b2 == BBF_OK && rec.state == BB_BRL_DISPATCHING,
               "a user cancel of a DISPATCHING action does not rewrite it (only the executor's cancel flag decides before B3) "
               "(cancel rc %d, now %s)", c2, bb_br_lstate_name(rec.state));
    }
    if (rec.state == BB_BRL_DISPATCHING) {
        int a = bb_br_ledger_set(&ls, id, BB_BRL_EFFECT_UNKNOWN, "", &e), b2 = bb_br_ledger_set(&ls, id, BB_BRL_DISPATCHING, "", &e),
            c2 = bb_br_ledger_set(&ls, id, BB_BRL_PENDING, "", &e);
        bb_br_ledger_get(&ls, id, &rec);
        EXPECT("LG-03", a == BBF_OK && b2 != BBF_OK && c2 != BBF_OK && rec.state == BB_BRL_EFFECT_UNKNOWN,
               "EFFECT_UNKNOWN never returns to PENDING / DISPATCHING (rc %d/%d/%d, now %s)", a, b2, c2, bb_br_lstate_name(rec.state));
        a = bb_br_ledger_set(&ls, id, BB_BRL_FAILED, "not_committed", &e);
        b2 = bb_br_ledger_set(&ls, id, BB_BRL_SUCCEEDED, "", &e);
        bb_br_ledger_get(&ls, id, &rec);
        EXPECT("LG-04", a == BBF_OK && b2 != BBF_OK && rec.state == BB_BRL_FAILED,
               "EFFECT_UNKNOWN resolved by evidence to FAILED; terminal is final (rc %d/%d, now %s)", a, b2, bb_br_lstate_name(rec.state));
    }
    bb_br_request_free(&r);
    /* capacity: fill with non-terminal rows -> BUSY, never evicting them */
    for (i = 0; i < 80; i++) {
        char iid[37];
        snprintf(iid, 37, "a%07d-0000-4000-8000-000000000f0f", 100 + i);
        make_request(js, sizeof js, iid, q->x.ws, q->x.brand, ACC, DEV, "SET-01", FUTURE, q->cat);
        if (bb_br_request_parse(js, strlen(js), &r, &e) != BBF_OK) break;
        rc = bb_br_ledger_receive(&ls, &r, &ex, &e);
        bb_br_request_free(&r);
        if (rc == BBF_E_BUSY) { busy_at = i; break; }
    }
    EXPECT("LG-05", busy_at > 0 && bb_br_ledger_get(&ls, "a0000100-0000-4000-8000-000000000f0f", &rec) == BBF_OK,
           "a full ledger of open rows refuses new actions with BUSY (after %d) and keeps the oldest open row", busy_at);
    QA("INFO", "LG-05i", "ledger capacity BB_BR_LEDGER_MAX = %d rows; EFFECT_UNKNOWN / unreported rows are never evicted, so %d unresolved "
       "rows stop all new local actions in that workspace until resolved", BB_BR_LEDGER_MAX, BB_BR_LEDGER_MAX);
    qenv_close(q);
}

/* ------------------------------------------------------------------ BX: crash inside the atomic B3+B4 commit */
typedef struct bxctx { bbf_store *s; const char *root; int arm; } bxctx;
static int bx_commit(void *u, const bb_br_request *r, int64_t *rev, bbf_error *err) {
    bxctx *b = (bxctx *)u;
    bbf_scope sc;
    char patch[128];
    int rc;
    memset(&sc, 0, sizeof sc);
    snprintf(sc.workspace_id, sizeof sc.workspace_id, "%s", r->workspace_id);
    snprintf(sc.brand_id, sizeof sc.brand_id, "%s", r->brand_id);
    snprintf(patch, sizeof patch, "{\"title\":\"qa-bx %s\"}", r->action_id);
    rc = bbf_content_update(b->s, &sc, r->param_id, r->param_rev, patch, rev, err);
    if (b->arm) {   /* the very next store commit is the ledger transaction that holds this revision + the terminal row */
#if defined(_WIN32)
        _putenv_s("BBF_CRASH_AT", "storage.tx.before_commit");
#else
        setenv("BBF_CRASH_AT", "storage.tx.before_commit", 1);
#endif
    }
    return rc;
}
static int bx_request(char *js, size_t cap, const char *id, const char *ws, const char *brand, const char *content, int64_t rev) {
    char ident[4096], dg[65];
    snprintf(ident, sizeof ident,
             "{\"action_id\":\"%s\",\"run_id\":\"55555555-5555-4555-8555-555555555555\",\"scope\":{\"workspace_id\":\"%s\","
             "\"brand_id\":\"%s\"},\"account_id\":\"" ACC "\",\"device_id\":\"" DEV "\",\"op\":\"test.fixture_write\",\"op_version\":1,"
             "\"args\":{\"params\":{\"id\":\"%s\",\"rev\":%lld}},\"inputs\":[],\"catalogue_digest\":\"aa\",\"policy_version\":\"m1.1\","
             "\"expires_at\":\"" FUTURE "\"}", id, ws, brand, content, (long long)rev);
    if (bb_ag_jcs_sha256(ident, strlen(ident), dg) != 0) return 0;
    ident[strlen(ident) - 1] = 0;
    snprintf(js, cap, "%s,\"conversation_id\":\"66666666-6666-4666-8666-666666666666\",\"requires_confirmation\":\"confirm\",\"digest\":\"%s\"}", ident, dg);
    return 1;
}
static int content_of(bbf_store *s, const char *ws, const char *brand, char *content, int64_t *rev, char *title, size_t cap) {
    bbf_scope sc;
    bbf_error e;
    char *j;
    const char *p;
    if (bbf_scope_for(s, brand, &sc, &e) != BBF_OK) return 0;
    (void)ws;
    if (!content[0]) {   /* first content item of the brand */
        j = bbf_entity_list_json(s, &sc, "content_item", 0, &e);
        if (!j) return 0;
        p = strstr(j, "\"id\":\"");
        if (p) snprintf(content, 37, "%.36s", p + 6);
        bbf_free(j);
    }
    j = bbf_entity_get_json(s, &sc, "content_item", content, &e);
    if (!j) return 0;
    p = strstr(j, "\"rev\":");
    *rev = p ? strtoll(p + 6, NULL, 10) : -1;
    p = strstr(j, "\"title\":\"");
    if (p) { size_t l = strcspn(p + 9, "\""); snprintf(title, cap, "%.*s", (int)(l < cap - 1 ? l : cap - 1), p + 9); }
    bbf_free(j);
    return 1;
}
static int bx_child(int argc, char **argv) {
    /* argv: --bx-child root ws brand content rev action */
    bbf_store_config cfg;
    bbf_error e;
    bbf_store *s;
    bb_br_store st;
    bb_br_request r;
    bb_br_effect fx;
    bxctx b;
    bb_br_lstate fin;
    char js[4096], du[800], db[800], dt[800];
    int ex;
    if (argc < 8) return 2;
    memset(&cfg, 0, sizeof cfg);
    BBF_STRUCT_INIT_HEADER(cfg, bbf_store_config, 1);
    snprintf(du, sizeof du, "%s/user", argv[2]); snprintf(db, sizeof db, "%s/backups", argv[2]); snprintf(dt, sizeof dt, "%s/temp", argv[2]);
    cfg.user_root = du; cfg.backups_root = db; cfg.temp_root = dt;
    if (!(s = bbf_store_open(&cfg, argv[3], &e))) return 3;
    bb_br_store_workspace(&st, s);
    bx_request(js, sizeof js, argv[7], argv[3], argv[4], argv[5], strtoll(argv[6], NULL, 10));
    if (bb_br_request_parse(js, strlen(js), &r, &e) != BBF_OK) return 4;
    if (bb_br_ledger_receive(&st, &r, &ex, &e) != BBF_OK) return 5;
    if (bb_br_ledger_set(&st, r.action_id, BB_BRL_PENDING, "", &e) != BBF_OK) return 6;
    memset(&b, 0, sizeof b);
    b.s = s; b.root = argv[2]; b.arm = 1;
    memset(&fx, 0, sizeof fx);
    fx.user = &b; fx.commit = bx_commit;
    if (bb_br_execute(&st, &r, NULL, &fx, NULL, &fin, &e) != BBF_OK) return 7;
    return 0;   /* not reached when the crash point fires */
}
static const char *g_self;
static void cases_crash(void) {
    static qenv Q;
    qenv *q = &Q;
    char content[37] = "", title[200] = "", t2[200] = "", id[37] = "b0000001-0000-4000-8000-0000000000b4", cmd[4096];
    int64_t rev = -1, rev2 = -1;
    int code, rc = qenv_open(q, "bx");
    bb_br_store ls;
    bb_br_record rec;
    if (rc) { QA(rc == BBF_E_NOT_IMPLEMENTED ? "INFO" : "FAIL", "BX-00", "store (rc %d)", rc); return; }
    if (!content_of(q->x.st, q->x.ws, q->x.brand, content, &rev, title, sizeof title)) { QA("FAIL", "BX-00", "content not found"); return; }
    bbf_store_close(q->x.st);
    q->x.st = NULL;
#if defined(_WIN32)
    {
        char revs[32];
        snprintf(revs, sizeof revs, "%lld", (long long)rev);
        code = (int)_spawnl(_P_WAIT, g_self, g_self, "--bx-child", q->root, q->x.ws, q->x.brand, content, revs, id, NULL);
    }
#else
    snprintf(cmd, sizeof cmd, "'%s' --bx-child '%s' %s %s %s %lld %s", g_self, q->root, q->x.ws, q->x.brand, content, (long long)rev, id);
    code = system(cmd);
    code = WIFEXITED(code) ? WEXITSTATUS(code) : -1;
#endif
    (void)cmd;
    EXPECT("BX-01", code == 77, "child exited at the store commit of the B3+B4 transaction (exit %d)", code);
    {
        bbf_error e;
        q->x.st = bbf_store_open(&q->cfg, q->x.ws, &e);
    }
    if (!q->x.st) { QA("FAIL", "BX-02", "store did not reopen"); return; }
    content_of(q->x.st, q->x.ws, q->x.brand, content, &rev2, t2, sizeof t2);
    bb_br_store_workspace(&ls, q->x.st);
    rc = bb_br_ledger_get(&ls, id, &rec);
    EXPECT("BX-02", rev2 == rev && !strstr(t2, "qa-bx") && rc == BBF_OK && rec.state == BB_BRL_DISPATCHING && rec.committed_rev == 0,
           "after the crash: no revision (rev %lld -> %lld) and the ledger still DISPATCHING (%s): neither half committed",
           (long long)rev, (long long)rev2, rc == BBF_OK ? bb_br_lstate_name(rec.state) : "-");
    {
        int changed = bb_br_ledger_reconcile(&ls, NULL, NULL);    /* no evidence probe: must become unknown, not rerun */
        bb_br_ledger_get(&ls, id, &rec);
        content_of(q->x.st, q->x.ws, q->x.brand, content, &rev2, t2, sizeof t2);
        EXPECT("BX-03", changed >= 1 && rec.state == BB_BRL_EFFECT_UNKNOWN && rev2 == rev,
               "reconcile without evidence: EFFECT_UNKNOWN (%s), never re-executed (rev %lld)", bb_br_lstate_name(rec.state), (long long)rev2);
    }
    qenv_close(q);
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "--bx-child")) return bx_child(argc, argv);
    g_self = argv[0];
    bbf_mkdirs(BB_TEST_WORK_DIR);
    QA("INFO", "ID-00", "source %s", BB_QA_SOURCE_SHA);
    cases_context();
    cases_binding();
    cases_receipt();
    cases_outcome();
    cases_ledger();
    cases_crash();
    printf("QA-SUMMARY pass=%d fail=%d finding=%d info=%d\n", q_pass, q_fail, q_find, q_info);
    return q_fail ? 1 : 0;
}
