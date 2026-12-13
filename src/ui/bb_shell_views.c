/* HOME-01 Overview and the honest placeholder for routes not implemented in this build (owner: B-UI).
 * Overview shows only real local state. Until C's workspace storage and A's job list exist, every section states
 * what is unavailable and why ("—" with a reason, never 0; no fictional analytics, no fixture media).
 * Layout follows docs/design/layouts/HOME-01-Overview.png and SCREEN_SPECIFICATIONS.md (HOME-01). */
#include "bb_shell_priv.h"
#ifdef BB_HAVE_PROVISION
#include "bb_shell_provision.h"
#endif
#include "bb_ui_kit.h"
#include "bb_workspace.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static void loc_num(bb_shell *sh, const char *in, char *out, size_t cap) { bb_digits(sh->st->locale, sh->st->digits, in, out, cap); }

static void week_strip(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    time_t now = time(NULL);
    struct tm tmv;
    int today, first, i;
    bb_localtime(now, &tmv);
    today = bb_days_from_civil(tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
    first = bb_week_first_day(today, sh->st->locale);   /* Saturday in FA, Monday in EN */
    cui_row(ui, .gap = 8, .width = CUI_FILL) {
        for (i = 0; i < 7; i++) {
            int d = first + i, jy, jm, jd;
            bb_date g = bb_civil_from_days(d);
            char wk[24], line1[64], line2[64], a[64], b[64];
            bool is_today = d == today;
            bb_to_jalali(g.y, g.m, g.d, &jy, &jm, &jd);
            snprintf(wk, sizeof wk, "cal.wds.%d", bb_weekday(d));
            if (sh->st->calendar_jalali) {
                snprintf(a, sizeof a, "%d", jd);
                snprintf(line2, sizeof line2, "%d %s", g.d, bb_t(sh, (snprintf(b, sizeof b, "cal.gm.%d", g.m - 1), b)));
            } else {
                snprintf(a, sizeof a, "%d", g.d);
                snprintf(line2, sizeof line2, "%d %s", jd, bb_t(sh, (snprintf(b, sizeof b, "cal.jm.%d", jm - 1), b)));
            }
            loc_num(sh, a, line1, sizeof line1);
            loc_num(sh, line2, a, sizeof a);
            cui_column(ui, .width = CUI_GROW(1), .min_width = 96, .height = CUI_PX(128), .pad = 10, .gap = 2, .radius = 10,
                       .border = is_today ? 1.5f : 1, .border_color = bb_c(sh, is_today ? BB_ROLE_ACCENT_SOFT : BB_ROLE_BORDER),
                       .bg = bb_c(sh, BB_ROLE_BACKGROUND)) {
                cui_row(ui, .width = CUI_FILL) {
                    cui_text(ui, bb_t(sh, wk), .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
                    cui_spacer(ui);
                    cui_text(ui, line1, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .tabular = true);
                }
                cui_text(ui, a, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .nowrap = true);
                cui_spacer(ui);
                cui_text(ui, bb_t(sh, "home.week_empty"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
            }
        }
    }
}

static void unavailable_value_rows(bb_shell *sh, const char *const *keys, int n) {
    int i;
    for (i = 0; i < n; i++) {
        cui_row(sh->ui, .width = CUI_FILL, .gap = 12) {
            cui_text(sh->ui, bb_t(sh, keys[i]), .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_PX(110));
            cui_box(sh->ui, .width = CUI_FILL, .height = CUI_PX(6), .radius = 3, .bg = bb_c(sh, BB_ROLE_ELEVATED)) {}
            cui_text(sh->ui, "\xE2\x80\x94", .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));   /* em dash, never 0 */
        }
    }
}

void bb_shell_set_home_fixture(bb_shell *sh, const bb_home_fixture *fx) {
    sh->home_fx = fx;
    memset(&sh->home_fx_pending, 0, sizeof sh->home_fx_pending);
    if (fx && fx->pending) bb_pending_begin(&sh->home_fx_pending, bbf_now(), 3600.0, 0);   /* preview: ends on removal */
    if (sh->ui) cui_request_redraw(sh->ui);
}

static void fx_num(bb_shell *sh, int v, char *out, size_t cap) {
    char a[24];
    snprintf(a, sizeof a, "%d", v);
    loc_num(sh, a, out, cap);
}

/* fixture: "Continue working" cards (title, stage, progress) */
static void fx_continue(bb_shell *sh, const bb_home_fixture *fx) {
    cui_ctx *ui = sh->ui;
    int i;
    cui_row(ui, .width = CUI_FILL, .gap = 12) {
        for (i = 0; i < fx->n_continue && i < 3; i++) {
            char pct[32], p2[40];
            fx_num(sh, fx->cont[i].percent, pct, sizeof pct);
            snprintf(p2, sizeof p2, "%s%%", pct);
            cui_column(ui, .width = CUI_GROW(1), .pad = 14, .gap = 8, .radius = 10, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER),
                       .bg = bb_c(sh, BB_ROLE_BACKGROUND)) {
                cui_badge(ui, fx->cont[i].stage, .tone = CUI_TONE_NEUTRAL);
                cui_text(ui, fx->cont[i].title, .font = sh->f_semibold, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT));
                cui_progress(ui, (float)fx->cont[i].percent / 100.0f, .height = 3);
                cui_text(ui, p2, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .tabular = true);
            }
        }
    }
}

static void fx_value_rows(bb_shell *sh, const char *const *keys, const int *v, int n) {
    int i, max = 1;
    for (i = 0; i < n; i++) if (v[i] > max) max = v[i];
    for (i = 0; i < n; i++) {
        char a[24];
        fx_num(sh, v[i], a, sizeof a);
        cui_row(sh->ui, .width = CUI_FILL, .gap = 12, .align = CUI_ALIGN_CENTER) {
            cui_text(sh->ui, bb_t(sh, keys[i]), .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_PX(110));
            cui_progress(sh->ui, (float)v[i] / (float)max, .height = 6);
            cui_text(sh->ui, a, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .tabular = true);
        }
    }
}

static void fx_results(bb_shell *sh, const bb_home_fixture *fx) {
    int i, max = 1;
    for (i = 0; i < 7; i++) if (fx->results[i] > max) max = fx->results[i];
    if (fx->results_label) cui_text(sh->ui, fx->results_label, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
    cui_row(sh->ui, .width = CUI_FILL, .height = CUI_PX(90), .gap = 8, .align = CUI_ALIGN_END) {
        for (i = 0; i < 7; i++)
            cui_box(sh->ui, .width = CUI_GROW(1), .height = CUI_PX(8.0f + 80.0f * (float)fx->results[i] / (float)max), .radius = 4,
                    .bg = bb_c(sh, BB_ROLE_ACCENT_SOFT)) {}
    }
}

void bb_view_home(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    static const char *const stages[] = { "home.stage_ideas", "home.stage_scripting", "home.stage_filming",
                                          "home.stage_editing", "home.stage_approval", "home.stage_scheduled" };
    /* spec: below 1440 px the right column moves under "Continue working". Decided on the room the content really
     * has (window minus sidebar and an open agent dock), so opening the dock never pushes it off-screen; the dock's
     * target state decides, so the layout changes once at the start of its transition, not half-way through it. */
    float room = (float)sh->width - (sh->st->sidebar_collapsed ? 68.0f : 252.0f) - (sh->dock_open ? 341.0f : 0.0f);
    int wide = room >= 1440.0f - 252.0f;
    const bb_home_fixture *fx = sh->home_fx;
    int fx_ready = fx && bb_pending_tick(&sh->home_fx_pending, bbf_now()) != BB_PEND_PENDING;
#ifdef BB_HAVE_PROVISION
    if (!fx) bb_prov_first_use(sh);   /* PRV-R03-D01: essential media offered at first use (acquisition owner R03) */
#endif
    if (fx) {   /* a fixture is never mistaken for the user's data */
        cui_row(ui, .gap = 8, .width = CUI_FILL) {
            cui_badge(ui, fx->label ? fx->label : bb_t(sh, "fixture.badge"), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_INFO);
        }
    }
    /* cui_box_begin, not cui_row_begin: cui_row_begin forces CUI_ROW, so before this pass the Overview never stacked */
    cui_box_begin(ui, &(cui_box){ .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_START, .dir = wide ? CUI_ROW : CUI_COLUMN });
    cui_column(ui, .width = CUI_FILL, .gap = 16) {
        /* UI-POLISH-07: the redundant "Continue working" heading is gone from the header area; the content card stays.
         * UI-POLISH-01 is kept: with no heading above the left column, both columns' first cards start on the same
         * top edge without a spacer (home_head_h stays 0). */
        sh->home_head_h = 0.0f;
        sh->home_left_card = cui_column_begin(ui, &(cui_box){ .id = "home-continue-card", .width = CUI_FILL, .pad = 20, .radius = 12, .border = 1,
                                                              .border_color = bb_c(sh, BB_ROLE_BORDER), .gap = 10 });
        {
            if (fx && !fx_ready) bb_pending_surface(sh, &sh->home_fx_pending, BB_SKEL_CARD, 3, bb_t(sh, "fixture.loading"));
            else if (fx) fx_continue(sh, fx);
            else {
                /* BB-UX02 (HOME-01-2): the empty state names the real condition and offers its one next step; the
                 * storage limitation is stated only when the workspace service itself is missing (never twice) */
                const bb_ws_service *ws = bb_services_ws();
                int have_ws_service = ws && ws->open && ws->list_json;
                int ws_open = ws && ws->open_ws[0];
                cui_empty_state(ui, bb_t(sh, ws_open ? "home.setup" : "home.no_workspace"), .icon = CUI_ICON_FOLDER_OPEN,
                                .description = bb_t(sh, ws_open ? "home.continue_empty" : "home.no_workspace_desc"));
                if (!ws_open && have_ws_service) {
                    cui_row(ui, .width = CUI_FILL, .justify = CUI_JUSTIFY_CENTER) {
                        if (cui_button(ui, bb_t(sh, "home.open_workspace"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_FOLDER_OPEN)) {
                            bbf_error e;
                            bb_router_navigate_id(&sh->st->router, "AUTH-03", NULL, 0, &e);
                        }
                    }
                } else if (!have_ws_service) bb_status_line(sh, "info", BB_ROLE_INFO, bb_t(sh, "home.storage_unavailable"));
            }
        }
        cui_box_end(ui);
        bb_panel_begin(sh, bb_t(sh, "home.week"), "calendar");
        week_strip(sh);
        cui_row(ui, .width = CUI_FILL) {
            cui_spacer(ui);
            if (cui_button(ui, bb_t(sh, "home.open_calendar"), .variant = CUI_BUTTON_GHOST,
                           .icon_right = bb_dir_icon(sh, BB_SEM_GO))) {
                bbf_error e;
                bb_router_navigate_id(&sh->st->router, "PLAN-02", NULL, 0, &e);
            }
        }
        bb_panel_end(sh);
        cui_row(ui, .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_START) {
            bb_panel_begin(sh, bb_t(sh, "home.pipeline"), "columns-2");
            if (fx && !fx_ready) bb_skeleton_list(sh, 4, 1);
            else if (fx) fx_value_rows(sh, stages, fx->pipeline, 6);
            else unavailable_value_rows(sh, stages, 6);
            bb_panel_end(sh);
            bb_panel_begin(sh, bb_t(sh, "home.results"), "chart-column");
            if (fx && !fx_ready) bb_skeleton_chart(sh, 7, 1);
            else if (fx) fx_results(sh, fx);
            else bb_status_line(sh, "cloud-off", BB_ROLE_TEXT_MUTED, bb_t(sh, "home.results_unavailable"));
            bb_panel_end(sh);
        }
        /* BB-UX02 (HOME-01-1, S-08): the approved "This month's plan" and "Recently published" regions stay in the
         * layout; their modules (Plan builder, Publishing) are not in this build, so each frame states that truthfully
         * instead of being removed. Nothing is simulated. */
        cui_row(ui, .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_START) {
            cui_column(ui, .width = CUI_GROW(1)) {
                bb_notice n = { .kind = BB_NOTICE_UNAVAILABLE, .title = bb_t(sh, "home.plan_unavailable"),
                                .body = bb_t(sh, "home.plan_unavailable_desc"), .status = BBF_OK };
                bb_region_unavailable(sh, "home-plan", bb_t(sh, "home.month_plan"), "calendar", &n, 72.0f);
            }
            cui_column(ui, .width = CUI_GROW(1)) {
                bb_notice n = { .kind = BB_NOTICE_UNAVAILABLE, .title = bb_t(sh, "home.published_unavailable"),
                                .body = bb_t(sh, "home.published_unavailable_desc"), .status = BBF_OK };
                bb_region_unavailable(sh, "home-published", bb_t(sh, "home.recent_published"), "send", &n, 72.0f);
            }
        }
    }
    cui_column(ui, .width = wide ? CUI_PX(380) : CUI_FILL, .gap = 16) {
        /* UI-POLISH-01 (owner, FA dark screenshot): in the two-column layout the first right card ("Waiting for you")
         * starts on the same line as the first left card, below the "Continue working" heading: a spacer exactly as
         * tall as that heading, with the column's own 16 px gap (spacing token) after it. Stacked layout: no spacer.
         * Direction-neutral, so EN (LTR) and FA (RTL) align the same way. */
        sh->home_right_card = bb_panel_begin_id(sh, "home-attention-card", bb_t(sh, "home.attention"), NULL);
        if (fx && !fx_ready) bb_skeleton_list(sh, 3, 1);
        else if (fx) {
            int i;
            for (i = 0; i < fx->n_attention && i < 4; i++) {
                cui_column(ui, .gap = 2, .width = CUI_FILL, .pad_y = 4) {
                    cui_text(ui, fx->attention[i].title, .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
                    cui_text(ui, fx->attention[i].detail, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
                }
            }
        } else bb_status_line(sh, "circle-check", BB_ROLE_SUCCESS, bb_t(sh, "home.attention_none"));   /* HOME-01-3 */
        bb_panel_end(sh);
        bb_panel_begin(sh, bb_t(sh, "home.agent"), "sparkles");
        bb_status_line(sh, "circle-alert", BB_ROLE_TEXT_MUTED, bb_t(sh, "home.agent_unavailable"));
        bb_panel_end(sh);
        bb_panel_begin(sh, bb_t(sh, "home.jobs"), "list-checks");
        if (sh->st->jobs_status != BBF_OK) {
            bb_status_line(sh, "circle-alert", BB_ROLE_TEXT_MUTED, bb_t(sh, "home.jobs_unavailable"));
        } else {
            int n = bbf_jobs_active((bbf_jobs *)sh->st->svc.jobs, NULL);
            if (n <= 0) bb_status_line(sh, "circle-check", BB_ROLE_SUCCESS, bb_t(sh, "home.jobs_none"));
            else {
                char a[16], b[32];
                snprintf(a, sizeof a, "%d", n);
                loc_num(sh, a, b, sizeof b);
                cui_text(ui, b, .font = sh->f_semibold, .size = 20);
            }
        }
        bb_overlay_trigger(sh, BB_OV_TRIGGER_HOME, BB_OV_JOBS,
                           cui_button(ui, bb_t(sh, "shell.jobs"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM));
        bb_panel_end(sh);
    }
    cui_box_end(ui);
}

void bb_view_placeholder(bb_shell *sh, int index) {
    cui_ctx *ui = sh->ui;
    const bb_location *loc = bb_router_current(&sh->st->router);
    char key[40], line[200];
    int state = sh->st->router.state[index];
    snprintf(key, sizeof key, "screen.%s", bb_router_id(index));
    cui_column(ui, .width = CUI_FILL, .max_width = 720, .pad = 24, .gap = 14, .radius = 12, .border = 1,
               .border_color = bb_c(sh, BB_ROLE_BORDER), .bg = bb_c(sh, BB_ROLE_SURFACE)) {
        cui_row(ui, .gap = 10) {
            bb_icon(sh, "construction", 22, bb_c(sh, BB_ROLE_TEXT_SECONDARY));
            cui_text(ui, bb_t(sh, key), .font = sh->f_semibold, .size = 20, .color = bb_c(sh, BB_ROLE_TEXT));
        }
        cui_badge(ui, bb_t(sh, state == BBF_ROUTE_NEEDS_CAPABILITY ? "ph.needs_cap" : state == BBF_ROUTE_DISABLED ? "ph.disabled" : "ph.title"),
                  .tone = CUI_TONE_NEUTRAL, .icon = CUI_ICON_INFO);
        cui_text(ui, bb_t(sh, "ph.body"), .size = 14, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
        /* BB-UX02 S-01: route template, module and context contract are technical details: kept for QA and
         * support inside a collapsed "Details" disclosure, never on the page by default */
        if (index < BB_SCREEN_COUNT && cui_accordion_begin(ui, bb_t(sh, "common.details"), &sh->ph_details_open)) {
            const bb_gen_screen *s = &bb_gen_screens[index];
            char iso[200];
            cui_row(ui, .gap = 12) {
                cui_text(ui, bb_t(sh, "ph.route"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_PX(96));
                bb_bidi_isolate_ltr(loc->path, iso, sizeof iso);   /* paths stay LTR in RTL layouts */
                cui_text(ui, iso, .font = CUI_FONT_MONO, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .direction = CUI_DIRECTION_LTR);
            }
            cui_row(ui, .gap = 12) {
                cui_text(ui, bb_t(sh, "ph.module"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_PX(96));
                snprintf(line, sizeof line, "%s \xC2\xB7 %s", s->id, s->module);
                cui_text(ui, line, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .direction = CUI_DIRECTION_LTR);
            }
            cui_row(ui, .gap = 12) {
                cui_text(ui, bb_t(sh, "ph.context"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_PX(96));
                cui_text(ui, s->context, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .direction = CUI_DIRECTION_LTR);
            }
            cui_accordion_end(ui);
        }
        cui_row(ui, .gap = 8) {
            if (cui_button(ui, bb_t(sh, "ph.go_home"), .variant = CUI_BUTTON_OUTLINE)) {
                bbf_error e;
                bb_router_navigate_id(&sh->st->router, "HOME-01", NULL, 0, &e);
            }
        }
    }
}
