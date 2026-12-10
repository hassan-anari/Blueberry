/* PH03-W01 Content Workspace (owner: B-UI): PLAN-01 Content Board (work/board) and PLAN-04 Content Detail
 * (work/content/:id) on the canonical content model of the OPEN workspace (bb_content.h -> bbf_storage_sync.h 1.4.0).
 *
 *  - The board lists the scoped content_item envelopes by stage, with exact identity (short id, rN) and per-item sync
 *    state (local.pending_ops); a card opens PLAN-04 on its exact canonical UUID. Quick add / New content create a real
 *    content_item (stage "draft") and use the id storage returned.
 *  - The detail page reads the exact head (rev + sha256), the item's brief and both revision histories; Edit brief binds
 *    the edit to the head it started from (base_rev + base_sha256). A stale base is refused by storage (BBF_E_CONFLICT),
 *    the draft is kept and nothing is retried or overwritten.
 *  - What has no admitted interface (stage transitions with prerequisites, stage settings, pillar / assignee / due
 *    filters, checklist, files, compare / restore, approval, Director / Subtitle / Publish) is shown disabled with its
 *    reason (IMPLEMENTATION_MATRIX.md). No fixture data in the product; reads are local synchronous calls, so no
 *    loading state is ever drawn (UI-POLISH-03 rule).
 *  - Model state is keyed by (context generation, workspace, brand): any change re-reads, nothing of another scope is
 *    kept or shown. */
#include "bb_shell_priv.h"
#include "bb_content.h"
#include "bb_services.h"
#include "bb_workspace.h"
#include <stdio.h>
#include <string.h>

typedef struct bb_cnt_view {
    /* scope key of what is loaded */
    uint64_t gen;
    char ws[37], brand[37];
    /* board */
    int b_loaded, b_rc;
    bb_cnt_row rows[BB_CNT_MAX];
    int nrows;
    char b_err[240];
    char quick[504], new_title[504], filter[128];
    int fmt_sel, stage_sel;          /* 0 = all */
    bool show_archived, new_open;
    char b_msg[240];
    unsigned creates;                /* successful creates (tests) */
    /* detail */
    char d_id[37];                   /* content id the detail model is for */
    int d_loaded, d_rc, d_brief_rc, d_hist_rc, d_bhist_rc;
    bb_cnt_row item;
    bb_brief brief;
    bb_hist_row hist[BB_HIST_MAX], bhist[BB_HIST_MAX];
    int nhist, nbhist;
    char d_err[240];
    long long want_rev;              /* revision the opener asked for (0: the head) */
    char want_id[37];
    /* brief editing: bound to the head it started from */
    bool editing;
    char draft[BB_BRIEF_FIELDS][BB_BRIEF_TEXT_MAX];
    char edit_brief_id[37], edit_sha[65];
    long long edit_rev;              /* 0: the item has no brief yet (save creates it) */
    int save_rc;                     /* last save status (BBF_OK shown once as saved) */
    char save_msg[300];
    unsigned saves, refusals;        /* tests */
    int b_frame, d_frame;            /* frame each page was last drawn in: a gap = the page was (re-)entered -> re-read */
} bb_cnt_view;

static bb_cnt_view g_cv;
static int g_cv_init;
static bb_cnt_view *CV(void) {
    if (!g_cv_init) { memset(&g_cv, 0, sizeof g_cv); g_cv_init = 1; }
    return &g_cv;
}

/* -------------------------------------------------------------- scope key: any change drops everything loaded */
static void scope_check(const bb_content_service *s) {
    bb_cnt_view *v = CV();
    uint64_t g = bb_services_generation();
    if (v->gen == g && !strcmp(v->ws, s->workspace_id) && !strcmp(v->brand, s->brand_id)) return;
    bb_brief_free(&v->brief);
    memset(v->rows, 0, sizeof v->rows);
    v->nrows = 0;
    v->b_loaded = v->d_loaded = 0;
    v->editing = false;
    v->d_id[0] = v->b_msg[0] = v->save_msg[0] = 0;
    v->gen = g;
    snprintf(v->ws, sizeof v->ws, "%s", s->workspace_id);
    snprintf(v->brand, sizeof v->brand, "%s", s->brand_id);
}

static void status_text(bb_shell *sh, const char *key, const bbf_error *e, char *out, size_t cap) {
    if (e && e->code) snprintf(out, cap, "%s (%s)", bb_t(sh, key), bbf_status_name(e->code));
    else snprintf(out, cap, "%s", bb_t(sh, key));
}

static void short_id(const char *id, char *out, size_t cap) { snprintf(out, cap, "%.8s", id ? id : ""); }

static const char *stage_label(bb_shell *sh, const char *stage) {
    char key[64];
    static char buf[2][80];
    static int k;
    const char *t;
    if (bb_stage_of(stage) == BB_STAGE_UNKNOWN) return stage && *stage ? stage : "?";
    snprintf(key, sizeof key, "cnt.stage.%s", stage);
    t = bb_t(sh, key);
    k ^= 1;
    snprintf(buf[k], sizeof buf[k], "%s", t);
    return buf[k];
}

/* workspace-level sync line: the root's sync_json when bound (OD-8), else the honest local state */
static void sync_line(bb_shell *sh, char *out, size_t cap, int *role) {
    const bb_account_service *a = bb_services_account();
    bb_sync_info si;
    char *j;
    bbf_error e;
    memset(&e, 0, sizeof e);
    *role = BB_ROLE_TEXT_MUTED;
    snprintf(out, cap, "%s", bb_t(sh, "cnt.sync_unknown"));
    if (!a->sync_json || !(j = a->sync_json(a->user, &e))) {   /* no account service: the store's own sync metadata */
        char ls[24];
        int uns, con;
        memset(&e, 0, sizeof e);
        if (bb_content_sync_state(bb_content_svc(), ls, &uns, &con, &e) != BBF_OK) return;
        if (con > 0) { snprintf(out, cap, "%s: %d", bb_t(sh, "cnt.sync_conflicts"), con); *role = BB_ROLE_ERROR; }
        else if (uns > 0) { snprintf(out, cap, "%s: %d", bb_t(sh, "cnt.sync_pending_n"), uns); *role = BB_ROLE_WARNING; }
        else if (!strcmp(ls, "local") || !ls[0]) snprintf(out, cap, "%s", bb_t(sh, "cnt.sync_local"));
        else snprintf(out, cap, "%s (%s)", bb_t(sh, "cnt.sync_state"), ls);
        return;
    }
    if (bb_sync_parse(j, &si) == 0) {
        if (!strcmp(si.mode, "local")) snprintf(out, cap, "%s", bb_t(sh, "cnt.sync_local"));
        else if (si.conflicts > 0) { snprintf(out, cap, "%s: %d", bb_t(sh, "cnt.sync_conflicts"), si.conflicts); *role = BB_ROLE_ERROR; }
        else if (si.pending_ops > 0) { snprintf(out, cap, "%s: %d", bb_t(sh, "cnt.sync_pending_n"), si.pending_ops); *role = BB_ROLE_WARNING; }
        else snprintf(out, cap, "%s (%s)", bb_t(sh, "cnt.sync_state"), si.state);
    }
    bbf_free(j);
}

static void unavailable_state(bb_shell *sh, const bb_content_service *s) {
    cui_ctx *ui = sh->ui;
    bb_panel_begin_id(sh, "cnt-unavailable", bb_t(sh, "cnt.unavailable_title"), "database");
    bb_status_line(sh, "circle-alert", BB_ROLE_TEXT_MUTED, bb_t(sh, s->reason_key ? s->reason_key : "cnt.no_workspace"));
    if (cui_button(ui, bb_t(sh, "cnt.choose_workspace"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
        bbf_error e;
        bb_router_navigate_id(&sh->st->router, "AUTH-03", NULL, 0, &e);
    }
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.choose_workspace"), "", 0u);
    bb_panel_end(sh);
}

static void fixture_badge(bb_shell *sh, const bb_content_service *s) {
    if (s->fixture) cui_badge(sh->ui, s->fixture, .tone = CUI_TONE_WARNING, .icon = CUI_ICON_INFO);
}

/* ============================================================== PLAN-01 board */
static void board_load(bb_shell *sh, const bb_content_service *s) {
    bb_cnt_view *v = CV();
    bbf_error e;
    char *j;
    memset(&e, 0, sizeof e);
    v->b_err[0] = 0;
    v->nrows = 0;
    if (!(j = bb_content_list_json(s, &e))) {
        v->b_rc = e.code ? e.code : BBF_E_IO;
        status_text(sh, "cnt.list_failed", &e, v->b_err, sizeof v->b_err);
    } else {
        int n = bb_cnt_rows(j, v->rows, BB_CNT_MAX);
        bbf_free(j);
        if (n < 0) { v->b_rc = BBF_E_FORMAT; status_text(sh, "cnt.list_failed", NULL, v->b_err, sizeof v->b_err); }
        else { v->nrows = n; v->b_rc = BBF_OK; }
    }
    v->b_loaded = 1;
}

static void open_content(bb_shell *sh, const char *id) {
    char path[96];
    bbf_error e;
    if (!bb_uuid_valid(id)) return;
    snprintf(path, sizeof path, "work/content/%s", id);
    bb_router_navigate_path(&sh->st->router, path, &e);
}

static const char *const k_formats[] = { "", "undecided", "reel", "image", "carousel" };
#define NFMT 5

static int row_visible(bb_cnt_view *v, const bb_cnt_row *r) {
    int st = bb_stage_of(r->stage);
    if (st == BB_STAGE_ARCHIVED && !v->show_archived) return 0;
    if (v->stage_sel > 0 && st != v->stage_sel - 1) return 0;
    if (v->fmt_sel > 0 && strcmp(r->format, k_formats[v->fmt_sel])) return 0;
    if (v->filter[0]) {   /* case-insensitive for ASCII, exact bytes otherwise (FA text) */
        const char *h = r->title, *n = v->filter;
        size_t ln = strlen(n), i;
        int hit = 0;
        for (; *h && !hit; h++) {
            for (i = 0; i < ln && h[i]; i++) {
                char a = h[i], b = n[i];
                if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
                if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
                if (a != b) break;
            }
            if (i == ln) hit = 1;
        }
        if (!hit) return 0;
    }
    return 1;
}

static int do_create(bb_shell *sh, const bb_content_service *s, char *title, int open_after) {
    bb_cnt_view *v = CV();
    char id[37];
    bbf_error e;
    int rc;
    memset(&e, 0, sizeof e);
    rc = bb_content_create(s, title, id, &e);
    if (rc == BBF_OK) {
        v->creates++;
        title[0] = 0;
        v->b_msg[0] = 0;
        board_load(sh, s);
        if (open_after) open_content(sh, id);
    } else status_text(sh, "cnt.create_failed", &e, v->b_msg, sizeof v->b_msg);
    return rc;
}

static void card(bb_shell *sh, const bb_cnt_row *r, int i) {
    cui_ctx *ui = sh->ui;
    char cid[24], sid[16], line[96], name[600];
    int st = bb_stage_of(r->stage);
    bool clicked;
    snprintf(cid, sizeof cid, "cnt-card-%d", i);
    short_id(r->id, sid, sizeof sid);
    cui_push_id(ui, r->id);
    clicked = cui_card_begin(ui, &(cui_card_opts){ .id = cid, .width = CUI_FILL, .pad = 10, .gap = 6, .hoverable = true,
                                                    .selected = r->pending_ops > 0 });
    cui_text(ui, r->title, .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
    cui_row(ui, .gap = 6, .wrap = true, .align = CUI_ALIGN_CENTER) {
        cui_badge(ui, stage_label(sh, r->stage), .tone = st == BB_STAGE_UNKNOWN ? CUI_TONE_WARNING : CUI_TONE_NEUTRAL,
                  .size = CUI_SIZE_SM, .dot = true);
        if (r->format[0]) {
            char key[48];
            snprintf(key, sizeof key, "cnt.format.%s", r->format);
            cui_badge(ui, bb_t(sh, key), .tone = CUI_TONE_INFO, .size = CUI_SIZE_SM);
        }
    }
    cui_row(ui, .gap = 6, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
        snprintf(line, sizeof line, "%s \xC2\xB7 r%lld", sid, r->rev);
        cui_text(ui, line, .font = CUI_FONT_MONO, .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR);
        cui_spacer(ui);
        if (r->pending_ops > 0)
            cui_badge(ui, bb_t(sh, "cnt.pending_badge"), .tone = CUI_TONE_WARNING, .size = CUI_SIZE_SM, .icon = CUI_ICON_REFRESH_CW);
    }
    cui_card_end(ui);
    /* the hoverable card is the one control: named "Open <title>", its value the exact content id */
    snprintf(name, sizeof name, "%s %s", bb_t(sh, "cnt.open"), r->title);
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, name, r->id, 0u);
    cui_pop_id(ui);
    if (clicked) open_content(sh, r->id);
}

static const char *const k_col_key[BB_COL_COUNT] = { "cnt.col.ideas", "cnt.col.scripting", "cnt.col.filming", "cnt.col.editing",
                                                     "cnt.col.approval", "cnt.col.scheduled", "cnt.col.published",
                                                     "cnt.col.archived", "cnt.col.unknown" };

void bb_view_board(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bb_content_service *s = bb_content_svc();
    bb_cnt_view *v = CV();
    int counts[BB_COL_COUNT], col, i, visible = 0, pending = 0, role;
    char line[300], sl[160];
    const bb_location *loc = bb_router_current(&sh->st->router);
    if (!s->available) { unavailable_state(sh, s); return; }
    scope_check(s);
    (void)loc;
    if (!v->b_loaded || v->b_frame + 1 < sh->frame_count) { board_load(sh, s); v->b_msg[0] = 0; }   /* every entry re-reads */
    v->b_frame = sh->frame_count;
    fixture_badge(sh, s);
    memset(counts, 0, sizeof counts);
    for (i = 0; i < v->nrows; i++) {
        if (v->rows[i].pending_ops > 0) pending++;
        if (!row_visible(v, &v->rows[i])) continue;
        counts[bb_stage_column(bb_stage_of(v->rows[i].stage))]++;
        visible++;
    }
    /* summary + sync line */
    sync_line(sh, sl, sizeof sl, &role);
    snprintf(line, sizeof line, "%d %s \xC2\xB7 %d %s \xC2\xB7 %s", v->nrows, bb_t(sh, "cnt.items"), pending, bb_t(sh, "cnt.pending_items"), sl);
    bb_status_line(sh, pending ? "refresh-cw" : "hard-drive", pending ? BB_ROLE_WARNING : role, line);
    /* toolbar: filters (stage, format, title), archived, stage settings (unavailable), new content */
    cui_row(ui, .width = CUI_FILL, .gap = 8, .wrap = true, .align = CUI_ALIGN_CENTER, .id = "cnt-toolbar") {
        const char *stages[BB_STAGE_COUNT + 1], *fmts[NFMT];
        char fk[NFMT][40];
        cui_input(ui, "cnt-filter", v->filter, sizeof v->filter, .placeholder = bb_t(sh, "cnt.filter_placeholder"),
                  .icon = CUI_ICON_SEARCH, .width = CUI_PX(220), .clearable = true);
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "cnt.filter_placeholder"), v->filter, 0u);
        stages[0] = bb_t(sh, "cnt.all_stages");
        {
            /* stage_label rotates two buffers: copy the labels for the select */
            static char sbuf[BB_STAGE_COUNT][80];
            for (i = 0; i < BB_STAGE_COUNT; i++) { snprintf(sbuf[i], sizeof sbuf[i], "%s", stage_label(sh, bb_stage_name(i))); stages[i + 1] = sbuf[i]; }
        }
        cui_select(ui, "cnt-stage", stages, BB_STAGE_COUNT + 1, &v->stage_sel, .width = CUI_PX(170));
        bb_a11y(sh, 0, CUI_A11Y_COMBOBOX, bb_t(sh, "cnt.filter_stage"), stages[v->stage_sel], 0u);
        fmts[0] = bb_t(sh, "cnt.all_formats");
        for (i = 1; i < NFMT; i++) { snprintf(fk[i], sizeof fk[i], "cnt.format.%s", k_formats[i]); fmts[i] = bb_t(sh, fk[i]); }
        cui_select(ui, "cnt-format", fmts, NFMT, &v->fmt_sel, .width = CUI_PX(150));
        bb_a11y(sh, 0, CUI_A11Y_COMBOBOX, bb_t(sh, "cnt.filter_format"), fmts[v->fmt_sel], 0u);
        cui_button(ui, bb_t(sh, "cnt.filter_more"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .disabled = true,
                   .tooltip = bb_t(sh, "cnt.filter_more_why"));
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.filter_more"), bb_t(sh, "cnt.filter_more_why"), CUI_A11Y_DISABLED);
        cui_spacer(ui);
        if (cui_button(ui, bb_t(sh, "cnt.archived"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_ARCHIVE,
                       .selected = v->show_archived))
            v->show_archived = !v->show_archived;
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.archived"), v->show_archived ? "on" : "off", 0u);
        cui_button(ui, bb_t(sh, "cnt.stage_settings"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = CUI_ICON_SLIDERS_HORIZONTAL,
                   .disabled = true, .tooltip = bb_t(sh, "cnt.stage_settings_why"));
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.stage_settings"), bb_t(sh, "cnt.stage_settings_why"), CUI_A11Y_DISABLED);
        if (cui_button(ui, bb_t(sh, "home.new_content"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .icon = CUI_ICON_PLUS))
            v->new_open = !v->new_open;
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "home.new_content"), "", 0u);
    }
    if (v->new_open) {
        cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER, .id = "cnt-new") {
            int f = cui_input(ui, "cnt-new-title", v->new_title, sizeof v->new_title, .placeholder = bb_t(sh, "cnt.title_placeholder"),
                              .width = CUI_FILL, .autofocus = true);
            bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "cnt.title_placeholder"), v->new_title, 0u);
            if ((cui_button(ui, bb_t(sh, "cnt.create_open"), .variant = CUI_BUTTON_PRIMARY, .disabled = !v->new_title[0]) ||
                 ((f & CUI_SUBMITTED) && v->new_title[0])) &&
                do_create(sh, s, v->new_title, 1) == BBF_OK)
                v->new_open = false;
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.create_open"), "", v->new_title[0] ? 0u : CUI_A11Y_DISABLED);
        }
    }
    if (v->b_msg[0]) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, v->b_msg);
    bb_status_line(sh, "info", BB_ROLE_INFO, bb_t(sh, "cnt.transitions_why"));
    if (v->b_rc != BBF_OK) {
        bb_panel_begin_id(sh, "cnt-error", bb_t(sh, "cnt.list_failed"), "circle-x");
        bb_status_line(sh, "circle-x", BB_ROLE_ERROR, v->b_err);
        if (cui_button(ui, bb_t(sh, "common.retry"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) board_load(sh, s);
        bb_panel_end(sh);
        return;
    }
    if (v->nrows == 0)
        cui_empty_state(ui, bb_t(sh, "cnt.empty"), .icon = CUI_ICON_FOLDER_OPEN, .description = bb_t(sh, "cnt.empty_body"));
    else if (!visible)
        cui_empty_state(ui, bb_t(sh, "cnt.no_match"), .icon = CUI_ICON_FILTER, .description = bb_t(sh, "cnt.no_match_body"));
    /* columns: 210 px minimum; the board scrolls horizontally when they do not fit (PLAN-01 minimum size) */
    cui_scroll(ui, .id = "cnt-board", .width = CUI_FILL, .height = CUI_PX(sh->height > 400 ? (float)sh->height / sh->scale - 260.0f : 300.0f),
               .horizontal = true) {
        cui_row(ui, .gap = 12, .align = CUI_ALIGN_START, .id = "cnt-columns") {
            for (col = 0; col < BB_COL_COUNT; col++) {
                char id[24];
                if (col == BB_COL_ARCHIVED && !v->show_archived) continue;
                if ((col == BB_COL_PUBLISHED || col == BB_COL_UNKNOWN || col == BB_COL_ARCHIVED) && !counts[col] && col != BB_COL_ARCHIVED) continue;
                snprintf(id, sizeof id, "cnt-col-%d", col);
                cui_column(ui, .id = id, .width = CUI_PX(226), .min_width = 210, .pad = 10, .gap = 8, .radius = 12, .border = 1,
                           .border_color = bb_c(sh, BB_ROLE_BORDER), .bg = bb_c(sh, BB_ROLE_SURFACE)) {
                    cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
                        char n[16];
                        cui_text(ui, bb_t(sh, k_col_key[col]), .font = sh->f_semibold, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT));
                        snprintf(n, sizeof n, "%d", counts[col]);
                        cui_text(ui, n, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
                    }
                    for (i = 0; i < v->nrows; i++) {
                        const bb_cnt_row *r = &v->rows[i];
                        if (!row_visible(v, r) || bb_stage_column(bb_stage_of(r->stage)) != col) continue;
                        card(sh, r, i);
                    }
                    if (!counts[col]) cui_text(ui, bb_t(sh, "cnt.col_empty"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
                    if (col == BB_COL_IDEAS) {   /* quick add idea: a real draft content_item */
                        int f = cui_input(ui, "cnt-quick", v->quick, sizeof v->quick, .placeholder = bb_t(sh, "cnt.quick_add"),
                                          .icon = CUI_ICON_PLUS, .width = CUI_FILL, .size = CUI_SIZE_SM);
                        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "cnt.quick_add"), v->quick, 0u);
                        if ((f & CUI_SUBMITTED) && v->quick[0]) do_create(sh, s, v->quick, 0);
                    }
                }
            }
        }
    }
}

/* ============================================================== PLAN-04 detail */
void bb_content_request(bb_shell *sh, const char *id, long long rev) {
    bb_cnt_view *v = CV();
    snprintf(v->want_id, sizeof v->want_id, "%s", id ? id : "");
    v->want_rev = rev;
    open_content(sh, id);
}

static void detail_load(bb_shell *sh, const bb_content_service *s, const char *id) {
    bb_cnt_view *v = CV();
    bbf_error e;
    char *j;
    memset(&e, 0, sizeof e);
    bb_brief_free(&v->brief);
    memset(&v->item, 0, sizeof v->item);
    memset(&v->brief, 0, sizeof v->brief);
    v->nhist = v->nbhist = 0;
    v->d_err[0] = 0;
    snprintf(v->d_id, sizeof v->d_id, "%s", id);
    v->d_loaded = 1;
    if (!(j = bb_content_get_json(s, id, &e))) {
        v->d_rc = e.code ? e.code : BBF_E_IO;
        status_text(sh, "cnt.get_failed", &e, v->d_err, sizeof v->d_err);
        return;
    }
    v->d_rc = bb_cnt_parse(j, &v->item) == 0 ? BBF_OK : BBF_E_FORMAT;
    bbf_free(j);
    if (v->d_rc) { status_text(sh, "cnt.get_failed", NULL, v->d_err, sizeof v->d_err); return; }
    memset(&e, 0, sizeof e);
    if (!(j = bb_brief_list_json(s, &e))) v->d_brief_rc = e.code ? e.code : BBF_E_IO;
    else { v->d_brief_rc = bb_brief_find(j, id, &v->brief) == 0 ? BBF_OK : BBF_E_FORMAT; bbf_free(j); }
    memset(&e, 0, sizeof e);
    if (!(j = bb_content_history_json(s, "content_item", id, &e))) v->d_hist_rc = e.code ? e.code : BBF_E_IO;
    else { int n = bb_hist_rows(j, v->hist, BB_HIST_MAX); bbf_free(j); v->d_hist_rc = n < 0 ? BBF_E_FORMAT : BBF_OK; v->nhist = n < 0 ? 0 : n; }
    v->d_bhist_rc = BBF_OK;
    if (v->brief.present) {
        memset(&e, 0, sizeof e);
        if (!(j = bb_content_history_json(s, "brief", v->brief.id, &e))) v->d_bhist_rc = e.code ? e.code : BBF_E_IO;
        else { int n = bb_hist_rows(j, v->bhist, BB_HIST_MAX); bbf_free(j); v->d_bhist_rc = n < 0 ? BBF_E_FORMAT : BBF_OK; v->nbhist = n < 0 ? 0 : n; }
    }
}

static void begin_edit(bb_cnt_view *v) {
    int f;
    v->editing = true;
    v->save_msg[0] = 0;
    v->save_rc = 0;
    for (f = 0; f < BB_BRIEF_FIELDS; f++) snprintf(v->draft[f], sizeof v->draft[f], "%s", v->brief.text[f]);
    snprintf(v->edit_brief_id, sizeof v->edit_brief_id, "%s", v->brief.present ? v->brief.id : "");
    snprintf(v->edit_sha, sizeof v->edit_sha, "%s", v->brief.present ? v->brief.sha256 : "");
    v->edit_rev = v->brief.present ? v->brief.rev : 0;
}

static void save_brief(bb_shell *sh, const bb_content_service *s) {
    bb_cnt_view *v = CV();
    bbf_error e;
    char *data, op[37], sha[65];
    long long nrev;
    int rc;
    memset(&e, 0, sizeof e);
    /* a brief created elsewhere after this edit began is not overwritten: the base is the one the edit started from */
    data = bb_brief_build(v->edit_rev > 0 ? v->brief.data_json : NULL, v->d_id, v->draft, &e);
    if (!data) { v->save_rc = e.code; status_text(sh, "cnt.save_failed", &e, v->save_msg, sizeof v->save_msg); return; }
    if (v->edit_rev == 0 && v->brief.present) {   /* someone created the brief meanwhile: refuse, never a second brief */
        bbf_free(data);
        v->save_rc = BBF_E_CONFLICT;
        v->refusals++;
        snprintf(v->save_msg, sizeof v->save_msg, "%s", bb_t(sh, "cnt.stale_refused"));
        return;
    }
    rc = bb_brief_save(s, v->d_id, v->edit_brief_id, v->edit_rev, v->edit_sha, data, &nrev, sha, op, &e);
    bbf_free(data);
    v->save_rc = rc;
    if (rc == BBF_OK) {
        v->saves++;
        v->editing = false;
        v->b_loaded = 0;
        snprintf(v->save_msg, sizeof v->save_msg, "%s r%lld%s", bb_t(sh, "cnt.saved"), nrev, op[0] ? bb_t(sh, "cnt.saved_pending") : "");
        detail_load(sh, s, v->d_id);
    } else if (rc == BBF_E_CONFLICT || rc == BBF_E_STATE) {
        v->refusals++;
        status_text(sh, rc == BBF_E_CONFLICT ? "cnt.stale_refused" : "cnt.deleted_refused", &e, v->save_msg, sizeof v->save_msg);
    } else status_text(sh, "cnt.save_failed", &e, v->save_msg, sizeof v->save_msg);
}

static void kv(bb_shell *sh, const char *k, const char *val, int ltr) {
    cui_ctx *ui = sh->ui;
    cui_row(ui, .gap = 12, .width = CUI_FILL, .align = CUI_ALIGN_START) {
        cui_text(ui, k, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_PX(104));
        if (ltr) cui_text(ui, val, .font = CUI_FONT_MONO, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL,
                          .direction = CUI_DIRECTION_LTR);
        else cui_text(ui, val && *val ? val : "\xE2\x80\x94", .size = 13.5f, .color = bb_c(sh, val && *val ? BB_ROLE_TEXT : BB_ROLE_TEXT_MUTED),
                      .width = CUI_FILL);
    }
}

static void disabled_action(bb_shell *sh, const char *label_key, const char *why_key, const char *icon) {
    cui_button(sh->ui, bb_t(sh, label_key), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = icon, .disabled = true,
               .tooltip = bb_t(sh, why_key));
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, label_key), bb_t(sh, why_key), CUI_A11Y_DISABLED);
}

static void hist_list(bb_shell *sh, const bb_hist_row *h, int n, int rc, const char *prefix) {
    cui_ctx *ui = sh->ui;
    int i;
    if (rc != BBF_OK) { bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "cnt.history_failed")); return; }
    if (!n) { cui_text(ui, bb_t(sh, "cnt.history_none"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED)); return; }
    for (i = n - 1; i >= 0; i--) {   /* newest first */
        char a[64], b[240];
        cui_row(ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_START, .pad_y = 2) {
            snprintf(a, sizeof a, "%s%lld", prefix, h[i].rev);
            cui_text(ui, a, .font = CUI_FONT_MONO, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_PX(44),
                     .direction = CUI_DIRECTION_LTR);
            cui_column(ui, .gap = 2, .width = CUI_FILL) {
                char ok[48], gk[48];
                snprintf(ok, sizeof ok, "cnt.op.%s", h[i].op);
                snprintf(gk, sizeof gk, "cnt.origin.%s", h[i].origin);
                snprintf(b, sizeof b, "%s \xC2\xB7 %s", h[i].op[0] && strcmp(bb_t(sh, ok), ok) ? bb_t(sh, ok) : h[i].op,
                         h[i].origin[0] && strcmp(bb_t(sh, gk), gk) ? bb_t(sh, gk) : h[i].origin);
                cui_text(ui, b, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
                if (h[i].changed[0]) cui_text(ui, h[i].changed, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .direction = CUI_DIRECTION_LTR);
                snprintf(b, sizeof b, "%.10s \xC2\xB7 %s", h[i].sha256, h[i].created_at);
                cui_text(ui, b, .font = CUI_FONT_MONO, .size = 11, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR);
            }
            if (h[i].on_head) cui_badge(ui, bb_t(sh, "cnt.current_rev"), .tone = CUI_TONE_SUCCESS, .size = CUI_SIZE_SM);
            if (h[i].deleted) cui_badge(ui, bb_t(sh, "cnt.deleted"), .tone = CUI_TONE_DANGER, .size = CUI_SIZE_SM);
        }
    }
}

static void brief_panel(bb_shell *sh, const bb_content_service *s) {
    cui_ctx *ui = sh->ui;
    bb_cnt_view *v = CV();
    int f;
    char fk[40];
    bool locked = v->item.deleted || v->brief.live_count > 1 || v->d_brief_rc != BBF_OK;
    bb_panel_begin_id(sh, "cnt-brief", NULL, NULL);
    cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
        cui_text(ui, bb_t(sh, "cnt.brief"), .font = sh->f_semibold, .size = 16.5f, .color = bb_c(sh, BB_ROLE_TEXT));
        if (v->brief.present) {
            char r[48];
            snprintf(r, sizeof r, "b%lld \xC2\xB7 %.8s", v->brief.rev, v->brief.sha256);
            cui_text(ui, r, .font = CUI_FONT_MONO, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR);
            if (v->brief.pending_ops > 0) cui_badge(ui, bb_t(sh, "cnt.pending_badge"), .tone = CUI_TONE_WARNING, .size = CUI_SIZE_SM);
        }
        cui_spacer(ui);
        if (!v->editing) {
            if (cui_button(ui, bb_t(sh, v->brief.present ? "cnt.edit" : "cnt.add_brief"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM,
                           .icon = CUI_ICON_PENCIL, .disabled = locked, .tooltip = locked ? bb_t(sh, "cnt.brief_locked") : NULL))
                begin_edit(v);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, v->brief.present ? "cnt.edit_brief" : "cnt.add_brief"), "", locked ? CUI_A11Y_DISABLED : 0u);
        }
    }
    if (v->d_brief_rc != BBF_OK) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "cnt.brief_failed"));
    else if (v->brief.live_count > 1) bb_status_line(sh, "triangle-alert", BB_ROLE_WARNING, bb_t(sh, "cnt.brief_multiple"));
    if (v->editing) {
        char base[120];
        if (v->edit_rev > 0) snprintf(base, sizeof base, "%s b%lld \xC2\xB7 %.8s", bb_t(sh, "cnt.editing_from"), v->edit_rev, v->edit_sha);
        else snprintf(base, sizeof base, "%s", bb_t(sh, "cnt.editing_new"));
        bb_status_line(sh, "pencil", BB_ROLE_INFO, base);
        for (f = 0; f < BB_BRIEF_FIELDS; f++) {
            char id[24];
            snprintf(fk, sizeof fk, "cnt.brief.%s", bb_brief_key(f));
            snprintf(id, sizeof id, "cnt-brief-%s", bb_brief_key(f));
            cui_textarea(ui, id, v->draft[f], sizeof v->draft[f], .label = bb_t(sh, fk), .width = CUI_FILL, .height = f == 0 ? 64 : 40);
            bb_a11y(sh, 0, CUI_A11Y_TEXTAREA, bb_t(sh, fk), v->draft[f], 0u);
        }
        cui_row(ui, .gap = 8) {
            if (cui_button(ui, bb_t(sh, "cnt.save_revision"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .icon = CUI_ICON_SAVE,
                           .shortcut = "Ctrl S"))
                save_brief(sh, s);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.save_revision"), "", 0u);
            if (cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) { v->editing = false; v->save_msg[0] = 0; }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "common.cancel"), "", 0u);
        }
        if (cui_shortcut(ui, CUI_MOD_PRIMARY, CUI_KEY_S)) save_brief(sh, s);
    } else if (!v->brief.present) {
        cui_text(ui, bb_t(sh, "cnt.brief_none"), .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
    } else {
        for (f = 0; f < BB_BRIEF_FIELDS; f++) {
            snprintf(fk, sizeof fk, "cnt.brief.%s", bb_brief_key(f));
            kv(sh, bb_t(sh, fk), v->brief.text[f], 0);
        }
        if (v->brief.refs > 0) {
            char r[64];
            snprintf(r, sizeof r, "%d", v->brief.refs);
            kv(sh, bb_t(sh, "cnt.brief.references"), r, 0);
        }
    }
    if (v->save_msg[0])
        bb_status_line(sh, v->save_rc == BBF_OK ? "circle-check" : "circle-x", v->save_rc == BBF_OK ? BB_ROLE_SUCCESS : BB_ROLE_ERROR, v->save_msg);
    if (v->editing && v->save_rc == BBF_E_CONFLICT) {   /* the only way forward after a refusal: the user discards, then re-edits */
        if (cui_button(ui, bb_t(sh, "cnt.discard_reload"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_ROTATE_CCW)) {
            v->editing = false;
            v->save_rc = 0;
            v->save_msg[0] = 0;
            detail_load(sh, s, v->d_id);
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.discard_reload"), "", 0u);
    }
    bb_panel_end(sh);
}

void bb_view_content(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bb_content_service *s = bb_content_svc();
    const bb_location *loc = bb_router_current(&sh->st->router);
    bb_cnt_view *v = CV();
    const char *id = loc->nparams > 0 ? loc->val[0] : "";
    char line[400], sid[16];
    int narrow;
    if (!s->available) { unavailable_state(sh, s); return; }
    scope_check(s);
    fixture_badge(sh, s);
    if (loc->missing_context || !bb_uuid_valid(id)) {
        bb_panel_begin_id(sh, "cnt-bad-id", bb_t(sh, "cnt.bad_id_title"), "circle-alert");
        bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, bb_t(sh, "cnt.bad_id"));
        if (cui_button(ui, bb_t(sh, "cnt.to_board"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
            bbf_error e;
            bb_router_navigate_id(&sh->st->router, "PLAN-01", NULL, 0, &e);
        }
        bb_panel_end(sh);
        return;
    }
    if (!v->d_loaded || strcmp(v->d_id, id) || (v->d_frame + 1 < sh->frame_count && !v->editing)) {
        if (strcmp(v->d_id, id)) { v->editing = false; v->save_msg[0] = 0; v->save_rc = 0; }
        detail_load(sh, s, id);
    }
    v->d_frame = sh->frame_count;
    if (v->d_rc != BBF_OK) {
        const char *key = v->d_rc == BBF_E_NOT_FOUND ? "cnt.not_found" : v->d_rc == BBF_E_FORBIDDEN ? "cnt.wrong_scope" : NULL;
        bb_panel_begin_id(sh, "cnt-missing", bb_t(sh, "cnt.unavailable_item"), "circle-alert");
        bb_status_line(sh, "circle-x", BB_ROLE_ERROR, key ? bb_t(sh, key) : v->d_err);
        cui_row(ui, .gap = 8) {
            if (cui_button(ui, bb_t(sh, "common.retry"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) detail_load(sh, s, id);
            if (cui_button(ui, bb_t(sh, "cnt.to_board"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
                bbf_error e;
                bb_router_navigate_id(&sh->st->router, "PLAN-01", NULL, 0, &e);
            }
        }
        bb_panel_end(sh);
        return;
    }
    short_id(v->item.id, sid, sizeof sid);
    /* header card: title, exact identity, stage, sync state, module actions */
    bb_panel_begin_id(sh, "cnt-head", NULL, NULL);
    cui_row(ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .wrap = true) {
        cui_text(ui, v->item.title, .font = sh->f_semibold, .size = 20, .color = bb_c(sh, BB_ROLE_TEXT));
        cui_badge(ui, stage_label(sh, v->item.stage), .tone = CUI_TONE_INFO, .size = CUI_SIZE_SM, .dot = true);
        if (v->item.format[0]) {
            char key[48];
            snprintf(key, sizeof key, "cnt.format.%s", v->item.format);
            cui_badge(ui, bb_t(sh, key), .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
        }
        if (v->item.deleted) cui_badge(ui, bb_t(sh, "cnt.deleted"), .tone = CUI_TONE_DANGER, .size = CUI_SIZE_SM);
    }
    snprintf(line, sizeof line, "%s \xC2\xB7 r%lld \xC2\xB7 %.12s", v->item.id, v->item.rev, v->item.sha256);
    cui_text(ui, line, .font = CUI_FONT_MONO, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR);
    bb_a11y(sh, 0, CUI_A11Y_TEXT, bb_t(sh, "cnt.identity"), line, 0u);
    if (v->want_rev > 0 && !strcmp(v->want_id, v->item.id) && v->want_rev != v->item.rev) {
        snprintf(line, sizeof line, "%s r%lld \xC2\xB7 %s r%lld", bb_t(sh, "cnt.rev_requested"), v->want_rev, bb_t(sh, "cnt.rev_current"), v->item.rev);
        bb_status_line(sh, "triangle-alert", BB_ROLE_WARNING, line);
    }
    if (v->item.pending_ops > 0) {
        snprintf(line, sizeof line, "%s (%d)", bb_t(sh, "cnt.item_pending"), v->item.pending_ops);
        bb_status_line(sh, "refresh-cw", BB_ROLE_WARNING, line);
    } else if (v->item.synced_rev > 0) {
        snprintf(line, sizeof line, "%s r%lld", bb_t(sh, "cnt.item_synced"), v->item.synced_rev);
        bb_status_line(sh, "cloud", BB_ROLE_SUCCESS, line);
    } else bb_status_line(sh, "hard-drive", BB_ROLE_TEXT_MUTED, bb_t(sh, "cnt.item_local"));
    cui_row(ui, .gap = 8, .wrap = true, .id = "cnt-actions") {
        disabled_action(sh, "cnt.open_director", "cnt.module_unavailable", CUI_ICON_PLAY);
        disabled_action(sh, "cnt.open_subtitles", "cnt.module_unavailable", CUI_ICON_TYPE);
        disabled_action(sh, "cnt.open_publish", "cnt.module_unavailable", CUI_ICON_SEND);
        disabled_action(sh, "cnt.share_review", "cnt.approval_deferred", CUI_ICON_BADGE_CHECK);
        disabled_action(sh, "cnt.change_stage", "cnt.transitions_why", CUI_ICON_ARROW_RIGHT);
        disabled_action(sh, "cnt.video_editor", "cnt.v2", CUI_ICON_VIDEO);
    }
    bb_panel_end(sh);
    /* body: brief + revisions | checklist + files | activity; stacks below 1300 px (activity becomes a section) */
    narrow = (float)sh->width / sh->scale < 1300.0f;
    cui_box(ui, .dir = narrow ? CUI_COLUMN : CUI_ROW, .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_START, .id = "cnt-body") {
        cui_column(ui, .width = CUI_FILL, .gap = 16) {
            brief_panel(sh, s);
            bb_panel_begin_id(sh, "cnt-revisions", bb_t(sh, "cnt.revisions"), "history");
            cui_text(ui, bb_t(sh, "cnt.brief"), .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
            hist_list(sh, v->bhist, v->nbhist, v->d_bhist_rc, "b");
            disabled_action(sh, "cnt.compare", "cnt.compare_why", CUI_ICON_COPY);
            bb_panel_end(sh);
        }
        cui_column(ui, .width = CUI_FILL, .gap = 16) {
            bb_panel_begin_id(sh, "cnt-checklist", bb_t(sh, "cnt.checklist"), "list-checks");
            bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "cnt.checklist_why"));
            bb_panel_end(sh);
            bb_panel_begin_id(sh, "cnt-files", bb_t(sh, "cnt.files"), "file");
            bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "cnt.files_why"));
            cui_row(ui, .gap = 8, .wrap = true) {
                disabled_action(sh, "cnt.register_external", "cnt.files_why", CUI_ICON_UPLOAD);
                disabled_action(sh, "cnt.export_bundle", "cnt.export_why", CUI_ICON_DOWNLOAD);
            }
            bb_panel_end(sh);
        }
        cui_column(ui, .width = narrow ? CUI_FILL : CUI_PX(360), .gap = 16) {
            bb_panel_begin_id(sh, "cnt-activity", bb_t(sh, "cnt.activity"), "activity");
            hist_list(sh, v->hist, v->nhist, v->d_hist_rc, "r");
            bb_panel_end(sh);
        }
    }
}

/* tests */
unsigned bb_content_creates(void) { return CV()->creates; }
unsigned bb_content_saves(void) { return CV()->saves; }
unsigned bb_content_refusals(void) { return CV()->refusals; }
int bb_content_editing(void) { return CV()->editing; }
void bb_content_reset_view(void) { bb_brief_free(&CV()->brief); g_cv_init = 0; }
void bb_content_draft_set(int field, const char *text) {
    if (field >= 0 && field < BB_BRIEF_FIELDS) snprintf(CV()->draft[field], sizeof CV()->draft[field], "%s", text ? text : "");
}
int bb_content_save_now(bb_shell *sh) { const bb_content_service *s = bb_content_svc(); save_brief(sh, s); return CV()->save_rc; }
void bb_content_edit_now(void) { begin_edit(CV()); }
int bb_content_quick_add(bb_shell *sh, const char *title) {
    char t[504];
    snprintf(t, sizeof t, "%s", title ? title : "");
    return do_create(sh, bb_content_svc(), t, 0);
}
int bb_content_visible_rows(void) { return CV()->nrows; }
void bb_content_board_filters(int stage_sel, int fmt_sel, int archived, const char *text) {
    bb_cnt_view *v = CV();
    v->stage_sel = stage_sel;
    v->fmt_sel = fmt_sel;
    v->show_archived = archived != 0;
    snprintf(v->filter, sizeof v->filter, "%s", text ? text : "");
}
