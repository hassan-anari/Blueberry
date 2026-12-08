/* B-UI: locale-aware semantic icon direction (owner report 2026-12-08). Owner: B-UI.
 * 1. The resolver (bb_icon_dir.c): EN collapse left / expand right, FA collapse right / expand left; back/forward,
 *    previous/next, breadcrumb separator, disclosure and "go" mirror; playback and time axes never mirror.
 * 2. What is really drawn: the headless native shell is rendered and the pixels of each directional control are read
 *    back, so a double swap (Blueberry + CUI's own RTL code point swap, the 27f99c6 defect) cannot pass. Checked in EN and FA, sidebar
 *    expanded and collapsed, after route navigation (Back enabled) and across live locale switches.
 * Headless software render; not a Windows GUI result. */
#include "bb_shell_priv.h"
#include "bbf_check.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const unsigned char *bb_shell_pixels(bb_shell *sh, int *w, int *h);

static void frames(bb_shell *sh, int n) {
    int i;
    for (i = 0; i < n; i++) bb_shell_frame(sh, 1.0 / 60);
}

static int find_rect(bb_shell *sh, const char *name, cui_rect *r) {
    const cui_a11y_tree *t = cui_a11y_tree_get((cui_ctx *)bb_shell_cui(sh));
    int i;
    for (i = 0; t && i < t->count; i++)
        if (!strcmp(t->nodes[i].name, name) && t->nodes[i].rect.w > 0) { *r = t->nodes[i].rect; return 1; }
    return 0;
}

/* Which way the glyph inside [x0,x1) x [y0,y1) points: -1 left, +1 right, 0 unknown.
 * Ink = pixels that differ from the corner background. A chevron's tip sits on the middle rows and its open ends on
 * the top/bottom rows; an arrow's shaft fills the middle rows and its barbs reach the top/bottom rows at the head.
 * So: mean x of the middle rows vs mean x of the top and bottom quarter of the ink box. */
static int pointing(bb_shell *sh, int x0, int y0, int x1, int y1, int arrow, const char *tag) {
    int w, h, x, y, by0 = 1 << 30, by1 = -1, pass;
    double sx[2] = { 0, 0 }, n[2] = { 0, 0 }, mid, edge;
    const unsigned char *p = bb_shell_pixels(sh, &w, &h);
    const unsigned char *bg;
    if (x0 < 0) x0 = 0;
    if (x1 > w) x1 = w;
    bg = p + ((size_t)y0 * (size_t)w + (size_t)x0) * 4;
    for (pass = 0; pass < 2; pass++)
        for (y = y0; y < y1; y++)
            for (x = x0; x < x1; x++) {
                const unsigned char *q = p + ((size_t)y * (size_t)w + (size_t)x) * 4;
                int d = abs(q[0] - bg[0]) + abs(q[1] - bg[1]) + abs(q[2] - bg[2]);
                if (d <= 60) continue;
                if (pass == 0) { if (y < by0) by0 = y; if (y > by1) by1 = y; continue; }
                {
                    int span = by1 - by0 + 1, c = (by0 + by1) / 2, quarter = span / 4 > 0 ? span / 4 : 1;
                    if (y >= c - 1 && y <= c + 1) { sx[0] += x * d; n[0] += d; }
                    else if (y < by0 + quarter || y > by1 - quarter) { sx[1] += x * d; n[1] += d; }
                }
            }
    if (by1 < by0 + 4 || n[0] <= 0 || n[1] <= 0) { fprintf(stdout, "icondir %s: no glyph ink\n", tag); return 0; }
    mid = sx[0] / n[0];
    edge = sx[1] / n[1];
    fprintf(stdout, "icondir %s: ink rows %d..%d, middle-row mean x %.1f, top/bottom mean x %.1f\n", tag, by0, by1, mid, edge);
    if (arrow) {   /* arrows: the head end of the ink box is tall, the shaft end short */
        int bx0 = 1 << 30, bx1 = -1, third, k, ext[2] = { 0, 0 };
        for (y = by0; y <= by1; y++)
            for (x = x0; x < x1; x++) {
                const unsigned char *q = p + ((size_t)y * (size_t)w + (size_t)x) * 4;
                if (abs(q[0] - bg[0]) + abs(q[1] - bg[1]) + abs(q[2] - bg[2]) > 60) { if (x < bx0) bx0 = x; if (x > bx1) bx1 = x; }
            }
        third = (bx1 - bx0 + 1) / 3 > 0 ? (bx1 - bx0 + 1) / 3 : 1;
        for (k = 0; k < 2; k++) {
            int cx0 = k ? bx1 - third + 1 : bx0, cx1 = k ? bx1 + 1 : bx0 + third, ymin = 1 << 30, ymax = -1;
            for (y = by0; y <= by1; y++)
                for (x = cx0; x < cx1; x++) {
                    const unsigned char *q = p + ((size_t)y * (size_t)w + (size_t)x) * 4;
                    if (abs(q[0] - bg[0]) + abs(q[1] - bg[1]) + abs(q[2] - bg[2]) > 60) { if (y < ymin) ymin = y; if (y > ymax) ymax = y; }
                }
            ext[k] = ymax >= ymin ? ymax - ymin + 1 : 0;
        }
        fprintf(stdout, "icondir %s: arrow left-third height %d, right-third height %d\n", tag, ext[0], ext[1]);
        if (ext[0] == ext[1]) return 0;
        return ext[0] > ext[1] ? -1 : 1;
    }
    if (mid > edge - 0.5 && mid < edge + 0.5) return 0;   /* chevrons: the tip is on the middle rows */
    return mid < edge ? -1 : 1;
}

static int control_points(bb_shell *sh, const char *name, int arrow, const char *tag) {
    cui_rect r = { 0, 0, 0, 0 };
    if (!find_rect(sh, name, &r)) { fprintf(stdout, "icondir %s: control \"%s\" not found\n", tag, name); return 0; }
    return pointing(sh, (int)r.x + 2, (int)r.y + 2, (int)(r.x + r.w) - 2, (int)(r.y + r.h) - 2, arrow, tag);
}

/* trailing icon of a text button: the last 26 px in reading direction */
static int trailing_points(bb_shell *sh, const char *name, int rtl, const char *tag) {
    cui_rect r = { 0, 0, 0, 0 };
    int x0, x1;
    if (!find_rect(sh, name, &r)) { fprintf(stdout, "icondir %s: control \"%s\" not found\n", tag, name); return 0; }
    x0 = rtl ? (int)r.x + 3 : (int)(r.x + r.w) - 29;
    x1 = x0 + 26;
    return pointing(sh, x0, (int)r.y + 3, x1, (int)(r.y + r.h) - 3, 1, tag);
}

static void resolver_checks(void) {
    int s;
    /* owner decision: EN collapse left / expand right; FA collapse right / expand left */
    CHECK(bb_icon_resolve(BB_SEM_SIDEBAR_COLLAPSE, 0).side == BB_ICON_LEFT);
    CHECK(bb_icon_resolve(BB_SEM_SIDEBAR_EXPAND, 0).side == BB_ICON_RIGHT);
    CHECK(bb_icon_resolve(BB_SEM_SIDEBAR_COLLAPSE, 1).side == BB_ICON_RIGHT);
    CHECK(bb_icon_resolve(BB_SEM_SIDEBAR_EXPAND, 1).side == BB_ICON_LEFT);
    CHECK(!strcmp(bb_icon_resolve(BB_SEM_SIDEBAR_COLLAPSE, 0).glyph, "chevrons-left"));
    CHECK(!strcmp(bb_icon_resolve(BB_SEM_SIDEBAR_COLLAPSE, 1).glyph, "chevrons-right"));
    CHECK(!strcmp(bb_icon_resolve(BB_SEM_NAV_BACK, 0).glyph, "arrow-left"));
    CHECK(!strcmp(bb_icon_resolve(BB_SEM_NAV_BACK, 1).glyph, "arrow-right"));
    CHECK(!strcmp(bb_icon_resolve(BB_SEM_NAV_FORWARD, 1).glyph, "arrow-left"));
    CHECK(!strcmp(bb_icon_resolve(BB_SEM_PREVIOUS, 1).glyph, "chevron-right"));
    CHECK(!strcmp(bb_icon_resolve(BB_SEM_NEXT, 1).glyph, "chevron-left"));
    CHECK(!strcmp(bb_icon_resolve(BB_SEM_BREADCRUMB_SEP, 0).glyph, "chevron-right"));
    CHECK(!strcmp(bb_icon_resolve(BB_SEM_BREADCRUMB_SEP, 1).glyph, "chevron-left"));
    CHECK(!strcmp(bb_icon_resolve(BB_SEM_GO, 1).glyph, "arrow-left"));
    /* natural direction: identical in both locales and never flagged as mirrored */
    for (s = BB_SEM_PLAY; s < BB_SEM_COUNT; s++) {
        bb_icon_resolved a = bb_icon_resolve((bb_sem_icon)s, 0), b = bb_icon_resolve((bb_sem_icon)s, 1);
        CHECK(!bb_icon_sem_mirrors((bb_sem_icon)s));
        CHECK(a.side == BB_ICON_DIR_FIXED && b.side == BB_ICON_DIR_FIXED && !b.mirrored);
        CHECK(!strcmp(a.glyph, b.glyph));
    }
    for (s = 0; s < BB_SEM_PLAY; s++) {
        bb_icon_resolved a = bb_icon_resolve((bb_sem_icon)s, 0), b = bb_icon_resolve((bb_sem_icon)s, 1);
        CHECK(bb_icon_sem_mirrors((bb_sem_icon)s));
        CHECK(a.side != b.side && b.mirrored && a.shape == b.shape);
    }
    CHECK(bb_icon_resolve(BB_SEM_COUNT, 0).glyph == NULL);
}

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    int fa, col, pass;
    resolver_checks();
    bb_ui_state_init(&st, NULL, BBF_LOCALE_EN);
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_icondir");
    cui_a11y_enable((cui_ctx *)bb_shell_cui(sh), true);
    cui_input_mouse_move((cui_ctx *)bb_shell_cui(sh), 800, 990);   /* pointer away from every control */

    /* pass 0 and 1: EN -> FA -> EN -> FA live switches with the same shell */
    for (pass = 0; pass < 2; pass++)
        for (fa = 0; fa < 2; fa++) {
            const int want_collapse = fa ? 1 : -1, want_back = fa ? 1 : -1;
            char tag[64];
            bbf_error e2;
            bb_ui_state_set_locale(&st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
            bb_router_navigate_id(&st.router, "HOME-01", NULL, 0, &e2);
            for (col = 0; col < 2; col++) {
                st.sidebar_collapsed = col;
                frames(sh, 30);
                snprintf(tag, sizeof tag, "%s %s pass%d", fa ? "fa" : "en", col ? "expand" : "collapse", pass);
                if (col) CHECK(control_points(sh, bb_t(sh, "shell.expand"), 0, tag) == -want_collapse);
                else CHECK(control_points(sh, bb_t(sh, "shell.collapse"), 0, tag) == want_collapse);
            }
            st.sidebar_collapsed = 0;
            frames(sh, 20);
            snprintf(tag, sizeof tag, "%s go pass%d", fa ? "fa" : "en", pass);
            CHECK(trailing_points(sh, bb_t(sh, "home.open_calendar"), fa, tag) == (fa ? -1 : 1));
            /* route navigation: Back becomes enabled and points against the reading direction */
            bb_router_navigate_id(&st.router, "SET-01", NULL, 0, &e2);
            frames(sh, 30);
            snprintf(tag, sizeof tag, "%s back pass%d", fa ? "fa" : "en", pass);
            CHECK(control_points(sh, bb_t(sh, "shell.back"), 1, tag) == want_back);
            if (pass == 0) {
                char p[512];
                snprintf(p, sizeof p, "%s/icondir_SET-01_%s.png", BB_UI_EVIDENCE, fa ? "fa" : "en");
                bb_shell_write_png(sh, p);
            }
        }
    bb_shell_destroy(sh);
    return CHECK_DONE("test_ui_icondir");
}
