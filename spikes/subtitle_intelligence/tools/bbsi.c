/* bbsi - Phase 01R-D command line (Template Factory + evaluation + export). Python is never required at run time.
 *
 *   bbsi import-asr ASR.json OUT.doc.json [--media URI]           PR #7 blueberry.asr.result/1 -> caption document
 *   bbsi import-text "TEXT" OUT.doc.json [--ms-per-word 330]       synthetic timing (fixtures)
 *   bbsi analyze DOC IN_OUT [--provider rules|freq|model|hybrid] [--model DIR] [--threads N] [--template T.json]
 *   bbsi validate TEMPLATE.json [...]                              strict schema + capability check
 *   bbsi params TEMPLATE.json                                      list user parameters
 *   bbsi render DOC TEMPLATE OUT_PREFIX --size WxH --times MS,MS.. [--bg #RRGGBB|checker] [--set id=value]... [--fonts DIR] [--mask PGM]
 *   bbsi render-seq DOC TEMPLATE OUT_DIR --size WxH --fps N --from MS --to MS [...]      (golden frame sequences)
 *   bbsi export-text DOC TEMPLATE OUT.(txt|srt|ass) [--size WxH] [--report FILE]
 *   bbsi export-mp4 IN.mp4 DOC TEMPLATE OUT.mp4 [--size WxH] [--fps N/D] [--encoder NAME] [--cancel-after-frames N] [--json STATS]
 *   bbsi frame IN.mp4 OUT.png --t MS [--size WxH] [--doc DOC --template T]     (decoded frame, optionally composited = preview path)
 *   bbsi pkg manifest DIR | pkg verify DIR
 *   bbsi catalog SRC LIB list|search Q [CAT]|install ID [VER]|activate ID VER|favorite ID on|off|import DIR|installed|path ID [VER]
 *   bbsi catalog-build PACKAGES_DIR OUT_CATALOG_DIR               (publish: copies verified packages + writes catalog.json)
 *   bbsi sem-eval EVAL.jsonl OUT.jsonl --provider P [--model DIR] [--threads N]   per-word scores for the eval set
 *   bbsi sem-bench --model DIR [--threads N] [--runs N] OUT.json   cold/warm latency, short/long text, memory
 *   bbsi bench-render DOC TEMPLATE --size WxH --fps N --seconds S OUT.json
 *   bbsi tokenize VOCAB EVAL.jsonl OUT.jsonl [--max-len 64]           native WordPiece ids (parity with the HF tokenizer)
 *   bbsi caps                                                      renderer capability whitelist
 * Common: --fonts DIR (default <exe>/fonts). Exit code 0 = success. */
#include "bbsi.h"
#include "bb_platform.h"
#include "bb_sha256.h"
#include "cJSON.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *opt(int argc, char **argv, const char *name, const char *def) {
    for (int i = 0; i + 1 < argc; i++) if (!strcmp(argv[i], name)) return argv[i + 1];
    return def;
}
static int flag(int argc, char **argv, const char *name) { for (int i = 0; i < argc; i++) if (!strcmp(argv[i], name)) return 1; return 0; }
static char g_fonts[1100];
static const char *fonts_dir(int argc, char **argv) {
    const char *f = opt(argc, argv, "--fonts", NULL); if (f) return f;
    bb_path_join(g_fonts, sizeof g_fonts, bb_exe_dir(), "fonts"); return g_fonts;
}
static void die(const bbsi_err *e) { fprintf(stderr, "error %d: %s\n", e->code, e->msg); exit(e->code ? e->code : 1); }
static void size_arg(int argc, char **argv, int *w, int *h) { const char *s = opt(argc, argv, "--size", "1080x1920"); if (sscanf(s, "%dx%d", w, h) != 2) { *w = 1080; *h = 1920; } }

static bbsi_tpl *load_tpl(int argc, char **argv, const char *path) {
    bbsi_err e = {0}; bbsi_tpl *t = bbsi_tpl_load(path, &e); if (!t) die(&e);
    for (int i = 0; i + 1 < argc; i++) if (!strcmp(argv[i], "--set")) {
        char kv[200]; snprintf(kv, sizeof kv, "%s", argv[i + 1]); char *eq = strchr(kv, '='); if (!eq) continue; *eq = 0;
        if (bbsi_tpl_set_param(t, kv, eq + 1, &e)) die(&e);
    }
    return t;
}
static bbsi_sem_model *load_model(int argc, char **argv, bbsi_err *e) {
    const char *dir = opt(argc, argv, "--model", NULL); if (!dir) return NULL;
    char plug[1300], onnx[1300], voc[1300];
    snprintf(plug, sizeof plug, "%s", opt(argc, argv, "--plugin", ""));
    if (!plug[0]) bb_path_join(plug, sizeof plug, bb_exe_dir(), "engines/bb_sem_shenavasanj" BB_DLL_EXT);
    bb_path_join(onnx, sizeof onnx, dir, opt(argc, argv, "--onnx", "shenavasanj_int8.onnx")); bb_path_join(voc, sizeof voc, dir, "vocab.txt");
    return bbsi_sem_model_load(plug, onnx, voc, atoi(opt(argc, argv, "--threads", "1")), e);
}
static bbsi_sem_kind kind_of(const char *p) {
    return !strcmp(p, "freq") ? BBSI_SEM_FREQ : !strcmp(p, "model") ? BBSI_SEM_MODEL : !strcmp(p, "hybrid") ? BBSI_SEM_HYBRID : BBSI_SEM_RULES;
}
static uint8_t *read_pgm(const char *p, int *w, int *h) {
    bbsi_err e = {0}; uint8_t *m = bbsi_pgm_read(p, w, h, &e); if (!m) die(&e); return m;
}
static void fill_bg(uint8_t *px, int w, int h, const char *bg) {
    if (!strcmp(bg, "checker")) { for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { uint8_t v = ((x / 40 + y / 40) & 1) ? 90 : 60; uint8_t *p = px + ((size_t)y * w + x) * 4; p[0] = v; p[1] = v; p[2] = (uint8_t)(v + 20); p[3] = 255; } return; }
    if (!strcmp(bg, "gradient")) { for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { uint8_t *p = px + ((size_t)y * w + x) * 4; p[0] = (uint8_t)(40 + 80 * y / h); p[1] = (uint8_t)(60 + 60 * x / w); p[2] = (uint8_t)(110 + 60 * y / h); p[3] = 255; } return; }
    unsigned r = 30, g = 34, b = 48; if (bg[0] == '#' && strlen(bg) == 7) sscanf(bg + 1, "%02x%02x%02x", &r, &g, &b);
    for (size_t i = 0; i < (size_t)w * h; i++) { px[i * 4] = (uint8_t)r; px[i * 4 + 1] = (uint8_t)g; px[i * 4 + 2] = (uint8_t)b; px[i * 4 + 3] = 255; }
}
static void apply_doc_tpl(bbsi_doc *d, bbsi_tpl *t) {
    snprintf(d->tpl_id, sizeof d->tpl_id, "%s", bbsi_tpl_id(t)); snprintf(d->tpl_version, sizeof d->tpl_version, "%s", bbsi_tpl_version(t));
    snprintf(d->tpl_sha256, sizeof d->tpl_sha256, "%s", bbsi_tpl_sha256(t));
    free(d->tpl_params_json); d->tpl_params_json = bbsi_tpl_params_json(t);
    bbsi_analysis_opts o; bbsi_analysis_defaults(&o); bbsi_tpl_analysis_opts(t, &o); bbsi_doc_group(d, &o);
}

static int cmd_render(int argc, char **argv, int seq) {
    if (argc < 5) return 2;
    bbsi_err e = {0}; bbsi_doc *d = bbsi_doc_load(argv[2], &e); if (!d) die(&e);
    bbsi_tpl *t = load_tpl(argc, argv, argv[3]); apply_doc_tpl(d, t);
    int W, H; size_arg(argc, argv, &W, &H);
    bbsi_renderer *r = bbsi_render_new(fonts_dir(argc, argv), &e); if (!r) die(&e);
    if (bbsi_render_prepare(r, d, t, W, H, &e)) die(&e);
    int mw = 0, mh = 0; uint8_t *mask = opt(argc, argv, "--mask", NULL) ? read_pgm(opt(argc, argv, "--mask", NULL), &mw, &mh) : NULL;
    bbsi_frame fr = {W, H, W * 4, (uint8_t *)malloc((size_t)W * H * 4)}; uint8_t *bg = (uint8_t *)malloc((size_t)W * H * 4);
    const char *bgs = opt(argc, argv, "--bg", "#1E2230"); int overlay_only = !strcmp(bgs, "none");
    char path[1300]; bbsi_render_stats st;
    if (!seq) {
        char list[4096]; snprintf(list, sizeof list, "%s", opt(argc, argv, "--times", "1000"));
        for (char *p = strtok(list, ","); p; p = strtok(NULL, ",")) {
            int64_t ms = atoll(p);
            bbsi_render_frame(r, ms * 1000, &fr, mask, mw, mh, &st);
            snprintf(path, sizeof path, "%s_%06lld.png", argv[4], (long long)ms);
            if (overlay_only) bbsi_png_write(path, fr.rgba, W, H, W * 4, 1);
            else { fill_bg(bg, W, H, bgs); bbsi_composite_over(bg, W * 4, &fr); bbsi_png_write(path, bg, W, H, W * 4, 0); }
            printf("{\"t_ms\":%lld,\"png\":\"%s\",\"words\":%d,\"ms\":%.2f,\"missing_glyphs\":%d,\"font_fallbacks\":%d}\n", (long long)ms, path, st.words_drawn, st.ms, st.missing_glyphs, st.font_fallbacks);
        }
    } else {
        int fps = atoi(opt(argc, argv, "--fps", "30")); int64_t a = atoll(opt(argc, argv, "--from", "0")), b = atoll(opt(argc, argv, "--to", "2000"));
        bb_mkdirs(argv[4]); int k = 0;
        for (int64_t f = (a * fps + 999) / 1000; f * 1000 / fps <= b; f++, k++) {
            int64_t us = f * 1000000 / fps;
            bbsi_render_frame(r, us, &fr, mask, mw, mh, &st);
            fill_bg(bg, W, H, overlay_only ? "#000000" : bgs); bbsi_composite_over(bg, W * 4, &fr);
            snprintf(path, sizeof path, "%s/f%06lld.png", argv[4], (long long)f); bbsi_png_write(path, bg, W, H, W * 4, 0);
        }
        printf("{\"frames\":%d}\n", k);
    }
    free(fr.rgba); free(bg); free(mask); bbsi_render_free(r); bbsi_tpl_free(t); bbsi_doc_free(d);
    return 0;
}

static int cmd_catalog(int argc, char **argv) {
    if (argc < 5) return 2;
    bbsi_err e = {0}; bbsi_cat *c = bbsi_cat_open(argv[2], argv[3], &e);
    const char *op = argv[4]; int rc = 0;
    if (!strcmp(op, "list") || !strcmp(op, "search")) {
        int idx[256]; int n = bbsi_cat_search(c, !strcmp(op, "search") && argc > 5 ? argv[5] : "", argc > 6 ? argv[6] : NULL, flag(argc, argv, "--compatible"), idx, 256);
        for (int i = 0; i < n; i++) { const bbsi_cat_entry *x = bbsi_cat_get(c, idx[i]);
            printf("{\"id\":\"%s\",\"version\":\"%s\",\"category\":\"%s\",\"name_en\":\"%s\",\"name_fa\":\"%s\",\"bytes\":%llu,\"compatible\":%s,\"installed\":%s,\"active\":%s,\"favorite\":%s,\"renderer_min\":\"%s\",\"preview\":\"%s\"}\n",
                   x->id, x->version, x->category, x->name_en, x->name_fa, (unsigned long long)x->bytes, x->compatible ? "true" : "false", x->installed ? "true" : "false",
                   x->active ? "true" : "false", x->favorite ? "true" : "false", x->renderer_min, x->preview); }
        printf("{\"count\":%d}\n", n);
    } else if (!strcmp(op, "install") && argc > 5) rc = bbsi_cat_install(c, argv[5], argc > 6 ? argv[6] : "", &e);
    else if (!strcmp(op, "activate") && argc > 6) rc = bbsi_cat_activate(c, argv[5], argv[6], &e);
    else if (!strcmp(op, "favorite") && argc > 6) rc = bbsi_cat_favorite(c, argv[5], !strcmp(argv[6], "on"), &e);
    else if (!strcmp(op, "import") && argc > 5) rc = bbsi_cat_import_dir(c, argv[5], &e);
    else if (!strcmp(op, "installed")) { char ids[256][96], vers[256][24]; int n = bbsi_cat_list_installed(c, ids, vers, 256); for (int i = 0; i < n; i++) printf("%s %s\n", ids[i], vers[i]); }
    else if (!strcmp(op, "path") && argc > 5) { char p[1300]; rc = bbsi_cat_installed_path(c, argv[5], argc > 6 ? argv[6] : "", p, sizeof p); if (!rc) printf("%s\n", p); else bbsi_seterr(&e, rc, "not installed"); }
    else rc = 2;
    if (rc) fprintf(stderr, "catalog %s: %s\n", op, e.msg); else printf("OK %s\n", op);
    bbsi_cat_free(c);
    return rc;
}

/* publish: for every package dir under PKGS (PKGS/<name>/template.json): verify -> copy to OUT/packages/<id>/<ver> -> catalog entry */
typedef struct { const char *pkgs, *out; cJSON *arr; int rc; } pub_u;
static void pub_one(const char *name, int is_dir, void *u) {
    pub_u *p = (pub_u *)u; if (!is_dir) return;
    char dir[1300]; bb_path_join(dir, sizeof dir, p->pkgs, name);
    bbsi_err e = {0};
    if (bbsi_pkg_write_manifest(dir, &e) || bbsi_pkg_verify(dir, &e)) { fprintf(stderr, "skip %s: %s\n", name, e.msg); p->rc = 1; return; }
    char tj[1400]; bb_path_join(tj, sizeof tj, dir, "template.json"); bbsi_tpl *t = bbsi_tpl_load(tj, &e); if (!t) { p->rc = 1; return; }
    char rel[300]; snprintf(rel, sizeof rel, "packages/%s/%s", bbsi_tpl_id(t), bbsi_tpl_version(t));
    char dst[1400], tmp[1400]; bb_path_join(tmp, sizeof tmp, p->out, "packages"); bb_path_join(dst, sizeof dst, tmp, bbsi_tpl_id(t)); bb_path_join(tmp, sizeof tmp, dst, bbsi_tpl_version(t));
    bb_mkdirs(tmp);
    /* copy flat package */
    cJSON *m = NULL; char mp[1500]; bb_path_join(mp, sizeof mp, dir, "manifest.json"); char *ms = bb_read_file(mp, NULL); m = ms ? cJSON_Parse(ms) : NULL; free(ms);
    const cJSON *f; uint64_t bytes = 0;
    cJSON_ArrayForEach(f, cJSON_GetObjectItem(m, "files")) { char a[1500], b[1500]; const char *fp = cJSON_GetObjectItem(f, "path")->valuestring;
        bb_path_join(a, sizeof a, dir, fp); bb_path_join(b, sizeof b, tmp, fp); bb_copy_file(a, b); bytes += (uint64_t)cJSON_GetObjectItem(f, "bytes")->valuedouble; }
    char b2[1500]; bb_path_join(b2, sizeof b2, tmp, "manifest.json"); bb_copy_file(mp, b2);
    bytes += (uint64_t)bb_file_size(mp);
    char h[65]; bb_sha256_file(mp, h, NULL, NULL, NULL);
    cJSON *x = cJSON_CreateObject();
    cJSON_AddStringToObject(x, "id", bbsi_tpl_id(t)); cJSON_AddStringToObject(x, "version", bbsi_tpl_version(t)); cJSON_AddStringToObject(x, "category", bbsi_tpl_category(t));
    cJSON *nm = cJSON_AddObjectToObject(x, "name"); cJSON_AddStringToObject(nm, "fa", bbsi_tpl_name(t, 1)); cJSON_AddStringToObject(nm, "en", bbsi_tpl_name(t, 0));
    cJSON *tj2 = cJSON_Parse(bbsi_tpl_json(t)); const cJSON *rr = cJSON_GetObjectItem(tj2, "renderer");
    cJSON_AddStringToObject(x, "renderer_min", cJSON_IsString(cJSON_GetObjectItem(rr, "min")) ? cJSON_GetObjectItem(rr, "min")->valuestring : "0.1.0");
    cJSON_AddStringToObject(x, "renderer_max", cJSON_IsString(cJSON_GetObjectItem(rr, "max")) ? cJSON_GetObjectItem(rr, "max")->valuestring : "0.999.0");
    const cJSON *pv = cJSON_GetObjectItem(tj2, "previews");
    if (cJSON_IsString(cJSON_GetObjectItem(pv, "image"))) { char pp[400]; snprintf(pp, sizeof pp, "%s/%s", rel, cJSON_GetObjectItem(pv, "image")->valuestring); cJSON_AddStringToObject(x, "preview", pp); }
    const cJSON *prov = cJSON_GetObjectItem(tj2, "provenance");
    if (prov) cJSON_AddItemToObject(x, "provenance", cJSON_Duplicate(prov, 1));
    cJSON_Delete(tj2);
    cJSON_AddNumberToObject(x, "bytes", (double)bytes); cJSON_AddStringToObject(x, "sha256", h); cJSON_AddStringToObject(x, "package", rel);
    cJSON_AddItemToArray(p->arr, x);
    cJSON_Delete(m); bbsi_tpl_free(t);
}
static int cmp_entry(const void *a, const void *b) {
    const cJSON *x = *(const cJSON *const *)a, *y = *(const cJSON *const *)b;
    int c = strcmp(cJSON_GetObjectItem(x, "id")->valuestring, cJSON_GetObjectItem(y, "id")->valuestring);
    return c ? c : strcmp(cJSON_GetObjectItem(x, "version")->valuestring, cJSON_GetObjectItem(y, "version")->valuestring);
}
static int cmd_catalog_build(int argc, char **argv) {
    if (argc < 4) return 2;
    bb_mkdirs(argv[3]);
    char cp[1300]; bb_path_join(cp, sizeof cp, argv[3], "catalog.json");
    char *old = bb_read_file(cp, NULL); cJSON *root = old ? cJSON_Parse(old) : NULL; free(old);
    if (!root) { root = cJSON_CreateObject(); cJSON_AddStringToObject(root, "schema", "blueberry.template-catalog/1"); cJSON_AddArrayToObject(root, "templates"); }
    cJSON *arr = cJSON_CreateArray();
    pub_u u = {argv[2], argv[3], arr, 0}; bb_dir_list(argv[2], pub_one, &u);
    /* merge: keep existing (immutable) versions, add new ones */
    cJSON *ex = cJSON_GetObjectItem(root, "templates"), *x;
    cJSON_ArrayForEach(x, arr) {
        int dup = 0; cJSON *y;
        cJSON_ArrayForEach(y, ex) if (!strcmp(cJSON_GetObjectItem(y, "id")->valuestring, cJSON_GetObjectItem(x, "id")->valuestring) && !strcmp(cJSON_GetObjectItem(y, "version")->valuestring, cJSON_GetObjectItem(x, "version")->valuestring)) {
            dup = 1;
            if (strcmp(cJSON_GetObjectItem(y, "sha256")->valuestring, cJSON_GetObjectItem(x, "sha256")->valuestring)) { fprintf(stderr, "REFUSED: %s@%s already published with different content (immutable)\n", cJSON_GetObjectItem(x, "id")->valuestring, cJSON_GetObjectItem(x, "version")->valuestring); u.rc = 3; }
        }
        if (!dup) cJSON_AddItemToArray(ex, cJSON_Duplicate(x, 1));
    }
    int n = cJSON_GetArraySize(ex); cJSON **v = (cJSON **)malloc(sizeof(cJSON *) * (size_t)(n + 1));
    for (int i = 0; i < n; i++) v[i] = cJSON_Duplicate(cJSON_GetArrayItem(ex, i), 1);
    qsort(v, (size_t)n, sizeof(cJSON *), cmp_entry);
    cJSON_DeleteItemFromObject(root, "templates"); cJSON *srt = cJSON_AddArrayToObject(root, "templates"); for (int i = 0; i < n; i++) cJSON_AddItemToArray(srt, v[i]); free(v);
    char *s = cJSON_Print(root); bb_write_file_atomic(cp, s, strlen(s)); free(s);
    printf("catalog: %d entries -> %s\n", n, cp);
    cJSON_Delete(root); cJSON_Delete(arr);
    return u.rc;
}

static int cmd_sem_eval(int argc, char **argv) {
    if (argc < 4) return 2;
    bbsi_err e = {0}; bbsi_sem_kind k = kind_of(opt(argc, argv, "--provider", "rules"));
    bbsi_sem_model *m = NULL;
    if (k >= BBSI_SEM_MODEL) { m = load_model(argc, argv, &e); if (!m) die(&e); }
    char *s = bb_read_file(argv[2], NULL); if (!s) return 3;
    FILE *o = bb_fopen(argv[3], "wb");
    double tot = 0; int n = 0;
    for (char *line = s, *nx; line && *line; line = nx) {
        nx = strchr(line, '\n'); if (nx) *nx++ = 0;
        cJSON *j = cJSON_Parse(line); if (!j) continue;
        const char *text = cJSON_GetObjectItem(j, "text")->valuestring;
        char *buf = (char *)malloc(strlen(text) + 1); strcpy(buf, text);
        const char *w[512]; int nw = 0;
        for (char *p = buf; *p && nw < 512;) { while (*p == ' ') *p++ = 0; if (!*p) break; w[nw++] = p; while (*p && *p != ' ') p++; }
        double sc[512]; double t0 = bb_now();
        if (bbsi_sem_score_words(k, m, w, nw, sc, &e)) die(&e);
        double ms = (bb_now() - t0) * 1000; tot += ms; n++;
        cJSON *r = cJSON_CreateObject(); cJSON_AddStringToObject(r, "id", cJSON_GetObjectItem(j, "id")->valuestring);
        cJSON *ws = cJSON_AddArrayToObject(r, "words"), *ss = cJSON_AddArrayToObject(r, "scores"), *tg = cJSON_AddArrayToObject(r, "tags");
        for (int i = 0; i < nw; i++) { cJSON_AddItemToArray(ws, cJSON_CreateString(w[i])); cJSON_AddItemToArray(ss, cJSON_CreateNumber(round(sc[i] * 1e5) / 1e5)); cJSON_AddItemToArray(tg, cJSON_CreateNumber(bbsi_fa_tags(w[i]))); }
        cJSON_AddNumberToObject(r, "ms", ms);
        char *js = cJSON_PrintUnformatted(r); fprintf(o, "%s\n", js); free(js); cJSON_Delete(r); cJSON_Delete(j); free(buf);
    }
    fclose(o); free(s);
    fprintf(stderr, "sem-eval %s: %d examples, mean %.2f ms\n", opt(argc, argv, "--provider", "rules"), n, n ? tot / n : 0);
    if (m) bbsi_sem_model_free(m);
    return 0;
}

/* native WordPiece parity: ids + word index per token, same truncation as the reference (max_length 64) */
static int cmd_tokenize(int argc, char **argv) {
    if (argc < 5) return 2;
    bbsi_err e = {0}; bbsi_wordpiece *wp = bbsi_wp_load(argv[2], &e); if (!wp) die(&e);
    char *s = bb_read_file(argv[3], NULL); if (!s) return 3;
    FILE *o = bb_fopen(argv[4], "wb"); int maxlen = atoi(opt(argc, argv, "--max-len", "64"));
    for (char *line = s, *nx; line && *line; line = nx) {
        nx = strchr(line, '\n'); if (nx) *nx++ = 0;
        cJSON *j = cJSON_Parse(line); if (!j) continue;
        const char *text = cJSON_GetObjectItem(j, "text")->valuestring;
        char *buf = (char *)malloc(strlen(text) + 1); strcpy(buf, text);
        const char *w[512]; int nw = 0;
        for (char *p = buf; *p && nw < 512;) { while (*p == ' ') *p++ = 0; if (!*p) break; w[nw++] = p; while (*p && *p != ' ') p++; }
        int32_t ids[2048]; int wof[2048]; int n = bbsi_wp_encode(wp, w, nw, maxlen, ids, wof, 2048);
        cJSON *r = cJSON_CreateObject(); cJSON_AddStringToObject(r, "id", cJSON_GetObjectItem(j, "id")->valuestring);
        cJSON *a = cJSON_AddArrayToObject(r, "input_ids"), *b = cJSON_AddArrayToObject(r, "word_ids");
        for (int i = 0; i < n; i++) { cJSON_AddItemToArray(a, cJSON_CreateNumber(ids[i])); cJSON_AddItemToArray(b, cJSON_CreateNumber(wof[i])); }
        char *js = cJSON_PrintUnformatted(r); fprintf(o, "%s\n", js); free(js); cJSON_Delete(r); cJSON_Delete(j); free(buf);
    }
    fclose(o); free(s); bbsi_wp_free(wp); return 0;
}

static int cmd_sem_bench(int argc, char **argv) {
    bbsi_err e = {0}; uint64_t ws0, pv0, c0, cp0; bb_proc_memory(&ws0, &pv0, &c0, &cp0);
    double t0 = bb_now(); bbsi_sem_model *m = load_model(argc, argv, &e); if (!m) die(&e);
    double load_ms = (bb_now() - t0) * 1000;
    const char *shortw[] = {"قیمت", "این", "گوشی", "فقط", "دوازده", "میلیون", "تومان", "است."};
    static const char *base[] = {"اگر", "می‌خواهید", "کسب‌وکار", "کوچکتان", "را", "در", "اینستاگرام", "رشد", "بدهید،", "باید", "هر", "هفته", "برنامه‌ی", "محتوایی", "داشته", "باشید", "و", "با", "مخاطب‌هایتان", "واقعاً", "حرف", "بزنید."};
    const char *longw[220]; for (int i = 0; i < 220; i++) longw[i] = base[i % 22];
    double sc[256]; int runs = atoi(opt(argc, argv, "--runs", "20"));
    double t1 = bb_now(); bbsi_sem_model_score(m, shortw, 8, sc, &e); double first_ms = (bb_now() - t1) * 1000;
    double sh[64], lg[64]; if (runs > 64) runs = 64;
    for (int i = 0; i < runs; i++) { double a = bb_now(); bbsi_sem_model_score(m, shortw, 8, sc, &e); sh[i] = (bb_now() - a) * 1000; }
    for (int i = 0; i < runs; i++) { double a = bb_now(); bbsi_sem_model_score(m, longw, 220, sc, &e); lg[i] = (bb_now() - a) * 1000; }
    uint64_t ws1, pv1, c1, cp1; bb_proc_memory(&ws1, &pv1, &c1, &cp1);
    bbsi_sem_model_free(m);
    uint64_t ws2, pv2, c2, cp2; bb_proc_memory(&ws2, &pv2, &c2, &cp2);
    double ss = 0, ll = 0; for (int i = 0; i < runs; i++) { ss += sh[i]; ll += lg[i]; }
    /* medians */
    for (int i = 0; i < runs; i++) for (int j = i + 1; j < runs; j++) { if (sh[j] < sh[i]) { double x = sh[i]; sh[i] = sh[j]; sh[j] = x; } if (lg[j] < lg[i]) { double x = lg[i]; lg[i] = lg[j]; lg[j] = x; } }
    FILE *o = bb_fopen(argv[argc - 1], "wb");
    fprintf(o, "{\"onnx\":\"%s\",\"threads\":%s,\"load_ms\":%.1f,\"first_infer_ms_short\":%.2f,\"warm_short_8w_median_ms\":%.2f,\"warm_long_220w_median_ms\":%.2f,"
               "\"runs\":%d,\"peak_ws\":%llu,\"peak_private\":%llu,\"ws_before\":%llu,\"ws_loaded\":%llu,\"private_loaded\":%llu,\"ws_after_unload\":%llu,\"private_after_unload\":%llu}\n",
            opt(argc, argv, "--onnx", "shenavasanj_int8.onnx"), opt(argc, argv, "--threads", "1"), load_ms, first_ms, sh[runs / 2], lg[runs / 2], runs,
            (unsigned long long)ws1, (unsigned long long)pv1, (unsigned long long)c0, (unsigned long long)c1, (unsigned long long)cp1, (unsigned long long)c2, (unsigned long long)cp2);
    fclose(o);
    printf("load %.0f ms, first %.1f ms, warm short %.1f ms, long %.1f ms, peak WS %.0f MB\n", load_ms, first_ms, sh[runs / 2], lg[runs / 2], ws1 / 1e6);
    return 0;
}

static int cmd_bench_render(int argc, char **argv) {
    bbsi_err e = {0}; bbsi_doc *d = bbsi_doc_load(argv[2], &e); if (!d) die(&e);
    bbsi_tpl *t = load_tpl(argc, argv, argv[3]); apply_doc_tpl(d, t);
    int W, H; size_arg(argc, argv, &W, &H); int fps = atoi(opt(argc, argv, "--fps", "30")); double secs = atof(opt(argc, argv, "--seconds", "5"));
    bbsi_renderer *r = bbsi_render_new(fonts_dir(argc, argv), &e); if (!r) die(&e);
    double tp = bb_now(); if (bbsi_render_prepare(r, d, t, W, H, &e)) die(&e); double prep = (bb_now() - tp) * 1000;
    bbsi_frame fr = {W, H, W * 4, (uint8_t *)malloc((size_t)W * H * 4)};
    int n = (int)(secs * fps); double mx = 0, sum = 0; bbsi_render_stats st;
    for (int i = 0; i < n; i++) { bbsi_render_frame(r, (int64_t)i * 1000000 / fps + 200000, &fr, NULL, 0, 0, &st); sum += st.ms; if (st.ms > mx) mx = st.ms; }
    uint64_t ws, pv; bb_proc_memory(&ws, &pv, NULL, NULL);
    FILE *o = bb_fopen(argv[argc - 1], "wb");
    fprintf(o, "{\"template\":\"%s\",\"size\":\"%dx%d\",\"frames\":%d,\"prepare_ms\":%.2f,\"mean_frame_ms\":%.3f,\"max_frame_ms\":%.3f,\"overlay_fps\":%.1f,\"peak_ws\":%llu,\"peak_private\":%llu}\n",
            bbsi_tpl_id(t), W, H, n, prep, sum / n, mx, 1000.0 / (sum / n), (unsigned long long)ws, (unsigned long long)pv);
    fclose(o);
    printf("%s %dx%d: mean %.2f ms/frame (%.0f fps), max %.2f\n", bbsi_tpl_id(t), W, H, sum / n, 1000.0 / (sum / n), mx);
    free(fr.rgba); bbsi_render_free(r); bbsi_tpl_free(t); bbsi_doc_free(d);
    return 0;
}

#ifdef BBSI_HAVE_VIDEO
static volatile int g_cancel;
static void prog(void *u, double d, double t) { (void)u; static double last; if (d - last > 2 || d >= t) { fprintf(stderr, "  export %.1f / %.1f s\n", d, t); last = d; } }
static int cmd_export_mp4(int argc, char **argv) {
    if (argc < 6) return 2;
    bbsi_err e = {0}; bbsi_doc *d = bbsi_doc_load(argv[3], &e); if (!d) die(&e);
    bbsi_tpl *t = load_tpl(argc, argv, argv[4]); apply_doc_tpl(d, t);
    int W, H; size_arg(argc, argv, &W, &H);
    bbsi_renderer *r = bbsi_render_new(fonts_dir(argc, argv), &e); if (!r) die(&e);
    if (bbsi_render_prepare(r, d, t, W, H, &e)) die(&e);
    bbsi_export_opts o; memset(&o, 0, sizeof o); o.w = W; o.h = H; o.fps_num = 30; o.fps_den = 1;
    sscanf(opt(argc, argv, "--fps", "30/1"), "%d/%d", &o.fps_num, &o.fps_den); if (o.fps_den <= 0) o.fps_den = 1;
    o.encoder = opt(argc, argv, "--encoder", NULL); o.bitrate_kbps = atoi(opt(argc, argv, "--kbps", "6000")); o.progress = prog;
    o.cancel_after_frames = atoi(opt(argc, argv, "--cancel-after-frames", "0")); o.cancel = &g_cancel;
    for (int i = 1; i < argc; i++) { if (!strcmp(argv[i], "--strip-audio")) o.strip_audio = 1; if (!strcmp(argv[i], "--force-audio-transcode")) o.force_audio_transcode = 1; }
    int mw = 0, mh = 0; uint8_t *mask = opt(argc, argv, "--mask", NULL) ? read_pgm(opt(argc, argv, "--mask", NULL), &mw, &mh) : NULL;
    o.mask = mask; o.mask_w = mw; o.mask_h = mh; o.mask_dir = opt(argc, argv, "--mask-dir", NULL);
    bbsi_export_stats st; uint64_t ws0; bb_proc_memory(NULL, NULL, &ws0, NULL);
    double t0 = bb_now();
    int rc = bbsi_export_mp4(argv[2], r, argv[5], &o, &st, &e);
    double wall = bb_now() - t0; uint64_t pws, ppv; bb_proc_memory(&pws, &ppv, NULL, NULL);
    const char *js = opt(argc, argv, "--json", NULL);
    char buf[1400]; snprintf(buf, sizeof buf, "{\"rc\":%d,\"error\":\"%s\",\"frames\":%d,\"media_s\":%.3f,\"wall_s\":%.3f,\"speed_x\":%.3f,\"render_ms\":%.1f,\"encode_ms\":%.1f,\"decode_ms\":%.1f,\"encoder\":\"%s\",\"audio\":\"%s\",\"cancelled\":%d,\"peak_ws\":%llu,\"peak_private\":%llu,\"size\":\"%dx%d\",\"template\":\"%s\"}\n",
             rc, rc ? e.msg : "", st.frames, st.seconds, wall, wall > 0 ? st.seconds / wall : 0, st.render_ms, st.encode_ms, st.decode_ms, st.encoder, st.audio, st.cancelled, (unsigned long long)pws, (unsigned long long)ppv, W, H, bbsi_tpl_id(t));
    fputs(buf, stdout);
    if (js) { FILE *f = bb_fopen(js, "wb"); if (f) { fputs(buf, f); fclose(f); } }
    free(mask); bbsi_render_free(r); bbsi_tpl_free(t); bbsi_doc_free(d);
    return rc;
}
static int cmd_frame(int argc, char **argv) {
    if (argc < 4) return 2;
    int W, H; size_arg(argc, argv, &W, &H); bbsi_err e = {0}; bbsi_video_info vi;
    bbsi_video *v = bbsi_video_open(argv[2], W, H, &vi, &e); if (!v) die(&e);
    uint8_t *px = (uint8_t *)malloc((size_t)W * H * 4); int64_t pts = 0;
    char list[4096]; snprintf(list, sizeof list, "%s", opt(argc, argv, "--t", "0"));
    const char *dp = opt(argc, argv, "--doc", NULL), *tp = opt(argc, argv, "--template", NULL);
    bbsi_doc *d = NULL; bbsi_tpl *t = NULL; bbsi_renderer *r = NULL; bbsi_frame fr = {W, H, W * 4, NULL};
    if (dp && tp) { d = bbsi_doc_load(dp, &e); if (!d) die(&e); t = load_tpl(argc, argv, tp); apply_doc_tpl(d, t);
        r = bbsi_render_new(fonts_dir(argc, argv), &e); if (bbsi_render_prepare(r, d, t, W, H, &e)) die(&e); fr.rgba = (uint8_t *)malloc((size_t)W * H * 4); }
    int mw = 0, mh = 0; uint8_t *mask = opt(argc, argv, "--mask", NULL) ? read_pgm(opt(argc, argv, "--mask", NULL), &mw, &mh) : NULL;
    for (char *p = strtok(list, ","); p; p = strtok(NULL, ",")) {
        int64_t us = atoll(p) * 1000;
        if (bbsi_video_frame_at(v, us, px, W * 4, &pts, &e)) die(&e);
        /* preview path: the overlay is evaluated at the displayed frame's timestamp, exactly as the exporter does */
        if (r) { bbsi_render_frame(r, pts, &fr, mask, mw, mh, NULL); bbsi_composite_over(px, W * 4, &fr); }
        char path[1300]; snprintf(path, sizeof path, "%s_%06lld.png", argv[3], (long long)atoll(p));
        bbsi_png_write(path, px, W, H, W * 4, 0);
        printf("{\"t_ms\":%lld,\"pts_us\":%lld,\"png\":\"%s\"}\n", (long long)atoll(p), (long long)pts, path);
    }
    printf("{\"w\":%d,\"h\":%d,\"rot\":%d,\"duration_us\":%lld,\"fps\":\"%d/%d\",\"vfr\":%d,\"audio\":%d,\"codec\":\"%s\"}\n", vi.w, vi.h, vi.rot, (long long)vi.duration_us, vi.fps_num, vi.fps_den, vi.vfr, vi.has_audio, vi.codec);
    bbsi_video_close(v); free(px); free(fr.rgba); free(mask);
    if (r) bbsi_render_free(r); if (t) bbsi_tpl_free(t); if (d) bbsi_doc_free(d);
    return 0;
}
#endif

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: see header of tools/bbsi.c\n"); return 2; }
    const char *c = argv[1]; bbsi_err e = {0};
    if (!strcmp(c, "caps")) { int n; const char *const *k = bbsi_renderer_capabilities(&n); for (int i = 0; i < n; i++) printf("%s\n", k[i]); printf("renderer %s\n", BBSI_RENDERER_VERSION); return 0; }
    if (!strcmp(c, "import-asr") && argc > 3) {
        char *s = bb_read_file(argv[2], NULL); if (!s) { fprintf(stderr, "cannot read %s\n", argv[2]); return 3; }
        bbsi_doc *d = bbsi_doc_import_asr_json(s, opt(argc, argv, "--media", ""), &e); free(s); if (!d) die(&e);
        if (bbsi_doc_save(d, argv[3], &e)) die(&e);
        printf("{\"words\":%d,\"segments\":%d,\"word_ts\":\"%s\"}\n", d->nw, d->nseg, d->src_word_ts); bbsi_doc_free(d); return 0;
    }
    if (!strcmp(c, "import-text") && argc > 3) {
        bbsi_doc *d = bbsi_doc_import_text(argv[2], 300000, atoi(opt(argc, argv, "--ms-per-word", "330")), &e); if (!d) die(&e);
        if (bbsi_doc_save(d, argv[3], &e)) die(&e); bbsi_doc_free(d); return 0;
    }
    if (!strcmp(c, "analyze") && argc > 3) {
        bbsi_doc *d = bbsi_doc_load(argv[2], &e); if (!d) die(&e);
        bbsi_analysis_opts o; bbsi_analysis_defaults(&o); o.kind = kind_of(opt(argc, argv, "--provider", "rules"));
        const char *tp = opt(argc, argv, "--template", NULL); bbsi_tpl *t = NULL;
        if (tp) { t = load_tpl(argc, argv, tp); bbsi_tpl_analysis_opts(t, &o); }
        if (o.kind >= BBSI_SEM_MODEL) { o.model = load_model(argc, argv, &e); if (!o.model) die(&e); }
        if (bbsi_doc_analyze(d, &o, &e)) die(&e);
        if (t) apply_doc_tpl(d, t);
        if (bbsi_doc_save(d, argv[3], &e)) die(&e);
        bbsi_readability rd; bbsi_doc_readability(d, o.max_chars_per_line, &rd);
        printf("{\"provider\":\"%s\",\"ms\":%.1f,\"words\":%d,\"highlight_density\":%.3f,\"max_cps\":%.1f,\"mean_cps\":%.1f,\"lines\":%d,\"lines_over\":%d}\n",
               d->sem_provider, d->sem_ms, d->nw, rd.highlight_density, rd.max_cps, rd.mean_cps, rd.lines, rd.lines_over_chars);
        if (o.model) bbsi_sem_model_free(o.model); if (t) bbsi_tpl_free(t); bbsi_doc_free(d); return 0;
    }
    if (!strcmp(c, "validate") && argc > 2) {
        int bad = 0;
        for (int i = 2; i < argc; i++) { if (argv[i][0] == '-') break; bbsi_tpl *t = bbsi_tpl_load(argv[i], &e);
            if (t) { printf("VALID %s %s@%s sha256=%s params=%d\n", argv[i], bbsi_tpl_id(t), bbsi_tpl_version(t), bbsi_tpl_sha256(t), bbsi_tpl_param_count(t)); bbsi_tpl_free(t); }
            else { printf("INVALID %s code=%d %s\n", argv[i], e.code, e.msg); bad = 1; } }
        return bad;
    }
    if (!strcmp(c, "params") && argc > 2) {
        bbsi_tpl *t = load_tpl(argc, argv, argv[2]);
        for (int i = 0; i < bbsi_tpl_param_count(t); i++) { const char *id, *ty, *le, *lf; double mn, mx; char v[64]; bbsi_tpl_param_info(t, i, &id, &ty, &le, &lf, &mn, &mx); bbsi_tpl_get_param(t, id, v, sizeof v);
            printf("{\"id\":\"%s\",\"type\":\"%s\",\"label_en\":\"%s\",\"label_fa\":\"%s\",\"min\":%g,\"max\":%g,\"value\":\"%s\"}\n", id, ty, le, lf, mn, mx, v); }
        bbsi_tpl_free(t); return 0;
    }
    if (!strcmp(c, "layout") && argc > 3) {   /* normalised word geometry for preview/export consistency checks */
        bbsi_doc *d = bbsi_doc_load(argv[2], &e); if (!d) die(&e);
        bbsi_tpl *t = load_tpl(argc, argv, argv[3]); apply_doc_tpl(d, t);
        int W, H; size_arg(argc, argv, &W, &H);
        bbsi_renderer *r = bbsi_render_new(fonts_dir(argc, argv), &e); if (!r) die(&e);
        if (bbsi_render_prepare(r, d, t, W, H, &e)) die(&e);
        int x0, y0, x1, y1; bbsi_render_safe_area(r, &x0, &y0, &x1, &y1);
        printf("{\"size\":[%d,%d],\"safe\":[%.5f,%.5f,%.5f,%.5f],\"words\":[", W, H, (double)x0 / W, (double)y0 / H, (double)x1 / W, (double)y1 / H);
        for (int i = 0; i < bbsi_render_word_count(r); i++) { int di, line, ph, rtl, gl, runs; float x, y, w, h;
            bbsi_render_word_info(r, i, &di, &x, &y, &w, &h, &line, &ph, &rtl, &gl, &runs);
            printf("%s{\"id\":\"%s\",\"x\":%.5f,\"y\":%.5f,\"w\":%.5f,\"h\":%.5f,\"line\":%d,\"phrase\":%d,\"rtl\":%d,\"glyphs\":%d}", i ? "," : "",
                   di >= 0 && di < d->nw ? d->w[di].id : "?", x / W, y / H, w / W, h / H, line, ph, rtl, gl); }
        printf("]}\n"); bbsi_render_free(r); bbsi_tpl_free(t); bbsi_doc_free(d); return 0;
    }
    if (!strcmp(c, "render")) return cmd_render(argc, argv, 0);
    if (!strcmp(c, "render-seq")) return cmd_render(argc, argv, 1);
    if (!strcmp(c, "export-text") && argc > 4) {
        bbsi_doc *d = bbsi_doc_load(argv[2], &e); if (!d) die(&e);
        bbsi_tpl *t = load_tpl(argc, argv, argv[3]); apply_doc_tpl(d, t);
        const char *out = argv[4]; size_t L = strlen(out); int W, H; size_arg(argc, argv, &W, &H); int rc;
        char rep[8192] = "";
        if (L > 4 && !strcmp(out + L - 4, ".srt")) rc = bbsi_export_srt(d, out);
        else if (L > 4 && !strcmp(out + L - 4, ".ass")) rc = bbsi_export_ass(d, t, W, H, out, rep, sizeof rep);
        else rc = bbsi_export_txt(d, out);
        const char *rp = opt(argc, argv, "--report", NULL);
        if (rp) bb_write_file_atomic(rp, rep, strlen(rep));
        if (rep[0]) printf("%s", rep);
        bbsi_tpl_free(t); bbsi_doc_free(d); return rc ? 4 : 0;
    }
    if (!strcmp(c, "pkg") && argc > 3) {
        int rc = !strcmp(argv[2], "manifest") ? bbsi_pkg_write_manifest(argv[3], &e) : bbsi_pkg_verify(argv[3], &e);
        if (rc) { fprintf(stderr, "pkg %s: %s\n", argv[2], e.msg); return rc; }
        printf("OK pkg %s %s\n", argv[2], argv[3]); return 0;
    }
    if (!strcmp(c, "catalog")) return cmd_catalog(argc, argv);
    if (!strcmp(c, "catalog-build")) return cmd_catalog_build(argc, argv);
    if (!strcmp(c, "sem-eval")) return cmd_sem_eval(argc, argv);
    if (!strcmp(c, "sem-bench")) return cmd_sem_bench(argc, argv);
    if (!strcmp(c, "tokenize")) return cmd_tokenize(argc, argv);
    if (!strcmp(c, "bench-render") && argc > 4) return cmd_bench_render(argc, argv);
#ifdef BBSI_HAVE_VIDEO
    if (!strcmp(c, "export-mp4")) return cmd_export_mp4(argc, argv);
    if (!strcmp(c, "frame")) return cmd_frame(argc, argv);
    if ((!strcmp(c, "probe") || !strcmp(c, "avsync")) && argc > 2) {
        char buf[4096]; int rc = !strcmp(c, "probe") ? bbsi_media_probe_json(argv[2], buf, sizeof buf) : bbsi_media_avsync(argv[2], buf, sizeof buf);
        printf("%s\n", buf); return rc;
    }
#else
    if (!strcmp(c, "export-mp4") || !strcmp(c, "frame")) { fprintf(stderr, "this build has no video support (BBSI_WITH_FFMPEG=OFF)\n"); return 5; }
#endif
    fprintf(stderr, "unknown command %s\n", c);
    return 2;
}
