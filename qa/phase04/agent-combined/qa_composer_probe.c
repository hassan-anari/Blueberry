/* PH04-AB-QA03 (E-QA probe): composer multiline / caret / selection on the real shell (labelled fixture backend). */
#include "bb_ui_testkit.h"
#include "bbf_check.h"
#include "bb_agent_preview.h"
#include <stdio.h>
#include <string.h>
static bb_shell *sh; static bb_ui_state st;
static int composer(cui_rect *out) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh)); int i, b = -1;
    for (i = 0; t && i < t->count; i++)
        if ((t->nodes[i].role == CUI_A11Y_TEXTAREA || t->nodes[i].role == CUI_A11Y_EDIT) && t->nodes[i].rect.w > 200 && (b < 0 || t->nodes[i].rect.y > t->nodes[b].rect.y)) b = i;
    if (b >= 0) *out = t->nodes[b].rect; return b;
}
static void look(int fa) { bb_ui_state_set_locale(&st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN); tk_frames(sh, 10); }
static void focus_clear(void) { cui_rect r; bb_agent_draft(bb_shell_agent_model(sh))[0] = 0; tk_frames(sh, 3); composer(&r); tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2); tk_frames(sh, 2); }
static void typ(const char *s) { cui_input_text(tk_ui(sh), s); tk_frames(sh, 2); }
static void show(const char *tag) {
    const char *d = bb_agent_draft(bb_shell_agent_model(sh)); const char *p;
    printf("qa_composer %s draft='", tag); for (p = d; *p; p++) { if (*p == '\n') printf("\\n"); else putchar(*p); } printf("'\n");
}
int main(void) {
    bbf_error e; fx_server *s;
    bb_ui_state_init(&st, NULL, BBF_LOCALE_EN); st.reduce_motion = 1; st.reduce_motion_follow_os = 0;
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e); cui_a11y_enable(tk_ui(sh), true); tk_frames(sh, 3);
    bb_router_navigate_id(&st.router, "AGENT-01", NULL, 0, &e); tk_frames(sh, 4);
    s = fx_new(); fx_seed(s); agent_preview_bind(sh, s); tk_frames(sh, 8);
    for (int fa = 0; fa < 2; fa++) {
        look(fa);
        focus_clear(); typ("abc"); tk_key(sh, CUI_KEY_ENTER, CUI_MOD_SHIFT); typ("def"); show(fa ? "fa/A latin-shiftenter" : "en/A latin-shiftenter");
        focus_clear(); typ("abc"); tk_frames(sh, 2); tk_key(sh, CUI_KEY_ENTER, CUI_MOD_SHIFT); tk_frames(sh, 2); typ("def"); show(fa ? "fa/B latin-shiftenter-frames" : "en/B latin-shiftenter-frames");
        focus_clear(); typ("abcdef"); tk_key(sh, CUI_KEY_LEFT, 0); tk_key(sh, CUI_KEY_LEFT, 0); typ("X"); show(fa ? "fa/C latin-left2" : "en/C latin-left2");
        focus_clear(); typ("\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85"); tk_key(sh, CUI_KEY_LEFT, 0); typ("X"); show(fa ? "fa/D persian-left1" : "en/D persian-left1");
        focus_clear(); typ("\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85"); tk_key(sh, CUI_KEY_RIGHT, 0); typ("X"); show(fa ? "fa/E persian-right1" : "en/E persian-right1");
        focus_clear(); typ("abc def"); tk_key(sh, CUI_KEY_HOME, CUI_MOD_SHIFT); typ("Z"); show(fa ? "fa/F select-home-replace" : "en/F select-home-replace");
        focus_clear(); typ("\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85 ABC"); tk_key(sh, CUI_KEY_ENTER, CUI_MOD_SHIFT); typ("line2"); show(fa ? "fa/G persian-shiftenter" : "en/G persian-shiftenter");
        /* H: text and Shift+Enter queued in the SAME frame (no frame between them), as the connected Q8 injected them */
        focus_clear(); cui_input_text(tk_ui(sh), "abc"); tk_key(sh, CUI_KEY_ENTER, CUI_MOD_SHIFT); typ("def"); show(fa ? "fa/H same-frame-text-then-shiftenter" : "en/H same-frame-text-then-shiftenter");
        /* I: text and Left queued in the same frame */
        focus_clear(); cui_input_text(tk_ui(sh), "abcdef"); tk_key(sh, CUI_KEY_LEFT, 0); typ("X"); show(fa ? "fa/I same-frame-text-then-left" : "en/I same-frame-text-then-left");
    }
    CHECK(1);
    return CHECK_DONE("qa_composer_probe");
}
