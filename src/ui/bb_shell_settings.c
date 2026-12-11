/* Settings shell and SET-01 General & appearance (owner: B-UI).
 * Layout: docs/design/layouts/SET-01-General-Appearance.png. Behaviour: THEME_AND_BRANDING.md — independent Dark/Light
 * palettes, System default with Dark fallback, live preview, Apply/Cancel/Reset, validation with safe correction.
 * Persistence goes through C's bbf_settings contract only; while it is unavailable the page says so. */
#include "bb_shell_priv.h"
#include <stdio.h>
#include <string.h>

/* "%s ... %s" catalog templates without passing catalog text as a printf format */
static void fmt2(char *out, size_t cap, const char *tpl, const char *a, const char *b) {
    size_t n = 0;
    const char *args[2];
    int k = 0;
    args[0] = a; args[1] = b;
    while (*tpl && n + 1 < cap) {
        if (tpl[0] == '%' && tpl[1] == 's' && k < 2) {
            const char *s = args[k++];
            while (*s && n + 1 < cap) out[n++] = *s++;
            tpl += 2;
        } else {
            out[n++] = *tpl++;
        }
    }
    out[n] = 0;
}

static void sync_fields(bb_shell *sh) {
    int w, i;
    if (sh->set.synced_generation == sh->st->theme.generation) return;
    for (w = 0; w < 2; w++)
        for (i = 0; i < BB_EDITABLE_COUNT; i++) bb_color_format(sh->st->theme.draft[w].c[bb_gen_tok.editable[i]], sh->set.hex[w][i]);
    sh->set.synced_generation = sh->st->theme.generation;
}

static void swatch(bb_shell *sh, uint32_t rgb) {
    cui_box(sh->ui, .width = CUI_PX(22), .height = CUI_PX(22), .radius = 6, .bg = bb_rgb(rgb), .border = 1,
            .border_color = bb_c(sh, BB_ROLE_BORDER)) {}
}

static void ratio_text(bb_shell *sh, double r, char *out, size_t cap) {
    char a[32];
    snprintf(a, sizeof a, "%.1f:1", r);
    bb_digits(sh->st->locale, sh->st->digits, a, out, cap);
}

static void palette_column(bb_shell *sh, int which) {
    cui_ctx *ui = sh->ui;
    bb_theme *t = &sh->st->theme;
    bb_validation v;
    static const char *const presets_key[2] = { "set.preset_default", "set.preset_custom" };
    const char *presets[2];
    int i, preset = t->draft[which].custom ? 1 : 0;
    char id[32];
    presets[0] = bb_t(sh, presets_key[0]);
    presets[1] = bb_t(sh, presets_key[1]);
    bb_palette_validate(&t->draft[which], which, &v);
    cui_column(ui, .width = CUI_FILL, .gap = 8) {
        cui_row(ui, .width = CUI_FILL, .gap = 8) {
            cui_text(ui, bb_t(sh, which == BB_PAL_DARK ? "set.dark_palette" : "set.light_palette"), .font = sh->f_medium, .size = 14.5f,
                     .color = bb_c(sh, BB_ROLE_TEXT));
            cui_spacer(ui);
            snprintf(id, sizeof id, "preset-%d", which);
            {
                int before = preset;
                cui_select(ui, id, presets, 2, &preset, .width = CUI_PX(130));
                bb_a11y(sh, 0, CUI_A11Y_COMBOBOX, bb_t(sh, which == BB_PAL_DARK ? "set.dark_palette" : "set.light_palette"), presets[preset ? 1 : 0], 0);
                if (preset != before && preset == 0) bb_theme_reset_palette(t, which);
            }
        }
        for (i = 0; i < BB_EDITABLE_COUNT; i++) {
            int role = bb_gen_tok.editable[i];
            char key[48];
            uint32_t def = (which == BB_PAL_DARK ? bb_gen_tok.dark : bb_gen_tok.light)[role];
            snprintf(key, sizeof key, "set.role.%s", bb_gen_tok.role_names[role]);
            cui_row(ui, .width = CUI_FILL, .gap = 10) {
                swatch(sh, t->draft[which].c[role]);
                cui_text(ui, bb_t(sh, key), .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL, .nowrap = true);
                if (t->draft[which].c[role] != def) cui_text(ui, bb_t(sh, "set.edited"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
                snprintf(id, sizeof id, "hex-%d-%d", which, i);
                cui_box(ui, .width = CUI_PX(112), .direction = CUI_DIRECTION_LTR) {
                    int r = cui_input(ui, id, sh->set.hex[which][i], sizeof sh->set.hex[which][i], .size = CUI_SIZE_SM);
                    {
                        char nm[128];
                        snprintf(nm, sizeof nm, "%s, %s", bb_t(sh, which == BB_PAL_DARK ? "set.dark_palette" : "set.light_palette"),
                                 bb_t(sh, key));
                        bb_a11y(sh, 0, CUI_A11Y_EDIT, nm, sh->set.hex[which][i], 0);
                    }
                    if (r & CUI_FOCUSED) bb_note_focus(sh, bb_t(sh, key));
                    if (r & CUI_CHANGED) {
                        uint32_t c;
                        if (bb_color_parse(sh->set.hex[which][i], &c) == 0) {
                            bb_theme_set_role(t, which, role, sh->set.hex[which][i]);
                            sh->set.synced_generation = t->generation;   /* keep what the user is typing */
                        }
                    }
                }
            }
            if (bb_color_parse(sh->set.hex[which][i], NULL) != 0) bb_status_line(sh, "circle-alert", BB_ROLE_ERROR, bb_t(sh, "val.syntax"));
        }
        /* validation: rejected combinations with a safe correction, or the measured pass ratios */
        if (!v.ok) {
            int k;
            for (k = 0; k < v.count && k < 3; k++) {
                const bb_issue *is = &v.issue[k];
                char a[24], b[24], hex[8], line[256], rk[48], gk[48];
                ratio_text(sh, is->ratio, a, sizeof a);
                ratio_text(sh, is->required, b, sizeof b);
                snprintf(rk, sizeof rk, "set.role.%s", bb_gen_tok.role_names[is->role]);
                snprintf(gk, sizeof gk, "set.role.%s", is->against >= 0 ? bb_gen_tok.role_names[is->against] : "");
                snprintf(line, sizeof line, "%s / %s: ", bb_t(sh, rk), bb_tr_missing_count() >= 0 ? bb_t(sh, gk) : "");
                {
                    char tail[128];
                    fmt2(tail, sizeof tail, bb_t(sh, is->kind == BB_ISSUE_FOCUS ? "val.focus" : "val.contrast"), a, b);
                    strncat(line, tail, sizeof line - strlen(line) - 1);
                }
                cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_START) {
                    bb_icon(sh, "triangle-alert", 16, bb_c(sh, BB_ROLE_WARNING));
                    cui_text(ui, line, .size = 12.5f, .color = bb_c(sh, BB_ROLE_WARNING), .width = CUI_FILL);
                    if (is->role >= 0 && bb_role_is_editable(is->role)) {
                        char btn[48];
                        bb_color_format(is->suggestion, hex);
                        snprintf(btn, sizeof btn, "%s %s##fix-%d-%d", bb_t(sh, "set.use"), hex, which, k);
                        if (cui_button(ui, btn, .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) bb_theme_set_role(t, which, is->role, hex);
                    }
                }
            }
        } else {
            char a[24], b[24], line[160];
            ratio_text(sh, v.text_ratio, a, sizeof a);
            ratio_text(sh, v.focus_ratio, b, sizeof b);
            snprintf(line, sizeof line, "%s \xC2\xB7 %s \xC2\xB7 %s", bb_t(sh, "set.checks_pass"), a, b);
            bb_status_line(sh, "circle-check", BB_ROLE_SUCCESS, line);
        }
        cui_row(ui, .width = CUI_FILL, .gap = 6) {
            cui_text(ui, bb_t(sh, "set.semantic"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
            for (i = BB_ROLE_SUCCESS; i <= BB_ROLE_INFO; i++) swatch(sh, t->draft[which].c[i]);
            bb_icon(sh, "lock", 14, bb_c(sh, BB_ROLE_TEXT_MUTED));
        }
        cui_row(ui, .width = CUI_FILL) {
            cui_text(ui, bb_t(sh, "set.derived"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
            cui_text(ui, bb_t(sh, "set.automatic"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
        }
    }
}

/* live preview: the draft palette applied to a miniature shell, independent of the current mode */
static void mini_preview(bb_shell *sh, int which) {
    cui_ctx *ui = sh->ui;
    const uint32_t *c = sh->st->theme.draft[which].c;
    cui_row(ui, .width = CUI_FILL, .height = CUI_PX(170), .radius = 10, .border = 1, .border_color = bb_rgb(c[BB_ROLE_BORDER]),
            .bg = bb_rgb(c[BB_ROLE_BACKGROUND]), .clip = true) {
        cui_column(ui, .width = CUI_PX(56), .height = CUI_FILL, .pad = 10, .gap = 10) {
            int k;
            cui_box(ui, .width = CUI_PX(30), .height = CUI_PX(6), .radius = 3, .bg = bb_rgb(c[BB_ROLE_ACCENT])) {}
            for (k = 0; k < 4; k++) cui_box(ui, .width = CUI_PX(26), .height = CUI_PX(4), .radius = 2, .bg = bb_rgb(c[BB_ROLE_TEXT_MUTED])) {}
        }
        cui_box(ui, .width = CUI_PX(1), .height = CUI_FILL, .bg = bb_rgb(c[BB_ROLE_BORDER])) {}
        cui_column(ui, .width = CUI_FILL, .pad = 12, .gap = 8) {
            cui_row(ui, .width = CUI_FILL) {
                cui_text(ui, bb_t(sh, which == BB_PAL_DARK ? "set.dark" : "set.light"), .font = sh->f_semibold, .size = 13, .color = bb_rgb(c[BB_ROLE_TEXT]));
                cui_spacer(ui);
                cui_box(ui, .pad_x = 8, .pad_y = 3, .radius = 6, .bg = bb_rgb(c[BB_ROLE_ACCENT])) {
                    cui_text(ui, bb_t(sh, "show.primary"), .size = 11.5f, .color = bb_rgb(c[BB_ROLE_ON_ACCENT]), .nowrap = true);
                }
            }
            cui_column(ui, .width = CUI_FILL, .pad = 10, .gap = 4, .radius = 8, .bg = bb_rgb(c[BB_ROLE_SURFACE]), .border = 1,
                       .border_color = bb_rgb(c[BB_ROLE_BORDER])) {
                cui_text(ui, bb_t(sh, "screen.SUB-02"), .font = sh->f_medium, .size = 12.5f, .color = bb_rgb(c[BB_ROLE_TEXT]));
                cui_text(ui, bb_t(sh, "set.role.textSecondary"), .size = 11.5f, .color = bb_rgb(c[BB_ROLE_TEXT_SECONDARY]));
                cui_box(ui, .width = CUI_FILL, .height = CUI_PX(4), .radius = 2, .bg = bb_rgb(c[BB_ROLE_ELEVATED])) {
                    cui_box(ui, .width = CUI_PCT(70), .height = CUI_PX(4), .radius = 2, .bg = bb_rgb(c[BB_ROLE_ACCENT_SOFT])) {}
                }
            }
            cui_row(ui, .gap = 6) {
                static const int roles[3] = { BB_ROLE_TEXT_MUTED, BB_ROLE_SUCCESS, BB_ROLE_ERROR };
                static const char *const keys[3] = { "show.status_warn", "show.status_ok", "show.status_err" };
                int k;
                for (k = 0; k < 3; k++)
                    cui_box(ui, .pad_x = 7, .pad_y = 2, .radius = 6, .bg = bb_rgb(bb_color_mix(c[BB_ROLE_SURFACE], c[roles[k]], 0.18))) {
                        cui_text(ui, bb_t(sh, keys[k]), .size = 11.5f, .color = bb_rgb(c[roles[k]]), .nowrap = true);
                    }
            }
        }
    }
}

static void general_appearance(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    bb_theme *t = &sh->st->theme;
    sync_fields(sh);
    if (sh->st->settings_status != BBF_OK) {
        bool open = true;
        cui_banner(ui, bb_t(sh, "set.not_persisted"), &open, .tone = CUI_TONE_INFO, .icon = CUI_ICON_INFO);
    } else if (bb_ui_state_recovery_notice(sh->st)) {   /* only corrupt-file recovery (fell_back == 2), never first run */
        bool open = true;
        cui_banner(ui, bb_t(sh, "set.fell_back"), &open, .tone = CUI_TONE_WARNING, .icon = CUI_ICON_TRIANGLE_ALERT);
        if (!open) sh->st->recovery_dismissed = 1;
    }
    cui_row(ui, .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_START) {
        bb_panel_begin(sh, bb_t(sh, "set.lang_region"), NULL);
        {
            const char *langs[2] = { "English", "\xD9\x81\xD8\xA7\xD8\xB1\xD8\xB3\xDB\x8C" };   /* autonyms */
            const char *cals[2];
            int li = sh->st->locale == BBF_LOCALE_FA, ci = bb_ui_state_calseg_index(sh->st), before;
            cals[BB_CALSEG_GREGORIAN] = bb_t(sh, bb_calseg_label_key[BB_CALSEG_GREGORIAN]);   /* CAL-06-F2: one order */
            cals[BB_CALSEG_JALALI] = bb_t(sh, bb_calseg_label_key[BB_CALSEG_JALALI]);
            cui_row(ui, .width = CUI_FILL) {
                cui_text(ui, bb_t(sh, "set.interface"), .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_PX(150));
                before = li;
                cui_segmented(ui, "lang", langs, 2, &li, .size = CUI_SIZE_MD);
                if (li != before) bb_ui_state_set_locale(sh->st, li ? BBF_LOCALE_FA : BBF_LOCALE_EN);   /* route + context kept */
            }
            cui_row(ui, .width = CUI_FILL) {
                cui_text(ui, bb_t(sh, "set.calendar"), .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_PX(150));
                before = ci;
                cui_segmented(ui, "cal", cals, BB_CALSEG_COUNT, &ci, .size = CUI_SIZE_MD);
                bb_a11y(sh, 0, CUI_A11Y_TAB, bb_t(sh, "set.calendar"), cals[ci], 0u);
                if (ci != before) bb_ui_state_set_calendar(sh->st, ci == BB_CALSEG_JALALI);   /* explicit choice */
            }
            cui_row(ui, .width = CUI_FILL) {
                char k[24];
                cui_text(ui, bb_t(sh, "set.week_start"), .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_PX(150));
                snprintf(k, sizeof k, "cal.wd.%d", bb_week_start(sh->st->locale));
                cui_text(ui, bb_t(sh, k), .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
            }
        }
        bb_panel_end(sh);
        bb_panel_begin(sh, bb_t(sh, "set.display_input"), NULL);
        {
            const char *modes[3];
            int m = t->draft_mode == BBF_THEME_DARK ? 0 : t->draft_mode == BBF_THEME_LIGHT ? 1 : 2, before = m;
            const char *digits[3];
            int di = sh->st->digits;
            bool rm = sh->st->reduce_motion != 0;
            modes[0] = bb_t(sh, "set.dark"); modes[1] = bb_t(sh, "set.light"); modes[2] = bb_t(sh, "set.system");
            digits[0] = bb_t(sh, "set.digits_follow"); digits[1] = bb_t(sh, "set.digits_latin"); digits[2] = bb_t(sh, "set.digits_persian");
            cui_row(ui, .width = CUI_FILL) {
                cui_text(ui, bb_t(sh, "set.theme_mode"), .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_PX(150));
                cui_segmented(ui, "mode", modes, 3, &m, .size = CUI_SIZE_MD);
                if (m != before) bb_theme_set_mode(t, m == 0 ? BBF_THEME_DARK : m == 1 ? BBF_THEME_LIGHT : BBF_THEME_SYSTEM);
            }
            if (t->draft_mode == BBF_THEME_SYSTEM && !t->os_known) bb_status_line(sh, "info", BB_ROLE_INFO, bb_t(sh, "set.system_unknown"));
            cui_row(ui, .width = CUI_FILL) {
                cui_text(ui, bb_t(sh, "set.reduce_motion"), .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_PX(150));
                cui_switch(ui, "##reduce-motion", &rm, .disabled = false);
                bb_a11y(sh, 0, CUI_A11Y_SWITCH, bb_t(sh, "set.reduce_motion"), "", rm ? CUI_A11Y_CHECKED : 0u);
                if ((rm ? 1 : 0) != (sh->st->reduce_motion ? 1 : 0)) {
                    sh->st->reduce_motion = rm;
                    bb_ui_state_save_ui(sh->st, "ui.reduce_motion");   /* an explicit choice stops following the OS */
                }
            }
            cui_row(ui, .width = CUI_FILL) {
                cui_text(ui, bb_t(sh, "set.digits"), .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_PX(150));
                cui_select(ui, "digits", digits, 3, &di, .width = CUI_FILL);
                bb_a11y(sh, 0, CUI_A11Y_COMBOBOX, bb_t(sh, "set.digits"), digits[di >= 0 && di < 3 ? di : 0], 0);
                if (di != sh->st->digits) { sh->st->digits = di; bb_ui_state_save_ui(sh->st, "ui.digits"); }
            }
        }
        bb_panel_end(sh);
    }
    bb_panel_begin(sh, NULL, NULL);
    cui_row(ui, .width = CUI_FILL, .gap = 10) {
        cui_text(ui, bb_t(sh, "set.palettes"), .font = sh->f_semibold, .size = 16.5f, .color = bb_c(sh, BB_ROLE_TEXT));
        cui_text(ui, bb_t(sh, "set.palettes_note"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        if (cui_button(ui, bb_t(sh, "set.reset_all"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) bb_theme_reset_all(t);
    }
    cui_row(ui, .width = CUI_FILL, .gap = 20, .align = CUI_ALIGN_START) {
        palette_column(sh, BB_PAL_DARK);
        palette_column(sh, BB_PAL_LIGHT);
        if (sh->width >= 1440) {
            cui_column(ui, .width = CUI_PX(300), .gap = 10) {
                cui_text(ui, bb_t(sh, "set.live_preview"), .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
                mini_preview(sh, BB_PAL_DARK);
                mini_preview(sh, BB_PAL_LIGHT);
            }
        }
    }
    cui_row(ui, .width = CUI_FILL, .gap = 8) {
        int eff = bb_theme_effective(t, 1);
        char lbl[64];
        snprintf(lbl, sizeof lbl, "%s \xC2\xB7 %s", bb_t(sh, "set.reset_current"), bb_t(sh, eff == BB_PAL_DARK ? "set.dark" : "set.light"));
        cui_spacer(ui);
        if (cui_button(ui, lbl, .variant = CUI_BUTTON_GHOST)) bb_theme_reset_palette(t, eff);
        if (cui_button(ui, bb_t(sh, "set.cancel"), .variant = CUI_BUTTON_OUTLINE, .disabled = !t->editing)) bb_theme_cancel(t);
        if (cui_button(ui, bb_t(sh, "set.apply"), .variant = CUI_BUTTON_PRIMARY, .disabled = !t->editing)) {
            bb_validation why;
            if (bb_ui_state_apply_theme(sh->st, &why) == BBF_OK)
                cui_toast(ui, bb_t(sh, sh->st->settings_status == BBF_OK ? "set.saved" : "set.not_persisted"),
                          .tone = sh->st->settings_status == BBF_OK ? CUI_TONE_SUCCESS : CUI_TONE_INFO);
        }
    }
    bb_panel_end(sh);
}

void bb_view_settings(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bb_location *loc = bb_router_current(&sh->st->router);
    int tabs[8], n = bb_router_tabs(bb_router_find_id("SET-01"), tabs, 8), i;
    cui_row(ui, .width = CUI_FILL, .gap = 20, .align = CUI_ALIGN_START) {
        cui_column(ui, .width = CUI_PX(250), .gap = 2) {
            /* UI-POLISH-08: Account -> account-settings (UserAccount), Updates -> updates (DownloadCircle01, was the generic
             * reload arrow refresh-cw, which stays only on the "Check for updates" action itself) */
            static const char *const icons[5] = { "settings", "package", "hard-drive", "account-settings", "updates" };
            for (i = 0; i < n; i++) {
                char key[40], id[24];
                snprintf(key, sizeof key, "screen.%s", bb_gen_screens[tabs[i]].id);
                snprintf(id, sizeof id, "set-tab-%d", i);
                if (bb_nav_row(sh, id, icons[i % 5], bb_t(sh, key), NULL, loc->index == tabs[i], false, false)) {
                    bbf_error e;
                    bb_router_navigate_id(&sh->st->router, bb_gen_screens[tabs[i]].id, NULL, 0, &e);
                }
            }
            cui_gap(ui, 12);
            cui_separator(ui);
            cui_gap(ui, 8);
            cui_text(ui, bb_identity_name(sh->st->locale), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
            cui_text(ui, bbf_build()->core_version, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR);
            cui_text(ui, bb_identity_publisher(sh->st->locale), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
            cui_text(ui, bb_identity_about(sh->st->locale), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
        }
        cui_column(ui, .width = CUI_FILL, .gap = 16) {
            const char *id = bb_router_id(loc->index);
            if (sh->st->router.state[loc->index] != BBF_ROUTE_AVAILABLE) bb_view_placeholder(sh, loc->index);
            else if (!strcmp(id, "SET-02")) bb_view_packages(sh);
            else if (!strcmp(id, "SET-05")) bb_view_updates(sh);
            else general_appearance(sh);
        }
    }
}
