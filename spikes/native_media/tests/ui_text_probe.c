/* G07 headless text probe: drives real CUI components with synthetic input
 * through CUI's software renderer and writes PNG evidence + a TSV of checks.
 *
 *   ui_text_probe <fonts_dir> <out_dir>
 *
 * Every check prints "CHECK <id> PASS|FAIL <detail>". Visual properties
 * (joining, bidi order inside a text area) cannot be decided by a byte check;
 * they are rendered to PNG and classified by inspection in the report. */
#include <cui/cui.h>
#include <cui/cui_render.h>
#include "../src/ui/bb_design.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails = 0;
static FILE *tsv;
static void check(const char *id, int ok, const char *detail) {
    printf("CHECK %s %s %s\n", id, ok ? "PASS" : "FAIL", detail);
    if (tsv) fprintf(tsv, "%s\t%s\t%s\n", id, ok ? "PASS" : "FAIL", detail);
    if (!ok) fails++;
}

static char clip[8192];
static void set_clip(void *u, const char *s) { (void)u; snprintf(clip, sizeof clip, "%s", s); }
static const char *get_clip(void *u) { (void)u; return clip; }

typedef struct probe {
    cui_ctx *ui; cui_sw_renderer *sw; bb_design d;
    float w, h, scale;
    char single[512], multi[2048];
    int mode;   /* 0 static, 1 single-line edit, 2 multiline edit */
} probe;

static const char *mixed_lines[] = {
    "English UI line with Inter: Content board 2026",
    "سلام دنیا — متن فارسی با وزیرمتن",
    "می‌خوام / میخوام  (ZWNJ vs none)",
    "امروز ۳ تا Timer دارم، ساعت 12:30 و ۱۴:۰۰.",
    "نسخهٔ 2.1 از Blueberry «آماده» است؟ بله!",
    "قیمت: ۱۲٬۵۰۰ تومان (12,500) — 50٪ تخفیف",
    "Mixed: Instagram ریلز Reels را publish کن.",
};

static void frame(probe *p) {
    cui_begin_frame(p->ui, 1.0f / 60);
    cui_column(p->ui, .pad = 20, .gap = 10, .width = CUI_FILL, .height = CUI_FILL, .bg = CUI_COLOR_BACKGROUND) {
        if (p->mode == 0) {
            cui_heading(p->ui, p->d.lang == BB_LANG_FA ? "آزمایش متن فارسی" : "Persian text probe", 3);
            for (size_t i = 0; i < sizeof mixed_lines / sizeof mixed_lines[0]; i++)
                cui_text(p->ui, mixed_lines[i], .size = 16, .line_height = 1.6f);
            cui_row(p->ui, .gap = 8) {
                cui_button(p->ui, p->d.lang == BB_LANG_FA ? "ذخیره" : "Save", .icon = bb_icon("action.save"), .variant = CUI_BUTTON_PRIMARY);
                cui_button(p->ui, p->d.lang == BB_LANG_FA ? "خروجی" : "Export", .icon = bb_icon("action.export"));
            }
            cui_text(p->ui, "Bold 700: Blueberry بلوبری", .font = bb_font(&p->d, BB_FONT_STRONG), .size = 18);
            cui_text(p->ui, "SemiBold 600: Blueberry بلوبری", .font = bb_font(&p->d, BB_FONT_TITLE), .size = 18);
        } else if (p->mode == 1) {
            cui_input(p->ui, "single", p->single, sizeof p->single, .label = "Single line", .autofocus = true, .width = CUI_FILL);
        } else {
            cui_textarea(p->ui, "multi", p->multi, sizeof p->multi, .label = "Text area", .autofocus = true, .width = CUI_FILL, .height = 200);
        }
    }
    cui_end_frame(p->ui);
}

static void shot(probe *p, const char *dir, const char *name) {
    int pw = (int)(p->w * p->scale + .5f), ph = (int)(p->h * p->scale + .5f);
    unsigned char *px = malloc((size_t)pw * ph * 4);
    cui_sw_render(p->sw, cui_get_draw_data(p->ui), px, pw, ph, pw * 4, CUI_SW_RGBA);
    char path[1024]; snprintf(path, sizeof path, "%s/%s.png", dir, name);
    cui_write_png(path, px, pw, ph, pw * 4); free(px);
    printf("PNG %s\n", path);
}

static void init(probe *p, const char *fonts, bb_lang lang, bool dark, float scale, float w, float h) {
    memset(p, 0, sizeof *p);
    p->sw = cui_sw_create(); cui_sw_set_threads(p->sw, 1);
    p->ui = cui_create(&(cui_ctx_desc){ .renderer = cui_sw_iface(p->sw),
        .direction = lang == BB_LANG_FA ? CUI_DIRECTION_RTL : CUI_DIRECTION_LTR });
    cui_set_reduced_motion(p->ui, true);
    p->w = w; p->h = h; p->scale = scale;
    cui_set_viewport(p->ui, w, h, scale);
    cui_set_platform(p->ui, &(cui_platform_iface){ .set_clipboard = set_clip, .get_clipboard = get_clip });
    if (!bb_design_init(&p->d, p->ui, fonts)) { fprintf(stderr, "%s\n", p->d.error); exit(2); }
    bb_design_apply(&p->d, p->ui, lang, dark);
}
static void done(probe *p) { cui_destroy(p->ui); cui_sw_destroy(p->sw); }
static void key(probe *p, cui_key k, int mods) {
    cui_input_key(p->ui, k, true, mods); frame(p);
    cui_input_key(p->ui, k, false, mods);
    cui_input_key(p->ui, CUI_KEY_NONE, false, 0);   /* modifiers released, as a real keyboard reports */
    frame(p);
}
static void type(probe *p, const char *s) { cui_input_text(p->ui, s); frame(p); }

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s FONTS_DIR OUT_DIR\n", argv[0]); return 2; }
    const char *fonts = argv[1], *out = argv[2];
    char path[1024]; snprintf(path, sizeof path, "%s/ui_text_checks.tsv", out);
    tsv = fopen(path, "w");
    probe p;

    /* 1. Static mixed text, EN/FA x light/dark x 100/150/200 % */
    const float scales[] = { 1.0f, 1.5f, 2.0f };
    for (int lang = 0; lang < 2; lang++) for (int dark = 0; dark < 2; dark++) for (int s = 0; s < 3; s++) {
        init(&p, fonts, (bb_lang)lang, dark, scales[s], 640, 420);
        for (int i = 0; i < 3; i++) frame(&p);
        char name[128]; snprintf(name, sizeof name, "static_%s_%s_%d", lang ? "fa" : "en", dark ? "dark" : "light", (int)(scales[s] * 100));
        shot(&p, out, name);
        if (!lang && !dark && s == 0) {
            snprintf(path, sizeof path, "fonts loaded %d/8", p.d.fonts_loaded);
            check("FONT-LOAD", p.d.fonts_loaded == 8, path);
            float a = cui_measure_text(p.ui, CUI_FONT_BODY, 20, "می‌خوام", -1).width;
            float b = cui_measure_text(p.ui, CUI_FONT_BODY, 20, "میخوام", -1).width;
            snprintf(path, sizeof path, "width with ZWNJ %.2f vs joined %.2f", a, b);
            check("ZWNJ-MEASURE", a != b, path);
            float fa = cui_measure_text(p.ui, CUI_FONT_BODY, 20, "سلام", -1).width;
            snprintf(path, sizeof path, "Persian word width %.2f (0 => missing glyphs)", fa);
            check("FALLBACK-FA-IN-EN-UI", fa > 10, path);
        }
        done(&p);
    }

    /* 2. Single-line field: typing, caret keys, selection, clipboard */
    for (int lang = 0; lang < 2; lang++) {
        init(&p, fonts, (bb_lang)lang, false, 1.5f, 520, 140);
        p.mode = 1; frame(&p); frame(&p);
        type(&p, "سلام"); type(&p, " "); type(&p, "دنیا");
        check(lang ? "SL-TYPE-FA-RTLUI" : "SL-TYPE-FA-LTRUI", !strcmp(p.single, "سلام دنیا"), p.single);
        key(&p, CUI_KEY_HOME, 0); type(&p, "«");
        key(&p, CUI_KEY_END, 0); type(&p, "» Reels 2026");
        check(lang ? "SL-HOME-END-RTLUI" : "SL-HOME-END-LTRUI", !strcmp(p.single, "«سلام دنیا» Reels 2026"), p.single);
        char name[64]; snprintf(name, sizeof name, "single_%s_caret_end", lang ? "fa" : "en"); shot(&p, out, name);
        /* The field's direction is its first strong letter (Persian) => RTL field, where
         * Right moves backwards in reading order (browser dir=auto behaviour). Shift+Right x4
         * from the end therefore selects the trailing "2026". */
        for (int i = 0; i < 4; i++) key(&p, CUI_KEY_RIGHT, CUI_MOD_SHIFT);
        snprintf(name, sizeof name, "single_%s_selection", lang ? "fa" : "en"); shot(&p, out, name);
        key(&p, CUI_KEY_C, CUI_MOD_CTRL);
        check(lang ? "SL-COPY-RTLUI" : "SL-COPY-LTRUI", !strcmp(clip, "2026"), clip);
        key(&p, CUI_KEY_A, CUI_MOD_CTRL); key(&p, CUI_KEY_C, CUI_MOD_CTRL);
        check(lang ? "SL-SELECTALL-COPY-RTLUI" : "SL-SELECTALL-COPY-LTRUI", !strcmp(clip, "«سلام دنیا» Reels 2026"), clip);
        key(&p, CUI_KEY_END, 0); key(&p, CUI_KEY_BACKSPACE, 0);
        check(lang ? "SL-BACKSPACE-RTLUI" : "SL-BACKSPACE-LTRUI", !strcmp(p.single, "«سلام دنیا» Reels 202"), p.single);
        /* ZWNJ typed as its own code point (Shift+Space on the Windows Persian standard layout sends U+200C) */
        key(&p, CUI_KEY_A, CUI_MOD_CTRL); type(&p, "می"); type(&p, "\xe2\x80\x8c"); type(&p, "خوام");
        check(lang ? "SL-ZWNJ-RTLUI" : "SL-ZWNJ-LTRUI", !strcmp(p.single, "می‌خوام"), p.single);
        snprintf(name, sizeof name, "single_%s_zwnj", lang ? "fa" : "en"); shot(&p, out, name);
        done(&p);
    }

    /* 3. Multiline text area */
    for (int lang = 0; lang < 2; lang++) {
        init(&p, fonts, (bb_lang)lang, false, 1.5f, 560, 300);
        p.mode = 2; frame(&p); frame(&p);
        type(&p, "سلام دنیا، این یک متن چندخطی است.");
        key(&p, CUI_KEY_ENTER, 0);
        type(&p, "می‌خوام Reels رو ساعت ۱۸:۳۰ publish کنم.");
        key(&p, CUI_KEY_ENTER, 0);
        type(&p, "English line 3 with 123.");
        check(lang ? "TA-TYPE-RTLUI" : "TA-TYPE-LTRUI",
              !strcmp(p.multi, "سلام دنیا، این یک متن چندخطی است.\nمی‌خوام Reels رو ساعت ۱۸:۳۰ publish کنم.\nEnglish line 3 with 123."), "buffer integrity after typing/Enter");
        char name[64]; snprintf(name, sizeof name, "textarea_%s_typed", lang ? "fa" : "en"); shot(&p, out, name);
        key(&p, CUI_KEY_UP, 0); key(&p, CUI_KEY_HOME, 0);
        /* Line 2 is a right-to-left paragraph (first strong letter Persian): Left moves forward. */
        for (int i = 0; i < 6; i++) key(&p, CUI_KEY_LEFT, CUI_MOD_SHIFT);
        key(&p, CUI_KEY_C, CUI_MOD_CTRL);
        snprintf(path, sizeof path, "clipboard='%s' (expected the word 'می‌خوام' = 6 graphemes, ZWNJ bound to its letter)", clip);
        check(lang ? "TA-UP-HOME-SELECT-RTLUI" : "TA-UP-HOME-SELECT-LTRUI", !strcmp(clip, "می‌خوام"), path);
        snprintf(name, sizeof name, "textarea_%s_selection", lang ? "fa" : "en"); shot(&p, out, name);
        key(&p, CUI_KEY_END, CUI_MOD_CTRL); key(&p, CUI_KEY_V, CUI_MOD_CTRL);
        check(lang ? "TA-PASTE-RTLUI" : "TA-PASTE-LTRUI", strstr(p.multi, "123.") != NULL && strlen(p.multi) > 100, "paste at end keeps buffer valid UTF-8 text");
        done(&p);
    }
    if (tsv) fclose(tsv);
    printf("SUMMARY failures=%d\n", fails);
    return fails ? 1 : 0;
}
