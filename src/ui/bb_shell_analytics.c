/* PH08-ANL-I01 local Analytics workspace: ANL-01 Overview (`analytics`), ANL-02 Content insights
 * (`analytics/content/:id`) and ANL-03 Review (`analytics/review`). Owner: Phase 08 analytics slice (B-UI conventions,
 * BB-UX02 shared kit, bb_present formatting). Model: bb_analytics.h.
 *
 *  - Every figure on these pages comes from a performance record the user entered and confirmed (provenance
 *    "manual_entry"); nothing is fetched from a provider, estimated or filled in. A metric that was not provided is shown
 *    as "—" with the reason and never as 0; a calculation states its numerator and denominator or why it is unavailable.
 *  - ANL-02 opens on the EXACT content identity (`analytics/content/<content uuid>`). A new record binds the content's
 *    head revision and digest; a revision of a record binds the record's exact base (rev + sha256). A stale base is
 *    refused by storage (CONFLICT): the edit is kept, nothing is overwritten. Storage history keeps every earlier
 *    revision of an observation.
 *  - Unsaved revisions of a saved record are autosaved in storage and offered for recovery after a restart.
 *  - Comparisons are observational (same format, similar post age, sample size shown) and findings carry a caveat.
 *  - Live Instagram Insights, account connection, retention, outcome attribution, AI review and plan proposals are
 *    BLOCKED rows with their gate.
 *  - Records are written only in never-linked local workspaces (ANL-CR-01 proposal); linked workspaces are read-only. */
#include "bb_shell_priv.h"
#include "bb_ui_kit.h"
#include "bb_analytics.h"
#include "bb_present.h"
#include "bb_services.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

/* GCC -Wformat-truncation (-O3, MinGW) cannot see that UI text is bounded; display strings are composed through this
 * vsnprintf wrapper (always terminated; a cut display string is never data: stored values are never built here) */
static int sfmt(char *out, size_t cap, const char *fmt, ...) BBF_PRINTF(3, 4);
static int sfmt(char *out, size_t cap, const char *fmt, ...) {
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(out, cap, fmt, ap);
    va_end(ap);
    return n;
}
/* QA01 F08: an empty state never invites an action the workspace refuses (a linked workspace cannot add observations) */
static const char *empty_key(void) {
    const char *b = bb_anl_write_block(bb_content_svc());
    return b && strcmp(b, "anl.ro.no_workspace") ? "anl.compare_empty_ro" : "anl.compare_empty";
}
#define ANL_AUTOSAVE_S 1.5
#define ANL_FIND_MAX 256
#define ANL_HIST_MAX 32

enum { ANL_RANGE_7 = 0, ANL_RANGE_30, ANL_RANGE_90, ANL_RANGE_ALL, ANL_RANGE_COUNT };
enum { ED_NONE = 0, ED_NEW, ED_REVISE };

typedef struct anl_text {   /* the editor holds exactly what the user typed */
    char start[16], end[16], obs[16], pub[16];
    char remote[BB_ANL_REMOTE_MAX * 4 + 8];
    char ref[BB_ANL_REF_BUF];
    char m[BB_ANL_M_COUNT][40];
    bool verified;
} anl_text;

typedef struct anl_view {
    uint64_t gen;
    char ws[37], brand[37];
    /* scope data (all three pages) */
    int loaded, frame, rc;
    bb_anl_record *recs;
    int nrec;
    bb_anl_content *cs;
    int nc;
    bb_anl_entry *ents;
    int nent;
    bb_anl_summary sum;
    bb_anl_finding finds[ANL_FIND_MAX];
    int nfind;
    int range, custom;
    int route;                       /* the analytics page drawn last: entering another one re-reads storage */
    long long from, to, today;
    int metric;
    /* ANL-02 */
    char cid[37];
    int c_loaded, c_frame, c_rc;
    bb_cnt_row item;
    int sel;                         /* index into recs of the selected record, -1 none */
    int mode;                        /* ED_* */
    anl_text ed, base;
    char edit_id[37], edit_sha[65];
    long long edit_rev;
    int stale;
    char msg[400];
    int save_rc;
    unsigned saves, refusals, conflicts, autosaves, recovered, copies;
    bb_hist_row hist[ANL_HIST_MAX];
    int nhist, hist_total;
    bb_anl_autosave_rec as;
    int as_offer;
    anl_text as_last;
    double changed_at;
    int as_pending;
    char *findings_json;             /* last copied findings (tests) */
} anl_view;

static anl_view g_av;
static int g_av_init;
static anl_view *AV(void) {
    if (!g_av_init) { memset(&g_av, 0, sizeof g_av); g_av.sel = -1; g_av.range = ANL_RANGE_30; g_av_init = 1; }
    return &g_av;
}

static void free_scope_data(anl_view *v) {
    bb_anl_records_free(v->recs, v->nrec);
    v->recs = NULL;
    v->nrec = 0;
    bbf_free(v->cs);
    v->cs = NULL;
    v->nc = 0;
    bbf_free(v->ents);
    v->ents = NULL;
    v->nent = 0;
    v->nfind = 0;
}

static void scope_check(const bb_content_service *s) {
    anl_view *v = AV();
    uint64_t g = bb_services_generation();
    if (v->gen == g && !strcmp(v->ws, s->workspace_id) && !strcmp(v->brand, s->brand_id)) return;
    free_scope_data(v);
    bb_anl_autosave_free(&v->as);
    v->loaded = v->c_loaded = 0;
    v->cid[0] = 0;
    v->sel = -1;
    v->mode = ED_NONE;
    v->msg[0] = 0;
    v->stale = 0;
    v->as_offer = 0;
    v->gen = g;
    bbf_strlcpy(v->ws, s->workspace_id, sizeof v->ws);
    bbf_strlcpy(v->brand, s->brand_id, sizeof v->brand);
}

/* ============================================================== formatting */
static const char *err_key(int code) {
    switch (code) {
    case BBF_E_CONFLICT: return "anl.err.stale";
    case BBF_E_STATE: return "anl.err.state";
    case BBF_E_FORMAT: case BBF_E_ARG: return "anl.err.invalid";
    case BBF_E_FORBIDDEN: return "anl.err.forbidden";
    case BBF_E_NOT_FOUND: return "anl.err.not_found";
    case BBF_E_DISK_FULL: return "anl.err.disk_full";
    case BBF_E_UNAVAILABLE: case BBF_E_NOT_IMPLEMENTED: return "anl.err.unavailable";
    default: return "anl.err.storage";
    }
}
static void say(bb_shell *sh, const char *lead_key, const bbf_error *e, char *out, size_t cap) {
    if (e && e->code) {
        bbf_log(BBF_LOG_WARN, "ui", "analytics: %s: %s %s", lead_key, bbf_status_name(e->code), e->message);
        sfmt(out, cap, "%s %s", bb_t(sh, lead_key), bb_t(sh, err_key(e->code)));
    } else sfmt(out, cap, "%s", bb_t(sh, lead_key));
}
static void num(bb_shell *sh, long long n, char *out, size_t cap) { bb_fmt_number(sh->st->locale, sh->st->digits, n, out, cap); }
/* localized digits of an ASCII decimal string ("1.90%", "2.40x"): shared digit rule (bb_digits), "x" -> U+00D7 */
static void loc_digits(bb_shell *sh, const char *ascii, char *out, size_t cap) {
    char tmp[96];
    size_t o = 0;
    const char *p;
    bb_digits(sh->st->locale, sh->st->digits, ascii, tmp, sizeof tmp);
    for (p = tmp; *p && o + 3 < cap; p++) {
        if (*p == 'x') { out[o++] = (char)0xC3; out[o++] = (char)0x97; }
        else out[o++] = *p;
    }
    out[o] = 0;
}
static void pct(bb_shell *sh, long long ppm, char *out, size_t cap) {
    char a[48];
    bb_anl_fmt_percent(ppm, a, sizeof a);
    loc_digits(sh, a, out, cap);
}
static void ratio(bb_shell *sh, long long ppm, char *out, size_t cap) {
    char a[48];
    bb_anl_fmt_ratio(ppm, a, sizeof a);
    loc_digits(sh, a, out, cap);
}
static void median(bb_shell *sh, long long mx2, char *out, size_t cap) {
    char a[48];
    if (mx2 & 1) { sfmt(a, sizeof a, "%lld.5", mx2 / 2); loc_digits(sh, a, out, cap); }
    else num(sh, mx2 / 2, out, cap);
}
static void day(bb_shell *sh, long long d, char *out, size_t cap) {
    if (d < 0) { sfmt(out, cap, "\xE2\x80\x94"); return; }
    bb_fmt_datetime(sh->st->locale, sh->st->digits, sh->st->calendar_jalali ? BB_CAL_JALALI : BB_CAL_GREGORIAN,
                    d * 86400LL + 43200LL, d * 86400LL + 43200LL, 0, BB_DT_DATE_ONLY, out, cap);
}
/* "{1}" / "{2}" / "{3}" placeholders with already formatted strings */
static void fill3(const char *tmpl, const char *a, const char *b, const char *c, char *out, size_t cap) {
    size_t o = 0;
    const char *p = tmpl ? tmpl : "";
    while (*p && o + 1 < cap) {
        if (p[0] == '{' && p[1] >= '1' && p[1] <= '3' && p[2] == '}') {
            const char *s = p[1] == '1' ? a : p[1] == '2' ? b : c;
            o += (size_t)sfmt(out + o, cap - o, "%s", s ? s : "");
            if (o >= cap) { o = cap - 1; break; }
            p += 3;
        } else out[o++] = *p++;
    }
    out[o] = 0;
}
static void filln(bb_shell *sh, const char *tmpl, long long n1, long long n2, char *out, size_t cap) {
    char a[48], b[48];
    num(sh, n1, a, sizeof a);
    num(sh, n2, b, sizeof b);
    fill3(tmpl, a, b, NULL, out, cap);
}
static const char *metric_label(bb_shell *sh, int m) {
    char k[48];
    sfmt(k, sizeof k, "anl.m.%s", bb_anl_metric_name(m));
    return bb_t(sh, k);
}
static const char *fmt_label(bb_shell *sh, const char *format) {
    char k[48];
    sfmt(k, sizeof k, "anl.fmt.%.20s", format && *format ? format : "undecided");
    return bb_t(sh, k);
}
static float page_width(bb_shell *sh) {
    float w = (float)sh->width - (252.0f - 184.0f * sh->mo_side.value) - 1.0f - 52.0f;
    if (sh->dock_open || sh->mo_dock.value > 0.0f) w -= 341.0f * sh->mo_dock.value;
    return w > 320.0f ? w : 320.0f;
}
/* the calculation in words: "1.90% = 1,880 ÷ 98,900" or "— reach not provided" */
static void calc_text(bb_shell *sh, const bb_anl_ratio *r, int as_ratio, char *val, size_t vcap, char *why, size_t wcap) {
    char a[48], b[48];
    if (r->state == BB_ANL_R_OK) {
        if (as_ratio) ratio(sh, r->ppm, val, vcap);
        else pct(sh, r->ppm, val, vcap);
        num(sh, r->num, a, sizeof a);
        num(sh, r->den, b, sizeof b);
        fill3(bb_t(sh, "anl.calc_parts"), a, b, metric_label(sh, r->den_metric), why, wcap);
        return;
    }
    sfmt(val, vcap, "\xE2\x80\x94");
    if (r->state == BB_ANL_R_ZERO_DEN) fill3(bb_t(sh, "anl.calc_zero_den"), metric_label(sh, r->den_metric), NULL, NULL, why, wcap);
    else if (r->state == BB_ANL_R_OVERFLOW) sfmt(why, wcap, "%s", bb_t(sh, "anl.kpi_overflow"));
    else fill3(bb_t(sh, "anl.calc_missing"), metric_label(sh, r->missing >= 0 ? r->missing : r->den_metric), NULL, NULL, why, wcap);
}

/* ============================================================== loading */
static void range_dates(anl_view *v) {
    if (v->custom) return;
    v->today = bb_anl_today();
    v->to = v->today;
    switch (v->range) {
    case ANL_RANGE_7: v->from = v->today - 6; break;
    case ANL_RANGE_90: v->from = v->today - 89; break;
    case ANL_RANGE_ALL: v->from = 0; break;
    default: v->from = v->today - 29; break;
    }
}
static void select_entries(anl_view *v) {
    bbf_free(v->ents);
    v->ents = (bb_anl_entry *)bbf_alloc(sizeof *v->ents * (size_t)(v->nc > 0 ? v->nc : 1));
    v->nent = v->ents ? bb_anl_select(v->recs, v->nrec, v->cs, v->nc, v->from, v->to, v->ents, &v->sum) : 0;
    v->nfind = bb_anl_findings(v->ents, v->nent, &v->sum, v->metric, v->finds, ANL_FIND_MAX);
}
static void load(bb_shell *sh, const bb_content_service *s) {
    anl_view *v = AV();
    bbf_error e;
    char *j;
    int n;
    (void)sh;
    free_scope_data(v);
    v->loaded = 1;
    v->rc = BBF_OK;
    memset(&e, 0, sizeof e);
    n = bb_anl_contents(s, &v->cs, &e);
    if (n < 0) { v->rc = n; return; }
    v->nc = n;
    memset(&e, 0, sizeof e);
    if (!(j = bb_anl_doc_list_json(s, &e))) { v->rc = e.code ? e.code : BBF_E_IO; return; }
    n = bb_anl_records_of(j, NULL, &v->recs);
    bbf_free(j);
    if (n < 0) { v->rc = BBF_E_FORMAT; v->recs = NULL; return; }
    v->nrec = n;
    range_dates(v);
    select_entries(v);
}

static void unavailable(bb_shell *sh, const bb_content_service *s) {
    bb_notice n = { .kind = BB_NOTICE_UNAVAILABLE, .title = bb_t(sh, "anl.no_workspace_title"),
                    .body = bb_t(sh, s->reason_key ? s->reason_key : "cnt.no_workspace"), .action = bb_t(sh, "cnt.choose_workspace"),
                    .action_icon = CUI_ICON_FOLDER_OPEN, .status = BBF_OK };
    if (bb_capability_notice(sh, "anl-unavailable", &n)) {
        bbf_error e;
        bb_router_navigate_id(&sh->st->router, "AUTH-03", NULL, 0, &e);
    }
}
static int ensure(bb_shell *sh, const bb_content_service *s) {
    anl_view *v = AV();
    if (!s->available) { unavailable(sh, s); return 0; }
    scope_check(s);
    {
        int r = bb_router_current(&sh->st->router)->index;
        if (!v->loaded || v->frame + 1 < sh->frame_count || v->route != r) load(sh, s);
        v->route = r;
    }
    v->frame = sh->frame_count;
    if (s->fixture) cui_badge(sh->ui, s->fixture, .tone = CUI_TONE_WARNING, .icon = CUI_ICON_INFO);
    if (v->rc != BBF_OK) {
        bb_panel_begin_id(sh, "anl-failed", bb_t(sh, "anl.read_failed_title"), "circle-alert");
        bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "anl.read_failed"));
        if (cui_button(sh->ui, bb_t(sh, "common.retry"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) load(sh, s);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "common.retry"), "", 0u);
        bb_panel_end(sh);
        return 0;
    }
    return 1;
}

/* ============================================================== shared pieces */
static void gated_row(bb_shell *sh, const char *id, const char *title_key, const char *why_key) {
    cui_ctx *ui = sh->ui;
    cui_column(ui, .width = CUI_FILL, .gap = 4, .id = id) {
        bb_status_line(sh, "lock", BB_ROLE_TEXT_SECONDARY, bb_t(sh, title_key));
        cui_text(ui, bb_t(sh, why_key), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
    }
    bb_a11y(sh, cui_make_id(ui, id), CUI_A11Y_TEXT, bb_t(sh, title_key), bb_t(sh, why_key), CUI_A11Y_DISABLED);
}
static void provider_panel(bb_shell *sh, const char *id) {
    bb_panel_begin_id(sh, id, bb_t(sh, "anl.provider"), "lock");
    gated_row(sh, "anl-gate-insights", "anl.gate.insights", "anl.gate.insights_why");
    gated_row(sh, "anl-gate-account", "anl.gate.account", "anl.gate.account_why");
    bb_panel_end(sh);
}
static void source_line(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    cui_row(ui, .gap = 8, .wrap = true, .align = CUI_ALIGN_CENTER, .id = "anl-source") {
        cui_badge(ui, bb_t(sh, "anl.source_manual"), .tone = CUI_TONE_INFO, .size = CUI_SIZE_SM, .icon = CUI_ICON_NOTEBOOK_PEN);
        cui_badge(ui, bb_t(sh, "anl.source_live_off"), .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM, .icon = CUI_ICON_LOCK);
    }
    bb_a11y(sh, cui_make_id(ui, "anl-source"), CUI_A11Y_STATUS, bb_t(sh, "anl.source"), bb_t(sh, "anl.source_manual"), 0u);
}
static void range_bar(bb_shell *sh, anl_view *v) {
    cui_ctx *ui = sh->ui;
    const char *items[ANL_RANGE_COUNT + 1];
    char a[64], b[64], line[200];
    int n = ANL_RANGE_COUNT;
    items[0] = bb_t(sh, "anl.range.7");
    items[1] = bb_t(sh, "anl.range.30");
    items[2] = bb_t(sh, "anl.range.90");
    items[3] = bb_t(sh, "anl.range.all");
    if (v->custom) items[n++] = bb_t(sh, "anl.range.custom");   /* an explicit range is shown as itself, never as a preset */
    cui_row(ui, .gap = 10, .wrap = true, .align = CUI_ALIGN_CENTER, .width = CUI_FILL, .id = "anl-range") {
        int sel = v->custom ? ANL_RANGE_COUNT : v->range, before = sel;
        cui_segmented(ui, "anl-range-seg", items, n, &sel, .size = CUI_SIZE_SM);
        if (sel != before && sel < ANL_RANGE_COUNT) { v->custom = 0; v->range = sel; range_dates(v); select_entries(v); }
        day(sh, v->from, a, sizeof a);
        day(sh, v->to, b, sizeof b);
        if (v->range == ANL_RANGE_ALL && !v->custom) sfmt(line, sizeof line, "%s", bb_t(sh, "anl.range_all_line"));
        else fill3(bb_t(sh, "anl.range_line"), a, b, NULL, line, sizeof line);
        cui_box(ui, .id = "anl-range-text") { cui_text(ui, line, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED)); }
        bb_a11y(sh, cui_make_id(ui, "anl-range-text"), CUI_A11Y_TEXT, bb_t(sh, "anl.range"), line, 0u);
        cui_spacer(ui);
        source_line(sh);
    }
}

/* ============================================================== ANL-01 Overview */
static void kpi(bb_shell *sh, const char *id, const char *label, const char *value, const char *sub, int missing) {
    cui_ctx *ui = sh->ui;
    char nm[400];
    if (cui_card_begin(ui, &(cui_card_opts){ .id = id, .width = CUI_GROW(1), .min_width = 150, .pad = 14, .gap = 4 })) {}
    cui_text(ui, label, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
    cui_text(ui, value, .font = sh->f_semibold, .size = 22, .color = bb_c(sh, missing ? BB_ROLE_TEXT_MUTED : BB_ROLE_TEXT));
    cui_text(ui, sub, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
    cui_card_end(ui);
    sfmt(nm, sizeof nm, "%s \xC2\xB7 %s", value, sub);
    bb_a11y(sh, cui_make_id(ui, id), CUI_A11Y_STATUS, label, nm, 0u);
}
static void kpis(bb_shell *sh, anl_view *v) {
    cui_ctx *ui = sh->ui;
    char val[64], sub[200], why[200];
    const bb_anl_summary *s = &v->sum;
    cui_row(ui, .gap = 12, .wrap = true, .width = CUI_FILL, .id = "anl-kpis") {
        static const int tot[3] = { BB_ANL_M_VIEWS, BB_ANL_M_REACH, BB_ANL_M_PROFILE_VISITS };
        int i;
        for (i = 0; i < 3; i++) {
            const bb_anl_metric_sum *m = &s->m[tot[i]];
            char id[32], lab[96];
            sfmt(id, sizeof id, "anl-kpi-%s", bb_anl_metric_name(tot[i]));
            fill3(bb_t(sh, "anl.kpi_total"), metric_label(sh, tot[i]), NULL, NULL, lab, sizeof lab);
            if (m->n_present > 0 && !m->overflow) num(sh, m->sum, val, sizeof val);
            else sfmt(val, sizeof val, "\xE2\x80\x94");   /* unavailable: never 0 */
            if (!m->n_total) sfmt(sub, sizeof sub, "%s", bb_t(sh, "anl.kpi_no_records"));
            else if (m->overflow) sfmt(sub, sizeof sub, "%s", bb_t(sh, "anl.kpi_overflow"));
            else filln(sh, bb_t(sh, m->n_present ? "anl.kpi_n_of" : "anl.kpi_none_report"), m->n_present, m->n_total, sub, sizeof sub);
            kpi(sh, id, lab, val, sub, m->n_present == 0 || m->overflow);
        }
        /* pooled engagement rate with its parts */
        if (s->engagement_n && s->engagement.state == BB_ANL_R_OK) {
            char a[48], b[48];
            pct(sh, s->engagement.ppm, val, sizeof val);
            num(sh, s->engagement.num, a, sizeof a);
            num(sh, s->engagement.den, b, sizeof b);
            fill3(bb_t(sh, "anl.kpi_eng_parts"), a, b, NULL, why, sizeof why);
            {
                char nn[96];
                filln(sh, bb_t(sh, "anl.kpi_n_of"), s->engagement_n, s->counted, nn, sizeof nn);
                sfmt(sub, sizeof sub, "%s \xC2\xB7 %s", why, nn);
            }
        } else {
            sfmt(val, sizeof val, "\xE2\x80\x94");
            sfmt(sub, sizeof sub, "%s", bb_t(sh, !s->counted ? "anl.kpi_no_records" : s->engagement.state == BB_ANL_R_OVERFLOW ? "anl.kpi_overflow" :
                                                 s->engagement.state == BB_ANL_R_ZERO_DEN ? "anl.kpi_eng_zero_reach" : "anl.kpi_eng_missing"));
        }
        kpi(sh, "anl-kpi-engagement", bb_t(sh, "anl.calc.engagement_rate"), val, sub, s->engagement.state != BB_ANL_R_OK);
        /* median saves */
        {
            const bb_anl_metric_sum *m = &s->m[BB_ANL_M_SAVES];
            char lab[96];
            fill3(bb_t(sh, "anl.kpi_median"), metric_label(sh, BB_ANL_M_SAVES), NULL, NULL, lab, sizeof lab);
            if (m->n_present) median(sh, m->median_x2, val, sizeof val);
            else sfmt(val, sizeof val, "\xE2\x80\x94");
            if (!m->n_total) sfmt(sub, sizeof sub, "%s", bb_t(sh, "anl.kpi_no_records"));
            else filln(sh, bb_t(sh, m->n_present ? "anl.kpi_n_of" : "anl.kpi_none_report"), m->n_present, m->n_total, sub, sizeof sub);
            kpi(sh, "anl-kpi-saves", lab, val, sub, m->n_present == 0);
        }
    }
}
static void open_content(bb_shell *sh, const char *id) {
    char path[96];
    bbf_error e;
    sfmt(path, sizeof path, "analytics/content/%.36s", id);
    bb_router_navigate_path(&sh->st->router, path, &e);
}
static void cohort_text(bb_shell *sh, const bb_anl_cohort *c, char *out, size_t cap) {
    char a[48], b[48];
    switch (c->state) {
    case BB_ANL_K_OK:
        ratio(sh, c->ratio_ppm, a, sizeof a);
        num(sh, c->n, b, sizeof b);
        fill3(bb_t(sh, "anl.cohort_ok"), a, b, NULL, out, cap);
        break;
    case BB_ANL_K_SMALL:
        filln(sh, bb_t(sh, "anl.cohort_small"), c->n, BB_ANL_MIN_COHORT, out, cap);
        break;
    case BB_ANL_K_NO_PUBLISHED: sfmt(out, cap, "%s", bb_t(sh, "anl.cohort_no_published")); break;
    case BB_ANL_K_ZERO_MEDIAN: sfmt(out, cap, "%s", bb_t(sh, "anl.cohort_zero_median")); break;
    case BB_ANL_K_NOT_COUNTED: sfmt(out, cap, "%s", bb_t(sh, "anl.cohort_not_counted")); break;
    case BB_ANL_K_OVERFLOW: sfmt(out, cap, "%s", bb_t(sh, "anl.cohort_overflow")); break;
    default: sfmt(out, cap, "%s", bb_t(sh, "anl.cohort_no_value")); break;
    }
}
static void metric_picker(bb_shell *sh, anl_view *v) {
    static const int ms[4] = { BB_ANL_M_VIEWS, BB_ANL_M_REACH, BB_ANL_M_SAVES, BB_ANL_M_SHARES };
    const char *items[4];
    int i, sel = 0, before;
    for (i = 0; i < 4; i++) { items[i] = metric_label(sh, ms[i]); if (ms[i] == v->metric) sel = i; }
    before = sel;
    cui_segmented(sh->ui, "anl-metric-seg", items, 4, &sel, .size = CUI_SIZE_SM);
    if (sel != before) { v->metric = ms[sel]; v->nfind = bb_anl_findings(v->ents, v->nent, &v->sum, v->metric, v->finds, ANL_FIND_MAX); }
}
static void comparison_panel(bb_shell *sh, anl_view *v) {
    cui_ctx *ui = sh->ui;
    int i;
    char line[300];
    bb_panel_begin_id(sh, "anl-compare", bb_t(sh, "anl.compare"), "chart-column");
    cui_row(ui, .gap = 8, .wrap = true, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
        metric_picker(sh, v);
        cui_spacer(ui);
        filln(sh, bb_t(sh, "anl.compare_rule"), BB_ANL_AGE_TOL_DAYS, BB_ANL_MIN_COHORT, line, sizeof line);
        cui_text(ui, line, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
    }
    if (!v->nent) {
        cui_text(ui, bb_t(sh, v->nrec ? "anl.compare_empty_range" : empty_key()), .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        if (cui_button(ui, bb_t(sh, "anl.to_board"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_LAYOUT_DASHBOARD)) {
            bbf_error e;
            bb_router_navigate_id(&sh->st->router, "PLAN-01", NULL, 0, &e);
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "anl.to_board"), "", 0u);
    }
    for (i = 0; i < v->nent; i++) {
        const bb_anl_entry *x = &v->ents[i];
        bb_anl_cohort c;
        char rid[32], meta[300], val[64], coh[200], d[64], age[64], nm[900];
        bb_anl_compare(v->ents, v->nent, i, v->metric, &c);
        sfmt(rid, sizeof rid, "anl-row-%d", i);
        day(sh, x->rec->d_obs, d, sizeof d);
        if (x->age_days >= 0) filln(sh, bb_t(sh, "anl.age_days"), x->age_days, 0, age, sizeof age);
        else sfmt(age, sizeof age, "%s", bb_t(sh, "anl.age_unknown"));
        sfmt(meta, sizeof meta, "%s \xC2\xB7 %s \xC2\xB7 %s", fmt_label(sh, x->format), age, d);
        if (x->rec->f.has[v->metric]) num(sh, x->rec->f.val[v->metric], val, sizeof val);
        else sfmt(val, sizeof val, "\xE2\x80\x94");
        cohort_text(sh, &c, coh, sizeof coh);
        if (cui_card_begin(ui, &(cui_card_opts){ .id = rid, .width = CUI_FILL, .pad = 10, .gap = 2, .hoverable = true }))
            open_content(sh, x->content_id);
        cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            cui_column(ui, .width = CUI_FILL, .gap = 2) {
                char tiso[300];   /* ANL-F01: the title is isolated (FSI..PDI) and laid out at the row's own start */
                bb_fmt_user_name(x->title, tiso, sizeof tiso);
                cui_text(ui, tiso, .font = sh->f_medium, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT));
                cui_text(ui, meta, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
            }
            cui_column(ui, .gap = 2, .align = CUI_ALIGN_END) {
                cui_text(ui, val, .font = sh->f_semibold, .size = 15, .color = bb_c(sh, x->rec->f.has[v->metric] ? BB_ROLE_TEXT : BB_ROLE_TEXT_MUTED));
                cui_text(ui, coh, .size = 12, .color = bb_c(sh, c.state == BB_ANL_K_OK ? BB_ROLE_TEXT_SECONDARY : BB_ROLE_TEXT_MUTED));
            }
        }
        cui_card_end(ui);
        sfmt(nm, sizeof nm, "%s \xC2\xB7 %s \xC2\xB7 %s %s \xC2\xB7 %s", x->title, meta, metric_label(sh, v->metric), val, coh);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, x->content_id, 0u);
    }
    bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "anl.observational"));
    bb_panel_end(sh);
}
static void quality_line(bb_shell *sh, const char *id, const char *icon, int role, const char *text) {
    cui_box(sh->ui, .id = id, .width = CUI_FILL) { bb_status_line(sh, icon, role, text); }
    bb_a11y(sh, cui_make_id(sh->ui, id), CUI_A11Y_TEXT, text, "", 0u);
}
static void quality_panel(bb_shell *sh, anl_view *v) {
    char line[300];
    const bb_anl_summary *s = &v->sum;
    bb_panel_begin_id(sh, "anl-quality", bb_t(sh, "anl.quality"), "shield");
    filln(sh, bb_t(sh, "anl.q.records"), s->records_in_range, s->records_total, line, sizeof line);
    quality_line(sh, "anl-q-records", "info", BB_ROLE_INFO, line);
    if (s->partial_overlap) {
        filln(sh, bb_t(sh, "anl.q.partial"), s->partial_overlap, 0, line, sizeof line);
        quality_line(sh, "anl-q-partial", "triangle-alert", BB_ROLE_WARNING, line);
    }
    if (s->contents_without) {
        filln(sh, bb_t(sh, "anl.q.without"), s->contents_without, 0, line, sizeof line);
        quality_line(sh, "anl-q-without", "triangle-alert", BB_ROLE_WARNING, line);
    }
    if (s->counted && s->m[BB_ANL_M_REACH].n_present < s->counted) {
        filln(sh, bb_t(sh, "anl.q.no_reach"), s->counted - s->m[BB_ANL_M_REACH].n_present, s->counted, line, sizeof line);
        quality_line(sh, "anl-q-reach", "triangle-alert", BB_ROLE_WARNING, line);
    }
    if (s->dup_entries) {   /* I02 F04 */
        filln(sh, bb_t(sh, "anl.q.duplicates"), s->dup_entries, s->dup_groups, line, sizeof line);
        quality_line(sh, "anl-q-dup", "triangle-alert", BB_ROLE_WARNING, line);
    }
    if (s->excluded) {   /* I02 F05 */
        filln(sh, bb_t(sh, "anl.q.excluded"), s->excluded, 0, line, sizeof line);
        quality_line(sh, "anl-q-excluded", "triangle-alert", BB_ROLE_WARNING, line);
    }
    if (s->engagement_zero_reach) {   /* I02 F03 */
        filln(sh, bb_t(sh, "anl.q.zero_reach"), s->engagement_zero_reach, 0, line, sizeof line);
        quality_line(sh, "anl-q-zero-reach", "info", BB_ROLE_INFO, line);
    }
    if (s->identity_drift) {
        filln(sh, bb_t(sh, "anl.q.drift"), s->identity_drift, 0, line, sizeof line);
        quality_line(sh, "anl-q-drift", "info", BB_ROLE_INFO, line);
    }
    quality_line(sh, "anl-q-retention", "lock", BB_ROLE_TEXT_MUTED, bb_t(sh, "anl.q.retention"));
    quality_line(sh, "anl-q-missing", "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "anl.q.missing_rule"));
    bb_panel_end(sh);
}
static void finding_text(bb_shell *sh, anl_view *v, const bb_anl_finding *f, char *title, size_t tcap, char *body, size_t bcap) {
    char k[64], a[64], b[64];
    const bb_anl_entry *x = f->entry >= 0 ? &v->ents[f->entry] : NULL;
    sfmt(k, sizeof k, "anl.f.%s", bb_anl_finding_name(f->kind));
    sfmt(title, tcap, "%s", x ? x->title : bb_t(sh, "anl.f.scope"));
    switch (f->kind) {
    case BB_ANL_F_ABOVE: case BB_ANL_F_BELOW:
        ratio(sh, f->cohort.ratio_ppm, a, sizeof a);
        num(sh, f->cohort.n, b, sizeof b);
        fill3(bb_t(sh, k), metric_label(sh, f->metric), a, b, body, bcap);
        break;
    case BB_ANL_F_SMALL_COHORT:
        num(sh, f->cohort.n, a, sizeof a);
        num(sh, BB_ANL_MIN_COHORT, b, sizeof b);
        fill3(bb_t(sh, k), a, b, NULL, body, bcap);
        break;
    case BB_ANL_F_RATE_UNAVAILABLE: {
        char why[200];
        if (f->rate.state == BB_ANL_R_ZERO_DEN) fill3(bb_t(sh, "anl.reason_zero"), metric_label(sh, f->rate.den_metric), NULL, NULL, why, sizeof why);
        else if (f->rate.state == BB_ANL_R_OVERFLOW) sfmt(why, sizeof why, "%s", bb_t(sh, "anl.reason_overflow"));
        else fill3(bb_t(sh, "anl.reason_missing"), metric_label(sh, f->rate.missing >= 0 ? f->rate.missing : f->rate.den_metric), NULL, NULL, why, sizeof why);
        fill3(bb_t(sh, k), why, NULL, NULL, body, bcap);
        break;
    }
    case BB_ANL_F_IDENTITY_DRIFT: case BB_ANL_F_NO_RECORD:
        filln(sh, bb_t(sh, k), f->n1, f->n2, body, bcap);
        break;
    case BB_ANL_F_DUPLICATE_REMOTE: {   /* I02 F04 */
        char rid[BB_ANL_REMOTE_MAX * 4 + 16];
        bb_fmt_path(x ? x->rec->f.remote_id : "", rid, sizeof rid);
        num(sh, f->n1, a, sizeof a);
        fill3(bb_t(sh, k), rid, a, NULL, body, bcap);
        break;
    }
    case BB_ANL_F_EXCLUDED: {   /* I02 F05 */
        char xk[64];
        sfmt(xk, sizeof xk, "anl.x.%s", bb_anl_exclusion_name(f->rec ? f->rec->excluded : 0));
        fill3(bb_t(sh, k), bb_t(sh, xk), f->rec ? f->rec->f.observed_on : "", NULL, body, bcap);
        break;
    }
    default: sfmt(body, bcap, "%s", bb_t(sh, k)); break;
    }
}
static void findings_list(bb_shell *sh, anl_view *v, int max, const char *prefix) {
    cui_ctx *ui = sh->ui;
    int i;
    if (!v->nfind) { cui_text(ui, bb_t(sh, "anl.findings_none"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL); return; }
    for (i = 0; i < v->nfind && i < max; i++) {
        const bb_anl_finding *f = &v->finds[i];
        char t[300], b[400], id[40], nm[720];
        int role = f->kind == BB_ANL_F_ABOVE ? BB_ROLE_SUCCESS : f->kind == BB_ANL_F_BELOW ? BB_ROLE_WARNING : BB_ROLE_INFO;
        finding_text(sh, v, f, t, sizeof t, b, sizeof b);
        sfmt(id, sizeof id, "%s-%d", prefix, i);
        cui_column(ui, .width = CUI_FILL, .gap = 2, .id = id) {
            bb_status_line(sh, f->kind == BB_ANL_F_ABOVE ? "trending-up" : f->kind == BB_ANL_F_BELOW ? "trending-down" : "info", role, t);
            cui_text(ui, b, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        }
        sfmt(nm, sizeof nm, "%s \xC2\xB7 %s", t, b);
        bb_a11y(sh, cui_make_id(ui, id), CUI_A11Y_TEXT, nm, bb_anl_finding_name(f->kind), 0u);
    }
    if (v->nfind > max) {
        char line[120];
        filln(sh, bb_t(sh, "anl.findings_more"), v->nfind - max, 0, line, sizeof line);
        cui_text(ui, line, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
    }
}

void bb_view_analytics(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bb_content_service *s = bb_content_svc();
    anl_view *v = AV();
    float pw;
    int narrow;
    if (!ensure(sh, s)) return;
    pw = page_width(sh);
    narrow = (float)sh->width < 1300.0f;
    cui_column(ui, .width = CUI_FILL, .max_width = pw, .gap = 12, .id = "anl-page") {
        range_bar(sh, v);
        kpis(sh, v);
        cui_box(ui, .dir = narrow ? CUI_COLUMN : CUI_ROW, .width = CUI_FILL, .gap = 12, .align = CUI_ALIGN_START, .id = "anl-body") {
            cui_column(ui, .width = narrow ? CUI_FILL : CUI_PX(pw - 352.0f), .gap = 12) {
                comparison_panel(sh, v);
            }
            cui_column(ui, .width = narrow ? CUI_FILL : CUI_PX(340), .gap = 12) {
                quality_panel(sh, v);
                bb_panel_begin_id(sh, "anl-findings-preview", bb_t(sh, "anl.findings"), "list-checks");
                findings_list(sh, v, 4, "anl-fp");
                if (cui_button(ui, bb_t(sh, "anl.open_review"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_LIST_CHECKS)) {
                    bbf_error e;
                    bb_router_navigate_id(&sh->st->router, "ANL-03", NULL, 0, &e);
                }
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "anl.open_review"), "", 0u);
                bb_panel_end(sh);
                provider_panel(sh, "anl-provider");
            }
        }
    }
}

/* ============================================================== ANL-02 Content insights */
static const bb_anl_record *rec_at(anl_view *v, int i) { return i >= 0 && i < v->nrec ? &v->recs[i] : NULL; }
static void text_from_fields(anl_text *t, const bb_anl_fields *f) {
    int i;
    memset(t, 0, sizeof *t);
    bbf_strlcpy(t->start, f->period_start, sizeof t->start);
    bbf_strlcpy(t->end, f->period_end, sizeof t->end);
    bbf_strlcpy(t->obs, f->observed_on, sizeof t->obs);
    bbf_strlcpy(t->pub, f->published_on, sizeof t->pub);
    bbf_strlcpy(t->remote, f->remote_id, sizeof t->remote);
    bbf_strlcpy(t->ref, f->reference, sizeof t->ref);
    t->verified = f->verified != 0;
    for (i = 0; i < BB_ANL_M_COUNT; i++) if (f->has[i]) sfmt(t->m[i], sizeof t->m[i], "%lld", f->val[i]);
}
/* typed text -> fields; returns -1 and *bad = metric index when a count is not a number */
static int fields_from_text(const anl_text *t, bb_anl_fields *f, int *bad) {
    int i;
    memset(f, 0, sizeof *f);
    *bad = -1;
    bbf_strlcpy(f->period_start, t->start, sizeof f->period_start);
    bbf_strlcpy(f->period_end, t->end, sizeof f->period_end);
    bbf_strlcpy(f->observed_on, t->obs, sizeof f->observed_on);
    bbf_strlcpy(f->published_on, t->pub, sizeof f->published_on);
    bbf_strlcpy(f->remote_id, t->remote, sizeof f->remote_id);
    bbf_strlcpy(f->reference, t->ref, sizeof f->reference);
    f->verified = t->verified ? 1 : 0;
    for (i = 0; i < BB_ANL_M_COUNT; i++) {
        long long x = 0;
        int r = bb_anl_parse_count(t->m[i], &x);
        if (r < 0) { if (*bad < 0) *bad = i; continue; }
        if (r == 1) { f->has[i] = 1; f->val[i] = x; }
    }
    return *bad >= 0 ? -1 : 0;
}
static int text_equal(const anl_text *a, const anl_text *b) {
    int i;
    if (strcmp(a->start, b->start) || strcmp(a->end, b->end) || strcmp(a->obs, b->obs) || strcmp(a->pub, b->pub) ||
        strcmp(a->remote, b->remote) || strcmp(a->ref, b->ref) || a->verified != b->verified)
        return 0;
    for (i = 0; i < BB_ANL_M_COUNT; i++) if (strcmp(a->m[i], b->m[i])) return 0;
    return 1;
}
static int dirty(anl_view *v) { return v->mode != ED_NONE && !text_equal(&v->ed, &v->base); }
static int find_rec(anl_view *v, const char *id) {
    int i;
    for (i = 0; i < v->nrec; i++) if (!strcmp(v->recs[i].id, id)) return i;
    return -1;
}
static void load_history(const bb_content_service *s, anl_view *v) {
    const bb_anl_record *r = rec_at(v, v->sel);
    bbf_error e;
    char *j;
    v->nhist = v->hist_total = 0;
    if (!r) return;
    memset(&e, 0, sizeof e);
    if (!(j = bb_content_history_json(s, "document", r->id, &e))) return;
    {
        int n = bb_hist_rows_total(j, v->hist, ANL_HIST_MAX, &v->hist_total);
        v->nhist = n < 0 ? 0 : n;
    }
    bbf_free(j);
}
static void start_revise(const bb_content_service *s, anl_view *v, int idx) {
    const bb_anl_record *r = rec_at(v, idx);
    bbf_error e;
    if (!r) return;
    v->sel = idx;
    v->mode = ED_REVISE;
    text_from_fields(&v->ed, &r->f);
    v->base = v->ed;
    v->as_last = v->ed;
    bbf_strlcpy(v->edit_id, r->id, sizeof v->edit_id);
    bbf_strlcpy(v->edit_sha, r->sha256, sizeof v->edit_sha);
    v->edit_rev = r->rev;
    v->stale = 0;
    v->as_pending = 0;
    bb_anl_autosave_free(&v->as);
    memset(&e, 0, sizeof e);
    bb_anl_autosave_find(s, r->id, &v->as, &e);
    v->as_offer = v->as.present && v->as.data_json != NULL;   /* offered, never applied silently */
    load_history(s, v);
}
static void start_new(anl_view *v) {
    char d[11];
    v->sel = -1;
    v->mode = ED_NEW;
    memset(&v->ed, 0, sizeof v->ed);
    bb_anl_date_format(bb_anl_today(), d);
    bbf_strlcpy(v->ed.obs, d, sizeof v->ed.obs);
    v->base = v->ed;
    v->edit_id[0] = v->edit_sha[0] = 0;
    v->edit_rev = 0;
    v->stale = 0;
    v->as_offer = 0;
    v->nhist = v->hist_total = 0;
    bb_anl_autosave_free(&v->as);
}
/* content item + records of the scope; keep_edit keeps the editor bound to its own base */
static void c_load(bb_shell *sh, const bb_content_service *s, const char *id, int keep_edit) {
    anl_view *v = AV();
    bbf_error e;
    char *j;
    int same = v->c_loaded && !strcmp(v->cid, id);
    char keep_id[37];
    bbf_strlcpy(keep_id, v->edit_id, sizeof keep_id);
    load(sh, s);
    v->c_loaded = 1;
    memset(&v->item, 0, sizeof v->item);
    bbf_strlcpy(v->cid, id, sizeof v->cid);
    memset(&e, 0, sizeof e);
    if (!(j = bb_content_get_json(s, id, &e))) { v->c_rc = e.code ? e.code : BBF_E_IO; return; }
    v->c_rc = bb_cnt_parse(j, &v->item) == 0 ? BBF_OK : BBF_E_FORMAT;
    bbf_free(j);
    if (!same) { keep_edit = 0; v->mode = ED_NONE; v->sel = -1; v->msg[0] = 0; }
    if (keep_edit && v->mode == ED_REVISE) {
        int i = find_rec(v, keep_id);
        v->sel = i;
        if (dirty(v)) {   /* a kept edit stays bound to its own base; a moved head is stated */
            const bb_anl_record *r = rec_at(v, i);
            v->stale = !r || r->rev != v->edit_rev || strcmp(r->sha256, v->edit_sha);
        } else if (i >= 0) start_revise(s, v, i);
        else v->mode = ED_NONE;
        load_history(s, v);
    } else if (!keep_edit || v->mode == ED_NONE) {
        /* default selection: the newest record of this content */
        int i, best = -1;
        if (v->mode != ED_NEW || !keep_edit) {
            for (i = 0; i < v->nrec; i++) if (!strcmp(v->recs[i].content_id, id)) best = i;   /* sorted: last = newest */
            if (best >= 0) start_revise(s, v, best);
            else v->mode = ED_NONE, v->sel = -1;
        }
    }
}
static const char *lock_reason(anl_view *v, const bb_content_service *s) {
    const char *b = bb_anl_write_block(s);
    const bb_anl_record *r;
    if (b) return b;
    if (v->item.deleted) return "anl.ro.deleted";
    r = rec_at(v, v->sel);
    if (v->mode == ED_REVISE && r && r->unfit) return "anl.ro.unfit";
    return NULL;
}

static int save(bb_shell *sh, const bb_content_service *s) {
    anl_view *v = AV();
    bbf_error e;
    bb_anl_fields f;
    char *data, nid[37], nsha[65], now[40];
    long long nrev;
    int bad, why = BB_ANL_V_OK, rc;
    const char *lk = lock_reason(v, s);
    const bb_anl_record *r = rec_at(v, v->sel);
    memset(&e, 0, sizeof e);
    v->msg[0] = 0;
    if (v->mode == ED_NONE) return BBF_E_STATE;
    if (lk) {
        v->save_rc = BBF_E_FORBIDDEN;
        v->refusals++;
        sfmt(v->msg, sizeof v->msg, "%s", bb_t(sh, lk));
        return v->save_rc;
    }
    if (fields_from_text(&v->ed, &f, &bad) < 0) {
        v->save_rc = BBF_E_ARG;
        v->refusals++;
        fill3(bb_t(sh, "anl.v.count"), metric_label(sh, bad), NULL, NULL, v->msg, sizeof v->msg);
        return v->save_rc;
    }
    {
        long long t = bbf_unix_ms() / 1000;
        int hh, mi, ss;
        long long days = t / 86400, rem = t % 86400;
        char ds[11];
        bb_anl_date_format(days, ds);
        hh = (int)(rem / 3600); mi = (int)(rem % 3600 / 60); ss = (int)(rem % 60);
        sfmt(now, sizeof now, "%sT%02d:%02d:%02dZ", ds, hh, mi, ss);
    }
    data = bb_anl_record_build(v->mode == ED_REVISE && r ? r->data_json : NULL, v->cid, v->item.rev, v->item.sha256, &f,
                               bb_anl_today(), now, &why, &e);
    if (!data) {
        char k[32];
        sfmt(k, sizeof k, "anl.v.%d", why);
        v->save_rc = e.code ? e.code : BBF_E_ARG;
        v->refusals++;
        sfmt(v->msg, sizeof v->msg, "%s", bb_t(sh, k));
        return v->save_rc;
    }
    memset(&e, 0, sizeof e);
    rc = bb_anl_record_save(s, v->edit_id, v->mode == ED_REVISE ? v->edit_rev : 0, v->edit_sha, data, nid, &nrev, nsha, &e);
    bbf_free(data);
    v->save_rc = rc;
    if (rc == BBF_OK) {
        bbf_error e2;
        int i;
        memset(&e2, 0, sizeof e2);
        if (v->mode == ED_REVISE) bb_anl_autosave_discard(s, nid, &e2);   /* the saved revision supersedes the autosave */
        v->saves++;
        load(sh, s);
        i = find_rec(v, nid);
        if (i >= 0) start_revise(s, v, i);
        filln(sh, bb_t(sh, "anl.saved"), nrev, 0, v->msg, sizeof v->msg);
        v->save_rc = BBF_OK;
    } else {
        if (rc == BBF_E_CONFLICT) { v->stale = 1; v->conflicts++; }
        v->refusals++;
        say(sh, "anl.save_refused", &e, v->msg, sizeof v->msg);
    }
    return rc;
}
static void autosave_tick(bb_shell *sh, const bb_content_service *s) {
    anl_view *v = AV();
    bbf_error e;
    bb_anl_fields f;
    char *data;
    int why, bad;
    const bb_anl_record *r = rec_at(v, v->sel);
    if (v->mode != ED_REVISE || !r || v->stale || v->as_offer || lock_reason(v, s)) return;
    if (text_equal(&v->ed, &v->as_last)) { v->as_pending = 0; return; }
    if (!v->as_pending) { v->as_pending = 1; v->changed_at = sh->clock; }
    if (sh->clock - v->changed_at < ANL_AUTOSAVE_S) { if (sh->pending_wake <= 0.0f || sh->pending_wake > 0.5f) sh->pending_wake = 0.5f; return; }
    v->as_last = v->ed;
    v->as_pending = 0;
    if (fields_from_text(&v->ed, &f, &bad) < 0) return;   /* invalid input is not autosaved; the field says why */
    memset(&e, 0, sizeof e);
    data = bb_anl_record_build(r->data_json, v->cid, v->item.rev, v->item.sha256, &f, -1, NULL, &why, &e);
    if (!data) return;
    memset(&e, 0, sizeof e);
    if (bb_anl_autosave(s, v->edit_id, v->edit_rev, v->edit_sha, data, &e) == BBF_OK) v->autosaves++;
    else bbf_log(BBF_LOG_WARN, "ui", "analytics: autosave: %s %s", bbf_status_name(e.code), e.message);
    bbf_free(data);
}
static void restore_autosave(anl_view *v) {
    bb_anl_record tmp;
    if (!v->as.present || !v->as.data_json || v->as.stale) return;
    memset(&tmp, 0, sizeof tmp);
    if (bb_anl_record_parse_data(v->as.data_json, &tmp) < 0) return;
    text_from_fields(&v->ed, &tmp.f);
    v->as_last = v->ed;
    v->as_offer = 0;
    v->recovered++;
}
static void discard_autosave(bb_shell *sh, const bb_content_service *s) {
    anl_view *v = AV();
    bbf_error e;
    memset(&e, 0, sizeof e);
    if (bb_anl_autosave_discard(s, v->edit_id, &e) != BBF_OK) say(sh, "anl.autosave_discard_failed", &e, v->msg, sizeof v->msg);
    v->as_offer = 0;
    bb_anl_autosave_free(&v->as);
    v->as.present = 0;
}

static void records_panel(bb_shell *sh, const bb_content_service *s, anl_view *v, bool ro) {
    cui_ctx *ui = sh->ui;
    int i, n = 0;
    bb_panel_begin_id(sh, "anl-records", bb_t(sh, "anl.records"), "history");
    for (i = v->nrec - 1; i >= 0; i--) {   /* newest first */
        const bb_anl_record *r = &v->recs[i];
        char rid[32], a[64], b[64], c[64], line[300], meta[300], nm[700];
        if (strcmp(r->content_id, v->cid)) continue;
        n++;
        sfmt(rid, sizeof rid, "anl-rec-%d", i);
        day(sh, r->d_obs, a, sizeof a);
        fill3(bb_t(sh, "anl.rec_observed"), a, NULL, NULL, line, sizeof line);
        day(sh, r->d_start, b, sizeof b);
        day(sh, r->d_end, c, sizeof c);
        fill3(bb_t(sh, "anl.rec_period"), b, c, NULL, meta, sizeof meta);
        if (cui_card_begin(ui, &(cui_card_opts){ .id = rid, .width = CUI_FILL, .pad = 10, .gap = 2, .hoverable = true }) && i != v->sel) {
            if (dirty(v)) sfmt(v->msg, sizeof v->msg, "%s", bb_t(sh, "anl.unsaved_switch"));
            else start_revise(s, v, i);
        }
        cui_row(ui, .gap = 6, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            cui_text(ui, line, .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
            cui_spacer(ui);
            if (r->rev > 1) {
                char rv[64];
                filln(sh, bb_t(sh, "anl.rec_revised"), r->rev, 0, rv, sizeof rv);
                cui_badge(ui, rv, .tone = CUI_TONE_WARNING, .size = CUI_SIZE_SM);
            }
            if (r->unfit) cui_badge(ui, bb_t(sh, "anl.rec_unfit"), .tone = CUI_TONE_DANGER, .size = CUI_SIZE_SM);
            if (i == v->sel) cui_badge(ui, bb_t(sh, "anl.rec_selected"), .tone = CUI_TONE_INFO, .size = CUI_SIZE_SM);
        }
        cui_text(ui, meta, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
        cui_card_end(ui);
        sfmt(nm, sizeof nm, "%s \xC2\xB7 %s", line, meta);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, r->id, i == v->sel ? CUI_A11Y_SELECTED : 0u);
    }
    if (!n) cui_text(ui, bb_t(sh, "anl.records_none"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
    if (cui_button(ui, bb_t(sh, "anl.new_record"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_PLUS,
                   .disabled = ro, .tooltip = ro ? bb_t(sh, lock_reason(v, s)) : NULL) && !ro) {
        if (dirty(v)) sfmt(v->msg, sizeof v->msg, "%s", bb_t(sh, "anl.unsaved_switch"));
        else start_new(v);
    }
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "anl.new_record"), ro ? bb_t(sh, lock_reason(v, s)) : "", ro ? CUI_A11Y_DISABLED : 0u);
    bb_panel_end(sh);
}

static void editor_panel(bb_shell *sh, const bb_content_service *s, anl_view *v, bool ro) {
    cui_ctx *ui = sh->ui;
    int i, bad = -1, why;
    bb_anl_fields f;
    const char *err_m[BB_ANL_M_COUNT];
    char hint[200];
    bb_panel_begin_id(sh, "anl-editor", bb_t(sh, v->mode == ED_NEW ? "anl.editor_new" : "anl.editor_revise"), "notebook-pen");
    if (v->mode == ED_NONE) {
        cui_text(ui, bb_t(sh, ro ? "anl.editor_none_ro" : "anl.editor_none"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        bb_panel_end(sh);
        return;
    }
    for (i = 0; i < BB_ANL_M_COUNT; i++) err_m[i] = bb_anl_parse_count(v->ed.m[i], NULL) < 0 ? bb_t(sh, "anl.v.count_short") : NULL;
    fields_from_text(&v->ed, &f, &bad);
    why = bad >= 0 ? BB_ANL_V_METRIC : bb_anl_fields_check(&f, bb_anl_today(), NULL);
    cui_text(ui, bb_t(sh, "anl.period_title"), .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
    cui_row(ui, .gap = 8, .wrap = true, .width = CUI_FILL) {
        cui_input(ui, "anl-start", v->ed.start, sizeof v->ed.start, .label = bb_t(sh, "anl.period_start"), .placeholder = "YYYY-MM-DD",
                  .width = CUI_PX(150), .read_only = ro);
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "anl.period_start"), v->ed.start, ro ? CUI_A11Y_READONLY : 0u);
        cui_input(ui, "anl-end", v->ed.end, sizeof v->ed.end, .label = bb_t(sh, "anl.period_end"), .placeholder = "YYYY-MM-DD",
                  .width = CUI_PX(150), .read_only = ro);
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "anl.period_end"), v->ed.end, ro ? CUI_A11Y_READONLY : 0u);
        cui_input(ui, "anl-obs", v->ed.obs, sizeof v->ed.obs, .label = bb_t(sh, "anl.observed_on"), .placeholder = "YYYY-MM-DD",
                  .width = CUI_PX(150), .read_only = ro);
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "anl.observed_on"), v->ed.obs, ro ? CUI_A11Y_READONLY : 0u);
    }
    cui_text(ui, bb_t(sh, "anl.period_hint"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
    cui_text(ui, bb_t(sh, "anl.publication_title"), .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
    cui_row(ui, .gap = 8, .wrap = true, .width = CUI_FILL) {
        cui_input(ui, "anl-pub", v->ed.pub, sizeof v->ed.pub, .label = bb_t(sh, "anl.published_on"), .placeholder = "YYYY-MM-DD",
                  .width = CUI_PX(150), .read_only = ro);
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "anl.published_on"), v->ed.pub, ro ? CUI_A11Y_READONLY : 0u);
        cui_input(ui, "anl-remote", v->ed.remote, sizeof v->ed.remote, .label = bb_t(sh, "anl.remote_id"), .placeholder = bb_t(sh, "anl.optional"),
                  .width = CUI_PX(240), .read_only = ro);
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "anl.remote_id"), v->ed.remote, ro ? CUI_A11Y_READONLY : 0u);
    }
    cui_text(ui, bb_t(sh, "anl.publication_hint"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
    cui_text(ui, bb_t(sh, "anl.metrics_title"), .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
    cui_row(ui, .gap = 8, .wrap = true, .width = CUI_FILL, .id = "anl-metrics") {
        for (i = 0; i < BB_ANL_M_COUNT; i++) {
            char id[32];
            sfmt(id, sizeof id, "anl-m-%s", bb_anl_metric_name(i));
            cui_input(ui, id, v->ed.m[i], sizeof v->ed.m[i], .label = metric_label(sh, i), .placeholder = bb_t(sh, "anl.not_provided"),
                      .width = CUI_PX(150), .read_only = ro, .error = err_m[i]);
            bb_a11y(sh, 0, CUI_A11Y_EDIT, metric_label(sh, i), v->ed.m[i][0] ? v->ed.m[i] : bb_t(sh, "anl.not_provided"), ro ? CUI_A11Y_READONLY : 0u);
        }
    }
    cui_text(ui, bb_t(sh, "anl.metrics_hint"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
    cui_textarea(ui, "anl-ref", v->ed.ref, sizeof v->ed.ref, .label = bb_t(sh, "anl.reference"), .placeholder = bb_t(sh, "anl.reference_ph"),
                 .width = CUI_FILL, .height = 60, .read_only = ro);
    bb_a11y(sh, 0, CUI_A11Y_TEXTAREA, bb_t(sh, "anl.reference"), v->ed.ref, ro ? CUI_A11Y_READONLY : 0u);
    if (ro) cui_text(ui, bb_t(sh, v->ed.verified ? "anl.verified_yes" : "anl.verified_no"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
    else cui_checkbox(ui, bb_t(sh, "anl.verified"), &v->ed.verified, .description = bb_t(sh, "anl.verified_desc"));
    bb_a11y(sh, 0, CUI_A11Y_CHECKBOX, bb_t(sh, "anl.verified"), "", (v->ed.verified ? CUI_A11Y_CHECKED : 0u) | (ro ? CUI_A11Y_DISABLED : 0u));
    if (why != BB_ANL_V_OK && dirty(v)) {
        char k[32];
        sfmt(k, sizeof k, "anl.v.%d", why);
        if (why == BB_ANL_V_METRIC && bad >= 0) fill3(bb_t(sh, "anl.v.count"), metric_label(sh, bad), NULL, NULL, hint, sizeof hint);
        else sfmt(hint, sizeof hint, "%s", bb_t(sh, k));
        cui_box(ui, .id = "anl-why", .width = CUI_FILL) { bb_status_line(sh, "triangle-alert", BB_ROLE_WARNING, hint); }
        bb_a11y(sh, cui_make_id(ui, "anl-why"), CUI_A11Y_STATUS, bb_t(sh, "anl.check"), hint, 0u);
    }
    cui_row(ui, .gap = 8, .wrap = true, .align = CUI_ALIGN_CENTER) {
        const char *lk = lock_reason(v, s);
        if (cui_button(ui, bb_t(sh, v->mode == ED_NEW ? "anl.save_new" : "anl.save_revision"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM,
                       .icon = CUI_ICON_SAVE, .shortcut = "Ctrl S", .disabled = ro || !dirty(v), .tooltip = lk ? bb_t(sh, lk) : NULL))
            save(sh, s);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, v->mode == ED_NEW ? "anl.save_new" : "anl.save_revision"), lk ? bb_t(sh, lk) : "",
                (ro || !dirty(v)) ? CUI_A11Y_DISABLED : 0u);
        if (!ro && dirty(v) && cui_shortcut(ui, CUI_MOD_PRIMARY, CUI_KEY_S)) save(sh, s);
        if (dirty(v)) {
            if (cui_button(ui, bb_t(sh, "anl.discard_edit"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) {
                v->ed = v->base;
                v->stale = 0;
                v->msg[0] = 0;
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "anl.discard_edit"), "", 0u);
        }
        if (dirty(v)) cui_badge(ui, bb_t(sh, "anl.unsaved"), .tone = CUI_TONE_WARNING, .size = CUI_SIZE_SM);
    }
    bb_panel_end(sh);
}

static void calc_panel(bb_shell *sh, anl_view *v) {
    cui_ctx *ui = sh->ui;
    bb_anl_fields f;
    int c, bad;
    bb_panel_begin_id(sh, "anl-calcs", bb_t(sh, "anl.calcs"), "percent");
    if (v->mode == ED_NONE) {
        cui_text(ui, bb_t(sh, "anl.calcs_none"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        bb_panel_end(sh);
        return;
    }
    fields_from_text(&v->ed, &f, &bad);   /* what the editor holds now (an invalid count counts as not provided) */
    for (c = 0; c < BB_ANL_C_COUNT; c++) {
        bb_anl_ratio r;
        char k[48], val[64], why[200], id[40], nm[400];
        bb_anl_calc(&f, c, &r);
        sfmt(k, sizeof k, "anl.calc.%s", bb_anl_calc_name(c));
        calc_text(sh, &r, c == BB_ANL_C_VIEWS_PER_REACH, val, sizeof val, why, sizeof why);
        sfmt(id, sizeof id, "anl-calc-%s", bb_anl_calc_name(c));
        cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .id = id) {
            cui_column(ui, .width = CUI_FILL, .gap = 1) {
                cui_text(ui, bb_t(sh, k), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
                cui_text(ui, why, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
            }
            cui_text(ui, val, .font = sh->f_semibold, .size = 15, .color = bb_c(sh, r.state == BB_ANL_R_OK ? BB_ROLE_TEXT : BB_ROLE_TEXT_MUTED));
        }
        sfmt(nm, sizeof nm, "%s \xC2\xB7 %s", val, why);
        bb_a11y(sh, cui_make_id(ui, id), CUI_A11Y_TEXT, bb_t(sh, k), nm, 0u);
    }
    bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "anl.calc_rule"));
    bb_panel_end(sh);
}

static void history_panel(bb_shell *sh, anl_view *v) {
    cui_ctx *ui = sh->ui;
    int i;
    const bb_anl_record *r = rec_at(v, v->sel);
    if (!r) return;
    bb_panel_begin_id(sh, "anl-history", bb_t(sh, "anl.history"), "history");
    {
        char line[300], src[160], a[64];
        sfmt(src, sizeof src, "%s", !strcmp(r->source, BB_ANL_SOURCE_MANUAL) ? bb_t(sh, "anl.source_manual") : r->source);
        bb_fmt_when(sh->st->locale, sh->st->digits, r->entered_at, a, sizeof a);
        fill3(bb_t(sh, "anl.provenance_line"), src, r->entered_at[0] ? a : "\xE2\x80\x94", bb_t(sh, r->f.verified ? "anl.verified_yes" : "anl.verified_no"),
              line, sizeof line);
        cui_box(ui, .id = "anl-provenance", .width = CUI_FILL) { bb_status_line(sh, "badge-check", BB_ROLE_INFO, line); }
        bb_a11y(sh, cui_make_id(ui, "anl-provenance"), CUI_A11Y_TEXT, bb_t(sh, "anl.provenance"), line, 0u);
        if (r->f.reference[0]) cui_text(ui, r->f.reference, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .direction = CUI_DIRECTION_AUTO, .width = CUI_FILL);
    }
    for (i = v->nhist - 1; i >= 0; i--) {
        char line[200], w[64];
        bb_fmt_when(sh->st->locale, sh->st->digits, v->hist[i].created_at, w, sizeof w);
        filln(sh, bb_t(sh, v->hist[i].on_head ? "anl.hist_head" : "anl.hist_rev"), v->hist[i].rev, 0, line, sizeof line);
        cui_row(ui, .gap = 8, .width = CUI_FILL) {
            cui_text(ui, line, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT));
            cui_spacer(ui);
            cui_text(ui, w, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
        }
    }
    cui_text(ui, bb_t(sh, "anl.history_rule"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
    bb_panel_end(sh);
}

static void banners(bb_shell *sh, const bb_content_service *s, anl_view *v) {
    cui_ctx *ui = sh->ui;
    const char *b = bb_anl_write_block(s);
    if (b) {
        cui_box(ui, .id = "anl-ro", .width = CUI_FILL) { bb_status_line(sh, "lock", BB_ROLE_WARNING, bb_t(sh, b)); }
        bb_a11y(sh, cui_make_id(ui, "anl-ro"), CUI_A11Y_STATUS, bb_t(sh, "anl.read_only"), bb_t(sh, b), 0u);
    }
    if (v->stale) {
        cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            cui_box(ui, .id = "anl-stale", .width = CUI_FILL) { bb_status_line(sh, "triangle-alert", BB_ROLE_WARNING, bb_t(sh, "anl.stale")); }
            bb_a11y(sh, cui_make_id(ui, "anl-stale"), CUI_A11Y_STATUS, bb_t(sh, "anl.stale"), "", 0u);
            if (cui_button(ui, bb_t(sh, "anl.reload"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_REFRESH_CW)) {
                char keep[37];
                bbf_strlcpy(keep, v->edit_id, sizeof keep);
                v->mode = ED_NONE;
                v->stale = 0;
                v->msg[0] = 0;
                c_load(sh, s, v->cid, 0);
                if (find_rec(v, keep) >= 0) start_revise(s, v, find_rec(v, keep));   /* the same observation at its new head */
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "anl.reload"), "", 0u);
        }
    }
    if (v->as_offer) {
        cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .wrap = true) {
            cui_box(ui, .id = "anl-recover", .width = CUI_FILL) {
                bb_status_line(sh, "history", BB_ROLE_INFO, bb_t(sh, v->as.stale ? "anl.recover_stale" : "anl.recover"));
            }
            bb_a11y(sh, cui_make_id(ui, "anl-recover"), CUI_A11Y_STATUS, bb_t(sh, v->as.stale ? "anl.recover_stale" : "anl.recover"), "", 0u);
            if (!v->as.stale) {
                if (cui_button(ui, bb_t(sh, "anl.restore"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) restore_autosave(v);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "anl.restore"), "", 0u);
            }
            if (cui_button(ui, bb_t(sh, "anl.discard"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) discard_autosave(sh, s);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "anl.discard"), "", 0u);
        }
    }
    if (v->msg[0]) {
        cui_box(ui, .id = "anl-msg", .width = CUI_FILL) {
            bb_status_line(sh, v->save_rc == BBF_OK ? "circle-check" : "circle-x", v->save_rc == BBF_OK ? BB_ROLE_SUCCESS : BB_ROLE_ERROR, v->msg);
        }
        bb_a11y(sh, cui_make_id(ui, "anl-msg"), CUI_A11Y_STATUS, bb_t(sh, "anl.message"), v->msg, CUI_A11Y_LIVE_POLITE);
    }
}

static void gated_content_panels(bb_shell *sh) {
    bb_panel_begin_id(sh, "anl-retention", bb_t(sh, "anl.retention"), "chart-line");
    gated_row(sh, "anl-retention-gate", "anl.retention_off", "anl.retention_why");
    bb_panel_end(sh);
    bb_panel_begin_id(sh, "anl-outcomes", bb_t(sh, "anl.outcomes"), "message-square");
    gated_row(sh, "anl-outcomes-gate", "anl.outcomes_off", "anl.outcomes_why");
    bb_panel_end(sh);
}

static void picker(bb_shell *sh, anl_view *v) {
    cui_ctx *ui = sh->ui;
    int i;
    bb_panel_begin_id(sh, "anl-pick", bb_t(sh, "anl.pick_title"), "chart-line");
    cui_text(ui, bb_t(sh, "anl.pick_body"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
    for (i = 0; i < v->nc; i++) {
        char rid[32], nm[400];
        if (v->cs[i].deleted) continue;
        sfmt(rid, sizeof rid, "anl-pick-%d", i);
        if (cui_card_begin(ui, &(cui_card_opts){ .id = rid, .width = CUI_FILL, .pad = 10, .gap = 2, .hoverable = true })) open_content(sh, v->cs[i].id);
        {
            char tiso[300];   /* ANL-F01 */
            bb_fmt_user_name(v->cs[i].title, tiso, sizeof tiso);
            cui_text(ui, tiso, .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
        }
        cui_text(ui, fmt_label(sh, v->cs[i].format), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
        cui_card_end(ui);
        sfmt(nm, sizeof nm, "%s \xC2\xB7 %s", v->cs[i].title, fmt_label(sh, v->cs[i].format));
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, v->cs[i].id, 0u);
    }
    if (!v->nc) cui_text(ui, bb_t(sh, empty_key()), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
    bb_panel_end(sh);
}

void bb_view_content_insights(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bb_content_service *s = bb_content_svc();
    const bb_location *loc = bb_router_current(&sh->st->router);
    anl_view *v = AV();
    const char *id = loc->nparams > 0 ? loc->val[0] : "";
    float pw, left_w, right_w;
    int narrow;
    bool ro;
    if (!s->available) { unavailable(sh, s); return; }
    scope_check(s);
    if (loc->missing_context || !id[0]) {   /* the tab opened without a content id: choose one */
        if (!ensure(sh, s)) return;
        picker(sh, v);
        return;
    }
    if (!bb_uuid_valid(id)) {
        bb_notice n = { .kind = BB_NOTICE_PROBLEM, .title = bb_t(sh, "anl.bad_id_title"), .body = bb_t(sh, "anl.bad_id"),
                        .action = bb_t(sh, "anl.to_overview"), .action_icon = CUI_ICON_CHART_BAR, .status = BBF_OK };
        if (bb_capability_notice(sh, "anl-bad-id", &n)) {
            bbf_error e;
            bb_router_navigate_id(&sh->st->router, "ANL-01", NULL, 0, &e);
        }
        return;
    }
    if (!v->c_loaded || strcmp(v->cid, id) || v->c_frame + 1 < sh->frame_count || v->route != loc->index) c_load(sh, s, id, 1);
    v->route = loc->index;
    v->c_frame = sh->frame_count;
    v->frame = sh->frame_count;
    if (s->fixture) cui_badge(ui, s->fixture, .tone = CUI_TONE_WARNING, .icon = CUI_ICON_INFO);
    if (v->rc != BBF_OK || v->c_rc != BBF_OK) {
        const char *key = v->c_rc == BBF_E_NOT_FOUND ? "anl.not_found" : v->c_rc == BBF_E_FORBIDDEN ? "anl.wrong_scope" : "anl.read_failed";
        bb_panel_begin_id(sh, "anl-missing", bb_t(sh, "anl.unavailable_item"), "circle-alert");
        bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, key));
        if (cui_button(ui, bb_t(sh, "anl.to_overview"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
            bbf_error e;
            bb_router_navigate_id(&sh->st->router, "ANL-01", NULL, 0, &e);
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "anl.to_overview"), "", 0u);
        bb_panel_end(sh);
        return;
    }
    ro = lock_reason(v, s) != NULL;
    autosave_tick(sh, s);
    pw = page_width(sh);
    narrow = (float)sh->width < 1300.0f;
    left_w = narrow ? pw : 300.0f;
    right_w = narrow ? pw : 330.0f;
    cui_column(ui, .width = CUI_FILL, .max_width = pw, .gap = 12, .id = "anl-c-page") {
        cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .wrap = true) {
            char line[300], k[64], a[48], val[220];
            cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER, .wrap = true, .id = "anl-identity") {
                sfmt(k, sizeof k, "cnt.stage.%.40s", v->item.stage);
                cui_badge(ui, bb_stage_of(v->item.stage) != BB_STAGE_UNKNOWN ? bb_t(sh, k) : v->item.stage, .tone = CUI_TONE_INFO, .size = CUI_SIZE_SM, .dot = true);
                cui_badge(ui, fmt_label(sh, v->item.format), .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
                num(sh, v->item.rev, a, sizeof a);
                {
                    char dg[20];
                    sfmt(dg, sizeof dg, "%.12s\xE2\x80\xA6", v->item.sha256);
                    fill3(bb_t(sh, "anl.identity_line"), a, dg, NULL, line, sizeof line);
                }
                cui_text(ui, line, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
            }
            sfmt(val, sizeof val, "%.36s \xC2\xB7 r%lld \xC2\xB7 %.12s", v->item.id, v->item.rev, v->item.sha256);
            bb_a11y(sh, cui_make_id(ui, "anl-identity"), CUI_A11Y_TEXT, bb_t(sh, "anl.identity"), val, 0u);
            cui_spacer(ui);
            {
                const bb_anl_record *r = rec_at(v, v->sel);
                if (r && v->mode == ED_REVISE) {
                    char ln[200], ra[48];
                    num(sh, r->content_rev, ra, sizeof ra);
                    fill3(bb_t(sh, r->content_rev == v->item.rev ? "anl.bound_same" : "anl.bound_older"), ra, NULL, NULL, ln, sizeof ln);
                    cui_box(ui, .id = "anl-bound") {
                        cui_badge(ui, ln, .tone = r->content_rev == v->item.rev ? CUI_TONE_NEUTRAL : CUI_TONE_WARNING, .size = CUI_SIZE_SM);
                    }
                    sfmt(val, sizeof val, "%.36s \xC2\xB7 r%lld \xC2\xB7 %.12s", r->content_id, r->content_rev, r->content_sha256);
                    bb_a11y(sh, cui_make_id(ui, "anl-bound"), CUI_A11Y_TEXT, ln, val, 0u);
                }
            }
        }
        banners(sh, s, v);
        cui_box(ui, .dir = narrow ? CUI_COLUMN : CUI_ROW, .width = CUI_FILL, .gap = 12, .align = CUI_ALIGN_START, .id = "anl-c-body") {
            cui_column(ui, .width = CUI_PX(left_w), .gap = 12) { records_panel(sh, s, v, ro); }
            cui_column(ui, .width = narrow ? CUI_FILL : CUI_PX(pw - left_w - right_w - 24.0f), .gap = 12) {
                editor_panel(sh, s, v, ro);
                if (narrow) calc_panel(sh, v);
            }
            cui_column(ui, .width = CUI_PX(right_w), .gap = 12) {
                if (!narrow) calc_panel(sh, v);
                history_panel(sh, v);
                gated_content_panels(sh);
            }
        }
    }
}

/* page header: "Analytics / <title>" on ANL-02 */
int bb_analytics_header(bb_shell *sh, int screen, char *title, size_t tcap) {
    anl_view *v = AV();
    char shown[200];
    size_t n, k = 0;
    long c = 0;
    if (screen != bb_router_find_id("ANL-02") || !v->c_loaded || v->c_rc != BBF_OK) return 0;
    n = strlen(v->item.title);
    while (k < n && c < 60) { if (((unsigned char)v->item.title[k] & 0xC0) != 0x80) c++; k++; }
    while (k < n && ((unsigned char)v->item.title[k] & 0xC0) == 0x80) k++;
    if (k > sizeof shown - 4) k = sizeof shown - 4;
    memcpy(shown, v->item.title, k);
    shown[k] = 0;
    if (k < n) strcat(shown, "\xE2\x80\xA6");
    sfmt(title, tcap, "%s / %s", bb_t(sh, "nav.analytics"), shown);
    return 1;
}

/* ============================================================== ANL-03 Review */
static int copy_findings(bb_shell *sh) {
    anl_view *v = AV();
    const bb_content_service *s = bb_content_svc();
    char *j = bb_anl_findings_json(v->ents, v->nent, &v->sum, v->metric, v->finds, v->nfind, s->workspace_id, s->brand_id);
    if (!j) return BBF_E_INTERNAL;
    cui_set_clipboard_text(sh->ui, j);
    bbf_free(v->findings_json);
    v->findings_json = j;
    v->copies++;
    return BBF_OK;
}
void bb_view_analytics_review(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bb_content_service *s = bb_content_svc();
    anl_view *v = AV();
    float pw;
    int narrow;
    if (!ensure(sh, s)) return;
    pw = page_width(sh);
    narrow = (float)sh->width < 1300.0f;
    cui_column(ui, .width = CUI_FILL, .max_width = pw, .gap = 12, .id = "anl-r-page") {
        range_bar(sh, v);
        cui_box(ui, .dir = narrow ? CUI_COLUMN : CUI_ROW, .width = CUI_FILL, .gap = 12, .align = CUI_ALIGN_START, .id = "anl-r-body") {
            cui_column(ui, .width = narrow ? CUI_FILL : CUI_PX(pw - 352.0f), .gap = 12) {
                bb_panel_begin_id(sh, "anl-findings", bb_t(sh, "anl.findings"), "list-checks");
                cui_row(ui, .gap = 8, .wrap = true, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                    metric_picker(sh, v);
                    cui_spacer(ui);
                    if (cui_button(ui, bb_t(sh, "anl.copy_findings"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_COPY))
                        copy_findings(sh);
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "anl.copy_findings"), "", 0u);
                }
                findings_list(sh, v, 40, "anl-f");
                cui_box(ui, .id = "anl-caveat", .width = CUI_FILL, .pad = 10, .radius = 8, .bg = bb_c(sh, BB_ROLE_ELEVATED)) {
                    bb_status_line(sh, "info", BB_ROLE_TEXT_SECONDARY, bb_t(sh, "anl.observational"));
                }
                bb_a11y(sh, cui_make_id(ui, "anl-caveat"), CUI_A11Y_TEXT, bb_t(sh, "anl.observational"), "", 0u);
                if (v->copies) bb_status_line(sh, "circle-check", BB_ROLE_SUCCESS, bb_t(sh, "anl.copied"));
                bb_panel_end(sh);
            }
            cui_column(ui, .width = narrow ? CUI_FILL : CUI_PX(340), .gap = 12) {
                bb_panel_begin_id(sh, "anl-ai-review", bb_t(sh, "anl.ai_review"), "sparkles");
                gated_row(sh, "anl-ai-gate", "anl.ai_review_off", "anl.ai_review_why");
                bb_panel_end(sh);
                bb_panel_begin_id(sh, "anl-proposal", bb_t(sh, "anl.proposal"), "git-branch");
                gated_row(sh, "anl-proposal-gate", "anl.proposal_off", "anl.proposal_why");
                bb_panel_end(sh);
                bb_panel_begin_id(sh, "anl-experiments", bb_t(sh, "anl.experiments"), "target");
                gated_row(sh, "anl-exp-gate", "anl.experiments_off", "anl.experiments_why");
                bb_panel_end(sh);
            }
        }
    }
}

/* ============================================================== tests and hooks */
void bb_analytics_reset_view(void) {
    anl_view *v = AV();
    free_scope_data(v);
    bb_anl_autosave_free(&v->as);
    bbf_free(v->findings_json);
    g_av_init = 0;
}
void bb_analytics_set_range(long long from, long long to) {
    anl_view *v = AV();
    v->custom = 1;
    v->from = from;
    v->to = to;
    if (v->loaded) select_entries(v);
}
void bb_analytics_set_metric(int m) { anl_view *v = AV(); v->metric = m; if (v->loaded) v->nfind = bb_anl_findings(v->ents, v->nent, &v->sum, m, v->finds, ANL_FIND_MAX); }
const bb_anl_summary *bb_analytics_summary(void) { return &AV()->sum; }
int bb_analytics_entries(const bb_anl_entry **out) { if (out) *out = AV()->ents; return AV()->nent; }
int bb_analytics_findings(const bb_anl_finding **out) { if (out) *out = AV()->finds; return AV()->nfind; }
int bb_analytics_new_record(void) { anl_view *v = AV(); if (dirty(v)) return BBF_E_BUSY; start_new(v); return BBF_OK; }
int bb_analytics_select_record(const char *id) {
    anl_view *v = AV();
    int i = find_rec(v, id);
    if (i < 0) return BBF_E_NOT_FOUND;
    if (dirty(v)) return BBF_E_BUSY;
    start_revise(bb_content_svc(), v, i);
    return BBF_OK;
}
void bb_analytics_set_text(int field, const char *text) {
    anl_view *v = AV();
    const char *t = text ? text : "";
    switch (field) {
    case -1: bbf_strlcpy(v->ed.start, t, sizeof v->ed.start); break;
    case -2: bbf_strlcpy(v->ed.end, t, sizeof v->ed.end); break;
    case -3: bbf_strlcpy(v->ed.obs, t, sizeof v->ed.obs); break;
    case -4: bbf_strlcpy(v->ed.pub, t, sizeof v->ed.pub); break;
    case -5: bbf_strlcpy(v->ed.remote, t, sizeof v->ed.remote); break;
    case -6: bbf_strlcpy(v->ed.ref, t, sizeof v->ed.ref); break;
    default: if (field >= 0 && field < BB_ANL_M_COUNT) bbf_strlcpy(v->ed.m[field], t, sizeof v->ed.m[field]); break;
    }
}
void bb_analytics_set_verified(int on) { AV()->ed.verified = on != 0; }
int bb_analytics_save_now(bb_shell *sh) { return save(sh, bb_content_svc()); }
const char *bb_analytics_message(void) { return AV()->msg; }
int bb_analytics_dirty(void) { return dirty(AV()); }
int bb_analytics_stale(void) { return AV()->stale; }
int bb_analytics_recovery_offered(void) { return AV()->as_offer; }
void bb_analytics_restore_now(void) { restore_autosave(AV()); }
const char *bb_analytics_record_id(void) { const bb_anl_record *r = rec_at(AV(), AV()->sel); return r ? r->id : ""; }
long long bb_analytics_record_rev(void) { const bb_anl_record *r = rec_at(AV(), AV()->sel); return r ? r->rev : 0; }
int bb_analytics_copy_findings(bb_shell *sh) { return copy_findings(sh); }
const char *bb_analytics_findings_text(void) { return AV()->findings_json ? AV()->findings_json : ""; }
unsigned bb_analytics_count(int which) {
    anl_view *v = AV();
    switch (which) {
    case 0: return v->saves;
    case 1: return v->refusals;
    case 2: return v->conflicts;
    case 3: return v->autosaves;
    case 4: return v->recovered;
    case 5: return v->copies;
    default: return 0;
    }
}
