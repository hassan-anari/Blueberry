/* PH04-AB-M1 R2/R3: Agent Capability Bridge (desktop half) unit, storage and recovery tests.
 *
 *  R2  capability catalogue + policy filtering (engine gate) and its digest against the server's golden vectors;
 *      local-action digest agreement with the server (tests/fixtures/agent_bridge/local_action_golden.json, generated
 *      by tools/agent/bridge_golden.py from the server canonicalisation and checked by server/tests/
 *      test_m1_bridge_golden.py); tamper detection; account / device / workspace / brand / revision binding; gate
 *      refusals, expiry, confirmation; ledger persistence across close/reopen in the REAL workspace store; duplicate
 *      deliveries; uncertain outcomes; atomic revision/effect accounting (B3+B4 one transaction); EN/FA deterministic
 *      guidance and route consistency with the router.
 *  R3  a test-only fixture job (op "test.fixture_write": temp file -> verified final -> content revision) run through
 *      the existing Job Center (bbf_jobs), interrupted by a real child process exit at every boundary B0..B5 (and the
 *      store's own storage.tx.before_commit), then recovered: committed vs uncommitted effects, cancellation, never
 *      re-executed, reconciliation before any report, uncertain probe -> effect_unknown.
 * Storage parts need the real store (BB_FETCH_DEPS=ON); the stubs configuration runs everything else and says so.
 * No network, no provider, no engine. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bb_bridge.h"
#include "bb_agent.h"
#include "bb_ui_core.h"
#include "bbf_json.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); } } while (0)

static const char *g_self;

/* ================================================================ helpers */
static char *slurp(const char *path) {
    char *d = NULL;
    size_t n = 0;
    return bbf_read_file(path, &d, &n) == BBF_OK ? d : NULL;
}

/* minimal JSON helpers over the golden file (strings it holds are ASCII-safe or copied raw) */
static const char *find_after(const char *hay, const char *needle) {
    const char *p = hay ? strstr(hay, needle) : NULL;
    return p ? p + strlen(needle) : NULL;
}
/* copies the balanced JSON object starting at p ('{') into out */
static int copy_obj(const char *p, char *out, size_t cap) {
    int depth = 0, instr = 0;
    size_t k = 0;
    if (!p || *p != '{') return 0;
    for (; *p && k + 1 < cap; p++) {
        char ch = *p;
        out[k++] = ch;
        if (instr) { if (ch == '\\') { out[k++] = *++p; } else if (ch == '"') instr = 0; continue; }
        if (ch == '"') instr = 1;
        else if (ch == '{') depth++;
        else if (ch == '}' && --depth == 0) { out[k] = 0; return 1; }
    }
    return 0;
}
static int golden_request(const char *golden, const char *name, char *out, size_t cap) {
    char pat[128];
    const char *p;
    snprintf(pat, sizeof pat, "\"name\": \"%s\"", name);
    p = find_after(golden, pat);
    p = find_after(p, "\"request\": ");
    return copy_obj(p, out, cap);
}
static int golden_str(const char *obj, const char *key, char *out, size_t cap) {
    char pat[80];
    const char *p, *e;
    snprintf(pat, sizeof pat, "\"%s\": \"", key);
    p = find_after(obj, pat);
    if (!p || !(e = strchr(p, '"')) || (size_t)(e - p) >= cap) return 0;
    memcpy(out, p, (size_t)(e - p));
    out[e - p] = 0;
    return 1;
}
/* replace the first occurrence of a in s by b (in place, cap) */
static int replace1(char *s, size_t cap, const char *a, const char *b) {
    char *p = strstr(s, a), *tail;
    size_t la = strlen(a), lb = strlen(b);
    if (!p || strlen(s) - la + lb + 1 > cap) return 0;
    tail = (char *)malloc(strlen(p + la) + 1);
    strcpy(tail, p + la);
    memcpy(p, b, lb);
    strcpy(p + lb, tail);
    free(tail);
    return 1;
}

/* builds a LocalActionRequest with a digest over its complete identity (same member set as the server; JCS makes the
 * member order irrelevant). The golden test proves this canonicalisation equals the server's. */
static int make_request(char *out, size_t cap, const char *action_id, const char *ws, const char *brand, const char *account,
                        const char *device, const char *op, const char *args_json, const char *expires, const char *catalogue_digest) {
    char ident[4096], dg[65];
    int w = snprintf(ident, sizeof ident,
                     "{\"action_id\":\"%s\",\"run_id\":\"55555555-5555-4555-8555-555555555555\",\"scope\":{\"workspace_id\":\"%s\","
                     "\"brand_id\":\"%s\"},\"account_id\":\"%s\",\"device_id\":\"%s\",\"op\":\"%s\",\"op_version\":1,\"args\":%s,"
                     "\"inputs\":[],\"catalogue_digest\":\"%s\",\"policy_version\":\"m1.1\",\"expires_at\":\"%s\"}",
                     action_id, ws, brand, account, device, op, args_json, catalogue_digest, expires);
    if (w < 0 || (size_t)w >= sizeof ident || bb_ag_jcs_sha256(ident, strlen(ident), dg) != 0) return 0;
    ident[strlen(ident) - 1] = 0;
    w = snprintf(out, cap, "%s,\"conversation_id\":\"66666666-6666-4666-8666-666666666666\",\"requires_confirmation\":\"confirm\","
                           "\"digest\":\"%s\"}", ident, dg);
    return w > 0 && (size_t)w < cap;
}

#define ACC "77777777-7777-4777-8777-777777777777"
#define DEV "88888888-8888-4888-8888-888888888888"
#define GWS "22222222-2222-4222-8222-222222222222"
#define GBR "33333333-3333-4333-8333-333333333333"

static int caps_not_installed(void *u, const char *cap) { (void)u; (void)cap; return BBF_CAP_NOT_INSTALLED; }
static int caps_ready(void *u, const char *cap) { (void)u; (void)cap; return BBF_CAP_READY; }
static int caps_unknown(void *u, const char *cap) { (void)u; (void)cap; return -1; }

static bb_router g_router;
static int route_avail(void *u, const char *route_id) {
    bbf_route_info ri;
    int i = bb_router_find_id(route_id);
    (void)u;
    memset(&ri, 0, sizeof ri);
    ri.abi = 1;
    ri.size = sizeof ri;
    if (!(i >= 0 && bb_router_route_info(&g_router, i, &ri) == BBF_OK && ri.state == BBF_ROUTE_AVAILABLE)) return 0;
    return bb_router_route_needs_param(i) ? 2 : 1;   /* as the product (bb_shell_agent.c ctl_route_available) */
}
/* PH04-AB-INT02 (IP-3): the unavailable-route fixture is ANL-03 (analytics/review). A later integration that
 * implements it must pick another unavailable route rather than let the refusal tests drift silently. */
/* PH08-ANL-I01 implements ANL-03: the refusal fixtures use AUTO-01 (Automation, a later phase), as IP-3 anticipated */
static int unavailable_fixture_ok(void) {
    int i = bb_router_find_id("AUTO-01");
    if (i >= 0 && g_router.state[i] == BBF_ROUTE_NOT_IMPLEMENTED) return 1;
    fprintf(stderr, "AUTO-01 is no longer NOT_IMPLEMENTED: pick another unavailable route for the refusal fixtures\n");
    return 0;
}

/* ================================================================ R2: catalogue and policy filtering */
static void test_catalogue(const char *golden) {
    bb_br_catalogue_in in;
    bb_br_catalogue c, c2;
    char js[4096], want[65];
    const bb_br_op_state *s;
    memset(&in, 0, sizeof in);
    in.navigation_ready = 1;
    in.cap_state = caps_not_installed;
    CHECK(bb_br_catalogue_build(&in, &c) == BBF_OK);
    CHECK(golden_str(find_after(golden, "\"m1_default\": "), "digest", want, sizeof want));
    CHECK(!strcmp(c.digest, want));                                       /* desktop == server canonicalisation */
    CHECK((s = bb_br_catalogue_find(&c, "ui.navigate")) != NULL && !strcmp(s->state, "ready"));
    /* navigation unavailable */
    in.navigation_ready = 0;
    CHECK(bb_br_catalogue_build(&in, &c2) == BBF_OK);
    CHECK(golden_str(find_after(golden, "\"m1_navigation_unavailable\": "), "digest", want, sizeof want));
    CHECK(!strcmp(c2.digest, want));
    CHECK(!strcmp(bb_br_catalogue_find(&c2, "ui.navigate")->reason, "navigation_unavailable"));
    /* policy filtering: an installed + READY engine module is still blocked while the engine gate is closed (M1) */
    in.navigation_ready = 1;
    in.cap_state = caps_ready;
    in.engine_gate_open = 0;
    CHECK(bb_br_catalogue_build(&in, &c2) == BBF_OK);
    s = bb_br_catalogue_find(&c2, "asr.transcribe");
    CHECK(s && !strcmp(s->state, "blocked") && !strcmp(s->reason, "engine_activation_gate"));
    {
        int i, ready = 0;
        for (i = 0; i < c2.nops; i++) if (!strcmp(c2.ops[i].state, "ready")) ready++;
        CHECK(ready == 1);                                                 /* only ui.navigate */
    }
    CHECK(strcmp(c2.digest, c.digest) != 0);                               /* state change => new digest */
    /* unknown capability state never reads as ready */
    in.cap_state = caps_unknown;
    CHECK(bb_br_catalogue_build(&in, &c2) == BBF_OK);
    CHECK(!strcmp(bb_br_catalogue_find(&c2, "render.export")->state, "not_installed"));
    in.cap_state = NULL;
    CHECK(bb_br_catalogue_build(&in, &c2) == BBF_OK && !strcmp(c2.digest, c.digest));
    /* snapshot JSON + send context */
    CHECK(bb_br_catalogue_json(&c, js, sizeof js) == BBF_OK);
    CHECK(strstr(js, c.digest) != NULL && strstr(js, "\"policy_version\":\"m1.1\"") != NULL);
    CHECK(bb_br_catalogue_json(&c, js, 64) != BBF_OK);
    CHECK(bb_br_send_context_json("SET-02", &c, DEV, js, sizeof js) == BBF_OK);
    CHECK(strstr(js, "\"surface\":{\"route_id\":\"SET-02\"") && strstr(js, "\"device\":{\"device_id\":\"" DEV "\"}"));
    CHECK(bb_br_send_context_json("bogus", &c, DEV, js, sizeof js) == BBF_OK && strstr(js, "\"surface\":null"));
    CHECK(bb_br_send_context_json("SET-02", &c, "not-a-uuid", js, sizeof js) != BBF_OK);
}

/* ================================================================ R2: digest agreement, binding, gate */
static void test_digest_and_gate(const char *golden) {
    static const char *const names[] = { "contract_example_plan04", "settings_no_params", "persian_anchor_and_rev",
                                         "fractional_expiry_and_inputs", "refuse_policy_old", "refuse_engine_op",
                                         "refuse_bad_route", "available_set02" };
    char js[8192], dg[65];
    bb_br_request r;
    bbf_error e;
    bb_br_catalogue_in in;
    bb_br_catalogue cat;
    bb_br_local_ctx c;
    size_t i;
    memset(&in, 0, sizeof in);
    in.navigation_ready = 1;
    in.cap_state = caps_not_installed;
    bb_br_catalogue_build(&in, &cat);
    for (i = 0; i < sizeof names / sizeof names[0]; i++) {
        CHECK(golden_request(golden, names[i], js, sizeof js));
        CHECK(golden_str(js, "digest", dg, sizeof dg));
        memset(&e, 0, sizeof e);
        CHECK(bb_br_request_parse(js, strlen(js), &r, &e) == BBF_OK);       /* recomputed == server digest */
        if (e.code) fprintf(stderr, "  %s: %s\n", names[i], e.message);
        CHECK(!strcmp(r.digest, dg));
        bb_br_request_free(&r);
    }
    /* Persian members parsed exactly; fractional expiry kept to the millisecond */
    golden_request(golden, "persian_anchor_and_rev", js, sizeof js);
    CHECK(bb_br_request_parse(js, strlen(js), &r, &e) == BBF_OK);
    CHECK(r.param_rev == 7 && !strcmp(r.route_id, "SUB-02") && !strcmp(r.focus_anchor, "بخش‌ها/€"));
    bb_br_request_free(&r);
    golden_request(golden, "fractional_expiry_and_inputs", js, sizeof js);
    CHECK(bb_br_request_parse(js, strlen(js), &r, &e) == BBF_OK);
    CHECK(r.expires_unix_ms % 1000 == 250);
    bb_br_request_free(&r);
    /* tampering anywhere in the identity is detected */
    golden_request(golden, "available_set02", js, sizeof js);
    CHECK(replace1(js, sizeof js, "\"SET-02\"", "\"SET-01\""));
    CHECK(bb_br_request_parse(js, strlen(js), &r, &e) == BBF_E_VERIFY);
    bb_br_request_free(&r);
    golden_request(golden, "available_set02", js, sizeof js);
    CHECK(replace1(js, sizeof js, ACC, "77777777-7777-4777-8777-777777777778"));
    CHECK(bb_br_request_parse(js, strlen(js), &r, &e) == BBF_E_VERIFY);
    bb_br_request_free(&r);
    golden_request(golden, "available_set02", js, sizeof js);
    CHECK(replace1(js, sizeof js, "\"requires_confirmation\": \"confirm\"", "\"requires_confirmation\": \"maybe\""));
    CHECK(bb_br_request_parse(js, strlen(js), &r, &e) == BBF_E_FORMAT);  /* closed enum */
    bb_br_request_free(&r);
    CHECK(bb_br_request_parse("{}", 2, &r, &e) == BBF_E_FORMAT);
    CHECK(bb_br_request_parse("[", 1, &r, &e) == BBF_E_FORMAT);

    /* gate: binding to account, device, workspace, brand; expiry; policy; catalogue; op; route availability */
    golden_request(golden, "available_set02", js, sizeof js);
    CHECK(bb_br_request_parse(js, strlen(js), &r, &e) == BBF_OK);
    memset(&c, 0, sizeof c);
    strcpy(c.account_id, ACC); strcpy(c.device_id, DEV); strcpy(c.workspace_id, GWS); strcpy(c.brand_id, GBR);
    c.catalogue = &cat;
    c.advertised_digest = r.catalogue_digest;
    c.now_unix_ms = r.expires_unix_ms - 1000;
    c.route_available = route_avail;
    CHECK(!strcmp(bb_br_gate(&r, &c), ""));
    strcpy(c.account_id, "77777777-7777-4777-8777-777777777778");
    CHECK(!strcmp(bb_br_gate(&r, &c), "account_mismatch"));
    strcpy(c.account_id, ACC); strcpy(c.device_id, "88888888-8888-4888-8888-888888888889");
    CHECK(!strcmp(bb_br_gate(&r, &c), "device_mismatch"));
    strcpy(c.device_id, DEV); strcpy(c.workspace_id, "22222222-2222-4222-8222-222222222223");
    CHECK(!strcmp(bb_br_gate(&r, &c), "scope_changed"));
    strcpy(c.workspace_id, GWS); strcpy(c.brand_id, "33333333-3333-4333-8333-333333333334");
    CHECK(!strcmp(bb_br_gate(&r, &c), "scope_changed"));
    strcpy(c.brand_id, GBR);
    c.now_unix_ms = r.expires_unix_ms;
    CHECK(!strcmp(bb_br_gate(&r, &c), "expired"));
    c.now_unix_ms = r.expires_unix_ms - 1;
    c.advertised_digest = "0000000000000000000000000000000000000000000000000000000000000000";
    CHECK(!strcmp(bb_br_gate(&r, &c), "catalogue_changed"));
    c.advertised_digest = r.catalogue_digest;
    CHECK(!strcmp(bb_br_gate(NULL, &c), "invalid_args"));
    bb_br_request_free(&r);
    /* PH04-AB-INT02 (IP-4): PLAN-04 (work/content/:id) is AVAILABLE in the integrated build, but M1 navigation passes
     * no identity to the router and the guide admits no such screen (owner-gated): the contract example (with an id)
     * stays truthfully not available, never a fake screen */
    golden_request(golden, "contract_example_plan04", js, sizeof js);
    CHECK(bb_br_request_parse(js, strlen(js), &r, &e) == BBF_OK);
    c.now_unix_ms = r.expires_unix_ms - 1;
    CHECK(route_avail(NULL, "PLAN-04") == 2);
    CHECK(!strcmp(bb_br_gate(&r, &c), "route_not_available"));
    bb_br_request_free(&r);
    golden_request(golden, "refuse_policy_old", js, sizeof js);
    CHECK(bb_br_request_parse(js, strlen(js), &r, &e) == BBF_OK);
    CHECK(!strcmp(bb_br_gate(&r, &c), "policy_changed"));
    bb_br_request_free(&r);
    golden_request(golden, "refuse_engine_op", js, sizeof js);
    CHECK(bb_br_request_parse(js, strlen(js), &r, &e) == BBF_OK);
    CHECK(!strcmp(bb_br_gate(&r, &c), "op_not_ready"));
    bb_br_request_free(&r);
    golden_request(golden, "refuse_bad_route", js, sizeof js);
    CHECK(bb_br_request_parse(js, strlen(js), &r, &e) == BBF_OK);
    CHECK(!strcmp(bb_br_gate(&r, &c), "invalid_args"));
    bb_br_request_free(&r);
    /* the Agent model reads a local_action block and keeps the request exactly as received for the bridge */
    {
        char blk[9000];
        bb_ag_block b;
        golden_request(golden, "available_set02", js, sizeof js);
        snprintf(blk, sizeof blk, "{\"block_id\":\"aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa\",\"kind\":\"local_action\",\"ordinal\":1,"
                 "\"revision\":1,\"required\":true,\"state\":\"complete\",\"fallback_text\":\"Open settings\",\"payload\":"
                 "{\"request\":%s,\"display_name\":{\"en\":\"Open Settings\",\"fa\":\"باز کردن تنظیمات\"}}}", js);
        memset(&b, 0, sizeof b);
        CHECK(bb_ag_parse_block(blk, strlen(blk), &b) == 0 && b.kind == BB_AGK_LOCAL_ACTION && b.schema_ok);
        CHECK(!strcmp(b.la_op, "ui.navigate") && !strcmp(b.la_name_fa, "باز کردن تنظیمات"));
        CHECK(b.la_request && bb_br_request_parse(b.la_request, b.la_request_len, &r, &e) == BBF_OK);   /* digest intact */
        bb_br_request_free(&r);
        {
            bb_ag_block c;
            CHECK(bb_ag_block_copy(&c, &b) == 0 && c.la_request != b.la_request && !strcmp(c.la_request, b.la_request));
            bb_ag_block_free(&c);
        }
        CHECK(bb_ag_block_disposition(&b) == 0);
        bb_ag_block_free(&b);
    }
    /* bodies */
    {
        char body[512];
        CHECK(bb_br_outcome_body("ab", DEV, 0, "refused", "{}", "expired", body, sizeof body) == BBF_OK);
        CHECK(strstr(body, "\"attempt_no\":1") && strstr(body, "\"error_code\":\"expired\""));
        CHECK(bb_br_outcome_body("ab", DEV, 2, "succeeded", NULL, NULL, body, sizeof body) == BBF_OK);
        CHECK(strstr(body, "\"error_code\":null") && strstr(body, "\"summary\":{}"));
    }
}

/* ================================================================ in-memory store (portable ledger tests) */
#define MEM_MAX 160
typedef struct mem_store { char *k[MEM_MAX], *v[MEM_MAX]; int n, depth, fail_set; char *snap_k[MEM_MAX], *snap_v[MEM_MAX]; int snap_n; } mem_store;
static char *dupz(const char *s) { char *d = (char *)malloc(strlen(s) + 1); strcpy(d, s); return d; }
static char *m_get(void *u, const char *key) {
    mem_store *m = (mem_store *)u;
    int i;
    for (i = 0; i < m->n; i++) if (!strcmp(m->k[i], key)) return dupz(m->v[i]);
    return NULL;
}
static int m_set(void *u, const char *key, const char *value) {
    mem_store *m = (mem_store *)u;
    int i;
    if (m->fail_set) return BBF_E_IO;
    for (i = 0; i < m->n; i++) if (!strcmp(m->k[i], key)) { free(m->v[i]); m->v[i] = dupz(value); return BBF_OK; }
    if (m->n >= MEM_MAX) return BBF_E_IO;
    m->k[m->n] = dupz(key);
    m->v[m->n++] = dupz(value);
    return BBF_OK;
}
static void m_free_snap(mem_store *m) { int i; for (i = 0; i < m->snap_n; i++) { free(m->snap_k[i]); free(m->snap_v[i]); } m->snap_n = 0; }
static int m_begin(void *u) {
    mem_store *m = (mem_store *)u;
    int i;
    if (m->depth++ == 0) { for (i = 0; i < m->n; i++) { m->snap_k[i] = dupz(m->k[i]); m->snap_v[i] = dupz(m->v[i]); } m->snap_n = m->n; }
    return BBF_OK;
}
static int m_commit(void *u) { mem_store *m = (mem_store *)u; if (--m->depth == 0) m_free_snap(m); return BBF_OK; }
static int m_rollback(void *u) {
    mem_store *m = (mem_store *)u;
    int i;
    if (--m->depth == 0) {
        for (i = 0; i < m->n; i++) { free(m->k[i]); free(m->v[i]); }
        for (i = 0; i < m->snap_n; i++) { m->k[i] = m->snap_k[i]; m->v[i] = m->snap_v[i]; }
        m->n = m->snap_n;
        m->snap_n = 0;
    }
    return BBF_OK;
}
static void mem_init(mem_store *m, bb_br_store *s) {
    memset(m, 0, sizeof *m);
    s->user = m; s->get = m_get; s->set = m_set; s->begin = m_begin; s->commit = m_commit; s->rollback = m_rollback;
}
static void mem_free(mem_store *m) { int i; for (i = 0; i < m->n; i++) { free(m->k[i]); free(m->v[i]); } m_free_snap(m); }

static void action_id_n(char out[37], int n) { snprintf(out, 37, "44444444-4444-4444-8444-%012d", n); }

static int probe_committed(void *u, const bb_br_record *r) { (void)u; (void)r; return 1; }
static int probe_absent(void *u, const bb_br_record *r) { (void)u; (void)r; return 0; }

static void test_ledger_memory(void) {
    mem_store m;
    bb_br_store s;
    bb_br_request r, r2;
    bb_br_record rec;
    bbf_error e;
    char js[4096], id[37], ids[BB_BR_LEDGER_MAX][37], body[512];
    int existing = -1, i;
    mem_init(&m, &s);
    action_id_n(id, 1);
    CHECK(make_request(js, sizeof js, id, GWS, GBR, ACC, DEV, "ui.navigate", "{\"route_id\":\"SET-02\",\"params\":{}}",
                       "2030-01-01T00:00:00Z", "aa"));
    CHECK(bb_br_request_parse(js, strlen(js), &r, &e) == BBF_OK);
    CHECK(bb_br_ledger_receive(&s, &r, &existing, &e) == BBF_OK && existing == 0);
    CHECK(bb_br_ledger_receive(&s, &r, &existing, &e) == BBF_OK && existing == 1);   /* duplicate delivery */
    CHECK(bb_br_ledger_get(&s, id, &rec) == BBF_OK && rec.state == BB_BRL_RECEIVED && !strcmp(rec.device_id, DEV));
    CHECK(bb_br_ledger_ids(&s, ids, BB_BR_LEDGER_MAX) == 1);
    /* the same id from another account: refused without disclosure; with another digest: refused */
    CHECK(make_request(js, sizeof js, id, GWS, GBR, "77777777-7777-4777-8777-777777777778", DEV, "ui.navigate",
                       "{\"route_id\":\"SET-02\",\"params\":{}}", "2030-01-01T00:00:00Z", "aa"));
    CHECK(bb_br_request_parse(js, strlen(js), &r2, &e) == BBF_OK);
    CHECK(bb_br_ledger_receive(&s, &r2, &existing, &e) == BBF_E_NOT_FOUND);
    bb_br_request_free(&r2);
    CHECK(make_request(js, sizeof js, id, GWS, GBR, ACC, DEV, "ui.navigate", "{\"route_id\":\"SET-01\",\"params\":{}}",
                       "2030-01-01T00:00:00Z", "aa"));
    CHECK(bb_br_request_parse(js, strlen(js), &r2, &e) == BBF_OK);
    CHECK(bb_br_ledger_receive(&s, &r2, &existing, &e) == BBF_E_VERIFY);
    bb_br_request_free(&r2);
    /* transitions: no skipping DISPATCHING, terminal is final, outcome body truthfully names the state */
    CHECK(bb_br_ledger_set(&s, id, BB_BRL_SUCCEEDED, "", &e) == BBF_E_STATE);
    CHECK(bb_br_ledger_set(&s, id, BB_BRL_PENDING, "", &e) == BBF_OK);
    CHECK(bb_br_ledger_set(&s, id, BB_BRL_DISPATCHING, "", &e) == BBF_OK);
    CHECK(bb_br_ledger_get(&s, id, &rec) == BBF_OK && rec.attempt == 1);
    CHECK(bb_br_record_outcome_body(&rec, body, sizeof body) == BBF_E_STATE);   /* nothing to report mid-flight */
    /* interrupted with no evidence => effect_unknown (never "failed", never re-run) */
    CHECK(bb_br_ledger_reconcile(&s, NULL, NULL) == 1);
    CHECK(bb_br_ledger_get(&s, id, &rec) == BBF_OK && rec.state == BB_BRL_EFFECT_UNKNOWN && !strcmp(rec.error, "interrupted"));
    CHECK(bb_br_record_outcome_body(&rec, body, sizeof body) == BBF_OK && strstr(body, "\"state\":\"effect_unknown\""));
    CHECK(bb_br_ledger_set(&s, id, BB_BRL_DISPATCHING, "", &e) == BBF_E_STATE);    /* no automatic replay */
    CHECK(bb_br_ledger_reconcile(&s, probe_committed, NULL) == 0);                 /* only DISPATCHING is reconciled */
    CHECK(bb_br_ledger_set(&s, id, BB_BRL_SUCCEEDED, "", &e) == BBF_OK);           /* later proof resolves it */
    CHECK(bb_br_ledger_set(&s, id, BB_BRL_FAILED, "x", &e) == BBF_E_STATE);
    CHECK(bb_br_ledger_get(&s, id, &rec) == BBF_OK);
    CHECK(bb_br_record_outcome_body(&rec, body, sizeof body) == BBF_OK);
    CHECK(strstr(body, "\"summary\":{\"route_id\":\"SET-02\",\"navigated\":true}") && strstr(body, "\"error_code\":null"));
    CHECK(bb_br_ledger_mark(&s, id, 1, 1) == BBF_OK);
    bb_br_request_free(&r);
    /* bounded ledger: unreported records are never evicted; a full ledger refuses; reported terminal ones make room */
    for (i = 2; i <= BB_BR_LEDGER_MAX; i++) {
        action_id_n(id, i);
        make_request(js, sizeof js, id, GWS, GBR, ACC, DEV, "ui.navigate", "{\"route_id\":\"SET-02\",\"params\":{}}",
                     "2030-01-01T00:00:00Z", "aa");
        bb_br_request_parse(js, strlen(js), &r, &e);
        CHECK(bb_br_ledger_receive(&s, &r, &existing, &e) == BBF_OK);
        bb_br_request_free(&r);
    }
    action_id_n(id, 9001);
    make_request(js, sizeof js, id, GWS, GBR, ACC, DEV, "ui.navigate", "{\"route_id\":\"SET-02\",\"params\":{}}",
                 "2030-01-01T00:00:00Z", "aa");
    bb_br_request_parse(js, strlen(js), &r, &e);
    CHECK(bb_br_ledger_receive(&s, &r, &existing, &e) == BBF_OK);   /* evicts #1 (terminal + reported) */
    action_id_n(id, 1);
    CHECK(bb_br_ledger_get(&s, id, &rec) == BBF_OK);                /* row kept as history */
    CHECK(bb_br_ledger_ids(&s, ids, BB_BR_LEDGER_MAX) == BB_BR_LEDGER_MAX);
    for (i = 0; i < BB_BR_LEDGER_MAX; i++) CHECK(strcmp(ids[i], id) != 0);
    bb_br_request_free(&r);
    action_id_n(id, 9002);
    make_request(js, sizeof js, id, GWS, GBR, ACC, DEV, "ui.navigate", "{\"route_id\":\"SET-02\",\"params\":{}}",
                 "2030-01-01T00:00:00Z", "aa");
    bb_br_request_parse(js, strlen(js), &r, &e);
    CHECK(bb_br_ledger_receive(&s, &r, &existing, &e) == BBF_E_BUSY);  /* all 64 unreported: refuse, never evict */
    CHECK(bb_br_ledger_get(&s, id, &rec) == BBF_E_NOT_FOUND);          /* and the refused row was rolled back */
    bb_br_request_free(&r);
    /* a failed write leaves nothing behind */
    m.fail_set = 1;
    action_id_n(id, 9003);
    make_request(js, sizeof js, id, GWS, GBR, ACC, DEV, "ui.navigate", "{\"route_id\":\"SET-02\",\"params\":{}}",
                 "2030-01-01T00:00:00Z", "aa");
    bb_br_request_parse(js, strlen(js), &r, &e);
    CHECK(bb_br_ledger_receive(&s, &r, &existing, &e) != BBF_OK);
    m.fail_set = 0;
    CHECK(bb_br_ledger_get(&s, id, &rec) == BBF_E_NOT_FOUND);
    bb_br_request_free(&r);
    (void)probe_absent;
    mem_free(&m);
}

/* PH04-AB-INT01 (QA-M1-D01): an unreadable / corrupt ledger row is neither absent nor evictable. Pre-fix, receive wrote
 * a fresh RECEIVED row over a corrupt DISPATCHING row (so the action could be confirmed and dispatched again) and
 * index_add evicted a corrupt row from a full ledger. Both now fail closed; the stored bytes are never rewritten. */
static int d01_receive(bb_br_store *s, const char *id, int *existing, bbf_error *e) {
    char js[4096];
    bb_br_request r;
    int rc;
    if (!make_request(js, sizeof js, id, GWS, GBR, ACC, DEV, "ui.navigate", "{\"route_id\":\"SET-02\",\"params\":{}}",
                      "2030-01-01T00:00:00Z", "aa")) return -999;
    if (bb_br_request_parse(js, strlen(js), &r, e) != BBF_OK) return -998;
    rc = bb_br_ledger_receive(s, &r, existing, e);
    bb_br_request_free(&r);
    return rc;
}
static int d01_has_id(bb_br_store *s, const char *id) {
    char ids[BB_BR_LEDGER_MAX][37];
    int n = bb_br_ledger_ids(s, ids, BB_BR_LEDGER_MAX), i;
    for (i = 0; i < n; i++) if (!strcmp(ids[i], id)) return 1;
    return 0;
}
static void test_ledger_unreadable_row(void) {
    static const char *const corrupt[] = {
        /* truncated mid-write: a DISPATCHING row that no longer parses */
        "{\"v\":2,\"action_id\":\"@ID@\",\"account_id\":\"" ACC "\",\"state\":\"dispatching\",\"attempt\":1,\"rep",
        /* parses, but the state is unknown */
        "{\"v\":2,\"action_id\":\"@ID@\",\"account_id\":\"" ACC "\",\"digest\":\"aa\",\"state\":\"dispatch?ng\",\"attempt\":1}",
        /* not JSON at all */
        "\x01\x02garbage @ID@",
    };
    mem_store m;
    bb_br_store s;
    bb_br_record rec;
    bbf_error e;
    char id[37], key[64], v[900], idx_before[(BB_BR_LEDGER_MAX + 1) * 40 + 8], *now, *idx;
    int k, i, existing;
    for (k = 0; k < (int)(sizeof corrupt / sizeof corrupt[0]); k++) {
        mem_init(&m, &s);
        action_id_n(id, 500 + k);
        /* a real row first (indexed), then corrupt its bytes on "disk" */
        CHECK(d01_receive(&s, id, &existing, &e) == BBF_OK && existing == 0);
        CHECK(bb_br_ledger_set(&s, id, BB_BRL_PENDING, "", &e) == BBF_OK && bb_br_ledger_set(&s, id, BB_BRL_DISPATCHING, "", &e) == BBF_OK);
        snprintf(key, sizeof key, "agent.la/%s", id);
        snprintf(v, sizeof v, "%s", corrupt[k]);
        CHECK(replace1(v, sizeof v, "@ID@", id));
        CHECK(s.set(s.user, key, v) == BBF_OK);
        CHECK(bb_br_ledger_get(&s, id, &rec) != BBF_OK && bb_br_ledger_get(&s, id, &rec) != BBF_E_NOT_FOUND);
        idx = s.get(s.user, "agent.la.index");
        snprintf(idx_before, sizeof idx_before, "%s", idx ? idx : "");
        free(idx);
        /* re-delivery of the same id: refused, never "existing", never a fresh RECEIVED row */
        existing = -1;
        CHECK(d01_receive(&s, id, &existing, &e) == BBF_E_FORMAT && existing == 0);
        now = s.get(s.user, key);
        CHECK(now && !strcmp(now, v));   /* bytes untouched */
        free(now);
        CHECK(bb_br_ledger_get(&s, id, &rec) != BBF_OK);
        /* it cannot be confirmed, moved or executed either */
        CHECK(bb_br_ledger_set(&s, id, BB_BRL_PENDING, "", &e) != BBF_OK);
        CHECK(bb_br_ledger_set(&s, id, BB_BRL_DISPATCHING, "", &e) != BBF_OK);
        CHECK(bb_br_ledger_reconcile(&s, probe_committed, NULL) == 0);
        now = s.get(s.user, key);
        CHECK(now && !strcmp(now, v));
        free(now);
        idx = s.get(s.user, "agent.la.index");
        CHECK(idx && !strcmp(idx, idx_before));
        free(idx);
        mem_free(&m);
    }
    /* bounded index: a corrupt row is never the eviction victim */
    mem_init(&m, &s);
    for (i = 1; i <= BB_BR_LEDGER_MAX; i++) {
        action_id_n(id, 600 + i);
        CHECK(d01_receive(&s, id, &existing, &e) == BBF_OK);
    }
    action_id_n(id, 601);                       /* the oldest row (first eviction candidate) is corrupted */
    snprintf(key, sizeof key, "agent.la/%s", id);
    snprintf(v, sizeof v, "%s", corrupt[0]);
    CHECK(replace1(v, sizeof v, "@ID@", id));
    CHECK(s.set(s.user, key, v) == BBF_OK);
    action_id_n(id, 9101);
    CHECK(d01_receive(&s, id, &existing, &e) == BBF_E_BUSY);   /* every other row unreported: refuse, never evict the corrupt one */
    action_id_n(id, 601);
    CHECK(d01_has_id(&s, id));
    /* one readable row becomes terminal + reported: that one (not the corrupt, older one) makes room */
    action_id_n(id, 602);
    CHECK(bb_br_ledger_set(&s, id, BB_BRL_CANCELLED, "user_cancelled", &e) == BBF_OK && bb_br_ledger_mark(&s, id, 1, 1) == BBF_OK);
    action_id_n(id, 9102);
    CHECK(d01_receive(&s, id, &existing, &e) == BBF_OK && existing == 0);
    CHECK(d01_has_id(&s, id));
    action_id_n(id, 602);
    CHECK(!d01_has_id(&s, id));
    action_id_n(id, 601);
    CHECK(d01_has_id(&s, id));
    now = s.get(s.user, key);
    CHECK(now && !strcmp(now, v));
    free(now);
    mem_free(&m);
    printf("ledger_unreadable_row=checked\n");
}

/* ================================================================ confirmation / cancellation / execution (memory) */
typedef struct nav_fx { int navigated, fail; } nav_fx;
static int nav_commit(void *u, const bb_br_request *r, int64_t *rev, bbf_error *err) {
    nav_fx *f = (nav_fx *)u;
    (void)r; (void)err;
    *rev = 0;
    if (f->fail) return BBF_E_STATE;
    f->navigated++;
    return BBF_OK;
}
static void test_confirm_execute_memory(void) {
    mem_store m;
    bb_br_store s;
    bb_br_request r;
    bb_br_record rec;
    bb_br_catalogue_in in;
    bb_br_catalogue cat;
    bb_br_local_ctx c;
    bb_br_effect fx;
    nav_fx nf;
    bbf_error e;
    bb_br_lstate fin;
    char js[4096], id[37];
    int existing;
    mem_init(&m, &s);
    memset(&in, 0, sizeof in);
    in.navigation_ready = 1;
    bb_br_catalogue_build(&in, &cat);
    memset(&c, 0, sizeof c);
    strcpy(c.account_id, ACC); strcpy(c.device_id, DEV); strcpy(c.workspace_id, GWS); strcpy(c.brand_id, GBR);
    c.catalogue = &cat; c.advertised_digest = cat.digest; c.route_available = route_avail;
    memset(&nf, 0, sizeof nf);
    memset(&fx, 0, sizeof fx);
    fx.user = &nf; fx.commit = nav_commit;
    /* happy path: received -> confirmed -> executed exactly once */
    action_id_n(id, 101);
    make_request(js, sizeof js, id, GWS, GBR, ACC, DEV, "ui.navigate", "{\"route_id\":\"SET-02\",\"params\":{}}",
                 "2030-01-01T00:00:00Z", cat.digest);
    CHECK(bb_br_request_parse(js, strlen(js), &r, &e) == BBF_OK);
    c.now_unix_ms = r.expires_unix_ms - 60000;
    CHECK(bb_br_ledger_receive(&s, &r, &existing, &e) == BBF_OK);
    CHECK(bb_br_execute(&s, &r, &c, &fx, NULL, &fin, &e) == BBF_E_STATE && nf.navigated == 0);   /* needs confirmation */
    CHECK(bb_br_confirm(&s, &r, &c, &e) == BBF_OK);
    CHECK(bb_br_execute(&s, &r, &c, &fx, NULL, &fin, &e) == BBF_OK && fin == BB_BRL_SUCCEEDED && nf.navigated == 1);
    CHECK(bb_br_execute(&s, &r, &c, &fx, NULL, &fin, &e) == BBF_E_STATE && nf.navigated == 1);   /* never twice */
    CHECK(bb_br_cancel(&s, id, &e) == BBF_E_STATE);
    bb_br_request_free(&r);
    /* expired between confirmation and execution: timed_out, not executed */
    action_id_n(id, 102);
    make_request(js, sizeof js, id, GWS, GBR, ACC, DEV, "ui.navigate", "{\"route_id\":\"SET-02\",\"params\":{}}",
                 "2030-01-01T00:00:00Z", cat.digest);
    bb_br_request_parse(js, strlen(js), &r, &e);
    bb_br_ledger_receive(&s, &r, &existing, &e);
    CHECK(bb_br_confirm(&s, &r, &c, &e) == BBF_OK);
    c.now_unix_ms = r.expires_unix_ms + 1;
    CHECK(bb_br_execute(&s, &r, &c, &fx, NULL, &fin, &e) == BBF_OK && fin == BB_BRL_TIMED_OUT && nf.navigated == 1);
    CHECK(bb_br_ledger_get(&s, id, &rec) == BBF_OK && !strcmp(rec.error, "expired"));
    bb_br_request_free(&r);
    /* confirmation after expiry: refused at confirmation */
    action_id_n(id, 103);
    make_request(js, sizeof js, id, GWS, GBR, ACC, DEV, "ui.navigate", "{\"route_id\":\"SET-02\",\"params\":{}}",
                 "2030-01-01T00:00:00Z", cat.digest);
    bb_br_request_parse(js, strlen(js), &r, &e);
    bb_br_ledger_receive(&s, &r, &existing, &e);
    CHECK(bb_br_confirm(&s, &r, &c, &e) == BBF_E_FORBIDDEN);
    CHECK(bb_br_ledger_get(&s, id, &rec) == BBF_OK && rec.state == BB_BRL_TIMED_OUT);
    bb_br_request_free(&r);
    /* unavailable route refused at confirmation (AUTO-01 since PH08-ANL-I01; was ANL-03, IP-3) */
    c.now_unix_ms = 0;
    CHECK(unavailable_fixture_ok());
    action_id_n(id, 104);
    make_request(js, sizeof js, id, GWS, GBR, ACC, DEV, "ui.navigate", "{\"route_id\":\"AUTO-01\",\"params\":{}}",
                 "2030-01-01T00:00:00Z", cat.digest);
    bb_br_request_parse(js, strlen(js), &r, &e);
    bb_br_ledger_receive(&s, &r, &existing, &e);
    CHECK(bb_br_confirm(&s, &r, &c, &e) == BBF_E_FORBIDDEN);
    CHECK(bb_br_ledger_get(&s, id, &rec) == BBF_OK && rec.state == BB_BRL_REFUSED && !strcmp(rec.error, "route_not_available"));
    bb_br_request_free(&r);
    /* PH04-AB-INT02 (IP-4): PLAN-04 without an id is a parameter error, refused at confirmation, never navigated */
    action_id_n(id, 110);
    make_request(js, sizeof js, id, GWS, GBR, ACC, DEV, "ui.navigate", "{\"route_id\":\"PLAN-04\",\"params\":{}}",
                 "2030-01-01T00:00:00Z", cat.digest);
    bb_br_request_parse(js, strlen(js), &r, &e);
    bb_br_ledger_receive(&s, &r, &existing, &e);
    {
        int nav0 = nf.navigated;
        CHECK(bb_br_confirm(&s, &r, &c, &e) == BBF_E_FORBIDDEN);
        CHECK(bb_br_ledger_get(&s, id, &rec) == BBF_OK && rec.state == BB_BRL_REFUSED && !strcmp(rec.error, "invalid_args"));
        CHECK(nf.navigated == nav0);
    }
    bb_br_request_free(&r);
    /* PH04-AB-INT02 (IP-4): a newly available route without parameters (PLAN-01 Content Board) confirms and navigates
     * exactly once */
    action_id_n(id, 111);
    make_request(js, sizeof js, id, GWS, GBR, ACC, DEV, "ui.navigate", "{\"route_id\":\"PLAN-01\",\"params\":{}}",
                 "2030-01-01T00:00:00Z", cat.digest);
    CHECK(bb_br_request_parse(js, strlen(js), &r, &e) == BBF_OK);
    CHECK(bb_br_ledger_receive(&s, &r, &existing, &e) == BBF_OK);
    {
        int nav0 = nf.navigated;
        CHECK(route_avail(NULL, "PLAN-01") == 1);
        CHECK(bb_br_confirm(&s, &r, &c, &e) == BBF_OK);
        CHECK(bb_br_execute(&s, &r, &c, &fx, NULL, &fin, &e) == BBF_OK && fin == BB_BRL_SUCCEEDED && nf.navigated == nav0 + 1);
        CHECK(bb_br_ledger_get(&s, id, &rec) == BBF_OK && rec.state == BB_BRL_SUCCEEDED);
        nf.navigated = nav0;   /* the checks below count navigations of their own requests from here */
    }
    bb_br_request_free(&r);
    c.now_unix_ms = 0;
    /* user cancellation before execution */
    action_id_n(id, 105);
    make_request(js, sizeof js, id, GWS, GBR, ACC, DEV, "ui.navigate", "{\"route_id\":\"SET-02\",\"params\":{}}",
                 "2030-01-01T00:00:00Z", cat.digest);
    bb_br_request_parse(js, strlen(js), &r, &e);
    bb_br_ledger_receive(&s, &r, &existing, &e);
    CHECK(bb_br_cancel(&s, id, &e) == BBF_OK);
    CHECK(bb_br_confirm(&s, &r, &c, &e) == BBF_E_STATE);
    CHECK(bb_br_execute(&s, &r, &c, &fx, NULL, &fin, &e) == BBF_E_STATE && fin == BB_BRL_CANCELLED && nf.navigated == 1);
    bb_br_request_free(&r);
    /* effect failure: failed, rolled back, reported as failed */
    action_id_n(id, 106);
    make_request(js, sizeof js, id, GWS, GBR, ACC, DEV, "ui.navigate", "{\"route_id\":\"SET-02\",\"params\":{}}",
                 "2030-01-01T00:00:00Z", cat.digest);
    bb_br_request_parse(js, strlen(js), &r, &e);
    bb_br_ledger_receive(&s, &r, &existing, &e);
    bb_br_confirm(&s, &r, &c, &e);
    nf.fail = 1;
    CHECK(bb_br_execute(&s, &r, &c, &fx, NULL, &fin, &e) != BBF_OK && fin == BB_BRL_FAILED);
    CHECK(bb_br_ledger_get(&s, id, &rec) == BBF_OK && rec.state == BB_BRL_FAILED && m.depth == 0);
    bb_br_request_free(&r);
    mem_free(&m);
}

/* ================================================================ guidance (EN/FA, deterministic, route-consistent) */
static void test_guidance(void) {
    char path[600], routes[8][16], norm_a[256], norm_b[256];
    bbf_error e;
    bb_guide *g;
    bb_guide_hit h1[8], h2[8], h3[8];
    int n1, n2, n3, i, j, nr;
    static const char *const reasons[] = { "not_in_this_version", "module_not_installed", "module_incompatible",
                                           "module_failed", "engine_activation_gate", "route_not_available", "expired",
                                           "device_mismatch", "scope_changed", "effect_unknown", "offline", "not_signed_in" };
    snprintf(path, sizeof path, "%s/assets/help/core.v1.json", BB_SOURCE_DIR);
    g = bb_guide_load_file(path, &e);
    CHECK(g != NULL);
    if (!g) { fprintf(stderr, "  help index: %s\n", e.message); return; }
    CHECK(bb_guide_count(g) >= 20 && bb_guide_version(g)[0]);
    /* deterministic: same query, same ranked ids */
    n1 = bb_guide_search(g, "agent", h1, 8);
    n2 = bb_guide_search(g, "agent", h2, 8);
    CHECK(n1 > 0 && n1 == n2);
    for (i = 0; i < n1 && i < n2; i++) CHECK(!strcmp(h1[i].help_id, h2[i].help_id) && h1[i].score == h2[i].score);
    for (i = 1; i < n1; i++) CHECK(h1[i - 1].score >= h1[i].score);
    /* Persian: Arabic yeh/kaf and ZWNJ/diacritic variants normalise to the same query */
    bb_guide_normalize("كتابي\xE2\x80\x8C\xD9\x8E", norm_a, sizeof norm_a);
    bb_guide_normalize("کتابی", norm_b, sizeof norm_b);
    CHECK(!strcmp(norm_a, norm_b));
    bb_guide_normalize("Settings ۱۲", norm_a, sizeof norm_a);
    CHECK(!strcmp(norm_a, "settings 12"));
    n1 = bb_guide_search(g, "تنظیمات", h1, 8);
    n3 = bb_guide_search(g, "تنظيمات", h3, 8);    /* Arabic yeh */
    CHECK(n1 > 0 && n1 == n3);
    for (i = 0; i < n1 && i < n3; i++) CHECK(!strcmp(h1[i].help_id, h3[i].help_id));
    n2 = bb_guide_search(g, "settings", h2, 8);
    CHECK(n2 > 0);
    {   /* the EN and FA queries for the same screen find its screen record */
        const char *sid = bb_guide_screen(g, "SET-01");
        int fa = 0, en = 0;
        CHECK(sid[0]);
        for (i = 0; i < n1; i++) if (!strcmp(h1[i].help_id, sid)) fa = 1;
        for (i = 0; i < n2; i++) if (!strcmp(h2[i].help_id, sid)) en = 1;
        CHECK(fa && en);
        CHECK(bb_guide_text(g, sid, "title", "en")[0] && bb_guide_text(g, sid, "title", "fa")[0]);
        CHECK(strcmp(bb_guide_text(g, sid, "title", "en"), bb_guide_text(g, sid, "title", "fa")) != 0);
    }
    /* every refusal / unavailable reason the bridge can produce has truthful guidance in both locales */
    for (i = 0; i < (int)(sizeof reasons / sizeof reasons[0]); i++) {
        const char *rid = bb_guide_reason(g, reasons[i]);
        CHECK(rid[0]);
        if (rid[0]) CHECK(bb_guide_text(g, rid, "summary", "en")[0] && bb_guide_text(g, rid, "summary", "fa")[0]);
    }
    /* route consistency: every screen record targets an AVAILABLE route; every referenced route exists in the router;
     * PLAN-04 (guide admission owner-gated, PH04-AB-INT02 IP-4) has no screen record presenting it as usable */
    CHECK(bb_guide_screen(g, "PLAN-04")[0] == 0);
    {
        static const char *const avail[] = { "HOME-01", "SET-01", "SET-02", "SET-05", "AGENT-01", "AUTH-01" };
        for (i = 0; i < (int)(sizeof avail / sizeof avail[0]); i++) {
            const char *sid = bb_guide_screen(g, avail[i]);
            CHECK(sid[0] && route_avail(NULL, avail[i]));
            nr = bb_guide_routes(g, sid, routes, 8);
            for (j = 0; j < nr; j++) CHECK(bb_router_find_id(routes[j]) >= 0);
        }
    }
    CHECK(bb_guide_search(g, "", h1, 8) == 0 && bb_guide_search(g, "zzqqxx", h1, 8) == 0);
    CHECK(bb_guide_load_mem("{\"schema\":\"x\"}", 14, &e) == NULL);
    {   /* F-M1-01 regression: many empty containers at a shallow level are not "nesting too deep" */
        char doc[4096];
        size_t k = 0;
        bb_guide *g2;
        k += (size_t)snprintf(doc + k, sizeof doc - k, "{\"schema\":\"blueberry.help.v1\",\"index_version\":\"t\",\"records\":[");
        for (i = 0; i < 40; i++)
            k += (size_t)snprintf(doc + k, sizeof doc - k, "%s{\"help_id\":\"r%d\",\"kind\":\"task\",\"routes\":[],\"anchors\":{}}", i ? "," : "", i);
        k += (size_t)snprintf(doc + k, sizeof doc - k, "]}");
        g2 = bb_guide_load_mem(doc, k, &e);
        CHECK(g2 != NULL && bb_guide_count(g2) == 40);
        bb_guide_free(g2);
    }
    bb_guide_free(g);
}

/* ================================================================ real workspace store: persistence + fixture job */
typedef struct env { char root[700]; bbf_store_config cfg; char ws[37], brand[37], content[37]; int64_t base_rev; } env;

static void env_cfg(env *v) {
    char p[800];
    memset(&v->cfg, 0, sizeof v->cfg);
    BBF_STRUCT_INIT_HEADER(v->cfg, bbf_store_config, 1);
    snprintf(p, sizeof p, "%s/user", v->root); bbf_mkdirs(p);
    snprintf(p, sizeof p, "%s/backups", v->root); bbf_mkdirs(p);
    snprintf(p, sizeof p, "%s/temp", v->root); bbf_mkdirs(p);
    snprintf(p, sizeof p, "%s/out", v->root); bbf_mkdirs(p);
}
static char g_user[800], g_bk[800], g_tmp[800];
static bbf_store *env_open(env *v, bbf_error *e) {
    snprintf(g_user, sizeof g_user, "%s/user", v->root);
    snprintf(g_bk, sizeof g_bk, "%s/backups", v->root);
    snprintf(g_tmp, sizeof g_tmp, "%s/temp", v->root);
    v->cfg.user_root = g_user; v->cfg.backups_root = g_bk; v->cfg.temp_root = g_tmp;
    return bbf_store_open(&v->cfg, v->ws, e);
}
static int env_create(env *v, const char *name) {
    bbf_error e;
    bbf_store *s;
    bbf_scope sc;
    snprintf(v->root, sizeof v->root, "%s/bridge-%s-%lld", BB_TEST_WORK_DIR, name, (long long)bbf_unix_ms());
    bbf_mkdirs(v->root);
    env_cfg(v);
    snprintf(g_user, sizeof g_user, "%s/user", v->root);
    snprintf(g_bk, sizeof g_bk, "%s/backups", v->root);
    snprintf(g_tmp, sizeof g_tmp, "%s/temp", v->root);
    v->cfg.user_root = g_user; v->cfg.backups_root = g_bk; v->cfg.temp_root = g_tmp;
    if (bbf_store_create_workspace(&v->cfg, "Bridge test", v->ws, &e) != BBF_OK) return e.code ? e.code : BBF_E_INTERNAL;
    if (!(s = env_open(v, &e))) return e.code;
    if (bbf_brand_create(s, "Brand", "en", v->brand, &e) != BBF_OK || bbf_scope_for(s, v->brand, &sc, &e) != BBF_OK ||
        bbf_content_create(s, &sc, "Original", v->content, &v->base_rev, &e) != BBF_OK) {
        bbf_store_close(s);
        return e.code ? e.code : BBF_E_INTERNAL;
    }
    bbf_store_close(s);
    return BBF_OK;
}

/* the test-only fixture effect: temp output -> verified final -> content revision (title) */
typedef struct fx_ctx { env *v; bbf_store *s; int slow; int committed_calls; } fx_ctx;
static void fx_paths(const fx_ctx *f, const bb_br_request *r, char *tmp, char *fin, size_t cap) {
    snprintf(tmp, cap, "%s/out/%s.tmp", f->v->root, r->action_id);
    snprintf(fin, cap, "%s/out/%s.out", f->v->root, r->action_id);
}
static int fx_prepare(void *u, const bb_br_request *r, volatile int *cancel, bbf_error *err) {
    fx_ctx *f = (fx_ctx *)u;
    char tmp[900], fin[900];
    int i;
    fx_paths(f, r, tmp, fin, sizeof tmp);
    for (i = 0; i < f->slow; i++) {           /* long-running step that honours cooperative cancel */
        if (cancel && *cancel) return BBF_CANCELLED;
        bbf_sleep_ms(5);
    }
    return bbf_write_file_atomic(tmp, r->action_id, 36) == BBF_OK ? BBF_OK : bbf_err(err, BBF_E_IO, "fixture", "temp write");
}
static int fx_finalize(void *u, const bb_br_request *r, bbf_error *err) {
    fx_ctx *f = (fx_ctx *)u;
    char tmp[900], fin[900], *d;
    int ok;
    fx_paths(f, r, tmp, fin, sizeof tmp);
    if (bbf_rename(tmp, fin) != BBF_OK) return bbf_err(err, BBF_E_IO, "fixture", "finalize");
    d = slurp(fin);
    ok = d && !strncmp(d, r->action_id, 36);   /* verified final */
    free(d);
    return ok ? BBF_OK : bbf_err(err, BBF_E_VERIFY, "fixture", "final output");
}
static int fx_commit(void *u, const bb_br_request *r, int64_t *rev, bbf_error *err) {
    fx_ctx *f = (fx_ctx *)u;
    bbf_scope sc;
    char patch[128];
    memset(&sc, 0, sizeof sc);
    strcpy(sc.workspace_id, r->workspace_id);
    strcpy(sc.brand_id, r->brand_id);
    f->committed_calls++;
    snprintf(patch, sizeof patch, "{\"title\":\"fixture %s\"}", r->action_id);
    return bbf_content_update(f->s, &sc, r->param_id, r->param_rev, patch, rev, err);   /* revision-bound */
}
static void fx_discard(void *u, const bb_br_request *r) {
    fx_ctx *f = (fx_ctx *)u;
    char tmp[900], fin[900];
    fx_paths(f, r, tmp, fin, sizeof tmp);
    bbf_remove(tmp);
    bbf_remove(fin);
}
static int64_t content_rev(bbf_store *s, const env *v, char *title, size_t cap) {
    bbf_scope sc;
    bbf_error e;
    char *j;
    const char *p;
    int64_t rev = -1;
    if (bbf_scope_for(s, v->brand, &sc, &e) != BBF_OK) return -1;
    j = bbf_content_get_json(s, &sc, v->content, &e);
    if (!j) return -1;
    if ((p = strstr(j, "\"rev\":")) != NULL) rev = strtoll(p + 6, NULL, 10);
    if (title && (p = strstr(j, "\"title\":\"")) != NULL) {
        const char *q = strchr(p + 9, '"');
        size_t l = q ? (size_t)(q - p - 9) : 0;
        if (l >= cap) l = cap - 1;
        memcpy(title, p + 9, l);
        title[l] = 0;
    }
    free(j);
    return rev;
}
/* recovery probe: the effect is committed iff the content carries this action's revision */
typedef struct probe_ctx { bbf_store *s; env *v; int unknown; } probe_ctx;
static int fx_probe(void *u, const bb_br_record *rec) {
    probe_ctx *p = (probe_ctx *)u;
    char title[200], want[80];
    int64_t rev;
    if (p->unknown) return -1;
    rev = content_rev(p->s, p->v, title, sizeof title);
    if (rev < 0) return -1;
    snprintf(want, sizeof want, "fixture %s", rec->action_id);
    if (rev == rec->base_rev + 1 && !strcmp(title, want)) return 1;
    if (rev == rec->base_rev) return 0;
    return -1;
}

static void fixture_request(env *v, const char *action_id, int64_t base_rev, char *js, size_t cap) {
    char args[256];
    snprintf(args, sizeof args, "{\"params\":{\"id\":\"%s\",\"rev\":%lld}}", v->content, (long long)base_rev);
    make_request(js, cap, action_id, v->ws, v->brand, ACC, DEV, "test.fixture_write", args, "2030-01-01T00:00:00Z", "aa");
}

/* job argument: runs one fixture action through B1..B4 on a Job Center worker with its own store handle */
typedef struct job_arg { env *v; const char *json; int slow; bb_br_lstate fin; int rc; int commits; } job_arg;
static int fixture_job(bbf_job *job, void *argp) {
    job_arg *a = (job_arg *)argp;
    bbf_error e;
    bb_br_store st;
    bb_br_request r;
    bb_br_effect fx;
    fx_ctx f;
    bbf_store *s = env_open(a->v, &e);          /* storage rule: the job opens its own handle */
    if (!s) return BBF_E_IO;
    bb_br_store_workspace(&st, s);
    memset(&f, 0, sizeof f);
    f.v = a->v; f.s = s; f.slow = a->slow;
    memset(&fx, 0, sizeof fx);
    fx.user = &f; fx.prepare = fx_prepare; fx.finalize = fx_finalize; fx.commit = fx_commit; fx.discard = fx_discard;
    a->rc = bb_br_request_parse(a->json, strlen(a->json), &r, &e);
    if (a->rc == BBF_OK) {
        bbf_job_progress(job, 0.1, "bridge.execute");
        /* test-only op: the gate (ui.navigate only in the product) is bypassed with a NULL context; confirmation
         * happened before submission (PENDING) */
        a->rc = bb_br_execute(&st, &r, NULL, &fx, bbf_job_cancel_flag(job), &a->fin, &e);
        bb_br_request_free(&r);
    }
    a->commits = f.committed_calls;
    bbf_store_close(s);
    return a->rc == BBF_OK && a->fin == BB_BRL_CANCELLED ? BBF_CANCELLED : a->rc;
}

static int run_child(const char *mode, const env *v, const char *action_id, const char *crash) {
    char cmd[2400];
    int rc;
#if defined(_WIN32)
    if (crash && !strncmp(crash, "late:", 5)) { _putenv_s("BB_BRIDGE_LATE_CRASH", crash + 5); crash = NULL; }
    _putenv_s("BBF_CRASH_AT", crash ? crash : "");
    snprintf(cmd, sizeof cmd, "\"\"%s\" %s \"%s\" %s %s %s %s %lld\"", g_self, mode, v->root, v->ws, v->brand, v->content,
             action_id, (long long)v->base_rev);
    rc = system(cmd);
    _putenv_s("BBF_CRASH_AT", "");
    _putenv_s("BB_BRIDGE_LATE_CRASH", "");
    return rc;
#else
    if (crash && !strncmp(crash, "late:", 5)) { setenv("BB_BRIDGE_LATE_CRASH", crash + 5, 1); crash = NULL; }
    if (crash) setenv("BBF_CRASH_AT", crash, 1); else unsetenv("BBF_CRASH_AT");
    snprintf(cmd, sizeof cmd, "'%s' %s '%s' %s %s %s %s %lld", g_self, mode, v->root, v->ws, v->brand, v->content, action_id,
             (long long)v->base_rev);
    rc = system(cmd);
    unsetenv("BBF_CRASH_AT");
    unsetenv("BB_BRIDGE_LATE_CRASH");
    return WIFEXITED(rc) ? WEXITSTATUS(rc) : -1;
#endif
}

/* child: receive -> confirm -> execute (fixture) -> report accepted (mark reported). Crash points end it early. */
static int child_main(int argc, char **argv) {
    env v;
    bbf_error e;
    bbf_store *s;
    bb_br_store st;
    bb_br_request r;
    bb_br_effect fx;
    fx_ctx f;
    bb_br_lstate fin;
    char js[4096];
    int existing;
    if (argc < 8) return 2;
    memset(&v, 0, sizeof v);
    bbf_strlcpy(v.root, argv[2], sizeof v.root);
    bbf_strlcpy(v.ws, argv[3], sizeof v.ws);
    bbf_strlcpy(v.brand, argv[4], sizeof v.brand);
    bbf_strlcpy(v.content, argv[5], sizeof v.content);
    v.base_rev = strtoll(argv[7], NULL, 10);
    env_cfg(&v);
    if (!(s = env_open(&v, &e))) return 3;
    bb_br_store_workspace(&st, s);
    fixture_request(&v, argv[6], v.base_rev, js, sizeof js);
    if (bb_br_request_parse(js, strlen(js), &r, &e) != BBF_OK) return 4;
    if (bb_br_ledger_receive(&st, &r, &existing, &e) != BBF_OK) return 5;            /* B0 */
    if (bb_br_ledger_set(&st, r.action_id, BB_BRL_PENDING, "", &e) != BBF_OK) return 6;
    memset(&f, 0, sizeof f);
    f.v = &v; f.s = s;
    memset(&fx, 0, sizeof fx);
    fx.user = &f; fx.prepare = fx_prepare; fx.finalize = fx_finalize; fx.commit = fx_commit; fx.discard = fx_discard;
    {   /* a store-level crash point armed only now (the receive above commits through the same point) */
        const char *late = getenv("BB_BRIDGE_LATE_CRASH");
        if (late && late[0]) {
#if defined(_WIN32)
            _putenv_s("BBF_CRASH_AT", late);
#else
            setenv("BBF_CRASH_AT", late, 1);
#endif
        }
    }
    if (bb_br_execute(&st, &r, NULL, &fx, NULL, &fin, &e) != BBF_OK || fin != BB_BRL_SUCCEEDED) return 7;   /* B1..B4 */
    /* B5: the outcome report was accepted by the server (simulated) -> recorded */
    if (bb_br_ledger_mark(&st, r.action_id, 1, 1) != BBF_OK) return 8;
    bb_br_request_free(&r);
    bbf_store_close(s);
    return 0;
}

/* start-up recovery as the product runs it: reconcile (never re-execute), discard uncommitted outputs, then report
 * every terminal / effect_unknown record that was not yet accepted. Returns the number of reports "sent". */
static int recover(env *v, bbf_store *s, int probe_unknown, char *last_body, size_t cap) {
    bb_br_store st;
    probe_ctx pc;
    char ids[BB_BR_LEDGER_MAX][37];
    int n, i, sent = 0;
    bb_br_store_workspace(&st, s);
    pc.s = s; pc.v = v; pc.unknown = probe_unknown;
    bb_br_ledger_reconcile(&st, fx_probe, &pc);
    n = bb_br_ledger_ids(&st, ids, BB_BR_LEDGER_MAX);
    for (i = 0; i < n; i++) {
        bb_br_record rec;
        char tmp[900], fin[900];
        if (bb_br_ledger_get(&st, ids[i], &rec) != BBF_OK) continue;
        if (rec.state == BB_BRL_FAILED || rec.state == BB_BRL_CANCELLED) {
            snprintf(tmp, sizeof tmp, "%s/out/%s.tmp", v->root, rec.action_id);
            snprintf(fin, sizeof fin, "%s/out/%s.out", v->root, rec.action_id);
            bbf_remove(tmp);
            bbf_remove(fin);
        }
        if ((bb_br_lstate_terminal(rec.state) || rec.state == BB_BRL_EFFECT_UNKNOWN) && !rec.reported) {
            if (bb_br_record_outcome_body(&rec, last_body, cap) == BBF_OK) {
                sent++;
                if (rec.state != BB_BRL_EFFECT_UNKNOWN) bb_br_ledger_mark(&st, rec.action_id, 1, 1);
            }
        }
    }
    return sent;
}

static int file_exists_fmt(const env *v, const char *id, const char *ext) {
    char p[900];
    snprintf(p, sizeof p, "%s/out/%s.%s", v->root, id, ext);
    return bbf_exists(p) == 1;
}

static void test_store_persistence_and_atomicity(void) {
    env v;
    bbf_error e;
    bbf_store *s;
    bb_br_store st;
    bb_br_request r;
    bb_br_record rec;
    bb_br_effect fx;
    fx_ctx f;
    bb_br_lstate fin;
    char js[4096], id[37], title[200];
    int existing, rc = env_create(&v, "persist");
    if (rc == BBF_E_NOT_IMPLEMENTED) { printf("SKIP storage parts: stub storage in this configuration\n"); return; }
    CHECK(rc == BBF_OK);
    if (rc) return;
    /* persistence across close/reopen */
    s = env_open(&v, &e);
    CHECK(s != NULL);
    bb_br_store_workspace(&st, s);
    action_id_n(id, 201);
    fixture_request(&v, id, v.base_rev, js, sizeof js);
    CHECK(bb_br_request_parse(js, strlen(js), &r, &e) == BBF_OK);
    CHECK(bb_br_ledger_receive(&st, &r, &existing, &e) == BBF_OK && existing == 0);
    CHECK(bb_br_ledger_set(&st, id, BB_BRL_PENDING, "", &e) == BBF_OK);
    bbf_store_close(s);
    s = env_open(&v, &e);
    bb_br_store_workspace(&st, s);
    CHECK(bb_br_ledger_get(&st, id, &rec) == BBF_OK && rec.state == BB_BRL_PENDING && rec.base_rev == v.base_rev);
    CHECK(!strcmp(rec.workspace_id, v.ws) && !strcmp(rec.brand_id, v.brand));
    CHECK(bb_br_ledger_receive(&st, &r, &existing, &e) == BBF_OK && existing == 1);   /* re-delivery after restart */
    CHECK(bbf_store_tx_depth(s) == 0);
    /* atomic revision/effect accounting: one transaction holds the revision and the ledger's terminal state */
    memset(&f, 0, sizeof f);
    f.v = &v; f.s = s;
    memset(&fx, 0, sizeof fx);
    fx.user = &f; fx.prepare = fx_prepare; fx.finalize = fx_finalize; fx.commit = fx_commit; fx.discard = fx_discard;
    CHECK(bb_br_execute(&st, &r, NULL, &fx, NULL, &fin, &e) == BBF_OK && fin == BB_BRL_SUCCEEDED);
    CHECK(bb_br_ledger_get(&st, id, &rec) == BBF_OK && rec.committed_rev == v.base_rev + 1);
    CHECK(content_rev(s, &v, title, sizeof title) == v.base_rev + 1);
    CHECK(bbf_store_tx_depth(s) == 0);
    bb_br_request_free(&r);
    /* revision binding: a second action bound to the now-stale base revision fails, commits nothing */
    action_id_n(id, 202);
    fixture_request(&v, id, v.base_rev, js, sizeof js);
    bb_br_request_parse(js, strlen(js), &r, &e);
    bb_br_ledger_receive(&st, &r, &existing, &e);
    bb_br_ledger_set(&st, id, BB_BRL_PENDING, "", &e);
    CHECK(bb_br_execute(&st, &r, NULL, &fx, NULL, &fin, &e) == BBF_E_CONFLICT && fin == BB_BRL_FAILED);
    CHECK(bb_br_ledger_get(&st, id, &rec) == BBF_OK && !strcmp(rec.error, "revision_conflict") && rec.committed_rev == 0);
    CHECK(content_rev(s, &v, NULL, 0) == v.base_rev + 1);
    CHECK(!file_exists_fmt(&v, id, "tmp") && !file_exists_fmt(&v, id, "out"));
    CHECK(bbf_store_tx_depth(s) == 0);
    bb_br_request_free(&r);
    /* the ledger joins a caller's open transaction: a rollback removes the received row too */
    CHECK(bbf_tx_begin(s, &e) == BBF_OK);
    action_id_n(id, 203);
    fixture_request(&v, id, v.base_rev + 1, js, sizeof js);
    bb_br_request_parse(js, strlen(js), &r, &e);
    CHECK(bb_br_ledger_receive(&st, &r, &existing, &e) == BBF_OK);
    bbf_tx_rollback(s);
    CHECK(bb_br_ledger_get(&st, id, &rec) == BBF_E_NOT_FOUND);
    bb_br_request_free(&r);
    bbf_store_close(s);
}

static void test_job_center_cancel_and_run(void) {
    env v;
    bbf_error e;
    bbf_store *s;
    bb_br_store st;
    bb_br_request r;
    bb_br_record rec;
    bbf_jobs_config jc;
    bbf_jobs *jobs;
    bbf_job *job;
    job_arg a;
    bbf_job_info info[4];
    char js[4096], id[37];
    int existing, rc = env_create(&v, "jobs"), n;
    if (rc == BBF_E_NOT_IMPLEMENTED) return;
    CHECK(rc == BBF_OK);
    if (rc) return;
    memset(&jc, 0, sizeof jc);
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 1;
    jobs = bbf_jobs_new(&jc, &e);
    CHECK(jobs != NULL);
    if (!jobs) return;
    s = env_open(&v, &e);
    bb_br_store_workspace(&st, s);
    /* 1: cancellation before B3 through the Job Center -> cancelled, no revision, temp output discarded */
    action_id_n(id, 301);
    fixture_request(&v, id, v.base_rev, js, sizeof js);
    bb_br_request_parse(js, strlen(js), &r, &e);
    bb_br_ledger_receive(&st, &r, &existing, &e);
    bb_br_ledger_set(&st, id, BB_BRL_PENDING, "", &e);
    bb_br_request_free(&r);
    bbf_store_close(s);
    memset(&a, 0, sizeof a);
    a.v = &v; a.json = js; a.slow = 400;
    job = bbf_job_submit(jobs, "core", "agent.local_action.fixture", fixture_job, &a, &e);
    CHECK(job != NULL);
    bbf_sleep_ms(30);
    bbf_job_cancel(job);
    CHECK(bbf_job_wait(job, 20000) == 1);
    CHECK(bbf_job_result(job) == BBF_CANCELLED && a.fin == BB_BRL_CANCELLED && a.commits == 0);
    memset(info, 0, sizeof info);
    info[0].abi = 1; info[0].size = sizeof info[0];
    n = bbf_jobs_list(jobs, info, 4);
    CHECK(n >= 1 && !strcmp(info[0].title, "agent.local_action.fixture") && info[0].cancel_requested == 1);
    bbf_job_release(job);
    s = env_open(&v, &e);
    bb_br_store_workspace(&st, s);
    CHECK(bb_br_ledger_get(&st, id, &rec) == BBF_OK && rec.state == BB_BRL_CANCELLED && rec.committed_rev == 0);
    CHECK(content_rev(s, &v, NULL, 0) == v.base_rev);
    CHECK(!file_exists_fmt(&v, id, "tmp") && !file_exists_fmt(&v, id, "out"));
    {
        char body[512];
        CHECK(bb_br_record_outcome_body(&rec, body, sizeof body) == BBF_OK && strstr(body, "\"state\":\"cancelled\""));
    }
    /* 2: a completed job: exactly one revision; the same action submitted again is never executed twice */
    action_id_n(id, 302);
    fixture_request(&v, id, v.base_rev, js, sizeof js);
    bb_br_request_parse(js, strlen(js), &r, &e);
    bb_br_ledger_receive(&st, &r, &existing, &e);
    bb_br_ledger_set(&st, id, BB_BRL_PENDING, "", &e);
    bb_br_request_free(&r);
    bbf_store_close(s);
    memset(&a, 0, sizeof a);
    a.v = &v; a.json = js;
    job = bbf_job_submit(jobs, "core", "agent.local_action.fixture", fixture_job, &a, &e);
    CHECK(job && bbf_job_wait(job, 20000) == 1 && bbf_job_result(job) == BBF_OK && a.fin == BB_BRL_SUCCEEDED && a.commits == 1);
    bbf_job_release(job);
    memset(&a, 0, sizeof a);
    a.v = &v; a.json = js;
    job = bbf_job_submit(jobs, "core", "agent.local_action.fixture", fixture_job, &a, &e);
    CHECK(job && bbf_job_wait(job, 20000) == 1 && bbf_job_result(job) == BBF_E_STATE && a.commits == 0);
    bbf_job_release(job);
    s = env_open(&v, &e);
    CHECK(content_rev(s, &v, NULL, 0) == v.base_rev + 1);
    bbf_store_close(s);
    bbf_jobs_free(jobs);
}

/* interruption at every boundary, by a real process exit, then recovery in a fresh process state */
static void test_boundaries(void) {
    static const struct { const char *crash; int committed; bb_br_lstate after; int reported_before; } k[] = {
        { "bridge.B0", 0, BB_BRL_RECEIVED, 0 },                       /* received, nothing else */
        { "bridge.B1", 0, BB_BRL_FAILED, 0 },                         /* temp output only -> not committed */
        { "bridge.B2", 0, BB_BRL_FAILED, 0 },                         /* final output only -> not committed */
        { "bridge.B3", 0, BB_BRL_FAILED, 0 },                         /* revision written, tx not committed */
        /* the store's own pre-commit point, armed at execution: the first commit there is DISPATCHING, so the action
         * is still PENDING (not started) after the restart: nothing ran, nothing to report, still awaiting the user */
        { "late:storage.tx.before_commit", 0, BB_BRL_PENDING, 0 },
        { "bridge.B4", 1, BB_BRL_SUCCEEDED, 0 },                      /* committed atomically, not reported */
        { "bridge.B5", 1, BB_BRL_SUCCEEDED, 1 },                      /* reported and recorded */
        { NULL, 1, BB_BRL_SUCCEEDED, 1 },                             /* uninterrupted */
    };
    size_t i;
    for (i = 0; i < sizeof k / sizeof k[0]; i++) {
        env v;
        bbf_error e;
        bbf_store *s;
        bb_br_store st;
        bb_br_record rec;
        char id[37], body[512], title[200];
        int rc = env_create(&v, "boundary"), code, sent;
        int64_t rev;
        if (rc == BBF_E_NOT_IMPLEMENTED) return;
        CHECK(rc == BBF_OK);
        if (rc) continue;
        action_id_n(id, 400 + (int)i);
        code = run_child("--bridge-child", &v, id, k[i].crash);
        CHECK(code == (k[i].crash ? 77 : 0));
        if (code != (k[i].crash ? 77 : 0)) fprintf(stderr, "  boundary %s: child exit %d\n", k[i].crash ? k[i].crash : "none", code);
        s = env_open(&v, &e);
        CHECK(s != NULL);
        if (!s) continue;
        bb_br_store_workspace(&st, s);
        rev = content_rev(s, &v, title, sizeof title);
        CHECK(rev == v.base_rev + (k[i].committed ? 1 : 0));          /* committed vs uncommitted effect */
        CHECK(bb_br_ledger_get(&st, id, &rec) == BBF_OK);
        CHECK(rec.reported == k[i].reported_before);
        sent = recover(&v, s, 0, body, sizeof body);
        CHECK(bb_br_ledger_get(&st, id, &rec) == BBF_OK);
        CHECK(rec.state == k[i].after);
        if (k[i].committed) CHECK(rec.committed_rev == v.base_rev + 1);
        if (rec.state == BB_BRL_FAILED) {
            CHECK(!strcmp(rec.error, "not_committed"));                   /* reconciled before any report */
            CHECK(!file_exists_fmt(&v, id, "tmp") && !file_exists_fmt(&v, id, "out"));
        }
        CHECK(sent == (bb_br_lstate_terminal(k[i].after) && !k[i].reported_before ? 1 : 0));
        if (sent) CHECK(strstr(body, k[i].committed ? "\"state\":\"succeeded\"" : "\"state\":\"failed\"") != NULL);
        CHECK(content_rev(s, &v, NULL, 0) == rev);                    /* recovery never re-executes */
        CHECK(recover(&v, s, 0, body, sizeof body) == 0);             /* idempotent */
        if (k[i].after == BB_BRL_RECEIVED || k[i].after == BB_BRL_PENDING) CHECK(rec.attempt == 0);   /* not started */
        bbf_store_close(s);
    }
    /* uncertain evidence: interrupted after B2 with a probe that cannot decide -> effect_unknown, reported as such,
     * never retried automatically */
    {
        env v;
        bbf_error e;
        bbf_store *s;
        bb_br_store st;
        bb_br_record rec;
        char id[37], body[512];
        int rc = env_create(&v, "unknown");
        if (rc) return;
        action_id_n(id, 499);
        CHECK(run_child("--bridge-child", &v, id, "bridge.B2") == 77);
        s = env_open(&v, &e);
        bb_br_store_workspace(&st, s);
        CHECK(recover(&v, s, 1, body, sizeof body) == 1 && strstr(body, "\"state\":\"effect_unknown\""));
        CHECK(bb_br_ledger_get(&st, id, &rec) == BBF_OK && rec.state == BB_BRL_EFFECT_UNKNOWN && !rec.reported);
        CHECK(bb_br_ledger_set(&st, id, BB_BRL_DISPATCHING, "", &e) == BBF_E_STATE);
        /* the next start reconciles with real evidence: not committed -> resolved, still not re-run */
        CHECK(bb_br_ledger_set(&st, id, fx_probe(&(probe_ctx){ s, &v, 0 }, &rec) == 0 ? BB_BRL_FAILED : BB_BRL_SUCCEEDED,
                               "not_committed", &e) == BBF_OK);
        CHECK(content_rev(s, &v, NULL, 0) == v.base_rev);
        bbf_store_close(s);
    }
}

/* PH04-AB-M1-R01 regression (run 48523881301: ASan heap-use-after-free in bb_br_ledger_get, full page heap AV on Windows):
 * every numeric member of a ledger row (read from the parsed text's raw spans) must be decoded before the text is
 * released. On glibc the freed-memory poisoning is switched on in-process around the reads (deterministic without
 * ASan); CI also runs this suite under ASan, MALLOC_PERTURB_ and Windows full page heap. */
static int ledger_fields_reads(int rounds) {
    mem_store m;
    bb_br_store s;
    bb_br_record rec;
    char id[37], key[64], v[900];
    int k, ok = 1;
    mem_init(&m, &s);
    action_id_n(id, 77);
    snprintf(key, sizeof key, "agent.la/%s", id);
    snprintf(v, sizeof v, "{\"v\":2,\"action_id\":\"%s\",\"account_id\":\"%s\",\"workspace_id\":\"%s\",\"brand_id\":\"%s\","
                          "\"device_id\":\"%s\",\"digest\":\"%064d\",\"op\":\"ui.navigate\",\"state\":\"succeeded\",\"error\":\"\","
                          "\"route_id\":\"HOME-01\",\"attempt\":7,\"ack_reported\":1,\"reported\":1,\"updated_ms\":1765432109876,"
                          "\"base_rev\":4503599627370495,\"committed_rev\":9007199254740991}", id, ACC, GWS, GBR, DEV, 0);
    if (s.set(s.user, key, v) != BBF_OK) ok = 0;
    for (k = 0; k < rounds && ok; k++) {
        memset(&rec, 0x5A, sizeof rec);
        ok = bb_br_ledger_get(&s, id, &rec) == BBF_OK && rec.state == BB_BRL_SUCCEEDED && rec.attempt == 7 &&
             rec.ack_reported == 1 && rec.reported == 1 && rec.updated_ms == 1765432109876LL &&
             rec.base_rev == 4503599627370495LL && rec.committed_rev == 9007199254740991LL && !strcmp(rec.route_id, "HOME-01");
    }
    mem_free(&m);
    return ok;
}

static void test_ledger_numeric_fields(void) {
    int ok = ledger_fields_reads(200);
    CHECK(ok);
#if !defined(_WIN32)
    {   /* deterministic witness without a sanitizer: a child with glibc's per-thread cache off and freed memory poisoned
         * (a read after free then sees 0x5A..., not the record). Windows: the CI page-heap loops are the witness. */
        char cmd[1200];
        int rc;
        snprintf(cmd, sizeof cmd, "GLIBC_TUNABLES=glibc.malloc.tcache_count=0 MALLOC_PERTURB_=165 '%s' --ledger-fields-child", g_self);
        rc = system(cmd);
        CHECK(WIFEXITED(rc) && WEXITSTATUS(rc) == 0);
        ok = ok && WIFEXITED(rc) && WEXITSTATUS(rc) == 0;
    }
#endif
    printf("ledger_numeric_fields=%s\n", ok ? "checked" : "FAILED");
}

/* PH04-AB-M1-R01 R3 (QA-M1-F04): the Agent number domain across languages. tests/fixtures/agent_bridge/number_domain.json
 * is produced by the server (agent.numbers decision + contract.canonical digest; server/tests/test_m1_number_domain.py
 * re-checks it against the live modules). The desktop strict canonicaliser must give the same digest for every
 * admitted vector and refuse (-2) every other one; a local-action request carrying an unsafe integer is refused with
 * "unsafe_number" before any digest comparison; the proposal digest refuses it too. */
static void test_number_domain(void) {
    char path[600], *txt, dg[65];
    bj_doc *d;
    const bj_val *v, *it;
    int n = 0, admitted = 0, refused = 0;
    snprintf(path, sizeof path, "%s/tests/fixtures/agent_bridge/number_domain.json", BB_SOURCE_DIR);
    txt = slurp(path);
    CHECK(txt != NULL);
    if (!txt) return;
    d = bj_parse(txt, strlen(txt), 16, NULL);
    CHECK(d != NULL);
    v = d ? bj_get(bj_root(d), "vectors") : NULL;
    for (it = v ? v->child : NULL; it; it = it->next) {
        const char *js = bj_str(bj_get(it, "json")), *want = bj_str(bj_get(it, "digest")), *name = bj_str(bj_get(it, "name"));
        int adm = bj_is(bj_get(it, "admitted"), BJ_TRUE);
        int r = bb_ag_jcs_sha256_agent(js, strlen(js), dg);
        n++;
        if (adm) {
            admitted++;
            if (!(r == 0 && want && !strcmp(dg, want))) fprintf(stderr, "number domain: admitted vector %s: rc %d digest %s want %s\n", name, r, r ? "-" : dg, want ? want : "-");
            CHECK(r == 0 && want && !strcmp(dg, want));
        } else {
            refused++;
            if (r != -2) fprintf(stderr, "number domain: unsafe vector %s not refused (rc %d)\n", name, r);
            CHECK(r == -2);
        }
    }
    CHECK(n >= 60 && admitted > 0 && refused > 0);
    printf("number_domain=checked vectors=%d admitted=%d refused=%d\n", n, admitted, refused);
    if (d) bj_free(d);
    free(txt);
    /* boundary in the request path: params.rev = 2^53 is refused as unsafe_number (never "digest_mismatch") */
    {
        bb_br_request r;
        bbf_error e;
        int rc;
        const char *req = "{\"action_id\":\"a0000001-0000-4000-8000-000000000000\",\"run_id\":\"55555555-5555-4555-8555-555555555555\",\"conversation_id\":\"66666666-6666-4666-8666-666666666666\","
                          "\"scope\":{\"workspace_id\":\"11111111-1111-4111-8111-111111111111\",\"brand_id\":\"22222222-2222-4222-8222-222222222222\"},"
                          "\"account_id\":\"77777777-7777-4777-8777-777777777777\",\"device_id\":\"88888888-8888-4888-8888-888888888888\","
                          "\"op\":\"ui.navigate\",\"op_version\":1,\"args\":{\"route_id\":\"HOME-01\",\"params\":{\"rev\":9007199254740992}},"
                          "\"inputs\":[],\"catalogue_digest\":\"cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc\","
                          "\"policy_version\":\"m1.1\",\"expires_at\":\"2099-01-01T00:00:00Z\",\"requires_confirmation\":\"confirm\","
                          "\"digest\":\"dddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddd\"}";
        memset(&e, 0, sizeof e);
        rc = bb_br_request_parse(req, strlen(req), &r, &e);
        if (strcmp(e.message, "unsafe_number")) fprintf(stderr, "number domain: request refused with %d %s\n", rc, e.message);
        CHECK(rc == BBF_E_FORMAT && !strcmp(e.message, "unsafe_number"));
        bb_br_request_free(&r);
    }
    {   /* proposal digest: an unsafe integer in op data cannot be approved (-2), a safe one digests */
        const char *p1 = "{\"scope\":{\"workspace_id\":\"w\",\"brand_id\":\"b\"},\"tool\":\"content.propose_changes\",\"ops\":[{\"data\":{\"n\":9007199254740992}}],\"expires_at\":\"x\"}";
        const char *p2 = "{\"scope\":{\"workspace_id\":\"w\",\"brand_id\":\"b\"},\"tool\":\"content.propose_changes\",\"ops\":[{\"data\":{\"n\":9007199254740991}}],\"expires_at\":\"x\"}";
        CHECK(bb_ag_proposal_digest(p1, strlen(p1), dg) == -2);
        CHECK(bb_ag_proposal_digest(p2, strlen(p2), dg) == 0);
    }
}

int main(int argc, char **argv) {
    char path[600], *golden;
    bbf_error e;
    g_self = argv[0];
    bbf_platform_init(&e);
    if (argc >= 2 && !strcmp(argv[1], "--bridge-child")) return child_main(argc, argv);
    if (argc >= 2 && !strcmp(argv[1], "--ledger-fields-child")) return ledger_fields_reads(200) ? 0 : 1;
    bbf_mkdirs(BB_TEST_WORK_DIR);
    bb_router_init(&g_router, 0);
    snprintf(path, sizeof path, "%s/tests/fixtures/agent_bridge/local_action_golden.json", BB_SOURCE_DIR);
    golden = slurp(path);
    CHECK(golden != NULL);
    if (!golden) { fprintf(stderr, "golden vectors missing: %s\n", path); return 1; }
    test_catalogue(golden);
    test_digest_and_gate(golden);
    test_ledger_memory();
    test_ledger_unreadable_row();
    test_confirm_execute_memory();
    test_guidance();
    test_store_persistence_and_atomicity();
    test_job_center_cancel_and_run();
    test_boundaries();
    test_number_domain();
    test_ledger_numeric_fields();
    free(golden);
    printf("test_bridge: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
