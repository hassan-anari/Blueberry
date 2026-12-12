/* PH04-L02 F-M1-07 (owner: L-AGENT-UI): visual and accessibility coverage of the M1 local-action card on the headless
 * CUI shell. Everything below the card is the REAL product path, unchanged:
 *   - the shell's own bridge controller (bb_brc, created by the Agent view) with the shell's own environment callbacks
 *     (identity from the published Agent host, the open workspace's store, the application router);
 *   - the durable ledger in a REAL workspace store (bbf_store_create_workspace / workspace_setting rows);
 *   - the product binding path: a published bb_agent_host (IR-L-01/02) whose transport is the LABELLED fixture (the
 *     "Test fixture" badge stays on screen); the fixture only answers the M1 endpoints (ack / outcome / read);
 *   - the approval rule (ui.navigate requires confirmation: nothing runs before Open).
 * States exercised: waiting (no workspace open), awaiting confirmation, cancelled (Don't open), unavailable
 * (AUTO-01 not implemented in this build; ANL-03 until PH08-ANL-I01: refused route_not_available; PH04-AB-INT02 IP-3), expired (expired before it ran), refused (an
 * action bound to another account: never recorded), effect_unknown (a navigation interrupted mid-dispatch: the
 * DISPATCHING ledger row written through the bridge API exactly as a crash would leave it, then a restart of the
 * shell; recovery by the controller, never re-run), succeeded (Open -> the REAL router navigates to HOME-01; the
 * acceptance comes from the labelled fixture, not from a backend: a fixture-class capture, not a live success).
 * Not producible without simulating: `executing` (synchronous inside Confirm) and `failed` (needs a router failure);
 * both stay covered at controller level by test_bridge_ctl and are NOT captured here.
 * Screenshots: <evidence>/agent-local-action/ (headless, not Windows / Narrator / IME / per-monitor DPI evidence). */
#include "bb_ui_testkit.h"
#include "bbf_check.h"
#include "bb_agent_preview.h"
#include "bb_agent_host.h"
#include "bb_bridge_ctl.h"
#include "bb_services.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ACC "77777777-7777-4777-8777-777777777777"
#define ACC2 "79999999-7777-4777-8777-777777777777"
#define DEV "88888888-8888-4888-8888-888888888888"
#define FUTURE "2099-01-01T00:00:00Z"
#define PAST "2000-01-01T00:00:00Z"

static int shots = 0;
static bb_shell *g_sh;
static bb_ui_state g_st;
static fx_server *g_s;
static bb_agent_transport g_tr;
static bbf_ui_context g_ctx;
static bbf_store *g_store;
static char g_ws[37], g_brand[37];

static void frames(int n) { tk_frames(g_sh, n); }
static const cui_a11y_tree *tree(void) { return cui_a11y_tree_get(tk_ui(g_sh)); }

/* ---- the published host (the composition's role in the product): fixture transport, signed-in identity */
static int h_identity(void *u, char a[37], char d[37]) { (void)u; snprintf(a, 37, ACC); snprintf(d, 37, DEV); return 1; }
static int h_account_state(void *u) { (void)u; return 0; }
static bb_agent_host g_host;

static int la_route_ok(void *u, const char *r) { (void)u; return !strcmp(r, "HOME-01"); }

static void snap(const char *name) {
    char path[700];
    frames(30);
    snprintf(path, sizeof path, "%s/agent-local-action/%s.png", BB_UI_EVIDENCE, name);
    if (bb_shell_write_png(g_sh, path) == BBF_OK) shots++;
    else fprintf(stderr, "could not write %s\n", path);
}
static void look(int fa, int light, int w, int h) {
    bb_theme_cancel(&g_st.theme);
    bb_theme_set_mode(&g_st.theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(&g_st, NULL);
    bb_ui_state_set_locale(&g_st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
    bb_shell_resize(g_sh, w, h, 1.0f);
    frames(30);
}
static int has_text(const char *needle) {
    const cui_a11y_tree *t = tree();
    int i;
    for (i = 0; t && i < t->count; i++) if (t->nodes[i].name && strstr(t->nodes[i].name, needle) && t->nodes[i].rect.w > 0) return 1;
    return 0;
}
static int node(const char *name) {
    const cui_a11y_tree *t = tree();
    int i, b = -1;
    for (i = 0; t && i < t->count; i++) if (t->nodes[i].name && !strcmp(t->nodes[i].name, name) && t->nodes[i].rect.w > 0) b = i;
    return b;
}
static int unnamed_focusables(void) {
    const cui_a11y_tree *t = tree();
    int i, n = 0;
    for (i = 0; t && i < t->count; i++)
        if ((t->nodes[i].state & CUI_A11Y_FOCUSABLE) && t->nodes[i].rect.w > 0 && (!t->nodes[i].name || !t->nodes[i].name[0])) {
            n++;
            fprintf(stderr, "unnamed focusable control: role %d at %.0f,%.0f\n", t->nodes[i].role, t->nodes[i].rect.x, t->nodes[i].rect.y);
        }
    return n;
}
static void finish(void) {
    int i;
    bb_agent *m = bb_shell_agent_model(g_sh);
    for (i = 0; i < 300 && (bb_agent_busy(m) || bb_agent_stream_phase(m) != BB_AGS_TERMINAL); i++) { fx_advance(g_s, 1); frames(2); }
    frames(10);
}

/* LocalActionRequest with the digest over its complete identity (the canonicalisation test_bridge proves equal to the
 * server's golden vectors); same shape as test_bridge_ctl's */
static int make_request(char *out, size_t cap, const char *action_id, const char *account, const char *route, const char *expires) {
    char ident[4096], dg[65];
    const bb_br_catalogue *cat = bb_brc_catalogue(bb_shell_agent_bridge(g_sh));
    int w = snprintf(ident, sizeof ident,
                     "{\"action_id\":\"%s\",\"run_id\":\"55555555-5555-4555-8555-555555555555\",\"scope\":{\"workspace_id\":\"%s\","
                     "\"brand_id\":\"%s\"},\"account_id\":\"%s\",\"device_id\":\"%s\",\"op\":\"ui.navigate\",\"op_version\":1,"
                     "\"args\":{\"route_id\":\"%s\",\"params\":{}},\"inputs\":[],\"catalogue_digest\":\"%s\",\"policy_version\":\"m1.1\","
                     "\"expires_at\":\"%s\"}",
                     action_id, g_ws, g_brand, account, DEV, route, cat ? cat->digest : "", expires);
    if (w < 0 || (size_t)w >= sizeof ident || bb_ag_jcs_sha256(ident, strlen(ident), dg) != 0) return 0;
    ident[strlen(ident) - 1] = 0;
    w = snprintf(out, cap, "%s,\"conversation_id\":\"66666666-6666-4666-8666-666666666666\",\"requires_confirmation\":\"confirm\","
                           "\"digest\":\"%s\"}", ident, dg);
    return w > 0 && (size_t)w < cap;
}

/* one conversation per state (isolated), the assistant answer carries the action */
static void deliver(const char *action_id, const char *account, const char *route, const char *expires, const char *ask) {
    bb_agent *m = bb_shell_agent_model(g_sh);
    char js[4096];
    CHECK(make_request(js, sizeof js, action_id, account, route, expires));
    if (!strcmp(route, "AUTO-01") || !strcmp(route, "PLAN-04"))
        fx_set_local_action(g_s, js, "Open the publishing calendar",
                            "\xD8\xA8\xD8\xA7\xD8\xB2 \xDA\xA9\xD8\xB1\xD8\xAF\xD9\x86 \xD8\xAA\xD9\x82\xD9\x88\xDB\x8C\xD9\x85 \xD8\xA7\xD9\x86\xD8\xAA\xD8\xB4\xD8\xA7\xD8\xB1");
    else fx_set_local_action(g_s, js, "Open the Overview", "\xD8\xA8\xD8\xA7\xD8\xB2 \xDA\xA9\xD8\xB1\xD8\xAF\xD9\x86 \xD9\x86\xD9\x85\xD8\xA7\xDB\x8C \xDA\xA9\xD9\x84\xDB\x8C");
    bb_agent_new_chat(m);
    frames(4);
    fx_set_script(g_s, FX_SCRIPT_LOCAL_ACTION);
    CHECK(bb_agent_send(m, ask, NULL) == BBF_OK);
    finish();
}

static int card(const char *action_id, bb_brc_card *cd) {
    memset(cd, 0, sizeof *cd);
    return bb_brc_card_get(bb_shell_agent_bridge(g_sh), action_id, cd) == BBF_OK;
}

static void both_looks(const char *state) {
    char name[160];
    CHECK(unnamed_focusables() == 0);
    snprintf(name, sizeof name, "F-M1-07_local-action_%s_en-dark_1600x1000", state);
    snap(name);
    look(1, 1, 1600, 1000);
    CHECK(unnamed_focusables() == 0);
    snprintf(name, sizeof name, "F-M1-07_local-action_%s_fa-light_1600x1000", state);
    snap(name);
    look(0, 0, 1600, 1000);
}

static void new_shell(void) {
    bbf_error e;
    g_sh = bb_shell_create_headless(&g_st, 1600, 1000, 1.0f, &e);
    CHECK(g_sh != NULL);
    cui_a11y_enable(tk_ui(g_sh), true);
    frames(6);
    {
        bbf_error ee;
        bb_router_navigate_id(&g_st.router, "AGENT-01", NULL, 0, &ee);
    }
    frames(10);
}

int main(void) {
    bbf_error e;
    bbf_store_config cfg;
    bbf_scope sc;
    char root[700], du[800], db[800], dt[800], dir[700], content[37];
    int64_t rev;
    bb_brc_card cd;
    snprintf(dir, sizeof dir, "%s/agent-local-action", BB_UI_EVIDENCE);
    bbf_mkdirs(dir);
    snprintf(root, sizeof root, "%s/la-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
    bbf_mkdirs(root);

    /* a real workspace store with a brand (the ledger lives in its workspace_setting rows) */
    memset(&cfg, 0, sizeof cfg);
    BBF_STRUCT_INIT_HEADER(cfg, bbf_store_config, 1);
    snprintf(du, sizeof du, "%s/user", root); bbf_mkdirs(du);
    snprintf(db, sizeof db, "%s/backups", root); bbf_mkdirs(db);
    snprintf(dt, sizeof dt, "%s/temp", root); bbf_mkdirs(dt);
    cfg.user_root = du; cfg.backups_root = db; cfg.temp_root = dt;
    if (bbf_store_create_workspace(&cfg, "Local action UI", g_ws, &e) == BBF_E_NOT_IMPLEMENTED) {
        printf("SKIP test_ui_local_action: stub storage in this configuration\n");
        return 0;
    }
    g_store = bbf_store_open(&cfg, g_ws, &e);
    CHECK(g_store != NULL);
    if (!g_store) return CHECK_DONE("test_ui_local_action");
    {
        char brand[37];
        CHECK(bbf_brand_create(g_store, "Brand", "en", brand, &e) == BBF_OK && bbf_scope_for(g_store, brand, &sc, &e) == BBF_OK &&
              bbf_content_create(g_store, &sc, "Original", content, &rev, &e) == BBF_OK);
    }
    /* the server-side scope the fixture's conversations live in (its workspace / brand ids, as the online workspace's
     * server ids would be); the ledger rows are kept in the open workspace's store above */
    snprintf(g_ws, sizeof g_ws, "%s", FX_WS);
    snprintf(g_brand, sizeof g_brand, "%s", FX_BRAND);

    /* the fixture as the product transport through the published host (the shell binds it like the composition's) */
    g_s = fx_new();
    fx_seed(g_s);
    g_tr = fx_transport(g_s);
    memset(&g_host, 0, sizeof g_host);
    g_host.transport = &g_tr;
    g_host.identity = h_identity;
    g_host.account_state = h_account_state;
    bb_agent_host_publish(&g_host);
    agent_preview_scope(g_ws, g_brand);   /* the open workspace + brand the Agent and the ledger are scoped to */
    memset(&g_ctx, 0, sizeof g_ctx);
    g_ctx.abi = 1;
    g_ctx.size = (uint32_t)sizeof g_ctx;
    g_ctx.generation = 1;
    g_ctx.workspace = NULL;              /* first: no workspace handle open -> the card can only wait */
    bb_services_bind(&g_ctx);

    bb_ui_state_init(&g_st, NULL, BBF_LOCALE_EN);
    new_shell();
    CHECK(bb_agent_avail(bb_shell_agent_model(g_sh)) == BB_AGA_READY);
    CHECK(has_text("Test fixture"));

    /* ---- waiting: seen, not recordable (no workspace open): nothing done, nothing sent */
    deliver("a0000001-0000-4000-8000-000000000000", ACC, "HOME-01", FUTURE, "Open the overview for me");
    CHECK(card("a0000001-0000-4000-8000-000000000000", &cd) && cd.ui == BB_BRC_WAITING && !cd.recorded);
    CHECK(fx_get_la_stats(g_s)->acks == 0);
    CHECK(has_text("Sign in and open this brand's workspace"));
    both_looks("waiting");

    /* ---- the workspace opens: recorded, acknowledged, awaiting confirmation (nothing ran) */
    g_ctx.workspace = g_store;
    g_ctx.generation++;
    frames(20);
    CHECK(card("a0000001-0000-4000-8000-000000000000", &cd) && cd.ui == BB_BRC_AWAITING && cd.recorded);
    CHECK(fx_get_la_stats(g_s)->acks >= 1);
    CHECK(!strcmp(bb_router_id(bb_router_current(&g_st.router)->index), "AGENT-01"));   /* confirmation first */
    CHECK(node("Open") >= 0 && node("Don't open") >= 0);
    CHECK(has_text("Waiting for your confirmation"));
    both_looks("awaiting-confirmation");
    look(0, 0, 1280, 720);
    snap("F-M1-07_local-action_awaiting-confirmation_en-dark_1280x720");
    look(0, 0, 1600, 1000);

    /* ---- cancellation: Don't open -> cancelled, reported; nothing navigated */
    CHECK(tk_click(g_sh, "Don't open"));
    frames(20);
    CHECK(card("a0000001-0000-4000-8000-000000000000", &cd) && cd.ui == BB_BRC_CANCELLED && cd.reported);
    CHECK(!strcmp(fx_get_la_stats(g_s)->last_state, "cancelled"));
    CHECK(!strcmp(bb_router_id(bb_router_current(&g_st.router)->index), "AGENT-01"));
    CHECK(node("Open") < 0);
    both_looks("cancelled");

    /* ---- unavailable: AUTO-01 is not implemented in this build -> refused (route_not_available), reported.
     * PH04-AB-INT02 (IP-3): PH08-ANL-I01 implements ANL-03, so this state moved to AUTO-01 (no silent drift). */
    if (g_st.router.state[bb_router_find_id("AUTO-01")] != BBF_ROUTE_NOT_IMPLEMENTED)
        fprintf(stderr, "AUTO-01 is no longer NOT_IMPLEMENTED: pick another unavailable route for this state\n");
    CHECK(g_st.router.state[bb_router_find_id("AUTO-01")] == BBF_ROUTE_NOT_IMPLEMENTED);
    deliver("a0000002-0000-4000-8000-000000000000", ACC, "AUTO-01", FUTURE, "Open the automation rules");
    frames(10);
    CHECK(card("a0000002-0000-4000-8000-000000000000", &cd) && cd.ui == BB_BRC_UNAVAILABLE && !strcmp(cd.reason, "route_not_available"));
    CHECK(node("Open") < 0);
    CHECK(has_text("route_not_available"));
    both_looks("unavailable");

    /* ---- expired before it ran: timed out, reported, Open never offered */
    deliver("a0000003-0000-4000-8000-000000000000", ACC, "HOME-01", PAST, "Open the overview (late)");
    frames(10);
    CHECK(card("a0000003-0000-4000-8000-000000000000", &cd) && cd.ui == BB_BRC_EXPIRED);
    CHECK(node("Open") < 0);
    both_looks("expired");

    /* ---- refused: bound to another account -> never recorded, never acknowledged */
    {
        int acks = fx_get_la_stats(g_s)->acks;
        deliver("a0000004-0000-4000-8000-000000000000", ACC2, "HOME-01", FUTURE, "Open the overview (other account)");
        frames(10);
        CHECK(card("a0000004-0000-4000-8000-000000000000", &cd) && cd.ui == BB_BRC_REFUSED && !cd.recorded);
        CHECK(fx_get_la_stats(g_s)->acks == acks);
        CHECK(node("Open") < 0);
        both_looks("refused");
    }

    /* ---- effect_unknown: Open was confirmed and the dispatch was interrupted (process ended with the ledger row
     * DISPATCHING, written through the bridge API exactly as a crash leaves it); the restarted shell recovers it as
     * "may have run", reports effect_unknown and never re-runs it */
    deliver("a0000005-0000-4000-8000-000000000000", ACC, "HOME-01", FUTURE, "Open the overview (interrupted)");
    frames(10);
    CHECK(card("a0000005-0000-4000-8000-000000000000", &cd) && cd.ui == BB_BRC_AWAITING);
    {
        bb_br_store ls;
        bb_br_request r;
        bb_br_local_ctx lc;
        char js[4096], conv[37];
        snprintf(conv, sizeof conv, "%s", bb_agent_selected_id(bb_shell_agent_model(g_sh)));
        bb_br_store_workspace(&ls, g_store);
        CHECK(make_request(js, sizeof js, "a0000005-0000-4000-8000-000000000000", ACC, "HOME-01", FUTURE));
        CHECK(bb_br_request_parse(js, strlen(js), &r, &e) == BBF_OK);
        memset(&lc, 0, sizeof lc);
        snprintf(lc.account_id, 37, ACC); snprintf(lc.device_id, 37, DEV);
        snprintf(lc.workspace_id, 37, "%s", g_ws); snprintf(lc.brand_id, 37, "%s", g_brand);
        lc.catalogue = bb_brc_catalogue(bb_shell_agent_bridge(g_sh));
        lc.now_unix_ms = bbf_unix_ms();
        lc.route_available = la_route_ok;
        {
            int ok = bb_br_confirm(&ls, &r, &lc, &e);
            if (ok != BBF_OK) fprintf(stderr, "confirm: %s\n", e.message);
            CHECK(ok == BBF_OK);
        }
        CHECK(bb_br_ledger_set(&ls, "a0000005-0000-4000-8000-000000000000", BB_BRL_DISPATCHING, "", &e) == BBF_OK);
        bb_br_request_free(&r);
        /* the process ends (shell destroyed: controller and model freed) and starts again */
        bb_shell_destroy(g_sh);
        new_shell();
        bb_agent_select(bb_shell_agent_model(g_sh), conv);
        frames(10);
        finish();
        frames(20);
        CHECK(card("a0000005-0000-4000-8000-000000000000", &cd) && cd.ui == BB_BRC_EFFECT_UNKNOWN);
        CHECK(!strcmp(bb_router_id(bb_router_current(&g_st.router)->index), "AGENT-01"));   /* never re-run */
        CHECK(node("Open") < 0);
        CHECK(has_text("May have run"));
        both_looks("effect-unknown");
    }

    /* ---- succeeded: Open -> the shell's REAL router navigates to HOME-01 (the effect), the outcome is reported (the
     * acceptance is the labelled fixture's). Captured on AGENT-01 after returning to it. */
    deliver("a0000006-0000-4000-8000-000000000000", ACC, "HOME-01", FUTURE, "Open the overview now");
    frames(10);
    CHECK(card("a0000006-0000-4000-8000-000000000000", &cd) && cd.ui == BB_BRC_AWAITING);
    CHECK(tk_click(g_sh, "Open"));
    frames(20);
    CHECK(!strcmp(bb_router_id(bb_router_current(&g_st.router)->index), "HOME-01"));
    CHECK(card("a0000006-0000-4000-8000-000000000000", &cd) && cd.ui == BB_BRC_SUCCEEDED);
    {
        bbf_error ee;
        bb_router_navigate_id(&g_st.router, "AGENT-01", NULL, 0, &ee);
    }
    frames(20);
    CHECK(card("a0000006-0000-4000-8000-000000000000", &cd) && cd.reported);
    both_looks("succeeded-real-router");

    /* ---- PH04-AB-INT02 (IP-4), product path: PLAN-04 (work/content/:id) is AVAILABLE in the integrated build but M1
     * navigation carries no identity -> refused as a parameter error (invalid_args; card Refused), reported, Open never offered */
    CHECK(g_st.router.state[bb_router_find_id("PLAN-04")] == BBF_ROUTE_AVAILABLE);
    deliver("a0000007-0000-4000-8000-000000000000", ACC, "PLAN-04", FUTURE, "Open that content item");
    frames(10);
    CHECK(card("a0000007-0000-4000-8000-000000000000", &cd) && cd.ui == BB_BRC_REFUSED && !strcmp(cd.reason, "invalid_args"));
    CHECK(node("Open") < 0);
    CHECK(!strcmp(bb_router_id(bb_router_current(&g_st.router)->index), "AGENT-01"));
    frames(20);
    CHECK(card("a0000007-0000-4000-8000-000000000000", &cd) && cd.reported);

    /* ---- PH04-AB-INT02 (IP-4), product path: a newly available route without parameters (PLAN-01 Content Board)
     * awaits confirmation, Open -> the REAL router reaches PLAN-01 exactly once, succeeded and reported */
    deliver("a0000008-0000-4000-8000-000000000000", ACC, "PLAN-01", FUTURE, "Open the content board");
    frames(10);
    CHECK(card("a0000008-0000-4000-8000-000000000000", &cd) && cd.ui == BB_BRC_AWAITING);
    CHECK(tk_click(g_sh, "Open"));
    frames(20);
    CHECK(!strcmp(bb_router_id(bb_router_current(&g_st.router)->index), "PLAN-01"));
    CHECK(card("a0000008-0000-4000-8000-000000000000", &cd) && cd.ui == BB_BRC_SUCCEEDED);
    {
        bbf_error ee;
        bb_router_navigate_id(&g_st.router, "AGENT-01", NULL, 0, &ee);
    }
    frames(20);
    CHECK(card("a0000008-0000-4000-8000-000000000000", &cd) && cd.reported);

    printf("test_ui_local_action: %d screenshots; fixture acks %d outcomes %d reads %d\n", shots, fx_get_la_stats(g_s)->acks,
           fx_get_la_stats(g_s)->outcomes, fx_get_la_stats(g_s)->reads);
    CHECK(shots >= 15);
    bb_agent_host_publish(NULL);
    bb_shell_destroy(g_sh);
    bb_services_bind(NULL);
    bb_services_set_ws(NULL, NULL);
    bbf_store_close(g_store);
    fx_free(g_s);
    return CHECK_DONE("test_ui_local_action");
}
