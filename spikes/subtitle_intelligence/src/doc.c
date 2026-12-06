#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
/* Canonical caption document blueberry.caption/1: model, deterministic JSON, validation, edits, ASR import.
 * Model output (analysis), user edits (text/timing/overrides) and presentation are kept in separate JSON sections. */
#include "bbsi.h"
#include "bb_platform.h"
#include "bb_sha256.h"
#include "cJSON.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static char *xstrdup(const char *s) { size_t n = strlen(s ? s : ""); char *r = (char *)malloc(n + 1); memcpy(r, s ? s : "", n + 1); return r; }

bbsi_doc *bbsi_doc_new(void) {
    bbsi_doc *d = (bbsi_doc *)calloc(1, sizeof *d);
    snprintf(d->language, sizeof d->language, "fa"); snprintf(d->direction, sizeof d->direction, "rtl");
    d->fps_num = 30; d->fps_den = 1; d->pos_x = d->pos_y = -1; d->next_word_seq = 1;
    d->out_fps_num = 30; d->out_fps_den = 1;
    snprintf(d->anchor, sizeof d->anchor, "template");
    return d;
}
void bbsi_doc_free(bbsi_doc *d) {
    if (!d) return;
    for (int i = 0; i < d->nw; i++) { free(d->w[i].text); free(d->w[i].orig); }
    for (int i = 0; i < d->nrev; i++) free(d->revs[i].detail);
    free(d->w); free(d->seg); free(d->revs); free(d->tpl_params_json); free(d->mask_uri); free(d);
}
static bbsi_word *add_word(bbsi_doc *d, int at) {
    if (d->nw == d->capw) { d->capw = d->capw ? d->capw * 2 : 64; d->w = (bbsi_word *)realloc(d->w, sizeof(bbsi_word) * (size_t)d->capw); }
    if (at < 0 || at > d->nw) at = d->nw;
    memmove(d->w + at + 1, d->w + at, sizeof(bbsi_word) * (size_t)(d->nw - at));
    d->nw++;
    bbsi_word *w = &d->w[at]; memset(w, 0, sizeof *w);
    snprintf(w->id, sizeof w->id, "w%06d", d->next_word_seq++);
    w->asr_conf = -1; w->semantic = -1; w->ov_highlight = -1; w->ov_emphasis = -1; w->line = w->phrase = w->sentence = -1;
    return w;
}
int bbsi_doc_find(const bbsi_doc *d, const char *id) { for (int i = 0; i < d->nw; i++) if (!strcmp(d->w[i].id, id)) return i; return -1; }

static void now_iso(char *o, size_t cap) {
    /* deterministic builds/tests can pin the clock */
    const char *fix = getenv("BBSI_FIXED_TIME");
    if (fix && fix[0]) { snprintf(o, cap, "%s", fix); return; }
    time_t t = time(NULL); struct tm g;
#ifdef _WIN32
    gmtime_s(&g, &t);
#else
    gmtime_r(&t, &g);
#endif
    strftime(o, cap, "%Y-%m-%dT%H:%M:%SZ", &g);
}
void bbsi_doc_add_rev(bbsi_doc *d, const char *op, const char *author, const char *detail) {
    if (d->nrev == d->caprev) { d->caprev = d->caprev ? d->caprev * 2 : 16; d->revs = (bbsi_rev *)realloc(d->revs, sizeof(bbsi_rev) * (size_t)d->caprev); }
    bbsi_rev *r = &d->revs[d->nrev++]; memset(r, 0, sizeof *r);
    r->rev = ++d->revision; snprintf(r->op, sizeof r->op, "%s", op); snprintf(r->author, sizeof r->author, "%s", author ? author : "user");
    r->detail = xstrdup(detail ? detail : "{}");
}

/* --------------------------------------------------------------- ASR import (PR #7 blueberry.asr.result/1) */
static int64_t us_of(double s) { return (int64_t)llround(s * 1e6); }
bbsi_doc *bbsi_doc_import_asr_json(const char *js, const char *media_uri, bbsi_err *e) {
    cJSON *o = cJSON_Parse(js);
    if (!o) { bbsi_seterr(e, BBSI_ESCHEMA, "ASR JSON does not parse"); return NULL; }
    const cJSON *sch = cJSON_GetObjectItem(o, "schema");
    if (!cJSON_IsString(sch) || strcmp(sch->valuestring, "blueberry.asr.result/1")) {
        bbsi_seterr(e, BBSI_ESCHEMA, "unsupported ASR schema (want blueberry.asr.result/1)"); cJSON_Delete(o); return NULL; }
    const cJSON *segs = cJSON_GetObjectItem(o, "segments");
    if (!cJSON_IsArray(segs)) { bbsi_seterr(e, BBSI_ESCHEMA, "segments missing"); cJSON_Delete(o); return NULL; }
    bbsi_doc *d = bbsi_doc_new();
    bb_sha256_ctx c; uint8_t h[32]; bb_sha256_init(&c); bb_sha256_update(&c, js, strlen(js)); bb_sha256_final(&c, h);
    for (int i = 0; i < 32; i++) sprintf(d->src_sha256 + i * 2, "%02x", h[i]);
    snprintf(d->document_id, sizeof d->document_id, "doc-%.16s", d->src_sha256);
    snprintf(d->content_id, sizeof d->content_id, "content-%.16s", d->src_sha256);
    snprintf(d->media_uri, sizeof d->media_uri, "%s", media_uri ? media_uri : "");
#define S(k, dst) do { const cJSON *x = cJSON_GetObjectItem(o, k); if (cJSON_IsString(x)) snprintf(dst, sizeof dst, "%s", x->valuestring); } while (0)
    S("engine", d->src_engine); S("package_id", d->src_package); S("package_version", d->src_package_version); S("word_timestamps", d->src_word_ts);
#undef S
    const cJSON *au = cJSON_GetObjectItem(o, "audio_s");
    if (cJSON_IsNumber(au)) d->duration_us = us_of(au->valuedouble);
    int nseg = cJSON_GetArraySize(segs);
    d->seg = (bbsi_segment *)calloc((size_t)(nseg ? nseg : 1), sizeof(bbsi_segment));
    const cJSON *s;
    cJSON_ArrayForEach(s, segs) {
        bbsi_segment *g = &d->seg[d->nseg]; snprintf(g->id, sizeof g->id, "s%04d", d->nseg + 1);
        const cJSON *st = cJSON_GetObjectItem(s, "start"), *en = cJSON_GetObjectItem(s, "end");
        g->start_us = cJSON_IsNumber(st) ? us_of(st->valuedouble) : 0; g->end_us = cJSON_IsNumber(en) ? us_of(en->valuedouble) : g->start_us;
        const cJSON *ws = cJSON_GetObjectItem(s, "words");
        if (cJSON_IsArray(ws) && cJSON_GetArraySize(ws) > 0) {
            const cJSON *w;
            cJSON_ArrayForEach(w, ws) {
                const cJSON *t = cJSON_GetObjectItem(w, "w"), *a = cJSON_GetObjectItem(w, "s"), *b = cJSON_GetObjectItem(w, "e"), *cf = cJSON_GetObjectItem(w, "c");
                if (!cJSON_IsString(t) || !t->valuestring[0]) continue;
                bbsi_word *x = add_word(d, -1);
                x->text = xstrdup(t->valuestring); x->orig = xstrdup(t->valuestring);
                x->start_us = x->orig_start_us = cJSON_IsNumber(a) ? us_of(a->valuedouble) : g->start_us;
                x->end_us = x->orig_end_us = cJSON_IsNumber(b) ? us_of(b->valuedouble) : x->start_us;
                if (x->end_us < x->start_us) x->end_us = x->orig_end_us = x->start_us;
                if (cJSON_IsNumber(cf)) x->asr_conf = cf->valuedouble;
                snprintf(x->seg, sizeof x->seg, "%s", g->id); snprintf(x->origin, sizeof x->origin, "asr");
            }
        } else {
            /* no word timestamps: split segment text, distribute time by character count (deterministic, marked) */
            const cJSON *tx = cJSON_GetObjectItem(s, "text");
            if (cJSON_IsString(tx)) {
                char *buf = xstrdup(tx->valuestring); int tot = 0, nwd = 0;
                for (char *p = strtok(buf, " "); p; p = strtok(NULL, " ")) { tot += bbsi_utf8_len(p); nwd++; }
                free(buf); buf = xstrdup(tx->valuestring);
                int64_t t0 = g->start_us, span = g->end_us - g->start_us; int acc = 0;
                for (char *p = strtok(buf, " "); p; p = strtok(NULL, " ")) {
                    bbsi_word *x = add_word(d, -1); int l = bbsi_utf8_len(p);
                    x->text = xstrdup(p); x->orig = xstrdup(p);
                    x->start_us = x->orig_start_us = t0 + (tot ? span * acc / tot : 0); acc += l;
                    x->end_us = x->orig_end_us = t0 + (tot ? span * acc / tot : 0);
                    snprintf(x->seg, sizeof x->seg, "%s", g->id); snprintf(x->origin, sizeof x->origin, "asr");
                }
                free(buf);
                snprintf(d->src_word_ts, sizeof d->src_word_ts, "segment_interpolated");
            }
        }
        d->nseg++;
    }
    if (!d->duration_us && d->nw) d->duration_us = d->w[d->nw - 1].end_us;
    now_iso(d->created, sizeof d->created);
    char det[512]; snprintf(det, sizeof det, "{\"source_sha256\":\"%s\",\"words\":%d,\"segments\":%d}", d->src_sha256, d->nw, d->nseg);
    bbsi_doc_add_rev(d, "import_asr", "system", det);
    cJSON_Delete(o);
    return d;
}

bbsi_doc *bbsi_doc_import_text(const char *text, int64_t start_us, int64_t ms_per_word, bbsi_err *e) {
    (void)e;
    bbsi_doc *d = bbsi_doc_new();
    d->seg = (bbsi_segment *)calloc(1, sizeof(bbsi_segment)); d->nseg = 1; snprintf(d->seg[0].id, 16, "s0001");
    char *buf = xstrdup(text); int64_t t = start_us;
    for (char *p = strtok(buf, " \n\t"); p; p = strtok(NULL, " \n\t")) {
        bbsi_word *x = add_word(d, -1);
        x->text = xstrdup(p); x->orig = xstrdup(p);
        int64_t dur = ms_per_word * 1000 * (bbsi_utf8_len(p) > 6 ? 3 : 2) / 2;
        x->start_us = x->orig_start_us = t; x->end_us = x->orig_end_us = t + dur; t += dur + 60000;
        snprintf(x->seg, 16, "s0001"); snprintf(x->origin, sizeof x->origin, "asr");
    }
    free(buf);
    d->seg[0].start_us = start_us; d->seg[0].end_us = t; d->duration_us = t + 500000;
    snprintf(d->src_engine, sizeof d->src_engine, "synthetic"); snprintf(d->src_word_ts, sizeof d->src_word_ts, "synthetic");
    snprintf(d->document_id, sizeof d->document_id, "doc-synthetic"); snprintf(d->content_id, sizeof d->content_id, "content-synthetic");
    now_iso(d->created, sizeof d->created);
    bbsi_doc_add_rev(d, "import_text", "system", "{}");
    return d;
}

/* --------------------------------------------------------------- serialisation (deterministic key order, integer times) */
static void add_num_rounded(cJSON *o, const char *k, double v, int decimals) {
    double p = pow(10, decimals); cJSON_AddNumberToObject(o, k, round(v * p) / p);
}
char *bbsi_doc_serialize(const bbsi_doc *d) {
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "schema", BBSI_DOC_SCHEMA);
    cJSON_AddStringToObject(o, "document_id", d->document_id);
    cJSON_AddStringToObject(o, "content_id", d->content_id);
    cJSON_AddNumberToObject(o, "revision", d->revision);
    cJSON_AddStringToObject(o, "created", d->created);
    cJSON *m = cJSON_AddObjectToObject(o, "media");
    cJSON_AddStringToObject(m, "uri", d->media_uri); cJSON_AddStringToObject(m, "sha256", d->media_sha256);
    cJSON_AddNumberToObject(m, "duration_us", (double)d->duration_us);
    cJSON *tb = cJSON_AddObjectToObject(m, "timebase"); cJSON_AddNumberToObject(tb, "num", 1); cJSON_AddNumberToObject(tb, "den", 1000000);
    cJSON *fr = cJSON_AddObjectToObject(m, "frame_rate"); cJSON_AddNumberToObject(fr, "num", d->fps_num); cJSON_AddNumberToObject(fr, "den", d->fps_den);
    cJSON_AddNumberToObject(m, "width", d->width); cJSON_AddNumberToObject(m, "height", d->height); cJSON_AddBoolToObject(m, "vfr", d->vfr);
    cJSON_AddStringToObject(o, "language", d->language); cJSON_AddStringToObject(o, "direction", d->direction);
    cJSON *src = cJSON_AddObjectToObject(o, "source");
    cJSON_AddStringToObject(src, "engine", d->src_engine); cJSON_AddStringToObject(src, "package_id", d->src_package);
    cJSON_AddStringToObject(src, "package_version", d->src_package_version); cJSON_AddStringToObject(src, "word_timestamps", d->src_word_ts);
    cJSON_AddStringToObject(src, "sha256", d->src_sha256);
    cJSON *segs = cJSON_AddArrayToObject(o, "segments");
    for (int i = 0; i < d->nseg; i++) {
        cJSON *s = cJSON_CreateObject(); cJSON_AddStringToObject(s, "id", d->seg[i].id);
        cJSON_AddNumberToObject(s, "start_us", (double)d->seg[i].start_us); cJSON_AddNumberToObject(s, "end_us", (double)d->seg[i].end_us);
        cJSON_AddItemToArray(segs, s);
    }
    /* transcript = original ASR words + user edits (text/timing/deletion) */
    cJSON *ws = cJSON_AddArrayToObject(o, "words");
    for (int i = 0; i < d->nw; i++) {
        const bbsi_word *w = &d->w[i]; cJSON *x = cJSON_CreateObject();
        cJSON_AddStringToObject(x, "id", w->id); cJSON_AddStringToObject(x, "text", w->text); cJSON_AddStringToObject(x, "orig", w->orig);
        cJSON_AddNumberToObject(x, "start_us", (double)w->start_us); cJSON_AddNumberToObject(x, "end_us", (double)w->end_us);
        cJSON_AddNumberToObject(x, "orig_start_us", (double)w->orig_start_us); cJSON_AddNumberToObject(x, "orig_end_us", (double)w->orig_end_us);
        cJSON_AddStringToObject(x, "seg", w->seg); cJSON_AddStringToObject(x, "origin", w->origin);
        if (w->asr_conf >= 0) add_num_rounded(x, "asr_conf", w->asr_conf, 4); else cJSON_AddNullToObject(x, "asr_conf");
        cJSON_AddBoolToObject(x, "deleted", w->deleted);
        if (w->joined_into[0]) cJSON_AddStringToObject(x, "joined_into", w->joined_into);
        cJSON_AddItemToArray(ws, x);
    }
    cJSON_AddNumberToObject(o, "next_word_seq", d->next_word_seq);
    /* analysis = model output only */
    cJSON *an = cJSON_AddObjectToObject(o, "analysis");
    cJSON_AddStringToObject(an, "provider", d->sem_provider); cJSON_AddStringToObject(an, "provider_version", d->sem_provider_version);
    cJSON_AddStringToObject(an, "note", "semantic = semantic importance (not ASR confidence); acoustic confidence lives in words[].asr_conf");
    cJSON *aw = cJSON_AddObjectToObject(an, "words");
    for (int i = 0; i < d->nw; i++) {
        const bbsi_word *w = &d->w[i]; if (w->semantic < 0 && !w->tags) continue;
        cJSON *x = cJSON_CreateObject();
        if (w->semantic >= 0) add_num_rounded(x, "semantic", w->semantic, 4); else cJSON_AddNullToObject(x, "semantic");
        cJSON *tg = cJSON_AddArrayToObject(x, "tags");
        for (int b = 0; b < 18; b++) if (w->tags & (1u << b)) cJSON_AddItemToArray(tg, cJSON_CreateString(bbsi_fa_tag_name(1u << b)));
        cJSON_AddNumberToObject(x, "sentence", w->sentence); cJSON_AddNumberToObject(x, "phrase", w->phrase);
        cJSON_AddItemToObject(aw, w->id, x);
    }
    /* overrides = user decisions on top of analysis */
    cJSON *ov = cJSON_AddObjectToObject(o, "overrides"); cJSON *ow = cJSON_AddObjectToObject(ov, "words");
    for (int i = 0; i < d->nw; i++) {
        const bbsi_word *w = &d->w[i]; if (w->ov_highlight < 0 && w->ov_emphasis < 0) continue;
        cJSON *x = cJSON_CreateObject();
        if (w->ov_highlight >= 0) cJSON_AddBoolToObject(x, "highlight", w->ov_highlight);
        if (w->ov_emphasis >= 0) add_num_rounded(x, "emphasis", w->ov_emphasis, 4);
        cJSON_AddItemToObject(ow, w->id, x);
    }
    /* presentation = template reference (exact version + hash), parameters, position, render configuration */
    cJSON *pr = cJSON_AddObjectToObject(o, "presentation");
    cJSON *tp = cJSON_AddObjectToObject(pr, "template");
    cJSON_AddStringToObject(tp, "id", d->tpl_id); cJSON_AddStringToObject(tp, "version", d->tpl_version); cJSON_AddStringToObject(tp, "sha256", d->tpl_sha256);
    cJSON *pj = d->tpl_params_json ? cJSON_Parse(d->tpl_params_json) : NULL;
    cJSON_AddItemToObject(pr, "params", pj ? pj : cJSON_CreateObject());
    cJSON *pos = cJSON_AddObjectToObject(pr, "position");
    cJSON_AddStringToObject(pos, "anchor", d->anchor);
    if (d->pos_x >= 0) add_num_rounded(pos, "x", d->pos_x, 4); else cJSON_AddNullToObject(pos, "x");
    if (d->pos_y >= 0) add_num_rounded(pos, "y", d->pos_y, 4); else cJSON_AddNullToObject(pos, "y");
    if (d->mask_uri) cJSON_AddStringToObject(pr, "subject_mask", d->mask_uri); else cJSON_AddNullToObject(pr, "subject_mask");
    cJSON *rc = cJSON_AddObjectToObject(o, "render");
    cJSON_AddNumberToObject(rc, "width", d->out_w); cJSON_AddNumberToObject(rc, "height", d->out_h);
    cJSON *rf = cJSON_AddObjectToObject(rc, "frame_rate"); cJSON_AddNumberToObject(rf, "num", d->out_fps_num); cJSON_AddNumberToObject(rf, "den", d->out_fps_den);
    cJSON_AddStringToObject(rc, "renderer", "bbsi-compositor/" BBSI_RENDERER_VERSION);
    cJSON *rv = cJSON_AddArrayToObject(o, "revisions");
    for (int i = 0; i < d->nrev; i++) {
        cJSON *x = cJSON_CreateObject(); cJSON_AddNumberToObject(x, "rev", d->revs[i].rev);
        cJSON_AddStringToObject(x, "op", d->revs[i].op); cJSON_AddStringToObject(x, "author", d->revs[i].author);
        cJSON *dt = cJSON_Parse(d->revs[i].detail); cJSON_AddItemToObject(x, "detail", dt ? dt : cJSON_CreateObject());
        cJSON_AddItemToArray(rv, x);
    }
    char *s = cJSON_Print(o); cJSON_Delete(o);
    return s;
}

int bbsi_doc_save(const bbsi_doc *d, const char *path, bbsi_err *e) {
    bbsi_err ve;
    if (bbsi_doc_validate(d, &ve)) { if (e) *e = ve; return ve.code; }
    char *s = bbsi_doc_serialize(d);
    int rc = bb_write_file_atomic(path, s, strlen(s));
    free(s);
    if (rc) { bbsi_seterr(e, BBSI_EIO, "cannot write %s", path); return BBSI_EIO; }
    return 0;
}

static int64_t gi64(const cJSON *o, const char *k, int64_t def) { const cJSON *x = cJSON_GetObjectItem(o, k); return cJSON_IsNumber(x) ? (int64_t)llround(x->valuedouble) : def; }
static double gdbl(const cJSON *o, const char *k, double def) { const cJSON *x = cJSON_GetObjectItem(o, k); return cJSON_IsNumber(x) ? x->valuedouble : def; }
static void gstr(const cJSON *o, const char *k, char *dst, size_t cap) { const cJSON *x = cJSON_GetObjectItem(o, k); snprintf(dst, cap, "%s", cJSON_IsString(x) ? x->valuestring : ""); }
static uint32_t tag_bit(const char *n) { for (int b = 0; b < 18; b++) if (!strcmp(bbsi_fa_tag_name(1u << b), n)) return 1u << b; return 0; }

bbsi_doc *bbsi_doc_parse(const char *js, bbsi_err *e) {
    cJSON *o = cJSON_Parse(js);
    if (!o) { bbsi_seterr(e, BBSI_ESCHEMA, "document JSON does not parse"); return NULL; }
    char sch[64]; gstr(o, "schema", sch, sizeof sch);
    if (strcmp(sch, BBSI_DOC_SCHEMA)) { bbsi_seterr(e, BBSI_ESCHEMA, "unsupported document schema '%s'", sch); cJSON_Delete(o); return NULL; }
    bbsi_doc *d = bbsi_doc_new();
    gstr(o, "document_id", d->document_id, sizeof d->document_id); gstr(o, "content_id", d->content_id, sizeof d->content_id);
    gstr(o, "created", d->created, sizeof d->created);
    const cJSON *m = cJSON_GetObjectItem(o, "media");
    if (m) { gstr(m, "uri", d->media_uri, sizeof d->media_uri); gstr(m, "sha256", d->media_sha256, sizeof d->media_sha256);
        d->duration_us = gi64(m, "duration_us", 0); d->width = (int)gi64(m, "width", 0); d->height = (int)gi64(m, "height", 0);
        const cJSON *fr = cJSON_GetObjectItem(m, "frame_rate"); if (fr) { d->fps_num = (int)gi64(fr, "num", 30); d->fps_den = (int)gi64(fr, "den", 1); }
        d->vfr = cJSON_IsTrue(cJSON_GetObjectItem(m, "vfr")); }
    gstr(o, "language", d->language, sizeof d->language); gstr(o, "direction", d->direction, sizeof d->direction);
    const cJSON *src = cJSON_GetObjectItem(o, "source");
    if (src) { gstr(src, "engine", d->src_engine, sizeof d->src_engine); gstr(src, "package_id", d->src_package, sizeof d->src_package);
        gstr(src, "package_version", d->src_package_version, sizeof d->src_package_version); gstr(src, "word_timestamps", d->src_word_ts, sizeof d->src_word_ts);
        gstr(src, "sha256", d->src_sha256, sizeof d->src_sha256); }
    const cJSON *segs = cJSON_GetObjectItem(o, "segments"), *s;
    d->seg = (bbsi_segment *)calloc((size_t)(cJSON_GetArraySize(segs) + 1), sizeof(bbsi_segment));
    cJSON_ArrayForEach(s, segs) { bbsi_segment *g = &d->seg[d->nseg++]; gstr(s, "id", g->id, sizeof g->id); g->start_us = gi64(s, "start_us", 0); g->end_us = gi64(s, "end_us", 0); }
    const cJSON *ws = cJSON_GetObjectItem(o, "words"), *x;
    int maxseq = 0;
    cJSON_ArrayForEach(x, ws) {
        bbsi_word *w = add_word(d, -1);
        gstr(x, "id", w->id, sizeof w->id);
        int sq = atoi(w->id + 1); if (sq > maxseq) maxseq = sq;
        const cJSON *t = cJSON_GetObjectItem(x, "text"), *or = cJSON_GetObjectItem(x, "orig");
        w->text = xstrdup(cJSON_IsString(t) ? t->valuestring : ""); w->orig = xstrdup(cJSON_IsString(or) ? or->valuestring : "");
        w->start_us = gi64(x, "start_us", 0); w->end_us = gi64(x, "end_us", 0);
        w->orig_start_us = gi64(x, "orig_start_us", w->start_us); w->orig_end_us = gi64(x, "orig_end_us", w->end_us);
        gstr(x, "seg", w->seg, sizeof w->seg); gstr(x, "origin", w->origin, sizeof w->origin); gstr(x, "joined_into", w->joined_into, sizeof w->joined_into);
        w->asr_conf = gdbl(x, "asr_conf", -1); w->deleted = cJSON_IsTrue(cJSON_GetObjectItem(x, "deleted"));
    }
    d->next_word_seq = (int)gi64(o, "next_word_seq", maxseq + 1);
    if (d->next_word_seq <= maxseq) d->next_word_seq = maxseq + 1;
    const cJSON *an = cJSON_GetObjectItem(o, "analysis");
    if (an) {
        gstr(an, "provider", d->sem_provider, sizeof d->sem_provider); gstr(an, "provider_version", d->sem_provider_version, sizeof d->sem_provider_version);
        const cJSON *aw = cJSON_GetObjectItem(an, "words");
        cJSON_ArrayForEach(x, aw) {
            int i = bbsi_doc_find(d, x->string); if (i < 0) continue;
            d->w[i].semantic = gdbl(x, "semantic", -1); d->w[i].sentence = (int)gi64(x, "sentence", -1); d->w[i].phrase = (int)gi64(x, "phrase", -1);
            const cJSON *tg = cJSON_GetObjectItem(x, "tags"), *t;
            cJSON_ArrayForEach(t, tg) if (cJSON_IsString(t)) d->w[i].tags |= tag_bit(t->valuestring);
        }
    }
    const cJSON *ov = cJSON_GetObjectItem(o, "overrides");
    if (ov) { const cJSON *ow = cJSON_GetObjectItem(ov, "words");
        cJSON_ArrayForEach(x, ow) { int i = bbsi_doc_find(d, x->string); if (i < 0) continue;
            const cJSON *h = cJSON_GetObjectItem(x, "highlight"); if (cJSON_IsBool(h)) d->w[i].ov_highlight = cJSON_IsTrue(h);
            d->w[i].ov_emphasis = gdbl(x, "emphasis", -1); } }
    const cJSON *pr = cJSON_GetObjectItem(o, "presentation");
    if (pr) {
        const cJSON *tp = cJSON_GetObjectItem(pr, "template");
        if (tp) { gstr(tp, "id", d->tpl_id, sizeof d->tpl_id); gstr(tp, "version", d->tpl_version, sizeof d->tpl_version); gstr(tp, "sha256", d->tpl_sha256, sizeof d->tpl_sha256); }
        const cJSON *pp = cJSON_GetObjectItem(pr, "params"); if (pp) d->tpl_params_json = cJSON_PrintUnformatted(pp);
        const cJSON *pos = cJSON_GetObjectItem(pr, "position");
        if (pos) { gstr(pos, "anchor", d->anchor, sizeof d->anchor); d->pos_x = gdbl(pos, "x", -1); d->pos_y = gdbl(pos, "y", -1); }
        const cJSON *mk = cJSON_GetObjectItem(pr, "subject_mask"); if (cJSON_IsString(mk)) d->mask_uri = xstrdup(mk->valuestring);
    }
    const cJSON *rc = cJSON_GetObjectItem(o, "render");
    if (rc) { d->out_w = (int)gi64(rc, "width", 0); d->out_h = (int)gi64(rc, "height", 0);
        const cJSON *rf = cJSON_GetObjectItem(rc, "frame_rate"); if (rf) { d->out_fps_num = (int)gi64(rf, "num", 30); d->out_fps_den = (int)gi64(rf, "den", 1); } }
    const cJSON *rv = cJSON_GetObjectItem(o, "revisions");
    cJSON_ArrayForEach(x, rv) {
        char op[24], au[16]; gstr(x, "op", op, sizeof op); gstr(x, "author", au, sizeof au);
        char *dt = cJSON_PrintUnformatted(cJSON_GetObjectItem(x, "detail"));
        bbsi_doc_add_rev(d, op, au, dt); free(dt);
        d->revs[d->nrev - 1].rev = (int)gi64(x, "rev", d->nrev);
    }
    d->revision = (int)gi64(o, "revision", d->nrev);
    cJSON_Delete(o);
    bbsi_err ve;
    if (bbsi_doc_validate(d, &ve)) { if (e) *e = ve; bbsi_doc_free(d); return NULL; }
    return d;
}
bbsi_doc *bbsi_doc_load(const char *path, bbsi_err *e) {
    int64_t sz = bb_file_size(path);
    if (sz > BBSI_MAX_DOC_BYTES) { bbsi_seterr(e, BBSI_ELIMIT, "caption document larger than 64 MiB"); return NULL; }
    char *s = bb_read_file(path, NULL);
    if (!s) { bbsi_seterr(e, BBSI_EIO, "cannot read %s", path); return NULL; }
    bbsi_doc *d = bbsi_doc_parse(s, e); free(s); return d;
}

static int cmp_idp(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }
int bbsi_doc_validate(const bbsi_doc *d, bbsi_err *e) {
    if (strcmp(d->direction, "rtl") && strcmp(d->direction, "ltr")) { bbsi_seterr(e, BBSI_ESCHEMA, "direction must be rtl|ltr"); return BBSI_ESCHEMA; }
    if (!d->language[0]) { bbsi_seterr(e, BBSI_ESCHEMA, "language missing"); return BBSI_ESCHEMA; }
    if (d->nw > 200000) { bbsi_seterr(e, BBSI_ELIMIT, "too many words"); return BBSI_ELIMIT; }
    for (int i = 0; i < d->nw; i++) {
        const bbsi_word *w = &d->w[i];
        if (w->id[0] != 'w' || strlen(w->id) < 2) { bbsi_seterr(e, BBSI_ESCHEMA, "bad word id at %d", i); return BBSI_ESCHEMA; }
        if (!(w->asr_conf <= 1.0) && w->asr_conf == w->asr_conf) { bbsi_seterr(e, BBSI_ESCHEMA, "word %s asr_conf out of range", w->id); return BBSI_ESCHEMA; }
        if (w->asr_conf != w->asr_conf || w->semantic != w->semantic || w->semantic > 1.0 || w->ov_emphasis != w->ov_emphasis || w->ov_emphasis > 1.0) { bbsi_seterr(e, BBSI_ESCHEMA, "word %s has an invalid score", w->id); return BBSI_ESCHEMA; }
        if (w->end_us > BBSI_MAX_MEDIA_US || w->start_us > BBSI_MAX_MEDIA_US) { bbsi_seterr(e, BBSI_ELIMIT, "word %s beyond the 24 h media limit", w->id); return BBSI_ELIMIT; }
        if (w->end_us < w->start_us || w->start_us < 0) { bbsi_seterr(e, BBSI_ESCHEMA, "word %s has invalid timing", w->id); return BBSI_ESCHEMA; }
        if (!w->deleted && !w->text[0]) { bbsi_seterr(e, BBSI_ESCHEMA, "word %s empty", w->id); return BBSI_ESCHEMA; }
        if (strchr(w->text, ' ') && !w->deleted) { bbsi_seterr(e, BBSI_ESCHEMA, "word %s contains a space (use split)", w->id); return BBSI_ESCHEMA; }
        if (atoi(w->id + 1) >= d->next_word_seq) { bbsi_seterr(e, BBSI_ESCHEMA, "next_word_seq not above %s", w->id); return BBSI_ESCHEMA; }
    }
    /* duplicate ids: O(n log n) (the previous O(n^2) scan was a DoS vector for large documents) */
    if (d->nw > 1) {
        const char **ids = (const char **)malloc(sizeof(char *) * (size_t)d->nw); for (int i = 0; i < d->nw; i++) ids[i] = d->w[i].id;
        qsort(ids, (size_t)d->nw, sizeof(char *), cmp_idp); int dup = -1;
        for (int i = 1; i < d->nw && dup < 0; i++) if (!strcmp(ids[i - 1], ids[i])) dup = i;
        if (dup >= 0) { bbsi_seterr(e, BBSI_ESCHEMA, "duplicate word id %s", ids[dup]); free(ids); return BBSI_ESCHEMA; }
        free(ids);
    }
    if (d->width < 0 || d->height < 0 || d->width > 16384 || d->height > 16384 || d->out_w < 0 || d->out_h < 0 || d->out_w > 8192 || d->out_h > 8192) {
        bbsi_seterr(e, BBSI_ELIMIT, "invalid media/output dimensions"); return BBSI_ELIMIT; }
    if (d->fps_num < 0 || d->fps_den < 0 || d->out_fps_num < 0 || d->out_fps_den < 0 || d->fps_num > 1000 * (d->fps_den > 0 ? d->fps_den : 1) ||
        d->duration_us < 0 || d->duration_us > BBSI_MAX_MEDIA_US) { bbsi_seterr(e, BBSI_ELIMIT, "invalid frame rate or duration"); return BBSI_ELIMIT; }
    /* visible words must be in non-decreasing start order (edits keep this invariant) */
    int64_t last = -1;
    for (int i = 0; i < d->nw; i++) { if (d->w[i].deleted) continue; if (d->w[i].start_us < last) { bbsi_seterr(e, BBSI_ESCHEMA, "word %s starts before previous word", d->w[i].id); return BBSI_ESCHEMA; } last = d->w[i].start_us; }
    if (d->tpl_id[0] && !d->tpl_version[0]) { bbsi_seterr(e, BBSI_ESCHEMA, "template reference without exact version"); return BBSI_ESCHEMA; }
    return 0;
}

/* --------------------------------------------------------------- edits */
static void json_esc(const char *s, char *o, size_t cap) {
    cJSON *x = cJSON_CreateString(s); char *p = cJSON_PrintUnformatted(x); snprintf(o, cap, "%s", p); free(p); cJSON_Delete(x);
}
int bbsi_doc_replace(bbsi_doc *d, const char *id, const char *text, bbsi_err *e) {
    int i = bbsi_doc_find(d, id);
    if (i < 0) { bbsi_seterr(e, BBSI_EMISSING, "no word %s", id); return BBSI_EMISSING; }
    if (!text[0] || strchr(text, ' ')) { bbsi_seterr(e, BBSI_EINVAL, "replacement must be one non-empty word (use split)"); return BBSI_EINVAL; }
    char a[600], b[600], det[1400]; json_esc(d->w[i].text, a, sizeof a); json_esc(text, b, sizeof b);
    free(d->w[i].text); d->w[i].text = xstrdup(text);
    d->w[i].semantic = -1; /* stale analysis for this word */
    snprintf(det, sizeof det, "{\"word\":\"%s\",\"from\":%s,\"to\":%s,\"timing\":\"unchanged\"}", id, a, b);
    bbsi_doc_add_rev(d, "replace", "user", det);
    return 0;
}
/* insertion timing rule: if the gap between neighbours >= 120 ms the new word occupies the gap;
 * otherwise the previous visible word's interval is split at its midpoint (previous keeps the first half).
 * At the start of the document the word takes [max(0, next.start-300ms), next.start]. */
int bbsi_doc_insert_after(bbsi_doc *d, const char *after, const char *text, char *new_id, bbsi_err *e) {
    if (!text[0] || strchr(text, ' ')) { bbsi_seterr(e, BBSI_EINVAL, "insert one non-empty word"); return BBSI_EINVAL; }
    int i = after && after[0] ? bbsi_doc_find(d, after) : -1;
    if (after && after[0] && i < 0) { bbsi_seterr(e, BBSI_EMISSING, "no word %s", after); return BBSI_EMISSING; }
    int prev = i; while (prev >= 0 && d->w[prev].deleted) prev--;
    int next = i + 1; while (next < d->nw && d->w[next].deleted) next++;
    int64_t s, en; const char *rule;
    if (prev < 0) {
        int64_t ns = next < d->nw ? d->w[next].start_us : 0;
        s = ns > 300000 ? ns - 300000 : 0; en = ns; rule = "start_gap";
        if (en <= s) { en = s + 1; }
    } else {
        int64_t ps = d->w[prev].start_us, pe = d->w[prev].end_us, ns = next < d->nw ? d->w[next].start_us : pe + 300000;
        if (ns - pe >= 120000) { s = pe; en = ns; rule = "gap"; }
        else { int64_t mid = ps + (pe - ps) / 2; d->w[prev].end_us = mid; s = mid; en = pe; rule = "split_previous"; }
    }
    bbsi_word *w = add_word(d, i + 1);
    w->text = xstrdup(text); w->orig = xstrdup("");
    w->start_us = w->orig_start_us = s; w->end_us = w->orig_end_us = en;
    snprintf(w->origin, sizeof w->origin, "insert");
    if (i >= 0) snprintf(w->seg, sizeof w->seg, "%s", d->w[i].seg); else if (d->nw > 1) snprintf(w->seg, sizeof w->seg, "%s", d->w[1].seg);
    if (new_id) snprintf(new_id, 16, "%s", w->id);
    char b[600], det[1200]; json_esc(text, b, sizeof b);
    snprintf(det, sizeof det, "{\"word\":\"%s\",\"after\":\"%s\",\"text\":%s,\"timing_rule\":\"%s\",\"start_us\":%lld,\"end_us\":%lld}",
             w->id, after ? after : "", b, rule, (long long)s, (long long)en);
    bbsi_doc_add_rev(d, "insert", "user", det);
    return 0;
}
int bbsi_doc_delete(bbsi_doc *d, const char *id, bbsi_err *e) {
    int i = bbsi_doc_find(d, id);
    if (i < 0) { bbsi_seterr(e, BBSI_EMISSING, "no word %s", id); return BBSI_EMISSING; }
    d->w[i].deleted = 1;
    char det[128]; snprintf(det, sizeof det, "{\"word\":\"%s\",\"soft\":true,\"neighbour_timing\":\"unchanged\"}", id);
    bbsi_doc_add_rev(d, "delete", "user", det);
    return 0;
}
int bbsi_doc_restore(bbsi_doc *d, const char *id, bbsi_err *e) {
    int i = bbsi_doc_find(d, id);
    if (i < 0) { bbsi_seterr(e, BBSI_EMISSING, "no word %s", id); return BBSI_EMISSING; }
    if (d->w[i].joined_into[0]) { bbsi_seterr(e, BBSI_EINVAL, "word %s was joined; undo the join instead", id); return BBSI_EINVAL; }
    d->w[i].deleted = 0;
    char det[128]; snprintf(det, sizeof det, "{\"word\":\"%s\"}", id);
    bbsi_doc_add_rev(d, "restore", "user", det);
    return 0;
}
/* split timing rule: the word interval is divided proportionally to the code-point length of the parts;
 * the first part keeps the original id, later parts get new ids. */
int bbsi_doc_split(bbsi_doc *d, const char *id, const char *const *parts, int n, bbsi_err *e) {
    int i = bbsi_doc_find(d, id);
    if (i < 0) { bbsi_seterr(e, BBSI_EMISSING, "no word %s", id); return BBSI_EMISSING; }
    if (n < 2 || n > 16) { bbsi_seterr(e, BBSI_EINVAL, "split needs 2..16 parts"); return BBSI_EINVAL; }
    int tot = 0; for (int k = 0; k < n; k++) { if (!parts[k][0] || strchr(parts[k], ' ')) { bbsi_seterr(e, BBSI_EINVAL, "bad part"); return BBSI_EINVAL; } tot += bbsi_utf8_len(parts[k]); }
    int64_t s = d->w[i].start_us, span = d->w[i].end_us - d->w[i].start_us; int acc = 0;
    char det[2048]; int dl = snprintf(det, sizeof det, "{\"word\":\"%s\",\"timing_rule\":\"proportional_codepoints\",\"parts\":[", id);
    char seg[16]; snprintf(seg, sizeof seg, "%s", d->w[i].seg);
    for (int k = 0; k < n; k++) {
        int64_t a = s + span * acc / tot; acc += bbsi_utf8_len(parts[k]); int64_t b = s + span * acc / tot;
        bbsi_word *w;
        if (k == 0) { w = &d->w[i]; free(w->text); w->text = xstrdup(parts[0]); w->start_us = a; w->end_us = b; }
        else { w = add_word(d, i + k); w->text = xstrdup(parts[k]); w->orig = xstrdup(""); w->start_us = w->orig_start_us = a; w->end_us = w->orig_end_us = b;
               snprintf(w->origin, sizeof w->origin, "split"); snprintf(w->seg, sizeof w->seg, "%s", seg); }
        w->semantic = -1;
        char q[600]; json_esc(parts[k], q, sizeof q);
        if (dl < (int)sizeof det - 700) dl += snprintf(det + dl, sizeof det - (size_t)dl, "%s{\"id\":\"%s\",\"text\":%s,\"start_us\":%lld,\"end_us\":%lld}", k ? "," : "", w->id, q, (long long)a, (long long)b);
    }
    snprintf(det + dl, sizeof det - (size_t)dl, "]}");
    bbsi_doc_add_rev(d, "split", "user", det);
    return 0;
}
/* join rule: a keeps its id and spans [a.start, b.end]; b is soft-deleted with joined_into=a; text = a+b (no space) */
int bbsi_doc_join(bbsi_doc *d, const char *ida, const char *idb, bbsi_err *e) {
    int a = bbsi_doc_find(d, ida), b = bbsi_doc_find(d, idb);
    if (a < 0 || b < 0) { bbsi_seterr(e, BBSI_EMISSING, "no such word"); return BBSI_EMISSING; }
    int nx = a + 1; while (nx < d->nw && d->w[nx].deleted) nx++;
    if (nx != b) { bbsi_seterr(e, BBSI_EINVAL, "join needs adjacent visible words"); return BBSI_EINVAL; }
    size_t L = strlen(d->w[a].text) + strlen(d->w[b].text) + 1;
    char *t = (char *)malloc(L); snprintf(t, L, "%s%s", d->w[a].text, d->w[b].text);
    free(d->w[a].text); d->w[a].text = t; d->w[a].end_us = d->w[b].end_us; d->w[a].semantic = -1;
    d->w[b].deleted = 1; snprintf(d->w[b].joined_into, sizeof d->w[b].joined_into, "%s", ida);
    char det[256]; snprintf(det, sizeof det, "{\"keep\":\"%s\",\"absorbed\":\"%s\",\"timing_rule\":\"union\"}", ida, idb);
    bbsi_doc_add_rev(d, "join", "user", det);
    return 0;
}
int bbsi_doc_set_highlight(bbsi_doc *d, const char *id, int v, bbsi_err *e) {
    int i = bbsi_doc_find(d, id);
    if (i < 0) { bbsi_seterr(e, BBSI_EMISSING, "no word %s", id); return BBSI_EMISSING; }
    d->w[i].ov_highlight = v < 0 ? -1 : (v ? 1 : 0);
    char det[128]; snprintf(det, sizeof det, "{\"word\":\"%s\",\"highlight\":%s}", id, v < 0 ? "null" : (v ? "true" : "false"));
    bbsi_doc_add_rev(d, "override_highlight", "user", det);
    return 0;
}
char *bbsi_doc_text(const bbsi_doc *d, int original) {
    size_t cap = 16; for (int i = 0; i < d->nw; i++) cap += strlen(d->w[i].text) + strlen(d->w[i].orig) + 2;
    char *s = (char *)malloc(cap); size_t n = 0; s[0] = 0;
    for (int i = 0; i < d->nw; i++) {
        const char *t = original ? d->w[i].orig : d->w[i].text;
        if (original ? !strcmp(d->w[i].origin, "insert") || !strcmp(d->w[i].origin, "split") : d->w[i].deleted) continue;
        if (!t[0]) continue;
        n += (size_t)snprintf(s + n, cap - n, "%s%s", n ? " " : "", t);
    }
    return s;
}
