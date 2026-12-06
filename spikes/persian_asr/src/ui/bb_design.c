/* Provenance: copied unchanged from Blueberry PR #4 @ 1718d50f1eae0c3f93c75f0cdd8149faf7d72e0b, spikes/native_media/src/ui/ (Phase 01A design tokens). */
#include "bb_design.h"
#include <cui/cui_icons.h>
#include <stdio.h>
#include <string.h>

const char *const BB_LATIN_FONT_FILES[BB_WEIGHT_COUNT] = {
    "Inter-Regular.ttf", "Inter-Medium.ttf", "Inter-SemiBold.ttf", "Inter-Bold.ttf" };
const char *const BB_PERSIAN_FONT_FILES[BB_WEIGHT_COUNT] = {
    "Vazirmatn-Regular.ttf", "Vazirmatn-Medium.ttf", "Vazirmatn-SemiBold.ttf", "Vazirmatn-Bold.ttf" };

/* Persian strings for CUI's built-in calendar components (Gregorian names in Persian;
 * Solar Hijri conversion is a Phase 03 concern and is not claimed here). */
static const cui_strings fa_strings = {
    .month = { "ژانویه","فوریه","مارس","آوریل","مه","ژوئن","ژوئیه","اوت","سپتامبر","اکتبر","نوامبر","دسامبر" },
    .month_short = { "ژان","فور","مار","آور","مه","ژوئن","ژوئیه","اوت","سپت","اکت","نوا","دسا" },
    .weekday = { "دوشنبه","سه‌شنبه","چهارشنبه","پنجشنبه","جمعه","شنبه","یکشنبه" },
    .weekday_short = { "دو","سه","چه","پن","جم","شن","یک" },
    .weekday_min = { "د","س","چ","پ","ج","ش","ی" },
    .today = "امروز",
};

static cui_font load(bb_design *d, cui_ctx *ui, const char *dir, const char *file) {
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", dir, file);
    cui_font f = cui_font_load_file(ui, path);
    if (f < 0) snprintf(d->error, sizeof d->error, "font not loaded: %s", path);
    else d->fonts_loaded++;
    return f;
}

bool bb_design_init(bb_design *d, cui_ctx *ui, const char *fonts_dir) {
    memset(d, 0, sizeof *d);
    d->scale = (bb_type_scale){ .caption = 12, .body = 14, .body_lg = 16, .h4 = 17, .h3 = 20, .h2 = 26, .h1 = 32,
                                .line_height = 1.6f };   /* Persian needs taller lines than CUI's 1.45 default */
    bool ok = true;
    for (int w = 0; w < BB_WEIGHT_COUNT; w++) {
        d->latin[w] = load(d, ui, fonts_dir, BB_LATIN_FONT_FILES[w]);
        d->persian[w] = load(d, ui, fonts_dir, BB_PERSIAN_FONT_FILES[w]);
        if (d->latin[w] < 0 || d->persian[w] < 0) { ok = false; continue; }
        /* Script-based selection: Latin glyphs exist in Inter and are taken from it;
         * Arabic-script glyphs (and Persian digits / punctuation) are missing from Inter
         * and fall back to the Vazirmatn face of the same weight. */
        cui_font_add_fallback(ui, d->latin[w], d->persian[w]);
        cui_font_add_fallback(ui, d->latin[w], CUI_FONT_ICONS);
        d->face[w] = d->latin[w];
    }
    if (!ok) return false;
    cui_font_set_role(ui, CUI_FONT_BODY, d->face[BB_FONT_BODY]);
    cui_font_set_role(ui, CUI_FONT_MEDIUM, d->face[BB_FONT_LABEL]);
    cui_font_set_role(ui, CUI_FONT_DISPLAY, d->face[BB_FONT_TITLE]);
    /* CUI_FONT_MONO stays Geist Mono (code/log views only); CUI_FONT_ICONS stays Lucide. */
    cui_theme *t = cui_theme_get(ui);
    t->text_xs = 11; t->text_sm = d->scale.caption; t->text_body = d->scale.body; t->text_lg = d->scale.body_lg;
    t->heading[0] = d->scale.h1; t->heading[1] = d->scale.h2; t->heading[2] = d->scale.h3; t->heading[3] = d->scale.h4;
    return true;
}

void bb_design_apply(bb_design *d, cui_ctx *ui, bb_lang lang, bool dark) {
    d->lang = lang;
    d->dark = dark;
    cui_set_theme(ui, dark ? CUI_THEME_DARK : CUI_THEME_LIGHT);
    cui_set_strings(ui, lang == BB_LANG_FA ? &fa_strings : NULL);
}

cui_font bb_font(const bb_design *d, bb_font_role role) {
    return (role >= 0 && role < BB_FONT_ROLE_COUNT && d->fonts_loaded) ? d->face[role] : CUI_FONT_BODY;
}

typedef struct { const char *token, *glyph; } bb_icon_token;
static const bb_icon_token icons[] = {
    { "nav.overview", CUI_ICON_LAYOUT_DASHBOARD }, { "nav.board", CUI_ICON_LAYOUT_DASHBOARD },
    { "nav.calendar", CUI_ICON_CALENDAR }, { "nav.media", CUI_ICON_VIDEO }, { "nav.subtitles", CUI_ICON_TYPE },
    { "nav.analytics", CUI_ICON_CHART_LINE }, { "nav.agent", CUI_ICON_SPARKLES }, { "nav.settings", CUI_ICON_SETTINGS },
    { "nav.text", CUI_ICON_FILE_TEXT }, { "media.play", CUI_ICON_PLAY }, { "media.pause", CUI_ICON_PAUSE },
    { "media.back", CUI_ICON_SKIP_BACK }, { "media.forward", CUI_ICON_SKIP_FORWARD }, { "media.audio", CUI_ICON_AUDIO_LINES },
    { "media.cut", CUI_ICON_SCISSORS }, { "action.save", CUI_ICON_SAVE }, { "action.export", CUI_ICON_DOWNLOAD },
    { "action.import", CUI_ICON_UPLOAD }, { "action.copy", CUI_ICON_COPY }, { "theme.light", CUI_ICON_SUN },
    { "theme.dark", CUI_ICON_MOON }, { "chat", CUI_ICON_MESSAGE_SQUARE }, { "mic", CUI_ICON_MIC },
    { "status.ok", CUI_ICON_CIRCLE_CHECK }, { "status.error", CUI_ICON_CIRCLE_X }, { "status.warn", CUI_ICON_TRIANGLE_ALERT },
};

const char *bb_icon(const char *token) {
    for (size_t i = 0; i < sizeof icons / sizeof icons[0]; i++)
        if (!strcmp(icons[i].token, token)) return icons[i].glyph;
    return CUI_ICON_CIRCLE_HELP;
}
