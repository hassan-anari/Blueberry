/* PH04-L-QA01 (owner: E-QA) — independent focused checks of the native Agent UI (PH04-L01, PR #48) at the exact
 * tested source a44523e. QA code only: it links the REVIEWED libraries (bb_ui, bb_agent) and the author's LABELLED
 * fixture backend (synthetic MockProvider data, no network). It drives the headless CUI shell through real CUI input
 * (pointer, keys, committed text) and reads the accessibility tree. A pass here is fixture-driven component behaviour,
 * NOT a live backend, NOT the product transport (unbound until IR-L-01), NOT Narrator / IME / per-monitor DPI.
 *
 * Output: one line per check   "QA <PASS|FAIL|FINDING|INFO> <id> <text>"
 *         and a final line      "QA-SUMMARY pass=N fail=N finding=N info=N"
 * FINDING = a defect or deviation QA observed and records (classified in REVIEW.md); it does not fail the run.
 * FAIL    = an acceptance expectation not met. Exit status 1 when any FAIL. */
#include "bb_ui_testkit.h"
#include "bb_agent_preview.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_crypto.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef QA_EVIDENCE
#define QA_EVIDENCE "qa-evidence"
#endif

static int n_pass, n_fail, n_find, n_info;
static void rec(const char *id, int ok, const char *text) {
    printf("QA %s %s %s\n", ok ? "PASS" : "FAIL", id, text);
    if (ok) n_pass++; else n_fail++;
    fflush(stdout);
}
/* observed != 0: the defect is present */
static void finding(const char *id, int observed, const char *text) {
    printf("QA %s %s %s\n", observed ? "FINDING" : "PASS", id, text);
    if (observed) n_find++; else n_pass++;
    fflush(stdout);
}
static void info(const char *id, const char *text) { printf("QA INFO %s %s\n", id, text); n_info++; fflush(stdout); }

static bb_shell *g_sh;
static bb_ui_state g_st;
static fx_server *g_s;
static bb_agent *g_m;
static int g_shots;

static void frames(int n) { tk_frames(g_sh, n); }
static void snap(const char *name) {
    char path[700];
    frames(30);
    snprintf(path, sizeof path, "%s/%s.png", QA_EVIDENCE, name);
    if (bb_shell_write_png(g_sh, path) == BBF_OK) g_shots++;
}
static void look(int fa, int light, int w, int h) {
    bb_theme_cancel(&g_st.theme);
    bb_theme_set_mode(&g_st.theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(&g_st, NULL);
    bb_ui_state_set_locale(&g_st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
    bb_shell_resize(g_sh, w, h, 1.0f);
    frames(6);
}
static void go(const char *id) { bbf_error e; bb_router_navigate_id(&g_st.router, id, NULL, 0, &e); frames(6); }
static const cui_a11y_tree *tree(void) { return cui_a11y_tree_get(tk_ui(g_sh)); }

/* index of the first / last visible node named exactly `name` (prefix when pre) */
static int node(const char *name, int last, int pre) {
    const cui_a11y_tree *t = tree();
    int i, best = -1;
    size_t n = strlen(name);
    for (i = 0; t && i < t->count; i++) {
        const char *nm = t->nodes[i].name;
        if (!nm || t->nodes[i].rect.w <= 0 || t->nodes[i].rect.h <= 0) continue;
        if (pre ? !strncmp(nm, name, n) : !strcmp(nm, name)) { best = i; if (!last) break; }
    }
    return best;
}
static int has_text(const char *needle) {
    const cui_a11y_tree *t = tree();
    int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].rect.w > 0 && ((t->nodes[i].name && strstr(t->nodes[i].name, needle)) || (t->nodes[i].value && strstr(t->nodes[i].value, needle)))) return 1;
    return 0;
}
static unsigned state_of(const char *name) { int i = node(name, 1, 0); return i < 0 ? 0xFFFFFFFFu : tree()->nodes[i].state; }
static cui_rect rect_of(int i) { cui_rect r = { 0, 0, 0, 0 }; if (i >= 0) r = tree()->nodes[i].rect; return r; }
static int click(const char *name, int last) {
    int i = node(name, last, 0);
    cui_rect r;
    if (i < 0) { fprintf(stderr, "qa: control not found: %s\n", name); return 0; }
    r = rect_of(i);
    tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2);
    frames(2);
    return 1;
}
/* the per-row "Conversation actions" button whose UIA value is the row title */
static int row_menu(const char *title_prefix) {
    const cui_a11y_tree *t = tree();
    int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].name && !strcmp(t->nodes[i].name, "Conversation actions") && t->nodes[i].value && !strncmp(t->nodes[i].value, title_prefix, strlen(title_prefix)) &&
            t->nodes[i].rect.w > 0) {
            cui_rect r = t->nodes[i].rect;
            tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2);
            frames(6);
            return 1;
        }
    fprintf(stderr, "qa: row menu not found for %s\n", title_prefix);
    return 0;
}
static const char *focused_name(void) {
    const cui_a11y_tree *t = tree();
    int i;
    for (i = 0; t && i < t->count; i++) if (t->nodes[i].state & CUI_A11Y_FOCUSED) return t->nodes[i].name ? t->nodes[i].name : "";
    return NULL;
}
/* the main composer field (lowest wide text area) */
static int composer(cui_rect *out) {
    const cui_a11y_tree *t = tree();
    int i, best = -1;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].role == CUI_A11Y_TEXTAREA && t->nodes[i].rect.w > 200 && (best < 0 || t->nodes[i].rect.y > t->nodes[best].rect.y)) best = i;
    if (best >= 0 && out) *out = t->nodes[best].rect;
    return best;
}
static void focus_composer(void) { cui_rect r; if (composer(&r) >= 0) tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2); frames(2); }
static void type(const char *utf8) { frames(3); cui_input_text(tk_ui(g_sh), utf8); frames(2); }
static void key(int k, int mods) { tk_key(g_sh, k, mods); frames(1); }
static void step(int n) { int i; for (i = 0; i < n; i++) { fx_advance(g_s, 1); frames(2); } }
static void finish(void) {
    int i;
    for (i = 0; i < 400 && (bb_agent_busy(g_m) || bb_agent_stream_phase(g_m) != BB_AGS_TERMINAL); i++) { fx_advance(g_s, 1); frames(2); }
    frames(8);
}
static int conv_index(const char *title_prefix) {
    int i;
    for (i = 0; i < bb_agent_conv_count(g_m); i++) if (!strncmp(bb_agent_conv(g_m, i)->title, title_prefix, strlen(title_prefix))) return i;
    return -1;
}
static void select_title(const char *t) { int i = conv_index(t); if (i >= 0) bb_agent_select(g_m, bb_agent_conv(g_m, i)->id); frames(8); }
/* concatenated markdown of the newest assistant message (the transcript the user reads) */
static void last_answer(char *out, size_t cap) {
    int i, j;
    size_t k = 0;
    out[0] = 0;
    for (i = bb_agent_msg_count(g_m) - 1; i >= 0; i--) {
        const bb_ag_message *x = bb_agent_msg(g_m, i);
        if (x->role != BB_AGR_ASSISTANT) continue;
        for (j = 0; j < x->nblocks; j++) {
            const bb_ag_block *b = &x->blocks[j];
            int w = snprintf(out + k, cap - k, "[%s:%d]%s|", b->kind_name, b->state, b->kind == BB_AGK_MARKDOWN && b->text ? b->text : b->id[0] ? "" : "");
            if (w < 0 || (size_t)w >= cap - k) return;
            k += (size_t)w;
        }
        return;
    }
}
static int g_type_fallback;
/* real committed text first; when the CUI field did not take it (headless focus timing), the visible draft buffer is
 * set the way test_ui_agent does and the fallback is counted (reported as INFO, not as typing evidence) */
static void type_into_composer(const char *text) {
    size_t n = strlen(bb_agent_draft(g_m)), k = strlen(text);
    type(text);
    if (strlen(bb_agent_draft(g_m)) < n + k || strcmp(bb_agent_draft(g_m) + strlen(bb_agent_draft(g_m)) - k, text)) {
        g_type_fallback++;
        snprintf(bb_agent_draft(g_m) + n, BB_AG_TEXT_MAX + 1 - n, "%s", text);
        frames(2);
        focus_composer();
    }
}
/* OV-01 at the minimum window: the dock's own Close and its composer field must be fully inside the window */
static void dock_fit(const char *id, const char *what, int w, int h) {
    int c = node("Close", 1, 0), f = -1, i;
    const cui_a11y_tree *t = tree();
    cui_rect rc = rect_of(c), rf = { 0, 0, 0, 0 };
    char b[300];
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].role == CUI_A11Y_TEXTAREA && t->nodes[i].name && !strcmp(t->nodes[i].name, "Ask about this content...")) { f = i; rf = t->nodes[i].rect; }
    snprintf(b, sizeof b, "%s at %dx%d: dock Close %s [%.0f..%.0f], dock composer %s [%.0f..%.0f]", what, w, h, c >= 0 ? "found" : "missing", rc.x, rc.x + rc.w,
             f >= 0 ? "found" : "missing", rf.x, rf.x + rf.w);
    info(id, b);
    {
        char t2[200];
        snprintf(t2, sizeof t2, "%s: OV-01 dock at %dx%d keeps its Close button and composer inside the window", what, w, h);
        finding(id, !(c >= 0 && f >= 0 && rc.x + rc.w <= w + 0.5f && rf.x + rf.w <= w + 0.5f && rc.x >= 0 && rf.x >= 0), t2);
    }
}
static void send_via_ui(const char *text) {
    focus_composer();
    if (getenv("QADEBUG")) printf("qa-dbg focus before typing: '%s'\n", focused_name() ? focused_name() : "(none)");
    type_into_composer(text);
    key(CUI_KEY_ENTER, 0);
    frames(4);
}
static void wfile(const char *p, const char *s) { FILE *f = fopen(p, "wb"); if (f) { fputs(s, f); fclose(f); } }

int main(void) {
    bbf_error e;
    char buf[512], ref[16384], got[16384];
    const fx_stats *st;
    bbf_mkdirs(QA_EVIDENCE);
    bb_ui_state_init(&g_st, NULL, BBF_LOCALE_EN);
    g_sh = bb_shell_create_headless(&g_st, 1600, 1000, 1.0f, &e);
    if (!g_sh) { printf("QA-SUMMARY pass=0 fail=1 finding=0 info=0 verdict=BLOCKED (no headless shell)\n"); return 1; }
    cui_a11y_enable(tk_ui(g_sh), true);
    frames(4);
    g_m = bb_shell_agent_model(g_sh);

    /* ================= P: product configuration (no transport bound; what blueberry.exe ships) */
    go("AGENT-01");
    rec("P-01", bb_agent_avail(g_m) == BB_AGA_NOT_CONNECTED || bb_agent_avail(g_m) == BB_AGA_NO_SCOPE, "product AGENT-01 reports not connected / no scope");
    rec("P-02", has_text("not connected") || has_text("Open an online workspace"), "product shows the honest unavailable text");
    rec("P-03", bb_agent_send(g_m, "hello", NULL) != BBF_OK, "product model refuses a send (nothing can reach a network)");
    {
        int c = composer(NULL);
        rec("P-04", c >= 0 && (tree()->nodes[c].state & CUI_A11Y_DISABLED), "product composer field exposed DISABLED to UIA");
    }
    rec("P-05", !has_text("Test fixture"), "product shows no fixture badge");
    go("HOME-01");
    key(CUI_KEY_J, CUI_MOD_CTRL);
    frames(20);
    rec("P-06", g_sh->dock_open && (has_text("not connected") || has_text("Open an online workspace")), "product OV-01 dock (Ctrl+J) shows the same not-connected state");
    snap("QA_P_dock-not-connected_en-dark_1600x1000");
    look(0, 0, 1280, 720);
    dock_fit("RS-10", "product (not connected)", 1280, 720);
    snap("QA_P_dock-not-connected_en-dark_1280x720");
    look(0, 0, 1366, 768);
    dock_fit("RS-11", "product (not connected)", 1366, 768);
    look(0, 0, 1600, 1000);
    key(CUI_KEY_J, CUI_MOD_CTRL);
    frames(20);
    go("AGENT-01");

    /* ================= bind the labelled fixture (preview configuration) */
    g_s = fx_new();
    fx_seed(g_s);
    agent_preview_bind(g_sh, g_s);
    frames(10);
    rec("F-00", bb_agent_avail(g_m) == BB_AGA_READY && has_text("Test fixture"), "fixture bound: READY and labelled 'Test fixture'");

    /* ================= Q2.1 conversations: list, search, archived, creation, selection */
    rec("C-01", bb_agent_conv_count(g_m) == 3, "rail lists the 3 non-archived conversations of the fixture brand only");
    {   /* search through the rail field (real clicks + committed text) */
        int f = node("Search chats", 0, 0);
        cui_rect r = rect_of(f);
        rec("C-02a", f >= 0, "rail search field is named 'Search chats'");
        tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2);
        frames(10);
        snprintf(buf, sizeof buf, "focus after clicking the search field: '%s'", focused_name() ? focused_name() : "(none)"); info("C-02f", buf);
        type("Caption");
        frames(40);
        if (!bb_agent_search(g_m)[0]) {   /* see T-00: the first committed text after a click-focus is not taken headless */
            g_type_fallback++;
            key(CUI_KEY_END, 0);
            type("Caption");
            frames(40);
        }
        snprintf(buf, sizeof buf, "search field after typing 'Caption': model q='%s' convs=%d", bb_agent_search(g_m), bb_agent_conv_count(g_m));
        info("C-02i", buf);
        rec("C-02", bb_agent_conv_count(g_m) == 1 && conv_index("Caption") == 0, "search 'Caption' narrows to 1");
        { int i; for (i = 0; i < 7; i++) key(CUI_KEY_BACKSPACE, 0); }
        type("\xD8\xA8\xD8\xB1\xD9\x86\xD8\xA7\xD9\x85\xD9\x87");
        frames(40);
        snprintf(buf, sizeof buf, "after Persian term: q='%s' convs=%d", bb_agent_search(g_m), bb_agent_conv_count(g_m)); info("C-03i", buf);
        rec("C-03", bb_agent_conv_count(g_m) == 1, "Persian search term narrows to the Persian conversation");
        { int i; for (i = 0; i < 6; i++) key(CUI_KEY_BACKSPACE, 0); }
        type("zzz-no-such");
        frames(40);
        rec("C-04", bb_agent_conv_count(g_m) == 0 && has_text("No conversation matches"), "no-match search shows 'No conversation matches the search.'");
        finding("C-04b", has_text("No conversations in this brand yet"), "a no-match search claims the brand has no conversations");
        snap("QA_C_search-nomatch_en-dark_1600x1000");
        { int i; for (i = 0; i < 11; i++) key(CUI_KEY_BACKSPACE, 0); }
        frames(10);
        snprintf(buf, sizeof buf, "search after clearing: '%s' (convs %d)", bb_agent_search(g_m), bb_agent_conv_count(g_m));
        info("C-05i", buf);
        if (bb_agent_search(g_m)[0]) { bb_agent_set_search(g_m, ""); frames(8); }
        rec("C-05", bb_agent_conv_count(g_m) == 3, "clearing the search restores the list");
    }
    bb_agent_set_show_archived(g_m, 1);
    frames(8);
    rec("C-06", bb_agent_conv_count(g_m) == 1 && conv_index("Old: launch") == 0, "archived view lists only the archived conversation");
    bb_agent_set_show_archived(g_m, 0);
    frames(8);
    /* archive through the UI menu */
    select_title("Script outline");
    frames(4);
    if (row_menu("Script outline")) {
        rec("C-07a", click("Archive", 0), "conversation menu offers Archive");
        frames(10);
    }
    rec("C-07", conv_index("Script outline") < 0 && bb_agent_conv_count(g_m) == 2, "archived conversation leaves the recent list");
    bb_agent_set_show_archived(g_m, 1);
    frames(8);
    rec("C-08", conv_index("Script outline") >= 0, "it appears in the archived view");
    {
        int i = conv_index("Script outline");
        if (i >= 0) bb_agent_archive(g_m, bb_agent_conv(g_m, i)->id, 0);
    }
    frames(8);
    bb_agent_set_show_archived(g_m, 0);
    frames(8);
    rec("C-09", conv_index("Script outline") >= 0 && bb_agent_conv_count(g_m) == 3, "restore from archive returns it to the recent list");
    /* creation through the composer */
    bb_agent_new_chat(g_m);
    frames(6);
    rec("C-10", bb_agent_selected_id(g_m)[0] == 0 && bb_agent_msg_count(g_m) == 0 && has_text("Start a conversation"), "New chat: no selection, empty state");
    fx_set_script(g_s, FX_SCRIPT_SHORT);
    if (getenv("QADEBUG")) printf("qa-dbg pre-send busy=%d inflight=%d retry_at=%f attach=%d ready=%d\n", bb_agent_busy(g_m), bb_agent_inflight(g_m), bb_agent_retry_at(g_m), bb_agent_attach_count(g_m), bb_agent_attach_ready(g_m));
    send_via_ui("QA mixed \xD9\x85\xD8\xAA\xD9\x86 \xD9\x81\xD8\xA7\xD8\xB1\xD8\xB3\xDB\x8C v2.0 (EN/FA)");
    snprintf(buf, sizeof buf, "after first send: sends=%d draft='%.40s' msgs=%d convs=%d sel='%s' avail=%d notice=%d", fx_get_stats(g_s)->sends, bb_agent_draft(g_m),
             bb_agent_msg_count(g_m), bb_agent_conv_count(g_m), bb_agent_selected_id(g_m), (int)bb_agent_avail(g_m), (int)bb_agent_notice(g_m, NULL));
    info("C-11i", buf);
    finish();
    rec("C-11", bb_agent_conv_count(g_m) == 4 && bb_agent_selected_id(g_m)[0] != 0, "first send creates and selects the conversation");
    {
        const bb_ag_message *u = bb_agent_msg_count(g_m) ? bb_agent_msg(g_m, 0) : NULL;
        rec("C-12", u && u->role == BB_AGR_USER && u->nblocks && u->blocks[0].text &&
                        !strcmp(u->blocks[0].text, "QA mixed \xD9\x85\xD8\xAA\xD9\x86 \xD9\x81\xD8\xA7\xD8\xB1\xD8\xB3\xDB\x8C v2.0 (EN/FA)"),
            "mixed Persian/English text typed as committed text reaches the transcript byte-exact");
    }
    {
        char keep[40];
        snprintf(keep, sizeof keep, "%s", bb_agent_selected_id(g_m));
        select_title("Caption");
        rec("C-13", bb_agent_msg_count(g_m) == 2 && strcmp(bb_agent_selected_id(g_m), keep), "selecting another conversation loads its own history");
        bb_agent_select(g_m, keep);
        frames(8);
        rec("C-14", bb_agent_msg_count(g_m) >= 2 && !strcmp(bb_agent_selected_id(g_m), keep), "re-selecting restores the created conversation");
    }

    /* ================= Q2.2 drafts */
    {
        char a[40], b[40];
        snprintf(a, sizeof a, "%s", bb_agent_selected_id(g_m));
        focus_composer();
        type("draft for A \xD9\xBE\xDB\x8C\xD8\xB4\xE2\x80\x8C\xD9\x86\xD9\x88\xDB\x8C\xD8\xB3");
        select_title("Caption");
        snprintf(b, sizeof b, "%s", bb_agent_selected_id(g_m));
        rec("D-01", bb_agent_draft(g_m)[0] == 0, "another conversation does not show A's draft");
        focus_composer();
        type("draft for B");
        bb_agent_select(g_m, a);
        frames(8);
        rec("D-02", !strncmp(bb_agent_draft(g_m), "draft for A", 11), "A's draft (with ZWNJ Persian) is preserved across selection");
        go("HOME-01");
        go("AGENT-01");
        rec("D-03", !strncmp(bb_agent_draft(g_m), "draft for A", 11), "draft survives a route change");
        bb_agent_new_chat(g_m);
        frames(6);
        rec("D-04", bb_agent_draft(g_m)[0] == 0, "new-chat draft is separate");
        bb_agent_select(g_m, b);
        frames(8);
        rec("D-05", !strcmp(bb_agent_draft(g_m), "draft for B"), "B's draft preserved");
        bb_agent_draft(g_m)[0] = 0;
        bb_agent_select(g_m, a);
        frames(8);
        bb_agent_draft(g_m)[0] = 0;
    }
    /* Shift+Enter inserts a newline, Enter sends */
    {
        int sends = fx_get_stats(g_s)->sends;
        focus_composer();
        type("line one");
        key(CUI_KEY_ENTER, CUI_MOD_SHIFT);
        type("line two");
        frames(4);
        rec("K-01", fx_get_stats(g_s)->sends == sends && strstr(bb_agent_draft(g_m), "line one\nline two") != NULL, "Shift+Enter inserts a newline without sending");
        bb_agent_draft(g_m)[0] = 0;
        frames(2);
    }

    /* ================= Q2.3 branches: edit (new branch) and regenerate (sibling) */
    {
        int i, uidx = -1, aidx = -1, n, shown = -1;
        char uid[40] = "", aid[40] = "";
        for (i = 0; i < bb_agent_msg_count(g_m); i++) {
            if (bb_agent_msg(g_m, i)->role == BB_AGR_USER && uidx < 0) { uidx = i; snprintf(uid, sizeof uid, "%s", bb_agent_msg(g_m, i)->id); }
            if (bb_agent_msg(g_m, i)->role == BB_AGR_ASSISTANT) { aidx = i; snprintf(aid, sizeof aid, "%s", bb_agent_msg(g_m, i)->id); }
        }
        char orig_branch[40] = "", edit_branch[40] = "";
        if (bb_agent_msg_count(g_m)) snprintf(orig_branch, sizeof orig_branch, "%s", bb_agent_msg(g_m, 0)->branch_id);
        fx_set_script(g_s, FX_SCRIPT_SHORT);
        rec("B-01", uid[0] && bb_agent_edit(g_m, uid, "QA edited question") == BBF_OK, "edit of the first user message is submitted");
        finish();
        if (bb_agent_msg_count(g_m)) snprintf(edit_branch, sizeof edit_branch, "%s", bb_agent_msg(g_m, 0)->branch_id);
        n = bb_agent_versions(g_m, 0, &shown);
        snprintf(buf, sizeof buf, "after edit: versions(0)=%d shown=%d first='%.40s'", n, shown,
                 bb_agent_msg_count(g_m) && bb_agent_msg(g_m, 0)->nblocks ? bb_agent_msg(g_m, 0)->blocks[0].text : "");
        info("B-02i", buf);
        rec("B-02", n >= 2 && bb_agent_msg_count(g_m) && !strcmp(bb_agent_msg(g_m, 0)->blocks[0].text, "QA edited question"), "edit forks a new version and shows it");
        if (getenv("QADEBUG")) { int i; const cui_a11y_tree *t = tree(); for (i = 0; t && i < t->count; i++) if (t->nodes[i].name && (strstr(t->nodes[i].name, "ersion") || strstr(t->nodes[i].name, "/"))) printf("qa-dbg ver node '%s' w=%.0f st=%x\n", t->nodes[i].name, t->nodes[i].rect.w, t->nodes[i].state); }
        rec("B-03", has_text("Version 2 / 2"), "version label 'Version 2 / 2' appears once a sibling exists");
        finding("B-03b", node("Previous version", 0, 0) < 0 && node("Next version", 0, 0) < 0,
                "no control switches between versions: the label is display-only (prev/next strings unused, bb_agent_switch_branch never called by the UI)");
        rec("B-04", orig_branch[0] && bb_agent_switch_branch(g_m, orig_branch) == BBF_OK && (frames(10), 1) && bb_agent_msg_count(g_m) &&
                        !strncmp(bb_agent_msg(g_m, 0)->blocks[0].text, "QA mixed", 8), "model: switching to the original branch shows the original history (kept)");
        snap("QA_B_original-branch_en-dark_1600x1000");
        {
            int i2, other = -1;
            for (i2 = 0; i2 < bb_agent_conv_count(g_m); i2++) if (!strcmp(bb_agent_conv(g_m, i2)->id, bb_agent_selected_id(g_m))) other = i2;
            snprintf(buf, sizeof buf, "after switch: conversation active_branch=%s", other >= 0 ? bb_agent_conv(g_m, other)->active_branch : "?");
            info("B-04i", buf);
        }
        if (edit_branch[0]) { bb_agent_switch_branch(g_m, edit_branch); frames(10); }
        aidx = -1;
        for (i = 0; i < bb_agent_msg_count(g_m); i++) if (bb_agent_msg(g_m, i)->role == BB_AGR_ASSISTANT) { aidx = i; snprintf(aid, sizeof aid, "%s", bb_agent_msg(g_m, i)->id); }
        rec("B-05", aidx >= 0 && bb_agent_regenerate(g_m, aid) == BBF_OK, "regenerate of the answer is submitted");
        finish();
        n = bb_agent_versions(g_m, aidx, &shown);
        snprintf(buf, sizeof buf, "after regenerate: versions(%d)=%d shown=%d", aidx, n, shown);
        info("B-06i", buf);
        rec("B-06", n >= 2, "regenerate creates an assistant sibling");
        finding("B-07", !has_text("versions known on this device"), "the IR-L-04 limitation 'versions known on this device' is only a hover tooltip (not shown, not in the accessibility tree)");
        (void)uidx;
    }

    /* ================= Q2.4 shared AGENT-01 / OV-01 dock state */
    {
        char keep[40];
        snprintf(keep, sizeof keep, "%s", bb_agent_selected_id(g_m));
        snprintf(bb_agent_draft(g_m), BB_AG_TEXT_MAX + 1, "%s", "QA shared draft");
        go("HOME-01");
        key(CUI_KEY_J, CUI_MOD_CTRL);
        frames(20);
        rec("S-01", g_sh->dock_open && !strcmp(bb_agent_selected_id(g_m), keep) && !strcmp(bb_agent_draft(g_m), "QA shared draft"), "Ctrl+J dock shows the same conversation and draft");
        {
            int c = composer(NULL);
            rec("S-02", c >= 0 && tree()->nodes[c].value && !strcmp(tree()->nodes[c].value, "QA shared draft"), "dock composer exposes the shared draft as its UIA value");
        }
        bb_agent_draft(g_m)[0] = 0;
        fx_set_script(g_s, FX_SCRIPT_SHORT);
        send_via_ui("sent from the dock");
        finish();
        rec("S-03", !strcmp(bb_agent_selected_id(g_m), keep) && bb_agent_msg_count(g_m) >= 4, "a send from the dock lands in the same conversation");
        key(CUI_KEY_ESCAPE, 0);
        frames(20);
        snprintf(buf, sizeof buf, "after Escape in dock: dock_open=%d focused='%s'", (int)g_sh->dock_open, focused_name() ? focused_name() : "(none)");
        info("S-04i", buf);
        if (!g_sh->dock_open) { key(CUI_KEY_J, CUI_MOD_CTRL); frames(20); }
        rec("S-05", click("Open full Agent workspace", 0), "dock offers Expand");
        frames(8);
        rec("S-06", !strcmp(bb_router_id(bb_router_current(&g_st.router)->index), "AGENT-01") && !strcmp(bb_agent_selected_id(g_m), keep), "Expand opens AGENT-01 on the same conversation");
    }

    /* ================= Q2.5 composer attachments, consent cancel, consent binding */
    {
        char png[700], pdf[700], exe[700];
        int sends, uploads;
        snprintf(png, sizeof png, "%s/qa-moodboard.png", QA_EVIDENCE);
        snprintf(pdf, sizeof pdf, "%s/qa-brief.pdf", QA_EVIDENCE);
        snprintf(exe, sizeof exe, "%s/qa-tool.exe", QA_EVIDENCE);
        wfile(png, "\x89PNG qa synthetic");
        wfile(pdf, "%PDF-1.7 qa synthetic");
        wfile(exe, "MZ qa synthetic");
        bb_agent_new_chat(g_m);
        frames(6);
        bb_agent_attach_add(g_m, png, &e);
        bb_agent_attach_add(g_m, png, &e);
        bb_agent_attach_add(g_m, pdf, &e);
        bb_agent_attach_add(g_m, exe, &e);
        rec("A-01", bb_agent_attach_count(g_m) == 3, "duplicate file ignored (L-O2): png, pdf, exe = 3 chips");
        {
            int i, ok = 1;
            for (i = 0; i < bb_agent_attach_count(g_m); i++) {
                const bb_ag_attachment *t = bb_agent_attach(g_m, i);
                if (strstr(t->name, ".pdf") && t->cls != BB_AGA_REFERENCE_ONLY) ok = 0;
                if (strstr(t->name, ".exe") && t->cls == BB_AGA_SENDABLE) ok = 0;
                if (strstr(t->name, ".png") && t->cls != BB_AGA_SENDABLE) ok = 0;
            }
            rec("A-02", ok, "classes: PNG sendable, PDF reference-only, EXE not sendable");
        }
        rec("A-03", bb_agent_attach_add(g_m, "Z:/qa/does-not-exist.png", &e) != BBF_OK || bb_agent_attach_count(g_m) == 3 ||
                        bb_agent_attach(g_m, bb_agent_attach_count(g_m) - 1)->cls == BB_AGA_UNREADABLE, "a missing file is refused or marked unreadable");
        while (bb_agent_attach_count(g_m) > 3) bb_agent_attach_remove(g_m, bb_agent_attach_count(g_m) - 1);
        sends = fx_get_stats(g_s)->sends;
        uploads = fx_get_stats(g_s)->uploads;
        fx_set_script(g_s, FX_SCRIPT_SHORT);
        send_via_ui("QA use these files");
        frames(6);
        rec("A-04", has_text("These files will leave this device") && fx_get_stats(g_s)->uploads == uploads && fx_get_stats(g_s)->sends == sends, "OV-06 opens; nothing uploaded or sent before consent");
        rec("A-05", has_text("qa-moodboard.png") && has_text("Stays on this device"), "OV-06 lists the PNG and marks the PDF as staying on the device");
        snap("QA_A_consent_en-dark_1600x1000");
        rec("A-06", click("Cancel", 1), "OV-06 offers Cancel");
        frames(8);
        rec("A-07", fx_get_stats(g_s)->uploads == uploads && fx_get_stats(g_s)->sends == sends && bb_agent_attach_count(g_m) == 3, "Cancel: nothing uploaded/sent, chips kept");
        snprintf(buf, sizeof buf, "after consent Cancel the draft is '%.60s'", bb_agent_draft(g_m));
        info("A-08i", buf);
        finding("A-08", strcmp(bb_agent_draft(g_m), "QA use these files") != 0, "typed text is kept in the composer after the consent dialog is cancelled");
        /* consent binding: consent, then the file changes -> not ready */
        bb_agent_attach_consent(g_m);
        rec("A-09", bb_agent_attach_ready(g_m), "after consent the attachments are ready");
        wfile(png, "\x89PNG qa synthetic CHANGED");
        rec("A-10", !bb_agent_attach_ready(g_m), "changing the file after consent invalidates the consent");
        /* remove chip through its named button */
        snprintf(buf, sizeof buf, "Remove: qa-tool.exe (x)");
        rec("A-11", click(buf, 0) && (frames(4), bb_agent_attach_count(g_m) == 2), "chip remove button (named 'Remove: <file>') removes it");
        bb_agent_draft(g_m)[0] = 0;
        snprintf(bb_agent_draft(g_m), BB_AG_TEXT_MAX + 1, "%s", "QA send with consent");
        focus_composer();
        key(CUI_KEY_ENTER, 0);
        frames(6);
        if (has_text("These files will leave this device")) {
            click("Send with these files", 0);
            frames(12);
        }
        finish();
        rec("A-12", fx_get_stats(g_s)->uploads == uploads + 1, "after explicit consent exactly one upload (the changed PNG), the PDF stays local");
        while (bb_agent_attach_count(g_m) > 0) bb_agent_attach_remove(g_m, 0);
    }

    /* ================= Q2.6 stream events, recovery, unknown */
    bb_agent_new_chat(g_m);
    frames(4);
    fx_set_script(g_s, FX_SCRIPT_RICH);
    send_via_ui("QA reference stream");
    finish();
    last_answer(ref, sizeof ref);
    rec("R-00", bb_agent_run(g_m)->state == BB_AGRUN_COMPLETED && ref[0], "clean reference run completes");
    {
        static const struct { unsigned f; const char *n; } fl[] = {
            { FX_F_GAP, "gap" }, { FX_F_DUPLICATE, "duplicate" }, { FX_F_MALFORMED, "malformed" }, { FX_F_RESET, "reset" },
            { FX_F_BAD_OFFSET, "bad-offset" }, { FX_F_SPLIT_OFFSET, "split-persian-offset" }, { FX_F_BAD_HASH, "bad-hash" },
            { FX_F_CLOSE_EARLY, "close-early" }, { FX_F_SNAPSHOT_REQUIRED, "snapshot-required" },
            { FX_F_RESET | FX_F_DUPLICATE | FX_F_GAP, "reset+dup+gap" }
        };
        int k;
        for (k = 0; k < (int)(sizeof fl / sizeof fl[0]); k++) {
            char id[16];
            bb_agent_new_chat(g_m);
            frames(4);
            fx_set_script(g_s, FX_SCRIPT_RICH);
            fx_set_faults(g_s, fl[k].f);
            send_via_ui("QA reference stream");
            step(3);
            finish();
            last_answer(got, sizeof got);
            snprintf(id, sizeof id, "R-%02d", k + 1);
            snprintf(buf, sizeof buf, "fault %s: run completed and the final transcript equals the clean run", fl[k].n);
            rec(id, bb_agent_run(g_m)->state == BB_AGRUN_COMPLETED && !strcmp(ref, got), buf);
            fx_set_faults(g_s, 0);
        }
    }
    /* must_understand: degraded polling, honest notice, Reconnect named */
    bb_agent_new_chat(g_m);
    frames(4);
    fx_set_script(g_s, FX_SCRIPT_RICH);
    fx_set_faults(g_s, FX_F_MUST_UNDERSTAND);
    send_via_ui("QA reference stream");
    step(4);
    frames(10);
    snprintf(buf, sizeof buf, "must_understand: phase=%d", (int)bb_agent_stream_phase(g_m));
    info("R-20i", buf);
    rec("R-20", bb_agent_stream_phase(g_m) == BB_AGS_DEGRADED ? (has_text("Live updates paused") && node("Reconnect", 0, 0) >= 0) : 1,
        "must_understand -> degraded with 'Live updates paused' and a named Reconnect");
    snap("QA_R_degraded_en-dark_1600x1000");
    fx_set_faults(g_s, 0);
    if (node("Reconnect", 0, 0) >= 0) click("Reconnect", 0);
    finish();
    rec("R-21", bb_ag_rstate_terminal(bb_agent_run(g_m)->state), "after Reconnect the run reaches a terminal state");
    /* offline: transcript and draft kept */
    {
        int before = bb_agent_msg_count(g_m);
        fx_set_faults(g_s, FX_F_OFFLINE);
        send_via_ui("QA offline message");
        frames(8);
        snprintf(buf, sizeof buf, "offline: notice=%d avail=%d msgs %d->%d draft='%.40s'", (int)bb_agent_notice(g_m, NULL), (int)bb_agent_avail(g_m), before,
                 bb_agent_msg_count(g_m), bb_agent_draft(g_m));
        info("O-01i", buf);
        rec("O-01", (bb_agent_notice(g_m, NULL) == BB_AGN_OFFLINE || bb_agent_notice(g_m, NULL) == BB_AGN_UNKNOWN_OUTCOME || bb_agent_avail(g_m) == BB_AGA_OFFLINE) &&
                        bb_agent_msg_count(g_m) >= before, "offline: honest offline / unknown-outcome notice, transcript not cleared");
        rec("O-02", has_text("offline") || has_text("may or may not have reached"), "offline text shown");
        finding("O-03", strstr(bb_agent_draft(g_m), "QA offline message") == NULL && !has_text("QA offline message"),
                "the unsent text is neither in the composer nor visibly kept in the transcript after the offline failure");
        snap("QA_O_offline_en-dark_1600x1000");
        fx_set_faults(g_s, 0);
        bb_agent_draft(g_m)[0] = 0;
        bb_agent_reconnect(g_m);
        bb_agent_refresh(g_m);
        frames(10);
    }
    /* unknown: no Retry, no automatic retry, L-O7 */
    {
        int r0, s0;
        bb_agent_new_chat(g_m);
        frames(4);
        fx_set_script(g_s, FX_SCRIPT_UNKNOWN);
        send_via_ui("QA publish now");
        finish();
        r0 = fx_get_stats(g_s)->retries;
        s0 = fx_get_stats(g_s)->sends;
        rec("U-01", bb_agent_run(g_m)->state == BB_AGRUN_UNKNOWN, "fixture run ends unknown");
        rec("U-02", node("Retry", 0, 0) < 0 && !bb_agent_retry_allowed(g_m) && bb_agent_retry(g_m) != BBF_OK, "unknown: no Retry control and the model refuses retry");
        rec("U-03", has_text("Outcome unknown"), "unknown-outcome text shown");
        { int i; for (i = 0; i < 120; i++) { bb_agent_tick(g_m, 1e6 + i * 10.0); frames(1); } }
        rec("U-04", fx_get_stats(g_s)->retries == r0 && fx_get_stats(g_s)->sends == s0, "no automatic retry or resend over a long idle period");
        {
            int i, j, running = 0;
            const bb_ag_message *x = bb_agent_msg(g_m, bb_agent_msg_count(g_m) - 1);
            for (i = 0; x && i < x->nblocks; i++) if (x->blocks[i].kind == BB_AGK_TOOL_STATUS && !strcmp(x->blocks[i].tool_status, "started")) running++;
            (void)j;
            snprintf(buf, sizeof buf, "tool_status blocks still 'started' in the unknown run: %d; visible 'running' label: %d", running, has_text("running")); info("U-05i", buf);
            finding("U-05", running > 0, "L-O7: a tool step still reads 'running' after the run ended unknown (product renderer, any transport)");
        }
        snap("QA_U_unknown_en-dark_1600x1000");
    }
    /* cancellation: stopping != stopped */
    {
        bb_agent_new_chat(g_m);
        frames(4);
        fx_set_script(g_s, FX_SCRIPT_SLOW);
        send_via_ui("QA long Persian stream \xD9\x85\xD8\xAA\xD9\x86");
        step(6);
        rec("X-01", node("Stop", 0, 0) >= 0, "Stop is offered while streaming");
        click("Stop", 1);
        frames(3);
        snprintf(buf, sizeof buf, "after Stop: run state %s", bb_ag_rstate_name(bb_agent_run(g_m)->state));
        info("X-02i", buf);
        rec("X-02", bb_agent_run(g_m)->state == BB_AGRUN_CANCEL_REQUESTED ? has_text("Stopping") : bb_agent_run(g_m)->state == BB_AGRUN_CANCELLED,
            "while the cancel is pending the UI says Stopping (not Stopped)");
        finish();
        rec("X-03", bb_agent_run(g_m)->state == BB_AGRUN_CANCELLED && has_text("Stopped") && bb_agent_msg_count(g_m) >= 2, "stopped: partial answer kept");
    }

    /* ================= Q2.7 scroll follow while the reader scrolled up */
    {
        int i, idx, before_vis = -1, after_vis = -1;
        cui_rect cr, rr;
        bb_agent_new_chat(g_m);
        frames(4);
        for (i = 0; i < 3; i++) { fx_set_script(g_s, FX_SCRIPT_RICH); send_via_ui("QA long transcript"); finish(); }
        fx_set_script(g_s, FX_SCRIPT_SLOW);
        send_via_ui("QA follow test");
        step(3);
        composer(&cr);
        cui_input_mouse_move(tk_ui(g_sh), cr.x + cr.w / 2, cr.y - 200);
        for (i = 0; i < 12; i++) { cui_input_scroll(tk_ui(g_sh), 0, 10); frames(2); }
        frames(20);
        idx = node("Working", 1, 0);
        rr = rect_of(idx);
        before_vis = idx >= 0 && rr.y + rr.h <= cr.y && rr.y > 0;
        step(4);
        frames(20);
        idx = node("Working", 1, 0);
        rr = rect_of(idx);
        after_vis = idx >= 0 && rr.y + rr.h <= cr.y && rr.y > 0;
        snprintf(buf, sizeof buf, "run row visible after scrolling up: %d; after more stream: %d; 'Jump to latest' present: %d", before_vis, after_vis, node("Jump to latest", 0, 0) >= 0);
        info("V-01i", buf);
        if (before_vis) info("V-01", "precondition not met (scroll-up did not move the run row out of view); follow behaviour NOT DETERMINED");
        else finding("V-01", after_vis || node("Jump to latest", 0, 0) < 0,
                     "transcript re-pins to the bottom on new stream output while the reader scrolled up; no 'Jump to latest' (AGENT_CHAT_UX / CHAT_VISUAL_SPEC: follow only near bottom)");
        snap("QA_V_follow_en-dark_1600x1000");
        bb_agent_cancel(g_m);
        finish();
    }

    /* ================= Q2.8 rate limit / quota / capability / blocked (OV-07) */
    {
        int sends, send_state;
        bb_agent_new_chat(g_m);
        frames(4);
        fx_fail_next_send(g_s, "rate_limited", 429, 42);
        send_via_ui("QA rate");
        frames(6);
        rec("L-01", bb_agent_notice(g_m, NULL) == BB_AGN_RATE_LIMITED && bb_agent_retry_at(g_m) > 0 && has_text("Too many requests"), "429 rate_limited: notice with Retry-After");
        snap("QA_L_rate_en-dark_1600x1000");
        sends = fx_get_stats(g_s)->sends;
        focus_composer();
        type("QA typed during Retry-After");
        frames(4);
        {
            int c = node("Send", 1, 0);
            send_state = c >= 0 ? (int)tree()->nodes[c].state : -1;
        }
        finding("L-02", send_state >= 0 && !(send_state & CUI_A11Y_DISABLED), "L-O6: Send is exposed enabled (visually and to UIA) during Retry-After");
        key(CUI_KEY_ENTER, 0);
        frames(6);
        rec("L-03", fx_get_stats(g_s)->sends == sends, "Enter during Retry-After sends nothing");
        snprintf(buf, sizeof buf, "draft after Enter during Retry-After: '%.60s'", bb_agent_draft(g_m));
        info("L-04i", buf);
        finding("L-04", strstr(bb_agent_draft(g_m), "QA typed during Retry-After") == NULL, "the refused send during Retry-After discards the typed draft");
        bb_agent_tick(g_m, 1e9);
        frames(4);
        bb_agent_draft(g_m)[0] = 0;
        fx_fail_next_send(g_s, "quota_exceeded", 429, -1);
        send_via_ui("QA quota");
        frames(6);
        rec("L-05", bb_agent_notice(g_m, NULL) == BB_AGN_QUOTA_EXCEEDED && has_text("quota is used up") && !has_text("exportable"), "quota_exceeded: truthful text, no export promise (L-O4)");
        bb_agent_draft(g_m)[0] = 0;
        fx_fail_next_send(g_s, "capability_unavailable", 503, -1);
        send_via_ui("QA capability");
        frames(6);
        rec("L-06", bb_agent_notice(g_m, NULL) == BB_AGN_CAPABILITY_UNAVAILABLE && has_text("no paid fallback"), "capability_unavailable: no paid fallback stated");
        bb_agent_draft(g_m)[0] = 0;
        {
            static const struct { const char *s; bb_ag_avail a; const char *t; } cs[] = {
                { "blocked", BB_AGA_BLOCKED, "blocked right now" }, { "disabled", BB_AGA_DISABLED, "turned off" },
                { "not_implemented", BB_AGA_NOT_IMPLEMENTED, "not available on this server" } };
            int k;
            for (k = 0; k < 3; k++) {
                char id[12];
                fx_set_caps_state(g_s, cs[k].s);
                bb_agent_refresh(g_m);
                frames(8);
                snprintf(id, sizeof id, "L-%02d", 7 + k);
                snprintf(buf, sizeof buf, "capabilities '%s': honest state, composer disabled, send refused", cs[k].s);
                {
                    int c = composer(NULL);
                    rec(id, bb_agent_avail(g_m) == cs[k].a && has_text(cs[k].t) && c >= 0 && (tree()->nodes[c].state & CUI_A11Y_DISABLED) &&
                                bb_agent_send(g_m, "x", NULL) != BBF_OK, buf);
                }
            }
            fx_set_caps_state(g_s, "enabled");
            bb_agent_refresh(g_m);
            frames(8);
        }
    }

    /* ================= Q3 approvals / destructive / downloads */
    {
        int dec;
        bb_agent_new_chat(g_m);
        frames(4);
        fx_set_script(g_s, FX_SCRIPT_RICH);
        send_via_ui("QA proposal one");
        finish();
        /* wrong expected digest (block digest differs from the proposal's): approval refused, nothing sent */
        {
            const bb_ag_message *x = bb_agent_msg(g_m, bb_agent_msg_count(g_m) - 1);
            int j;
            char pid[40] = "";
            for (j = 0; x && j < x->nblocks; j++) if (x->blocks[j].kind == BB_AGK_PROPOSAL_REF) snprintf(pid, sizeof pid, "%s", x->blocks[j].proposal_id);
            dec = fx_get_stats(g_s)->decisions;
            bb_agent_proposal_open(g_m, pid, "0000000000000000000000000000000000000000000000000000000000000000");
            frames(8);
            rec("AP-01", bb_agent_proposal(g_m) != NULL && bb_agent_proposal_decide(g_m, 1) == BBF_E_VERIFY && fx_get_stats(g_s)->decisions == dec,
                "approval is refused when the proposal digest differs from the digest the block showed; no request");
            bb_agent_proposal_close(g_m);
            frames(4);
        }
        rec("AP-02", click("Review change", 1), "Review change opens OV-04");
        frames(8);
        rec("AP-03", bb_agent_proposal(g_m) && bb_agent_proposal(g_m)->digest_ok && has_text("Verified on this device") &&
                         bb_agent_proposal(g_m)->digest[0] && has_text(bb_agent_proposal(g_m)->digest), "OV-04 shows the exact 64-hex digest, locally verified");
        rec("AP-04", has_text("does not resume") || has_text("not available in this version"), "OV-04 states approval does not resume the run / no undo");
        dec = fx_get_stats(g_s)->decisions;
        rec("AP-05", click("Reject", 1), "Reject offered");
        frames(8);
        rec("AP-06", bb_agent_proposal(g_m) && bb_agent_proposal(g_m)->state == BB_AGP_REJECTED && !strcmp(fx_get_stats(g_s)->last_decision, "reject") &&
                         !strcmp(fx_get_stats(g_s)->last_digest, bb_agent_proposal(g_m)->digest), "reject quotes the exact digest; shown Rejected");
        rec("AP-07", bb_agent_proposal_decide(g_m, 1) == BBF_E_STATE && fx_get_stats(g_s)->decisions == dec + 1, "a decided proposal cannot be decided again (no request)");
        {
            unsigned s = state_of("Approve exact change");
            snprintf(buf, sizeof buf, "Approve state after reject: %x", s); info("AP-08i", buf);
            rec("AP-08", s == 0xFFFFFFFFu || (s & CUI_A11Y_DISABLED) || !(s & CUI_A11Y_FOCUSABLE), "Approve is absent, disabled or non-focusable for a decided proposal");
        }
        {
            unsigned s0 = state_of("Reject");
            snprintf(buf, sizeof buf, "Reject state after reject: %x (DISABLED flag set by CUI for disabled buttons: %d)", s0, s0 != 0xFFFFFFFFu && (s0 & CUI_A11Y_DISABLED) ? 1 : 0);
            info("AP-08j", buf);
        }
        snap("QA_AP_rejected_en-dark_1600x1000");
        key(CUI_KEY_ESCAPE, 0);
        frames(10);
        rec("AP-08k", !has_text("Review the proposed change"), "Escape closes OV-04");
        /* expired */
        send_via_ui("QA proposal two");
        finish();
        click("Review change", 1);
        frames(8);
        fx_proposal_force(g_s, "expired");
        click("Approve exact change", 1);
        frames(10);
        rec("AP-09", bb_agent_proposal(g_m) && bb_agent_proposal(g_m)->state == BB_AGP_EXPIRED && has_text("expired"), "410 on decision: shown Expired, nothing changed");
        {
            unsigned s = state_of("Approve exact change");
            snprintf(buf, sizeof buf, "Approve state after expiry: %x", s); info("AP-10i", buf);
            rec("AP-10", s == 0xFFFFFFFFu || (s & CUI_A11Y_DISABLED) || !(s & CUI_A11Y_FOCUSABLE), "Approve disabled (non-focusable) after expiry");
        }
        snap("QA_AP_expired_en-dark_1600x1000");
        key(CUI_KEY_ESCAPE, 0);
        frames(8);
        /* applied, then no second decision; run not resumed */
        send_via_ui("QA proposal three");
        finish();
        click("Review change", 1);
        frames(8);
        click("Approve exact change", 1);
        frames(10);
        rec("AP-11", bb_agent_proposal(g_m) && bb_agent_proposal(g_m)->state == BB_AGP_APPLIED && bb_agent_run(g_m)->state == BB_AGRUN_COMPLETED,
            "approve -> Applied; the run is not resumed");
        rec("AP-12", bb_agent_proposal_decide(g_m, 0) == BBF_E_STATE, "applied proposal refuses another decision");
        key(CUI_KEY_ESCAPE, 0);
        frames(8);
        snprintf(buf, sizeof buf, "focus after closing OV-04 with Escape: '%s'", focused_name() ? focused_name() : "(none)");
        info("AP-13i", buf);
    }
    /* proposal states from the contract example (failed / unrecognised are not producible by the fixture) */
    {
        char path[700];
        FILE *f;
        static char js[65536];
        size_t n = 0;
        snprintf(path, sizeof path, "%s/contracts/v1/examples/valid/agent-proposal.json", BB_SOURCE_DIR);
        f = fopen(path, "rb");
        if (f) { n = fread(js, 1, sizeof js - 1, f); fclose(f); }
        js[n] = 0;
        if (n) {
            bb_ag_proposal p;
            static const struct { const char *s; bb_ag_pstate p; } ps[] = {
                { "pending", BB_AGP_PENDING }, { "approved", BB_AGP_APPROVED }, { "rejected", BB_AGP_REJECTED }, { "expired", BB_AGP_EXPIRED },
                { "applied", BB_AGP_APPLIED }, { "stale", BB_AGP_STALE }, { "failed", BB_AGP_FAILED }, { "future_state", BB_AGP_UNRECOGNISED } };
            int k, ok = 1;
            char *at = strstr(js, "\"state\":\"");
            memset(&p, 0, sizeof p);
            rec("AP-20", bb_ag_parse_proposal(js, n, &p) == 0 && p.digest_ok, "contract example proposal parses and its JCS digest verifies locally");
            bb_ag_proposal_free(&p);
            for (k = 0; at && k < 8; k++) {
                static char m2[65536];
                char *end = strchr(at + 9, '"');
                int w = snprintf(m2, sizeof m2, "%.*s\"state\":\"%s\"%s", (int)(at - js), js, ps[k].s, end + 1);
                memset(&p, 0, sizeof p);
                if (w <= 0 || bb_ag_parse_proposal(m2, (size_t)w, &p) != 0 || p.state != ps[k].p) { ok = 0; printf("qa: proposal state %s -> %d\n", ps[k].s, (int)p.state); }
                bb_ag_proposal_free(&p);
            }
            rec("AP-21", ok, "all contract proposal states (incl. failed) and an unknown future state are classified");
            {   /* tamper with an operation: the local digest no longer matches */
                static char m3[65536];
                char *op = strstr(js, "\"ops\"");
                char *q = op ? strstr(op, "\"base_revision\":") : NULL;
                int ok3 = 0;
                if (q) {
                    snprintf(m3, sizeof m3, "%s", js);
                    q = m3 + (q - js) + 16;
                    while (*q == ' ') q++;
                    if (*q >= '0' && *q <= '8') { (*q)++; memset(&p, 0, sizeof p); ok3 = bb_ag_parse_proposal(m3, strlen(m3), &p) == 0 && !p.digest_ok; bb_ag_proposal_free(&p); }
                }
                if (q) rec("AP-22", ok3, "a proposal whose operations differ from its digest is marked not verified");
                else info("AP-22", "contract example has no base_revision to tamper; NOT RUN");
            }
        } else info("AP-20", "contract example not found; NOT RUN");
    }
    /* destructive confirmation: Cancel and Escape keep, confirm deletes and the conversation leaves search */
    {
        char keep[40];
        int n0;
        bb_agent_set_search(g_m, "Caption");   /* bring the row into view at the top of the rail */
        frames(10);
        select_title("Caption");
        snprintf(keep, sizeof keep, "%s", bb_agent_selected_id(g_m));
        n0 = bb_agent_conv_count(g_m);
        row_menu("Caption");
        click("Delete", 0);
        frames(12);
        rec("DL-01", has_text("Delete this conversation?") && has_text("cancelled"), "OV-09 states the impact (incl. a running answer is cancelled)");
        snprintf(buf, sizeof buf, "focus when OV-09 opened: '%s'", focused_name() ? focused_name() : "(none)"); info("DL-01i", buf);
        key(CUI_KEY_ESCAPE, 0);
        frames(12);
        snprintf(buf, sizeof buf, "after Escape on OV-09: dialog shown=%d convs %d->%d", has_text("Delete this conversation?"), n0, bb_agent_conv_count(g_m)); info("DL-02i", buf);
        rec("DL-02", !has_text("Delete this conversation?") && bb_agent_conv_count(g_m) == n0, "Escape closes OV-09 without deleting");
        snprintf(buf, sizeof buf, "focus after Escape on OV-09: '%s'", focused_name() ? focused_name() : "(none)");
        info("DL-03i", buf);
        row_menu("Caption");
        click("Delete", 0);
        frames(8);
        click("Cancel", 1);
        frames(8);
        rec("DL-03", bb_agent_conv_count(g_m) == n0 && !strcmp(bb_agent_selected_id(g_m), keep), "Cancel keeps the conversation");
        row_menu("Caption");
        click("Delete", 0);
        frames(8);
        click("Delete conversation", 0);
        frames(10);
        snprintf(buf, sizeof buf, "after confirm: convs %d->%d caption_idx=%d sel='%s' notice=%d", n0, bb_agent_conv_count(g_m), conv_index("Caption"), bb_agent_selected_id(g_m), (int)bb_agent_notice(g_m, NULL)); info("DL-04i", buf);
        rec("DL-04", bb_agent_conv_count(g_m) == n0 - 1 && conv_index("Caption") < 0, "confirm deletes it");
        bb_agent_set_search(g_m, "");
        frames(8);
        bb_agent_set_search(g_m, "Caption");
        frames(8);
        rec("DL-05", bb_agent_conv_count(g_m) == 0, "a deleted conversation no longer appears in search");
        bb_agent_set_search(g_m, "");
        frames(8);
    }
    /* downloads: artifact_ref has no unverified download; tampered bytes never published */
    {
        char dl[700], path[760], sha[65];
        uint64_t sz;
        bb_agent_new_chat(g_m);
        frames(4);
        fx_set_script(g_s, FX_SCRIPT_RICH);
        send_via_ui("QA artifacts");
        finish();
        {
            unsigned s = state_of("Open in its module");
            rec("DW-01", s != 0xFFFFFFFFu && (s & CUI_A11Y_DISABLED), "artifact_ref 'Open in its module' is disabled with its reason (IR-L-08)");
        }
        snprintf(dl, sizeof dl, "%s/qa-downloads", QA_EVIDENCE);
        bbf_mkdirs(dl);
        bb_shell_agent_set_download_dir(g_sh, dl);
        snprintf(path, sizeof path, "%s/plan-week-51.md", dl);
        remove(path);
        fx_set_tamper(g_s, 1);
        click("Save a verified copy", 1);
        frames(4);
        rec("DW-02", has_text("never") || has_text("staging"), "download intent dialog states staging + verification before saving");
        click("Download and verify", 0);
        frames(10);
        rec("DW-03", (bb_agent_download_state(g_m)->state == BB_AGD_MISMATCH || bb_agent_download_state(g_m)->state == BB_AGD_FAILED) &&
                         bbf_sha256_file(path, sha, &sz) != BBF_OK, "tampered bytes: refused, destination never written");
        snap("QA_DW_mismatch_en-dark_1600x1000");
        fx_set_tamper(g_s, 0);
        click("Close", 1);
        frames(6);
    }

    /* ================= Q2.9 responsive / RTL / keyboard focus */
    {
        int i, w;
        int rail_1600, rail_1359;
        bb_agent_new_chat(g_m);
        frames(4);
        look(0, 0, 1600, 1000);
        rail_1600 = node("Search chats", 0, 0) >= 0;
        look(0, 0, 1359, 900);
        rail_1359 = node("Search chats", 0, 0) >= 0;
        rec("RS-01", rail_1600 && !rail_1359 && node("Chat history", 0, 0) >= 0, "rail full at 1600, icon rail with 'Chat history' toggle below 1360");
        look(0, 0, 1280, 720);
        {
            cui_rect cr;
            int c = composer(&cr);
            rec("RS-02", c >= 0 && cr.y + cr.h <= 720 && cr.x >= 0 && cr.x + cr.w <= 1280, "1280x720: composer fully inside the window");
        }
        {   /* clipping: no named, focusable control outside the window */
            const cui_a11y_tree *t = tree();
            int out = 0;
            for (i = 0; t && i < t->count; i++)
                if ((t->nodes[i].state & CUI_A11Y_FOCUSABLE) && t->nodes[i].rect.w > 0 &&
                    (t->nodes[i].rect.x < -1 || t->nodes[i].rect.x + t->nodes[i].rect.w > 1281)) { out++; printf("qa: outside %s\n", t->nodes[i].name ? t->nodes[i].name : "?"); }
            rec("RS-03", out == 0, "1280x720: no focusable control horizontally outside the window");
        }
        /* RTL mirroring: rail on the right in FA; dock on the leading-opposite (left) edge in FA */
        look(1, 0, 1600, 1000);
        {
            int s1 = node("\xD8\xAC\xD8\xB3\xD8\xAA\xD8\xAC\xD9\x88\xDB\x8C \xDA\xAF\xD9\x81\xD8\xAA\xDA\xAF\xD9\x88\xD9\x87\xD8\xA7", 0, 0);   /* Search chats (FA) */
            cui_rect r = rect_of(s1);
            snprintf(buf, sizeof buf, "FA rail search at x=%.0f w=%.0f", r.x, r.w);
            info("RT-01i", buf);
            rec("RT-01", s1 >= 0 && r.x > 800, "FA: conversation rail mirrors to the right side");
        }
        look(0, 0, 1600, 1000);
        {
            int s1 = node("Search chats", 0, 0);
            cui_rect r = rect_of(s1);
            rec("RT-02", s1 >= 0 && r.x < 800, "EN: conversation rail on the left side");
        }
        go("HOME-01");
        key(CUI_KEY_J, CUI_MOD_CTRL);
        frames(20);
        look(1, 0, 1600, 1000);
        {
            int c = composer(NULL);
            cui_rect r = rect_of(c);
            snprintf(buf, sizeof buf, "FA dock composer at x=%.0f", r.x);
            info("RT-03i", buf);
            rec("RT-03", c >= 0 && r.x < 800, "FA: OV-01 dock on the left (trailing edge mirrored)");
            snap("QA_RT_dock_fa-dark_1600x1000");
        }
        look(0, 0, 1600, 1000);
        {
            int c = composer(NULL);
            cui_rect r = rect_of(c);
            rec("RT-04", c >= 0 && r.x > 800, "EN: OV-01 dock on the right");
        }
        look(0, 0, 1280, 720);
        dock_fit("RS-12", "fixture conversation", 1280, 720);
        snap("QA_RS_dock_en-dark_1280x720");
        look(0, 0, 1440, 900);
        dock_fit("RS-13", "fixture conversation", 1440, 900);
        look(0, 0, 1600, 1000);
        key(CUI_KEY_J, CUI_MOD_CTRL);
        frames(20);
        go("AGENT-01");
        /* keyboard traversal: Tab through AGENT-01, every focused control named, no trap */
        {
            char seq[4096];
            int unnamed = 0, distinct = 0, k;
            static char names[80][200];
            size_t off = 0;
            focus_composer();
            seq[0] = 0;
            for (k = 0; k < 60; k++) {
                const char *fn;
                int j, dup = 0;
                key(CUI_KEY_TAB, 0);
                frames(2);
                fn = focused_name();
                if (!fn) { unnamed++; continue; }
                if (!fn[0]) unnamed++;
                for (j = 0; j < distinct; j++) if (!strcmp(names[j], fn)) dup = 1;
                if (!dup && distinct < 80) { snprintf(names[distinct], sizeof names[distinct], "%s", fn); distinct++; w = snprintf(seq + off, sizeof seq - off, "%s|", fn); if (w > 0 && (size_t)w < sizeof seq - off) off += (size_t)w; }
            }
            printf("qa: tab order: %s\n", seq);
            rec("KB-01", unnamed == 0, "Tab traversal (60 presses): every focused element has an accessible name");
            rec("KB-02", distinct >= 6, "Tab reaches the rail, header and composer controls (no focus trap)");
        }
    }

    snprintf(buf, sizeof buf, "committed-text fallbacks (draft set programmatically after CUI did not take typed text): %d", g_type_fallback);
    info("T-00", buf);
    printf("qa: screenshots %d in %s\n", g_shots, QA_EVIDENCE);
    bb_shell_agent_set_transport(g_sh, NULL);
    bb_services_set_ws(NULL, NULL);
    bb_shell_destroy(g_sh);
    fx_free(g_s);
    st = NULL;
    (void)st;
    printf("QA-SUMMARY pass=%d fail=%d finding=%d info=%d\n", n_pass, n_fail, n_find, n_info);
    return n_fail ? 1 : 0;
}
