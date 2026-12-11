/* blueberry-agent-preview.exe — owner-review preview of the native Agent UI (owner: L-AGENT-UI). TEST ARTIFACT,
 * NOT THE PRODUCT: the real Blueberry Win32 shell with the LABELLED fixture backend (synthetic MockProvider data, no
 * network, nothing sent anywhere; every Agent surface shows a "Test fixture" badge). blueberry.exe itself never links
 * the fixture and shows "Agent service not connected" until the Phase 03 composition binds bbf_api (IR-L-01).
 *
 *   blueberry-agent-preview.exe                 interactive window (the fixture streams answers on its own)
 *   BB_UI_SELFTEST=1 blueberry-agent-preview.exe   hidden window: captures every Agent state below in EN/FA x Dark/Light
 *                                              and the 1280 x 720 minimum, with in-process UIA walks (CI evidence)
 */
#include "bb_shell_priv.h"
#include "bb_agent_preview.h"
#include "bb_agent_la_harness.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static fx_server *g_s;

/* states: each prepared on the real shell before its capture */
enum { ST_EMPTY, ST_RICH, ST_STREAMING, ST_PROPOSAL, ST_STALE, ST_CONSENT, ST_RATE, ST_UNKNOWN, ST_FAILED, ST_BLOCKS, ST_DOCK, ST_DELETE, ST_STOPPED,
       /* PH04-L02 */
       ST_VERSIONS, ST_LA_WAITING, ST_LA_AWAITING, ST_LA_CANCELLED, ST_LA_UNAVAILABLE, ST_LA_EXPIRED, ST_LA_REFUSED, ST_N };
static const char *const k_tags[ST_N] = { "empty", "rich", "streaming", "OV-04-proposal", "OV-04-stale", "OV-06-consent", "OV-07-rate-limited",
                                           "OV-07-run-unknown", "failed-partial", "unknown-blocks", "OV-01-dock", "OV-09-delete", "stopped",
                                           "versions", "local-action-waiting", "local-action-awaiting", "local-action-cancelled",
                                           "local-action-unavailable", "local-action-expired", "local-action-refused" };

/* PH04-AB-INT02 (IP-1): the shared W01 self-test form; label "<route>_<state>" keeps the file names of the earlier
 * evidence (AGENT-01_empty_en-dark_1600x1000.png, HOME-01_OV-01-dock_...) */
static bb_selftest_shot g_shots[128];
static char g_labels[128][48];
static int g_kind[128];
static int g_n;

static void add(int kind, int light, int fa, int w, int h, int uia) {
    bb_selftest_shot *s;
    if (g_n >= (int)(sizeof g_shots / sizeof g_shots[0])) return;
    s = &g_shots[g_n];
    s->route = kind == ST_DOCK ? "HOME-01" : "AGENT-01";
    s->light = light; s->fa = fa; s->w = w; s->h = h; s->collapsed = 0; s->jobs = 0; s->uia = uia;
    snprintf(g_labels[g_n], sizeof g_labels[g_n], "%s_%s", s->route, k_tags[kind]);
    s->label = g_labels[g_n];
    g_kind[g_n++] = kind;
}

static int g_bad;   /* a state that did not reach what its screenshot claims: the selftest exits non-zero */

static void state_check(int ok, int index, const char *what) {
    if (ok) return;
    g_bad++;
    fprintf(stderr, "agent preview state %s #%d: FAIL %s\n", k_tags[g_kind[index]], index, what);
}

/* One monotonic clock for every tick the harness makes, kept at or ahead of the shell's own frame clock (cui_time):
 * a Retry-After set here is still pending (and its countdown readable) when the screenshot frame is drawn. */
static double g_clock;
static double clk(void) { g_clock += 1.0; return g_clock; }

static void drain(bb_shell *sh, int n) { int i; for (i = 0; i < n; i++) bb_agent_tick(bb_shell_agent_model(sh), clk()); }

static void run_to_end(bb_shell *sh) {
    int i;
    bb_agent *m = bb_shell_agent_model(sh);
    int seen = 0;   /* the run of THIS send must have started: a previous run's TERMINAL phase is not the end */
    for (i = 0; i < 400; i++) {
        fx_advance(g_s, 1);
        bb_agent_tick(m, clk());
        if (bb_agent_busy(m)) seen = 1;
        if (seen && i >= 3 && !bb_agent_busy(m) && bb_agent_stream_phase(m) == BB_AGS_TERMINAL) break;
    }
    drain(sh, 6);
}

static int g_cur;   /* index of the state being prepared */

static void send(bb_shell *sh, fx_script sc, const char *text) {
    bb_agent *m = bb_shell_agent_model(sh);
    int rc;
    fx_set_script(g_s, sc);
    rc = bb_agent_send(m, text, NULL);
    state_check(rc == BBF_OK, g_cur, "send not submitted");
    drain(sh, 6);
}

/* every state starts from an empty composer: attachments of an earlier state (OV-06) must not block its send */
static void reset_composer(bb_shell *sh) {
    bb_agent *m = bb_shell_agent_model(sh);
    while (bb_agent_attach_count(m) > 0) bb_agent_attach_remove(m, 0);
    bb_agent_draft(m)[0] = 0;
    if (bb_agent_retry_at(m) > 0) { g_clock = bb_agent_retry_at(m) + 1.0; bb_agent_tick(m, clk()); }   /* an earlier OV-07 Retry-After has elapsed */
}

static void close_dialogs(bb_shell *sh) { bb_agent_proposal_close(bb_shell_agent_model(sh)); }

/* L-O8 (PH04-L02): every captured state (and each of its locale / theme variants) starts on its OWN fixture server
 * with the seeded history only, and in a new conversation: no turn, conversation, proposal, Retry-After or rail row of
 * an earlier state can appear in a later capture. Harness only: the product code paths are unchanged. */
static la_harness g_la;
static int g_la_ready;   /* 1: the real workspace store for the local-action states exists */
static int g_la_n;       /* action ids: one per local-action capture */

static void fresh_fixture(bb_shell *sh, int host_bound) {
    fx_server *old = g_s;
    bb_agent *m = bb_shell_agent_model(sh);
    int i;
    static int servers;
    g_s = fx_new();
    fx_set_id_base(g_s, ++servers * 4096);   /* ids never repeat across states (no device-local version carry-over) */
    fx_seed(g_s);
    fx_set_auto(g_s, 0, 1);
    if (!host_bound) {
        agent_preview_bind(sh, g_s);
    } else {   /* the local-action states: the product binding path (published host), re-bound through a sign-out tick */
        bb_shell_agent_set_transport(sh, NULL);
        g_la_signed_out = 1;
        la_bind(&g_la, g_s, 0);
        for (i = 0; i < 3; i++) bb_shell_agent_tick(sh);
        g_la_signed_out = 0;
        for (i = 0; i < 6; i++) bb_shell_agent_tick(sh);
    }
    if (old) fx_free(old);
    drain(sh, 4);
    bb_agent_new_chat(m);
    drain(sh, 4);
    (void)m;
}

/* one local-action conversation; the card's state is what the shell's own controller and ledger make of it */
static void la_state(bb_shell *sh, int index, const char *account, const char *route, const char *expires, int open_ws, int decline) {
    bb_agent *m = bb_shell_agent_model(sh);
    char js[4096], id[48];
    int i;
    bb_brc_card cd;
    bbf_error e;
    snprintf(id, sizeof id, "b%07d-0000-4000-8000-000000000000", (++g_la_n) % 10000000);
    fresh_fixture(sh, 1);
    la_open_workspace(&g_la, open_ws && g_la_ready);
    for (i = 0; i < 4; i++) bb_shell_agent_tick(sh);
    state_check(bb_agent_avail(m) == BB_AGA_READY, index, "host-bound model not ready");
    state_check(la_request(sh, js, sizeof js, id, account, route, expires), index, "request not built");
    if (!strcmp(route, "AUTO-01")) fx_set_local_action(g_s, js, LA_PLAN_EN, LA_PLAN_FA);
    else fx_set_local_action(g_s, js, LA_NAME_EN, LA_NAME_FA);
    fx_set_script(g_s, FX_SCRIPT_LOCAL_ACTION);
    state_check(bb_agent_send(m, "Open the overview for me", NULL) == BBF_OK, index, "send not submitted");
    for (i = 0; i < 200; i++) {
        fx_advance(g_s, 1);
        bb_shell_agent_tick(sh);
        if (i > 6 && !bb_agent_busy(m) && bb_agent_stream_phase(m) == BB_AGS_TERMINAL) break;
    }
    for (i = 0; i < 10; i++) bb_shell_agent_tick(sh);
    if (decline) { bb_brc_cancel(bb_shell_agent_bridge(sh), m, id, &e); for (i = 0; i < 10; i++) bb_shell_agent_tick(sh); }
    memset(&cd, 0, sizeof cd);
    bb_brc_card_get(bb_shell_agent_bridge(sh), id, &cd);
    {
        int kind = g_kind[index];
        bb_brc_ui want = kind == ST_LA_WAITING ? BB_BRC_WAITING : kind == ST_LA_AWAITING ? BB_BRC_AWAITING : kind == ST_LA_CANCELLED ? BB_BRC_CANCELLED
                       : kind == ST_LA_UNAVAILABLE ? BB_BRC_UNAVAILABLE : kind == ST_LA_EXPIRED ? BB_BRC_EXPIRED : BB_BRC_REFUSED;
        state_check(cd.ui == want, index, "card not in the captured state");
    }
}

static void prepare(bb_shell *sh, int index, void *user) {
    bb_agent *m = bb_shell_agent_model(sh);
    int kind = g_kind[index];
    char tmp[700];
    (void)user;
    g_cur = index;
    if (g_clock < cui_time(sh->ui)) g_clock = cui_time(sh->ui);
    close_dialogs(sh);
    reset_composer(sh);
    bb_shell_agent_test_dialog(sh, 0);
    sh->dock_open = false;
    if (kind < ST_LA_WAITING) fresh_fixture(sh, 0);   /* L-O8: isolated per state and variant */
    fx_set_auto(g_s, 0, 1);
    switch (kind) {
        case ST_EMPTY: bb_agent_new_chat(m); drain(sh, 4); break;
        case ST_VERSIONS: {   /* QA-L-01 / QA-L-02: two versions known on this device, the original shown */
            fx_set_script(g_s, FX_SCRIPT_SHORT);
            send(sh, FX_SCRIPT_SHORT, "Three caption ideas for the winter menu");
            run_to_end(sh);
            state_check(bb_agent_msg_count(m) > 0 && bb_agent_edit(m, bb_agent_msg(m, 0)->id, "Three caption ideas, shorter") == BBF_OK, index, "edit not submitted");
            run_to_end(sh);
            state_check(bb_agent_version_branch(m, 0) && bb_agent_switch_branch(m, bb_agent_version_branch(m, 0)) == BBF_OK, index, "version switch refused");
            drain(sh, 8);
            { int shown = 0; state_check(bb_agent_versions(m, 0, &shown) == 2 && shown == 0, index, "not on version 1 / 2"); }
            break;
        }
        case ST_LA_WAITING: la_state(sh, index, LA_ACC, "HOME-01", LA_FUTURE, 0, 0); break;
        case ST_LA_AWAITING: la_state(sh, index, LA_ACC, "HOME-01", LA_FUTURE, 1, 0); break;
        case ST_LA_CANCELLED: la_state(sh, index, LA_ACC, "HOME-01", LA_FUTURE, 1, 1); break;
        case ST_LA_UNAVAILABLE: la_state(sh, index, LA_ACC, "AUTO-01", LA_FUTURE, 1, 0); break;   /* PH04-AB-INT02 IP-3; AUTO-01 since PH08-ANL-I01 */
        case ST_LA_EXPIRED: la_state(sh, index, LA_ACC, "HOME-01", LA_PAST, 1, 0); break;
        case ST_LA_REFUSED: la_state(sh, index, LA_ACC2, "HOME-01", LA_FUTURE, 1, 0); break;
        case ST_RICH: case ST_PROPOSAL: case ST_DOCK: case ST_DELETE:
            bb_agent_new_chat(m);
            drain(sh, 2);
            send(sh, FX_SCRIPT_RICH, "\xD8\xA8\xD8\xB1\xD9\x86\xD8\xA7\xD9\x85\xD9\x87\xD9\x94 \xD9\x87\xD9\x81\xD8\xAA\xD9\x87\xD9\x94 \xD8\xA2\xDB\x8C\xD9\x86\xD8\xAF\xD9\x87 (next week plan)");
            run_to_end(sh);
            if (kind == ST_PROPOSAL) {
                const bb_ag_message *msg = bb_agent_msg(m, bb_agent_msg_count(m) - 1);
                int j;
                for (j = 0; msg && j < msg->nblocks; j++)
                    if (msg->blocks[j].kind == BB_AGK_PROPOSAL_REF) { bb_agent_proposal_open(m, msg->blocks[j].proposal_id, msg->blocks[j].digest); break; }
                drain(sh, 4);
                state_check(bb_agent_proposal(m) != NULL && bb_agent_proposal(m)->state == BB_AGP_PENDING && bb_agent_proposal(m)->digest_ok, index, "proposal not loaded / not pending");
                bb_shell_agent_test_dialog(sh, 1);
            }
            if (kind == ST_DOCK) sh->dock_open = true;
            if (kind == ST_DELETE) bb_shell_agent_test_dialog(sh, 3);
            break;
        case ST_STREAMING:
            bb_agent_new_chat(m);
            drain(sh, 2);
            send(sh, FX_SCRIPT_RICH, "Draft three captions for the winter menu");
            { int i; for (i = 0; i < 8; i++) { fx_advance(g_s, 1); bb_agent_tick(m, clk()); } }
            break;
        case ST_STALE: {
            const bb_ag_message *msg;
            int j;
            bb_agent_new_chat(m);
            drain(sh, 2);
            send(sh, FX_SCRIPT_RICH, "Rebalance pillars");
            run_to_end(sh);
            msg = bb_agent_msg(m, bb_agent_msg_count(m) - 1);
            for (j = 0; msg && j < msg->nblocks; j++)
                if (msg->blocks[j].kind == BB_AGK_PROPOSAL_REF) { bb_agent_proposal_open(m, msg->blocks[j].proposal_id, msg->blocks[j].digest); break; }
            drain(sh, 4);
            fx_proposal_force(g_s, "stale");
            state_check(bb_agent_proposal_decide(m, 1) == BBF_OK, index, "decision not submitted");
            drain(sh, 6);
            state_check(bb_agent_proposal(m) != NULL && bb_agent_proposal(m)->state == BB_AGP_STALE, index, "proposal not shown stale after 409");
            bb_shell_agent_test_dialog(sh, 1);
            break;
        }
        case ST_CONSENT: {
            FILE *f;
            bbf_error e;
            const char *t = getenv("TEMP");
            snprintf(tmp, sizeof tmp, "%s/bb-agent-preview-moodboard.png", t ? t : ".");
            f = fopen(tmp, "wb"); if (f) { fputs("\x89PNG synthetic moodboard", f); fclose(f); }
            bb_agent_attach_add(m, tmp, &e);
            snprintf(tmp, sizeof tmp, "%s/bb-agent-preview-brief.pdf", t ? t : ".");
            f = fopen(tmp, "wb"); if (f) { fputs("%PDF-1.7 synthetic brief", f); fclose(f); }
            bb_agent_attach_add(m, tmp, &e);
            state_check(bb_agent_attach_count(m) == 2, index, "consent lists exactly the two attachments");
            bb_shell_agent_test_dialog(sh, 2);
            break;
        }
        case ST_RATE:
            /* L-O8: its own conversation, so a first answered exchange precedes the refused send (the transcript no longer
             * borrows an earlier state's turns) */
            send(sh, FX_SCRIPT_SHORT, "Three caption ideas for the winter menu");
            run_to_end(sh);
            fx_fail_next_send(g_s, "rate_limited", 429, 42);
            {   /* on the shell's own clock, so the captured countdown reads the real Retry-After (42 s) */
                double t = cui_time(sh->ui);
                int k;
                fx_set_script(g_s, FX_SCRIPT_SHORT);
                bb_agent_tick(m, t);
                state_check(bb_agent_send(m, "One more idea, please", NULL) == BBF_OK, index, "send not submitted");
                for (k = 0; k < 6; k++) bb_agent_tick(m, t);
            }
            state_check(bb_agent_retry_at(m) > 0 && bb_agent_notice(m, NULL) == BB_AGN_RATE_LIMITED, index, "rate_limited notice / Retry-After not shown");
            snprintf(bb_agent_draft(m), BB_AG_TEXT_MAX + 1, "%s", "One more idea, please");   /* QA-L-04: the kept draft, Send disabled */
            break;
        case ST_UNKNOWN: send(sh, FX_SCRIPT_UNKNOWN, "Publish the reel now"); run_to_end(sh);
            state_check(bb_agent_run(m)->state == BB_AGRUN_UNKNOWN, index, "run did not end unknown");
            state_check(!bb_agent_retry_allowed(m), index, "unknown run offers Retry");
            break;
        case ST_FAILED: send(sh, FX_SCRIPT_FAIL_PARTIAL, "Plan the whole quarter"); run_to_end(sh);
            state_check(bb_agent_run(m)->state == BB_AGRUN_FAILED && bb_agent_run(m)->partial, index, "run did not end failed/partial");
            break;
        case ST_BLOCKS: send(sh, FX_SCRIPT_UNKNOWN_BLOCKS, "Show the chart"); run_to_end(sh); break;
        case ST_STOPPED:
            send(sh, FX_SCRIPT_SLOW, "\xD9\x85\xD8\xAA\xD9\x86 \xD8\xB7\xD9\x88\xD9\x84\xD8\xA7\xD9\x86\xDB\x8C");
            { int i; for (i = 0; i < 6; i++) { fx_advance(g_s, 1); bb_agent_tick(m, clk()); } }
            bb_agent_cancel(m);
            run_to_end(sh);
            state_check(bb_agent_run(m)->state == BB_AGRUN_CANCELLED, index, "run did not end cancelled");
            break;
        default: break;
    }
    state_check(kind == ST_CONSENT || kind == ST_EMPTY || bb_agent_msg_count(m) > 0, index, "no transcript");
}

int main(void) {
    bb_ui_state st;
    bbf_error e;
    bb_shell *sh;
    int rc, kind;
    bb_ui_state_init(&st, NULL, bb_shell_default_locale());
    sh = bb_shell_create(&st, &e);
    if (!sh) { fprintf(stderr, "blueberry-agent-preview: %s\n", e.message); return 3; }
    g_s = fx_new();
    fx_seed(g_s);
    fx_set_auto(g_s, 1, 3);   /* interactive: answers stream on their own */
    agent_preview_bind(sh, g_s);
    {   /* go straight to the Agent */
        bbf_error ee;
        bb_router_navigate_id(&st.router, "AGENT-01", NULL, 0, &ee);
    }
    if (getenv("BB_UI_SELFTEST") && !strcmp(getenv("BB_UI_SELFTEST"), "1")) {
        static const int dock_sizes[4][2] = { { 1280, 720 }, { 1366, 768 }, { 1440, 900 }, { 1600, 1000 } };
        int k, fa, light;
        char root[700];
        const char *t = getenv("TEMP");
        snprintf(root, sizeof root, "%s/bb-agent-preview-ledger-%lld", t ? t : ".", (long long)bbf_unix_ms());
        bbf_mkdirs(root);
        g_la_ready = la_store_open(&g_la, root) == BBF_OK;   /* a real workspace store holds the bridge ledger */
        for (kind = 0; kind < ST_LA_WAITING; kind++) {
            if (kind == ST_DOCK) continue;   /* the full QA-L-05 matrix below */
            add(kind, 0, 0, 1600, 1000, kind == ST_RICH || kind == ST_PROPOSAL || kind == ST_CONSENT || kind == ST_VERSIONS || kind == ST_RATE);
            add(kind, 1, 1, 1600, 1000, kind == ST_RICH);
        }
        add(ST_RICH, 1, 0, 1600, 1000, 0);
        add(ST_RICH, 0, 1, 1600, 1000, 1);
        add(ST_RICH, 0, 0, 1280, 720, 0);
        add(ST_RICH, 1, 1, 1280, 720, 0);
        add(ST_PROPOSAL, 1, 0, 1280, 720, 0);
        /* QA-L-05: the dock at 1280x720, 1366x768, 1440x900, 1600x1000 in EN/FA x light/dark (UIA at the two overlay sizes) */
        for (k = 0; k < 4; k++)
            for (fa = 0; fa < 2; fa++)
                for (light = 0; light < 2; light++) add(ST_DOCK, light, fa, dock_sizes[k][0], dock_sizes[k][1], k < 2 && !light);
        /* F-M1-07: local-action card states through the shell's real controller + ledger (EN dark with a UIA walk, FA light) */
        if (g_la_ready)
            for (kind = ST_LA_WAITING; kind < ST_N; kind++) { add(kind, 0, 0, 1600, 1000, 1); add(kind, 1, 1, 1600, 1000, 0); }
        else fprintf(stderr, "agent preview: no workspace store, local-action states NOT captured\n");
        bb_shell_selftest_shots(g_shots, g_n);
        bb_shell_selftest_set_prepare(prepare, NULL);
        printf("agent preview selftest: %d states (labelled fixture, synthetic data)\n", g_n);
    }
    rc = bb_shell_run(sh, &e);
    if (rc != BBF_OK) fprintf(stderr, "blueberry-agent-preview: %s\n", e.message);
    bb_shell_agent_set_transport(sh, NULL);
    bb_shell_destroy(sh);
    la_unbind(&g_la);
    if (g_la.store) bbf_store_close(g_la.store);
    fx_free(g_s);
    if (g_bad) fprintf(stderr, "agent preview selftest: %d state(s) invalid\n", g_bad);
    return rc == BBF_OK && !g_bad ? 0 : 1;
}
