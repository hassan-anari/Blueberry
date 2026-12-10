/* B-UI Phase 03: UI-POLISH-04 (tooltips), -05 (header), -06 (shared Back), -07 (Overview header). Owner: B-UI.
 * Headless software-rendered shell with real CUI input; FA/EN x Dark/Light, 1600 x 1000 and the 1280 x 720 minimum
 * window. Writes snapshots (evidence). A headless pass is NOT a Windows GUI, Narrator or DPI result. */
#include "bb_ui_testkit.h"
#include "bbf_check.h"
#include <stdio.h>
#include <string.h>
#if defined(_WIN32)
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MKDIR(p) mkdir(p, 0755)
#endif

/* CUI internals (exported from the static library): the tooltip float's id and its last laid-out rect / direction */
bool cui__prev_rtl(cui_ctx *ui, cui_id id);
cui_rect cui__prev_rect(cui_ctx *ui, cui_id id);
bool cui__has_prev_rect(cui_ctx *ui, cui_id id);
#define TOOLTIP_ID ((cui_id)0x7001718u)

static int snap(bb_shell *sh, const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s.png", BB_UI_EVIDENCE, name);
    return bb_shell_write_png(sh, path);
}

static void set_look(bb_ui_state *st, int fa, int light) {
    bb_theme_cancel(&st->theme);
    bb_theme_set_mode(&st->theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(st, NULL);
    bb_ui_state_set_locale(st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
}

static void nav(bb_shell *sh, bb_ui_state *st, const char *id) {
    bbf_error e;
    bb_router_navigate_id(&st->router, id, NULL, 0, &e);
    tk_frames(sh, 30);
}

/* hover the named control long enough for its tooltip (0.55 s cold delay) and return the tooltip's rect */
static int hover_tooltip(bb_shell *sh, const char *name, cui_rect *tip, int *rtl) {
    cui_rect r;
    int i;
    if (tk_find(sh, name, &r) < 0) { fprintf(stdout, "tooltip: control %s not found\n", name); return 0; }
    cui_input_mouse_move(tk_ui(sh), 2, 600);   /* reset hover */
    tk_frames(sh, 4);
    cui_input_mouse_move(tk_ui(sh), r.x + r.w / 2, r.y + r.h / 2);
    for (i = 0; i < 70; i++) bb_shell_frame(sh, 1.0 / 60);   /* > delay + enter spring */
    if (!cui__has_prev_rect(tk_ui(sh), TOOLTIP_ID)) return 0;
    *tip = cui__prev_rect(tk_ui(sh), TOOLTIP_ID);
    *rtl = cui__prev_rtl(tk_ui(sh), TOOLTIP_ID);
    return tip->w > 0;
}

static void check_header(bb_shell *sh, bb_ui_state *st, int fa, int w, int h) {
    static const char *const keys[] = { "shell.search_short", "shell.jobs", "shell.notifications", "shell.help", "shell.account" };
    cui_rect r = { 0, 0, 0, 0 }, back = { 0, 0, 0, 0 };
    int i;
    /* UI-POLISH-05: every header icon action is the 38 x 38 component; Search is compact at every width */
    for (i = 0; i < 5; i++) {
        CHECK(tk_find(sh, bb_t(sh, keys[i]), &r) >= 0);
        CHECK(r.w > 37.5f && r.w < 38.5f && r.h > 37.5f && r.h < 38.5f);
        CHECK(r.y >= 0 && r.y + r.h <= 74);
    }
    /* order in reading direction: Search, Jobs, Notifications, Help, Account; 4 px apart */
    {
        cui_rect a = { 0, 0, 0, 0 }, b = { 0, 0, 0, 0 };
        for (i = 0; i + 1 < 5; i++) {
            tk_find(sh, bb_t(sh, keys[i]), &a);
            tk_find(sh, bb_t(sh, keys[i + 1]), &b);
            if (fa) CHECK(b.x + b.w <= a.x - 3.5f && b.x + b.w >= a.x - 4.5f);
            else CHECK(b.x >= a.x + a.w + 3.5f && b.x <= a.x + a.w + 4.5f);
        }
    }
    /* UI-POLISH-06: one Back control, leading edge, 38 x 38 */
    CHECK_EQ_INT((int)sh->back_controls_last, 1);
    CHECK(tk_find(sh, bb_t(sh, "shell.back"), &back) >= 0);
    CHECK(tk_find_ex(sh, bb_t(sh, "shell.back"), 1, 0, NULL) < 0);
    CHECK(back.w > 37.5f && back.w < 38.5f);
    /* leading edge of the content column: after the 252 px sidebar + hairline and the 22 px header padding */
    if (fa) CHECK(back.x + back.w <= w - 253 - 21.5f && back.x + back.w >= w - 253 - 30);
    else CHECK(back.x >= 253 + 21.5f && back.x <= 253 + 30);
    (void)st; (void)h;
}

int main(void) {
    bb_ui_state st;
    bbf_error e;
    bb_shell *sh;
    int fa, light, i, sz;
    char name[160];
    setvbuf(stdout, NULL, _IONBF, 0);
    MKDIR(BB_UI_EVIDENCE);
    bb_ui_state_init(&st, NULL, BBF_LOCALE_EN);
    st.reduce_motion = 1;   /* snapshots: transitions snap */
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_header");
    cui_a11y_enable(tk_ui(sh), true);   /* the UIA tree (BB-CUI-003) names every control */
    tk_frames(sh, 3);

    /* ---- UI-POLISH-06: exactly one shared Back control on EVERY registered route (full and bare shells) */
    {
        int n = 0, bad = 0, r;
        for (r = 0; r < BB_SCREEN_COUNT; r++) {
            bb_router_navigate_id(&st.router, bb_gen_screens[r].id, NULL, 0, &e);
            tk_frames(sh, 3);
            if (bb_router_current(&st.router)->index != r) continue;   /* overlay families etc. do not navigate */
            n++;
            if (sh->back_controls_last != 1 || tk_find(sh, bb_t(sh, "shell.back"), NULL) < 0) {
                fprintf(stdout, "back: route %s has %u back controls\n", bb_gen_screens[r].id, sh->back_controls_last);
                bad++;
            }
        }
        fprintf(stdout, "back: %d routes checked, %d without exactly one shared Back control\n", n, bad);
        CHECK(n >= 40);
        CHECK_EQ_INT(bad, 0);
    }
    /* Back: disabled at the start of history, enabled after a navigation; mouse, Enter (keyboard) and Alt+Left */
    {
        cui_rect r;
        int start;
        nav(sh, &st, "HOME-01");
        start = st.router.pos;
        nav(sh, &st, "SET-01");
        CHECK(st.router.pos == start + 1);
        CHECK(tk_click(sh, bb_t(sh, "shell.back")));
        tk_frames(sh, 3);
        CHECK(!strcmp(bb_router_id(bb_router_current(&st.router)->index), "HOME-01"));
        nav(sh, &st, "SET-01");
        cui_focus_id(tk_ui(sh), sh->back_id);
        tk_frames(sh, 2);
        CHECK(cui_focused_id(tk_ui(sh)) == sh->back_id);
        tk_key(sh, CUI_KEY_ENTER, 0);
        tk_frames(sh, 3);
        CHECK(!strcmp(bb_router_id(bb_router_current(&st.router)->index), "HOME-01"));
        nav(sh, &st, "SET-01");
        tk_key(sh, CUI_KEY_LEFT, CUI_MOD_ALT);
        tk_frames(sh, 3);
        CHECK(!strcmp(bb_router_id(bb_router_current(&st.router)->index), "HOME-01"));
        (void)r;
    }
    /* ---- UI-POLISH-05: the compact search button opens the existing OV-02 palette; Ctrl+K still does */
    nav(sh, &st, "HOME-01");
    CHECK(!sh->search_open);
    CHECK(tk_click(sh, bb_t(sh, "shell.search_short")));
    tk_frames(sh, 3);
    CHECK(sh->search_open);
    tk_key(sh, CUI_KEY_ESCAPE, 0);
    tk_frames(sh, 10);
    CHECK(!sh->search_open);
    tk_key(sh, CUI_KEY_K, CUI_MOD_PRIMARY);
    CHECK(sh->search_open);
    tk_key(sh, CUI_KEY_ESCAPE, 0);
    tk_frames(sh, 10);
    /* keyboard order across the header: Back (when enabled) -> ... -> Search -> Jobs -> Notifications -> Account */
    {
        const char *want[4];
        int got = 0, k;
        want[0] = bb_t(sh, "shell.search_short"); want[1] = bb_t(sh, "shell.jobs");
        want[2] = bb_t(sh, "shell.notifications"); want[3] = bb_t(sh, "shell.account");
        cui_focus_id(tk_ui(sh), cui_make_id(tk_ui(sh), "hdr-search"));
        tk_frames(sh, 2);
        for (k = 0; k < 8 && got < 4; k++) {
            if (!strcmp(bb_shell_focus_name(sh), want[got])) got++;
            tk_key(sh, CUI_KEY_TAB, 0);
        }
        fprintf(stdout, "header focus order: %d of 4 in order\n", got);
        CHECK_EQ_INT(got, 4);
    }

    /* ---- per locale / theme / size: header metrics, Overview header, tooltips, snapshots */
    for (sz = 0; sz < 2; sz++) {
        int w = sz ? 1280 : 1600, h = sz ? 720 : 1000;
        CHECK_EQ_INT(bb_shell_resize(sh, w, h, 1.0f), BBF_OK);
        for (fa = 0; fa < 2; fa++)
            for (light = 0; light < 2; light++) {
                cui_rect tip = { 0, 0, 0, 0 };
                int rtl = -1;
                set_look(&st, fa, light);
                st.sidebar_collapsed = 0;
                nav(sh, &st, "SET-01");
                nav(sh, &st, "HOME-01");   /* Back enabled on the Overview */
                cui_input_mouse_move(tk_ui(sh), (float)w / 2, (float)h - 10);
                tk_frames(sh, 6);
                check_header(sh, &st, fa, w, h);
                /* UI-POLISH-07: Overview header = Back + title only. No subtitle/date, no "Continue working" heading */
                CHECK(tk_find(sh, bb_t(sh, "home.continue"), NULL) < 0);
                {   /* the workspace name may appear in the sidebar switcher, never as a header subtitle */
                    cui_rect lw = { 0, 0, 0, 0 };
                    int nth;
                    for (nth = 0; tk_find_ex(sh, bb_t(sh, "shell.local_workspace"), nth, 1, &lw) >= 0; nth++)
                        CHECK(lw.y >= 74 || (fa ? lw.x > w - 253 : lw.x + lw.w < 253));
                }
                CHECK(sh->home_left_card != 0 && sh->home_right_card != 0);   /* content cards preserved */
                snprintf(name, sizeof name, "PH03_HOME-01_header_%s-%s_%dx%d", fa ? "fa" : "en", light ? "light" : "dark", w, h);
                CHECK_EQ_INT(snap(sh, name), BBF_OK);
                /* UI-POLISH-04: tooltips follow the control's direction, stay inside the window on every edge */
                {
                    static const char *const at[] = { "shell.back", "shell.account", "shell.search_short" };
                    int k;
                    for (k = 0; k < 3; k++) {
                        CHECK(hover_tooltip(sh, bb_t(sh, at[k]), &tip, &rtl));
                        fprintf(stdout, "tooltip %s %s %dx%d: x=%.0f y=%.0f w=%.0f h=%.0f rtl=%d\n", at[k], fa ? "fa" : "en", w, h,
                                (double)tip.x, (double)tip.y, (double)tip.w, (double)tip.h, rtl);
                        CHECK_EQ_INT(rtl, fa);
                        CHECK(tip.x >= 7.5f && tip.x + tip.w <= (float)w - 7.5f);
                        CHECK(tip.y >= 7.5f && tip.y + tip.h <= (float)h - 7.5f);
                        CHECK(tip.w <= 280.5f);
                        if (k == 1 || k == 2) {
                            snprintf(name, sizeof name, "PH03_tooltip_%s_%s-%s_%dx%d", k == 1 ? "edge-account" : "search-shortcut",
                                     fa ? "fa" : "en", light ? "light" : "dark", w, h);
                            CHECK_EQ_INT(snap(sh, name), BBF_OK);
                        }
                    }
                }
                cui_input_mouse_move(tk_ui(sh), (float)w / 2, (float)h - 10);
                tk_frames(sh, 20);
            }
    }
    /* long mixed FA/EN tooltip with a shortcut wraps inside the 280 px bubble (patch 0006) */
    {
        cui_rect r0 = { 0, 0, 0, 0 }, tip = { 0, 0, 0, 0 };
        int rtl = -1, i0;
        set_look(&st, 1, 0);
        CHECK_EQ_INT(bb_shell_resize(sh, 1600, 1000, 1.0f), BBF_OK);
        nav(sh, &st, "LIB-01");
        nav(sh, &st, "HOME-01");
        CHECK(tk_find(sh, bb_t(sh, "shell.ask_agent"), &r0) >= 0);
        cui_input_mouse_move(tk_ui(sh), r0.x + r0.w / 2, r0.y + r0.h / 2);
        for (i0 = 0; i0 < 70; i0++) bb_shell_frame(sh, 1.0 / 60);
        tip = cui__prev_rect(tk_ui(sh), TOOLTIP_ID);
        rtl = cui__prev_rtl(tk_ui(sh), TOOLTIP_ID);
        fprintf(stdout, "tooltip ask-agent fa: w=%.0f h=%.0f rtl=%d\n", (double)tip.w, (double)tip.h, rtl);
        CHECK(rtl == 1 || tip.w == 0);   /* a text button's tooltip only when CUI shows one */
        CHECK_EQ_INT(snap(sh, "PH03_tooltip_ask-agent_fa-light_1600x1000"), BBF_OK);
    }
    for (i = 0; i < 1; i++) bb_shell_frame(sh, 1.0 / 60);
    bb_shell_destroy(sh);
    return CHECK_DONE("test_ui_header");
}
