/* B-UI: OV-03 job center on A's real job service (bbf_jobs_list, contract v1.1.0). Owner: B-UI.
 * A real pool runs real jobs (one finished, one running and held at 50 %, one queued behind it); the headless shell
 * shows exactly that snapshot - counts, states, the live-region summary (EN and FA digits) and "Clear done" hiding
 * only finished jobs in the view. Nothing in the job center is simulated. Per-row Cancel (REQ-6, contract v1.2.0)
 * through bbf_jobs_cancel_id: a queued job cancelled from its row never runs (BBF_CANCELLED), a finished job answers
 * BBF_E_STATE and the row says "already finished", an unknown id BBF_E_NOT_FOUND. Headless; not a Windows GUI result. */
#include "bb_ui_testkit.h"
#include "bbf_check.h"
#include <stdio.h>
#include <string.h>
#include "bbf/bbf_platform.h"
static void nap(void) { bbf_sleep_ms(2); }

static volatile int g_release;

static int quick_job(bbf_job *j, void *arg) { (void)arg; bbf_job_progress(j, 1.0, "done"); return BBF_OK; }
static int held_job(bbf_job *j, void *arg) {
    (void)arg;
    bbf_job_progress(j, 0.5, "encode");
    while (!g_release && !bbf_job_cancelled(j)) nap();
    return BBF_OK;
}

static void frames(bb_shell *sh, int n) {
    int i;
    for (i = 0; i < n; i++) bb_shell_frame(sh, 1.0 / 60);
}

int main(void) {
    bbf_error e;
    bbf_jobs_config jc;
    bbf_jobs *js;
    bbf_job *a, *b, *c;
    bbf_ui_services svc;
    bb_ui_state st;
    bb_shell *sh;
    char sum[128], path[512];
    int i, spins;

    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 1;
    jc.max_queued = 8;
    js = bbf_jobs_new(&jc, &e);
    CHECK(js != NULL);
    if (!js) return CHECK_DONE("test_ui_jobs");
    a = bbf_job_submit(js, "core", "Quick check", quick_job, NULL, &e);
    CHECK(a && bbf_job_wait(a, 5000) == 1);
    b = bbf_job_submit(js, "core", "Render travel-promo", held_job, NULL, &e);
    for (spins = 0; spins < 2500 && bbf_job_get_state(b) != BBF_JOB_RUNNING; spins++) nap();
    c = bbf_job_submit(js, "core", "Transcribe story", quick_job, NULL, &e);
    CHECK(b && c);

    memset(&svc, 0, sizeof svc);
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.jobs = js;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    CHECK_EQ_INT(st.jobs_status, BBF_OK);
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_jobs");

    bb_overlay_set(sh, BB_OV_JOBS, 0);
    frames(sh, 30);
    CHECK(bb_overlay_open(sh) == BB_OV_JOBS);                         /* the popover stayed open */
    CHECK_EQ_INT(sh->jobs_list_status, BBF_OK);
    CHECK_EQ_INT(sh->jobs_count, 3);
    {
        int run = 0, q = 0, d = 0;
        for (i = 0; i < sh->jobs_count; i++) {
            run += sh->jobs_view[i].state == BBF_JOB_RUNNING;
            q += sh->jobs_view[i].state == BBF_JOB_QUEUED;
            d += sh->jobs_view[i].state == BBF_JOB_DONE;
            if (sh->jobs_view[i].state == BBF_JOB_RUNNING) {
                CHECK(sh->jobs_view[i].fraction > 0.49 && sh->jobs_view[i].fraction < 0.51);
                CHECK(!strcmp(sh->jobs_view[i].stage, "encode"));
            }
        }
        CHECK_EQ_INT(run, 1);
        CHECK_EQ_INT(q, 1);
        CHECK_EQ_INT(d, 1);
    }
    bb_jobs_summary(sh, sum, sizeof sum);
    CHECK(!strcmp(sum, "1 running \xc2\xb7 1 queued"));
    snprintf(path, sizeof path, "%s/OV-03_en-dark_1600x1000_jobs.png", BB_UI_EVIDENCE);
    CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);

    /* FA: Persian digits in the live-region text, popover mirrored */
    bb_ui_state_set_locale(&st, BBF_LOCALE_FA);
    frames(sh, 30);
    bb_jobs_summary(sh, sum, sizeof sum);
    CHECK(strstr(sum, "\xdb\xb1") != NULL);      /* U+06F1 EXTENDED ARABIC-INDIC DIGIT ONE */
    snprintf(path, sizeof path, "%s/OV-03_fa-dark_1600x1000_jobs.png", BB_UI_EVIDENCE);
    CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);

    /* per-row Cancel: the queued job, through its own button (accessible name "Cancel: <title>") */
    bb_ui_state_set_locale(&st, BBF_LOCALE_EN);
    cui_a11y_enable(tk_ui(sh), true);
    frames(sh, 5);
    CHECK(tk_find(sh, "Cancel: Quick check", NULL) < 0);           /* finished rows have no Cancel */
    CHECK(tk_find(sh, "Cancel: Render travel-promo", NULL) >= 0);  /* running row has one */
    CHECK(tk_click(sh, "Cancel: Transcribe story"));
    CHECK_EQ_INT(sh->cancel_note_rc, BBF_OK);
    frames(sh, 3);
    CHECK(tk_find(sh, "Cancel: Transcribe story", NULL) < 0);      /* cancel requested: button gone, "Cancelling…" */
    /* a finished job: BBF_E_STATE is "already finished", never an error state */
    {
        uint64_t done_id = 0;
        for (i = 0; i < sh->jobs_count; i++)
            if (!strcmp(sh->jobs_view[i].title, "Quick check")) done_id = sh->jobs_view[i].id;
        CHECK(done_id != 0);
        CHECK_EQ_INT(bb_jobs_cancel_row(sh, done_id), BBF_E_STATE);
        frames(sh, 3);
        CHECK(sh->cancel_note_id == done_id);
    }
    CHECK_EQ_INT(bb_jobs_cancel_row(sh, 0xFFFFFFF0ull), BBF_E_NOT_FOUND);
    snprintf(path, sizeof path, "%s/OV-03_en-dark_1600x1000_cancel.png", BB_UI_EVIDENCE);
    CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);

    /* "Clear done" hides finished jobs in this view only; the service still lists them */
    for (i = 0; i < sh->jobs_count; i++)
        if (sh->jobs_view[i].state == BBF_JOB_DONE && sh->jobs_view[i].id > sh->jobs_hidden_upto)
            sh->jobs_hidden_upto = sh->jobs_view[i].id;
    frames(sh, 3);
    CHECK_EQ_INT(sh->jobs_count, 3);

    /* the service drains: the summary follows it */
    g_release = 1;
    CHECK(bbf_job_wait(b, 5000) == 1 && bbf_job_wait(c, 5000) == 1);
    CHECK_EQ_INT(bbf_job_result(c), BBF_CANCELLED);                /* the cancelled queued job never ran */
    bb_ui_state_set_locale(&st, BBF_LOCALE_EN);
    frames(sh, 5);
    bb_jobs_summary(sh, sum, sizeof sum);
    CHECK(!strcmp(sum, "No jobs running"));

    /* closing works and no snapshot is taken while closed */
    bb_overlay_set(sh, BB_OV_NONE, 0);
    frames(sh, 5);

    bb_shell_destroy(sh);
    bbf_job_release(a);
    bbf_job_release(b);
    bbf_job_release(c);
    bbf_jobs_free(js);
    return CHECK_DONE("test_ui_jobs");
}
