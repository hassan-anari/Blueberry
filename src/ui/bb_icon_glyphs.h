/* Blueberry icon font glyph table (owner: B-UI, internal).
 * One icon set in the executable: Hugeicons Stroke Rounded (free, @hugeicons/core-free-icons 4.4.0, MIT), owner
 * decision 2026-12-08 superseding Lucide 0.468.0. assets/ui/icons/Blueberry-Hugeicons-SR.ttf is the CUI_FONT_ICONS
 * font: CUI widgets reach it through their CUI_ICON_* code points, the shell through these semantic ids (the former
 * Lucide names), each with a Blueberry code point that CUI never swaps and, for rtl=mirror ids, a mirrored glyph.
 * The table is generated and gated by tools/bb_iconfont_check.py (every name used exists; every CUI icon covered). */
#ifndef BB_ICON_GLYPHS_H
#define BB_ICON_GLYPHS_H
#include <stddef.h>
typedef struct bb_icon_glyph_def {
    const char *name;       /* semantic id, e.g. "chevrons-left", "send" */
    const char *utf8;       /* the glyph as drawn in LTR (and for every rtl=fixed id) */
    const char *utf8_rtl;   /* mirrored glyph for rtl=mirror ids, NULL otherwise */
} bb_icon_glyph_def;
extern const bb_icon_glyph_def bb_icon_glyphs[];
extern const int bb_icon_glyph_count;
extern const char bb_icon_font_sha256[];
const bb_icon_glyph_def *bb_icon_glyph_find(const char *name);
/* UTF-8 string of the glyph for this id; rtl selects the mirrored variant where the map says so. NULL if unknown. */
const char *bb_icon_glyph(const char *name, int rtl);
#endif
