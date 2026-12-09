/* B-UI: Hugeicons icon font (owner decision 2026-12-08: Hugeicons Stroke Rounded Free supersedes Lucide). Owner: B-UI.
 * Renders every glyph of the embedded icon font through CUI's software renderer, the way the shell draws them:
 *   - every semantic id in the glyph table draws ink inside its em box (no empty / missing glyph);
 *   - every rtl=mirror id has a mirrored glyph that is the horizontal mirror of the LTR glyph (pixel compare);
 *   - the embedded font is the committed, verified one (SHA-256 of the resource equals the lock);
 *   - CUI widget icons: every CUI_ICON_* code point used below draws the same pixels as its semantic id.
 * Writes a contact sheet to the evidence folder. CUI_ICON_* coverage of the whole header is a build gate
 * (tools/bb_iconfont_check.py). Headless; not a Windows result. */
#include "bb_shell_priv.h"
#include "bbf_check.h"
#include <cui/cui_render.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct bb_res { const char *name; const unsigned char *data; size_t size; const char *sha256; } bb_res;
extern const bb_res bb_resources[];

#define CELL 40
#define GLYPH 24
#define COLS 16

typedef struct sheet { const char **glyphs; int n; } sheet;

static void paint(cui_ctx *ui, cui_rect r, void *user) {
    sheet *s = (sheet *)user;
    int i;
    for (i = 0; i < s->n; i++) {
        float x = r.x + (float)(i % COLS) * CELL + (CELL - GLYPH) / 2, y = r.y + (float)(i / COLS) * CELL + (CELL - GLYPH) / 2;
        cui_draw_text(ui, CUI_FONT_ICONS, GLYPH, (cui_vec2){ x, y }, (cui_color){ 0, 0, 0, 255 }, s->glyphs[i], -1);
    }
}

static int ink(const unsigned char *px, int stride, int cx, int cy, int mirror, unsigned char *out) {
    int x, y, n = 0;
    for (y = 0; y < CELL; y++)
        for (x = 0; x < CELL; x++) {
            int sx = mirror ? CELL - 1 - x : x;
            const unsigned char *q = px + (size_t)(cy * CELL + y) * (size_t)stride + (size_t)(cx * CELL + sx) * 4;
            unsigned char v = (unsigned char)(255 - q[0]);
            if (out) out[y * CELL + x] = v;
            n += v > 100;
        }
    return n;
}

int main(void) {
    const char *glyphs[512];
    int idx_ltr[256], idx_rtl[256], nm = 0, n = 0, i, w, h, rows;
    const bb_res *font = NULL;
    cui_sw_renderer *sw;
    cui_ctx_desc d;
    cui_ctx *ui;
    unsigned char *px;
    sheet s;
    static const struct { const char *cui, *sem; } cui_pairs[] = {
        { CUI_ICON_CHECK, "check" }, { CUI_ICON_X, "x" }, { CUI_ICON_CHEVRON_DOWN, "chevron-down" },
        { CUI_ICON_CHEVRON_RIGHT, "chevron-right" }, { CUI_ICON_SEARCH, "search" }, { CUI_ICON_BELL, "bell" },
        { CUI_ICON_LIST_CHECKS, "list-checks" }, { CUI_ICON_CIRCLE_HELP, "circle-help" }, { CUI_ICON_CIRCLE_USER, "circle-user" },
        { CUI_ICON_SPARKLES, "sparkles" }, { CUI_ICON_PLUS, "plus" }, { CUI_ICON_INFO, "info" },
        { CUI_ICON_TRIANGLE_ALERT, "triangle-alert" }, { CUI_ICON_REFRESH_CW, "refresh-cw" }, { CUI_ICON_INBOX, "inbox" },
        { CUI_ICON_WIFI, "wifi" }, { CUI_ICON_FOLDER_OPEN, "folder-open" }, { CUI_ICON_CHEVRONS_UP_DOWN, "chevrons-up-down" },
        { CUI_ICON_PLAY, "play" }, { CUI_ICON_SKIP_FORWARD, "skip-forward" },
    };
    const int npairs = (int)(sizeof cui_pairs / sizeof cui_pairs[0]);

    for (i = 0; bb_resources[i].name; i++)
        if (!strcmp(bb_resources[i].name, "Blueberry-Hugeicons-SR.ttf")) font = &bb_resources[i];
    CHECK(font != NULL);
    if (!font) return CHECK_DONE("test_ui_icons");
    CHECK(!strcmp(font->sha256, bb_icon_font_sha256));             /* embedded = committed = locked */
    CHECK(bb_icon_glyph_count >= 182);
    for (i = 0; i < bb_icon_glyph_count; i++) {
        CHECK(i == 0 || strcmp(bb_icon_glyphs[i - 1].name, bb_icon_glyphs[i].name) < 0);   /* sorted for lookup */
        CHECK(bb_icon_glyph_find(bb_icon_glyphs[i].name) == &bb_icon_glyphs[i]);
        glyphs[n++] = bb_icon_glyphs[i].utf8;
        if (bb_icon_glyphs[i].utf8_rtl) { idx_ltr[nm] = n - 1; idx_rtl[nm] = n; nm++; glyphs[n++] = bb_icon_glyphs[i].utf8_rtl; }
    }
    CHECK(bb_icon_glyph("no-such-icon", 0) == NULL);
    CHECK(bb_icon_glyph("send", 1) != bb_icon_glyph("send", 0));        /* directional: mirrored in RTL */
    CHECK(bb_icon_glyph("play", 1) == bb_icon_glyph("play", 0));        /* playback: never mirrored */
    CHECK(bb_icon_glyph("skip-forward", 1) == bb_icon_glyph("skip-forward", 0));
    CHECK(bb_icon_glyph("chart-line", 1) == bb_icon_glyph("chart-line", 0));   /* charts keep their axis */
    for (i = 0; i < npairs; i++) glyphs[n++] = cui_pairs[i].cui;

    rows = (n + COLS - 1) / COLS;
    w = COLS * CELL;
    h = rows * CELL;
    sw = cui_sw_create();
    cui_sw_set_threads(sw, 1);
    memset(&d, 0, sizeof d);
    d.renderer = cui_sw_iface(sw);
    d.theme = CUI_THEME_LIGHT;
    d.no_default_fonts = true;
    ui = cui_create(&d);
    CHECK(ui != NULL);
    if (!ui) return CHECK_DONE("test_ui_icons");
    {
        cui_font f = cui_font_load_memory(ui, font->data, font->size, false);
        CHECK(f >= 0);
        cui_font_set_role(ui, CUI_FONT_ICONS, f);
    }
    cui_set_viewport(ui, (float)w, (float)h, 1.0f);
    px = (unsigned char *)malloc((size_t)w * (size_t)h * 4);
    s.glyphs = glyphs;
    s.n = n;
    for (i = 0; i < 2; i++) {
        cui_begin_frame(ui, 1.0f / 60);
        cui_column_begin(ui, &(cui_box){ .width = CUI_FILL, .height = CUI_FILL, .bg = { 255, 255, 255, 255 } });
        cui_canvas(ui, "sheet", CUI_PX((float)w), CUI_PX((float)h), paint, &s, sizeof s);
        cui_box_end(ui);
        cui_end_frame(ui);
        cui_sw_render(sw, cui_get_draw_data(ui), px, w, h, w * 4, CUI_SW_RGBA);
    }
    {
        int empty = 0;
        for (i = 0; i < n; i++) {
            int k = ink(px, w * 4, i % COLS, i / COLS, 0, NULL);
            if (k < 12) { empty++; fprintf(stdout, "icons: glyph #%d draws no ink (%d px)\n", i, k); }
        }
        CHECK_EQ_INT(empty, 0);
        fprintf(stdout, "icons: %d glyphs drawn (%d semantic ids, %d mirrored, %d CUI code points), all with ink\n", n,
                bb_icon_glyph_count, nm, npairs);
    }
    {   /* mirrored glyph == horizontal mirror of the LTR glyph (within anti-aliasing) */
        unsigned char a[CELL * CELL], b[CELL * CELL];
        int bad = 0, k;
        for (i = 0; i < nm; i++) {
            long diff = 0, tot = 0;
            ink(px, w * 4, idx_ltr[i] % COLS, idx_ltr[i] / COLS, 1, a);
            ink(px, w * 4, idx_rtl[i] % COLS, idx_rtl[i] / COLS, 0, b);
            for (k = 0; k < CELL * CELL; k++) { diff += abs(a[k] - b[k]); tot += a[k]; }
            if (diff * 10 > tot) { bad++; fprintf(stdout, "icons: mirrored glyph #%d differs (%ld of %ld)\n", idx_rtl[i], diff, tot); }
        }
        CHECK_EQ_INT(bad, 0);
    }
    {   /* CUI widget code points draw exactly the semantic glyph */
        unsigned char a[CELL * CELL], b[CELL * CELL];
        int base = n - npairs, k;
        for (i = 0; i < npairs; i++) {
            const char *sem = bb_icon_glyph(cui_pairs[i].sem, 0);
            int j, at = -1;
            for (j = 0; j < base; j++) if (glyphs[j] == sem) at = j;
            CHECK(at >= 0);
            if (at < 0) continue;
            ink(px, w * 4, at % COLS, at / COLS, 0, a);
            ink(px, w * 4, (base + i) % COLS, (base + i) / COLS, 0, b);
            for (k = 0; k < CELL * CELL && a[k] == b[k]; k++) {}
            if (k != CELL * CELL) fprintf(stdout, "icons: CUI code point for %s differs from its semantic glyph\n", cui_pairs[i].sem);
            CHECK(k == CELL * CELL);
        }
    }
    {
        char path[512];
        snprintf(path, sizeof path, "%s/icons_hugeicons_contact_sheet.png", BB_UI_EVIDENCE);
        cui_write_png(path, px, w, h, w * 4);
    }
    free(px);
    cui_destroy(ui);
    cui_sw_destroy(sw);
    return CHECK_DONE("test_ui_icons");
}
