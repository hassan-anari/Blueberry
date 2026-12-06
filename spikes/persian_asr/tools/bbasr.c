/* bbasr - Phase 01R-A command-line runner for the provider-independent ASR interface.
 *
 *   bbasr engines
 *   bbasr packs catalog | list | install ID | import ID SRC | verify ID | remove ID
 *   bbasr run PKG LIST.tsv OUT.jsonl [--threads N] [--beam B] [--lang fa]     benchmark (one model per process)
 *   bbasr transcribe PKG MEDIA [--txt F] [--srt F] [--json F] [--ref TEXTFILE] [--threads N] [--beam B]
 *   bbasr stream PKG WAV [--chunk-ms 320]                                       streaming (engines with caps.streaming)
 *   bbasr cancel-test PKG WAV [--after-s 1.0]                                    cancellation latency
 *   bbasr wer REF HYP                                                            normalised WER/CER of two text files
 * Common options: --engines DIR (default <exe>/engines), --packs DIR (<exe>/packs), --catalog FILE (<exe>/catalog.json),
 *   --ffmpeg EXE (<exe>/media/ffmpeg[.exe]).
 * LIST.tsv: id <TAB> audio path (WAV of any rate; others need --ffmpeg). Output: one JSON object per line, then a summary. */
#include "bb_asr.h"
#include "bb_audio.h"
#include "bb_export.h"
#include "bb_pack.h"
#include "bb_platform.h"
#include "bb_text.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *g_engines, *g_packs, *g_catalog, *g_ffmpeg;
static char d_engines[2048], d_packs[2048], d_catalog[2048], d_ffmpeg[2048];
static double g_t0;

static const char *opt(int argc, char **argv, const char *name, const char *def) {
    for (int i = 0; i + 1 < argc; i++) if (!strcmp(argv[i], name)) return argv[i + 1];
    return def;
}

static void pack_prog(void *u, const char *st, uint64_t d, uint64_t t) {
    (void)u; static double last; double now = bb_now();
    if (now - last < 1.0 && d < t) return;
    last = now;
    fprintf(stderr, "  %s %.1f / %.1f MB\n", st, d / 1e6, t / 1e6);
}

static void print_engine(const bb_asr_engine_info *e) {
    printf("{\"engine\":\"%s\",\"version\":\"%s\",\"runtime\":\"%s\",\"license\":\"%s\",\"library_bytes\":%llu,"
           "\"caps\":{\"full_file\":%d,\"streaming\":%d,\"segment_ts\":%d,\"word_ts\":\"%s\",\"confidence\":%d,\"punctuation\":%d,"
           "\"cancel\":%d,\"progress\":%d,\"beam\":%d,\"threads\":%d}}\n",
           e->id, e->version, e->runtime, e->license, (unsigned long long)e->library_bytes, e->caps.full_file, e->caps.streaming,
           e->caps.segment_ts, bb_word_ts_name(e->caps.word_ts), e->caps.confidence, e->caps.punctuation, e->caps.cancel,
           e->caps.progress, e->caps.beam, e->caps.threads);
}

static void list_cb(const char *id, void *u) {
    (void)u; bb_pack_installed in; char e[256];
    if (!bb_pack_get_installed(g_packs, id, &in, e, sizeof e)) {
        printf("{\"package_id\":\"%s\",\"version\":\"%s\",\"engine\":\"%s\",\"installed_bytes\":%llu,\"source\":\"%s\",\"dir\":\"%s\"}\n",
               in.id, in.version, in.engine, (unsigned long long)in.installed_bytes, in.source, id);
        bb_pack_installed_free(&in);
    }
}

static int cmd_packs(int argc, char **argv) {
    if (argc < 3) return 2;
    const char *sub = argv[2];
    char err[1024] = {0};
    bb_mkdirs(g_packs);
    if (!strcmp(sub, "list")) return bb_pack_list_installed(g_packs, list_cb, NULL) < 0 ? 0 : 0;
    if (!strcmp(sub, "verify") && argc > 3) { int r = bb_pack_verify(g_packs, argv[3], err, sizeof err); printf("verify %s: %s (%s)\n", argv[3], r == 0 ? "OK" : "FAIL", err); return r ? 1 : 0; }
    if (!strcmp(sub, "remove") && argc > 3) { int r = bb_pack_remove(g_packs, argv[3], err, sizeof err); printf("remove %s: %s %s\n", argv[3], r ? "FAIL" : "OK", err); return r ? 1 : 0; }
    bb_pack_catalog *c = bb_pack_catalog_load(g_catalog, err, sizeof err);
    if (!c) { fprintf(stderr, "%s\n", err); return 1; }
    int rc = 0;
    if (!strcmp(sub, "catalog")) {
        for (int i = 0; i < bb_pack_catalog_count(c); i++) {
            char eng[64], ver[32], lic[96]; uint64_t dl, inst;
            const char *id = bb_pack_catalog_id(c, i);
            bb_pack_catalog_describe(c, id, eng, sizeof eng, ver, sizeof ver, &dl, &inst, lic, sizeof lic);
            printf("%-44s %-12s %-28s download %7.1f MB installed %7.1f MB  %s\n", id, eng, ver, dl / 1e6, inst / 1e6, lic);
        }
    } else if (!strcmp(sub, "install") && argc > 3) {
        bb_pack_progress pr = {NULL, pack_prog, NULL};
        double t = bb_now();
        rc = bb_pack_install(c, argv[3], g_packs, &pr, err, sizeof err);
        printf("install %s: %s %s (%.1f s)\n", argv[3], rc ? "FAIL" : "OK", err, bb_now() - t);
    } else if (!strcmp(sub, "import") && argc > 4) {
        bb_pack_progress pr = {NULL, pack_prog, NULL};
        rc = bb_pack_import(c, argv[3], argv[4], g_packs, &pr, err, sizeof err);
        printf("import %s: %s %s\n", argv[3], rc ? "FAIL" : "OK", err);
    } else rc = 2;
    bb_pack_catalog_free(c);
    return rc ? 1 : 0;
}

static bb_asr_runtime *rt_open(void) {
    bb_asr_error e;
    bb_asr_runtime *rt = bb_asr_runtime_new(g_engines, g_packs, &e);
    if (!rt) fprintf(stderr, "runtime: %s\n", e.message);
    return rt;
}

static void json_escape(FILE *f, const char *s) {
    fputc('"', f);
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (*p == '"' || *p == '\\') { fputc('\\', f); fputc(*p, f); }
        else if (*p < 0x20) fprintf(f, "\\u%04x", *p);
        else fputc(*p, f);
    }
    fputc('"', f);
}

static int load_audio(const char *path, float **pcm, size_t *n) {
    char err[1024];
    char tmp[2048]; snprintf(tmp, sizeof tmp, "%s", g_packs);
    if (bb_audio_load16k(path, g_ffmpeg, tmp, pcm, n, err, sizeof err)) { fprintf(stderr, "%s\n", err); return -1; }
    return 0;
}

static int cmd_run(int argc, char **argv) {
    if (argc < 5) return 2;
    const char *pkg = argv[2], *list = argv[3], *outp = argv[4];
    bb_asr_opts o = {opt(argc, argv, "--lang", "fa"), atoi(opt(argc, argv, "--beam", "0")), atoi(opt(argc, argv, "--threads", "1"))};
    bb_asr_runtime *rt = rt_open(); if (!rt) return 1;
    bb_asr_error e;
    uint64_t ws0, pv0; bb_proc_memory(NULL, NULL, &ws0, &pv0);
    double tl = bb_now();
    bb_asr_model *m = bb_asr_model_load(rt, pkg, &e);
    if (!m) { fprintf(stderr, "load: %s\n", e.message); return 1; }
    double load_s = bb_now() - tl, ready_s = bb_now() - g_t0;
    uint64_t ws1, pv1; bb_proc_memory(NULL, NULL, &ws1, &pv1);
    FILE *in = bb_fopen(list, "rb");
    FILE *out = bb_fopen(outp, "wb");
    if (!in || !out) { fprintf(stderr, "cannot open %s or %s\n", list, outp); return 1; }
    char line[8192]; int nfiles = 0, nfail = 0; double tot_a = 0, tot_i = 0, first_i = -1, first_done = -1;
    while (fgets(line, sizeof line, in)) {
        char *tab = strchr(line, '\t'); if (!tab) continue;
        *tab = 0; char *path = tab + 1; path[strcspn(path, "\r\n")] = 0;
        float *pcm; size_t n;
        if (load_audio(path, &pcm, &n)) { nfail++; continue; }
        bb_asr_result r;
        int rc = bb_asr_transcribe(m, pcm, n, &o, NULL, &r, &e);
        free(pcm);
        if (first_i < 0) { first_i = r.infer_s; first_done = bb_now() - g_t0; }
        fprintf(out, "{\"id\":"); json_escape(out, line);
        if (rc) { fprintf(out, ",\"error\":"); json_escape(out, e.message); fprintf(out, "}\n"); nfail++; bb_asr_result_free(&r); continue; }
        char *js = bb_result_json(&r, NULL);
        fprintf(out, ",\"result\":%s}\n", js); free(js);
        tot_a += r.audio_s; tot_i += r.infer_s; nfiles++;
        fflush(out);
        fprintf(stderr, "[%d] %s %.2fs audio %.3fs infer\n", nfiles, line, r.audio_s, r.infer_s);
        bb_asr_result_free(&r);
    }
    uint64_t pws, ppv, cws, cpv; bb_proc_memory(&pws, &ppv, &cws, &cpv);
    const bb_asr_engine_info *ei = bb_asr_model_engine(m);
    fprintf(out, "{\"summary\":true,\"package_id\":\"%s\",\"engine\":\"%s\",\"engine_version\":", pkg, ei->id); json_escape(out, ei->version);
    fprintf(out, ",\"engine_library_bytes\":%llu,\"model_info\":%s,\"threads\":%d,\"beam\":%d,\"files\":%d,\"failed\":%d,"
                 "\"audio_s\":%.3f,\"infer_s\":%.3f,\"rtf\":%.5f,\"model_load_s\":%.3f,\"process_ready_s\":%.3f,"
                 "\"first_file_infer_s\":%.3f,\"process_first_result_s\":%.3f,"
                 "\"peak_working_set\":%llu,\"peak_private\":%llu,\"ws_before_load\":%llu,\"ws_after_load\":%llu,"
                 "\"private_before_load\":%llu,\"private_after_load\":%llu}\n",
            (unsigned long long)ei->library_bytes, bb_asr_model_info_json(m), o.threads, o.beam, nfiles, nfail, tot_a, tot_i,
            tot_a > 0 ? tot_i / tot_a : 0, load_s, ready_s, first_i, first_done, (unsigned long long)pws, (unsigned long long)ppv,
            (unsigned long long)ws0, (unsigned long long)ws1, (unsigned long long)pv0, (unsigned long long)pv1);
    fclose(out); fclose(in);
    bb_asr_model_unload(m);
    bb_asr_runtime_free(rt);
    fprintf(stderr, "done: %d files, rtf %.4f, peak ws %.1f MB, peak private %.1f MB\n", nfiles, tot_a > 0 ? tot_i / tot_a : 0, pws / 1e6, ppv / 1e6);
    return nfail ? 3 : 0;
}

static void tprog(void *u, double d, double t) { (void)u; fprintf(stderr, "\r  %.1f / %.1f s", d, t); }

static int cmd_transcribe(int argc, char **argv) {
    if (argc < 4) return 2;
    bb_asr_opts o = {opt(argc, argv, "--lang", "fa"), atoi(opt(argc, argv, "--beam", "0")), atoi(opt(argc, argv, "--threads", "1"))};
    bb_asr_runtime *rt = rt_open(); if (!rt) return 1;
    bb_asr_error e;
    bb_asr_model *m = bb_asr_model_load(rt, argv[2], &e);
    if (!m) { fprintf(stderr, "load: %s\n", e.message); return 1; }
    float *pcm; size_t n;
    if (load_audio(argv[3], &pcm, &n)) return 1;
    bb_asr_progress_cb cb = {NULL, tprog, NULL};
    bb_asr_result r;
    int rc = bb_asr_transcribe(m, pcm, n, &o, &cb, &r, &e);
    fprintf(stderr, "\n");
    if (rc) { fprintf(stderr, "transcribe: %s\n", e.message); return 1; }
    char metrics[512] = "{}";
    const char *ref = opt(argc, argv, "--ref", NULL);
    if (ref) {
        char *rt_ = bb_read_file(ref, NULL), *hyp = bb_asr_result_text(&r);
        size_t cap = strlen(rt_) * 4 + strlen(hyp) * 4 + 64;
        char *a = (char *)malloc(cap), *b = (char *)malloc(cap);
        bb_norm_fa(rt_, a, cap, BB_NORM_ITN); bb_norm_fa(hyp, b, cap, BB_NORM_ITN);
        bb_errs w, c; bb_wer(a, b, &w); int cr = bb_cer(a, b, &c);
        snprintf(metrics, sizeof metrics, "{\"wer_norm\":%.4f,\"cer_norm\":%.4f,\"sub\":%d,\"del\":%d,\"ins\":%d,\"ref_words\":%d}",
                 bb_errs_rate(&w), cr ? -1.0 : bb_errs_rate(&c), w.sub, w.del, w.ins, w.ref);
        printf("WER %.4f CER %.4f (S %d D %d I %d / %d words)\n", bb_errs_rate(&w), cr ? -1.0 : bb_errs_rate(&c), w.sub, w.del, w.ins, w.ref);
        free(a); free(b); free(rt_); free(hyp);
    }
    char *t = bb_asr_result_text(&r);
    printf("%s\n", t); free(t);
    printf("audio %.2f s, inference %.3f s, RTF %.4f, load %.3f s\n", r.audio_s, r.infer_s, r.infer_s / (r.audio_s > 0 ? r.audio_s : 1), bb_asr_model_load_seconds(m));
    const char *p;
    if ((p = opt(argc, argv, "--txt", NULL))) bb_export_txt(&r, p);
    if ((p = opt(argc, argv, "--srt", NULL))) bb_export_srt(&r, p, 42, 6.0);
    if ((p = opt(argc, argv, "--json", NULL))) bb_export_json(&r, p, metrics);
    bb_asr_result_free(&r); free(pcm);
    bb_asr_model_unload(m); bb_asr_runtime_free(rt);
    return 0;
}

static int cmd_stream(int argc, char **argv) {
    if (argc < 4) return 2;
    bb_asr_opts o = {opt(argc, argv, "--lang", "fa"), atoi(opt(argc, argv, "--beam", "0")), atoi(opt(argc, argv, "--threads", "1"))};
    int chunk = atoi(opt(argc, argv, "--chunk-ms", "320")) * 16;
    bb_asr_runtime *rt = rt_open(); if (!rt) return 1;
    bb_asr_error e;
    bb_asr_model *m = bb_asr_model_load(rt, argv[2], &e);
    if (!m) { fprintf(stderr, "load: %s\n", e.message); return 1; }
    float *pcm; size_t n; if (load_audio(argv[3], &pcm, &n)) return 1;
    bb_asr_stream *s = bb_asr_stream_new(m, &o, &e);
    if (!s) { printf("{\"streaming\":\"UNSUPPORTED\",\"reason\":"); json_escape(stdout, e.message); printf("}\n"); return 0; }
    bb_asr_result r; memset(&r, 0, sizeof r);
    double worst = 0, sum = 0; int pushes = 0; double t0 = bb_now();
    for (size_t i = 0; i < n; i += (size_t)chunk) {
        size_t k = n - i < (size_t)chunk ? n - i : (size_t)chunk;
        double a = bb_now(); bb_asr_stream_push(s, pcm + i, k, &r); double d = bb_now() - a;
        if (d > worst) worst = d; sum += d; pushes++;
    }
    double a = bb_now(); bb_asr_stream_finish(s, &r); double fin = bb_now() - a;
    char *t = bb_asr_result_text(&r);
    printf("{\"streaming\":\"OK\",\"chunk_ms\":%d,\"pushes\":%d,\"mean_push_s\":%.4f,\"worst_push_s\":%.4f,\"finish_s\":%.4f,\"total_s\":%.3f,\"audio_s\":%.3f,\"text\":",
           chunk / 16, pushes, sum / (pushes ? pushes : 1), worst, fin, bb_now() - t0, n / 16000.0);
    json_escape(stdout, t); printf("}\n"); free(t);
    bb_asr_result_free(&r); bb_asr_stream_free(s); free(pcm); bb_asr_model_unload(m); bb_asr_runtime_free(rt);
    return 0;
}

static int cmd_cancel(int argc, char **argv) {
    if (argc < 4) return 2;
    double after = atof(opt(argc, argv, "--after-s", "1.0"));
    bb_asr_opts o = {opt(argc, argv, "--lang", "fa"), atoi(opt(argc, argv, "--beam", "0")), atoi(opt(argc, argv, "--threads", "1"))};
    bb_asr_runtime *rt = rt_open(); if (!rt) return 1;
    bb_asr_error e;
    bb_asr_model *m = bb_asr_model_load(rt, argv[2], &e);
    if (!m) { fprintf(stderr, "load: %s\n", e.message); return 1; }
    float *pcm; size_t n; if (load_audio(argv[3], &pcm, &n)) return 1;
    bb_asr_job *j = bb_asr_job_start(m, pcm, n, &o, &e);
    double t0 = bb_now(), tc = 0; int polls = 0;
    while (!bb_asr_job_poll(j, NULL, NULL)) {
        bb_sleep_ms(10); polls++;
        if (!tc && bb_now() - t0 >= after) { bb_asr_job_cancel(j); tc = bb_now(); }
    }
    double tend = bb_now();
    bb_asr_result r; int rc = bb_asr_job_finish(j, &r, &e);
    printf("{\"cancel_test\":\"%s\",\"requested_after_s\":%.3f,\"cancel_latency_s\":%.3f,\"status\":%d,\"segments_before_cancel\":%d,\"ui_polls\":%d}\n",
           tc == 0 ? "FINISHED_BEFORE_CANCEL" : (rc == BB_ASR_CANCELLED ? "CANCELLED" : "NOT_CANCELLED"), after, tc ? tend - tc : 0, rc, r.n_segs, polls);
    bb_asr_result_free(&r); free(pcm); bb_asr_model_unload(m); bb_asr_runtime_free(rt);
    return 0;
}

static int cmd_wer(int argc, char **argv) {
    if (argc < 4) return 2;
    char *r = bb_read_file(argv[2], NULL), *h = bb_read_file(argv[3], NULL);
    if (!r || !h) return 1;
    size_t cap = (strlen(r) + strlen(h)) * 4 + 64;
    char *a = (char *)malloc(cap), *b = (char *)malloc(cap);
    int flags = argc > 4 && !strcmp(argv[4], "--no-itn") ? 0 : BB_NORM_ITN;
    bb_norm_fa(r, a, cap, flags); bb_norm_fa(h, b, cap, flags);
    bb_errs w, c; bb_wer(a, b, &w); bb_cer(a, b, &c);
    printf("{\"wer\":%.6f,\"cer\":%.6f,\"sub\":%d,\"del\":%d,\"ins\":%d,\"ref_words\":%d,\"ref_norm\":", bb_errs_rate(&w), bb_errs_rate(&c), w.sub, w.del, w.ins, w.ref);
    json_escape(stdout, a); printf(",\"hyp_norm\":"); json_escape(stdout, b); printf("}\n");
    return 0;
}

int main(int argc, char **argv) {
    g_t0 = bb_now();
    const char *x = bb_exe_dir();
    bb_path_join(d_engines, sizeof d_engines, x, "engines");
    bb_path_join(d_packs, sizeof d_packs, x, "packs");
    bb_path_join(d_catalog, sizeof d_catalog, x, "catalog.json");
    g_engines = opt(argc, argv, "--engines", d_engines);
    g_packs = opt(argc, argv, "--packs", d_packs);
#ifdef _WIN32
    /* the media worker comes from the optional media pack (packs/media.ffmpeg-lgpl-win64/bin/ffmpeg.exe) */
    bb_path_join(d_ffmpeg, sizeof d_ffmpeg, g_packs, "media.ffmpeg-lgpl-win64\\bin\\ffmpeg.exe");
#else
    snprintf(d_ffmpeg, sizeof d_ffmpeg, "/usr/bin/ffmpeg");
#endif
    g_catalog = opt(argc, argv, "--catalog", d_catalog);
    g_ffmpeg = opt(argc, argv, "--ffmpeg", d_ffmpeg);
    if (argc < 2) { fprintf(stderr, "usage: see header of tools/bbasr.c\n"); return 2; }
    int rc = 2;
    if (!strcmp(argv[1], "engines")) {
        bb_asr_runtime *rt = rt_open(); if (!rt) return 1;
        for (int i = 0; i < bb_asr_engine_count(rt); i++) { bb_asr_engine_info e; bb_asr_engine_get(rt, i, &e); print_engine(&e); }
        bb_asr_runtime_free(rt); rc = 0;
    } else if (!strcmp(argv[1], "packs")) rc = cmd_packs(argc, argv);
    else if (!strcmp(argv[1], "run")) rc = cmd_run(argc, argv);
    else if (!strcmp(argv[1], "transcribe")) rc = cmd_transcribe(argc, argv);
    else if (!strcmp(argv[1], "stream")) rc = cmd_stream(argc, argv);
    else if (!strcmp(argv[1], "cancel-test")) rc = cmd_cancel(argc, argv);
    else if (!strcmp(argv[1], "wer")) rc = cmd_wer(argc, argv);
    if (rc == 2) fprintf(stderr, "bad arguments\n");
    return rc;
}
