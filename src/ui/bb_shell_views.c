/* HOME-01 Overview and the honest placeholder for routes not implemented in this build (owner: B-UI).
 * PRV-R07 (Issue #136 PRV-016): the Overview reads the OPEN brand scope through the accepted read models only (content
 * board list, calendar_entry list, plan list + plan approval, document list for local publication drafts and manual
 * performance records). Nothing is cached across a scope / generation change and nothing is polled: the model is re-read
 * when the page is (re-)entered, which is how every mutation made on Board / Detail / Calendar / Plan / Publishing reaches
 * it (the same frame-gap re-read rule the Board and the Calendar use), and on a workspace / brand switch.
 * Truth rules: a local publication draft is never shown as published, online metrics are never shown (and never as 0:
 * "not connected" is stated), a count the read could not produce is "—" with the reason, never 0.
 * Layout follows docs/design/layouts/HOME-01-Overview.png and SCREEN_SPECIFICATIONS.md (HOME-01). */
#include "bb_shell_priv.h"
#ifdef BB_HAVE_PROVISION
#include "bb_shell_provision.h"
#endif
#include "bb_ui_kit.h"
#include "bb_workspace.h"
#include "bb_services.h"
#include "bb_content.h"
#include "bb_content_policy.h"
#include "bb_calendar.h"
#include "bb_plan.h"
#include "bb_publish.h"
#include "bb_overview.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static void loc_num(bb_shell *sh, const char *in, char *out, size_t cap) { bb_digits(sh->st->locale, sh->st->digits, in, out, cap); }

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

/* ------------------------------------------------------------------ PRV-R07 live model of the open brand scope */
typedef struct home_model {
    uint64_t gen;
    char ws[37], brand[37];
    int frame, loaded;
    int board_rc;                    /* content list read status */
    bb_cnt_row *rows;
    int nrows, live;
    unsigned char *awaiting;         /* per row: review without an effective approval / approved claimed without one */
    int pipe[BB_OVW_PIPE], published, archived, unknown;
    int recent[3], nrecent;
    int attn[4], nattn;
    int cal_rc;
    bb_cal_entry *cal;
    int ncal;
    int slots_rc;
    bb_ovw_slot *slots;
    int nslots;
    bb_ovw_slot_stats sst;
    int plan_rc;
    bb_plan_head plan;
    int pav_rc;
    bb_plan_approval_view pav;
    int docs_rc;
    bb_ovw_docs docs;
    unsigned loads;                  /* reads performed (tests: no polling) */
} home_model;
static home_model g_hm;

static void hm_drop(home_model *m) {
    bbf_free(m->rows);
    bbf_free(m->awaiting);
    bb_cal_entries_free(m->cal, m->ncal);
    bbf_free(m->slots);
    bb_plan_head_free(&m->plan);
    m->rows = NULL; m->awaiting = NULL; m->cal = NULL; m->slots = NULL;
    m->nrows = m->live = m->ncal = m->nslots = m->nrecent = m->nattn = 0;
    memset(&m->pav, 0, sizeof m->pav);
    memset(&m->docs, 0, sizeof m->docs);
    memset(&m->sst, 0, sizeof m->sst);
    m->loaded = 0;
}

static void hm_load(home_model *m, const bb_content_service *s) {
    bbf_error e;
    char *j;
    int i;
    hm_drop(m);
    m->loads++;
    memset(&e, 0, sizeof e);
    m->board_rc = m->cal_rc = m->slots_rc = m->plan_rc = m->pav_rc = m->docs_rc = BBF_E_UNAVAILABLE;
    if ((j = bb_content_list_json(s, &e)) != NULL) {
        int n = bb_cnt_rows_all(j, &m->rows);
        bbf_free(j);
        m->board_rc = n < 0 ? BBF_E_FORMAT : BBF_OK;
        m->nrows = n < 0 ? 0 : n;
    } else m->board_rc = e.code ? e.code : BBF_E_IO;
    if (m->board_rc == BBF_OK) {
        memset(&e, 0, sizeof e);
        if (bb_sync_entities(s, m->rows, m->nrows, NULL, NULL, NULL, &e) != BBF_OK)
            bbf_log(BBF_LOG_WARN, "ui", "overview: outbox read: %s", bbf_status_name(e.code));
        m->live = bb_ovw_pipeline(m->rows, m->nrows, m->pipe, &m->published, &m->archived, &m->unknown);
        m->nrecent = bb_ovw_recent(m->rows, m->nrows, m->recent, 3);
        m->awaiting = m->nrows ? (unsigned char *)bbf_alloc((size_t)m->nrows) : NULL;
        if (m->awaiting) memset(m->awaiting, 0, (size_t)m->nrows);
        for (i = 0; m->awaiting && i < m->nrows; i++) {   /* the Board's own approval read (bb_content_approval) */
            int st = bb_stage_of(m->rows[i].stage);
            bb_approval_view av;
            if (m->rows[i].deleted || (st != BB_STAGE_REVIEW && st != BB_STAGE_APPROVED)) continue;
            memset(&e, 0, sizeof e);
            if (bb_content_approval(s, m->rows[i].id, &av, &e) != BBF_OK) continue;
            m->awaiting[i] = (st == BB_STAGE_REVIEW && !av.effective && !av.linked_unavailable) || (st == BB_STAGE_APPROVED && av.claims_without);
        }
        m->nattn = bb_ovw_attention(m->rows, m->nrows, m->awaiting, m->attn, 4);
    }
    memset(&e, 0, sizeof e);
    if ((j = bb_cal_list_json(s, &e)) != NULL) {
        int n = bb_cal_rows_all(j, &m->cal);
        bbf_free(j);
        m->cal_rc = n < 0 ? BBF_E_FORMAT : BBF_OK;
        m->ncal = n < 0 ? 0 : n;
    } else m->cal_rc = e.code ? e.code : BBF_E_IO;
    memset(&e, 0, sizeof e);
    if ((j = bb_plan_list_json(s, &e)) != NULL) {
        m->plan_rc = bb_plan_parse_list(j, &m->plan) == 0 ? BBF_OK : BBF_E_FORMAT;
        if (m->board_rc == BBF_OK) {
            int n = bb_ovw_plan_slots(j, m->rows, m->nrows, m->cal_rc == BBF_OK ? m->cal : NULL, m->ncal, &m->slots, &m->sst);
            m->slots_rc = n < 0 ? BBF_E_FORMAT : BBF_OK;
            m->nslots = n < 0 ? 0 : n;
        }
        bbf_free(j);
    } else m->plan_rc = e.code ? e.code : BBF_E_IO;
    if (m->plan_rc == BBF_OK && m->plan.present) {
        memset(&e, 0, sizeof e);
        m->pav_rc = bb_plan_approval(s, m->plan.id, &m->pav, &e);
    }
    memset(&e, 0, sizeof e);
    if (m->board_rc == BBF_OK && (j = bb_pub_doc_list_json(s, &e)) != NULL) {
        m->docs_rc = bb_ovw_docs_count(j, m->rows, m->nrows, &m->docs) == 0 ? BBF_OK : BBF_E_FORMAT;
        bbf_free(j);
    } else if (m->board_rc == BBF_OK) m->docs_rc = e.code ? e.code : BBF_E_IO;
    m->loaded = 1;
}

/* scope key + (re-)entry: the same rules as the Board and the Calendar (no polling, no cache across a scope change) */
static home_model *hm_ensure(bb_shell *sh, const bb_content_service *s) {
    home_model *m = &g_hm;
    uint64_t g = bb_services_generation();
    if (m->gen != g || strcmp(m->ws, s->workspace_id) || strcmp(m->brand, s->brand_id)) {
        hm_drop(m);
        m->gen = g;
        bbf_strlcpy(m->ws, s->workspace_id, sizeof m->ws);
        bbf_strlcpy(m->brand, s->brand_id, sizeof m->brand);
    }
    if (!m->loaded || m->frame + 1 < sh->frame_count) hm_load(m, s);
    m->frame = sh->frame_count;
    return m;
}

static const char *stage_text(bb_shell *sh, const char *stage) {
    char key[64];
    if (bb_stage_of(stage) == BB_STAGE_UNKNOWN) return stage && *stage ? stage : "?";
    snprintf(key, sizeof key, "cnt.stage.%.40s", stage);
    return bb_t(sh, key);
}
static void num_text(bb_shell *sh, int v, char *out, size_t cap) {
    char a[24];
    snprintf(a, sizeof a, "%d", v);
    loc_num(sh, a, out, cap);
}
/* "{n}" in a localized template */
static void tpl_n(bb_shell *sh, const char *key, int v, char *out, size_t cap) {
    char n[32];
    const char *t = bb_t(sh, key), *p = strstr(t, "{n}");
    num_text(sh, v, n, sizeof n);
    if (!p) { snprintf(out, cap, "%s %s", t, n); return; }
    snprintf(out, cap, "%.*s%s%s", (int)(p - t), t, n, p + 3);
}
static void day_label(bb_shell *sh, int days, char *out, size_t cap) {
    bb_date g = bb_civil_from_days(days);
    char raw[96], k[32];
    int jy, jm, jd;
    bb_to_jalali(g.y, g.m, g.d, &jy, &jm, &jd);
    if (sh->st->calendar_jalali) { snprintf(k, sizeof k, "cal.jm.%d", jm - 1); snprintf(raw, sizeof raw, "%d %s %d", jd, bb_t(sh, k), jy); }
    else { snprintf(k, sizeof k, "cal.gm.%d", g.m - 1); snprintf(raw, sizeof raw, "%d %s %d", g.d, bb_t(sh, k), g.y); }
    loc_num(sh, raw, out, cap);
}
static int today_day(void) {
    struct tm t;
    bb_localtime(time(NULL), &t);
    return bb_days_from_civil(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
}

/* one line of a week day: what is on it (calendar entries of the scope, then the applied plan slots) */
static int week_lines(bb_shell *sh, const home_model *m, int d, char lines[2][BB_TITLE_BUF + 96], int *total) {
    int i, k = 0, n = 0;
    for (i = 0; m && m->cal_rc == BBF_OK && i < m->ncal; i++) {
        const bb_cal_entry *x = &m->cal[i];
        int row;
        char kk[40];
        if (x->deleted || !x->dated || d < x->start_day || d > x->end_day) continue;
        n++;
        if (k >= 2) continue;
        row = bb_ovw_row_of(m->rows, m->nrows, x->content_id);
        snprintf(kk, sizeof kk, "cal2.kind.%s", bb_cal_kind_name(x->kind));
        snprintf(lines[k++], BB_TITLE_BUF + 96, "%s \xC2\xB7 %s", bb_t(sh, kk),
                 x->has_title ? x->title : row >= 0 ? m->rows[row].title : bb_t(sh, kk));
    }
    for (i = 0; m && i < m->nslots; i++) {
        if (m->slots[i].day != d) continue;
        n++;
        if (k >= 2) continue;
        snprintf(lines[k++], BB_TITLE_BUF + 96, "%s \xC2\xB7 %s", bb_t(sh, "home.kind_plan_slot"), m->rows[m->slots[i].row].title);
    }
    *total = n;
    return k;
}

static void week_strip(bb_shell *sh, const home_model *m) {
    cui_ctx *ui = sh->ui;
    int today = today_day(), first, i;
    first = bb_week_first_day(today, sh->st->locale);   /* Saturday in FA, Monday in EN */
    cui_row(ui, .gap = 8, .width = CUI_FILL) {
        for (i = 0; i < 7; i++) {
            int d = first + i, jy, jm, jd, nl, total = 0, k;
            bb_date g = bb_civil_from_days(d);
            char wk[24], line1[64], line2[64], a[64], b[64], lines[2][BB_TITLE_BUF + 96];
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
            nl = week_lines(sh, m, d, lines, &total);
            cui_column(ui, .width = CUI_GROW(1), .min_width = 96, .height = CUI_PX(128), .pad = 10, .gap = 2, .radius = 10, .clip = true,
                       .border = is_today ? 1.5f : 1, .border_color = bb_c(sh, is_today ? BB_ROLE_ACCENT_SOFT : BB_ROLE_BORDER),
                       .bg = bb_c(sh, BB_ROLE_BACKGROUND)) {
                cui_row(ui, .width = CUI_FILL) {
                    cui_text(ui, bb_t(sh, wk), .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
                    cui_spacer(ui);
                    cui_text(ui, line1, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .tabular = true);
                }
                cui_text(ui, a, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .nowrap = true);
                cui_spacer(ui);
                if (!m) cui_text(ui, "\xE2\x80\x94", .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));   /* not read: never "empty" */
                else if (!total) cui_text(ui, bb_t(sh, "home.week_empty"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
                for (k = 0; k < nl; k++) cui_text(ui, lines[k], .size = 12, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true, .width = CUI_FILL);
                if (total > nl) {
                    char more[64];
                    tpl_n(sh, "home.week_more", total - nl, more, sizeof more);
                    cui_text(ui, more, .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
                }
            }
        }
    }
}

static void live_continue(bb_shell *sh, const home_model *m) {
    cui_ctx *ui = sh->ui;
    int i;
    if (m->board_rc != BBF_OK) { bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "home.read_failed")); return; }
    if (m->nrecent == 0) {
        cui_empty_state(ui, bb_t(sh, m->live ? "home.continue_done" : "home.continue_none"), .icon = CUI_ICON_FOLDER_OPEN,
                        .description = bb_t(sh, m->live ? "home.continue_done_desc" : "home.continue_empty"));
        cui_row(ui, .width = CUI_FILL, .justify = CUI_JUSTIFY_CENTER) {
            if (cui_button(ui, bb_t(sh, "home.open_board"), .variant = CUI_BUTTON_OUTLINE, .icon = CUI_ICON_ARROW_RIGHT)) {
                bbf_error e;
                bb_router_navigate_id(&sh->st->router, "PLAN-01", NULL, 0, &e);
            }
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "home.open_board"), "", 0u);
        return;
    }
    cui_row(ui, .width = CUI_FILL, .gap = 12) {
        for (i = 0; i < m->nrecent; i++) {
            const bb_cnt_row *r = &m->rows[m->recent[i]];
            char nm[BB_TITLE_BUF + 64];
            cui_push_id(ui, r->id);
            cui_column(ui, .width = CUI_GROW(1), .pad = 14, .gap = 8, .radius = 10, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER),
                       .bg = bb_c(sh, BB_ROLE_BACKGROUND), .clip = true) {
                cui_badge(ui, stage_text(sh, r->stage), .tone = CUI_TONE_NEUTRAL);
                cui_text(ui, r->title, .font = sh->f_semibold, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
                snprintf(nm, sizeof nm, "%s %s", bb_t(sh, "home.open_item"), r->title);
                if (cui_button(ui, bb_t(sh, "home.open_item"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM,
                               .icon_right = bb_dir_icon(sh, BB_SEM_GO)))
                    bb_content_request(sh, r->id, 0);   /* the exact content id: PLAN-04 states its own head */
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, r->id, 0u);
            }
            cui_pop_id(ui);
        }
    }
}

static void live_pipeline(bb_shell *sh, const home_model *m, const char *const *keys) {
    int i, max = 1;
    char a[160];
    if (m->board_rc != BBF_OK) { unavailable_value_rows(sh, keys, BB_OVW_PIPE); bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "home.read_failed")); return; }
    for (i = 0; i < BB_OVW_PIPE; i++) if (m->pipe[i] > max) max = m->pipe[i];
    for (i = 0; i < BB_OVW_PIPE; i++) {
        num_text(sh, m->pipe[i], a, sizeof a);   /* a known local count: 0 is a real value here */
        cui_row(sh->ui, .width = CUI_FILL, .gap = 12, .align = CUI_ALIGN_CENTER) {
            cui_text(sh->ui, bb_t(sh, keys[i]), .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_PX(110));
            cui_progress(sh->ui, (float)m->pipe[i] / (float)max, .height = 6);
            cui_text(sh->ui, a, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .tabular = true);
        }
    }
    {
        char p[96], r[96], l[220];
        tpl_n(sh, "home.pipe_published", m->published, p, sizeof p);
        tpl_n(sh, "home.pipe_archived", m->archived, r, sizeof r);
        snprintf(l, sizeof l, "%s \xC2\xB7 %s", p, r);
        cui_text(sh->ui, l, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
    }
}

static void live_analytics(bb_shell *sh, const home_model *m) {
    char l[200];
    if (m->docs_rc != BBF_OK) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "home.read_failed"));
    else if (m->docs.perf_records > 0) {
        tpl_n(sh, "home.perf_records", m->docs.perf_records, l, sizeof l);
        bb_status_line(sh, "chart-column", BB_ROLE_TEXT, l);
    } else bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "home.perf_none"));
    bb_status_line(sh, "cloud-off", BB_ROLE_TEXT_MUTED, bb_t(sh, "home.results_unavailable"));   /* online: never a 0 */
    if (cui_button(sh->ui, bb_t(sh, "home.open_analytics"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon_right = bb_dir_icon(sh, BB_SEM_GO))) {
        bbf_error e;
        bb_router_navigate_id(&sh->st->router, "ANL-01", NULL, 0, &e);
    }
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "home.open_analytics"), "", 0u);
}

static void live_plan(bb_shell *sh, const home_model *m) {
    cui_ctx *ui = sh->ui;
    char l[400], a[96], b[96], t[200];
    if (m->plan_rc != BBF_OK) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "home.read_failed"));
    else if (!m->plan.present) bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "home.plan_none"));
    else {
        int i, month = 0, today = today_day();
        bb_date g = bb_civil_from_days(today);
        if (m->plan.has_settings) {
            day_label(sh, m->plan.set.start, a, sizeof a);
            day_label(sh, m->plan.set.end, b, sizeof b);
            snprintf(l, sizeof l, "%s \xE2\x80\x93 %s", a, b);
            cui_text(ui, l, .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
        }
        for (i = 0; i < m->nslots; i++) {   /* slots in the current month of the calendar the user reads */
            bb_date s = bb_civil_from_days(m->slots[i].day);
            if (sh->st->calendar_jalali) {
                int y1, m1, d1, y2, m2, d2;
                bb_to_jalali(s.y, s.m, s.d, &y1, &m1, &d1);
                bb_to_jalali(g.y, g.m, g.d, &y2, &m2, &d2);
                month += y1 == y2 && m1 == m2;
            } else month += s.y == g.y && s.m == g.m;
        }
        tpl_n(sh, "home.plan_slots", m->nslots, a, sizeof a);
        tpl_n(sh, "home.plan_month", month, b, sizeof b);
        snprintf(l, sizeof l, "%s \xC2\xB7 %s", a, b);
        cui_text(ui, l, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        if (m->sst.archived > 0) { tpl_n(sh, "home.plan_hidden_archived", m->sst.archived, t, sizeof t); cui_text(ui, t, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL); }
        if (m->sst.missing > 0) { tpl_n(sh, "home.plan_hidden_missing", m->sst.missing, t, sizeof t); cui_text(ui, t, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL); }
        if (m->pav_rc == BBF_OK && m->pav.effective) bb_status_line(sh, "circle-check", BB_ROLE_SUCCESS, bb_t(sh, "home.plan_approved"));
        else if (m->pav_rc == BBF_OK && m->pav.linked) bb_status_line(sh, "lock", BB_ROLE_TEXT_MUTED, bb_t(sh, "home.plan_approval_linked"));
        else if (m->pav_rc == BBF_OK) bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, bb_t(sh, "home.plan_not_approved"));
        bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "home.plan_local_note"));
    }
    if (cui_button(ui, bb_t(sh, "home.open_plan"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon_right = bb_dir_icon(sh, BB_SEM_GO))) {
        bbf_error e;
        bb_router_navigate_id(&sh->st->router, "PLAN-03", NULL, 0, &e);
    }
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "home.open_plan"), "", 0u);
}

static void live_publishing(bb_shell *sh, const home_model *m) {
    char l[200];
    if (m->docs_rc != BBF_OK) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "home.read_failed"));
    else if (m->docs.pub_drafts > 0) { tpl_n(sh, "home.pub_drafts", m->docs.pub_drafts, l, sizeof l); bb_status_line(sh, "file-text", BB_ROLE_TEXT, l); }
    else bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "home.pub_drafts_none"));
    if (m->board_rc == BBF_OK && m->published > 0) {
        tpl_n(sh, "home.pub_marked", m->published, l, sizeof l);
        cui_text(sh->ui, l, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
    }
    bb_status_line(sh, "cloud-off", BB_ROLE_TEXT_MUTED, bb_t(sh, "home.pub_online_unavailable"));
    if (cui_button(sh->ui, bb_t(sh, "home.open_publishing"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon_right = bb_dir_icon(sh, BB_SEM_GO))) {
        bbf_error e;
        bb_router_navigate_id(&sh->st->router, "SOC-02", NULL, 0, &e);
    }
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "home.open_publishing"), "", 0u);
}

static void live_attention(bb_shell *sh, const home_model *m) {
    cui_ctx *ui = sh->ui;
    int i;
    if (m->board_rc != BBF_OK) { bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "home.read_failed")); return; }
    if (m->nattn == 0) { bb_status_line(sh, "circle-check", BB_ROLE_SUCCESS, bb_t(sh, "home.attention_none")); return; }
    for (i = 0; i < m->nattn && i < 4; i++) {
        const bb_cnt_row *r = &m->rows[m->attn[i]];
        const char *why = (r->refused || r->conflicts || r->blocked) ? "home.attn_sync" : "home.attn_approval";
        char nm[BB_TITLE_BUF + 200];
        cui_push_id(ui, r->id);
        cui_column(ui, .gap = 2, .width = CUI_FILL, .pad_y = 4) {
            cui_text(ui, r->title, .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
            cui_text(ui, bb_t(sh, why), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
            if (cui_button(ui, bb_t(sh, "home.open_item"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) bb_content_request(sh, r->id, 0);
            snprintf(nm, sizeof nm, "%s %s", bb_t(sh, "home.open_item"), r->title);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, r->id, 0u);
        }
        cui_pop_id(ui);
    }
    if (m->nattn > 4) {
        char l[96];
        tpl_n(sh, "home.week_more", m->nattn - 4, l, sizeof l);
        cui_text(ui, l, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
    }
}

/* tests (tests/ui/test_ui_overview.c): the live model as the page read it */
int bb_home_t_counts(int pipe[6], int *published, int *archived, int *slots, int *recent, int *attention, int *pub_drafts, int *perf) {
    const home_model *m = &g_hm;
    int i;
    if (!m->loaded) return -1;
    for (i = 0; pipe && i < BB_OVW_PIPE; i++) pipe[i] = m->pipe[i];
    if (published) *published = m->published;
    if (archived) *archived = m->archived;
    if (slots) *slots = m->nslots;
    if (recent) *recent = m->nrecent;
    if (attention) *attention = m->nattn;
    if (pub_drafts) *pub_drafts = m->docs_rc == BBF_OK ? m->docs.pub_drafts : -1;
    if (perf) *perf = m->docs_rc == BBF_OK ? m->docs.perf_records : -1;
    return m->board_rc;
}
unsigned bb_home_t_loads(void) { return g_hm.loads; }
const char *bb_home_t_recent_id(int i) { return i >= 0 && i < g_hm.nrecent ? g_hm.rows[g_hm.recent[i]].id : NULL; }
const char *bb_home_t_scope(void) { return g_hm.brand; }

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
    /* PRV-R07: the live model of the open brand (NULL: a fixture is installed, or no workspace / storage) */
    const bb_content_service *cs = fx ? NULL : bb_content_svc();
    home_model *m = cs && cs->available && !cs->fixture ? hm_ensure(sh, cs) : NULL;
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
            else if (m) live_continue(sh, m);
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
        week_strip(sh, m);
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
            else if (m) live_pipeline(sh, m, stages);
            else unavailable_value_rows(sh, stages, 6);
            bb_panel_end(sh);
            bb_panel_begin(sh, bb_t(sh, m ? "home.analytics" : "home.results"), "chart-column");
            if (fx && !fx_ready) bb_skeleton_chart(sh, 7, 1);
            else if (fx) fx_results(sh, fx);
            else if (m) live_analytics(sh, m);
            else bb_status_line(sh, "cloud-off", BB_ROLE_TEXT_MUTED, bb_t(sh, "home.results_unavailable"));
            bb_panel_end(sh);
        }
        /* PRV-R07: "This month's plan" reads the stored plan (PLAN-03) and its applied slots; "Publishing" states the
         * local publication drafts (PH07 local workspace) and that online publishing is not connected. Nothing is
         * simulated: a local draft is a draft, never "published". */
        cui_row(ui, .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_START) {
            cui_column(ui, .width = CUI_GROW(1)) {
                if (m) {
                    bb_panel_begin_id(sh, "home-plan", bb_t(sh, "home.month_plan"), "calendar");
                    live_plan(sh, m);
                    bb_panel_end(sh);
                } else {
                    bb_notice n = { .kind = BB_NOTICE_UNAVAILABLE, .title = bb_t(sh, "home.plan_no_workspace"),
                                    .body = bb_t(sh, "home.no_workspace_desc"), .status = BBF_OK };
                    bb_region_unavailable(sh, "home-plan", bb_t(sh, "home.month_plan"), "calendar", &n, 72.0f);
                }
            }
            cui_column(ui, .width = CUI_GROW(1)) {
                if (m) {
                    bb_panel_begin_id(sh, "home-published", bb_t(sh, "home.publishing"), "send");
                    live_publishing(sh, m);
                    bb_panel_end(sh);
                } else {
                    bb_notice n = { .kind = BB_NOTICE_UNAVAILABLE, .title = bb_t(sh, "home.pub_no_workspace"),
                                    .body = bb_t(sh, "home.no_workspace_desc"), .status = BBF_OK };
                    bb_region_unavailable(sh, "home-published", bb_t(sh, "home.publishing"), "send", &n, 72.0f);
                }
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
        } else if (m) live_attention(sh, m);
        else bb_status_line(sh, "circle-check", BB_ROLE_SUCCESS, bb_t(sh, "home.attention_none"));   /* HOME-01-3 */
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
