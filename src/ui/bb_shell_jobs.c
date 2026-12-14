/* OV-03 job center (owner: B-UI). Frozen design: layouts/shared/OV-03-Job-Center-Notifications.png - a popover under
 * the top-bar jobs button with "Jobs N | Notifications N" tabs, "Clear done", one row per job (state icon, title,
 * progress, one status line) and the restart note at the bottom.
 *
 * Data: A's bbf_jobs_list (contract v1.1.0) - a consistent snapshot copied into this view each frame the popover is
 * open; nothing here invents a job, a progress value or an ETA. What the contract does not provide is not shown:
 *   - per-row Cancel (contract v1.2.0, B REQ-6): bbf_jobs_cancel_id, a request only. The row shows "Cancelling…"
 *     from the next snapshot (cancel_requested) and the outcome when the service reports DONE. BBF_E_STATE means the
 *     job had already finished (terminal, not an error); BBF_E_NOT_FOUND means the pool no longer tracks it. Queued
 *     and running jobs get the button; finished ones never do. No pause (the contract has none).
 *   - "Clear done" only hides finished jobs in this window (A keeps its own bounded history); it deletes nothing.
 *   - notifications: no notification service exists in Phase 02 -> honest empty state.
 * Accessibility: the summary line ("2 running, 1 queued") is the text a UIA live region announces (BB-CUI-003). */
#include "bb_shell_priv.h"
#include "bb_ui_kit.h"
#ifdef BB_ENG_MEDIA_WORKFLOW
#include "bb_media.h"
#endif
#include "bbf/bbf_jobs.h"
#include <stdio.h>
#include <string.h>


static void num(bb_shell *sh, int v, char *out, size_t cap) {
    char a[24];
    snprintf(a, sizeof a, "%d", v);
    bb_digits(sh->st->locale, sh->st->digits, a, out, cap);
}

/* fills sh->jobs_view from the service; returns the total the service reported (may exceed the cap) */
int bb_jobs_snapshot(bb_shell *sh) {
    bbf_job_info *out = sh->jobs_view;
    int n;
    sh->jobs_count = 0;
    if (sh->st->jobs_status != BBF_OK || !sh->st->svc.jobs) return 0;
    memset(out, 0, sizeof sh->jobs_view);
    out[0].abi = 1;
    out[0].size = (uint32_t)sizeof(bbf_job_info);
    n = bbf_jobs_list((bbf_jobs *)sh->st->svc.jobs, out, BB_JOBS_VIEW_MAX);
    if (n < 0) { sh->jobs_list_status = n; return 0; }
    sh->jobs_list_status = BBF_OK;
    sh->jobs_count = n < BB_JOBS_VIEW_MAX ? n : BB_JOBS_VIEW_MAX;
    return n;
}

static int visible(bb_shell *sh, const bbf_job_info *j) {
#ifdef BB_ENG_MEDIA_WORKFLOW
    /* PH06-MA-I02: finished preview/pre-check jobs (frame, waveform) are momentary reads, not work the user started;
     * they are listed while they run (cancellable) and leave the list when done */
    if (j->state == BBF_JOB_DONE && (!strcmp(j->title, "ma.job.frame") || !strcmp(j->title, "ma.job.waveform"))) return 0;
#endif
    return !(j->state == BBF_JOB_DONE && j->id <= sh->jobs_hidden_upto);
}

/* "2 running · 1 queued" - also the live-region text */
void bb_jobs_summary(bb_shell *sh, char *out, size_t cap) {
    int running = 0, queued = 0, i;
    char a[24], b[24];
    for (i = 0; i < sh->jobs_count; i++) {
        if (sh->jobs_view[i].state == BBF_JOB_RUNNING) running++;
        else if (sh->jobs_view[i].state == BBF_JOB_QUEUED) queued++;
    }
    if (!running && !queued) { snprintf(out, cap, "%s", bb_t(sh, "home.jobs_none")); return; }
    num(sh, running, a, sizeof a);
    num(sh, queued, b, sizeof b);
    snprintf(out, cap, "%s %s \xc2\xb7 %s %s", a, bb_t(sh, "jobs.running"), b, bb_t(sh, "jobs.queued"));
}

/* per-row Cancel: request only; the answer is remembered for that row so the user sees what happened */
int bb_jobs_cancel_row(bb_shell *sh, uint64_t id) {
    int rc;
    if (!sh || sh->st->jobs_status != BBF_OK || !sh->st->svc.jobs) return BBF_E_UNAVAILABLE;
    rc = bbf_jobs_cancel_id((bbf_jobs *)sh->st->svc.jobs, id);
    sh->cancel_note_id = id;
    sh->cancel_note_rc = rc;
    if (sh->ui) cui_request_redraw(sh->ui);   /* show the outcome; the next snapshot shows "Cancelling…" */
    return rc;
}

static const char *cancel_note_key(int rc) {
    if (rc == BBF_OK) return NULL;                        /* the row itself says "Cancelling…" */
    if (rc == BBF_E_STATE) return "jobs.already_finished";   /* terminal: nothing to cancel, not a failure */
    if (rc == BBF_E_NOT_FOUND) return "jobs.not_tracked";
    return "jobs.cancel_failed";
}

/* PH06-MA-I04 B2: the drawer's secondary text is resolved against the drawer surface (elevated) and the page surfaces
 * so the RENDERED text stays >= 4.5:1 (the theme's muted role measured 4.28-4.35:1 on the captured drawer pixels in
 * run 48684191228). The shared theme roles are unchanged. */
/* a colour drawn at alpha a over bg, blended in sRGB as the kit composites */
static uint32_t srgb_over(uint32_t bg, uint32_t fg, double a) {
    uint32_t o = 0;
    int sh_;
    for (sh_ = 0; sh_ <= 16; sh_ += 8) {
        double v = (double)((bg >> sh_) & 255u) * (1.0 - a) + (double)((fg >> sh_) & 255u) * a;
        o |= ((uint32_t)(v + 0.5) & 255u) << sh_;
    }
    return o | (bg & 0xFF000000u);
}

static cui_color jc_sec(bb_shell *sh) {
    const uint32_t *c = bb_theme_colors(&sh->st->theme, 1);
    uint32_t f = c[BB_ROLE_TEXT_SECONDARY];
    f = bb_color_fix_contrast(f, c[BB_ROLE_ELEVATED], 5.6);
    f = bb_color_fix_contrast(f, c[BB_ROLE_SURFACE], 5.6);
    return bb_rgb(f);
}

/* the row's displayed title (also the base of its accessible names) */
static void job_title(bb_shell *sh, const bbf_job_info *j, char *tt, size_t n) {
#ifdef BB_ENG_MEDIA_WORKFLOW
    {   /* PH06-MA-I01/I02: media jobs are submitted with an i18n key as title ("ma.job.*"), shown localised; a
         * transcription row names its file (OV-03 design: "Transcribe <name> (local)") */
        char nm[256];
        if (!strcmp(j->title, "ma.job.transcribe") && bb_ma_host_job_name(j->id, nm, sizeof nm)) snprintf(tt, n, "%s \xe2\x80\x9c%s\xe2\x80\x9d", bb_t(sh, "ma.job.transcribe_named"), nm);
        else bbf_strlcpy(tt, !strncmp(j->title, "ma.job.", 7) ? bb_t(sh, j->title) : j->title[0] ? j->title : j->owner, n);
    }
#else
    bbf_strlcpy(tt, j->title[0] ? j->title : j->owner, n);
#endif
}

/* one row (frozen OV-03 design: state icon, title, progress, one status line, the row action at the end). Returns
 * the row's id so the list can scroll a focused row into view. ordinal > 0 when other visible rows have the same
 * title: it is added to the row's accessible names so each Cancel stop has its own name (PH06-MA-I04 K8, run
 * 48760447252: seven queued transcriptions of one file were all "Cancel: Transcribe <file>"). */
static cui_id job_row(bb_shell *sh, const bbf_job_info *j, int ordinal) {
    cui_ctx *ui = sh->ui;
    const char *icon = "loader";
    int role = BB_ROLE_TEXT_MUTED;
    char line[256], pct[24], p2[32], tt[400], detail[160];
    cui_id row_id, focus_in_row = 0;
    detail[0] = 0;
    p2[0] = 0;
    job_title(sh, j, tt, sizeof tt);
    if (j->state == BBF_JOB_QUEUED) {
        icon = "clock";
        snprintf(line, sizeof line, "%s", bb_t(sh, j->cancel_requested ? "jobs.cancelling" : "jobs.queued_one"));
    }
    else if (j->state == BBF_JOB_RUNNING) {
        num(sh, (int)(j->fraction * 100.0 + 0.5), pct, sizeof pct);
        snprintf(p2, sizeof p2, "%s%%", pct);
        if (j->cancel_requested) snprintf(line, sizeof line, "%s \xc2\xb7 %s", p2, bb_t(sh, "jobs.cancelling"));
#ifdef BB_ENG_MEDIA_WORKFLOW
        else if (!strncmp(j->stage, "ma.", 3)) snprintf(line, sizeof line, "%s \xc2\xb7 %s \xc2\xb7 %s", p2, bb_t(sh, j->stage), bb_t(sh, "ma.job.local_no_upload"));   /* PH06-MA-I01/I02 i18n stage keys */
#endif
        else if (!strncmp(j->stage, "prep.stage.", 11)) snprintf(line, sizeof line, "%s \xc2\xb7 %s", p2, bb_t(sh, j->stage));   /* PRV-R09 */
        else if (j->stage[0]) snprintf(line, sizeof line, "%s \xc2\xb7 %s", p2, j->stage);
        else snprintf(line, sizeof line, "%s", p2);
        role = BB_ROLE_ACCENT;
    } else if (j->result == BBF_OK) {
        icon = "circle-check"; role = BB_ROLE_SUCCESS;
        snprintf(line, sizeof line, "%s", bb_t(sh, "jobs.done"));
    } else if (j->cancel_requested) {
        icon = "circle-x"; snprintf(line, sizeof line, "%s", bb_t(sh, "jobs.cancelled"));
    } else {
        icon = "circle-x"; role = BB_ROLE_ERROR;
        /* BB-CORE-RA01: a resource refusal (shared admission) says why in words, not as a status code */
        if (!strncmp(j->stage, "adm.", 4)) snprintf(line, sizeof line, "%s. %s", bb_t(sh, "jobs.failed"), bb_t(sh, j->stage));
        else
#ifdef BB_ENG_MEDIA_WORKFLOW
        /* PH06-MA-I04 B: the engineering status code is not the primary text of a Media row; it moves to a Details line */
        if (!strncmp(j->title, "ma.job.", 7)) {
            snprintf(line, sizeof line, "%s", bb_t(sh, "jobs.failed"));
            snprintf(detail, sizeof detail, "%s \xc2\xb7 %s", bb_t(sh, "ma.deps.details"), bbf_status_name(j->result));
        } else
#endif
        snprintf(line, sizeof line, "%s. %s", bb_t(sh, "jobs.failed"), bb_status_text(sh->st->locale, j->result));
    }
    cui_push_id_int(ui, (int)(j->id & 0x7FFFFFFF));
    row_id = cui_make_id(ui, "jc-row");
    cui_row(ui, .gap = 12, .pad_y = 8, .width = CUI_FILL, .id = "jc-row") {
        bb_icon(sh, icon, 16, bb_c(sh, role));
        cui_column(ui, .gap = 4, .width = CUI_FILL) {
            cui_text(ui, tt, .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true, .direction = CUI_DIRECTION_AUTO);
            if (j->state == BBF_JOB_RUNNING) {
                char pn[480];
                cui_box(ui, .width = CUI_FILL, .id = "jc-progress") { cui_progress(ui, (float)j->fraction, .height = 4); }
                /* PH06-MA-I04 B: the bar is a named progress element (its job and value), not an anonymous shape */
                if (ordinal > 0) { char on[24]; num(sh, ordinal, on, sizeof on); snprintf(pn, sizeof pn, "%.440s (%s)", tt, on); }
                else snprintf(pn, sizeof pn, "%s", tt);
                bb_a11y(sh, cui_make_id(ui, "jc-progress"), CUI_A11Y_PROGRESS, pn, p2, 0u);
            }
            cui_text(ui, line, .size = 12.5f, .color = jc_sec(sh));
            if (detail[0]) cui_text(ui, detail, .size = 11.5f, .color = jc_sec(sh));
            if (sh->cancel_note_id == j->id && cancel_note_key(sh->cancel_note_rc))
                cui_text(ui, bb_t(sh, cancel_note_key(sh->cancel_note_rc)), .size = 12.5f, .color = jc_sec(sh));
        }
        if ((j->state == BBF_JOB_QUEUED || j->state == BBF_JOB_RUNNING) && !j->cancel_requested) {
            char nm[460];
            bool hit;
            hit = cui_button(ui, bb_t(sh, "jobs.cancel"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM);
            if (cui_focused_id(ui) && cui_focused_id(ui) == cui_last_id(ui)) focus_in_row = cui_last_id(ui);
            /* PH06-MA-I04 B: a unique accessible name per row, from the localised title (never the raw i18n key) */
            if (ordinal > 0) {
                char on[24];
                num(sh, ordinal, on, sizeof on);
                snprintf(nm, sizeof nm, "%.40s: %.380s (%s)", bb_t(sh, "jobs.cancel"), tt, on);
            } else snprintf(nm, sizeof nm, "%.40s: %.400s", bb_t(sh, "jobs.cancel"), tt);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, "", 0);
            if (hit) bb_jobs_cancel_row(sh, j->id);
        }
    }
    cui_pop_id(ui);
    return focus_in_row ? row_id : 0;
}

/* ------------------------------------------------------------------ OV-03 overlay state (one source of truth)
 * sh->overlay is authoritative. CUI's popup only mirrors it: Blueberry decides triggers, outside presses, Escape and
 * navigation, then drives CUI's popup to match; nothing is read back from CUI's popup, so no "keep open" write can
 * resurrect a dismissed popover (the 27f99c6 reopen loop). */
static void route_key(bb_shell *sh, int out[2]) {
    out[0] = bb_router_current(&sh->st->router)->index;
    out[1] = sh->st->router.pos;
}

void bb_overlay_set(bb_shell *sh, int which, cui_id opener) {
    if (which != BB_OV_JOBS && which != BB_OV_NOTIF) which = BB_OV_NONE;
    if (which != BB_OV_NONE && sh->overlay == BB_OV_NONE) {
        route_key(sh, sh->overlay_route);
        sh->overlay_opener = opener;
    } else if (which != BB_OV_NONE && opener) {
        sh->overlay_opener = opener;
    }
    sh->overlay = which;
    if (sh->ui) cui_request_redraw(sh->ui);   /* a state change is a reason to draw, once */
}

int bb_overlay_open(bb_shell *sh) { return sh ? sh->overlay : BB_OV_NONE; }
int bb_overlay_tab(bb_shell *sh) { return sh && sh->overlay == BB_OV_NOTIF ? 1 : 0; }
cui_rect bb_overlay_panel_rect(bb_shell *sh) { return sh->ov_panel; }

/* Called right after a trigger control (Jobs button, bell, Overview "Job center"): the same trigger toggles, another
 * trigger switches the tab, and its rectangle is remembered so a press on it is not taken as "outside". */
void bb_overlay_trigger(bb_shell *sh, int slot, int which, bool clicked) {
    if (slot < 0 || slot >= BB_OV_TRIGGERS) return;
    sh->ov_trigger_id[slot] = cui_last_id(sh->ui);
    sh->ov_trigger_rect[slot] = cui_last_rect(sh->ui);
    if (!clicked) return;
    if (sh->overlay == which) bb_overlay_set(sh, BB_OV_NONE, 0);
    else bb_overlay_set(sh, which, sh->ov_trigger_id[slot]);
}

void bb_overlay_check_route(bb_shell *sh) {
    int k[2];
    if (sh->overlay == BB_OV_NONE) return;
    route_key(sh, k);
    if (k[0] != sh->overlay_route[0] || k[1] != sh->overlay_route[1]) bb_overlay_set(sh, BB_OV_NONE, 0);
}

static int over_trigger(bb_shell *sh) {
    cui_vec2 m = cui_mouse_pos(sh->ui);
    int i;
    for (i = 0; i < BB_OV_TRIGGERS; i++) {
        cui_rect r = sh->ov_trigger_rect[i];
        if (r.w > 0 && m.x >= r.x && m.x < r.x + r.w && m.y >= r.y && m.y < r.y + r.h) return 1;
    }
    return 0;
}

/* Call right after the top-bar jobs button: the popover anchors to the previous component. */
void bb_job_center(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    int i, shown = 0, total, done = 0, want = sh->overlay != BB_OV_NONE, tab;
    /* Escape is handled here, not left to CUI's popup stack: a trigger's tooltip opened after the popover made CUI
     * think the popover was not topmost, so Escape did nothing (owner report). The command palette has priority. */
    bool esc = want && !sh->search_open && cui_key_pressed(ui, CUI_KEY_ESCAPE);
    bool began, down = cui_mouse_down(ui, CUI_MOUSE_LEFT) || cui_mouse_down(ui, CUI_MOUSE_RIGHT);
    bool press = down && !sh->ov_mouse_down;
    cui_id panel_id, rows_id, reveal;
    float rows_max;
    cui_rect footer;
    sh->ov_mouse_down = down;
    /* outside press, decided here from the panel's own rectangle (CUI's popup stack did not see presses on the content
     * scroll area as outside, so the popover stayed open): a press neither on the panel nor on a trigger dismisses */
    if (want && press && sh->ov_panel.w > 0 && !over_trigger(sh)) {
        cui_vec2 m = cui_mouse_pos(ui);
        cui_rect r = sh->ov_panel;
        if (!(m.x >= r.x && m.x < r.x + r.w && m.y >= r.y && m.y < r.y + r.h)) {
            bb_overlay_set(sh, BB_OV_NONE, 0);
            want = 0;
        }
    }
    if (esc) {
        bb_overlay_set(sh, BB_OV_NONE, 0);
        if (sh->overlay_opener) cui_focus_id(ui, sh->overlay_opener);   /* Escape: focus back to the opener */
        want = 0;
    }
    if (want && cui_popover_is_open(ui, "ov-03") && sh->ov_anchor && sh->ov_anchor != cui_last_id(ui)) {
        /* the trigger got a new identity (live locale switch renames it): re-anchor under it in the new direction */
        cui_popover_close(ui, "ov-03");
        cui_popover_open(ui, "ov-03");
    }
    sh->ov_anchor = cui_last_id(ui);
    if (want && !cui_popover_is_open(ui, "ov-03")) cui_popover_open(ui, "ov-03");
    else if (!want && cui_popover_is_open(ui, "ov-03")) cui_popover_close(ui, "ov-03");
    began = cui_popover_begin(ui, "ov-03", &(cui_popover_opts){ .placement = bb_rtl(sh) ? CUI_PLACE_BOTTOM_START : CUI_PLACE_BOTTOM_END,
                                                                .width = 420, .pad = 16, .gap = 8 });
    /* CUI's popup stack may close it on its own (its outside-press and Escape rules, which were unreliable here); the
     * overlay state above already decided both, so CUI never overrides it: a closed-by-CUI popover that should be
     * open (for example a press on the bell, which is not the anchor) is opened again in the same frame. */
    if (want && !cui_popover_is_open(ui, "ov-03")) cui_popover_open(ui, "ov-03");
    if (!began) { sh->ov_panel.w = sh->ov_panel.h = 0; return; }
    tab = bb_overlay_tab(sh);
    memset(&footer, 0, sizeof footer);
    panel_id = cui_make_id(ui, "job-center");
    total = bb_jobs_snapshot(sh);
    for (i = 0; i < sh->jobs_count; i++) if (sh->jobs_view[i].state == BBF_JOB_DONE && visible(sh, &sh->jobs_view[i])) done++;
    {   /* PH06-MA-I04 B1: the job list scrolls inside the drawer. CUI caps a popover at 420 px (its panel max height) and
         * does not clip it, so in run 48684191228 a fifth row and the footer were drawn below the drawer at 1280x720
         * (MA-RUN_en-light_1280x720_OV-03). The list is now a scroll area that takes the room the cap leaves; the footer
         * stays inside. The list's maximum is also bounded by the window (its height less the drawer's top and fixed
         * parts, measured on the previous frame; first frame: a conservative estimate) for windows shorter than the cap. */
        static float s_rows_h = -1.0f;
        float vh = cui_viewport_size(ui).y, top = 64.0f, chrome = 150.0f;
        cui_rect pr = sh->ov_panel;
        if (pr.h > 0 && s_rows_h >= 0) { top = pr.y; chrome = pr.h - s_rows_h; if (chrome < 60.0f) chrome = 60.0f; }
        rows_max = vh - top - chrome - 16.0f;
        if (rows_max < 96.0f) rows_max = 96.0f;
        rows_id = cui_make_id(ui, "jc-rows");
        reveal = 0;
        cui_column(ui, .gap = 8, .width = CUI_FILL, .id = "job-center") {
            char t0[64], t1[64], a[24];
            const char *tabs[2];
            cui_row(ui, .gap = 8, .width = CUI_FILL) {
                int vis = 0;
                for (i = 0; i < sh->jobs_count; i++) vis += visible(sh, &sh->jobs_view[i]);
                num(sh, vis, a, sizeof a);
                snprintf(t0, sizeof t0, "%s %s", bb_t(sh, "jobs.tab_jobs"), a);
                num(sh, 0, a, sizeof a);
                snprintf(t1, sizeof t1, "%s %s", bb_t(sh, "notif.title"), a);
                tabs[0] = t0; tabs[1] = t1;
                {
                    /* PH06-MA-I04 B2 (run 48760447252): the inactive tab label is the kit's secondary text on the
                     * segmented track (foreground at 6 % over the drawer, blended in sRGB) and measured 4.39:1 in light.
                     * For this control only, the secondary token is raised to >= 5:1 against that track (dark already
                     * has 6.4:1 and is unchanged); the shared theme is unchanged. */
                    cui_theme *th = cui_theme_get(ui);
                    const uint32_t *c = bb_theme_colors(&sh->st->theme, 1);
                    cui_color keep = th->colors[CUI_TOKEN_TEXT_SECONDARY];
                    uint32_t f = c[BB_ROLE_TEXT_SECONDARY];
                    f = bb_color_fix_contrast(f, srgb_over(c[BB_ROLE_ELEVATED], c[BB_ROLE_TEXT], 0.06), 5.0);
                    f = bb_color_fix_contrast(f, srgb_over(c[BB_ROLE_SURFACE], c[BB_ROLE_TEXT], 0.06), 5.0);
                    th->colors[CUI_TOKEN_TEXT_SECONDARY] = bb_rgb(f);
                    cui_segmented(ui, "ov-03-tabs", tabs, 2, &tab, .size = CUI_SIZE_SM);
                    th->colors[CUI_TOKEN_TEXT_SECONDARY] = keep;
                }
                if (tab != bb_overlay_tab(sh) && sh->overlay != BB_OV_NONE) bb_overlay_set(sh, tab ? BB_OV_NOTIF : BB_OV_JOBS, 0);
                cui_spacer(ui);
                if (tab == 0 &&
                    cui_button(ui, bb_t(sh, "jobs.clear_done"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .disabled = done == 0)) {
                    for (i = 0; i < sh->jobs_count; i++)
                        if (sh->jobs_view[i].state == BBF_JOB_DONE && sh->jobs_view[i].id > sh->jobs_hidden_upto)
                            sh->jobs_hidden_upto = sh->jobs_view[i].id;
                }
            }
            if (tab == 1) {
                cui_empty_state(ui, bb_t(sh, "notif.empty"), .icon = CUI_ICON_BELL, .description = bb_t(sh, "notif.unavailable"));
            } else if (sh->st->jobs_status != BBF_OK) {
                cui_empty_state(ui, bb_t(sh, "home.jobs_unavailable"), .icon = CUI_ICON_LIST_CHECKS,
                                .description = bb_status_sentence_s(sh, sh->st->jobs_status));
            } else if (sh->jobs_list_status != BBF_OK) {
                cui_empty_state(ui, bb_t(sh, "jobs.list_failed"), .icon = CUI_ICON_LIST_CHECKS,
                                .description = bb_status_sentence_s(sh, sh->jobs_list_status));
            } else {
                char sum[128];
                bb_jobs_summary(sh, sum, sizeof sum);
                /* live region (BB-CUI-003): Narrator announces when the running/queued summary changes */
                cui_box(ui, .width = CUI_FILL, .id = "job-center-live") {
                    if (sh->jobs_count > 0) cui_text(ui, sum, .size = 12.5f, .color = jc_sec(sh));
                }
                bb_a11y(sh, sh->jobs_live_id = cui_make_id(ui, "job-center-live"), CUI_A11Y_STATUS, sum, "", CUI_A11Y_LIVE_POLITE);
                cui_a11y_live(ui, sh->jobs_live_id, sum, false);
                cui_box(ui, .id = "jc-rows", .scroll_y = true, .width = CUI_FILL, .height = CUI_FIT, .max_height = rows_max) {
                    cui_column(ui, .width = CUI_FILL, .gap = 0, .id = "jc-rows-content") {
                        for (i = 0; i < sh->jobs_count; i++) {
                            cui_id f;
                            if (!visible(sh, &sh->jobs_view[i])) continue;
                            if (shown++) cui_box(ui, .width = CUI_FILL, .height = CUI_PX(1), .bg = bb_c(sh, BB_ROLE_BORDER)) {}
                            {
                                char ti[400], tk[400];
                                int k, same = 0, ord = 0;
                                job_title(sh, &sh->jobs_view[i], ti, sizeof ti);
                                for (k = 0; k < sh->jobs_count; k++) {
                                    if (!visible(sh, &sh->jobs_view[k])) continue;
                                    job_title(sh, &sh->jobs_view[k], tk, sizeof tk);
                                    if (!strcmp(ti, tk)) { same++; if (k <= i) ord++; }
                                }
                                if ((f = job_row(sh, &sh->jobs_view[i], same > 1 ? ord : 0)) != 0) reveal = f;
                            }
                        }
                        if (!shown) cui_empty_state(ui, bb_t(sh, "jobs.empty"), .icon = CUI_ICON_LIST_CHECKS);
                        if (total > sh->jobs_count) {
                            char more[96], n2[24];
                            num(sh, total - sh->jobs_count, n2, sizeof n2);
                            snprintf(more, sizeof more, "%s %s", n2, bb_t(sh, "jobs.more"));
                            cui_text(ui, more, .size = 12.5f, .color = jc_sec(sh));
                        }
                    }
                }
                bb_a11y(sh, rows_id, CUI_A11Y_LIST, bb_t(sh, "jobs.tab_jobs"), "", 0u);
                /* keyboard: a focused row's control is scrolled into view (CUI does not follow the focus by itself) */
                if (reveal) cui_scroll_reveal(ui, "jc-rows", reveal);
#ifdef BB_ENG_MEDIA_WORKFLOW
                if (bb_media_selftest_jc_end()) cui_scroll_to(ui, "jc-rows", 100000.0f);
#endif
                {
                    cui_rect rr = cui_get_rect(ui, rows_id);
                    s_rows_h = rr.h > 0 ? rr.h : -1.0f;
                }
            }
            /* the footer is its own box so its rectangle is the footer's (cui_last_rect after a text returned the last
             * row's icon, which made the B1 geometry record report a 16x16 footer inside the list) */
            cui_box(ui, .id = "jc-footer", .width = CUI_FILL) {
                cui_text(ui, bb_t(sh, "jobs.footer"), .size = 12, .color = jc_sec(sh));
            }
            footer = cui_get_rect(ui, cui_make_id(ui, "jc-footer"));
        }
        if (tab == 1 || sh->st->jobs_status != BBF_OK || sh->jobs_list_status != BBF_OK) s_rows_h = 0.0f;
    }
    /* the drawer is a named group: its own nodes are distinguishable from the page it covers (B2 measurement) */
    bb_a11y(sh, panel_id, CUI_A11Y_GROUP, bb_t(sh, "jobs.title"), "", 0u);
    sh->ov_panel = cui_get_rect(ui, panel_id);   /* content box; the panel adds its 16 px padding around it */
    sh->ov_panel.x -= 16; sh->ov_panel.y -= 16; sh->ov_panel.w += 32; sh->ov_panel.h += 32;
#ifdef BB_ENG_MEDIA_WORKFLOW
    {
        char v[48];
        int vis = 0;
        for (i = 0; i < sh->jobs_count; i++) vis += visible(sh, &sh->jobs_view[i]);
        bb_media_selftest_drawer_ids(panel_id, rows_id);
        bb_media_selftest_geom("jc_panel", sh->ov_panel, "");
        bb_media_selftest_geom("jc_rows", cui_get_rect(ui, rows_id), "");
        bb_media_selftest_geom("jc_rows_content", cui_get_rect(ui, cui_make_id(ui, "jc-rows-content")), "");
        bb_media_selftest_geom("jc_footer", footer, "");
        snprintf(v, sizeof v, "%d", vis);
        bb_media_selftest_geom("jc_jobs", sh->ov_panel, v);
    }
#endif
    cui_popover_end(ui);
}
