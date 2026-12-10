/* Strict validation of the canonical native documents used by subtitle@1: blueberry.transcript.v1 and
 * blueberry.subtitle.v1 (schema rules + the semantic rules of tools/contracts/contractlib.py semantic_errors()).
 * Unknown keys, duplicate keys, wrong types and out-of-range values are refused, as the schemas say
 * (additionalProperties: false). I-SUBTITLE, PH06-I01. */
#include "bbs_internal.h"
#include <float.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- transcript */
static int range_obj(bbs_v *v, const cJSON *r, const char *path) {
    static const char *const K[] = {"start_us", "end_us", 0};
    if (bbs_v_keys(v, r, path, K, NULL)) return -1;
    int64_t a, b;
    if (bbs_v_int(v, r, path, "start_us", 0, BBS_MAX_US, &a) || bbs_v_int(v, r, path, "end_us", 0, BBS_MAX_US, &b)) return -1;
    return 0;
}
static int conf(bbs_v *v, const cJSON *o, const char *path) {
    const cJSON *c = bbs_v_get(v, o, path, "confidence", BJ_NULL | BJ_NUM);
    if (!c) return -1;
    if (cJSON_IsNumber(c)) return bbs_v_num(v, o, path, "confidence", 0, 1, NULL);
    return 0;
}

/* simple open-addressing set of ids ("w000001") */
typedef struct idset { char (*k)[12]; int *val; size_t cap; } idset;
static unsigned long hstr(const char *s) { unsigned long h = 5381; while (*s) h = h * 33 + (unsigned char)*s++; return h; }
static int idset_init(idset *s, size_t n) { s->cap = 16; while (s->cap < n * 2 + 16) s->cap *= 2; s->k = calloc(s->cap, 12); s->val = calloc(s->cap, sizeof(int)); return s->k && s->val ? 0 : -1; }
static void idset_free(idset *s) { free(s->k); free(s->val); }
static int idset_add(idset *s, const char *id, int val) {   /* 1 added, 0 duplicate */
    size_t i = hstr(id) & (s->cap - 1);
    while (s->k[i][0]) { if (!strcmp(s->k[i], id)) return 0; i = (i + 1) & (s->cap - 1); }
    snprintf(s->k[i], 12, "%s", id); s->val[i] = val; return 1;
}
static int idset_find(const idset *s, const char *id) {
    size_t i = hstr(id) & (s->cap - 1);
    while (s->k[i][0]) { if (!strcmp(s->k[i], id)) return s->val[i]; i = (i + 1) & (s->cap - 1); }
    return -1;
}

int bbs_validate_transcript(const cJSON *t, char *err, size_t cap) {
    bbs_v V = {err, cap, 0}, *v = &V;
    static const char *const K[] = {"schema", "transcript_id", "content_id", "source", "language", "direction", "engine",
                                    "low_confidence_threshold", "segments", "words", "created_at", 0};
    if (bbs_v_keys(v, t, "transcript", K, NULL)) return BBF_E_ARG;
    const char *sc = bbs_v_str(v, t, "transcript", "schema", 1, 64, NULL);
    if (sc && strcmp(sc, "blueberry.transcript.v1")) bbs_v_fail(v, "transcript", "schema must be blueberry.transcript.v1");
    bbs_v_str(v, t, "transcript", "transcript_id", 36, 36, bbs_pat_uuid);
    const cJSON *ci = bbs_v_get(v, t, "transcript", "content_id", BJ_NULL | BJ_STR);
    if (ci && cJSON_IsString(ci)) bbs_v_str(v, t, "transcript", "content_id", 36, 36, bbs_pat_uuid);
    const cJSON *src = bbs_v_get(v, t, "transcript", "source", BJ_OBJ);
    if (src) {
        static const char *const SK[] = {"asset_id", "asset_sha256", "audio_stream", "range_us", 0};
        if (!bbs_v_keys(v, src, "transcript.source", SK, NULL)) {
            bbs_v_str(v, src, "transcript.source", "asset_id", 36, 36, bbs_pat_uuid);
            bbs_v_str(v, src, "transcript.source", "asset_sha256", 64, 64, bbs_pat_sha256);
            bbs_v_int(v, src, "transcript.source", "audio_stream", 0, 2147483647LL, NULL);
            const cJSON *r = bbs_v_get(v, src, "transcript.source", "range_us", BJ_NULL | BJ_OBJ);
            if (r && cJSON_IsObject(r)) range_obj(v, r, "transcript.source.range_us");
        }
    }
    bbs_v_str(v, t, "transcript", "language", 2, 12, bbs_pat_lang);
    const char *dir = bbs_v_str(v, t, "transcript", "direction", 3, 4, NULL);
    if (dir && strcmp(dir, "rtl") && strcmp(dir, "ltr") && strcmp(dir, "auto")) bbs_v_fail(v, "transcript", "direction must be rtl|ltr|auto");
    const cJSON *en = bbs_v_get(v, t, "transcript", "engine", BJ_OBJ);
    if (en) {
        static const char *const EK[] = {"id", "version", "package_id", "package_version", "word_timing", 0};
        if (!bbs_v_keys(v, en, "transcript.engine", EK, NULL)) {
            bbs_v_str(v, en, "transcript.engine", "id", 1, 64, bbs_pat_engine_id);
            bbs_v_str(v, en, "transcript.engine", "version", 0, 64, NULL);
            bbs_v_str(v, en, "transcript.engine", "package_id", 1, 128, bbs_pat_pkg_id);
            bbs_v_str(v, en, "transcript.engine", "package_version", 0, 64, NULL);
            const char *wt = bbs_v_str(v, en, "transcript.engine", "word_timing", 1, 16, NULL);
            if (wt && strcmp(wt, "none") && strcmp(wt, "native") && strcmp(wt, "ctc_aggregated") && strcmp(wt, "token"))
                bbs_v_fail(v, "transcript.engine", "word_timing must be none|native|ctc_aggregated|token");
        }
    }
    bbs_v_num(v, t, "transcript", "low_confidence_threshold", 0, 1, NULL);
    bbs_v_str(v, t, "transcript", "created_at", 20, 24, bbs_pat_utc);
    const cJSON *segs = bbs_v_get(v, t, "transcript", "segments", BJ_ARR), *words = bbs_v_get(v, t, "transcript", "words", BJ_ARR);
    if (V.bad) return BBF_E_ARG;
    int ns = cJSON_GetArraySize(segs), nw = cJSON_GetArraySize(words);
    if (ns > 100000) { bbs_v_fail(v, "transcript.segments", "more than 100000 segments"); return BBF_E_ARG; }
    if (nw > 1000000) { bbs_v_fail(v, "transcript.words", "more than 1000000 words"); return BBF_E_ARG; }
    idset seg = {0}, wid = {0};
    if (idset_init(&seg, (size_t)ns) || idset_init(&wid, (size_t)nw)) { idset_free(&seg); idset_free(&wid); bbs_v_fail(v, "transcript", "out of memory"); return BBF_E_INTERNAL; }
    static const char *const GK[] = {"id", "start_us", "end_us", "text", "confidence", 0};
    static const char *const WK[] = {"id", "text", "start_us", "end_us", "confidence", "segment_id", 0};
    const cJSON *x; int i = 0; char path[64];
    cJSON_ArrayForEach(x, segs) {
        snprintf(path, sizeof path, "transcript.segments[%d]", i++);
        if (bbs_v_keys(v, x, path, GK, NULL)) break;
        const char *id = bbs_v_str(v, x, path, "id", 7, 10, bbs_pat_seg_id);
        int64_t a = 0, b = 0;
        bbs_v_int(v, x, path, "start_us", 0, BBS_MAX_US, &a); bbs_v_int(v, x, path, "end_us", 0, BBS_MAX_US, &b);
        bbs_v_str(v, x, path, "text", 0, 10000, NULL);
        conf(v, x, path);
        if (V.bad) break;
        if (!idset_add(&seg, id, i - 1)) { bbs_v_fail(v, path, "duplicate segment id %s", id); break; }
    }
    int64_t prev = -1; i = 0;
    if (!V.bad) cJSON_ArrayForEach(x, words) {
        snprintf(path, sizeof path, "transcript.words[%d]", i++);
        if (bbs_v_keys(v, x, path, WK, NULL)) break;
        const char *id = bbs_v_str(v, x, path, "id", 7, 10, bbs_pat_word_id);
        bbs_v_str(v, x, path, "text", 1, 200, NULL);
        int64_t a = 0, b = 0;
        bbs_v_int(v, x, path, "start_us", 0, BBS_MAX_US, &a); bbs_v_int(v, x, path, "end_us", 0, BBS_MAX_US, &b);
        conf(v, x, path);
        const char *sid = bbs_v_str(v, x, path, "segment_id", 7, 10, bbs_pat_seg_id);
        if (V.bad) break;
        if (b < a) { bbs_v_fail(v, path, "end_us before start_us"); break; }
        if (a < prev) { bbs_v_fail(v, path, "words not ordered by start_us"); break; }
        prev = a;
        if (idset_find(&seg, sid) < 0) { bbs_v_fail(v, path, "references unknown segment %s", sid); break; }
        if (!idset_add(&wid, id, i - 1)) { bbs_v_fail(v, path, "duplicate word id %s", id); break; }
    }
    idset_free(&seg); idset_free(&wid);
    return V.bad ? BBF_E_ARG : BBF_OK;
}

/* ---------------------------------------------------------------- subtitle document parts */
static int color(bbs_v *v, const cJSON *o, const char *path, const char *k) { return bbs_v_str(v, o, path, k, 9, 9, bbs_pat_color) ? 0 : -1; }

int bbs_validate_style(bbs_v *v, const cJSON *s, const char *path) {
    static const char *const R[] = {"font_family", "font_size_px", "weight", "fill", "anchor", "safe_area", 0};
    static const char *const O[] = {"outline", "shadow", "background", "highlight", "position", 0};
    if (bbs_v_keys(v, s, path, R, O)) return -1;
    char p[96];
    bbs_v_str(v, s, path, "font_family", 0, 128, NULL);
    bbs_v_num(v, s, path, "font_size_px", 4, 512, NULL);
    bbs_v_int(v, s, path, "weight", 100, 900, NULL);
    color(v, s, path, "fill");
    const cJSON *x;
    if ((x = cJSON_GetObjectItemCaseSensitive(s, "outline")) && !cJSON_IsNull(x)) {
        static const char *const K[] = {"color", "width_px", 0};
        snprintf(p, sizeof p, "%s.outline", path);
        if (!bbs_v_keys(v, x, p, K, NULL)) { color(v, x, p, "color"); bbs_v_num(v, x, p, "width_px", 0, 64, NULL); }
    }
    if ((x = cJSON_GetObjectItemCaseSensitive(s, "shadow")) && !cJSON_IsNull(x)) {
        static const char *const K[] = {"color", "dx", "dy", "blur", 0};
        snprintf(p, sizeof p, "%s.shadow", path);
        /* PH06-IJ-ADOPT01 (#68 O2, code aligned with the documented status): subtitle.v1 Shadow has no maximum for dx/dy/blur,
         * so every finite value is schema-valid; a value the engine cannot render is BBF_E_UNSUPPORTED (engine limits, checked
         * at scene creation), never BBF_E_ARG. The I02 model range 1e300 returned ARG beyond it (QA #57 O2, control D1_blur_inf_like_1e308). */
        if (!bbs_v_keys(v, x, p, K, NULL)) { color(v, x, p, "color"); bbs_v_num(v, x, p, "dx", -DBL_MAX, DBL_MAX, NULL);
            bbs_v_num(v, x, p, "dy", -DBL_MAX, DBL_MAX, NULL); bbs_v_num(v, x, p, "blur", 0, DBL_MAX, NULL); }
    }
    if ((x = cJSON_GetObjectItemCaseSensitive(s, "background")) && !cJSON_IsNull(x)) color(v, s, path, "background");
    if ((x = cJSON_GetObjectItemCaseSensitive(s, "highlight")) && !cJSON_IsNull(x)) color(v, s, path, "highlight");
    const char *a = bbs_v_str(v, s, path, "anchor", 1, 16, NULL);
    if (a && strcmp(a, "bottom_center") && strcmp(a, "center") && strcmp(a, "top_center") && strcmp(a, "custom"))
        bbs_v_fail(v, path, "anchor must be bottom_center|center|top_center|custom");
    if ((x = cJSON_GetObjectItemCaseSensitive(s, "position")) && !cJSON_IsNull(x)) {
        static const char *const K[] = {"x", "y", 0};
        snprintf(p, sizeof p, "%s.position", path);
        if (!bbs_v_keys(v, x, p, K, NULL)) { bbs_v_num(v, x, p, "x", 0, 1, NULL); bbs_v_num(v, x, p, "y", 0, 1, NULL); }
    }
    const cJSON *sa = bbs_v_get(v, s, path, "safe_area", BJ_OBJ);
    if (sa) {
        static const char *const K[] = {"top", "bottom", "left", "right", 0};
        snprintf(p, sizeof p, "%s.safe_area", path);
        if (!bbs_v_keys(v, sa, p, K, NULL)) for (int i = 0; K[i]; i++) bbs_v_num(v, sa, p, K[i], 0, 0.5, NULL);
    }
    return v->bad ? -1 : 0;
}

int bbs_validate_style_ref(bbs_v *v, const cJSON *s, const char *path) {
    static const char *const R[] = {"template_id", "template_version", "template_sha256", "params", 0};
    if (bbs_v_keys(v, s, path, R, NULL)) return -1;
    bbs_v_str(v, s, path, "template_id", 1, 96, bbs_pat_template_id);
    bbs_v_str(v, s, path, "template_version", 5, 128, bbs_pat_semver);
    bbs_v_str(v, s, path, "template_sha256", 64, 64, bbs_pat_sha256);
    const cJSON *p = bbs_v_get(v, s, path, "params", BJ_OBJ);
    if (p && cJSON_GetArraySize(p) > 64) bbs_v_fail(v, path, "params has more than 64 properties");
    if (p) { const cJSON *x, *y; cJSON_ArrayForEach(x, p) for (y = x->next; y; y = y->next) if (!strcmp(x->string, y->string)) bbs_v_fail(v, path, "params: duplicate key"); }
    return v->bad ? -1 : 0;
}

int bbs_validate_media(bbs_v *v, const cJSON *m, const char *path) {
    static const char *const R[] = {"asset_id", "asset_sha256", "width", "height", "frame_rate", 0};
    if (bbs_v_keys(v, m, path, R, NULL)) return -1;
    bbs_v_str(v, m, path, "asset_id", 36, 36, bbs_pat_uuid);
    bbs_v_str(v, m, path, "asset_sha256", 64, 64, bbs_pat_sha256);
    bbs_v_int(v, m, path, "width", 1, BBS_MAX_US, NULL);
    bbs_v_int(v, m, path, "height", 1, BBS_MAX_US, NULL);
    const cJSON *fr = bbs_v_get(v, m, path, "frame_rate", BJ_NULL | BJ_OBJ);
    if (fr && cJSON_IsObject(fr)) {
        static const char *const K[] = {"num", "den", 0};
        char p[96]; snprintf(p, sizeof p, "%s.frame_rate", path);
        if (!bbs_v_keys(v, fr, p, K, NULL)) { bbs_v_int(v, fr, p, "num", -2147483647LL, 2147483647LL, NULL); bbs_v_int(v, fr, p, "den", 1, 2147483647LL, NULL); }
    }
    return v->bad ? -1 : 0;
}

int bbs_validate_rules(bbs_v *v, const cJSON *r, const char *path) {
    static const char *const R[] = {"max_chars_per_line", "max_lines", "min_cue_us", "max_cps", 0};
    if (bbs_v_keys(v, r, path, R, NULL)) return -1;
    bbs_v_int(v, r, path, "max_chars_per_line", 8, 80, NULL);
    bbs_v_int(v, r, path, "max_lines", 1, 3, NULL);
    bbs_v_int(v, r, path, "min_cue_us", 0, BBS_MAX_US, NULL);
    bbs_v_num(v, r, path, "max_cps", 1, 60, NULL);
    return v->bad ? -1 : 0;
}

int bbs_validate_output_ref(bbs_v *v, const cJSON *o, const char *path) {
    static const char *const R[] = {"kind", "display_name", "handle", 0};
    if (bbs_v_keys(v, o, path, R, NULL)) return -1;
    const char *k = bbs_v_str(v, o, path, "kind", 1, 16, NULL);
    if (k && strcmp(k, "local_file")) bbs_v_fail(v, path, "kind must be local_file");
    bbs_v_str(v, o, path, "display_name", 1, 255, bbs_pat_safe_name);
    bbs_v_str(v, o, path, "handle", 36, 36, bbs_pat_uuid);
    return v->bad ? -1 : 0;
}

int bbs_validate_document(const cJSON *d, char *err, size_t cap) {
    bbs_v V = {err, cap, 0}, *v = &V;
    static const char *const K[] = {"schema", "document_id", "content_id", "transcript", "media", "language", "style_ref", "style", "rules", "cues", 0};
    if (bbs_v_keys(v, d, "document", K, NULL)) return BBF_E_ARG;
    const char *sc = bbs_v_str(v, d, "document", "schema", 1, 64, NULL);
    if (sc && strcmp(sc, "blueberry.subtitle.v1")) bbs_v_fail(v, "document", "schema must be blueberry.subtitle.v1");
    bbs_v_str(v, d, "document", "document_id", 36, 36, bbs_pat_uuid);
    bbs_v_str(v, d, "document", "content_id", 36, 36, bbs_pat_uuid);
    const cJSON *tr = bbs_v_get(v, d, "document", "transcript", BJ_OBJ);
    if (tr) { static const char *const TK[] = {"transcript_id", "sha256", 0};
        if (!bbs_v_keys(v, tr, "document.transcript", TK, NULL)) { bbs_v_str(v, tr, "document.transcript", "transcript_id", 36, 36, bbs_pat_uuid);
            bbs_v_str(v, tr, "document.transcript", "sha256", 64, 64, bbs_pat_sha256); } }
    const cJSON *x;
    if ((x = bbs_v_get(v, d, "document", "media", BJ_OBJ))) bbs_validate_media(v, x, "document.media");
    bbs_v_str(v, d, "document", "language", 2, 12, bbs_pat_lang);
    if ((x = bbs_v_get(v, d, "document", "style_ref", BJ_OBJ))) bbs_validate_style_ref(v, x, "document.style_ref");
    if ((x = bbs_v_get(v, d, "document", "style", BJ_OBJ))) bbs_validate_style(v, x, "document.style");
    if ((x = bbs_v_get(v, d, "document", "rules", BJ_OBJ))) bbs_validate_rules(v, x, "document.rules");
    const cJSON *cues = bbs_v_get(v, d, "document", "cues", BJ_ARR);
    if (V.bad) return BBF_E_ARG;
    if (cJSON_GetArraySize(cues) > 20000) { bbs_v_fail(v, "document.cues", "more than 20000 cues"); return BBF_E_ARG; }
    static const char *const CR[] = {"id", "start_us", "end_us", "lines", "direction", "words", 0};
    static const char *const CO[] = {"style_override", 0};
    static const char *const WR[] = {"word_id", "text", "start_us", "end_us", "emphasis", "highlight", "origin", 0};
    int i = 0; int64_t prev_end = -1; char path[96];
    cJSON_ArrayForEach(x, cues) {
        snprintf(path, sizeof path, "document.cues[%d]", i++);
        if (bbs_v_keys(v, x, path, CR, CO)) break;
        bbs_v_str(v, x, path, "id", 7, 10, bbs_pat_cue_id);
        int64_t s = 0, e = 0;
        bbs_v_int(v, x, path, "start_us", 0, BBS_MAX_US, &s); bbs_v_int(v, x, path, "end_us", 0, BBS_MAX_US, &e);
        bbs_v_int(v, x, path, "lines", 1, 3, NULL);
        const char *dir = bbs_v_str(v, x, path, "direction", 3, 4, NULL);
        if (dir && strcmp(dir, "rtl") && strcmp(dir, "ltr") && strcmp(dir, "auto")) bbs_v_fail(v, path, "direction must be rtl|ltr|auto");
        const cJSON *so = cJSON_GetObjectItemCaseSensitive(x, "style_override");
        if (so && !cJSON_IsNull(so) && (!cJSON_IsObject(so) || cJSON_GetArraySize(so) > 16)) bbs_v_fail(v, path, "style_override must be null or an object of at most 16 properties");
        const cJSON *ws = bbs_v_get(v, x, path, "words", BJ_ARR);
        if (V.bad) break;
        if (cJSON_GetArraySize(ws) > 64) { bbs_v_fail(v, path, "more than 64 words"); break; }
        /* PH06-I02 (F4): Cue.words minItems 1 (subtitle.v1.json); this validator is shared by every operation */
        if (cJSON_GetArraySize(ws) < 1) { bbs_v_fail(v, path, "words must contain at least 1 word"); break; }
        if (e <= s) { bbs_v_fail(v, path, "cue has no duration"); break; }
        if (s < prev_end) { bbs_v_fail(v, path, "cue overlaps the previous cue"); break; }
        prev_end = e;
        const cJSON *w; int j = 0; char wp[128];
        cJSON_ArrayForEach(w, ws) {
            snprintf(wp, sizeof wp, "%s.words[%d]", path, j++);
            if (bbs_v_keys(v, w, wp, WR, NULL)) break;
            bbs_v_str(v, w, wp, "word_id", 7, 10, bbs_pat_word_id);
            bbs_v_str(v, w, wp, "text", 1, 200, NULL);
            int64_t ws0 = 0, we0 = 0;
            bbs_v_int(v, w, wp, "start_us", 0, BBS_MAX_US, &ws0); bbs_v_int(v, w, wp, "end_us", 0, BBS_MAX_US, &we0);
            bbs_v_num(v, w, wp, "emphasis", 0, 1, NULL);
            bbs_v_get(v, w, wp, "highlight", BJ_BOOL);
            const char *o = bbs_v_str(v, w, wp, "origin", 1, 8, NULL);
            if (o && strcmp(o, "asr") && strcmp(o, "insert") && strcmp(o, "split") && strcmp(o, "join") && strcmp(o, "replace"))
                bbs_v_fail(v, wp, "origin must be asr|insert|split|join|replace");
            if (V.bad) break;
            if (!(s <= ws0 && ws0 <= we0 && we0 <= e)) { bbs_v_fail(v, wp, "word outside its cue"); break; }
        }
        if (V.bad) break;
    }
    return V.bad ? BBF_E_ARG : BBF_OK;
}
