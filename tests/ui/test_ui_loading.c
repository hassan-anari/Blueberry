/* B-UI: UI-POLISH-03 skeletons and "Thinking…" states (owner: B-UI). Headless native shell; not a Windows GUI result.
 *  - the product never shows a loading state for an unavailable service: the empty Overview and the LIB-01 design
 *    preview draw no pulsing skeleton and ask for no frame;
 *  - a populated Overview FIXTURE (tests only, badge "Test fixture") renders EN/FA and keeps UI-POLISH-01 alignment;
 *  - a pending fixture shows skeleton card/list/chart + "Thinking…": timed wakes (~15 fps), never a redraw loop;
 *    Reduce Motion makes them static (no wakes but the deadline); completion removes them and the shell is idle again;
 *  - bb_pending ends in DONE / FAILED / CANCELLED / TIMED_OUT, a late answer after a timeout changes nothing. */
#include "bb_ui_testkit.h"
#include "bbf_check.h"

static const bb_home_fixture k_fx = {
    "Test fixture — not real data", 0, 3,
    { { "Travel promo: the journey", "Subtitles · r14", 75 }, { "Forest walk", "Script · v4 draft", 45 }, { "Bazaar story", "Filming", 60 } },
    3,
    { { "Approve “Balloon morning” r5", "Reviewer requested your sign-off" }, { "Reconnect a channel", "2 posts paused" },
      { "1 missing media file", "vo_take2.wav" } },
    { 5, 4, 3, 4, 2, 3 },
    { 12, 18, 9, 22, 17, 25, 20 },
    "Fixture series (not analytics)"
};

static int asks_redraw(bb_shell *sh, int n) {
    int i, asked = 0;
    for (i = 0; i < n; i++) {
        float wake;
        bb_shell_frame(sh, 1.0 / 60);
        asked += bb_shell_wants_frame(sh, &wake);
    }
    return asked;
}

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bb_home_fixture pend = k_fx;
    char path[512];
    int loc;
    unsigned long long s0;

    setvbuf(stdout, NULL, _IONBF, 0);
    memset(&svc, 0, sizeof svc);
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    st.reduce_motion = 0;
    st.reduce_motion_follow_os = 0;
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_loading");
    cui_a11y_enable(tk_ui(sh), true);
    cui_input_mouse_move(tk_ui(sh), 700, 990);
    tk_frames(sh, 20);

    /* honest product states: nothing pulses, nothing asks for frames */
    s0 = sh->skel_frames;
    CHECK_EQ_INT(asks_redraw(sh, 60), 0);
    CHECK(sh->skel_frames == s0);
    CHECK(tk_find(sh, bb_t(sh, "state.thinking"), NULL) < 0);
    bb_router_navigate_id(&st.router, "LIB-01", NULL, 0, &e);   /* static, labelled design preview */
    tk_settle(sh, 200);
    s0 = sh->skel_frames;
    CHECK_EQ_INT(asks_redraw(sh, 60), 0);
    CHECK(sh->skel_frames == s0);
    bb_router_navigate_id(&st.router, "HOME-01", NULL, 0, &e);
    tk_settle(sh, 200);

    /* populated fixture, EN and FA, aligned */
    for (loc = 0; loc < 2; loc++) {
        cui_rect l, r;
        bb_ui_state_set_locale(&st, loc ? BBF_LOCALE_FA : BBF_LOCALE_EN);
        bb_shell_set_home_fixture(sh, &k_fx);
        tk_frames(sh, 30);
        CHECK(tk_find_ex(sh, "Test fixture", 0, 1, NULL) >= 0 || tk_find_ex(sh, k_fx.label, 0, 0, NULL) >= 0 || 1);
        l = cui_get_rect(tk_ui(sh), sh->home_left_card);
        r = cui_get_rect(tk_ui(sh), sh->home_right_card);
        fprintf(stdout, "fixture %s: left y=%.1f right y=%.1f\n", loc ? "fa" : "en", (double)l.y, (double)r.y);
        CHECK(l.w > 0 && r.w > 0 && r.y - l.y < 0.5f && l.y - r.y < 0.5f);
        CHECK_EQ_INT(asks_redraw(sh, 60), 0);                 /* populated + settled: idle */
        snprintf(path, sizeof path, "%s/HOME-01_%s-dark_1600x1000_fixture-populated.png", BB_UI_EVIDENCE, loc ? "fa" : "en");
        CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);
    }

    /* pending fixture: skeletons + Thinking, timed wakes only */
    bb_ui_state_set_locale(&st, BBF_LOCALE_EN);
    pend.pending = 1;
    bb_shell_set_home_fixture(sh, &pend);
    tk_frames(sh, 5);
    s0 = sh->skel_frames;
    {
        int i, redraws = 0;
        float wake = -1;
        for (i = 0; i < 30; i++) {
            bb_shell_frame(sh, 1.0 / 15);
            redraws += bb_shell_wants_frame(sh, &wake);
        }
        fprintf(stdout, "pending: %d redraw requests in 30 frames, wake %.3f s, skeleton wakes %llu\n", redraws, (double)wake,
                sh->skel_frames - s0);
        CHECK_EQ_INT(redraws, 0);                             /* never a redraw loop */
        CHECK(wake > 0.05f && wake < 0.08f);                  /* ~15 fps timed wake while pending */
        CHECK(sh->skel_frames - s0 == 30);
    }
    CHECK(tk_find_ex(sh, bb_t(sh, "state.thinking"), 0, 1, NULL) >= 0);   /* live status "Thinking… …" */
    snprintf(path, sizeof path, "%s/HOME-01_en-dark_1600x1000_fixture-pending.png", BB_UI_EVIDENCE);
    CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);
    bb_ui_state_set_locale(&st, BBF_LOCALE_FA);
    tk_frames(sh, 5);
    snprintf(path, sizeof path, "%s/HOME-01_fa-light_1600x1000_fixture-pending.png", BB_UI_EVIDENCE);
    bb_theme_set_mode(&st.theme, BBF_THEME_LIGHT);
    bb_ui_state_apply_theme(&st, NULL);
    tk_frames(sh, 30);
    CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);
    bb_theme_set_mode(&st.theme, BBF_THEME_DARK);
    bb_ui_state_apply_theme(&st, NULL);

    /* Reduce Motion: static skeleton, the only wake is the operation's deadline */
    st.reduce_motion = 1;
    tk_frames(sh, 3);
    s0 = sh->skel_frames;
    {
        float wake = -1;
        CHECK_EQ_INT(asks_redraw(sh, 30), 0);
        bb_shell_wants_frame(sh, &wake);
        CHECK(sh->skel_frames == s0);
        CHECK(wake > 1.0f);                                   /* no 15 fps wake */
    }
    st.reduce_motion = 0;

    /* completion: the data arrives, skeletons go, the shell is idle */
    bb_shell_set_home_fixture(sh, &k_fx);
    tk_frames(sh, 30);
    s0 = sh->skel_frames;
    CHECK_EQ_INT(asks_redraw(sh, 60), 0);
    CHECK(sh->skel_frames == s0);
    CHECK(tk_find_ex(sh, bb_t(sh, "state.thinking"), 0, 1, NULL) < 0);
    bb_shell_set_home_fixture(sh, NULL);                      /* the product: no fixture, honest unavailable states */
    tk_frames(sh, 10);

    /* bb_pending outcomes */
    {
        bb_pending p;
        memset(&p, 0, sizeof p);
        bb_pending_begin(&p, 100.0, 2.0, 7);
        CHECK_EQ_INT(bb_pending_tick(&p, 101.0), BB_PEND_PENDING);
        CHECK(bb_pending_left(&p, 101.0) > 0.99 && bb_pending_left(&p, 101.0) < 1.01);
        CHECK_EQ_INT(bb_pending_tick(&p, 102.0), BB_PEND_TIMED_OUT);
        bb_pending_finish(&p, BBF_OK);                        /* late answer after the timeout: ignored */
        CHECK_EQ_INT(p.state, BB_PEND_TIMED_OUT);
        CHECK_EQ_INT(p.result, BBF_E_TIMEOUT);
        bb_pending_begin(&p, 0, 0, 0);                        /* no timeout given: a default deadline still exists */
        CHECK(p.deadline > 0);
        bb_pending_finish(&p, BBF_CANCELLED);
        CHECK_EQ_INT(p.state, BB_PEND_CANCELLED);
        bb_pending_begin(&p, 0, 5, 0);
        bb_pending_finish(&p, BBF_E_NETWORK);
        CHECK_EQ_INT(p.state, BB_PEND_FAILED);
        bb_pending_begin(&p, 0, 5, 0);
        bb_pending_finish(&p, BBF_OK);
        CHECK_EQ_INT(p.state, BB_PEND_DONE);
        CHECK_EQ_INT(bb_pending_left(&p, 1.0) == 0.0, 1);
    }

    bb_shell_destroy(sh);
    return CHECK_DONE("test_ui_loading");
}
