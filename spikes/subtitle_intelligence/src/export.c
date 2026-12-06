/* TXT / SRT / ASS exports of the canonical document. ASS is an interchange approximation: every template feature that
 * ASS/libass cannot express is listed in the returned report (never silently dropped). */
#include "tpl_internal.h"
#include "bb_platform.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int bbsi_export_txt(const bbsi_doc *d, const char *path) {
    char *t = bbsi_doc_text(d, 0); int rc = bb_write_file_atomic(path, t, strlen(t)); free(t); return rc;
}
static void ts_srt(char *o, int64_t us) { if (us < 0) us = 0; long long ms = (us + 500) / 1000; sprintf(o, "%02lld:%02lld:%02lld,%03lld", ms / 3600000, (ms / 60000) % 60, (ms / 1000) % 60, ms % 1000); }
static void ts_ass(char *o, int64_t us) { if (us < 0) us = 0; long long cs = (us + 5000) / 10000; sprintf(o, "%lld:%02lld:%02lld.%02lld", cs / 360000, (cs / 6000) % 60, (cs / 100) % 60, cs % 100); }

/* cues = analysis phrases (lines inside a phrase = analysis lines) */
typedef void (*cue_fn)(void *u, const bbsi_doc *d, int a, int b, int64_t s, int64_t e, int idx);
static void for_cues(const bbsi_doc *d, cue_fn fn, void *u) {
    int i = 0, idx = 0;
    while (i < d->nw) {
        while (i < d->nw && d->w[i].deleted) i++;
        if (i >= d->nw) break;
        int ph = d->w[i].phrase, j = i, last = i;
        while (j < d->nw && (d->w[j].deleted || d->w[j].phrase == ph)) { if (!d->w[j].deleted) last = j; j++; if (ph < 0) break; }
        int64_t s = d->w[i].start_us, e = d->w[last].end_us; if (e <= s) e = s + 300000;
        fn(u, d, i, last, s, e, ++idx);
        i = last + 1;
    }
}
typedef struct { FILE *f; } srt_u;
static void srt_cue(void *u, const bbsi_doc *d, int a, int b, int64_t s, int64_t e, int idx) {
    FILE *f = ((srt_u *)u)->f; char x[32], y[32]; ts_srt(x, s); ts_srt(y, e);
    fprintf(f, "%d\r\n%s --> %s\r\n", idx, x, y);
    int line = -2, first = 1;
    for (int k = a; k <= b; k++) { if (d->w[k].deleted) continue;
        if (line != -2 && d->w[k].line != line) fprintf(f, "\r\n"); else if (!first) fputc(' ', f);
        fputs(d->w[k].text, f); line = d->w[k].line; first = 0; }
    fprintf(f, "\r\n\r\n");
}
int bbsi_export_srt(const bbsi_doc *d, const char *path) {
    char tmp[1300]; snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = bb_fopen(tmp, "wb"); if (!f) return -1;
    srt_u u = {f}; for_cues(d, srt_cue, &u);
    if (fclose(f)) return -1;
    return bb_rename(tmp, path);
}

static void ass_color(char *o, rgba_f c) {   /* &HAABBGGRR, alpha inverted */
    int a = 255 - (int)lroundf(c.a * 255), r = (int)lroundf(c.r * 255), g = (int)lroundf(c.g * 255), b = (int)lroundf(c.b * 255);
    sprintf(o, "&H%02X%02X%02X%02X", a, b, g, r);
}
static void ass_c(char *o, rgba_f c) { int r = (int)lroundf(c.r * 255), g = (int)lroundf(c.g * 255), b = (int)lroundf(c.b * 255); sprintf(o, "&H%02X%02X%02X&", b, g, r); }
typedef struct { FILE *f; const bbsi_tpl *t; int W, H; char *rep; size_t cap; int karaoke, pop, fade; float em; } ass_u;
static void rep(ass_u *u, const char *s) {
    if (!u->rep) return;
    if (strstr(u->rep, s)) return;
    size_t n = strlen(u->rep); snprintf(u->rep + n, u->cap - n, "%s\n", s);
}
static void ass_cue(void *uu, const bbsi_doc *d, int a, int b, int64_t s, int64_t e, int idx) {
    ass_u *u = (ass_u *)uu; const bbsi_tpl *t = u->t; (void)idx;
    char x[32], y[32]; ts_ass(x, s - (int64_t)(t->lead_in_ms * 1000) > 0 ? s - (int64_t)(t->lead_in_ms * 1000) : 0); ts_ass(y, e + (int64_t)(t->hold_ms * 1000));
    fprintf(u->f, "Dialogue: 0,%s,%s,BB,,0,0,0,,", x, y);
    if (u->fade) fprintf(u->f, "{\\fad(%d,%d)}", 150, 120);
    int line = -2; int64_t prev = s - (int64_t)(t->lead_in_ms * 1000); if (prev < 0) prev = 0;
    char hc[24]; ass_c(hc, t->st_highlight.set_mask & WS_FILL ? t->st_highlight.fill : t->base.fill);
    char bc[24]; ass_c(bc, t->base.fill);
    for (int k = a; k <= b; k++) {
        const bbsi_word *w = &d->w[k]; if (w->deleted) continue;
        if (line != -2 && w->line != line) fputs("\\N", u->f); else if (line != -2) fputc(' ', u->f);
        line = w->line;
        if (u->karaoke) { long dur = (long)((w->end_us - prev) / 10000); if (dur < 1) dur = 1; fprintf(u->f, "{\\kf%ld}", dur); prev = w->end_us; }
        if (w->highlight) {
            fprintf(u->f, "{\\c%s", hc);
            if (t->highlight_size != 1) fprintf(u->f, "\\fscx%d\\fscy%d", (int)(t->highlight_size * 100), (int)(t->highlight_size * 100));
            fputc('}', u->f);
        }
        if (u->pop) { long st = (long)((w->start_us - s + (int64_t)(t->lead_in_ms * 1000)) / 1000); if (st < 0) st = 0;
            fprintf(u->f, "{\\t(%ld,%ld,\\fscx112\\fscy112)\\t(%ld,%ld,\\fscx100\\fscy100)}", st, st + 90, st + 90, st + 180); }
        int pk = k - 1, nk = k + 1; while (pk >= a && d->w[pk].deleted) pk--; while (nk <= b && d->w[nk].deleted) nk++;
        char tx[300]; bbsi_fa_digits_ctx(w->text, pk >= a ? d->w[pk].text : NULL, nk <= b ? d->w[nk].text : NULL, tx, sizeof tx, t->digits); fputs(tx, u->f);
        if (w->highlight) fprintf(u->f, "{\\c%s\\fscx100\\fscy100}", bc);
    }
    fputs("\r\n", u->f);
}
int bbsi_export_ass(const bbsi_doc *d, const bbsi_tpl *t, int W, int H, const char *path, char *report, size_t cap) {
    char tmp[1300]; snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = bb_fopen(tmp, "wb"); if (!f) return -1;
    if (report && cap) report[0] = 0;
    ass_u u = {f, t, W, H, report, cap, 0, 0, 0, t->size * H};
    char fam[128]; snprintf(fam, sizeof fam, "%s", t->fonts[0]); char *dot = strrchr(fam, '.'); if (dot) *dot = 0; char *br = strchr(fam, '['); if (br) *br = 0;
    /* full font name ("Vazirmatn Black") so libass selects the template's weight; "-Regular" maps to the family */
    { size_t L = strlen(fam); if (L > 8 && !strcmp(fam + L - 8, "-Regular")) fam[L - 8] = 0; for (char *q = fam; *q; q++) if (*q == '-') *q = ' ';
      if (!strcmp(fam, "Vazirmatn RD Bold")) snprintf(fam, sizeof fam, "Vazirmatn RD Bold"); }
    char pc[24], sc[24], oc[24], bk[24]; ass_color(pc, t->base.fill); ass_color(sc, t->st_highlight.set_mask & WS_FILL ? t->st_highlight.fill : t->base.fill);
    ass_color(oc, t->base.stroke); ass_color(bk, t->bg.kind == BG_BOX || t->bg.kind == BG_PILL || t->bg.kind == BG_LINE_BOX ? t->bg.color : t->base.shadow);
    int border_style = (t->bg.kind == BG_BOX || t->bg.kind == BG_LINE_BOX || t->bg.kind == BG_PILL) ? 3 : 1;
    int an = t->y > 0.66f ? 2 : t->y < 0.33f ? 8 : 5;
    int marginv = an == 2 ? (int)((1 - t->y) * H - t->size * H) : an == 8 ? (int)(t->y * H - t->size * H) : 0; if (marginv < 0) marginv = 0;
    fprintf(f, "\xEF\xBB\xBF[Script Info]\r\n; Blueberry bbsi ASS export (approximation of template %s@%s; see report)\r\nScriptType: v4.00+\r\nPlayResX: %d\r\nPlayResY: %d\r\nWrapStyle: 2\r\nScaledBorderAndShadow: yes\r\n\r\n", t->id, t->version, W, H);
    fprintf(f, "[V4+ Styles]\r\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\r\n");
    fprintf(f, "Style: BB,%s,%d,%s,%s,%s,%s,0,0,0,0,100,100,0,0,%d,%.1f,%.1f,%d,%d,%d,%d,-1\r\n\r\n", fam, (int)lroundf(t->size * H), pc, sc, oc, bk,
            border_style, border_style == 3 ? t->bg.pad_y * t->size * H : t->base.stroke_w * t->size * H, t->base.shadow.a > 0 ? t->base.shadow_dy * t->size * H : 0.0,
            an, (int)(t->safe_l * W), (int)(t->safe_r * W), marginv);
    fprintf(f, "[Events]\r\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\r\n");
    for (int i = 0; i < t->ntr; i++) {
        const anim_track *tr = &t->tr[i];
        switch (tr->prim) {
        case PR_KARAOKE: u.karaoke = 1; rep(&u, "karaoke: APPROXIMATED as \\kf (fill sweep uses SecondaryColour; per-word timing kept)"); break;
        case PR_POP: case PR_SCALE: if (tr->target != TGT_PHRASE) { u.pop = 1; rep(&u, "pop/scale per word: APPROXIMATED as \\t(\\fscx/\\fscy) around the word onset; easing curve not representable (linear \\t)"); }
            else rep(&u, "phrase scale-in: DROPPED (no per-event transform origin control in this export)"); break;
        case PR_FADE: case PR_OPACITY: if (tr->target == TGT_PHRASE) { u.fade = 1; rep(&u, "phrase fade: APPROXIMATED as \\fad(150,120)"); } else rep(&u, "per-word fade/opacity: DROPPED"); break;
        case PR_SLIDE: rep(&u, "slide: DROPPED (\\move per word not emitted)"); break;
        case PR_BOUNCE: rep(&u, "bounce: DROPPED (no easing curves in ASS)"); break;
        case PR_ROTATE: rep(&u, "rotation animation: DROPPED"); break;
        case PR_COLOR: rep(&u, "color transition: DROPPED (only static highlight colour exported)"); break;
        case PR_STROKE: rep(&u, "stroke animation: DROPPED"); break;
        case PR_SHADOW: rep(&u, "shadow animation: DROPPED"); break;
        case PR_BG: rep(&u, "background transition: DROPPED"); break;
        case PR_BLUR: rep(&u, "entrance blur: DROPPED (\\blur is static in this export)"); break;
        case PR_GLOW: rep(&u, "glow: DROPPED (no glow in ASS)"); break;
        case PR_KEYFRAMES: rep(&u, "keyframe track: DROPPED (no general keyframes in ASS)"); break;
        case PR_TRAIL: rep(&u, "motion trail: DROPPED"); break;
        default: break;
        }
    }
    if (t->base.gradient || t->st_highlight.gradient) rep(&u, "gradient fill: DROPPED (solid PrimaryColour)");
    if (t->base.glow.a > 0 || t->st_highlight.glow.a > 0) rep(&u, "static glow: DROPPED");
    if (t->bg.kind == BG_PILL) rep(&u, "pill background: APPROXIMATED as rectangular box (BorderStyle 3)");
    if (t->bg.kind == BG_LINE_BOX) rep(&u, "per-line box: APPROXIMATED by BorderStyle 3");
    if (t->bg.kind == BG_WORD_PILL) rep(&u, "per-word moving pill: DROPPED");
    if (t->nlayers) rep(&u, "layered typography: DROPPED (single layer)");
    if (t->behind_subject) rep(&u, "behind-subject masking: DROPPED (no masks in ASS)");
    if (t->mode == LM_STACK || t->size_by_emphasis > 0) rep(&u, "stack / emphasis-scaled layout: APPROXIMATED (\\fscx on highlights only, libass wraps lines itself)");
    if (t->mode == LM_WORD) rep(&u, "single-word layout: APPROXIMATED as phrase cues");
    if (t->st_upcoming.set_mask & WS_OPACITY) rep(&u, "word-by-word reveal: DROPPED unless karaoke (all words of a cue are visible)");
    if (t->st_active.set_mask) rep(&u, "active-word style: DROPPED (except karaoke sweep)");
    if (t->price_style) rep(&u, "price emphasis style: APPROXIMATED as highlight colour");
    if (t->q_bg.kind != BG_NONE || t->has_question_y) rep(&u, "question/answer styling: DROPPED");
    if (t->base.shadow_blur > 0 && t->base.shadow.a > 0) rep(&u, "soft shadow: APPROXIMATED as hard ASS shadow");
    rep(&u, "line breaking: ASS uses \\N at analysis line breaks; the native compositor wraps by measured pixel width (may differ)");
    for_cues(d, ass_cue, &u);
    if (fclose(f)) return -1;
    return bb_rename(tmp, path);
}
