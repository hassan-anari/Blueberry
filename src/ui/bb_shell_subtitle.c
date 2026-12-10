/* SUB-01 / SUB-02 / SUB-04 Subtitle Studio (PH06-SS-I01; compiled only with -DBB_ENG_SUBTITLE_STUDIO=ON).
 *
 * The page of the approved design (docs/design/layouts/SUB-02-Subtitle-Studio.png; SUB-01 chooser, SUB-04 export) on
 * the real services: every value comes from the canonical packaged bb.subtitle engine through the native host
 * (bb_subtitle.c) or from storage. Projects | Studio | Templates | Export tabs as in the design. The transcript keeps its
 * own direction (a Persian transcript is edited right-to-left inside an English UI and the other way round). Statuses
 * NOT_FOUND / VERIFY / BUSY / UNAVAILABLE are separate messages. The semantic model is shown as unavailable (#69), never
 * offered. Video playback, waveform and burn-in need Media / render@1, which are not admitted in this slice: the preview
 * shows the engine frame over a neutral well and says so. */
#include "bb_shell_priv.h"
#include "bb_subtitle.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { TAB_PROJECTS = 0, TAB_STUDIO, TAB_TEMPLATES, TAB_EXPORT };
typedef struct ss_view {
    int tab;
    int templates_open;              /* the Studio shows the installed template catalog (Browse templates) */
    int route_seen;                  /* route index the tab was last set from */
    char opened_doc[40];             /* project last brought to the Studio page (import / open land on SUB-02) */
    char import_path[1024];
    char export_dir[1024];
    /* word inspector drafts bound to the word (and the edit count) they were loaded from */
    int draft_for; unsigned draft_edits;
    char text[808];
    double t_start, t_end;           /* seconds */
    /* style drafts */
    int style_for; unsigned style_edits;
    double size;
    int fill_sel, active_sel, emph_sel, anchor_sel, outline;
} ss_view;
static ss_view g_sv = { .tab = TAB_PROJECTS, .route_seen = -1, .draft_for = -1, .style_for = -1 };

static const char *fmt(char *b, size_t n, const char *f, ...) { va_list ap; va_start(ap, f); vsnprintf(b, n, f, ap); va_end(ap); return b; }
static void section_title(bb_shell *sh, const char *t) { cui_text(sh->ui, t, .font = sh->f_semibold, .size = 14.5f, .color = bb_c(sh, BB_ROLE_TEXT)); }
static void muted(bb_shell *sh, const char *t) { cui_text(sh->ui, t, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL); }
static const char *ts(char *b, size_t n, long long us) {   /* 00:12.600 (tabular) */
    long long ms = us / 1000; int m = (int)(ms / 60000), s = (int)(ms / 1000 % 60), r = (int)(ms % 1000);
    snprintf(b, n, "%02d:%02d.%03d", m, s, r);
    return b;
}
static void state_page(bb_shell *sh, const char *icon, const char *title, const char *desc, const char *action, int *clicked) {
    cui_box(sh->ui, .width = CUI_FILL, .pad = 40, .bg = bb_c(sh, BB_ROLE_SURFACE), .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .radius = 12) {
        bool hit = cui_empty_state(sh->ui, title, .icon = icon, .description = desc, .action = action);
        if (clicked) *clicked = hit;
    }
}
/* the L1 disclosure (Issue #68 L1, SS-09): Editor and Export, EN and FA */
static void l1_notice(bb_shell *sh, const char *where) {
    cui_alert(sh->ui, bb_t(sh, "ss.l1.title"), .description = bb_t(sh, "ss.l1.text"), .icon = CUI_ICON_INFO, .tone = CUI_TONE_INFO);
}
static const char *tpl_name(bb_shell *sh, const bb_ss_tpl *t) { return bb_rtl(sh) && t->name_fa[0] ? t->name_fa : t->name_en; }

/* ------------------------------------------------------------------ header */
static void header(bb_shell *sh, const bb_ss *d) {
    char b[300];
    cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .wrap = true) {
        cui_badge(sh->ui, bb_t(sh, "ss.engineering"), .tone = CUI_TONE_VIOLET);
        if (d->engine_version[0]) cui_badge(sh->ui, fmt(b, sizeof b, "bb.subtitle %s · subtitle@1", d->engine_version), .tone = CUI_TONE_NEUTRAL);
        cui_badge(sh->ui, bb_t(sh, "ss.rules_private"), .tone = CUI_TONE_NEUTRAL);
        cui_spacer(sh->ui);
        if (d->state == BB_SS_READY) {
            if (d->dirty) cui_badge(sh->ui, bb_t(sh, "ss.unsaved"), .tone = CUI_TONE_WARNING, .dot = true);
            else if (d->doc_rev > 0) cui_badge(sh->ui, fmt(b, sizeof b, "r%lld · %s", d->doc_rev, bb_t(sh, "ss.saved")), .tone = CUI_TONE_SUCCESS, .dot = true);
            if (bb_icon_btn(sh, "ss-undo", CUI_ICON_UNDO_2, bb_t(sh, "ss.undo"), "Ctrl Z", !d->can_undo || d->busy, false)) bb_ss_undo();
            if (bb_icon_btn(sh, "ss-redo", CUI_ICON_REDO_2, bb_t(sh, "ss.redo"), "Ctrl Y", !d->can_redo || d->busy, false)) bb_ss_redo();
            if (cui_button(sh->ui, bb_t(sh, "ss.save"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_SAVE, .disabled = !d->dirty && d->doc_rev > 0, .shortcut = "Ctrl S")) bb_ss_save();
            if (cui_shortcut(sh->ui, CUI_MOD_PRIMARY, CUI_KEY_S)) bb_ss_save();
            if (cui_shortcut(sh->ui, CUI_MOD_PRIMARY, CUI_KEY_Z) && d->can_undo) bb_ss_undo();
            if (cui_shortcut(sh->ui, CUI_MOD_PRIMARY, CUI_KEY_Y) && d->can_redo) bb_ss_redo();
        }
    }
    cui_row(sh->ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .wrap = true) {
        if (g_sv.tab == TAB_TEMPLATES) { if (cui_button(sh->ui, bb_t(sh, "ss.back_to_studio"), .size = CUI_SIZE_SM, .icon = bb_dir_icon(sh, BB_SEM_NAV_BACK))) g_sv.templates_open = 0; }
        if (d->state == BB_SS_READY) {
            cui_icon(sh->ui, CUI_ICON_FILE_TEXT, 16, bb_c(sh, BB_ROLE_TEXT_SECONDARY));
            cui_text(sh->ui, d->title[0] ? d->title : d->doc_id, .font = sh->f_semibold, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true, .direction = CUI_DIRECTION_AUTO);
            cui_badge(sh->ui, fmt(b, sizeof b, "%d %s · %d %s", d->nwords, bb_t(sh, "ss.words"), d->ncues, bb_t(sh, "ss.cues")), .tone = CUI_TONE_NEUTRAL);
            if (d->busy && d->busy_what) cui_badge(sh->ui, bb_t(sh, d->busy_what), .tone = CUI_TONE_INFO, .dot = true);
        }
    }
}

/* ------------------------------------------------------------------ projects (SUB-01) */
static void projects_tab(bb_shell *sh, const bb_ss *d) {
    char b[300]; int i;
    cui_row(sh->ui, .gap = 14, .width = CUI_FILL, .align = CUI_ALIGN_START, .wrap = true) {
        cui_column(sh->ui, .gap = 12, .width = CUI_GROW(3), .min_width = 420) {
            bb_panel_begin_id(sh, "ss-projects", bb_t(sh, "ss.projects"), NULL);
            if (d->proj_status != BBF_OK && d->proj_status != 0) muted(sh, bb_t(sh, bb_ss_status_key(d->proj_status)));
            if (!d->nproj) muted(sh, bb_t(sh, "ss.projects_none"));
            for (i = 0; i < d->nproj; i++) {
                const bb_ss_proj *r = &d->proj[i];
                cui_id_scope(sh->ui, r->id) {
                    if (cui_list_item(sh->ui, r->title[0] ? r->title : r->id, .icon = CUI_ICON_FILE_TEXT,
                                      .subtitle = fmt(b, sizeof b, "r%lld · %d %s · %s", r->rev, r->words, bb_t(sh, "ss.words"), r->tpl[0] ? r->tpl : "-"),
                                      .trailing = bb_t(sh, "ss.open"), .selected = !strcmp(r->id, d->doc_id))) {
                        bbf_error e;
                        if (bb_ss_open(r->id) == BBF_OK) { const char *pv[1] = { r->id }; g_sv.tab = TAB_STUDIO; bb_router_navigate_id(&sh->st->router, "SUB-02", pv, 1, &e); }
                    }
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, r->title[0] ? r->title : r->id, r->id, 0);
                }
            }
            bb_panel_end(sh);
        }
        cui_column(sh->ui, .gap = 12, .width = CUI_GROW(2), .min_width = 340) {
            bb_panel_begin_id(sh, "ss-import", bb_t(sh, "ss.import"), NULL);
            muted(sh, bb_t(sh, "ss.import_desc"));
            cui_input(sh->ui, "ss-import-path", g_sv.import_path, sizeof g_sv.import_path, .label = bb_t(sh, "ss.import_path"), .placeholder = "C:\\captions\\episode.srt", .width = CUI_FILL);
            bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "ss.import_path"), g_sv.import_path, CUI_A11Y_FOCUSABLE);
            cui_row(sh->ui, .gap = 8, .wrap = true) {
                if (cui_button(sh->ui, bb_t(sh, "ss.import_action"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_UPLOAD, .disabled = !g_sv.import_path[0] || d->busy)) bb_ss_import_file(g_sv.import_path);
                if (cui_button(sh->ui, bb_t(sh, "ss.import_sample"), .icon = CUI_ICON_FILE_TEXT, .disabled = d->busy)) bb_ss_import_sample();
            }
            if (cui_dropped_file_count(sh->ui) > 0) { const char *f = cui_dropped_file(sh->ui, 0); if (f) { snprintf(g_sv.import_path, sizeof g_sv.import_path, "%s", f); bb_ss_import_file(f); } }
            if (d->busy && d->busy_what && !strcmp(d->busy_what, "ss.busy.import")) bb_thinking(sh, bb_t(sh, "ss.busy.import"));
            else if (d->import_status == BBF_OK && d->import_kind) cui_badge(sh->ui, bb_t(sh, "ss.import_ok"), .tone = CUI_TONE_SUCCESS, .dot = true);
            else if (d->import_status != 0 && d->import_status != BBF_OK) {
                cui_alert(sh->ui, bb_t(sh, "ss.import_failed"), .description = bb_t(sh, bb_ss_status_key(d->import_status)), .tone = CUI_TONE_DANGER, .icon = CUI_ICON_CIRCLE_ALERT);
                if (d->import_err[0]) cui_text(sh->ui, d->import_err, .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL, .direction = CUI_DIRECTION_AUTO);
            }
            l1_notice(sh, "import");
            bb_panel_end(sh);
            bb_panel_begin_id(sh, "ss-semantic-info", bb_t(sh, "ss.semantic"), NULL);
            muted(sh, bb_t(sh, "ss.semantic_rules_default"));
            cui_row(sh->ui, .gap = 8, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
                cui_icon(sh->ui, CUI_ICON_SPARKLES, 16, bb_c(sh, BB_ROLE_TEXT_MUTED));
                cui_text(sh->ui, bb_t(sh, "ss.model_unavailable"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
                cui_badge(sh->ui, bb_t(sh, "ss.not_available"), .tone = CUI_TONE_NEUTRAL);
            }
            bb_panel_end(sh);
        }
    }
}

/* ------------------------------------------------------------------ transcript editor (SS-01/02/03) */
static void word_chip(bb_shell *sh, const bb_ss *d, int i) {
    const bb_ss_word *w = &d->w[i]; char id[32], val[120];
    int emph = w->highlight, ov = w->ov_highlight || w->ov_break, sel = d->sel == i;
    snprintf(id, sizeof id, "ssw-%s", w->id);
    cui_id_scope(sh->ui, id) {
        if (cui_button(sh->ui, w->text, .size = CUI_SIZE_SM, .selected = sel, .variant = sel ? CUI_BUTTON_SECONDARY : CUI_BUTTON_DEFAULT,
                       .color = emph ? bb_c(sh, BB_ROLE_ACCENT) : bb_c(sh, BB_ROLE_TEXT), .icon = ov ? CUI_ICON_PENCIL : NULL)) bb_ss_select(i);
        snprintf(val, sizeof val, "%s%s%s%s", w->id, emph ? " emphasis" : "", ov ? " override" : "", (w->has_conf && w->conf < 0.5) ? " low-confidence" : "");
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, w->text, val, sel ? CUI_A11Y_SELECTED : 0);
    }
}
static void transcript_panel(bb_shell *sh, const bb_ss *d, float h) {
    char b[64], b2[64]; int c, i;
    bb_panel_begin_id(sh, "ss-transcript", NULL, NULL);
    cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
        section_title(sh, bb_t(sh, "ss.transcript"));
        cui_spacer(sh->ui);
        cui_badge(sh->ui, d->rtl ? bb_t(sh, "ss.dir_rtl") : bb_t(sh, "ss.dir_ltr"), .tone = CUI_TONE_NEUTRAL);
        if (bb_icon_btn(sh, "ss-reanalyse", CUI_ICON_REFRESH_CW, bb_t(sh, "ss.reanalyse"), NULL, d->busy, false)) bb_ss_reanalyse();
    }
    cui_scroll(sh->ui, .id = "ss-transcript-scroll", .width = CUI_FILL, .height = CUI_PX(h), .gap = 6, .fade_edges = true) {
        if (d->ncues == 0) {
            /* not yet composed: the words in transcript order */
            cui_row(sh->ui, .gap = 4, .wrap = true, .width = CUI_FILL, .direction = d->rtl ? CUI_DIRECTION_RTL : CUI_DIRECTION_LTR) {
                for (i = 0; i < d->nwords; i++) word_chip(sh, d, i);
            }
        }
        for (c = 0; c < d->ncues; c++) {
            const bb_ss_cue *q = &d->cue[c]; int active = d->playhead_us >= q->start_us && d->playhead_us <= q->end_us;
            cui_id_scope(sh->ui, q->id) {
                cui_row(sh->ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_START, .pad = 8, .radius = 8,
                        .bg = active ? bb_c(sh, BB_ROLE_ELEVATED) : bb_c(sh, BB_ROLE_SURFACE), .border = active ? 1.5f : 0, .border_color = bb_c(sh, BB_ROLE_ACCENT)) {   /* ACCENT_SOFT is a strong tint: word chips on it lost contrast in Light */
                    cui_column(sh->ui, .gap = 2, .width = CUI_PX(78)) {
                        cui_text(sh->ui, ts(b, sizeof b, q->start_us), .size = 12, .tabular = true, .color = bb_c(sh, BB_ROLE_TEXT), .direction = CUI_DIRECTION_LTR);
                        cui_text(sh->ui, ts(b2, sizeof b2, q->end_us), .size = 12, .tabular = true, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR);
                    }
                    cui_row(sh->ui, .gap = 4, .wrap = true, .width = CUI_FILL, .direction = q->rtl ? CUI_DIRECTION_RTL : CUI_DIRECTION_LTR) {
                        for (i = q->first; i >= 0 && i < q->first + q->n && i < d->nwords; i++) word_chip(sh, d, i);
                    }
                    cui_text(sh->ui, fmt(b, sizeof b, "%d", c + 1), .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .tabular = true);
                }
            }
        }
    }
    cui_row(sh->ui, .gap = 12, .wrap = true, .width = CUI_FILL) {
        cui_badge(sh->ui, bb_t(sh, "ss.legend_emphasis"), .tone = CUI_TONE_ACCENT);
        cui_badge(sh->ui, bb_t(sh, "ss.legend_override"), .tone = CUI_TONE_NEUTRAL, .icon = CUI_ICON_PENCIL);
        cui_badge(sh->ui, bb_t(sh, "ss.legend_selected"), .tone = CUI_TONE_INFO);
    }
    l1_notice(sh, "editor");
    bb_panel_end(sh);
}
static void word_inspector(bb_shell *sh, const bb_ss *d) {
    char b[300];
    bb_panel_begin_id(sh, "ss-word", bb_t(sh, "ss.word"), NULL);
    if (d->sel < 0 || d->sel >= d->nwords) { muted(sh, bb_t(sh, "ss.word_none")); bb_panel_end(sh); return; }
    {   const bb_ss_word *w = &d->w[d->sel]; int r;
        if (g_sv.draft_for != d->sel || g_sv.draft_edits != d->edits + d->undos + d->redos) {
            snprintf(g_sv.text, sizeof g_sv.text, "%s", w->text);
            g_sv.t_start = w->start_us / 1e6; g_sv.t_end = w->end_us / 1e6;
            g_sv.draft_for = d->sel; g_sv.draft_edits = d->edits + d->undos + d->redos;
        }
        cui_row(sh->ui, .gap = 8, .wrap = true, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            cui_badge(sh->ui, fmt(b, sizeof b, "%s %s", bb_t(sh, "ss.word_id"), w->id), .tone = CUI_TONE_NEUTRAL);
            cui_badge(sh->ui, w->highlight ? bb_t(sh, "ss.emphasised") : bb_t(sh, "ss.not_emphasised"), .tone = w->highlight ? CUI_TONE_ACCENT : CUI_TONE_NEUTRAL);
            if (w->ov_highlight) cui_badge(sh->ui, bb_t(sh, "ss.manual_override"), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_PENCIL);
            if (w->ov_highlight && w->rules_highlight != w->ov_highlight_v) cui_badge(sh->ui, w->rules_highlight ? bb_t(sh, "ss.rules_said_yes") : bb_t(sh, "ss.rules_said_no"), .tone = CUI_TONE_NEUTRAL);
            if (w->has_conf && w->conf < 0.5) cui_badge(sh->ui, bb_t(sh, "ss.low_conf"), .tone = CUI_TONE_WARNING);
        }
        r = cui_input(sh->ui, "ss-word-text", g_sv.text, sizeof g_sv.text, .label = bb_t(sh, "ss.word_text"), .width = CUI_FILL);
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "ss.word_text"), g_sv.text, CUI_A11Y_FOCUSABLE);
        if (r & CUI_SUBMITTED) bb_ss_set_text(d->sel, g_sv.text);
        cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .direction = CUI_DIRECTION_LTR) {   /* numbers stay left-to-right in FA */
            cui_number(sh->ui, "ss-word-start", &g_sv.t_start, 0, 86400, .label = bb_t(sh, "ss.start"), .step = 0.01, .decimals = 3, .suffix = "s", .width = CUI_FILL);
            {   char v[40]; snprintf(v, sizeof v, "%.3f", g_sv.t_start); bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "ss.start"), v, CUI_A11Y_FOCUSABLE); }
            cui_number(sh->ui, "ss-word-end", &g_sv.t_end, 0, 86400, .label = bb_t(sh, "ss.end"), .step = 0.01, .decimals = 3, .suffix = "s", .width = CUI_FILL);
            {   char v[40]; snprintf(v, sizeof v, "%.3f", g_sv.t_end); bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "ss.end"), v, CUI_A11Y_FOCUSABLE); }
        }
        if (d->timing_status == BBF_E_ARG && d->timing_msg_key[0]) {
            cui_alert(sh->ui, bb_t(sh, "ss.timing.refused"), .description = bb_t(sh, d->timing_msg_key), .tone = CUI_TONE_DANGER, .icon = CUI_ICON_CIRCLE_ALERT);
        }
        cui_row(sh->ui, .gap = 8, .wrap = true) {
            if (cui_button(sh->ui, bb_t(sh, "ss.apply_word"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .disabled = d->busy)) {
                bb_ss_set_text(d->sel, g_sv.text);
                bb_ss_set_timing(d->sel, (long long)llround(g_sv.t_start * 1e6), (long long)llround(g_sv.t_end * 1e6));
            }
            if (cui_button(sh->ui, bb_t(sh, "ss.revert"), .size = CUI_SIZE_SM)) g_sv.draft_for = -1;
            if (cui_button(sh->ui, bb_t(sh, "ss.delete_word"), .size = CUI_SIZE_SM, .icon = CUI_ICON_TRASH_2, .disabled = d->nwords <= 1)) bb_ss_delete_word(d->sel);
        }
        section_title(sh, bb_t(sh, "ss.override"));
        cui_row(sh->ui, .gap = 6, .wrap = true) {
            if (cui_button(sh->ui, bb_t(sh, "ss.ov_emphasise"), .size = CUI_SIZE_SM, .selected = w->ov_highlight && w->ov_highlight_v)) bb_ss_set_override_highlight(d->sel, 1);
            if (cui_button(sh->ui, bb_t(sh, "ss.ov_no_emphasis"), .size = CUI_SIZE_SM, .selected = w->ov_highlight && !w->ov_highlight_v)) bb_ss_set_override_highlight(d->sel, 0);
            if (cui_button(sh->ui, bb_t(sh, "ss.ov_follow_rules"), .size = CUI_SIZE_SM, .disabled = !w->ov_highlight)) bb_ss_set_override_highlight(d->sel, -1);
        }
        cui_row(sh->ui, .gap = 6, .wrap = true) {
            if (cui_button(sh->ui, bb_t(sh, "ss.ov_break"), .size = CUI_SIZE_SM, .selected = w->ov_break && w->ov_break_v)) bb_ss_set_override_break(d->sel, w->ov_break && w->ov_break_v ? -1 : 1);
        }
    }
    bb_panel_end(sh);
}
static void analysis_panel(bb_shell *sh, const bb_ss *d) {
    char b[300]; int i, nh = 0, no = 0;
    for (i = 0; i < d->nwords; i++) { nh += d->w[i].highlight; no += d->w[i].ov_highlight || d->w[i].ov_break; }
    bb_panel_begin_id(sh, "ss-analysis", bb_t(sh, "ss.analysis"), NULL);
    {   const char *items[2]; int seg = d->provider_rules ? 0 : 1;
        items[0] = bb_t(sh, "ss.provider_rules"); items[1] = bb_t(sh, "ss.provider_off");
        if (cui_segmented(sh->ui, "ss-provider", items, 2, &seg, .size = CUI_SIZE_SM)) bb_ss_set_provider_rules(seg == 0);
    }
    cui_row(sh->ui, .gap = 8, .align = CUI_ALIGN_CENTER, .width = CUI_FILL, .pad = 8, .radius = 8, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER)) {
        cui_icon(sh->ui, CUI_ICON_SPARKLES, 16, bb_c(sh, BB_ROLE_TEXT_MUTED));
        cui_column(sh->ui, .gap = 1, .width = CUI_FILL) {
            cui_text(sh->ui, bb_t(sh, "ss.model_title"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT));
            cui_text(sh->ui, bb_t(sh, "ss.model_unavailable"), .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
        }
        cui_button(sh->ui, bb_t(sh, "ss.not_available"), .size = CUI_SIZE_SM, .disabled = true);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ss.model_title"), "UNAVAILABLE", 0);
    }
    if (d->compose_status == BBF_OK) cui_text(sh->ui, fmt(b, sizeof b, "%d %s · %d %s · %d %s", nh, bb_t(sh, "ss.n_emphasised"), no, bb_t(sh, "ss.n_overrides"), d->norphans, bb_t(sh, "ss.n_orphans")),
                                              .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
    else if (d->compose_status != 0) {
        cui_alert(sh->ui, bb_t(sh, "ss.compose_failed"), .description = bb_t(sh, bb_ss_status_key(d->compose_status)), .tone = CUI_TONE_DANGER, .icon = CUI_ICON_CIRCLE_ALERT);
    }
    if (d->norphans > 0) {
        cui_alert(sh->ui, bb_t(sh, "ss.orphans_title"), .description = bb_t(sh, "ss.orphans_desc"), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_TRIANGLE_ALERT);
        cui_row(sh->ui, .gap = 6, .wrap = true) { for (i = 0; i < d->norphans && i < 8; i++) cui_badge(sh->ui, fmt(b, sizeof b, "%s · %s", d->orphan[i].word_id, d->orphan[i].field), .tone = CUI_TONE_WARNING); }
        if (cui_button(sh->ui, bb_t(sh, "ss.drop_orphans"), .size = CUI_SIZE_SM, .icon = CUI_ICON_TRASH_2)) bb_ss_drop_orphans();
    }
    bb_panel_end(sh);
}

/* ------------------------------------------------------------------ preview (SS-07) */
typedef struct pv_paint { uint64_t tex; int w, h; cui_color bg, frame, safe; float aspect; } pv_paint;
static void pv_paint_fn(cui_ctx *ui, cui_rect r, void *user) {
    pv_paint *p = (pv_paint *)user;
    float a = p->aspect > 0 ? p->aspect : 9.0f / 16.0f, w = r.h * a, h = r.h;
    cui_rect fr;
    if (w > r.w) { w = r.w; h = r.w / a; }
    fr = (cui_rect){ r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, w, h };
    cui_draw_rect(ui, r, CUI_CORNERS(10), p->bg);
    cui_draw_rect(ui, fr, CUI_CORNERS(8), p->frame);   /* the frame well (no media in this slice) */
    if (p->tex && p->w > 0 && p->h > 0) cui_draw_image(ui, (cui_texture)p->tex, fr, (cui_rect){ 0, 0, 1, 1 }, CUI_CORNERS(8), CUI_RGB(0xffffff));
}
static void preview_panel(bb_shell *sh, const bb_ss *d, float h) {
    char b[160], b2[64]; pv_paint p; cui_canvas_result cr;
    memset(&p, 0, sizeof p);
    p.tex = d->pv_tex; p.w = d->pv_w; p.h = d->pv_h;
    p.bg = CUI_RGB(0x15171b); p.frame = CUI_RGB(0x2a2e36); p.aspect = d->media_h > 0 ? (float)d->media_w / d->media_h : 9.0f / 16.0f;
    cr = cui_canvas_ex(sh->ui, "ss-preview", CUI_FILL, CUI_PX(h), pv_paint_fn, &p, sizeof p, &(cui_canvas_opts){ .focusable = true });
    bb_a11y(sh, 0, CUI_A11Y_IMAGE, bb_t(sh, "ss.preview"), d->pv_sha[0] ? d->pv_sha : "", 0);
    (void)cr;
    cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .direction = CUI_DIRECTION_LTR) {
        int prev = d->sel > 0 ? d->sel - 1 : 0, next = d->sel + 1 < d->nwords ? d->sel + 1 : d->sel;
        float t = (float)(d->playhead_us / 1e6), mx = (float)(d->duration_us / 1e6);
        if (bb_icon_btn(sh, "ss-prev", CUI_ICON_SKIP_BACK, bb_t(sh, "ss.prev_word"), NULL, d->nwords == 0, false)) bb_ss_select(prev);
        if (bb_icon_btn(sh, "ss-next", CUI_ICON_SKIP_FORWARD, bb_t(sh, "ss.next_word"), NULL, d->nwords == 0, false)) bb_ss_select(next);
        cui_text(sh->ui, fmt(b, sizeof b, "%s / %s", ts(b2, sizeof b2, d->playhead_us), ts(b2 + 32, 32, d->duration_us)), .size = 12.5f, .tabular = true, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true);
        /* the slider snaps to its 10 ms step: a playhead between steps (a word midpoint) must not be re-snapped every
         * frame, which re-seeks and re-queues the preview forever; only a move to another step is a seek */
        t = (float)(d->playhead_us / 1e6);   /* re-read: a word button above may have just moved the playhead */
        if (mx > 0 && cui_slider(sh->ui, bb_t(sh, "ss.playhead"), &t, 0, mx, .step = 0.01f)) {
            long long nt = (long long)llroundf(t * 1e6f), snapped = (long long)llround(d->playhead_us / 10000.0) * 10000;
            if (llabs(nt - snapped) >= 5000) bb_ss_seek(nt);   /* a real move to another step, not the snap of the current time */
        }
        bb_a11y(sh, 0, CUI_A11Y_SLIDER, bb_t(sh, "ss.playhead"), fmt(b, sizeof b, "%.3f", t), CUI_A11Y_FOCUSABLE);
    }
    cui_row(sh->ui, .gap = 6, .width = CUI_FILL, .wrap = true) {
        if (d->preview_status == BBF_OK && d->pv_sha[0]) cui_badge(sh->ui, fmt(b, sizeof b, "render_preview %d×%d · %.12s", d->pv_w, d->pv_h, d->pv_sha), .tone = CUI_TONE_NEUTRAL);
        else if (d->preview_status != 0) {
            const char *k = d->preview_status == BBF_E_NOT_FOUND ? "ss.pv.not_found" : d->preview_status == BBF_E_VERIFY ? "ss.pv.verify" :
                            d->preview_status == BBF_E_BUSY ? "ss.pv.busy" : d->preview_status == BBF_E_UNAVAILABLE ? "ss.pv.unavailable" : "ss.pv.failed";
            cui_alert(sh->ui, bb_t(sh, k), .description = bb_t(sh, bb_ss_status_key(d->preview_status)), .icon = CUI_ICON_CIRCLE_ALERT,
                      .tone = d->preview_status == BBF_E_VERIFY ? CUI_TONE_DANGER : CUI_TONE_WARNING);
        }
        if (d->pv_doc_seq && d->pv_doc_seq != d->doc_seq) cui_badge(sh->ui, bb_t(sh, "ss.pv.updating"), .tone = CUI_TONE_INFO, .dot = true);
    }
    muted(sh, bb_t(sh, "ss.no_media"));
}
/* timeline: one strip of cues across the duration; a click seeks (the playhead line is the preview time) */
typedef struct tl_paint { int n; float x0[64], x1[64]; int sel_cue; float ph; cui_color bg, cue, cue_sel, line; } tl_paint;
static void tl_paint_fn(cui_ctx *ui, cui_rect r, void *user) {
    tl_paint *p = (tl_paint *)user; int i;
    cui_draw_rect(ui, r, CUI_CORNERS(8), p->bg);
    for (i = 0; i < p->n; i++) {
        cui_rect c = { r.x + 6 + p->x0[i] * (r.w - 12), r.y + 8, (p->x1[i] - p->x0[i]) * (r.w - 12) - 2, r.h - 16 };
        if (c.w < 2) c.w = 2;
        cui_draw_rect(ui, c, CUI_CORNERS(5), i == p->sel_cue ? p->cue_sel : p->cue);
    }
    cui_draw_rect(ui, (cui_rect){ r.x + 6 + p->ph * (r.w - 12) - 1, r.y + 2, 2, r.h - 4 }, CUI_CORNERS(1), p->line);
}
static void timeline(bb_shell *sh, const bb_ss *d) {
    tl_paint p; cui_canvas_result cr; int i, sc = -1; float dur = d->duration_us > 0 ? (float)d->duration_us : 1.0f;
    memset(&p, 0, sizeof p);
    for (i = 0; i < d->ncues && p.n < 64; i++) {
        p.x0[p.n] = (float)d->cue[i].start_us / dur; p.x1[p.n] = (float)d->cue[i].end_us / dur;
        if (d->playhead_us >= d->cue[i].start_us && d->playhead_us <= d->cue[i].end_us) sc = p.n;
        p.n++;
    }
    p.sel_cue = sc; p.ph = (float)d->playhead_us / dur;
    p.bg = bb_c(sh, BB_ROLE_ELEVATED); p.cue = bb_c(sh, BB_ROLE_BORDER); p.cue_sel = bb_c(sh, BB_ROLE_ACCENT); p.line = bb_c(sh, BB_ROLE_TEXT);
    cr = cui_canvas_ex(sh->ui, "ss-timeline", CUI_FILL, CUI_PX(46), tl_paint_fn, &p, sizeof p, &(cui_canvas_opts){ .focusable = true });
    bb_a11y(sh, 0, CUI_A11Y_SLIDER, bb_t(sh, "ss.timeline"), "", 0);
    if (cr.clicked && cr.rect.w > 20) {
        float f = (cr.mouse.x - 6) / (cr.rect.w - 12);
        if (f < 0) f = 0;
        if (f > 1) f = 1;
        bb_ss_seek((long long)(f * dur));
    }
}

/* ------------------------------------------------------------------ style (SS-04/05/06) */
static const char *const FILLS[] = { "#ffffffff", "#ffe27aff", "#111111ff" };
static const char *const ACCENTS[] = { "", "#ff4d6dff", "#00e0a4ff", "#ffd54fff" };
static const char *const ANCHORS[] = { "bottom_center", "center", "top_center" };
static int idx_of(const char *const *a, int n, const char *v) { int i; for (i = 0; i < n; i++) if (v && !strcmp(a[i], v)) return i; return -1; }
static void template_strip(bb_shell *sh, const bb_ss *d) {
    char b[300]; int i;
    cui_row(sh->ui, .gap = 6, .wrap = true, .width = CUI_FILL) {
        for (i = 0; i < d->ntpl; i++) {
            const bb_ss_tpl *t = &d->tpl[i];
            cui_id_scope(sh->ui, t->id) {
                if (cui_button(sh->ui, tpl_name(sh, t), .size = CUI_SIZE_SM, .selected = d->pin_index == i, .variant = d->pin_index == i ? CUI_BUTTON_SECONDARY : CUI_BUTTON_DEFAULT)) bb_ss_set_template(i);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, t->id, d->pin_index == i ? "pinned" : "", d->pin_index == i ? CUI_A11Y_SELECTED : 0);
            }
        }
    }
    if (d->pin_state == BB_PIN_OK && d->pin_index >= 0)
        muted(sh, fmt(b, sizeof b, "%s@%s · sha256 %.12s… · %s", d->pin_id, d->pin_version, d->pin_sha, bb_t(sh, "ss.pinned")));
    else if (d->pin_state == BB_PIN_NOT_FOUND) {
        cui_alert(sh->ui, bb_t(sh, "ss.tpl.not_installed"), .description = fmt(b, sizeof b, "%s@%s — %s", d->pin_id, d->pin_version, bb_t(sh, "ss.tpl.no_substitute")), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_PACKAGE);
    } else if (d->pin_state == BB_PIN_VERIFY) {
        cui_alert(sh->ui, bb_t(sh, "ss.tpl.verify"), .description = fmt(b, sizeof b, "%s@%s — %s", d->pin_id, d->pin_version, bb_t(sh, "ss.tpl.no_substitute")), .tone = CUI_TONE_DANGER, .icon = CUI_ICON_SHIELD);
    }
}
static void style_panel(bb_shell *sh, const bb_ss *d) {
    char b[300]; const bb_ss_tpl *t = d->pin_index >= 0 ? &d->tpl[d->pin_index] : NULL;
    if (g_sv.style_for != (int)d->doc_seq || g_sv.style_edits != d->edits + d->undos + d->redos) {
        g_sv.size = d->font_size_px; g_sv.outline = d->outline_on;
        g_sv.fill_sel = idx_of(FILLS, 3, d->fill); if (g_sv.fill_sel < 0) g_sv.fill_sel = 0;
        g_sv.anchor_sel = idx_of(ANCHORS, 3, d->anchor); if (g_sv.anchor_sel < 0) g_sv.anchor_sel = 0;
        g_sv.active_sel = d->active_color[0] ? idx_of(ACCENTS, 4, d->active_color) : 0; if (g_sv.active_sel < 0) g_sv.active_sel = 0;
        g_sv.emph_sel = d->emph_mode == BB_EMPH_TEMPLATE ? 0 : d->emph_mode == BB_EMPH_OFF ? 1 : 1 + (idx_of(ACCENTS, 4, d->emph_color) > 0 ? idx_of(ACCENTS, 4, d->emph_color) : 1);
        g_sv.style_for = (int)d->doc_seq; g_sv.style_edits = d->edits + d->undos + d->redos;
    }
    bb_panel_begin_id(sh, "ss-style", NULL, NULL);
    cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
        section_title(sh, bb_t(sh, "ss.style"));
        cui_spacer(sh->ui);
        if (cui_link(sh->ui, bb_t(sh, "ss.browse_templates"))) g_sv.templates_open = 1;
    }
    template_strip(sh, d);
    cui_separator(sh->ui);
    section_title(sh, bb_t(sh, "ss.text"));
    {   const char *fills[3], *anchors[3]; int k;
        static const char *const FK[3] = { "ss.fill_white", "ss.fill_yellow", "ss.fill_black" };
        static const char *const AK[3] = { "ss.anchor_bottom", "ss.anchor_center", "ss.anchor_top" };
        for (k = 0; k < 3; k++) { fills[k] = bb_t(sh, FK[k]); anchors[k] = bb_t(sh, AK[k]); }
        cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .direction = CUI_DIRECTION_LTR) {
            cui_number(sh->ui, "ss-size", &g_sv.size, 16, 160, .label = bb_t(sh, "ss.size"), .step = 2, .decimals = 0, .suffix = "px", .width = CUI_FILL);
            {   char v[32]; snprintf(v, sizeof v, "%.0f", g_sv.size); bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "ss.size"), v, CUI_A11Y_FOCUSABLE); }
        }
        cui_select(sh->ui, "ss-fill", fills, 3, &g_sv.fill_sel, .label = bb_t(sh, "ss.colour"), .width = CUI_FILL);
        cui_select(sh->ui, "ss-anchor", anchors, 3, &g_sv.anchor_sel, .label = bb_t(sh, "ss.position"), .width = CUI_FILL);
        { bool o = g_sv.outline != 0; cui_switch(sh->ui, bb_t(sh, "ss.outline"), &o, .disabled = false); g_sv.outline = o; }
        if (cui_button(sh->ui, bb_t(sh, "ss.apply_style"), .size = CUI_SIZE_SM, .disabled = d->busy))
            bb_ss_set_style(g_sv.size, FILLS[g_sv.fill_sel], g_sv.outline, ANCHORS[g_sv.anchor_sel]);
    }
    cui_separator(sh->ui);
    section_title(sh, bb_t(sh, "ss.hl_emphasis"));
    /* SS-04 Active Word: the template's states.active colour parameter; independent of emphasis */
    {   const char *items[4]; int k, sel = g_sv.active_sel;
        static const char *const KK[4] = { "ss.c_template", "ss.c_rose", "ss.c_mint", "ss.c_amber" };
        for (k = 0; k < 4; k++) items[k] = bb_t(sh, KK[k]);
        if (t && t->active_param[0]) {
            if (cui_select(sh->ui, "ss-active", items, 4, &sel, .label = bb_t(sh, "ss.active_word"), .width = CUI_FILL)) { g_sv.active_sel = sel; bb_ss_set_active_color(ACCENTS[sel]); }
            bb_a11y(sh, 0, CUI_A11Y_COMBOBOX, bb_t(sh, "ss.active_word"), items[sel], CUI_A11Y_FOCUSABLE);
            muted(sh, bb_t(sh, "ss.active_desc"));
        } else {
            cui_text(sh->ui, bb_t(sh, "ss.active_word"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT));
            muted(sh, bb_t(sh, !t ? "ss.active_no_template" : t->active_shared ? "ss.active_shared" : t->has_active ? "ss.active_fixed" : "ss.active_none"));
        }
    }
    /* SS-05 Emphasis: Style.highlight absent / null / value (FA: "تأکید" accent terminology, D1) */
    {   const char *items[5]; int k, sel = g_sv.emph_sel;
        static const char *const KK[5] = { "ss.e_template", "ss.e_off", "ss.c_rose", "ss.c_mint", "ss.c_amber" };
        for (k = 0; k < 5; k++) items[k] = bb_t(sh, KK[k]);
        if (cui_select(sh->ui, "ss-emph", items, 5, &sel, .label = bb_t(sh, "ss.emphasis"), .width = CUI_FILL)) {
            g_sv.emph_sel = sel;
            if (sel == 0) bb_ss_set_emphasis(BB_EMPH_TEMPLATE, NULL);
            else if (sel == 1) bb_ss_set_emphasis(BB_EMPH_OFF, NULL);
            else bb_ss_set_emphasis(BB_EMPH_COLOR, ACCENTS[sel - 1]);
        }
        bb_a11y(sh, 0, CUI_A11Y_COMBOBOX, bb_t(sh, "ss.emphasis"), items[sel], CUI_A11Y_FOCUSABLE);
        muted(sh, bb_t(sh, "ss.emphasis_desc"));
    }
    (void)b;
    bb_panel_end(sh);
}

/* ------------------------------------------------------------------ templates tab (SUB-03 surface inside the Studio) */
static void templates_tab(bb_shell *sh, const bb_ss *d) {
    char b[300]; int i;
    bb_panel_begin_id(sh, "ss-catalog", bb_t(sh, "ss.catalog"), NULL);
    if (d->catalog_status == BBF_OK) muted(sh, fmt(b, sizeof b, "bb.tpl.core %s · %d %s · %s", d->tpl_pack_version, d->ntpl, bb_t(sh, "ss.templates"), bb_t(sh, "ss.catalog_verified")));
    else if (d->catalog_status != 0) {
        cui_alert(sh->ui, bb_t(sh, d->catalog_status == BBF_E_VERIFY ? "ss.tpl.verify" : d->catalog_status == BBF_E_NOT_FOUND ? "ss.catalog_missing" : "ss.catalog_failed"),
                  .description = bb_t(sh, bb_ss_status_key(d->catalog_status)), .tone = d->catalog_status == BBF_E_VERIFY ? CUI_TONE_DANGER : CUI_TONE_WARNING, .icon = CUI_ICON_PACKAGE);
    }
    for (i = 0; i < d->ntpl; i++) {
        const bb_ss_tpl *t = &d->tpl[i];
        cui_id_scope(sh->ui, t->id) {
            cui_row(sh->ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .pad = 8, .radius = 8, .bg = bb_c(sh, BB_ROLE_ELEVATED), .border = d->pin_index == i ? 1.5f : 0, .border_color = bb_c(sh, BB_ROLE_ACCENT)) {
                cui_icon(sh->ui, CUI_ICON_LAYERS, 16, bb_c(sh, BB_ROLE_TEXT_SECONDARY));
                cui_column(sh->ui, .gap = 1, .width = CUI_FILL) {
                    cui_text(sh->ui, tpl_name(sh, t), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true);
                    cui_text(sh->ui, fmt(b, sizeof b, "%s@%s · %.16s…", t->id, t->version, t->sha), .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .nowrap = true, .direction = CUI_DIRECTION_LTR);
                }
                cui_badge(sh->ui, t->active_param[0] ? bb_t(sh, "ss.cap_active") : t->active_shared ? bb_t(sh, "ss.cap_active_shared") : t->has_active ? bb_t(sh, "ss.cap_active_fixed") : bb_t(sh, "ss.cap_no_active"),
                          .tone = t->active_param[0] ? CUI_TONE_SUCCESS : CUI_TONE_NEUTRAL);
                if (d->state == BB_SS_READY && cui_button(sh->ui, d->pin_index == i ? bb_t(sh, "ss.in_use") : bb_t(sh, "ss.use"), .size = CUI_SIZE_SM, .disabled = d->pin_index == i))
                    bb_ss_set_template(i);
            }
        }
    }
    cui_row(sh->ui, .gap = 8) { if (cui_button(sh->ui, bb_t(sh, "ss.reload_catalog"), .size = CUI_SIZE_SM, .icon = CUI_ICON_REFRESH_CW)) bb_ss_refresh_catalog(); }
    muted(sh, bb_t(sh, "ss.catalog_note"));
    bb_panel_end(sh);
}

/* ------------------------------------------------------------------ export (SUB-04) */
static void export_tab(bb_shell *sh, const bb_ss *d) {
    static const char *const NAMES[3] = { "SRT", "ASS", "VTT" };
    static const char *const DESC[3] = { "ss.fmt_srt", "ss.fmt_ass", "ss.fmt_vtt" };
    char b[1300]; int f;
    if (d->state != BB_SS_READY) { muted(sh, bb_t(sh, "ss.export_no_project")); return; }
    cui_row(sh->ui, .gap = 14, .width = CUI_FILL, .align = CUI_ALIGN_START, .wrap = true) {
        cui_column(sh->ui, .gap = 12, .width = CUI_GROW(3), .min_width = 420) {
            bb_panel_begin_id(sh, "ss-export", bb_t(sh, "ss.export"), NULL);
            l1_notice(sh, "export");
            if (!g_sv.export_dir[0] && d->export_dir[0]) snprintf(g_sv.export_dir, sizeof g_sv.export_dir, "%s", d->export_dir);
            {   int r = cui_input(sh->ui, "ss-export-dir", g_sv.export_dir, sizeof g_sv.export_dir, .label = bb_t(sh, "ss.export_dir"), .placeholder = bb_t(sh, "ss.export_dir_default"), .width = CUI_FILL);
                bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "ss.export_dir"), g_sv.export_dir, CUI_A11Y_FOCUSABLE);
                if (r & (CUI_CHANGED | CUI_SUBMITTED)) bb_ss_set_export_dir(g_sv.export_dir); }
            for (f = 0; f < BB_FMT_COUNT; f++) {
                cui_id_scope(sh->ui, NAMES[f]) {
                    cui_row(sh->ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .pad = 10, .radius = 8, .bg = bb_c(sh, BB_ROLE_ELEVATED)) {
                        cui_icon(sh->ui, CUI_ICON_FILE_TEXT, 18, bb_c(sh, BB_ROLE_TEXT_SECONDARY));
                        cui_column(sh->ui, .gap = 2, .width = CUI_FILL) {
                            cui_text(sh->ui, NAMES[f], .font = sh->f_semibold, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
                            cui_text(sh->ui, bb_t(sh, DESC[f]), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
                            if (d->exp_status[f] == BBF_OK && d->exp_path[f][0])
                                cui_text(sh->ui, fmt(b, sizeof b, "%d %s · sha256 %.16s… · %s", d->exp_cues[f], bb_t(sh, "ss.cues"), d->exp_sha[f], d->exp_path[f]), .size = 11.5f,
                                         .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL, .direction = CUI_DIRECTION_LTR);
                            else if (d->exp_status[f] != 0 && d->exp_status[f] != BBF_OK) {
                                cui_text(sh->ui, bb_t(sh, bb_ss_status_key(d->exp_status[f])), .size = 12, .color = bb_c(sh, BB_ROLE_ERROR), .width = CUI_FILL);
                            }
                        }
                        if (d->exp_status[f] == BBF_OK && d->exp_path[f][0]) cui_badge(sh->ui, bb_t(sh, "ss.exported"), .tone = CUI_TONE_SUCCESS, .dot = true);
                        if (cui_button(sh->ui, fmt(b, sizeof b, "%s %s", bb_t(sh, "ss.export_as"), NAMES[f]), .size = CUI_SIZE_SM, .icon = CUI_ICON_DOWNLOAD, .disabled = d->busy || d->compose_status != BBF_OK))
                            bb_ss_export(f);
                    }
                }
            }
            bb_panel_end(sh);
        }
        cui_column(sh->ui, .gap = 12, .width = CUI_GROW(2), .min_width = 320) {
            bb_panel_begin_id(sh, "ss-export-review", bb_t(sh, "ss.export_review"), NULL);
            cui_text(sh->ui, fmt(b, sizeof b, "%d %s · %d %s · %s", d->ncues, bb_t(sh, "ss.cues"), d->nwords, bb_t(sh, "ss.words"), d->rtl ? bb_t(sh, "ss.dir_rtl") : bb_t(sh, "ss.dir_ltr")), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
            muted(sh, fmt(b, sizeof b, "%s@%s · %s", d->pin_id, d->pin_version, d->pin_state == BB_PIN_OK ? bb_t(sh, "ss.pinned") : bb_t(sh, "ss.pin_problem")));
            muted(sh, bb_t(sh, "ss.burnin_gated"));
            bb_panel_end(sh);
        }
    }
}

/* ------------------------------------------------------------------ studio (SUB-02) */
static void studio_tab(bb_shell *sh, const bb_ss *d) {
    float cw = (float)sh->width - (sh->st->sidebar_collapsed ? 72.0f : 248.0f) - 52.0f, h;
    int wide = cw >= 1200.0f;
    if (d->state != BB_SS_READY) { muted(sh, bb_t(sh, "ss.export_no_project")); return; }
    h = (float)sh->height - 300.0f;
    if (h < 300) h = 300;
    if (!wide && h > 460) h = 460;
    cui_row(sh->ui, .gap = 14, .width = CUI_FILL, .align = CUI_ALIGN_START) {
        cui_column(sh->ui, .gap = 12, .width = CUI_GROW(wide ? 5 : 6)) {
            transcript_panel(sh, d, h - 120);
            if (!wide) word_inspector(sh, d);
        }
        cui_column(sh->ui, .gap = 8, .width = CUI_GROW(wide ? 4 : 5)) {
            preview_panel(sh, d, h - 60);
            if (!wide) { style_panel(sh, d); analysis_panel(sh, d); }
        }
        if (wide) cui_column(sh->ui, .gap = 0, .width = CUI_PX(330)) {
            cui_scroll(sh->ui, .id = "ss-inspector", .width = CUI_FILL, .height = CUI_PX(h + 40), .gap = 12, .fade_edges = true) {
                word_inspector(sh, d);
                style_panel(sh, d);
                analysis_panel(sh, d);
            }
        }
    }
    timeline(sh, d);
}

/* ------------------------------------------------------------------ page */
void bb_view_subtitles(bb_shell *sh) {
    const bb_ss *d; const bb_location *loc = bb_router_current(&sh->st->router);
    bb_ss_poll(sh->ui, sh->st->svc.host, sh->st->svc.jobs);
    d = bb_ss_get();
    if (bb_ss_pending()) sh->pending_wake = sh->pending_wake > 0 && sh->pending_wake < 0.05f ? sh->pending_wake : 0.05f;
    {   /* the shell's module tabs choose the page: SUB-01 projects, SUB-02 studio (or its template catalog), SUB-04 export */
        const char *id = bb_router_id(loc->index);
        /* a project that became open (import of a file, or the projects list) is shown in the Studio (SUB-02) */
        if (d->state == BB_SS_READY && d->doc_id[0] && strcmp(d->doc_id, g_sv.opened_doc)) {
            bbf_error e; const char *pv[1];
            memset(&e, 0, sizeof e);
            snprintf(g_sv.opened_doc, sizeof g_sv.opened_doc, "%s", d->doc_id);
            pv[0] = d->doc_id;
            if (strcmp(id, "SUB-02")) {
                g_sv.templates_open = 0;
                if (bb_router_navigate_id(&sh->st->router, "SUB-02", pv, 1, &e) == BBF_OK) { loc = bb_router_current(&sh->st->router); id = bb_router_id(loc->index); g_sv.route_seen = loc->index; }
            }
        } else if (d->state != BB_SS_READY) g_sv.opened_doc[0] = 0;
        if (loc->index != g_sv.route_seen) {
            g_sv.route_seen = loc->index;
            if (!strcmp(id, "SUB-02") && loc->nparams > 0 && loc->val[0][0] && strcmp(loc->val[0], d->doc_id) && d->state == BB_SS_LIST) bb_ss_open(loc->val[0]);
        }
        g_sv.tab = !strcmp(id, "SUB-02") ? (g_sv.templates_open ? TAB_TEMPLATES : TAB_STUDIO) : !strcmp(id, "SUB-04") ? TAB_EXPORT : TAB_PROJECTS;
    }
    switch (d->state) {
    case BB_SS_NO_HOST: state_page(sh, CUI_ICON_CPU, bb_t(sh, "ss.nohost.title"), bb_t(sh, "ss.nohost.desc"), NULL, NULL); return;
    case BB_SS_NOT_INSTALLED: {
        int hit = 0;
        state_page(sh, CUI_ICON_PACKAGE, bb_t(sh, "ss.noengine.title"),
                   bb_t(sh, d->install_running ? "ss.busy.install" : d->install_status && d->install_status != BBF_OK ? "ss.install_failed" : "ss.noengine.desc"),
                   d->install_running ? NULL : bb_t(sh, "ss.install_kit"), &hit);
        if (hit) bb_ss_install_engineering();
        return;
    }
    case BB_SS_ENGINE_UNAVAILABLE:
        state_page(sh, CUI_ICON_CIRCLE_ALERT, bb_t(sh, "ss.unavail.title"), bb_t(sh, bb_ss_status_key(d->last_status)), NULL, NULL);
        return;
    case BB_SS_NO_WORKSPACE: state_page(sh, CUI_ICON_FOLDER_OPEN, bb_t(sh, "ss.nows.title"), bb_t(sh, "ss.nows.desc"), NULL, NULL); return;
    default: break;
    }
    header(sh, d);
    if (g_sv.tab == TAB_PROJECTS) projects_tab(sh, d);
    else if (g_sv.tab == TAB_STUDIO) studio_tab(sh, d);
    else if (g_sv.tab == TAB_TEMPLATES) templates_tab(sh, d);
    else export_tab(sh, d);
}
int bb_ss_view_tab(void) { return g_sv.tab; }
void bb_ss_view_set_tab(int tab) { g_sv.templates_open = tab == TAB_TEMPLATES; }
