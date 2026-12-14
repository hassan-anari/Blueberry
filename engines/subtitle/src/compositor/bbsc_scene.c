/* bbsc scene: bridges the documented compositor interface (bbsc.h) to the transferred feasibility renderer.
 * Builds the renderer's presentation view from canonical cues/words, resolves fonts from the Style, parses the optional
 * declarative template (or a built-in static one) and lets the resolved Style override it. I-SUBTITLE, PH06-I01. */
#include "bbsc.h"
#include "bbsc_tpl.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct bbsc_scene {
    bbsi_renderer *r;
    bbsi_tpl *t;
    bbsi_doc doc;
    char *text_arena;
    bbsc_cue *cues; int ncues;
    int w, h;
    int laid_out;
};

/* Built-in static template used when the document's StyleRef has no resolvable package: no animation, phrase layout,
 * centred lines. Everything visual it declares is overridden by the resolved Style. */
static const char k_static_template[] =
    "{\"schema\":\"blueberry.template/1\",\"id\":\"bb.static-builtin\",\"version\":\"1.0.0\","
    "\"name\":{\"fa\":\"\\u0633\\u0627\\u062f\\u0647\",\"en\":\"Static (built-in)\"},\"category\":\"minimal\","
    "\"languages\":[\"fa\",\"en\"],\"directions\":[\"rtl\",\"ltr\"],\"renderer\":{\"min\":\"0.1.0\",\"max\":\"0.999.0\"},"
    "\"requires\":[\"text.shaping.arabic\",\"text.bidi\",\"text.font_fallback\",\"layout.phrase\",\"layout.safe_area\",\"style.fill\"],"
    "\"provenance\":{\"author\":\"I-SUBTITLE\",\"method\":\"manual\",\"license\":\"CC0-1.0\"},"
    "\"fonts\":[{\"file\":\"Vazirmatn-Regular.ttf\"}],"
    "\"typography\":{\"size\":0.05,\"line_height\":1.3,\"word_gap\":0.28,\"digits\":\"keep\"},"
    "\"layout\":{\"mode\":\"phrase\",\"align\":\"center\",\"x\":0.5,\"y\":0.8,\"max_width\":0.9,\"max_lines\":3,\"max_chars\":42}}";

const char *bbsc_builtin_template_json(void) { return k_static_template; }

static void seterr(bbsc_err *e, int code, const char *fmt, const char *a) {
    if (!e) return;
    e->code = code;
    snprintf(e->msg, sizeof e->msg, fmt, a ? a : "");
}
static rgba_f col(bbsc_color c) { rgba_f o; o.r = c.r / 255.f; o.g = c.g / 255.f; o.b = c.b / 255.f; o.a = c.a / 255.f; return o; }

static const char *weight_name(int w) { return w < 450 ? "Regular" : w < 550 ? "Medium" : w < 650 ? "SemiBold" : "Bold"; }
static int font_in_dirs(const bbsc_scene_desc *d, const char *file) {
    char p[1400];
    for (int i = 0; i < d->nfont_mems; i++) if (d->font_mems[i].file && !strcmp(d->font_mems[i].file, file) && d->font_mems[i].data) return 1;
    for (int i = 0; i < d->nfont_dirs; i++) { bb_path_join(p, sizeof p, d->font_dirs[i], file); if (bb_file_exists(p)) return 1; }
    return 0;
}
static int family_ok(const char *f) {
    if (!f[0]) return 0;
    for (const char *c = f; *c; c++) if (!((*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == ' ' || *c == '-' || *c == '_')) return 0;
    return 1;
}

static int apply_style(bbsi_tpl *t, const bbsc_scene_desc *d, int W, int H, bbsc_err *e) {
    const bbsc_style *st = d->style;
    float scale = fminf((float)W / (float)d->ref_w, (float)H / (float)d->ref_h);
    float em = st->font_size_px * scale;
    /* PH06-I02 engine limits (F1): checked on the scaled values before anything is converted or allocated; refused, never
     * clamped. A word's own size (emphasis/highlight scaling from a template) keeps the renderer's 6..600 px ceiling; the
     * effect radii of every frame are checked again at draw time (bbsc_render.c effect_px). */
    { char m[200];
      if (!(em <= BBSC_MAX_EM_PX)) { snprintf(m, sizeof m, "Style.font_size_px scaled to this output is %.0f px; the engine limit is %d px", (double)em, BBSC_MAX_EM_PX);
          seterr(e, BBSC_E_UNSUPPORTED, "%s", m); return -1; }
      /* PH06-IJ-ADOPT01 (#68 O1): the effect-radius limits are checked at their mathematical value. The output scale is
       * computed in double from the integer sizes (a float scale such as 8192/1920 = 4.2667 made blur 120 a radius of
       * 256.00002 and refused it with "radius of 256 px ... limit is 256 px"), and a relative tolerance of 1e-9 absorbs
       * the binary representation error of the product only (far below any pixel: exact 256 is accepted, 256.0001 and
       * above refused). The limit itself is unchanged (BBSC_MAX_EFFECT_PX); the message prints the refused value with
       * enough digits that it never equals the limit. */
      const double sd = fmin((double)W / (double)d->ref_w, (double)H / (double)d->ref_h), lim = (double)BBSC_MAX_EFFECT_PX * (1.0 + 1e-9);
      if (st->has_outline > 0 && !((double)st->outline_px * sd <= lim)) { snprintf(m, sizeof m, "Style.outline.width_px scaled to this output is %.7g px; the engine limit is %d px",
          (double)st->outline_px * sd, BBSC_MAX_EFFECT_PX); seterr(e, BBSC_E_UNSUPPORTED, "%s", m); return -1; }
      if (st->has_shadow > 0) {
          double br = (double)st->shadow_blur * sd * 0.5, ox = fabs((double)st->shadow_dx * sd), oy = fabs((double)st->shadow_dy * sd);
          const double olim = (double)BBSC_MAX_OFFSET_PX * (1.0 + 1e-9);   /* #68 O1, same rule for the offset (QA D1_worst_accepted_8192) */
          if (!(br <= lim)) { if (br < 1e30) snprintf(m, sizeof m, "Style.shadow.blur gives a blur radius of %.7g px at this output size; the engine limit is %d px", br, BBSC_MAX_EFFECT_PX);
              else snprintf(m, sizeof m, "Style.shadow.blur is far beyond the engine limit of a %d px blur radius at this output size", BBSC_MAX_EFFECT_PX);
              seterr(e, BBSC_E_UNSUPPORTED, "%s", m); return -1; }
          if (!(ox <= olim) || !(oy <= olim)) { snprintf(m, sizeof m, "Style.shadow offset of %.7g px at this output size exceeds the engine limit %d px",
              ox > oy || oy != oy ? ox : oy, BBSC_MAX_OFFSET_PX); seterr(e, BBSC_E_UNSUPPORTED, "%s", m); return -1; }
      } }
    if (em < 1) em = 1;
    t->size = em / (float)H;
    /* font chain: Style family at its weight, then the shipped Persian and Latin families at the same weight */
    if (!family_ok(st->font_family)) { seterr(e, BBSC_E_ARG, "font_family '%s' is not a plain family name", st->font_family); return -1; }
    char fam[160]; size_t k = 0;
    for (const char *c = st->font_family; *c && k + 1 < sizeof fam; c++) if (*c != ' ') fam[k++] = *c;
    fam[k] = 0;
    t->nfonts = 0;
    char primary[200]; snprintf(primary, sizeof primary, "%s-%s.ttf", fam, weight_name(st->weight));
    if (!font_in_dirs(d, primary)) { seterr(e, BBSC_E_FONT, "font '%s' (Style.font_family + weight) is not installed in the font packages", primary); return -1; }
    snprintf(t->fonts[t->nfonts++], 128, "%s", primary);
    const char *fams[2] = {"Vazirmatn", "Inter"};
    for (int i = 0; i < 2 && t->nfonts < TPL_MAX_FONTS; i++) {
        if (!strcmp(fam, fams[i])) continue;
        char f[200]; snprintf(f, sizeof f, "%s-%s.ttf", fams[i], weight_name(st->weight));
        if (font_in_dirs(d, f)) snprintf(t->fonts[t->nfonts++], 128, "%s", f);
    }
    /* typography and colours: the resolved Style wins over the template.
     * PH06-I02 (F8): optional members follow one rule (IR-02, COMPOSITOR_INTERFACE §4): absent = the template's value,
     * null = the effect is off everywhere (base style and every state overlay), value = overrides the template's value.
     *   outline    <-> stroke (base; null also clears state stroke colour/width overrides)
     *   shadow     <-> drop shadow (base; null also clears state shadow overrides)
     *   highlight  <-> colour of words with CueWord.highlight (template states.highlight: fill/gradient, and its stroke and
     *                  glow colour when null); the active-word state is template animation and stays the template's
     *   background <-> phrase box / line box / word pill. A value replaces every background colour the template uses
     *                  (word pill: normal and important-word pill); null removes it, together with the foreground the
     *                  template pairs with its word pill (active-state fill and stroke width), so the active word falls
     *                  back to the Style fill and outline instead of e.g. dark text on nothing. */
    word_style *ov[7] = {&t->st_upcoming, &t->st_active, &t->st_past, &t->st_highlight, &t->st_price, &t->st_question, NULL};
    t->base.fill = col(st->fill); t->base.gradient = 0;
    if (st->has_outline > 0 && st->outline_px > 0) { t->base.stroke = col(st->outline); t->base.stroke_w = st->outline_px / st->font_size_px; }
    else if (st->has_outline) {   /* explicit null or width 0: no outline in any state */
        t->base.stroke.a = 0; t->base.stroke_w = 0;
        for (int i = 0; ov[i]; i++) ov[i]->set_mask &= ~(WS_STROKE | WS_STROKEW);
    }
    if (st->has_shadow > 0) { t->base.shadow = col(st->shadow); t->base.shadow_dx = st->shadow_dx / st->font_size_px;
        t->base.shadow_dy = st->shadow_dy / st->font_size_px; t->base.shadow_blur = st->shadow_blur / st->font_size_px; }
    else if (st->has_shadow < 0) { t->base.shadow.a = 0; for (int i = 0; ov[i]; i++) ov[i]->set_mask &= ~WS_SHADOW; }
    if (st->has_highlight > 0) { t->st_highlight.fill = col(st->highlight); t->st_highlight.set_mask |= WS_FILL; t->st_highlight.set_mask &= ~WS_FILL2; }
    else if (st->has_highlight < 0) t->st_highlight.set_mask &= ~(WS_FILL | WS_FILL2 | WS_STROKE | WS_GLOW);
    if (st->has_background > 0) {
        if (t->bg.kind == BG_NONE) { t->bg.kind = BG_LINE_BOX; t->bg.pad_x = 0.3f; t->bg.pad_y = 0.12f; t->bg.radius = 0.18f; }
        t->bg.color = col(st->background);
        t->bg.active_color = t->bg.color;   /* was kept for word pills: the important-word pill stayed the template colour */
    } else if (st->has_background < 0) {
        if (t->bg.kind == BG_WORD_PILL) t->st_active.set_mask &= ~(WS_FILL | WS_FILL2 | WS_STROKEW);
        t->bg.kind = BG_NONE;
    }
    t->safe_t = st->safe_top; t->safe_b = st->safe_bottom; t->safe_l = st->safe_left; t->safe_r = st->safe_right;
    t->x = 0.5f;
    t->max_chars = d->max_chars_per_line;
    return 0;
}

int bbsc_scene_new(const bbsc_scene_desc *d, int W, int H, bbsc_scene **out, bbsc_err *e) {
    if (!out) { seterr(e, BBSC_E_ARG, "out is NULL%s", NULL); return BBSC_E_ARG; }
    *out = NULL;
    if (!d || !d->style || W < 16 || H < 16 || W > 8192 || H > 8192 || d->ref_w < 1 || d->ref_h < 1 || d->ncues < 0 || d->nwords < 0 ||
        (d->ncues && !d->cues) || (d->nwords && !d->words) || d->style->font_size_px <= 0) {
        seterr(e, BBSC_E_ARG, "invalid scene descriptor%s", NULL); return BBSC_E_ARG; }
    bbsc_scene *s = (bbsc_scene *)calloc(1, sizeof *s);
    if (!s) { seterr(e, BBSC_E_NOMEM, "out of memory%s", NULL); return BBSC_E_NOMEM; }
    s->w = W; s->h = H;
    /* copy words (texts into one arena) and cues */
    size_t tl = 0;
    for (int i = 0; i < d->nwords; i++) tl += strlen(d->words[i].text ? d->words[i].text : "") + 1;
    s->text_arena = (char *)malloc(tl + 1);
    s->doc.w = (bbsi_word *)calloc((size_t)d->nwords + 1, sizeof(bbsi_word));
    s->doc.cue = (bbsi_cue *)calloc((size_t)d->ncues + 1, sizeof(bbsi_cue));
    s->cues = (bbsc_cue *)calloc((size_t)d->ncues + 1, sizeof(bbsc_cue));
    if (!s->text_arena || !s->doc.w || !s->doc.cue || !s->cues) { bbsc_scene_free(s); seterr(e, BBSC_E_NOMEM, "out of memory%s", NULL); return BBSC_E_NOMEM; }
    char *p = s->text_arena;
    for (int i = 0; i < d->nwords; i++) {
        const char *src = d->words[i].text ? d->words[i].text : ""; size_t n = strlen(src);
        memcpy(p, src, n + 1);
        bbsi_word *w = &s->doc.w[i]; w->text = p; p += n + 1;
        w->start_us = d->words[i].start_us; w->end_us = d->words[i].end_us; w->emphasis = d->words[i].emphasis; w->highlight = d->words[i].highlight != 0;
        w->phrase = -1;
    }
    s->doc.nw = d->nwords;
    for (int c = 0; c < d->ncues; c++) {
        const bbsc_cue *C = &d->cues[c];
        if (C->first_word < 0 || C->word_count < 0 || C->first_word + C->word_count > d->nwords || C->end_us <= C->start_us ||
            C->lines < 1 || C->lines > 3 || (c && C->start_us < d->cues[c - 1].end_us)) {
            bbsc_scene_free(s); seterr(e, BBSC_E_ARG, "cue table is not ordered/non-overlapping or has a bad word range%s", NULL); return BBSC_E_ARG; }
        s->cues[c] = *C;
        bbsi_cue *Q = &s->doc.cue[c];
        Q->start_us = C->start_us; Q->end_us = C->end_us; Q->max_lines = C->lines; Q->dir = (int)C->dir; Q->first = C->first_word; Q->count = C->word_count;
        for (int i = C->first_word; i < C->first_word + C->word_count; i++) s->doc.w[i].phrase = c;
    }
    s->doc.ncue = d->ncues; s->ncues = d->ncues;
    switch (d->style->anchor) {
    case BBSC_ANCHOR_CENTER: s->doc.anchor = BBSI_ANCHOR_CENTER; break;
    case BBSC_ANCHOR_TOP_CENTER: s->doc.anchor = BBSI_ANCHOR_TOP; break;
    case BBSC_ANCHOR_CUSTOM: s->doc.anchor = BBSI_ANCHOR_CUSTOM; break;
    default: s->doc.anchor = BBSI_ANCHOR_BOTTOM; break;
    }
    s->doc.pos_x = d->style->pos_x; s->doc.pos_y = d->style->pos_y;
    /* template */
    bbsi_err te; memset(&te, 0, sizeof te);
    s->t = bbsi_tpl_parse(d->template_json ? d->template_json : k_static_template, d->template_json && d->template_dir ? d->template_dir : "", &te);
    if (!s->t) { int code = te.code == BBSI_ECAP ? BBSC_E_UNSUPPORTED : BBSC_E_TEMPLATE; bbsc_scene_free(s); seterr(e, code, "template: %s", te.msg); return code; }
    if (d->template_json && d->template_params_json && bbsi_tpl_apply_params_json(s->t, d->template_params_json, &te)) {
        bbsc_scene_free(s); seterr(e, BBSC_E_TEMPLATE, "template parameter: %s", te.msg); return BBSC_E_TEMPLATE; }
    if (apply_style(s->t, d, W, H, e)) { int code = e ? e->code : BBSC_E_ARG; bbsc_scene_free(s); return code; }
    s->r = bbsi_render_new(&te);
    if (!s->r) { bbsc_scene_free(s); seterr(e, BBSC_E_NOMEM, "renderer: %s", te.msg); return BBSC_E_NOMEM; }
    bbsi_render_set_font_mems(s->r, d->font_mems, d->nfont_mems);
    for (int i = 0; i < d->nfont_dirs; i++) bbsi_render_add_font_dir(s->r, d->font_dirs[i]);
    if (bbsi_render_prepare(s->r, &s->doc, s->t, W, H, &te)) { bbsc_scene_free(s); seterr(e, BBSC_E_FONT, "%s", te.msg); return BBSC_E_FONT; }
    *out = s;
    return BBSC_OK;
}

int bbsc_scene_render(bbsc_scene *s, int64_t t_us, uint8_t *bgra, size_t stride, const volatile int *cancel, bbsc_stats *st) {
    return bbsc_scene_render_ex(s, t_us, bgra, stride, cancel, NULL, NULL, st, NULL);
}
int bbsc_scene_render_ex(bbsc_scene *s, int64_t t_us, uint8_t *bgra, size_t stride, const volatile int *cancel, bbsc_poll_fn poll, void *pctx,
                         bbsc_stats *st, bbsc_err *err) {
    if (!s || !bgra || stride < (size_t)s->w * 4 || stride > 0x7FFFFFFF) return BBSC_E_ARG;
    bbsi_frame f; f.w = s->w; f.h = s->h; f.stride = (int)stride; f.px = bgra;
    bbsi_render_stats rs; memset(&rs, 0, sizeof rs);
    int rc = bbsi_render_frame_ex(s->r, t_us, &f, cancel, poll, pctx, &rs);
    if (rc == BBSI_ELIMIT || rc == BBSI_ENOMEM) {
        seterr(err, rc == BBSI_ELIMIT ? BBSC_E_UNSUPPORTED : BBSC_E_NOMEM, "%s", bbsi_render_error(s->r));
        return rc == BBSI_ELIMIT ? BBSC_E_UNSUPPORTED : BBSC_E_NOMEM;
    }
    if (st) { st->words_drawn = rs.words_drawn; st->glyphs = rs.glyphs; st->lines = rs.lines; st->cues_shaped = rs.phrases_shaped;
              st->missing_glyphs = rs.missing_glyphs; st->font_fallbacks = rs.font_fallbacks; }
    return rc == BBSI_ECANCEL ? BBSC_CANCELLED : rc ? BBSC_E_ARG : BBSC_OK;
}

int bbsc_scene_active_cue(const bbsc_scene *s, int64_t t) {
    int lo = 0, hi = s->ncues - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        if (t < s->cues[mid].start_us) hi = mid - 1;
        else if (t >= s->cues[mid].end_us) lo = mid + 1;
        else return mid;
    }
    return -1;
}

int bbsc_scene_layout(bbsc_scene *s, const volatile int *cancel) {
    int rc = bbsi_render_shape_all(s->r, cancel);
    if (!rc) s->laid_out = 1;
    return rc == BBSI_ECANCEL ? BBSC_CANCELLED : BBSC_OK;
}
int bbsc_scene_word_box(const bbsc_scene *s, int i, bbsc_word_box *o) {
    int di = 0, line = 0, ph = 0, rtl = 0, g = 0, runs = 0; float x = 0, y = 0, w = 0, h = 0;
    if (bbsi_render_word_info(s->r, i, &di, &x, &y, &w, &h, &line, &ph, &rtl, &g, &runs)) return -1;
    o->word = di; o->cue = s->doc.w[di].phrase; o->line = line; o->rtl = rtl; o->glyphs = g; o->runs = runs; o->x = x; o->y = y; o->w = w; o->h = h;
    return 0;
}
int bbsc_scene_word_glyphs(const bbsc_scene *s, int i, unsigned *gids, unsigned *cl, int cap) {
    int n = bbsi_render_word_glyphs(s->r, i, gids, cap);
    if (n >= 0 && cl) bbsi_render_word_clusters(s->r, i, cl, cap);
    return n;
}

void bbsc_scene_free(bbsc_scene *s) {
    if (!s) return;
    bbsi_render_free(s->r);
    bbsi_tpl_free(s->t);
    free(s->text_arena); free(s->doc.w); free(s->doc.cue); free(s->cues);
    free(s);
}

const char *const *bbsc_capabilities(int *n) { return bbsi_renderer_capabilities(n); }
const char *bbsc_renderer_version(void) { return BBSI_RENDERER_VERSION; }
void bbsc_free(void *p) { free(p); }
