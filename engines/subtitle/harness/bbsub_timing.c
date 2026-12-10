/* Timing / preview / lifecycle harness (rendering side of TB-015) and representative visual outputs.
 * I-SUBTITLE, PH06-I01. Frame evaluation takes media time as an explicit argument; nothing here reads pointer or
 * keyboard state. Playback uses a monotonic clock (QueryPerformanceCounter / CLOCK_MONOTONIC) as the media clock and
 * renders without any input event. The full Subtitle Studio timeline and application-window playback (the UI side of
 * TB-015) are NOT covered here. */
#include "bbsub_tests.h"
#include "bbs_internal.h"
#include "bbs_sha256.h"
#include "compositor/bbsc.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const cJSON *G(const cJSON *o, const char *k) { return cJSON_GetObjectItemCaseSensitive(o, k); }
static double GN(const cJSON *o, const char *k) { const cJSON *x = G(o, k); return cJSON_IsNumber(x) ? x->valuedouble : NAN; }
static const char *GS(const cJSON *o, const char *k) { const cJSON *x = G(o, k); return cJSON_IsString(x) ? x->valuestring : ""; }

/* scene straight from a canonical document (all cues), resolved Style; optional template */
typedef struct dscene { bbsc_style st; bbsc_cue *c; bbsc_word *w; int nc, nw; } dscene;
static int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c - 'a' + 10; }
static bbsc_color col(const char *s) { bbsc_color c = {(uint8_t)(hexv(s[1]) * 16 + hexv(s[2])), (uint8_t)(hexv(s[3]) * 16 + hexv(s[4])), (uint8_t)(hexv(s[5]) * 16 + hexv(s[6])), (uint8_t)(hexv(s[7]) * 16 + hexv(s[8]))}; return c; }
static int dscene_open(const bbsub_env *e, const cJSON *doc, int W, int H, const char *tpl_json, const char *params, dscene *d, bbsc_scene **out, bbsc_err *err) {
    memset(d, 0, sizeof *d);
    const cJSON *s = G(doc, "style"), *x;
    snprintf(d->st.font_family, sizeof d->st.font_family, "%s", GS(s, "font_family")); d->st.weight = (int)GN(s, "weight"); d->st.font_size_px = (float)GN(s, "font_size_px");
    d->st.fill = col(GS(s, "fill"));
    const cJSON *ol = G(s, "outline"), *sh = G(s, "shadow"), *bg = G(s, "background"), *hl = G(s, "highlight");
    d->st.has_outline = !ol ? 0 : cJSON_IsNull(ol) ? -1 : 1; d->st.has_shadow = !sh ? 0 : cJSON_IsNull(sh) ? -1 : 1;
    d->st.has_background = !bg ? 0 : cJSON_IsNull(bg) ? -1 : 1; d->st.has_highlight = !hl ? 0 : cJSON_IsNull(hl) ? -1 : 1;
    if (d->st.has_outline > 0) { d->st.outline = col(GS(ol, "color")); d->st.outline_px = (float)GN(ol, "width_px"); }
    if (d->st.has_shadow > 0) { d->st.shadow = col(GS(sh, "color")); d->st.shadow_dx = (float)GN(sh, "dx"); d->st.shadow_dy = (float)GN(sh, "dy"); d->st.shadow_blur = (float)GN(sh, "blur"); }
    if (d->st.has_background > 0) d->st.background = col(bg->valuestring);
    if (d->st.has_highlight > 0) d->st.highlight = col(hl->valuestring);
    const char *a = GS(s, "anchor");
    d->st.anchor = !strcmp(a, "center") ? BBSC_ANCHOR_CENTER : !strcmp(a, "top_center") ? BBSC_ANCHOR_TOP_CENTER : !strcmp(a, "custom") ? BBSC_ANCHOR_CUSTOM : BBSC_ANCHOR_BOTTOM_CENTER;
    if ((x = G(s, "position")) && cJSON_IsObject(x)) { d->st.pos_x = (float)GN(x, "x"); d->st.pos_y = (float)GN(x, "y"); }
    const cJSON *sa = G(s, "safe_area");
    d->st.safe_top = (float)GN(sa, "top"); d->st.safe_bottom = (float)GN(sa, "bottom"); d->st.safe_left = (float)GN(sa, "left"); d->st.safe_right = (float)GN(sa, "right");
    const cJSON *cues = G(doc, "cues"), *c, *w;
    d->nc = cJSON_GetArraySize(cues);
    cJSON_ArrayForEach(c, cues) d->nw += cJSON_GetArraySize(G(c, "words"));
    d->c = (bbsc_cue *)calloc((size_t)d->nc + 1, sizeof(bbsc_cue)); d->w = (bbsc_word *)calloc((size_t)d->nw + 1, sizeof(bbsc_word));
    int ci = 0, wi = 0;
    cJSON_ArrayForEach(c, cues) {
        bbsc_cue *q = &d->c[ci++]; q->start_us = (int64_t)GN(c, "start_us"); q->end_us = (int64_t)GN(c, "end_us"); q->lines = (int)GN(c, "lines");
        q->dir = !strcmp(GS(c, "direction"), "rtl") ? BBSC_DIR_RTL : !strcmp(GS(c, "direction"), "ltr") ? BBSC_DIR_LTR : BBSC_DIR_AUTO; q->first_word = wi;
        cJSON_ArrayForEach(w, G(c, "words")) { bbsc_word *o = &d->w[wi++]; o->text = GS(w, "text"); o->start_us = (int64_t)GN(w, "start_us"); o->end_us = (int64_t)GN(w, "end_us");
            o->emphasis = (float)GN(w, "emphasis"); o->highlight = cJSON_IsTrue(G(w, "highlight")); }
        q->word_count = wi - q->first_word;
    }
    const char *fd[1] = {e->fonts};
    bbsc_scene_desc sd; memset(&sd, 0, sizeof sd);
    sd.ref_w = (int)GN(G(doc, "media"), "width"); sd.ref_h = (int)GN(G(doc, "media"), "height"); sd.style = &d->st;
    sd.max_chars_per_line = (int)GN(G(doc, "rules"), "max_chars_per_line");
    sd.cues = d->c; sd.ncues = d->nc; sd.words = d->w; sd.nwords = d->nw;
    sd.template_json = tpl_json; sd.template_dir = ""; sd.template_params_json = params; sd.font_dirs = fd; sd.nfont_dirs = 1;
    int rc = bbsc_scene_new(&sd, W, H, out, err);
    return rc;
}
static void dscene_free(dscene *d) { free(d->c); free(d->w); }
static int frame_hash(bbsc_scene *s, int W, int H, int64_t t, char hex[65], uint8_t *buf) {
    int rc = bbsc_scene_render(s, t, buf, (size_t)W * 4, NULL, NULL);
    bb_sha256_hex(buf, (size_t)W * H * 4, hex);
    return rc;
}
static char *tpl(const bbsub_env *e, const char *id, const char *ver) {
    char a[1100], b[1100], p[1300]; bbsub_join(a, sizeof a, e->templates, id); bbsub_join(b, sizeof b, a, ver); bbsub_join(p, sizeof p, b, "template.json");
    return bbsub_read(p, NULL);
}
static int expected_cue(const cJSON *doc, int64_t t) {
    int i = 0; const cJSON *c; cJSON_ArrayForEach(c, G(doc, "cues")) { if (t >= (int64_t)GN(c, "start_us") && t < (int64_t)GN(c, "end_us")) return i; i++; } return -1;
}

int bbsub_timing(const bbsub_env *e, bbsub_suite *S) {
    /* composed documents through the module are available in <out>/compose */
    char p[1300], d[1100]; bbsub_join(d, sizeof d, e->out, "compose"); bbsub_join(p, sizeof p, d, "doc_synthetic_creator_fa.json");
    cJSON *doc = bbsub_load_json(p);
    if (!doc) { bbsub_rec(S, "K01", "timing harness", 0, 0, "composed document missing (P01 failed?)"); return 1; }
    const int W = 540, H = 960;
    uint8_t *buf = (uint8_t *)malloc((size_t)W * H * 4);
    char *karaoke = tpl(e, "bb.karaoke", "1.0.0"), *kin = tpl(e, "bb.kinetic-energy", "1.0.0");
    const char *tpls[3] = {NULL, karaoke, kin}; const char *tn[3] = {"static", "bb.karaoke", "bb.kinetic-energy"};
    int64_t end = 0; const cJSON *c; cJSON_ArrayForEach(c, G(doc, "cues")) end = (int64_t)GN(c, "end_us");
    /* K01/K02/K03: per template, references from a fresh scene per time, then a seek script on one scene */
    static const double script[] = {0.5, 1.5, 3.0, 1.0, 0.2, 2.9, 5.0, 0.5, 7.25, 4.0, 0.0, 9.99, 3.0, 3.0, 3.0, 1.234567, 6.5, 2.0, 11.0, 0.75};
    const int NS = (int)(sizeof script / sizeof script[0]);
    for (int k = 0; k < 3; k++) {
        double t0 = bbsub_now() * 1000;
        char ref[32][65], got[65]; int ok = 1, cue_ok = 1, distinct = 0; char why[256] = "";
        for (int i = 0; i < NS; i++) {
            dscene ds; bbsc_err err; bbsc_scene *s = NULL;
            if (dscene_open(e, doc, W, H, tpls[k], "{}", &ds, &s, &err)) { ok = 0; snprintf(why, sizeof why, "%s", err.msg); dscene_free(&ds); break; }
            frame_hash(s, W, H, (int64_t)(script[i] * 1e6), ref[i], buf); bbsc_scene_free(s); dscene_free(&ds);
        }
        dscene ds; bbsc_err err; bbsc_scene *s = NULL;
        if (ok && !dscene_open(e, doc, W, H, tpls[k], "{}", &ds, &s, &err)) {
            for (int pass = 0; pass < 2; pass++) for (int i = 0; i < NS; i++) {   /* second pass reversed */
                int j = pass ? NS - 1 - i : i; int64_t t = (int64_t)(script[j] * 1e6);
                frame_hash(s, W, H, t, got, buf);
                if (strcmp(got, ref[j])) { ok = 0; snprintf(why, sizeof why, "t=%.6f differs after seek", script[j]); }
                if (bbsc_scene_active_cue(s, t) != expected_cue(doc, t)) cue_ok = 0;
            }
            for (int i = 1; i < NS; i++) if (strcmp(ref[i], ref[0])) distinct++;
            bbsc_scene_free(s); dscene_free(&ds);
        } else if (ok) { ok = 0; snprintf(why, sizeof why, "%s", err.msg); dscene_free(&ds); }
        char id[8], nm[160]; snprintf(id, sizeof id, "K%02d", k + 1);
        snprintf(nm, sizeof nm, "seek determinism (%s): %d-step forward/backward script == fresh-scene reference; active cue per time correct", tn[k], NS);
        bbsub_rec(S, id, nm, ok && cue_ok && distinct > 5 ? 1 : 0, bbsub_now() * 1000 - t0, "identical=%d cue-selection=%d distinct-frames=%d %s", ok, cue_ok, distinct, why);
    }
    /* K04: monotonic-clock playback without input events, 4 s of media at rate 1.0 */
    {
        double t0w = bbsub_now() * 1000;
        dscene ds; bbsc_err err; bbsc_scene *s = NULL; int frames = 0, mono = 1, prog = 1; double max_gap = 0, last = -1; int last_cue = -1;
        int64_t mt = 0;
        if (!dscene_open(e, doc, W, H, karaoke, "{}", &ds, &s, &err)) {
            double start = bbsub_now();
            for (;;) {
                double now = bbsub_now();
                mt = (int64_t)((now - start) * 1e6);   /* media clock = monotonic clock x rate */
                if (mt >= 4000000) break;
                char h[65]; frame_hash(s, W, H, mt, h, buf); frames++;
                if (last >= 0) { if ((double)mt <= last) mono = 0; if ((double)mt - last > max_gap) max_gap = (double)mt - last; }
                int cue = bbsc_scene_active_cue(s, mt); if (cue >= 0) { if (cue < last_cue) prog = 0; last_cue = cue; }
                last = (double)mt;
            }
            bbsc_scene_free(s); dscene_free(&ds);
        } else dscene_free(&ds);
        cJSON_AddNumberToObject(S->metrics, "playback_frames_4s_540x960", frames);
        cJSON_AddNumberToObject(S->metrics, "playback_max_gap_ms", max_gap / 1000);
        bbsub_rec(S, "K04", "monotonic media clock playback, no input events: time strictly increases, cues advance in order, no stall", frames >= 20 && mono && prog && max_gap < 250000 ? 1 : 0,
                  bbsub_now() * 1000 - t0w, "frames=%d (%.1f fps) monotonic=%d cue-order=%d max-gap=%.1f ms last-cue=%d", frames, frames / 4.0, mono, prog, max_gap / 1000, last_cue);
    }
    /* K05: cancellation is clean; scene reusable; scene create/free cycles release memory */
    {
        double t0w = bbsub_now() * 1000;
        dscene ds; bbsc_err err; bbsc_scene *s = NULL; volatile int cancel = 1; int rc1 = -1, rc2 = -1; char h1[65] = "", h2[65] = "";
        if (!dscene_open(e, doc, W, H, karaoke, "{}", &ds, &s, &err)) {
            rc1 = bbsc_scene_render(s, 1500000, buf, (size_t)W * 4, &cancel, NULL);
            rc2 = frame_hash(s, W, H, 1500000, h1, buf);
            bbsc_scene_free(s); dscene_free(&ds);
            if (!dscene_open(e, doc, W, H, karaoke, "{}", &ds, &s, &err)) { frame_hash(s, W, H, 1500000, h2, buf); bbsc_scene_free(s); }
            dscene_free(&ds);
        } else dscene_free(&ds);
        uint64_t m0 = 0, m1 = 0;
        for (int i = 0; i < 120; i++) {
            if (!dscene_open(e, doc, W, H, i & 1 ? karaoke : NULL, "{}", &ds, &s, &err)) { char h[65]; frame_hash(s, W, H, (int64_t)(i % 9) * 1000000, h, buf); bbsc_scene_free(s); }
            dscene_free(&ds);
            if (i == 19) m0 = bbsub_private_bytes();
        }
        m1 = bbsub_private_bytes();
        double growth = ((double)m1 - (double)m0) / 1048576.0;
        bbsub_rec(S, "K05", "cancellation returns BBSC_CANCELLED and leaves the scene reusable; 120 scene create/render/free cycles plateau",
                  rc1 == BBSC_CANCELLED && rc2 == 0 && h1[0] && !strcmp(h1, h2) && growth < 4.0 ? 1 : 0, bbsub_now() * 1000 - t0w,
                  "cancelled=%d after=%d same-frame=%d private growth after warm-up=%.2f MiB", rc1, rc2, !strcmp(h1, h2), growth);
    }
    free(buf); free(karaoke); free(kin); cJSON_Delete(doc);
    (void)end;
    return 0;
}

/* ---------------------------------------------------------------- visual outputs + contact sheets */
typedef struct shot { const char *doc, *tpl_id, *tpl_ver, *params; int cue; double frac; const char *label; } shot;
static void over(uint8_t *dst, int dw, int dh, int x0, int y0, const uint8_t *src, int sw, int sh, int scale) {
    /* box-downscale src (premultiplied BGRA) by `scale` and composite over opaque dst */
    for (int y = 0; y < sh / scale; y++) for (int x = 0; x < sw / scale; x++) {
        unsigned acc[4] = {0, 0, 0, 0};
        for (int j = 0; j < scale; j++) for (int i = 0; i < scale; i++) { const uint8_t *p = src + ((size_t)(y * scale + j) * sw + (size_t)(x * scale + i)) * 4; for (int k = 0; k < 4; k++) acc[k] += p[k]; }
        int dx = x0 + x, dy = y0 + y; if (dx < 0 || dy < 0 || dx >= dw || dy >= dh) continue;
        uint8_t *d = dst + ((size_t)dy * dw + dx) * 4; unsigned n = (unsigned)(scale * scale), a = acc[3] / n;
        for (int k = 0; k < 3; k++) d[k] = (uint8_t)(acc[k] / n + d[k] * (255 - a) / 255);
        d[3] = 255;
    }
}
static void label(const bbsub_env *e, uint8_t *dst, int dw, int dh, int x0, int y0, int w, const char *text) {
    bbsc_style st; memset(&st, 0, sizeof st); snprintf(st.font_family, sizeof st.font_family, "Inter"); st.weight = 500; st.font_size_px = 22;
    st.fill = (bbsc_color){235, 235, 235, 255}; st.anchor = BBSC_ANCHOR_CENTER;
    bbsc_word wd[16]; bbsc_cue cu; char buf[256]; snprintf(buf, sizeof buf, "%s", text);
    int n = 0; char *p = buf;
    while (*p && n < 16) { while (*p == ' ') *p++ = 0; if (!*p) break; wd[n].text = p; wd[n].start_us = 0; wd[n].end_us = 1; wd[n].emphasis = 0; wd[n].highlight = 0; n++; while (*p && *p != ' ') p++; }
    cu.start_us = 0; cu.end_us = 10; cu.lines = 1; cu.dir = BBSC_DIR_AUTO; cu.first_word = 0; cu.word_count = n;
    const char *fd[1] = {e->fonts};
    bbsc_scene_desc d; memset(&d, 0, sizeof d); d.ref_w = w; d.ref_h = 40; d.style = &st; d.max_chars_per_line = 80; d.cues = &cu; d.ncues = 1; d.words = wd; d.nwords = n;
    d.font_dirs = fd; d.nfont_dirs = 1;
    bbsc_scene *s = NULL; bbsc_err err;
    if (bbsc_scene_new(&d, w, 40, &s, &err)) return;
    uint8_t *px = (uint8_t *)calloc((size_t)w * 40 * 4, 1);
    if (px && !bbsc_scene_render(s, 0, px, (size_t)w * 4, NULL, NULL)) over(dst, dw, dh, x0, y0, px, w, 40, 1);
    free(px); bbsc_scene_free(s);
}
int bbsub_visual(const bbsub_env *e, bbsub_suite *S) {
    static const shot shots[] = {
        {"synthetic_creator_fa", NULL, NULL, NULL, 0, 0.5, "creator static"},
        {"synthetic_creator_fa", "bb.karaoke", "1.0.0", "{}", 2, 0.55, "karaoke"},
        {"synthetic_mixed_fa", NULL, NULL, NULL, 0, 0.5, "mixed fa+en"},
        {"typography_fa", NULL, NULL, NULL, 0, 0.5, "diacritics zwnj"},
        {"typography_fa", NULL, NULL, NULL, 1, 0.5, "digits punctuation"},
        {"synthetic_long_fa", "bb.animated-pill", "1.0.0", "{}", 0, 0.4, "animated pill"},
        {"synthetic_edu_fa", "bb.neon-glow", "1.0.0", "{}", 0, 0.6, "neon glow"},
        {"synthetic_creator_fa", "bb.phrase-stacking", "1.0.0", "{}", 1, 0.6, "phrase stacking"},
        {"synthetic_edu_fa", "bb.word-pop", "1.0.0", "{}", 0, 0.5, "word pop"},
    };
    const int NSH = (int)(sizeof shots / sizeof shots[0]);
    cJSON *golden = e->golden[0] ? bbsub_load_json(e->golden) : NULL;
    int mismatch = 0, compared = 0, ok_all = 1; char det[512] = "";
    for (int orient = 0; orient < 2; orient++) {
        int W = orient ? 1920 : 1080, H = orient ? 1080 : 1920, scale = 3;
        int tw = W / scale, th = H / scale, cols = 3, rows = (NSH + cols - 1) / cols, lh = 40, pad = 12;
        int SW = cols * (tw + pad) + pad, SH = rows * (th + lh + pad) + pad;
        uint8_t *sheet = (uint8_t *)malloc((size_t)SW * SH * 4), *frame = (uint8_t *)malloc((size_t)W * H * 4);
        if (!sheet || !frame) { free(sheet); free(frame); return 1; }
        for (int y = 0; y < SH; y++) for (int x = 0; x < SW; x++) { uint8_t *p = sheet + ((size_t)y * SW + x) * 4; p[0] = 40; p[1] = 34; p[2] = 30; p[3] = 255; }
        for (int i = 0; i < NSH; i++) {
            char pth[1300], dd[1100], fn[200]; bbsub_join(dd, sizeof dd, e->out, "compose"); snprintf(fn, sizeof fn, "doc_%s.json", shots[i].doc); bbsub_join(pth, sizeof pth, dd, fn);
            cJSON *doc = bbsub_load_json(pth); char *tj = shots[i].tpl_id ? tpl(e, shots[i].tpl_id, shots[i].tpl_ver) : NULL;
            if (doc && tj) {   /* template shots: outline/shadow/background left to the template (Style members absent) */
                cJSON *sty = (cJSON *)G(doc, "style");
                cJSON_DeleteItemFromObjectCaseSensitive(sty, "outline"); cJSON_DeleteItemFromObjectCaseSensitive(sty, "shadow"); cJSON_DeleteItemFromObjectCaseSensitive(sty, "background");
            }
            if (doc && orient) {   /* landscape frames come from a landscape document (media 1920x1080, 48 px type) */
                cJSON *md = (cJSON *)G(doc, "media"); cJSON_ReplaceItemInObjectCaseSensitive(md, "width", cJSON_CreateNumber(1920)); cJSON_ReplaceItemInObjectCaseSensitive(md, "height", cJSON_CreateNumber(1080));
                cJSON_ReplaceItemInObjectCaseSensitive((cJSON *)G(doc, "style"), "font_size_px", cJSON_CreateNumber(48));
            }
            const cJSON *cue = doc ? cJSON_GetArrayItem(G(doc, "cues"), shots[i].cue) : NULL;
            dscene ds; bbsc_err err; bbsc_scene *s = NULL; int rc = -1;
            if (cue && !(rc = dscene_open(e, doc, W, H, tj, shots[i].params, &ds, &s, &err))) {
                int64_t t = (int64_t)(GN(cue, "start_us") + shots[i].frac * (GN(cue, "end_us") - GN(cue, "start_us")));
                bbsc_scene_render(s, t, frame, (size_t)W * 4, NULL, NULL);
                char hex[65]; bb_sha256_hex(frame, (size_t)W * H * 4, hex);
                char key[160]; snprintf(key, sizeof key, "%s_%dx%d_%s_c%d", shots[i].doc, W, H, shots[i].tpl_id ? shots[i].tpl_id : "static", shots[i].cue);
                cJSON_AddStringToObject(S->frames, key, hex);
                const cJSON *g = golden ? G(golden, key) : NULL;
                if (cJSON_IsString(g)) { compared++; if (strcmp(g->valuestring, hex)) { mismatch++; size_t l = strlen(det); snprintf(det + l, sizeof det - l, "%s ", key); } }
                uint8_t *png = NULL; size_t n = 0; char out[1300], name[200];
                snprintf(name, sizeof name, "%s.png", key);
                if (!bbsc_png_encode(frame, W, H, (size_t)W * 4, &png, &n)) { char vd[1100]; bbsub_join(vd, sizeof vd, e->out, "visual"); bbsub_mkdir(vd); bbsub_join(out, sizeof out, vd, name); bbsub_write(out, png, n); bbsc_free(png); }
                int cx = pad + (i % cols) * (tw + pad), cy = pad + (i / cols) * (th + lh + pad);
                for (int y = 0; y < th; y++) for (int x = 0; x < tw; x++) { uint8_t *p = sheet + ((size_t)(cy + y) * SW + cx + x) * 4; int chk = ((x / 12) + (y / 12)) & 1; p[0] = p[1] = p[2] = chk ? 70 : 92; }
                over(sheet, SW, SH, cx, cy, frame, W, H, scale);
                char lab[200]; snprintf(lab, sizeof lab, "%s %dx%d", shots[i].label, W, H);
                label(e, sheet, SW, SH, cx, cy + th, tw, lab);
                bbsc_scene_free(s);
            } else ok_all = 0;
            if (cue) dscene_free(&ds);
            free(tj); cJSON_Delete(doc);
            (void)rc;
        }
        uint8_t *png = NULL; size_t n = 0; char out[1300];
        if (!bbsc_png_encode(sheet, SW, SH, (size_t)SW * 4, &png, &n)) { char vd[1100]; bbsub_join(vd, sizeof vd, e->out, "visual"); bbsub_mkdir(vd);
            bbsub_join(out, sizeof out, vd, orient ? "contact_sheet_landscape_1920x1080.png" : "contact_sheet_vertical_1080x1920.png"); bbsub_write(out, png, n); bbsc_free(png); }
        free(sheet); free(frame);
    }
    bbsub_rec(S, "V01", "representative Persian frames (vertical + landscape) and contact sheets rendered", ok_all, 0, "%d shots x 2 orientations", NSH);
    if (golden) bbsub_rec(S, "V02", "pixel comparison against golden frame hashes (same platform build)", mismatch == 0 && compared > 0 ? 1 : 0, 0,
                          "compared=%d mismatched=%d %s", compared, mismatch, det);
    else bbsub_rec(S, "V02", "pixel comparison against golden frame hashes (same platform build)", -1, 0, "no golden file given (first run records frames in results.json)");
    cJSON_Delete(golden);
    return 0;
}
