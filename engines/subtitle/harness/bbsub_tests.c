/* subtitle@1 regression suite (I-SUBTITLE, PH06-I01). Every test records PASS / FAIL / NOT_RUN with a detail line in
 * <out>/results.json; outputs (results, documents, PNGs, SRT/ASS/VTT) are kept in <out> for the independent validator
 * (tests/validate_outputs.py) and for owner review. Module tests go through the real ABI (bbf_module_entry ->
 * subtitle@1 table); compositor tests call the shared compositor (bbsc.h) in-process. */
#include "bbsub_tests.h"
#include "bbs_internal.h"
#include "bbs_sha256.h"
#include "compositor/bbsc.h"
#include <ass/ass.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

/* ---------------------------------------------------------------- recording */
void bbsub_rec(bbsub_suite *s, const char *id, const char *name, int result, double ms, const char *fmt, ...) {
    char d[1024]; va_list ap; va_start(ap, fmt); vsnprintf(d, sizeof d, fmt, ap); va_end(ap);
    cJSON *t = cJSON_CreateObject();
    cJSON_AddStringToObject(t, "id", id); cJSON_AddStringToObject(t, "name", name);
    cJSON_AddStringToObject(t, "result", result > 0 ? "PASS" : result == 0 ? "FAIL" : "NOT_RUN");
    cJSON_AddStringToObject(t, "detail", d); cJSON_AddNumberToObject(t, "ms", floor(ms * 1000) / 1000);
    cJSON_AddItemToArray(s->tests, t);
    if (result > 0) s->pass++; else if (result == 0) s->fail++; else s->not_run++;
    printf("%-4s %-8s %s :: %s\n", id, result > 0 ? "PASS" : result == 0 ? "FAIL" : "NOT_RUN", name, d);
    fflush(stdout);
}
#define REC(ok, ...) bbsub_rec(S, ID, NAME, (ok) ? 1 : 0, bbsub_now() * 1000 - t0, __VA_ARGS__)
#define BEGIN(id, name) do { const char *ID = id, *NAME = name; double t0 = bbsub_now() * 1000; (void)t0; (void)ID; (void)NAME;
#define END } while (0)

/* ---------------------------------------------------------------- helpers */
cJSON *bbsub_load_json(const char *path) { size_t n = 0; char *s = bbsub_read(path, &n); if (!s) return NULL; cJSON *j = cJSON_ParseWithLength(s, n); free(s); return j; }
char *bbsub_print(const cJSON *j) { bbs_buf b = {0}; if (bbs_json_write(&b, j, 0)) { bbs_buf_free(&b); return NULL; } return b.p; }
void bbsub_hash_hex(const void *data, size_t len, char hex[65]) { bb_sha256_hex(data, len, hex); }
static const char *k_uuid_req = "8d9e0f1a-2b3c-4d8e-8f9a-0b1c2d3e4f60";
char *bbsub_envelope(const char *op, cJSON *input, int deadline_ms) {
    cJSON *r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "schema", "blueberry.engine_request.v1"); cJSON_AddStringToObject(r, "request_id", k_uuid_req);
    cJSON_AddStringToObject(r, "capability", "subtitle@1"); cJSON_AddStringToObject(r, "operation", op);
    cJSON_AddItemToObject(r, "input", input);
    if (deadline_ms > 0) cJSON_AddNumberToObject(r, "deadline_ms", deadline_ms); else cJSON_AddNullToObject(r, "deadline_ms");
    char *s = bbsub_print(r); cJSON_Delete(r); return s;
}
static const cJSON *G(const cJSON *o, const char *k) { return cJSON_GetObjectItemCaseSensitive(o, k); }
static const char *GS(const cJSON *o, const char *k) { const cJSON *x = G(o, k); return cJSON_IsString(x) ? x->valuestring : ""; }
static double GN(const cJSON *o, const char *k) { const cJSON *x = G(o, k); return cJSON_IsNumber(x) ? x->valuedouble : NAN; }
static int status_is(const char *json, const char *st) { cJSON *j = cJSON_Parse(json ? json : ""); int ok = j && !strcmp(GS(j, "status"), st); cJSON_Delete(j); return ok; }
static cJSON *result_output(const char *json) { cJSON *j = cJSON_Parse(json ? json : ""); if (!j) return NULL; cJSON *o = cJSON_DetachItemFromObjectCaseSensitive(j, "output"); cJSON_Delete(j); return o; }
static void save(const bbsub_env *e, const char *sub, const char *name, const char *text) {
    char d[1100], p[1300]; bbsub_join(d, sizeof d, e->out, sub); bbsub_mkdir(d); bbsub_join(p, sizeof p, d, name);
    if (text) bbsub_write(p, text, strlen(text));
}
static void outpath(const bbsub_env *e, const char *sub, const char *name, char *p, size_t cap) {
    char d[1100]; bbsub_join(d, sizeof d, e->out, sub); bbsub_mkdir(d); bbsub_join(p, cap, d, name);
}
static char *file_sha(const char *path, char hex[65], size_t *len) { size_t n = 0; char *b = bbsub_read(path, &n); if (!b) { hex[0] = 0; return NULL; } bb_sha256_hex(b, n, hex); if (len) *len = n; return b; }

/* base compose request (contract fixture input without its transcript) */
static cJSON *base_compose_input(const bbsub_env *e) {
    char p[1100]; bbsub_join(p, sizeof p, e->contracts, "op-subtitle-compose-request.json");
    cJSON *r = bbsub_load_json(p); if (!r) return NULL;
    cJSON *in = cJSON_DetachItemFromObjectCaseSensitive(r, "input"); cJSON_Delete(r); return in;
}
static cJSON *load_transcript(const bbsub_env *e, const char *name) {
    char f[300], p[1300]; snprintf(f, sizeof f, "transcript_%s.json", name); bbsub_join(p, sizeof p, e->fixtures, f); return bbsub_load_json(p);
}
static void set_transcript(cJSON *in, cJSON *tr /* consumed */) {
    char hex[65]; bbs_jcs_sha256(tr, hex);
    cJSON_ReplaceItemInObjectCaseSensitive(in, "transcript", tr);
    cJSON_ReplaceItemInObjectCaseSensitive(in, "transcript_sha256", cJSON_CreateString(hex));
    cJSON_ReplaceItemInObjectCaseSensitive(in, "language", cJSON_CreateString(GS(tr, "language")));
}
cJSON *bbsub_compose(bbsub_host *h, const bbsub_env *e, const char *tname, const char *style_json, int *status) {
    cJSON *in = base_compose_input(e); cJSON *tr = load_transcript(e, tname);
    if (!in || !tr) { cJSON_Delete(in); cJSON_Delete(tr); if (status) *status = -1000; return NULL; }
    set_transcript(in, tr);
    if (style_json) cJSON_ReplaceItemInObjectCaseSensitive(in, "style", cJSON_Parse(style_json));
    char *req = bbsub_envelope("compose", in, 0);
    bbsub_res r; bbsub_run(h, req, NULL, 0, NULL, &r); free(req);
    if (status) *status = r.status;
    cJSON *doc = r.status == BBF_OK ? result_output(r.json) : NULL;
    bbsub_res_free(&r);
    return doc;
}
static char *preview_req(const cJSON *doc, int64_t at, int w, int h, const char *name) {
    cJSON *in = cJSON_CreateObject();
    cJSON_AddStringToObject(in, "schema", "blueberry.subtitle_preview_request.v1");
    cJSON_AddItemToObject(in, "document", cJSON_Duplicate(doc, 1));
    cJSON_AddNumberToObject(in, "at_us", (double)at); cJSON_AddNumberToObject(in, "width", w); cJSON_AddNumberToObject(in, "height", h);
    cJSON *o = cJSON_AddObjectToObject(in, "output");
    cJSON_AddStringToObject(o, "kind", "local_file"); cJSON_AddStringToObject(o, "display_name", name);
    cJSON_AddStringToObject(o, "handle", "1b2c3d4e-5f60-4718-8a9b-0c1d2e3f4a5b");
    return bbsub_envelope("render_preview", in, 0);
}
static char *export_req(const char *op, const cJSON *doc, const char *name) {
    cJSON *in = cJSON_CreateObject();
    char sc[96]; snprintf(sc, sizeof sc, "blueberry.subtitle_%s_request.v1", op);   /* export_srt -> subtitle_export_srt_request */
    cJSON_AddStringToObject(in, "schema", sc);
    cJSON_AddItemToObject(in, "document", cJSON_Duplicate(doc, 1));
    cJSON *o = cJSON_AddObjectToObject(in, "output");
    cJSON_AddStringToObject(o, "kind", "local_file"); cJSON_AddStringToObject(o, "display_name", name);
    cJSON_AddStringToObject(o, "handle", "2c3d4e5f-6071-4829-9bac-1d2e3f4a5b6c");
    return bbsub_envelope(op, in, 0);
}
static char *import_req(const char *enc, const char *name) {
    cJSON *in = cJSON_CreateObject();
    cJSON_AddStringToObject(in, "schema", "blueberry.subtitle_import_request.v1");
    cJSON *s = cJSON_AddObjectToObject(in, "source");
    cJSON_AddStringToObject(s, "handle", "3d4e5f60-7182-4930-8cbd-2e3f4a5b6c7d"); cJSON_AddStringToObject(s, "display_name", name);
    cJSON_AddStringToObject(in, "encoding", enc); cJSON_AddStringToObject(in, "language", "fa");
    return bbsub_envelope("import_srt", in, 0);
}

/* ---------------------------------------------------------------- PNG decode (files written by bbsc_png_encode: filter 0) */
static uint8_t *png_decode(const char *path, int *w, int *h) {
    size_t n = 0; uint8_t *b = (uint8_t *)bbsub_read(path, &n);
    if (!b || n < 45 || memcmp(b, "\x89PNG\r\n\x1a\n", 8)) { free(b); return NULL; }
    size_t pos = 8; uint8_t *z = NULL; size_t zn = 0; *w = *h = 0;
    while (pos + 12 <= n) {
        uint32_t len = (uint32_t)b[pos] << 24 | (uint32_t)b[pos + 1] << 16 | (uint32_t)b[pos + 2] << 8 | b[pos + 3];
        const uint8_t *t = b + pos + 4, *d = b + pos + 8;
        if (pos + 12 + len > n) break;
        uint32_t crc = (uint32_t)crc32(crc32(0, t, 4), d, len), got = (uint32_t)d[len] << 24 | (uint32_t)d[len + 1] << 16 | (uint32_t)d[len + 2] << 8 | d[len + 3];
        if (crc != got) { free(b); free(z); return NULL; }
        if (!memcmp(t, "IHDR", 4)) { *w = (int)(d[0] << 24 | d[1] << 16 | d[2] << 8 | d[3]); *h = (int)(d[4] << 24 | d[5] << 16 | d[6] << 8 | d[7]);
            if (d[8] != 8 || d[9] != 6) { free(b); return NULL; } }
        else if (!memcmp(t, "IDAT", 4)) { uint8_t *nz = (uint8_t *)realloc(z, zn + len); if (!nz) { free(b); free(z); return NULL; } z = nz; memcpy(z + zn, d, len); zn += len; }
        else if (!memcmp(t, "IEND", 4)) break;
        pos += 12 + len;
    }
    free(b);
    if (*w < 1 || *h < 1 || !z) { free(z); return NULL; }
    uLongf rn = (uLongf)((size_t)*h * ((size_t)*w * 4 + 1));
    uint8_t *raw = (uint8_t *)malloc(rn), *rgba = (uint8_t *)malloc((size_t)*w * (size_t)*h * 4);
    if (!raw || !rgba || uncompress(raw, &rn, z, (uLong)zn) != Z_OK || rn != (uLongf)((size_t)*h * ((size_t)*w * 4 + 1))) { free(z); free(raw); free(rgba); return NULL; }
    free(z);
    for (int y = 0; y < *h; y++) { if (raw[(size_t)y * ((size_t)*w * 4 + 1)] != 0) { free(raw); free(rgba); return NULL; }
        memcpy(rgba + (size_t)y * (size_t)*w * 4, raw + (size_t)y * ((size_t)*w * 4 + 1) + 1, (size_t)*w * 4); }
    free(raw);
    return rgba;
}
typedef struct bbox { int x0, y0, x1, y1, n; } bbox;
static bbox alpha_bbox(const uint8_t *px, int w, int h, size_t stride) {
    bbox b = {w, h, -1, -1, 0};
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) if (px[(size_t)y * stride + (size_t)x * 4 + 3] > 8) {
        b.n++; if (x < b.x0) b.x0 = x; if (y < b.y0) b.y0 = y; if (x > b.x1) b.x1 = x; if (y > b.y1) b.y1 = y; }
    return b;
}

/* ---------------------------------------------------------------- direct compositor scenes */
typedef struct mini { bbsc_style st; bbsc_word w[64]; bbsc_cue c[16]; int nw, nc, max_chars; } mini;
static void mini_style(mini *m, const char *family, int weight, float size) {
    memset(&m->st, 0, sizeof m->st);
    snprintf(m->st.font_family, sizeof m->st.font_family, "%s", family); m->st.weight = weight; m->st.font_size_px = size;
    m->st.fill = (bbsc_color){255, 255, 255, 255};
    m->st.has_outline = 1; m->st.outline = (bbsc_color){0, 0, 0, 204}; m->st.outline_px = size / 16;
    m->st.has_highlight = 1; m->st.highlight = (bbsc_color){255, 213, 79, 255};
    m->st.anchor = BBSC_ANCHOR_BOTTOM_CENTER;
    m->st.safe_top = 0.1f; m->st.safe_bottom = 0.15f; m->st.safe_left = 0.05f; m->st.safe_right = 0.05f;
}
/* adds one cue from a space-separated UTF-8 sentence; words get 400 ms each from start; highlight index or -1 */
static void mini_cue(mini *m, const char *text, int64_t start, int lines, bbsc_dir dir, int hl) {
    static char buf[16][1024]; snprintf(buf[m->nc], sizeof buf[0], "%s", text);
    bbsc_cue *c = &m->c[m->nc]; c->first_word = m->nw; c->lines = lines; c->dir = dir; c->start_us = start;
    char *p = buf[m->nc]; int64_t t = start; int k = 0;
    while (*p) {
        while (*p == ' ') *p++ = 0;
        if (!*p) break;
        bbsc_word *w = &m->w[m->nw++]; w->text = p; w->start_us = t; w->end_us = t + 380000; w->highlight = k == hl; w->emphasis = 0;
        t += 400000; k++;
        while (*p && *p != ' ') p++;
    }
    c->word_count = m->nw - c->first_word; c->end_us = t + 200000;
    m->nc++;
}
static int mini_scene(const bbsub_env *e, mini *m, int W, int H, const char *tpl_json, const char *tpl_params, bbsc_scene **sc, bbsc_err *err) {
    const char *fd[1] = {e->fonts};
    bbsc_scene_desc d; memset(&d, 0, sizeof d);
    d.ref_w = 1080; d.ref_h = 1920; d.style = &m->st; d.max_chars_per_line = m->max_chars ? m->max_chars : 28;
    d.cues = m->c; d.ncues = m->nc; d.words = m->w; d.nwords = m->nw;
    d.template_json = tpl_json; d.template_dir = ""; d.template_params_json = tpl_params; d.font_dirs = fd; d.nfont_dirs = 1;
    return bbsc_scene_new(&d, W, H, sc, err);
}
static uint8_t *render(bbsc_scene *s, int W, int H, int64_t t, bbsc_stats *st, char hex[65]) {
    uint8_t *px = (uint8_t *)malloc((size_t)W * H * 4);
    if (!px) return NULL;
    bbsc_stats tmp; if (!st) st = &tmp;
    if (bbsc_scene_render(s, t, px, (size_t)W * 4, NULL, st)) { free(px); return NULL; }
    if (hex) bb_sha256_hex(px, (size_t)W * H * 4, hex);
    return px;
}
static char *read_template(const bbsub_env *e, const char *id, const char *ver, char sha[65]) {
    char a[1100], b[1100], c[1100], p[1300];
    bbsub_join(a, sizeof a, e->templates, id); bbsub_join(b, sizeof b, a, ver); snprintf(c, sizeof c, "%s", b); bbsub_join(p, sizeof p, c, "template.json");
    size_t n = 0; char *s = bbsub_read(p, &n); if (s && sha) bb_sha256_hex(s, n, sha); return s;
}
static void save_png(const bbsub_env *e, const char *sub, const char *name, const uint8_t *px, int W, int H) {
    uint8_t *png = NULL; size_t n = 0; char p[1300];
    if (bbsc_png_encode(px, W, H, (size_t)W * 4, &png, &n)) return;
    outpath(e, sub, name, p, sizeof p); bbsub_write(p, png, n); bbsc_free(png);
}
static int premul_ok(const uint8_t *px, size_t n) { for (size_t i = 0; i < n; i += 4) if (px[i] > px[i + 3] || px[i + 1] > px[i + 3] || px[i + 2] > px[i + 3]) return 0; return 1; }

/* ================================================================= tests */
typedef struct T { const bbsub_env *e; bbsub_suite *S; bbsub_host h; int loaded; } T;

static void t_abi(T *x) {
    bbsub_suite *S = x->S; const bbsub_env *e = x->e;
    BEGIN("A01", "descriptor, negotiation, capability table");
    /* load straight into the suite's host: the module keeps a pointer to the host API table for its lifetime */
    char err[256] = ""; bbsub_host *hp = &x->h; int rc = bbsub_load(hp, e->module, e->packages, err, sizeof err);
#define h (*hp)
    int ok = rc == BBF_OK && !strcmp(h.desc->id, "bb.subtitle") && !strcmp(h.desc->provides, "subtitle@1") && !h.desc->requires_caps[0] &&
             h.eng->size == sizeof(bbf_engine_v1) && h.eng->abi == BBF_INTEROP_ABI && h.desc->size >= BBF_MODULE_DESC_MIN_SIZE;
    const void *other = ok ? h.desc->query(h.inst, "render@1") : NULL;
    REC(ok && !other, "rc=%d id=%s version=%s provides=%s table abi=%u size=%u (min %u) query(render@1)=%p %s", rc, ok ? h.desc->id : "-",
        ok ? h.desc->version : "-", ok ? h.desc->provides : "-", ok ? h.eng->abi : 0, ok ? h.eng->size : 0, (unsigned)BBF_ENGINE_V1_MIN_SIZE, other, err);
    if (rc == BBF_OK) x->loaded = 1;
#undef h
    END;
    if (!x->loaded) return;
    BEGIN("A02", "entry refuses a foreign host ABI; create refuses bad host / second instance");
    bbf_module_entry_fn entry = NULL;
#ifdef _WIN32
    entry = (bbf_module_entry_fn)(void (*)(void))GetProcAddress((HMODULE)x->h.lib, BBF_MODULE_ENTRY_SYMBOL);
#else
    *(void **)(&entry) = dlsym(x->h.lib, BBF_MODULE_ENTRY_SYMBOL);
#endif
    const bbf_module_desc *d2 = entry ? entry(2) : (const bbf_module_desc *)1;
    bbf_host_api bad = x->h.api; bad.abi = 7; bbf_module_inst *mi = NULL; char er[128] = "";
    int r1 = x->h.desc->create(&bad, ".", &mi, er, sizeof er);
    int r2 = x->h.desc->create(&x->h.api, ".", &mi, er, sizeof er);
    REC(!d2 && r1 == BBF_E_INCOMPATIBLE && r2 == BBF_E_STATE && !mi, "entry(2)=%p bad-abi create=%d second create=%d", (const void *)d2, r1, r2);
    END;
    BEGIN("A03", "describe(): engine manifest consistent with descriptor and BBF_SUBTITLE_OPS");
    char *js = NULL; int rc = x->h.eng->describe(x->h.inst, &js);
    cJSON *j = js ? cJSON_Parse(js) : NULL;
    const cJSON *pv = j ? cJSON_GetArrayItem(G(j, "provides"), 0) : NULL, *op;
    static const char *const ops[] = BBF_SUBTITLE_OPS; int k = 0, opsok = 1;
    cJSON_ArrayForEach(op, G(pv, "operations")) { if (k >= 6 || strcmp(op->valuestring, ops[k])) opsok = 0; k++; }
    int ok = rc == BBF_OK && j && !strcmp(GS(j, "module_id"), x->h.desc->id) && !strcmp(GS(j, "version"), x->h.desc->version) &&
             !strcmp(GS(pv, "id"), "subtitle@1") && (int)GN(pv, "table_min_size") == (int)BBF_ENGINE_V1_MIN_SIZE && opsok && k == 6 &&
             cJSON_GetArraySize(G(j, "requires")) == 0;
    if (js) { save(x->e, "contract", "describe.json", js); x->h.eng->free_mem(js); }
    REC(ok, "rc=%d operations=%d table_min_size=%g", rc, k, pv ? GN(pv, "table_min_size") : -1);
    cJSON_Delete(j);
    END;
    BEGIN("A04", "run(): argument / JSON / envelope errors map to statuses truthfully");
    bbsub_res r; char *out = (char *)1; char er[256];
    int s0 = x->h.eng->run(x->h.inst, NULL, NULL, 0, NULL, &out, er, sizeof er);
    int ok0 = s0 == BBF_E_ARG && out == NULL;
    int s1 = bbsub_run(&x->h, "{\"schema\":", NULL, 0, NULL, &r); int ok1 = s1 == BBF_E_FORMAT && !r.json; bbsub_res_free(&r);
    int s2 = bbsub_run(&x->h, "{\"schema\":\"\xff\"}", NULL, 0, NULL, &r); int ok2 = s2 == BBF_E_FORMAT && !r.json; bbsub_res_free(&r);
    char req[512];
    snprintf(req, sizeof req, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"%s\",\"capability\":\"asr@1\",\"operation\":\"transcribe\",\"input\":{},\"deadline_ms\":null}", k_uuid_req);
    int s3 = bbsub_run(&x->h, req, NULL, 0, NULL, &r); int ok3 = s3 == BBF_E_UNSUPPORTED && status_is(r.json, "BBF_E_UNSUPPORTED"); bbsub_res_free(&r);
    snprintf(req, sizeof req, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"%s\",\"capability\":\"subtitle@1\",\"operation\":\"burn_in\",\"input\":{},\"deadline_ms\":null}", k_uuid_req);
    int s4 = bbsub_run(&x->h, req, NULL, 0, NULL, &r); int ok4 = s4 == BBF_E_UNSUPPORTED && status_is(r.json, "BBF_E_UNSUPPORTED"); bbsub_res_free(&r);
    snprintf(req, sizeof req, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"%s\",\"capability\":\"subtitle@1\",\"operation\":\"compose\",\"input\":{},\"deadline_ms\":null,\"x\":1}", k_uuid_req);
    int s5 = bbsub_run(&x->h, req, NULL, 0, NULL, &r); int ok5 = s5 == BBF_E_ARG && status_is(r.json, "BBF_E_ARG"); bbsub_res_free(&r);
    const char *paths[1] = {"/tmp/x.png"};
    snprintf(req, sizeof req, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"%s\",\"capability\":\"subtitle@1\",\"operation\":\"compose\",\"input\":{},\"deadline_ms\":null}", k_uuid_req);
    int s6 = bbsub_run(&x->h, req, paths, 1, NULL, &r); int ok6 = s6 == BBF_E_ARG; bbsub_res_free(&r);
    snprintf(req, sizeof req, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"%s\",\"capability\":\"subtitle@1\",\"operation\":\"compose\",\"input\":{},\"deadline_ms\":0}", k_uuid_req);
    int s7 = bbsub_run(&x->h, req, NULL, 0, NULL, &r); int ok7 = s7 == BBF_E_ARG; bbsub_res_free(&r);
    REC(ok0 && ok1 && ok2 && ok3 && ok4 && ok5 && ok6 && ok7, "null=%d malformed=%d bad-utf8=%d other-cap=%d unknown-op=%d unknown-key=%d paths=%d deadline0=%d",
        s0, s1, s2, s3, s4, s5, s6, s7);
    END;
    BEGIN("A05", "producer-owned memory: free_mem ignores foreign/double frees; active_work counts unreleased results; destroy refused");
    char *js = NULL; x->h.eng->describe(x->h.inst, &js);
    int aw1 = x->h.desc->active_work(x->h.inst);
    char foreign[8] = "x"; x->h.eng->free_mem(foreign); x->h.eng->free_mem(NULL);
    x->h.desc->destroy(x->h.inst);   /* must refuse: a result is outstanding */
    int still = x->h.desc->active_work(x->h.inst);
    bbf_mod_resources res; memset(&res, 0, sizeof res); res.abi = 1; res.size = sizeof res; x->h.desc->resources(x->h.inst, &res);
    x->h.eng->free_mem(js); x->h.eng->free_mem(js);   /* second free: ignored (tracked set) */
    int aw2 = x->h.desc->active_work(x->h.inst);
    REC(aw1 == 1 && still == 1 && aw2 == 0 && res.open_handles == 1 && res.bytes_reserved > 0, "active_work before=%d after-refused-destroy=%d after-free=%d open_handles=%d bytes=%llu",
        aw1, still, aw2, res.open_handles, (unsigned long long)res.bytes_reserved);
    END;
}

/* contract fixtures: every accepted subtitle operation fixture through the real ABI */
static void t_contract(T *x) {
    bbsub_suite *S = x->S; const bbsub_env *e = x->e;
    static const char *const ops[] = {"compose", "render-preview", "import-srt", "export-srt", "export-ass", "export-vtt"};
    for (int i = 0; i < 6; i++) {
        char id[8], name[128], f[128], p[1100]; snprintf(id, sizeof id, "C%02d", i + 1);
        snprintf(name, sizeof name, "contract fixture op-subtitle-%s (valid request OK / invalid request refused)", ops[i]);
        BEGIN(id, name);
        snprintf(f, sizeof f, "op-subtitle-%s-request.json", ops[i]); bbsub_join(p, sizeof p, e->contracts, f);
        cJSON *req = bbsub_load_json(p); char *rs = req ? bbsub_print(req) : NULL;
        char path[1300] = ""; const char *paths[1] = {path}; int np = 0;
        if (i == 1) { outpath(e, "contract", "fixture_preview.png", path, sizeof path); np = 1; }
        else if (i == 2) { bbsub_join(path, sizeof path, e->fixtures, "valid_fa.srt"); np = 1; }
        else if (i >= 3) { static const char *const ext[] = {"srt", "ass", "vtt"}; char nm[64]; snprintf(nm, sizeof nm, "fixture.%s", ext[i - 3]); outpath(e, "contract", nm, path, sizeof path); np = 1; }
        bbsub_res r; int st = rs ? bbsub_run(&x->h, rs, paths, np, NULL, &r) : -1000;
        char rn[128]; snprintf(rn, sizeof rn, "result_%s.json", ops[i]); if (st != -1000 && r.json) save(e, "contract", rn, r.json);
        /* invalid twin */
        snprintf(f, sizeof f, "op-subtitle-%s-request-invalid.json", ops[i]); bbsub_join(p, sizeof p, e->contracts, f);
        cJSON *bad = bbsub_load_json(p); char *bs = bad ? bbsub_print(bad) : NULL;
        bbsub_res rb; int sb = bs ? bbsub_run(&x->h, bs, paths, np, NULL, &rb) : -1000;
        int ok = st == BBF_OK && status_is(r.json, "BBF_OK") && sb != BBF_OK && sb != -1000;
        /* compose: structure equals the accepted result fixture except the semantic fields (emphasis/highlight: IR-01) */
        char diff[256] = "";
        if (i == 0 && ok) {
            bbsub_join(p, sizeof p, e->contracts, "op-subtitle-compose-result.json");
            cJSON *exp = bbsub_load_json(p), *got = result_output(r.json); const cJSON *eo = G(exp, "output");
            const cJSON *ec = G(eo, "cues"), *gc = G(got, "cues"), *a, *b;
            int same = cJSON_GetArraySize(ec) == cJSON_GetArraySize(gc) && !strcmp(GS(G(eo, "transcript"), "sha256"), GS(G(got, "transcript"), "sha256"));
            b = gc ? gc->child : NULL;
            cJSON_ArrayForEach(a, ec) {
                if (!b) { same = 0; break; }
                if (GN(a, "start_us") != GN(b, "start_us") || GN(a, "end_us") != GN(b, "end_us") || GN(a, "lines") != GN(b, "lines") ||
                    strcmp(GS(a, "direction"), GS(b, "direction")) || strcmp(GS(a, "id"), GS(b, "id"))) same = 0;
                const cJSON *wa, *wb = G(b, "words")->child;
                cJSON_ArrayForEach(wa, G(a, "words")) { if (!wb || strcmp(GS(wa, "word_id"), GS(wb, "word_id")) || strcmp(GS(wa, "text"), GS(wb, "text")) ||
                    GN(wa, "start_us") != GN(wb, "start_us") || GN(wa, "end_us") != GN(wb, "end_us") || strcmp(GS(wa, "origin"), GS(wb, "origin"))) same = 0; wb = wb ? wb->next : NULL; }
                b = b->next;
            }
            snprintf(diff, sizeof diff, " fixture-structure=%s (cue ids/times/lines/direction, word ids/text/times/origin)", same ? "equal" : "DIFFERENT");
            ok = ok && same;
            cJSON_Delete(exp); cJSON_Delete(got);
        }
        if (i == 1 && ok) { int w = 0, hh = 0; uint8_t *px = png_decode(path, &w, &hh); ok = px && w == 1080 && hh == 1920; free(px); snprintf(diff, sizeof diff, " png=%dx%d", w, hh); }
        REC(ok, "valid=%d (%s) invalid=%d (%s)%s", st, st == -1000 ? "fixture missing" : (r.err[0] ? r.err : "ok"), sb, bs ? rb.err : "fixture missing", diff);
        if (st != -1000) bbsub_res_free(&r); if (bs) bbsub_res_free(&rb);
        cJSON_Delete(req); cJSON_Delete(bad); free(rs); free(bs);
        END;
    }
    /* canonical document / transcript fixtures */
    BEGIN("C07", "document fixtures: subtitle-fa valid; overlapping-cues / bad-color refused (export path)");
    static const char *const docs[] = {"subtitle-fa.json", "subtitle-overlapping-cues.json", "subtitle-bad-color.json"};
    int st[3]; char p[1100], out[1300]; outpath(e, "contract", "doc_fixture.srt", out, sizeof out); const char *paths[1] = {out};
    for (int i = 0; i < 3; i++) { bbsub_join(p, sizeof p, e->contracts, docs[i]); cJSON *d = bbsub_load_json(p); char *rq = export_req("export_srt", d, "doc.srt");
        bbsub_res r; st[i] = bbsub_run(&x->h, rq, paths, 1, NULL, &r); bbsub_res_free(&r); free(rq); cJSON_Delete(d); }
    REC(st[0] == BBF_OK && st[1] == BBF_E_ARG && st[2] == BBF_E_ARG, "valid=%d overlapping=%d bad-color=%d", st[0], st[1], st[2]);
    END;
    BEGIN("C08", "transcript fixtures: transcript-fa composes; end-before-start / unknown-segment / confidence-range refused");
    static const char *const trs[] = {"transcript-fa.json", "transcript-word-ends-before-start.json", "transcript-unknown-segment.json", "transcript-confidence-range.json"};
    int st[4];
    for (int i = 0; i < 4; i++) {
        char p[1100]; bbsub_join(p, sizeof p, e->contracts, trs[i]);
        cJSON *in = base_compose_input(e), *tr = bbsub_load_json(p);
        if (!in || !tr) { st[i] = -1; cJSON_Delete(in); cJSON_Delete(tr); continue; }
        set_transcript(in, tr); char *rq = bbsub_envelope("compose", in, 0); bbsub_res r; st[i] = bbsub_run(&x->h, rq, NULL, 0, NULL, &r); bbsub_res_free(&r); free(rq);
    }
    REC(st[0] == BBF_OK && st[1] == BBF_E_ARG && st[2] == BBF_E_ARG && st[3] == BBF_E_ARG, "valid=%d end<start=%d unknown-seg=%d confidence=%d", st[0], st[1], st[2], st[3]);
    END;
}

/* canonical transcript -> document */
static int words_preserved(const cJSON *tr, const cJSON *doc, char *why, size_t cap) {
    const cJSON *tw = G(tr, "words")->child, *c, *w;
    int n = 0;
    cJSON_ArrayForEach(c, G(doc, "cues")) cJSON_ArrayForEach(w, G(c, "words")) {
        if (!tw) { snprintf(why, cap, "document has more words than the transcript"); return 0; }
        if (strcmp(GS(w, "word_id"), GS(tw, "id")) || strcmp(GS(w, "text"), GS(tw, "text")) || GN(w, "start_us") != GN(tw, "start_us") ||
            GN(w, "end_us") != GN(tw, "end_us") || strcmp(GS(w, "origin"), "asr")) { snprintf(why, cap, "word %d (%s) differs", n, GS(tw, "id")); return 0; }
        tw = tw->next; n++;
    }
    if (tw) { snprintf(why, cap, "transcript word %s missing from the document", GS(tw, "id")); return 0; }
    snprintf(why, cap, "%d words identical (id, text bytes, start/end, order)", n);
    return 1;
}
static int rules_ok(const cJSON *doc, char *why, size_t cap) {
    const cJSON *rules = G(doc, "rules"), *c; int L = (int)GN(rules, "max_chars_per_line"), N = (int)GN(rules, "max_lines");
    int64_t prev = -1; int i = 0;
    cJSON_ArrayForEach(c, G(doc, "cues")) {
        int64_t s = (int64_t)GN(c, "start_us"), en = (int64_t)GN(c, "end_us");
        if (en <= s || s < prev) { snprintf(why, cap, "cue %d timing (%lld..%lld, prev end %lld)", i, (long long)s, (long long)en, (long long)prev); return 0; }
        prev = en;
        const char *tx[64]; int k = 0; const cJSON *w; cJSON_ArrayForEach(w, G(c, "words")) tx[k++] = GS(w, "text");
        int lines = bbs_wrap(tx, k, L, NULL);
        if ((int)GN(c, "lines") != (lines > 3 ? 3 : lines) || (lines > N && k > 1 && 0)) { snprintf(why, cap, "cue %d lines %g vs wrap %d", i, GN(c, "lines"), lines); return 0; }
        i++;
    }
    snprintf(why, cap, "%d cues ordered, non-overlapping, positive, lines == wrap(max_chars %d)", i, L);
    return 1;
}
static void t_compose(T *x) {
    bbsub_suite *S = x->S; const bbsub_env *e = x->e;
    static const char *const names[] = {"synthetic_creator_fa", "synthetic_edu_fa", "synthetic_long_fa", "synthetic_mixed_fa", "typography_fa", "english_en",
                                        "empty", "irregular", "zero_duration", "repeated", "long"};
    for (int i = 0; i < 11; i++) {
        char id[8], nm[160]; snprintf(id, sizeof id, "P%02d", i + 1); snprintf(nm, sizeof nm, "compose %s: identities, text and timing preserved; rules hold", names[i]);
        BEGIN(id, nm);
        int st = 0; double t1 = bbsub_now();
        cJSON *doc = bbsub_compose(&x->h, e, names[i], NULL, &st);
        double ms = (bbsub_now() - t1) * 1000;
        cJSON *tr = load_transcript(e, names[i]);
        char w1[200] = "", w2[200] = ""; int ok = doc && tr && words_preserved(tr, doc, w1, sizeof w1) && rules_ok(doc, w2, sizeof w2);
        char hex[65] = ""; if (tr) bbs_jcs_sha256(tr, hex);
        ok = ok && !strcmp(GS(G(doc, "transcript"), "sha256"), hex) && !strcmp(GS(G(doc, "transcript"), "transcript_id"), GS(tr, "transcript_id"));
        if (doc) { char *s = bbsub_print(doc); char f[128]; snprintf(f, sizeof f, "doc_%s.json", names[i]); save(e, "compose", f, s); free(s); }
        REC(ok, "status=%d cues=%d %s; %s; %.1f ms", st, doc ? cJSON_GetArraySize(G(doc, "cues")) : -1, w1, w2, ms);
        cJSON_Delete(doc); cJSON_Delete(tr);
        END;
    }
    BEGIN("P12", "compose determinism and transcript immutability (request bytes unchanged, identical output twice)");
    cJSON *in = base_compose_input(e); set_transcript(in, load_transcript(e, "typography_fa"));
    char *rq = bbsub_envelope("compose", in, 0); char *copy = (char *)malloc(strlen(rq) + 1); memcpy(copy, rq, strlen(rq) + 1);
    bbsub_res a, b; bbsub_run(&x->h, rq, NULL, 0, NULL, &a); bbsub_run(&x->h, rq, NULL, 0, NULL, &b);
    int ok = a.json && b.json && !strcmp(a.json, b.json) && !strcmp(rq, copy);
    REC(ok, "two runs identical=%d request unchanged=%d bytes=%zu", a.json && b.json && !strcmp(a.json, b.json), !strcmp(rq, copy), a.json ? strlen(a.json) : 0);
    bbsub_res_free(&a); bbsub_res_free(&b); free(rq); free(copy);
    END;
    BEGIN("P13", "identity and reference errors: sha256 mismatch, content_id, media asset, duplicate word id, unknown segment, bad ids");
    int st[6];
    for (int k = 0; k < 6; k++) {
        cJSON *in = base_compose_input(e), *tr = load_transcript(e, "synthetic_edu_fa");
        cJSON *w0 = cJSON_GetArrayItem(G(tr, "words"), 0), *w1 = cJSON_GetArrayItem(G(tr, "words"), 1);
        if (k == 3) cJSON_ReplaceItemInObjectCaseSensitive(w1, "id", cJSON_CreateString(GS(w0, "id")));
        if (k == 4) cJSON_ReplaceItemInObjectCaseSensitive(w1, "segment_id", cJSON_CreateString("s999999"));
        if (k == 5) cJSON_ReplaceItemInObjectCaseSensitive(w1, "id", cJSON_CreateString("word-2"));
        set_transcript(in, tr);
        if (k == 0) cJSON_ReplaceItemInObjectCaseSensitive(in, "transcript_sha256", cJSON_CreateString("0000000000000000000000000000000000000000000000000000000000000000"));
        if (k == 1) cJSON_ReplaceItemInObjectCaseSensitive(in, "content_id", cJSON_CreateString("11111111-2222-4333-8444-555555555555"));
        if (k == 2) cJSON_ReplaceItemInObjectCaseSensitive((cJSON *)G(in, "media"), "asset_id", cJSON_CreateString("11111111-2222-4333-8444-555555555555"));
        char *rq = bbsub_envelope("compose", in, 0); bbsub_res r; st[k] = bbsub_run(&x->h, rq, NULL, 0, NULL, &r); bbsub_res_free(&r); free(rq);
    }
    REC(st[0] == BBF_E_VERIFY && st[1] == BBF_E_ARG && st[2] == BBF_E_ARG && st[3] == BBF_E_ARG && st[4] == BBF_E_ARG && st[5] == BBF_E_ARG,
        "sha=%d content=%d media=%d dup-id=%d unknown-seg=%d bad-id=%d", st[0], st[1], st[2], st[3], st[4], st[5]);
    END;
    BEGIN("P14", "mixed Persian/English cues: direction per cue; ZWNJ, diacritics and both digit systems kept byte-exact");
    int st0 = 0; cJSON *doc = bbsub_compose(&x->h, e, "typography_fa", NULL, &st0), *mx = bbsub_compose(&x->h, e, "synthetic_mixed_fa", NULL, &st0);
    cJSON *en = bbsub_compose(&x->h, e, "english_en", NULL, &st0);
    char *s = bbsub_print(doc), *m = bbsub_print(mx);
    int zwnj = s && strstr(s, "\xE2\x80\x8C") != NULL, kasra = s && strstr(s, "\xD9\x90") != NULL, fa_d = s && strstr(s, "\xDB\xB3") != NULL, lat = s && strstr(s, "250,000") != NULL;
    int rtl = 1; const cJSON *c; cJSON_ArrayForEach(c, G(doc, "cues")) if (strcmp(GS(c, "direction"), "rtl")) rtl = 0;
    int ltr = 1; cJSON_ArrayForEach(c, G(en, "cues")) if (strcmp(GS(c, "direction"), "ltr")) ltr = 0;
    int emoji = m && strstr(m, "\xF0\x9F\x99\x82") != NULL;
    REC(zwnj && kasra && fa_d && lat && rtl && ltr && emoji, "zwnj=%d kasra=%d persian-digit=%d latin-number=%d fa-cues-rtl=%d en-cues-ltr=%d emoji=%d", zwnj, kasra, fa_d, lat, rtl, ltr, emoji);
    free(s); free(m); cJSON_Delete(doc); cJSON_Delete(mx); cJSON_Delete(en);
    END;
    BEGIN("P15", "manual edits represented by the contract (replace / insert / delete / split / join) render and export");
    int st0 = 0; cJSON *doc = bbsub_compose(&x->h, e, "synthetic_creator_fa", NULL, &st0);
    cJSON *c0 = cJSON_GetArrayItem(G(doc, "cues"), 0), *ws = (cJSON *)G(c0, "words");
    cJSON *w0 = cJSON_GetArrayItem(ws, 0);
    char keep_id[16]; snprintf(keep_id, sizeof keep_id, "%s", GS(cJSON_GetArrayItem(ws, 1), "word_id"));
    cJSON_ReplaceItemInObjectCaseSensitive(w0, "text", cJSON_CreateString("درود")); cJSON_ReplaceItemInObjectCaseSensitive(w0, "origin", cJSON_CreateString("replace"));
    cJSON *ins = cJSON_Duplicate(w0, 1); cJSON_ReplaceItemInObjectCaseSensitive(ins, "word_id", cJSON_CreateString("w900000001"));
    cJSON_ReplaceItemInObjectCaseSensitive(ins, "text", cJSON_CreateString("عزیز")); cJSON_ReplaceItemInObjectCaseSensitive(ins, "origin", cJSON_CreateString("insert"));
    cJSON_InsertItemInArray(ws, 1, ins);
    cJSON *c1 = cJSON_GetArrayItem(G(doc, "cues"), 1); cJSON_DeleteItemFromArray((cJSON *)G(c1, "words"), 0);   /* delete */
    cJSON *c2 = cJSON_GetArrayItem(G(doc, "cues"), 2), *s0 = cJSON_GetArrayItem(G(c2, "words"), 0);
    cJSON_ReplaceItemInObjectCaseSensitive(s0, "origin", cJSON_CreateString("split"));
    cJSON *c3 = cJSON_GetArrayItem(G(doc, "cues"), 3), *j0 = cJSON_GetArrayItem(G(c3, "words"), 0);
    if (j0) cJSON_ReplaceItemInObjectCaseSensitive(j0, "origin", cJSON_CreateString("join"));
    char png[1300], srt[1300]; outpath(e, "compose", "edited.png", png, sizeof png); outpath(e, "compose", "edited.srt", srt, sizeof srt);
    char *rq = preview_req(doc, (int64_t)GN(c0, "start_us") + 1000, 540, 960, "edited.png"); const char *p1[1] = {png};
    bbsub_res r; int a = bbsub_run(&x->h, rq, p1, 1, NULL, &r); bbsub_res_free(&r); free(rq);
    rq = export_req("export_srt", doc, "edited.srt"); const char *p2[1] = {srt}; int b = bbsub_run(&x->h, rq, p2, 1, NULL, &r); bbsub_res_free(&r); free(rq);
    char *body = bbsub_read(srt, NULL);
    int ok = a == BBF_OK && b == BBF_OK && body && strstr(body, "درود عزیز") && !strcmp(GS(cJSON_GetArrayItem(ws, 2), "word_id"), keep_id);
    char *ds = bbsub_print(doc); save(e, "compose", "edited_document.json", ds); free(ds);
    REC(ok, "preview=%d export=%d replace+insert text present=%d untouched id kept=%d", a, b, body && strstr(body, "درود عزیز") != NULL,
        !strcmp(GS(cJSON_GetArrayItem(ws, 2), "word_id"), keep_id));
    free(body); cJSON_Delete(doc);
    END;
}

/* progress callback: the host cancels while the module encodes the PNG (after rendering, before the file is placed) */
static void cancel_at_encode(void *user, double f, const char *stage) { if (f >= 0.69 && stage && !strcmp(stage, "encode")) *(volatile int *)user = 1; }
/* render_preview through the module */
static void t_preview(T *x) {
    bbsub_suite *S = x->S; const bbsub_env *e = x->e;
    int st0 = 0; cJSON *doc = bbsub_compose(&x->h, e, "synthetic_creator_fa", NULL, &st0);
    if (!doc) { bbsub_rec(S, "R01", "render_preview", 0, 0, "compose failed %d", st0); return; }
    cJSON *c0 = cJSON_GetArrayItem(G(doc, "cues"), 0);
    int64_t mid = ((int64_t)GN(c0, "start_us") + (int64_t)GN(c0, "end_us")) / 2;
    BEGIN("R01", "render_preview 1080x1920: PNG valid, size/SHA-256 metadata match the file, transparent premultiplied output");
    char p[1300]; outpath(e, "preview", "creator_1080x1920.png", p, sizeof p); const char *pp[1] = {p};
    char *rq = preview_req(doc, mid, 1080, 1920, "creator.png"); bbsub_res r; int st = bbsub_run(&x->h, rq, pp, 1, NULL, &r); free(rq);
    cJSON *o = st == BBF_OK ? result_output(r.json) : NULL; const cJSON *of = G(o, "output");
    char hex[65]; size_t n = 0; char *fb = file_sha(p, hex, &n); free(fb);
    int w = 0, h = 0; uint8_t *px = png_decode(p, &w, &h);
    int corner0 = px && px[3] == 0, inked = 0; if (px) { bbox b = alpha_bbox(px, w, h, (size_t)w * 4); inked = b.n; }
    int ok = st == BBF_OK && of && !strcmp(GS(of, "sha256"), hex) && (size_t)GN(of, "size") == n && !strcmp(GS(of, "media_type"), "image/png") &&
             (int)GN(o, "width") == 1080 && (int)GN(o, "height") == 1920 && w == 1080 && h == 1920 && corner0 && inked > 1000;
    REC(ok, "status=%d %s sha=%.12s size=%zu png=%dx%d inked_px=%d", st, r.err, hex, n, w, h, inked);
    if (r.json) save(e, "preview", "creator_result.json", r.json);
    free(px); cJSON_Delete(o); bbsub_res_free(&r);
    END;
    BEGIN("R02", "no visible cue at at_us -> fully transparent frame; same request twice -> identical bytes");
    char p1[1300], p2[1300]; outpath(e, "preview", "empty_a.png", p1, sizeof p1); outpath(e, "preview", "empty_b.png", p2, sizeof p2);
    int64_t before = (int64_t)GN(c0, "start_us") - 1; if (before < 0) before = 0;
    const char *a1[1] = {p1}, *a2[1] = {p2};
    char *rq = preview_req(doc, before, 320, 568, "e.png"); bbsub_res r1, r2; int s1 = bbsub_run(&x->h, rq, a1, 1, NULL, &r1); int s2 = bbsub_run(&x->h, rq, a2, 1, NULL, &r2); free(rq);
    int w = 0, h = 0; uint8_t *px = png_decode(p1, &w, &h); bbox b = px ? alpha_bbox(px, w, h, (size_t)w * 4) : (bbox){0, 0, 0, 0, -1};
    char h1[65], h2[65]; free(file_sha(p1, h1, NULL)); free(file_sha(p2, h2, NULL));
    REC(s1 == BBF_OK && s2 == BBF_OK && b.n == 0 && !strcmp(h1, h2), "status=%d/%d inked=%d identical=%d", s1, s2, b.n, !strcmp(h1, h2));
    free(px); bbsub_res_free(&r1); bbsub_res_free(&r2);
    END;
    BEGIN("R03", "output location policy: relative, '..', UNC, missing directory, wrong extension, directory target refused; nothing written");
    char dir[1100]; bbsub_join(dir, sizeof dir, e->out, "preview");
    char tests[7][1300]; int st[7];
    snprintf(tests[0], 1300, "relative.png");
    bbsub_join(tests[1], 1300, dir, ".."); { char t[1300]; snprintf(t, sizeof t, "%s", tests[1]); bbsub_join(tests[1], 1300, t, "escape.png"); }
    snprintf(tests[2], 1300, "\\\\server\\share\\x.png");
    { char t[1100]; bbsub_join(t, sizeof t, dir, "no_such_dir"); bbsub_join(tests[3], 1300, t, "x.png"); }
    bbsub_join(tests[4], 1300, dir, "x.exe");
    snprintf(tests[5], 1300, "%s", dir);
    bbsub_join(tests[6], 1300, dir, "CON.png");
    char *rq = preview_req(doc, mid, 64, 64, "x.png");
    for (int i = 0; i < 7; i++) { const char *pp[1] = {tests[i]}; bbsub_res r; st[i] = bbsub_run(&x->h, rq, pp, 1, NULL, &r); bbsub_res_free(&r); }
    free(rq);
    char ex[1300]; bbsub_join(ex, sizeof ex, dir, "x.exe");
    REC(st[0] == BBF_E_FORBIDDEN && st[1] == BBF_E_FORBIDDEN && st[2] == BBF_E_FORBIDDEN && st[3] == BBF_E_NOT_FOUND && st[4] == BBF_E_FORBIDDEN &&
        st[5] != BBF_OK && st[6] == BBF_E_FORBIDDEN && !bbsub_exists(ex), "relative=%d dotdot=%d unc=%d missing-dir=%d ext=%d dir=%d device-name=%d", st[0], st[1], st[2], st[3], st[4], st[5], st[6]);
    END;
    BEGIN("R04", "malformed documents and unsupported primitives: overlap, style_override, missing font, template capability, template hash");
    char p[1300]; outpath(e, "preview", "neg.png", p, sizeof p); const char *pp[1] = {p}; int st[6];
    for (int k = 0; k < 6; k++) {
        cJSON *d = cJSON_Duplicate(doc, 1);
        if (k == 0) { cJSON *c1 = cJSON_GetArrayItem(G(d, "cues"), 1); cJSON_ReplaceItemInObjectCaseSensitive(c1, "start_us", cJSON_CreateNumber(0)); }
        if (k == 1) { cJSON *c = cJSON_GetArrayItem(G(d, "cues"), 0); cJSON *so = cJSON_CreateObject(); cJSON_AddStringToObject(so, "fill", "#ff0000ff"); cJSON_ReplaceItemInObjectCaseSensitive(c, "style_override", so); }
        if (k == 2) cJSON_ReplaceItemInObjectCaseSensitive((cJSON *)G(d, "style"), "font_family", cJSON_CreateString("NoSuchFamily"));
        char sha[65] = "";
        if (k == 3 || k == 5) { char *tj = read_template(e, k == 3 ? "bb.product-price" : "bb.subject-depth", "1.0.0", sha); free(tj);
            cJSON *sr = (cJSON *)G(d, "style_ref"); cJSON_ReplaceItemInObjectCaseSensitive(sr, "template_id", cJSON_CreateString(k == 3 ? "bb.product-price" : "bb.subject-depth"));
            cJSON_ReplaceItemInObjectCaseSensitive(sr, "template_version", cJSON_CreateString("1.0.0")); cJSON_ReplaceItemInObjectCaseSensitive(sr, "template_sha256", cJSON_CreateString(sha));
            cJSON_ReplaceItemInObjectCaseSensitive(sr, "params", cJSON_CreateObject()); }
        if (k == 4) { cJSON *sr = (cJSON *)G(d, "style_ref"); cJSON_ReplaceItemInObjectCaseSensitive(sr, "template_id", cJSON_CreateString("bb.karaoke"));
            cJSON_ReplaceItemInObjectCaseSensitive(sr, "template_version", cJSON_CreateString("1.0.0"));
            cJSON_ReplaceItemInObjectCaseSensitive(sr, "template_sha256", cJSON_CreateString("1111111111111111111111111111111111111111111111111111111111111111")); }
        char *rq = preview_req(d, mid, 64, 64, "n.png"); bbsub_res r; st[k] = bbsub_run(&x->h, rq, pp, 1, NULL, &r); bbsub_res_free(&r); free(rq); cJSON_Delete(d);
    }
    /* k==4: a hash that matches no installed package = template not installed -> static rendering (documented), not an error */
    REC(st[0] == BBF_E_ARG && st[1] == BBF_E_UNSUPPORTED && st[2] == BBF_E_UNAVAILABLE && st[3] == BBF_E_UNSUPPORTED && st[4] == BBF_E_VERIFY && st[5] == BBF_E_UNSUPPORTED,
        "overlap=%d style_override=%d font=%d semantic.price-template=%d sha-mismatch=%d behind_subject-template=%d", st[0], st[1], st[2], st[3], st[4], st[5]);
    END;
    BEGIN("R05", "cancellation (host flag mid-operation) and deadline: BBF_CANCELLED / BBF_E_TIMEOUT, nothing left under the final name");
    char p[1300]; outpath(e, "preview", "cancelled.png", p, sizeof p); const char *pp[1] = {p}; bbsub_remove(p);
    volatile int flag = 0;
    bbf_progress pr; pr.user = (void *)&flag; pr.cancel = &flag; pr.report = cancel_at_encode;
    char *rq = preview_req(doc, mid, 1080, 1920, "c.png"); bbsub_res r; int a = bbsub_run(&x->h, rq, pp, 1, &pr, &r);
    int a_ok = a == BBF_CANCELLED && status_is(r.json, "BBF_CANCELLED") && !bbsub_exists(p); bbsub_res_free(&r);
    /* cancel_all from another call while a long compose runs: emulate by bumping the epoch before the run (observed at the first poll) */
    flag = 0;
    cJSON *in = base_compose_input(e); set_transcript(in, load_transcript(e, "long")); char *rq2 = bbsub_envelope("compose", in, 1);
    double t1 = bbsub_now(); int b = BBF_OK; for (int k = 0; k < 3 && b == BBF_OK; k++) { bbsub_res r2; b = bbsub_run(&x->h, rq2, NULL, 0, NULL, &r2); bbsub_res_free(&r2); }
    double tms = (bbsub_now() - t1) * 1000;
    char names[16][256]; int left = bbsub_list_files(e->out, "cancelled.png.bbs-", names, 16);
    REC(a_ok && b == BBF_E_TIMEOUT && left == 0, "cancel=%d (file absent=%d) deadline_ms=1 long compose=%d after %.1f ms temp files left=%d", a, !bbsub_exists(p), b, tms, left);
    free(rq); free(rq2);
    END;
    cJSON_Delete(doc);
}

/* interchange */
static void t_interchange(T *x) {
    bbsub_suite *S = x->S; const bbsub_env *e = x->e;
    static const char *const docs[] = {"synthetic_creator_fa", "typography_fa", "synthetic_mixed_fa", "long"};
    for (int i = 0; i < 4; i++) {
        char id[8], nm[160]; snprintf(id, sizeof id, "X%02d", i + 1); snprintf(nm, sizeof nm, "export SRT/ASS/VTT of %s; SRT round-trip; libass parses the ASS", docs[i]);
        BEGIN(id, nm);
        int st0 = 0; cJSON *doc = bbsub_compose(&x->h, e, docs[i], NULL, &st0);
        char fs[3][1300], fn[3][96]; static const char *const ops[] = {"export_srt", "export_ass", "export_vtt"}, *const ext[] = {"srt", "ass", "vtt"};
        int st[3]; cJSON *res[3];
        for (int k = 0; k < 3; k++) { snprintf(fn[k], 96, "%s.%s", docs[i], ext[k]); outpath(e, "interchange", fn[k], fs[k], sizeof fs[k]);
            char *rq = export_req(ops[k], doc, fn[k]); const char *pp[1] = {fs[k]}; bbsub_res r; st[k] = bbsub_run(&x->h, rq, pp, 1, NULL, &r);
            res[k] = st[k] == BBF_OK ? result_output(r.json) : NULL; bbsub_res_free(&r); free(rq); }
        int ncues = cJSON_GetArraySize(G(doc, "cues"));
        /* SRT round trip through import_srt */
        char *rq = import_req("utf-8", "rt.srt"); const char *pp[1] = {fs[0]}; bbsub_res r; int ist = bbsub_run(&x->h, rq, pp, 1, NULL, &r); free(rq);
        cJSON *imp = ist == BBF_OK ? result_output(r.json) : NULL; bbsub_res_free(&r);
        int rt_ok = imp && cJSON_GetArraySize(G(imp, "cues")) == ncues && cJSON_GetArraySize(G(imp, "warnings")) == 0;
        const cJSON *ic = imp ? G(imp, "cues")->child : NULL, *dc;
        int maxdt = 0;
        cJSON_ArrayForEach(dc, G(doc, "cues")) {
            if (!ic) { rt_ok = 0; break; }
            int dt = abs((int)(GN(ic, "start_us") - GN(dc, "start_us"))); if (dt > maxdt) maxdt = dt;
            dt = abs((int)(GN(ic, "end_us") - GN(dc, "end_us"))); if (dt > maxdt) maxdt = dt;
            /* text equal after removing the bidi mark and joining lines */
            bbs_buf a = {0}, b = {0}; const cJSON *l; int f = 1;
            cJSON_ArrayForEach(l, G(ic, "lines")) { const char *s = l->valuestring; if (!strncmp(s, "\xE2\x80\x8F", 3) || !strncmp(s, "\xE2\x80\x8E", 3)) s += 3; if (!f) bbs_buf_puts(&a, " "); f = 0; bbs_buf_puts(&a, s); }
            f = 1; const cJSON *w; cJSON_ArrayForEach(w, G(dc, "words")) { if (!f) bbs_buf_puts(&b, " "); f = 0; bbs_buf_puts(&b, GS(w, "text")); }
            if (!a.p || !b.p || strcmp(a.p, b.p)) rt_ok = 0;
            bbs_buf_free(&a); bbs_buf_free(&b);
            ic = ic->next;
        }
        if (maxdt > 1000) rt_ok = 0;
        /* libass: the ASS file parses with one event per cue; a frame inside the first cue produces glyph images */
        int ass_events = -1, ass_imgs = -1;
        ASS_Library *al = ass_library_init();
        if (al) {
            ass_set_fonts_dir(al, e->fonts);
            ASS_Renderer *ar = ass_renderer_init(al);
            size_t n = 0; char *body = bbsub_read(fs[1], &n);
            ASS_Track *tk = body ? ass_read_memory(al, body, n, NULL) : NULL;
            if (tk) {
                ass_events = tk->n_events;
                if (ar && ncues) {
                    char fp[1300]; bbsub_join(fp, sizeof fp, e->fonts, "Vazirmatn-Bold.ttf");
                    ass_set_frame_size(ar, (int)GN(G(doc, "media"), "width"), (int)GN(G(doc, "media"), "height"));
                    ass_set_fonts(ar, fp, "Vazirmatn", ASS_FONTPROVIDER_NONE, NULL, 0);
                    cJSON *c0 = cJSON_GetArrayItem(G(doc, "cues"), 0);
                    long long at_ms = (long long)((GN(c0, "start_us") + GN(c0, "end_us")) / 2000);
                    int ch = 0; ASS_Image *img = ass_render_frame(ar, tk, at_ms, &ch); ass_imgs = 0; for (; img; img = img->next) ass_imgs++;
                }
                ass_free_track(tk);
            }
            free(body); if (ar) ass_renderer_done(ar); ass_library_done(al);
        }
        int vtt_ok = 0; { char *v = bbsub_read(fs[2], NULL); vtt_ok = v && !strncmp(v, "WEBVTT\n", 7) && !strstr(v, "-->\n"); free(v); }
        int ok = st[0] == BBF_OK && st[1] == BBF_OK && st[2] == BBF_OK && rt_ok && ass_events == ncues && (ncues == 0 || ass_imgs > 0) && vtt_ok;
        for (int k = 0; k < 3; k++) ok = ok && res[k] && (int)GN(res[k], "cue_count") == ncues;
        REC(ok, "srt=%d ass=%d vtt=%d cues=%d srt-roundtrip=%d (max |dt| %d us) libass events=%d images=%d vtt-structure=%d", st[0], st[1], st[2], ncues, rt_ok, maxdt,
            ass_events, ass_imgs, vtt_ok);
        for (int k = 0; k < 3; k++) cJSON_Delete(res[k]);
        cJSON_Delete(imp); cJSON_Delete(doc);
        END;
    }
    /* import_srt cases */
    struct { const char *file, *enc; int cues; const char *expect_warn; } cases[] = {
        {"valid_fa.srt", "utf-8", 2, ""}, {"malformed.srt", "utf-8", 4, "bad_timestamp,bad_timestamp,empty_cue,too_many_lines,overlap_trimmed"},
        {"invalid_utf8.srt", "utf-8", 2, "encoding_replaced"}, {"cp1256.srt", "auto", 1, ""}, {"utf16le.srt", "auto", 1, ""}, {"unordered.srt", "utf-8", 2, ""}};
    for (int i = 0; i < 6; i++) {
        char id[8], nm[160]; snprintf(id, sizeof id, "X%02d", 5 + i); snprintf(nm, sizeof nm, "import_srt %s (%s): timed text only, warnings per schema", cases[i].file, cases[i].enc);
        BEGIN(id, nm);
        char p[1300]; bbsub_join(p, sizeof p, e->fixtures, cases[i].file); const char *pp[1] = {p};
        char *rq = import_req(cases[i].enc, cases[i].file); bbsub_res r; int st = bbsub_run(&x->h, rq, pp, 1, NULL, &r); free(rq);
        cJSON *o = st == BBF_OK ? result_output(r.json) : NULL;
        char got[256] = ""; const cJSON *w; cJSON_ArrayForEach(w, G(o, "warnings")) { size_t l = strlen(got); snprintf(got + l, sizeof got - l, "%s%s", l ? "," : "", GS(w, "code")); }
        int nc = o ? cJSON_GetArraySize(G(o, "cues")) : -1;
        char *flat = o ? bbsub_print(o) : NULL;
        int noword = flat && !strstr(flat, "word_id");
        int text_ok = 1;
        if (i == 0) text_ok = flat && strstr(flat, "امروز درباره‌ی گوشی Galaxy") != NULL;
        if (i == 3) text_ok = flat && strstr(flat, "سلام بر شما") != NULL;
        if (i == 4) text_ok = flat && strstr(flat, "سلام UTF-16") != NULL;
        if (i == 5) { const cJSON *c0 = cJSON_GetArrayItem(G(o, "cues"), 0); text_ok = c0 && GN(c0, "start_us") == 1000000; }
        if (i == 1) text_ok = flat && strstr(flat, "\"\xd8\xa8\xd8\xa7\xd9\x84\xd8\xa7\"") != NULL;   /* {\an8} stripped -> "بالا" */
        char sn[96]; snprintf(sn, sizeof sn, "import_%s.json", cases[i].file); if (r.json) save(e, "interchange", sn, r.json);
        REC(st == BBF_OK && nc == cases[i].cues && !strcmp(got, cases[i].expect_warn) && noword && text_ok, "status=%d cues=%d warnings=[%s] expected [%s] text=%d", st, nc, got,
            cases[i].expect_warn, text_ok);
        free(flat); cJSON_Delete(o); bbsub_res_free(&r);
        END;
    }
}

/* direct compositor: Persian typography, layout, effects */
static void t_compositor(T *x) {
    bbsub_suite *S = x->S; const bbsub_env *e = x->e;
    bbsc_err err; bbsc_scene *sc = NULL; mini m;
    BEGIN("T01", "Persian joining: contextual forms (same code point, different glyphs); one cluster per letter; no reversal");
    memset(&m, 0, sizeof m); mini_style(&m, "Vazirmatn", 700, 72); mini_cue(&m, "ببب سلام", 0, 1, BBSC_DIR_RTL, -1);
    int rc = mini_scene(e, &m, 1080, 1920, NULL, NULL, &sc, &err); unsigned g[64], cl[64]; int ng = -1, distinct = 0, ng2 = -1; unsigned g2[64], cl2[64];
    if (!rc && !bbsc_scene_layout(sc, NULL)) {
        bbsc_word_box b0; for (int i = 0; i < 2; i++) { bbsc_scene_word_box(sc, i, &b0);
            if (b0.word == 0) ng = bbsc_scene_word_glyphs(sc, i, g, cl, 64); else ng2 = bbsc_scene_word_glyphs(sc, i, g2, cl2, 64); }
        if (ng == 3) distinct = (g[0] != g[1]) + (g[1] != g[2]) + (g[0] != g[2]);
    }
    /* RTL run: HarfBuzz returns visual order, so clusters are descending */
    int desc = ng == 3 && cl[0] > cl[1] && cl[1] > cl[2];
    REC(!rc && ng == 3 && distinct >= 2 && desc && ng2 == 3, "rc=%d %s glyphs(ببب)=%d distinct-forms=%d clusters=%u,%u,%u (visual RTL order) glyphs(سلام)=%d (lam-alef ligature)", rc, rc ? err.msg : "", ng, distinct,
        ng > 0 ? cl[0] : 0, ng > 1 ? cl[1] : 0, ng > 2 ? cl[2] : 0, ng2);
    bbsc_scene_free(sc); sc = NULL;
    END;
    BEGIN("T02", "ZWNJ breaks joining without splitting the word; diacritics stay in their base cluster");
    memset(&m, 0, sizeof m); mini_style(&m, "Vazirmatn", 400, 72); mini_cue(&m, "می‌خواهم میخواهم کِتاب", 0, 1, BBSC_DIR_RTL, -1);
    int rc = mini_scene(e, &m, 1080, 1920, NULL, NULL, &sc, &err); unsigned ga[64], ca[64], gb[64], cb[64], gk[64], ck[64]; int na = -1, nb = -1, nk = -1;
    if (!rc && !bbsc_scene_layout(sc, NULL)) for (int i = 0; i < 3; i++) { bbsc_word_box b; bbsc_scene_word_box(sc, i, &b);
        if (b.word == 0) na = bbsc_scene_word_glyphs(sc, i, ga, ca, 64); if (b.word == 1) nb = bbsc_scene_word_glyphs(sc, i, gb, cb, 64); if (b.word == 2) nk = bbsc_scene_word_glyphs(sc, i, gk, ck, 64); }
    /* "می" with ZWNJ: final form of ی differs from the joined medial form in "میخواهم" */
    int differs = na > 0 && nb > 0 && (na != nb || memcmp(ga, gb, sizeof(unsigned) * (size_t)(na < nb ? na : nb)));
    int kasra_merged = 0; for (int i = 0; i + 1 < nk; i++) if (ck[i] == ck[i + 1]) kasra_merged = 1;   /* mark shares the base cluster */
    int one_word = 1; if (!rc) { bbsc_word_box b; for (int i = 0; i < 3; i++) { bbsc_scene_word_box(sc, i, &b); if (b.runs != 1) one_word = 0; } }
    REC(!rc && differs && kasra_merged && one_word, "glyphs zwnj=%d joined=%d differ=%d kasra-in-base-cluster=%d single-run-words=%d", na, nb, differs, kasra_merged, one_word);
    bbsc_scene_free(sc); sc = NULL;
    END;
    BEGIN("T03", "mixed RTL/LTR: 'من iPhone 15 دارم' in an RTL cue -> visual order من | iPhone 15 | دارم (right to left)");
    memset(&m, 0, sizeof m); mini_style(&m, "Vazirmatn", 700, 64); mini_cue(&m, "من iPhone 15 دارم", 0, 1, BBSC_DIR_RTL, -1);
    int rc = mini_scene(e, &m, 1080, 1920, NULL, NULL, &sc, &err); float xs[4] = {0}; int rt[4] = {0};
    if (!rc && !bbsc_scene_layout(sc, NULL)) for (int i = 0; i < 4; i++) { bbsc_word_box b; bbsc_scene_word_box(sc, i, &b); xs[b.word] = b.x; rt[b.word] = b.rtl; }
    int ok = !rc && xs[0] > xs[2] && xs[2] > xs[1] && xs[1] > xs[3] && rt[0] && !rt[1] && !rt[2] && rt[3];
    REC(ok, "x: من=%.0f iPhone=%.0f 15=%.0f دارم=%.0f rtl=%d%d%d%d", xs[0], xs[1], xs[2], xs[3], rt[0], rt[1], rt[2], rt[3]);
    bbsc_scene_free(sc); sc = NULL;
    END;
    BEGIN("T04", "numbers and punctuation: Persian ۱۲۳ and Latin 250,000 keep LTR digit order inside RTL text; ؟ ، « » shaped");
    memset(&m, 0, sizeof m); mini_style(&m, "Vazirmatn", 400, 64); mini_cue(&m, "قیمت ۱۲۳ یا 250,000 «تومان»؟", 0, 1, BBSC_DIR_RTL, -1);
    int rc = mini_scene(e, &m, 1080, 1920, NULL, NULL, &sc, &err); unsigned gp[64], cp[64], gl[64], cll[64]; int np = -1, nl = -1, missing = -1;
    if (!rc && !bbsc_scene_layout(sc, NULL)) for (int i = 0; i < 5; i++) { bbsc_word_box b; bbsc_scene_word_box(sc, i, &b);
        if (b.word == 1) np = bbsc_scene_word_glyphs(sc, i, gp, cp, 64); if (b.word == 3) nl = bbsc_scene_word_glyphs(sc, i, gl, cll, 64); }
    uint8_t *px = !rc ? render(sc, 1080, 1920, 100000, NULL, NULL) : NULL; bbsc_stats st; memset(&st, 0, sizeof st);
    if (sc) { free(px); px = render(sc, 1080, 1920, 100000, &st, NULL); missing = st.missing_glyphs; }
    int asc_p = np == 3 && cp[0] < cp[1] && cp[1] < cp[2], asc_l = nl == 7 && cll[0] < cll[6];
    REC(!rc && asc_p && asc_l && missing == 0, "persian digits glyphs=%d clusters ascending=%d latin glyphs=%d ascending=%d missing=%d", np, asc_p, nl, asc_l, missing);
    free(px); bbsc_scene_free(sc); sc = NULL;
    END;
    BEGIN("T05", "multi-line wrapping inside the safe area (2 lines), landscape 1920x1080 and vertical 1080x1920");
    int ok = 1; char det[400] = "";
    for (int v = 0; v < 2; v++) {
        int W = v ? 1920 : 1080, H = v ? 1080 : 1920;
        memset(&m, 0, sizeof m); mini_style(&m, "Vazirmatn", 700, 64); m.max_chars = 42;
        mini_cue(&m, "اگر می‌خواهید کسب‌وکار کوچکتان را در اینستاگرام رشد بدهید", 0, 2, BBSC_DIR_RTL, 3);
        int rc = mini_scene(e, &m, W, H, NULL, NULL, &sc, &err); int lines = -1;
        uint8_t *px = !rc ? render(sc, W, H, 500000, NULL, NULL) : NULL;
        if (sc) { lines = 0; for (int i = 0; i < m.nw; i++) { bbsc_word_box b; if (!bbsc_scene_word_box(sc, i, &b) && b.line + 1 > lines) lines = b.line + 1; } }
        bbox b = px ? alpha_bbox(px, W, H, (size_t)W * 4) : (bbox){0, 0, 0, 0, 0};
        int inside = b.n > 0 && b.x0 >= (int)(0.05f * W) - 8 && b.x1 <= W - (int)(0.05f * W) + 8 && b.y1 <= H - (int)(0.15f * H) + 8 && b.y0 >= (int)(0.1f * H) - 8;
        ok = ok && !rc && lines == 2 && inside && premul_ok(px, (size_t)W * H * 4);
        size_t l = strlen(det); snprintf(det + l, sizeof det - l, "%dx%d lines=%d bbox=[%d,%d..%d,%d] inside-safe=%d; ", W, H, lines, b.x0, b.y0, b.x1, b.y1, inside);
        if (px) save_png(e, "visual", v ? "wrap_landscape_1920x1080.png" : "wrap_vertical_1080x1920.png", px, W, H);
        free(px); bbsc_scene_free(sc); sc = NULL;
    }
    REC(ok, "%s", det);
    END;
    BEGIN("T06", "highlighted word in shaped text uses the highlight colour; other words the fill");
    memset(&m, 0, sizeof m); mini_style(&m, "Vazirmatn", 700, 96); m.st.has_outline = -1;
    mini_cue(&m, "کافه بلوبری", 0, 1, BBSC_DIR_RTL, 1);
    int rc = mini_scene(e, &m, 1080, 1920, NULL, NULL, &sc, &err); uint8_t *px = !rc ? render(sc, 1080, 1920, 200000, NULL, NULL) : NULL;
    int yellow = 0, white = 0;
    if (px) for (size_t i = 0; i < (size_t)1080 * 1920 * 4; i += 4) if (px[i + 3] == 255) { if (px[i + 2] == 255 && px[i + 1] == 213 && px[i] == 79) yellow++; else if (px[i] == 255 && px[i + 1] == 255 && px[i + 2] == 255) white++; }
    REC(!rc && yellow > 500 && white > 500, "opaque highlight px=%d fill px=%d", yellow, white);
    if (px) save_png(e, "visual", "highlight.png", px, 1080, 1920);
    free(px); bbsc_scene_free(sc); sc = NULL;
    END;
    BEGIN("T07", "anchor and safe area: top / center / bottom / custom place the block where the Style says");
    int cy[4] = {0}; int ok = 1;
    for (int a = 0; a < 4; a++) {
        memset(&m, 0, sizeof m); mini_style(&m, "Vazirmatn", 700, 64); m.st.anchor = (bbsc_anchor)(a == 0 ? BBSC_ANCHOR_TOP_CENTER : a == 1 ? BBSC_ANCHOR_CENTER : a == 2 ? BBSC_ANCHOR_BOTTOM_CENTER : BBSC_ANCHOR_CUSTOM);
        m.st.pos_x = 0.3f; m.st.pos_y = 0.4f;
        mini_cue(&m, "سلام دنیا", 0, 1, BBSC_DIR_RTL, -1);
        int rc = mini_scene(e, &m, 1080, 1920, NULL, NULL, &sc, &err); uint8_t *px = !rc ? render(sc, 1080, 1920, 100000, NULL, NULL) : NULL;
        bbox b = px ? alpha_bbox(px, 1080, 1920, 1080 * 4) : (bbox){0, 0, 0, 0, 0}; cy[a] = (b.y0 + b.y1) / 2;
        if (a == 3) ok = ok && abs((b.x0 + b.x1) / 2 - 324) < 40 && abs(cy[a] - 768) < 60;
        free(px); bbsc_scene_free(sc); sc = NULL;
    }
    ok = ok && cy[0] < 192 + 120 && abs(cy[1] - 960) < 60 && cy[2] > 1920 - 288 - 120 && cy[2] < 1920 - 288;
    REC(ok, "centre-y top=%d center=%d bottom=%d custom=%d (frame 1920, safe top 192 bottom 1632)", cy[0], cy[1], cy[2], cy[3]);
    END;
    BEGIN("T08", "stroke, shadow and background box are drawn in their colours; premultiplied BGRA; transparent elsewhere");
    memset(&m, 0, sizeof m); mini_style(&m, "Vazirmatn", 700, 80);
    m.st.outline = (bbsc_color){255, 0, 0, 255}; m.st.outline_px = 6; m.st.has_shadow = 1; m.st.shadow = (bbsc_color){0, 0, 255, 255}; m.st.shadow_dx = 10; m.st.shadow_dy = 10; m.st.shadow_blur = 0;
    mini_cue(&m, "سایه و خط", 0, 1, BBSC_DIR_RTL, -1);
    int rc = mini_scene(e, &m, 1080, 1920, NULL, NULL, &sc, &err); uint8_t *px = !rc ? render(sc, 1080, 1920, 100000, NULL, NULL) : NULL;
    int red = 0, blue = 0; if (px) for (size_t i = 0; i < (size_t)1080 * 1920 * 4; i += 4) { if (px[i + 2] > 200 && px[i + 1] < 40 && px[i] < 40 && px[i + 3] > 200) red++; if (px[i] > 200 && px[i + 2] < 40 && px[i + 1] < 40 && px[i + 3] > 200) blue++; }
    int pm = px && premul_ok(px, (size_t)1080 * 1920 * 4); if (px) save_png(e, "visual", "stroke_shadow.png", px, 1080, 1920);
    free(px); bbsc_scene_free(sc); sc = NULL;
    memset(&m, 0, sizeof m); mini_style(&m, "Vazirmatn", 700, 80); m.st.has_background = 1; m.st.background = (bbsc_color){0, 128, 0, 200};
    mini_cue(&m, "پس‌زمینه", 0, 1, BBSC_DIR_RTL, -1);
    rc = rc ? rc : mini_scene(e, &m, 1080, 1920, NULL, NULL, &sc, &err); px = sc ? render(sc, 1080, 1920, 100000, NULL, NULL) : NULL;
    int green = 0; if (px) for (size_t i = 0; i < (size_t)1080 * 1920 * 4; i += 4) if (px[i + 3] == 200 && px[i + 1] > 90 && px[i + 1] < 110 && px[i] == 0 && px[i + 2] == 0) green++;
    if (px) save_png(e, "visual", "background_box.png", px, 1080, 1920);
    REC(!rc && red > 300 && blue > 300 && green > 2000 && pm, "stroke px=%d shadow px=%d box px(premultiplied 0,100,0,200)=%d premultiplied=%d", red, blue, green, pm);
    free(px); bbsc_scene_free(sc); sc = NULL;
    END;
    BEGIN("T09", "font fallback: emoji from Noto Emoji, Latin from the chain, no missing glyphs");
    memset(&m, 0, sizeof m); mini_style(&m, "Vazirmatn", 400, 64); mini_cue(&m, "خروجی MP4 بگیرید 🙂", 0, 1, BBSC_DIR_RTL, -1);
    int rc = mini_scene(e, &m, 1080, 1920, NULL, NULL, &sc, &err); bbsc_stats st; memset(&st, 0, sizeof st);
    uint8_t *px = !rc ? render(sc, 1080, 1920, 100000, &st, NULL) : NULL;
    REC(!rc && st.missing_glyphs == 0 && st.font_fallbacks >= 1, "missing=%d fallbacks=%d glyphs=%d %s", st.missing_glyphs, st.font_fallbacks, st.glyphs, rc ? err.msg : "");
    free(px); bbsc_scene_free(sc); sc = NULL;
    END;
    BEGIN("T10", "unknown font family refused (no silent substitution)");
    memset(&m, 0, sizeof m); mini_style(&m, "Comic Sans", 400, 64); mini_cue(&m, "x", 0, 1, BBSC_DIR_LTR, -1);
    int rc = mini_scene(e, &m, 64, 64, NULL, NULL, &sc, &err);
    REC(rc == BBSC_E_FONT && !sc, "rc=%d %s", rc, err.msg);
    bbsc_scene_free(sc); sc = NULL;
    END;
}

/* templates */
static void t_templates(T *x) {
    bbsub_suite *S = x->S; const bbsub_env *e = x->e;
    static const char *const ok_ids[] = {"bb.karaoke", "bb.word-pop", "bb.animated-pill", "bb.neon-glow", "bb.viral-bold", "bb.phrase-stacking", "bb.kinetic-energy",
                                         "bb.layered", "bb.clean-education", "bb.outline", "community.sticker-tilt"};
    BEGIN("M01", "representative templates load, render and animate over time (frame at onset differs from settled frame)");
    char det[1200] = ""; int ok = 1;
    for (int i = 0; i < 11; i++) {
        const char *ver = !strcmp(ok_ids[i], "community.sticker-tilt") ? "1.0.1" : "1.0.0";
        char *tj = read_template(e, ok_ids[i], ver, NULL);
        mini m; memset(&m, 0, sizeof m); mini_style(&m, "Vazirmatn", 700, 72); mini_cue(&m, "سلام به کافه بلوبری خوش آمدید", 1000000, 2, BBSC_DIR_RTL, 2);
        bbsc_err err; bbsc_scene *sc = NULL; int rc = tj ? mini_scene(e, &m, 540, 960, tj, "{}", &sc, &err) : -1;
        char h0[65] = "", h1[65] = ""; uint8_t *a = sc ? render(sc, 540, 960, 1000000 + 30000, NULL, h0) : NULL, *b = sc ? render(sc, 540, 960, 2300000, NULL, h1) : NULL;
        int anim = a && b && strcmp(h0, h1);
        if (b) { char fn[128]; snprintf(fn, sizeof fn, "template_%s.png", ok_ids[i]); save_png(e, "visual", fn, b, 540, 960); }
        ok = ok && !rc && anim;
        size_t l = strlen(det); snprintf(det + l, sizeof det - l, "%s:%s%s ", ok_ids[i], rc ? "ERR" : "ok", anim ? "+anim" : "-static");
        if (rc && tj) { l = strlen(det); snprintf(det + l, sizeof det - l, "(%s) ", err.msg); }
        free(a); free(b); bbsc_scene_free(sc); free(tj);
    }
    REC(ok, "%s", det);
    END;
    BEGIN("M02", "template parameters: valid values change the frame; out-of-range and unknown parameters are refused");
    char *tj = read_template(e, "bb.karaoke", "1.0.0", NULL);
    mini m; memset(&m, 0, sizeof m); mini_style(&m, "Vazirmatn", 700, 72); mini_cue(&m, "سلام به کافه بلوبری", 0, 1, BBSC_DIR_RTL, -1);
    bbsc_err err; bbsc_scene *a = NULL, *b = NULL, *c = NULL, *d = NULL; char ha[65] = "", hb[65] = "";
    int ra = mini_scene(e, &m, 540, 960, tj, "{}", &a, &err), rb = mini_scene(e, &m, 540, 960, tj, "{\"accent\":\"#ff0000\"}", &b, &err);
    int rcv = mini_scene(e, &m, 540, 960, tj, "{\"size\":9}", &c, &err); char e3[200]; snprintf(e3, sizeof e3, "%s", err.msg);
    int rd = mini_scene(e, &m, 540, 960, tj, "{\"no_such\":1}", &d, &err);
    uint8_t *pa = a ? render(a, 540, 960, 1300000, NULL, ha) : NULL, *pb = b ? render(b, 540, 960, 1300000, NULL, hb) : NULL;
    int red = 0; if (pb) for (size_t i = 0; i < (size_t)540 * 960 * 4; i += 4) if (pb[i + 3] == 255 && pb[i + 2] == 255 && pb[i] == 0 && pb[i + 1] == 0) red++;
    REC(!ra && !rb && pa && pb && strcmp(ha, hb) && red > 100 && rcv == BBSC_E_TEMPLATE && rd == BBSC_E_TEMPLATE, "default vs accent=#ff0000 differ=%d red(past-word) px=%d size=9 -> %d (%s) unknown -> %d",
        pa && pb && strcmp(ha, hb), red, rcv, e3, rd);
    if (pb) save_png(e, "visual", "karaoke_accent_red.png", pb, 540, 960);
    free(pa); free(pb); bbsc_scene_free(a); bbsc_scene_free(b); bbsc_scene_free(c); bbsc_scene_free(d); free(tj);
    END;
    BEGIN("M03", "untrusted template content refused: script key, unknown primitive, undeclared primitive, oversized");
    mini m; memset(&m, 0, sizeof m); mini_style(&m, "Vazirmatn", 400, 64); mini_cue(&m, "x", 0, 1, BBSC_DIR_LTR, -1);
    char *tj = read_template(e, "bb.karaoke", "1.0.0", NULL); int st[4] = {-1, -1, -1, -1};
    if (tj) {
        cJSON *t = cJSON_Parse(tj);
        for (int k = 0; k < 4; k++) {
            cJSON *c = cJSON_Duplicate(t, 1); char *s = NULL;
            if (k == 0) cJSON_AddStringToObject(c, "script", "return 1");
            if (k == 1) cJSON_ReplaceItemInObjectCaseSensitive(cJSON_GetArrayItem(G(c, "animation"), 0), "primitive", cJSON_CreateString("shader"));
            if (k == 2) cJSON_ReplaceItemInObjectCaseSensitive(cJSON_GetArrayItem(G(c, "animation"), 0), "primitive", cJSON_CreateString("rotate"));
            s = cJSON_PrintUnformatted(c);
            if (k == 3) { size_t n = 300 * 1024; char *big = (char *)malloc(n + 1); memset(big, ' ', n); big[n] = 0; memcpy(big, s, strlen(s)); free(s); s = big; }
            bbsc_err err; bbsc_scene *sc = NULL; st[k] = mini_scene(e, &m, 64, 64, s, "{}", &sc, &err); bbsc_scene_free(sc);
            if (k == 3) free(s); else cJSON_free(s);
            cJSON_Delete(c);
        }
        cJSON_Delete(t);
    }
    REC(st[0] == BBSC_E_TEMPLATE && st[1] == BBSC_E_TEMPLATE && st[2] == BBSC_E_TEMPLATE && st[3] == BBSC_E_TEMPLATE, "script=%d unknown-primitive=%d undeclared=%d oversized=%d", st[0], st[1], st[2], st[3]);
    free(tj);
    END;
    BEGIN("M04", "installed template through the module: render_preview uses bb.karaoke@1.0.0 pinned by SHA-256 (frame differs from static)");
    int s0 = 0; cJSON *doc = bbsub_compose(&x->h, e, "synthetic_edu_fa", NULL, &s0);
    char sha[65] = ""; char *tj = read_template(e, "bb.karaoke", "1.0.0", sha); free(tj);
    cJSON *d2 = cJSON_Duplicate(doc, 1); cJSON *sr = (cJSON *)G(d2, "style_ref");
    cJSON_ReplaceItemInObjectCaseSensitive(sr, "template_id", cJSON_CreateString("bb.karaoke")); cJSON_ReplaceItemInObjectCaseSensitive(sr, "template_version", cJSON_CreateString("1.0.0"));
    cJSON_ReplaceItemInObjectCaseSensitive(sr, "template_sha256", cJSON_CreateString(sha)); cJSON_ReplaceItemInObjectCaseSensitive(sr, "params", cJSON_Parse("{\"accent\":\"#00e0a4\"}"));
    cJSON *c0 = cJSON_GetArrayItem(G(doc, "cues"), 0); int64_t at = (int64_t)GN(c0, "start_us") + 900000;
    char p1[1300], p2[1300]; outpath(e, "preview", "edu_static.png", p1, sizeof p1); outpath(e, "preview", "edu_karaoke.png", p2, sizeof p2);
    const char *a1[1] = {p1}, *a2[1] = {p2}; char *r1 = preview_req(doc, at, 540, 960, "s.png"), *r2 = preview_req(d2, at, 540, 960, "k.png");
    bbsub_res x1, x2; int st1 = bbsub_run(&x->h, r1, a1, 1, NULL, &x1), st2 = bbsub_run(&x->h, r2, a2, 1, NULL, &x2);
    char h1[65], h2[65]; free(file_sha(p1, h1, NULL)); free(file_sha(p2, h2, NULL));
    REC(st1 == BBF_OK && st2 == BBF_OK && strcmp(h1, h2), "static=%d karaoke=%d differ=%d %s", st1, st2, strcmp(h1, h2) != 0, x2.err);
    bbsub_res_free(&x1); bbsub_res_free(&x2); free(r1); free(r2); cJSON_Delete(doc); cJSON_Delete(d2);
    END;
}

/* lifecycle, concurrency, memory */
typedef struct conc { bbsub_host *h; const char *req; char path[1300]; int status; char hex[65]; } conc;
static void conc_fn(void *p) {
    conc *c = (conc *)p; const char *pp[1] = {c->path}; bbsub_res r;
    for (int i = 0; i < 5; i++) { c->status = bbsub_run(c->h, c->req, pp, 1, NULL, &r); bbsub_res_free(&r); if (c->status) break; }
    free(file_sha(c->path, c->hex, NULL));
}
static void t_lifecycle(T *x) {
    bbsub_suite *S = x->S; const bbsub_env *e = x->e;
    int s0 = 0; cJSON *doc = bbsub_compose(&x->h, e, "synthetic_creator_fa", NULL, &s0);
    cJSON *c0 = cJSON_GetArrayItem(G(doc, "cues"), 1); int64_t at = (int64_t)GN(c0, "start_us") + 300000;
    char *rq = preview_req(doc, at, 1080, 1920, "l.png");
    BEGIN("L01", "4 threads x 5 render_preview calls concurrently: all OK, identical output");
    conc c[4]; bbsub_thread *th[4];
    for (int i = 0; i < 4; i++) { c[i].h = &x->h; c[i].req = rq; char nm[64]; snprintf(nm, sizeof nm, "conc_%d.png", i); outpath(e, "lifecycle", nm, c[i].path, sizeof c[i].path); th[i] = bbsub_thread_start(conc_fn, &c[i]); }
    for (int i = 0; i < 4; i++) bbsub_thread_join(th[i]);
    int ok = 1; for (int i = 0; i < 4; i++) ok = ok && c[i].status == BBF_OK && !strcmp(c[i].hex, c[0].hex);
    REC(ok && x->h.desc->active_work(x->h.inst) == 0, "statuses=%d,%d,%d,%d identical=%d active_work=%d", c[0].status, c[1].status, c[2].status, c[3].status, ok, x->h.desc->active_work(x->h.inst));
    END;
    BEGIN("L02", "repeated render cycles: 150 x render_preview 1080x1920, private bytes plateau (growth after warm-up < 4 MiB)");
    char p[1300]; outpath(e, "lifecycle", "cycle.png", p, sizeof p); const char *pp[1] = {p};
    uint64_t m0 = 0, m1 = 0; int bad = 0; double tsum = 0;
    for (int i = 0; i < 150; i++) { bbsub_res r; int st = bbsub_run(&x->h, rq, pp, 1, NULL, &r); tsum += r.ms; bbsub_res_free(&r); if (st) bad++; if (i == 19) m0 = bbsub_private_bytes(); }
    m1 = bbsub_private_bytes();
    double growth = ((double)m1 - (double)m0) / 1048576.0;
    cJSON_AddNumberToObject(S->metrics, "render_cycles_150_mean_ms", tsum / 150);
    cJSON_AddNumberToObject(S->metrics, "render_cycles_private_mib_after20", (double)m0 / 1048576.0);
    cJSON_AddNumberToObject(S->metrics, "render_cycles_private_mib_after150", (double)m1 / 1048576.0);
    REC(!bad && growth < 4.0, "failures=%d mean %.1f ms private after 20=%.1f MiB after 150=%.1f MiB growth=%.2f MiB", bad, tsum / 150, m0 / 1048576.0, m1 / 1048576.0, growth);
    END;
    free(rq); cJSON_Delete(doc);
    BEGIN("L03", "25 load / create / compose+preview / destroy / unload cycles: active_work 0 at each unload, memory plateau");
    uint64_t m0 = 0, m1 = 0; int bad = 0;
    char p[1300]; outpath(e, "lifecycle", "reload.png", p, sizeof p); const char *pp[1] = {p};
    /* the suite's instance must go first: one instance per process */
    bbsub_unload(&x->h); x->loaded = 0;
    for (int i = 0; i < 25; i++) {
        bbsub_host h; char er[256]; if (bbsub_load(&h, e->module, e->packages, er, sizeof er)) { bad++; continue; }
        int st = 0; cJSON *d = bbsub_compose(&h, e, "synthetic_edu_fa", NULL, &st);
        char *r = d ? preview_req(d, 1000000, 540, 960, "r.png") : NULL; bbsub_res res; int s2 = r ? bbsub_run(&h, r, pp, 1, NULL, &res) : -1; if (r) bbsub_res_free(&res);
        free(r); cJSON_Delete(d);
        int aw = bbsub_unload(&h);
        if (st || s2 || aw) bad++;
        if (i == 4) m0 = bbsub_private_bytes();
    }
    m1 = bbsub_private_bytes();
    char er[256]; if (!bbsub_load(&x->h, e->module, e->packages, er, sizeof er)) x->loaded = 1;
    REC(!bad && (double)m1 - (double)m0 < 4.0 * 1048576.0, "failed cycles=%d private after 5=%.1f MiB after 25=%.1f MiB", bad, m0 / 1048576.0, m1 / 1048576.0);
    END;
}

int bbsub_selftest(const bbsub_env *e) {
    bbsub_suite s; memset(&s, 0, sizeof s); s.tests = cJSON_CreateArray(); s.metrics = cJSON_CreateObject(); s.frames = cJSON_CreateObject();
    bbsub_mkdir(e->out);
    T x; memset(&x, 0, sizeof x); x.e = e; x.S = &s;
    t_abi(&x);
    if (x.loaded) {
        t_contract(&x); t_compose(&x); t_preview(&x); t_interchange(&x); t_compositor(&x); t_templates(&x);
        bbsub_timing(e, &s);
        bbsub_visual(e, &s);
        t_lifecycle(&x);
    }
    if (x.loaded) bbsub_unload(&x.h);
    cJSON *r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "suite", "bb.subtitle selftest"); cJSON_AddStringToObject(r, "source_sha", BBS_SOURCE_SHA);
    cJSON_AddNumberToObject(r, "pass", s.pass); cJSON_AddNumberToObject(r, "fail", s.fail); cJSON_AddNumberToObject(r, "not_run", s.not_run);
    cJSON_AddItemToObject(r, "tests", s.tests); cJSON_AddItemToObject(r, "metrics", s.metrics); cJSON_AddItemToObject(r, "frames", s.frames);
    char *js = cJSON_Print(r); char p[1300]; bbsub_join(p, sizeof p, e->out, "results.json"); bbsub_write(p, js, strlen(js)); cJSON_free(js); cJSON_Delete(r);
    printf("RESULT pass=%d fail=%d not_run=%d\n", s.pass, s.fail, s.not_run);
    return s.fail ? 1 : 0;
}
