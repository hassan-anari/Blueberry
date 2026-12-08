/* Component showcase (LIB-01, internal route dev/components; Ctrl+Shift+L) — owner: B-UI.
 * Real CUI controls with the approved tokens in the states the brief requires: normal, focus, disabled, busy, error,
 * empty, offline, conflict. Reference: docs/design/layouts/components/LIB-01-Component-Library-{Dark,Light}.png.
 * Text is catalog text only; there is no fixture media or fictional data. */
#include "bb_shell_priv.h"
#include <stdio.h>
#include <string.h>

static void section(bb_shell *sh, const char *key) {
    cui_text(sh->ui, bb_t(sh, key), .font = sh->f_semibold, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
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
}
