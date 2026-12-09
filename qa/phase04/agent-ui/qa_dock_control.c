/* PH04-L-QA01 negative control (owner: E-QA): OV-01 dock fit at the minimum window on a given shell revision.
 * Built against the accepted UI foundation bf29a61 (no Agent UI) and the reviewed a44523e, same code. */
#include "bb_ui_testkit.h"
#include <stdio.h>
#include <string.h>
int main(void) {
    bb_ui_state st; bbf_error e; bb_shell *sh; int sizes[3][2] = { { 1280, 720 }, { 1366, 768 }, { 1440, 900 } }, k, bad = 0;
    bb_ui_state_init(&st, NULL, BBF_LOCALE_EN);
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    if (!sh) { printf("QA-DOCK BLOCKED\n"); return 1; }
    cui_a11y_enable(tk_ui(sh), true);
    tk_frames(sh, 4);
    bb_router_navigate_id(&st.router, "HOME-01", NULL, 0, &e);
    tk_frames(sh, 4);
    tk_key(sh, CUI_KEY_J, CUI_MOD_CTRL);
    tk_frames(sh, 30);
    for (k = 0; k < 3; k++) {
        const cui_a11y_tree *t; int i, c = -1;
        bb_shell_resize(sh, sizes[k][0], sizes[k][1], 1.0f);
        tk_frames(sh, 20);
        t = cui_a11y_tree_get(tk_ui(sh));
        for (i = 0; t && i < t->count; i++) if (t->nodes[i].name && !strcmp(t->nodes[i].name, "Close") && t->nodes[i].rect.w > 0) c = i;
        if (c < 0) { printf("QA-DOCK %dx%d dock_open=%d close=missing\n", sizes[k][0], sizes[k][1], (int)sh->dock_open); bad++; continue; }
        printf("QA-DOCK %dx%d dock_open=%d close=[%.0f..%.0f] %s\n", sizes[k][0], sizes[k][1], (int)sh->dock_open, t->nodes[c].rect.x,
               t->nodes[c].rect.x + t->nodes[c].rect.w, t->nodes[c].rect.x + t->nodes[c].rect.w <= sizes[k][0] ? "inside" : "OUTSIDE");
    }
    printf("QA-DOCK missing-close %d (a dock that does not fit is a FINDING, recorded in REVIEW.md; exit 0)\n", bad);
    bb_shell_destroy(sh);
    return 0;
}
