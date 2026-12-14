/* PH05-DS-INT02 lifetime regression for two Agent ownership defects found by LeakSanitizer on the combined candidate.
 * Owner of the code under test: L-AGENT-UI. This file only adds a check; no contract or behaviour changes.
 *
 * L1 (test fixture, bb_agent_fixture.c): ev_run_status built the run.status / run.started / run.completed event from
 *     run_json(r), which returns an owned heap string, and passed it straight into dupf() without freeing it. Every
 *     run-state event leaked one copy. Part 1 drives complete runs through the fixture and frees everything.
 * L2 (product, bb_shell_agent.c): save_dialog_open() deep-copies the file_ref block into the view's save_block
 *     (bb_ag_block_copy allocates its text / fallback / la_request). The copy was released only when another save
 *     dialog opened, never when the Agent view was destroyed. Part 2 opens the save dialog and destroys the shell.
 *
 * With either defect present, the process ends with live allocations from run_json() or bb_ag_block_copy(), and an
 * ASan+LSan build (detect_leaks=1, as phase03-cr002-linux and phase05-director-studio run it) fails this test. Without
 * LeakSanitizer the checks below still verify the behaviour around the teardown. */
#include "bb_ui_testkit.h"
#include "bbf_check.h"
#include "bb_agent_preview.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static double T = 0;
static void pump(bb_agent *a, int n) { int i; for (i = 0; i < n; i++) { T += 0.05; bb_agent_tick(a, T); } }

/* Part 1 (L1): several complete runs through the fixture: run.started, run.status and the terminal status events are
 * each built through ev_run_status. Then the client and the fixture are freed in the documented order. */
static void part1_fixture_run_status_events(void) {
    fx_server *s = fx_new();
    bb_agent *a = bb_agent_new();
    bb_agent_transport t = fx_transport(s);
    int k, i;
    fx_seed(s);
    bb_agent_set_transport(a, &t);
    bb_agent_set_scope(a, FX_WS, FX_BRAND);
    pump(a, 4);
    CHECK(bb_agent_conv_count(a) >= 1);
    if (bb_agent_conv_count(a) < 1) { bb_agent_free(a); fx_free(s); return; }
    bb_agent_select(a, bb_agent_conv(a, 0)->id);
    pump(a, 4);
    for (k = 0; k < 3; k++) {
        fx_set_script(s, k == 1 ? FX_SCRIPT_FAIL_PARTIAL : FX_SCRIPT_SHORT);
        CHECK(bb_agent_send(a, k == 1 ? "fail" : "short", NULL) == BBF_OK);
        for (i = 0; i < 400; i++) {
            fx_advance(s, 1);
            pump(a, 2);
            if (bb_agent_stream_phase(a) == BB_AGS_TERMINAL && !bb_agent_busy(a)) break;
            if (bb_agent_stream_phase(a) == BB_AGS_WAIT || bb_agent_stream_phase(a) == BB_AGS_DEGRADED) T += 70;
        }
        pump(a, 4);
        CHECK(bb_agent_stream_phase(a) == BB_AGS_TERMINAL);
        CHECK(bb_agent_run(a)->state == (k == 1 ? BB_AGRUN_FAILED : BB_AGRUN_COMPLETED));
    }
    bb_agent_set_transport(a, NULL);
    bb_agent_free(a);
    fx_free(s);   /* frees every event string the fixture keeps; a leaked run_json() copy stays reachable from nowhere */
}

/* Part 2 (L2): open the verified-save dialog on a file_ref (save_block now owns a deep copy), then destroy the shell
 * with the dialog still open, and once more after closing it. Both teardown orders must release the copy. */
static int part2_open_save_dialog_then_destroy(int close_first) {
    bb_ui_state st;
    bbf_error e;
    bb_shell *sh;
    fx_server *s;
    bb_agent *m;
    char dl[600];
    int i, opened = 0;
    bb_ui_state_init(&st, NULL, BBF_LOCALE_EN);
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return 0;
    cui_a11y_enable(tk_ui(sh), true);
    tk_frames(sh, 3);
    bb_router_navigate_id(&st.router, "AGENT-01", NULL, 0, &e);
    tk_frames(sh, 4);
    m = bb_shell_agent_model(sh);
    s = fx_new();
    fx_seed(s);
    agent_preview_bind(sh, s);
    tk_frames(sh, 6);
    CHECK(bb_agent_avail(m) == BB_AGA_READY);
    snprintf(dl, sizeof dl, "%s/test-work/agent-lifetime-downloads", BB_BIN_DIR);
    bbf_mkdirs(dl);
    bb_shell_agent_set_download_dir(sh, dl);
    /* a rich answer carries a file_ref block (its "Save a verified copy" action) */
    fx_set_script(s, FX_SCRIPT_RICH);
    CHECK(bb_agent_send(m, "lifetime", NULL) == BBF_OK);
    for (i = 0; i < 300 && (bb_agent_busy(m) || bb_agent_stream_phase(m) != BB_AGS_TERMINAL); i++) { fx_advance(s, 1); tk_frames(sh, 2); }
    tk_frames(sh, 6);
    CHECK(bb_agent_run(m)->state == BB_AGRUN_COMPLETED);
    {
        const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
        int best = -1;
        for (i = 0; t && i < t->count; i++)
            if (t->nodes[i].name && !strcmp(t->nodes[i].name, "Save a verified copy") && t->nodes[i].rect.w > 0 && t->nodes[i].rect.h > 0) best = i;
        CHECK(best >= 0);
        if (best >= 0) {
            tk_click_at(sh, t->nodes[best].rect.x + t->nodes[best].rect.w / 2, t->nodes[best].rect.y + t->nodes[best].rect.h / 2);
            tk_frames(sh, 4);
            opened = tk_find(sh, "Download and verify", NULL) >= 0;   /* the dialog is open: save_block holds the copy */
            CHECK(opened);
        }
    }
    if (close_first && opened) {
        CHECK(tk_click(sh, "Close"));
        tk_frames(sh, 6);
    }
    bb_shell_agent_set_transport(sh, NULL);
    bb_services_set_ws(NULL, NULL);
    bb_shell_destroy(sh);   /* the Agent view is destroyed here; its save_block copy must go with it */
    fx_free(s);
    return opened;
}

int main(void) {
    part1_fixture_run_status_events();
    CHECK(part2_open_save_dialog_then_destroy(0) == 1);
    CHECK(part2_open_save_dialog_then_destroy(1) == 1);
    return CHECK_DONE("test_agent_lifetime");
}
