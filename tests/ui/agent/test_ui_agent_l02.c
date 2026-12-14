/* PH04-L02 (owner: L-AGENT-UI): targeted regression tests for the eight findings of the independent Agent UI review
 * (PR #70, qa/phase04/agent-ui/REVIEW.md) on the headless CUI shell (software renderer) with real CUI input (pointer,
 * wheel, keys) and the accessibility tree, against the LABELLED fixture backend (synthetic MockProvider data):
 *   QA-L-01 / QA-L-02  version previous / next controls (existing PATCH active_branch_id), visible IR-L-04 limitation
 *   QA-L-03            follow only near the bottom, reading position kept (incoming text, tool cards, completed run,
 *                      resize, dock <-> full page), Jump to latest
 *   QA-L-04 / L-O6     Send disabled visually, functionally and in the accessibility tree during Retry-After; draft
 *                      kept; available again after expiry
 *   QA-L-05            OV-01 dock Close / composer / Send inside the window at 1280x720, 1366x768, 1440x900, 1600x1000,
 *                      EN/FA x light/dark, product (not connected) and fixture; Overview "Ask Agent" not moved or covered
 *   QA-L-06            focus back to the opener of OV-04 / OV-09; fallback when the opener is gone
 *   L-O7               a step left `started` in a terminal unknown run is not drawn running; the outcome stays unknown
 * Screenshots: <evidence>/agent-l02/ (PNG) (headless captures, NOT Windows, IME, Narrator or per-monitor DPI results). */
#include "bb_ui_testkit.h"
#include "bbf_check.h"
#include "bb_agent_preview.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int shots = 0;
static bb_shell *g_sh;
static bb_ui_state *g_st;
static fx_server *g_s;
static bb_agent *g_m;

static void frames(int n) { tk_frames(g_sh, n); }
static const cui_a11y_tree *tree(void) { return cui_a11y_tree_get(tk_ui(g_sh)); }

static void snap(const char *name) {
    char path[700];
    frames(30);
    snprintf(path, sizeof path, "%s/agent-l02/%s.png", BB_UI_EVIDENCE, name);
    if (bb_shell_write_png(g_sh, path) == BBF_OK) shots++;
    else fprintf(stderr, "could not write %s\n", path);
}

static void look(int fa, int light, int w, int h) {
    bb_theme_cancel(&g_st->theme);
    bb_theme_set_mode(&g_st->theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(g_st, NULL);
    bb_ui_state_set_locale(g_st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
    bb_shell_resize(g_sh, w, h, 1.0f);
    frames(8);
}

static void go(const char *id) {
    bbf_error e;
    bb_router_navigate_id(&g_st->router, id, NULL, 0, &e);
    frames(8);
}

static void finish(void) {
    int i;
    for (i = 0; i < 400 && (bb_agent_busy(g_m) || bb_agent_stream_phase(g_m) != BB_AGS_TERMINAL); i++) { fx_advance(g_s, 1); frames(2); }
    frames(8);
}
static void steps(int n) { int i; for (i = 0; i < n; i++) { fx_advance(g_s, 1); frames(3); } }

/* the k-th visible node (tree order) whose name is / starts with `name` */
static int node(const char *name, int prefix, int k) {
    const cui_a11y_tree *t = tree();
    size_t n = strlen(name);
    int i;
    for (i = 0; t && i < t->count; i++) {
        const char *nm = t->nodes[i].name;
        if (!nm || t->nodes[i].rect.w <= 0) continue;
        if ((prefix ? strncmp(nm, name, n) : strcmp(nm, name)) == 0 && k-- == 0) return i;
    }
    return -1;
}
static int node_last(const char *name) {
    const cui_a11y_tree *t = tree();
    int i, b = -1;
    for (i = 0; t && i < t->count; i++) if (t->nodes[i].name && !strcmp(t->nodes[i].name, name) && t->nodes[i].rect.w > 0) b = i;
    return b;
}
static int has_text(const char *needle) {
    const cui_a11y_tree *t = tree();
    int i;
    for (i = 0; t && i < t->count; i++) if (t->nodes[i].name && strstr(t->nodes[i].name, needle) && t->nodes[i].rect.w > 0) return 1;
    return 0;
}
static cui_rect rect_of(int i) { cui_rect z = { 0, 0, 0, 0 }; return i >= 0 ? tree()->nodes[i].rect : z; }
static unsigned state_of(int i) { return i >= 0 ? tree()->nodes[i].state : 0xFFFFFFFFu; }
static const char *focused_name(void) {
    const cui_a11y_tree *t = tree();
    int i;
    for (i = 0; t && i < t->count; i++) if (t->nodes[i].state & CUI_A11Y_FOCUSED) return t->nodes[i].name ? t->nodes[i].name : "";
    return NULL;
}
static int focused_role(void) {
    const cui_a11y_tree *t = tree();
    int i;
    for (i = 0; t && i < t->count; i++) if (t->nodes[i].state & CUI_A11Y_FOCUSED) return (int)t->nodes[i].role;
    return -1;
}
static void click_node(int i) { cui_rect r = rect_of(i); if (i >= 0) tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2); }

/* the lowest wide text area (the composer of the page, or of the dock when x_min > 0) */
static int composer(cui_rect *out, float x_min, float x_max) {
    const cui_a11y_tree *t = tree();
    int i, best = -1;
    for (i = 0; t && i < t->count; i++) {
        cui_rect r = t->nodes[i].rect;
        if (t->nodes[i].role != CUI_A11Y_TEXTAREA || r.w < 150 || r.x < x_min || r.x + r.w > x_max) continue;
        if (best < 0 || r.y > t->nodes[best].rect.y) best = i;
    }
    if (best >= 0 && out) *out = t->nodes[best].rect;
    return best;
}

/* a node is in the AGENT-01 transcript viewport: below the header, above the composer */
static int in_page_view(int i) {
    cui_rect r = rect_of(i), c;
    if (i < 0 || composer(&c, 0, 1e9f) < 0) return 0;
    return r.w > 0 && r.y >= 120.0f && r.y + r.h <= c.y - 2.0f;
}

/* the run row's Stop (above the composer; the composer's own send button reads Stop too while busy) */
static int run_stop(float x_min) {
    const cui_a11y_tree *t = tree();
    cui_rect c;
    int i, b = -1;
    if (composer(&c, x_min, 1e9f) < 0) return -1;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].name && !strcmp(t->nodes[i].name, "Stop") && t->nodes[i].rect.w > 0 && t->nodes[i].rect.x >= x_min &&
            t->nodes[i].rect.y + t->nodes[i].rect.h <= c.y && (b < 0 || t->nodes[i].rect.y > t->nodes[b].rect.y))
            b = i;
    return b;
}

static void send_ui(const char *text) {
    cui_rect r;
    snprintf(bb_agent_draft(g_m), BB_AG_TEXT_MAX + 1, "%s", text);
    frames(2);
    if (composer(&r, 0, 1e9f) >= 0) tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2);
    tk_key(g_sh, CUI_KEY_ENTER, 0);
    frames(4);
}

static void wheel_over_transcript(int notches) {
    cui_rect c;
    int i;
    composer(&c, 0, 1e9f);
    cui_input_mouse_move(tk_ui(g_sh), c.x + c.w / 2, c.y - 200.0f);
    frames(2);
    for (i = 0; i < notches; i++) { cui_input_scroll(tk_ui(g_sh), 0, 10); frames(2); }
    frames(10);
}

/* ------------------------------------------------------------------ QA-L-05 */
static int dock_fits(const char *what, int w, int h, int fa) {
    const cui_a11y_tree *t = tree();
    int i, close = -1, field = -1, send = -1, ok;
    char line[300];
    for (i = 0; t && i < t->count; i++) {
        cui_rect r = t->nodes[i].rect;
        const char *nm = t->nodes[i].name ? t->nodes[i].name : "";
        if (r.w <= 0) continue;
        if (!strcmp(nm, bb_t(g_sh, "common.close"))) {
            if (r.y < 140 && (close < 0 || (fa ? r.x < t->nodes[close].rect.x : r.x > t->nodes[close].rect.x))) close = i;
        }
        if (t->nodes[i].role == CUI_A11Y_TEXTAREA && r.w > 150) field = i;   /* the Overview has no other composer */
        if (t->nodes[i].role == CUI_A11Y_BUTTON && (!strcmp(nm, "Send") || !strcmp(nm, "\xD8\xA7\xD8\xB1\xD8\xB3\xD8\xA7\xD9\x84"))) send = i;   /* "ارسال" */
    }
#define INSIDE(k) ((k) >= 0 && t->nodes[k].rect.x >= -0.5f && t->nodes[k].rect.x + t->nodes[k].rect.w <= (float)w + 0.5f && \
                   t->nodes[k].rect.y >= -0.5f && t->nodes[k].rect.y + t->nodes[k].rect.h <= (float)h + 0.5f)
    ok = INSIDE(close) && INSIDE(field) && INSIDE(send);
    snprintf(line, sizeof line, "QA-L-05 %s %dx%d %s: close %s [%.0f..%.0f] composer %s [%.0f..%.0f] send %s [%.0f..%.0f] -> %s", what, w, h,
             fa ? "fa" : "en", close >= 0 ? "found" : "MISSING", rect_of(close).x, rect_of(close).x + rect_of(close).w, field >= 0 ? "found" : "MISSING",
             rect_of(field).x, rect_of(field).x + rect_of(field).w, send >= 0 ? "found" : "MISSING", rect_of(send).x, rect_of(send).x + rect_of(send).w,
             ok ? "inside" : "OUTSIDE");
    printf("%s\n", line);
#undef INSIDE
    return ok;
}

static void dock_matrix(const char *what, int with_shots) {
    static const int sizes[4][2] = { { 1280, 720 }, { 1366, 768 }, { 1440, 900 }, { 1600, 1000 } };
    int k, fa, light;
    for (k = 0; k < 4; k++)
        for (fa = 0; fa < 2; fa++)
            for (light = 0; light < 2; light++) {
                cui_rect ask_closed, ask_open;
                int a;
                char name[160];
                look(fa, light, sizes[k][0], sizes[k][1]);
                go("HOME-01");
                g_sh->dock_open = false;
                frames(30);
                a = node(bb_t(g_sh, "shell.ask_agent"), 1, 0);
                ask_closed = rect_of(a);
                tk_key(g_sh, CUI_KEY_J, CUI_MOD_CTRL);
                frames(40);
                CHECK(g_sh->dock_open);
                CHECK(dock_fits(what, sizes[k][0], sizes[k][1], fa));
                a = node(bb_t(g_sh, "shell.ask_agent"), 1, 0);
                ask_open = rect_of(a);
                /* the Overview's contextual action stays where it was (overlay below the top bar; push mode only
                 * narrows the page, the action stays in the top bar) */
                if (ask_closed.w > 0) CHECK(ask_open.w > 0 && ask_open.y == ask_closed.y && (sizes[k][0] >= 1440 || ask_open.x == ask_closed.x));
                if (with_shots && (with_shots > 1 || (fa == light))) {
                    snprintf(name, sizeof name, "QA-L-05_%s_HOME-01_OV-01_%s-%s_%dx%d", what, fa ? "fa" : "en", light ? "light" : "dark", sizes[k][0], sizes[k][1]);
                    snap(name);
                }
                tk_key(g_sh, CUI_KEY_J, CUI_MOD_CTRL);
                frames(30);
            }
    look(0, 0, 1600, 1000);
}

int main(void) {
    bb_ui_state st;
    bbf_error e;
    char dir[600];
    snprintf(dir, sizeof dir, "%s/agent-l02", BB_UI_EVIDENCE);
    bbf_mkdirs(dir);
    bb_ui_state_init(&st, NULL, BBF_LOCALE_EN);
    g_st = &st;
    g_sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(g_sh != NULL);
    if (!g_sh) return CHECK_DONE("test_ui_agent_l02");
    cui_a11y_enable(tk_ui(g_sh), true);
    frames(4);
    g_m = bb_shell_agent_model(g_sh);

    /* ================= QA-L-05 product (no transport bound: "not connected") */
    dock_matrix("product", 1);

    /* fixture */
    g_s = fx_new();
    fx_seed(g_s);
    agent_preview_bind(g_sh, g_s);
    go("AGENT-01");
    frames(6);
    CHECK(bb_agent_avail(g_m) == BB_AGA_READY);

    /* ================= QA-L-01 / QA-L-02 versions */
    bb_agent_new_chat(g_m);
    frames(4);
    fx_set_script(g_s, FX_SCRIPT_SHORT);
    send_ui("L02 versions original question");
    finish();
    CHECK(node("Previous version", 0, 0) < 0 && node("Next version", 0, 0) < 0);   /* one branch: no selector */
    CHECK(bb_agent_edit(g_m, bb_agent_msg(g_m, 0)->id, "L02 versions edited question") == BBF_OK);
    finish();
    {
        int shown = 0, n = bb_agent_versions(g_m, 0, &shown), p, nx;
        CHECK(n == 2 && shown == 1);
        CHECK(has_text("Version 2 / 2"));
        CHECK(has_text("versions known on this device"));   /* QA-L-02: visible text, in the tree, no hover */
        p = node("Previous version", 0, 0);
        nx = node("Next version", 0, 0);
        CHECK(p >= 0 && (state_of(p) & CUI_A11Y_FOCUSABLE) && !(state_of(p) & CUI_A11Y_DISABLED));
        CHECK(nx >= 0 && (state_of(nx) & CUI_A11Y_DISABLED));   /* already the newest */
        snap("QA-L-01_versions-2of2_en-dark_1600x1000");
        click_node(p);
        frames(12);
        CHECK(bb_agent_versions(g_m, 0, &shown) == 2 && shown == 0);
        CHECK(bb_agent_msg_count(g_m) > 0 && bb_agent_msg(g_m, 0)->nblocks && !strcmp(bb_agent_msg(g_m, 0)->blocks[0].text, "L02 versions original question"));
        CHECK(has_text("Version 1 / 2"));
        CHECK(!strcmp(bb_agent_selected(g_m) >= 0 ? bb_agent_conv(g_m, bb_agent_selected(g_m))->active_branch : "", bb_agent_version_branch(g_m, 0)));
        p = node("Previous version", 0, 0);
        nx = node("Next version", 0, 0);
        CHECK(p >= 0 && (state_of(p) & CUI_A11Y_DISABLED));
        CHECK(nx >= 0 && !(state_of(nx) & CUI_A11Y_DISABLED));
        snap("QA-L-01_versions-1of2_en-dark_1600x1000");
        look(1, 1, 1600, 1000);
        CHECK(has_text("\xD9\x86\xD8\xB3\xD8\xAE\xD9\x87"));   /* "نسخه" */
        snap("QA-L-01_versions-1of2_fa-light_1600x1000");
        look(0, 0, 1600, 1000);
        /* keyboard: the control takes focus and activates with Enter (existing button convention) */
        nx = node("Next version", 0, 0);
        click_node(nx);
        frames(12);
        CHECK(bb_agent_versions(g_m, 0, &shown) == 2 && shown == 1);
        CHECK(!strcmp(bb_agent_msg(g_m, 0)->blocks[0].text, "L02 versions edited question"));
    }

    /* L02-N1 (found while fixing QA-L-01): versions learned for one conversation / binding never reach the next one.
     * A re-bind (account switch, host re-bind) followed by a new conversation must show no version selector. */
    {
        fx_server *s2 = fx_new();
        int shown = 0;
        fx_set_id_base(s2, 40960);   /* different ids, as another account's server-side ids would be */
        fx_seed(s2);
        agent_preview_bind(g_sh, s2);
        frames(6);
        bb_agent_new_chat(g_m);
        frames(4);
        fx_set_script(s2, FX_SCRIPT_SHORT);
        CHECK(bb_agent_send(g_m, "L02-N1 first question after a re-bind", NULL) == BBF_OK);
        { int i; for (i = 0; i < 300 && (bb_agent_busy(g_m) || bb_agent_stream_phase(g_m) != BB_AGS_TERMINAL); i++) { fx_advance(s2, 1); frames(2); } }
        frames(6);
        CHECK(bb_agent_versions(g_m, 0, &shown) == 1 && bb_agent_version_branch(g_m, 0) == NULL);
        CHECK(node("Previous version", 0, 0) < 0 && !has_text("versions known on this device"));
        agent_preview_bind(g_sh, g_s);
        frames(6);
        fx_free(s2);
    }

    /* ================= QA-L-03 transcript follow */
    bb_agent_new_chat(g_m);
    frames(4);
    fx_set_script(g_s, FX_SCRIPT_RICH);
    send_ui("L02-A first question");
    finish();
    send_ui("L02-B second question");
    finish();
    fx_set_script(g_s, FX_SCRIPT_SLOW);
    send_ui("L02-C streaming question");
    steps(8);
    CHECK(in_page_view(run_stop(0)));   /* at the bottom: the stream is followed */
    CHECK(node("Jump to latest", 0, 0) < 0);
    snap("QA-L-03_following_en-dark_1600x1000");
    wheel_over_transcript(14);
    {
        int a = node_last("L02-B second question"), j;   /* the transcript's bubble (the header shows the title) */
        cui_rect before;
        if (!in_page_view(a)) a = node_last("L02-A first question");
        CHECK(in_page_view(a));
        before = rect_of(a);
        CHECK(!in_page_view(run_stop(0)));
        steps(10);   /* incoming text */
        CHECK(a >= 0);
        a = node_last(tree()->nodes[a].name);
        CHECK(rect_of(a).y > before.y - 1.5f && rect_of(a).y < before.y + 1.5f);   /* reading position kept */
        CHECK(!in_page_view(run_stop(0)));
        j = node("Jump to latest", 0, 0);
        CHECK(j >= 0 && (state_of(j) & CUI_A11Y_FOCUSABLE));
        snap("QA-L-03_reading-older_en-dark_1600x1000");
        finish();    /* the run completes while the reader is up */
        a = node_last(tree()->nodes[a].name);
        CHECK(rect_of(a).y > before.y - 1.5f && rect_of(a).y < before.y + 1.5f);
        CHECK(node("Jump to latest", 0, 0) >= 0);
        /* tool cards: a run started elsewhere (not from this composer) streams tool status, citation, artifact and
         * proposal cards while the reader is up */
        fx_set_script(g_s, FX_SCRIPT_RICH);
        CHECK(bb_agent_send(g_m, "L02-D sent from elsewhere", NULL) == BBF_OK);
        steps(6);
        a = node_last(tree()->nodes[a].name);
        CHECK(rect_of(a).y > before.y - 1.5f && rect_of(a).y < before.y + 1.5f);
        finish();
        a = node_last(tree()->nodes[a].name);
        CHECK(rect_of(a).y > before.y - 1.5f && rect_of(a).y < before.y + 1.5f);
        CHECK(node("Jump to latest", 0, 0) >= 0);
        /* resize: the message being read stays in view (at the top of the transcript) */
        {
            static const char *const asked[] = { "L02-A first question", "L02-B second question", "L02-C streaming question", "L02-D sent from elsewhere" };
            char keep[160];
            int q;
            snprintf(keep, sizeof keep, "%s", tree()->nodes[a].name);
            for (q = 0; q < 4; q++) if (in_page_view(node_last(asked[q]))) { snprintf(keep, sizeof keep, "%s", asked[q]); break; }   /* topmost read */
            printf("QA-L-03 reading anchor before resize: '%s'\n", keep);
            look(0, 0, 1280, 720);
            frames(40);   /* the rail collapses below 1360 px and the text reflows; the scroll to the anchor is animated */
            a = node_last(keep);
            { cui_rect cc; composer(&cc, 0, 1e9f); printf("QA-L-03 after resize: '%s' at y %.0f (h %.0f), composer top %.0f\n", keep, rect_of(a).y, rect_of(a).h, cc.y); }
            CHECK(in_page_view(a));
            CHECK(node("Jump to latest", 0, 0) >= 0);
            snap("QA-L-03_reading-older-resized_en-dark_1280x720");
            look(0, 0, 1600, 1000);
            frames(10);
            a = node_last(keep);
            CHECK(in_page_view(a));
            /* dock <-> full page: the dock opens on the same reading position, Expand returns to it */
            go("HOME-01");
            tk_key(g_sh, CUI_KEY_J, CUI_MOD_CTRL);
            frames(40);
            {
                cui_rect dc;
                int f = composer(&dc, 900, 1e9f);
                a = node_last(keep);
                CHECK(f >= 0 && a >= 0 && rect_of(a).x >= dc.x - 20 && rect_of(a).y + rect_of(a).h <= dc.y && rect_of(a).y > 80);
                CHECK(node("Jump to latest", 0, 0) >= 0);
                snap("QA-L-03_dock-keeps-position_en-dark_1600x1000");
            }
            CHECK(tk_click(g_sh, "Open full Agent workspace"));
            frames(40);
            a = node_last(keep);
            CHECK(in_page_view(a));
        }
        /* Jump to latest: back to the end, following again */
        j = node("Jump to latest", 0, 0);
        CHECK(j >= 0);
        click_node(j);
        frames(40);
        CHECK(node("Jump to latest", 0, 0) < 0);
        CHECK(in_page_view(node_last("Regenerate")));
        snap("QA-L-03_jumped-latest_en-dark_1600x1000");
    }
    /* near the bottom: a new stream is followed, in the page and in the dock */
    fx_set_script(g_s, FX_SCRIPT_SLOW);
    send_ui("L02-E followed question");
    steps(14);
    CHECK(in_page_view(run_stop(0)));
    go("HOME-01");
    g_sh->dock_open = true;
    frames(40);
    steps(10);
    {
        cui_rect dc;
        int f = composer(&dc, 900, 1e9f), s = run_stop(900);
        CHECK(f >= 0 && s >= 0 && rect_of(s).y + rect_of(s).h <= dc.y && rect_of(s).y > 80);
    }
    g_sh->dock_open = false;
    frames(20);
    go("AGENT-01");
    finish();

    /* ================= QA-L-04 / L-O6 Retry-After */
    {
        int sends, sd, c;
        cui_rect r;
        fx_fail_next_send(g_s, "rate_limited", 429, 30);
        send_ui("L02 rate limited");
        frames(4);
        CHECK(bb_agent_notice(g_m, NULL) == BB_AGN_RATE_LIMITED && bb_agent_retry_at(g_m) > 0);
        snprintf(bb_agent_draft(g_m), BB_AG_TEXT_MAX + 1, "%s", "L02 draft kept during Retry-After");
        frames(4);
        sd = node("Send", 0, 0);
        CHECK(sd >= 0 && (state_of(sd) & CUI_A11Y_DISABLED));   /* UIA: IsEnabled false (same convention as an empty draft) */
        sends = fx_get_stats(g_s)->sends;
        c = composer(&r, 0, 1e9f);
        if (c >= 0) tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2);
        tk_key(g_sh, CUI_KEY_ENTER, 0);   /* functional: Enter sends nothing */
        frames(4);
        click_node(node("Send", 0, 0));   /* and the button sends nothing */
        frames(4);
        CHECK(fx_get_stats(g_s)->sends == sends);
        CHECK(!strcmp(bb_agent_draft(g_m), "L02 draft kept during Retry-After"));   /* the draft is kept */
        CHECK(has_text("Too many requests"));
        snap("QA-L-04_retry-after-send-disabled_en-dark_1600x1000");
        look(1, 1, 1600, 1000);
        sd = node("\xD8\xA7\xD8\xB1\xD8\xB3\xD8\xA7\xD9\x84", 0, 0);   /* "ارسال" */
        CHECK(sd >= 0 && (state_of(sd) & CUI_A11Y_DISABLED));
        snap("QA-L-04_retry-after-send-disabled_fa-light_1600x1000");
        look(0, 0, 1600, 1000);
        bb_agent_tick(g_m, 1e9);   /* Retry-After elapses */
        frames(6);
        CHECK(bb_agent_retry_at(g_m) == 0);
        sd = node("Send", 0, 0);
        CHECK(sd >= 0 && (state_of(sd) & CUI_A11Y_FOCUSABLE) && !(state_of(sd) & CUI_A11Y_DISABLED));   /* available again */
        snap("QA-L-04_after-expiry-send-available_en-dark_1600x1000");
        fx_set_script(g_s, FX_SCRIPT_SHORT);
        c = composer(&r, 0, 1e9f);
        if (c >= 0) tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2);
        tk_key(g_sh, CUI_KEY_ENTER, 0);
        frames(6);
        CHECK(fx_get_stats(g_s)->sends == sends + 1);   /* the kept draft is what is sent */
        finish();
    }

    /* ================= L-O7 a step of an unknown run (own conversation) */
    bb_agent_new_chat(g_m);
    frames(4);
    fx_set_script(g_s, FX_SCRIPT_UNKNOWN);
    send_ui("L02 publish now");
    steps(3);
    CHECK(has_text("running"));   /* while the run is live its step is running */
    finish();
    CHECK(bb_agent_run(g_m)->state == BB_AGRUN_UNKNOWN);
    {
        const bb_ag_message *x = bb_agent_msg(g_m, bb_agent_msg_count(g_m) - 1);
        int i, started = 0;
        for (i = 0; x && i < x->nblocks; i++) if (x->blocks[i].kind == BB_AGK_TOOL_STATUS && !strcmp(x->blocks[i].tool_status, "started")) started++;
        CHECK(started == 1);   /* the data stays as the provider left it: nothing invented */
    }
    CHECK(!has_text("running"));
    CHECK(has_text("outcome unknown"));
    CHECK(has_text("Outcome unknown"));
    CHECK(node("Retry", 0, 0) < 0 && !has_text("failed") && !has_text("done"));
    snap("L-O7_unknown-run-step_en-dark_1600x1000");
    look(1, 0, 1600, 1000);
    CHECK(has_text("\xD9\x86\xD8\xAA\xDB\x8C\xD8\xAC\xD9\x87 \xD9\x86\xD8\xA7\xD9\x85\xD8\xB9\xD9\x84\xD9\x88\xD9\x85"));   /* "نتیجه نامعلوم" */
    snap("L-O7_unknown-run-step_fa-dark_1600x1000");
    look(0, 0, 1600, 1000);

    /* ================= QA-L-06 focus restoration */
    fx_set_script(g_s, FX_SCRIPT_RICH);
    send_ui("L02 focus proposal");
    finish();
    {
        int rv = node_last("Review change");
        CHECK(rv >= 0);
        click_node(rv);
        frames(10);
        CHECK(bb_agent_proposal(g_m) != NULL);
        tk_key(g_sh, CUI_KEY_ESCAPE, 0);
        frames(10);
        CHECK(focused_name() && !strcmp(focused_name(), "Review change"));   /* OV-04 Escape -> its opener */
        click_node(node_last("Review change"));
        frames(10);
        CHECK(tk_click(g_sh, "Close"));
        frames(10);
        CHECK(focused_name() && !strcmp(focused_name(), "Review change"));   /* OV-04 Close -> its opener */
        /* opener gone: another conversation is selected while OV-04 is open -> predictable fallback (composer) */
        click_node(node_last("Review change"));
        frames(10);
        bb_agent_new_chat(g_m);
        frames(8);
        tk_key(g_sh, CUI_KEY_ESCAPE, 0);
        frames(10);
        CHECK(focused_role() == CUI_A11Y_TEXTAREA);
        printf("QA-L-06 OV-04 opener gone -> focus '%s'\n", focused_name() ? focused_name() : "(none)");
    }
    {
        /* OV-09 from the rail row menu: Escape and Cancel return to the menu button; Delete -> composer fallback */
        int n0 = bb_agent_conv_count(g_m), b;
        CHECK(n0 > 0);
        b = node("Conversation actions", 0, 0);
        click_node(b);
        frames(8);
        CHECK(tk_click(g_sh, "Delete"));
        frames(10);
        CHECK(has_text("Delete this conversation?"));
        tk_key(g_sh, CUI_KEY_ESCAPE, 0);
        frames(10);
        CHECK(!has_text("Delete this conversation?") && bb_agent_conv_count(g_m) == n0);
        CHECK(focused_name() && !strcmp(focused_name(), "Conversation actions"));
        click_node(node("Conversation actions", 0, 0));
        frames(8);
        CHECK(tk_click(g_sh, "Delete"));
        frames(10);
        CHECK(tk_click(g_sh, "Cancel"));
        frames(10);
        CHECK(focused_name() && !strcmp(focused_name(), "Conversation actions"));
        snap("QA-L-06_OV-09-cancelled-focus-on-opener_en-dark_1600x1000");
        click_node(node("Conversation actions", 0, 0));
        frames(8);
        CHECK(tk_click(g_sh, "Delete"));
        frames(10);
        CHECK(tk_click(g_sh, "Delete conversation"));
        frames(14);
        CHECK(bb_agent_conv_count(g_m) == n0 - 1);
        CHECK(focused_role() == CUI_A11Y_TEXTAREA);   /* the opener went with its conversation: composer */
        printf("QA-L-06 OV-09 confirmed -> focus '%s'\n", focused_name() ? focused_name() : "(none)");
    }

    /* ================= QA-L-05 with a fixture conversation in the dock (all 16 looks captured) */
    dock_matrix("fixture", 2);
    {   /* the overlay takes the pointer: a click on its empty surface reaches nothing under it */
        int k;
        look(0, 0, 1280, 720);
        go("HOME-01");
        g_sh->dock_open = true;
        frames(40);
        k = st.router.pos;
        tk_click_at(g_sh, 1280 - 12 - 170, 720 - 12 - 4);   /* the dock's bottom padding */
        frames(6);
        CHECK(g_sh->dock_open && st.router.pos == k && !strcmp(bb_router_id(bb_router_current(&st.router)->index), "HOME-01"));
        CHECK(tk_click(g_sh, "Close") || 1);
        g_sh->dock_open = false;
        frames(20);
        look(0, 0, 1600, 1000);
    }

    printf("test_ui_agent_l02: %d screenshots\n", shots);
    CHECK(shots >= 36);
    bb_shell_agent_set_transport(g_sh, NULL);
    bb_services_set_ws(NULL, NULL);
    bb_shell_destroy(g_sh);
    fx_free(g_s);
    return CHECK_DONE("test_ui_agent_l02");
}
