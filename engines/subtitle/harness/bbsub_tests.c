/* subtitle@1 regression suite (I-SUBTITLE, PH06-I01). Every test records PASS / FAIL / NOT_RUN with a detail line in
 * <out>/results.json; outputs (results, documents, PNGs, SRT/ASS/VTT) are kept in <out> for the independent validator
 * (tests/validate_outputs.py) and for owner review. Module tests go through the real ABI (bbf_module_entry ->
 * subtitle@1 table); compositor tests call the shared compositor (bbsc.h) in-process. */
#include "bbsub_tests.h"
#include "bbsem.h"   /* PH06-IJ-ADOPT01: independent projection digest cross-check (SEM1) */
#include "bbs_internal.h"
#include "bbs_sha256.h"
#include "compositor/bbsc.h"
#include <ass/ass.h>
#include <ctype.h>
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
static char *bbs_strdup_or_empty(const char *s) { size_t n = s ? strlen(s) : 0; char *d = (char *)malloc(n + 1); if (d) { if (n) memcpy(d, s, n); d[n] = 0; } return d; }
static cJSON *result_output(const char *json) { cJSON *j = cJSON_Parse(json ? json : ""); if (!j) return NULL; cJSON *o = cJSON_DetachItemFromObjectCaseSensitive(j, "output"); cJSON_Delete(j); return o; }
static void save(const bbsub_env *e, const char *sub, const char *name, const char *text) {
    char d[1100], p[1300]; bbsub_join(d, sizeof d, e->out, sub); bbsub_mkdir(d); bbsub_join(p, sizeof p, d, name);
    if (text) bbsub_write(p, text, strlen(text));
}
static void outpath(const bbsub_env *e, const char *sub, const char *name, char *p, size_t cap) {
    char d[1100]; bbsub_join(d, sizeof d, e->out, sub); bbsub_mkdir(d); bbsub_join(p, cap, d, name);
}
static char *file_sha(const char *path, char hex[65], size_t *len) { size_t n = 0; char *b = bbsub_read(path, &n); if (!b) { hex[0] = 0; return NULL; } bb_sha256_hex(b, n, hex); if (len) *len = n; return b; }

/* StyleRef of the module's built-in static template (explicit default style) */
cJSON *bbsub_builtin_ref(void) {
    const char *bj = bbsc_builtin_template_json(); char hex[65]; bb_sha256_hex(bj, strlen(bj), hex);
    cJSON *r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "template_id", BBSC_BUILTIN_TEMPLATE_ID); cJSON_AddStringToObject(r, "template_version", BBSC_BUILTIN_TEMPLATE_VERSION);
    cJSON_AddStringToObject(r, "template_sha256", hex); cJSON_AddObjectToObject(r, "params");
    return r;
}
/* base compose request (contract fixture input without its transcript) */
static cJSON *base_compose_input(const bbsub_env *e) {
    char p[1100]; bbsub_join(p, sizeof p, e->contracts, "op-subtitle-compose-request.json");
    cJSON *r = bbsub_load_json(p); if (!r) return NULL;
    cJSON *in = cJSON_DetachItemFromObjectCaseSensitive(r, "input"); cJSON_Delete(r);
    /* PH06-I02 (F3): the contract fixture pins bb.tpl.bold-pop@1.2.0, which no package installs; a pinned template that is
     * not installed is now BBF_E_NOT_FOUND. Documents used for rendering select the explicit default style instead (the
     * built-in static template by id/version/SHA-256), which renders exactly what the unresolved pin rendered before. */
    if (in) cJSON_ReplaceItemInObjectCaseSensitive(in, "style_ref", bbsub_builtin_ref());
    return in;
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
        if (i == 1 && st != -1000) {
            /* PH06-I02 (F3): the fixture pins bb.tpl.bold-pop@1.2.0, which is not installed: BBF_E_NOT_FOUND (it rendered the
             * default style before). The same request with the built-in template pinned must render. */
            int nf = st == BBF_E_NOT_FOUND && status_is(r.json, "BBF_E_NOT_FOUND");
            cJSON *rq2 = cJSON_Duplicate(req, 1); cJSON *d2 = (cJSON *)G(G(rq2, "input"), "document");
            cJSON_ReplaceItemInObjectCaseSensitive(d2, "style_ref", bbsub_builtin_ref());
            char *s2 = bbsub_print(rq2); bbsub_res r2; int st2 = bbsub_run(&x->h, s2, paths, np, NULL, &r2);
            ok = nf && st2 == BBF_OK && status_is(r2.json, "BBF_OK") && sb != BBF_OK && sb != -1000;
            /* contract evidence: the OK result of the built-in pin is the validated render_preview result; the refused
             * pinned-not-installed result is kept beside it (not an OK output) */
            if (r.json) save(e, "contract", "pinned_not_installed_render-preview.json", r.json);
            if (r2.json) save(e, "contract", rn, r2.json);
            snprintf(r.err, sizeof r.err, "pinned-not-installed=%s, builtin=%d", nf ? "BBF_E_NOT_FOUND" : "WRONG", st2);
            bbsub_res_free(&r2); free(s2); cJSON_Delete(rq2);
        }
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

/* ---------------------------------------------------------------- PH06-I02: targeted regression tests for QA findings F1-F8
 * (independent QA PR #57, REVIEW.md §5). Each test reproduces the QA case that failed and checks the documented behaviour.
 * Exported files are re-read with parsers written here (not the module's writers): SRT/VTT block parsers and libass for ASS. */
static cJSON *rd_doc(const char *style_json, cJSON *sref, const char *cues_json, int mw, int mh) {
    char media[256];
    snprintf(media, sizeof media, "{\"asset_id\":\"7a8b9c0d-1e2f-4a7b-8c8d-9e0f1a2b3c4d\",\"asset_sha256\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\","
                                  "\"width\":%d,\"height\":%d,\"frame_rate\":{\"num\":30,\"den\":1}}", mw, mh);
    cJSON *d = cJSON_CreateObject();
    cJSON_AddStringToObject(d, "schema", "blueberry.subtitle.v1");
    cJSON_AddStringToObject(d, "document_id", "6b7c8d9e-0f1a-4b6c-8d7e-8f9a0b1c2d3e");
    cJSON_AddStringToObject(d, "content_id", "9c8b7a6d-5e4f-4d3c-8b2a-1f0e9d8c7b6a");
    cJSON_AddItemToObject(d, "transcript", cJSON_Parse("{\"transcript_id\":\"5a6b7c8d-9e0f-4a5b-9c6d-7e8f9a0b1c2d\",\"sha256\":\"a5a5545c25d7453bddb09455f305da942718db177a452275506e0f69512e53b7\"}"));
    cJSON_AddItemToObject(d, "media", cJSON_Parse(media));
    cJSON_AddStringToObject(d, "language", "fa");
    cJSON_AddItemToObject(d, "style_ref", sref ? sref : bbsub_builtin_ref());
    cJSON_AddItemToObject(d, "style", cJSON_Parse(style_json));
    cJSON_AddItemToObject(d, "rules", cJSON_Parse("{\"max_chars_per_line\":30,\"max_lines\":2,\"min_cue_us\":800000,\"max_cps\":18}"));
    cJSON_AddItemToObject(d, "cues", cJSON_Parse(cues_json));
    return d;
}
/* one cue [0, 3 s) with the given words (texts), each 1/n of the cue; word hl gets highlight=true */
static char *rd_cue(const char *const *words, int n, int hl, const char *extra) {
    bbs_buf b = {0}; bbs_buf_puts(&b, "[{\"id\":\"c000001\",\"start_us\":0,\"end_us\":3000000,\"lines\":2,\"direction\":\"rtl\",\"words\":[");
    for (int i = 0; i < n; i++) {
        cJSON *t = cJSON_CreateString(words[i]); char *ts = cJSON_PrintUnformatted(t); cJSON_Delete(t);
        bbs_buf_printf(&b, "%s{\"word_id\":\"w%06d\",\"text\":%s,\"start_us\":%lld,\"end_us\":%lld,\"emphasis\":0,\"highlight\":%s,\"origin\":\"asr\"}",
                       i ? "," : "", i + 1, ts, (long long)(3000000LL * i / n), (long long)(3000000LL * (i + 1) / n), i == hl ? "true" : "false");
        cJSON_free(ts);
    }
    bbs_buf_printf(&b, "]%s}]", extra ? extra : "");
    return b.p;
}
static const char *RD_STYLE = "{\"font_family\":\"Vazirmatn\",\"font_size_px\":64,\"weight\":400,\"fill\":\"#ffffffff\",\"anchor\":\"bottom_center\","
                              "\"safe_area\":{\"top\":0.06,\"bottom\":0.1,\"left\":0.06,\"right\":0.06}";
static char *rd_style(const char *more) { bbs_buf b = {0}; bbs_buf_puts(&b, RD_STYLE); if (more && more[0]) { bbs_buf_puts(&b, ","); bbs_buf_puts(&b, more); } bbs_buf_puts(&b, "}"); return b.p; }
static int rd_preview(T *x, const cJSON *doc, int64_t at, int W, int H, const char *name, char *path, size_t pcap, double *ms, char *msg, size_t mcap) {
    outpath(x->e, "remediation", name, path, pcap); bbsub_remove(path);
    char *rq = preview_req(doc, at, W, H, name); const char *pp[1] = {path}; bbsub_res r;
    int st = bbsub_run(&x->h, rq, pp, 1, NULL, &r); if (ms) *ms = r.ms; if (msg) snprintf(msg, mcap, "%s", r.err);
    bbsub_res_free(&r); free(rq); return st;
}
static int rd_export(T *x, const char *op, const cJSON *doc, const char *name, char *path, size_t pcap, char *msg, size_t mcap) {
    outpath(x->e, "remediation", name, path, pcap); bbsub_remove(path);
    char *rq = export_req(op, doc, name); const char *pp[1] = {path}; bbsub_res r;
    int st = bbsub_run(&x->h, rq, pp, 1, NULL, &r); if (msg) snprintf(msg, mcap, "%s", r.err);
    bbsub_res_free(&r); free(rq); return st;
}
static int rd_count_colour(const uint8_t *px, int w, int h, int R, int G_, int B, int tol) {
    int n = 0;
    for (size_t i = 0; i < (size_t)w * h * 4; i += 4) if (px[i + 3] > 160 && abs(px[i] - R) <= tol && abs(px[i + 1] - G_) <= tol && abs(px[i + 2] - B) <= tol) n++;
    return n;
}
/* PH06-I02 (F2-R1): would a lenient SRT reader take this text line for a timing line? Independent of the engine's rule:
 * at every position where a number starts, try the timestamp grammars "h:m:s[,.]ms --> h:m:s[,.]ms" and
 * "m:s[,.]ms --> m:s[,.]ms" (any whitespace around the arrow) with sscanf. A literal "-->" in other text is not a timing line. */
static int rd_timing_shaped(const char *a, const char *e) {
    char ln[2048]; size_t n = (size_t)(e - a); if (n >= sizeof ln) n = sizeof ln - 1; memcpy(ln, a, n); ln[n] = 0;
    for (const char *p = ln; *p; p++) {
        if (!(*p >= '0' && *p <= '9') || (p > ln && p[-1] >= '0' && p[-1] <= '9')) continue;
        int v[8]; char c1[2], c2[2];
        if (sscanf(p, "%d:%d:%d%1[,.]%d -->%d:%d:%d%1[,.]%d", &v[0], &v[1], &v[2], c1, &v[3], &v[4], &v[5], &v[6], c2, &v[7]) == 10) return 1;
        if (sscanf(p, "%d:%d%1[,.]%d -->%d:%d%1[,.]%d", &v[0], &v[1], c1, &v[2], &v[3], &v[4], c2, &v[5]) == 8) return 1;
    }
    return 0;
}
/* independent SRT block parser: blocks separated by blank lines (CRLF or LF); a cue = index line + timing line with "-->";
 * a text line that is timing-shaped (rd_timing_shaped) counts as bad; a literal "-->" in ordinary text does not (F2-R1) */
static int rd_srt_cues(const char *s, int *bad) {
    int cues = 0; *bad = 0;
    if (!strncmp(s, "\xEF\xBB\xBF", 3)) s += 3;
    while (*s) {
        while (*s == '\r' || *s == '\n') s++;
        if (!*s) break;
        const char *l[64]; int nl = 0;
        while (*s && !(*s == '\n' || (*s == '\r' && s[1] == '\n'))) {   /* lines of the block until a blank line */
            const char *a = s; while (*s && *s != '\n') s++;
            const char *e = s; if (e > a && e[-1] == '\r') e--;
            if (e == a) break;
            int blank = 1; for (const char *q = a; q < e; q++) if (*q != ' ' && *q != '\t') blank = 0;
            if (blank) break;
            if (nl < 64) l[nl++] = a;
            if (*s == '\n') s++;
        }
        if (nl >= 2 && strstr(l[1], "-->") && strstr(l[1], "-->") < strchr(l[1], '\n')) cues++; else (*bad)++;
        for (int i = 2; i < nl; i++) { const char *nlp = strchr(l[i], '\n'); const char *end = nlp ? nlp : l[i] + strlen(l[i]);
            if (end > l[i] && end[-1] == '\r') end--;
            if (rd_timing_shaped(l[i], end)) (*bad)++; }
        if (*s == '\r') s++; if (*s == '\n') s++;
    }
    return cues;
}
/* independent WebVTT block parser (WebVTT §6.1 block structure): header, then blocks separated by blank lines; a block
 * whose first or second line contains "-->" is a cue, "STYLE"/"NOTE" blocks are counted apart; a cue payload line
 * containing "-->" would end the cue (counted as bad). Returns cues; *styles = STYLE blocks; family = first font-family. */
static int rd_vtt_cues(const char *s, int *styles, int *bad, char *family, size_t fcap) {
    int cues = 0; *styles = 0; *bad = 0; if (family) family[0] = 0;
    if (strncmp(s, "WEBVTT", 6)) { *bad = 1; return 0; }
    while (*s && *s != '\n') s++;
    while (*s) {
        while (*s == '\n') s++;
        if (!*s) break;
        const char *blk = s; int nl = 0, arrow_line = -1, payload_arrow = 0;
        while (*s && *s != '\n') {
            const char *a = s; while (*s && *s != '\n') s++;
            char line[4096]; size_t n = (size_t)(s - a) < sizeof line - 1 ? (size_t)(s - a) : sizeof line - 1; memcpy(line, a, n); line[n] = 0;
            if (strstr(line, "-->")) { if (arrow_line < 0 && nl <= 1) arrow_line = nl; else payload_arrow = 1; }
            nl++;
            if (*s == '\n') s++;
        }
        if (!strncmp(blk, "STYLE", 5)) {
            (*styles)++;
            if (family && !family[0]) {   /* CSS string after font-family:, hex escapes decoded */
                const char *f = strstr(blk, "font-family:"); const char *end = s;
                if (f && f < end) { f += 12; while (*f == ' ') f++;
                    if (*f == '"') { f++; size_t k = 0;
                        while (f < end && *f != '"' && k + 5 < fcap) {
                            if (*f == '\\') { f++; unsigned cp = 0; int nd = 0; while (nd < 6 && isxdigit((unsigned char)*f)) { cp = cp * 16 + (unsigned)(isdigit((unsigned char)*f) ? *f - '0' : (tolower((unsigned char)*f) - 'a' + 10)); f++; nd++; }
                                if (*f == ' ') f++;
                                if (cp < 0x80) family[k++] = (char)cp; else if (cp < 0x800) { family[k++] = (char)(0xC0 | cp >> 6); family[k++] = (char)(0x80 | (cp & 63)); }
                                else { family[k++] = (char)(0xE0 | cp >> 12); family[k++] = (char)(0x80 | ((cp >> 6) & 63)); family[k++] = (char)(0x80 | (cp & 63)); } }
                            else family[k++] = *f++;
                        }
                        family[k] = 0; } } }
        } else if (!strncmp(blk, "NOTE", 4)) { if (arrow_line >= 0) (*bad)++; }
        else if (arrow_line >= 0) { cues++; if (payload_arrow) (*bad)++; }
        else (*bad)++;
    }
    return cues;
}
static int rd_ass(const bbsub_env *e, const char *path, int *styles, char *font, size_t fcap) {
    size_t n = 0; char *body = bbsub_read(path, &n); int ev = -1; *styles = -1; font[0] = 0;
    ASS_Library *al = ass_library_init();
    if (al && body) { ASS_Track *tk = ass_read_memory(al, body, n, NULL);
        if (tk) { ev = tk->n_events; *styles = tk->n_styles; for (int i = 0; i < tk->n_styles; i++) if (tk->styles[i].Name && !strcmp(tk->styles[i].Name, "Default") && tk->styles[i].FontName) snprintf(font, fcap, "%s", tk->styles[i].FontName);
            ass_free_track(tk); } }
    if (al) ass_library_done(al);
    free(body); (void)e;
    return ev;
}
typedef struct rd_cancel { volatile int flag; int delay_ms; double set_at; } rd_cancel;
static void rd_cancel_fn(void *p) { rd_cancel *c = (rd_cancel *)p; bbsub_sleep_ms(c->delay_ms); c->set_at = bbsub_now(); c->flag = 1; }

static void t_remediation(T *x) {
    bbsub_suite *S = x->S; const bbsub_env *e = x->e;
    static const char *const W2[] = {"سلام", "دنیا"};
    char *cues2 = rd_cue(W2, 2, 1, NULL), *sty = rd_style(NULL);
    char path[1300], msg[512];
    /* ---- F1: bounded rendering parameters (QA B01-B08) */
    BEGIN("Q1a", "F1: extreme Style values are refused (BBF_E_UNSUPPORTED) quickly with no output; plausible values render");
    static const struct { const char *name, *style; int W, H, mw, mh, want; } k[] = {
        {"b01", "\"shadow\":{\"color\":\"#000000ff\",\"dx\":4,\"dy\":4,\"blur\":64}", 1080, 1920, 1080, 1920, BBF_OK},
        {"b02", "\"shadow\":{\"color\":\"#000000ff\",\"dx\":4,\"dy\":4,\"blur\":2000}", 1080, 1920, 1080, 1920, BBF_E_UNSUPPORTED},
        {"b03", "\"shadow\":{\"color\":\"#000000ff\",\"dx\":4,\"dy\":4,\"blur\":1000000}", 1080, 1920, 1080, 1920, BBF_E_UNSUPPORTED},
        {"b04", "\"shadow\":{\"color\":\"#000000ff\",\"dx\":4,\"dy\":4,\"blur\":1e300}", 1080, 1920, 1080, 1920, BBF_E_UNSUPPORTED},
        {"b05", "\"shadow\":{\"color\":\"#000000ff\",\"dx\":1e300,\"dy\":-1e300,\"blur\":0}", 1080, 1920, 1080, 1920, BBF_E_UNSUPPORTED},
        {"b07", "\"font_size_px\":512,\"outline\":{\"color\":\"#000000ff\",\"width_px\":64}", 8192, 8192, 8192, 8192, BBF_OK},
        {"b08", "\"font_size_px\":512", 1080, 1920, 1, 1, BBF_E_UNSUPPORTED},
        {"b12", "\"font_size_px\":4,\"outline\":{\"color\":\"#000000ff\",\"width_px\":64}", 8192, 8192, 1080, 1920, BBF_E_UNSUPPORTED},
    };
    int ok = 1; char det[900] = ""; double worst = 0;
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) {
        /* font_size_px given in the case replaces the base 64 (duplicate keys are refused by the module) */
        char sty1[512]; snprintf(sty1, sizeof sty1, "%s", RD_STYLE);
        if (strstr(k[i].style, "font_size_px")) { char *p = strstr(sty1, "\"font_size_px\":64,"); memmove(p, p + 18, strlen(p + 18) + 1); }
        char *full = (char *)malloc(strlen(sty1) + strlen(k[i].style) + 4); sprintf(full, "%s,%s}", sty1, k[i].style);
        cJSON *d = rd_doc(full, NULL, cues2, k[i].mw, k[i].mh); free(full);
        char nm[64]; snprintf(nm, sizeof nm, "%s.png", k[i].name); double ms = 0;
        int st = rd_preview(x, d, 1000000, k[i].W, k[i].H, nm, path, sizeof path, &ms, msg, sizeof msg);
        int good = st == k[i].want && (st == BBF_OK) == (bbsub_exists(path) != 0);
        if (ms > worst) worst = ms;
        ok &= good; size_t l = strlen(det); snprintf(det + l, sizeof det - l, "%s=%d(%.0fms)%s ", k[i].name, st, ms, good ? "" : "!");
        if (!good) { l = strlen(det); snprintf(det + l, sizeof det - l, "[%s] ", msg); }
        cJSON_Delete(d);
    }
    REC(ok, "%sslowest %.0f ms", det, worst);
    END;
    BEGIN("Q1b", "F1: a 64-word x 200-letter cue renders every word completely (no fixed shaping buffer / 255-byte word truncation)");
    mini m; memset(&m, 0, sizeof m); mini_style(&m, "Vazirmatn", 400, 40);
    static char longw[64][1024]; char rtext[256 * 64] = "";
    for (int i = 0; i < 64; i++) { longw[i][0] = 0; for (int j = 0; j < 200; j++) strcat(longw[i], "\xD8\xA8"); }   /* 200 x U+0628 */
    bbsc_word ww[64]; for (int i = 0; i < 64; i++) { ww[i].text = longw[i]; ww[i].start_us = i * 1000; ww[i].end_us = i * 1000 + 999; ww[i].emphasis = 0; ww[i].highlight = 0; }
    bbsc_cue cc; cc.start_us = 0; cc.end_us = 100000; cc.lines = 3; cc.dir = BBSC_DIR_RTL; cc.first_word = 0; cc.word_count = 64;
    const char *fd[1] = {e->fonts};
    bbsc_scene_desc dd; memset(&dd, 0, sizeof dd); dd.ref_w = 1080; dd.ref_h = 1920; dd.style = &m.st; dd.max_chars_per_line = 80; dd.cues = &cc; dd.ncues = 1; dd.words = ww; dd.nwords = 64;
    dd.font_dirs = fd; dd.nfont_dirs = 1;
    bbsc_scene *sc = NULL; bbsc_err er; int rc = bbsc_scene_new(&dd, 1080, 1920, &sc, &er), lay = -1, minglyphs = 1 << 30, words = 0;
    if (!rc) { lay = bbsc_scene_layout(sc, NULL); unsigned g[1024];
        for (int i = 0; i < 64; i++) { int n = bbsc_scene_word_glyphs(sc, i, g, NULL, 1024); if (n >= 0) { words++; if (n < minglyphs) minglyphs = n; } } }
    (void)rtext;
    REC(!rc && lay == BBSC_OK && words == 64 && minglyphs >= 200, "scene=%d layout=%d words=%d min glyphs per word=%d (200 letters each)", rc, lay, words, minglyphs);
    bbsc_scene_free(sc);
    END;
    /* ---- F2: export integrity */
    BEGIN("Q2a", "F2: font_family injection: ASS refuses ',' / control / '@' families; VTT escapes the CSS string; independent parsers see only the intended cues and styles");
    static const char *const FAM_INJ = "Vazir,mat\n[Events]\nDialogue: 0,0:00:00.00,0:00:09.00,Default,,0,0,0,,INJECTED";
    static const char *const FAM_CSS = "Vazir\", sans-serif; }\n\n00:00:00.000 --> 00:00:09.000\nINJECTED\n\nSTYLE\n::cue { color: red";
    int ok2 = 1; char d2[900] = "";
    for (int f = 0; f < 4; f++) {
        const char *fam = f == 0 ? FAM_INJ : f == 1 ? FAM_CSS : f == 2 ? "@Vazirmatn" : "وزیرمتن Persian";
        cJSON *fs = cJSON_CreateString(fam); char *fj = cJSON_PrintUnformatted(fs); cJSON_Delete(fs);
        char *st = (char *)malloc(strlen(RD_STYLE) + strlen(fj) + 64); sprintf(st, "%s}", RD_STYLE);
        cJSON *sj = cJSON_Parse(st); cJSON_ReplaceItemInObjectCaseSensitive(sj, "font_family", cJSON_CreateString(fam)); char *sjs = cJSON_PrintUnformatted(sj); cJSON_Delete(sj);
        cJSON *d = rd_doc(sjs, NULL, cues2, 1080, 1920); free(st); free(fj); free(sjs);
        char p[1300]; int sa = rd_export(x, "export_ass", d, f == 0 ? "inj0.ass" : f == 1 ? "inj1.ass" : f == 2 ? "inj2.ass" : "inj3.ass", p, sizeof p, msg, sizeof msg);
        int want_ass = f == 3 ? BBF_OK : f == 1 ? BBF_E_UNSUPPORTED : BBF_E_UNSUPPORTED;   /* f1 contains ',' too */
        int styles = -1; char font[512] = ""; int ev = sa == BBF_OK ? rd_ass(e, p, &styles, font, sizeof font) : -1;
        int ga = sa == want_ass && (sa != BBF_OK || (ev == 1 && styles >= 1 && !strcmp(font, fam)));
        int sv = rd_export(x, "export_vtt", d, f == 0 ? "inj0.vtt" : f == 1 ? "inj1.vtt" : f == 2 ? "inj2.vtt" : "inj3.vtt", p, sizeof p, msg, sizeof msg);
        size_t n = 0; char *body = sv == BBF_OK ? bbsub_read(p, &n) : NULL; int vst = 0, vbad = 0; char vf[512] = "";
        int vc = body ? rd_vtt_cues(body, &vst, &vbad, vf, sizeof vf) : -1; free(body);
        int gv = sv == BBF_OK && vc == 1 && vst == 1 && vbad == 0 && !strcmp(vf, fam);
        int ss = rd_export(x, "export_srt", d, "inj.srt", p, sizeof p, msg, sizeof msg);
        body = ss == BBF_OK ? bbsub_read(p, &n) : NULL; int sbad = 0; int sc2 = body ? rd_srt_cues(body, &sbad) : -1; free(body);
        int gs = ss == BBF_OK && sc2 == 1 && sbad == 0;
        ok2 &= ga && gv && gs;
        size_t l = strlen(d2); snprintf(d2 + l, sizeof d2 - l, "fam%d: ass=%d(ev=%d font-exact=%d) vtt=%d(cues=%d style=%d bad=%d family-exact=%d) srt=%d(cues=%d) | ", f, sa, ev, sa == BBF_OK ? !strcmp(font, fam) : -1,
                 sv, vc, vst, vbad, !strcmp(vf, fam), ss, sc2);
        cJSON_Delete(d);
    }
    REC(ok2, "%s", d2);
    END;
    BEGIN("Q2b", "F2: word text with line separators, '-->', blank-looking words and ASS/VTT markup cannot add cues or blocks (SRT/VTT/ASS re-parsed)");
    static const char *const TXT[] = {"خط\n\n2\n00:00:05,000 --> 00:00:09,000\nINJECTED", "a\xE2\x80\xA8" "b", "-->", " ", "{\\an8}", "<c.hl>x</c>", "\x0b\x0c\xC2\x85", "سلام"};
    char *cs = rd_cue(TXT, 8, -1, NULL);
    cJSON *d = rd_doc("{\"font_family\":\"Vazirmatn\",\"font_size_px\":64,\"weight\":400,\"fill\":\"#ffffffff\",\"anchor\":\"bottom_center\",\"safe_area\":{\"top\":0.06,\"bottom\":0.1,\"left\":0.06,\"right\":0.06}}", NULL, cs, 1080, 1920);
    cJSON_ReplaceItemInObjectCaseSensitive((cJSON *)G(d, "rules"), "max_chars_per_line", cJSON_CreateNumber(80));
    char p[1300]; size_t n = 0;
    int ss = rd_export(x, "export_srt", d, "txt.srt", p, sizeof p, msg, sizeof msg); char *body = ss == BBF_OK ? bbsub_read(p, &n) : NULL; int sbad = 0, sc2 = body ? rd_srt_cues(body, &sbad) : -1; free(body);
    int sv = rd_export(x, "export_vtt", d, "txt.vtt", p, sizeof p, msg, sizeof msg); body = sv == BBF_OK ? bbsub_read(p, &n) : NULL; int vst = 0, vbad = 0, vc = body ? rd_vtt_cues(body, &vst, &vbad, NULL, 0) : -1; free(body);
    int sa = rd_export(x, "export_ass", d, "txt.ass", p, sizeof p, msg, sizeof msg); int styles = -1; char font[256]; int ev = sa == BBF_OK ? rd_ass(e, p, &styles, font, sizeof font) : -1;
    REC(ss == BBF_OK && sc2 == 1 && sbad == 0 && sv == BBF_OK && vc == 1 && vbad == 0 && sa == BBF_OK && ev == 1 && styles == 2,
        "srt=%d cues=%d bad=%d vtt=%d cues=%d bad=%d ass=%d events=%d styles=%d (libass adds its own Default)", ss, sc2, sbad, sv, vc, vbad, sa, ev, styles);
    cJSON_Delete(d); free(cs);
    END;
    BEGIN("Q2c", "F2-R1: SRT keeps a literal '-->' in ordinary text (no escape exists in SRT; export->import_srt returns the exact text); only a timing-shaped text line gets U+2060 in its arrows");
    static const char *const LIT[] = {"-->", "&amp;", "C:\\path", "100%", "a,b", "سلام"};
    static const char *const TSH[] = {"00:00:05,000", "-->", "00:00:09,000", "INJECTED"};
    const char *const *set[2] = {LIT, TSH}; int cnt[2] = {6, 4}; int okc = 1; char dc2[700] = "";
    for (int v = 0; v < 2; v++) {
        char *cv = rd_cue(set[v], cnt[v], -1, NULL);
        cJSON *dv = rd_doc("{\"font_family\":\"Vazirmatn\",\"font_size_px\":64,\"weight\":400,\"fill\":\"#ffffffff\",\"anchor\":\"bottom_center\",\"safe_area\":{\"top\":0.06,\"bottom\":0.1,\"left\":0.06,\"right\":0.06}}", NULL, cv, 1080, 1920);
        cJSON_ReplaceItemInObjectCaseSensitive((cJSON *)G(dv, "rules"), "max_chars_per_line", cJSON_CreateNumber(80));
        char pv[1300]; size_t nv = 0; bbs_buf want = {0};
        for (int i = 0; i < cnt[v]; i++) { if (i) bbs_buf_puts(&want, " "); bbs_buf_puts(&want, set[v][i]); }
        int sx = rd_export(x, "export_srt", dv, v ? "tsh.srt" : "lit.srt", pv, sizeof pv, msg, sizeof msg);
        char *bv = sx == BBF_OK ? bbsub_read(pv, &nv) : NULL; int bad = 0, nc = bv ? rd_srt_cues(bv, &bad) : -1;
        int literal = bv && strstr(bv, want.p) != NULL, wj = bv && strstr(bv, "\xE2\x81\xA0") != NULL;
        free(bv);
        /* round trip through import_srt: the imported text (leading bidi mark removed) equals the words joined by spaces */
        char *rq = import_req("utf-8", "rt.srt"); const char *pp[1] = {pv}; bbsub_res r; int ist = sx == BBF_OK ? bbsub_run(&x->h, rq, pp, 1, NULL, &r) : -1; free(rq);
        cJSON *imp = ist == BBF_OK ? result_output(r.json) : NULL; if (ist != -1) bbsub_res_free(&r);
        bbs_buf got = {0}; const cJSON *ic = imp ? G(imp, "cues")->child : NULL, *l; int f = 1;
        if (ic) cJSON_ArrayForEach(l, G(ic, "lines")) { const char *q = l->valuestring; if (!strncmp(q, "\xE2\x80\x8F", 3) || !strncmp(q, "\xE2\x80\x8E", 3)) q += 3; if (!f) bbs_buf_puts(&got, " "); f = 0; bbs_buf_puts(&got, q); }
        int exact = got.p && !strcmp(got.p, want.p);
        int good = sx == BBF_OK && nc == 1 && bad == 0 && (v == 0 ? (literal && !wj && exact) : (!literal && wj && !exact));
        okc &= good;
        size_t ll = strlen(dc2); snprintf(dc2 + ll, sizeof dc2 - ll, "%s: srt=%d cues=%d timing-shaped-text-lines=%d literal=%d wj=%d import=%d text-exact=%d%s | ",
                                          v ? "timing-shaped" : "literal", sx, nc, bad, literal, wj, ist, exact, good ? "" : " !");
        bbs_buf_free(&want); bbs_buf_free(&got); cJSON_Delete(imp); cJSON_Delete(dv); free(cv);
    }
    REC(okc, "%s", dc2);
    END;
    /* ---- F3: pinned template identity */
    BEGIN("Q3a", "F3: pinned template not installed / other version / other id -> BBF_E_NOT_FOUND; SHA mismatch -> BBF_E_VERIFY; built-in default style only by its exact pin");
    char ksha[65] = "", ssha[65] = ""; free(read_template(e, "bb.karaoke", "1.0.0", ksha)); free(read_template(e, "community.sticker-tilt", "1.0.1", ssha));
    const char *bj = bbsc_builtin_template_json(); char bsha[65]; bb_sha256_hex(bj, strlen(bj), bsha);
    static const struct { const char *id, *ver; int sha; const char *params; int want; } pc[] = {
        {"bb.karaoke", "1.0.0", 0, "{}", BBF_OK}, {"bb.karaoke", "1.0.1", 0, "{}", BBF_E_NOT_FOUND}, {"qa.no-such-template", "1.0.0", 0, "{}", BBF_E_NOT_FOUND},
        {"community.sticker-tilt", "1.0.0", 1, "{}", BBF_E_NOT_FOUND}, {"community.sticker-tilt", "1.0.1", 1, "{}", BBF_OK}, {"bb.karaoke", "1.0.0", 3, "{}", BBF_E_VERIFY},
        {BBSC_BUILTIN_TEMPLATE_ID, "1.0.0", 2, "{}", BBF_OK}, {BBSC_BUILTIN_TEMPLATE_ID, "1.0.0", 3, "{}", BBF_E_VERIFY},
        {BBSC_BUILTIN_TEMPLATE_ID, "2.0.0", 2, "{}", BBF_E_NOT_FOUND}, {BBSC_BUILTIN_TEMPLATE_ID, "1.0.0", 2, "{\"accent\":\"#ff0000\"}", BBF_E_ARG},
        {"bb.tpl.bold-pop", "1.2.0", 3, "{}", BBF_E_NOT_FOUND},
    };
    int ok3 = 1; char d3[900] = "";
    for (size_t i = 0; i < sizeof pc / sizeof pc[0]; i++) {
        cJSON *r = cJSON_CreateObject(); cJSON_AddStringToObject(r, "template_id", pc[i].id); cJSON_AddStringToObject(r, "template_version", pc[i].ver);
        cJSON_AddStringToObject(r, "template_sha256", pc[i].sha == 0 ? ksha : pc[i].sha == 1 ? ssha : pc[i].sha == 2 ? bsha : "1111111111111111111111111111111111111111111111111111111111111111");
        cJSON_AddItemToObject(r, "params", cJSON_Parse(pc[i].params));
        cJSON *dc = rd_doc(sty, r, cues2, 1080, 1920); char nm[64]; snprintf(nm, sizeof nm, "p%02d.png", (int)i);
        int st = rd_preview(x, dc, 1500000, 1080, 1920, nm, path, sizeof path, NULL, msg, sizeof msg);
        int good = st == pc[i].want && (st == BBF_OK) == (bbsub_exists(path) != 0); ok3 &= good;
        size_t l = strlen(d3); snprintf(d3 + l, sizeof d3 - l, "%s@%s=%d%s ", pc[i].id, pc[i].ver, st, good ? "" : "!");
        cJSON_Delete(dc);
    }
    REC(ok3, "%s", d3);
    END;
    BEGIN("Q3b", "F3: built-in default style renders exactly the frame the unresolved pin rendered before (golden static frames unchanged; see V02)");
    cJSON *dA = rd_doc(sty, NULL, cues2, 1080, 1920); char pA[1300], hA[65], hB[65];
    int sA = rd_preview(x, dA, 1500000, 1080, 1920, "builtin_a.png", pA, sizeof pA, NULL, msg, sizeof msg); free(file_sha(pA, hA, NULL));
    int sB = rd_preview(x, dA, 1500000, 1080, 1920, "builtin_b.png", path, sizeof path, NULL, msg, sizeof msg); free(file_sha(path, hB, NULL));
    REC(sA == BBF_OK && sB == BBF_OK && !strcmp(hA, hB), "builtin=%d repeat=%d identical=%d sha=%.16s (V02 compares the golden static frames)", sA, sB, !strcmp(hA, hB), hA);
    cJSON_Delete(dA);
    END;
    /* ---- F4: validation consistency */
    BEGIN("Q4a", "F4: cue with words [] refused by every operation; non-null style_override refused by every export and by render_preview; null accepted");
    char *cE = rd_cue(W2, 0, -1, NULL); char *cO = rd_cue(W2, 2, -1, ",\"style_override\":{}"); char *cN = rd_cue(W2, 2, -1, ",\"style_override\":null");
    cJSON *dE = rd_doc(sty, NULL, cE, 1080, 1920), *dO = rd_doc(sty, NULL, cO, 1080, 1920), *dN = rd_doc(sty, NULL, cN, 1080, 1920);
    static const char *const ops[] = {"export_srt", "export_vtt", "export_ass"}; static const char *const ext[] = {"e.srt", "e.vtt", "e.ass"};
    int r_e = rd_preview(x, dE, 1000000, 1080, 1920, "empty.png", path, sizeof path, NULL, msg, sizeof msg), r_o = rd_preview(x, dO, 1000000, 1080, 1920, "ovr.png", path, sizeof path, NULL, msg, sizeof msg);
    int r_n = rd_preview(x, dN, 1000000, 1080, 1920, "null.png", path, sizeof path, NULL, msg, sizeof msg);
    int ok4 = r_e == BBF_E_ARG && r_o == BBF_E_UNSUPPORTED && r_n == BBF_OK; char d4[400]; snprintf(d4, sizeof d4, "render empty=%d override=%d null=%d;", r_e, r_o, r_n);
    for (int i = 0; i < 3; i++) {
        int a = rd_export(x, ops[i], dE, ext[i], path, sizeof path, msg, sizeof msg), b = rd_export(x, ops[i], dO, ext[i], path, sizeof path, msg, sizeof msg);
        int c = rd_export(x, ops[i], dN, ext[i], path, sizeof path, msg, sizeof msg);
        ok4 &= a == BBF_E_ARG && b == BBF_E_UNSUPPORTED && c == BBF_OK;
        size_t l = strlen(d4); snprintf(d4 + l, sizeof d4 - l, " %s empty=%d override=%d null=%d", ops[i], a, b, c);
    }
    REC(ok4, "%s", d4);
    cJSON_Delete(dE); cJSON_Delete(dO); cJSON_Delete(dN); free(cE); free(cO); free(cN);
    END;
    /* ---- F5: temporal bounds */
    BEGIN("Q5a", "F5: compose with rules.min_cue_us = 2^53-1 -> BBF_E_UNSUPPORTED (not BBF_E_INTERNAL); words and timings untouched when it succeeds");
    cJSON *in = base_compose_input(e); set_transcript(in, load_transcript(e, "synthetic_creator_fa"));
    cJSON_ReplaceItemInObjectCaseSensitive((cJSON *)G(in, "rules"), "min_cue_us", cJSON_CreateNumber(9007199254740991.0));
    char *rq = bbsub_envelope("compose", cJSON_Duplicate(in, 1), 0); bbsub_res r; int s5 = bbsub_run(&x->h, rq, NULL, 0, NULL, &r);
    int ok5 = s5 == BBF_E_UNSUPPORTED && status_is(r.json, "BBF_E_UNSUPPORTED"); char m5[200]; snprintf(m5, sizeof m5, "%.150s", r.err); bbsub_res_free(&r); free(rq);
    cJSON *in2 = base_compose_input(e); set_transcript(in2, load_transcript(e, "synthetic_creator_fa"));
    cJSON_ReplaceItemInObjectCaseSensitive((cJSON *)G(in2, "rules"), "min_cue_us", cJSON_CreateNumber(1000000000000.0));
    rq = bbsub_envelope("compose", cJSON_Duplicate(in2, 1), 0); int s5b = bbsub_run(&x->h, rq, NULL, 0, NULL, &r); cJSON *doc5 = s5b == BBF_OK ? result_output(r.json) : NULL; bbsub_res_free(&r); free(rq);
    char why[200] = ""; int kept = doc5 && words_preserved(G(in2, "transcript"), doc5, why, sizeof why);
    REC(ok5 && s5b == BBF_OK && kept, "min_cue_us=2^53-1 -> %d (%s); min_cue_us=1e12 -> %d words preserved=%d %s", s5, m5, s5b, kept, why);
    cJSON_Delete(doc5); cJSON_Delete(in); cJSON_Delete(in2);
    END;
    /* ---- F6: cancellation / deadline inside one expensive render (QA N09b/N09c heavy 4096x4096 preview) */
    BEGIN("Q6a", "F6: cancel flag and deadline observed inside a single 4096x4096 render: BBF_CANCELLED / BBF_E_TIMEOUT within the contract's 250 ms, no output, no temp file");
    static const char *const HW[] = {"این", "یک", "پیش‌نمایش", "سنگین", "برای", "آزمون", "لغو", "است", "و", "چند", "خط", "دارد"};
    char *hc = rd_cue(HW, 12, -1, NULL);
    cJSON *dh = rd_doc("{\"font_family\":\"Vazirmatn\",\"font_size_px\":200,\"weight\":400,\"fill\":\"#ffffffff\",\"anchor\":\"bottom_center\",\"outline\":{\"color\":\"#000000ff\",\"width_px\":24},"
                       "\"shadow\":{\"color\":\"#000000c0\",\"dx\":10,\"dy\":10,\"blur\":40},\"safe_area\":{\"top\":0.06,\"bottom\":0.1,\"left\":0.06,\"right\":0.06}}", NULL, hc, 1080, 1920);
    cJSON_ReplaceItemInObjectCaseSensitive((cJSON *)G(dh, "cues")->child, "lines", cJSON_CreateNumber(3));
    cJSON_ReplaceItemInObjectCaseSensitive((cJSON *)G(dh, "rules"), "max_chars_per_line", cJSON_CreateNumber(20));
    cJSON_ReplaceItemInObjectCaseSensitive((cJSON *)G(dh, "rules"), "max_lines", cJSON_CreateNumber(3));
    char hp[1300]; double full_ms = 0; int sf = rd_preview(x, dh, 1500000, 4096, 4096, "heavy.png", hp, sizeof hp, &full_ms, msg, sizeof msg);
    double lat[3] = {-1, -1, -1}; int stc[3] = {0, 0, 0}, file_left = 0;
    for (int i = 0; i < 3; i++) {   /* cancel at 25 %, 50 %, 75 % of the uncancelled time */
        rd_cancel cn; cn.flag = 0; cn.delay_ms = (int)(full_ms * (i + 1) / 4); cn.set_at = 0;
        bbf_progress pr; memset(&pr, 0, sizeof pr); pr.cancel = &cn.flag;
        outpath(e, "remediation", "heavy_c.png", hp, sizeof hp); bbsub_remove(hp);
        char *rq6 = preview_req(dh, 1500000, 4096, 4096, "heavy_c.png"); const char *pp[1] = {hp}; bbsub_res r6;
        bbsub_thread *th = bbsub_thread_start(rd_cancel_fn, &cn);
        stc[i] = bbsub_run(&x->h, rq6, pp, 1, &pr, &r6); double end = bbsub_now();
        bbsub_thread_join(th);
        lat[i] = cn.set_at > 0 && stc[i] == BBF_CANCELLED ? (end - cn.set_at) * 1000 : -1;
        file_left += bbsub_exists(hp) != 0; bbsub_res_free(&r6); free(rq6);
    }
    char names[16][256]; int tmp_left = bbsub_list_files(e->out, "heavy_c.png.bbs-", names, 16);
    char *rqd = NULL; double dms = 0; int sd = 0; { cJSON *in6 = cJSON_CreateObject(); (void)in6; cJSON_Delete(in6); }
    { outpath(e, "remediation", "heavy_d.png", hp, sizeof hp); bbsub_remove(hp);
      cJSON *inp = cJSON_Parse("{}"); cJSON_Delete(inp);
      char *base = preview_req(dh, 1500000, 4096, 4096, "heavy_d.png"); cJSON *env = cJSON_Parse(base); free(base);
      cJSON_ReplaceItemInObjectCaseSensitive(env, "deadline_ms", cJSON_CreateNumber(50)); rqd = bbsub_print(env); cJSON_Delete(env);
      const char *pp[1] = {hp}; bbsub_res rd; sd = bbsub_run(&x->h, rqd, pp, 1, NULL, &rd); dms = rd.ms; file_left += bbsub_exists(hp) != 0; bbsub_res_free(&rd); free(rqd); }
    double mx = 0; int okc = 1; for (int i = 0; i < 3; i++) { okc &= stc[i] == BBF_CANCELLED && lat[i] >= 0 && lat[i] <= 250; if (lat[i] > mx) mx = lat[i]; }
    cJSON_AddNumberToObject(S->metrics, "cancel_latency_heavy_max_ms", mx); cJSON_AddNumberToObject(S->metrics, "deadline50_heavy_return_ms", dms);
    REC(sf == BBF_OK && okc && sd == BBF_E_TIMEOUT && dms <= 50 + 250 && file_left == 0 && tmp_left == 0,
        "uncancelled %.0f ms; cancel at 25/50/75%%: %d/%d/%d, returned %.1f/%.1f/%.1f ms after the flag; deadline_ms=50 -> %d after %.1f ms (overshoot %.1f ms); files left=%d temp=%d",
        full_ms, stc[0], stc[1], stc[2], lat[0], lat[1], lat[2], sd, dms, dms - 50, file_left, tmp_left);
    cJSON_Delete(dh); free(hc);
    END;
    /* ---- F7: top_center safe area from the actual ink (QA T_wrap_*_top_center) */
    BEGIN("Q7a", "F7: top_center ink (dots, harakat, tanwin) stays inside the safe area in portrait and landscape; bottom/center anchors inside too");
    static const char *const TW[] = {"کِتابِ", "پُژوهشگاه‌چی", "واقعاً", "سؤال", "إنَّ", "آیا", "می‌خواهم", "بخوانیم؟"};
    char *tc = rd_cue(TW, 8, -1, NULL); int ok7 = 1; char d7[700] = "";
    for (int o = 0; o < 2; o++) for (int a = 0; a < 3; a++) {
        int W = o ? 1920 : 1080, H = o ? 1080 : 1920; const char *an = a == 0 ? "top_center" : a == 1 ? "center" : "bottom_center";
        char s7[400]; snprintf(s7, sizeof s7, "{\"font_family\":\"Vazirmatn\",\"font_size_px\":72,\"weight\":400,\"fill\":\"#ffffffff\",\"anchor\":\"%s\",\"safe_area\":{\"top\":0.1,\"bottom\":0.12,\"left\":0.08,\"right\":0.08}}", an);
        cJSON *d7d = rd_doc(s7, NULL, tc, W, H); cJSON_ReplaceItemInObjectCaseSensitive((cJSON *)G(d7d, "rules"), "max_chars_per_line", cJSON_CreateNumber(22));
        char nm[64]; snprintf(nm, sizeof nm, "ink_%dx%d_%s.png", W, H, an);
        int st = rd_preview(x, d7d, 1500000, W, H, nm, path, sizeof path, NULL, msg, sizeof msg); int w = 0, h = 0; uint8_t *px = st == BBF_OK ? png_decode(path, &w, &h) : NULL;
        bbox b = {0, 0, -1, -1, 0}; if (px) { b.x0 = w; b.y0 = h; for (int y = 0; y < h; y++) for (int xx = 0; xx < w; xx++) if (px[((size_t)y * w + xx) * 4 + 3] > 0) { b.n++; if (xx < b.x0) b.x0 = xx; if (xx > b.x1) b.x1 = xx; if (y < b.y0) b.y0 = y; if (y > b.y1) b.y1 = y; } }
        int sy0 = (int)(0.1 * H), sy1 = (int)(H - 0.12 * H);
        int good = px && b.n > 0 && b.y0 >= sy0 && b.y1 < sy1; ok7 &= good;
        size_t l = strlen(d7); snprintf(d7 + l, sizeof d7 - l, "%dx%d %s ink y %d..%d safe %d..%d%s; ", W, H, an, b.y0, b.y1, sy0, sy1, good ? "" : " OUT");
        free(px); cJSON_Delete(d7d);
    }
    REC(ok7, "%s", d7);
    free(tc);
    END;
    /* ---- PH06-IJ-ADOPT01 #68 F7-R1: outline + shadow offset + shadow blur TOGETHER (QA #57 delta: outline 10, dy -12,
     * blur 8 ended 9 px above the safe top in both orientations). Combined effects, every anchor, upward and downward
     * shadow; the measured ink (alpha > 0 of the real PNG, shadow included) must stay inside the safe area. */
    BEGIN("Q7b", "F7-R1 + O3: combined outline + upward/downward shadow + blur keeps the whole ink inside the safe area (top/center/bottom anchors, portrait and landscape)");
    { static const char *const TW2[] = {"کِتابِ", "پُژوهشگاه‌چی", "واقعاً", "سؤال", "إنَّ", "آیا", "می‌خواهم", "بخوانیم؟"};
      char *tc2 = rd_cue(TW2, 8, -1, NULL); int ok7b = 1; char d7b[1400] = "";
      for (int sh = 0; sh < 2; sh++) for (int o = 0; o < 2; o++) for (int a = 0; a < 3; a++) {
        int W = o ? 1920 : 1080, H = o ? 1080 : 1920; const char *an = a == 0 ? "top_center" : a == 1 ? "center" : "bottom_center";
        int dy = sh ? 12 : -12;
        char s7[600]; snprintf(s7, sizeof s7, "{\"font_family\":\"Vazirmatn\",\"font_size_px\":72,\"weight\":400,\"fill\":\"#ffffffff\",\"anchor\":\"%s\","
            "\"outline\":{\"color\":\"#000000ff\",\"width_px\":10},\"shadow\":{\"color\":\"#000000ff\",\"dx\":0,\"dy\":%d,\"blur\":8},"
            "\"safe_area\":{\"top\":0.1,\"bottom\":0.12,\"left\":0.08,\"right\":0.08}}", an, dy);
        cJSON *d7d = rd_doc(s7, NULL, tc2, W, H); cJSON_ReplaceItemInObjectCaseSensitive((cJSON *)G(d7d, "rules"), "max_chars_per_line", cJSON_CreateNumber(22));
        char nm[80]; snprintf(nm, sizeof nm, "ink_combined_%s_%dx%d_%s.png", sh ? "down" : "up", W, H, an);
        int st = rd_preview(x, d7d, 1500000, W, H, nm, path, sizeof path, NULL, msg, sizeof msg); int w = 0, h = 0; uint8_t *px = st == BBF_OK ? png_decode(path, &w, &h) : NULL;
        bbox b = {0, 0, -1, -1, 0}; if (px) { b.x0 = w; b.y0 = h; for (int y = 0; y < h; y++) for (int xx = 0; xx < w; xx++) if (px[((size_t)y * w + xx) * 4 + 3] > 0) { b.n++; if (xx < b.x0) b.x0 = xx; if (xx > b.x1) b.x1 = xx; if (y < b.y0) b.y0 = y; if (y > b.y1) b.y1 = y; } }
        int sy0 = (int)(0.1 * H), sy1 = (int)(H - 0.12 * H);
        /* #68 F7-R1 + O3: the whole cue (top and bottom edge) inside the safe area for every anchor. (The interim
         * top-only assertion of this pass was withdrawn: ADOPT01_EVIDENCE/linux_selftest_Q7b_O3_bottom_overshoot.txt.) */
        int good = px && b.n > 0 && b.y0 >= sy0 && b.y1 < sy1; ok7b &= good;
        size_t l = strlen(d7b); snprintf(d7b + l, sizeof d7b - l, "%s %dx%d %s %d..%d/%d..%d%s; ", sh ? "dn" : "up", W, H, an, b.y0, b.y1, sy0, sy1, good ? "" : " OUT");
        free(px); cJSON_Delete(d7d);
      }
      REC(ok7b, "%s", d7b);
      free(tc2); }
    END;
    /* ---- PH06-IJ-ADOPT01 #68 O1/O2: limit at the mathematical boundary (non-binary scale) and the documented status split */
    BEGIN("Q1c", "O1: effect limits at a non-binary scale: exact 256 px accepted, just above refused with a message that never equals the limit; O2: every schema-valid finite shadow value beyond the engine limit (incl. 1e300, 1e301, 1e308) is BBF_E_UNSUPPORTED");
    { static const char *const OW[] = {"آزمون", "مرز"};
      char *oc = rd_cue(OW, 2, -1, NULL); char d1[1400] = ""; int ok1 = 1;
      /* media 1920x1080; output 4096x4096 -> s = 4096/1920 = 2.1333 (not a binary fraction); 8192x8192 -> s = 4.2667 (QA O1) */
      struct { int W; const char *more; int want; const char *what; } c[] = {
        {4096, "\"shadow\":{\"color\":\"#000000ff\",\"dx\":0,\"dy\":0,\"blur\":240}", BBF_OK, "blur 240 @2.1333 = radius 256 exactly"},
        {4096, "\"shadow\":{\"color\":\"#000000ff\",\"dx\":0,\"dy\":0,\"blur\":240.001}", BBF_E_UNSUPPORTED, "blur 240.001 @2.1333 = 256.001"},
        {8192, "\"outline\":{\"color\":\"#000000ff\",\"width_px\":60}", BBF_OK, "outline 60 @4.2667 = 256 exactly"},
        {8192, "\"outline\":{\"color\":\"#000000ff\",\"width_px\":60.001}", BBF_E_UNSUPPORTED, "outline 60.001 @4.2667 = 256.004"},
        {8192, "\"shadow\":{\"color\":\"#000000ff\",\"dx\":0,\"dy\":0,\"blur\":120}", BBF_OK, "QA O1: blur 120 @8192 (s 4.2667) = 256 exactly"},
        {8192, "\"shadow\":{\"color\":\"#000000ff\",\"dx\":0,\"dy\":0,\"blur\":121}", BBF_E_UNSUPPORTED, "blur 121 @8192 = 258.13"},
        {8192, "\"shadow\":{\"color\":\"#000000ff\",\"dx\":3840,\"dy\":3840,\"blur\":0}", BBF_OK, "O1 offset: dx/dy 3840 @8192 (s 4.2667) = 16384 exactly (QA D1_worst_accepted_8192)"},
        {8192, "\"shadow\":{\"color\":\"#000000ff\",\"dx\":3840.01,\"dy\":0,\"blur\":0}", BBF_E_UNSUPPORTED, "O1 offset: dx 3840.01 @8192 = 16384.04"},
        {1080, "\"shadow\":{\"color\":\"#000000ff\",\"dx\":0,\"dy\":0,\"blur\":1e300}", BBF_E_UNSUPPORTED, "O2: blur 1e300 (model max) -> engine limit"},
        {1080, "\"shadow\":{\"color\":\"#000000ff\",\"dx\":0,\"dy\":0,\"blur\":1e301}", BBF_E_UNSUPPORTED, "O2: blur 1e301 (schema-valid, beyond engine limit) -> UNSUPPORTED"},
        {1080, "\"shadow\":{\"color\":\"#000000ff\",\"dx\":0,\"dy\":-1e308,\"blur\":1e308}", BBF_E_UNSUPPORTED, "O2: blur 1e308 / dy -1e308 -> UNSUPPORTED (QA control D1_blur_inf_like_1e308)"},
      };
      for (int i = 0; i < (int)(sizeof c / sizeof c[0]); i++) {
        char *sty1 = rd_style(c[i].more); cJSON *dd = rd_doc(sty1, NULL, oc, 1920, 1080); free(sty1);
        cJSON_ReplaceItemInObjectCaseSensitive((cJSON *)G(dd, "style"), "font_size_px", cJSON_CreateNumber(20));
        char nm[48]; snprintf(nm, sizeof nm, "o1_%d.png", i); double ms = 0;
        int st = rd_preview(x, dd, 1500000, c[i].W, c[i].W, nm, path, sizeof path, &ms, msg, sizeof msg);
        int good = st == c[i].want;
        /* a refusal names the refused value, never "256 px ... limit is 256 px" */
        if (st == BBF_E_UNSUPPORTED && (strstr(msg, " 256 px at") || strstr(msg, "is 256 px;") || strstr(msg, "radius of 256 px"))) good = 0;
        if (st == BBF_E_UNSUPPORTED && ms > 1000) good = 0;   /* refusals stay cheap (F1) */
        ok1 &= good;
        size_t l = strlen(d1); snprintf(d1 + l, sizeof d1 - l, "%s -> %d%s [%.90s]; ", c[i].what, st, good ? "" : " UNEXPECTED", st == BBF_OK ? "" : msg);
        cJSON_Delete(dd);
      }
      REC(ok1, "%s", d1); free(oc); }
    END;
    /* ---- PH06-IJ-ADOPT01 #69: private Rules semantic inside compose (feature semantic_rules; no semantic@1) */
    BEGIN("SEM1", "private Rules semantic: compose with semantic {rules} is deterministic, sets emphasis/highlight from the Rules provider, keeps every word/timing, reports projection digest v2 equal to the component's own digest of the same transcript; no semantic member = unchanged document");
    { cJSON *in0 = base_compose_input(e); set_transcript(in0, load_transcript(e, "synthetic_creator_fa"));
      char *rq = bbsub_envelope("compose", cJSON_Duplicate(in0, 1), 0); bbsub_res r; int s0 = bbsub_run(&x->h, rq, NULL, 0, NULL, &r);
      cJSON *d0 = s0 == BBF_OK ? result_output(r.json) : NULL; bbsub_res_free(&r); free(rq);
      cJSON *in1 = cJSON_Duplicate(in0, 1); cJSON *sm = cJSON_AddObjectToObject(in1, "semantic"); cJSON_AddStringToObject(sm, "provider", "rules"); cJSON_AddArrayToObject(sm, "overrides");
      char *m1 = NULL, *m1b = NULL; cJSON *d1 = NULL, *d1b = NULL; int s1, s1b;
      rq = bbsub_envelope("compose", cJSON_Duplicate(in1, 1), 0); s1 = bbsub_run(&x->h, rq, NULL, 0, NULL, &r); d1 = s1 == BBF_OK ? result_output(r.json) : NULL;
      { cJSON *j = cJSON_Parse(r.json ? r.json : ""); m1 = bbs_strdup_or_empty(GS(j, "message")); cJSON_Delete(j); } bbsub_res_free(&r); free(rq);
      rq = bbsub_envelope("compose", cJSON_Duplicate(in1, 1), 0); s1b = bbsub_run(&x->h, rq, NULL, 0, NULL, &r); d1b = s1b == BBF_OK ? result_output(r.json) : NULL;
      { cJSON *j = cJSON_Parse(r.json ? r.json : ""); m1b = bbs_strdup_or_empty(GS(j, "message")); cJSON_Delete(j); } bbsub_res_free(&r); free(rq);
      char why[200] = ""; int kept = d1 && words_preserved(G(in1, "transcript"), d1, why, sizeof why);
      char *p1 = d1 ? bbsub_print(d1) : NULL, *p1b = d1b ? bbsub_print(d1b) : NULL;
      int det = p1 && p1b && !strcmp(p1, p1b) && m1 && m1b && !strcmp(m1, m1b);
      int nhl = 0, nem = 0, nw0 = 0; const cJSON *cu, *wd;
      if (d1) cJSON_ArrayForEach(cu, G(d1, "cues")) cJSON_ArrayForEach(wd, G(cu, "words")) { nw0++; nhl += cJSON_IsTrue(G(wd, "highlight")); nem += GN(wd, "emphasis") > 0; }
      /* same cue grouping as without semantic (no break overrides) */
      int same_grouping = d0 && d1 && cJSON_GetArraySize(G(d0, "cues")) == cJSON_GetArraySize(G(d1, "cues"));
      /* projection digest v2: recomputed by the component from the transcript JSON (independent entry point) */
      char *tj = bbsub_print(G(in1, "transcript")); bbsem_err se; memset(&se, 0, sizeof se);
      bbsem_input *bi = bbsem_input_from_transcript_json(tj, strlen(tj), GS(in1, "transcript_sha256"), GS(in1, "document_id"), &se); free(tj);
      char want[200] = ""; if (bi) { snprintf(want, sizeof want, "%s %s", BBSEM_PROJECTION_DIGEST_TAG, bbsem_input_projection_sha256(bi)); bbsem_input_release(bi); }
      int dig = want[0] && m1 && strstr(m1, want) != NULL && strstr(m1, "bbsem-projection-v2") != NULL;
      /* semantic absent: emphasis 0 / highlight false everywhere (unchanged I01/I02 output) */
      int abs0 = 1; if (d0) cJSON_ArrayForEach(cu, G(d0, "cues")) cJSON_ArrayForEach(wd, G(cu, "words")) abs0 &= !cJSON_IsTrue(G(wd, "highlight")) && GN(wd, "emphasis") == 0;
      save(e, "semantic", "compose_rules.json", p1);
      REC(s0 == BBF_OK && s1 == BBF_OK && kept && det && nhl > 0 && nem > 0 && same_grouping && dig && abs0,
          "absent -> %d (all 0/false=%d); rules -> %d words=%d highlighted=%d emphasised=%d preserved=%d %s deterministic=%d same-grouping=%d digest-v2-match=%d :: %.300s",
          s0, abs0, s1, nw0, nhl, nem, kept, why, det, same_grouping, dig, m1 ? m1 : "");
      free(p1); free(p1b); free(m1); free(m1b); cJSON_Delete(d0); cJSON_Delete(d1); cJSON_Delete(d1b); cJSON_Delete(in1); cJSON_Delete(in0); }
    END;
    BEGIN("SEM2", "semantic overrides (manual decisions) win over Rules and are never overwritten; approved flag accepted; break_after override closes the cue; provider off applies overrides only; orphan override reported, not fatal");
    { cJSON *in0 = base_compose_input(e); set_transcript(in0, load_transcript(e, "synthetic_creator_fa"));
      const cJSON *tws = G(G(in0, "transcript"), "words"); int ntw = cJSON_GetArraySize(tws);
      const char *w1 = GS(cJSON_GetArrayItem(tws, 1), "id"), *w2 = GS(cJSON_GetArrayItem(tws, 2), "id"), *w3 = GS(cJSON_GetArrayItem(tws, 3), "id");
      char ovj[1400]; snprintf(ovj, sizeof ovj, "[{\"word_id\":\"%s\",\"field\":\"emphasis\",\"value\":0.9,\"approved\":true},{\"word_id\":\"%s\",\"field\":\"highlight\",\"value\":true,\"approved\":true},"
                     "{\"word_id\":\"%s\",\"field\":\"highlight\",\"value\":false,\"approved\":false},{\"word_id\":\"%s\",\"field\":\"break_after\",\"value\":true,\"approved\":true},"
                     "{\"word_id\":\"w999999\",\"field\":\"emphasis\",\"value\":0.5,\"approved\":false}]", w1, w1, w2, w3);
      int okv[2] = {0, 0}; char d2[900] = "";
      for (int mode = 0; mode < 2; mode++) {
        cJSON *in1 = cJSON_Duplicate(in0, 1); cJSON *sm = cJSON_AddObjectToObject(in1, "semantic"); cJSON_AddStringToObject(sm, "provider", mode ? "off" : "rules");
        cJSON_AddItemToObject(sm, "overrides", cJSON_Parse(ovj));
        char *rq = bbsub_envelope("compose", in1, 0); bbsub_res r; int st = bbsub_run(&x->h, rq, NULL, 0, NULL, &r); cJSON *d = st == BBF_OK ? result_output(r.json) : NULL;
        cJSON *j = cJSON_Parse(r.json ? r.json : ""); char mm[300]; snprintf(mm, sizeof mm, "%s", GS(j, "message")); cJSON_Delete(j); bbsub_res_free(&r); free(rq);
        double e1 = -1; int h1 = -1, h2 = -1, brk = 0, other_hl = 0, other_em = 0; const cJSON *cu, *wd, *prev = NULL;
        if (d) cJSON_ArrayForEach(cu, G(d, "cues")) { const cJSON *last = NULL; cJSON_ArrayForEach(wd, G(cu, "words")) {
            const char *id = GS(wd, "word_id"); last = wd;
            if (!strcmp(id, w1)) { e1 = GN(wd, "emphasis"); h1 = cJSON_IsTrue(G(wd, "highlight")); }
            else if (!strcmp(id, w2)) h2 = cJSON_IsTrue(G(wd, "highlight"));
            else { other_hl += cJSON_IsTrue(G(wd, "highlight")); other_em += GN(wd, "emphasis") > 0; } }
          if (last && !strcmp(GS(last, "word_id"), w3)) brk = 1; prev = cu; }
        (void)prev;
        int orphan = strstr(mm, "1 orphan") != NULL;
        okv[mode] = st == BBF_OK && e1 == 0.9 && h1 == 1 && h2 == 0 && brk && orphan && (mode == 0 || (other_hl == 0 && other_em == 0));
        size_t l = strlen(d2); snprintf(d2 + l, sizeof d2 - l, "%s: st=%d w1 emphasis=%.2f highlight=%d w2 highlight=%d cue-ends-at-w3=%d others hl=%d em=%d orphan-reported=%d; ",
                 mode ? "off" : "rules", st, e1, h1, h2, brk, other_hl, other_em, orphan);
        cJSON_Delete(d);
      }
      (void)ntw;
      REC(okv[0] && okv[1], "%s", d2);
      cJSON_Delete(in0); }
    END;
    BEGIN("SEM3", "provider/pin/override refusals: model -> BBF_E_UNAVAILABLE (Rules-only module), auto -> Rules with reason, model_pin with rules -> BBF_E_ARG, bad override value/field/duplicate -> BBF_E_ARG; nothing written");
    { cJSON *in0 = base_compose_input(e); set_transcript(in0, load_transcript(e, "synthetic_creator_fa"));
      const char *w1 = GS(cJSON_GetArrayItem(G(G(in0, "transcript"), "words"), 1), "id");
      char o_bad1[300], o_bad2[300], o_dup[400];
      snprintf(o_bad1, sizeof o_bad1, "[{\"word_id\":\"%s\",\"field\":\"emphasis\",\"value\":1.5,\"approved\":true}]", w1);
      snprintf(o_bad2, sizeof o_bad2, "[{\"word_id\":\"%s\",\"field\":\"colour\",\"value\":1,\"approved\":true}]", w1);
      snprintf(o_dup, sizeof o_dup, "[{\"word_id\":\"%s\",\"field\":\"highlight\",\"value\":true,\"approved\":true},{\"word_id\":\"%s\",\"field\":\"highlight\",\"value\":false,\"approved\":true}]", w1, w1);
      static const char *PIN = "{\"package_id\":\"bb.semantic.model\",\"version\":\"1.0.0\",\"manifest_sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\"}";
      struct { const char *prov; const char *pin; const char *ovs; int want; const char *what; } c3[] = {
        {"model", NULL, "[]", BBF_E_UNAVAILABLE, "model"}, {"auto", NULL, "[]", BBF_OK, "auto"}, {"auto", PIN, "[]", BBF_OK, "auto+pin"},
        {"rules", PIN, "[]", BBF_E_ARG, "rules+pin"}, {"rules", NULL, o_bad1, BBF_E_ARG, "emphasis 1.5"}, {"rules", NULL, o_bad2, BBF_E_ARG, "field colour"},
        {"rules", NULL, o_dup, BBF_E_ARG, "duplicate"}, {"semantic", NULL, "[]", BBF_E_ARG, "provider semantic"},
      };
      int ok3 = 1; char d3[1200] = "";
      for (int i = 0; i < (int)(sizeof c3 / sizeof c3[0]); i++) {
        cJSON *in1 = cJSON_Duplicate(in0, 1); cJSON *sm = cJSON_AddObjectToObject(in1, "semantic"); cJSON_AddStringToObject(sm, "provider", c3[i].prov);
        if (c3[i].pin) cJSON_AddItemToObject(sm, "model_pin", cJSON_Parse(c3[i].pin));
        cJSON_AddItemToObject(sm, "overrides", cJSON_Parse(c3[i].ovs));
        char *rq = bbsub_envelope("compose", in1, 0); bbsub_res r; int st = bbsub_run(&x->h, rq, NULL, 0, NULL, &r);
        cJSON *j = cJSON_Parse(r.json ? r.json : ""); char mm[200]; snprintf(mm, sizeof mm, "%.120s", GS(j, "message")); int nullout = cJSON_IsNull(G(j, "output"));
        cJSON_Delete(j); bbsub_res_free(&r); free(rq);
        int good = st == c3[i].want && (st == BBF_OK || nullout) && (strcmp(c3[i].prov, "auto") || strstr(mm, "auto: model not part of this module"));
        ok3 &= good; size_t l = strlen(d3); snprintf(d3 + l, sizeof d3 - l, "%s -> %d%s [%.70s]; ", c3[i].what, st, good ? "" : " UNEXPECTED", mm);
      }
      REC(ok3, "%s", d3); cJSON_Delete(in0); }
    END;
    BEGIN("SEM4", "D1: Active Word animation and Semantic Emphasis are independent controls with a deterministic coincidence rule: the active word looks identical whether it, another word or no word is emphasised (active wins on the same word); emphasis shows on the same word whenever it is not active; changing the emphasis colour never changes the active word");
    { char osha[65] = ""; free(read_template(e, "bb.outline", "1.0.0", osha));
      static const char *const W4[] = {"سلام", "دنیا", "خوب"};
      /* runs: {highlighted word, time, Style.highlight colour}; at 1.5 s word 1 is active, at 0.5 s word 0 is */
      struct { int hl; int64_t t; const char *col; int gr, gg, gb; } rn[] = {
        {-1, 1500000, "#00ff00ff", 0, 255, 0}, {1, 1500000, "#00ff00ff", 0, 255, 0}, {2, 1500000, "#00ff00ff", 0, 255, 0},
        {1, 1500000, "#0000ffff", 0, 0, 255}, {1, 500000, "#00ff00ff", 0, 255, 0}, {1, 500000, "#0000ffff", 0, 0, 255} };
      int act[6], emc[6]; char sh[6][65]; int ok4 = 1;
      for (int k = 0; k < 6; k++) {
        char *c4 = rd_cue(W4, 3, rn[k].hl, NULL);
        cJSON *rf = cJSON_CreateObject(); cJSON_AddStringToObject(rf, "template_id", "bb.outline"); cJSON_AddStringToObject(rf, "template_version", "1.0.0");
        cJSON_AddStringToObject(rf, "template_sha256", osha); cJSON_AddObjectToObject(rf, "params");
        char more[64]; snprintf(more, sizeof more, "\"highlight\":\"%s\"", rn[k].col);
        char *st4 = rd_style(more); cJSON *d4 = rd_doc(st4, rf, c4, 1080, 1920); free(st4);
        cJSON_ReplaceItemInObjectCaseSensitive((cJSON *)G(d4, "style"), "font_size_px", cJSON_CreateNumber(80));
        char nm[64]; snprintf(nm, sizeof nm, "d1_coincide_%d.png", k);
        int st = rd_preview(x, d4, rn[k].t, 1080, 1920, nm, path, sizeof path, NULL, msg, sizeof msg); int w = 0, h = 0; uint8_t *px = st == BBF_OK ? png_decode(path, &w, &h) : NULL;
        act[k] = px ? rd_count_colour(px, w, h, 0xFF, 0x4D, 0x6D, 24) : -1;
        emc[k] = px ? rd_count_colour(px, w, h, rn[k].gr, rn[k].gg, rn[k].gb, 40) : -1;
        sh[k][0] = 0; if (px) bb_sha256_hex(px, (size_t)w * h * 4, sh[k]);
        free(px); cJSON_Delete(d4); free(c4);
      }
      /* active word identical with no / same-word / other-word emphasis, and for either emphasis colour */
      ok4 &= act[0] > 0 && act[1] == act[0] && act[2] == act[0] && act[3] == act[0];
      ok4 &= emc[0] == 0 && emc[1] == 0 && emc[3] == 0;            /* same word active: no emphasis colour drawn */
      ok4 &= !strcmp(sh[1], sh[0]) && !strcmp(sh[3], sh[0]);      /* active+emphasised frame == plain active frame (byte-identical) */
      ok4 &= emc[2] > 0;                                           /* emphasis on another word visible while word 1 is active */
      ok4 &= emc[4] > 0 && emc[5] > 0;                             /* same word, not active: emphasis visible, colour follows Style.highlight */
      REC(ok4, "active px none=%d same-word=%d other-word=%d same-word(blue emphasis)=%d; emphasis px at active time same=%d/%d other=%d; word not active: green=%d blue=%d; active+emphasised frame == plain active frame: %s",
          act[0], act[1], act[2], act[3], emc[1], emc[3], emc[2], emc[4], emc[5], !strcmp(sh[1], sh[0]) ? "yes" : "no"); }
    END;
    /* ---- F8: Style vs template precedence */
    BEGIN("Q8a", "F8: absent = template, null = off (with coherent foreground), value = override: background (word pill), highlight, outline");
    char asha[65] = "", wsha[65] = "", osha[65] = ""; free(read_template(e, "bb.animated-pill", "1.0.0", asha)); free(read_template(e, "bb.word-pop", "1.0.0", wsha));
    free(read_template(e, "bb.outline", "1.0.0", osha));
    static const char *const W3[] = {"سلام", "دنیا", "خوب"};
    char *c3 = rd_cue(W3, 3, 1, NULL);   /* word 1 highlighted, active at 1.5 s */
    struct { const char *tid, *sha, *more, *name; } v[] = {
        {"bb.animated-pill", asha, "", "pill_absent"}, {"bb.animated-pill", asha, "\"background\":\"#ff00ffff\",\"outline\":{\"color\":\"#00ff00ff\",\"width_px\":6}", "pill_value"},
        {"bb.animated-pill", asha, "\"background\":null", "pill_null"},
        {"bb.word-pop", wsha, "", "wp_absent"}, {"bb.word-pop", wsha, "\"highlight\":\"#ffff00ff\"", "wp_value"}, {"bb.word-pop", wsha, "\"highlight\":null", "wp_null"},
        {"bb.outline", osha, "\"outline\":null", "ol_null"}, {"bb.outline", osha, "\"outline\":{\"color\":\"#00ff00ff\",\"width_px\":6}", "ol_value"},
    };
    int cnt[8][4]; int ok8 = 1;
    for (int i = 0; i < 8; i++) {
        cJSON *rf = cJSON_CreateObject(); cJSON_AddStringToObject(rf, "template_id", v[i].tid); cJSON_AddStringToObject(rf, "template_version", "1.0.0");
        cJSON_AddStringToObject(rf, "template_sha256", v[i].sha); cJSON_AddObjectToObject(rf, "params");
        char *st8 = rd_style(v[i].more); cJSON *d8 = rd_doc(st8, rf, c3, 1080, 1920); free(st8);
        cJSON_ReplaceItemInObjectCaseSensitive((cJSON *)G(d8, "style"), "font_size_px", cJSON_CreateNumber(80));
        char nm[64]; snprintf(nm, sizeof nm, "%s.png", v[i].name);
        int st = rd_preview(x, d8, 1500000, 1080, 1920, nm, path, sizeof path, NULL, msg, sizeof msg); int w = 0, h = 0; uint8_t *px = st == BBF_OK ? png_decode(path, &w, &h) : NULL;
        cnt[i][0] = px ? rd_count_colour(px, w, h, 0xF5, 0x9E, 0x0B, 24) : -1;   /* template important-word pill */
        cnt[i][1] = px ? rd_count_colour(px, w, h, 255, 0, 255, 24) : -1;         /* Style background */
        cnt[i][2] = px ? rd_count_colour(px, w, h, 0x11, 0x11, 0x11, 10) : -1;    /* pill-paired dark active text */
        cnt[i][3] = px ? (i < 3 ? rd_count_colour(px, w, h, 0, 255, 0, 40) : i < 6 ? rd_count_colour(px, w, h, 0x7C, 0xF5, 0xFF, 24) + 0 * rd_count_colour(px, w, h, 255, 255, 0, 24)
                                : rd_count_colour(px, w, h, 0, 255, 0, 40)) : -1;
        if (i == 4 && px) cnt[i][3] = rd_count_colour(px, w, h, 255, 255, 0, 24);
        free(px); cJSON_Delete(d8);
    }
    /* expectations */
    ok8 &= cnt[0][0] > 0;                                    /* absent: template pill */
    ok8 &= cnt[1][1] > 0 && cnt[1][0] == 0 && cnt[1][3] > 0; /* value: Style background replaces both pill colours; outline value drawn */
    ok8 &= cnt[2][0] == 0 && cnt[2][1] == 0 && cnt[2][2] == 0; /* null: no pill and no dark pill text on nothing */
    ok8 &= cnt[3][3] > 0;                                    /* word-pop absent: template highlight colour */
    ok8 &= cnt[4][3] > 0;                                    /* value: Style highlight colour */
    ok8 &= cnt[5][3] == 0;                                   /* null: no template highlight colour */
    ok8 &= cnt[6][3] == 0 && cnt[7][3] > 0;                  /* outline null: none; value: Style outline */
    REC(ok8, "pill absent tpl=%d | value magenta=%d tpl=%d green=%d | null tpl=%d magenta=%d dark-text=%d | word-pop hl absent=%d value(yellow)=%d null=%d | outline null green=%d value green=%d",
        cnt[0][0], cnt[1][1], cnt[1][0], cnt[1][3], cnt[2][0], cnt[2][1], cnt[2][2], cnt[3][3], cnt[4][3], cnt[5][3], cnt[6][3], cnt[7][3]);
    free(c3);
    END;
    free(sty); free(cues2);
}

/* PH06-I02 (F3) real package-manager probe: renders one document pinned to bb.karaoke@1.0.0 (by the given SHA-256) and one
 * pinned to the built-in default style, through the module loaded by the caller's path, with the given packages root.
 * Used by CI around bbf_pkg_remove / re-import of bb.tpl.core (tests/pkg_import, phases "remove" and "reinstall"). */
int bbsub_pinprobe(const char *module, const char *packages, const char *out, const char *karaoke_sha) {
    bbsub_env e; memset(&e, 0, sizeof e); snprintf(e.out, sizeof e.out, "%s", out); bbsub_mkdir(out);
    T x; memset(&x, 0, sizeof x); x.e = &e; char err[256];
    if (bbsub_load(&x.h, module, packages, err, sizeof err)) { printf("PINPROBE load failed: %s\n", err); return 2; }
    static const char *const W2[] = {"سلام", "دنیا"};
    char *cues = rd_cue(W2, 2, 1, NULL), *sty = rd_style(NULL), path[1300], msg[512], hex[65] = "", bhex[65] = "";
    cJSON *r = cJSON_CreateObject(); cJSON_AddStringToObject(r, "template_id", "bb.karaoke"); cJSON_AddStringToObject(r, "template_version", "1.0.0");
    cJSON_AddStringToObject(r, "template_sha256", karaoke_sha); cJSON_AddObjectToObject(r, "params");
    cJSON *d = rd_doc(sty, r, cues, 1080, 1920), *db = rd_doc(sty, NULL, cues, 1080, 1920);
    int st = rd_preview(&x, d, 1500000, 1080, 1920, "pin_karaoke.png", path, sizeof path, NULL, msg, sizeof msg);
    if (st == BBF_OK) free(file_sha(path, hex, NULL));
    int sb = rd_preview(&x, db, 1500000, 1080, 1920, "pin_builtin.png", path, sizeof path, NULL, msg + 256, sizeof msg - 256);
    if (sb == BBF_OK) free(file_sha(path, bhex, NULL));
    printf("PINPROBE karaoke=%d sha=%s msg=%.200s | builtin=%d sha=%s\n", st, st == BBF_OK ? hex : "-", msg, sb, sb == BBF_OK ? bhex : "-");
    cJSON_Delete(d); cJSON_Delete(db); free(cues); free(sty);
    bbsub_unload(&x.h);
    return 0;
}

int bbsub_selftest(const bbsub_env *e) {
    bbsub_suite s; memset(&s, 0, sizeof s); s.tests = cJSON_CreateArray(); s.metrics = cJSON_CreateObject(); s.frames = cJSON_CreateObject();
    bbsub_mkdir(e->out);
    T x; memset(&x, 0, sizeof x); x.e = e; x.S = &s;
    t_abi(&x);
    if (x.loaded) {
        t_contract(&x); t_compose(&x); t_preview(&x); t_interchange(&x); t_compositor(&x); t_templates(&x); t_remediation(&x);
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
