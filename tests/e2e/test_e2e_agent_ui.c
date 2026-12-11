/* PH04-AB-INT01 — the connected Agent UI against the REAL backend (owner: PH04-AB-INT01, test code only).
 * The REAL composition (bbf_app_init, headless compose mode) with the REAL product shell bound exactly as bbf_ui_new
 * binds it (the test_e2e_ui arrangement), so the Agent model, the bridge controller, the workspace ledger and the router
 * are the product's own and the Agent transport is the composition's authorised client. The backend runs the
 * deterministic MockProvider (no paid provider, no live provider). Driven through the UI: real CUI pointer / keyboard
 * input and controls found by their accessible names; the only side channel is tests/e2e/harness.py (operator
 * invitation, the verification mail) and, for the interruption scenario, one ledger transition through the bridge API
 * (documented below; never a simulated success).
 *
 * Scenarios (each captured as PNG renders of the real shell, EN dark 1600x1000 unless named otherwise):
 *   C1 connected      sign in (UI), workspace (UI), AGENT-01 READY with the server's capabilities
 *   C2 streaming      a multi-chunk MockProvider reply captured mid-stream and complete (conversation state)
 *   C3 retry          a provider failure after partial output: partial kept, run failed, Retry offered; Retry (UI)
 *                     dispatches a new attempt (the directive fails it again: shown truthfully, never as success)
 *   C4 stop           a hanging run stopped from the UI: cancelled, nothing invented
 *   C5 versions       Regenerate (UI) -> version 2 / 2 with "versions known on this device"; previous version (UI);
 *                     a new conversation shows no version selector (version isolation, L02-N1)
 *   C6 local action   ui.navigate HOME-01 requested by the run: awaiting confirmation (nothing ran); Open (UI) -> the
 *                     real router navigates; outcome succeeded accepted by the server
 *   C7 decline        Don't open (UI): cancelled, reported, no navigation
 *   C8 refusal        ui.navigate AUTO-01 (not implemented; ANL-03 until PH08-ANL-I01): unavailable (route_not_available), never offered;
 *                     PH04-AB-INT02 IP-4: PLAN-04 without an id refused invalid_args; PLAN-01 navigates, succeeded
 *   C9 crash/recovery an awaiting action is moved to DISPATCHING through the bridge ledger API (the state a process
 *                     dies in mid-dispatch), then the shell AND the composition are torn down and started again
 *                     (process-level restart of the product objects in one test process; the hard-kill crash points
 *                     B0..B5 stay covered by test_bridge child processes); after sign-in (UI) and reopen (UI) the card
 *                     shows "May have run. It is not repeated automatically.", the server records effect_unknown, the
 *                     router never navigates, and the conversation is restored from the server.
 * Runs only when BB_E2E_ORIGIN and BB_E2E_HARNESS are set; otherwise prints e2e_agent_ui=skipped.
 * Markers: e2e_agent_ui=checked steps=<n> failures=<n> shots=<n>. Captures: $BB_E2E_SHOTS (default out/agent-ui). */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bb_ui_testkit.h"
#include "bb_services.h"
#include "bb_workspace.h"
#include "bb_shell.h"
#include "agent/bb_agent.h"
#include "agent/bb_bridge.h"
#include "agent/bb_bridge_ctl.h"
#include "bbf/bbf_app.h"
#include "bbf/bbf_net.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_settings.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf_app_online.h"
#include "../contract/bbf_check.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#define popen _popen
#define pclose _pclose
#endif

/* a run waits for the worker: the Windows arrangement's Celery broker (SQLAlchemy/PostgreSQL transport, solo pool)
 * polls about once a minute (run 48576242317: tasks received 49 to 66 s apart), so every run-bound wait allows 4 min */
#define RUN_MS 240000
static const char *g_harness;
static int g_steps, g_shots;
static bbf_app *g_app;
static bb_online *g_on;
static const bbf_ui_context *g_ctx;
static bb_shell *g_sh;
static bb_ui_state g_st;
static char g_dir[600];

#define STEP(s) do { g_steps++; printf("STEP %d: %s\n", g_steps, s); fflush(stdout); } while (0)

static const char *H(const char *fmt, ...) BBF_PRINTF(1, 2);
static const char *H(const char *fmt, ...) {
    static char out[4096];
    char args[1024], cmd[2600];
    va_list ap;
    FILE *p;
    size_t n = 0;
    va_start(ap, fmt);
    vsnprintf(args, sizeof args, fmt, ap);
    va_end(ap);
#if defined(_WIN32)
    snprintf(cmd, sizeof cmd, "\"%s %s\"", g_harness, args);
#else
    snprintf(cmd, sizeof cmd, "%s %s", g_harness, args);
#endif
    out[0] = 0;
    if ((p = popen(cmd, "r")) != NULL) {
        n = fread(out, 1, sizeof out - 1, p);
        pclose(p);
    }
    out[n] = 0;
    while (n && (out[n - 1] == '\n' || out[n - 1] == '\r')) out[--n] = 0;
    return out;
}

static bb_agent *M(void) { return bb_shell_agent_model(g_sh); }
static bb_brc *BRC(void) { return bb_shell_agent_bridge(g_sh); }
static const cui_a11y_tree *tree(void) { return cui_a11y_tree_get(tk_ui(g_sh)); }
/* one product frame plus the engine pump (the UI pumps it too; this keeps network progress independent of frame pacing) */
static void frames(int n) {
    int i;
    for (i = 0; i < n; i++) { tk_frames(g_sh, 1); if (g_on) bb_online_pump(g_on); }
}
static void wait_ms(int ms) {
    int64_t end = bbf_unix_ms() + ms;
    while (bbf_unix_ms() < end) { frames(1); bbf_sleep_ms(15); }
}
static int nav(const char *id) {
    bbf_error e;
    int rc = bb_router_navigate_id(&g_st.router, id, NULL, 0, &e);
    frames(4);
    return rc == BBF_OK;
}
static const char *route_now(void) { return bb_router_id(bb_router_current(&g_st.router)->index); }
static int node(const char *name, int k) {
    const cui_a11y_tree *t = tree();
    int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].name && t->nodes[i].rect.w > 0 && !strcmp(t->nodes[i].name, name) && k-- == 0) return i;
    return -1;
}
static int node_last(const char *name) {
    const cui_a11y_tree *t = tree();
    int i, b = -1;
    for (i = 0; t && i < t->count; i++) if (t->nodes[i].name && t->nodes[i].rect.w > 0 && !strcmp(t->nodes[i].name, name)) b = i;
    return b;
}
static int has_text(const char *needle) {
    const cui_a11y_tree *t = tree();
    int i;
    for (i = 0; t && i < t->count; i++) {
        if (t->nodes[i].rect.w <= 0) continue;
        if (t->nodes[i].name && strstr(t->nodes[i].name, needle)) return 1;
        if (t->nodes[i].value && strstr(t->nodes[i].value, needle)) return 1;
    }
    return 0;
}
/* on a miss: the visible named nodes, so a CI log names what the tree held */
static void dump_tree(const char *why) {
    const cui_a11y_tree *t = tree();
    int i;
    printf("  a11y miss (%s):", why);
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].name && t->nodes[i].name[0] && t->nodes[i].rect.w > 0)
            printf(" [%d|%.40s|%.0f,%.0f %.0fx%.0f]", (int)t->nodes[i].role, t->nodes[i].name, t->nodes[i].rect.x, t->nodes[i].rect.y, t->nodes[i].rect.w, t->nodes[i].rect.h);
    printf("\n");
}
static int wait_node(const char *name, int ms) {
    int64_t end = bbf_unix_ms() + ms;
    int i;
    while ((i = node_last(name)) < 0 && bbf_unix_ms() < end) { frames(1); bbf_sleep_ms(15); }
    if (i < 0) dump_tree(name);
    return i;
}
static int wait_text(const char *needle, int ms) {
    int64_t end = bbf_unix_ms() + ms;
    while (!has_text(needle) && bbf_unix_ms() < end) { frames(1); bbf_sleep_ms(15); }
    if (!has_text(needle)) { dump_tree(needle); return 0; }
    return 1;
}
static int click_node(int i) {
    cui_rect r;
    if (i < 0) return 0;
    r = tree()->nodes[i].rect;
    tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2);
    frames(3);
    return 1;
}
static int click(const char *key) { int ok = tk_click(g_sh, bb_t(g_sh, key)); frames(2); return ok; }
static int type_into(const char *name, const char *text) {
    cui_rect r;
    if (tk_find_ex(g_sh, name, 1, 0, &r) < 0 && tk_find_ex(g_sh, name, 0, 0, &r) < 0) { fprintf(stderr, "field not found: %s\n", name); return 0; }
    tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2);
    cui_input_text(tk_ui(g_sh), text);
    frames(2);
    return 1;
}
static void confirm_switch_if_asked(void) {
    frames(2);
    if (tk_find(g_sh, bb_t(g_sh, "ws.confirm_switch"), NULL) >= 0) { tk_click(g_sh, bb_t(g_sh, "ws.confirm_switch")); frames(3); }
}
static char *status(void) { return g_ctx->account_ops->status_json(g_ctx->account_ops->user, NULL); }
static int wait_status(const char *needle, int ms) {
    int64_t end = bbf_unix_ms() + ms;
    while (bbf_unix_ms() < end) {
        char *s = status();
        int ok = s && strstr(s, needle) != NULL;
        bbf_free(s);
        if (ok) return 1;
        frames(1);
        bbf_sleep_ms(40);
    }
    return 0;
}
static int wait_acct(int want, int ms) {
    int64_t end = bbf_unix_ms() + ms;
    while (bbf_unix_ms() < end) {
        frames(1);
        if (g_ctx->account_ops->state(g_ctx->account_ops->user) == want) return 1;
        bbf_sleep_ms(40);
    }
    return 0;
}

static void snap(const char *name) {
    char path[800];
    frames(20);
    snprintf(path, sizeof path, "%s/%s.png", g_dir, name);
    if (bb_shell_write_png(g_sh, path) == BBF_OK) { g_shots++; printf("  shot %s\n", name); }
    else fprintf(stderr, "could not write %s\n", path);
}
static void look(int fa, int light) {
    bb_theme_cancel(&g_st.theme);
    bb_theme_set_mode(&g_st.theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(&g_st, NULL);
    bb_ui_state_set_locale(&g_st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
    frames(8);
}
static void snap_both(const char *name) {
    char n2[200];
    snprintf(n2, sizeof n2, "%s_en-dark_1600x1000", name);
    snap(n2);
    look(1, 1);
    snprintf(n2, sizeof n2, "%s_fa-light_1600x1000", name);
    snap(n2);
    look(0, 0);
}

static bbf_app *start_app(const char *root) {
    bbf_app_config cfg;
    bbf_error e;
    BBF_STRUCT_INIT_HEADER(cfg, bbf_app_config, 1);
    cfg.data_root = root;
    cfg.headless = 1;
    cfg.locale = -1;
    return bbf_app_init(&cfg, &e);
}
static int bind_shell(void) {
    bbf_ui_services svc;
    bbf_error e;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.settings = bbf_app__settings(g_app);
    svc.jobs = bbf_app__jobs(g_app);
    svc.context = g_ctx;
    bb_ui_state_init(&g_st, &svc, BBF_LOCALE_EN);
    bb_services_bind(g_st.svc.context);   /* what bbf_ui_new does */
    g_st.reduce_motion = 1;
    g_st.reduce_motion_follow_os = 0;
    g_sh = bb_shell_create_headless(&g_st, 1600, 1000, 1.0f, &e);
    if (!g_sh) return 0;
    cui_a11y_enable(tk_ui(g_sh), true);
    frames(3);
    return 1;
}

/* the lowest wide text area of the page: the Agent composer */
static int composer(cui_rect *out) {
    const cui_a11y_tree *t = tree();
    int i, best = -1;
    for (i = 0; t && i < t->count; i++) {
        cui_rect r = t->nodes[i].rect;
        if (t->nodes[i].role != CUI_A11Y_TEXTAREA || r.w < 150) continue;
        if (best < 0 || r.y > t->nodes[best].rect.y) best = i;
    }
    if (best >= 0 && out) *out = t->nodes[best].rect;
    return best;
}
/* types into the composer like WM_CHAR and sends with Enter (the user's path) */
static int send_ui(const char *text) {
    cui_rect r;
    const char *p = text;
    if (composer(&r) < 0) { fprintf(stderr, "composer not found\n"); return 0; }
    tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2);
    while (*p) {   /* lines: Shift+Enter between them, Enter sends */
        const char *nl = strchr(p, '\n');
        char line[600];
        size_t n = nl ? (size_t)(nl - p) : strlen(p);
        if (n >= sizeof line) n = sizeof line - 1;
        memcpy(line, p, n);
        line[n] = 0;
        cui_input_text(tk_ui(g_sh), line);
        frames(1);
        if (!nl) break;
        tk_key(g_sh, CUI_KEY_ENTER, CUI_MOD_SHIFT);
        p = nl + 1;
    }
    frames(2);
    tk_key(g_sh, CUI_KEY_ENTER, 0);
    frames(4);
    return 1;
}
static int settled(void) {   /* nothing in flight and no live stream (a refused send leaves the phase IDLE) */
    bb_ag_stream_phase ph = bb_agent_stream_phase(M());
    return !bb_agent_busy(M()) && (ph == BB_AGS_TERMINAL || ph == BB_AGS_IDLE || ph == BB_AGS_DEGRADED);
}
static int wait_settled(int ms) {
    int64_t end = bbf_unix_ms() + ms;
    while (bbf_unix_ms() < end) { if (settled()) { frames(6); return 1; } frames(1); bbf_sleep_ms(15); }
    return 0;
}
/* visible text of the newest ASSISTANT message (0 while only the user's message exists) */
static int last_text_len(void) {
    int n = bb_agent_msg_count(M()), j, len = 0;
    const bb_ag_message *m = n > 0 ? bb_agent_msg(M(), n - 1) : NULL;
    if (m && m->role == BB_AGR_NOTICE && n > 1) m = bb_agent_msg(M(), n - 2);   /* a provider notice follows the partial reply */
    if (!m || m->role != BB_AGR_ASSISTANT) return 0;
    for (j = 0; m && j < m->nblocks; j++) if (m->blocks[j].kind == BB_AGK_MARKDOWN && m->blocks[j].text) len += (int)strlen(m->blocks[j].text);
    return len;
}
/* the newest local_action block of the open conversation that is not in `seen` */
static int new_action(char seen[][37], int nseen, char id[37], int ms) {
    int64_t end = bbf_unix_ms() + ms;
    id[0] = 0;
    while (bbf_unix_ms() < end) {
        int i, j, k;
        for (i = 0; i < bb_agent_msg_count(M()); i++) {
            const bb_ag_message *m = bb_agent_msg(M(), i);
            for (j = 0; j < m->nblocks; j++) {
                const bb_ag_block *b = &m->blocks[j];
                int old = 0;
                if (b->kind != BB_AGK_LOCAL_ACTION || b->state != BB_AGB_COMPLETE || !b->la_action_id[0]) continue;
                for (k = 0; k < nseen; k++) if (!strcmp(seen[k], b->la_action_id)) old = 1;
                if (!old) { snprintf(id, 37, "%s", b->la_action_id); return 1; }
            }
        }
        frames(1);
        bbf_sleep_ms(15);
    }
    return 0;
}
static int card_until(const char *id, int ui, int want_reported, int ms, bb_brc_card *cd) {
    int64_t end = bbf_unix_ms() + ms;
    while (bbf_unix_ms() < end) {
        if (bb_brc_card_get(BRC(), id, cd) == BBF_OK && (int)cd->ui == ui && (!want_reported || cd->reported)) return 1;
        frames(1);
        bbf_sleep_ms(15);
    }
    return 0;
}
/* the server's record of an action (read through the model's own transport) */
typedef struct srv_read { int done, http; char body[2048]; } srv_read;
static void srv_cb(void *u, uint64_t tag, const bbf_api_response *rs) {
    srv_read *rd = (srv_read *)u;
    (void)tag;
    rd->http = rs ? rs->http_status : 0;
    snprintf(rd->body, sizeof rd->body, "%.*s", rs && rs->body ? (int)rs->body_len : 0, rs && rs->body ? rs->body : "");
    rd->done = 1;
}
static int server_state_is(const char *id, const char *state) {
    srv_read rd;
    char path[128], want[64], want2[64];
    int64_t end = bbf_unix_ms() + 20000;
    memset(&rd, 0, sizeof rd);
    snprintf(path, sizeof path, "/agent/local-actions/%s", id);
    if (bb_agent_raw(M(), BBF_API_GET, path, NULL, NULL, srv_cb, &rd, 0) != BBF_OK) return 0;
    while (!rd.done && bbf_unix_ms() < end) { frames(1); bbf_sleep_ms(10); }
    snprintf(want, sizeof want, "\"state\":\"%s\"", state);
    snprintf(want2, sizeof want2, "\"state\": \"%s\"", state);
    printf("  server %s: http=%d %.300s\n", id, rd.http, rd.body);
    return rd.http == 200 && (strstr(rd.body, want) || strstr(rd.body, want2));
}
static int sign_in_ui(const char *email) {
    if (!nav("AUTH-01")) return 0;
    frames(4);
    if (tk_find(g_sh, bb_t(g_sh, "acct.mode_existing"), NULL) >= 0) { tk_click(g_sh, bb_t(g_sh, "acct.mode_existing")); frames(2); }
    {   /* the e-mail field may be prefilled: replace it */
        cui_rect r;
        int k;
        if (tk_find_ex(g_sh, bb_t(g_sh, "acct.email"), 1, 0, &r) >= 0 || tk_find_ex(g_sh, bb_t(g_sh, "acct.email"), 0, 0, &r) >= 0) {
            tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2);
            tk_key(g_sh, CUI_KEY_END, 0);
            for (k = 0; k < 96; k++) tk_key(g_sh, CUI_KEY_BACKSPACE, 0);
            cui_input_text(tk_ui(g_sh), email);
            frames(2);
        }
    }
    if (!type_into(bb_t(g_sh, "acct.password"), "correct horse battery staple")) return 0;
    if (!click("acct.sign_in")) return 0;
    return wait_acct(BBF_ACCT_SIGNED_IN, 30000);
}
static long long outbox_count(const char *state) {
    char *j = g_ctx->workspace ? bbf_sync_state_json(g_ctx->workspace, NULL) : NULL, pat[48];
    const char *p;
    long long n = 0;
    snprintf(pat, sizeof pat, "\"%s\":", state);
    if (j && (p = strstr(j, "\"outbox\":{")) && (p = strstr(p, pat))) n = atoll(p + strlen(pat));
    bbf_free(j);
    return n;
}
static long long outbox_open(void) { return outbox_count("pending") + outbox_count("in_flight") + outbox_count("unknown"); }
static int agent_ready(int ms) {
    int64_t end = bbf_unix_ms() + ms;
    while (bbf_unix_ms() < end) { if (M() && bb_agent_avail(M()) == BB_AGA_READY) return 1; frames(1); bbf_sleep_ms(20); }
    return 0;
}

int main(void) {
    const char *origin = getenv("BB_E2E_ORIGIN");
    char root[1024], email[96], inv[200], code[200], ws[37], conv[37], la_home[37], la_decl[37], la_plan[37], la_int[37], la_p04[37], la_p01[37];
    char seen[16][37];
    int nseen = 0;
    uint64_t tag;
    bbf_error e;
    bb_brc_card cd;
    g_harness = getenv("BB_E2E_HARNESS");
    if (!origin || !*origin || !g_harness || !*g_harness) {
        printf("e2e_agent_ui=skipped (BB_E2E_ORIGIN / BB_E2E_HARNESS not set)\n");
        return 0;
    }
    bbf_platform_init(&e);
    snprintf(g_dir, sizeof g_dir, "%s", getenv("BB_E2E_SHOTS") && *getenv("BB_E2E_SHOTS") ? getenv("BB_E2E_SHOTS") : "out/agent-ui");
    bbf_mkdirs(g_dir);
    bbf_random_bytes(&tag, sizeof tag);
    snprintf(email, sizeof email, "e2e-agent-ui-%llx@example.test", (unsigned long long)tag);
    snprintf(root, sizeof root, "%s/bb-e2e-agent-ui-%llx", getenv("TMPDIR") ? getenv("TMPDIR") : (getenv("TEMP") ? getenv("TEMP") : "/tmp"),
             (unsigned long long)tag);
    printf("e2e_agent_ui origin=%s shots=%s\n", origin, g_dir);

    /* ================= C1 connected */
    STEP("C1 offline start, shell bound to the live composition; Agent not connected while signed out");
    g_app = start_app(root);
    CHECK(g_app != NULL);
    if (!g_app) return CHECK_DONE("test_e2e_agent_ui");
    g_ctx = bbf_app__context(g_app);
    g_on = bbf_app__online(g_app);
    CHECK(bind_shell());
    if (!g_sh) return CHECK_DONE("test_e2e_agent_ui");
    CHECK(nav("AGENT-01"));
    frames(10);
    CHECK(M() != NULL && bb_agent_avail(M()) != BB_AGA_READY);
    snap("C1_signed-out-not-connected_en-dark_1600x1000");

    STEP("C1 server, account (invitation + mail code), sign-in and workspace through the UI");
    CHECK(nav("AUTH-01"));
    CHECK(type_into(bb_t(g_sh, "acct.server_label"), origin));
    CHECK(click("acct.server_save"));
    snprintf(inv, sizeof inv, "%s", H("invite %s", email));
    CHECK(inv[0] != 0);
    CHECK(tk_click(g_sh, bb_t(g_sh, "acct.mode_new")));
    frames(2);
    CHECK(type_into(bb_t(g_sh, "acct.reg_email"), email));
    CHECK(type_into(bb_t(g_sh, "acct.reg_password"), "correct horse battery staple"));
    CHECK(type_into(bb_t(g_sh, "acct.invite"), inv));
    CHECK(click("acct.register"));
    CHECK(wait_status("\"request\":\"accepted\"", 30000));
    snprintf(code, sizeof code, "%s", H("mail-code %s", email));
    CHECK(code[0] != 0);
    CHECK(type_into(bb_t(g_sh, "acct.verify_code"), code));
    CHECK(click("acct.verify"));
    CHECK(wait_status("\"verify\":\"accepted\"", 30000));
    CHECK(sign_in_ui(email));
    CHECK(nav("AUTH-03"));
    CHECK(type_into(bb_t(g_sh, "ws.create_placeholder"), "Agent UI E2E workspace"));
    CHECK(click("ws.create"));
    confirm_switch_if_asked();
    CHECK(g_ctx->workspace != NULL);
    if (!g_ctx->workspace) return CHECK_DONE("test_e2e_agent_ui");
    snprintf(ws, sizeof ws, "%s", bbf_store_id(g_ctx->workspace));
    CHECK(nav("AUTH-03"));
    /* the Agent works in an ONLINE brand: link the workspace and push it (Sync now) before the first request */
    CHECK(tk_find(g_sh, bb_t(g_sh, "sync.link"), NULL) >= 0);
    CHECK(click("sync.link"));
    CHECK(wait_status("\"linked\":true", 30000));
    frames(3);
    /* ================= C0 (PH04-AB-INT01-R01 C-01, QA03-F01): a new-chat send while the brand is linked but not yet
     * synced is refused by the server (POST /conversations 404 not_found): no "Sending..." remains, the text is back
     * in the composer, nothing is invented; after Sync the same text sends once */
    STEP("C0 refused new-chat create before the first sync: no Sending..., text restored, no conversation invented");
    CHECK(nav("AGENT-01"));
    CHECK(agent_ready(30000));
    {
        static const char c0[] = "C0 before sync \xD8\xB3\xD9\x84\xD8\xA7\xD9\x85";
        int nconv = bb_agent_conv_count(M());
        CHECK(bb_agent_new_chat(M()) == BBF_OK);
        frames(4);
        CHECK(send_ui(c0));
        CHECK(wait_settled(60000));
        printf("  c0 notice=%d draft='%s' sel='%s' msgs=%d\n", (int)bb_agent_notice(M(), NULL), bb_agent_draft(M()), bb_agent_selected_id(M()), bb_agent_msg_count(M()));
        CHECK(bb_agent_notice(M(), NULL) != BB_AGN_NONE);
        CHECK(!has_text("Sending...") && !has_text("\xD8\xAF\xD8\xB1 \xD8\xAD\xD8\xA7\xD9\x84 \xD8\xA7\xD8\xB1\xD8\xB3\xD8\xA7\xD9\x84"));
        CHECK(!strcmp(bb_agent_draft(M()), c0));
        CHECK(bb_agent_selected_id(M())[0] == 0 && bb_agent_msg_count(M()) == 0);
        CHECK(bb_agent_conv_count(M()) == nconv);
        snap_both("C0_create-refused-before-sync");
        bb_agent_draft(M())[0] = 0;
    }
    CHECK(nav("AUTH-03"));
    CHECK(click("sync.now"));
    {
        int64_t end = bbf_unix_ms() + 60000;
        while (bbf_unix_ms() < end && outbox_open() > 0) { frames(1); bbf_sleep_ms(40); }
        CHECK(outbox_open() == 0);
        printf("  workspace linked and synced (open outbox %lld)\n", outbox_open());
    }
    CHECK(nav("AGENT-01"));
    CHECK(agent_ready(30000));
    printf("  agent availability: %d device=%s\n", (int)bb_agent_avail(M()), bb_shell_agent_device_id(g_sh));
    snap_both("C1_connected-ready");

    /* ================= C2 streaming + conversation state */
    STEP("C2 streaming: a multi-chunk MockProvider reply, captured mid-stream and complete");
    CHECK(send_ui("Plan three short posts for a coffee brand.\n#mock:chars=900\n#mock:chunk=6\n#mock:slow_ms=60"));
    {
        int64_t end = bbf_unix_ms() + RUN_MS;
        while (bbf_unix_ms() < end && !(last_text_len() > 60 && !settled())) { frames(1); bbf_sleep_ms(15); }
        CHECK(last_text_len() > 60 && !settled());   /* assistant text arrived while the run is still live */
        CHECK(bb_agent_run(M())->state == BB_AGRUN_RUNNING);
        printf("  mid-stream: %d bytes of the reply shown, run running\n", last_text_len());
        CHECK(node("Stop", 0) >= 0);
        snap("C2_streaming-mid-stream_en-dark_1600x1000");
    }
    CHECK(wait_settled(RUN_MS));
    CHECK(bb_agent_run(M())->state == BB_AGRUN_COMPLETED);
    CHECK(bb_agent_selected_id(M())[0] != 0);
    snprintf(conv, sizeof conv, "%s", bb_agent_selected_id(M()));
    printf("  conversation %s messages=%d run=%d\n", conv, bb_agent_msg_count(M()), (int)bb_agent_run(M())->state);
    snap_both("C2_streaming-complete");

    /* ================= C5 versions (on the C2 conversation) */
    STEP("C5 Regenerate through the UI: a second version, the device-local limitation is visible; previous version");
    {
        int rg = node_last("Regenerate"), shown = -1;
        CHECK(rg >= 0);
        click_node(rg);
        CHECK(wait_settled(RUN_MS));
        frames(10);
        CHECK(bb_agent_versions(M(), bb_agent_msg_count(M()) - 1, &shown) >= 2 || node("Previous version", 0) >= 0);
        CHECK(has_text("versions known on this device"));
        snap_both("C5_versions-2of2");
        CHECK(click_node(node("Previous version", 0)));
        wait_ms(1500);
        snap("C5_versions-1of2_en-dark_1600x1000");
    }
    STEP("C5 version isolation: a new conversation shows no version selector");
    CHECK(bb_agent_new_chat(M()) == BBF_OK);
    frames(6);
    CHECK(send_ui("A separate question in a new conversation.\n#mock:chars=120"));
    CHECK(wait_settled(RUN_MS));
    CHECK(node("Previous version", 0) < 0 && node("Next version", 0) < 0 && !has_text("versions known on this device"));
    snap("C5_new-conversation-no-versions_en-dark_1600x1000");

    /* ================= C3 retry after a provider failure */
    STEP("C3 provider failure after partial output: partial kept, failed, Retry (UI) dispatches a new attempt");
    CHECK(bb_agent_new_chat(M()) == BBF_OK);
    frames(4);
    CHECK(send_ui("Draft a caption.\n#mock:chars=300\n#mock:error_after=60:unavailable"));
    CHECK(wait_settled(RUN_MS));
    CHECK(bb_agent_run(M())->state == BB_AGRUN_FAILED);
    CHECK(last_text_len() > 0);   /* what arrived is kept */
    CHECK(node(bb_t(g_sh, "common.retry"), 0) >= 0);
    snap_both("C3_failed-partial-retry-offered");
    {
        const bb_ag_run *r0 = bb_agent_run(M());
        char run0[64];
        snprintf(run0, sizeof run0, "%s", r0 && r0->id[0] ? r0->id : "");
        CHECK(click_node(node(bb_t(g_sh, "common.retry"), 0)));
        {   /* the retry answers with a NEW run (attempt_of the failed one); wait for the model to attach it */
            int64_t end = bbf_unix_ms() + RUN_MS;
            while (bbf_unix_ms() < end && !strcmp(run0, bb_agent_run(M())->id)) { frames(1); bbf_sleep_ms(15); }
            printf("  retry attached: attempt_of=%s\n", bb_agent_run(M())->attempt_of);
        }
        CHECK(wait_settled(RUN_MS));
        printf("  retry: run %s -> %s state=%d\n", run0, bb_agent_run(M())->id, (int)bb_agent_run(M())->state);
        CHECK(strcmp(run0, bb_agent_run(M())->id) != 0);                 /* a new attempt (new run) */
        CHECK(bb_agent_run(M())->state == BB_AGRUN_FAILED);              /* the directive fails it again: shown as failed */
        snap("C3_after-retry-failed-again_en-dark_1600x1000");
    }

    /* ================= C4 stop */
    STEP("C4 a hanging run stopped from the UI: cancelled, nothing invented");
    CHECK(bb_agent_new_chat(M()) == BBF_OK);
    frames(4);
    CHECK(send_ui("Wait for me.\n#mock:hang"));
    {
        int64_t end = bbf_unix_ms() + RUN_MS;
        while (bbf_unix_ms() < end && bb_agent_run(M())->state != BB_AGRUN_RUNNING) { frames(1); bbf_sleep_ms(15); }
        wait_ms(1500);
    }
    CHECK(!settled());
    {
        int st = node("Stop", 0);
        CHECK(st >= 0);
        click_node(st);
    }
    CHECK(wait_settled(RUN_MS));
    CHECK(bb_agent_run(M())->state == BB_AGRUN_CANCELLED);
    snap("C4_stopped-cancelled_en-dark_1600x1000");

    /* ================= C6 local action, confirmed */
    STEP("C6 ui.navigate HOME-01 requested by the run: awaiting (nothing ran); Open (UI) -> real router; reported");
    CHECK(bb_agent_select(M(), conv) == BBF_OK);
    wait_ms(1500);
    CHECK(send_ui("Take me to the overview.\n#mock:tool=ui.navigate {\"route_id\": \"HOME-01\", \"params\": {}}"));
    CHECK(new_action(seen, nseen, la_home, RUN_MS));
    snprintf(seen[nseen++], 37, "%s", la_home);
    CHECK(card_until(la_home, BB_BRC_AWAITING, 0, 30000, &cd));
    wait_settled(RUN_MS);
    CHECK(!strcmp(route_now(), "AGENT-01"));
    CHECK(wait_node("Open", 10000) >= 0 && wait_node("Don't open", 2000) >= 0);
    CHECK(wait_text("Waiting for your confirmation", 5000));
    snap_both("C6_local-action-awaiting-confirmation");
    CHECK(click_node(wait_node("Open", 10000)));
    frames(10);
    CHECK(!strcmp(route_now(), "HOME-01"));                              /* the effect: the real router navigated */
    snap("C6_after-open-home_en-dark_1600x1000");
    CHECK(card_until(la_home, BB_BRC_SUCCEEDED, 1, 30000, &cd));
    CHECK(server_state_is(la_home, "succeeded"));
    CHECK(nav("AGENT-01"));
    wait_ms(1000);
    CHECK(wait_text("Result recorded by the server", 10000));
    snap_both("C6_local-action-succeeded-reported");

    /* ================= C7 declined */
    STEP("C7 Don't open (UI): cancelled and reported, no navigation");
    CHECK(send_ui("Open the settings.\n#mock:tool=ui.navigate {\"route_id\": \"SET-01\", \"params\": {}}"));
    CHECK(new_action(seen, nseen, la_decl, RUN_MS));
    snprintf(seen[nseen++], 37, "%s", la_decl);
    CHECK(card_until(la_decl, BB_BRC_AWAITING, 0, 30000, &cd));
    wait_settled(RUN_MS);
    CHECK(click_node(wait_node("Don't open", 10000)));
    CHECK(card_until(la_decl, BB_BRC_CANCELLED, 1, 30000, &cd));
    CHECK(!strcmp(route_now(), "AGENT-01"));
    CHECK(server_state_is(la_decl, "cancelled"));
    snap("C7_local-action-declined_en-dark_1600x1000");

    /* ================= C8 refusal */
    STEP("C8 ui.navigate AUTO-01 (not implemented): unavailable, Open never offered, reported");
    /* PH04-AB-INT02 (IP-3): PH08-ANL-I01 implements ANL-03, so the refusal uses AUTO-01 (Automation, a later phase) */
    if (g_st.router.state[bb_router_find_id("AUTO-01")] != BBF_ROUTE_NOT_IMPLEMENTED)
        fprintf(stderr, "AUTO-01 is no longer NOT_IMPLEMENTED: pick another unavailable route for C8\n");
    CHECK(g_st.router.state[bb_router_find_id("AUTO-01")] == BBF_ROUTE_NOT_IMPLEMENTED);
    CHECK(send_ui("Open the automation rules.\n#mock:tool=ui.navigate {\"route_id\": \"AUTO-01\", \"params\": {}}"));
    CHECK(new_action(seen, nseen, la_plan, RUN_MS));
    snprintf(seen[nseen++], 37, "%s", la_plan);
    CHECK(card_until(la_plan, BB_BRC_UNAVAILABLE, 1, 30000, &cd) && !strcmp(cd.reason, "route_not_available"));
    wait_settled(RUN_MS);
    CHECK(server_state_is(la_plan, "refused"));
    CHECK(!strcmp(route_now(), "AGENT-01"));
    snap_both("C8_local-action-refused-unavailable");

    /* PH04-AB-INT02 (IP-4): PLAN-04 (work/content/:id) is AVAILABLE in the integrated build; M1 navigation carries no
     * identity -> refused as a parameter error, reported, never navigated (guide admission stays owner-gated) */
    STEP("C8b ui.navigate PLAN-04 without an id: refused invalid_args, reported, never navigated");
    CHECK(g_st.router.state[bb_router_find_id("PLAN-04")] == BBF_ROUTE_AVAILABLE);
    CHECK(send_ui("Open that content item.\n#mock:tool=ui.navigate {\"route_id\": \"PLAN-04\", \"params\": {}}"));
    CHECK(new_action(seen, nseen, la_p04, RUN_MS));
    snprintf(seen[nseen++], 37, "%s", la_p04);
    CHECK(card_until(la_p04, BB_BRC_REFUSED, 1, 30000, &cd) && !strcmp(cd.reason, "invalid_args"));
    wait_settled(RUN_MS);
    CHECK(server_state_is(la_p04, "refused"));
    CHECK(!strcmp(route_now(), "AGENT-01"));
    snap("C8b_local-action-plan04-no-id-refused_en-dark_1600x1000");

    /* PH04-AB-INT02 (IP-4): a newly available route without parameters, PLAN-01 (Content Board): Open -> real router */
    STEP("C8c ui.navigate PLAN-01: awaiting, Open (UI) -> real router reaches PLAN-01, succeeded, reported");
    CHECK(send_ui("Open the content board.\n#mock:tool=ui.navigate {\"route_id\": \"PLAN-01\", \"params\": {}}"));
    CHECK(new_action(seen, nseen, la_p01, RUN_MS));
    snprintf(seen[nseen++], 37, "%s", la_p01);
    CHECK(card_until(la_p01, BB_BRC_AWAITING, 0, 30000, &cd));
    wait_settled(RUN_MS);
    CHECK(click_node(wait_node("Open", 10000)));
    frames(10);
    CHECK(!strcmp(route_now(), "PLAN-01"));
    CHECK(card_until(la_p01, BB_BRC_SUCCEEDED, 1, 30000, &cd));
    CHECK(server_state_is(la_p01, "succeeded"));
    CHECK(nav("AGENT-01"));
    wait_ms(1000);

    /* ================= C9 interruption mid-dispatch, restart, recovery */
    STEP("C9 an awaiting action reaches DISPATCHING (ledger API), then shell + composition restart; recovery");
    CHECK(send_ui("Back to the overview, please.\n#mock:tool=ui.navigate {\"route_id\": \"HOME-01\", \"params\": {}}"));
    CHECK(new_action(seen, nseen, la_int, RUN_MS));
    snprintf(seen[nseen++], 37, "%s", la_int);
    CHECK(card_until(la_int, BB_BRC_AWAITING, 0, 30000, &cd));
    wait_settled(RUN_MS);
    {
        bb_br_store ls;
        bb_br_record rec;
        int64_t end = bbf_unix_ms() + 20000;
        while (bbf_unix_ms() < end && !(bb_brc_card_get(BRC(), la_int, &cd) == BBF_OK && cd.ack_reported)) { frames(1); bbf_sleep_ms(15); }
        bb_br_store_workspace(&ls, g_ctx->workspace);
        CHECK(bb_br_ledger_set(&ls, la_int, BB_BRL_PENDING, "", &e) == BBF_OK);       /* the user confirmed ...      */
        CHECK(bb_br_ledger_set(&ls, la_int, BB_BRL_DISPATCHING, "", &e) == BBF_OK);   /* ... and dispatch began (B1) */
        CHECK(bb_br_ledger_get(&ls, la_int, &rec) == BBF_OK && rec.state == BB_BRL_DISPATCHING && rec.attempt == 1);
    }
    bb_shell_destroy(g_sh);   /* the process's product objects end before B3 */
    g_sh = NULL;
    bbf_app_shutdown(g_app);
    g_app = start_app(root);
    CHECK(g_app != NULL);
    if (!g_app) return CHECK_DONE("test_e2e_agent_ui");
    g_ctx = bbf_app__context(g_app);
    g_on = bbf_app__online(g_app);
    CHECK(bind_shell());
    if (!g_sh) return CHECK_DONE("test_e2e_agent_ui");
    if (g_ctx->account_ops->state(g_ctx->account_ops->user) != BBF_ACCT_SIGNED_IN) CHECK(sign_in_ui(email));
    if (!g_ctx->workspace) {
        CHECK(nav("AUTH-03"));
        if (tk_find(g_sh, bb_t(g_sh, "ws.reopen_last"), NULL) >= 0) CHECK(click("ws.reopen_last"));
        else {
            char nm[200];
            snprintf(nm, sizeof nm, "%s %s", bb_t(g_sh, "ws.open"), "Agent UI E2E workspace");
            CHECK(tk_click(g_sh, nm));
        }
        confirm_switch_if_asked();
    }
    CHECK(g_ctx->workspace != NULL && !strcmp(bbf_store_id(g_ctx->workspace), ws));
    CHECK(nav("AGENT-01"));
    CHECK(agent_ready(30000));
    CHECK(bb_agent_select(M(), conv) == BBF_OK);   /* conversation state: restored from the server */
    wait_ms(3000);
    CHECK(bb_agent_msg_count(M()) > 0);
    CHECK(card_until(la_int, BB_BRC_EFFECT_UNKNOWN, 1, 60000, &cd));
    CHECK(!strcmp(route_now(), "AGENT-01"));                               /* never re-run */
    CHECK(wait_text("May have run", 10000) && node_last("Open") < 0);
    CHECK(server_state_is(la_int, "effect_unknown"));
    {
        bb_br_store ls;
        bb_br_record rec;
        bb_br_store_workspace(&ls, g_ctx->workspace);
        CHECK(bb_br_ledger_get(&ls, la_int, &rec) == BBF_OK && rec.state == BB_BRL_EFFECT_UNKNOWN && rec.attempt == 1);   /* no redispatch */
        CHECK(bb_br_ledger_get(&ls, la_home, &rec) == BBF_OK && rec.state == BB_BRL_SUCCEEDED && rec.attempt == 1);
    }
    wait_ms(1500);
    snap_both("C9_recovered-effect-unknown-not-repeated");

    bb_shell_destroy(g_sh);
    bbf_app_shutdown(g_app);
    printf("e2e_agent_ui=checked steps=%d failures=%d shots=%d\n", g_steps, bbf_t_fail, g_shots);
    return CHECK_DONE("test_e2e_agent_ui");
}
