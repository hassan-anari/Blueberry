/* SUB-01 / SUB-02 / SUB-03 / SUB-04 Subtitle Studio (PH06-SS-I01; compiled only with -DBB_ENG_SUBTITLE_STUDIO=ON).
 *
 * Layout of the owner-approved references (docs/design/layouts/SUB-01..04, variants and min-size renders; R01 design
 * fidelity correction): top bar "Subtitle Studio / Project: name" with revision, undo/redo, Templates and Export; the
 * Projects | Studio | Templates | Export row with the engine status chips; SUB-02 = transcript | 9:16 preview with
 * transport | inspector (Style, Text, Outline, Highlight & emphasis, Position) above a full-width single-source
 * timeline (Video, Cues, Audio). Every value comes from the canonical packaged bb.subtitle engine through the native host
 * (bb_subtitle.c) or from storage. Capabilities this slice does not have (Media: video, audio, waveform, playback,
 * import video; render@1: burned-in export; the optional semantic model) keep their place in the layout and are shown
 * disabled with the reason, never simulated. The transcript keeps its own direction; times, numbers and the timeline
 * stay left-to-right in FA. */
#include "bb_shell_priv.h"
#include "bb_nav.h"
#include "bb_subtitle.h"
#include "bb_present.h"                    /* BB-UX02 shared presentation (PR #109): paths, durations, names */
#include "bb_ui_kit.h"                     /* BB-UX02 shared UI kit: Details, template tiles, inspector sections */
#include "bb_semantic_opt.h"               /* PH06-SEM-ACT01: optional Semantic FP32 module (same card, no module manager) */
#ifdef BB_ENG_MEDIA_WORKFLOW
#include "bb_media.h"                       /* PRV-R04: BB_MA_DEP_* of the shared capability state */
#endif
#if defined(BB_UI_WIN32)
#include <cui/cui_app.h>                   /* PRV-R04: native file dialog (Browse) in the windowed product only */
#endif
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { TAB_PROJECTS = 0, TAB_STUDIO, TAB_TEMPLATES, TAB_EXPORT };
typedef struct ss_view {
    int tab;
    int templates_open;              /* SUB-02 shows the template catalog (Templates tab / Browse templates) */
    int route_seen;                  /* route index the tab was last set from */
    char refused_doc[64];            /* BB-PRODUCT-I02 F1: another item's project this ?cnt route named or left open (closed, not shown) */
    char opened_doc[40];             /* project last brought to the Studio page (import / open land on SUB-02) */
    char import_path[1024];
    char export_dir[1024];
    int left_view;                   /* SUB-02 transcript panel: 0 transcript, 1 cues */
    int narrow_view;                 /* SUB-02 below the three-column width: 0 transcript, 1 inspector (spec: tabs) */
    int detail_tpl;                  /* SUB-03 template shown in the detail pane (-1 the pinned one) */
    /* word editor drafts bound to the word (and the edit count) they were loaded from */
    int draft_for; unsigned draft_edits;
    char text[808];
    double t_start, t_end;           /* seconds */
    /* style drafts */
    int style_for; unsigned style_edits;
    float size; int size_pending;
    int fill_sel, active_sel, emph_sel, anchor_sel, outline;
    unsigned spot_for;               /* doc_seq the SUB-04 spot check was requested for */
    bool det_word, det_style, det_tpl, det_manifest, det_build;   /* Details disclosures (collapsed) */
    bool sec_word;                   /* L5: the Word section collapses */
} ss_view;
static ss_view g_sv = { .tab = TAB_PROJECTS, .route_seen = -1, .draft_for = -1, .style_for = -1, .detail_tpl = -1, .sec_word = true };

static int g_fa;   /* the page is drawn right-to-left this frame (set by bb_view_subtitles) */
/* QF-7: in FA the separator " · " next to Persian digits reads as a zero (U+06F0 is a dot): it becomes the Persian comma */
static void fa_sep(char *b) {
    char *p;
    if (!g_fa) return;
    while ((p = strstr(b, " \xc2\xb7 ")) != NULL) { p[0] = '\xd8'; p[1] = '\x8c'; memmove(p + 2, p + 3, strlen(p + 3) + 1); }   /* " · " -> "، " (same byte count minus one) */
}
static const char *fmt(char *b, size_t n, const char *f, ...) { va_list ap; va_start(ap, f); vsnprintf(b, n, f, ap); va_end(ap); fa_sep(b); return b; }
/* counts follow the user's digit preference (FA: Persian digits by default); times and identities stay Latin */
static const char *nfmt(bb_shell *sh, char *b, size_t n, const char *f, ...) {
    char t[400]; va_list ap; va_start(ap, f); vsnprintf(t, sizeof t, f, ap); va_end(ap);
    fa_sep(t);
    bb_digits(sh->st->locale, sh->st->digits, t, b, n);
    return b;
}
static void section_title(bb_shell *sh, const char *t) { cui_text(sh->ui, t, .font = sh->f_semibold, .size = 15, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true); }
static void muted(bb_shell *sh, const char *t) { cui_text(sh->ui, t, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL); }
static void small(bb_shell *sh, const char *t) { cui_text(sh->ui, t, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL); }
static const char *ts(char *b, size_t n, long long us) {   /* 00:12.600 (tabular) */
    long long ms = us / 1000; int m = (int)(ms / 60000), s = (int)(ms / 1000 % 60), r = (int)(ms % 1000);
    snprintf(b, n, "%02d:%02d.%03d", m, s, r);
    return b;
}
static const char *ts2(char *b, size_t n, long long us) {   /* 00:12.60 (design: centiseconds) */
    long long cs = us / 10000; int m = (int)(cs / 6000), s = (int)(cs / 100 % 60), r = (int)(cs % 100);
    snprintf(b, n, "%02d:%02d.%02d", m, s, r);
    return b;
}
/* I03 C (IB-5): the sidebar / rail is the Shared UX foundation's (bb_shell.c sidebar_collapsed_now: focused editors such as
 * SUB-02 collapse to the rail below 1600 px, the user's expand wins); the Studio only reads the resulting width */
static float content_w(bb_shell *sh) { return (float)sh->width - (sh->st->sidebar_collapsed || (sh->rail_auto && !sh->rail_override) ? 72.0f : 252.0f) - 52.0f; }
/* M3: a path in product text is LTR-isolated (bytes unchanged) */
static const char *path_txt(char *b, size_t n, const char *p) { bb_fmt_path(p ? p : "", b, n); return b; }
static void card_begin(bb_shell *sh, const char *id, float pad) {
    cui_box_begin(sh->ui, &(cui_box){ .id = id, .width = CUI_FILL, .pad = pad, .gap = 10, .bg = bb_c(sh, BB_ROLE_SURFACE), .border = 1,
                                      .border_color = bb_c(sh, BB_ROLE_BORDER), .radius = 12 });
}
static void card_end(bb_shell *sh) { cui_box_end(sh->ui); }
/* an inspector row: label at the start, control filling the rest (mirrors in FA) */
#define LROW(sh, label) for (int _lr = (cui_row_begin((sh)->ui, &(cui_box){ .width = CUI_FILL, .gap = 10, .align = CUI_ALIGN_CENTER }), \
                                        cui_text((sh)->ui, (label), .size = 13, .color = bb_c((sh), BB_ROLE_TEXT_SECONDARY), .width = CUI_PX(96), .nowrap = true), 0); \
                             !_lr; _lr = 1, cui_box_end((sh)->ui))
static void state_page(bb_shell *sh, const char *icon, const char *title, const char *desc, const char *action, int *clicked) {
    cui_box(sh->ui, .width = CUI_FILL, .pad = 40, .bg = bb_c(sh, BB_ROLE_SURFACE), .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .radius = 12) {
        bool hit = cui_empty_state(sh->ui, title, .icon = icon, .description = desc, .action = action);
        if (clicked) *clicked = hit;
    }
}
/* the L1 disclosure (Issue #68 L1, SS-09): Editor and Export, EN and FA */
static void l1_notice(bb_shell *sh, int compact) {
    if (!compact) { cui_alert(sh->ui, bb_t(sh, "ss.l1.title"), .description = bb_t(sh, "ss.l1.text"), .icon = CUI_ICON_INFO, .tone = CUI_TONE_INFO); return; }
    cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_START, .pad = 10, .radius = 8, .bg = bb_c(sh, BB_ROLE_ELEVATED)) {
        cui_icon(sh->ui, CUI_ICON_INFO, 15, bb_c(sh, BB_ROLE_INFO));
        cui_column(sh->ui, .gap = 2, .width = CUI_FILL) {
            cui_text(sh->ui, bb_t(sh, "ss.l1.title"), .font = sh->f_medium, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
            cui_text(sh->ui, bb_t(sh, "ss.l1.text"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        }
    }
}
static const char *tpl_name(bb_shell *sh, const bb_ss_tpl *t) { return bb_rtl(sh) && t->name_fa[0] ? t->name_fa : t->name_en; }
/* M2: a project card names its style by the template's display name, never its package id */
static const char *tpl_display(bb_shell *sh, const bb_ss *d, const char *id) {
    int i; for (i = 0; i < d->ntpl; i++) if (!strcmp(d->tpl[i].id, id)) return tpl_name(sh, &d->tpl[i]);
    return bb_t(sh, "ss.tpl_unknown");
}
static const char *tpl_trait(bb_shell *sh, const bb_ss_tpl *t) {
    return bb_t(sh, t->active_param[0] ? "ss.cap_active" : t->active_shared ? "ss.cap_active_shared" : t->has_active ? "ss.cap_active_fixed" : "ss.cap_no_active");
}
static void gated(bb_shell *sh, const char *key) { cui_badge(sh->ui, bb_t(sh, key), .tone = CUI_TONE_NEUTRAL); }
/* BB-PRODUCT-I02 F1: under ?cnt=<item> only a project bound to that item may name the route (Studio / Export tabs); a
 * project of another item never becomes this item's route */
static int doc_for_route(bb_shell *sh, const bb_ss *d) {
    const char *cnt = bb_router_current(&sh->st->router)->cnt;
    return d->doc_id[0] && (!cnt[0] || !strcmp(d->content_id, cnt));
}
/* BB-PRODUCT-I02 F1: the open project is not shown (header actions, crumbs, tabs) when the route carries an origin item
 * that is not live, or the project is bound to another item */
static int project_hidden(bb_shell *sh, const bb_ss *d) {
    const char *cnt = bb_router_current(&sh->st->router)->cnt;
    if (!cnt[0]) return 0;
    if (bb_nav_resolve(cnt, 0, NULL) != BB_NAV_LIVE) return 1;
    return d->state == BB_SS_READY && strcmp(d->content_id, cnt) != 0;
}
static void open_templates(bb_shell *sh, const bb_ss *d) {
    bbf_error e; const char *pv[1]; int k = doc_for_route(sh, d); memset(&e, 0, sizeof e);
    g_sv.templates_open = 1;
    pv[0] = d->doc_id;
    if (strcmp(bb_router_id(bb_router_current(&sh->st->router)->index), "SUB-02")) bb_nav_go(sh, "SUB-02", k ? pv : NULL, k ? 1 : 0);   /* I01: keeps ?cnt */
}
static void go_route(bb_shell *sh, const bb_ss *d, const char *id) {
    bbf_error e; const char *pv[1]; int k = doc_for_route(sh, d) && strcmp(id, "SUB-01"); memset(&e, 0, sizeof e);
    pv[0] = d->doc_id;
    bb_nav_go(sh, id, k ? pv : NULL, k ? 1 : 0);   /* I01: keeps ?cnt */
}

/* ------------------------------------------------------------------ page context + header actions (I03 C, IB-5) */
/* the page title and its context crumbs are the Shared UX foundation's top bar (bb_shell_context, S-06): the Studio
 * names its context (Projects > project), never draws a title of its own */
static void page_context(bb_shell *sh, const bb_ss *d) {
    bb_crumb c[2]; char nm[220];
    if (d->state != BB_SS_READY || g_sv.tab == TAB_PROJECTS) return;
    bb_display_name(sh->st->locale, BB_NAME_PROJECT, d->title[0] ? d->title : bb_t(sh, "ss.project_prefix"), nm, sizeof nm);
    memset(c, 0, sizeof c);
    c[0].label = bb_t(sh, "ss.tab.projects"); c[0].route = "SUB-01"; c[0].param = NULL;
    c[1].label = nm; c[1].route = NULL; c[1].param = NULL;
    bb_shell_context(sh, c, 2);
}
/* PRV-R04 (PRV-006): SUB-01 Import video is the EXISTING Media import (MEDIA-01 / OV-06: native Browse, consent,
 * fingerprint progress, cancel) attached to this route's content item; its state is the verified package state Media
 * itself uses (runtime + Media engine for import/preview; speech recognition is never required to import). Nothing is
 * loaded to decide it. */
static void video_entry(bb_shell *sh) {
    const char *why = NULL;
#ifdef BB_ENG_MEDIA_WORKFLOW
    bb_media_caps c;
    const char *cnt = bb_router_current(&sh->st->router)->cnt;
    bb_media_caps_get(sh, 0, &c);
    if (!c.known) why = "ss.media_state_unknown";
    else if (!c.import_ok) why = "ss.media_not_ready";
    else if (cnt[0] && bb_nav_resolve(cnt, 0, NULL) != BB_NAV_LIVE) why = "ss.media_item_unusable";
    if (cui_button(sh->ui, bb_t(sh, "ss.import_video"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_UPLOAD, .disabled = why != NULL,
                   .tooltip = bb_t(sh, why ? why : "ss.import_video_tip")) && !why)
        bb_media_open_import(sh, cnt);
#else
    why = "ss.media_not_in_build";
    cui_button(sh->ui, bb_t(sh, "ss.import_video"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_UPLOAD, .disabled = true, .tooltip = bb_t(sh, why));
#endif
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ss.import_video"), why ? bb_t(sh, why) : "", why ? CUI_A11Y_DISABLED : CUI_A11Y_FOCUSABLE);
}
/* header actions of the Studio pages, in the foundation's top bar beside the shared actions (as Content / Calendar) */
int bb_ss_header_actions(bb_shell *sh) {
    const bb_ss *d = bb_ss_get(); char b[400];
    if (!d) return 0;
    if (d->state != BB_SS_READY || g_sv.tab == TAB_PROJECTS || project_hidden(sh, d)) {
        if (g_sv.tab == TAB_PROJECTS) {   /* SUB-01: video/audio through Media; transcripts import in the page */
            video_entry(sh);
            cui_gap(sh->ui, 6);
        }
        return 0;
    }
    cui_row(sh->ui, .gap = 6, .align = CUI_ALIGN_CENTER) {
        if (d->dirty) cui_badge(sh->ui, bb_t(sh, "ss.unsaved"), .tone = CUI_TONE_WARNING, .dot = true);
        else if (d->doc_rev > 0) cui_badge(sh->ui, nfmt(sh, b, sizeof b, "%s %lld · %s", bb_t(sh, "ss.version_n"), d->doc_rev, bb_t(sh, "ss.saved")), .tone = CUI_TONE_NEUTRAL, .icon = CUI_ICON_CIRCLE_CHECK);
        if (d->busy && d->busy_what) cui_badge(sh->ui, bb_t(sh, d->busy_what), .tone = CUI_TONE_INFO, .dot = true);
        if (g_sv.tab == TAB_EXPORT) {
            if (cui_button(sh->ui, bb_t(sh, "ss.back_to_studio"), .variant = CUI_BUTTON_GHOST, .icon = bb_dir_icon(sh, BB_SEM_NAV_BACK))) { g_sv.templates_open = 0; go_route(sh, d, "SUB-02"); }
        } else {
            if (bb_icon_btn(sh, "ss-undo", CUI_ICON_UNDO_2, bb_t(sh, "ss.undo"), "Ctrl Z", !d->can_undo || d->busy, false)) bb_ss_undo();
            if (bb_icon_btn(sh, "ss-redo", CUI_ICON_REDO_2, bb_t(sh, "ss.redo"), "Ctrl Y", !d->can_redo || d->busy, false)) bb_ss_redo();
            if (cui_button(sh->ui, bb_t(sh, "ss.save"), .icon = CUI_ICON_SAVE, .disabled = (!d->dirty && d->doc_rev > 0) || d->save_block_key[0], .shortcut = "Ctrl S",
                           .tooltip = d->save_block_key[0] ? bb_t(sh, d->save_block_key) : NULL)) bb_ss_save();
            if (cui_button(sh->ui, bb_t(sh, "ss.tab.templates"), .icon = CUI_ICON_LAYERS)) open_templates(sh, d);
        }
        if (g_sv.tab != TAB_EXPORT && cui_button(sh->ui, bb_t(sh, "ss.tab.export"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_DOWNLOAD)) { g_sv.templates_open = 0; go_route(sh, d, "SUB-04"); }
        if (cui_shortcut(sh->ui, CUI_MOD_PRIMARY, CUI_KEY_S)) bb_ss_save();
        if (cui_shortcut(sh->ui, CUI_MOD_PRIMARY, CUI_KEY_Z) && d->can_undo) bb_ss_undo();
        if (cui_shortcut(sh->ui, CUI_MOD_PRIMARY, CUI_KEY_Y) && d->can_redo) bb_ss_redo();
        cui_gap(sh->ui, 6);
    }
    return 0;
}

/* ------------------------------------------------------------------ Projects | Studio | Templates | Export + status chips */
static void tab_row(bb_shell *sh, const bb_ss *d) {
    char b[300]; int i, nlow = 0;
    for (i = 0; i < d->nwords; i++) nlow += d->w[i].low;   /* the transcript's own threshold; unknown is never low */
    cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .wrap = true) {
        const char *items[4] = { bb_t(sh, "ss.tab.projects"), bb_t(sh, "ss.tab.studio"), bb_t(sh, "ss.tab.templates"), bb_t(sh, "ss.tab.export") };
        static const char *const icons[4] = { CUI_ICON_FOLDER, CUI_ICON_TYPE, CUI_ICON_LAYERS, CUI_ICON_DOWNLOAD };
        int sel = g_sv.tab, before = sel;
        cui_box(sh->ui, .pad = 4, .radius = 10, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .bg = bb_c(sh, BB_ROLE_SURFACE)) {
            cui_segmented(sh->ui, "ss-tabs", items, 4, &sel, .size = CUI_SIZE_MD, .icons = icons);
        }
        if (sel != before) {
            if (sel == TAB_TEMPLATES) open_templates(sh, d);
            else { g_sv.templates_open = 0; go_route(sh, d, sel == TAB_PROJECTS ? "SUB-01" : sel == TAB_EXPORT ? "SUB-04" : "SUB-02"); }
        }
        cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .wrap = true, .justify = CUI_JUSTIFY_END, .align = CUI_ALIGN_CENTER) {
        if (g_sv.tab == TAB_EXPORT && d->state == BB_SS_READY) {
            cui_badge(sh->ui, nfmt(sh, b, sizeof b, "%s %lld · %s", bb_t(sh, "ss.version_n"), d->doc_rev, d->pin_index >= 0 ? tpl_name(sh, &d->tpl[d->pin_index]) : bb_t(sh, "ss.tpl_unknown")), .tone = CUI_TONE_NEUTRAL);
        } else {
            /* M2: one build chip, only in this engineering configuration; versions and ids live in Details (SUB-01) */
            cui_badge(sh->ui, bb_t(sh, "ss.engineering"), .tone = CUI_TONE_VIOLET);
            if (nlow) cui_badge(sh->ui, nfmt(sh, b, sizeof b, "%d %s", nlow, bb_t(sh, "ss.low_conf_n")), .tone = CUI_TONE_WARNING);
            if (d->conf_unknown) cui_badge(sh->ui, nfmt(sh, b, sizeof b, "%d %s", d->conf_unknown, bb_t(sh, "ss.conf_unknown_n")), .tone = CUI_TONE_NEUTRAL);
        }
        }
    }
}

/* ------------------------------------------------------------------ SUB-01 projects */
static void pkg_row(bb_shell *sh, const char *icon, const char *name, const char *sub, const char *state, int tone) {
    cui_row(sh->ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_START) {
        cui_icon(sh->ui, icon, 16, bb_c(sh, BB_ROLE_TEXT_SECONDARY));
        cui_column(sh->ui, .gap = 1, .width = CUI_FILL) {
            cui_text(sh->ui, name, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
            if (sub) cui_text(sh->ui, sub, .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL, .direction = CUI_DIRECTION_AUTO);
        }
        cui_badge(sh->ui, state, .tone = (cui_tone)tone);
    }
}
static void packages_panel(bb_shell *sh, const bb_ss *d) {
    char b[200];
    card_begin(sh, "ss-packages", 16);
    section_title(sh, bb_t(sh, "ss.packages_title"));
    pkg_row(sh, CUI_ICON_PACKAGE, bb_t(sh, "ss.pkg_renderer"), bb_t(sh, "ss.pkg_renderer_sub"),
            bb_t(sh, d->engine_version[0] ? "ss.installed" : "ss.not_installed"), d->engine_version[0] ? CUI_TONE_SUCCESS : CUI_TONE_WARNING);
    pkg_row(sh, CUI_ICON_LAYERS, bb_t(sh, "ss.pkg_templates"), nfmt(sh, b, sizeof b, "%d %s", d->ntpl, bb_t(sh, "ss.templates")),
            bb_t(sh, d->catalog_status == BBF_OK ? "ss.installed" : "ss.not_installed"), d->catalog_status == BBF_OK ? CUI_TONE_SUCCESS : CUI_TONE_WARNING);
    {   /* PRV-R04 (PRV-006): every row is the registry's verified state, never a fixed label */
        char fv[64]; int fa = bb_ss_pkg_active("font.base", fv, sizeof fv);
        pkg_row(sh, CUI_ICON_TYPE, bb_t(sh, "ss.pkg_fonts"), bb_t(sh, "ss.pkg_fonts_sub"), bb_t(sh, fa == 1 ? "ss.installed" : fa == 0 ? "ss.not_installed" : "ss.state_unknown"),
                fa == 1 ? CUI_TONE_SUCCESS : fa == 0 ? CUI_TONE_WARNING : CUI_TONE_NEUTRAL);
    }
#ifdef BB_ENG_MEDIA_WORKFLOW
    {   bb_media_caps c; const char *mk, *sk, *ssub; int mt, st, manage;
        bb_media_caps_get(sh, 0, &c);
        if (!c.known) { mk = "ss.state_unknown"; mt = CUI_TONE_NEUTRAL; }
        else if (c.import_ok) { mk = "ss.installed"; mt = CUI_TONE_SUCCESS; }
        else if (c.dep_state[0] == BB_MA_DEP_MISSING || c.dep_state[1] == BB_MA_DEP_MISSING) { mk = "ss.not_installed"; mt = CUI_TONE_WARNING; }
        else { mk = "ss.needs_repair"; mt = CUI_TONE_WARNING; }   /* present but not the exact verified, active version */
        pkg_row(sh, CUI_ICON_VIDEO, bb_t(sh, "ss.pkg_media"), bb_t(sh, c.import_ok ? "ss.media_ready_sub" : "ss.media_missing_sub"), bb_t(sh, mk), mt);
        /* installed is not loaded: the engine and the model load only when a transcription is requested */
        ssub = "ss.speech_missing_sub";
        if (!c.known) { sk = "ss.state_unknown"; st = CUI_TONE_NEUTRAL; }
        else if (c.asr_ok && c.models_ok > 0) { sk = "ss.installed"; st = CUI_TONE_SUCCESS; ssub = "ss.speech_ready_sub"; }
        else if (c.asr_ok) { sk = "ss.speech_no_model"; st = CUI_TONE_WARNING; }
        else if (c.dep_state[2] == BB_MA_DEP_MISSING) { sk = "ss.optional_not_installed"; st = CUI_TONE_NEUTRAL; }
        else { sk = "ss.needs_repair"; st = CUI_TONE_WARNING; }
        pkg_row(sh, CUI_ICON_MIC, bb_t(sh, "ss.pkg_speech"), c.asr_ok && c.models_ok > 0 ? nfmt(sh, b, sizeof b, "%d %s", c.models_ok, bb_t(sh, c.models_ok == 1 ? "ss.speech_model_one" : "ss.speech_models_n")) : bb_t(sh, ssub),
                bb_t(sh, sk), st);
        manage = c.known && (!c.import_ok || !c.asr_ok || c.models_ok == 0);
        if (manage && cui_button(sh->ui, bb_t(sh, "ss.manage_packages"), .variant = CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM, .icon = CUI_ICON_PACKAGE)) {
            bbf_error e; memset(&e, 0, sizeof e);
            bb_router_navigate_id(&sh->st->router, "SET-02", NULL, 0, &e);   /* the central Packages & resources (R02) */
        }
    }
#else
    pkg_row(sh, CUI_ICON_VIDEO, bb_t(sh, "ss.pkg_media"), bb_t(sh, "ss.media_not_in_build"), bb_t(sh, "ss.not_available"), CUI_TONE_NEUTRAL);
    pkg_row(sh, CUI_ICON_MIC, bb_t(sh, "ss.pkg_speech"), bb_t(sh, "ss.speech_not_in_build"), bb_t(sh, "ss.not_available"), CUI_TONE_NEUTRAL);
#endif
    cui_separator(sh->ui);
    cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
        cui_text(sh->ui, bb_t(sh, "ss.runs_offline"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        cui_icon(sh->ui, CUI_ICON_CIRCLE_CHECK, 16, bb_c(sh, BB_ROLE_SUCCESS));
    }
    small(sh, bb_t(sh, "ss.semantic_rules_default"));
    if (bb_details_begin(sh, "ss-build-details", &g_sv.det_build)) {   /* M2: identities for support, collapsed */
        bb_details_row(sh, bb_t(sh, "ss.pkg_renderer"), fmt(b, sizeof b, "bb.subtitle %s (subtitle@1)", d->engine_version[0] ? d->engine_version : "-"));
        bb_details_row(sh, bb_t(sh, "ss.pkg_templates"), fmt(b, sizeof b, "bb.tpl.core %s", d->tpl_pack_version[0] ? d->tpl_pack_version : "-"));
        bb_details_row(sh, bb_t(sh, "ss.pkg_fonts"), "font.base");
        bb_details_row(sh, bb_t(sh, "ss.semantic"), bb_t(sh, "ss.rules_private"));
        bb_details_end(sh);
    }
    card_end(sh);
}
/* PH06-SEM-ACT01: the optional module card, below the import card so that neither the packages nor the import card
 * move; its controls stay collapsed until the user opens them (bb_semopt_card) */
static void optional_panel(bb_shell *sh) {
    card_begin(sh, "ss-optional", 16);
    section_title(sh, bb_t(sh, "ss.optional"));
    bb_semopt_card(sh);
    card_end(sh);
}
static void import_panel(bb_shell *sh, const bb_ss *d) {
    card_begin(sh, "ss-import", 16);
    section_title(sh, bb_t(sh, "ss.import"));
    muted(sh, bb_t(sh, "ss.import_desc"));
    cui_input(sh->ui, "ss-import-path", g_sv.import_path, sizeof g_sv.import_path, .label = bb_t(sh, "ss.import_path"), .placeholder = "C:\\captions\\episode.srt", .width = CUI_FILL);
    bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "ss.import_path"), g_sv.import_path, CUI_A11Y_FOCUSABLE);
    cui_row(sh->ui, .gap = 8, .wrap = true) {
        if (cui_button(sh->ui, bb_t(sh, "ss.import_action"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_UPLOAD, .disabled = !g_sv.import_path[0] || d->busy)) bb_ss_import_file(g_sv.import_path);
#if defined(BB_UI_WIN32)
        if (cui_button(sh->ui, bb_t(sh, "ss.import_browse"), .icon = CUI_ICON_FOLDER_OPEN, .disabled = d->busy)) {   /* PRV-R04: native picker */
            char out[1024] = ""; cui_file_dialog_opts fo;
            memset(&fo, 0, sizeof fo);
            fo.kind = CUI_FILE_OPEN; fo.title = bb_t(sh, "ss.import"); fo.filter_name = bb_t(sh, "ss.import_filter"); fo.filter = "srt;json";
            if (cui_app_file_dialog(sh->app, &fo, out, sizeof out) && out[0]) { snprintf(g_sv.import_path, sizeof g_sv.import_path, "%s", out); bb_ss_import_file(out); }
        }
#endif
        {   int smp = bb_ss_sample_available();   /* PRV-R04: the sample ships with the engineering kit only */
            if (cui_button(sh->ui, bb_t(sh, "ss.import_sample"), .icon = CUI_ICON_FILE_TEXT, .disabled = d->busy || !smp, .tooltip = smp ? NULL : bb_t(sh, "ss.reason.sample_missing"))) bb_ss_import_sample();
        }
    }
    small(sh, bb_t(sh, "ss.import_text_only"));
    if (cui_dropped_file_count(sh->ui) > 0) { const char *f = cui_dropped_file(sh->ui, 0); if (f) { snprintf(g_sv.import_path, sizeof g_sv.import_path, "%s", f); bb_ss_import_file(f); } }
    if (d->busy && d->busy_what && !strcmp(d->busy_what, "ss.busy.import")) bb_thinking(sh, bb_t(sh, "ss.busy.import"));
    else if (d->import_status == BBF_OK && d->import_reopened) cui_badge(sh->ui, bb_t(sh, "ss.import_reopened"), .tone = CUI_TONE_SUCCESS, .dot = true);
    else if (d->import_status == BBF_OK && d->import_kind) cui_badge(sh->ui, bb_t(sh, "ss.import_ok"), .tone = CUI_TONE_SUCCESS, .dot = true);
    else if (d->import_status != 0 && d->import_status != BBF_OK) {
        cui_alert(sh->ui, bb_t(sh, "ss.import_failed"), .description = bb_t(sh, d->import_reason_key[0] ? d->import_reason_key : bb_ss_status_key(d->import_status)), .tone = CUI_TONE_DANGER, .icon = CUI_ICON_CIRCLE_ALERT);
        if (d->import_rollback) small(sh, bb_t(sh, d->import_rollback > 0 ? "ss.import_rolled_back" : "ss.import_rollback_unverified"));
        if (d->import_err[0] && bb_details_begin(sh, "ss-import-details", &g_sv.det_word)) { bb_details_row(sh, bb_t(sh, "ss.detail_message"), d->import_err); bb_details_status(sh, d->import_status); bb_details_end(sh); }
    }
    l1_notice(sh, 1);
    card_end(sh);
}
typedef struct well_paint { cui_color bg, line; int mark; } well_paint;
static void well_fn(cui_ctx *ui, cui_rect r, void *user) {   /* the media well of a card: no media in this slice */
    well_paint *p = (well_paint *)user;
    cui_draw_rect(ui, r, CUI_CORNERS(0), p->bg);
    if (p->mark) cui_draw_rect(ui, (cui_rect){ r.x + r.w * 0.5f - 18, r.y + r.h * 0.5f - 12, 36, 24 }, CUI_CORNERS(6), p->line);
}
static void project_card(bb_shell *sh, const bb_ss *d, const bb_ss_proj *r) {
    char b[300], id[48]; well_paint wp;
    snprintf(id, sizeof id, "ssp-%s", r->id);
    wp.bg = bb_c(sh, BB_ROLE_ELEVATED); wp.line = bb_c(sh, BB_ROLE_BORDER); wp.mark = 1;
    cui_id_scope(sh->ui, id) {
        cui_box(sh->ui, .width = CUI_FILL, .gap = 0, .radius = 12, .clip = true, .bg = bb_c(sh, BB_ROLE_SURFACE), .border = !strcmp(r->id, d->doc_id) ? 1.5f : 1,
                .border_color = !strcmp(r->id, d->doc_id) ? bb_c(sh, BB_ROLE_ACCENT) : bb_c(sh, BB_ROLE_BORDER)) {
            cui_canvas_ex(sh->ui, "well", CUI_FILL, CUI_PX(150), well_fn, &wp, sizeof wp, &(cui_canvas_opts){ 0 });
            cui_column(sh->ui, .pad = 12, .gap = 6, .width = CUI_FILL) {
                int open = 0;
                cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .direction = CUI_DIRECTION_AUTO) {
                    /* the card title is the open action (one named control per project) */
                    char nm[220]; bb_display_name(sh->st->locale, BB_NAME_PROJECT, r->title, nm, sizeof nm);
                    open |= cui_button(sh->ui, nm, .variant = CUI_BUTTON_LINK, .color = bb_c(sh, BB_ROLE_TEXT));
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, r->id, 0);
                }
                if (r->words >= 0) cui_text(sh->ui, nfmt(sh, b, sizeof b, "%s %lld · %d %s", bb_t(sh, "ss.version_n"), r->rev, r->words, bb_t(sh, "ss.words")), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .nowrap = true);
                else cui_text(sh->ui, nfmt(sh, b, sizeof b, "%s %lld", bb_t(sh, "ss.version_n"), r->rev), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .nowrap = true);
                cui_row(sh->ui, .gap = 6, .wrap = true, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                    if (r->tpl[0]) cui_badge(sh->ui, tpl_display(sh, d, r->tpl), .tone = CUI_TONE_NEUTRAL, .icon = CUI_ICON_TYPE);
                    /* I03 B: previous engineering records open read-only (never migrated); a project whose source is
                     * incomplete says so before it is opened */
                    if (r->legacy) cui_badge(sh->ui, bb_t(sh, "ss.legacy_badge"), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_LOCK);
                    else if (r->words < 0) cui_badge(sh->ui, bb_t(sh, "ss.source_missing_badge"), .tone = CUI_TONE_DANGER, .icon = CUI_ICON_CIRCLE_ALERT);
                    cui_spacer(sh->ui);
                    open |= cui_button(sh->ui, bb_t(sh, "ss.open"), .size = CUI_SIZE_SM, .icon_right = bb_dir_icon(sh, BB_SEM_NAV_FORWARD));
                }
                if (open) {
                    bbf_error e;
                    (void)e;
                    if (bb_ss_open(r->id) == BBF_OK) { const char *pv[1] = { r->id }; g_sv.tab = TAB_STUDIO; g_sv.templates_open = 0; bb_nav_go(sh, "SUB-02", pv, 1); }
                }
            }
        }
    }
}
static void projects_tab(bb_shell *sh, const bb_ss *d) {
    char b[160]; int i; float cw = content_w(sh); int stack = cw < 1040.0f;   /* spec: the package panel stacks above the grid */
    cui_row(sh->ui, .gap = 16, .width = CUI_FILL, .align = CUI_ALIGN_START, .wrap = stack) {
        cui_column(sh->ui, .gap = 12, .width = stack ? CUI_FILL : CUI_GROW(1), .min_width = 420) {
            cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                int s = 0; const char *items[1]; items[0] = nfmt(sh, b, sizeof b, "%s  %d", bb_t(sh, "ss.projects"), d->nproj);
                cui_segmented(sh->ui, "ss-proj-filter", items, 1, &s, .size = CUI_SIZE_SM);
                cui_spacer(sh->ui);
                if (d->proj_status != BBF_OK && d->proj_status != 0) cui_badge(sh->ui, bb_t(sh, bb_ss_status_key(d->proj_status)), .tone = CUI_TONE_WARNING);
            }
            if (d->open_reason_key[0] && d->state != BB_SS_READY)
                cui_alert(sh->ui, bb_t(sh, "ss.open_refused"), .description = bb_t(sh, d->open_reason_key), .tone = CUI_TONE_DANGER, .icon = CUI_ICON_CIRCLE_ALERT);
            {   /* BB-PRODUCT-I01: opened from a content item, the list is that item's bound projects only */
                const char *cnt = bb_router_current(&sh->st->router)->cnt;
                int shown = 0;
                for (i = 0; i < d->nproj; i++) if (!cnt[0] || !strcmp(d->proj[i].content_id, cnt)) shown++;
                if (!shown) state_page(sh, CUI_ICON_FILE_TEXT, bb_t(sh, "ss.projects"), bb_t(sh, cnt[0] ? "ss.ctx.none" : "ss.projects_none"), NULL, NULL);
                else cui_box(sh->ui, .dir = CUI_GRID, .width = CUI_FILL, .gap = 14, .min_column_width = 250, .columns = 4) {
                    for (i = 0; i < d->nproj; i++) if (!cnt[0] || !strcmp(d->proj[i].content_id, cnt)) project_card(sh, d, &d->proj[i]);
                }
                if (cnt[0]) {
                    if (cui_button(sh->ui, bb_t(sh, "ss.ctx.all"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) {
                        bbf_error e;
                        bb_router_navigate_id(&sh->st->router, "SUB-01", NULL, 0, &e);
                    }
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ss.ctx.all"), "", 0u);
                }
            }
        }
        cui_column(sh->ui, .gap = 12, .width = stack ? CUI_FILL : CUI_PX(340)) {
            packages_panel(sh, d);
            import_panel(sh, d);
            optional_panel(sh);
        }
    }
}

/* I04 (section 4a, P2): the timing quality as the verified source states it (engine.word_timing), or the user's edit */
static const char *timing_label(bb_shell *sh, const bb_ss *d, int edited) {
    if (edited) return bb_t(sh, "ss.timing_edited");
    if (!strcmp(d->word_timing, "native")) return bb_t(sh, "ss.timing_native");
    if (!strcmp(d->word_timing, "token")) return bb_t(sh, "ss.timing_token");
    if (!strcmp(d->word_timing, "ctc")) return bb_t(sh, "ss.timing_ctc");
    if (!strcmp(d->word_timing, "none")) return bb_t(sh, "ss.timing_estimated");
    return bb_t(sh, "ss.timing_unknown");
}
/* I04 (P3): the source the project references, as the producer committed to it (whole recording or a requested range) */
static const char *source_label(bb_shell *sh, const bb_ss *d, char *b, size_t n) {
    char t0[32], t1[32];
    if (!strcmp(d->src_scope, "requested_range") && d->src_extent_start_us >= 0) {
        snprintf(b, n, "%s %s \u2013 %s", bb_t(sh, "ss.src_range"), ts(t0, sizeof t0, d->src_extent_start_us), ts(t1, sizeof t1, d->src_extent_end_us));
        return b;
    }
    return bb_t(sh, d->src_scope[0] ? "ss.src_whole" : "ss.src_unknown");
}
/* ------------------------------------------------------------------ SUB-02 transcript (SS-01/02/03) */
static void word_btn(bb_shell *sh, const bb_ss *d, int i) {
    const bb_ss_word *w = &d->w[i]; char id[32], val[120];
    int emph = w->highlight, ov = w->ov_highlight || w->ov_break, sel = d->sel == i, low = w->low;
    snprintf(id, sizeof id, "ssw-%s", w->id);
    cui_id_scope(sh->ui, id) {
        if (cui_button(sh->ui, w->text, .size = CUI_SIZE_SM, .selected = sel, .variant = sel ? CUI_BUTTON_OUTLINE : CUI_BUTTON_GHOST,
                       .color = emph ? bb_c(sh, BB_ROLE_ACCENT) : low ? bb_c(sh, BB_ROLE_WARNING) : bb_c(sh, BB_ROLE_TEXT), .icon = ov ? CUI_ICON_PENCIL : NULL)) bb_ss_select(i);
        snprintf(val, sizeof val, "%s%s%s%s%s%s", w->id, emph ? " emphasis" : "", ov ? " override" : "", low ? " low-confidence" : "",
                 w->has_conf ? "" : " confidence-unknown", w->timing_edited ? " timing-edited" : "");
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, w->text, val, sel ? CUI_A11Y_SELECTED : 0);
    }
}
static void word_editor(bb_shell *sh, const bb_ss *d) {   /* the selected word: text, timing, manual override (SS-01/02/03) */
    char b[120];
    if (d->sel < 0 || d->sel >= d->nwords) { small(sh, bb_t(sh, "ss.word_none")); return; }
    {   const bb_ss_word *w = &d->w[d->sel]; int r;
        if (g_sv.draft_for != d->sel || g_sv.draft_edits != d->edits + d->undos + d->redos) {
            snprintf(g_sv.text, sizeof g_sv.text, "%s", w->text);
            g_sv.t_start = w->start_us / 1e6; g_sv.t_end = w->end_us / 1e6;
            g_sv.draft_for = d->sel; g_sv.draft_edits = d->edits + d->undos + d->redos;
        }
        {
            r = cui_input(sh->ui, "ss-word-text", g_sv.text, sizeof g_sv.text, .label = bb_t(sh, "ss.word_text"), .width = CUI_FILL, .size = CUI_SIZE_SM);
            bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "ss.word_text"), g_sv.text, CUI_A11Y_FOCUSABLE);
            /* Enter is the same single Apply as the button (QF-4): text and timing drafts together, one undo step */
            if (r & CUI_SUBMITTED) bb_ss_apply_word(d->sel, g_sv.text, (long long)llround(g_sv.t_start * 1e6), (long long)llround(g_sv.t_end * 1e6));
            /* C-4: numbers stay left-to-right in FA; in a narrow inspector (1280 px class) Start and End stack so the
             * three-decimal value is never clipped */
            cui_box(sh->ui, .dir = content_w(sh) < 1300.0f ? CUI_COLUMN : CUI_ROW, .gap = 8, .width = CUI_FILL, .direction = CUI_DIRECTION_LTR) {
                cui_number(sh->ui, "ss-word-start", &g_sv.t_start, 0, 86400, .label = bb_t(sh, "ss.start"), .step = 0.01, .decimals = 3, .suffix = "s", .width = CUI_FILL);
                {   char v[40]; snprintf(v, sizeof v, "%.3f", g_sv.t_start); bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "ss.start"), v, CUI_A11Y_FOCUSABLE); }
                cui_number(sh->ui, "ss-word-end", &g_sv.t_end, 0, 86400, .label = bb_t(sh, "ss.end"), .step = 0.01, .decimals = 3, .suffix = "s", .width = CUI_FILL);
                {   char v[40]; snprintf(v, sizeof v, "%.3f", g_sv.t_end); bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "ss.end"), v, CUI_A11Y_FOCUSABLE); }
            }
        }
        if (d->timing_status == BBF_E_ARG && d->timing_msg_key[0])
            cui_alert(sh->ui, bb_t(sh, "ss.timing.refused"), .description = bb_t(sh, d->timing_msg_key), .tone = CUI_TONE_DANGER, .icon = CUI_ICON_CIRCLE_ALERT);
        cui_row(sh->ui, .gap = 6, .wrap = true, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            if (cui_button(sh->ui, bb_t(sh, "ss.apply_word"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .disabled = d->busy))
                bb_ss_apply_word(d->sel, g_sv.text, (long long)llround(g_sv.t_start * 1e6), (long long)llround(g_sv.t_end * 1e6));
            if (cui_button(sh->ui, bb_t(sh, "ss.revert"), .size = CUI_SIZE_SM)) g_sv.draft_for = -1;
            if (cui_button(sh->ui, bb_t(sh, "ss.delete_word"), .size = CUI_SIZE_SM, .icon = CUI_ICON_TRASH_2, .disabled = d->nwords <= 1)) bb_ss_delete_word(d->sel);
        }
        cui_row(sh->ui, .gap = 6, .wrap = true, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            if (cui_button(sh->ui, bb_t(sh, "ss.ov_emphasise"), .size = CUI_SIZE_SM, .selected = w->ov_highlight && w->ov_highlight_v)) bb_ss_set_override_highlight(d->sel, 1);
            if (cui_button(sh->ui, bb_t(sh, "ss.ov_no_emphasis"), .size = CUI_SIZE_SM, .selected = w->ov_highlight && !w->ov_highlight_v)) bb_ss_set_override_highlight(d->sel, 0);
            if (cui_button(sh->ui, bb_t(sh, "ss.ov_follow_rules"), .size = CUI_SIZE_SM, .disabled = !w->ov_highlight)) bb_ss_set_override_highlight(d->sel, -1);
            if (cui_button(sh->ui, bb_t(sh, "ss.ov_break"), .size = CUI_SIZE_SM, .selected = w->ov_break && w->ov_break_v)) bb_ss_set_override_break(d->sel, w->ov_break && w->ov_break_v ? -1 : 1);
        }
        cui_row(sh->ui, .gap = 6, .wrap = true, .width = CUI_FILL) {
            if (!(w->ov_highlight && !w->ov_highlight_v && !w->highlight))   /* L3: the "No emphasis" button already says it */
                cui_badge(sh->ui, w->highlight ? bb_t(sh, "ss.emphasised") : bb_t(sh, "ss.not_emphasised"), .tone = w->highlight ? CUI_TONE_ACCENT : CUI_TONE_NEUTRAL);
            if (w->ov_highlight) cui_badge(sh->ui, bb_t(sh, "ss.manual_override"), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_PENCIL);
            if (w->ov_highlight && w->rules_highlight != w->ov_highlight_v) cui_badge(sh->ui, w->rules_highlight ? bb_t(sh, "ss.rules_said_yes") : bb_t(sh, "ss.rules_said_no"), .tone = CUI_TONE_NEUTRAL);
            if (w->low) cui_badge(sh->ui, bb_t(sh, "ss.low_conf"), .tone = CUI_TONE_WARNING);
            if (!w->has_conf) cui_badge(sh->ui, bb_t(sh, "ss.conf_unknown"), .tone = CUI_TONE_NEUTRAL);   /* P1: unknown, not low */
            /* P2: the timing shown is what the source says it is; an edit is the user's, never the engine's */
            if (w->timing_edited) cui_badge(sh->ui, bb_t(sh, "ss.timing_edited"), .tone = CUI_TONE_ACCENT, .icon = CUI_ICON_PENCIL);
            else if (!strcmp(d->word_timing, "none")) cui_badge(sh->ui, bb_t(sh, "ss.timing_estimated"), .tone = CUI_TONE_NEUTRAL);
        }
        if (bb_details_begin(sh, "ss-word-details", &g_sv.det_word)) {   /* M2: the word id for support only */
            bb_details_row(sh, bb_t(sh, "ss.word_id"), w->id);
            bb_details_row(sh, bb_t(sh, "ss.start"), ts(b, sizeof b, w->start_us));
            bb_details_row(sh, bb_t(sh, "ss.m_timing"), timing_label(sh, d, w->timing_edited));
            bb_details_row(sh, bb_t(sh, "ss.confidence"), w->has_conf ? fmt(b, sizeof b, "%.2f", w->conf) : bb_t(sh, "ss.conf_unknown"));
            bb_details_end(sh);
        }
    }
}
static void orphan_notes(bb_shell *sh, const bb_ss *d) {
    char b[200]; int i;
    if (d->compose_status != 0 && d->compose_status != BBF_OK)
        cui_alert(sh->ui, bb_t(sh, "ss.compose_failed"), .description = bb_t(sh, bb_ss_status_key(d->compose_status)), .tone = CUI_TONE_DANGER, .icon = CUI_ICON_CIRCLE_ALERT);
    if (d->norphans > 0) {
        cui_alert(sh->ui, bb_t(sh, "ss.orphans_title"), .description = bb_t(sh, "ss.orphans_desc"), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_TRIANGLE_ALERT);
        cui_row(sh->ui, .gap = 6, .wrap = true, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            cui_badge(sh->ui, nfmt(sh, b, sizeof b, "%d %s", d->norphans, bb_t(sh, "ss.n_orphans")), .tone = CUI_TONE_WARNING); (void)i;
            if (cui_button(sh->ui, bb_t(sh, "ss.drop_orphans"), .size = CUI_SIZE_SM, .icon = CUI_ICON_TRASH_2)) bb_ss_drop_orphans();
        }
    }
}
static void analysis_notes(bb_shell *sh, const bb_ss *d) {
    char b[200]; int i, nh = 0, no = 0;
    for (i = 0; i < d->nwords; i++) { nh += d->w[i].highlight; no += d->w[i].ov_highlight || d->w[i].ov_break; }
    cui_row(sh->ui, .gap = 14, .wrap = true, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {   /* legend (design) */
        cui_text(sh->ui, bb_t(sh, "ss.legend_emphasis"), .font = sh->f_semibold, .size = 12, .color = bb_c(sh, BB_ROLE_ACCENT));
        cui_row(sh->ui, .gap = 4, .align = CUI_ALIGN_CENTER) { cui_icon(sh->ui, CUI_ICON_PENCIL, 13, bb_c(sh, BB_ROLE_TEXT_MUTED)); cui_text(sh->ui, bb_t(sh, "ss.legend_override"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED)); }
        cui_text(sh->ui, bb_t(sh, "ss.low_conf"), .size = 12, .color = bb_c(sh, BB_ROLE_WARNING));
        cui_spacer(sh->ui);
        if (d->compose_status == BBF_OK) cui_text(sh->ui, nfmt(sh, b, sizeof b, "%d %s · %d %s · %d %s", nh, bb_t(sh, "ss.n_emphasised"), no, bb_t(sh, "ss.n_overrides"), d->norphans, bb_t(sh, "ss.n_orphans")),
                                                  .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .nowrap = true);
    }
}
static void transcript_panel(bb_shell *sh, const bb_ss *d, float h) {
    char b[64], b2[64]; int c, i;
    cui_box(sh->ui, .id = "ss-transcript", .width = CUI_FILL, .height = CUI_PX(h), .pad = 16, .gap = 10, .bg = bb_c(sh, BB_ROLE_SURFACE), .border = 1,
            .border_color = bb_c(sh, BB_ROLE_BORDER), .radius = 12) {
        cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            const char *items[2] = { bb_t(sh, "ss.transcript"), bb_t(sh, "ss.cues_tab") };
            cui_segmented(sh->ui, "ss-left-view", items, 2, &g_sv.left_view, .size = CUI_SIZE_SM);
            cui_spacer(sh->ui);
            cui_text(sh->ui, nfmt(sh, b, sizeof b, "%d %s · %d %s", d->nwords, bb_t(sh, "ss.words"), d->ncues, bb_t(sh, "ss.cues")), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .nowrap = true);
            if (bb_icon_btn(sh, "ss-reanalyse", CUI_ICON_REFRESH_CW, bb_t(sh, "ss.reanalyse"), NULL, d->busy, false)) bb_ss_reanalyse();
        }
        cui_scroll(sh->ui, .id = "ss-transcript-scroll", .width = CUI_FILL, .height = CUI_FILL, .gap = 4, .fade_edges = true) {
            if (d->ncues == 0) {
                cui_row(sh->ui, .gap = 2, .wrap = true, .width = CUI_FILL, .direction = d->rtl ? CUI_DIRECTION_RTL : CUI_DIRECTION_LTR) {
                    for (i = 0; i < d->nwords; i++) word_btn(sh, d, i);
                }
            }
            for (c = 0; c < d->ncues; c++) {
                const bb_ss_cue *q = &d->cue[c]; int active = d->playhead_us >= q->start_us && d->playhead_us <= q->end_us;
                cui_id_scope(sh->ui, q->id) {
                    cui_row(sh->ui, .gap = 12, .width = CUI_FILL, .align = CUI_ALIGN_START, .pad_x = 10, .pad_y = 8, .radius = 8,
                            .bg = active ? bb_c(sh, BB_ROLE_ELEVATED) : bb_c(sh, BB_ROLE_SURFACE), .border = active ? 1.5f : 0, .border_color = bb_c(sh, BB_ROLE_ACCENT)) {
                        cui_column(sh->ui, .gap = 4, .width = CUI_PX(72)) {   /* times: start bold, end muted (design) */
                            cui_text(sh->ui, ts2(b, sizeof b, q->start_us), .font = sh->f_semibold, .size = 12.5f, .tabular = true, .color = bb_c(sh, BB_ROLE_TEXT), .direction = CUI_DIRECTION_LTR);
                            cui_text(sh->ui, ts2(b2, sizeof b2, q->end_us), .size = 12.5f, .tabular = true, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR);
                        }
                        if (g_sv.left_view == 0) {
                            cui_row(sh->ui, .gap = 0, .wrap = true, .width = CUI_FILL, .direction = q->rtl ? CUI_DIRECTION_RTL : CUI_DIRECTION_LTR) {
                                for (i = q->first; i >= 0 && i < q->first + q->n && i < d->nwords; i++) word_btn(sh, d, i);
                            }
                        } else {
                            cui_text(sh->ui, fmt(b, sizeof b, "%d %s · %.2f s", q->n, bb_t(sh, "ss.words"), (q->end_us - q->start_us) / 1e6), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
                        }
                        cui_text(sh->ui, nfmt(sh, b, sizeof b, "%d", c + 1), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .tabular = true);
                    }
                }
            }
        }
        cui_separator(sh->ui);
        analysis_notes(sh, d);
        l1_notice(sh, 1);
    }
}

/* ------------------------------------------------------------------ SUB-02 preview (SS-07) */
typedef struct pv_paint { uint64_t tex; int w, h; cui_color bg, frame, safe; float aspect; } pv_paint;
static void pv_paint_fn(cui_ctx *ui, cui_rect r, void *user) {
    pv_paint *p = (pv_paint *)user;
    float a = p->aspect > 0 ? p->aspect : 9.0f / 16.0f, w = r.h * a, h = r.h;
    cui_rect fr;
    if (w > r.w) { w = r.w; h = r.w / a; }
    fr = (cui_rect){ r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, w, h };
    cui_draw_rect(ui, r, CUI_CORNERS(12), p->bg);
    cui_draw_rect(ui, fr, CUI_CORNERS(6), p->frame);   /* the frame well (no media in this slice) */
    if (p->tex && p->w > 0 && p->h > 0) cui_draw_image(ui, (cui_texture)p->tex, fr, (cui_rect){ 0, 0, 1, 1 }, CUI_CORNERS(6), CUI_RGB(0xffffff));
}
static void preview_panel(bb_shell *sh, const bb_ss *d, float h) {
    char b[160], b2[64]; pv_paint p;
    memset(&p, 0, sizeof p);
    p.tex = d->pv_tex; p.w = d->pv_w; p.h = d->pv_h;
    p.bg = CUI_RGB(0x121417); p.frame = CUI_RGB(0x2a2e36); p.aspect = d->media_h > 0 ? (float)d->media_w / d->media_h : 9.0f / 16.0f;
    cui_column(sh->ui, .gap = 8, .width = CUI_FILL, .height = CUI_PX(h)) {
        cui_canvas_ex(sh->ui, "ss-preview", CUI_FILL, CUI_FILL, pv_paint_fn, &p, sizeof p, &(cui_canvas_opts){ .focusable = true });
        bb_a11y(sh, 0, CUI_A11Y_IMAGE, bb_t(sh, "ss.preview"), d->pv_sha[0] ? d->pv_sha : "", 0);
        cui_row(sh->ui, .gap = 6, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .wrap = true, .direction = CUI_DIRECTION_LTR) {   /* transport (design) */
            int prev = d->sel > 0 ? d->sel - 1 : 0, next = d->sel + 1 < d->nwords ? d->sel + 1 : d->sel;
            if (bb_icon_btn(sh, "ss-prev", CUI_ICON_SKIP_BACK, bb_t(sh, "ss.prev_word"), NULL, d->nwords == 0, false)) bb_ss_select(prev);
            bb_icon_btn(sh, "ss-play", CUI_ICON_PLAY, bb_t(sh, "ss.play_media"), NULL, true, false);   /* playback needs Media */
            if (bb_icon_btn(sh, "ss-next", CUI_ICON_SKIP_FORWARD, bb_t(sh, "ss.next_word"), NULL, d->nwords == 0, false)) bb_ss_select(next);
            cui_text(sh->ui, fmt(b, sizeof b, "%s / %s", ts2(b2, sizeof b2, d->playhead_us), ts2(b2 + 32, 32, d->duration_us)), .size = 13, .tabular = true, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true);
            cui_spacer(sh->ui);
            cui_badge(sh->ui, d->media_h > 0 && d->media_w > d->media_h ? "16:9" : "9:16", .tone = CUI_TONE_NEUTRAL);
        }
        if (d->pv_doc_seq && d->pv_doc_seq != d->doc_seq) cui_badge(sh->ui, bb_t(sh, "ss.pv.updating"), .tone = CUI_TONE_INFO, .dot = true);
        if (d->preview_status != 0 && d->preview_status != BBF_OK) {
            const char *k = d->preview_status == BBF_E_NOT_FOUND ? "ss.pv.not_found" : d->preview_status == BBF_E_VERIFY ? "ss.pv.verify" :
                            d->preview_status == BBF_E_BUSY ? "ss.pv.busy" : d->preview_status == BBF_E_UNAVAILABLE ? "ss.pv.unavailable" : "ss.pv.failed";
            cui_alert(sh->ui, bb_t(sh, k), .description = bb_t(sh, bb_ss_status_key(d->preview_status)), .icon = CUI_ICON_CIRCLE_ALERT,
                      .tone = d->preview_status == BBF_E_VERIFY ? CUI_TONE_DANGER : CUI_TONE_WARNING);
        }
    }
}

/* ------------------------------------------------------------------ SUB-02 timeline: ruler, Video, Cues, Audio (LTR in FA) */
typedef struct tl_paint {
    int n; float x0[64], x1[64]; int sel_cue; float ph, dur_s; float label_w;
    cui_color track, cue, cue_sel, cue_border, line, tick, gated;
} tl_paint;
static void tl_paint_fn(cui_ctx *ui, cui_rect r, void *user) {
    tl_paint *p = (tl_paint *)user; int i; float x0 = r.x, w = r.w, rowh = (r.h - 28) / 3.0f, y;
    /* ruler ticks every quarter of the duration */
    for (i = 0; i <= 8; i++) cui_draw_rect(ui, (cui_rect){ x0 + w * i / 8.0f, r.y + 18, 1, 6 }, CUI_CORNERS(0), p->tick);
    y = r.y + 28;
    cui_draw_rect(ui, (cui_rect){ x0, y + 4, w, rowh - 8 }, CUI_CORNERS(6), p->gated);                 /* Video: Media */
    cui_draw_rect(ui, (cui_rect){ x0, y + rowh + 4, w, rowh - 8 }, CUI_CORNERS(6), p->track);          /* Cues */
    for (i = 0; i < p->n; i++) {
        cui_rect c = { x0 + p->x0[i] * w + 1, y + rowh + 7, (p->x1[i] - p->x0[i]) * w - 2, rowh - 14 };
        if (c.w < 3) c.w = 3;
        cui_draw_rect(ui, c, CUI_CORNERS(5), i == p->sel_cue ? p->cue_sel : p->cue);
    }
    cui_draw_rect(ui, (cui_rect){ x0, y + 2 * rowh + 4, w, rowh - 8 }, CUI_CORNERS(6), p->gated);      /* Audio: Media */
    cui_draw_rect(ui, (cui_rect){ x0 + p->ph * w - 1, r.y + 14, 2, r.h - 14 }, CUI_CORNERS(1), p->line);
    cui_draw_rect(ui, (cui_rect){ x0 + p->ph * w - 5, r.y + 10, 10, 10 }, CUI_CORNERS(3), p->line);
}
static void timeline(bb_shell *sh, const bb_ss *d, float h) {
    tl_paint p; cui_canvas_result cr; int i, sc = -1; float dur = d->duration_us > 0 ? (float)d->duration_us : 1.0f, rowh = (h - 32 - 28) / 3.0f;
    char b[64];
    memset(&p, 0, sizeof p);
    for (i = 0; i < d->ncues && p.n < 64; i++) {
        p.x0[p.n] = (float)d->cue[i].start_us / dur; p.x1[p.n] = (float)d->cue[i].end_us / dur;
        if (d->playhead_us >= d->cue[i].start_us && d->playhead_us <= d->cue[i].end_us) sc = p.n;
        p.n++;
    }
    p.sel_cue = sc; p.ph = (float)d->playhead_us / dur; p.dur_s = dur / 1e6f;
    p.track = bb_c(sh, BB_ROLE_ELEVATED); p.cue = bb_c(sh, BB_ROLE_BORDER); p.cue_sel = bb_c(sh, BB_ROLE_ACCENT); p.line = bb_c(sh, BB_ROLE_TEXT);
    p.tick = bb_c(sh, BB_ROLE_TEXT_MUTED); p.gated = bb_c(sh, BB_ROLE_ELEVATED);
    cui_box(sh->ui, .id = "ss-timeline-card", .width = CUI_FILL, .height = CUI_PX(h), .pad = 16, .gap = 0, .bg = bb_c(sh, BB_ROLE_SURFACE), .border = 1,
            .border_color = bb_c(sh, BB_ROLE_BORDER), .radius = 12, .direction = CUI_DIRECTION_LTR) {   /* the time axis stays left-to-right in RTL (spec) */
        cui_row(sh->ui, .gap = 12, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_START) {
            cui_column(sh->ui, .gap = 0, .width = CUI_PX(76)) {   /* track labels */
                static const char *const K[3] = { "ss.track_video", "ss.track_cues", "ss.track_audio" };
                static const char *const I[3] = { CUI_ICON_VIDEO, CUI_ICON_TYPE, CUI_ICON_AUDIO_LINES };
                int k;
                cui_gap(sh->ui, 28);
                for (k = 0; k < 3; k++) cui_row(sh->ui, .gap = 6, .height = CUI_PX(rowh), .align = CUI_ALIGN_CENTER, .direction = bb_rtl(sh) ? CUI_DIRECTION_RTL : CUI_DIRECTION_LTR) {
                    cui_icon(sh->ui, I[k], 14, bb_c(sh, BB_ROLE_TEXT_MUTED));
                    cui_text(sh->ui, bb_t(sh, K[k]), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .nowrap = true);
                }
            }
            cui_box(sh->ui, .dir = CUI_STACK, .width = CUI_FILL, .height = CUI_FILL) {
                cr = cui_canvas_ex(sh->ui, "ss-timeline", CUI_FILL, CUI_FILL, tl_paint_fn, &p, sizeof p, &(cui_canvas_opts){ .focusable = true });
                bb_a11y(sh, 0, CUI_A11Y_SLIDER, bb_t(sh, "ss.timeline"), ts(b, sizeof b, d->playhead_us), CUI_A11Y_FOCUSABLE);
                cui_column(sh->ui, .width = CUI_FILL, .gap = 0) {
                    cui_row(sh->ui, .width = CUI_FILL, .height = CUI_PX(18), .justify = CUI_JUSTIFY_BETWEEN) {   /* ruler labels */
                        int k; for (k = 0; k <= 4; k++) cui_text(sh->ui, ts2(b, sizeof b, (long long)(dur * k / 4)), .size = 11.5f, .tabular = true, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .nowrap = true);
                    }
                    cui_gap(sh->ui, 10);
                    cui_row(sh->ui, .height = CUI_PX(rowh), .pad_x = 12, .align = CUI_ALIGN_CENTER, .direction = bb_rtl(sh) ? CUI_DIRECTION_RTL : CUI_DIRECTION_LTR) {
                        cui_text(sh->ui, bb_t(sh, "ss.no_video_track"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .nowrap = true);
                    }
                    cui_gap(sh->ui, rowh);
                    cui_row(sh->ui, .height = CUI_PX(rowh), .pad_x = 12, .align = CUI_ALIGN_CENTER, .direction = bb_rtl(sh) ? CUI_DIRECTION_RTL : CUI_DIRECTION_LTR) {
                        cui_text(sh->ui, bb_t(sh, "ss.no_audio_track"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .nowrap = true);
                    }
                }
            }
        }
    }
    if (cr.clicked && cr.rect.w > 20) {
        float f = (cr.mouse.x) / (cr.rect.w);
        if (f < 0) f = 0;
        if (f > 1) f = 1;
        bb_ss_seek((long long)(f * dur));
    }
}

/* ------------------------------------------------------------------ SUB-02 inspector (SS-04/05/06) */
/* fill choices: the template's own fill first (M5), then fixed colours */
static const char *const FILLS[] = { "", "#ffffffff", "#ffe27aff", "#111111ff" };
static const char *const ACCENTS[] = { "", "#ff4d6dff", "#00e0a4ff", "#ffd54fff" };
static const char *const ANCHORS[] = { "bottom_center", "center", "top_center" };
static int idx_of(const char *const *a, int n, const char *v) { int i; for (i = 0; i < n; i++) if (v && !strcmp(a[i], v)) return i; return -1; }
static void insp_section(bb_shell *sh, const char *title) {
    cui_separator(sh->ui);
    cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .pad_top = 4) {
        section_title(sh, title);
        cui_spacer(sh->ui);
        cui_icon(sh->ui, CUI_ICON_CHEVRON_UP, 14, bb_c(sh, BB_ROLE_TEXT_MUTED));
    }
}
/* M1: the inspector picker shows the engine's own cached sample frame and the full name on up to two lines (2 columns);
 * a name is never cut to one word. The accessible name is the display name; the template id is its value. */
typedef struct tpv_paint { uint64_t tex; cui_color bg; } tpv_paint;
static void tpv_fn(cui_ctx *ui, cui_rect r, void *user) {
    tpv_paint *p = (tpv_paint *)user;
    cui_draw_rect(ui, r, CUI_CORNERS(8), p->bg);
    if (p->tex) cui_draw_image(ui, (cui_texture)p->tex, r, (cui_rect){ 0, 0, 1, 1 }, CUI_CORNERS(8), CUI_RGB(0xffffff));
}
static void tpl_tile(bb_shell *sh, const bb_ss *d, int i) {
    const bb_ss_tpl *t = &d->tpl[i]; int pinned = d->pin_index == i; tpv_paint p; bool hit;
    p.tex = bb_ss_tpl_preview(i); p.bg = CUI_RGB(0x1d2026);
    cui_id_scope(sh->ui, t->id) {
        /* QD-1: the card is the ONLY interactive node of the tile. The sample frame is a plain (non-interactive) box +
         * image: the I02 cui_canvas_ex frame was always interactive (CUI_IF_DRAG), so the pointer's hit-test resolved a
         * click at the tile's centre to the frame and the card never saw it (QA02 Q050). Keyboard: the card is focusable
         * (Tab, Enter/Space). The accessible node is annotated by the card's own id, never id 0 (= last widget). */
        cui_id card = cui_make_id(sh->ui, "tile");
        hit = cui_card_begin(sh->ui, &(cui_card_opts){ .id = "tile", .width = CUI_FILL, .pad = 6, .gap = 6, .hoverable = true, .selected = pinned });
        cui_box(sh->ui, .width = CUI_FILL, .height = CUI_PX(118), .radius = 8, .clip = true, .bg = p.bg) {
            if (p.tex) cui_image(sh->ui, (cui_texture)p.tex, .width = CUI_FILL, .height = CUI_FILL, .radius = 8);
        }
        cui_text(sh->ui, tpl_name(sh, t), .font = sh->f_medium, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);   /* wraps: never cut */
        if (bb_ss_tpl_preview_status(i) == BBF_E_UNSUPPORTED) cui_text(sh->ui, bb_t(sh, "ss.tpl_unsupported"), .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
        cui_card_end(sh->ui);
        if (hit) bb_ss_set_template(i);   /* exactly the template this tile displays (index i of the verified catalog) */
        bb_a11y(sh, card, CUI_A11Y_BUTTON, tpl_name(sh, t), t->id, pinned ? CUI_A11Y_SELECTED : 0);
    }
}
static void pin_status(bb_shell *sh, const bb_ss *d) {
    char b[300];
    if (d->pin_state == BB_PIN_OK && d->pin_index >= 0)
        small(sh, fmt(b, sizeof b, "%s · %s", tpl_name(sh, &d->tpl[d->pin_index]), bb_t(sh, "ss.pinned")));
    else if (d->pin_state == BB_PIN_NOT_FOUND)
        cui_alert(sh->ui, bb_t(sh, "ss.tpl.not_installed"), .description = bb_t(sh, "ss.tpl.no_substitute"), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_PACKAGE);
    else if (d->pin_state == BB_PIN_VERIFY)
        cui_alert(sh->ui, bb_t(sh, "ss.tpl.verify"), .description = bb_t(sh, "ss.tpl.no_substitute"), .tone = CUI_TONE_DANGER, .icon = CUI_ICON_SHIELD);
    if (d->pin_id[0] && bb_details_begin(sh, "ss-style-details", &g_sv.det_style)) {   /* M2: the exact pin for support */
        bb_details_row(sh, bb_t(sh, "ss.m_template"), fmt(b, sizeof b, "%s %s", d->pin_id, d->pin_version));
        bb_details_row(sh, "SHA-256", d->pin_sha);
        bb_details_end(sh);
    }
}
static void inspector(bb_shell *sh, const bb_ss *d, float h) {
    const bb_ss_tpl *t = d->pin_index >= 0 ? &d->tpl[d->pin_index] : NULL; int i, shown = 0;
    if (g_sv.style_for != (int)d->doc_seq || g_sv.style_edits != d->edits + d->undos + d->redos) {
        g_sv.size = (float)d->font_size_px; g_sv.outline = d->outline_on;
        g_sv.fill_sel = t && !strcmp(d->fill, t->def_fill) ? 0 : idx_of(FILLS, 4, d->fill); if (g_sv.fill_sel < 0) g_sv.fill_sel = 0;
        g_sv.anchor_sel = idx_of(ANCHORS, 3, d->anchor); if (g_sv.anchor_sel < 0) g_sv.anchor_sel = 0;
        g_sv.active_sel = d->active_color[0] ? idx_of(ACCENTS, 4, d->active_color) : 0; if (g_sv.active_sel < 0) g_sv.active_sel = 0;
        g_sv.emph_sel = d->emph_mode == BB_EMPH_TEMPLATE ? 0 : d->emph_mode == BB_EMPH_OFF ? 1 : 1 + (idx_of(ACCENTS, 4, d->emph_color) > 0 ? idx_of(ACCENTS, 4, d->emph_color) : 1);
        g_sv.style_for = (int)d->doc_seq; g_sv.style_edits = d->edits + d->undos + d->redos; g_sv.size_pending = 0;
    }
    cui_box(sh->ui, .id = "ss-inspector-card", .width = CUI_FILL, .height = CUI_PX(h), .bg = bb_c(sh, BB_ROLE_SURFACE), .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .radius = 12) {
        cui_scroll(sh->ui, .id = "ss-inspector", .width = CUI_FILL, .height = CUI_FILL, .pad = 16, .gap = 12, .fade_edges = true) {
            /* the selected word (SS-01/02/03); L5: collapsible so Style stays above the fold */
            cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                section_title(sh, bb_t(sh, "ss.word"));
                cui_spacer(sh->ui);
                if (bb_icon_btn(sh, "ss-word-toggle", g_sv.sec_word ? CUI_ICON_CHEVRON_UP : CUI_ICON_CHEVRON_DOWN, bb_t(sh, g_sv.sec_word ? "kit.section_collapse" : "kit.section_expand"), NULL, false, false))
                    g_sv.sec_word = !g_sv.sec_word;
            }
            if (g_sv.sec_word) word_editor(sh, d);
            orphan_notes(sh, d);
            cui_separator(sh->ui);
            /* Style: template tiles of the installed catalog (exact version + hash pin), rendered samples (M1) */
            cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                section_title(sh, bb_t(sh, "ss.style"));
                cui_spacer(sh->ui);
                if (cui_button(sh->ui, bb_t(sh, "ss.browse_templates"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon_right = bb_dir_icon(sh, BB_SEM_NAV_FORWARD))) g_sv.templates_open = 1;
            }
            cui_box(sh->ui, .dir = CUI_GRID, .width = CUI_FILL, .gap = 8, .columns = 2) {
                if (d->pin_index >= 0) { tpl_tile(sh, d, d->pin_index); shown++; }
                for (i = 0; i < d->ntpl && shown < 4; i++) if (i != d->pin_index) { tpl_tile(sh, d, i); shown++; }
            }
            pin_status(sh, d);
            /* Text (QF-5: each control changes only its own property) */
            insp_section(sh, bb_t(sh, "ss.text"));
            LROW(sh, bb_t(sh, "ss.size")) {
                /* step 1: a template-derived size (e.g. 119 px) is a value of the slider, so drawing it never "changes" it (a
                 * snapped value would have recorded an edit nobody made) */
                if (cui_slider(sh->ui, "", &g_sv.size, 16, 160, .step = 1, .show_value = true, .width = CUI_FILL) && fabsf(g_sv.size - (float)d->font_size_px) >= 0.5f) g_sv.size_pending = 1;
                {   char v[32]; snprintf(v, sizeof v, "%.0f", g_sv.size); bb_a11y(sh, 0, CUI_A11Y_SLIDER, bb_t(sh, "ss.size"), v, CUI_A11Y_FOCUSABLE); }
            }
            if (g_sv.size_pending && !cui_mouse_down(sh->ui, CUI_MOUSE_LEFT) && !d->busy) { g_sv.size_pending = 0; bb_ss_set_font_size(g_sv.size); }   /* on release */
            LROW(sh, bb_t(sh, "ss.colour")) {
                static const char *const FK[4] = { "ss.fill_template", "ss.fill_white", "ss.fill_yellow", "ss.fill_black" };
                const char *fills[4]; int k, sel = g_sv.fill_sel;
                for (k = 0; k < 4; k++) fills[k] = bb_t(sh, FK[k]);
                if (cui_select(sh->ui, "ss-fill", fills, 4, &sel, .width = CUI_FILL) && sel != g_sv.fill_sel) {
                    g_sv.fill_sel = sel;
                    bb_ss_set_fill(sel == 0 ? (t && t->def_fill[0] ? t->def_fill : "#ffffffff") : FILLS[sel]);
                }
                bb_a11y(sh, 0, CUI_A11Y_COMBOBOX, bb_t(sh, "ss.colour"), fills[g_sv.fill_sel], CUI_A11Y_FOCUSABLE);
            }
            /* Outline, shadow & box */
            insp_section(sh, bb_t(sh, "ss.outline_box"));
            LROW(sh, bb_t(sh, "ss.outline")) {
                bool o = g_sv.outline != 0;
                if (cui_switch(sh->ui, "", &o, .disabled = false) && (int)o != g_sv.outline) { g_sv.outline = o; bb_ss_set_outline(o); }
                bb_a11y(sh, 0, CUI_A11Y_CHECKBOX, bb_t(sh, "ss.outline"), o ? "on" : "off", CUI_A11Y_FOCUSABLE);
            }
            /* Highlight & emphasis: Active Word (SS-04) and Semantic Emphasis (SS-05) are independent controls */
            insp_section(sh, bb_t(sh, "ss.hl_emphasis"));
            {   const char *items[4]; int k, sel = g_sv.active_sel;
                static const char *const KK[4] = { "ss.c_template", "ss.c_rose", "ss.c_mint", "ss.c_amber" };
                for (k = 0; k < 4; k++) items[k] = bb_t(sh, KK[k]);
                LROW(sh, bb_t(sh, "ss.active_word")) {
                    if (t && t->active_param[0]) {
                        if (cui_select(sh->ui, "ss-active", items, 4, &sel, .width = CUI_FILL)) { g_sv.active_sel = sel; bb_ss_set_active_color(ACCENTS[sel]); }
                        bb_a11y(sh, 0, CUI_A11Y_COMBOBOX, bb_t(sh, "ss.active_word"), items[sel], CUI_A11Y_FOCUSABLE);
                    } else cui_badge(sh->ui, bb_t(sh, "ss.not_available"), .tone = CUI_TONE_NEUTRAL);
                }
                if (t && t->active_param[0]) small(sh, bb_t(sh, "ss.active_desc"));
                else small(sh, bb_t(sh, !t ? "ss.active_no_template" : t->active_shared ? "ss.active_shared" : t->has_active ? "ss.active_fixed" : "ss.active_none"));
            }
            LROW(sh, bb_t(sh, "ss.emphasis_by")) {
                /* PH06-SEM-ACT01: the FP32 model is offered only when installed AND opted in (or already chosen in the
                 * document); choosing it is an explicit request that is never routed to Rules */
                const char *items[3]; int n = (bb_semopt_fp32_selectable() || d->provider_model) ? 3 : 2;
                int seg = d->provider_model ? 2 : d->provider_rules ? 0 : 1, before = seg;
                items[0] = bb_t(sh, "ss.provider_rules_manual"); items[1] = bb_t(sh, "ss.provider_off"); items[2] = bb_t(sh, "sem.provider_fp32");
                if (cui_select(sh->ui, "ss-provider", items, n, &seg, .width = CUI_FILL) && seg != before) {
                    bb_ss_set_provider(seg == 2 ? "model" : seg == 0 ? "rules" : "off");
                    if (seg == 2) bb_semopt_request_fp32(sh);
                }
                bb_a11y(sh, 0, CUI_A11Y_COMBOBOX, bb_t(sh, "ss.emphasis_by"), items[seg], CUI_A11Y_FOCUSABLE);
            }
            {   const char *items[5]; int k, sel = g_sv.emph_sel;
                static const char *const KK[5] = { "ss.e_template", "ss.e_off", "ss.c_rose", "ss.c_mint", "ss.c_amber" };
                for (k = 0; k < 5; k++) items[k] = bb_t(sh, KK[k]);
                LROW(sh, bb_t(sh, "ss.emphasis")) {
                    if (cui_select(sh->ui, "ss-emph", items, 5, &sel, .width = CUI_FILL)) {
                        g_sv.emph_sel = sel;
                        if (sel == 0) bb_ss_set_emphasis(BB_EMPH_TEMPLATE, NULL);
                        else if (sel == 1) bb_ss_set_emphasis(BB_EMPH_OFF, NULL);
                        else bb_ss_set_emphasis(BB_EMPH_COLOR, ACCENTS[sel - 1]);
                    }
                    bb_a11y(sh, 0, CUI_A11Y_COMBOBOX, bb_t(sh, "ss.emphasis"), items[sel], CUI_A11Y_FOCUSABLE);
                }
                small(sh, bb_t(sh, "ss.emphasis_desc"));
            }
            cui_row(sh->ui, .gap = 8, .align = CUI_ALIGN_CENTER, .width = CUI_FILL, .pad = 10, .radius = 8, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER)) {
                cui_icon(sh->ui, CUI_ICON_SPARKLES, 16, bb_c(sh, BB_ROLE_TEXT_MUTED));
                cui_column(sh->ui, .gap = 1, .width = CUI_FILL) {
                    cui_text(sh->ui, bb_t(sh, "ss.model_title"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
                    cui_text(sh->ui, bb_t(sh, "ss.model_unavailable"), .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
                }
                cui_button(sh->ui, bb_t(sh, "ss.not_available"), .size = CUI_SIZE_SM, .disabled = true);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ss.model_title"), "UNAVAILABLE", 0);
            }
            /* Position */
            insp_section(sh, bb_t(sh, "ss.position"));
            LROW(sh, bb_t(sh, "ss.anchor")) {
                static const char *const AK[3] = { "ss.anchor_bottom", "ss.anchor_center", "ss.anchor_top" };
                const char *anchors[3]; int k, sel = g_sv.anchor_sel;
                for (k = 0; k < 3; k++) anchors[k] = bb_t(sh, AK[k]);
                if (cui_select(sh->ui, "ss-anchor", anchors, 3, &sel, .width = CUI_FILL) && sel != g_sv.anchor_sel) { g_sv.anchor_sel = sel; bb_ss_set_anchor(ANCHORS[sel]); }
                bb_a11y(sh, 0, CUI_A11Y_COMBOBOX, bb_t(sh, "ss.position"), anchors[g_sv.anchor_sel], CUI_A11Y_FOCUSABLE);
            }
        }
    }
}

/* ------------------------------------------------------------------ SUB-03 template catalog (installed bb.tpl.core) */
/* SUB-03 card: the shared template tile (BB-UX02 bb_template_tile) with the engine's cached sample frame (O3 follow-up),
 * the display name and one human trait; ids, versions and hashes are in the detail pane's Details (M2) */
static void tpl_card(bb_shell *sh, const bb_ss *d, int i) {
    const bb_ss_tpl *t = &d->tpl[i]; const char *traits[1]; bb_template_tile_opts o;
    memset(&o, 0, sizeof o);
    traits[0] = bb_ss_tpl_preview_status(i) == BBF_E_UNSUPPORTED ? bb_t(sh, "ss.tpl_unsupported") : tpl_trait(sh, t);
    o.name = tpl_name(sh, t); o.preview = (cui_texture)bb_ss_tpl_preview(i); o.traits = traits; o.ntraits = 1;
    o.in_use = d->pin_index == i; o.selected = g_sv.detail_tpl == i || (g_sv.detail_tpl < 0 && d->pin_index == i); o.width = 200;
    if (bb_template_tile(sh, t->id, &o)) g_sv.detail_tpl = i;
}
static void tpl_detail(bb_shell *sh, const bb_ss *d) {
    int i = g_sv.detail_tpl >= 0 && g_sv.detail_tpl < d->ntpl ? g_sv.detail_tpl : d->pin_index; char b[200];
    card_begin(sh, "ss-tpl-detail", 18);
    if (i < 0 || i >= d->ntpl) { muted(sh, bb_t(sh, "ss.active_no_template")); card_end(sh); return; }
    {   const bb_ss_tpl *t = &d->tpl[i];
        cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            cui_text(sh->ui, tpl_name(sh, t), .font = sh->f_semibold, .size = 17, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true, .width = CUI_FILL);
            if (d->pin_index == i) cui_badge(sh->ui, bb_t(sh, "ss.in_use"), .tone = CUI_TONE_ACCENT);
        }
        {   tpv_paint p; p.tex = bb_ss_tpl_preview(i); p.bg = CUI_RGB(0x1d2026);
            cui_row(sh->ui, .width = CUI_FILL, .justify = CUI_JUSTIFY_CENTER) cui_canvas_ex(sh->ui, "detail-frame", CUI_PX(162), CUI_PX(288), tpv_fn, &p, sizeof p, &(cui_canvas_opts){ 0 }); }
        muted(sh, bb_rtl(sh) && t->desc_fa[0] ? t->desc_fa : t->desc_en);
        small(sh, bb_t(sh, "ss.catalog_verified"));
        LROW(sh, bb_t(sh, "ss.active_word")) cui_text(sh->ui, t->active_param[0] ? bb_t(sh, "ss.cap_active") : t->active_shared ? bb_t(sh, "ss.cap_active_shared") : t->has_active ? bb_t(sh, "ss.cap_active_fixed") : bb_t(sh, "ss.cap_no_active"),
                                                    .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
        small(sh, bb_t(sh, "ss.catalog_note"));
        if (bb_details_begin(sh, "ss-tpl-details", &g_sv.det_tpl)) {
            bb_details_row(sh, bb_t(sh, "ss.m_template"), t->id);
            bb_details_row(sh, bb_t(sh, "ss.version"), t->version);
            bb_details_row(sh, "SHA-256", t->sha);
            bb_details_row(sh, bb_t(sh, "ss.pkg_templates"), fmt(b, sizeof b, "bb.tpl.core %s", d->tpl_pack_version));
            bb_details_end(sh);
        }
        cui_spacer(sh->ui);
        if (d->state == BB_SS_READY && cui_button(sh->ui, d->pin_index == i ? bb_t(sh, "ss.in_use") : bb_t(sh, "ss.use"), .variant = CUI_BUTTON_PRIMARY, .disabled = d->pin_index == i, .full_width = true))
            bb_ss_set_template(i);
    }
    card_end(sh);
}
static void templates_tab(bb_shell *sh, const bb_ss *d) {
    char b[300]; int i; float cw = content_w(sh); int sheet = cw < 1100.0f;
    cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .wrap = true) {
        section_title(sh, bb_t(sh, "ss.catalog"));
        if (d->catalog_status == BBF_OK) cui_text(sh->ui, nfmt(sh, b, sizeof b, "%d %s", d->ntpl, bb_t(sh, "ss.templates")), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .nowrap = true);
        cui_spacer(sh->ui);
        if (cui_button(sh->ui, bb_t(sh, "ss.reload_catalog"), .size = CUI_SIZE_SM, .icon = CUI_ICON_REFRESH_CW)) bb_ss_refresh_catalog();
    }
    if (d->catalog_status != 0 && d->catalog_status != BBF_OK)
        cui_alert(sh->ui, bb_t(sh, d->catalog_status == BBF_E_VERIFY ? "ss.tpl.verify" : d->catalog_status == BBF_E_NOT_FOUND ? "ss.catalog_missing" : "ss.catalog_failed"),
                  .description = bb_t(sh, bb_ss_status_key(d->catalog_status)), .tone = d->catalog_status == BBF_E_VERIFY ? CUI_TONE_DANGER : CUI_TONE_WARNING, .icon = CUI_ICON_PACKAGE);
    pin_status(sh, d);
    cui_row(sh->ui, .gap = 16, .width = CUI_FILL, .align = CUI_ALIGN_START, .wrap = sheet) {
        cui_box(sh->ui, .dir = CUI_GRID, .width = sheet ? CUI_FILL : CUI_GROW(1), .gap = 12, .min_column_width = 200, .columns = 5) {
            for (i = 0; i < d->ntpl; i++) tpl_card(sh, d, i);
        }
        cui_column(sh->ui, .width = sheet ? CUI_FILL : CUI_PX(360)) tpl_detail(sh, d);
    }
}

/* ------------------------------------------------------------------ SUB-04 export review */
typedef struct spot_paint { uint64_t tex; cui_color bg; } spot_paint;
static void spot_fn(cui_ctx *ui, cui_rect r, void *user) {
    spot_paint *p = (spot_paint *)user; float a = 9.0f / 16.0f, w = r.h * a, h = r.h; cui_rect fr;
    if (w > r.w) { w = r.w; h = r.w / a; }
    fr = (cui_rect){ r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, w, h };
    cui_draw_rect(ui, fr, CUI_CORNERS(8), p->bg);
    if (p->tex) cui_draw_image(ui, (cui_texture)p->tex, fr, (cui_rect){ 0, 0, 1, 1 }, CUI_CORNERS(8), CUI_RGB(0xffffff));
}
static void spot_check(bb_shell *sh, const bb_ss *d, float h) {
    static const char *const K[3] = { "ss.spot_begin", "ss.spot_middle", "ss.spot_end" };
    char b[80]; int k;
    if (d->compose_status == BBF_OK && d->ncues > 0 && g_sv.spot_for != d->doc_seq && !d->spot_running) { if (bb_ss_spot_check() == BBF_OK) g_sv.spot_for = d->doc_seq; }
    card_begin(sh, "ss-spot", 16);
    cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
        section_title(sh, bb_t(sh, "ss.spot_check"));
        cui_spacer(sh->ui);
        if (d->spot_running) cui_badge(sh->ui, bb_t(sh, "ss.busy.preview"), .tone = CUI_TONE_INFO, .dot = true);
    }
    cui_row(sh->ui, .gap = 12, .width = CUI_FILL, .wrap = content_w(sh) < 900.0f) {
        for (k = 0; k < 3; k++) {
            spot_paint p; memset(&p, 0, sizeof p);
            p.tex = d->spot_status[k] == BBF_OK && d->spot_seq[k] == d->doc_seq ? d->spot_tex[k] : 0; p.bg = CUI_RGB(0x2a2e36);
            cui_id_scope(sh->ui, K[k]) {
              cui_column(sh->ui, .gap = 6, .width = CUI_GROW(1), .min_width = 160) {
                cui_canvas_ex(sh->ui, "spot", CUI_FILL, CUI_PX(h), spot_fn, &p, sizeof p, &(cui_canvas_opts){ 0 });
                bb_a11y(sh, 0, CUI_A11Y_IMAGE, bb_t(sh, K[k]), p.tex ? "rendered" : "", 0);
                cui_row(sh->ui, .gap = 6, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                    cui_text(sh->ui, bb_t(sh, K[k]), .font = sh->f_semibold, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true);
                    cui_text(sh->ui, ts2(b, sizeof b, d->spot_at_us[k]), .size = 12.5f, .tabular = true, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .direction = CUI_DIRECTION_LTR);
                    cui_spacer(sh->ui);
                    if (p.tex) cui_badge(sh->ui, bb_t(sh, "ss.rendered"), .tone = CUI_TONE_SUCCESS);
                    else if (d->spot_status[k] != 0 && d->spot_status[k] != BBF_OK) cui_badge(sh->ui, bb_t(sh, bb_ss_status_key(d->spot_status[k])), .tone = CUI_TONE_WARNING);
                }
              }
            }
        }
    }
    small(sh, bb_t(sh, "ss.spot_note"));
    card_end(sh);
}
static void export_tab(bb_shell *sh, const bb_ss *d) {
    static const char *const NAMES[3] = { "SRT", "ASS", "VTT" };
    static const char *const DESC[3] = { "ss.fmt_srt", "ss.fmt_ass", "ss.fmt_vtt" };
    char b[1300]; int f, any = 0; float avail = (float)sh->height - 74.0f - 30.0f - 56.0f, sh_h;
    if (d->state != BB_SS_READY) { muted(sh, bb_t(sh, "ss.export_no_project")); return; }
    sh_h = avail - 250.0f; if (sh_h > 380) sh_h = 380; if (sh_h < 180) sh_h = 180;
    cui_row(sh->ui, .gap = 16, .width = CUI_FILL, .align = CUI_ALIGN_START, .wrap = content_w(sh) < 1000.0f) {
        cui_column(sh->ui, .gap = 14, .width = CUI_GROW(1), .min_width = 480) {
            spot_check(sh, d, sh_h);
            card_begin(sh, "ss-exports", 16);
            section_title(sh, bb_t(sh, "ss.exports_session"));
            for (f = 0; f < BB_FMT_COUNT; f++) if (d->exp_status[f] != 0) {
                any = 1;
                cui_id_scope(sh->ui, NAMES[f]) {
                  cui_row(sh->ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                    cui_icon(sh->ui, d->exp_status[f] == BBF_OK ? CUI_ICON_CIRCLE_CHECK : CUI_ICON_CIRCLE_X, 16, bb_c(sh, d->exp_status[f] == BBF_OK ? BB_ROLE_SUCCESS : BB_ROLE_ERROR));
                    cui_column(sh->ui, .gap = 1, .width = CUI_FILL) {
                        if (d->exp_status[f] == BBF_OK) {
                            cui_text(sh->ui, path_txt(b, sizeof b, d->exp_path[f]), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL, .nowrap = true, .direction = CUI_DIRECTION_LTR);   /* M3 / C-3: LTR paragraph */
                            cui_text(sh->ui, nfmt(sh, b, sizeof b, "%s · UTF-8 · %d %s", NAMES[f], d->exp_cues[f], bb_t(sh, "ss.cues")), .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
                        } else cui_text(sh->ui, fmt(b, sizeof b, "%s · %s", NAMES[f], bb_t(sh, bb_ss_status_key(d->exp_status[f]))), .size = 12.5f, .color = bb_c(sh, BB_ROLE_ERROR), .width = CUI_FILL);
                    }
                  }
                }
            }
            if (!any) small(sh, bb_t(sh, "ss.no_exports"));
            card_end(sh);
        }
        cui_column(sh->ui, .gap = 14, .width = CUI_PX(400)) {
            card_begin(sh, "ss-export", 16);
            section_title(sh, bb_t(sh, "ss.outputs"));
            cui_row(sh->ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {   /* burned-in video: render@1 (gated) */
                bool off = false; cui_checkbox(sh->ui, bb_t(sh, "ss.burnin"), &off, .disabled = true);
                cui_spacer(sh->ui); gated(sh, "ss.gated");
            }
            for (f = 0; f < BB_FMT_COUNT; f++) {
                cui_id_scope(sh->ui, NAMES[f]) {
                  cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                    cui_column(sh->ui, .gap = 1, .width = CUI_FILL) {
                        cui_text(sh->ui, NAMES[f], .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
                        cui_text(sh->ui, bb_t(sh, DESC[f]), .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
                    }
                    if (d->exp_status[f] == BBF_OK && d->exp_path[f][0]) cui_badge(sh->ui, bb_t(sh, "ss.exported"), .tone = CUI_TONE_SUCCESS);
                    if (cui_button(sh->ui, fmt(b, sizeof b, "%s %s", bb_t(sh, "ss.export_as"), NAMES[f]), .size = CUI_SIZE_SM, .icon = CUI_ICON_DOWNLOAD, .disabled = d->compose_status != BBF_OK))   /* queued behind a running spot check or preview */
                        bb_ss_export(f);
                  }
                }
            }
            l1_notice(sh, 1);
            card_end(sh);
            card_begin(sh, "ss-video", 16);
            section_title(sh, bb_t(sh, "ss.video"));
            small(sh, bb_t(sh, "ss.burnin_gated"));
            card_end(sh);
            card_begin(sh, "ss-destination", 16);
            section_title(sh, bb_t(sh, "ss.destination"));
            if (!g_sv.export_dir[0] && d->export_dir[0]) snprintf(g_sv.export_dir, sizeof g_sv.export_dir, "%s", d->export_dir);
            /* M3: the path is laid out left-to-right in both locales (the shared text-field direction rule stays with PR #67) */
            cui_row(sh->ui, .width = CUI_FILL, .direction = CUI_DIRECTION_LTR) {
                int r = cui_input(sh->ui, "ss-export-dir", g_sv.export_dir, sizeof g_sv.export_dir, .placeholder = bb_t(sh, "ss.export_dir_default"), .icon = CUI_ICON_FOLDER, .width = CUI_FILL);
                bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "ss.export_dir"), g_sv.export_dir, CUI_A11Y_FOCUSABLE);
                if (r & (CUI_CHANGED | CUI_SUBMITTED)) bb_ss_set_export_dir(g_sv.export_dir); }
            /* C-3: the caption is a path: laid out left-to-right in its own LTR paragraph in both locales */
            if (g_sv.export_dir[0]) { char pb[1100]; cui_row(sh->ui, .width = CUI_FILL, .direction = CUI_DIRECTION_LTR) cui_text(sh->ui, path_txt(pb, sizeof pb, g_sv.export_dir), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL, .direction = CUI_DIRECTION_LTR); }
            card_end(sh);
            card_begin(sh, "ss-manifest", 16);
            section_title(sh, bb_t(sh, "ss.manifest"));
            LROW(sh, bb_t(sh, "ss.transcript")) cui_text(sh->ui, nfmt(sh, b, sizeof b, "%s %lld", bb_t(sh, "ss.version_n"), d->doc_rev), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true);
            LROW(sh, bb_t(sh, "ss.m_template")) cui_text(sh->ui, d->pin_index >= 0 ? tpl_name(sh, &d->tpl[d->pin_index]) : bb_t(sh, "ss.tpl_unknown"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true);
            LROW(sh, bb_t(sh, "ss.m_direction")) cui_text(sh->ui, d->rtl ? bb_t(sh, "ss.dir_rtl") : bb_t(sh, "ss.dir_ltr"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true);
            {   char sb[120];   /* I04 P2/P3: the referenced source and its timing quality, as verified */
                LROW(sh, bb_t(sh, "ss.m_source")) cui_text(sh->ui, source_label(sh, d, sb, sizeof sb), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true, .direction = CUI_DIRECTION_LTR);
                LROW(sh, bb_t(sh, "ss.m_timing")) cui_text(sh->ui, d->timing_edited ? nfmt(sh, sb, sizeof sb, "%s \u00b7 %d %s", timing_label(sh, d, 0), d->timing_edited, bb_t(sh, "ss.n_timing_edited")) : timing_label(sh, d, 0),
                                                         .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true); }
            if (bb_details_begin(sh, "ss-manifest-details", &g_sv.det_manifest)) {   /* M2: identities in Details */
                bb_details_row(sh, bb_t(sh, "ss.transcript"), fmt(b, sizeof b, "rev %lld %s", d->doc_rev, d->doc_sha));
                bb_details_row(sh, bb_t(sh, "ss.m_template"), fmt(b, sizeof b, "%s %s %s", d->pin_id, d->pin_version, d->pin_sha));
                bb_details_row(sh, bb_t(sh, "ss.m_engine"), fmt(b, sizeof b, "bb.subtitle %s", d->engine_version));
                bb_details_row(sh, bb_t(sh, "ss.m_content"), d->content_id);
                for (f = 0; f < BB_FMT_COUNT; f++) if (d->exp_status[f] == BBF_OK) bb_details_row(sh, NAMES[f], d->exp_sha[f]);
                bb_details_end(sh);
            }
            card_end(sh);
        }
    }
}

/* ------------------------------------------------------------------ SUB-02 */
static void studio_tab(bb_shell *sh, const bb_ss *d) {
    float cw = content_w(sh), avail = (float)sh->height - 74.0f - 30.0f - 56.0f, tl_h, h, pv_w;
    int three = cw >= 1100.0f;   /* three columns (min-size reference with the collapsed rail); below: tabs (spec < 1440 px) */
    if (d->state != BB_SS_READY) { muted(sh, bb_t(sh, "ss.export_no_project")); return; }
    tl_h = avail > 760 ? 176.0f : 152.0f;   /* spec: the timeline keeps >= 150 px */
    h = avail - tl_h - 16.0f;
    if (h < 340) h = 340;
    pv_w = (h - 48.0f) * 9.0f / 16.0f + 24.0f;
    if (pv_w > cw * 0.34f) pv_w = cw * 0.34f;
    if (pv_w < 300.0f && cw >= 900.0f) pv_w = 300.0f;   /* M4: the preview column keeps >= 300 px */
    /* Content Domain stage policy, shown before and after a save (storage decides; the Studio says why) */
    if (d->save_reason_key[0] && d->save_status != BBF_OK)
        cui_alert(sh->ui, bb_t(sh, "ss.save_refused"), .description = bb_t(sh, d->save_reason_key), .tone = CUI_TONE_DANGER, .icon = CUI_ICON_CIRCLE_ALERT);
    else if (d->save_block_key[0])
        cui_alert(sh->ui, bb_t(sh, "ss.save_blocked"), .description = bb_t(sh, d->save_block_key), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_LOCK);
    else if (d->save_demoted)
        cui_alert(sh->ui, bb_t(sh, "ss.stage.demoted"), .description = bb_t(sh, "ss.stage.demoted_desc"), .tone = CUI_TONE_INFO, .icon = CUI_ICON_INFO);
    else if (!strcmp(d->content_stage, "approved"))
        cui_alert(sh->ui, bb_t(sh, "ss.stage.approved_warning"), .description = bb_t(sh, "ss.stage.approved_desc"), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_INFO);
    if (d->legacy) small(sh, bb_t(sh, "ss.legacy_note"));
    cui_row(sh->ui, .gap = 14, .width = CUI_FILL, .align = CUI_ALIGN_START) {
        if (three) {
            cui_column(sh->ui, .width = CUI_GROW(1)) transcript_panel(sh, d, h);
            cui_column(sh->ui, .width = CUI_PX(pv_w)) preview_panel(sh, d, h);
            cui_column(sh->ui, .width = CUI_PX(cw >= 1250 ? 330 : 300)) inspector(sh, d, h);
        } else {
            cui_column(sh->ui, .gap = 8, .width = CUI_GROW(1)) {
                const char *items[2] = { bb_t(sh, "ss.transcript"), bb_t(sh, "ss.inspector") };
                cui_segmented(sh->ui, "ss-narrow", items, 2, &g_sv.narrow_view, .size = CUI_SIZE_SM);
                if (g_sv.narrow_view == 0) transcript_panel(sh, d, h - 40);
                else inspector(sh, d, h - 40);
            }
            cui_column(sh->ui, .width = CUI_PX(pv_w)) preview_panel(sh, d, h);
        }
    }
    timeline(sh, d, tl_h);
}

/* ------------------------------------------------------------------ page */
void bb_view_subtitles(bb_shell *sh) {
    const bb_ss *d; const bb_location *loc = bb_router_current(&sh->st->router);
    char cnt[37]; int nav = BB_NAV_NONE;
    bb_ss_poll(sh->ui, sh->st->svc.host, sh->st->svc.jobs);
    d = bb_ss_get();
    g_fa = bb_rtl(sh);
    if (bb_ss_pending()) sh->pending_wake = sh->pending_wake > 0 && sh->pending_wake < 0.05f ? sh->pending_wake : 0.05f;
    /* BB-PRODUCT-I02 F1: the content item this page was opened for (?cnt), resolved before the route opens anything */
    snprintf(cnt, sizeof cnt, "%s", loc->cnt);
    if (cnt[0]) nav = bb_nav_resolve(cnt, 0, NULL);
    {   /* the Studio's tab row chooses the page: SUB-01 projects, SUB-02 studio (or its template catalog), SUB-04 export */
        const char *id = bb_router_id(loc->index);
        /* a project that became open (import of a file, or the projects list) is shown in the Studio (SUB-02) */
        if (d->state == BB_SS_READY && d->doc_id[0] && strcmp(d->doc_id, g_sv.opened_doc)) {
            bbf_error e; const char *pv[1]; int rc;
            memset(&e, 0, sizeof e);
            snprintf(g_sv.opened_doc, sizeof g_sv.opened_doc, "%s", d->doc_id);
            pv[0] = d->doc_id;
            g_sv.detail_tpl = -1;
            if (strcmp(id, "SUB-02")) {
                g_sv.templates_open = 0;
                /* I02 F1: a project of ANOTHER item (a file import started here makes its own item) is shown on its own
                 * route, never under this page's item */
                if (cnt[0] && strcmp(d->content_id, cnt)) rc = bb_router_navigate_id(&sh->st->router, "SUB-02", pv, 1, &e);
                else rc = bb_nav_go(sh, "SUB-02", pv, 1);
                if (rc == BBF_OK) {
                    loc = bb_router_current(&sh->st->router); id = bb_router_id(loc->index); g_sv.route_seen = loc->index;
                    snprintf(cnt, sizeof cnt, "%s", loc->cnt);
                    nav = cnt[0] ? bb_nav_resolve(cnt, 0, NULL) : BB_NAV_NONE;
                    g_sv.refused_doc[0] = 0;
                }
            }
        } else if (d->state != BB_SS_READY) g_sv.opened_doc[0] = 0;
        if (loc->index != g_sv.route_seen) {
            g_sv.route_seen = loc->index;
            g_sv.refused_doc[0] = 0;
            if (!strcmp(id, "SUB-02") && loc->nparams > 0 && loc->val[0][0] && strcmp(loc->val[0], d->doc_id) && d->state == BB_SS_LIST) {
                char want[64];
                snprintf(want, sizeof want, "%s", loc->val[0]);
                if (!cnt[0]) bb_ss_open(want);   /* standalone: unchanged */
                else if (nav == BB_NAV_LIVE && bb_ss_open(want) == BBF_OK && strcmp(d->content_id, cnt)) {
                    /* I02 F1: a route (restart, Back, a link) naming another item's project under this item: the stored
                     * project is closed again at once (just opened, nothing edited) and never shown */
                    snprintf(g_sv.refused_doc, sizeof g_sv.refused_doc, "%s", want);
                    bb_ss_close();
                    g_sv.opened_doc[0] = 0;
                }
            }
        }
        g_sv.tab = !strcmp(id, "SUB-02") ? (g_sv.templates_open ? TAB_TEMPLATES : TAB_STUDIO) : !strcmp(id, "SUB-04") ? TAB_EXPORT : TAB_PROJECTS;
    }
    if (cnt[0]) {   /* BB-PRODUCT-I01: the content item this Studio page was opened for, before any availability state */
        nav = bb_nav_context_bar(sh, cnt);
        if (nav != BB_NAV_LIVE) return;   /* I02 F1: no usable item (deleted / unknown / another brand / invalid): nothing is listed or shown, on every tab */
        if (g_sv.tab != TAB_PROJECTS && d->state == BB_SS_READY && strcmp(d->content_id, cnt)) {
            /* I02 F1 (as Director): a project of ANOTHER item is still open from an earlier visit. Clean and stored: it is
             * closed (nothing is lost). With unsaved changes: stated and not shown; never discarded here */
            if (d->busy) return;   /* its running job finishes first; nothing of it is shown meanwhile */
            if (!d->dirty && d->doc_rev > 0) {
                snprintf(g_sv.refused_doc, sizeof g_sv.refused_doc, "%s", d->doc_id);
                bb_ss_close();
                g_sv.opened_doc[0] = 0;
            } else {
                cui_alert(sh->ui, bb_t(sh, "ss.ctx.other_open"), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_CIRCLE_ALERT);
                bb_a11y(sh, 0, CUI_A11Y_TEXT, bb_t(sh, "ss.ctx.other_open"), "", 0u);
                return;
            }
        }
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
    page_context(sh, d);
    if (cnt[0] && g_sv.tab != TAB_PROJECTS && g_sv.refused_doc[0]) {   /* I02 F1: why the Studio / Export tab shows no project */
        cui_alert(sh->ui, bb_t(sh, "ss.ctx.other_project"), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_CIRCLE_ALERT);
        bb_a11y(sh, 0, CUI_A11Y_TEXT, bb_t(sh, "ss.ctx.other_project"), g_sv.refused_doc, 0u);
    }
    tab_row(sh, d);
    if (g_sv.tab == TAB_PROJECTS) projects_tab(sh, d);
    else if (g_sv.tab == TAB_STUDIO) studio_tab(sh, d);
    else if (g_sv.tab == TAB_TEMPLATES) templates_tab(sh, d);
    else export_tab(sh, d);
}
int bb_ss_view_tab(void) { return g_sv.tab; }
void bb_ss_view_set_tab(int tab) { g_sv.templates_open = tab == TAB_TEMPLATES; }
