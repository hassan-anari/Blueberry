/* subtitle@1 render_preview: one transparent PNG frame of the cues visible at at_us (SubtitleRenderPreviewInput),
 * through the shared compositor (bbsc.h). I-SUBTITLE, PH06-I01. */
#include "bbs_internal.h"
#include "compositor/bbsc.h"
#include "bbs_sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c - 'a' + 10; }
static bbsc_color parse_color(const char *s) {
    bbsc_color c; c.r = (uint8_t)(hexv(s[1]) * 16 + hexv(s[2])); c.g = (uint8_t)(hexv(s[3]) * 16 + hexv(s[4]));
    c.b = (uint8_t)(hexv(s[5]) * 16 + hexv(s[6])); c.a = (uint8_t)(hexv(s[7]) * 16 + hexv(s[8])); return c;
}
static double num(const cJSON *o, const char *k) { return cJSON_GetObjectItemCaseSensitive(o, k)->valuedouble; }
static const cJSON *opt(const cJSON *o, const char *k) { const cJSON *x = cJSON_GetObjectItemCaseSensitive(o, k); return x && !cJSON_IsNull(x) ? x : NULL; }

/* builds the compositor scene description from a VALIDATED document (bbs_validate_document) */
typedef struct scene_in { bbsc_style st; bbsc_cue *cues; bbsc_word *words; int ncues, nwords; } scene_in;
static int scene_from_doc(const cJSON *doc, scene_in *si, char *err, size_t cap) {
    memset(si, 0, sizeof *si);
    const cJSON *s = cJSON_GetObjectItemCaseSensitive(doc, "style"), *x;
    bbsc_style *st = &si->st;
    snprintf(st->font_family, sizeof st->font_family, "%s", cJSON_GetObjectItemCaseSensitive(s, "font_family")->valuestring);
    st->font_size_px = (float)num(s, "font_size_px"); st->weight = (int)num(s, "weight");
    st->fill = parse_color(cJSON_GetObjectItemCaseSensitive(s, "fill")->valuestring);
    /* optional members: absent = template default (0), null = none (-1), value = override (1) */
    const cJSON *ol = cJSON_GetObjectItemCaseSensitive(s, "outline"), *sh = cJSON_GetObjectItemCaseSensitive(s, "shadow");
    const cJSON *bg = cJSON_GetObjectItemCaseSensitive(s, "background"), *hl = cJSON_GetObjectItemCaseSensitive(s, "highlight");
    st->has_outline = !ol ? 0 : cJSON_IsNull(ol) ? -1 : 1;
    st->has_shadow = !sh ? 0 : cJSON_IsNull(sh) ? -1 : 1;
    st->has_background = !bg ? 0 : cJSON_IsNull(bg) ? -1 : 1;
    st->has_highlight = !hl ? 0 : cJSON_IsNull(hl) ? -1 : 1;
    if (st->has_outline > 0) { st->outline = parse_color(cJSON_GetObjectItemCaseSensitive(ol, "color")->valuestring); st->outline_px = (float)num(ol, "width_px"); }
    if (st->has_shadow > 0) { st->shadow = parse_color(cJSON_GetObjectItemCaseSensitive(sh, "color")->valuestring);
        st->shadow_dx = (float)num(sh, "dx"); st->shadow_dy = (float)num(sh, "dy"); st->shadow_blur = (float)num(sh, "blur"); }
    if (st->has_background > 0) st->background = parse_color(bg->valuestring);
    if (st->has_highlight > 0) st->highlight = parse_color(hl->valuestring);
    const char *a = cJSON_GetObjectItemCaseSensitive(s, "anchor")->valuestring;
    st->anchor = !strcmp(a, "center") ? BBSC_ANCHOR_CENTER : !strcmp(a, "top_center") ? BBSC_ANCHOR_TOP_CENTER : !strcmp(a, "custom") ? BBSC_ANCHOR_CUSTOM : BBSC_ANCHOR_BOTTOM_CENTER;
    if (st->anchor == BBSC_ANCHOR_CUSTOM) {
        if (!(x = opt(s, "position"))) { bbs_err(err, cap, "style.anchor 'custom' needs style.position"); return BBF_E_ARG; }
        st->pos_x = (float)num(x, "x"); st->pos_y = (float)num(x, "y");
    }
    const cJSON *sa = cJSON_GetObjectItemCaseSensitive(s, "safe_area");
    st->safe_top = (float)num(sa, "top"); st->safe_bottom = (float)num(sa, "bottom"); st->safe_left = (float)num(sa, "left"); st->safe_right = (float)num(sa, "right");
    const cJSON *cues = cJSON_GetObjectItemCaseSensitive(doc, "cues"), *c, *w;
    si->ncues = cJSON_GetArraySize(cues);
    cJSON_ArrayForEach(c, cues) si->nwords += cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(c, "words"));
    si->cues = (bbsc_cue *)calloc((size_t)si->ncues + 1, sizeof(bbsc_cue));
    si->words = (bbsc_word *)calloc((size_t)si->nwords + 1, sizeof(bbsc_word));
    if (!si->cues || !si->words) { bbs_err(err, cap, "out of memory"); return BBF_E_INTERNAL; }
    int ci = 0, wi = 0;
    cJSON_ArrayForEach(c, cues) {
        if (opt(c, "style_override")) { bbs_err(err, cap, "cue %s: style_override is not supported by this renderer build (no contract-defined override keys)",
                                                cJSON_GetObjectItemCaseSensitive(c, "id")->valuestring); return BBF_E_UNSUPPORTED; }
        bbsc_cue *q = &si->cues[ci++];
        q->start_us = (int64_t)num(c, "start_us"); q->end_us = (int64_t)num(c, "end_us"); q->lines = (int)num(c, "lines");
        const char *d = cJSON_GetObjectItemCaseSensitive(c, "direction")->valuestring;
        q->dir = !strcmp(d, "rtl") ? BBSC_DIR_RTL : !strcmp(d, "ltr") ? BBSC_DIR_LTR : BBSC_DIR_AUTO;
        q->first_word = wi;
        cJSON_ArrayForEach(w, cJSON_GetObjectItemCaseSensitive(c, "words")) {
            bbsc_word *o = &si->words[wi++];
            o->text = cJSON_GetObjectItemCaseSensitive(w, "text")->valuestring;
            o->start_us = (int64_t)num(w, "start_us"); o->end_us = (int64_t)num(w, "end_us");
            o->emphasis = (float)num(w, "emphasis"); o->highlight = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(w, "highlight"));
        }
        q->word_count = wi - q->first_word;
    }
    return BBF_OK;
}
static void scene_in_free(scene_in *si) { free(si->cues); free(si->words); }

/* Opens a scene for a validated document at an output size; used by render_preview and the engineering harness. */
/* PH06-IJ-ADOPT01: `a` (initialised by the caller) receives the asset leases the scene uses; the caller releases it with
 * bbs_assets_release AFTER bbsc_scene_free (the scene references the verified font views). */
int bbs_scene_open(bbf_module_inst *m, const cJSON *doc, int W, int H, bbs_assets *a, bbsc_scene **out, char *err, size_t cap);
int bbs_scene_open(bbf_module_inst *m, const cJSON *doc, int W, int H, bbs_assets *a, bbsc_scene **out, char *err, size_t cap) {
    scene_in si; *out = NULL;
    int st = scene_from_doc(doc, &si, err, cap);
    if (st) { scene_in_free(&si); return st; }
    const cJSON *sr = cJSON_GetObjectItemCaseSensitive(doc, "style_ref"), *media = cJSON_GetObjectItemCaseSensitive(doc, "media");
    const cJSON *rules = cJSON_GetObjectItemCaseSensitive(doc, "rules");
    char *tjson = NULL, tdir[1100] = "", *params = NULL;
    const char *tid = cJSON_GetObjectItemCaseSensitive(sr, "template_id")->valuestring, *tver = cJSON_GetObjectItemCaseSensitive(sr, "template_version")->valuestring;
    const char *tsha = cJSON_GetObjectItemCaseSensitive(sr, "template_sha256")->valuestring;
    int found;
    if (!strcmp(tid, BBSC_BUILTIN_TEMPLATE_ID)) {
        /* PH06-I02 (F3): the explicit default style is the module's built-in static template, selected by its exact identity
         * (id, version, SHA-256 of its bytes, no parameters). It is resolved here, never through the package store, and
         * nothing else ever falls back to it. */
        const char *bj = bbsc_builtin_template_json(); char hex[65]; bb_sha256_hex(bj, strlen(bj), hex);
        if (strcmp(tver, BBSC_BUILTIN_TEMPLATE_VERSION)) { scene_in_free(&si); bbs_err(err, cap, "template %s@%s is not available (this module has %s@%s built in)", tid, tver, BBSC_BUILTIN_TEMPLATE_ID, BBSC_BUILTIN_TEMPLATE_VERSION); return BBF_E_NOT_FOUND; }
        if (strcmp(tsha, hex)) { scene_in_free(&si); bbs_err(err, cap, "style_ref.template_sha256 does not match the built-in template %s@%s (%s)", tid, tver, hex); return BBF_E_VERIFY; }
        if (cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(sr, "params")) > 0) { scene_in_free(&si); bbs_err(err, cap, "template %s@%s has no parameters", tid, tver); return BBF_E_ARG; }
        found = 2;
    } else {
        /* PH06-I02 (F3): a pinned template that is not installed (removed, other version, other id) is an error; it was
         * rendered with the default style before. PH06-IJ-ADOPT01: resolved through the host's verified asset services
         * (exact content pin) when offered; NOT_FOUND / VERIFY semantics unchanged (bbs_assets.c). */
        int ts = bbs_assets_template(a, tid, tver, tsha, &tjson, err, cap);
        if (ts != BBF_OK) { scene_in_free(&si); return ts; }
        if (!a->services) snprintf(tdir, sizeof tdir, "%s", a->tpl_dir);
        found = 1;
    }
    if (found == 1) {
        const cJSON *p = cJSON_GetObjectItemCaseSensitive(sr, "params"), *x;
        cJSON_ArrayForEach(x, p) if (!cJSON_IsString(x) && !cJSON_IsNumber(x) && !cJSON_IsBool(x)) {
            free(tjson); scene_in_free(&si); bbs_err(err, cap, "style_ref.params.%s: template parameters are strings, numbers or booleans", x->string); return BBF_E_ARG; }
        params = cJSON_PrintUnformatted(p);
    }
    int fs = bbs_assets_fonts(a, err, cap);
    if (fs != BBF_OK) { free(tjson); cJSON_free(params); scene_in_free(&si); return fs; }
    const char *fd[4]; int nf = a->services ? 0 : a->ndirs; for (int i = 0; i < nf; i++) fd[i] = a->dirs[i];
    bbsc_scene_desc d; memset(&d, 0, sizeof d);
    { double mw = num(media, "width"), mh = num(media, "height");   /* schema: >= 1, no upper bound */
      d.ref_w = mw > 1e6 ? 1000000 : (int)mw; d.ref_h = mh > 1e6 ? 1000000 : (int)mh; }
    d.style = &si.st; d.max_chars_per_line = (int)num(rules, "max_chars_per_line");
    d.cues = si.cues; d.ncues = si.ncues; d.words = si.words; d.nwords = si.nwords;
    d.template_json = tjson; d.template_dir = tdir; d.template_params_json = params;
    d.font_dirs = fd; d.nfont_dirs = nf;
    d.font_mems = a->services ? a->fonts : NULL; d.nfont_mems = a->services ? a->nfonts : 0;
    bbsc_err e; memset(&e, 0, sizeof e);
    int rc = bbsc_scene_new(&d, W, H, out, &e);
    free(tjson); cJSON_free(params); scene_in_free(&si);
    if (rc) {
        bbs_err(err, cap, "%s", e.msg);
        return rc == BBSC_E_FONT ? BBF_E_UNAVAILABLE : rc == BBSC_E_UNSUPPORTED ? BBF_E_UNSUPPORTED : rc == BBSC_E_TEMPLATE ? (strstr(e.msg, "parameter") ? BBF_E_ARG : BBF_E_FORMAT)
             : rc == BBSC_E_NOMEM ? BBF_E_INTERNAL : BBF_E_ARG;   /* BBSC_E_UNSUPPORTED includes the engine limits (F1) */
    }
    return BBF_OK;
}

static int poll_ctx(void *p) { return bbs_ctx_stop((bbs_ctx *)p) != 0; }

int bbs_op_render_preview(bbs_ctx *c, const cJSON *in, const char *path, bbs_out *o) {
    char err[400] = "";
    bbs_v V = {err, sizeof err, 0}, *v = &V;
    static const char *const K[] = {"schema", "document", "at_us", "width", "height", "output", 0};
    int64_t at = 0, W = 0, H = 0;
    if (bbs_v_keys(v, in, "input", K, NULL)) goto bad;
    const char *sc = bbs_v_str(v, in, "input", "schema", 1, 64, NULL);
    if (sc && strcmp(sc, "blueberry.subtitle_preview_request.v1")) bbs_v_fail(v, "input", "schema must be blueberry.subtitle_preview_request.v1");
    bbs_v_int(v, in, "input", "at_us", 0, BBS_MAX_US, &at);
    bbs_v_int(v, in, "input", "width", 16, 8192, &W);
    bbs_v_int(v, in, "input", "height", 16, 8192, &H);
    const cJSON *out = bbs_v_get(v, in, "input", "output", BJ_OBJ), *doc = bbs_v_get(v, in, "input", "document", BJ_OBJ);
    if (out) bbs_validate_output_ref(v, out, "input.output");
    if (V.bad) goto bad;
    if (bbs_validate_document(doc, err, sizeof err)) goto bad;
    int st = bbs_output_path_check(path, ".png", err, sizeof err);
    if (st) { snprintf(o->msg, sizeof o->msg, "output path refused: %s", err); return o->status = st; }
    if ((st = bbs_ctx_stop(c))) return o->status = st;
    bbs_ctx_progress(c, 0.1, "layout");
    bbsc_scene *scene = NULL;
    bbs_assets as; bbs_assets_init(&as, c->m);
    if ((st = bbs_scene_open(c->m, doc, (int)W, (int)H, &as, &scene, err, sizeof err))) { bbs_assets_release(&as); snprintf(o->msg, sizeof o->msg, "%s", err); return o->status = st; }
    size_t stride = (size_t)W * 4;   /* W, H <= 8192 (validated): at most 256 MiB, no size_t overflow */
    uint8_t *px = (uint8_t *)malloc(stride * (size_t)H);
    if (!px) { bbsc_scene_free(scene); bbs_assets_release(&as); snprintf(o->msg, sizeof o->msg, "out of memory for a %lldx%lld frame", (long long)W, (long long)H); return o->status = BBF_E_INTERNAL; }
    bbsc_stats stats; bbsc_err re; memset(&re, 0, sizeof re);
    const volatile int *cf = c->progress && c->progress->cancel ? c->progress->cancel : &c->cancel_flag;
    /* PH06-I02 (F6): the compositor polls the host flag, cancel_all and the deadline inside rasterisation/blur/compositing */
    int rc = bbsc_scene_render_ex(scene, at, px, stride, cf, poll_ctx, c, &stats, &re);
    bbsc_scene_free(scene);
    bbs_assets_release(&as);   /* after the scene: it referenced the verified font views */
    if (rc == BBSC_CANCELLED || (st = bbs_ctx_stop(c))) { free(px); st = st ? st : bbs_ctx_stop(c); return o->status = st ? st : BBF_CANCELLED; }
    if (rc == BBSC_E_UNSUPPORTED) { free(px); snprintf(o->msg, sizeof o->msg, "%s", re.msg); return o->status = BBF_E_UNSUPPORTED; }
    if (rc) { free(px); snprintf(o->msg, sizeof o->msg, "compositor failed (%d)%s%s", rc, re.msg[0] ? ": " : "", re.msg); return o->status = BBF_E_INTERNAL; }
    bbs_ctx_progress(c, 0.7, "encode");
    uint8_t *png = NULL; size_t plen = 0;
    rc = bbsc_png_encode_ex(px, (int)W, (int)H, stride, &png, &plen, poll_ctx, c);
    free(px);
    if (rc == BBSC_CANCELLED) { st = bbs_ctx_stop(c); return o->status = st ? st : BBF_CANCELLED; }
    if (rc) { snprintf(o->msg, sizeof o->msg, "PNG encoding failed (%d)", rc); return o->status = BBF_E_INTERNAL; }
    if ((st = bbs_ctx_stop(c))) { bbsc_free(png); return o->status = st; }
    char sha[65];
    st = bbs_write_verified(c, path, png, plen, sha, err, sizeof err);
    bbsc_free(png);
    if (st) { snprintf(o->msg, sizeof o->msg, "%s", err); return o->status = st; }
    cJSON *r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "schema", "blueberry.preview_result.v1");
    cJSON *of = cJSON_AddObjectToObject(r, "output");
    cJSON_AddStringToObject(of, "handle", cJSON_GetObjectItemCaseSensitive(out, "handle")->valuestring);
    cJSON_AddStringToObject(of, "sha256", sha);
    cJSON_AddNumberToObject(of, "size", (double)plen);
    cJSON_AddStringToObject(of, "media_type", "image/png");
    cJSON_AddNumberToObject(r, "width", (double)W);
    cJSON_AddNumberToObject(r, "height", (double)H);
    BBS_AINC(&g_bbs.renders);
    bbs_ctx_progress(c, 1.0, "done");
    o->output = r;
    return o->status = BBF_OK;
bad:
    snprintf(o->msg, sizeof o->msg, "%s", err);
    return o->status = BBF_E_ARG;
}
