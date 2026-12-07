/* B-UI: generated native tokens match the frozen DESIGN_TOKENS.json and carry input provenance. Owner: B-UI. */
#include "bb_ui_core.h"
#include "bbf_check.h"
#include <string.h>

int main(void) {
    int i, j;
    CHECK(!strcmp(bb_gen_tok.revision, "0.3.0-final-design-closure"));
    CHECK_EQ_INT(BB_ROLE_COUNT, 16);
    CHECK_EQ_INT(BB_EDITABLE_COUNT, 7);
    CHECK(bb_gen_tok.dark[BB_ROLE_BACKGROUND] == 0x141413 && bb_gen_tok.light[BB_ROLE_BACKGROUND] == 0xF3F2EF);
    CHECK(bb_gen_tok.dark[BB_ROLE_ACCENT] == 0xC9C3A3 && bb_gen_tok.light[BB_ROLE_TEXT_MUTED] == 0x686660);
    CHECK(!strcmp(bb_gen_tok.role_names[BB_ROLE_TEXT_SECONDARY], "textSecondary"));
    CHECK(bb_gen_tok.contrast_normal == 4.5f && bb_gen_tok.contrast_large == 3.0f);
    CHECK(bb_gen_tok.body[0] == 14 && bb_gen_tok.page_title[1] == 28 && bb_gen_tok.spacing[5] == 32);
    CHECK(bb_gen_tok.control_height[0] == 36 && bb_gen_tok.radius_cards[1] == 12);
    CHECK(!strcmp(bb_gen_tok.font_latin, "Inter 4.1") && !strcmp(bb_gen_tok.font_persian, "Vazirmatn 33.003"));
    /* canvas roles are a separate class (theme switching never changes them) */
    CHECK_EQ_INT(BB_CANVAS_COUNT, 26);
    CHECK(!strcmp(bb_gen_canvas[0].name, "surface") && bb_gen_canvas[0].rgb == 0x111110);
    /* editable roles are the design's, in design order */
    CHECK(bb_gen_tok.editable[0] == BB_ROLE_BACKGROUND && bb_gen_tok.editable[6] == BB_ROLE_TEXT_SECONDARY);
    /* provenance: every generator input recorded with a SHA-256 */
    for (i = 0; i < 5; i++) {
        CHECK(strlen(bb_gen_input_sha256[i][1]) == 64);
        for (j = 0; j < 64; j++) CHECK((bb_gen_input_sha256[i][1][j] >= '0' && bb_gen_input_sha256[i][1][j] <= '9') ||
                                       (bb_gen_input_sha256[i][1][j] >= 'a' && bb_gen_input_sha256[i][1][j] <= 'f'));
    }
    CHECK(!strcmp(bb_gen_input_sha256[0][0], "docs/design/DESIGN_TOKENS.json"));
    return CHECK_DONE("test_ui_tokens");
}
