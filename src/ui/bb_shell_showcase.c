/* Component showcase (LIB-01, internal route dev/components; Ctrl+Shift+L) — owner: B-UI.
 * Real CUI controls with the approved tokens in the states the brief requires: normal, focus, disabled, busy, error,
 * empty, offline, conflict. Reference: docs/design/layouts/components/LIB-01-Component-Library-{Dark,Light}.png.
 * Text is catalog text only; there is no fixture media or fictional data. */
#include "bb_shell_priv.h"
#include "bb_ui_kit.h"
#include <stdio.h>
#include <string.h>

static void section(bb_shell *sh, const char *key) {
    cui_text(sh->ui, bb_t(sh, key), .font = sh->f_semibold, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
}

/* BB-UX02 (S-11, P4/P7): the shared product kit, shown with labelled sample values so owners and QA see every
 * component in both locales and themes. Samples are design specimens, never the user's data. */
static void kit_specimens(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    static bool insp_open = true, det_open;
    static const char *const crumbs_en[3] = { "Spring launch reel", "Director", "Scene 2" };
    static const char *const traits[2] = { "Highlights the spoken word", "Large, centred lines" };
    char meta[128], when[64], num[32];   /* 31 + 3 + 63 + NUL fits: no -Wformat-truncation */
    bb_panel_begin(sh, bb_t(sh, "kit.showcase"), "layers");
    cui_badge(ui, bb_t(sh, "kit.specimen"), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_INFO);
    bb_breadcrumb(sh, "kit-crumb", crumbs_en, 3);
    {
        bb_notice a = { .kind = BB_NOTICE_UNAVAILABLE, .title = bb_t(sh, "status.not_implemented"),
                        .body = bb_t(sh, "status.not_implemented.action"), .status = BBF_E_NOT_IMPLEMENTED };
        bb_notice b = { .kind = BB_NOTICE_PROBLEM, .title = bb_t(sh, "status.interrupted"), .body = bb_t(sh, "status.interrupted.action"),
                        .action = bb_t(sh, "kit.retry"), .action_icon = CUI_ICON_REFRESH_CW, .status = BBF_E_INTERRUPTED };
        cui_row(ui, .width = CUI_FILL, .gap = 12, .align = CUI_ALIGN_START) {
            cui_column(ui, .width = CUI_GROW(1)) bb_capability_notice(sh, "kit-n1", &a);
            cui_column(ui, .width = CUI_GROW(1)) bb_capability_notice(sh, "kit-n2", &b);
        }
    }
    bb_fmt_bytes(sh->st->locale, sh->st->digits, 1840000000ULL, num, sizeof num);
    bb_fmt_datetime(sh->st->locale, sh->st->digits, sh->st->calendar_jalali ? BB_CAL_JALALI : BB_CAL_GREGORIAN, 1765356000LL,
                    1765356000LL + 3 * 86400, 210, 0, when, sizeof when);
    snprintf(meta, sizeof meta, "%s \xC2\xB7 %s", num, when);
    bb_thumb_grid_begin(sh, "kit-grid", 200);
    {
        bb_thumb t1 = { .kind = BB_THUMB_VIDEO, .aspect = BB_ASPECT_9_16, .title = "\xD9\x85\xD8\xB5\xD8\xA7\xD8\xAD\xD8\xA8\xD9\x87 interview (1).mp4",
                        .subtitle = meta, .duration_ms = 83000, .badge = bb_t(sh, "health.ok"), .badge_tone = BB_TONE_SUCCESS, .width = 200 };
        bb_thumb t2 = { .kind = BB_THUMB_AUDIO, .aspect = BB_ASPECT_9_16, .title = "Voice-over take 3.wav", .subtitle = meta,
                        .duration_ms = 3723000, .width = 200, .selected = true };
        bb_thumb t3 = { .kind = BB_THUMB_IMAGE, .aspect = BB_ASPECT_9_16, .title = "", .subtitle = meta, .duration_ms = -1,
                        .badge = bb_t(sh, "status.interrupted"), .badge_tone = BB_TONE_WARNING, .width = 200 };
        /* BB-UX03 (L-2): the explicit uncropped 9:16 frame, letterboxed in the default tiles' frame height so the row stays even */
        bb_thumb t4 = { .kind = BB_THUMB_SCENE, .aspect = BB_ASPECT_9_16, .title = "Shot 2 \xC2\xB7 9:16", .subtitle = meta, .duration_ms = 4000,
                        .width = 200, .frame = BB_THUMB_FRAME_FULL_9_16, .frame_height = 184.0f * 1.2f };
        bb_template_tile_opts tp = { .name = "Karaoke Bold", .traits = traits, .ntraits = 2, .in_use = true, .width = 200 };
        char untitled[64];
        bb_display_name(sh->st->locale, BB_NAME_ASSET, t3.title, untitled, sizeof untitled);
        t3.title = untitled;
        bb_thumb_tile(sh, "kit-t1", &t1);
        bb_thumb_tile(sh, "kit-t2", &t2);
        bb_thumb_tile(sh, "kit-t3", &t3);
        bb_thumb_tile(sh, "kit-t4", &t4);
        bb_template_tile(sh, "kit-tpl", &tp);
    }
    bb_thumb_grid_end(sh);
    cui_row(ui, .width = CUI_FILL, .gap = 12, .align = CUI_ALIGN_START) {
        cui_column(ui, .width = CUI_PX(340)) {
            if (bb_inspector_section_begin(sh, bb_t(sh, "kit.inspector"), "sliders-horizontal", &insp_open)) {
                char d[32];
                bb_fmt_duration(sh->st->locale, sh->st->digits, 2900, BB_DUR_PRECISE, d, sizeof d);
                bb_inspector_fact(sh, bb_t(sh, "kit.fact_name"), "Spring launch reel");
                bb_inspector_fact(sh, bb_t(sh, "kit.fact_timing"), d);
                if (bb_details_begin(sh, "kit-det", &det_open)) {
                    bb_details_row(sh, "ID", "76af5fd2-928b-4b10-aeab-2735789fc24e");
                    bb_details_status(sh, BBF_E_INTERRUPTED);
                    bb_details_end(sh);
                }
            }
            bb_inspector_section_end(sh);
        }
        cui_column(ui, .width = CUI_FILL, .gap = 6) {
            bb_tl_view v = { 0, 12000, 560.0f };
            bb_tl_block b[4] = { { 0, 1800, "Hey there", 0, false }, { 2100, 4600, "\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85", 0, true },
                                 { 5200, 8000, "Today we", 0, false }, { 8400, 11500, "launch", 0, false } };
            cui_text(ui, bb_t(sh, "kit.timeline"), .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
            bb_timeline_ruler(sh, &v);
            bb_timeline_track(sh, "kit-track", &v, b, 4, 30.0f);
        }
    }
    /* S-07: editor canvas + inspector pane (column >= 1366 px, side sheet below) and flexible board columns */
    cui_text(ui, bb_t(sh, "kit.editor_layout"), .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
    cui_row(ui, .width = CUI_FILL, .gap = 12, .align = CUI_ALIGN_START, .id = "kit-editor") {
        cui_box(ui, .width = CUI_FILL, .height = CUI_PX(200), .radius = 10, .bg = bb_c(sh, BB_ROLE_BACKGROUND),
                .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER) {
            cui_text(ui, bb_t(sh, "kit.canvas"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
        }
        if (bb_inspector_pane_begin(sh, "kit-pane", bb_t(sh, "kit.inspector"), 300.0f)) {
            static bool pane_sec = true;
            if (bb_inspector_section_begin(sh, bb_t(sh, "kit.fact_name"), "sliders-horizontal", &pane_sec))
                bb_inspector_fact(sh, bb_t(sh, "kit.fact_name"), "Spring launch reel");
            bb_inspector_section_end(sh);
        }
        bb_inspector_pane_end(sh);
    }
    {
        static const char *const cols[5] = { "home.stage_ideas", "home.stage_scripting", "home.stage_filming", "home.stage_editing", "home.stage_scheduled" };
        bb_board_layout l = bb_board_measure((float)sh->width - 360.0f, 5, 12.0f);
        int i;
        cui_text(ui, bb_t(sh, "kit.board_layout"), .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
        bb_board_begin(sh, "kit-board", &l, 12.0f);
        for (i = 0; i < 5; i++) {
            bb_board_column_begin(sh, i, &l);
            cui_text(ui, bb_t(sh, cols[i]), .font = sh->f_semibold, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
            cui_box(ui, .width = CUI_FILL, .height = CUI_PX(56), .radius = 8, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER)) {}
            bb_board_column_end(sh);
        }
        bb_board_end(sh);
    }
    bb_panel_end(sh);
}

void bb_view_showcase(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    bb_shell_showcase_view *v = &sh->show;
    cui_text(ui, bb_t(sh, "show.sub"), .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
    cui_row(ui, .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_START) {
        bb_panel_begin(sh, bb_t(sh, "show.normal"), NULL);
        section(sh, "show.primary");
        cui_row(ui, .gap = 8, .wrap = true) {
            cui_button(ui, bb_t(sh, "show.primary"), .variant = CUI_BUTTON_PRIMARY);
            cui_button(ui, bb_t(sh, "show.secondary"), .variant = CUI_BUTTON_DEFAULT);
            cui_button(ui, bb_t(sh, "show.disabled"), .disabled = true);
            cui_button(ui, bb_t(sh, "show.saving"), .disabled = true, .icon = bb_icon_glyph("loader", 0));   /* static: no endless spinner (UI-POLISH-03) */
            cui_button(ui, bb_t(sh, "show.error"), .variant = CUI_BUTTON_DANGER);
            cui_push_id(ui, "showcase");   /* the header has a bell button too: one id each */
            cui_icon_button(ui, CUI_ICON_BELL, .tooltip = bb_t(sh, "shell.notifications"));
            cui_pop_id(ui);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "shell.notifications"), "", 0);
        }
        section(sh, "show.focus");
        cui_input(ui, "sc-text", v->text, sizeof v->text, .placeholder = bb_t(sh, "show.input_ph"), .autofocus = false);
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "show.input_ph"), v->text, 0);
        cui_input(ui, "sc-err", v->text_err, sizeof v->text_err, .placeholder = bb_t(sh, "show.input_ph"), .error = bb_t(sh, "show.input_err"));
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "show.input_err"), v->text_err, 0);
        cui_input(ui, "sc-dis", v->mixed, sizeof v->mixed, .placeholder = bb_t(sh, "show.disabled"), .disabled = true);
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "show.disabled"), v->mixed, CUI_A11Y_DISABLED);
        cui_textarea(ui, "sc-area", v->area, sizeof v->area, .placeholder = bb_t(sh, "show.area_ph"), .height = 96);
        bb_a11y(sh, 0, CUI_A11Y_TEXTAREA, bb_t(sh, "show.area_ph"), v->area, 0);
        cui_row(ui, .gap = 16, .wrap = true) {
            cui_switch(ui, bb_t(sh, "show.normal"), &v->sw_on, .disabled = false);
            bb_a11y(sh, 0, CUI_A11Y_SWITCH, bb_t(sh, "show.normal"), "", v->sw_on ? CUI_A11Y_CHECKED : 0u);
            cui_switch(ui, bb_t(sh, "show.disabled"), &v->sw_off, .disabled = true);
            bb_a11y(sh, 0, CUI_A11Y_SWITCH, bb_t(sh, "show.disabled"), "", CUI_A11Y_DISABLED | (v->sw_off ? CUI_A11Y_CHECKED : 0u));
            cui_checkbox(ui, bb_t(sh, "show.status_ok"), &v->check_on, .disabled = false);
            bb_a11y(sh, 0, CUI_A11Y_CHECKBOX, bb_t(sh, "show.status_ok"), "", v->check_on ? CUI_A11Y_CHECKED : 0u);
        }
        {
            const char *seg[3];
            seg[0] = bb_t(sh, "set.dark"); seg[1] = bb_t(sh, "set.light"); seg[2] = bb_t(sh, "set.system");
            cui_segmented(ui, "sc-seg", seg, 3, &v->seg, .size = CUI_SIZE_MD);
        }
        cui_slider(ui, bb_t(sh, "set.reduce_motion"), &v->slider, 0, 100, .step = 0);
        {
            char val[16];
            snprintf(val, sizeof val, "%d", (int)(v->slider + 0.5f));
            bb_a11y(sh, 0, CUI_A11Y_SLIDER, bb_t(sh, "set.reduce_motion"), val, 0);
        }
        bb_panel_end(sh);

        bb_panel_begin(sh, bb_t(sh, "show.status_info"), NULL);
        section(sh, "show.busy");
        /* UI-POLISH-03: the gallery no longer runs an endless spinner / indeterminate bar (nothing is busy here, and
         * they kept LIB-01 redrawing every frame); the busy look is the static "Thinking…" preview below */
        cui_row(ui, .gap = 10) {
            bb_icon(sh, "loader", 16, bb_c(sh, BB_ROLE_TEXT_SECONDARY));
            cui_text(ui, bb_t(sh, "show.saving"), .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
        }
        cui_progress(ui, 0.38f, .tone = CUI_TONE_NEUTRAL);
        cui_row(ui, .gap = 6, .wrap = true) {   /* status never by colour alone: icon + text */
            cui_badge(ui, bb_t(sh, "show.status_ok"), .tone = CUI_TONE_SUCCESS, .icon = CUI_ICON_CIRCLE_CHECK);
            cui_badge(ui, bb_t(sh, "show.status_warn"), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_CLOCK);
            cui_badge(ui, bb_t(sh, "show.status_err"), .tone = CUI_TONE_DANGER, .icon = CUI_ICON_CIRCLE_X);
            cui_badge(ui, bb_t(sh, "show.status_info"), .tone = CUI_TONE_INFO, .icon = CUI_ICON_INFO);
            cui_badge(ui, bb_t(sh, "nav.v2_tag"), .tone = CUI_TONE_NEUTRAL);
        }
        section(sh, "show.empty");
        cui_empty_state(ui, bb_t(sh, "show.empty_title"), .icon = CUI_ICON_INBOX, .description = bb_t(sh, "show.empty_body"));
        section(sh, "show.offline");
        cui_alert(ui, bb_t(sh, "show.offline"), .description = bb_t(sh, "show.offline_body"), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_WIFI);
        section(sh, "show.conflict");
        cui_alert(ui, bb_t(sh, "show.conflict"), .description = bb_t(sh, "show.conflict_body"), .tone = CUI_TONE_DANGER, .icon = CUI_ICON_TRIANGLE_ALERT);
        bb_panel_end(sh);
    }
    /* UI-POLISH-03: the loading surfaces, as an explicitly labelled DESIGN PREVIEW: static (no animation, no frames),
     * nothing is running and no service is called. In the product they appear only for a genuine pending operation. */
    bb_panel_begin(sh, bb_t(sh, "show.loading_title"), "sparkles");
    cui_badge(ui, bb_t(sh, "show.preview_badge"), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_INFO);
    cui_text(ui, bb_t(sh, "show.loading_body"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
    cui_row(ui, .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_START) {
        cui_column(ui, .width = CUI_GROW(1), .gap = 10) {
            cui_text(ui, bb_t(sh, "show.loading_thinking"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
            cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {   /* the Thinking line as it looks (not a live status here) */
                bb_icon(sh, "sparkles", 16, bb_c(sh, BB_ROLE_ACCENT));
                cui_text(ui, bb_t(sh, "state.thinking"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
            }
            bb_skeleton_card(sh, 3, 0);
        }
        cui_column(ui, .width = CUI_GROW(1), .gap = 10) {
            cui_text(ui, bb_t(sh, "show.loading_list"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
            bb_skeleton_list(sh, 3, 0);
        }
        cui_column(ui, .width = CUI_GROW(1), .gap = 10) {
            cui_text(ui, bb_t(sh, "show.loading_chart"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
            bb_skeleton_chart(sh, 7, 0);
        }
    }
    bb_panel_end(sh);
    /* local-file check: a real path (typed or dropped on the window) through the real local-only policy (F-22) */
    bb_panel_begin(sh, bb_t(sh, "path.check_title"), "hard-drive");
    {
        int check = 0;
        cui_text(ui, bb_t(sh, "path.check_sub"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        if (cui_dropped_file_count(ui) > 0) {
            const char *f = cui_dropped_file(ui, 0);
            if (f && strlen(f) < sizeof v->path) { strcpy(v->path, f); check = 1; }
        }
        cui_row(ui, .gap = 8, .width = CUI_FILL) {
            if (cui_input(ui, "path-check", v->path, sizeof v->path, .placeholder = bb_t(sh, "path.placeholder"), .width = CUI_FILL))
                v->path_verdict = -1;
            bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "path.check_title"), v->path, 0);
            if (cui_button(ui, bb_t(sh, "path.check"), .variant = CUI_BUTTON_DEFAULT, .disabled = v->path[0] == 0)) check = 1;
        }
        if (bb_path_guidance(sh, v->path_verdict)) check = 1;
        if (check && v->path[0]) v->path_verdict = bb_path_classify(v->path, NULL);
    }
    bb_panel_end(sh);
    kit_specimens(sh);
}
