/* HOME-01 Overview and the honest placeholder for routes not implemented in this build (owner: B-UI).
 * Overview shows only real local state. Until C's workspace storage and A's job list exist, every section states
 * what is unavailable and why ("—" with a reason, never 0; no fictional analytics, no fixture media).
 * Layout follows docs/design/layouts/HOME-01-Overview.png and SCREEN_SPECIFICATIONS.md (HOME-01). */
#include "bb_shell_priv.h"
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

void bb_view_home(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    static const char *const stages[] = { "home.stage_ideas", "home.stage_scripting", "home.stage_filming",
                                          "home.stage_editing", "home.stage_approval", "home.stage_scheduled" };
    int wide = sh->width >= 1440;   /* spec: below 1440 px the right column moves under "Continue working" */
    cui_row_begin(ui, &(cui_box){ .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_START, .dir = wide ? CUI_ROW : CUI_COLUMN });
    cui_column(ui, .width = CUI_FILL, .gap = 16) {
        /* Continue working — real content only (needs C storage) */
        cui_text(ui, bb_t(sh, "home.continue"), .font = sh->f_medium, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
        cui_column(ui, .width = CUI_FILL, .pad = 20, .radius = 12, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .gap = 10) {
            cui_empty_state(ui, bb_t(sh, "home.setup"), .icon = CUI_ICON_FOLDER_OPEN, .description = bb_t(sh, "home.continue_empty"));
            bb_status_line(sh, "info", BB_ROLE_INFO, bb_t(sh, "home.storage_unavailable"));
        }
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
            unavailable_value_rows(sh, stages, 6);
            bb_panel_end(sh);
            bb_panel_begin(sh, bb_t(sh, "home.results"), "chart-column");
            bb_status_line(sh, "cloud-off", BB_ROLE_TEXT_MUTED, bb_t(sh, "home.results_unavailable"));
            bb_panel_end(sh);
        }
    }
    cui_column(ui, .width = wide ? CUI_PX(380) : CUI_FILL, .gap = 16) {
        bb_panel_begin(sh, bb_t(sh, "home.attention"), NULL);
        bb_status_line(sh, "info", BB_ROLE_INFO, bb_t(sh, "home.storage_unavailable"));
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
        cui_separator(ui);
        if (index < BB_SCREEN_COUNT) {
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
        }
        cui_row(ui, .gap = 8) {
            if (cui_button(ui, bb_t(sh, "ph.go_home"), .variant = CUI_BUTTON_OUTLINE)) {
                bbf_error e;
                bb_router_navigate_id(&sh->st->router, "HOME-01", NULL, 0, &e);
            }
        }
    }
}
