/* bbsub_harness — engineering host for the subtitle@1 module (I-SUBTITLE, PH06-I01). Not shipped in the module package.
 *
 *   bbsub_harness info     <module> <packages>
 *   bbsub_harness selftest <module> <packages> <contracts-native-fixtures> <test-fixtures> <out> [golden.json]
 *   bbsub_harness bench    <module> <packages> <contracts-native-fixtures> <test-fixtures> <out> [warm-iterations]
 *   bbsub_harness run      <module> <packages> <request.json> [local-path]        (prints the engine_result)
 *   bbsub_harness pinprobe <module> <packages> <out> <bb.karaoke@1.0.0 sha256>    (PH06-I02 F3 package-manager probe)
 *
 * <packages> is a packages root laid out as the package manager installs data packages (<root>/store/<id>/<version>/payload,
 * or without payload/ for the engineering staging):
 *   store/font.base/1.0.0/fonts/<name>.ttf, store/bb.tpl.core/1.0.0/templates/<id>/<version>/template.json */
#include "bbsub_tests.h"
#include "bbs_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void env_init(bbsub_env *e, const char *module, const char *packages) {
    memset(e, 0, sizeof *e);
    snprintf(e->module, sizeof e->module, "%s", module); snprintf(e->packages, sizeof e->packages, "%s", packages);
    char a[1100], b[1100], st[1100];
    bbsub_join(st, sizeof st, packages, "store");
    /* installed layout store/<id>/<ver>/payload (package manager); store/<id>/<ver> for the engineering staging */
    char pl[1100];
    bbsub_join(a, sizeof a, st, "font.base"); bbsub_join(b, sizeof b, a, "1.0.0"); bbsub_join(pl, sizeof pl, b, "payload");
    bbsub_join(e->fonts, sizeof e->fonts, bbsub_exists(pl) ? pl : b, "fonts");
    bbsub_join(a, sizeof a, st, "bb.tpl.core"); bbsub_join(b, sizeof b, a, "1.0.0"); bbsub_join(pl, sizeof pl, b, "payload");
    bbsub_join(e->templates, sizeof e->templates, bbsub_exists(pl) ? pl : b, "templates");
}

static int cmp_d(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }

static int bench(const bbsub_env *e, int iters) {
    bbsub_mkdir(e->out);
    cJSON *r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "source_sha", BBS_SOURCE_SHA);
    uint64_t mem0 = bbsub_private_bytes();
    double t0 = bbsub_now();
    bbsub_host h; char err[256];
    if (bbsub_load(&h, e->module, e->packages, err, sizeof err)) { fprintf(stderr, "load: %s\n", err); return 2; }
    double load_ms = (bbsub_now() - t0) * 1000;
    int st = 0;
    double tc = bbsub_now();
    cJSON *doc = bbsub_compose(&h, e, "synthetic_creator_fa", NULL, &st);
    double compose_cold = (bbsub_now() - tc) * 1000;
    if (!doc) { fprintf(stderr, "compose failed %d\n", st); return 2; }
    tc = bbsub_now(); cJSON *doc2 = bbsub_compose(&h, e, "synthetic_creator_fa", NULL, &st); double compose_warm = (bbsub_now() - tc) * 1000; cJSON_Delete(doc2);
    tc = bbsub_now(); cJSON *longdoc = bbsub_compose(&h, e, "long", NULL, &st); double compose_long = (bbsub_now() - tc) * 1000;
    int long_cues = longdoc ? cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(longdoc, "cues")) : -1;
    cJSON *c1 = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(doc, "cues"), 1);
    int64_t at = (int64_t)cJSON_GetObjectItemCaseSensitive(c1, "start_us")->valuedouble + 300000;
    /* render_preview 1080x1920 through the module: first call (cold: fonts opened, caches empty) then warm calls */
    cJSON *in = cJSON_CreateObject();
    cJSON_AddStringToObject(in, "schema", "blueberry.subtitle_preview_request.v1"); cJSON_AddItemToObject(in, "document", cJSON_Duplicate(doc, 1));
    cJSON_AddNumberToObject(in, "at_us", (double)at); cJSON_AddNumberToObject(in, "width", 1080); cJSON_AddNumberToObject(in, "height", 1920);
    cJSON *o = cJSON_AddObjectToObject(in, "output"); cJSON_AddStringToObject(o, "kind", "local_file"); cJSON_AddStringToObject(o, "display_name", "bench.png");
    cJSON_AddStringToObject(o, "handle", "1b2c3d4e-5f60-4718-8a9b-0c1d2e3f4a5b");
    char *req = bbsub_envelope("render_preview", in, 0);
    char p[1300]; bbsub_join(p, sizeof p, e->out, "bench_1080x1920.png"); const char *pp[1] = {p};
    bbsub_res res; bbsub_run(&h, req, pp, 1, NULL, &res); double cold = res.ms; int cold_st = res.status; bbsub_res_free(&res);
    double *w = (double *)calloc((size_t)iters, sizeof(double)); int bad = 0;
    uint64_t mw0 = bbsub_private_bytes(), ws_peak = 0;
    for (int i = 0; i < iters; i++) { bbsub_run(&h, req, pp, 1, NULL, &res); w[i] = res.ms; if (res.status) bad++; bbsub_res_free(&res); uint64_t ws = bbsub_working_set(); if (ws > ws_peak) ws_peak = ws; }
    uint64_t mw1 = bbsub_private_bytes();
    qsort(w, (size_t)iters, sizeof(double), cmp_d);
    double sum = 0; for (int i = 0; i < iters; i++) sum += w[i];
    /* landscape */
    cJSON *in2 = cJSON_Parse(req); cJSON *inp = cJSON_GetObjectItemCaseSensitive(in2, "input");
    cJSON_ReplaceItemInObjectCaseSensitive(inp, "width", cJSON_CreateNumber(1920)); cJSON_ReplaceItemInObjectCaseSensitive(inp, "height", cJSON_CreateNumber(1080));
    char *req2 = bbsub_print(in2); cJSON_Delete(in2);
    double lsum = 0; for (int i = 0; i < 10; i++) { bbsub_run(&h, req2, pp, 1, NULL, &res); lsum += res.ms; if (res.status) bad++; bbsub_res_free(&res); }
    cJSON_AddNumberToObject(r, "module_load_create_ms", load_ms);
    cJSON_AddNumberToObject(r, "compose_cold_ms", compose_cold);
    cJSON_AddNumberToObject(r, "compose_warm_ms", compose_warm);
    cJSON_AddNumberToObject(r, "compose_6000_words_ms", compose_long);
    cJSON_AddNumberToObject(r, "compose_6000_words_cues", long_cues);
    cJSON_AddNumberToObject(r, "preview_1080x1920_cold_ms", cold);
    cJSON_AddNumberToObject(r, "preview_1080x1920_cold_status", cold_st);
    cJSON_AddNumberToObject(r, "preview_1080x1920_warm_iterations", iters);
    cJSON_AddNumberToObject(r, "preview_1080x1920_warm_mean_ms", sum / iters);
    cJSON_AddNumberToObject(r, "preview_1080x1920_warm_p50_ms", w[iters / 2]);
    cJSON_AddNumberToObject(r, "preview_1080x1920_warm_p95_ms", w[(int)floor(iters * 0.95)]);
    cJSON_AddNumberToObject(r, "preview_1080x1920_warm_max_ms", w[iters - 1]);
    cJSON_AddNumberToObject(r, "preview_1920x1080_warm_mean_ms", lsum / 10);
    cJSON_AddNumberToObject(r, "private_mib_process_start", mem0 / 1048576.0);
    cJSON_AddNumberToObject(r, "private_mib_before_warm", mw0 / 1048576.0);
    cJSON_AddNumberToObject(r, "private_mib_after_warm", mw1 / 1048576.0);
    cJSON_AddNumberToObject(r, "working_set_peak_mib", ws_peak / 1048576.0);
    cJSON_AddNumberToObject(r, "failures", bad);
    free(w); free(req); free(req2); cJSON_Delete(doc); cJSON_Delete(longdoc);
    int aw = bbsub_unload(&h);
    cJSON_AddNumberToObject(r, "active_work_at_unload", aw);
    cJSON_AddNumberToObject(r, "private_mib_after_unload", bbsub_private_bytes() / 1048576.0);
    char *js = cJSON_Print(r); char out[1300]; bbsub_join(out, sizeof out, e->out, "bench.json"); bbsub_write(out, js, strlen(js)); printf("%s\n", js); cJSON_free(js); cJSON_Delete(r);
    return bad || aw ? 1 : 0;
}

int main(int argc, char **argv) {
    if (argc >= 4 && !strcmp(argv[1], "info")) {
        bbsub_host h; char err[256];
        if (bbsub_load(&h, argv[2], argv[3], err, sizeof err)) { fprintf(stderr, "load: %s\n", err); return 2; }
        char *js = NULL; h.eng->describe(h.inst, &js);
        printf("{\"descriptor\":{\"id\":\"%s\",\"version\":\"%s\",\"provides\":\"%s\",\"desc_size\":%u,\"table_size\":%u,\"table_min\":%u},\"manifest\":%s}\n",
               h.desc->id, h.desc->version, h.desc->provides, h.desc->size, h.eng->size, (unsigned)BBF_ENGINE_V1_MIN_SIZE, js ? js : "null");
        if (js) h.eng->free_mem(js);
        return bbsub_unload(&h) ? 1 : 0;
    }
    if (argc >= 7 && (!strcmp(argv[1], "selftest") || !strcmp(argv[1], "bench"))) {
        bbsub_env e; env_init(&e, argv[2], argv[3]);
        snprintf(e.contracts, sizeof e.contracts, "%s", argv[4]); snprintf(e.fixtures, sizeof e.fixtures, "%s", argv[5]); snprintf(e.out, sizeof e.out, "%s", argv[6]);
        if (!strcmp(argv[1], "bench")) return bench(&e, argc >= 8 ? atoi(argv[7]) : 30);
        if (argc >= 8) snprintf(e.golden, sizeof e.golden, "%s", argv[7]);
        return bbsub_selftest(&e);
    }
    if (argc >= 6 && !strcmp(argv[1], "pinprobe")) return bbsub_pinprobe(argv[2], argv[3], argv[4], argv[5]);
    if (argc >= 5 && !strcmp(argv[1], "run")) {
        bbsub_host h; char err[256];
        if (bbsub_load(&h, argv[2], argv[3], err, sizeof err)) { fprintf(stderr, "load: %s\n", err); return 2; }
        char *req = bbsub_read(argv[4], NULL); const char *pp[1] = {argc >= 6 ? argv[5] : ""};
        bbsub_res r; int st = req ? bbsub_run(&h, req, pp, argc >= 6 ? 1 : 0, NULL, &r) : -1;
        if (req) { printf("%s\n", r.json ? r.json : "(no result)"); if (r.err[0]) fprintf(stderr, "%s\n", r.err); bbsub_res_free(&r); }
        free(req); bbsub_unload(&h);
        return st ? 1 : 0;
    }
    fprintf(stderr, "usage: bbsub_harness info|selftest|bench|run ... (see bbsub_main.c)\n");
    return 2;
}
