/* BB-SYNC-I01 (ADMISSION04 A-D1..A-D3) desktop-to-REAL-server E2E of the canonical emission boundary and the bound
 * capability evidence. The REAL composition (bbf_app compose mode, bb_online, bbf_api, SQLite storage) against REAL
 * servers (server/ FastAPI + PostgreSQL/RLS + Redis), driven only through the product's connection paths: sign-in,
 * workspace open/switch, explicit link, sync rounds, restart. Nothing writes a setting to simulate a capability: the
 * server itself changes (tests/e2e/sync_emit_servers.py starts/stops real servers of two source trees):
 *   current  = this branch (blueberry.domain 1.2.0), baseline = promoted 3c5b00ea (1.1.0, PlanData additionalProperties:false)
 *
 * Runs only when BB_E2E_ORIGIN, BB_E2E_HARNESS, BB_E2E_SERVERS and BB_E2E_ORIGIN_B are set (phase03-e2e workflow);
 * otherwise prints e2e_sync_emit=skipped. Markers: e2e_sync_emit=checked steps=<n> failures=<n>.
 *  SE-01 sign-in + workspace open on a 1.2.0 server: evidence recorded by the real capabilities read, bound to origin/account/tenant
 *  SE-02 link (capabilities re-read first) + round: PLAN-03 plan accepted by the 1.2.0 server, exact head
 *  SE-03 already-queued plan op, then a real DOWNGRADE of the same origin to 1.1.0: the round re-reads capabilities, the
 *        plan op is HELD (pending, counted, never sent), ordinary ops still sync; the old server really refuses the member
 *  SE-04 restart: the durable record survives but establishes nothing; sign-in re-reads; still held
 *  SE-05 failed capability negotiation (server unreachable): evidence invalidated, op still held and durable
 *  SE-06 UPGRADE back to 1.2.0: the next round sends the held op; server head == local head
 *  SE-07 workspace switching: a switched-to workspace starts unknown and is re-read for itself
 *  SE-08 a second origin (another server, 1.1.0) for the same workspace: held there, sent after returning
 *  SE-09 another account/tenant signs in and opens the workspace: evidence never transfers (identity mismatch) */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_app.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_net.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_settings.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_ui.h"
#include "bbf_app_online.h"
#include "../../src/storage/bb_stg_emit.h"
#include "../contract/bbf_check.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#define popen _popen
#define pclose _pclose
#endif

static const char *g_harness, *g_servers;
static int g_steps;
#define STEP(name) do { g_steps++; printf("-- step %d: %s\n", g_steps, name); fflush(stdout); } while (0)

static const char *run(const char *tool, const char *fmt, va_list ap) {
    static char out[4096];
    char cmd[2048], args[1500];
    FILE *p;
    size_t n;
    vsnprintf(args, sizeof args, fmt, ap);
#if defined(_WIN32)
    snprintf(cmd, sizeof cmd, "\"%s %s\"", tool, args);
#else
    snprintf(cmd, sizeof cmd, "%s %s", tool, args);
#endif
    out[0] = 0;
    p = popen(cmd, "r");
    if (!p) return out;
    n = fread(out, 1, sizeof out - 1, p);
    out[n] = 0;
    while (n && (out[n - 1] == '\n' || out[n - 1] == '\r')) out[--n] = 0;
    if (pclose(p) != 0) printf("  tool failed: %s -> %s\n", args, out);
    return out;
}
static const char *H(const char *fmt, ...) BBF_PRINTF(1, 2);
static const char *H(const char *fmt, ...) { const char *r; va_list ap; va_start(ap, fmt); r = run(g_harness, fmt, ap); va_end(ap); return r; }
static const char *SV(const char *fmt, ...) BBF_PRINTF(1, 2);
static const char *SV(const char *fmt, ...) {
    const char *r;
    va_list ap;
    va_start(ap, fmt);
    r = run(g_servers, fmt, ap);
    va_end(ap);
    printf("  servers: %s\n", r);
    return r;
}
static int has(const char *hay, const char *needle) { return hay && needle && strstr(hay, needle) != NULL; }
static long long jnum(const char *json, const char *key) {
    char pat[64];
    const char *p;
    snprintf(pat, sizeof pat, "\"%s\":", key);
    if (!json || !(p = strstr(json, pat))) return -1;
    return atoll(p + strlen(pat));
}
static void jstr(const char *json, const char *key, char *out, size_t cap) {
    char pat[64];
    const char *p, *q;
    out[0] = 0;
    snprintf(pat, sizeof pat, "\"%s\":\"", key);
    if (!json || !(p = strstr(json, pat))) return;
    p += strlen(pat);
    q = strchr(p, '"');
    if (q && (size_t)(q - p) < cap) { memcpy(out, p, (size_t)(q - p)); out[q - p] = 0; }
}

static bbf_app *g_app;
static bb_online *g_on;
static const bbf_ui_context *g_ctx;
static char g_root[1100];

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
static char *cap_json(void) { return g_ctx->workspace ? bb_sync_capability_json(g_ctx->workspace, NULL) : NULL; }
static void show(const char *label) {
    char *c = cap_json(), *s = sync_json();
    printf("  %s\n    capability %s\n    sync %s\n", label, c ? c : "(null)", s ? s : "(null)");
    bbf_free(c);
    bbf_free(s);
}
static int start_app(const char *origin) {
    bbf_app_config cfg;
    bbf_settings *st;
    bbf_error e;
    char user[1200];
    snprintf(user, sizeof user, "%s/user", g_root);
    bbf_mkdirs(user);
    st = bbf_settings_open(user, &e);
    if (st) { bbf_settings_set(st, "api.origin", origin, &e); bbf_settings_close(st); }   /* the user's server setting */
    BBF_STRUCT_INIT_HEADER(cfg, bbf_app_config, 1);
    cfg.data_root = g_root;
    cfg.headless = 1;
    cfg.locale = -1;
    g_app = bbf_app_init(&cfg, &e);
    if (!g_app) { printf("  app init: %s\n", e.message); return 0; }
    g_ctx = bbf_app__context(g_app);
    g_on = bbf_app__online(g_app);
    return 1;
}
static int sign_in(const char *email) {
    bbf_error e;
    if (g_ctx->account_ops->sign_in(g_ctx->account_ops->user, email, "correct horse battery staple", &e) != BBF_OK) return 0;
    return wait_state(BBF_ACCT_SIGNED_IN, 30000) && idle(20000);
}
static int open_ws(const char *ws) {
    bbf_error e;
    return g_ctx->workspace_ops->open(g_ctx->workspace_ops->user, ws, NULL, &e) == BBF_OK;
}
static int round_(void) {
    bbf_error e;
    int rc = bb_online_sync_now(g_on, &e);
    if (rc != BBF_OK) printf("  sync_now: %s %s\n", bbf_status_name(rc), e.message);
    return rc == BBF_OK && idle(60000);
}
static long long ops_pending(const char *entity_id) {
    char *l = bbf_outbox_list_json(g_ctx->workspace, &g_ctx->scope, NULL);
    long long n = 0;
    const char *p = l;
    char pat[64];
    snprintf(pat, sizeof pat, "\"entity_id\":\"%s\"", entity_id);
    while (p && (p = strstr(p, pat)) != NULL) {
        const char *st = strstr(p, "\"state\":\"");
        if (st && !strncmp(st + 9, "pending\"", 8)) n++;
        p += strlen(pat);
    }
    bbf_free(l);
    return n;
}
static void local_rev(const char *kind, const char *id, long long *rev, char sha[65]) {
    char *j = bbf_entity_get_json(g_ctx->workspace, &g_ctx->scope, kind, id, NULL);
    *rev = jnum(j, "rev");
    jstr(j, "sha256", sha, 65);
    bbf_free(j);
}
static int server_has(const char *email, const char *kind, const char *id, long long rev, const char *sha) {
    char want[200];
    snprintf(want, sizeof want, "\"rev\": %lld, \"sha256\": \"%s\"", rev, sha);
    return has(H("server-head %s %s %s", email, kind, id), want);
}
static int cap_is(const char *state, const char *extra) {
    char *c = cap_json();
    char pat[80];
    int ok;
    snprintf(pat, sizeof pat, "],\"state\":\"%s\"", state);
    ok = has(c, pat) && (!extra || has(c, extra));
    if (!ok) printf("  capability is not %s/%s: %s\n", state, extra ? extra : "-", c ? c : "(null)");
    bbf_free(c);
    return ok;
}

#define PLAN_V1 "{\"title\":\"PLAN-03 e2e\",\"status\":\"draft\",\"horizon\":{\"start_date\":\"2026-12-14\",\"end_date\":\"2027-01-12\"," \
                "\"time_zone\":\"Asia/Tehran\"},\"items\":[],\"horizon_kind\":\"30_days\",\"publishing_days\":[\"mon\",\"thu\"]}"
#define PLAN_V2 "{\"title\":\"PLAN-03 e2e v2\",\"status\":\"draft\",\"horizon\":{\"start_date\":\"2026-12-14\",\"end_date\":\"2027-01-12\"," \
                "\"time_zone\":\"Asia/Tehran\"},\"items\":[],\"horizon_kind\":\"30_days\",\"publishing_days\":[\"mon\"],\"blocked_dates\":[" \
                "{\"start_date\":\"2026-12-28\",\"end_date\":\"2026-12-30\",\"kind\":\"crew_unavailable\",\"note\":\"crew\"}]}"
#define PLAN_V3 "{\"title\":\"PLAN-03 e2e v3\",\"status\":\"draft\",\"horizon\":{\"start_date\":\"2026-12-14\",\"end_date\":\"2027-01-12\"," \
                "\"time_zone\":\"Asia/Tehran\"},\"items\":[],\"horizon_kind\":\"custom\",\"publishing_days\":[\"tue\"]}"

int main(void) {
    const char *origin = getenv("BB_E2E_ORIGIN"), *origin_b = getenv("BB_E2E_ORIGIN_B");
    bbf_error e;
    char email[200], email_b[200], ws1[37], ws2[37], plan[37], c1[37], c2[37], c3[37], op[37], sha[65], port[16], port_b[16];
    bbf_rev_ref rr;
    long long rev;
    uint64_t tag;
    g_harness = getenv("BB_E2E_HARNESS");
    g_servers = getenv("BB_E2E_SERVERS");
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!origin || !*origin || !origin_b || !*origin_b || !g_harness || !*g_harness || !g_servers || !*g_servers) {
        printf("e2e_sync_emit=skipped (BB_E2E_ORIGIN / BB_E2E_ORIGIN_B / BB_E2E_HARNESS / BB_E2E_SERVERS not set: runs in phase03-e2e)\n");
        return 0;
    }
    snprintf(port, sizeof port, "%s", strrchr(origin, ':') + 1);
    snprintf(port_b, sizeof port_b, "%s", strrchr(origin_b, ':') + 1);
    bbf_platform_init(&e);
    bbf_random_bytes(&tag, sizeof tag);
    snprintf(email, sizeof email, "e2e-emit-%llx@example.test", (unsigned long long)tag);
    snprintf(email_b, sizeof email_b, "e2e-emit-b-%llx@example.test", (unsigned long long)tag);
    snprintf(g_root, sizeof g_root, "%s/bb-e2e-emit-%llx", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (unsigned long long)tag);
    CHECK(has(SV("start current %s", port), "\"domain\": \"1.2.0\""));
    CHECK(has(SV("start baseline %s", port_b), "\"domain\": \"1.1.0\""));

    /* ---------------------------------------------------------------- SE-01 */
    STEP("SE-01 register + sign in on a 1.2.0 server; a workspace opened while signed in records bound evidence from a real read");
    if (!start_app(origin)) return CHECK_DONE("test_e2e_sync_emit");
    {
        char inv[200];
        snprintf(inv, sizeof inv, "%s", H("invite %s", email));
        CHECK(g_ctx->account_ops->register_account(g_ctx->account_ops->user, email, "correct horse battery staple", inv, &e) == BBF_OK && idle(20000));
        CHECK(!strcmp(H("verify %s", email), "verified"));
        snprintf(inv, sizeof inv, "%s", H("invite %s", email_b));
        CHECK(g_ctx->account_ops->register_account(g_ctx->account_ops->user, email_b, "correct horse battery staple", inv, &e) == BBF_OK && idle(20000));
        CHECK(!strcmp(H("verify %s", email_b), "verified"));
    }
    CHECK(sign_in(email));
    CHECK(g_ctx->workspace_ops->create(g_ctx->workspace_ops->user, "Emission E2E", ws1, &e) == BBF_OK);
    CHECK(open_ws(ws1) && idle(20000));
    CHECK(cap_is("compatible", "\"domain_version\":\"1.2.0\"") && cap_is("compatible", "\"record\":\"bound\"") && cap_is("compatible", origin));
    show("SE-01 after open");

    /* ---------------------------------------------------------------- SE-02 */
    STEP("SE-02 link (capabilities re-read first) and a round: the PLAN-03 plan is accepted by the 1.2.0 server");
    BBF_STRUCT_INIT_HEADER(rr, bbf_rev_ref, 1);
    CHECK(bbf_entity_create(g_ctx->workspace, &g_ctx->scope, "content_item", NULL, "{\"title\":\"ordinary one\",\"stage\":\"draft\"}", c1, &rr, op, &e) == BBF_OK);
    CHECK(bbf_entity_create(g_ctx->workspace, &g_ctx->scope, "plan", NULL, PLAN_V1, plan, &rr, op, &e) == BBF_OK);
    CHECK(bb_online_link(g_on, &e) == BBF_OK && idle(30000));
    if (bb_online_last_error(g_on)[0]) printf("  last error: %s\n", bb_online_last_error(g_on));
    CHECK(round_());
    local_rev("plan", plan, &rev, sha);
    CHECK(rev == 1 && server_has(email, "plan", plan, 1, sha));
    show("SE-02 after round");

    /* ---------------------------------------------------------------- SE-03 */
    STEP("SE-03 queued plan op, then the SAME origin is downgraded to 1.1.0: held, ordinary ops sync, the old server refuses the member");
    {
        bbf_rev_ref r2;
        BBF_STRUCT_INIT_HEADER(r2, bbf_rev_ref, 1);
        CHECK(bbf_entity_update(g_ctx->workspace, &g_ctx->scope, "plan", plan, rr.rev, rr.sha256, PLAN_V2, &r2, op, &e) == BBF_OK);
        rr = r2;
    }
    CHECK(bbf_entity_create(g_ctx->workspace, &g_ctx->scope, "content_item", NULL, "{\"title\":\"ordinary two\",\"stage\":\"draft\"}", c2, &rr, op, &e) == BBF_OK);
    CHECK(ops_pending(plan) == 1 && ops_pending(c2) == 1);   /* already queued before the downgrade */
    CHECK(has(SV("start baseline %s", port), "\"domain\": \"1.1.0\""));   /* stop current, baseline on the same origin */
    CHECK(round_());
    show("SE-03 after the round on the downgraded server");
    CHECK(ops_pending(plan) == 1 && ops_pending(c2) == 0);
    local_rev("content_item", c2, &rev, sha);
    CHECK(server_has(email, "content_item", c2, rev, sha));                 /* ordinary op synchronised */
    {
        char *pj = bbf_entity_get_json(g_ctx->workspace, &g_ctx->scope, "plan", plan, NULL);
        CHECK(has(pj, "\"blocked_dates\"") && has(pj, "PLAN-03 e2e v2"));  /* kept exactly, never rewritten */
        bbf_free(pj);
    }
    CHECK(has(H("server-head %s plan %s", email, plan), "\"rev\": 1"));  /* the server never received rev 2 */
    CHECK(cap_is("incompatible", "\"domain_version\":\"1.1.0\""));
    {
        char *sj = sync_json();
        CHECK(has(sj, "\"held_ops\":1") && has(sj, "\"capability\":\"incompatible\""));
        bbf_free(sj);
    }
    CHECK(has(SV("plan-put %s %s %s", port, email, plan), "\"status\": 422"));   /* negative control: what the hold prevents */

    /* ---------------------------------------------------------------- SE-04 */
    STEP("SE-04 restart: the durable record survives but establishes nothing; sign-in re-reads the server; still held");
    bbf_app_shutdown(g_app);
    CHECK(start_app(origin));
    CHECK(open_ws(ws1));
    CHECK(cap_is("unknown", "\"session\":false"));
    CHECK(ops_pending(plan) == 1);
    CHECK(sign_in(email));
    CHECK(cap_is("incompatible", "\"record\":\"bound\""));
    CHECK(round_() && ops_pending(plan) == 1);
    show("SE-04 after restart + round");

    /* ---------------------------------------------------------------- SE-05 */
    STEP("SE-05 failed capability negotiation: the server is unreachable; evidence invalidated, the op stays held and durable");
    SV("stop %s", port);
    {
        bbf_error e2;
        int rc = bb_online_sync_now(g_on, &e2);
        CHECK(rc == BBF_OK);
        idle(60000);
    }
    CHECK(cap_is("unknown", "\"record\":\"invalidated\"") && cap_is("unknown", "capabilities_failed"));
    CHECK(ops_pending(plan) == 1);
    show("SE-05 after the failed round");

    /* ---------------------------------------------------------------- SE-06 */
    STEP("SE-06 upgrade back to 1.2.0 on the same origin: the next round sends the held op; server head == local head");
    CHECK(has(SV("start current %s", port), "\"domain\": \"1.2.0\""));
    CHECK(round_());
    local_rev("plan", plan, &rev, sha);
    CHECK(rev == 2 && ops_pending(plan) == 0 && server_has(email, "plan", plan, 2, sha));
    CHECK(cap_is("compatible", "\"domain_version\":\"1.2.0\""));
    show("SE-06 after the upgrade round");

    /* ---------------------------------------------------------------- SE-07 */
    STEP("SE-07 workspace switching: the switched-to workspace starts unknown and is re-read for itself");
    CHECK(g_ctx->workspace_ops->create(g_ctx->workspace_ops->user, "Second workspace", ws2, &e) == BBF_OK);
    CHECK(open_ws(ws2));
    CHECK(cap_is("unknown", NULL));   /* nothing carried over from the first workspace */
    CHECK(idle(20000) && cap_is("compatible", "\"record\":\"bound\""));
    CHECK(open_ws(ws1));
    CHECK(cap_is("unknown", NULL));
    CHECK(idle(20000) && cap_is("compatible", "\"domain_version\":\"1.2.0\""));

    /* ---------------------------------------------------------------- SE-08 */
    STEP("SE-08 the same workspace on a second origin (a 1.1.0 server): held there, sent after returning to the 1.2.0 origin");
    g_ctx->account_ops->sign_out(g_ctx->account_ops->user, 1, &e);
    bbf_app_shutdown(g_app);
    CHECK(start_app(origin_b));
    CHECK(open_ws(ws1));               /* the workspace is open when the account signs in (its role comes from /me) */
    CHECK(cap_is("unknown", NULL));
    CHECK(sign_in(email));
    CHECK(round_());                   /* the explicit round resumes the signed-out workspace (product behaviour) */
    CHECK(cap_is("incompatible", origin_b) && cap_is("incompatible", "\"domain_version\":\"1.1.0\""));
    {
        bbf_rev_ref r3, rh;
        char *pj = bbf_entity_get_json(g_ctx->workspace, &g_ctx->scope, "plan", plan, NULL);
        BBF_STRUCT_INIT_HEADER(r3, bbf_rev_ref, 1);
        BBF_STRUCT_INIT_HEADER(rh, bbf_rev_ref, 1);
        rh.rev = jnum(pj, "rev");
        jstr(pj, "sha256", rh.sha256, sizeof rh.sha256);
        bbf_free(pj);
        memset(&e, 0, sizeof e);
        CHECK(bbf_entity_update(g_ctx->workspace, &g_ctx->scope, "plan", plan, rh.rev, rh.sha256, PLAN_V3, &r3, op, &e) == BBF_OK);
        if (e.code) printf("  plan update on the second origin: %s\n", e.message);
    }
    BBF_STRUCT_INIT_HEADER(rr, bbf_rev_ref, 1);
    CHECK(bbf_entity_create(g_ctx->workspace, &g_ctx->scope, "content_item", NULL, "{\"title\":\"ordinary three\",\"stage\":\"draft\"}", c3, &rr, op, &e) == BBF_OK);
    CHECK(round_());
    CHECK(ops_pending(plan) == 1 && ops_pending(c3) == 0);
    show("SE-08 on the second origin");
    g_ctx->account_ops->sign_out(g_ctx->account_ops->user, 1, &e);
    bbf_app_shutdown(g_app);
    CHECK(start_app(origin));
    CHECK(open_ws(ws1) && sign_in(email) && round_());
    local_rev("plan", plan, &rev, sha);
    CHECK(rev == 3 && ops_pending(plan) == 0 && server_has(email, "plan", plan, 3, sha));

    /* ---------------------------------------------------------------- SE-09 */
    STEP("SE-09 another account (another tenant) opens the workspace: the evidence never transfers");
    g_ctx->account_ops->sign_out(g_ctx->account_ops->user, 1, &e);
    CHECK(open_ws(ws1) && sign_in(email_b));
    CHECK(cap_is("unknown", "_mismatch"));
    show("SE-09 another account");
    g_ctx->account_ops->sign_out(g_ctx->account_ops->user, 1, &e);
    bbf_app_shutdown(g_app);
    SV("stop %s", port_b);
    bbf_rmtree(g_root);
    printf("e2e_sync_emit=checked steps=%d failures=%d\n", g_steps, bbf_t_fail);
    return CHECK_DONE("test_e2e_sync_emit");
}
