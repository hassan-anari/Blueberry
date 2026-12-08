/* B-UI: idle rendering regressions (owner report 2026-12-08: idle CPU 1.4-1.9 %, GPU 5.8-13.1 % on 27f99c6). Owner: B-UI.
 * A static UI must not ask for frames. After each headless frame this reads what the frame asked of the host
 * (cui_needs_redraw: another frame now; cui_next_wakeup: a timed frame) - the same answer the Win32 loop waits on.
 * Cases: idle Overview; pointer resting on a sidebar row (27f99c6 asked for a frame on every frame there); hover tint
 * really painted and removed; OV-03 open and idle; collapsed sidebar, FA; settings page; a running job asks for
 * a 0.5 s wakeup only while it runs. Headless: proves the scheduling, not a Windows CPU/GPU utilisation figure. */
#include "bb_shell_priv.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <string.h>

const unsigned char *bb_shell_pixels(bb_shell *sh, int *w, int *h);
static cui_ctx *ui_of(bb_shell *sh) { return (cui_ctx *)bb_shell_cui(sh); }

/* frames until one asks for nothing more; returns how many it took (cap+1 when it never settles) */
static int settle(bb_shell *sh, int cap) {
    int i;
    for (i = 1; i <= cap; i++) {
        bb_shell_frame(sh, 1.0 / 60);
        if (!cui_needs_redraw(ui_of(sh))) return i;
    }
    return cap + 1;
}

/* n steady frames with no input: how many of them asked for another frame, and the shortest wakeup asked */
static int busy_frames(bb_shell *sh, int n, float *min_wake) {
    int i, busy = 0;
    float mw = -1;
    for (i = 0; i < n; i++) {
        float w;
        bb_shell_frame(sh, 1.0 / 60);
        busy += cui_needs_redraw(ui_of(sh)) ? 1 : 0;
        w = cui_next_wakeup(ui_of(sh));
        if (w >= 0 && (mw < 0 || w < mw)) mw = w;
    }
    if (min_wake) *min_wake = mw;
    return busy;
}

static int find(bb_shell *sh, const char *name, cui_rect *r) {
    const cui_a11y_tree *t = cui_a11y_tree_get(ui_of(sh));
    int i;
    for (i = 0; t && i < t->count; i++)
        if (!strcmp(t->nodes[i].name, name) && t->nodes[i].rect.w > 0) { *r = t->nodes[i].rect; return 1; }
    return 0;
}

static uint32_t px(bb_shell *sh, int x, int y) {
    int w, h;
    const unsigned char *p = bb_shell_pixels(sh, &w, &h);
    const unsigned char *q = p + ((size_t)y * (size_t)w + (size_t)x) * 4;
    return ((uint32_t)q[0] << 16) | ((uint32_t)q[1] << 8) | q[2];
}

static void steady(bb_shell *sh, const char *tag) {
    float wake;
    int s = settle(sh, 60), b = busy_frames(sh, 120, &wake);
    fprintf(stdout, "idle %-28s settle %2d frames, then %d/120 frames asked for another, min wakeup %.2f s\n", tag, s, b, (double)wake);
    CHECK(s <= 60);
    CHECK_EQ_INT(b, 0);
    CHECK(wake < 0 || wake > 1.0f);    /* only slow timers (midnight date line, capped at an hour) */
}

static volatile int g_hold = 1;
static int held(bbf_job *j, void *arg) { (void)arg; bbf_job_progress(j, 0.3, "encode"); while (g_hold && !bbf_job_cancelled(j)) bbf_sleep_ms(2); return BBF_OK; }

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_jobs_config jc;
    bbf_jobs *js;
    bbf_ui_services svc;
    cui_rect nav = { 0, 0, 0, 0 };
    int fa;

    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 1;
    js = bbf_jobs_new(&jc, &e);
    memset(&svc, 0, sizeof svc);
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.jobs = js;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_idle");
    cui_a11y_enable(ui_of(sh), true);
    cui_input_mouse_move(ui_of(sh), 800, 995);

    for (fa = 0; fa < 2; fa++) {
        char tag[64];
        uint32_t before, during;
        bbf_error e2;
        bb_ui_state_set_locale(&st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
        bb_router_navigate_id(&st.router, "HOME-01", NULL, 0, &e2);
        snprintf(tag, sizeof tag, "%s Overview", fa ? "fa" : "en");
        steady(sh, tag);

        /* a pointer resting on a sidebar row: one or two frames for the tint, then nothing */
        CHECK(find(sh, bb_t(sh, "nav.settings"), &nav));
        before = px(sh, (int)(nav.x + nav.w / 2), (int)(nav.y + 3));
        cui_input_mouse_move(ui_of(sh), nav.x + nav.w / 2, nav.y + nav.h / 2);
        snprintf(tag, sizeof tag, "%s pointer resting on nav", fa ? "fa" : "en");
        steady(sh, tag);
        during = px(sh, (int)(nav.x + nav.w / 2), (int)(nav.y + 3));
        CHECK(during != before);                                  /* the hover tint is really painted */
        cui_input_mouse_move(ui_of(sh), 800, 995);
        snprintf(tag, sizeof tag, "%s pointer left nav", fa ? "fa" : "en");
        steady(sh, tag);
        CHECK(px(sh, (int)(nav.x + nav.w / 2), (int)(nav.y + 3)) == before);   /* and removed */

        /* OV-03 open and idle */
        bb_overlay_set(sh, BB_OV_JOBS, 0);
        snprintf(tag, sizeof tag, "%s OV-03 open", fa ? "fa" : "en");
        steady(sh, tag);
        bb_overlay_set(sh, BB_OV_NONE, 0);
        steady(sh, "OV-03 closed");

        /* collapsed sidebar, settings page */
        st.sidebar_collapsed = 1;
        snprintf(tag, sizeof tag, "%s collapsed sidebar", fa ? "fa" : "en");
        steady(sh, tag);
        st.sidebar_collapsed = 0;
        bb_router_navigate_id(&st.router, "SET-01", NULL, 0, &e2);
        snprintf(tag, sizeof tag, "%s SET-01", fa ? "fa" : "en");
        steady(sh, tag);
    }

    /* job updates still arrive: a running job asks for a 0.5 s wakeup (no continuous frames), and only while it runs */
    {
        bbf_job *j = bbf_job_submit(js, "core", "Render", held, NULL, &e);
        float wake;
        int k, b;
        for (k = 0; k < 500 && j && bbf_job_get_state(j) != BBF_JOB_RUNNING; k++) bbf_sleep_ms(2);
        settle(sh, 60);
        b = busy_frames(sh, 60, &wake);
        fprintf(stdout, "idle job running: %d/60 frames asked for another, min wakeup %.2f s\n", b, (double)wake);
        CHECK_EQ_INT(b, 0);
        CHECK(wake > 0.0f && wake <= 0.51f);
        g_hold = 0;
        if (j) { bbf_job_wait(j, 5000); bbf_job_release(j); }
        steady(sh, "job finished");
    }

    bb_shell_destroy(sh);
    bbf_jobs_free(js);
    return CHECK_DONE("test_ui_idle");
}
