/* PH06-MA-I04 B1 / B (headless regression, ctest): the OV-03 Job Center drawer on A's real job service (bbf_jobs), in the
 * headless native shell (same CUI layout and accessibility tree as the Win32 window; not a Windows GUI result).
 *   five jobs (four finished, one running) and twelve jobs (four finished, one running, seven queued), at 1280x720 and
 *   1600x1000, EN and FA:
 *   - the drawer lies inside the window (CUI caps a popover at 420 px and does not clip it) (bottom margin kept), the job list and the footer lie inside the drawer and the
 *     footer is below the list (run 48684191228: the fifth row and the footer were drawn outside the drawer);
 *   - with twelve jobs at 1280x720 the list scrolls (its content is taller than its viewport);
 *   - keyboard: the last row's Cancel, focused, is scrolled into the list viewport;
 *   - every Cancel has its own accessible name; the running job's bar is a named PROGRESS element with its value.
 * Writes PNGs of each state when BB_UI_EVIDENCE is set. */
#include "bb_ui_testkit.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include <cui/cui_a11y.h>
#include <stdio.h>
#include <string.h>

static volatile int g_release;
static void nap(void) { bbf_sleep_ms(2); }
static int quick_job(bbf_job *j, void *arg) { (void)arg; bbf_job_progress(j, 1.0, "done"); return BBF_OK; }
static int held_job(bbf_job *j, void *arg) {
    (void)arg;
    bbf_job_progress(j, 0.5, "encode");
    while (!g_release && !bbf_job_cancelled(j)) nap();
    return BBF_OK;
}
static int inside(cui_rect r, cui_rect o, float tol) {
    return r.x >= o.x - tol && r.y >= o.y - tol && r.x + r.w <= o.x + o.w + tol && r.y + r.h <= o.y + o.h + tol;
}
static int find_role(bb_shell *sh, int role, const char *name, cui_rect *r, cui_id *id) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++)
        if ((int)t->nodes[i].role == role && (!name || (t->nodes[i].name && !strcmp(t->nodes[i].name, name)))) {
            if (r) *r = t->nodes[i].rect;
            if (id) *id = t->nodes[i].id;
            return i;
        }
    return -1;
}

static void check_state(bb_shell *sh, bb_ui_state *st, int w, int h, int loc, int njobs, int expect_scroll) {
    const char *L = loc == BBF_LOCALE_FA ? "fa" : "en";
    cui_rect panel, foot = { 0, 0, 0, 0 }, list = { 0, 0, 0, 0 }, win = { 0, 0, (float)w, (float)h };
    const cui_a11y_tree *t;
    char cancel[64], path[600];
    int i, ncancel = 0, dup = 0, last = -1, first = -1;
    bb_shell_resize(sh, w, h, 1.0f);
    bb_ui_state_set_locale(st, loc);
    bb_overlay_set(sh, BB_OV_JOBS, 0);
    tk_frames(sh, 40);
    panel = bb_overlay_panel_rect(sh);
    t = cui_a11y_tree_get(tk_ui(sh));
    CHECK(t != NULL && panel.w > 0 && panel.h > 0);
    if (!t) return;
    fprintf(stdout, "%s %dx%d %d jobs: drawer %.0f,%.0f %.0fx%.0f\n", L, w, h, njobs, panel.x, panel.y, panel.w, panel.h);
    CHECK(inside(panel, win, 0.5f));                                   /* B1: the drawer is inside the window */
    CHECK(panel.y + panel.h <= (float)h - 8.0f);                        /* ... with its bottom margin */
    CHECK(tk_find(sh, bb_tr(loc, "jobs.footer"), &foot) >= 0);
    CHECK(inside(foot, panel, 1.0f));                                   /* B1: the footer is inside the drawer */
    CHECK(find_role(sh, CUI_A11Y_LIST, bb_tr(loc, "jobs.tab_jobs"), &list, NULL) >= 0);
    CHECK(inside(list, panel, 1.0f));                                   /* the job list viewport is inside the drawer */
    CHECK(foot.y >= list.y + list.h - 0.5f);                            /* the footer is below the list, not over it */
    CHECK(find_role(sh, CUI_A11Y_GROUP, bb_tr(loc, "jobs.title"), NULL, NULL) >= 0);   /* the drawer is a named group */
    /* unique Cancel names; the last one */
    snprintf(cancel, sizeof cancel, "%s: ", bb_tr(loc, "jobs.cancel"));
    for (i = 0; i < t->count; i++) {
        int k;
        if (!t->nodes[i].name || strncmp(t->nodes[i].name, cancel, strlen(cancel))) continue;
        ncancel++;
        if (first < 0) first = i;
        last = i;
        for (k = 0; k < i; k++) if (t->nodes[k].name && !strcmp(t->nodes[k].name, t->nodes[i].name)) dup++;
    }
    CHECK_EQ_INT(dup, 0);
    CHECK(ncancel == njobs - 4);                                        /* running + queued rows have a Cancel */
    {   /* the running job's bar: a named progress element with its value */
        int p = find_role(sh, CUI_A11Y_PROGRESS, NULL, NULL, NULL);
        CHECK(p >= 0 && t->nodes[p].name && t->nodes[p].name[0] && t->nodes[p].value && strstr(t->nodes[p].value, "%") != NULL);
    }
    if (expect_scroll) {   /* the last row is below the list viewport until it gets the keyboard focus */
        cui_rect r;
        cui_id id;
        CHECK(last >= 0);
        if (last >= 0 && first >= 0) {
            id = t->nodes[last].id;
            cui_focus_id(tk_ui(sh), t->nodes[first].id);   /* start from the top of the list (keyboard on the first row) */
            tk_frames(sh, 90);
            t = cui_a11y_tree_get(tk_ui(sh));
            r = list;
            for (i = 0; t && i < t->count; i++) if (t->nodes[i].id == id) { r = t->nodes[i].rect; break; }
            CHECK(!inside(r, list, 1.0f));                              /* the list scrolls: the last row starts out of view */
            cui_focus_id(tk_ui(sh), id);                   /* keyboard focus on the last row's Cancel */
            tk_frames(sh, 90);
            t = cui_a11y_tree_get(tk_ui(sh));
            for (i = 0; t && i < t->count; i++) if (t->nodes[i].id == id) { r = t->nodes[i].rect; break; }
            fprintf(stdout, "  focused last Cancel at %.0f,%.0f %.0fx%.0f, list %.0f,%.0f %.0fx%.0f\n", r.x, r.y, r.w, r.h, list.x, list.y, list.w, list.h);
            CHECK(inside(r, list, 1.5f));                               /* scrolled into view */
            panel = bb_overlay_panel_rect(sh);
            CHECK(inside(panel, win, 0.5f));
        }
    }
#ifdef BB_UI_EVIDENCE
    snprintf(path, sizeof path, "%s/MA-PRESENT_OV-03_%s_%dx%d_%djobs.png", BB_UI_EVIDENCE, L, w, h, njobs);
    CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);
#else
    (void)path;
#endif
    bb_overlay_set(sh, BB_OV_NONE, 0);
    tk_frames(sh, 5);
}

int main(void) {
    bbf_error e;
    bbf_jobs_config jc;
    bbf_jobs *js;
    bbf_job *jobs[16];
    bbf_ui_services svc;
    bb_ui_state st;
    bb_shell *sh;
    int i, n = 0, spins;
    char title[32];

#ifdef BB_UI_EVIDENCE
    /* ctest runs this in parallel with the suites that otherwise create the evidence directory */
    CHECK_EQ_INT(bbf_mkdirs(BB_UI_EVIDENCE), BBF_OK);
#endif
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 1;
    jc.max_queued = 16;
    js = bbf_jobs_new(&jc, &e);
    CHECK(js != NULL);
    if (!js) return CHECK_DONE("ma_present_test");
    for (i = 0; i < 4; i++) {   /* four finished jobs */
        snprintf(title, sizeof title, "Read media %d", i + 1);
        jobs[n] = bbf_job_submit(js, "core", title, quick_job, NULL, &e);
        CHECK(jobs[n] && bbf_job_wait(jobs[n], 5000) == 1);
        n++;
    }
    jobs[n] = bbf_job_submit(js, "core", "Transcribe long recording", held_job, NULL, &e);   /* one running, held at 50 % */
    for (spins = 0; spins < 2500 && bbf_job_get_state(jobs[n]) != BBF_JOB_RUNNING; spins++) nap();
    CHECK(bbf_job_get_state(jobs[n]) == BBF_JOB_RUNNING);
    n++;

    memset(&svc, 0, sizeof svc);
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.jobs = js;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("ma_present_test");
    cui_a11y_enable(tk_ui(sh), true);

    /* five jobs: 1280 and 1600, EN and FA */
    check_state(sh, &st, 1600, 1000, BBF_LOCALE_EN, 5, 0);
    check_state(sh, &st, 1280, 720, BBF_LOCALE_EN, 5, 0);
    check_state(sh, &st, 1600, 1000, BBF_LOCALE_FA, 5, 0);
    check_state(sh, &st, 1280, 720, BBF_LOCALE_FA, 5, 0);
    /* twelve jobs (seven queued behind the running one): the list scrolls inside the drawer at 1280x720 */
    for (i = 0; i < 7; i++) {
        snprintf(title, sizeof title, "Queued job %d", i + 1);
        jobs[n] = bbf_job_submit(js, "core", title, quick_job, NULL, &e);
        CHECK(jobs[n] != NULL);
        n++;
    }
    check_state(sh, &st, 1280, 720, BBF_LOCALE_EN, 12, 1);
    check_state(sh, &st, 1280, 720, BBF_LOCALE_FA, 12, 1);
    check_state(sh, &st, 1600, 1000, BBF_LOCALE_EN, 12, 0);

    bb_shell_destroy(sh);
    g_release = 1;
    for (i = 0; i < n; i++) if (jobs[i]) { bbf_job_wait(jobs[i], 5000); bbf_job_release(jobs[i]); }
    bbf_jobs_free(js);
    return CHECK_DONE("ma_present_test");
}
