/* Shared helpers for the headless native-shell tests (owner: B-UI). Real CUI input (the same path the Win32 backend
 * feeds) and the accessibility tree to find controls by their accessible name. Header-only, test code only. */
#ifndef BB_UI_TESTKIT_H
#define BB_UI_TESTKIT_H
#include "bb_shell_priv.h"
#include <stdio.h>
#include <string.h>

static inline void tk_frames(bb_shell *sh, int n) {
    int i;
    for (i = 0; i < n; i++) bb_shell_frame(sh, 1.0 / 60);
}
static cui_ctx *tk_ui(bb_shell *sh) { return (cui_ctx *)bb_shell_cui(sh); }

/* the nth control (0-based, tree order) whose accessible name is `name` (prefix match when prefix != 0) */
static inline int tk_find_ex(bb_shell *sh, const char *name, int nth, int prefix, cui_rect *r) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    size_t n = strlen(name);
    int i;
    for (i = 0; t && i < t->count; i++) {
        const char *nm = t->nodes[i].name;
        if (!nm || t->nodes[i].rect.w <= 0) continue;
        if ((prefix ? strncmp(nm, name, n) : strcmp(nm, name)) == 0 && nth-- == 0) {
            if (r) *r = t->nodes[i].rect;
            return i;
        }
    }
    return -1;
}
static inline int tk_find(bb_shell *sh, const char *name, cui_rect *r) { return tk_find_ex(sh, name, 0, 0, r); }

static inline void tk_click_at(bb_shell *sh, float x, float y) {
    cui_ctx *ui = tk_ui(sh);
    cui_input_mouse_move(ui, x, y);
    tk_frames(sh, 2);
    cui_input_mouse_button(ui, CUI_MOUSE_LEFT, true);
    tk_frames(sh, 1);
    cui_input_mouse_button(ui, CUI_MOUSE_LEFT, false);
    tk_frames(sh, 1);
}
static inline int tk_click_ex(bb_shell *sh, const char *name, int prefix) {
    cui_rect r = { 0, 0, 0, 0 };
    if (tk_find_ex(sh, name, 0, prefix, &r) < 0) { fprintf(stderr, "control not found: %s\n", name); return 0; }
    tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
    return 1;
}
static inline int tk_click(bb_shell *sh, const char *name) { return tk_click_ex(sh, name, 0); }
/* PRV-INT01: the integrated SET-02 composition is taller than the fixed test windows; scroll the page (wheel over the
 * content, as a user would) until the named control lies inside a window of height `h`, then click it */
static inline int tk_click_scrolled(bb_shell *sh, const char *name, float h) {
    cui_rect r = { 0, 0, 0, 0 };
    int i;
    for (i = 0; i < 80; i++) {
        if (tk_find_ex(sh, name, 0, 0, &r) < 0) break;
        if (r.y >= 0 && r.y + r.h <= h) return tk_click(sh, name);
        cui_input_mouse_move(tk_ui(sh), 800.0f, h * 0.5f);
        cui_input_scroll(tk_ui(sh), 0, r.y + r.h > h ? -3.0f : 3.0f);   /* +dy scrolls up */
        tk_frames(sh, 4);
    }
    return tk_click(sh, name);
}
static inline void tk_key(bb_shell *sh, int k, int mods) {
    cui_input_key(tk_ui(sh), (cui_key)k, true, mods);
    tk_frames(sh, 1);
    cui_input_key(tk_ui(sh), (cui_key)k, false, mods);
    tk_frames(sh, 1);
}
/* frames until the shell asks for nothing more (bounded); returns how many it took, or -1 */
static inline int tk_settle(bb_shell *sh, int max) {
    int i;
    for (i = 0; i < max; i++) {
        float wake;
        bb_shell_frame(sh, 1.0 / 60);
        if (!bb_shell_wants_frame(sh, &wake)) return i + 1;
    }
    return -1;
}
#endif
