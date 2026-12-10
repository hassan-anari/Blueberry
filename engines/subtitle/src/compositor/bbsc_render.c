/* Shared subtitle compositor core. Transferred from PR #8 tested source 9cceb5de spikes/subtitle_intelligence/src/render.c
 * (the reviewed feasibility compositor) and adapted for subtitle@1 by I-SUBTITLE (PH06-I01):
 *   - input is the presentation view of a canonical blueberry.subtitle.v1 document (bbsi_doc in bbsc_legacy.h): cue
 *     visibility = Cue.start_us..end_us, per-cue line budget (Cue.lines) and paragraph direction (Cue.direction);
 *   - highlights/emphasis only from CueWord (no lexical price/question classes, no subject mask);
 *   - anchor placement (bottom/center/top/custom) inside the safe area instead of the template's fixed y;
 *   - output is premultiplied BGRA; frame time is an explicit argument and the only time source;
 *   - shaping is lazy per cue (one preview frame of a long document shapes only the visible cue) and cancellable;
 *   - glyph clusters are kept for grapheme/joining verification.
 * The algorithmic core (bidi, per-run shaping, font fallback, line breaking, rasterisation, stroking, blur, animation
 * evaluation, compositing) is unchanged. Pure function of (document, template, size, time); preview and a future
 * render@1 export call the same code through bbsc.h.
 * Original header: HarfBuzz shaping (per bidi run inside each word: connected Persian letters are never split),
 * FriBidi paragraph levels + L2 reordering at word granularity, FreeType rasterisation and stroking, CPU compositing.
 * One pure function of (document, template, size, time) => premultiplied RGBA overlay. Preview and export call the same code. */
#include "bbsc_tpl.h"
#include "bbsc.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_GLYPH_H
#include FT_STROKER_H
#include <hb.h>
#include <hb-ft.h>
#include <fribidi.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_FACES 24
#define MAX_RUNS 8
typedef struct { char file[128]; FT_Face face; hb_font_t *hb; int px; } face_slot;
typedef struct { int face; int rtl; int nglyphs; unsigned *gid; unsigned *cl; int *x, *y; int adv; } run_t; /* 26.6 positions */
typedef struct { uint8_t *a; int w, h; int ox, oy; } cov_t;   /* coverage bitmap, origin = pen origin offset */
typedef struct wsprite {
    int doc_index; int vis_index; int phrase; int line;
    float size_px; int level; int rtl;
    int nruns; run_t runs[MAX_RUNS];
    int adv_px; int asc_px, desc_px;
    cov_t fill; cov_t stroke[3]; int stroke_px[3]; int nstroke;
    cov_t blur_cache; int blur_px;
    float x, y;            /* centre of the word box in output pixels (layout) */
    float w, h;
    int highlight, price, question;
    int64_t ws, we, act_end;
    char text[1024];   /* PH06-I02: was 256 bytes, which truncated words of more than ~127 Persian letters (contract: 200 characters) */
} wsprite;
typedef struct phrase_t { int first, last; int64_t start, end, vis_start, vis_end; float x0, y0, x1, y1; int question; int nlines;
    int max_lines, dir, rtl, shaped; } phrase_t;

struct bbsi_renderer {
    char dirs[4][1024]; int ndirs;
    const struct bbsc_font_mem *mems; int nmems;   /* PH06-IJ-ADOPT01: verified font bytes (asset views) */
    FT_Library ft; face_slot faces[MAX_FACES]; int nfaces;
    int chain[TPL_MAX_FONTS + 3]; int nchain;
    const bbsi_tpl *t; const bbsi_doc *d; int W, H; float em;
    wsprite *ws; int nws; phrase_t *ph; int nph;
    int missing, fallbacks, shaped;
    /* PH06-I02: stop/limit state of the frame being drawn (F1, F6) */
    const volatile int *cancel; int (*poll)(void *); void *poll_ctx; unsigned tick;
    int stop;            /* 0 running, BBSI_ECANCEL, BBSI_ELIMIT, BBSI_ENOMEM */
    char err[200];
};

/* bounded polling: the host cancel flag on every call, the caller's poll (cancel_all epoch + deadline clock) every 8th call.
 * Callers invoke it per glyph, per blur/compositing row and per word, so the work between two polls is bounded by one
 * row of at most BBSC_MAX_COVERAGE / height pixels or one glyph. */
static int should_stop(bbsi_renderer *r) {
    if (r->stop) return 1;
    if (r->cancel && *r->cancel) { r->stop = BBSI_ECANCEL; return 1; }
    if (r->poll && (r->tick++ & 7) == 0 && r->poll(r->poll_ctx)) { r->stop = BBSI_ECANCEL; return 1; }
    return 0;
}
static int fail(bbsi_renderer *r, int code, const char *fmt, double v) {
    if (!r->stop) { r->stop = code; snprintf(r->err, sizeof r->err, fmt, v); }
    return -1;
}
/* effect radius in output pixels, checked before any conversion to int (F1: non-finite or huge values never reach lroundf) */
static int effect_px(bbsi_renderer *r, float v, const char *what, int *out) {   /* float: same rounding as before (golden frames) */
    if (!(v >= 0) || v > BBSC_MAX_EFFECT_PX + 0.49f) {
        char fmt[160]; snprintf(fmt, sizeof fmt, "%s radius %%.2f px at this output size exceeds the engine limit %d px", what, BBSC_MAX_EFFECT_PX);   /* #68 O1: never prints the limit itself */
        return fail(r, BBSI_ELIMIT, fmt, v != v ? -1.0 : (double)v);
    }
    *out = (int)lroundf(v);
    return 0;
}
const char *bbsi_render_error(const bbsi_renderer *r) { return r && r->err[0] ? r->err : ""; }

/* ------------------------------------------------------------------ fonts */
static int load_face(bbsi_renderer *r, const char *file, const char *pkg_dir) {
    for (int i = 0; i < r->nfaces; i++) if (!strcmp(r->faces[i].file, file)) return i;
    if (r->nfaces >= MAX_FACES) return -1;
    char p[1300]; FT_Face f = NULL;
    if (pkg_dir && pkg_dir[0]) { bb_path_join(p, sizeof p, pkg_dir, file); if (bb_file_exists(p) && !FT_New_Face(r->ft, p, 0, &f)) goto ok; }
    for (int i = 0; i < r->nmems; i++) if (r->mems[i].file && !strcmp(r->mems[i].file, file) && r->mems[i].data && r->mems[i].len <= 0x7fffffff &&
        !FT_New_Memory_Face(r->ft, r->mems[i].data, (FT_Long)r->mems[i].len, 0, &f)) goto ok;
    for (int i = 0; i < r->ndirs; i++) { bb_path_join(p, sizeof p, r->dirs[i], file); if (bb_file_exists(p) && !FT_New_Face(r->ft, p, 0, &f)) goto ok; }
    return -1;
ok:;
    face_slot *s = &r->faces[r->nfaces]; snprintf(s->file, sizeof s->file, "%s", file); s->face = f; s->px = 0;
    FT_Set_Pixel_Sizes(f, 0, 64); s->px = 64;
    s->hb = hb_ft_font_create_referenced(f);
    return r->nfaces++;
}
static void face_size(bbsi_renderer *r, int fi, int px) {
    face_slot *s = &r->faces[fi]; if (s->px == px) return;
    FT_Set_Pixel_Sizes(s->face, 0, (FT_UInt)px); s->px = px; hb_ft_font_changed(s->hb);
}
bbsi_renderer *bbsi_render_new(bbsi_err *e) {
    bbsi_renderer *r = (bbsi_renderer *)calloc(1, sizeof *r);
    if (!r) { bbsi_seterr(e, BBSI_ELIMIT, "out of memory"); return NULL; }
    if (FT_Init_FreeType(&r->ft)) { bbsi_seterr(e, BBSI_EIO, "FreeType init failed"); free(r); return NULL; }
    return r;
}
void bbsi_render_set_font_mems(bbsi_renderer *r, const struct bbsc_font_mem *mems, int n) { r->mems = mems; r->nmems = n > 0 ? n : 0; }
int bbsi_render_add_font_dir(bbsi_renderer *r, const char *dir) { if (r->ndirs >= 4) return -1; snprintf(r->dirs[r->ndirs++], 1024, "%s", dir); return 0; }
static void free_layout(bbsi_renderer *r) {
    for (int i = 0; i < r->nws; i++) {
        wsprite *s = &r->ws[i];
        for (int k = 0; k < s->nruns; k++) { free(s->runs[k].gid); free(s->runs[k].cl); free(s->runs[k].x); free(s->runs[k].y); }
        free(s->fill.a); for (int k = 0; k < s->nstroke; k++) free(s->stroke[k].a); free(s->blur_cache.a);
    }
    free(r->ws); r->ws = NULL; r->nws = 0; free(r->ph); r->ph = NULL; r->nph = 0;
}
void bbsi_render_free(bbsi_renderer *r) {
    if (!r) return; free_layout(r);
    for (int i = 0; i < r->nfaces; i++) { hb_font_destroy(r->faces[i].hb); FT_Done_Face(r->faces[i].face); }
    FT_Done_FreeType(r->ft); free(r);
}

/* ------------------------------------------------------------------ shaping */
static int face_has_all(bbsi_renderer *r, int fi, const uint32_t *cp, int n) {
    for (int i = 0; i < n; i++) {
        uint32_t c = cp[i];
        if (c == 0x200C || c == 0x200D || c == 0x200E || c == 0x200F || c == ' ' || c == 0xFE0F) continue;
        if (!FT_Get_Char_Index(r->faces[fi].face, c)) return 0;
    }
    return 1;
}
/* a token with any ASCII letter is a Latin term (product names, resolutions, codecs): its digits stay as written */
static int has_latin_letter(const char *w) { for (; *w; w++) if ((*w >= 'A' && *w <= 'Z') || (*w >= 'a' && *w <= 'z')) return 1; return 0; }
static void shape_run(bbsi_renderer *r, run_t *ru, const uint32_t *cp, int n, int rtl, int px) {
    int fi = -1;
    for (int k = 0; k < r->nchain; k++) if (face_has_all(r, r->chain[k], cp, n)) { fi = r->chain[k]; if (k > 0) r->fallbacks++; break; }
    if (fi < 0) { fi = r->chain[0]; r->missing++; }
    face_size(r, fi, px);
    hb_buffer_t *b = hb_buffer_create();
    hb_buffer_add_utf32(b, cp, n, 0, n);
    hb_buffer_set_direction(b, rtl ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
    hb_buffer_guess_segment_properties(b);
    if (rtl) { hb_buffer_set_script(b, HB_SCRIPT_ARABIC); hb_buffer_set_language(b, hb_language_from_string("fa", -1)); }
    hb_shape(r->faces[fi].hb, b, NULL, 0);
    unsigned ng; hb_glyph_info_t *gi = hb_buffer_get_glyph_infos(b, &ng); hb_glyph_position_t *gp = hb_buffer_get_glyph_positions(b, &ng);
    ru->face = fi; ru->rtl = rtl; ru->nglyphs = (int)ng;
    ru->gid = (unsigned *)malloc(sizeof(unsigned) * (ng + 1)); ru->cl = (unsigned *)malloc(sizeof(unsigned) * (ng + 1));
    ru->x = (int *)malloc(sizeof(int) * (ng + 1)); ru->y = (int *)malloc(sizeof(int) * (ng + 1));
    if (!ru->gid || !ru->cl || !ru->x || !ru->y) {   /* PH06-I02: allocation failure reported, never dereferenced */
        free(ru->gid); free(ru->cl); free(ru->x); free(ru->y); ru->gid = ru->cl = NULL; ru->x = ru->y = NULL; ru->nglyphs = 0; ru->adv = 0;
        hb_buffer_destroy(b); fail(r, BBSI_ENOMEM, "out of memory shaping %.0f glyphs", (double)ng); return; }
    int pen = 0;
    for (unsigned i = 0; i < ng; i++) {
        ru->gid[i] = gi[i].codepoint; ru->cl[i] = gi[i].cluster; ru->x[i] = pen + gp[i].x_offset; ru->y[i] = gp[i].y_offset; pen += gp[i].x_advance;
        if (!gi[i].codepoint) r->missing++;
    }
    ru->adv = pen;
    hb_buffer_destroy(b);
}

/* ------------------------------------------------------------------ rasterisation */
/* checked: dimensions positive, product within BBSC_MAX_COVERAGE (size_t arithmetic), allocation failure reported */
static int cov_alloc(bbsi_renderer *r, cov_t *c, int64_t w, int64_t h, int ox, int oy) {
    c->a = NULL; c->w = 0; c->h = 0; c->ox = ox; c->oy = oy;
    if (w < 1 || h < 1 || w > BBSC_MAX_COVERAGE || h > BBSC_MAX_COVERAGE || w * h > BBSC_MAX_COVERAGE)
        return fail(r, BBSI_ELIMIT, "intermediate glyph bitmap of %.0f pixels exceeds the engine limit (BBSC_MAX_COVERAGE)", (double)w * (double)h);
    c->a = (uint8_t *)calloc((size_t)(w * h) + 1, 1);
    if (!c->a) return fail(r, BBSI_ENOMEM, "out of memory for a %.0f-pixel glyph bitmap", (double)w * (double)h);
    c->w = (int)w; c->h = (int)h;
    return 0;
}
static void blit_max(cov_t *c, const FT_Bitmap *bm, int left, int top) {
    for (int y = 0; y < (int)bm->rows; y++) {
        int dy = top + y; if (dy < 0 || dy >= c->h) continue;
        for (int x = 0; x < (int)bm->width; x++) {
            int dx = left + x; if (dx < 0 || dx >= c->w) continue;
            uint8_t v = bm->buffer[y * bm->pitch + x]; uint8_t *p = &c->a[dy * c->w + dx];
            int s = *p + v - (*p * v) / 255; *p = (uint8_t)(s > 255 ? 255 : s);
        }
    }
}
/* render all runs of a word; stroke_px > 0 renders the outline border (outside + inside) */
static int raster_word(bbsi_renderer *r, wsprite *s, int px, int stroke_px, cov_t *out) {
    int margin = stroke_px + 2;
    int64_t W = (int64_t)s->adv_px + 2 * (int64_t)margin + 4, H = (int64_t)s->asc_px + s->desc_px + 2 * (int64_t)margin + 4;
    if (cov_alloc(r, out, W, H, margin + 2, margin + 2 + s->asc_px)) return -1;
    FT_Stroker st = NULL;
    if (stroke_px > 0) { FT_Stroker_New(r->ft, &st); FT_Stroker_Set(st, stroke_px * 64, FT_STROKER_LINECAP_ROUND, FT_STROKER_LINEJOIN_ROUND, 0); }
    int pen = 0;
    for (int k = 0; k < s->nruns; k++) {
        run_t *ru = &s->runs[k]; face_size(r, ru->face, px); FT_Face f = r->faces[ru->face].face;
        for (int g = 0; g < ru->nglyphs; g++) {
            if (should_stop(r)) { if (st) FT_Stroker_Done(st); free(out->a); out->a = NULL; return -1; }
            if (FT_Load_Glyph(f, ru->gid[g], FT_LOAD_NO_BITMAP | FT_LOAD_NO_HINTING)) continue;
            FT_Glyph gl; if (FT_Get_Glyph(f->glyph, &gl)) continue;
            if (st) FT_Glyph_Stroke(&gl, st, 1);
            FT_Vector org = {(FT_Pos)(pen + ru->x[g]) & 63, (FT_Pos)ru->y[g] & 63};
            FT_Glyph_To_Bitmap(&gl, FT_RENDER_MODE_NORMAL, &org, 1);
            FT_BitmapGlyph bg = (FT_BitmapGlyph)gl;
            int x = out->ox + ((pen + ru->x[g]) >> 6) + bg->left, y = out->oy - (ru->y[g] >> 6) - bg->top;
            blit_max(out, &bg->bitmap, x, y);
            FT_Done_Glyph(gl);
        }
        pen += ru->adv;
    }
    if (st) FT_Stroker_Done(st);
    return 0;
}
/* cached stroke coverage; NULL when stopped or over a limit (a partial bitmap is never cached) */
static const cov_t *stroke_cov(bbsi_renderer *r, wsprite *s, int spx) {
    for (int k = 0; k < s->nstroke; k++) if (s->stroke_px[k] == spx) return &s->stroke[k];
    int slot = s->nstroke < 3 ? s->nstroke : 2;
    if (slot == 2 && s->stroke[2].a) { free(s->stroke[2].a); s->stroke[2].a = NULL; }
    if (raster_word(r, s, (int)lroundf(s->size_px), spx, &s->stroke[slot])) { s->stroke[slot].a = NULL; if (slot == 2 && s->nstroke == 3) s->nstroke = 2; return NULL; }
    if (slot == s->nstroke) s->nstroke++;
    s->stroke_px[slot] = spx;
    return &s->stroke[slot];
}
/* box blur, separable, radius rad. PH06-I02 (F1): running-sum implementation (O(1) per pixel instead of O(rad)) that
 * produces exactly the same integer results as the transferred O(rad) loops (same window, same sums, same truncating
 * division); checked sizes and allocations; poll per row. Returns 0, or -1 with r->stop set. */
static int box_blur(bbsi_renderer *r, const cov_t *in, cov_t *out, int rad) {
    out->a = NULL;
    if (rad < 0 || rad > BBSC_MAX_EFFECT_PX) return fail(r, BBSI_ELIMIT, "blur radius %.0f px exceeds the engine limit", (double)rad);
    int64_t W64 = (int64_t)in->w + 2 * (int64_t)rad, H64 = (int64_t)in->h + 2 * (int64_t)rad;
    if (cov_alloc(r, out, W64, H64, in->ox + rad, in->oy + rad)) return -1;
    int W = (int)W64, H = (int)H64;
    if (rad <= 0) { for (int y = 0; y < in->h; y++) memcpy(out->a + (size_t)y * W, in->a + (size_t)y * in->w, (size_t)in->w); return 0; }
    uint16_t *tmp = (uint16_t *)calloc((size_t)W * (size_t)H, sizeof(uint16_t));
    if (!tmp) { free(out->a); out->a = NULL; return fail(r, BBSI_ENOMEM, "out of memory for a %.0f-pixel blur buffer", (double)W * (double)H); }
    const int div = 2 * rad + 1;
    for (int y = 0; y < in->h; y++) {   /* horizontal: output column xo sums input columns xo-2rad .. xo */
        if (should_stop(r)) goto stopped;
        const uint8_t *row = in->a + (size_t)y * in->w; uint16_t *o = tmp + (size_t)(y + rad) * W;
        int acc = 0;
        for (int xo = 0; xo < W; xo++) {
            if (xo < in->w) acc += row[xo];
            int drop = xo - 2 * rad - 1; if (drop >= 0 && drop < in->w) acc -= row[drop];
            o[xo] = (uint16_t)(acc / div);
        }
    }
    {   /* vertical: output row y sums tmp rows y-rad .. y+rad (inside 0..H-1); column sums kept per x, row by row */
        int *acc = (int *)calloc((size_t)W, sizeof(int));
        if (!acc) { free(tmp); free(out->a); out->a = NULL; return fail(r, BBSI_ENOMEM, "out of memory for a %.0f-column blur", (double)W); }
        for (int y = 0; y < rad && y < H; y++) { const uint16_t *t = tmp + (size_t)y * W; for (int x = 0; x < W; x++) acc[x] += t[x]; }
        for (int y = 0; y < H; y++) {
            if (should_stop(r)) { free(acc); goto stopped; }
            int add = y + rad, drop = y - rad - 1;
            if (add < H) { const uint16_t *t = tmp + (size_t)add * W; for (int x = 0; x < W; x++) acc[x] += t[x]; }
            if (drop >= 0) { const uint16_t *t = tmp + (size_t)drop * W; for (int x = 0; x < W; x++) acc[x] -= t[x]; }
            uint8_t *o = out->a + (size_t)y * W;
            for (int x = 0; x < W; x++) o[x] = (uint8_t)(acc[x] / div);
        }
        free(acc);
    }
    free(tmp);
    return 0;
stopped:
    free(tmp); free(out->a); out->a = NULL;
    return -1;
}

/* ------------------------------------------------------------------ prepare (layout) */
static int resolve_chain(bbsi_renderer *r, const bbsi_tpl *t, bbsi_err *e) {
    r->nchain = 0;
    for (int i = 0; i < t->nfonts; i++) {
        int fi = load_face(r, t->fonts[i], t->base_dir);
        if (fi < 0) { bbsi_seterr(e, BBSI_EMISSING, "font '%s' required by template %s@%s not found (package or fonts dir)", t->fonts[i], t->id, t->version); return BBSI_EMISSING; }
        r->chain[r->nchain++] = fi;
    }
    const char *fb[] = {"Vazirmatn-Regular.ttf", "Inter-Regular.ttf", "NotoNaskhArabic[wght].ttf", "NotoEmoji[wght].ttf"};
    for (int i = 0; i < 4; i++) { int fi = load_face(r, fb[i], NULL); if (fi >= 0) { int dup = 0; for (int k = 0; k < r->nchain; k++) if (r->chain[k] == fi) dup = 1; if (!dup) r->chain[r->nchain++] = fi; } }
    return 0;
}
static int utf32(const char *s, uint32_t *o, int cap) { int n = 0, k; uint32_t c; while ((k = bbsi_utf8_next(s, &c)) > 0 && n < cap) { o[n++] = c; s += k; } return n; }

/* build word sprite runs from bidi levels of the word's characters (line context) */
static void build_word(bbsi_renderer *r, wsprite *s, const uint32_t *cp, const FriBidiLevel *lv, int n, int px) {
    /* split into level runs */
    int start = 0; s->nruns = 0;
    int idx[MAX_RUNS], len[MAX_RUNS], lev[MAX_RUNS], nr = 0;
    for (int i = 1; i <= n; i++) {
        if (i == n || lv[i] != lv[start]) { if (nr < MAX_RUNS) { idx[nr] = start; len[nr] = i - start; lev[nr] = lv[start]; nr++; } else len[nr - 1] += i - start; start = i; }
    }
    /* L2 within the word */
    int order[MAX_RUNS]; for (int i = 0; i < nr; i++) order[i] = i;
    int maxl = 0, minodd = 99; for (int i = 0; i < nr; i++) { if (lev[i] > maxl) maxl = lev[i]; if ((lev[i] & 1) && lev[i] < minodd) minodd = lev[i]; }
    for (int L = maxl; L >= minodd && L > 0; L--) {
        for (int i = 0; i < nr;) {
            if (lev[order[i]] >= L) { int j = i; while (j < nr && lev[order[j]] >= L) j++;
                for (int a = i, b = j - 1; a < b; a++, b--) { int tmp = order[a]; order[a] = order[b]; order[b] = tmp; } i = j; }
            else i++;
        }
    }
    s->adv_px = 0; s->asc_px = 0; s->desc_px = 0; s->level = 99;
    for (int k = 0; k < nr; k++) {
        int ri = order[k];
        shape_run(r, &s->runs[s->nruns], cp + idx[ri], len[ri], lev[ri] & 1, px);
        FT_Face f = r->faces[s->runs[s->nruns].face].face;
        int asc = (int)(f->size->metrics.ascender >> 6), desc = (int)(-f->size->metrics.descender >> 6);
        if (asc > s->asc_px) s->asc_px = asc; if (desc > s->desc_px) s->desc_px = desc;
        s->adv_px += (s->runs[s->nruns].adv + 32) >> 6;
        s->nruns++;
        if (lev[ri] < s->level) s->level = lev[ri];
    }
    /* word level for line reordering: level of first strong character else min level */
    for (int i = 0; i < n; i++) { FriBidiCharType ty = fribidi_get_bidi_type(cp[i]); if (FRIBIDI_IS_STRONG(ty)) { s->level = lv[i]; break; } }
    s->rtl = s->level & 1;
    raster_word(r, s, px, 0, &s->fill);   /* failure/stop: r->stop set, the cue is not marked shaped */
    s->w = (float)s->adv_px; s->h = (float)(s->asc_px + s->desc_px);
}

static void free_word(wsprite *s) {
    for (int k = 0; k < s->nruns; k++) { free(s->runs[k].gid); free(s->runs[k].cl); free(s->runs[k].x); free(s->runs[k].y); }
    s->nruns = 0; free(s->fill.a); s->fill.a = NULL;
    for (int k = 0; k < s->nstroke; k++) { free(s->stroke[k].a); s->stroke[k].a = NULL; } s->nstroke = 0;
    free(s->blur_cache.a); s->blur_cache.a = NULL; s->blur_px = -1;
}
static int is_latin_word(const char *w) { return (bbsi_fa_tags(w) & BBSI_TAG_LATIN) != 0; }
/* characters that occupy a cell for the line budget: the same measure as compose (bbs_display_len): ZWNJ/ZWJ, bidi
 * marks, variation selectors and combining diacritics do not count */
static int disp_len(const char *s) {
    uint32_t c; int k, n = 0;
    while ((k = bbsi_utf8_next(s, &c)) > 0) {
        s += k;
        if (c == 0x200B || c == 0x200C || c == 0x200D || c == 0x200E || c == 0x200F || (c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069) ||
            c == 0xFEFF || (c >= 0x064B && c <= 0x065F) || c == 0x0670 || (c >= 0x0300 && c <= 0x036F) || (c >= 0xFE00 && c <= 0xFE0F) ||
            (c >= 0x06D6 && c <= 0x06ED && c != 0x06DE && c != 0x06E9)) continue;
        n++;
    }
    return n;
}
/* bidi over the whole cue text (paragraph context, Cue.direction as the paragraph level; "auto" = first strong
 * character), then each word shaped per level run. Words are never split: joined Persian letters, ZWNJ and diacritics
 * stay inside one HarfBuzz run. */
static void shape_phrase(bbsi_renderer *r, int p, float fit) {
    const bbsi_tpl *t = r->t; const bbsi_doc *d = r->d; phrase_t *P = &r->ph[p];
    /* PH06-I02: buffer sized from the cue's actual text (was a fixed 8192 code points, which silently dropped the tail of a
     * cue of 64 words x 200 characters) */
    int cap = 2;
    for (int k = P->first; k <= P->last; k++) cap += (int)sizeof r->ws[k].text + 1;   /* a word's text buffer holds < 256 code points */
    uint32_t *cp = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)cap); FriBidiCharType *ty = (FriBidiCharType *)malloc(sizeof(FriBidiCharType) * (size_t)cap);
    FriBidiBracketType *bt = (FriBidiBracketType *)malloc(sizeof(FriBidiBracketType) * (size_t)cap); FriBidiLevel *lv = (FriBidiLevel *)malloc(sizeof(FriBidiLevel) * (size_t)cap);
    int nwp = P->last - P->first + 1; int *wstart = (int *)malloc(sizeof(int) * (size_t)nwp), *wlen = (int *)malloc(sizeof(int) * (size_t)nwp);
    if (!cp || !ty || !bt || !lv || !wstart || !wlen) { free(cp); free(ty); free(bt); free(lv); free(wstart); free(wlen);
        fail(r, BBSI_ENOMEM, "out of memory shaping a cue of %.0f code points", (double)cap); return; }
    int n = 0;
    for (int k = P->first; k <= P->last; k++) {
        wsprite *s = &r->ws[k];
        /* digits (template typography.digits): Persian conversion is skipped for a numeric token next to a Latin word */
        if (t->digits == 1) {
            const char *orig = d->w[s->doc_index].text; int keep = has_latin_letter(orig);   /* "MP4", "1080p", "H264": never convert */
            if (!keep && (bbsi_fa_tags(orig) & BBSI_TAG_NUMBER)) {
                if (k > P->first && is_latin_word(d->w[r->ws[k - 1].doc_index].text)) keep = 1;
                if (k < P->last && is_latin_word(d->w[r->ws[k + 1].doc_index].text)) keep = 1;
            }
            bbsi_fa_digits(orig, s->text, sizeof s->text, keep ? 0 : 1);
        }
        if (k > P->first && n < cap - 2) cp[n++] = ' ';
        wstart[k - P->first] = n; wlen[k - P->first] = utf32(s->text, cp + n, cap - 2 - n); n += wlen[k - P->first];
    }
    fribidi_get_bidi_types(cp, n, ty);
    fribidi_get_bracket_types(cp, n, ty, bt);
    FriBidiParType base = P->dir == 1 ? FRIBIDI_PAR_RTL : P->dir == 0 ? FRIBIDI_PAR_LTR : FRIBIDI_PAR_ON;
    if (!fribidi_get_par_embedding_levels_ex(ty, bt, n, &base, lv)) {   /* allocation failure inside FriBidi: base level only */
        if (base == FRIBIDI_PAR_ON) base = FRIBIDI_PAR_LTR;
        for (int i = 0; i < n; i++) lv[i] = FRIBIDI_IS_RTL(base) ? 1 : 0;
    }
    P->rtl = FRIBIDI_IS_RTL(base) ? 1 : 0;
    for (int k = P->first; k <= P->last; k++) {
        wsprite *s = &r->ws[k]; const bbsi_word *w = &d->w[s->doc_index];
        free_word(s);
        if (should_stop(r)) continue;   /* stopped: words stay empty, the cue is reshaped next time */
        float f = fit * (1.f + t->size_by_emphasis * (float)(w->emphasis > 0 ? w->emphasis : 0));
        if (s->highlight) f *= t->highlight_size;
        s->size_px = r->em * f; if (s->size_px < 6) s->size_px = 6; if (s->size_px > 600) s->size_px = 600;
        build_word(r, s, cp + wstart[k - P->first], lv + wstart[k - P->first], wlen[k - P->first], (int)lroundf(s->size_px));
    }
    free(cp); free(ty); free(bt); free(lv); free(wstart); free(wlen);
}
/* PH06-I02 (F7): vertical ink extent of a laid-out cue in output pixels, from the rasterised glyph coverage (so dots,
 * diacritics and tall glyphs above/below the nominal line box count), widened by the static outline, drop shadow and
 * background the template/Style draws. Animation transients (scale, bounce, stroke pulses) are not included. */
static void phrase_ink(const bbsi_renderer *r, const phrase_t *P, float *top, float *bot) {
    const bbsi_tpl *t = r->t; float y0 = 1e30f, y1 = -1e30f;
    for (int k = P->first; k <= P->last; k++) {
        const wsprite *s = &r->ws[k]; const cov_t *c = &s->fill; if (!c->a) continue;
        int r0 = -1, r1 = -1;
        for (int y = 0; y < c->h && r0 < 0; y++) for (int x = 0; x < c->w; x++) if (c->a[(size_t)y * c->w + x]) { r0 = y; break; }
        for (int y = c->h - 1; y >= 0 && r1 < 0; y--) for (int x = 0; x < c->w; x++) if (c->a[(size_t)y * c->w + x]) { r1 = y; break; }
        if (r0 < 0) continue;
        float oyc = c->oy - (s->asc_px - s->desc_px) / 2.f, em = s->size_px;
        float a = s->y - oyc + r0 - 1, b = s->y - oyc + r1 + 2, ex_t = 0, ex_b = 0;
        float sw = 0;
        if (t->base.stroke.a > 0 && t->base.stroke_w > 0) { sw = t->base.stroke_w * em; ex_t = ex_b = sw; }
        /* PH06-IJ-ADOPT01 (#68 F7-R1): the drop shadow is the box-blurred OUTLINED coverage (draw_word: blur of
         * stroke_cov when an outline is drawn) moved by (dx, dy), so its extent composes outline + blur + offset. The
         * I02 fit took the larger of outline and blur + offset, which left the shadow of an outlined word 9 px above the
         * safe top (QA #57 F7-R1: outline 10 + dy -12 + blur 8). Plain outline, plain shadow and no-shadow cues are
         * unchanged (same numbers as before), so frames without this combination keep their bytes. */
        if (t->base.shadow.a > 0) { float bl = t->base.shadow_blur * em * 0.5f, dy = t->base.shadow_dy * em;
            float st = sw + bl - (dy < 0 ? dy : 0), sb = sw + bl + (dy > 0 ? dy : 0); if (st > ex_t) ex_t = st; if (sb > ex_b) ex_b = sb; }
        a -= ex_t; b += ex_b;
        if (t->bg.kind == BG_LINE_BOX) { float py = t->bg.pad_y * r->em; if (s->y - em * 0.62f - py < a) a = s->y - em * 0.62f - py; if (s->y + em * 0.62f + py > b) b = s->y + em * 0.62f + py; }
        else if (t->bg.kind == BG_WORD_PILL) { float py = t->bg.pad_y * em; if (s->y - em * 0.6f - py < a) a = s->y - em * 0.6f - py; if (s->y + em * 0.6f + py > b) b = s->y + em * 0.6f + py; }
        if (a < y0) y0 = a; if (b > y1) y1 = b;
    }
    if ((t->bg.kind == BG_BOX || t->bg.kind == BG_PILL) && P->y1 > P->y0) { float py = t->bg.pad_y * r->em; if (P->y0 - py < y0) y0 = P->y0 - py; if (P->y1 + py > y1) y1 = P->y1 + py; }
    *top = y0; *bot = y1;
}
/* exclusive bottom row of a coverage drawn with its row 0 at frame y `y0` (bilinear sampling reaches the next row) */
static float cov_bottom(const cov_t *c, float y0) {
    if (!c || !c->a) return -1e30f;
    for (int y = c->h - 1; y >= 0; y--) for (int x = 0; x < c->w; x++) if (c->a[(size_t)y * c->w + x]) return ceilf(y0 + y + 1.f);
    return -1e30f;
}
static int effect_px_quiet(float v, int *out) { if (!(v >= 0) || v > BBSC_MAX_EFFECT_PX + 0.49f) return -1; *out = (int)lroundf(v); return 0; }
/* PH06-IJ-ADOPT01 (#68 O3): MEASURED bottom of the ink a cue draws in its base state: fill, outline (the cached stroke
 * coverage the draw uses) and drop shadow (the cached blurred coverage the draw uses, at its offset), plus the template
 * background. Exact rows of the very bitmaps draw_word paints (primed into the same caches, so no extra work at draw
 * time), not an estimate: the I02/F7-R1 estimate is conservative by up to the blur radius plus 2 rows at the bottom,
 * which made it move cues that were already inside the safe area. Animated offsets are not part of the base state
 * (as for the top fit). */
static float phrase_ink_bottom(bbsi_renderer *r, const phrase_t *P) {
    const bbsi_tpl *t = r->t; float y1 = -1e30f;
    for (int k = P->first; k <= P->last; k++) {
        wsprite *s = &r->ws[k]; if (!s->fill.a) continue;
        float em = s->size_px, half = (s->asc_px - s->desc_px) / 2.f, b;
        b = cov_bottom(&s->fill, s->y - (s->fill.oy - half)); if (b > y1) y1 = b;
        int spx = 0, outlined = t->base.stroke.a > 0 && t->base.stroke_w > 0 && !effect_px_quiet(t->base.stroke_w * em, &spx);
        const cov_t *sc = NULL;
        if (outlined) { sc = stroke_cov(r, s, spx > 0 ? spx : 1); if (sc) { b = cov_bottom(sc, s->y - (sc->oy - half)); if (b > y1) y1 = b; } }
        int bpx;
        if (t->base.shadow.a > 0 && !effect_px_quiet(t->base.shadow_blur * em * 0.5f, &bpx)) {
            if (!s->blur_cache.a || s->blur_px != bpx) { free(s->blur_cache.a); s->blur_cache.a = NULL; s->blur_px = -1;
                const cov_t *src = outlined && sc ? stroke_cov(r, s, spx) : &s->fill;
                if (src && !box_blur(r, src, &s->blur_cache, bpx)) s->blur_px = bpx; }
            if (s->blur_cache.a) { b = cov_bottom(&s->blur_cache, s->y + t->base.shadow_dy * em - (s->blur_cache.oy - half)); if (b > y1) y1 = b; }
        }
        if (t->bg.kind == BG_LINE_BOX) { b = ceilf(s->y + em * 0.62f + t->bg.pad_y * r->em); if (b > y1) y1 = b; }
        else if (t->bg.kind == BG_WORD_PILL) { b = ceilf(s->y + em * 0.6f + t->bg.pad_y * em); if (b > y1) y1 = b; }
    }
    if ((t->bg.kind == BG_BOX || t->bg.kind == BG_PILL) && P->y1 > P->y0) { float b = ceilf(P->y1 + t->bg.pad_y * r->em); if (b > y1) y1 = b; }
    return y1;
}
/* Ink fit (QA F7, #68 F7-R1, #68 O3). The safe area is [safe_y0, safe_y1); ink rows must lie in it (the last ink row is
 * below floor(safe_y1), the QA #57 measurement convention).
 *   top edge    (top_center, center): the conservative estimate of phrase_ink (fill marks, outline, outline + blurred
 *               shadow + offset, backgrounds); a cue whose ink would start above safe_y0 moves down. Unchanged from
 *               the accepted F7 fix except that the shadow extent composes outline + blur + offset (F7-R1).
 *   bottom edge (bottom_center, center): the MEASURED exclusive bottom (phrase_ink_bottom); a cue whose ink would reach
 *               floor(safe_y1) or below moves up by exactly the overshoot (O3).
 * A cue whose ink is inside both edges is never moved, so frames whose ink was already inside keep their bytes. When a
 * cue is taller than the safe area the top edge wins (text start visible, as for top_center). Custom positions are as
 * given (the user placed them). */
static void ink_fit(bbsi_renderer *r, phrase_t *P, float safe_y0, float safe_y1) {
    int an = r->d->anchor;
    if (an != BBSI_ANCHOR_TOP && an != BBSI_ANCHOR_BOTTOM && an != BBSI_ANCHOR_CENTER) return;
    float top, bot; phrase_ink(r, P, &top, &bot);
    if (top > bot) return;
    float d = 0;
    if (an != BBSI_ANCHOR_BOTTOM && top < safe_y0) d = ceilf(safe_y0 - top);
    if (d == 0 && an != BBSI_ANCHOR_TOP) {
        float mb = phrase_ink_bottom(r, P), lim = floorf(safe_y1);
        if (mb > lim) {
            d = -(mb - lim);
            if (top + d < safe_y0 && an == BBSI_ANCHOR_CENTER) d = 0;            /* taller than the safe area: keep the top */
            else if (top + d < safe_y0) d = -floorf(top - safe_y0 > 0 ? top - safe_y0 : 0);   /* bottom: move up only as far as the top allows */
        }
    }
    if (d == 0) return;
    for (int k = P->first; k <= P->last; k++) r->ws[k].y += d;
    P->y0 += d; P->y1 += d;
}

/* line breaking (logical order, greedy by pixel width and character budget), then visual order per line; returns lines.
 * Vertical placement follows Style.anchor inside the safe area (bottom/top edge, centre, or custom position). */
static int layout_phrase(bbsi_renderer *r, int p) {
    const bbsi_tpl *t = r->t; const bbsi_doc *d = r->d; phrase_t *P = &r->ph[p]; int W = r->W, H = r->H;
    const int rtl_par = P->rtl;
    float safe_x0 = t->safe_l * W, safe_x1 = W - t->safe_r * W, safe_y0 = t->safe_t * H, safe_y1 = H - t->safe_b * H;
    float maxw = t->max_w * W; if (maxw > safe_x1 - safe_x0) maxw = safe_x1 - safe_x0;
    float gap = t->word_gap * r->em + 2.f * t->base.stroke_w * r->em;
    if (t->mode == LM_WORD) {   /* one word at a time, each centred at the anchor (the cue shows its words in sequence) */
        float cxw = d->anchor == BBSI_ANCHOR_CUSTOM ? (float)d->pos_x * W : t->x * W;
        P->nlines = 1; P->x0 = 1e9f; P->x1 = -1e9f; P->y0 = 1e9f; P->y1 = -1e9f;
        for (int k = P->first; k <= P->last; k++) {
            wsprite *s = &r->ws[k]; float h = s->size_px * t->line_height, top;
            switch (d->anchor) {
            case BBSI_ANCHOR_TOP: top = safe_y0; break;
            case BBSI_ANCHOR_CENTER: top = (safe_y0 + safe_y1) / 2 - h / 2; break;
            case BBSI_ANCHOR_CUSTOM: top = (float)d->pos_y * H - h / 2; break;
            case BBSI_ANCHOR_BOTTOM: default: top = safe_y1 - h; break;
            }
            if (top < safe_y0) top = safe_y0; if (top + h > safe_y1) top = safe_y1 - h;
            float x = cxw - s->w / 2; if (x < safe_x0) x = safe_x0; if (x + s->w > safe_x1) x = safe_x1 - s->w;
            s->line = 0; s->x = x + s->w / 2; s->y = top + h / 2;
            if (x < P->x0) P->x0 = x; if (x + s->w > P->x1) P->x1 = x + s->w; if (top < P->y0) P->y0 = top; if (top + h > P->y1) P->y1 = top + h;
        }
        for (int k = P->first; k <= P->last; k++) {   /* word mode: each word is shown alone, fit each one */
            phrase_t one = *P; one.first = one.last = k; ink_fit(r, &one, safe_y0, safe_y1);
        }
        return 1;
    }
    int line = 0; float lw = 0; int lc = 0;
    for (int k = P->first; k <= P->last; k++) {
        wsprite *s = &r->ws[k]; int ch = disp_len(s->text);
        if (k > P->first && t->mode != LM_WORD && (lw + gap + s->w > maxw || lc + 1 + ch > t->max_chars || (t->mode == LM_STACK && (s->highlight || r->ws[k - 1].highlight))))
            { line++; lw = 0; lc = 0; }
        s->line = line; lw += (lw > 0 ? gap : 0) + s->w; lc += (lc ? 1 : 0) + ch;
    }
    P->nlines = line + 1;
    float lh[16] = {0}, lwid[16] = {0}; int nl = P->nlines > 16 ? 16 : P->nlines;
    for (int k = P->first; k <= P->last; k++) { wsprite *s = &r->ws[k]; int L = s->line < 16 ? s->line : 15;
        float h = s->size_px * t->line_height; if (h > lh[L]) lh[L] = h; }
    float total = 0; for (int L = 0; L < nl; L++) total += lh[L];
    float cx = t->x * W, top;
    switch (d->anchor) {
    case BBSI_ANCHOR_TOP: top = safe_y0; break;
    case BBSI_ANCHOR_CENTER: top = (safe_y0 + safe_y1) / 2 - total / 2; break;
    case BBSI_ANCHOR_CUSTOM: top = (float)d->pos_y * H - total / 2; cx = (float)d->pos_x * W; break;
    case BBSI_ANCHOR_BOTTOM: default: top = safe_y1 - total; break;
    }
    if (top < safe_y0) top = safe_y0; if (top + total > safe_y1) top = safe_y1 - total; if (top < 0) top = 0;
    P->x0 = 1e9f; P->x1 = -1e9f; P->y0 = top; P->y1 = top + total;
    float ly = top;
    for (int L = 0; L < nl; L++) {
        int idx[256], m = 0;
        for (int k = P->first; k <= P->last && m < 256; k++) if ((r->ws[k].line < 16 ? r->ws[k].line : 15) == L) idx[m++] = k;
        int maxl = 0, minodd = 99;
        for (int i = 0; i < m; i++) { int l = r->ws[idx[i]].level; if (l > maxl) maxl = l; if ((l & 1) && l < minodd) minodd = l; }
        if (minodd == 99) minodd = 1;
        for (int Lv = maxl; Lv >= minodd; Lv--) for (int i = 0; i < m;) {
            if (r->ws[idx[i]].level >= Lv) { int j = i; while (j < m && r->ws[idx[j]].level >= Lv) j++;
                for (int a = i, b = j - 1; a < b; a++, b--) { int tmp = idx[a]; idx[a] = idx[b]; idx[b] = tmp; } i = j; }
            else i++;
        }
        for (int i = 0; i < m; i++) lwid[L] += r->ws[idx[i]].w + (i ? gap : 0);
        float x;
        align_mode al = t->align;
        if (al == AL_ALTERNATE) al = (L % 2) ? AL_END : AL_START;
        int start_is_right = rtl_par;
        if (al == AL_CENTER) x = cx - lwid[L] / 2;
        else if ((al == AL_START) == start_is_right) x = cx + maxw / 2 - lwid[L];
        else x = cx - maxw / 2;
        if (x < safe_x0) x = safe_x0; if (x + lwid[L] > safe_x1) x = safe_x1 - lwid[L]; if (x < 0) x = 0;
        float base = ly + lh[L] * 0.5f;
        for (int i = 0; i < m; i++) { wsprite *s = &r->ws[idx[i]]; s->x = x + s->w / 2; s->y = base; x += s->w + gap; }
        if (m) { float lx0 = r->ws[idx[0]].x - r->ws[idx[0]].w / 2, lx1 = r->ws[idx[m - 1]].x + r->ws[idx[m - 1]].w / 2;
            if (lx0 < P->x0) P->x0 = lx0; if (lx1 > P->x1) P->x1 = lx1; }
        ly += lh[L];
    }
    ink_fit(r, P, safe_y0, safe_y1);
    return P->nlines;
}
/* shape + lay out one cue (once); auto-fit shrinks the cue until it fits its line budget (deterministic) */
static void ensure_shaped(bbsi_renderer *r, int p) {
    phrase_t *P = &r->ph[p];
    if (P->shaped) return;
    const bbsi_tpl *t = r->t;
    float f = 1.f;
    for (int it = 0; it < 6; it++) {
        int m0 = r->missing, f0 = r->fallbacks;
        shape_phrase(r, p, f);
        if (r->stop) return;   /* PH06-I02: a stopped or failed shaping is never marked as shaped */
        int nl = layout_phrase(r, p);
        if (t->mode == LM_STACK || t->mode == LM_WORD || nl <= P->max_lines || it == 5) break;
        r->missing = m0; r->fallbacks = f0;   /* count only the final shaping */
        f *= 0.88f;
    }
    P->shaped = 1; r->shaped++;
}

int bbsi_render_prepare(bbsi_renderer *r, const bbsi_doc *d, const bbsi_tpl *t, int W, int H, bbsi_err *e) {
    free_layout(r);
    r->t = t; r->d = d; r->W = W; r->H = H; r->missing = r->fallbacks = 0; r->shaped = 0;
    if (resolve_chain(r, t, e)) return BBSI_EMISSING;
    r->em = t->size * (float)H;
    r->ws = (wsprite *)calloc((size_t)(d->nw + 1), sizeof(wsprite)); r->ph = (phrase_t *)calloc((size_t)(d->ncue + 1), sizeof(phrase_t));
    if (!r->ws || !r->ph) { bbsi_seterr(e, BBSI_ELIMIT, "out of memory"); return BBSI_ELIMIT; }
    int np = 0;
    for (int c = 0; c < d->ncue; c++) {
        const bbsi_cue *C = &d->cue[c];
        if (C->count <= 0) continue;   /* an empty cue draws nothing */
        phrase_t *P = &r->ph[np];
        P->first = r->nws; P->vis_start = C->start_us; P->vis_end = C->end_us; P->max_lines = C->max_lines; P->dir = C->dir;
        P->rtl = C->dir == 1;
        for (int i = C->first; i < C->first + C->count; i++) {
            wsprite *s = &r->ws[r->nws]; s->doc_index = i; s->vis_index = r->nws; s->phrase = np;
            s->ws = d->w[i].start_us; s->we = d->w[i].end_us; s->highlight = d->w[i].highlight; s->price = 0; s->question = 0;
            s->blur_px = -1;
            bbsi_fa_digits(d->w[i].text, s->text, sizeof s->text, t->digits == 1 && has_latin_letter(d->w[i].text) ? 0 : t->digits);
            r->nws++;
        }
        P->last = r->nws - 1;
        P->start = r->ws[P->first].ws; P->end = r->ws[P->first].we;
        for (int k = P->first; k <= P->last; k++) if (r->ws[k].we > P->end) P->end = r->ws[k].we;
        np++;
    }
    r->nph = np;
    /* active windows: a word stays active through a short pause before the next word of the same cue */
    for (int k = 0; k < r->nws; k++) {
        wsprite *s = &r->ws[k]; s->act_end = s->we;
        if (k + 1 < r->nws && r->ws[k + 1].phrase == s->phrase && r->ws[k + 1].ws - s->we < 200000 && r->ws[k + 1].ws > s->we) s->act_end = r->ws[k + 1].ws;
        if (s->act_end <= s->ws) s->act_end = s->ws + 1;
    }
    return 0;
}
int bbsi_render_shape_all(bbsi_renderer *r, const volatile int *cancel) {
    r->cancel = cancel; r->stop = 0; int rc = 0;
    for (int p = 0; p < r->nph && !rc; p++) { if (should_stop(r)) rc = BBSI_ECANCEL; else { ensure_shaped(r, p); rc = r->stop; } }
    r->cancel = NULL; r->stop = 0;
    return rc;
}

int bbsi_render_safe_area(const bbsi_renderer *r, int *x0, int *y0, int *x1, int *y1) {
    if (!r->t) return -1;
    *x0 = (int)(r->t->safe_l * r->W); *x1 = (int)(r->W - r->t->safe_r * r->W); *y0 = (int)(r->t->safe_t * r->H); *y1 = (int)(r->H - r->t->safe_b * r->H);
    return 0;
}

/* ------------------------------------------------------------------ animation evaluation */
typedef struct props {
    float opacity, scale, dx, dy, rot, blur, glow, stroke_mul, shadow_mul, bg;
    int has_color; rgba_f color; float color_m;
    float wipe; rgba_f wipe_color; int wipe_on;
    int trail_n; float trail_step;
} props;
static void props_init(props *p) { memset(p, 0, sizeof *p); p->opacity = 1; p->scale = 1; p->stroke_mul = 1; p->shadow_mul = 1; p->bg = 1; }
static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static float lerpf(float a, float b, float m) { return a + (b - a) * m; }
static rgba_f lerpc(rgba_f a, rgba_f b, float m) { rgba_f o = {lerpf(a.r, b.r, m), lerpf(a.g, b.g, m), lerpf(a.b, b.b, m), lerpf(a.a, b.a, m)}; return o; }
static float key_eval(const anim_track *tr, float p) {
    if (p <= tr->keys[0].t) return tr->keys[0].v;
    for (int i = 1; i < tr->nkeys; i++) if (p <= tr->keys[i].t) {
        float span = tr->keys[i].t - tr->keys[i - 1].t; float q = span > 0 ? (p - tr->keys[i - 1].t) / span : 1;
        return lerpf(tr->keys[i - 1].v, tr->keys[i].v, tpl_ease(tr->keys[i].ez, q)); }
    return tr->keys[tr->nkeys - 1].v;
}
/* m = amount of the non-rest state (0 = rest); p = raw progress (for keyframes / hop) */
static void apply_prim(const anim_track *tr, float m, float p, int rtl, props *o) {
    float from = tr->from, to = tr->to;
    switch (tr->prim) {
    case PR_FADE: o->opacity *= clamp01(1 - m); break;
    case PR_POP: o->scale *= lerpf(1, isnan(from) ? 0.5f : from, m); break;
    case PR_SCALE: o->scale *= lerpf(1, isnan(from) ? 1.2f : from, m); break;
    case PR_BOUNCE: o->dy -= m * tr->amp; break;
    case PR_SLIDE: { float dx = tr->dirx; if (dx == 2) dx = rtl ? 1 : -1; if (dx == -2) dx = rtl ? -1 : 1;
        o->dx -= m * tr->amp * dx; o->dy += m * tr->amp * tr->diry; break; }  /* moves *towards* direction during the transition */
    case PR_ROTATE: o->rot += m * (isnan(from) ? 12 : from); break;
    case PR_OPACITY: o->opacity *= lerpf(1, isnan(from) ? 0 : from, m); break;
    case PR_COLOR: o->has_color = 1; o->color = tr->c_to; o->color_m = clamp01(m > o->color_m ? m : o->color_m); break;
    case PR_STROKE: o->stroke_mul *= lerpf(1, isnan(from) ? 2 : from, m); break;
    case PR_SHADOW: o->shadow_mul *= lerpf(1, isnan(from) ? 0 : from, m); break;
    case PR_BG: o->bg *= clamp01(1 - m); break;
    case PR_BLUR: o->blur += m * tr->amp; break;
    case PR_GLOW: o->glow += m * (tr->amp > 0 ? tr->amp : 1); break;
    case PR_KEYFRAMES: { float v = key_eval(tr, p); float k = 1 - clamp01(m) ;
        (void)k;
        switch (tr->kprop) { case KP_OPACITY: o->opacity *= v; break; case KP_SCALE: o->scale *= v; break; case KP_DX: o->dx += v; break;
            case KP_DY: o->dy += v; break; case KP_ROT: o->rot += v; break; default: break; } break; }
    case PR_TRAIL: o->trail_n = tr->trail_n; o->trail_step = tr->trail_step_ms; break;
    case PR_KARAOKE: o->wipe_on = 1; o->wipe = p; o->wipe_color = tr->c_to; break;
    default: break;
    }
    (void)to;
}
/* evaluate one track for an element with interval [s0, s1) (phrase visible interval or word interval) */
static void eval_track(const anim_track *tr, int64_t t, int64_t s0, int64_t s1, int64_t vis_end, int rtl, int is_hl, props *o) {
    float dur = tr->dur_ms > 1 ? tr->dur_ms * 1000 : 1000;
    if (tr->trigger == TRG_IN) {
        float p = ((float)(t - s0) - tr->delay_ms * 1000) / dur;
        if (tr->prim == PR_KEYFRAMES) { apply_prim(tr, 0, clamp01(p), rtl, o); return; }
        if (tr->prim == PR_TRAIL) { if (p >= 0 && p < 1) apply_prim(tr, 1, p, rtl, o); return; }
        float q = tpl_ease(tr->ez, clamp01(p)); if (tr->ez == EZ_OUT_BACK || tr->ez == EZ_OUT_ELASTIC) q = p <= 0 ? 0 : p >= 1 ? 1 : tpl_ease(tr->ez, p);
        apply_prim(tr, 1 - q, clamp01(p), rtl, o);
    } else if (tr->trigger == TRG_OUT) {
        float p = ((float)(t - (vis_end - (int64_t)dur)) - tr->delay_ms * 1000) / dur;
        if (p <= 0) return;
        if (tr->prim == PR_KEYFRAMES) { apply_prim(tr, 0, clamp01(p), rtl, o); return; }
        apply_prim(tr, tpl_ease(tr->ez, clamp01(p)), clamp01(p), rtl, o);
    } else if (tr->trigger == TRG_ACTIVE || tr->trigger == TRG_HIGHLIGHT) {
        if (tr->trigger == TRG_HIGHLIGHT && !is_hl) return;
        if (t < s0 + (int64_t)(tr->delay_ms * 1000)) return;
        float p = ((float)(t - s0) - tr->delay_ms * 1000) / dur;
        if (tr->prim == PR_KARAOKE) { float span = (float)(s1 - s0); float w = span > 0 ? (float)(t - s0) / span : 1; if (t >= s1) w = 1; apply_prim(tr, 1, clamp01(w), rtl, o); return; }
        if (tr->prim == PR_KEYFRAMES) { if (t < s1 || tr->persist) apply_prim(tr, 0, clamp01(p), rtl, o); return; }
        float env;
        if (tr->prim == PR_BOUNCE) env = (p >= 0 && p <= 1) ? sinf(3.14159265f * p) : 0;   /* one hop */
        else {
            env = tpl_ease(tr->ez, clamp01(p));
            if (t >= s1 && !tr->persist) { float rel = tr->release_ms > 1 ? tr->release_ms * 1000 : 1; float d = (float)(t - s1) / rel; env *= 1 - clamp01(d); }
        }
        if (env > 0) apply_prim(tr, env, clamp01(p), rtl, o);
    } else if (tr->trigger == TRG_LOOP) {
        float p = fmodf((float)(t - s0) / dur, 1.f); if (p < 0) p += 1;
        if (tr->prim == PR_KEYFRAMES) { apply_prim(tr, 0, p, rtl, o); return; }
        apply_prim(tr, 0.5f - 0.5f * cosf(6.2831853f * p), p, rtl, o);
    }
}

/* ------------------------------------------------------------------ compositing */
typedef struct { float a, b, c, d, e, f; } aff;   /* dst = [a b; c d] * src + [e f] */
static aff aff_make(float cx, float cy, float sx, float rot_deg, float ox, float oy) {
    float th = rot_deg * 3.14159265f / 180.f, cs = cosf(th) * sx, sn = sinf(th) * sx;
    aff m = {cs, -sn, sn, cs, 0, 0}; m.e = cx - (cs * ox - sn * oy); m.f = cy - (sn * ox + cs * oy); return m;
}
static void blend(uint8_t *px, float r, float g, float b, float a) {   /* premultiplied BGRA "over" */
    if (a <= 0) return; if (a > 1) a = 1;
    float ia = 1 - a;
    int B = (int)lroundf(b * a * 255 + px[0] * ia), G = (int)lroundf(g * a * 255 + px[1] * ia), R = (int)lroundf(r * a * 255 + px[2] * ia), A = (int)lroundf(a * 255 + px[3] * ia);
    px[0] = (uint8_t)(B > 255 ? 255 : B); px[1] = (uint8_t)(G > 255 ? 255 : G); px[2] = (uint8_t)(R > 255 ? 255 : R); px[3] = (uint8_t)(A > 255 ? 255 : A);
}
typedef struct draw_args {
    const cov_t *c; aff m; rgba_f col, col2; int gradient; float alpha;
    int wipe_on; float wipe; rgba_f wipe_col; int rtl;
    const uint8_t *mask; int mw, mh; int behind;
} draw_args;
static void draw_cov(bbsi_renderer *r, bbsi_frame *dst, const draw_args *A) {
    const cov_t *c = A->c; if (!c || !c->a || A->alpha <= 0.002f) return;
    aff m = A->m;
    float det = m.a * m.d - m.b * m.c; if (fabsf(det) < 1e-6f) return;
    float ia = m.d / det, ib = -m.b / det, ic = -m.c / det, id = m.a / det;
    /* bounding box of the transformed coverage */
    float xs[4] = {0, (float)c->w, 0, (float)c->w}, ys[4] = {0, 0, (float)c->h, (float)c->h}; float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (int i = 0; i < 4; i++) { float X = m.a * xs[i] + m.b * ys[i] + m.e, Y = m.c * xs[i] + m.d * ys[i] + m.f; if (X < x0) x0 = X; if (X > x1) x1 = X; if (Y < y0) y0 = Y; if (Y > y1) y1 = Y; }
    /* PH06-I02: clip in float before any int conversion (a NaN/inf or far off-frame box is skipped, never converted) */
    if (!(x1 >= 0 && y1 >= 0 && x0 <= (float)dst->w && y0 <= (float)dst->h)) return;
    if (x0 < -2) x0 = -2; if (y0 < -2) y0 = -2; if (x1 > dst->w + 2.f) x1 = dst->w + 2.f; if (y1 > dst->h + 2.f) y1 = dst->h + 2.f;
    int X0 = (int)floorf(x0) - 1, Y0 = (int)floorf(y0) - 1, X1 = (int)ceilf(x1) + 1, Y1 = (int)ceilf(y1) + 1;
    if (X0 < 0) X0 = 0; if (Y0 < 0) Y0 = 0; if (X1 > dst->w) X1 = dst->w; if (Y1 > dst->h) Y1 = dst->h;
    float wipe_x = A->rtl ? (1 - A->wipe) * c->w : A->wipe * c->w;
    for (int y = Y0; y < Y1; y++) {
        if (should_stop(r)) return;
        uint8_t *row = dst->px + (size_t)y * dst->stride;
        for (int x = X0; x < X1; x++) {
            float fx = x + 0.5f - m.e, fy = y + 0.5f - m.f;
            float sx = ia * fx + ib * fy - 0.5f, sy = ic * fx + id * fy - 0.5f;
            int ix = (int)floorf(sx), iy = (int)floorf(sy);
            if (ix < -1 || iy < -1 || ix >= c->w || iy >= c->h) continue;
            float tx = sx - ix, ty = sy - iy;
            #define CV(X, Y) (((X) < 0 || (Y) < 0 || (X) >= c->w || (Y) >= c->h) ? 0.f : (float)c->a[(Y) * c->w + (X)])
            float v = (CV(ix, iy) * (1 - tx) + CV(ix + 1, iy) * tx) * (1 - ty) + (CV(ix, iy + 1) * (1 - tx) + CV(ix + 1, iy + 1) * tx) * ty;
            #undef CV
            if (v <= 0.5f) continue;
            float a = v / 255.f * A->alpha;
            rgba_f col = A->col;
            if (A->gradient) col = lerpc(A->col, A->col2, clamp01(sy / (float)c->h));
            if (A->wipe_on) { int in = A->rtl ? (sx >= wipe_x) : (sx <= wipe_x); if (in) col = A->wipe_col; }
            a *= col.a;
            if (A->behind && A->mask) {
                int mx = x * A->mw / dst->w, my = y * A->mh / dst->h;
                a *= 1.f - A->mask[my * A->mw + mx] / 255.f;
            }
            blend(row + x * 4, col.r, col.g, col.b, a);
        }
    }
}
static void fill_rrect(bbsi_renderer *r, bbsi_frame *dst, float x0, float y0, float x1, float y1, float rad, rgba_f col, float alpha) {
    if (alpha <= 0.002f || !(x1 > x0) || !(y1 > y0)) return;
    if (!(x1 >= 0 && y1 >= 0 && x0 <= (float)dst->w && y0 <= (float)dst->h)) return;   /* off frame / non-finite */
    float h = y1 - y0, w = x1 - x0; if (rad > h / 2) rad = h / 2; if (rad > w / 2) rad = w / 2;
    int X0 = x0 < 0 ? 0 : (int)floorf(x0), Y0 = y0 < 0 ? 0 : (int)floorf(y0);
    int X1 = x1 > dst->w ? dst->w : (int)ceilf(x1), Y1 = y1 > dst->h ? dst->h : (int)ceilf(y1);
    for (int y = Y0; y < Y1; y++) { if (should_stop(r)) return; for (int x = X0; x < X1; x++) {
        float px = x + 0.5f, py = y + 0.5f;
        float qx = fabsf(px - (x0 + x1) / 2) - (w / 2 - rad), qy = fabsf(py - (y0 + y1) / 2) - (h / 2 - rad);
        float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
        float dist = sqrtf(ox * ox + oy * oy) + fminf(fmaxf(qx, qy), 0) - rad;   /* SDF of rounded box */
        float cov = clamp01(0.5f - dist);
        if (cov > 0) blend(dst->px + (size_t)y * dst->stride + x * 4, col.r, col.g, col.b, cov * col.a * alpha);
    } }
}

static word_style merged_style(const bbsi_tpl *t, const wsprite *s, int state) {
    /* PH06-IJ-ADOPT01 (#68 D1, owner-accepted interpretation): Active Word (template states.active, the timing channel)
     * and Semantic Emphasis (CueWord.highlight -> template states.highlight bound to Style.highlight) are independent
     * controls. Deterministic rule when both apply to the same word: the emphasis overlay is applied first and the
     * ACTIVE state over it (question/price overlays keep their place after the timing state), so every property the active state sets (its fill/stroke/scale/glow...) is exactly what a
     * non-emphasised active word shows - the active word stays visually distinguishable - while emphasis properties the
     * active state does not set (e.g. an emphasis scale) still apply, and the word returns to its emphasis styling as soon
     * as it is no longer active. Upcoming/past words: timing state first, then emphasis (unchanged). Before this pass the
     * emphasis overlay was applied after the active state and replaced its fill (ADOPT01_EVIDENCE SEM4 original FAIL). */
    word_style o = t->base; const word_style *ov[5]; int n = 0;
    if (state == 1) { if (s->highlight) ov[n++] = &t->st_highlight; ov[n++] = &t->st_active; }
    else ov[n++] = state == 0 ? &t->st_upcoming : &t->st_past;
    if (s->question) ov[n++] = &t->st_question;
    if (s->highlight && state != 1) ov[n++] = &t->st_highlight;
    if (s->price && t->price_style) ov[n++] = &t->st_price;
    for (int i = 0; i < n; i++) {
        const word_style *v = ov[i];
        if (v->set_mask & WS_FILL) { o.fill = v->fill; if (!(v->set_mask & WS_FILL2)) o.gradient = 0; }
        if (v->set_mask & WS_FILL2) { o.fill2 = v->fill2; o.gradient = 1; }
        if (v->set_mask & WS_STROKE) o.stroke = v->stroke;
        if (v->set_mask & WS_STROKEW) o.stroke_w = v->stroke_w;
        if (v->set_mask & WS_SHADOW) { o.shadow = v->shadow; }
        if (v->set_mask & WS_GLOW) { o.glow = v->glow; if (v->glow_r > 0) o.glow_r = v->glow_r; }
        if (v->set_mask & WS_SCALE) o.scale *= v->scale;
        if (v->set_mask & WS_OPACITY) o.opacity *= v->opacity;
        if (v->set_mask & WS_DY) o.dy += v->dy;
    }
    return o;
}

static void draw_word(bbsi_renderer *r, bbsi_frame *dst, wsprite *s, int64_t t, const props *pp, int depth) {
    const uint8_t *mask = NULL; int mw = 0, mh = 0;   /* no subject mask in subtitle@1 (effect.behind_subject refused) */
    const bbsi_tpl *T = r->t; phrase_t *P = &r->ph[s->phrase];
    int state = t < s->ws ? 0 : t < s->act_end ? 1 : 2;
    word_style st = merged_style(T, s, state);
    props p = *pp;
    p.opacity *= st.opacity; p.scale *= st.scale; p.dy += st.dy;
    for (int i = 0; i < T->ntr; i++) {
        const anim_track *tr = &T->tr[i];
        if (tr->target == TGT_WORD) {
            int64_t s0 = tr->stagger_ms > 0 ? P->vis_start + (int64_t)((s->vis_index - P->first) * tr->stagger_ms * 1000) : s->ws;
            if (tr->trigger == TRG_IN && tr->stagger_ms <= 0) s0 = s->ws - (int64_t)(tr->dur_ms * 500);   /* centred on the spoken onset */
            eval_track(tr, t, s0, s->act_end, P->vis_end, s->rtl, s->highlight, &p);
        } else if (tr->target == TGT_ACTIVE) eval_track(tr, t, s->ws, s->act_end, P->vis_end, s->rtl, s->highlight, &p);
        else if (tr->target == TGT_HIGHLIGHT && s->highlight) eval_track(tr, t, s->ws, s->act_end, P->vis_end, s->rtl, 1, &p);
    }
    if (p.opacity <= 0.002f) return;
    if (p.trail_n > 0 && depth == 0) {
        for (int k = p.trail_n; k >= 1; k--) {
            props q = *pp; q.opacity *= 0.45f / (float)k;
            draw_word(r, dst, s, t - (int64_t)(k * p.trail_step * 1000), &q, 1);
        }
    }
    float em = s->size_px;
    float cx = s->x + p.dx * em, cy = s->y + p.dy * em;
    float ox = s->fill.ox + s->adv_px / 2.f, oy = s->fill.oy - (s->asc_px - s->desc_px) / 2.f;   /* word box centre in coverage coords */
    int behind = T->behind_subject && mask && (!T->behind_highlight_only || s->highlight);
    rgba_f fill = st.fill; if (p.has_color) fill = lerpc(fill, p.color, p.color_m);
    draw_args A; memset(&A, 0, sizeof A); A.rtl = s->rtl; A.mask = mask; A.mw = mw; A.mh = mh; A.behind = behind;
    /* shadow */
    if (st.shadow.a > 0 && p.shadow_mul > 0) {
        int bpx, spx = 0;
        if (effect_px(r, st.shadow_blur * em * 0.5f, "shadow blur", &bpx)) return;
        if (st.stroke_w > 0 && st.stroke.a > 0 && effect_px(r, st.stroke_w * em, "outline", &spx)) return;
        if (!s->blur_cache.a || s->blur_px != bpx) { free(s->blur_cache.a); s->blur_cache.a = NULL; s->blur_px = -1;
            const cov_t *src = st.stroke_w > 0 && st.stroke.a > 0 ? stroke_cov(r, s, spx) : &s->fill;
            if (!src || box_blur(r, src, &s->blur_cache, bpx)) return;
            s->blur_px = bpx; }
        A.c = &s->blur_cache; A.m = aff_make(cx + st.shadow_dx * em * p.scale, cy + st.shadow_dy * em * p.scale, p.scale, p.rot, s->blur_cache.ox + s->adv_px / 2.f, s->blur_cache.oy - (s->asc_px - s->desc_px) / 2.f);
        A.col = st.shadow; A.alpha = p.opacity * p.shadow_mul; draw_cov(r, dst, &A);
    }
    /* layered copies (extrusion) */
    for (int i = 0; i < T->nlayers; i++) {
        const layer_spec *L = &T->layers[i];
        A.c = &s->fill; A.m = aff_make(cx + L->dx * em * p.scale, cy + L->dy * em * p.scale, p.scale, p.rot, ox, oy); A.col = L->color; A.alpha = p.opacity; A.gradient = 0;
        draw_cov(r, dst, &A);
        if (st.stroke_w > 0 && st.stroke.a > 0) { int lpx; if (effect_px(r, st.stroke_w * em, "outline", &lpx)) return;
            const cov_t *sc = stroke_cov(r, s, lpx); if (!sc) return; A.c = sc; A.m = aff_make(cx + L->dx * em * p.scale, cy + L->dy * em * p.scale, p.scale, p.rot, sc->ox + s->adv_px / 2.f, sc->oy - (s->asc_px - s->desc_px) / 2.f); draw_cov(r, dst, &A); }
    }
    /* glow */
    float glow = (st.glow.a > 0 ? 1.f : 0.f) + p.glow;
    if (glow > 0 && st.glow_r > 0) {
        int gpx; if (effect_px(r, st.glow_r * em * 0.5f, "glow", &gpx)) return;
        cov_t g; if (box_blur(r, &s->fill, &g, gpx)) return;
        rgba_f gc = st.glow.a > 0 ? st.glow : fill;
        A.c = &g; A.m = aff_make(cx, cy, p.scale, p.rot, g.ox + s->adv_px / 2.f, g.oy - (s->asc_px - s->desc_px) / 2.f); A.col = gc; A.alpha = p.opacity * (glow > 1 ? 1 : glow) * 1.4f;
        draw_cov(r, dst, &A); free(g.a);
    }
    /* stroke */
    float sw = st.stroke_w * p.stroke_mul;
    if (sw > 0 && st.stroke.a > 0) {
        int opx; if (effect_px(r, sw * em > 0 ? sw * em : 0.f, "outline", &opx)) return;   /* <= 0 drew a 1 px stroke before */
        const cov_t *sc = stroke_cov(r, s, opx > 0 ? opx : 1); if (!sc) return;
        A.c = sc; A.m = aff_make(cx, cy, p.scale, p.rot, sc->ox + s->adv_px / 2.f, sc->oy - (s->asc_px - s->desc_px) / 2.f); A.col = st.stroke; A.alpha = p.opacity; A.gradient = 0;
        draw_cov(r, dst, &A);
    }
    /* fill (optional entrance blur) */
    cov_t bl = {0}; const cov_t *fc = &s->fill; float fox = ox, foy = oy;
    if (p.blur > 0.001f) { int bpx; if (effect_px(r, p.blur * em * 0.5f, "entrance blur", &bpx)) return;
        if (bpx > 0) { if (box_blur(r, &s->fill, &bl, bpx)) return; fc = &bl; fox = bl.ox + s->adv_px / 2.f; foy = bl.oy - (s->asc_px - s->desc_px) / 2.f; } }
    A.c = fc; A.m = aff_make(cx, cy, p.scale, p.rot, fox, foy); A.col = fill; A.col2 = st.fill2; A.gradient = st.gradient; A.alpha = p.opacity;
    A.wipe_on = p.wipe_on && state >= 1; A.wipe = state == 2 ? 1 : p.wipe;
    /* karaoke fill colour: the template's "past" state fill when declared (it is the user-bindable "filled" colour), else the
     * track's color_to. Fix (01R-D continuation): the wipe previously always used color_to, so a parameter bound to
     * states.past.fill had no visible effect. Default output is unchanged when both colours are equal (bb.karaoke). */
    A.wipe_col = (T->st_past.set_mask & WS_FILL) ? T->st_past.fill : p.wipe_color;
    draw_cov(r, dst, &A);
    free(bl.a);
}

int bbsi_render_frame(bbsi_renderer *r, int64_t t, bbsi_frame *dst, const volatile int *cancel, bbsi_render_stats *st) {
    return bbsi_render_frame_ex(r, t, dst, cancel, NULL, NULL, st);
}
static int frame_body(bbsi_renderer *r, int64_t t, bbsi_frame *dst, bbsi_render_stats *st);
int bbsi_render_frame_ex(bbsi_renderer *r, int64_t t, bbsi_frame *dst, const volatile int *cancel, int (*poll)(void *), void *poll_ctx,
                         bbsi_render_stats *st) {
    for (int y = 0; y < dst->h; y++) memset(dst->px + (size_t)y * dst->stride, 0, (size_t)dst->w * 4);
    if (!r->t) return -1;
    r->cancel = cancel; r->poll = poll; r->poll_ctx = poll_ctx; r->tick = 0; r->stop = 0; r->err[0] = 0;
    int rc = frame_body(r, t, dst, st);
    if (!rc && r->stop) rc = r->stop;
    r->cancel = NULL; r->poll = NULL; r->poll_ctx = NULL; r->stop = 0;   /* reusable; r->err keeps the message */
    return rc;
}
static int frame_body(bbsi_renderer *r, int64_t t, bbsi_frame *dst, bbsi_render_stats *st) {
    if (should_stop(r)) return BBSI_ECANCEL;
    const bbsi_tpl *T = r->t; int drawn = 0, glyphs = 0, lines = 0;
    for (int pi = 0; pi < r->nph; pi++) {
        phrase_t *P = &r->ph[pi];
        if (t < P->vis_start || t >= P->vis_end) continue;
        if (should_stop(r)) return r->stop;
        ensure_shaped(r, pi);
        if (r->stop) return r->stop;
        lines += P->nlines;
        props pp; props_init(&pp);
        float bgp = 1;
        for (int i = 0; i < T->ntr; i++) {
            const anim_track *tr = &T->tr[i];
            if (tr->target == TGT_PHRASE) eval_track(tr, t, P->vis_start, P->end, P->vis_end, P->rtl, 0, &pp);
            if (tr->target == TGT_BACKGROUND) { props b; props_init(&b); eval_track(tr, t, P->vis_start, P->end, P->vis_end, 1, 0, &b); bgp *= b.bg * b.opacity; }
        }
        /* phrase backgrounds */
        const bg_spec *bg = P->question && T->q_bg.kind != BG_NONE ? &T->q_bg : &T->bg;
        if (bg->kind == BG_BOX || bg->kind == BG_PILL) {
            float px = bg->pad_x * r->em, py = bg->pad_y * r->em, cxm = (P->x0 + P->x1) / 2, cym = (P->y0 + P->y1) / 2;
            float hw = (P->x1 - P->x0) / 2 + px, hh = (P->y1 - P->y0) / 2 + py;
            hw *= pp.scale * (0.6f + 0.4f * bgp); hh *= pp.scale;
            float rad = bg->kind == BG_PILL ? hh : bg->radius * r->em;
            fill_rrect(r, dst, cxm - hw + pp.dx * r->em, cym - hh + pp.dy * r->em, cxm + hw + pp.dx * r->em, cym + hh + pp.dy * r->em, rad, bg->color, pp.opacity * bgp);
        } else if (bg->kind == BG_LINE_BOX) {
            for (int L = 0; L < P->nlines; L++) {
                float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
                for (int k = P->first; k <= P->last; k++) { wsprite *s = &r->ws[k]; if (s->line != L) continue;
                    if (s->x - s->w / 2 < x0) x0 = s->x - s->w / 2; if (s->x + s->w / 2 > x1) x1 = s->x + s->w / 2;
                    if (s->y - s->size_px * 0.62f < y0) y0 = s->y - s->size_px * 0.62f; if (s->y + s->size_px * 0.62f > y1) y1 = s->y + s->size_px * 0.62f; }
                if (x1 < x0) continue;
                float px = bg->pad_x * r->em, py = bg->pad_y * r->em;
                fill_rrect(r, dst, x0 - px + pp.dx * r->em, y0 - py + pp.dy * r->em, x1 + px + pp.dx * r->em, y1 + py + pp.dy * r->em, bg->radius * r->em, bg->color, pp.opacity * bgp);
            }
        } else if (bg->kind == BG_WORD_PILL) {
            /* pill behind the active word; with follow_active it slides from the previous word */
            int cur = -1, prev = -1;
            for (int k = P->first; k <= P->last; k++) if (t >= r->ws[k].ws && t < r->ws[k].act_end) cur = k;
            if (cur < 0) { for (int k = P->first; k <= P->last; k++) if (t >= r->ws[k].act_end) prev = k; }
            int k = cur >= 0 ? cur : -1;
            if (k >= 0) {
                wsprite *s = &r->ws[k]; float px = bg->pad_x * s->size_px, py = bg->pad_y * s->size_px;
                float x0 = s->x - s->w / 2 - px, x1 = s->x + s->w / 2 + px, y0 = s->y - s->size_px * 0.6f - py, y1 = s->y + s->size_px * 0.6f + py;
                if (bg->follow_active && k > P->first) {
                    wsprite *q = &r->ws[k - 1]; float m = clamp01((float)(t - s->ws) / 140000.f); m = tpl_ease(EZ_OUT_CUBIC, m);
                    float qx0 = q->x - q->w / 2 - px, qx1 = q->x + q->w / 2 + px, qy0 = q->y - q->size_px * 0.6f - py, qy1 = q->y + q->size_px * 0.6f + py;
                    x0 = lerpf(qx0, x0, m); x1 = lerpf(qx1, x1, m); y0 = lerpf(qy0, y0, m); y1 = lerpf(qy1, y1, m);
                }
                rgba_f c = s->highlight ? bg->active_color : bg->color;
                fill_rrect(r, dst, x0, y0, x1, y1, (y1 - y0) / 2 * bg->radius * 2, c, pp.opacity * bgp);
            }
            (void)prev;
        }
        for (int k = P->first; k <= P->last; k++) {
            if (T->mode == LM_WORD) {   /* word k is shown from its onset (minus lead-in) until the next word's onset */
                int64_t lead = (int64_t)(T->lead_in_ms * 1000);
                int64_t from = k == P->first ? P->vis_start : r->ws[k].ws - lead, to = k < P->last ? r->ws[k + 1].ws - lead : P->vis_end;
                if (!(t >= from && t < to)) continue;
            }
            draw_word(r, dst, &r->ws[k], t, &pp, 0); drawn++;
            if (r->stop) return r->stop;
            for (int g = 0; g < r->ws[k].nruns; g++) glyphs += r->ws[k].runs[g].nglyphs;
        }
    }
    if (st) { st->words_drawn = drawn; st->missing_glyphs = r->missing; st->font_fallbacks = r->fallbacks; st->lines = lines; st->glyphs = glyphs;
              st->phrases_shaped = r->shaped; }
    return 0;
}

/* layout introspection for tests and the lab (visual order checks, hit testing) */
int bbsi_render_word_count(const bbsi_renderer *r) { return r->nws; }
int bbsi_render_word_info(const bbsi_renderer *r, int i, int *doc_index, float *x, float *y, float *w, float *h, int *line, int *phrase, int *rtl, int *glyphs, int *runs) {
    if (i < 0 || i >= r->nws) return -1;
    const wsprite *s = &r->ws[i];
    if (doc_index) *doc_index = s->doc_index; if (x) *x = s->x; if (y) *y = s->y; if (w) *w = s->w; if (h) *h = s->h;
    if (line) *line = s->line; if (phrase) *phrase = s->phrase; if (rtl) *rtl = s->rtl;
    if (glyphs) { int g = 0; for (int k = 0; k < s->nruns; k++) g += s->runs[k].nglyphs; *glyphs = g; }
    if (runs) *runs = s->nruns;
    return 0;
}
/* glyph ids of word i (concatenated runs, visual order) - used to verify contextual shaping */
int bbsi_render_word_glyphs(const bbsi_renderer *r, int i, unsigned *out, int cap) {
    if (i < 0 || i >= r->nws) return -1;
    const wsprite *s = &r->ws[i]; int n = 0;
    for (int k = 0; k < s->nruns; k++) for (int g = 0; g < s->runs[k].nglyphs && n < cap; g++) out[n++] = s->runs[k].gid[g];
    return n;
}
int bbsi_render_word_clusters(const bbsi_renderer *r, int i, unsigned *out, int cap) {
    if (i < 0 || i >= r->nws) return -1;
    const wsprite *s = &r->ws[i]; int n = 0;
    for (int k = 0; k < s->nruns; k++) for (int g = 0; g < s->runs[k].nglyphs && n < cap; g++) out[n++] = s->runs[k].cl[g];
    return n;
}
