/* B-UI: OV-03 job center / notifications popover interaction regressions (owner: B-UI).
 * Owner report 2026-12-08 on the 27f99c6 Windows artifact: the popover could not be dismissed reliably after opening
 * Jobs or Notifications. Drives the headless native shell with real pointer and keyboard input (the same CUI input
 * path the Win32 backend feeds) and checks the one authoritative overlay state against what CUI shows:
 *   same trigger toggles; Jobs <-> Notifications switches the tab; outside click and Escape dismiss; navigation
 *   (sidebar click, Alt+Left, programmatic route change) closes; focus returns to the opener after Escape; nothing
 *   reopens on its own after a dismissal; the panel sits under its trigger inside the window in EN and FA, also
 *   across a live locale switch; the job rows and live region stay. Headless; not a Windows GUI result. */
#include "bb_shell_priv.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <string.h>

static void frames(bb_shell *sh, int n) {
    int i;
    for (i = 0; i < n; i++) bb_shell_frame(sh, 1.0 / 60);
}
static cui_ctx *ui_of(bb_shell *sh) { return (cui_ctx *)bb_shell_cui(sh); }
static const cui_a11y_tree *tree(bb_shell *sh) { return cui_a11y_tree_get(ui_of(sh)); }

/* the nth control (0-based, tree order) with this accessible name */
static int find_nth(bb_shell *sh, const char *name, int nth, cui_rect *r) {
    const cui_a11y_tree *t = tree(sh);
    int i;
    for (i = 0; t && i < t->count; i++)
        if (!strcmp(t->nodes[i].name, name) && t->nodes[i].rect.w > 0 && nth-- == 0) {
            if (r) *r = t->nodes[i].rect;
            return i;
        }
    return -1;
}
static int find(bb_shell *sh, const char *name, cui_rect *r) { return find_nth(sh, name, 0, r); }

static void click_at(bb_shell *sh, float x, float y) {
    cui_ctx *ui = ui_of(sh);
    cui_input_mouse_move(ui, x, y);
    frames(sh, 2);
    cui_input_mouse_button(ui, CUI_MOUSE_LEFT, true);
    frames(sh, 1);
    cui_input_mouse_button(ui, CUI_MOUSE_LEFT, false);
    frames(sh, 1);
}

static int click_nth(bb_shell *sh, const char *name, int nth) {
    cui_rect r = { 0, 0, 0, 0 };
    if (find_nth(sh, name, nth, &r) < 0) { fprintf(stderr, "control not found: %s #%d\n", name, nth); return 0; }
    click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
    return 1;
}
static int click(bb_shell *sh, const char *name) { return click_nth(sh, name, 0); }

static void key(bb_shell *sh, int k, int mods) {
    cui_ctx *ui = ui_of(sh);
    cui_input_key(ui, (cui_key)k, true, mods);
    frames(sh, 1);
    cui_input_key(ui, (cui_key)k, false, mods);
    frames(sh, 1);
}

/* what the user sees, after the transition settled: 0 closed, 1 Jobs tab, 2 Notifications tab */
static int shown(bb_shell *sh) {
    frames(sh, 25);
    if (!cui_popover_is_open(ui_of(sh), "ov-03")) return 0;
    return bb_overlay_tab(sh) == 1 ? 2 : 1;
}

/* consistency of the single state with CUI, and no reopening for a while */
static int stays(bb_shell *sh, int want) {
    int i;
    for (i = 0; i < 3; i++)
        if (shown(sh) != want || (bb_overlay_open(sh) != 0) != (want != 0)) return 0;
    return 1;
}

static int inside(cui_rect a, float w, float h) { return a.x >= 0 && a.y >= 0 && a.x + a.w <= w + 0.5f && a.y + a.h <= h + 0.5f; }

static void placement(bb_shell *sh, const char *tag) {
    cui_rect trig = { 0, 0, 0, 0 }, panel;
    int fa = bb_rtl(sh);
    CHECK(find(sh, bb_t(sh, "shell.jobs"), &trig) >= 0);
    panel = bb_overlay_panel_rect(sh);
    fprintf(stdout, "ov-03 %s trigger [%.0f,%.0f %.0fx%.0f] panel [%.0f,%.0f %.0fx%.0f]\n", tag, (double)trig.x, (double)trig.y,
            (double)trig.w, (double)trig.h, (double)panel.x, (double)panel.y, (double)panel.w, (double)panel.h);
    CHECK(panel.w > 300 && panel.h > 60);
    CHECK(inside(panel, 1600, 1000));
    CHECK(panel.y >= trig.y + trig.h);                       /* below the trigger */
    CHECK(panel.y - (trig.y + trig.h) < 24);
    if (fa) CHECK(panel.x <= trig.x + 1 && panel.x + panel.w > trig.x + trig.w);   /* RTL: opens towards the content */
    else CHECK(panel.x + panel.w >= trig.x + trig.w - 1 && panel.x < trig.x);       /* LTR: same, mirrored */
}

static volatile int g_hold = 1;
static int held(bbf_job *j, void *arg) { (void)arg; bbf_job_progress(j, 0.4, "encode"); while (g_hold && !bbf_job_cancelled(j)) bbf_sleep_ms(2); return BBF_OK; }

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_jobs_config jc;
    bbf_jobs *js;
    bbf_job *j;
    bbf_ui_services svc;
    int loc;
    cui_rect content = { 0, 0, 0, 0 };

    setvbuf(stdout, NULL, _IONBF, 0);
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 1;
    js = bbf_jobs_new(&jc, &e);
    CHECK(js != NULL);
    j = js ? bbf_job_submit(js, "core", "Render travel-promo", held, NULL, &e) : NULL;
    memset(&svc, 0, sizeof svc);
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.jobs = js;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_overlay");
    cui_a11y_enable(ui_of(sh), true);
    frames(sh, 10);

    for (loc = 0; loc < 2; loc++) {
        const char *jobs, *bell;
        bb_ui_state_set_locale(&st, loc ? BBF_LOCALE_FA : BBF_LOCALE_EN);
        frames(sh, 20);
        jobs = bb_t(sh, "shell.jobs");
        bell = bb_t(sh, "shell.notifications");
        content.x = loc ? 400 : 1000; content.y = 600; content.w = content.h = 1;

        /* 1. the same trigger toggles (Jobs) */
        CHECK(click(sh, jobs));
        CHECK(stays(sh, 1));
        placement(sh, loc ? "fa" : "en");
        CHECK(find(sh, "Render travel-promo", NULL) >= 0);           /* job data shown */
        CHECK(click(sh, jobs));
        CHECK(stays(sh, 0));

        /* 2. the same trigger toggles (Notifications) - the reported failure: it reopened on every click */
        CHECK(click(sh, bell));
        CHECK(stays(sh, 2));
        CHECK(click(sh, bell));
        CHECK(stays(sh, 0));

        /* 3. switching triggers selects the tab without closing */
        CHECK(click(sh, jobs));
        CHECK(stays(sh, 1));
        CHECK(click(sh, bell));
        CHECK(stays(sh, 2));
        CHECK(click(sh, jobs));
        CHECK(stays(sh, 1));

        /* 4. outside click dismisses, and nothing reopens it */
        click_at(sh, content.x, content.y);
        CHECK(stays(sh, 0));
        CHECK(click(sh, bell));
        CHECK(stays(sh, 2));
        click_at(sh, content.x, content.y);
        CHECK(stays(sh, 0));

        /* 5. Escape dismisses and returns focus to the opener */
        CHECK(click(sh, jobs));
        CHECK(stays(sh, 1));
        key(sh, CUI_KEY_ESCAPE, 0);
        CHECK(stays(sh, 0));
        CHECK(!strcmp(bb_shell_focus_name(sh), jobs));
        CHECK(click(sh, bell));
        CHECK(stays(sh, 2));
        key(sh, CUI_KEY_ESCAPE, 0);
        CHECK(stays(sh, 0));
        CHECK(!strcmp(bb_shell_focus_name(sh), bell));

        /* 6. navigation closes it: sidebar click, Alt+Left, a route change from anywhere */
        CHECK(click(sh, jobs));
        CHECK(stays(sh, 1));
        CHECK(click(sh, bb_t(sh, "nav.settings")));
        CHECK(stays(sh, 0));
        CHECK(click(sh, jobs));
        CHECK(stays(sh, 1));
        key(sh, CUI_KEY_LEFT, CUI_MOD_ALT);
        CHECK(stays(sh, 0));
        CHECK(click(sh, bell));
        CHECK(stays(sh, 2));
        {
            bbf_error e2;
            bb_router_navigate_id(&st.router, "LIB-01", NULL, 0, &e2);
        }
        CHECK(stays(sh, 0));
        {
            bbf_error e2;
            bb_router_navigate_id(&st.router, "HOME-01", NULL, 0, &e2);
        }
        frames(sh, 10);

        /* 7. the Overview "Job center" button (second control of that name) opens the same popover and toggles it */
        CHECK(click_nth(sh, jobs, 1));
        CHECK(stays(sh, 1));
        CHECK(click_nth(sh, jobs, 1));
        CHECK(stays(sh, 0));
    }

    /* 8. a live locale switch keeps it open and re-anchors it in the other direction */
    bb_ui_state_set_locale(&st, BBF_LOCALE_EN);
    frames(sh, 10);
    CHECK(click(sh, bb_t(sh, "shell.jobs")));
    CHECK(stays(sh, 1));
    bb_ui_state_set_locale(&st, BBF_LOCALE_FA);
    CHECK(stays(sh, 1));
    placement(sh, "en->fa");
    bb_ui_state_set_locale(&st, BBF_LOCALE_EN);
    CHECK(stays(sh, 1));
    placement(sh, "fa->en");
    key(sh, CUI_KEY_ESCAPE, 0);
    CHECK(stays(sh, 0));

    g_hold = 0;
    if (j) { bbf_job_wait(j, 5000); bbf_job_release(j); }
    bb_shell_destroy(sh);
    bbf_jobs_free(js);
    return CHECK_DONE("test_ui_overlay");
}
