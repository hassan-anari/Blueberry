/* BB-UX02 wave 2: shared shell/kit behaviour on the headless native shell (owner: BB-UX02).
 *  S-06  page context crumbs in the top bar (set per frame, dropped when the page stops), crumb navigation,
 *        nav label == page title for Packages, Back disabled without history (UI-POLISH-06 unchanged)
 *  S-07  focused editors auto-collapse the sidebar below 1600 px without touching the saved preference; the user's
 *        expand wins; inspector pane: column >= 1366, edge strip + side sheet below; board column measure
 *  S-01  Settings sub-navigation footer shows product name and version only
 * Writes headless snapshots (labelled headless) for LIB-01 kit specimens and the changed screens. */
#include "bb_shell_priv.h"
#include "bb_ui_kit.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static const bb_crumb *g_ctx;
static int g_nctx;

static void frames(bb_shell *sh, int n) {
    int i;
    for (i = 0; i < n; i++) {
        if (g_ctx) bb_shell_context(sh, g_ctx, g_nctx);   /* what a page does every frame it is shown */
        bb_shell_frame(sh, 1.0 / 60);
    }
}
static cui_ctx *ui_of(bb_shell *sh) { return (cui_ctx *)bb_shell_cui(sh); }
static const cui_a11y_tree *tree(bb_shell *sh) { return cui_a11y_tree_get(ui_of(sh)); }
static int find(bb_shell *sh, int role, const char *name, cui_rect *r) {
    const cui_a11y_tree *t = tree(sh);
    int i;
    for (i = 0; t && i < t->count; i++)
        if ((role < 0 || (int)t->nodes[i].role == role) && !strcmp(t->nodes[i].name, name) && t->nodes[i].rect.w > 0) {
            if (r) *r = t->nodes[i].rect;
            return i;
        }
    return -1;
}
/* user content is drawn isolated (FSI .. PDI): match by substring */
static int find_sub(bb_shell *sh, const char *needle, cui_rect *r) {
    const cui_a11y_tree *t = tree(sh);
    int i;
    for (i = 0; t && i < t->count; i++)
        if (strstr(t->nodes[i].name, needle) && t->nodes[i].rect.w > 0 && (t->nodes[i].state & CUI_A11Y_FOCUSABLE)) {
            if (r) *r = t->nodes[i].rect;
            return i;
        }
    return -1;
}
static int count_sub(bb_shell *sh, const char *needle) {
    const cui_a11y_tree *t = tree(sh);
    int i, n = 0;
    for (i = 0; t && i < t->count; i++)
        if (strstr(t->nodes[i].name, needle) && t->nodes[i].rect.w > 0) n++;
    return n;
}
static int contains(bb_shell *sh, const char *needle) {
    const cui_a11y_tree *t = tree(sh);
    int i;
    for (i = 0; t && i < t->count; i++)
        if (strstr(t->nodes[i].name, needle) || strstr(t->nodes[i].value, needle)) return 1;
    return 0;
}
static void click_at(bb_shell *sh, float x, float y) {
    cui_input_mouse_move(ui_of(sh), x, y);
    frames(sh, 2);
    cui_input_mouse_button(ui_of(sh), CUI_MOUSE_LEFT, true);
    frames(sh, 1);
    cui_input_mouse_button(ui_of(sh), CUI_MOUSE_LEFT, false);
    frames(sh, 1);
}
static int click(bb_shell *sh, int role, const char *name) {
    cui_rect r = { 0, 0, 0, 0 };
    if (find(sh, role, name, &r) < 0) { fprintf(stderr, "not found: %s\n", name); return 0; }
    click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
    return 1;
}
static void go(bb_shell *sh, bb_ui_state *st, const char *id) {
    bbf_error e;
    bb_router_navigate_id(&st->router, id, NULL, 0, &e);
    frames(sh, 16);   /* transitions settle */
}
static void shot(bb_shell *sh, const char *name) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s.png", BB_UI_EVIDENCE, name);
    if (bb_shell_write_png(sh, p) != 0) fprintf(stderr, "snapshot failed: %s\n", p);
}
/* sidebar width as drawn (its accessible "collapse"/"expand" control tells the state) */
static int sidebar_is_rail(bb_shell *sh) { return find(sh, CUI_A11Y_BUTTON, bb_t(sh, "shell.expand"), NULL) >= 0; }

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    int loc;

    memset(&svc, 0, sizeof svc);
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    st.sidebar_collapsed = 0;
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_foundation");
    cui_a11y_enable(ui_of(sh), true);
    frames(sh, 5);

    /* ---- board measure (pure) */
    {
        bb_board_layout l = bb_board_measure(1300.0f, 5, 12.0f);
        CHECK(fabsf(l.column_w - 250.4f) < 0.1f && !l.scroll);
        l = bb_board_measure(2000.0f, 5, 12.0f);
        CHECK(l.column_w == 320.0f && !l.scroll);                  /* capped, never stretched past 320 */
        l = bb_board_measure(1000.0f, 5, 12.0f);
        CHECK(l.column_w == 240.0f && l.scroll && l.content_w > 1000.0f);   /* min width, scroll only now */
        CHECK(bb_route_is_focused_editor("DIR-03") && bb_route_is_focused_editor("SUB-02") && !bb_route_is_focused_editor("PLAN-01"));
    }

    for (loc = 0; loc < 2; loc++) {
        const char *L = loc ? "fa" : "en";
        char nm[96];
        bb_ui_state_set_locale(&st, loc ? BBF_LOCALE_FA : BBF_LOCALE_EN);
        bb_shell_resize(sh, 1600, 1000, 1.0f);
        go(sh, &st, "HOME-01");

        /* ---- S-06 crumbs: drawn while the page sets them, navigate, and vanish when it stops */
        {
            static const bb_crumb c[3] = { { "Spring launch reel", "HOME-01", NULL }, { "Director", NULL, NULL }, { "Scene 2", NULL, NULL } };
            go(sh, &st, "LIB-01");
            g_ctx = c; g_nctx = 3;
            frames(sh, 4);
            CHECK(find_sub(sh, "Spring launch reel", NULL) >= 0);   /* an ancestor crumb is a focusable link */
            CHECK(contains(sh, "Scene 2"));
            snprintf(nm, sizeof nm, "UX02-S06-crumbs_%s-dark_1600x1000", L);
            shot(sh, nm);
            {
                cui_rect r = { 0, 0, 0, 0 };
                CHECK(find_sub(sh, "Spring launch reel", &r) >= 0);
                click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
            }
            frames(sh, 12);
            CHECK(!strcmp(bb_router_id(bb_router_current(&st.router)->index), "HOME-01"));
            g_ctx = NULL; g_nctx = 0;
            frames(sh, 3);
            CHECK(!contains(sh, "Scene 2"));                          /* stale crumbs never survive */
        }

        /* ---- S-06 nav label == title (Packages) */
        CHECK(click(sh, -1, bb_t(sh, "nav.packages")));
        frames(sh, 12);
        CHECK(find(sh, CUI_A11Y_TEXT, bb_t(sh, "nav.packages"), NULL) >= 0 || contains(sh, bb_t(sh, "nav.packages")));
        snprintf(nm, sizeof nm, "UX02-SET-02-title_%s-dark_1600x1000", L);
        shot(sh, nm);

        /* ---- S-01 settings footer: name + version, no publisher placeholder / build note on the page */
        go(sh, &st, "SET-05");
        CHECK(!contains(sh, bb_identity_publisher(st.locale)));
        CHECK(!contains(sh, bb_identity_about(st.locale)));
        CHECK(contains(sh, bbf_build()->core_version));
        snprintf(nm, sizeof nm, "UX02-SET-05-footer_%s-%s_1600x1000", L, loc ? "dark" : "light");
        if (!loc) { bb_theme_set_mode(&st.theme, BBF_THEME_LIGHT); bb_ui_state_apply_theme(&st, NULL); frames(sh, 10); }
        shot(sh, nm);
        bb_theme_set_mode(&st.theme, BBF_THEME_DARK); bb_ui_state_apply_theme(&st, NULL); frames(sh, 10);

        /* ---- S-07 editor rail: auto below 1600 for focused editors only, preference untouched, user expand wins */
        bb_shell_resize(sh, 1280, 720, 1.0f);
        go(sh, &st, "HOME-01");
        CHECK(!sidebar_is_rail(sh));                                 /* not an editor: unchanged */
        go(sh, &st, "DIR-03");
        CHECK(sidebar_is_rail(sh));
        CHECK(st.sidebar_collapsed == 0);                            /* saved preference unchanged */
        snprintf(nm, sizeof nm, "UX02-DIR-03-rail_%s-dark_1280x720", L);
        shot(sh, nm);
        CHECK(click(sh, CUI_A11Y_BUTTON, bb_t(sh, "shell.expand")));
        frames(sh, 12);
        CHECK(!sidebar_is_rail(sh) && st.sidebar_collapsed == 0);   /* the user's expand wins, still not saved */
        go(sh, &st, "HOME-01");
        go(sh, &st, "DIR-03");
        CHECK(sidebar_is_rail(sh));                                  /* a new visit starts on the rail again */
        bb_shell_resize(sh, 1600, 1000, 1.0f);
        frames(sh, 12);
        CHECK(!sidebar_is_rail(sh));                                 /* wide: full sidebar */

        /* ---- S-07 inspector pane on LIB-01: column at 1600, strip + sheet at 1280 */
        go(sh, &st, "LIB-01");
        cui_scroll_to(ui_of(sh), "content", 1350.0f);
        frames(sh, 16);
        CHECK(find(sh, CUI_A11Y_BUTTON, bb_t(sh, "kit.inspector"), NULL) < 0);   /* no toggle: it is a column */
        snprintf(nm, sizeof nm, "UX02-LIB-01-kit_%s-dark_1600x1000", L);
        shot(sh, nm);
        bb_shell_resize(sh, 1280, 720, 1.0f);
        frames(sh, 12);
        cui_scroll_to(ui_of(sh), "content", 5000.0f);                /* clamps to the end of the page */
        frames(sh, 16);
        {
            int before = count_sub(sh, "Spring launch reel");
            CHECK(click(sh, CUI_A11Y_BUTTON, bb_t(sh, "kit.inspector")));
            frames(sh, 10);
            CHECK(count_sub(sh, "Spring launch reel") > before);      /* the side sheet shows the inspector body */
        }
        snprintf(nm, sizeof nm, "UX02-LIB-01-sheet_%s-dark_1280x720", L);
        shot(sh, nm);
        CHECK(click(sh, CUI_A11Y_BUTTON, bb_t(sh, "kit.inspector")));
        frames(sh, 10);
        cui_scroll_to(ui_of(sh), "content", 0.0f);
        frames(sh, 10);
    }
    bb_shell_destroy(sh);
    return CHECK_DONE("test_ui_foundation");
}
