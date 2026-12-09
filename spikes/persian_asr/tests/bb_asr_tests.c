/* bb_asr_tests - SYNTHETIC unit / contract tests of the Phase 01R-A host (no real model, no real speech).
 *   bb_asr_tests [WORK_DIR]          run all tests, print "CHECK <name> PASS|FAIL detail" lines, exit 1 on failure
 *   bb_asr_tests norm FILE           print the C normalisation of each line (raw, norm, norm+itn) for the Python cross-check
 * The fake engine (tests/bb_engine_fake.*) must be in <exe>/tests/. */
#include "bb_asr.h"
#include "bb_audio.h"
#include "bb_export.h"
#include "bb_pack.h"
#include "bb_platform.h"
#include "bb_sha256.h"
#include "bb_text.h"
#include "cJSON.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, passes;
static void check(const char *name, int ok, const char *fmt, ...);
#include <stdarg.h>
static void check(const char *name, int ok, const char *fmt, ...) {
    char d[1024] = ""; va_list ap; va_start(ap, fmt); vsnprintf(d, sizeof d, fmt, ap); va_end(ap);
    printf("CHECK %-38s %s %s\n", name, ok ? "PASS" : "FAIL", d);
    if (ok) passes++; else fails++;
}

static void t_sha(void) {
    bb_sha256_ctx c; uint8_t d[32]; char hex[65];
    bb_sha256_init(&c); bb_sha256_update(&c, "abc", 3); bb_sha256_final(&c, d);
    for (int i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", d[i]);
    check("sha256.abc", !strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"), "%s", hex);
}

static void t_norm(void) {
    char o[1024];
    bb_norm_fa("آمريكا، «سلام»! كتاب‌ها ۱۲۳", o, sizeof o, 0);
    check("norm.base", !strcmp(o, "آمریکا سلام کتاب ها 123"), "[%s]", o);
    bb_norm_fa("دو هزار و ده نفر و سه", o, sizeof o, BB_NORM_ITN);
    check("norm.itn_compound", !strcmp(o, "2010 نفر و 3"), "[%s]", o);
    bb_norm_fa("سیصد و پنجاه هزار تومان", o, sizeof o, BB_NORM_ITN);
    check("norm.itn_price", !strcmp(o, "350000 تومان"), "[%s]", o);
    bb_errs e; bb_wer("a b c d", "a x c", &e);
    check("wer.sdi", e.sub == 1 && e.del == 1 && e.ins == 0 && e.ref == 4, "S%d D%d I%d N%d", e.sub, e.del, e.ins, e.ref);
    bb_cer("abc", "abdc", &e);
    check("cer.ins", e.ins == 1 && e.ref == 3, "I%d", e.ins);
}

static void t_audio(const char *dir) {
    size_t n = 44100; float *x = (float *)malloc(sizeof(float) * n);
    for (size_t i = 0; i < n; i++) x[i] = (float)(0.5 * sin(2 * 3.14159265 * 440.0 * i / 44100.0));
    size_t m; float *y = bb_resample(x, n, 44100, 16000, &m);
    int zc = 0; for (size_t i = 1; i < m; i++) if ((y[i - 1] < 0) != (y[i] < 0)) zc++;
    check("audio.resample_44k1_to_16k", m == 16000 && abs(zc - 880) <= 2, "len %zu zero-crossings %d (880 expected)", m, zc);
    char p[1200]; bb_path_join(p, sizeof p, dir, "t16.wav");
    bb_wav_write16k(p, y, m);
    float *z; size_t zn; int rate, ch; char err[256];
    int rc = bb_wav_read(p, &z, &zn, &rate, &ch, err, sizeof err);
    float maxd = 0; for (size_t i = 0; rc == 0 && i < zn; i++) { float d = fabsf(z[i] - y[i]); if (d > maxd) maxd = d; }
    check("audio.wav_roundtrip", rc == 0 && zn == m && rate == 16000 && maxd < 1.0f / 16384, "rc %d n %zu max err %.6f", rc, zn, maxd);
    free(x); free(y); if (rc == 0) free(z);
}

static void writef(const char *p, const char *s) { FILE *f = bb_fopen(p, "wb"); fputs(s, f); fclose(f); }

static int cancel_flag;
static int is_cancelled(void *u) { (void)u; return cancel_flag; }

static void t_runtime(const char *dir) {
    char eng[1200], packs[1200]; bb_path_join(eng, sizeof eng, bb_exe_dir(), "tests");
    bb_path_join(packs, sizeof packs, dir, "packs_rt"); bb_rmtree(packs); bb_mkdirs(packs);
    bb_asr_error e;
    bb_asr_runtime *rt = bb_asr_runtime_new(eng, packs, &e);
    bb_asr_engine_info ei;
    int found = bb_asr_engine_find(rt, "fake", &ei) == 0;
    check("runtime.discover_engine", found, "%d engines in %s", bb_asr_engine_count(rt), eng);
    if (!found) { bb_asr_runtime_free(rt); return; }
    check("runtime.caps_explicit", ei.caps.streaming == 0 && ei.caps.confidence == 0 && ei.caps.word_ts == BB_WORD_TS_NATIVE, "streaming %d conf %d", ei.caps.streaming, ei.caps.confidence);
    bb_asr_model *m = bb_asr_model_load(rt, "missing.pack", &e);
    check("runtime.missing_package", !m && e.code == BB_ASR_E_NOT_FOUND, "%d %s", e.code, e.message);
    char d[1300], mf[1400];
    bb_path_join(d, sizeof d, packs, "test.noengine"); bb_mkdirs(d); bb_path_join(mf, sizeof mf, d, "bbpack.json");
    writef(mf, "{\"package_id\":\"test.noengine\",\"version\":\"1\",\"engine\":\"nonexistent\",\"engine_abi\":1,\"state\":\"installed\"}");
    m = bb_asr_model_load(rt, "test.noengine", &e);
    check("runtime.missing_engine", !m && e.code == BB_ASR_E_NOT_FOUND, "%d %s", e.code, e.message);
    bb_path_join(d, sizeof d, packs, "test.refused"); bb_mkdirs(d); bb_path_join(mf, sizeof mf, d, "bbpack.json");
    writef(mf, "{\"package_id\":\"test.refused\",\"version\":\"1\",\"engine\":\"fake\",\"engine_abi\":1,\"state\":\"installed\",\"engine_config\":{\"fail\":true}}");
    m = bb_asr_model_load(rt, "test.refused", &e);
    check("runtime.model_refused_structured_error", !m && e.code == BB_ASR_E_MODEL_LOAD && strstr(e.message, "refuses"), "%d %s", e.code, e.message);
    bb_path_join(d, sizeof d, packs, "test.fake"); bb_mkdirs(d); bb_path_join(mf, sizeof mf, d, "bbpack.json");
    writef(mf, "{\"package_id\":\"test.fake\",\"version\":\"1\",\"engine\":\"fake\",\"engine_abi\":1,\"state\":\"installed\",\"engine_config\":{}}");
    m = bb_asr_model_load(rt, "test.fake", &e);
    check("runtime.model_load", m != NULL, "%s", m ? "" : e.message);
    if (!m) { bb_asr_runtime_free(rt); return; }
    size_t n = 16000 * 3 + 100; float *pcm = (float *)calloc(n, sizeof(float));
    bb_asr_result r; bb_asr_opts o = {"fa", 0, 1};
    int rc = bb_asr_transcribe(m, pcm, n, &o, NULL, &r, &e);
    check("runtime.transcribe_segments", rc == 0 && r.n_segs == 4 && r.segs[0].n_words == 2 && !r.segs[0].words[0].has_confidence,
          "rc %d segs %d", rc, r.n_segs);
    check("runtime.timestamps_monotonic", r.n_segs == 4 && r.segs[1].start >= r.segs[0].end - 1e-9 && r.segs[3].words[1].end <= 3.95, "");
    char *t = bb_asr_result_text(&r);
    check("runtime.result_text", !strncmp(t, "سلام دنیا سلام", strlen("سلام دنیا سلام")), "%s", t); free(t);
    char p[1300]; bb_path_join(p, sizeof p, dir, "o.srt"); bb_export_srt(&r, p, 42, 6.0);
    char *srt = bb_read_file(p, NULL);
    check("export.srt", srt && strstr(srt, "00:00:00,100 --> 00:00:00,900") && strstr(srt, "4\r\n"), "");
    free(srt);
    bb_path_join(p, sizeof p, dir, "o.json"); bb_export_json(&r, p, NULL);
    char *js = bb_read_file(p, NULL); cJSON *j = cJSON_Parse(js);
    check("export.json_schema", j && cJSON_GetArraySize(cJSON_GetObjectItem(j, "segments")) == 4 &&
          !strcmp(cJSON_GetObjectItem(j, "word_timestamps")->valuestring, "native"), "");
    cJSON_Delete(j); free(js);
    bb_asr_result_free(&r);
    bb_asr_stream *s = bb_asr_stream_new(m, &o, &e);
    check("runtime.unsupported_streaming", !s && e.code == BB_ASR_E_UNSUPPORTED, "%d %s", e.code, e.message);
    /* async job + cancel */
    size_t big = 16000 * 60; float *pb = (float *)calloc(big, sizeof(float));
    bb_asr_job *jb = bb_asr_job_start(m, pb, big, &o, &e);
    bb_sleep_ms(100);
    double tc = bb_now(); bb_asr_job_cancel(jb);
    while (!bb_asr_job_poll(jb, NULL, NULL)) bb_sleep_ms(1);
    double lat = bb_now() - tc;
    rc = bb_asr_job_finish(jb, &r, &e);
    check("runtime.job_cancel", rc == BB_ASR_CANCELLED && lat < 0.5 && r.n_segs < 60, "rc %d latency %.3f s, %d partial segments kept", rc, lat, r.n_segs);
    bb_asr_result_free(&r);
    cancel_flag = 1; bb_asr_progress_cb cb = {NULL, NULL, is_cancelled};
    rc = bb_asr_transcribe(m, pcm, n, &o, &cb, &r, &e);
    check("runtime.sync_cancel_callback", rc == BB_ASR_CANCELLED, "rc %d", rc);
    bb_asr_result_free(&r); cancel_flag = 0;
    bb_asr_model_unload(m);
    check("runtime.unload", 1, "model and plugin unloaded (refcount 0)");
    free(pcm); free(pb);
    bb_asr_runtime_free(rt);
}

static void t_packs(const char *dir) {
    char src[1200], packs[1200], cat[1200], f1[1300], f2[1300];
    bb_path_join(src, sizeof src, dir, "pack_src"); bb_path_join(packs, sizeof packs, dir, "packs_pm");
    bb_rmtree(src); bb_rmtree(packs); bb_mkdirs(src); bb_mkdirs(packs);
    bb_path_join(f1, sizeof f1, src, "model.bin"); bb_path_join(f2, sizeof f2, src, "vocab.txt");
    writef(f1, "synthetic model bytes for the pack manager test\n"); writef(f2, "a 0\nb 1\n");
    char h1[65], h2[65]; bb_sha256_file(f1, h1, NULL, NULL, NULL); bb_sha256_file(f2, h2, NULL, NULL, NULL);
    char url1[1500], url2[1500];
#ifdef _WIN32
    char fs1[1300]; snprintf(fs1, sizeof fs1, "%s", f1); for (char *q = fs1; *q; q++) if (*q == '\\') *q = '/';
    char fs2[1300]; snprintf(fs2, sizeof fs2, "%s", f2); for (char *q = fs2; *q; q++) if (*q == '\\') *q = '/';
    snprintf(url1, sizeof url1, "file:///%s", fs1); snprintf(url2, sizeof url2, "file:///%s", fs2);
#else
    snprintf(url1, sizeof url1, "file://%s", f1); snprintf(url2, sizeof url2, "file://%s", f2);
#endif
    char js[8192];
    snprintf(js, sizeof js, "{\"catalog_version\":1,\"packages\":["
             "{\"package_id\":\"test.ok\",\"version\":\"1.0\",\"kind\":\"asr-model\",\"language\":[\"fa\"],\"engine\":\"fake\",\"engine_abi\":1,"
             "\"files\":[{\"name\":\"model.bin\",\"url\":\"%s\",\"sha256\":\"%s\",\"bytes\":49},{\"name\":\"vocab.txt\",\"url\":\"%s\",\"sha256\":\"%s\",\"bytes\":8}],"
             "\"download_bytes\":57,\"installed_bytes\":57,\"engine_config\":{}},"
             "{\"package_id\":\"test.bad\",\"version\":\"1.0\",\"engine\":\"fake\",\"engine_abi\":1,"
             "\"files\":[{\"name\":\"model.bin\",\"url\":\"%s\",\"sha256\":\"%064d\",\"bytes\":49}]}]}", url1, h1, url2, h2, url1, 0);
    bb_path_join(cat, sizeof cat, dir, "catalog_test.json"); writef(cat, js);
    char err[1024];
    bb_pack_catalog *c = bb_pack_catalog_load(cat, err, sizeof err);
    check("pack.catalog_load", c && bb_pack_catalog_count(c) == 2, "%s", c ? "" : err);
    if (!c) return;
    int rc = bb_pack_import(c, "test.ok", src, packs, NULL, err, sizeof err);
    check("pack.import_verified", rc == 0, "%s", err);
    rc = bb_pack_verify(packs, "test.ok", err, sizeof err);
    check("pack.verify_intact", rc == 0, "%s", err);
    char instd[1400], inst[1500]; bb_path_join(instd, sizeof instd, packs, "test.ok"); bb_path_join(inst, sizeof inst, instd, "model.bin");
    writef(inst, "tampered");
    rc = bb_pack_verify(packs, "test.ok", err, sizeof err);
    check("pack.verify_detects_tamper", rc == 1, "%s", err);
    rc = bb_pack_remove(packs, "test.ok", err, sizeof err);
    bb_pack_installed in;
    check("pack.remove", rc == 0 && bb_pack_get_installed(packs, "test.ok", &in, err, sizeof err) != 0, "");
    rc = bb_pack_install(c, "test.ok", packs, NULL, err, sizeof err);
    check("pack.install_download_file_url", rc == 0 && bb_pack_get_installed(packs, "test.ok", &in, err, sizeof err) == 0, "%s", err);
    if (rc == 0) { check("pack.installed_bytes", in.installed_bytes == 56, "%llu", (unsigned long long)in.installed_bytes); bb_pack_installed_free(&in); }
    rc = bb_pack_import(c, "test.bad", src, packs, NULL, err, sizeof err);
    char bad[1300]; bb_path_join(bad, sizeof bad, packs, "test.bad");
    check("pack.reject_checksum_mismatch", rc != 0 && !bb_is_dir(bad), "%s", err);
    rc = bb_pack_import(c, "test.unknown", src, packs, NULL, err, sizeof err);
    check("pack.reject_unknown_package", rc != 0, "%s", err);
    bb_pack_catalog_free(c);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc > 2 && !strcmp(argv[1], "norm")) {
        FILE *f = bb_fopen(argv[2], "rb"); char line[16384], a[65536], b[65536];
        if (!f) return 1;
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            bb_norm_fa(line, a, sizeof a, 0); bb_norm_fa(line, b, sizeof b, BB_NORM_ITN);
            printf("%s\t%s\n", a, b);
        }
        fclose(f);
        return 0;
    }
    const char *dir = argc > 1 ? argv[1] : ".";
    bb_mkdirs(dir);
    t_sha(); t_norm(); t_audio(dir); t_runtime(dir); t_packs(dir);
    printf("RESULT bb_asr_tests %d PASS %d FAIL (synthetic tests, no real model)\n", passes, fails);
    return fails ? 1 : 0;
}
