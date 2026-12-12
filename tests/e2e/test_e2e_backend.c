/* PH03-INT01 desktop-to-backend E2E (owner: A-CORE). The REAL composition (bbf_app_init in compose mode, the 1.4.0 UI
 * context operations OD-6/OD-8, bbf_api over the platform backend, the real SQLite storage with the published OD-1
 * sync API) against the REAL backend (server/: FastAPI, PostgreSQL with RLS, Redis, Celery worker, outbox relay, S3).
 * Nothing is mocked: the only side channel is tests/e2e/harness.py (an operator invitation, the user's verification
 * mail, a second device through the public API, server-side session revocation and change-log retention).
 *
 * Runs only when BB_E2E_ORIGIN and BB_E2E_HARNESS are set (the phase03-e2e workflow); otherwise prints e2e=skipped.
 * Markers (CI gates on them): e2e_backend=checked steps=<n> failures=<n>.
 * Covered: offline startup + local-only work; sign-in failure offline; register + verify + sign in; workspace/brand
 * creation through the context ops; explicit link; durable outbox + exact ACK (local synced_rev/sha256 == server head);
 * brand isolation in push scopes; second-device change pulled; conflict kept (local data untouched) and resolved; an
 * uncertain (cancelled-in-flight) op stays `unknown` until /sync/reconcile, never obsolete; snapshot recovery on 409
 * snapshot_required; scope stream live -> sync.changed applied; RevisionRef-bound approvals go stale on a pulled
 * revision; verified account-export download; truthful Job Center states (done/cancelled with result); session
 * revocation -> stream.reset/401 -> EXPIRED; account switching: grant released, another account's workspace never
 * syncs, isolation on the server. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_app.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_net.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_settings.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_ui.h"
#include "bbf_app_online.h"
#include "../../src/ui/agent/bb_agent_host.h"
#include "../../src/ui/agent/bb_bridge_ctl.h"
#include "bb_ui_core.h"
#include "../contract/bbf_check.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#define popen _popen
#define pclose _pclose
#endif

static const char *g_harness;
static int g_steps;
#define STEP(name) do { g_steps++; printf("-- step %d: %s\n", g_steps, name); fflush(stdout); } while (0)

/* runs the harness; returns its single output line (static buffer) */
static const char *H(const char *fmt, ...) BBF_PRINTF(1, 2);
static const char *H(const char *fmt, ...) {
    static char out[4096];
    char cmd[2048], args[1500];
    va_list ap;
    FILE *p;
    size_t n;
    va_start(ap, fmt);
    vsnprintf(args, sizeof args, fmt, ap);
    va_end(ap);
#if defined(_WIN32)
    /* cmd.exe /c strips the first and last quote of a line that starts with one: wrap the whole line (PH03-INT02 R5) */
    snprintf(cmd, sizeof cmd, "\"%s %s\"", g_harness, args);
#else
    snprintf(cmd, sizeof cmd, "%s %s", g_harness, args);
#endif
    out[0] = 0;
    p = popen(cmd, "r");
    if (!p) return out;
    n = fread(out, 1, sizeof out - 1, p);
    out[n] = 0;
    while (n && (out[n - 1] == '\n' || out[n - 1] == '\r')) out[--n] = 0;
    if (pclose(p) != 0) printf("  harness failed: %s -> %s\n", args, out);
    return out;
}

static int has(const char *hay, const char *needle) { return hay && needle && strstr(hay, needle) != NULL; }
static void jstr(const char *json, const char *key, char *out, size_t cap) {   /* "key":"value" */
    char pat[64];
    const char *p, *q;
    out[0] = 0;
    snprintf(pat, sizeof pat, "\"%s\":\"", key);
    if (!json || !(p = strstr(json, pat))) return;
    p += strlen(pat);
    q = strchr(p, '"');
    if (q && (size_t)(q - p) < cap) { memcpy(out, p, (size_t)(q - p)); out[q - p] = 0; }
}
static long long jnum(const char *json, const char *key) {
    char pat[64];
    const char *p;
    snprintf(pat, sizeof pat, "\"%s\":", key);
    if (!json || !(p = strstr(json, pat))) return -1;
    return atoll(p + strlen(pat));
}

static bbf_app *g_app;
static bb_online *g_on;
static const bbf_ui_context *g_ctx;

static int wait_state(int want, int ms) {
    double until = bbf_now() + ms / 1000.0;
    while (bbf_now() < until) {
        int s = g_ctx->account_ops->state(g_ctx->account_ops->user);
        if (s == want) return 1;
        if (s == BBF_ACCT_ERROR && want != BBF_ACCT_ERROR) return 0;
        bbf_sleep_ms(20);
    }
    return 0;
}
static int idle(int ms) { return bb_online_wait_idle(g_on, ms); }
static char *sync_json(void) { return g_ctx->account_ops->sync_json(g_ctx->account_ops->user, NULL); }
static long long outbox_count(bbf_store *s, const char *state) {
    char *st = bbf_sync_state_json(s, NULL), pat[40];
    const char *p;
    long long v = 0;
    snprintf(pat, sizeof pat, "\"%s\":", state);
    if (st && (p = strstr(st, "\"outbox\":{")) && (p = strstr(p, pat))) v = atoll(p + strlen(pat));
    bbf_free(st);
    return v;
}
static void local_head(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, long long *rev, char sha[65], long long *srev,
                       char ssha[65]) {
    char *j = bbf_entity_get_json(s, sc, kind, id, NULL);
    const char *loc = j ? strstr(j, "\"local\":") : NULL;
    *rev = jnum(j, "rev");
    jstr(j, "sha256", sha, 65);
    *srev = loc ? jnum(loc, "synced_rev") : -1;
    jstr(loc, "synced_sha256", ssha, 65);
    bbf_free(j);
}
static bbf_app *start_app(const char *root, const char *origin) {
    bbf_app_config cfg;
    bbf_settings *st;
    bbf_error e;
    char user[1100];
    /* the user's configured server (setting api.origin); written before startup like a saved preference */
    snprintf(user, sizeof user, "%s/user", root);
    bbf_mkdirs(user);
    st = bbf_settings_open(user, &e);
    if (st) { bbf_settings_set(st, "api.origin", origin, &e); bbf_settings_close(st); }
    BBF_STRUCT_INIT_HEADER(cfg, bbf_app_config, 1);
    cfg.data_root = root;
    cfg.headless = 1;
    cfg.locale = -1;
    return bbf_app_init(&cfg, &e);
}

/* PH04-AB-M1 R4: one Agent request through the composition's published host; returns the owned body of its DONE event
 * (copied before the next poll, which releases the lent one) and the status/http code; NULL on timeout */
static char *agent_get(const bb_agent_host *h, const char *path, int *status, int *http, uint64_t *rid) {
    bbf_api_request rq;
    bbf_api_event ev[8];
    bbf_error e;
    uint64_t id = 0;
    double until = bbf_now() + 20;
    char *out = NULL;
    *status = BBF_E_INTERNAL; *http = 0;
    memset(&rq, 0, sizeof rq);
    BBF_STRUCT_INIT_HEADER(rq, bbf_api_request, BBF_API_CLIENT_ABI);
    rq.method = BBF_API_GET; rq.mode = BBF_API_MODE_JSON; rq.auth = BBF_API_AUTH_BEARER;
    rq.path = path; rq.max_bytes = 1u << 20;
    if (h->transport->submit(h->transport->ctx, &rq, &id, &e) != BBF_OK) { *status = e.code; return NULL; }
    if (rid) *rid = id;
    while (!out && bbf_now() < until) {
        int n, i;
        h->pump(h->user);
        for (i = 0; i < 8; i++) BBF_STRUCT_INIT_HEADER(ev[i], bbf_api_event, BBF_API_CLIENT_ABI);
        n = h->transport->poll(h->transport->ctx, ev, 8);
        for (i = 0; i < n; i++) {
            if (ev[i].request_id != id || ev[i].kind != BBF_API_EV_DONE) continue;
            *status = ev[i].response.status;
            *http = ev[i].response.http_status;
            out = (char *)malloc(ev[i].response.body_len + 1);
            if (out) { memcpy(out, ev[i].response.body ? ev[i].response.body : "", ev[i].response.body_len); out[ev[i].response.body_len] = 0; }
        }
        if (!out) bbf_sleep_ms(10);
    }
    return out;
}

/* ---------------------------------------------------------------- PH04-AB-M1 R7: operational local actions
 * The Agent model (bb_agent) and the bridge controller (bb_brc) exactly as the shell runs them, over the composition's
 * published host (the authorised bbf_api client), the open workspace's real store and the real router; the backend runs
 * the deterministic MockProvider (no paid provider). One main-thread "frame" = host pump + model tick + controller
 * tick, as bb_shell_agent_tick does every frame whatever route is shown. */
typedef struct r7 {
    const bb_agent_host *h;
    bb_agent *m;
    bb_brc *c;
    bb_router router;
    char ws[37], brand[37];
    int navigations;
} r7;
static r7 g_r7;
static int r7_identity(void *u, char a[37], char d[37]) { r7 *x = (r7 *)u; return x->h && x->h->identity(x->h->user, a, d); }
static struct bbf_store *r7_store(void *u, char ws[37], char brand[37]) {
    r7 *x = (r7 *)u;
    if (!g_ctx || !g_ctx->workspace) { ws[0] = brand[0] = 0; return NULL; }
    snprintf(ws, 37, "%s", g_ctx->scope.workspace_id);
    snprintf(brand, 37, "%s", g_ctx->scope.brand_id);
    (void)x;
    return g_ctx->workspace;
}
static int r7_route(void *u, const char *route) {
    r7 *x = (r7 *)u;
    int i = bb_router_find_id(route);
    if (!(i >= 0 && i < BB_SCREEN_COUNT && x->router.state[i] == BBF_ROUTE_AVAILABLE)) return 0;
    return bb_router_route_needs_param(i) ? 2 : 1;   /* as the product (bb_shell_agent.c), PH04-AB-INT02 IP-4 */
}
static int r7_nav(void *u, const char *route, bbf_error *err) {
    r7 *x = (r7 *)u;
    int rc = bb_router_navigate_id(&x->router, route, NULL, 0, err);
    if (rc == BBF_OK && strcmp(bb_router_id(bb_router_current(&x->router)->index), route) != 0) rc = BBF_E_STATE;
    if (rc == BBF_OK) x->navigations++;
    return rc;
}
static const char *r7_surface(void *u) { r7 *x = (r7 *)u; return bb_router_id(bb_router_current(&x->router)->index); }
static bb_brc *r7_ctl(r7 *x) {
    bb_brc_env env;
    memset(&env, 0, sizeof env);
    env.user = x;
    env.identity = r7_identity;
    env.store = r7_store;
    env.route_available = r7_route;
    env.navigate = r7_nav;
    env.surface = r7_surface;
    return bb_brc_new(&env);
}
static void r7_frame(r7 *x, int with_controller) {
    if (x->h && x->h->pump) x->h->pump(x->h->user);
    bb_agent_tick(x->m, bbf_now());
    if (with_controller && x->c) bb_brc_tick(x->c, x->m);
}
/* the server record of an action, read through the same transport (a raw request of the model) */
typedef struct r7_read { int done, http; char state[40], body[2048]; } r7_read;
static void r7_read_cb(void *u, uint64_t tag, const bbf_api_response *rs) {
    r7_read *rd = (r7_read *)u;
    (void)tag;
    rd->done = 1;
    rd->http = rs ? rs->http_status : 0;
    snprintf(rd->body, sizeof rd->body, "%.*s", rs && rs->body ? (int)rs->body_len : 0, rs && rs->body ? rs->body : "");
    {
        const char *p = strstr(rd->body, "\"state\":\"");   /* the record's own state is its first "state" member */
        const char *q = strstr(rd->body, "\"state\": \"");
        if (q && (!p || q < p)) p = q + 1;
        if (p) { p = strchr(p + 7, '"') + 1; snprintf(rd->state, sizeof rd->state, "%.*s", (int)(strchr(p, '"') - p), p); }
    }
}
static int r7_server(r7 *x, const char *id, char state[40], char *body, size_t cap) {
    r7_read rd;
    char path[128];
    double until = bbf_now() + 20;
    memset(&rd, 0, sizeof rd);
    snprintf(path, sizeof path, "/agent/local-actions/%s", id);
    if (bb_agent_raw(x->m, BBF_API_GET, path, NULL, NULL, r7_read_cb, &rd, 0) != BBF_OK) return 0;
    while (!rd.done && bbf_now() < until) { r7_frame(x, 0); bbf_sleep_ms(10); }
    snprintf(state, 40, "%s", rd.state);
    if (body) snprintf(body, cap, "%s", rd.body);
    return rd.done && rd.http == 200;
}
/* sends one user message and waits for the run's local_action block; returns its action id ("" none) */
static int r7_request(r7 *x, const char *route, char id[37], int with_controller) {
    char text[200];
    double until;
    int known[64], nk = 0, i, j;
    char seen[64][37];
    for (i = 0; i < bb_agent_msg_count(x->m); i++) {
        const bb_ag_message *msg = bb_agent_msg(x->m, i);
        for (j = 0; j < msg->nblocks && nk < 64; j++)
            if (msg->blocks[j].kind == BB_AGK_LOCAL_ACTION) snprintf(seen[nk++], 37, "%s", msg->blocks[j].la_action_id);
    }
    (void)known;
    id[0] = 0;
    snprintf(text, sizeof text, "#mock:tool=ui.navigate {\"route_id\": \"%s\", \"params\": {}}", route);
    until = bbf_now() + 30;
    while (bb_agent_busy(x->m) && bbf_now() < until) { r7_frame(x, with_controller); bbf_sleep_ms(20); }
    if (bb_agent_send(x->m, text, NULL) != BBF_OK) return 0;
    until = bbf_now() + 90;
    while (!id[0] && bbf_now() < until) {
        r7_frame(x, with_controller);
        for (i = 0; i < bb_agent_msg_count(x->m) && !id[0]; i++) {
            const bb_ag_message *msg = bb_agent_msg(x->m, i);
            for (j = 0; j < msg->nblocks; j++) {
                const bb_ag_block *b = &msg->blocks[j];
                int k, old = 0;
                if (b->kind != BB_AGK_LOCAL_ACTION || b->state != BB_AGB_COMPLETE) continue;
                for (k = 0; k < nk; k++) if (!strcmp(seen[k], b->la_action_id)) old = 1;
                if (!old) { snprintf(id, 37, "%s", b->la_action_id); break; }
            }
        }
        if (!id[0]) bbf_sleep_ms(20);
    }
    return id[0] != 0;
}
/* frames until the card satisfies the predicate (ui state and, when want_reported, accepted by the server) */
static int r7_until(r7 *x, const char *id, int ui, int want_ack, int want_reported, double secs, bb_brc_card *cd) {
    double until = bbf_now() + secs;
    while (bbf_now() < until) {
        r7_frame(x, 1);
        if (bb_brc_card_get(x->c, id, cd) == BBF_OK && (int)cd->ui == ui && (!want_ack || cd->ack_reported) &&
            (!want_reported || cd->reported))
            return 1;
        bbf_sleep_ms(20);
    }
    return 0;
}


/* a raw POST of the model (same transport); returns the HTTP status and copies the body */
static int r7_post(r7 *x, const char *path, const char *body, char *out, size_t cap) {
    r7_read rd;
    char key[64];
    uint64_t t;
    double until = bbf_now() + 20;
    memset(&rd, 0, sizeof rd);
    bbf_random_bytes(&t, sizeof t);
    snprintf(key, sizeof key, "e2e-r6-%llx", (unsigned long long)t);
    if (bb_agent_raw(x->m, BBF_API_POST, path, body, key, r7_read_cb, &rd, 0) != BBF_OK) return 0;
    while (!rd.done && bbf_now() < until) { r7_frame(x, 1); bbf_sleep_ms(10); }
    if (out) snprintf(out, cap, "%s", rd.body);
    return rd.http;
}
/* opens a proposal in the model (as OV-04 does), approves it quoting the exact digest shown, waits for the outcome */
/* PH04-AB-M1-R01 R2 (QA-M1-F01): the first explicit sync after a server-side change (approval / revert). The live scope
 * stream may already have started a round for the same revision (sync.changed -> stream_pull_due -> bb_online_sync_now
 * in bb_online_tick); an explicit sync_now then answers BBF_E_BUSY "a sync round is already running" (documented
 * behaviour, unchanged). The step stays strict: an explicit round must be accepted and reach idle, and the item must
 * then hold the revision. BUSY is accepted for the first call ONLY while a round is verifiably running (state
 * "syncing"); that round is waited for and the explicit round is requested again. Every attempt is printed (R6-DIAG)
 * so the Windows evidence names the concrete cause of a failure (refused while running / round never idle). */
static int r6_sync(const char *label) {
    bbf_error e;
    char *sj = sync_json(), *stj = bb_online_stream_json(g_on, NULL);
    int rc, running, ok, waited = 0;
    double t0 = bbf_now();
    running = sj && strstr(sj, "\"state\":\"syncing\"") != NULL;
    printf("  R6-DIAG %s before: running=%d sync=%s stream=%s\n", label, running, sj ? sj : "null", stj ? stj : "null");
    bbf_free(sj);
    bbf_free(stj);
    memset(&e, 0, sizeof e);
    rc = bb_online_sync_now(g_on, &e);
    printf("  R6-DIAG %s sync_now#1 rc=%s (%s)\n", label, bbf_status_name(rc), e.message);
    if (rc == BBF_E_BUSY) {
        sj = sync_json();
        running = sj && strstr(sj, "\"state\":\"syncing\"") != NULL;
        bbf_free(sj);
        if (!running) { printf("  R6-DIAG %s BUSY without a running round\n", label); return 0; }
        waited = idle(60000);   /* the stream-triggered round for the same revision */
        printf("  R6-DIAG %s cause=stream_round_running waited_idle=%d after %.2fs\n", label, waited, bbf_now() - t0);
        if (!waited) return 0;
        memset(&e, 0, sizeof e);
        rc = bb_online_sync_now(g_on, &e);
        printf("  R6-DIAG %s sync_now#2 rc=%s (%s)\n", label, bbf_status_name(rc), e.message);
    }
    ok = rc == BBF_OK && idle(60000);
    sj = sync_json();
    stj = bb_online_stream_json(g_on, NULL);
    printf("  R6-DIAG %s result ok=%d after %.2fs sync=%s stream=%s\n", label, ok, bbf_now() - t0, sj ? sj : "null", stj ? stj : "null");
    bbf_free(sj);
    bbf_free(stj);
    return ok;
}
static int r7_approve(r7 *x, const char *pid, const char *digest) {
    double until = bbf_now() + 30;
    const bb_ag_proposal *p = NULL;
    if (bb_agent_proposal_open(x->m, pid, digest) != BBF_OK) return 0;
    while (bbf_now() < until && (!(p = bb_agent_proposal(x->m)) || bb_agent_proposal_loading(x->m))) { r7_frame(x, 1); bbf_sleep_ms(10); }
    if (!p || !p->digest_ok || p->state != BB_AGP_PENDING) return 0;   /* the locally recomputed digest must match */
    if (bb_agent_proposal_decide(x->m, 1) != BBF_OK) return 0;
    until = bbf_now() + 30;
    while (bbf_now() < until) {
        r7_frame(x, 1);
        p = bb_agent_proposal(x->m);
        if (p && !bb_agent_proposal_loading(x->m) && p->state != BB_AGP_PENDING) break;
        bbf_sleep_ms(10);
    }
    p = bb_agent_proposal(x->m);
    return p && p->state == BB_AGP_APPLIED;
}
static void r7_json_str(const char *json, const char *key, char *out, size_t cap) {
    char pat[64];
    const char *p;
    out[0] = 0;
    snprintf(pat, sizeof pat, "\"%s\":", key);
    p = json ? strstr(json, pat) : NULL;
    if (!p) return;
    p = strchr(p + strlen(pat), '"');
    if (!p) return;
    p++;
    snprintf(out, cap, "%.*s", (int)(strchr(p, '"') ? strchr(p, '"') - p : 0), p);
}

static volatile int g_wakes;
static void count_wake(void *u) { (void)u; g_wakes++; }

int main(void) {
    const char *origin = getenv("BB_E2E_ORIGIN");
    char root[1024], ws1[37], ws2[37], b1[37], b2[37], c1[37], c2[37], c3[37], op[37], email_a[96], email_b[96], acct_a[37], ten[37];
    char sha[65], ssha[65], *j;
    long long rev, srev;
    bbf_error e;
    bbf_scope sc1, sc2;
    bbf_rev_ref rr;
    uint64_t tag;
    g_harness = getenv("BB_E2E_HARNESS");
    if (!origin || !*origin || !g_harness || !*g_harness) {
        printf("e2e=skipped (BB_E2E_ORIGIN / BB_E2E_HARNESS not set: runs in the phase03-e2e workflow)\n");
        return 0;
    }
    bbf_platform_init(&e);
    bbf_random_bytes(&tag, sizeof tag);
    snprintf(email_a, sizeof email_a, "e2e-a-%llx@example.test", (unsigned long long)tag);
    snprintf(email_b, sizeof email_b, "e2e-b-%llx@example.test", (unsigned long long)tag);
    snprintf(root, sizeof root, "%s/bb-e2e-%llx", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (unsigned long long)tag);

    /* ---------------------------------------------------------------- offline startup, local-only work */
    STEP("offline startup: compose mode, no network, signed out, local workspace usable");
    g_app = start_app(root, "http://127.0.0.1:9");   /* nothing listens there: an unreachable server */
    CHECK(g_app != NULL);
    if (!g_app) return CHECK_DONE("test_e2e_backend");
    g_ctx = bbf_app__context(g_app);
    g_on = bbf_app__online(g_app);
    CHECK(g_ctx && BBF_STRUCT_HAS(g_ctx, bbf_ui_context, recovery_ops) && g_ctx->workspace_ops && g_ctx->account_ops && g_ctx->recovery_ops);
    CHECK(strstr(bbf_app_startup_report(g_app), "network access: none") != NULL);
    CHECK(bbf_net_authorized() == 0);                        /* no grant exists after startup */
    CHECK(g_ctx->account_ops->state(g_ctx->account_ops->user) == BBF_ACCT_SIGNED_OUT);
    CHECK(g_ctx->workspace_ops->create(g_ctx->workspace_ops->user, "Local only", ws2, &e) == BBF_OK);
    CHECK(g_ctx->workspace_ops->open(g_ctx->workspace_ops->user, ws2, NULL, &e) == BBF_OK);
    sc2 = g_ctx->scope;
    BBF_STRUCT_INIT_HEADER(rr, bbf_rev_ref, 1);
    CHECK(bbf_entity_create(g_ctx->workspace, &sc2, "content_item", NULL, "{\"title\":\"offline note\",\"stage\":\"draft\"}", c3, &rr, op, &e) == BBF_OK);
    CHECK(op[0] == 0);                                       /* local-only: no outbox op */
    j = sync_json();
    CHECK(has(j, "\"mode\":\"local\"") && has(j, "\"state\":\"local_only\""));
    bbf_free(j);
    CHECK(bbf_net_authorized() == 0);
    STEP("sign-in while the server is unreachable: ERROR offline, local work unaffected, grant released");
    CHECK(g_ctx->account_ops->sign_in(g_ctx->account_ops->user, "nobody@example.test", "x-password-x", &e) == BBF_OK);
    CHECK(wait_state(BBF_ACCT_ERROR, 15000));
    CHECK(!strcmp(bb_online_last_error(g_on), "offline"));
    CHECK(bbf_entity_get_json(g_ctx->workspace, &sc2, "content_item", c3, NULL) != NULL);
    CHECK(g_ctx->account_ops->sign_out(g_ctx->account_ops->user, 1, &e) == BBF_OK);
    CHECK(bbf_net_authorized() == 0);
    bbf_app_shutdown(g_app);

    if (getenv("BB_E2E_UNTRUSTED_ORIGIN") && *getenv("BB_E2E_UNTRUSTED_ORIGIN")) {
        /* phase04-win-agent-e2e negative control: a server whose certificate this machine does not trust is refused by
         * the real composition (WinHTTP chain validation); the sign-in never succeeds and nothing is authorised */
        char root2[1100];
        bbf_app *bad;
        STEP("negative control: a server with an untrusted certificate is refused (no sign-in, no grant)");
        snprintf(root2, sizeof root2, "%s-untrusted", root);
        bad = start_app(root2, getenv("BB_E2E_UNTRUSTED_ORIGIN"));
        CHECK(bad != NULL);
        if (bad) {
            const bbf_ui_context *bc = bbf_app__context(bad);
            int s2 = 0;
            double until = bbf_now() + 30;
            CHECK(bc->account_ops->sign_in(bc->account_ops->user, "nobody@example.test", "correct horse battery staple", &e) == BBF_OK ||
                  e.code != BBF_OK);
            while (bbf_now() < until) {
                bb_online_pump(bbf_app__online(bad));
                s2 = bc->account_ops->state(bc->account_ops->user);
                if (s2 == BBF_ACCT_ERROR || s2 == BBF_ACCT_SIGNED_OUT) break;
                bbf_sleep_ms(50);
            }
            printf("  untrusted server: state %d, last error '%s'\n", s2, bb_online_last_error(bbf_app__online(bad)));
            CHECK(s2 == BBF_ACCT_ERROR);   /* refused at the TLS layer: never signed in */
            bbf_app_shutdown(bad);
        }
        bbf_rmtree(root2);
    }
    /* ---------------------------------------------------------------- register, verify, sign in (AUTH-01/02) */
    g_app = start_app(root, origin);
    CHECK(g_app != NULL);
    if (!g_app) return CHECK_DONE("test_e2e_backend");
    g_ctx = bbf_app__context(g_app);
    g_on = bbf_app__online(g_app);
    STEP("register two accounts through the account ops (operator invitations, verification mail)");
    {
        char inv[200];
        snprintf(inv, sizeof inv, "%s", H("invite %s", email_a));
        CHECK(g_ctx->account_ops->register_account(g_ctx->account_ops->user, email_a, "correct horse battery staple", inv, &e) == BBF_OK);
        CHECK(idle(20000) && bb_online_last_error(g_on)[0] == 0);
        CHECK(!strcmp(H("verify %s", email_a), "verified"));
        snprintf(inv, sizeof inv, "%s", H("invite %s", email_b));
        CHECK(g_ctx->account_ops->register_account(g_ctx->account_ops->user, email_b, "correct horse battery staple", inv, &e) == BBF_OK);
        CHECK(idle(20000) && bb_online_last_error(g_on)[0] == 0);
        CHECK(!strcmp(H("verify %s", email_b), "verified"));
    }
    CHECK(bbf_net_authorized() == 0);   /* public calls held a grant only while running */
    STEP("wrong password: credentials_invalid, nothing kept");
    CHECK(g_ctx->account_ops->sign_in(g_ctx->account_ops->user, email_a, "wrong password here", &e) == BBF_OK);
    CHECK(wait_state(BBF_ACCT_ERROR, 15000) && !strcmp(bb_online_last_error(g_on), "credentials_invalid"));
    g_ctx->account_ops->sign_out(g_ctx->account_ops->user, 1, &e);
    STEP("sign in account A");
    CHECK(g_ctx->account_ops->sign_in(g_ctx->account_ops->user, email_a, "correct horse battery staple", &e) == BBF_OK);
    CHECK(wait_state(BBF_ACCT_SIGNED_IN, 20000));
    j = g_ctx->account_ops->current_json(g_ctx->account_ops->user, &e);
    CHECK(has(j, email_a));
    bbf_free(j);
    CHECK(bb_online_account(g_on, acct_a, ten) == 1 && strlen(acct_a) == 36 && strlen(ten) == 36);
    CHECK(bbf_net_authorized() == 1);

    /* ---------------------------------------------------------------- PH04-AB-M1 R4: Agent transport (IR-L-01/02) */
    STEP("M1 Agent transport: the composition's own client, request-id routing, owned bodies, UI wake, device identity");
    {
        const bb_agent_host *h = bb_agent_host_get();
        char acc[37], dev[37], *body;
        int st = 0, http = 0, sync_rc;
        uint64_t rid = 0;
        bbf_settings *ss = NULL;
        CHECK(h && h->transport && !h->transport->fixture && h->pump && h->identity && h->set_wakeup);
        if (h && h->transport) {
            CHECK(h->identity(h->user, acc, dev) == 1 && !strcmp(acc, acct_a) && strlen(dev) == 36);
            (void)ss;
            CHECK(h->set_wakeup(h->user, count_wake, NULL) == BBF_OK);
            g_wakes = 0;
            /* a composition request (sync) in flight at the same time: neither side sees the other's events */
            sync_rc = bb_online_sync_now(g_on, &e);
            body = agent_get(h, "/agent/capabilities", &st, &http, &rid);
            CHECK(body && st == BBF_OK && http == 200);
            CHECK(has(body, "\"local_ops\"") && has(body, "ui.navigate"));   /* the 1.1.0 candidate capability */
            free(body);
            CHECK(g_wakes > 0);                                        /* event-driven: the client woke the UI loop */
            CHECK(h->transport->cancel(h->transport->ctx, rid + 100000) == BBF_E_NOT_FOUND);   /* never another owner's id */
            if (sync_rc == BBF_OK) CHECK(idle(30000));                 /* the composition's own work still completes */
            body = agent_get(h, "/agent/local-actions/00000000-0000-4000-8000-000000000000", &st, &http, NULL);
            CHECK(body && http == 404);                                /* no disclosure of other accounts' actions */
            free(body);
            h->set_wakeup(h->user, NULL, NULL);
        }
    }

    /* ---------------------------------------------------------------- workspace + brands, explicit link, push, exact ACK */
    STEP("workspace and two brands through the workspace ops; content in each brand");
    CHECK(g_ctx->workspace_ops->create(g_ctx->workspace_ops->user, "E2E studio", ws1, &e) == BBF_OK);
    CHECK(g_ctx->workspace_ops->open(g_ctx->workspace_ops->user, ws1, NULL, &e) == BBF_OK);
    snprintf(b1, sizeof b1, "%s", g_ctx->scope.brand_id);
    CHECK(g_ctx->workspace_ops->brand_create(g_ctx->workspace_ops->user, "Second brand", "en", b2, &e) == BBF_OK);
    j = g_ctx->workspace_ops->brands_json(g_ctx->workspace_ops->user, &e);
    CHECK(has(j, b1) && has(j, b2));
    bbf_free(j);
    sc1 = g_ctx->scope;
    memset(&sc2, 0, sizeof sc2);
    snprintf(sc2.workspace_id, 37, "%s", ws1);
    snprintf(sc2.brand_id, 37, "%s", b2);
    CHECK(bbf_entity_create(g_ctx->workspace, &sc1, "content_item", NULL, "{\"title\":\"brand one item\",\"stage\":\"draft\"}", c1, &rr, op, &e) == BBF_OK);
    CHECK(bbf_entity_create(g_ctx->workspace, &sc2, "content_item", NULL, "{\"title\":\"brand two item\",\"stage\":\"draft\"}", c2, &rr, op, &e) == BBF_OK);
    CHECK(bbf_entity_get_json(g_ctx->workspace, &sc1, "content_item", c2, NULL) == NULL);   /* brand isolation (local) */
    j = sync_json();
    CHECK(has(j, "\"state\":\"local_only\""));   /* nothing uploads before the explicit link */
    bbf_free(j);
    STEP("explicit link -> sync round: durable outbox, every op exactly acknowledged");
    {
        int lrc = bb_online_link(g_on, &e);
        if (lrc) printf("  link: %s %s\n", bbf_status_name(lrc), e.message);
        CHECK(lrc == BBF_OK);
    }
    CHECK(idle(20000));
    if (bb_online_last_error(g_on)[0]) printf("  last error: %s\n", bb_online_last_error(g_on));
    j = g_ctx->workspace_ops->list_json(g_ctx->workspace_ops->user, &e);
    CHECK(has(j, "\"kind\":\"online\"") && has(j, acct_a));
    bbf_free(j);
    CHECK(outbox_count(g_ctx->workspace, "pending") >= 3);   /* workspace + brands + items queued in ONE transaction */
    CHECK(bb_online_sync_now(g_on, &e) == BBF_OK);
    CHECK(idle(60000));
    j = sync_json();
    printf("  sync: %s\n", j ? j : "(null)");
    CHECK(has(j, "\"mode\":\"online\"") && has(j, "\"state\":\"idle\"") && has(j, "\"pending_ops\":0"));
    bbf_free(j);
    CHECK(outbox_count(g_ctx->workspace, "succeeded") >= 5 && outbox_count(g_ctx->workspace, "unknown") == 0);
    local_head(g_ctx->workspace, &sc1, "content_item", c1, &rev, sha, &srev, ssha);
    CHECK(rev == 1 && srev == 1 && !strcmp(sha, ssha));
    {
        char want[200];
        snprintf(want, sizeof want, "\"rev\": 1, \"sha256\": \"%s\"", sha);
        CHECK(has(H("server-head %s content_item %s", email_a, c1), want));   /* exact: the server holds that revision */
        local_head(g_ctx->workspace, &sc2, "content_item", c2, &rev, sha, &srev, ssha);
        snprintf(want, sizeof want, "\"rev\": 1, \"sha256\": \"%s\"", sha);
        CHECK(has(H("server-head %s content_item %s", email_a, c2), want));
    }
    CHECK(has(H("server-head %s content_item %s", email_b, c1), "\"status\": 404"));   /* tenant isolation server-side */

    /* ---------------------------------------------------------------- second device change, pull */
    STEP("second device updates an item; the next round pulls it (fast-forward, exact)");
    CHECK(has(H("remote-update %s content_item %s title remote-title", email_a, c1), "\"rev\": 2"));
    CHECK(bb_online_sync_now(g_on, &e) == BBF_OK && idle(60000));
    j = bbf_entity_get_json(g_ctx->workspace, &sc1, "content_item", c1, NULL);
    CHECK(has(j, "remote-title") && jnum(j, "rev") == 2);
    bbf_free(j);

    /* ---------------------------------------------------------------- RevisionRef approvals */
    /* PH03-W02-I02-R01 B-3 (reviewed migration): this workspace is linked, so no client approval exists until W-5
     * (OD-PL-04): the admitted grant refuses at the displayed head and after a pulled revision, nothing is recorded or
     * queued; the RevisionRef binding semantics stay covered natively (test_storage_m0006, unlinked/fixture paths). */
    STEP("linked workspace: RevisionRef approval unavailable (linked_approval_unavailable) before and after a pulled revision");
    {
        char appr[37];
        bbf_rev_ref shown;
        BBF_STRUCT_INIT_HEADER(shown, bbf_rev_ref, 1);
        local_head(g_ctx->workspace, &sc1, "content_item", c1, &rev, sha, &srev, ssha);
        shown.rev = rev;
        snprintf(shown.sha256, sizeof shown.sha256, "%s", sha);
        CHECK(bbf_approval_grant_ref(g_ctx->workspace, &sc1, c1, &shown, "owner", appr, &e) == BBF_E_UNSUPPORTED && appr[0] == 0
              && strstr(e.message, "linked_approval_unavailable") != NULL);
        CHECK(has(H("remote-update %s content_item %s title changed-after-approval", email_a, c1), "\"rev\": 3"));
        CHECK(bb_online_sync_now(g_on, &e) == BBF_OK && idle(60000));
        local_head(g_ctx->workspace, &sc1, "content_item", c1, &rev, sha, &srev, ssha);
        CHECK(rev == 3);
        shown.rev = rev;
        snprintf(shown.sha256, sizeof shown.sha256, "%s", sha);
        CHECK(bbf_approval_grant_ref(g_ctx->workspace, &sc1, c1, &shown, "owner", appr, &e) == BBF_E_UNSUPPORTED && appr[0] == 0);
    }

    /* ---------------------------------------------------------------- conflict: local data untouched, explicit resolve */
    STEP("concurrent edit: conflict kept, local data untouched, explicit keep_local resolution syncs");
    {
        char cf[37] = "";
        char *cl;
        local_head(g_ctx->workspace, &sc1, "content_item", c1, &rev, sha, &srev, ssha);
        CHECK(bbf_entity_update(g_ctx->workspace, &sc1, "content_item", c1, rev, sha, "{\"title\":\"local edit\",\"stage\":\"draft\"}", &rr, op, &e) == BBF_OK);
        CHECK(has(H("remote-update %s content_item %s title remote-concurrent", email_a, c1), "\"rev\": 4"));
        CHECK(bb_online_sync_now(g_on, &e) == BBF_OK && idle(60000));
        j = bbf_entity_get_json(g_ctx->workspace, &sc1, "content_item", c1, NULL);
        CHECK(has(j, "local edit"));   /* never overwritten by the divergent server head */
        bbf_free(j);
        j = sync_json();
        CHECK(has(j, "\"state\":\"conflict\"") && has(j, "\"conflicts\":1"));
        bbf_free(j);
        cl = bbf_conflict_list_json(g_ctx->workspace, &sc1, 0, &e);
        jstr(cl, "id", cf, sizeof cf);
        CHECK(strlen(cf) == 36 && has(cl, "\"remote_rev\":4"));   /* the server head was fetched for the conflict */
        bbf_free(cl);
        CHECK(bbf_conflict_resolve(g_ctx->workspace, &sc1, cf, "keep_local", NULL, &rr, op, &e) == BBF_OK && rr.rev == 5);
        CHECK(bb_online_sync_now(g_on, &e) == BBF_OK && idle(60000));
        CHECK(has(H("server-head %s content_item %s", email_a, c1), "\"rev\": 5"));
        j = sync_json();
        CHECK(has(j, "\"state\":\"idle\"") && has(j, "\"conflicts\":0"));
        bbf_free(j);
    }

    /* ---------------------------------------------------------------- uncertain op: unknown until reconciled */
    STEP("a push cancelled in flight is `unknown`, never obsolete; /sync/reconcile settles it exactly");
    {
        bbf_job_info ji[64];
        int n, i, cancelled = 0;
        long long failed0 = outbox_count(g_ctx->workspace, "failed"), blocked0 = outbox_count(g_ctx->workspace, "blocked");
        local_head(g_ctx->workspace, &sc2, "content_item", c2, &rev, sha, &srev, ssha);
        CHECK(bbf_entity_update(g_ctx->workspace, &sc2, "content_item", c2, rev, sha, "{\"title\":\"uncertain\",\"stage\":\"draft\"}", &rr, op, &e) == BBF_OK);
        CHECK(bb_online_sync_now(g_on, &e) == BBF_OK);
        /* the Job Center cancel (the user's action) while the batch is in flight */
        for (i = 0; i < 64; i++) BBF_STRUCT_INIT_HEADER(ji[i], bbf_job_info, 1);
        bb_online_pump(g_on);
        {   /* BB-SYNC-I01: a round first re-reads the server's capabilities; the batch is in flight once its ops are durably
             * in_flight (claimed before the request leaves). A push result is never applied in the pump that submitted it. */
            double until = bbf_now() + 20;
            while (outbox_count(g_ctx->workspace, "in_flight") < 1 && bbf_now() < until) { bbf_sleep_ms(1); bb_online_pump(g_on); }
            CHECK(outbox_count(g_ctx->workspace, "in_flight") >= 1);
        }
        {
            /* cancel through the jobs API exactly as the Job Center does */
            bbf_jobs *js = bbf_app__jobs(g_app);
            n = bbf_jobs_list(js, ji, 64);
            for (i = 0; i < n && i < 64; i++)
                if (ji[i].state != BBF_JOB_DONE && !strcmp(ji[i].title, "Sync workspace")) { bbf_jobs_cancel_id(js, ji[i].id); cancelled = 1; }
        }
        CHECK(cancelled);
        bbf_sleep_ms(400);   /* the Job Center's cancel reaches the engine before its next pump */
        CHECK(idle(30000));
        CHECK(outbox_count(g_ctx->workspace, "unknown") + outbox_count(g_ctx->workspace, "succeeded") >= 1);
        printf("  after cancel: unknown=%lld\n", outbox_count(g_ctx->workspace, "unknown"));
        CHECK(outbox_count(g_ctx->workspace, "unknown") >= 1);   /* cancelled in flight: outcome unknown, not retried */
        j = sync_json();
        CHECK(has(j, "\"pending_ops\":") && !has(j, "\"pending_ops\":0"));   /* never reported as synced */
        bbf_free(j);
        CHECK(outbox_count(g_ctx->workspace, "failed") == failed0 && outbox_count(g_ctx->workspace, "blocked") == blocked0);   /* never obsolete */
        {   /* the Job Center shows the cancelled round truthfully: done, result CANCELLED, stage says so */
            bbf_jobs *js = bbf_app__jobs(g_app);
            int found = 0;
            for (i = 0; i < 64; i++) BBF_STRUCT_INIT_HEADER(ji[i], bbf_job_info, 1);
            n = bbf_jobs_list(js, ji, 64);
            for (i = 0; i < n && i < 64; i++)
                if (!strcmp(ji[i].title, "Sync workspace") && ji[i].state == BBF_JOB_DONE && ji[i].result == BBF_CANCELLED &&
                    has(ji[i].stage, "cancel")) found = 1;
            CHECK(found);
        }
        CHECK(bb_online_sync_now(g_on, &e) == BBF_OK && idle(60000));
        /* BB-SYNC-I02 (PR #119 observation 7650374543): /sync/reconcile settles the unknown op exactly, one of two ways
         * depending on whether the cancel landed before or after the batch left the client: applied (succeeded) or proven
         * not applied (revision_history, server head below the op's rev) -> pending with its idempotency key, never resent
         * inside the round that proved it (a round runs push before reconcile); the next round sends it. */
        CHECK(outbox_count(g_ctx->workspace, "unknown") == 0);
        if (outbox_count(g_ctx->workspace, "pending") > 0) {
            printf("  reconcile: proven not applied (the cancel preceded transmission); the next round sends it\n");
            CHECK(bb_online_sync_now(g_on, &e) == BBF_OK && idle(60000));
        } else printf("  reconcile: applied (the batch reached the server before the cancel)\n");
        CHECK(outbox_count(g_ctx->workspace, "unknown") == 0 && outbox_count(g_ctx->workspace, "pending") == 0);
        local_head(g_ctx->workspace, &sc2, "content_item", c2, &rev, sha, &srev, ssha);
        CHECK(srev == rev && !strcmp(sha, ssha));
        {
            char want[200];
            snprintf(want, sizeof want, "\"rev\": %lld, \"sha256\": \"%s\"", rev, sha);
            CHECK(has(H("server-head %s content_item %s", email_a, c2), want));
        }
    }

    /* ---------------------------------------------------------------- snapshot recovery (409 snapshot_required) */
    STEP("server retention passes the cursor: 409 snapshot_required -> snapshot, data converges");
    CHECK(!strcmp(H("purge-floor %s", ws1), "ok"));
    CHECK(has(H("remote-update %s content_item %s title after-purge", email_a, c2), "\"rev\""));
    CHECK(bb_online_sync_now(g_on, &e) == BBF_OK && idle(60000));
    j = bbf_entity_get_json(g_ctx->workspace, &sc2, "content_item", c2, NULL);
    CHECK(has(j, "after-purge"));
    bbf_free(j);
    j = bbf_sync_state_json(g_ctx->workspace, NULL);
    CHECK(has(j, "\"snapshot_state\":\"complete\"") || has(j, "\"snapshot_watermark\":"));
    printf("  sync state after snapshot: %s\n", j ? j : "");
    bbf_free(j);

    /* ---------------------------------------------------------------- scope stream: live, sync.changed applied */
    STEP("scope event stream: live after the snapshot; a second-device change arrives as sync.changed and is pulled");
    CHECK(bb_online_stream_start(g_on, &e) == BBF_OK);
    {
        double until = bbf_now() + 20;
        char *sj = NULL;
        while (bbf_now() < until) {
            bb_online_pump(g_on);
            bbf_free(sj);
            sj = bb_online_stream_json(g_on, NULL);
            if (has(sj, "\"mode\":\"live\"")) break;
            bbf_sleep_ms(50);
        }
        printf("  stream: %s\n", sj ? sj : "");
        CHECK(has(sj, "\"mode\":\"live\""));
        bbf_free(sj);
        CHECK(has(H("remote-update %s content_item %s title via-stream", email_a, c2), "\"rev\""));
        until = bbf_now() + 30;
        j = NULL;
        while (bbf_now() < until) {
            bb_online_pump(g_on);
            bbf_free(j);
            j = bbf_entity_get_json(g_ctx->workspace, &sc2, "content_item", c2, NULL);
            if (has(j, "via-stream")) break;
            bbf_sleep_ms(50);
        }
        CHECK(has(j, "via-stream"));   /* no explicit sync_now: the stream drove the pull */
        bbf_free(j);
    }


    /* ---------------------------------------------------------------- PH04-AB-M1 R7: operational local actions */
    STEP("M1 local action end to end: request -> mock tool decision -> local_action -> ledger -> ack -> router -> outcome -> server receipt");
    {
        r7 *x = &g_r7;
        bb_brc_card cd;
        char id[37], st[40], body[2048], route_before[16];
        double until;
        memset(x, 0, sizeof *x);
        x->h = bb_agent_host_get();
        bb_router_init(&x->router, 0);
        x->m = bb_agent_new();
        CHECK(x->h && x->m);
        bb_agent_set_transport(x->m, x->h->transport);
        bb_agent_set_scope(x->m, g_ctx->scope.workspace_id, g_ctx->scope.brand_id);
        x->c = r7_ctl(x);
        bb_brc_attach(x->c, x->m);
        until = bbf_now() + 30;
        while (bb_agent_avail(x->m) != BB_AGA_READY && bbf_now() < until) { r7_frame(x, 1); bbf_sleep_ms(20); }
        printf("  agent availability: %d\n", (int)bb_agent_avail(x->m));
        CHECK(bb_agent_avail(x->m) == BB_AGA_READY);

        /* success: HOME-01 is AVAILABLE; nothing runs before the user's confirmation */
        bb_router_navigate_id(&x->router, "AGENT-01", NULL, 0, &e);
        snprintf(route_before, sizeof route_before, "%s", bb_router_id(bb_router_current(&x->router)->index));
        CHECK(r7_request(x, "HOME-01", id, 1));
        printf("  local action (success path): %s\n", id);
        CHECK(r7_until(x, id, BB_BRC_AWAITING, 1, 0, 30, &cd));                      /* recorded + acknowledged */
        CHECK(r7_server(x, id, st, body, sizeof body) && !strcmp(st, "acknowledged"));
        CHECK(has(body, "\"route_id\":\"HOME-01\"") || has(body, "\"route_id\": \"HOME-01\""));
        CHECK(x->navigations == 0 && !strcmp(bb_router_id(bb_router_current(&x->router)->index), route_before));
        CHECK(bb_brc_confirm(x->c, x->m, id, &e) == BBF_OK);
        CHECK(x->navigations == 1 && !strcmp(bb_router_id(bb_router_current(&x->router)->index), "HOME-01"));   /* the real router */
        /* the surface left AGENT-01: reporting continues from the same main-thread frame */
        CHECK(r7_until(x, id, BB_BRC_SUCCEEDED, 1, 1, 30, &cd));
        CHECK(r7_server(x, id, st, body, sizeof body) && !strcmp(st, "succeeded") && (has(body, "\"navigated\":true") || has(body, "\"navigated\": true")));
        printf("  succeeded: %s\n", body);

        /* refused: AUTO-01 stays truthfully unavailable -> refused(route_not_available), reported, never navigated.
         * PH04-AB-INT02 (IP-3): PH08-ANL-I01 implements ANL-03, so the refusal fixture moved to AUTO-01. */
        if (x->router.state[bb_router_find_id("AUTO-01")] != BBF_ROUTE_NOT_IMPLEMENTED)
            fprintf(stderr, "AUTO-01 is no longer NOT_IMPLEMENTED: pick another unavailable route for R7\n");
        CHECK(x->router.state[bb_router_find_id("AUTO-01")] == BBF_ROUTE_NOT_IMPLEMENTED);
        CHECK(r7_request(x, "AUTO-01", id, 1));
        CHECK(r7_until(x, id, BB_BRC_UNAVAILABLE, 0, 1, 30, &cd) && !strcmp(cd.reason, "route_not_available"));
        CHECK(r7_server(x, id, st, body, sizeof body) && !strcmp(st, "refused") && has(body, "route_not_available"));
        CHECK(x->navigations == 1);

        /* duplicate delivery: a second controller over the same ledger (restart / reload) renders, never re-runs */
        {
            bb_brc *c2 = r7_ctl(x), *c1 = x->c;
            x->c = c2;
            r7_frame(x, 1);
            CHECK(bb_brc_card_get(c2, id, &cd) == BBF_OK && cd.ui == BB_BRC_UNAVAILABLE && cd.reported);
            CHECK(bb_brc_stats_get(c2)->duplicates >= 1 && bb_brc_stats_get(c2)->outcomes_sent == 0 && x->navigations == 1);
            x->c = c1;
            bb_brc_free(c2);
        }

        /* cancellation before dispatch -> cancelled, reported */
        CHECK(r7_request(x, "SET-01", id, 1));
        CHECK(r7_until(x, id, BB_BRC_AWAITING, 1, 0, 30, &cd));
        CHECK(bb_brc_cancel(x->c, x->m, id, &e) == BBF_OK);
        CHECK(r7_until(x, id, BB_BRC_CANCELLED, 1, 1, 30, &cd));
        CHECK(r7_server(x, id, st, NULL, 0) && !strcmp(st, "cancelled") && x->navigations == 1);

        /* restart reconciliation: a dispatch interrupted between B1 and the terminal commit is effect_unknown, reported
         * as such, never re-executed */
        CHECK(r7_request(x, "SET-01", id, 1));
        CHECK(r7_until(x, id, BB_BRC_AWAITING, 1, 0, 30, &cd));
        {
            bb_br_store ls;
            bb_br_record rec;
            bb_brc *c2;
            bb_br_store_workspace(&ls, g_ctx->workspace);
            CHECK(bb_br_ledger_set(&ls, id, BB_BRL_PENDING, "", &e) == BBF_OK);       /* confirmed ...            */
            CHECK(bb_br_ledger_set(&ls, id, BB_BRL_DISPATCHING, "", &e) == BBF_OK);   /* ... process died at B1   */
            /* simulated restart of the controller only (ledger rows written directly above; the model and its
             * transport stay alive). Real child-process interruption at B0..B5 is test_bridge's job (QA-M1-F11).
             * QA-M1-F02: freeing the controller with the model alive is safe (its requests are released, never
             * called back); the recreated controller is attached again (owner + context provider). */
            bb_brc_free(x->c);
            x->c = c2 = r7_ctl(x);                                                     /* restart */
            bb_brc_attach(x->c, x->m);
            CHECK(r7_until(x, id, BB_BRC_EFFECT_UNKNOWN, 0, 1, 30, &cd));
            CHECK(bb_br_ledger_get(&ls, id, &rec) == BBF_OK && rec.state == BB_BRL_EFFECT_UNKNOWN && rec.reported);
            CHECK(r7_server(x, id, st, NULL, 0) && !strcmp(st, "effect_unknown") && x->navigations == 1);
        }

        /* uncertain acknowledgement + expiry: the desktop does not take the block before the TTL (test server TTL
         * BLUEBERRY_AGENT_LOCAL_TTL_NAVIGATE_S); the server says delivery_uncertain (never "not delivered"); the
         * desktop then records it, refuses it as expired and reports timed_out, attributable to this device */
        CHECK(r7_request(x, "SET-01", id, 0));
        until = bbf_now() + 120;
        st[0] = 0;
        while (bbf_now() < until && strcmp(st, "delivery_uncertain")) {
            r7_server(x, id, st, NULL, 0);
            if (strcmp(st, "delivery_uncertain")) bbf_sleep_ms(1000);
        }
        printf("  before the desktop took it: %s\n", st);
        CHECK(!strcmp(st, "delivery_uncertain"));
        CHECK(r7_until(x, id, BB_BRC_EXPIRED, 0, 1, 30, &cd));
        CHECK(r7_server(x, id, st, NULL, 0) && !strcmp(st, "timed_out") && x->navigations == 1);
        CHECK(bb_brc_confirm(x->c, x->m, id, &e) != BBF_OK && x->navigations == 1);

        /* sign-out ends the transport; nothing of A is sent afterwards (checked again in the account-switch step) */
        printf("  controller: recorded %u duplicates %u acks %u/%u outcomes %u/%u reads %u recovered %u navigations %u\n",
               bb_brc_stats_get(x->c)->recorded, bb_brc_stats_get(x->c)->duplicates, bb_brc_stats_get(x->c)->acks_accepted,
               bb_brc_stats_get(x->c)->acks_sent, bb_brc_stats_get(x->c)->outcomes_accepted, bb_brc_stats_get(x->c)->outcomes_sent,
               bb_brc_stats_get(x->c)->record_reads, bb_brc_stats_get(x->c)->recovered, bb_brc_stats_get(x->c)->navigations);
        bb_agent_free(x->m);
        bb_brc_free(x->c);
        x->m = NULL;
        x->c = NULL;
    }


    /* ---------------------------------------------------------------- PH04-AB-M1 R6: proposal round trip */
    STEP("M1 proposal round trip: proposal -> review -> exact-digest approval -> revision -> sync -> navigation (truthful) -> undo");
    {
        r7 *x = &g_r7;
        char text[1024], pid[37] = "", dg[65] = "", title0[200] = "", id[37], st[40], body[4096];
        double until;
        int i, k;
        memset(x, 0, sizeof *x);
        x->h = bb_agent_host_get();
        bb_router_init(&x->router, 0);
        x->m = bb_agent_new();
        bb_agent_set_transport(x->m, x->h->transport);
        bb_agent_set_scope(x->m, g_ctx->scope.workspace_id, g_ctx->scope.brand_id);
        x->c = r7_ctl(x);
        bb_brc_attach(x->c, x->m);
        until = bbf_now() + 30;
        while (bb_agent_avail(x->m) != BB_AGA_READY && bbf_now() < until) { r7_frame(x, 1); bbf_sleep_ms(20); }
        CHECK(bb_agent_avail(x->m) == BB_AGA_READY);
        j = bbf_entity_get_json(g_ctx->workspace, &sc1, "content_item", c1, NULL);
        r7_json_str(j, "title", title0, sizeof title0);
        bbf_free(j);
        printf("  item before: %s\n", title0);
        CHECK(title0[0] != 0);
        /* 1. the deterministic provider proposes a change to the synced item (no paid provider) */
        snprintf(text, sizeof text, "#mock:tool=content.propose_changes {\"summary\": \"Rename\", \"ops\": [{\"op\": \"update\", "
                                    "\"kind\": \"content_item\", \"id\": \"%s\", \"data\": {\"title\": \"r6 approved\", \"stage\": \"draft\"}}]}", c1);
        CHECK(bb_agent_send(x->m, text, NULL) == BBF_OK);
        until = bbf_now() + 90;
        while (!pid[0] && bbf_now() < until) {
            r7_frame(x, 1);
            for (i = 0; i < bb_agent_msg_count(x->m) && !pid[0]; i++)
                for (k = 0; k < bb_agent_msg(x->m, i)->nblocks; k++) {
                    const bb_ag_block *b = &bb_agent_msg(x->m, i)->blocks[k];
                    if (b->kind == BB_AGK_PROPOSAL_REF && b->proposal_id[0]) { snprintf(pid, 37, "%s", b->proposal_id); snprintf(dg, 65, "%s", b->digest); break; }
                }
            if (!pid[0]) bbf_sleep_ms(20);
        }
        CHECK(pid[0] && dg[0]);
        /* 2. nothing changed before approval; a wrong digest is refused by the server (bound to what was shown) */
        j = bbf_entity_get_json(g_ctx->workspace, &sc1, "content_item", c1, NULL);
        CHECK(!has(j, "r6 approved"));
        bbf_free(j);
        {
            char path[128];
            snprintf(path, sizeof path, "/agent/proposals/%s/decision", pid);
            CHECK(r7_post(x, path, "{\"digest\":\"eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee\",\"decision\":\"approve\",\"op_indexes\":null}", NULL, 0) == 409);
        }
        /* 3. review + exact-digest approval through the model (the OV-04 path) -> server revision */
        CHECK(r7_approve(x, pid, dg));
        /* 4. sync brings the new revision to this device (an explicit round; see r6_sync) */
        CHECK(r6_sync("approve"));
        j = bbf_entity_get_json(g_ctx->workspace, &sc1, "content_item", c1, NULL);
        CHECK(has(j, "r6 approved"));
        bbf_free(j);
        /* 5. navigation to the item: its screen (PLAN-04 work/content/:id) exists in the integrated build, but M1
         *    navigation carries no identity and PLAN-04 guide admission is owner-gated, so the Agent's navigation is
         *    truthfully refused as a parameter error (invalid_args, PH04-AB-INT02 IP-4) and reported; nothing pretends
         *    to open it */
        CHECK(r7_request(x, "PLAN-04", id, 1));
        {
            bb_brc_card cd;
            CHECK(r7_until(x, id, BB_BRC_REFUSED, 0, 1, 30, &cd) && !strcmp(cd.reason, "invalid_args"));
            CHECK(r7_server(x, id, st, NULL, 0) && !strcmp(st, "refused") && x->navigations == 0);
        }
        /* 6. undo: the approved revert route (CP-K6) creates a pending inverse proposal; it is approved with its own
         *    exact digest like any change, synced back, and the item is as before */
        {
            char path[128], rid[37], rdg[65];
            snprintf(path, sizeof path, "/agent/proposals/%s/revert", pid);
            CHECK(r7_post(x, path, NULL, body, sizeof body) == 201);
            r7_json_str(body, "id", rid, sizeof rid);
            r7_json_str(body, "digest", rdg, sizeof rdg);
            CHECK(has(body, "proposal.revert") && rid[0] && rdg[0]);
            CHECK(r7_approve(x, rid, rdg));
            CHECK(r6_sync("revert"));
            j = bbf_entity_get_json(g_ctx->workspace, &sc1, "content_item", c1, NULL);
            CHECK(!has(j, "r6 approved") && has(j, title0));
            bbf_free(j);
        }
        bb_agent_free(x->m);
        bb_brc_free(x->c);
        x->m = NULL;
        x->c = NULL;
    }

    /* ---------------------------------------------------------------- verified export download */
    STEP("account export: server job -> download intent -> size/sha256-verified download");
    CHECK(bb_online_export_start(g_on, &e) == BBF_OK);
    {
        double until = bbf_now() + 120;
        char path[1200];
        j = NULL;
        while (bbf_now() < until) {
            bb_online_pump(g_on);
            bbf_free(j);
            j = bb_online_export_json(g_on, NULL);
            if (has(j, "\"state\":\"verified\"") || has(j, "\"state\":\"failed\"")) break;
            bbf_sleep_ms(100);
        }
        printf("  export: %s\n", j ? j : "");
        CHECK(has(j, "\"state\":\"verified\""));
        jstr(j, "path", path, sizeof path);
        if (path[0]) {
            char *buf = NULL, hex[65];
            size_t len = 0;
            CHECK(bbf_read_file(path, &buf, &len) == BBF_OK);
            if (buf) {
                bbf_sha256_hex(buf, len, hex);
                CHECK(has(j, hex) && (long long)len == jnum(j, "size"));
                CHECK(has(buf, acct_a));   /* it is this account's export */
                bbf_free(buf);
            }
        }
        bbf_free(j);
    }

    /* ---------------------------------------------------------------- session revocation */
    STEP("server-side session revocation: the stream ends (stream.reset / 401), the account becomes EXPIRED");
    CHECK(!strcmp(H("revoke-sessions %s", email_a), "ok"));
    {
        double until = bbf_now() + 45;
        int s = 0;
        while (bbf_now() < until) {
            s = g_ctx->account_ops->state(g_ctx->account_ops->user);
            if (s == BBF_ACCT_EXPIRED) break;
            bbf_sleep_ms(100);
        }
        j = bb_online_stream_json(g_on, NULL);
        printf("  stream after revoke: %s\n", j ? j : "");
        bbf_free(j);
        CHECK(s == BBF_ACCT_EXPIRED);
    }
    STEP("sign out: grant released, the online workspace of A closed, local data kept");
    CHECK(g_ctx->account_ops->sign_out(g_ctx->account_ops->user, 1, &e) == BBF_OK);
    CHECK(bbf_net_authorized() == 0);
    {   /* M1 R4: signed out, the Agent transport refuses (no network without the user's sign-in) */
        const bb_agent_host *h = bb_agent_host_get();
        int st = 0, http = 0;
        char *b = h ? agent_get(h, "/agent/capabilities", &st, &http, NULL) : NULL;
        CHECK(h && !b && st == BBF_E_OFFLINE);
        free(b);
    }
    CHECK(g_ctx->workspace == NULL);

    /* ---------------------------------------------------------------- account switching */
    STEP("account B signs in; A's workspace opens locally but never syncs for B");
    CHECK(g_ctx->account_ops->sign_in(g_ctx->account_ops->user, email_b, "correct horse battery staple", &e) == BBF_OK);
    CHECK(wait_state(BBF_ACCT_SIGNED_IN, 20000));
    CHECK(g_ctx->workspace_ops->open(g_ctx->workspace_ops->user, ws1, b1, &e) == BBF_OK);
    CHECK(bb_online_sync_now(g_on, &e) == BBF_E_FORBIDDEN);
    CHECK(bb_online_link(g_on, &e) == BBF_E_FORBIDDEN);
    j = sync_json();
    CHECK(has(j, "\"state\":\"paused\"") && has(j, "another_account"));
    bbf_free(j);
    CHECK(has(H("server-head %s content_item %s", email_b, c1), "\"status\": 404"));
    CHECK(g_ctx->account_ops->sign_out(g_ctx->account_ops->user, 1, &e) == BBF_OK);
    CHECK(bbf_net_authorized() == 0);

    bbf_app_shutdown(g_app);
    bbf_rmtree(root);
    printf("e2e_backend=checked steps=%d failures=%d\n", g_steps, bbf_t_fail);
    return CHECK_DONE("test_e2e_backend");
}
