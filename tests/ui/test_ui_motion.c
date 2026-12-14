/* B-UI: owner polish requests UI-POLISH-01 (Overview card alignment) and UI-POLISH-02 (restrained transitions).
 * Owner: B-UI. Headless native shell, real CUI input; not a Windows GUI result.
 *  01: in the two-column Overview the first right card ("Waiting for you") and the first left card ("Set up your
 *      workspace", under "Continue working") share one top edge: EN/FA, Dark/Light, 1600 and 1440 wide; stacked
 *      below 1440 (right column under the left), so no alignment is imposed there.
 *  02: page change, agent dock and sidebar transitions run 140..220 ms, then the shell asks for NO frame (idle: 0 of
 *      120 frames); Reduce Motion snaps in the same frame; a reversed (interrupted) dock transition continues from the
 *      value on screen without a jump and settles; a closing dock exposes no controls; the close button returns focus
 *      to "Ask Agent"; the dock sits on the trailing edge (right EN, left FA); a minimized window snaps. */
#include "bb_ui_testkit.h"
#include "bbf_check.h"

static cui_rect rect_of(bb_shell *sh, cui_id id) { return cui_get_rect(tk_ui(sh), id); }

/* frames until no transition moves; returns the number of frames that moved */
static int run_transition(bb_shell *sh) {
    int n = 0;
    while (n < 200) {
        bb_shell_frame(sh, 1.0 / 60);
        if (!(sh->mo_nav.active || sh->mo_dock.active || sh->mo_side.active)) break;
        n++;
    }
    return n;
}

/* after settling: how many of 120 frames still ask for another */
static int idle_requests(bb_shell *sh) {
    unsigned long long r0;
    int i, asked = 0;
    cui_input_mouse_move(tk_ui(sh), 700, 990);   /* pointer on empty content: no hover, no tooltip pending */
    tk_frames(sh, 2);
    tk_settle(sh, 400);
    r0 = sh->motion_frames;
    for (i = 0; i < 120; i++) {
        float wake;
        bb_shell_frame(sh, 1.0 / 60);
        asked += bb_shell_wants_frame(sh, &wake);
    }
    return asked + (int)(sh->motion_frames - r0);
}

static void check_alignment(bb_shell *sh, bb_ui_state *st, const char *tag) {
    cui_rect l, r;
    bbf_error e;
    bb_router_navigate_id(&st->router, "HOME-01", NULL, 0, &e);
    tk_frames(sh, 30);
    l = rect_of(sh, sh->home_left_card);
    r = rect_of(sh, sh->home_right_card);
    fprintf(stdout, "align %s: left card y=%.1f right card y=%.1f (heading %.1f)\n", tag, (double)l.y, (double)r.y, (double)sh->home_head_h);
    CHECK(l.w > 0 && r.w > 0);
    CHECK(sh->home_head_h == 0.0f);   /* UI-POLISH-07: no "Continue working" heading above the cards */
    CHECK(r.y - l.y < 0.5f && l.y - r.y < 0.5f);
    if (bb_rtl(sh)) CHECK(r.x + r.w <= l.x + 1);   /* RTL: the right-hand column of LTR is on the left */
    else CHECK(r.x >= l.x + l.w - 1);
}

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    int loc, light, n;
    char path[512];

    setvbuf(stdout, NULL, _IONBF, 0);
    memset(&svc, 0, sizeof svc);
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    st.reduce_motion = 0;
    st.reduce_motion_follow_os = 0;
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_motion");
    cui_a11y_enable(tk_ui(sh), true);
    tk_frames(sh, 10);
    CHECK(!sh->mo_nav.active && sh->mo_nav.value == 1.0f);   /* nothing animates in at startup */

    /* ---------------- UI-POLISH-01 */
    for (loc = 0; loc < 2; loc++)
        for (light = 0; light < 2; light++) {
            char tag[48];
            bb_ui_state_set_locale(&st, loc ? BBF_LOCALE_FA : BBF_LOCALE_EN);
            bb_theme_set_mode(&st.theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
            bb_ui_state_apply_theme(&st, NULL);
            snprintf(tag, sizeof tag, "%s-%s 1600", loc ? "fa" : "en", light ? "light" : "dark");
            check_alignment(sh, &st, tag);
            snprintf(path, sizeof path, "%s/HOME-01_%s-%s_1600x1000_aligned.png", BB_UI_EVIDENCE, loc ? "fa" : "en", light ? "light" : "dark");
            CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);
        }
    bb_shell_resize(sh, 1440, 900, 1.0f);
    check_alignment(sh, &st, "fa-light 1440");
    bb_ui_state_set_locale(&st, BBF_LOCALE_EN);
    check_alignment(sh, &st, "en-light 1440");
    bb_shell_resize(sh, 1280, 800, 1.0f);                     /* stacked: the right column follows the left */
    tk_frames(sh, 10);
    fprintf(stdout, "stacked 1280: left y=%.1f right y=%.1f\n", (double)rect_of(sh, sh->home_left_card).y, (double)rect_of(sh, sh->home_right_card).y);
    CHECK(rect_of(sh, sh->home_right_card).y > rect_of(sh, sh->home_left_card).y + 50);
    bb_shell_resize(sh, 1600, 1000, 1.0f);
    bb_theme_set_mode(&st.theme, BBF_THEME_DARK);
    bb_ui_state_apply_theme(&st, NULL);
    tk_frames(sh, 10);

    /* ---------------- UI-POLISH-02: page change */
    CHECK(idle_requests(sh) == 0);
    bb_router_navigate_id(&st.router, "SET-01", NULL, 0, &e);
    n = run_transition(sh);
    fprintf(stdout, "page change: %d frames at 60 Hz\n", n);
    CHECK(n >= 7 && n <= 14);                                 /* 0.18 s: about 11 frames */
    CHECK(sh->mo_nav.value == 1.0f);
    CHECK_EQ_INT(idle_requests(sh), 0);                       /* settled: no frame asked for */
    /* a navigation during a page transition restarts the new page's fade and settles */
    bb_router_navigate_id(&st.router, "HOME-01", NULL, 0, &e);
    tk_frames(sh, 4);
    CHECK(sh->mo_nav.active && sh->mo_nav.value > 0.0f && sh->mo_nav.value < 1.0f);
    bb_router_back(&st.router);
    n = run_transition(sh);
    CHECK(n >= 7 && n <= 14);
    CHECK_EQ_INT(idle_requests(sh), 0);
    bb_router_navigate_id(&st.router, "HOME-01", NULL, 0, &e);
    run_transition(sh);

    /* ---------------- agent dock: open with its trigger, trailing edge, close with its button, focus back */
    for (loc = 0; loc < 2; loc++) {
        cui_rect dock = { 0, 0, 0, 0 }, content = { 0, 0, 0, 0 };
        int dock_idx;
        bb_ui_state_set_locale(&st, loc ? BBF_LOCALE_FA : BBF_LOCALE_EN);
        tk_frames(sh, 5);
        CHECK(tk_click(sh, bb_t(sh, "shell.ask_agent")));
        n = run_transition(sh);
        fprintf(stdout, "dock open (%s): %d frames\n", loc ? "fa" : "en", n);
        CHECK(n >= 8 && n <= 15);                             /* 0.20 s */
        CHECK(sh->dock_open && sh->mo_dock.value == 1.0f);
        dock_idx = tk_find(sh, bb_t(sh, "common.close"), &dock);
        CHECK(dock_idx >= 0);
        CHECK(tk_find(sh, bb_t(sh, "shell.ask_agent"), &content) >= 0);
        if (dock_idx >= 0) {                                  /* dock.x is meaningful only when the lookup succeeded */
            if (loc) CHECK(dock.x < 600);                     /* FA: leading edge is right, the dock is on the left */
            else CHECK(dock.x > 1000);
        }
        CHECK_EQ_INT(idle_requests(sh), 0);
        snprintf(path, sizeof path, "%s/OV-01_%s-dark_1600x1000_dock.png", BB_UI_EVIDENCE, loc ? "fa" : "en");
        CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);
        {
            cui_rect cr = { 0, 0, 0, 0 };
            int idx = tk_find(sh, bb_t(sh, "common.close"), &cr);
            CHECK(idx >= 0);
            if (idx >= 0)
                fprintf(stdout, "close control #%d at %.0f,%.0f %.0fx%.0f\n", idx, (double)cr.x, (double)cr.y, (double)cr.w, (double)cr.h);
        }
        CHECK(tk_click(sh, bb_t(sh, "common.close")));
        tk_frames(sh, 1);
        CHECK(!sh->dock_open);
        CHECK(tk_find(sh, bb_t(sh, "common.close"), NULL) < 0);   /* a closing dock has no controls */
        CHECK(cui_focused_id(tk_ui(sh)) == sh->dock_opener);       /* focus back on "Ask Agent" */
        run_transition(sh);
        CHECK(sh->mo_dock.value == 0.0f);
        CHECK_EQ_INT(idle_requests(sh), 0);
    }
    bb_ui_state_set_locale(&st, BBF_LOCALE_EN);

    /* ---------------- interruption: reverse the dock half-way (Ctrl+J twice) */
    {
        float before, prev;
        int i, mono = 1;
        tk_key(sh, CUI_KEY_J, CUI_MOD_PRIMARY);
        tk_frames(sh, 3);
        before = sh->mo_dock.value;
        CHECK(sh->dock_open && before > 0.05f && before < 0.95f);
        cui_input_key(tk_ui(sh), CUI_KEY_J, true, CUI_MOD_PRIMARY);   /* the reversing key press */
        bb_shell_frame(sh, 1.0 / 60);
        before = sh->mo_dock.value;                                    /* on screen when the reversal starts */
        cui_input_key(tk_ui(sh), CUI_KEY_J, false, CUI_MOD_PRIMARY);
        bb_shell_frame(sh, 1.0 / 60);
        fprintf(stdout, "reverse: at %.3f, next frame %.3f\n", (double)before, (double)sh->mo_dock.value);
        CHECK(!sh->dock_open);
        CHECK(sh->mo_dock.value < before && sh->mo_dock.value > before - 0.25f);   /* continues from there: no jump */
        prev = sh->mo_dock.value;
        for (i = 0; i < 60 && sh->mo_dock.active; i++) {
            bb_shell_frame(sh, 1.0 / 60);
            if (sh->mo_dock.value > prev + 0.0001f) mono = 0;
            prev = sh->mo_dock.value;
        }
        CHECK(mono);
        CHECK(!sh->mo_dock.active && sh->mo_dock.value == 0.0f);
        CHECK(i <= 14);                                       /* never longer than one full transition */
        CHECK_EQ_INT(idle_requests(sh), 0);
    }

    /* ---------------- sidebar collapse/expand: exact widths at rest */
    {
        cui_rect sb;
        CHECK(tk_click(sh, bb_t(sh, "shell.collapse")));
        n = run_transition(sh);
        CHECK(n >= 8 && n <= 15);
        CHECK(tk_find(sh, bb_t(sh, "shell.expand"), &sb) >= 0);
        CHECK_EQ_INT(idle_requests(sh), 0);
        CHECK(tk_click(sh, bb_t(sh, "shell.expand")));
        n = run_transition(sh);
        CHECK(n >= 8 && n <= 15);
        CHECK(sh->mo_side.value == 0.0f && !st.sidebar_collapsed);
    }

    /* ---------------- Reduce Motion: every transition snaps in the frame that changes the state */
    st.reduce_motion = 1;
    tk_frames(sh, 2);
    bb_router_navigate_id(&st.router, "SET-01", NULL, 0, &e);
    bb_shell_frame(sh, 1.0 / 60);
    CHECK(!sh->mo_nav.active && sh->mo_nav.value == 1.0f);
    CHECK(tk_click(sh, bb_t(sh, "shell.collapse")));
    CHECK(!sh->mo_side.active && sh->mo_side.value == 1.0f);
    tk_key(sh, CUI_KEY_J, CUI_MOD_PRIMARY);
    CHECK(!sh->mo_dock.active && sh->mo_dock.value == 1.0f);
    tk_key(sh, CUI_KEY_J, CUI_MOD_PRIMARY);
    CHECK(sh->mo_dock.value == 0.0f);
    CHECK_EQ_INT(idle_requests(sh), 0);
    st.reduce_motion = 0;
    st.sidebar_collapsed = 0;
    tk_frames(sh, 2);
    run_transition(sh);

    /* ---------------- minimized window: snaps, no frames */
    sh->minimized = 1;
    bb_router_navigate_id(&st.router, "HOME-01", NULL, 0, &e);
    bb_shell_frame(sh, 1.0 / 60);
    CHECK(!sh->mo_nav.active);
    sh->minimized = 0;

    /* ---------------- the transition primitive itself */
    {
        bb_motion m;
        bb_motion_init(&m, 0.0f);
        bb_motion_set(&m, 1.0f, 0.2f, 0);
        CHECK(m.active);
        CHECK(bb_motion_step(&m, 5.0f) == 1);                 /* an idle-sized dt is capped: no skipped transition */
        CHECK(m.value > 0.0f && m.value < 1.0f);
        bb_motion_set(&m, 1.0f, 0.2f, 1);
        CHECK(!m.active && m.value == 1.0f);
        bb_motion_set(&m, 0.0f, 0.2f, 0);
        for (n = 0; n < 100 && bb_motion_step(&m, 1.0f / 60); n++) {}
        CHECK(m.value == 0.0f && n >= 10 && n <= 13);
    }

    bb_shell_destroy(sh);
    return CHECK_DONE("test_ui_motion");
}
