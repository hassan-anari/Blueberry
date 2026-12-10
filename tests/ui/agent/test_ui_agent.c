/* L-AGENT-UI: native Agent surfaces on the headless CUI shell (software renderer). Owner: L-AGENT-UI.
 * Real CUI input (pointer, keys, text) into the same frame function the Win32 window uses, against the labelled
 * fixture backend (synthetic MockProvider data). Checks behaviour and writes visual evidence for AGENT-01 / OV-01 /
 * OV-04 / OV-06 / OV-07 / OV-09 in EN/FA x Dark/Light x 1600x1000 / 1280x720 (the minimum window size). A headless
 * pass is NOT a Windows GUI, IME, Narrator or per-monitor DPI result. */
#include "bb_ui_testkit.h"
#include "bbf_check.h"
#include "bb_agent_preview.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_crypto.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *ev(void) { return BB_UI_EVIDENCE; }
static int shots = 0;

static void snap(bb_shell *sh, const char *name) {
    char path[600];
    tk_frames(sh, 30);   /* transitions settle */
    snprintf(path, sizeof path, "%s/agent/%s.png", ev(), name);
    if (bb_shell_write_png(sh, path) == BBF_OK) shots++;
    else fprintf(stderr, "could not write %s\n", path);
}

static void set_look(bb_shell *sh, bb_ui_state *st, int fa, int light, int w, int h) {
    bb_theme_cancel(&st->theme);
    bb_theme_set_mode(&st->theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(st, NULL);
    bb_ui_state_set_locale(st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
    bb_shell_resize(sh, w, h, 1.0f);
    tk_frames(sh, 30);   /* PH04-L02: a resize keeps the latest output in view (QA-L-03); CUI animates that scroll */
}

static void go(bb_shell *sh, bb_ui_state *st, const char *id) {
    bbf_error e;
    bb_router_navigate_id(&st->router, id, NULL, 0, &e);
    tk_frames(sh, 4);
}

static void run_fixture(bb_shell *sh, fx_server *s, int steps) {
    int i;
    for (i = 0; i < steps; i++) { fx_advance(s, 1); tk_frames(sh, 2); }
}

static void finish(bb_shell *sh, fx_server *s) {
    int i;
    bb_agent *m = bb_shell_agent_model(sh);
    for (i = 0; i < 300 && (bb_agent_busy(m) || bb_agent_stream_phase(m) != BB_AGS_TERMINAL); i++) { fx_advance(s, 1); tk_frames(sh, 2); }
    tk_frames(sh, 6);
}

static int g_md_exempt = 0, g_md_seen = 0;
/* every focusable control of the agent page carries a name */
static int unnamed_focusables(bb_shell *sh) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i, n = 0;
    for (i = 0; t && i < t->count; i++)
        if ((t->nodes[i].state & CUI_A11Y_FOCUSABLE) && t->nodes[i].rect.w > 0 && (!t->nodes[i].name || !t->nodes[i].name[0])) {
            /* known residual (CUI pin, TEST_EVIDENCE R-L-02): controls INSIDE rendered Markdown (task box, inline link,
             * code-block copy) carry no accessible name; they sit in the transcript column above the composer */
            if (0 && g_md_exempt && t->nodes[i].rect.x > 560 && t->nodes[i].rect.x < 1260 && t->nodes[i].rect.y > 60 && t->nodes[i].rect.y < 845) { g_md_seen++; continue; }
            n++;
            fprintf(stderr, "unnamed focusable control: role %d at %.0f,%.0f\n", t->nodes[i].role, t->nodes[i].rect.x, t->nodes[i].rect.y);
        }
    return n;
}

static int find_text(bb_shell *sh, const char *needle) {   /* any a11y node whose name contains needle */
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++) if (t->nodes[i].name && strstr(t->nodes[i].name, needle) && t->nodes[i].rect.w > 0) return 1;
    return 0;
}

/* the lowest visible text area (the composer's) */
/* R03: focuses the main composer's text field through UIA (as a screen reader or a click would) */
static int focus_composer(bb_shell *sh) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i, best = -1;
    for (i = 0; t && i < t->count; i++)
        if ((t->nodes[i].role == CUI_A11Y_TEXTAREA || t->nodes[i].role == CUI_A11Y_EDIT) && (t->nodes[i].state & CUI_A11Y_FOCUSABLE) && t->nodes[i].rect.w > 200 &&
            (best < 0 || t->nodes[i].rect.y > t->nodes[best].rect.y))
            best = i;
    if (best < 0) return 0;
    cui_a11y_request(tk_ui(sh), t->nodes[best].id, CUI_A11Y_ACT_FOCUS);
    tk_frames(sh, 4);
    return cui_text_field_focused(tk_ui(sh), NULL, NULL, NULL, NULL, NULL) ? 1 : 0;
}
static int composer_rect(bb_shell *sh, cui_rect *out) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i, best = -1;
    for (i = 0; t && i < t->count; i++)
        if ((t->nodes[i].role == CUI_A11Y_TEXTAREA || t->nodes[i].role == CUI_A11Y_EDIT) && (t->nodes[i].state & CUI_A11Y_FOCUSABLE) && t->nodes[i].rect.w > 200 &&
            (best < 0 || t->nodes[i].rect.y > t->nodes[best].rect.y))
            best = i;
    if (best < 0) return 0;
    *out = t->nodes[best].rect;
    return 1;
}

static void dump_tree(bb_shell *sh) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    if (!getenv("AGDEBUG")) return;
    for (i = 0; t && i < t->count; i++)
        fprintf(stderr, "node %d role %d state %x [%.0f,%.0f %.0fx%.0f] '%s'\n", i, t->nodes[i].role, t->nodes[i].state, t->nodes[i].rect.x, t->nodes[i].rect.y,
                t->nodes[i].rect.w, t->nodes[i].rect.h, t->nodes[i].name ? t->nodes[i].name : "");
}

/* the LAST visible control with this name (the newest message's action) */
static int click_last(bb_shell *sh, const char *name) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i, best = -1;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].name && !strcmp(t->nodes[i].name, name) && t->nodes[i].rect.w > 0 && t->nodes[i].rect.h > 0) best = i;
    if (best < 0) { fprintf(stderr, "control not found: %s\n", name); return 0; }
    tk_click_at(sh, t->nodes[best].rect.x + t->nodes[best].rect.w / 2, t->nodes[best].rect.y + t->nodes[best].rect.h / 2);
    return 1;
}

static void send_text(bb_shell *sh, const char *text) {
    bb_agent *m = bb_shell_agent_model(sh);
    char *d = bb_agent_draft(m);
    cui_rect r;
    snprintf(d, BB_AG_TEXT_MAX + 1, "%s", text);
    tk_frames(sh, 2);
    /* focus the composer like a user (click), then Enter: CUI's composer sends on Enter (Shift+Enter = newline) */
    if (composer_rect(sh, &r)) tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
    dump_tree(sh);
    tk_key(sh, CUI_KEY_ENTER, 0);
    tk_frames(sh, 3);
    if (getenv("AGDEBUG")) exit(0);
}

int main(void) {
    bb_ui_state st;
    bbf_error e;
    bb_shell *sh;
    fx_server *s;
    bb_agent *m;
    char dir[600];
    int fa, light;

    snprintf(dir, sizeof dir, "%s/agent", ev());
    bbf_mkdirs(dir);
    bb_ui_state_init(&st, NULL, BBF_LOCALE_EN);
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_agent");
    cui_a11y_enable(tk_ui(sh), true);   /* the accessibility tree the walks and lookups read */
    tk_frames(sh, 3);

    /* ---- 1. product state: no transport bound (IR-L-01 pending): honest "not connected", nothing sent */
    go(sh, &st, "AGENT-01");
    m = bb_shell_agent_model(sh);
    CHECK(bb_agent_avail(m) == BB_AGA_NOT_CONNECTED || bb_agent_avail(m) == BB_AGA_NO_SCOPE);
    CHECK(find_text(sh, "not connected") || find_text(sh, "Open an online workspace"));
    CHECK(unnamed_focusables(sh) == 0);
    for (fa = 0; fa < 2; fa++)
        for (light = 0; light < 2; light++) {
            char name[96];
            set_look(sh, &st, fa, light, 1600, 1000);
            snprintf(name, sizeof name, "AGENT-01_product-not-connected_%s-%s_1600x1000", fa ? "fa" : "en", light ? "light" : "dark");
            snap(sh, name);
        }
    set_look(sh, &st, 0, 0, 1600, 1000);

    /* ---- 2. labelled fixture: conversations of the fixture brand only, empty new chat */
    s = fx_new();
    fx_seed(s);
    agent_preview_bind(sh, s);
    tk_frames(sh, 6);
    CHECK(bb_agent_avail(m) == BB_AGA_READY);
    CHECK(bb_agent_conv_count(m) == 3);
    CHECK(find_text(sh, "Test fixture"));
    CHECK(!find_text(sh, "Other brand: never shown"));   /* scope isolation in the rail */
    snap(sh, "AGENT-01_empty_en-dark_1600x1000");

    /* ---- 3. send through the composer (keyboard), stream, stop button while running */
    fx_set_script(s, FX_SCRIPT_RICH);
    send_text(sh, "\xD8\xA8\xD8\xB1\xD9\x86\xD8\xA7\xD9\x85\xD9\x87\xD9\x94 \xD9\x87\xD9\x81\xD8\xAA\xD9\x87\xD9\x94 \xD8\xA2\xDB\x8C\xD9\x86\xD8\xAF\xD9\x87 \xD8\xB1\xD8\xA7 \xD8\xA8\xD8\xB1\xDB\x8C\xD8\xB2 (next week plan)");
    CHECK(fx_get_stats(s)->sends >= 1 || bb_agent_busy(m));
    run_fixture(sh, s, 7);
    CHECK(bb_agent_busy(m));
    CHECK(find_text(sh, "Stop"));
    snap(sh, "AGENT-01_streaming_en-dark_1600x1000");
    finish(sh, s);
    CHECK(bb_agent_run(m)->state == BB_AGRUN_COMPLETED);
    g_md_exempt = 1;
    CHECK(unnamed_focusables(sh) == 0);
    printf("residual unnamed controls inside rendered Markdown: %d\n", g_md_seen);
    g_md_exempt = 0;
    for (fa = 0; fa < 2; fa++)
        for (light = 0; light < 2; light++) {
            char name[96];
            set_look(sh, &st, fa, light, 1600, 1000);
            snprintf(name, sizeof name, "AGENT-01_rich_%s-%s_1600x1000", fa ? "fa" : "en", light ? "light" : "dark");
            snap(sh, name);
            set_look(sh, &st, fa, light, 1280, 720);
            snprintf(name, sizeof name, "AGENT-01_rich_%s-%s_1280x720", fa ? "fa" : "en", light ? "light" : "dark");
            snap(sh, name);
        }
    set_look(sh, &st, 0, 0, 1600, 1000);

    /* ---- 4. OV-04: the proposal opens with its locally verified digest; approve quotes it; applied afterwards */
    CHECK(click_last(sh, "Review change"));
    tk_frames(sh, 6);
    CHECK(bb_agent_proposal(m) && bb_agent_proposal(m)->digest_ok);
    CHECK(unnamed_focusables(sh) == 0);   /* OV-04 open */
    snap(sh, "OV-04_proposal_en-dark_1600x1000");
    set_look(sh, &st, 1, 1, 1600, 1000);
    snap(sh, "OV-04_proposal_fa-light_1600x1000");
    set_look(sh, &st, 0, 0, 1600, 1000);
    CHECK(tk_click(sh, "Approve exact change"));
    tk_frames(sh, 6);
    CHECK(fx_get_stats(s)->decisions == 1 && !strcmp(fx_get_stats(s)->last_decision, "approve"));
    CHECK(bb_agent_proposal(m) && bb_agent_proposal(m)->state == BB_AGP_APPLIED);
    CHECK(bb_agent_proposal(m) && !strcmp(fx_get_stats(s)->last_digest, bb_agent_proposal(m)->digest));
    CHECK(bb_agent_run(m)->state == BB_AGRUN_COMPLETED);   /* approval resumed nothing */
    snap(sh, "OV-04_applied_en-dark_1600x1000");
    tk_key(sh, CUI_KEY_ESCAPE, 0);
    tk_frames(sh, 6);

    /* ---- 5. stale proposal: target changed -> 409 -> shown stale, approve disabled */
    fx_set_script(s, FX_SCRIPT_RICH);
    send_text(sh, "Again with a new proposal");
    finish(sh, s);
    CHECK(click_last(sh, "Review change"));
    tk_frames(sh, 6);
    fx_proposal_force(s, "stale");
    CHECK(tk_click(sh, "Approve exact change"));
    tk_frames(sh, 8);
    CHECK(bb_agent_proposal(m) && bb_agent_proposal(m)->state == BB_AGP_STALE);
    snap(sh, "OV-04_stale_en-dark_1600x1000");
    tk_key(sh, CUI_KEY_ESCAPE, 0);
    tk_frames(sh, 6);

    /* ---- 6. verified download of a file_ref (size + SHA-256 before "saved") */
    {
        char dl[600], path[700], sha[65];
        uint64_t sz;
        snprintf(dl, sizeof dl, "%s/test-work/agent-ui-downloads", BB_BIN_DIR);
        bbf_mkdirs(dl);
        bb_shell_agent_set_download_dir(sh, dl);
        snprintf(path, sizeof path, "%s/plan-week-51.md", dl);
        remove(path);
        CHECK(click_last(sh, "Save a verified copy"));
        tk_frames(sh, 4);
        CHECK(tk_click(sh, "Download and verify"));
        tk_frames(sh, 8);
        CHECK(bb_agent_download_state(m)->state == BB_AGD_DONE);
        CHECK(bbf_sha256_file(path, sha, &sz) == BBF_OK && !strcmp(sha, bb_agent_download_state(m)->expect_sha));
        snap(sh, "SAVE_verified_en-dark_1600x1000");
        CHECK(tk_click(sh, "Close"));
        tk_frames(sh, 6);
        /* tampered bytes: refused, nothing published */
        remove(path);
        fx_set_tamper(s, 2);
        CHECK(click_last(sh, "Save a verified copy"));
        tk_frames(sh, 4);
        CHECK(tk_click(sh, "Download and verify"));
        tk_frames(sh, 8);
        CHECK(bb_agent_download_state(m)->state == BB_AGD_MISMATCH);
        CHECK(bbf_sha256_file(path, sha, &sz) != BBF_OK);
        snap(sh, "SAVE_mismatch_en-dark_1600x1000");
        fx_set_tamper(s, 0);
        tk_click(sh, "Close");
        tk_frames(sh, 6);
    }

    /* ---- 7. OV-06: attachments need explicit consent showing what leaves the device; PDF is reference only */
    {
        char a1[700], a2[700];
        FILE *f;
        bbf_error ee;
        snprintf(a1, sizeof a1, "%s/test-work/agent-ui-downloads/moodboard.png", BB_BIN_DIR);
        snprintf(a2, sizeof a2, "%s/test-work/agent-ui-downloads/brief.pdf", BB_BIN_DIR);
        f = fopen(a1, "wb"); if (f) { fputs("\x89PNG synthetic moodboard", f); fclose(f); }
        f = fopen(a2, "wb"); if (f) { fputs("%PDF-1.7 synthetic brief", f); fclose(f); }
        bb_agent_attach_add(m, a1, &ee);
        bb_agent_attach_add(m, a2, &ee);
        fx_set_script(s, FX_SCRIPT_SHORT);
        {
            int sends = fx_get_stats(s)->sends, uploads = fx_get_stats(s)->uploads;
            send_text(sh, "Use this moodboard");
            tk_frames(sh, 4);
            CHECK(fx_get_stats(s)->sends == sends && fx_get_stats(s)->uploads == uploads);   /* nothing left before consent */
            CHECK(find_text(sh, "These files will leave this device"));
            CHECK(unnamed_focusables(sh) == 0);   /* OV-06 open */
            snap(sh, "OV-06_consent_en-dark_1600x1000");
            set_look(sh, &st, 1, 0, 1600, 1000);
            snap(sh, "OV-06_consent_fa-dark_1600x1000");
            set_look(sh, &st, 0, 0, 1600, 1000);
            CHECK(tk_click(sh, "Send with these files"));
            tk_frames(sh, 10);
            CHECK(fx_get_stats(s)->uploads == uploads + 1);   /* only the PNG; the PDF stayed on the device */
            finish(sh, s);
        }
    }

    /* ---- C-01 (QA03-F01): a refused / uncertain new-chat create never leaves "Sending..." and gives the text back */
    {
        char prev[64];
        static const int L4[4][2] = { { 0, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 } };
        int k;
        snprintf(prev, sizeof prev, "%s", bb_agent_selected_id(m));
        CHECK(bb_agent_new_chat(m) == BBF_OK);
        tk_frames(sh, 4);
        fx_fail_next_create(s, "not_found", 404);
        send_text(sh, "C-01 refused \xD8\xB3\xD9\x84\xD8\xA7\xD9\x85");
        tk_frames(sh, 6);
        CHECK(!bb_agent_busy(m));
        CHECK(!strcmp(bb_agent_draft(m), "C-01 refused \xD8\xB3\xD9\x84\xD8\xA7\xD9\x85"));
        for (k = 0; k < 4; k++) {
            char nm[96];
            set_look(sh, &st, L4[k][0], L4[k][1], 1600, 1000);
            CHECK(!find_text(sh, "Sending...") && !find_text(sh, "\xD8\xAF\xD8\xB1 \xD8\xAD\xD8\xA7\xD9\x84 \xD8\xA7\xD8\xB1\xD8\xB3\xD8\xA7\xD9\x84"));
            snprintf(nm, sizeof nm, "C01_new-chat-create-refused_%s-%s_1600x1000", L4[k][0] ? "fa" : "en", L4[k][1] ? "light" : "dark");
            snap(sh, nm);
        }
        set_look(sh, &st, 0, 0, 1600, 1000);
        bb_agent_draft(m)[0] = 0;
        fx_lose_next_create_reply(s);
        send_text(sh, "C-01 uncertain");
        tk_frames(sh, 6);
        CHECK(!find_text(sh, "Sending..."));
        CHECK(bb_agent_notice(m, NULL) == BB_AGN_UNKNOWN_OUTCOME && !strcmp(bb_agent_draft(m), "C-01 uncertain"));
        snap(sh, "C01_new-chat-create-uncertain_en-dark_1600x1000");
        {   /* sending again replays the uncertain create: the conversation it made is reused, not duplicated */
            int nconv = bb_agent_conv_count(m);
            char made[64];
            fx_set_script(s, FX_SCRIPT_SHORT);
            send_text(sh, "C-01 uncertain");
            finish(sh, s);
            CHECK(bb_agent_selected_id(m)[0] != 0);
            CHECK(bb_agent_conv_count(m) == nconv || bb_agent_conv_count(m) == nconv + 1);
            CHECK(!find_text(sh, "Sending..."));
            snap(sh, "C01_new-chat-after-replayed-create_en-dark_1600x1000");
            snprintf(made, sizeof made, "%s", bb_agent_selected_id(m));
            CHECK(bb_agent_delete(m, made) == BBF_OK);   /* leave the list as the later steps expect */
            tk_frames(sh, 8);
        }
        bb_agent_draft(m)[0] = 0;
        bb_agent_select(m, prev);
        tk_frames(sh, 6);
    }

    /* ---- 8. OV-07 states: rate limited with Retry-After, quota, capability unavailable, unknown, failed partial */
    fx_fail_next_send(s, "rate_limited", 429, 42);
    send_text(sh, "one more");
    tk_frames(sh, 4);
    CHECK(bb_agent_notice(m, NULL) == BB_AGN_RATE_LIMITED && bb_agent_retry_at(m) > 0);
    CHECK(find_text(sh, "Too many requests"));
    snap(sh, "OV-07_rate-limited_en-dark_1600x1000");
    set_look(sh, &st, 1, 1, 1600, 1000);
    snap(sh, "OV-07_rate-limited_fa-light_1600x1000");
    set_look(sh, &st, 0, 0, 1600, 1000);
    bb_agent_tick(m, 1e9);   /* let Retry-After pass */
    tk_frames(sh, 2);
    fx_fail_next_send(s, "quota_exceeded", 429, -1);
    send_text(sh, "quota");
    tk_frames(sh, 4);
    CHECK(bb_agent_notice(m, NULL) == BB_AGN_QUOTA_EXCEEDED);
    snap(sh, "OV-07_quota-exceeded_en-dark_1600x1000");
    fx_set_script(s, FX_SCRIPT_UNKNOWN);
    send_text(sh, "publish it");
    finish(sh, s);
    CHECK(bb_agent_run(m)->state == BB_AGRUN_UNKNOWN);
    CHECK(!find_text(sh, "Retry"));   /* no retry offered for unknown */
    snap(sh, "OV-07_run-unknown_en-dark_1600x1000");
    fx_set_script(s, FX_SCRIPT_FAIL_PARTIAL);
    send_text(sh, "fail please");
    finish(sh, s);
    CHECK(bb_agent_run(m)->state == BB_AGRUN_FAILED);
    CHECK(find_text(sh, "Retry"));
    snap(sh, "AGENT-01_failed-partial_en-dark_1600x1000");
    fx_set_script(s, FX_SCRIPT_UNKNOWN_BLOCKS);
    send_text(sh, "future blocks");
    finish(sh, s);
    CHECK(find_text(sh, "A required part of this answer cannot be shown"));
    CHECK(find_text(sh, "needs a newer Blueberry"));
    snap(sh, "AGENT-01_unknown-blocks_en-dark_1600x1000");

    /* ---- 9. cancellation: Stop -> stopping -> stopped with the partial answer */
    fx_set_script(s, FX_SCRIPT_SLOW);
    send_text(sh, "\xD9\x85\xD8\xAA\xD9\x86 \xD8\xB7\xD9\x88\xD9\x84\xD8\xA7\xD9\x86\xDB\x8C");
    run_fixture(sh, s, 8);
    CHECK(tk_click(sh, "Stop"));
    tk_frames(sh, 4);
    CHECK(bb_agent_run(m)->state == BB_AGRUN_CANCEL_REQUESTED || bb_agent_run(m)->state == BB_AGRUN_CANCELLED);
    snap(sh, "AGENT-01_stopping_en-dark_1600x1000");
    finish(sh, s);
    CHECK(bb_agent_run(m)->state == BB_AGRUN_CANCELLED);
    set_look(sh, &st, 1, 0, 1600, 1000);
    snap(sh, "AGENT-01_stopped_fa-dark_1600x1000");
    set_look(sh, &st, 0, 0, 1600, 1000);

    /* ---- 10. reconnect / replay with a reset mid-stream: the transcript ends identical, a status line shows recovery */
    fx_set_script(s, FX_SCRIPT_RICH);
    fx_set_faults(s, FX_F_RESET | FX_F_DUPLICATE);
    send_text(sh, "with a reset");
    finish(sh, s);
    CHECK(bb_agent_run(m)->state == BB_AGRUN_COMPLETED);
    CHECK(bb_agent_stream_stats(m)->resets >= 1);

    /* ---- 11. OV-01 dock on the Overview shares the conversation and draft; Expand returns to AGENT-01 */
    {
        const char *conv = bb_agent_selected_id(m);
        char keep[37];
        snprintf(keep, sizeof keep, "%s", conv);
        snprintf(bb_agent_draft(m), BB_AG_TEXT_MAX + 1, "%s", "draft shared with the dock");
        go(sh, &st, "HOME-01");
        tk_key(sh, CUI_KEY_J, CUI_MOD_CTRL);
        tk_frames(sh, 20);
        CHECK(sh->dock_open);
        CHECK(!strcmp(bb_agent_selected_id(m), keep));
        CHECK(!strcmp(bb_agent_draft(m), "draft shared with the dock"));
        CHECK(unnamed_focusables(sh) == 0);   /* OV-01 dock open */
        snap(sh, "OV-01_dock_en-dark_1600x1000");
        set_look(sh, &st, 1, 1, 1600, 1000);
        snap(sh, "OV-01_dock_fa-light_1600x1000");
        set_look(sh, &st, 0, 0, 1280, 720);
        snap(sh, "OV-01_dock_en-dark_1280x720");
        set_look(sh, &st, 0, 0, 1600, 1000);
        CHECK(tk_click(sh, "Open full Agent workspace"));
        tk_frames(sh, 6);
        CHECK(!strcmp(bb_router_id(bb_router_current(&st.router)->index), "AGENT-01"));
        CHECK(!strcmp(bb_agent_selected_id(m), keep));
    }

    /* ---- 12. OV-09 delete confirmation from the conversation menu */
    CHECK(tk_click_ex(sh, "Conversation actions", 0));
    tk_frames(sh, 6);
    CHECK(tk_click(sh, "Delete"));
    tk_frames(sh, 6);
    CHECK(find_text(sh, "Delete this conversation?"));
    CHECK(unnamed_focusables(sh) == 0);   /* OV-09 open */
    snap(sh, "OV-09_delete_en-dark_1600x1000");
    CHECK(tk_click(sh, "Delete conversation"));
    tk_frames(sh, 6);
    CHECK(bb_agent_selected_id(m)[0] == 0);

    /* ---- 13. scope switch: another brand shows only its conversations; drafts do not leak */
    agent_preview_scope(FX_WS, FX_BRAND2);
    tk_frames(sh, 6);
    CHECK(bb_agent_conv_count(m) == 1);
    CHECK(bb_agent_draft(m)[0] == 0);
    CHECK(find_text(sh, "Other brand"));
    agent_preview_scope(FX_WS, FX_BRAND);
    tk_frames(sh, 6);

    /* ---- R02 C-04 (QA04-F02): a Not-sent text stays with the new chat it was written in, never in the conversation the
     * next send creates; recoverable after leaving and returning; Copy / Dismiss end it */
    {
        static char big[20001], newer[20001];
        static const int L4[4][2] = { { 0, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 } };
        char made[64];
        int k;
        memset(big, 's', 20000); memcpy(big, "R02-SENT ", 9); big[20000] = 0;
        memset(newer, 'n', 20000); memcpy(newer, "R02-NEWER ", 10); newer[20000] = 0;
        CHECK(bb_agent_new_chat(m) == BBF_OK);
        tk_frames(sh, 4);
        fx_fail_next_create(s, "not_found", 404);
        CHECK(bb_agent_send(m, big, NULL) == BBF_OK);
        snprintf(bb_agent_draft(m), BB_AG_TEXT_MAX + 1, "%s", newer);
        tk_frames(sh, 6);
        CHECK(!bb_agent_busy(m) && bb_agent_unsent_count(m) == 1);
        for (k = 0; k < 4; k++) {
            char nm[96];
            set_look(sh, &st, L4[k][0], L4[k][1], 1600, 1000);
            CHECK(find_text(sh, L4[k][0] ? "\xD8\xA7\xD8\xB1\xD8\xB3\xD8\xA7\xD9\x84 \xD9\x86\xD8\xB4\xD8\xAF" : "Not sent"));
            CHECK(find_text(sh, L4[k][0] ? "\xDA\xA9\xD9\x86\xD8\xA7\xD8\xB1 \xDA\xAF\xD8\xB0\xD8\xA7\xD8\xB4\xD8\xAA\xD9\x86" : "Dismiss"));
            snprintf(nm, sizeof nm, "R02_C04_not-sent-in-new-chat_%s-%s_1600x1000", L4[k][0] ? "fa" : "en", L4[k][1] ? "light" : "dark");
            snap(sh, nm);
        }
        set_look(sh, &st, 0, 0, 1600, 1000);
        fx_set_script(s, FX_SCRIPT_SHORT);
        CHECK(bb_agent_send(m, newer, NULL) == BBF_OK);
        finish(sh, s);
        snprintf(made, sizeof made, "%s", bb_agent_selected_id(m));
        CHECK(made[0] != 0);
        CHECK(!find_text(sh, "Not sent") && !find_text(sh, "R02-SENT"));   /* QA04-F02: not in the created conversation */
        snap(sh, "R02_C04_created-conversation-without-old-unsent_en-dark_1600x1000");
        CHECK(bb_agent_new_chat(m) == BBF_OK);
        tk_frames(sh, 6);
        CHECK(find_text(sh, "Not sent"));                                     /* back where it was written */
        snap(sh, "R02_C04_back-in-new-chat_en-dark_1600x1000");
        CHECK(click_last(sh, "Dismiss"));
        tk_frames(sh, 6);
        CHECK(!find_text(sh, "Not sent") && bb_agent_unsent_count(m) == 0);
        CHECK(bb_agent_delete(m, made) == BBF_OK);   /* leave the list as the later steps expect */
        tk_frames(sh, 8);
        bb_agent_draft(m)[0] = 0;
    }
    /* ---- R02 C-05 (QA04-F03): a brand switch while a new-chat create is in flight ends the busy state; the text is
     * in the origin brand's new-chat draft only; the composer works in both brands */
    {
        CHECK(bb_agent_new_chat(m) == BBF_OK);
        tk_frames(sh, 4);
        fx_fail_next_create(s, "not_found", 404);   /* its late answer must not reach brand 2 */
        CHECK(bb_agent_send(m, "R02 in flight at the switch", NULL) == BBF_OK);
        CHECK(bb_agent_busy(m));
        agent_preview_scope(FX_WS, FX_BRAND2);
        tk_frames(sh, 10);
        CHECK(!bb_agent_busy(m));
        CHECK(bb_agent_draft(m)[0] == 0 && !find_text(sh, "R02 in flight"));
        CHECK(!find_text(sh, "Sending..."));
        snap(sh, "R02_C05_after-brand-switch-mid-create_en-dark_1600x1000");
        agent_preview_scope(FX_WS, FX_BRAND);
        tk_frames(sh, 8);
        CHECK(bb_agent_new_chat(m) == BBF_OK);
        tk_frames(sh, 4);
        CHECK(!bb_agent_busy(m) && !strcmp(bb_agent_draft(m), "R02 in flight at the switch"));
        set_look(sh, &st, 1, 0, 1600, 1000);
        snap(sh, "R02_C05_back-in-origin-brand-draft-restored_fa-dark_1600x1000");
        set_look(sh, &st, 0, 0, 1600, 1000);
        bb_agent_draft(m)[0] = 0;
        tk_frames(sh, 4);
    }

    /* ---- R03: the composer's text and its undo history, a message waiting for consent and the drafts belong to the
     * signed-in account; another account sees, undoes into and sends none of them; returning restores them */
    {
        char *d;
        int k;
        bb_shell_agent_test_account(sh, "acc-A");
        tk_frames(sh, 4);
        CHECK(bb_agent_new_chat(m) == BBF_OK);
        tk_frames(sh, 4);
        cui_input_key(tk_ui(sh), CUI_KEY_NONE, false, 0);   /* no modifier held from an earlier shortcut */
        CHECK(focus_composer(sh));
        cui_input_text(tk_ui(sh), "R03 A typed");
        tk_frames(sh, 80);                       /* a separate undo step (> 1 s apart) */
        cui_input_text(tk_ui(sh), " secret");
        tk_frames(sh, 4);
        CHECK(!strcmp(bb_agent_draft(m), "R03 A typed secret"));
        bb_shell_agent_test_dialog(sh, 2);       /* OV-06: a message waiting for consent ("Use this moodboard") */
        tk_frames(sh, 4);
        CHECK(find_text(sh, "These files will leave this device"));
        bb_shell_agent_test_account(sh, "acc-B");
        tk_frames(sh, 6);
        CHECK(bb_agent_new_chat(m) == BBF_OK);
        tk_frames(sh, 4);
        CHECK(bb_agent_draft(m)[0] == 0);
        CHECK(!find_text(sh, "R03 A typed") && !find_text(sh, "Use this moodboard"));
        CHECK(!find_text(sh, "These files will leave this device"));   /* B cannot confirm A's waiting message */
        CHECK(focus_composer(sh));
        for (k = 0; k < 4; k++) tk_key(sh, CUI_KEY_Z, CUI_MOD_CTRL);   /* Undo in B's composer */
        cui_input_key(tk_ui(sh), CUI_KEY_NONE, false, 0);
        tk_frames(sh, 4);
        d = bb_agent_draft(m);
        CHECK(!strstr(d, "R03 A") && !strstr(d, "secret"));
        snap(sh, "R03_account-B-composer-after-undo_en-dark_1600x1000");
        bb_shell_agent_test_account(sh, "acc-A");
        tk_frames(sh, 6);
        CHECK(bb_agent_new_chat(m) == BBF_OK);
        tk_frames(sh, 4);
        CHECK(!strcmp(bb_agent_draft(m), "Use this moodboard\nR03 A typed secret"));
        snap(sh, "R03_account-A-draft-restored_en-dark_1600x1000");
        bb_agent_draft(m)[0] = 0;
        bb_shell_agent_test_account(sh, "");
        tk_frames(sh, 6);
        CHECK(bb_agent_new_chat(m) == BBF_OK);
        tk_frames(sh, 4);
    }

    /* ---- 14. blocked capability (kill switch) and the minimum size with the rail collapsed */
    fx_set_caps_state(s, "blocked");
    bb_agent_refresh(m);
    tk_frames(sh, 6);
    CHECK(bb_agent_avail(m) == BB_AGA_BLOCKED);
    bb_agent_new_chat(m);
    tk_frames(sh, 4);
    snap(sh, "OV-07_blocked_en-dark_1600x1000");
    fx_set_caps_state(s, "enabled");
    bb_agent_refresh(m);
    tk_frames(sh, 6);

    printf("test_ui_agent: %d screenshots\n", shots);
    CHECK(shots >= 30);
    bb_shell_agent_set_transport(sh, NULL);
    bb_services_set_ws(NULL, NULL);
    bb_shell_destroy(sh);
    fx_free(s);
    return CHECK_DONE("test_ui_agent");
}
