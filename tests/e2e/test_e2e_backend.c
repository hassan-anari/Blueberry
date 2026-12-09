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
    snprintf(cmd, sizeof cmd, "%s %s", g_harness, args);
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
    STEP("approval bound to the displayed RevisionRef; a pulled revision makes it stale");
    {
        char appr[37];
        bbf_rev_ref shown, bound;
        BBF_STRUCT_INIT_HEADER(shown, bbf_rev_ref, 1);
        BBF_STRUCT_INIT_HEADER(bound, bbf_rev_ref, 1);
        local_head(g_ctx->workspace, &sc1, "content_item", c1, &rev, sha, &srev, ssha);
        shown.rev = rev;
        snprintf(shown.sha256, sizeof shown.sha256, "%s", sha);
        CHECK(bbf_approval_grant_ref(g_ctx->workspace, &sc1, c1, &shown, "owner", appr, &e) == BBF_OK);
        CHECK(bbf_approval_check_ref(g_ctx->workspace, &sc1, appr, &bound, &e) == BBF_OK && bound.rev == rev);
        CHECK(has(H("remote-update %s content_item %s title changed-after-approval", email_a, c1), "\"rev\": 3"));
        CHECK(bb_online_sync_now(g_on, &e) == BBF_OK && idle(60000));
        CHECK(bbf_approval_check_ref(g_ctx->workspace, &sc1, appr, &bound, &e) == BBF_E_CONFLICT);
        shown.rev = 2;
        CHECK(bbf_approval_grant_ref(g_ctx->workspace, &sc1, c1, &shown, "owner", appr, &e) == BBF_E_CONFLICT);
    }

    /* ---------------------------------------------------------------- conflict: local data untouched, explicit resolve */
    STEP("concurrent edit: conflict kept, local data untouched, explicit keep_local resolution syncs");
    {
        char cf[37] = "";
        char *cl;
        local_head(g_ctx->workspace, &sc1, "content_item", c1, &rev, sha, &srev, ssha);
        CHECK(bbf_entity_update(g_ctx->workspace, &sc1, "content_item", c1, rev, sha, "{\"title\":\"local edit\",\"stage\":\"review\"}", &rr, op, &e) == BBF_OK);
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
