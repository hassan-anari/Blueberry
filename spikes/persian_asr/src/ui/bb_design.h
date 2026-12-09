/* Provenance: copied unchanged from Blueberry PR #4 @ 1718d50f1eae0c3f93c75f0cdd8149faf7d72e0b, spikes/native_media/src/ui/ (Phase 01A design tokens). */
/* Blueberry design-system tokens (feasibility prototype, Phase 01A).
 *
 * Single place where typography and iconography are decided. Components and
 * screens never name a font file, a family or a weight directly: they ask for a
 * role (bb_font_role) and the token table resolves it.
 *
 * Typography policy (owner requirement 2026-12-04, msg 0c7d792a):
 *   - Latin script  -> Inter 4.1        (SIL OFL 1.1), weights 400/500/600/700
 *   - Arabic script -> Vazirmatn 33.003 (SIL OFL 1.1), weights 400/500/600/700
 *   - Selection is per glyph/script and independent of the interface language:
 *     every UI role is an Inter face whose first fallback is the Vazirmatn face
 *     of the same weight, so Persian runs inside English UI (and Latin runs
 *     inside Persian UI) pick the right family automatically.
 *   - Fonts are loaded only from the application's own fonts/ directory
 *     (bundled). No system font lookup, no network.
 *   - Icons: Lucide, as embedded by CUI (CUI_FONT_ICONS, include/cui/cui_icons.h).
 *
 * Subtitle Studio typography is deliberately NOT part of this file: see
 * src/subs/bb_subfonts.h (separate catalogue, user imports allowed).
 */
#ifndef BB_DESIGN_H
#define BB_DESIGN_H

#include <cui/cui.h>
#include <stdbool.h>

typedef enum bb_weight { BB_W400 = 0, BB_W500, BB_W600, BB_W700, BB_WEIGHT_COUNT } bb_weight;

typedef enum bb_font_role {
    BB_FONT_BODY = 0,      /* 400 */
    BB_FONT_LABEL,         /* 500 */
    BB_FONT_TITLE,         /* 600 */
    BB_FONT_STRONG,        /* 700 */
    BB_FONT_ROLE_COUNT
} bb_font_role;

typedef enum bb_lang { BB_LANG_EN = 0, BB_LANG_FA = 1 } bb_lang;

typedef struct bb_type_scale {
    float caption, body, body_lg, h4, h3, h2, h1;   /* points */
    float line_height;                               /* multiplier */
} bb_type_scale;

typedef struct bb_design {
    cui_font face[BB_FONT_ROLE_COUNT];   /* resolved CUI font ids (Inter + Vazirmatn fallback) */
    cui_font latin[BB_WEIGHT_COUNT];
    cui_font persian[BB_WEIGHT_COUNT];
    bb_type_scale scale;
    bb_lang lang;
    bool dark;
    int fonts_loaded;                    /* number of font files successfully loaded (8 expected) */
    char error[256];
} bb_design;

/* File names, relative to the fonts directory. Exposed for the license inventory test. */
extern const char *const BB_LATIN_FONT_FILES[BB_WEIGHT_COUNT];
extern const char *const BB_PERSIAN_FONT_FILES[BB_WEIGHT_COUNT];

/* Loads the eight bundled faces from fonts_dir and binds CUI roles:
 * CUI_FONT_BODY=400, CUI_FONT_MEDIUM=500, CUI_FONT_DISPLAY=600. Returns false
 * (with d->error) when a face is missing; CUI's embedded fonts then remain. */
bool bb_design_init(bb_design *d, cui_ctx *ui, const char *fonts_dir);
/* Applies language (direction + strings) and theme. */
void bb_design_apply(bb_design *d, cui_ctx *ui, bb_lang lang, bool dark);
cui_font bb_font(const bb_design *d, bb_font_role role);

/* Icon tokens: the only icon names screens use (Lucide glyphs via CUI). */
const char *bb_icon(const char *token);

#endif
