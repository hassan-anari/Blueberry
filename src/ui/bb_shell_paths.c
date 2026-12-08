/* Local-path guidance UI (owner: B-UI; F-22 downstream requirement, INTEGRATION_ENABLEMENT.md).
 * One component for every place that takes a user path (import, package file, asset relink, and the LIB-01 local-file
 * check): it shows what bb_path_classify decided in plain localized words, never the core diagnostic, and offers
 * "Try again", which only classifies again. Nothing here opens, reads or hydrates the file. */
#include "bb_shell_priv.h"
#include <string.h>

int bb_path_guidance(bb_shell *sh, int verdict) {
    cui_ctx *ui = sh->ui;
    int retry = 0;
    if (verdict < 0) return 0;
    if (verdict == BB_PATH_LOCAL) {
        bb_status_line(sh, "circle-check", BB_ROLE_SUCCESS, bb_t(sh, "path.local"));
        return 0;
    }
    cui_column(ui, .gap = 10, .width = CUI_FILL, .pad = 14, .radius = 10, .bg = bb_c(sh, BB_ROLE_ELEVATED),
               .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .id = "path-guidance") {
        cui_row(ui, .gap = 10, .width = CUI_FILL) {
            bb_icon(sh, verdict == BB_PATH_ONLINE_ONLY ? "cloud-download" : "circle-alert", 18,
                    bb_c(sh, verdict == BB_PATH_ONLINE_ONLY ? BB_ROLE_INFO : BB_ROLE_WARNING));
            cui_text(ui, bb_t(sh, bb_path_verdict_key(verdict)), .font = sh->f_medium, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT),
                     .width = CUI_FILL);
        }
        if (verdict == BB_PATH_ONLINE_ONLY) {
            cui_text(ui, bb_t(sh, "path.online_only_body"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
            cui_text(ui, bb_t(sh, "path.online_only_how"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        } else if (verdict == BB_PATH_REFUSED) {
            cui_text(ui, bb_t(sh, "path.refused_body"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        }
        if (verdict != BB_PATH_INVALID && cui_button(ui, bb_t(sh, "path.retry"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM,
                                                     .icon = CUI_ICON_REFRESH_CW))
            retry = 1;
    }
    return retry;
}
