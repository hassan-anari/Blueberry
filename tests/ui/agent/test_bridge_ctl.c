/* PH04-AB-M1 R5: the operational bridge controller (src/ui/agent/bb_bridge_ctl.c) against the REAL workspace store and
 * a scripted transport of the bbf_api shape driven through the real Agent model (bb_agent_raw): the server's answers
 * are scripted here, the end-to-end run against the real backend is tests/e2e (phase03-e2e step 19).
 *
 * Covers: context JSON (surface, CapabilitySnapshot with the engine gate closed, originating device); block ->
 * digest recomputation -> binding -> ledger -> ack; confirmation policy (nothing runs without Confirm); execution through
 * the router callback; outcome reported and marked reported ONLY after the server accepted it; refused (route not
 * available: ANL-03, PH04-AB-INT02 IP-3), expired, cancelled; duplicate delivery (re-delivery after restart: never re-gated or re-run);
 * tampered digest and foreign account never recorded; uncertain outcome delivery -> record read before any resend
 * (arrived / not arrived); contradicting server record (409) never overwritten; transport dropped (sign-out) while a
 * report is in flight; restart reconciliation (DISPATCHING -> effect_unknown, PENDING -> cancelled, never re-executed);
 * account switch (no report sent under another account); workspace closed. Storage parts SKIP in the stubs build. */
#ifndef BB_CTL_LIFETIME
#define BB_CTL_LIFETIME 0
#endif
#include "bb_bridge_ctl.h"
#include "bb_agent.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define ACC "77777777-7777-4777-8777-777777777777"
#define ACC2 "79999999-7777-4777-8777-777777777777"
#define DEV "88888888-8888-4888-8888-888888888888"

/* ------------------------------------------------------------------ scripted transport */
#define TQ 64
typedef struct treq { uint64_t id; int method; char path[160], body[1200], key[120]; int answered; } treq;
typedef struct tport {
    treq rq[TQ];
    int n;
    uint64_t next;
    bbf_api_event ev[TQ];
    char evbody[TQ][256];
    int nev;
} tport;
static int t_submit(void *ctx, const bbf_api_request *r, uint64_t *id, bbf_error *err) {
    tport *t = (tport *)ctx;
    treq *q;
    (void)err;
    if (t->n >= TQ) return BBF_E_BUSY;
    q = &t->rq[t->n++];
    memset(q, 0, sizeof *q);
    q->id = ++t->next;
    q->method = r->method;
    snprintf(q->path, sizeof q->path, "%s", r->path);
    snprintf(q->body, sizeof q->body, "%s", r->body ? r->body : "");
    snprintf(q->key, sizeof q->key, "%s", r->idempotency_key ? r->idempotency_key : "");
    *id = q->id;
    return BBF_OK;
}
static int g_cancels = 0;   /* transport-level cancels (QA-M1-F02: releasing a request must never cancel it) */
static int t_cancel(void *ctx, uint64_t id) { (void)ctx; (void)id; g_cancels++; return BBF_OK; }
static int t_poll(void *ctx, bbf_api_event *out, int cap) {
    tport *t = (tport *)ctx;
    int n = t->nev < cap ? t->nev : cap, i;
    /* the product transport copies only out[i].size bytes (bbf_api versioning): an unset header loses the event */
    for (i = 0; i < n; i++) if (out[i].size != sizeof *out || out[i].abi != BBF_API_CLIENT_ABI) { fprintf(stderr, "poll: event header not set\n"); return 0; }
    memcpy(out, t->ev, (size_t)n * sizeof *out);
    memmove(t->ev, t->ev + n, (size_t)(t->nev - n) * sizeof *out);
    t->nev -= n;
    return n;
}
/* the last unanswered request whose path contains `part` (NULL none) */
static treq *pending(tport *t, const char *part) {
    int i;
    for (i = t->n - 1; i >= 0; i--) if (!t->rq[i].answered && strstr(t->rq[i].path, part)) return &t->rq[i];
    return NULL;
}
static int count(tport *t, const char *part) {
    int i, n = 0;
    for (i = 0; i < t->n; i++) if (strstr(t->rq[i].path, part)) n++;
    return n;
}
static void answer(tport *t, treq *q, int status, int http, const char *server_state) {
    bbf_api_event *e = &t->ev[t->nev];
    char *b = t->evbody[t->nev];
    t->nev++;
    memset(e, 0, sizeof *e);
    e->abi = 1;
    e->size = sizeof *e;
    e->request_id = q->id;
    e->kind = BBF_API_EV_DONE;
    e->response.status = status;
    e->response.http_status = http;
    snprintf(b, 256, "{\"state\":\"%s\"}", server_state ? server_state : "");
    e->response.body = server_state ? b : NULL;
    e->response.body_len = server_state ? strlen(b) : 0;
    q->answered = 1;
}

/* ------------------------------------------------------------------ environment */
typedef struct envc {
    int signed_in;
    char acc[37], dev[37];
    bbf_store *st;
    char ws[37], brand[37];
    int navigations;
    char last_route[16];
    int64_t clock_ms;          /* 0: real */
    double mono;
} envc;
static int e_identity(void *u, char a[37], char d[37]) {
    envc *x = (envc *)u;
    if (!x->signed_in) { a[0] = d[0] = 0; return 0; }
    snprintf(a, 37, "%s", x->acc);
    snprintf(d, 37, "%s", x->dev);
    return 1;
}
static struct bbf_store *e_store(void *u, char ws[37], char brand[37]) {
    envc *x = (envc *)u;
    snprintf(ws, 37, "%s", x->st ? x->ws : "");
    snprintf(brand, 37, "%s", x->st ? x->brand : "");
    return x->st;
}
static int e_route(void *u, const char *r) { (void)u; return !strcmp(r, "HOME-01") || !strcmp(r, "SET-01") || !strcmp(r, "AGENT-01"); }
static int e_nav(void *u, const char *r, bbf_error *err) {
    envc *x = (envc *)u;
    (void)err;
    x->navigations++;
    snprintf(x->last_route, sizeof x->last_route, "%s", r);
    return BBF_OK;
}
static const char *e_surface(void *u) { (void)u; return "AGENT-01"; }
static int64_t e_now(void *u) { envc *x = (envc *)u; return x->clock_ms ? x->clock_ms : bbf_unix_ms(); }
static double e_mono(void *u) { return ((envc *)u)->mono; }

static bb_brc *ctl_new(envc *x) {
    bb_brc_env env;
    memset(&env, 0, sizeof env);
    env.user = x;
    env.identity = e_identity;
    env.store = e_store;
    env.route_available = e_route;
    env.navigate = e_nav;
    env.surface = e_surface;
    env.now_ms = e_now;
    env.mono = e_mono;
    return bb_brc_new(&env);
}

/* LocalActionRequest with the digest over its complete identity (the canonicalisation test_bridge proves equal to the
 * server's on the golden vectors) */
static int make_request(char *out, size_t cap, const char *action_id, const char *ws, const char *brand, const char *account,
                        const char *device, const char *route, const char *expires, const char *catalogue_digest) {
    char ident[4096], dg[65];
    int w = snprintf(ident, sizeof ident,
                     "{\"action_id\":\"%s\",\"run_id\":\"55555555-5555-4555-8555-555555555555\",\"scope\":{\"workspace_id\":\"%s\","
                     "\"brand_id\":\"%s\"},\"account_id\":\"%s\",\"device_id\":\"%s\",\"op\":\"ui.navigate\",\"op_version\":1,"
                     "\"args\":{\"route_id\":\"%s\",\"params\":{}},\"inputs\":[],\"catalogue_digest\":\"%s\",\"policy_version\":\"m1.1\","
                     "\"expires_at\":\"%s\"}",
                     action_id, ws, brand, account, device, route, catalogue_digest, expires);
    if (w < 0 || (size_t)w >= sizeof ident || bb_ag_jcs_sha256(ident, strlen(ident), dg) != 0) return 0;
    ident[strlen(ident) - 1] = 0;
    w = snprintf(out, cap, "%s,\"conversation_id\":\"66666666-6666-4666-8666-666666666666\",\"requires_confirmation\":\"confirm\","
                           "\"digest\":\"%s\"}", ident, dg);
    return w > 0 && (size_t)w < cap;
}
static void block_of(bb_ag_block *b, const char *id, const char *json) {
    memset(b, 0, sizeof *b);
    b->kind = BB_AGK_LOCAL_ACTION;
    b->state = BB_AGB_COMPLETE;
    snprintf(b->la_action_id, sizeof b->la_action_id, "%s", id);
    snprintf(b->la_op, sizeof b->la_op, "ui.navigate");
    b->la_request = (char *)json;
    b->la_request_len = strlen(json);
}
static void id_n(char out[37], int n) { snprintf(out, 37, "a%07d-0000-4000-8000-000000000000", n); }

#define FUTURE "2099-01-01T00:00:00Z"
#define PAST "2000-01-01T00:00:00Z"

static int tick(bb_brc *c, bb_agent *m, envc *x) {
    x->mono += 100.0;   /* past any retry pacing */
    bb_agent_tick(m, x->mono);
    return bb_brc_tick(c, m);
}

/* ------------------------------------------------------------------ tests */
static void test_context(void) {
    envc x;
    bb_brc *c;
    char js[8192];
    const bb_br_catalogue *cat;
    int i, engine_ready = 0;
    memset(&x, 0, sizeof x);
    c = ctl_new(&x);
    CHECK(bb_brc_context_json(c, js, sizeof js) == BBF_E_STATE);   /* signed out: no context, nothing advertised */
    x.signed_in = 1;
    snprintf(x.acc, 37, ACC);
    snprintf(x.dev, 37, DEV);
    CHECK(bb_brc_context_json(c, js, sizeof js) == BBF_OK);
    CHECK(strstr(js, "\"surface\":{\"route_id\":\"AGENT-01\"") != NULL);
    CHECK(strstr(js, "\"device\":{\"device_id\":\"" DEV "\"}") != NULL);
    CHECK(strstr(js, "\"op\":\"ui.navigate\",\"op_version\":1,\"state\":\"ready\"") != NULL);
    cat = bb_brc_catalogue(c);
    for (i = 0; i < cat->nops; i++) if (strcmp(cat->ops[i].op, "ui.navigate") && !strcmp(cat->ops[i].state, "ready")) engine_ready++;
    CHECK(cat->nops >= 2 && engine_ready == 0);   /* every engine op stays not-ready in M1 */
    bb_brc_free(c);
}

static int env_ws(envc *x, const char *root, bbf_store_config *cfg, char *dir_user, char *dir_bk, char *dir_tmp) {
    bbf_error e;
    bbf_scope sc;
    char content[37];
    int64_t rev;
    memset(cfg, 0, sizeof *cfg);
    BBF_STRUCT_INIT_HEADER(*cfg, bbf_store_config, 1);
    snprintf(dir_user, 800, "%s/user", root); bbf_mkdirs(dir_user);
    snprintf(dir_bk, 800, "%s/backups", root); bbf_mkdirs(dir_bk);
    snprintf(dir_tmp, 800, "%s/temp", root); bbf_mkdirs(dir_tmp);
    cfg->user_root = dir_user; cfg->backups_root = dir_bk; cfg->temp_root = dir_tmp;
    if (bbf_store_create_workspace(cfg, "Ctl test", x->ws, &e) != BBF_OK) return e.code ? e.code : BBF_E_INTERNAL;
    if (!(x->st = bbf_store_open(cfg, x->ws, &e))) return e.code;
    if (bbf_brand_create(x->st, "Brand", "en", x->brand, &e) != BBF_OK || bbf_scope_for(x->st, x->brand, &sc, &e) != BBF_OK ||
        bbf_content_create(x->st, &sc, "Original", content, &rev, &e) != BBF_OK)
        return e.code ? e.code : BBF_E_INTERNAL;
    return BBF_OK;
}

static void test_lifecycle(void) {
    envc x;
    tport t;
    bb_agent_transport tr;
    bb_agent *m;
    bb_brc *c;
    bb_brc_card cd;
    bb_ag_block b;
    bbf_store_config cfg;
    bbf_error e;
    char root[700], du[800], db[800], dt[800], cat[65], js[4][4096], id[12][37];
    int rc, k;
    treq *q;
    memset(&x, 0, sizeof x);
    memset(&t, 0, sizeof t);
    snprintf(root, sizeof root, "%s/ctl-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
    bbf_mkdirs(root);
    rc = env_ws(&x, root, &cfg, du, db, dt);
    if (rc == BBF_E_NOT_IMPLEMENTED) { printf("SKIP controller storage parts: stub storage in this configuration\n"); return; }
    CHECK(rc == BBF_OK);
    if (rc != BBF_OK) return;
    m = bb_agent_new();
    memset(&tr, 0, sizeof tr);
    tr.ctx = &t; tr.submit = t_submit; tr.cancel = t_cancel; tr.poll = t_poll;
    bb_agent_set_transport(m, &tr);
    c = ctl_new(&x);
    for (k = 0; k < 12; k++) id_n(id[k], k + 1);

    /* signed out: the block is seen, nothing recorded, nothing sent */
    snprintf(x.acc, 37, ACC); snprintf(x.dev, 37, DEV);
    snprintf(cat, sizeof cat, "%s", bb_brc_catalogue(c)->digest);
    CHECK(make_request(js[0], sizeof js[0], id[0], x.ws, x.brand, ACC, DEV, "HOME-01", FUTURE, cat));
    block_of(&b, id[0], js[0]);
    tick(c, m, &x);
    CHECK(bb_brc_take_block(c, &b) == BBF_OK);
    CHECK(bb_brc_card_get(c, id[0], &cd) == BBF_OK && cd.ui == BB_BRC_WAITING && !cd.recorded && t.n == 0);

    /* signed in + workspace: recorded (B0), acknowledged, awaiting confirmation; nothing navigated */
    x.signed_in = 1;
    tick(c, m, &x);                         /* rebind */
    {   /* the input message that produced the block advertised this catalogue (SendMessage.context, §12.4) */
        char cj[8192];
        CHECK(bb_brc_context_json(c, cj, sizeof cj) == BBF_OK);
    }
    CHECK(bb_brc_take_block(c, &b) == BBF_OK);
    tick(c, m, &x);
    CHECK(bb_brc_card_get(c, id[0], &cd) == BBF_OK && cd.ui == BB_BRC_AWAITING && cd.recorded && !cd.ack_reported);
    q = pending(&t, "/ack");
    CHECK(q && strstr(q->body, "\"device_id\":\"" DEV "\"") && !strncmp(q->key, "la.", 3));
    if (q) answer(&t, q, BBF_OK, 200, "acknowledged");
    tick(c, m, &x);
    CHECK(bb_brc_card_get(c, id[0], &cd) == BBF_OK && cd.ack_reported && cd.ui == BB_BRC_AWAITING && x.navigations == 0);

    /* duplicate delivery in the same session: one record, one ack */
    CHECK(bb_brc_take_block(c, &b) == BBF_OK && count(&t, "/ack") == 1);

    /* confirm: router navigation, SUCCEEDED, outcome; reported only after the server's acceptance */
    CHECK(bb_brc_confirm(c, m, id[0], &e) == BBF_OK && x.navigations == 1 && !strcmp(x.last_route, "HOME-01"));
    CHECK(bb_brc_card_get(c, id[0], &cd) == BBF_OK && cd.ui == BB_BRC_SUCCEEDED && !cd.reported && cd.reporting);
    q = pending(&t, "/outcome");
    CHECK(q && strstr(q->body, "\"state\":\"succeeded\"") && strstr(q->body, "\"navigated\":true"));
    CHECK(bb_brc_confirm(c, m, id[0], &e) != BBF_OK && x.navigations == 1);   /* never twice */
    if (q) answer(&t, q, BBF_OK, 200, "succeeded");
    tick(c, m, &x);
    CHECK(bb_brc_card_get(c, id[0], &cd) == BBF_OK && cd.reported && !cd.reporting);

    /* refused: ANL-03 is not available (stub route set; PH04-AB-INT02 IP-3) -> refused (route_not_available), reported, never navigated */
    CHECK(make_request(js[1], sizeof js[1], id[1], x.ws, x.brand, ACC, DEV, "ANL-03", FUTURE, cat));
    block_of(&b, id[1], js[1]);
    CHECK(bb_brc_take_block(c, &b) == BBF_OK);
    CHECK(bb_brc_card_get(c, id[1], &cd) == BBF_OK && cd.ui == BB_BRC_UNAVAILABLE && !strcmp(cd.reason, "route_not_available"));
    tick(c, m, &x);
    q = pending(&t, id[1]);
    CHECK(q && strstr(q->path, "/outcome") && strstr(q->body, "\"state\":\"refused\"") && strstr(q->body, "route_not_available"));
    if (q) answer(&t, q, BBF_OK, 200, "refused");
    tick(c, m, &x);
    CHECK(bb_brc_card_get(c, id[1], &cd) == BBF_OK && cd.reported && x.navigations == 1);

    /* expired on arrival -> timed_out, reported */
    CHECK(make_request(js[2], sizeof js[2], id[2], x.ws, x.brand, ACC, DEV, "HOME-01", PAST, cat));
    block_of(&b, id[2], js[2]);
    CHECK(bb_brc_take_block(c, &b) == BBF_OK);
    CHECK(bb_brc_card_get(c, id[2], &cd) == BBF_OK && cd.ui == BB_BRC_EXPIRED);
    tick(c, m, &x);
    q = pending(&t, id[2]);
    CHECK(q && strstr(q->body, "\"state\":\"timed_out\""));
    /* outcome delivery uncertain (no HTTP answer): the record is read before any resend; it did arrive */
    if (q) answer(&t, q, BBF_E_NETWORK, 0, NULL);
    tick(c, m, &x);
    q = pending(&t, id[2]);
    CHECK(q && q->method == BBF_API_GET && !strstr(q->path, "/outcome"));
    if (q) answer(&t, q, BBF_OK, 200, "timed_out");
    tick(c, m, &x);
    CHECK(bb_brc_card_get(c, id[2], &cd) == BBF_OK && cd.reported);
    if (count(&t, id[2]) != 2) { int z; for (z = 0; z < t.n; z++) if (strstr(t.rq[z].path, id[2])) fprintf(stderr, "  rq %d %s\n", t.rq[z].method, t.rq[z].path); }
    CHECK(count(&t, id[2]) == 2);

    /* expires while waiting for confirmation -> timed_out */
    CHECK(make_request(js[3], sizeof js[3], id[3], x.ws, x.brand, ACC, DEV, "SET-01", "2030-01-01T00:00:00Z", cat));
    block_of(&b, id[3], js[3]);
    CHECK(bb_brc_take_block(c, &b) == BBF_OK);
    CHECK(bb_brc_card_get(c, id[3], &cd) == BBF_OK && cd.ui == BB_BRC_AWAITING);
    x.clock_ms = (int64_t)1900000000000LL + 400000000000LL;   /* past 2030 */
    tick(c, m, &x);
    CHECK(bb_brc_card_get(c, id[3], &cd) == BBF_OK && cd.ui == BB_BRC_EXPIRED);
    CHECK(bb_brc_confirm(c, m, id[3], &e) != BBF_OK && x.navigations == 1);
    x.clock_ms = 0;
    /* its ack + outcome: the outcome goes first (terminal); the server's record did NOT arrive -> resent */
    q = pending(&t, id[3]);
    if (q) answer(&t, q, BBF_E_NETWORK, 0, NULL);
    tick(c, m, &x);
    q = pending(&t, id[3]);
    CHECK(q && q->method == BBF_API_GET);
    if (q) answer(&t, q, BBF_OK, 200, "acknowledged");
    tick(c, m, &x);
    q = pending(&t, id[3]);
    CHECK(q && strstr(q->path, "/outcome"));
    if (q) answer(&t, q, BBF_OK, 200, "timed_out");
    tick(c, m, &x);
    CHECK(bb_brc_card_get(c, id[3], &cd) == BBF_OK && cd.reported);

    /* cancel before dispatch -> cancelled, reported; contradicting server record (409) never overwritten */
    CHECK(make_request(js[0], sizeof js[0], id[4], x.ws, x.brand, ACC, DEV, "SET-01", FUTURE, cat));
    block_of(&b, id[4], js[0]);
    CHECK(bb_brc_take_block(c, &b) == BBF_OK);
    CHECK(bb_brc_cancel(c, m, id[4], &e) == BBF_OK);
    CHECK(bb_brc_card_get(c, id[4], &cd) == BBF_OK && cd.ui == BB_BRC_CANCELLED);
    q = pending(&t, id[4]);
    CHECK(q && strstr(q->body, "\"state\":\"cancelled\""));
    if (q) answer(&t, q, BBF_E_CONFLICT, 409, NULL);
    tick(c, m, &x);
    CHECK(bb_brc_card_get(c, id[4], &cd) == BBF_OK && cd.conflict && !cd.reported && pending(&t, id[4]) == NULL);
    CHECK(bb_brc_confirm(c, m, id[4], &e) != BBF_OK && x.navigations == 1);

    /* tampered digest and another account's action: never recorded, never acknowledged */
    CHECK(make_request(js[1], sizeof js[1], id[5], x.ws, x.brand, ACC, DEV, "HOME-01", FUTURE, cat));
    { char *p = strstr(js[1], "HOME-01"); if (p) memcpy(p, "HOME-02", 7); }   /* route changed after signing */
    block_of(&b, id[5], js[1]);
    bb_brc_take_block(c, &b);
    CHECK(bb_brc_card_get(c, id[5], &cd) == BBF_OK && cd.ui == BB_BRC_REFUSED && !cd.recorded);
    CHECK(make_request(js[1], sizeof js[1], id[6], x.ws, x.brand, ACC2, DEV, "HOME-01", FUTURE, cat));
    block_of(&b, id[6], js[1]);
    bb_brc_take_block(c, &b);
    CHECK(bb_brc_card_get(c, id[6], &cd) == BBF_OK && cd.ui == BB_BRC_REFUSED && !strcmp(cd.reason, "account_mismatch") && !cd.recorded);
    tick(c, m, &x);
    CHECK(count(&t, id[5]) == 0 && count(&t, id[6]) == 0);

    /* a report in flight when the transport goes away (sign-out): uncertain, read back later */
    CHECK(make_request(js[2], sizeof js[2], id[7], x.ws, x.brand, ACC, DEV, "SET-01", FUTURE, cat));
    block_of(&b, id[7], js[2]);
    bb_brc_take_block(c, &b);
    tick(c, m, &x);
    q = pending(&t, id[7]);
    if (q) answer(&t, q, BBF_OK, 200, "acknowledged");
    tick(c, m, &x);
    CHECK(bb_brc_confirm(c, m, id[7], &e) == BBF_OK && x.navigations == 2);
    CHECK(pending(&t, id[7]) && strstr(pending(&t, id[7])->path, "/outcome"));
    bb_agent_set_transport(m, NULL);         /* dropped: the controller learns the outcome is unknown to it */
    x.signed_in = 0;
    tick(c, m, &x);
    CHECK(bb_brc_card_get(c, id[7], &cd) != BBF_OK || cd.ui == BB_BRC_WAITING);   /* signed out: nothing shown as done */

    /* restart reconciliation in a fresh controller: rows owed are re-sent, re-delivery is never re-run, interrupted
     * dispatch becomes effect_unknown */
    bb_brc_free(c);
    {
        bb_br_store ls;
        bb_br_request r;
        bb_br_local_ctx lc;
        bb_br_catalogue cc;
        bb_br_catalogue_in in;
        int ex = 0;
        memset(&in, 0, sizeof in);
        in.navigation_ready = 1;
        bb_br_catalogue_build(&in, &cc);
        bb_br_store_workspace(&ls, x.st);
        CHECK(make_request(js[3], sizeof js[3], id[8], x.ws, x.brand, ACC, DEV, "SET-01", FUTURE, cat));
        CHECK(bb_br_request_parse(js[3], strlen(js[3]), &r, &e) == BBF_OK);
        CHECK(bb_br_ledger_receive(&ls, &r, &ex, &e) == BBF_OK);
        memset(&lc, 0, sizeof lc);
        snprintf(lc.account_id, 37, ACC); snprintf(lc.device_id, 37, DEV);
        snprintf(lc.workspace_id, 37, "%s", x.ws); snprintf(lc.brand_id, 37, "%s", x.brand);
        lc.catalogue = &cc; lc.now_unix_ms = bbf_unix_ms(); lc.route_available = e_route;
        CHECK(bb_br_confirm(&ls, &r, &lc, &e) == BBF_OK);
        CHECK(bb_br_ledger_set(&ls, id[8], BB_BRL_DISPATCHING, "", &e) == BBF_OK);   /* crashed mid-navigation */
        bb_br_request_free(&r);
        CHECK(make_request(js[2], sizeof js[2], id[9], x.ws, x.brand, ACC, DEV, "SET-01", FUTURE, cat));
        CHECK(bb_br_request_parse(js[2], strlen(js[2]), &r, &e) == BBF_OK);
        CHECK(bb_br_ledger_receive(&ls, &r, &ex, &e) == BBF_OK);
        CHECK(bb_br_confirm(&ls, &r, &lc, &e) == BBF_OK);                              /* confirmed, never dispatched */
        bb_br_request_free(&r);
    }
    memset(&t, 0, sizeof t);
    bb_agent_set_transport(m, &tr);
    x.signed_in = 1;
    c = ctl_new(&x);
    tick(c, m, &x);
    CHECK(bb_brc_stats_get(c)->recovered >= 3);
    CHECK(bb_brc_card_get(c, id[8], &cd) == BBF_OK && cd.ui == BB_BRC_EFFECT_UNKNOWN);
    CHECK(bb_brc_card_get(c, id[9], &cd) == BBF_OK && cd.ui == BB_BRC_CANCELLED && !strcmp(cd.reason, "interrupted_before_dispatch"));
    q = pending(&t, id[8]);
    CHECK(q && strstr(q->body, "\"state\":\"effect_unknown\""));
    if (q) answer(&t, q, BBF_OK, 200, "effect_unknown");
    q = pending(&t, id[7]);                  /* the report dropped at sign-out: sent again (same idempotency key) */
    CHECK(q && strstr(q->path, "/outcome") && strstr(q->body, "\"state\":\"succeeded\""));
    if (q) answer(&t, q, BBF_OK, 200, "succeeded");
    tick(c, m, &x);
    CHECK(x.navigations == 2);               /* recovery never re-executes */
    /* re-delivery of an action already done (model reloads the conversation): rendered, never re-gated or re-run */
    block_of(&b, id[0], js[0]);
    CHECK(make_request(js[0], sizeof js[0], id[0], x.ws, x.brand, ACC, DEV, "HOME-01", FUTURE, cat));
    block_of(&b, id[0], js[0]);
    bb_brc_take_block(c, &b);
    CHECK(bb_brc_card_get(c, id[0], &cd) == BBF_OK && cd.ui == BB_BRC_SUCCEEDED && cd.reported && bb_brc_stats_get(c)->duplicates == 1);
    CHECK(count(&t, id[0]) == 0 && x.navigations == 2);

    /* account switch: rows of the first account are never reported under the second */
    snprintf(x.acc, 37, ACC2);
    {
        int before = t.n;
        CHECK(make_request(js[1], sizeof js[1], id[10], x.ws, x.brand, ACC, DEV, "SET-01", FUTURE, cat));
        bb_br_store ls;
        bb_br_request r;
        int ex;
        bb_br_store_workspace(&ls, x.st);
        CHECK(bb_br_request_parse(js[1], strlen(js[1]), &r, &e) == BBF_OK && bb_br_ledger_receive(&ls, &r, &ex, &e) == BBF_OK);
        bb_br_request_free(&r);
        tick(c, m, &x);
        tick(c, m, &x);
        CHECK(t.n == before);                /* nothing for ACC's rows while ACC2 is signed in */
    }
    /* workspace closed: unbound, nothing sent */
    snprintf(x.acc, 37, ACC);
    bbf_store_close(x.st);
    x.st = NULL;
    {
        int before = t.n;
        tick(c, m, &x);
        CHECK(t.n == before && bb_brc_pending(c) == 0);
    }
    bb_brc_free(c);
    bb_agent_free(m);
    (void)cfg;
}

/* PH04-AB-M1-R01 R4 (QA-M1-F05): the advertised catalogue digest survives rebinds of the same account + device and a
 * restart (durable in the workspace), is never inherited by another account, and an unknown advertised identity refuses
 * (catalogue_unverified) instead of skipping the comparison; a stale digest is refused (catalogue_changed); after a new
 * send the next valid action is offered again (recovery). Capability, binding and confirmation rules are unchanged. */
static void test_catalogue_binding(void) {
    envc x;
    tport t;
    bb_agent_transport tr;
    bb_agent *m;
    bb_brc *c;
    bb_brc_card cd;
    bb_ag_block b;
    bbf_store_config cfg;
    bbf_error e;
    char root[700], du[800], db[800], dt[800], cat[65], js[6][4096], id[6][37], cj[8192], k[160];
    const char *stale = "0000000000000000000000000000000000000000000000000000000000000000";
    int rc, i;
    memset(&x, 0, sizeof x);
    memset(&t, 0, sizeof t);
    snprintf(root, sizeof root, "%s/ctl-cat-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
    bbf_mkdirs(root);
    rc = env_ws(&x, root, &cfg, du, db, dt);
    if (rc == BBF_E_NOT_IMPLEMENTED) { printf("SKIP catalogue binding parts: stub storage in this configuration\n"); return; }
    CHECK(rc == BBF_OK);
    if (rc != BBF_OK) return;
    for (i = 0; i < 6; i++) id_n(id[i], 201 + i);
    m = bb_agent_new();
    memset(&tr, 0, sizeof tr);
    tr.ctx = &t; tr.submit = t_submit; tr.cancel = t_cancel; tr.poll = t_poll;
    bb_agent_set_transport(m, &tr);
    x.signed_in = 1;
    snprintf(x.acc, 37, ACC); snprintf(x.dev, 37, DEV);
    c = ctl_new(&x);
    bb_brc_attach(c, m);
    tick(c, m, &x);
    snprintf(cat, sizeof cat, "%s", bb_brc_catalogue(c)->digest);
    /* 1. nothing advertised yet in this binding: refused, never offered */
    CHECK(make_request(js[0], sizeof js[0], id[0], x.ws, x.brand, ACC, DEV, "HOME-01", FUTURE, cat));
    block_of(&b, id[0], js[0]);
    bb_brc_take_block(c, &b);
    CHECK(bb_brc_card_get(c, id[0], &cd) == BBF_OK && cd.ui == BB_BRC_REFUSED && !strcmp(cd.reason, "catalogue_unverified") && cd.recorded);
    /* 2. advertised: the same catalogue is offered; a stale one is refused */
    CHECK(bb_brc_context_json(c, cj, sizeof cj) == BBF_OK);
    snprintf(k, sizeof k, "agent.la.adv/%s/%s", ACC, DEV);
    {
        char *v = bbf_ws_setting_get(x.st, k, NULL);
        CHECK(v && !strcmp(v, cat));      /* durable admitted binding */
        bbf_free(v);
    }
    CHECK(make_request(js[1], sizeof js[1], id[1], x.ws, x.brand, ACC, DEV, "HOME-01", FUTURE, cat));
    block_of(&b, id[1], js[1]);
    bb_brc_take_block(c, &b);
    CHECK(bb_brc_card_get(c, id[1], &cd) == BBF_OK && cd.ui == BB_BRC_AWAITING);
    CHECK(make_request(js[2], sizeof js[2], id[2], x.ws, x.brand, ACC, DEV, "HOME-01", FUTURE, stale));
    block_of(&b, id[2], js[2]);
    bb_brc_take_block(c, &b);
    CHECK(bb_brc_card_get(c, id[2], &cd) == BBF_OK && cd.ui == BB_BRC_REFUSED && !strcmp(cd.reason, "catalogue_changed"));
    /* 3. rebind (sign-out / sign-in of the same account + device): still compared (QA CR-05b) */
    x.signed_in = 0; tick(c, m, &x);
    x.signed_in = 1; tick(c, m, &x);
    CHECK(make_request(js[3], sizeof js[3], id[3], x.ws, x.brand, ACC, DEV, "HOME-01", FUTURE, stale));
    block_of(&b, id[3], js[3]);
    bb_brc_take_block(c, &b);
    CHECK(bb_brc_card_get(c, id[3], &cd) == BBF_OK && cd.ui == BB_BRC_REFUSED && !strcmp(cd.reason, "catalogue_changed"));
    /* 4. restart (new controller, same workspace): restored from the durable value; confirmation still required */
    bb_brc_free(c);
    c = ctl_new(&x);
    bb_brc_attach(c, m);
    tick(c, m, &x);
    bb_brc_take_block(c, &b);
    CHECK(bb_brc_card_get(c, id[3], &cd) == BBF_OK && cd.ui == BB_BRC_REFUSED);   /* recorded state, never re-gated */
    CHECK(make_request(js[4], sizeof js[4], id[4], x.ws, x.brand, ACC, DEV, "SET-01", FUTURE, stale));
    block_of(&b, id[4], js[4]);
    bb_brc_take_block(c, &b);
    CHECK(bb_brc_card_get(c, id[4], &cd) == BBF_OK && cd.ui == BB_BRC_REFUSED && !strcmp(cd.reason, "catalogue_changed"));
    CHECK(make_request(js[4], sizeof js[4], id[5], x.ws, x.brand, ACC, DEV, "SET-01", FUTURE, cat));
    block_of(&b, id[5], js[4]);
    bb_brc_take_block(c, &b);
    CHECK(bb_brc_card_get(c, id[5], &cd) == BBF_OK && cd.ui == BB_BRC_AWAITING && x.navigations == 0);
    /* 5. another account on this device never inherits the first account's advertised identity */
    snprintf(x.acc, 37, ACC2);
    tick(c, m, &x);
    {
        char iid[37];
        id_n(iid, 299);
        CHECK(make_request(js[5], sizeof js[5], iid, x.ws, x.brand, ACC2, DEV, "HOME-01", FUTURE, cat));
        block_of(&b, iid, js[5]);
        bb_brc_take_block(c, &b);
        CHECK(bb_brc_card_get(c, iid, &cd) == BBF_OK && cd.ui == BB_BRC_REFUSED && !strcmp(cd.reason, "catalogue_unverified"));
        /* recovery: once this account sends (advertises), its next action is offered */
        CHECK(bb_brc_context_json(c, cj, sizeof cj) == BBF_OK);
        id_n(iid, 298);
        CHECK(make_request(js[5], sizeof js[5], iid, x.ws, x.brand, ACC2, DEV, "HOME-01", FUTURE, cat));
        block_of(&b, iid, js[5]);
        bb_brc_take_block(c, &b);
        CHECK(bb_brc_card_get(c, iid, &cd) == BBF_OK && cd.ui == BB_BRC_AWAITING);
    }
    CHECK(x.navigations == 0);
    bb_brc_free(c);
    bb_agent_free(m);
    bbf_store_close(x.st);
    (void)e;
    (void)cfg;
}

#if BB_CTL_LIFETIME
/* PH04-AB-M1-R01 (QA-M1-F02): controller / model lifetime in every teardown order. Built as its own test
 * (test_bridge_lifetime.c includes this file with BB_CTL_LIFETIME=1) so test_bridge_ctl and the QA probes that include
 * it (qa_ctl_teardown_asis / _defer) keep their own behaviour. Run under freed-memory poisoning
 * (MALLOC_PERTURB_ on Linux, page heap / debug CRT on Windows) by CI; a callback into a freed controller crashes there.
 *  A controller freed while its ack is in flight: the request stays owned by the model (not cancelled), its response
 *    is drained without a callback, the row stays unacknowledged and a recreated controller acknowledges it again
 *    with the same idempotency key;
 *  B model freed while an outcome is in flight: the controller is told (outcome unknown) and forgets the model; the
 *    controller is freed afterwards safely; a new model + controller re-send the owed outcome (same key);
 *  C the controller moves to another model while a request is in flight on the first: that request ends for it as
 *    "outcome unknown" and is read back on the new model before any resend; freeing the old model afterwards never
 *    reaches the controller. */
static void test_teardown(void) {
    envc x;
    tport t, t2;
    bb_agent_transport tr, tr2;
    bb_agent *m, *m2;
    bb_brc *c;
    bb_brc_card cd;
    bb_ag_block b;
    bbf_store_config cfg;
    bbf_error e;
    bb_br_store ls;
    bb_br_record rec;
    char root[700], du[800], db[800], dt[800], cat[65], js[2][4096], id[2][37], key[120];
    int rc, n0, cancels0;
    treq *q;
    memset(&x, 0, sizeof x);
    memset(&t, 0, sizeof t);
    memset(&t2, 0, sizeof t2);
    snprintf(root, sizeof root, "%s/ctl-td-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
    bbf_mkdirs(root);
    rc = env_ws(&x, root, &cfg, du, db, dt);
    if (rc == BBF_E_NOT_IMPLEMENTED) { printf("SKIP controller teardown parts: stub storage in this configuration\n"); return; }
    CHECK(rc == BBF_OK);
    if (rc != BBF_OK) return;
    bb_br_store_workspace(&ls, x.st);
    x.signed_in = 1;
    snprintf(x.acc, 37, ACC); snprintf(x.dev, 37, DEV);
    id_n(id[0], 101); id_n(id[1], 102);
    memset(&tr, 0, sizeof tr);
    tr.ctx = &t; tr.submit = t_submit; tr.cancel = t_cancel; tr.poll = t_poll;
    tr2 = tr; tr2.ctx = &t2;
    m = bb_agent_new();
    bb_agent_set_transport(m, &tr);

    /* A: controller freed first, ack in flight */
    c = ctl_new(&x);
    bb_brc_attach(c, m);
    tick(c, m, &x);
    {   /* advertised with the input message (persisted for this account + device in the workspace) */
        char cj[8192];
        CHECK(bb_brc_context_json(c, cj, sizeof cj) == BBF_OK);
    }
    snprintf(cat, sizeof cat, "%s", bb_brc_catalogue(c)->digest);
    CHECK(make_request(js[0], sizeof js[0], id[0], x.ws, x.brand, ACC, DEV, "HOME-01", FUTURE, cat));
    block_of(&b, id[0], js[0]);
    tick(c, m, &x);
    bb_brc_take_block(c, &b);
    tick(c, m, &x);
    q = pending(&t, id[0]);
    CHECK(q && strstr(q->path, "/ack"));
    snprintf(key, sizeof key, "%s", q ? q->key : "");
    n0 = bb_agent_inflight(m);
    cancels0 = g_cancels;
    bb_brc_free(c);
    c = NULL;
    CHECK(bb_agent_inflight(m) == n0 && g_cancels == cancels0);   /* still owned by the model, never cancelled */
    if (q) answer(&t, q, BBF_OK, 200, "acknowledged");
    x.mono += 100.0;
    bb_agent_tick(m, x.mono);                                       /* drained and freed by the model; no callback */
    CHECK(bb_agent_inflight(m) == n0 - 1);
    CHECK(bb_br_ledger_get(&ls, id[0], &rec) == BBF_OK && rec.state == BB_BRL_RECEIVED && !rec.ack_reported);
    c = ctl_new(&x);                                                /* recreated: the owed ack is sent again */
    bb_brc_attach(c, m);
    tick(c, m, &x);
    q = pending(&t, id[0]);
    CHECK(q && strstr(q->path, "/ack") && !strcmp(q->key, key));
    if (q) answer(&t, q, BBF_OK, 200, "acknowledged");
    tick(c, m, &x);
    CHECK(bb_br_ledger_get(&ls, id[0], &rec) == BBF_OK && rec.ack_reported);

    /* B: model freed first, outcome in flight */
    bb_brc_take_block(c, &b);
    CHECK(bb_brc_confirm(c, m, id[0], &e) == BBF_OK && x.navigations == 1);
    q = pending(&t, id[0]);
    CHECK(q && strstr(q->path, "/outcome"));
    snprintf(key, sizeof key, "%s", q ? q->key : "");
    bb_agent_free(m);                                               /* callback (outcome unknown), then model_gone */
    m = NULL;
    CHECK(bb_brc_card_get(c, id[0], &cd) == BBF_OK && cd.ui == BB_BRC_SUCCEEDED && !cd.reported && cd.reporting);
    bb_brc_free(c);                                                 /* must not touch the freed model */
    c = NULL;
    memset(&t, 0, sizeof t);
    m = bb_agent_new();
    bb_agent_set_transport(m, &tr);
    c = ctl_new(&x);
    bb_brc_attach(c, m);
    tick(c, m, &x);
    q = pending(&t, id[0]);
    CHECK(q && strstr(q->path, "/outcome") && !strcmp(q->key, key)); /* same idempotency key: one effect server-side */
    if (q) answer(&t, q, BBF_OK, 200, "succeeded");
    tick(c, m, &x);
    CHECK(bb_br_ledger_get(&ls, id[0], &rec) == BBF_OK && rec.reported && x.navigations == 1);

    /* C: the controller moves to another model while a request is in flight on the first */
    CHECK(make_request(js[1], sizeof js[1], id[1], x.ws, x.brand, ACC, DEV, "SET-01", FUTURE, cat));
    block_of(&b, id[1], js[1]);
    bb_brc_take_block(c, &b);
    tick(c, m, &x);
    q = pending(&t, id[1]);
    if (q) answer(&t, q, BBF_OK, 200, "acknowledged");
    tick(c, m, &x);
    CHECK(bb_brc_confirm(c, m, id[1], &e) == BBF_OK && x.navigations == 2);
    CHECK(pending(&t, id[1]) && strstr(pending(&t, id[1])->path, "/outcome"));
    m2 = bb_agent_new();
    bb_agent_set_transport(m2, &tr2);
    tick(c, m2, &x);                                                /* switch: m's request -> outcome unknown */
    tick(c, m2, &x);
    q = pending(&t2, id[1]);
    CHECK(q && q->method == BBF_API_GET && !strstr(q->path, "/outcome"));   /* read back before any resend */
    if (q) answer(&t2, q, BBF_OK, 200, "succeeded");              /* it did arrive */
    tick(c, m2, &x);
    CHECK(bb_br_ledger_get(&ls, id[1], &rec) == BBF_OK && rec.reported);
    q = pending(&t, id[1]);
    if (q) answer(&t, q, BBF_OK, 200, "succeeded");               /* late answer on the old model: no callback */
    x.mono += 100.0;
    bb_agent_tick(m, x.mono);
    bb_agent_free(m);                                               /* the controller is no longer its owner */
    bb_brc_free(c);
    bb_agent_free(m2);
    CHECK(x.navigations == 2);
    bbf_store_close(x.st);
    (void)cfg;
}
#endif

int main(void) {
    bbf_error e;
    bbf_platform_init(&e);
    bbf_mkdirs(BB_TEST_WORK_DIR);
#if BB_CTL_LIFETIME
    (void)test_context;
    (void)test_lifecycle;
    (void)test_catalogue_binding;
    test_teardown();
    printf("test_bridge_lifetime: %d checks, %d failed\n", checks, fails);
#else
    test_context();
    test_lifecycle();
    test_catalogue_binding();
    printf("test_bridge_ctl: %d checks, %d failed\n", checks, fails);
#endif
    return fails ? 1 : 0;
}
