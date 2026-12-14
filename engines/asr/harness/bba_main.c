/* bbasr_harness — independent test/benchmark host for the asr@1 engine (PH06-H01). Never shipped in end-user packages.
 *
 *   bbasr_harness selftest --module DLL --packages ROOT --clip WAV --out DIR [--long-min N] [--cycles N]
 *   bbasr_harness bench    --module DLL --packages ROOT --model ID --list LIST.tsv --out RESULTS.jsonl [--repeat-first]
 *   bbasr_harness one      --module DLL --packages ROOT --model ID --wav WAV [--language fa|auto]
 *   bbasr_harness forcedcut --module DLL --packages ROOT --wav WAV --out DIR   (PH06-H02 R3 / F6, see tests/forced_cut)
 *
 * selftest writes DIR/results.json (one record per test: id, status PASS/FAIL, details) and the raw engine outputs
 * (DIR/out/<name>.json) that tests/check_outputs.py validates against the contract and compares across variants.
 * Source audio is supplied ONLY through independent synthetic bbf_pcm_source_v1 sources built here (a WAV decoded by
 * this harness, generated silence, an on-the-fly repeated clip); nothing goes through media@1. */
#include "bba_host.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UUID_T "5a6b7c8d-9e0f-4a5b-9c6d-7e8f9a0b1c2d"
#define UUID_C "9c8b7a6d-5e4f-4d3c-8b2a-1f0e9d8c7b6a"
#define UUID_A "7a8b9c0d-1e2f-4a7b-8c8d-9e0f1a2b3c4d"
#define UUID_R "8d9e0f1a-2b3c-4d8e-8f9a-0b1c2d3e4f60"
#define SHA_A "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"
#define M_V15 "bb.asr.fa.shenava-rizeh-v1.5"
#define M_ENFA "bb.asr.fa.tinyasr-en-fa"
#define M_V16 "bb.asr.fa.shenava-rizeh-v1.6"
#define MODULE_VERSION "1.1.0" /* PH06-H02: new executable -> new module/package version (1.0.0 stays the accepted one) */
#define MAX_US 9007199254740991LL  /* transcript.v1 time maximum (2^53-1 us) */

static const char *g_out = ".";
static FILE *g_res;
static int g_fail, g_pass, g_first = 1;
static const char *g_dll;

/* ------------------------------------------------------------------ helpers */
static float *read_wav(const char *path, int64_t *frames) {
    size_t n;
    unsigned char *b = (unsigned char *)bba_read_file(path, &n), *p, *end;
    int fmt = 0, ch = 0, bits = 0, rate = 0;
    float *out = NULL;
    *frames = 0;
    if (!b || n < 12 || memcmp(b, "RIFF", 4) || memcmp(b + 8, "WAVE", 4)) { free(b); return NULL; }
    p = b + 12;
    end = b + n;
    while (p + 8 <= end) {
        uint32_t sz = p[4] | p[5] << 8 | p[6] << 16 | (uint32_t)p[7] << 24;
        if (!memcmp(p, "fmt ", 4) && sz >= 16) {
            fmt = p[8] | p[9] << 8; ch = p[10] | p[11] << 8;
            rate = p[12] | p[13] << 8 | p[14] << 16 | p[15] << 24; bits = p[22] | p[23] << 8;
        } else if (!memcmp(p, "data", 4)) {
            int64_t i, cnt;
            if (sz > (uint32_t)(end - p - 8)) sz = (uint32_t)(end - p - 8);
            if (ch != 1 || rate != 16000 || !((fmt == 1 && bits == 16) || (fmt == 3 && bits == 32))) break;
            cnt = sz / (bits / 8);
            out = (float *)malloc((size_t)(cnt ? cnt : 1) * sizeof(float));
            for (i = 0; i < cnt; i++) {
                if (bits == 16) { int16_t v = (int16_t)(p[8 + 2 * i] | p[9 + 2 * i] << 8); out[i] = v / 32768.0f; }
                else memcpy(&out[i], p + 8 + 4 * i, 4);
            }
            *frames = cnt;
            break;
        }
        p += 8 + sz + (sz & 1);
    }
    free(b);
    return out;
}

static void req_transcribe(char *buf, size_t cap, const char *model, const char *lang, const char *timing, int64_t total,
                           int64_t start_us) {
    char tot[32];
    if (total < 0) snprintf(tot, sizeof tot, "null"); else snprintf(tot, sizeof tot, "%lld", (long long)total);
    snprintf(buf, cap,
             "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"" UUID_R "\",\"capability\":\"asr@1\","
             "\"operation\":\"transcribe\",\"input\":{\"schema\":\"blueberry.asr_transcribe_request.v1\","
             "\"transcript_id\":\"" UUID_T "\",\"content_id\":\"" UUID_C "\",\"source\":{\"asset_id\":\"" UUID_A "\","
             "\"asset_sha256\":\"" SHA_A "\",\"audio_stream\":1,\"range_us\":null},\"audio\":{\"transport\":\"host_pcm_stream\","
             "\"sample_rate\":16000,\"channels\":1,\"sample_format\":\"f32\",\"total_frames\":%s,\"start_us\":%lld},"
             "\"language\":\"%s\",\"model_package_id\":\"%s\",\"word_timing\":\"%s\"},\"deadline_ms\":null}",
             tot, (long long)start_us, lang, model, timing);
}

static void save(const char *name, const char *json) {
    char p[1200];
    snprintf(p, sizeof p, "%s/out/%s.json", g_out, name);
    bba_write_file(p, json ? json : "null", json ? strlen(json) : 4);
}

static void record(const char *id, const char *title, int ok, const char *fmt, ...) {
    char d[2048], esc[4096];
    size_t i, j = 0;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(d, sizeof d, fmt, ap);
    va_end(ap);
    for (i = 0; d[i] && j < sizeof esc - 3; i++) {
        if (d[i] == '"' || d[i] == '\\') esc[j++] = '\\';
        if ((unsigned char)d[i] < 0x20) continue;
        esc[j++] = d[i];
    }
    esc[j] = 0;
    fprintf(g_res, "%s  {\"id\":\"%s\",\"title\":\"%s\",\"status\":\"%s\",\"details\":\"%s\"}", g_first ? "" : ",\n", id, title,
            ok ? "PASS" : "FAIL", esc);
    fflush(g_res);
    g_first = 0;
    ok ? g_pass++ : g_fail++;
    printf("%s %-4s %s — %s\n", ok ? "PASS" : "FAIL", id, title, d);
    fflush(stdout);
}

static int src_clean(const bba_source *s) {
    return s->reads_after_close == 0 && s->wrong_thread == 0 && s->over_max == 0 && s->bad_args == 0;
}

static int wait_idle(bba_host *h, int ms) {
    double t0 = bba_now_ms();
    while (h->desc->active_work(h->inst) != 0) {
        if (bba_now_ms() - t0 > ms) return 0;
        bba_sleep_ms(2);
    }
    return 1;
}

static int has(const char *s, const char *needle) { return s && strstr(s, needle) != NULL; }

/* ------------------------------------------------------------------ run one transcription of a source */
typedef struct run_res { int rc; char *out; double ms; char err[512]; } run_res;

static run_res run_src(bba_host *h, const char *model, const char *lang, const char *timing, bba_source *s,
                       bba_progress_rec *pr) {
    run_res r;
    char req[2048];
    bbf_progress p;
    bba_progress_rec local;
    memset(&r, 0, sizeof r);
    if (!pr) pr = &local;
    bba_progress_init(&p, pr);
    if (s->flag_cancel_at >= 0) s->cancel_flag = &pr->cancel;
    req_transcribe(req, sizeof req, model, lang, timing, s->pcm.total_frames, s->pcm.start_us);
    r.rc = bba_transcribe(h, req, s, &p, &r.out, r.err, sizeof r.err, &r.ms);
    return r;
}

static void freeout(bba_host *h, run_res *r) { if (r->out) h->asr->free_mem(r->out); r->out = NULL; }

/* ------------------------------------------------------------------ cancellation during inference */
typedef struct cancel_ctx { bba_progress_rec *pr; int after_ms; double set_at; } cancel_ctx;
static void canceller(void *a) {
    cancel_ctx *c = (cancel_ctx *)a;
    bba_sleep_ms(c->after_ms);
    c->set_at = bba_now_ms();
    c->pr->cancel = 1;
}

typedef struct ca_ctx { bba_host *h; int after_ms; double set_at; } ca_ctx;
static void cancel_all_after(void *a) {
    ca_ctx *c = (ca_ctx *)a;
    bba_sleep_ms(c->after_ms);
    c->set_at = bba_now_ms();
    c->h->desc->cancel_all(c->h->inst);
}

typedef struct conc_ctx { bba_host *h; const float *clip; int64_t n; run_res r; } conc_ctx;
static void conc_worker(void *a) {
    conc_ctx *c = (conc_ctx *)a;
    bba_source s;
    bba_source_init(&s, SRC_WAV, c->clip, c->n, c->n, 1, 0);
    c->r = run_src(c->h, M_V15, "fa", "preferred", &s, NULL);
}

/* ------------------------------------------------------------------ selftest */
static int selftest(const char *packages, const char *clip_path, int long_min, int cycles) {
    bba_host h;
    char err[512], req[2048], p[1200], *out = NULL;
    int rc, i;
    int64_t n;
    float *clip = read_wav(clip_path, &n);
    bba_mem m0, m1;
    run_res base, r;
    bba_source s;
    snprintf(p, sizeof p, "%s/out", g_out);
    bba_mkdirs(p);
    snprintf(p, sizeof p, "%s/results.json", g_out);
    g_res = fopen(p, "w");
    fprintf(g_res, "{\"tests\": [\n");
    snprintf(g_packages_root, sizeof g_packages_root, "%s", packages);
    if (!clip) { record("S00", "speech clip readable", 0, "cannot read %s", clip_path); goto done; }

    /* ---------------- H1: module + capability */
    {
        bbf_module_entry_fn entry;
        bba_lib *l = bba_lib_open(g_dll, err, sizeof err);
        const bbf_module_desc *d1 = NULL, *d2 = NULL;
        entry = l ? (bbf_module_entry_fn)bba_lib_sym(l, BBF_MODULE_ENTRY_SYMBOL) : NULL;
        if (entry) { d1 = entry(1); d2 = entry(2); }
        record("A01", "module entry + descriptor (module ABI 1)",
               entry && d1 && !d2 && d1->abi == 1 && d1->size == sizeof(bbf_module_desc) && !strcmp(d1->id, "module.asr") &&
                   !strcmp(d1->version, MODULE_VERSION) && !strcmp(d1->provides, "asr@1") && !strcmp(d1->requires_caps, "") &&
                   d1->core_api_min == 1 && d1->core_api_max == 1,
               "entry(1)=%p entry(2)=%p size=%u (C sizeof %u) id=%s version=%s provides=%s requires='%s'", (void *)d1, (void *)d2,
               d1 ? d1->size : 0, (unsigned)sizeof(bbf_module_desc), d1 ? d1->id : "", d1 ? d1->version : "", d1 ? d1->provides : "",
               d1 ? d1->requires_caps : "");
        if (d1) {
            bbf_host_api bad;
            bbf_module_inst *mi = NULL;
            memset(&bad, 0, sizeof bad);
            bad.abi = 2; bad.size = sizeof bad; bad.core_api = 1;
            rc = d1->create(&bad, "", &mi, err, sizeof err);
            record("A02", "create refuses an incompatible host ABI", rc == BBF_E_INCOMPATIBLE && !mi, "rc=%d err=%s", rc, err);
        }
        bba_lib_close(l);
    }
    if ((rc = bba_host_load(&h, g_dll, err, sizeof err)) != BBF_OK) { record("A03", "load + create + query asr@1", 0, "rc=%d %s", rc, err); goto done; }
    {
        bbf_module_inst *mi2 = NULL;
        int rc2 = h.desc->create(&h.api, "", &mi2, err, sizeof err);
        record("A03", "load + create + query asr@1 (table size == C sizeof(bbf_asr_v1), >= BBF_ASR_V1_MIN_SIZE)",
               h.asr->abi == 1 && h.asr->size == sizeof(bbf_asr_v1) && h.asr->size >= BBF_ASR_V1_MIN_SIZE && h.asr->describe &&
                   h.asr->run && h.asr->free_mem && h.asr->transcribe && !h.desc->query(h.inst, "media@1") &&
                   !h.desc->query(h.inst, "asr@2") && rc2 == BBF_E_STATE && !mi2,
               "table abi=%u size=%u sizeof=%u min=%u; second create rc=%d", h.asr->abi, h.asr->size,
               (unsigned)sizeof(bbf_asr_v1), (unsigned)BBF_ASR_V1_MIN_SIZE, rc2);
    }
    rc = h.asr->describe(h.inst, &out);
    save("describe", out);
    record("A04", "describe -> engine_manifest.v1 (producer-owned, free_mem)", rc == 0 && has(out, "\"table_min_size\":40") &&
           h.desc->active_work(h.inst) == 1, "rc=%d active_work while held=%d", rc, h.desc->active_work(h.inst));
    h.asr->free_mem(out);
    out = NULL;
    record("A05", "free_mem releases; active_work back to 0", h.desc->active_work(h.inst) == 0, "active_work=%d", h.desc->active_work(h.inst));

    {
        const char *lm = "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"" UUID_R "\",\"capability\":\"asr@1\","
                         "\"operation\":\"list_models\",\"input\":{\"schema\":\"blueberry.asr_list_models_request.v1\","
                         "\"language\":\"fa\"},\"deadline_ms\":600000}";
        const char *lm_all = "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"" UUID_R "\",\"capability\":\"asr@1\","
                             "\"operation\":\"list_models\",\"input\":{\"schema\":\"blueberry.asr_list_models_request.v1\","
                             "\"language\":null},\"deadline_ms\":null}";
        const char *lm_bad = "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"" UUID_R "\",\"capability\":\"asr@1\","
                             "\"operation\":\"list_models\",\"input\":{\"schema\":\"blueberry.asr_list_models_request.v1\"},"
                             "\"deadline_ms\":600000}";
        const char *bad_op = "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"" UUID_R "\",\"capability\":\"asr@1\","
                             "\"operation\":\"compose\",\"input\":{},\"deadline_ms\":null}";
        rc = h.asr->run(h.inst, lm, NULL, 0, NULL, &out, err, sizeof err);
        save("list_models_fa", out);
        record("A06", "run(list_models, fa): installed valid packs only", rc == 0 && has(out, M_V15) && has(out, M_V16) &&
               has(out, M_ENFA) && !has(out, "bb.asr.test.other-engine") && !has(out, "bb.asr.test.future-abi") &&
               !has(out, "bb.asr.test.truncated") && !has(out, "bb.asr.test.missing-vad") && !has(out, "bb.asr.test.lang-mismatch"),
               "rc=%d (hash-level corruption is detected at load, not by listing)", rc);
        h.asr->free_mem(out); out = NULL;
        rc = h.asr->run(h.inst, lm_all, NULL, 0, NULL, &out, err, sizeof err);
        save("list_models_all", out);
        h.asr->free_mem(out); out = NULL;
        rc = h.asr->run(h.inst, lm_bad, NULL, 0, NULL, &out, err, sizeof err);
        save("list_models_invalid", out);
        record("A07", "invalid request -> BBF_E_ARG with error result (output null)", rc == BBF_E_ARG && has(out, "\"output\":null") &&
               has(out, "BBF_E_ARG"), "rc=%d err=%s", rc, err);
        h.asr->free_mem(out); out = NULL;
        rc = h.asr->run(h.inst, bad_op, NULL, 0, NULL, &out, err, sizeof err);
        record("A08", "undeclared operation refused", rc == BBF_E_ARG, "rc=%d err=%s", rc, err);
        h.asr->free_mem(out); out = NULL;
        rc = h.asr->run(h.inst, "{not json", NULL, 0, NULL, &out, err, sizeof err);
        record("A09", "malformed JSON -> BBF_E_FORMAT, no result", rc == BBF_E_FORMAT && !out, "rc=%d err=%s", rc, err);
        req_transcribe(req, sizeof req, M_V15, "fa", "preferred", 16000, 0);
        rc = h.asr->run(h.inst, req, NULL, 0, NULL, &out, err, sizeof err);
        record("A10", "transcribe through run() -> BBF_E_UNSUPPORTED (needs the PCM table call)", rc == BBF_E_UNSUPPORTED, "rc=%d", rc);
        h.asr->free_mem(out); out = NULL;
    }
    /* model errors */
    {
        static const struct { const char *id, *model; int want; const char *title; } me[] = {
            { "A11", "bb.asr.fa.not-installed", BBF_E_UNAVAILABLE, "missing model -> BBF_E_UNAVAILABLE" },
            { "A12", "bb.asr.test.other-engine", BBF_E_INCOMPATIBLE, "model pack for another engine -> BBF_E_INCOMPATIBLE" },
            { "A13", "bb.asr.test.future-abi", BBF_E_INCOMPATIBLE, "model pack engine_abi 2 -> BBF_E_INCOMPATIBLE" },
            { "A14", "bb.asr.test.flipped", BBF_E_VERIFY, "model file content != signed SHA-256 -> BBF_E_VERIFY" },
            { "A15", "bb.asr.test.truncated", BBF_E_VERIFY, "truncated model file -> BBF_E_VERIFY" },
            { "A16", "bb.asr.test.missing-vad", BBF_E_UNAVAILABLE, "missing dependency file (VAD) -> BBF_E_UNAVAILABLE" },
            { "A17", "bb.asr.test.garbage", BBF_E_FORMAT, "hash-consistent garbage model -> BBF_E_FORMAT, no crash" },
            { "A18", "bb.asr.test.lang-mismatch", BBF_E_INCOMPATIBLE, "descriptor language absent from the model -> BBF_E_INCOMPATIBLE" },
        };
        for (i = 0; i < (int)(sizeof me / sizeof me[0]); i++) {
            bba_source_init(&s, SRC_WAV, clip, n, n, 1, 0);
            r = run_src(&h, me[i].model, !strcmp(me[i].id, "A18") ? "ar" : "fa", "preferred", &s, NULL);
            snprintf(p, sizeof p, "err_%s", me[i].id);
            save(p, r.out);
            {
                int got_result = r.out && has(r.out, "\"output\":null");
                freeout(&h, &r);
                record(me[i].id, me[i].title, r.rc == me[i].want && got_result && s.reads == 0 && wait_idle(&h, 2000),
                       "rc=%d reads=%d err=%s", r.rc, s.reads, r.err);
            }
        }
        bba_source_init(&s, SRC_WAV, clip, n, n, 1, 0);
        r = run_src(&h, M_V15, "ar", "preferred", &s, NULL);
        record("A19", "language the model lacks -> BBF_E_UNSUPPORTED", r.rc == BBF_E_UNSUPPORTED, "rc=%d err=%s", r.rc, r.err);
        freeout(&h, &r);
        bba_source_init(&s, SRC_WAV, clip, n, n, 1, 0);
        s.pcm.total_frames = n + 1;
        req_transcribe(req, sizeof req, M_V15, "fa", "preferred", n, 0);
        rc = bba_transcribe(&h, req, &s, NULL, &out, err, sizeof err, NULL);
        record("A20", "request audio disagrees with the PCM source -> BBF_E_ARG (no reads)", rc == BBF_E_ARG && s.reads == 0, "rc=%d err=%s", rc, err);
        h.asr->free_mem(out); out = NULL;
        bba_source_init(&s, SRC_WAV, clip, n, n, 1, 0);
        s.pcm.abi = 2;
        rc = bba_transcribe(&h, req, &s, NULL, &out, err, sizeof err, NULL);
        record("A21", "PCM source with a foreign abi -> BBF_E_INCOMPATIBLE", rc == BBF_E_INCOMPATIBLE && !out, "rc=%d", rc);
    }

    /* ---------------- H2/H3: transport + canonical output (default model, cold then warm) */
    bba_mem_now(&m0);
    bba_source_init(&s, SRC_WAV, clip, n, n, 1, 0);
    base = run_src(&h, M_V15, "fa", "preferred", &s, NULL);
    save("p01_full", base.out);
    record("P01", "transcribe speech clip, full 480000-frame pulls (cold load)", base.rc == 0 && base.out && has(base.out, "\"words\":[{") &&
           src_clean(&s) && s.max_req <= BBF_ASR_PCM_MAX_PULL_FRAMES, "rc=%d %.0f ms reads=%d max_req=%u clip=%.2fs err=%s",
           base.rc, base.ms, s.reads, s.max_req, n / 16000.0, base.err);
    freeout(&h, &base);
    {
        double cold = base.ms;
        bba_source_init(&s, SRC_WAV, clip, n, n, 1, 0);
        r = run_src(&h, M_V15, "fa", "preferred", &s, NULL);
        save("p01_warm", r.out);
        record("L01", "warm transcription (model resident) is faster than cold", r.rc == 0 && r.ms < cold,
               "cold %.0f ms, warm %.0f ms, audio %.2f s, warm RTF %.4f", cold, r.ms, n / 16000.0, r.ms / 1000.0 / (n / 16000.0));
        freeout(&h, &r);
    }
    {
        static const struct { const char *id, *name; bba_pull_mode mode; const char *title; } pm[] = {
            { "P02", "p02_random", PULL_RANDOM, "partial, variable-sized reads (1..max frames)" },
            { "P03", "p03_tiny", PULL_TINY, "tiny 160-frame reads" },
        };
        for (i = 0; i < 2; i++) {
            bba_progress_rec pr;
            bba_source_init(&s, SRC_WAV, clip, n, n, 1, 0);
            s.mode = pm[i].mode;
            r = run_src(&h, M_V15, "fa", "preferred", &s, &pr);
            save(pm[i].name, r.out);
            record(pm[i].id, pm[i].title, r.rc == 0 && src_clean(&s) && pr.bad_thread == 0 && pr.non_monotonic == 0,
                   "rc=%d reads=%d progress reports=%d (other-thread %d, regressions %d)", r.rc, s.reads, pr.reports, pr.bad_thread,
                   pr.non_monotonic);
            freeout(&h, &r);
        }
    }
    bba_source_init(&s, SRC_WAV, clip, n, n, 1, 5000000);
    r = run_src(&h, M_V15, "fa", "preferred", &s, NULL);
    save("p04_start5s", r.out);
    record("P04", "host start_us 5 s: times are media-relative (checked by check_outputs: +5000000 us exactly)", r.rc == 0, "rc=%d", r.rc);
    freeout(&h, &r);
    bba_source_init(&s, SRC_WAV, clip, n, n, 0, 0);
    r = run_src(&h, M_V15, "fa", "preferred", &s, NULL);
    save("p05_unknown_total", r.out);
    record("P05", "unknown length (total_frames -1 / null)", r.rc == 0 && src_clean(&s), "rc=%d", r.rc);
    freeout(&h, &r);
    /* PH06-H01-CONT: total_frames is a host progress HINT (Media PR #39 §6.6: duration-derived), not a promise. A
     * stream that ends before (P13) or runs past (P14) the declared length is decoded exactly as delivered. */
    bba_source_init(&s, SRC_WAV, clip, n, n, 1, 0);
    s.pcm.total_frames = n + 32000;
    r = run_src(&h, M_V15, "fa", "preferred", &s, NULL);
    save("p13_hint_longer", r.out);
    record("P13", "declared total_frames 2 s longer than the stream (hint) -> OK, decoded as delivered", r.rc == 0 && src_clean(&s),
           "rc=%d declared=%lld delivered=%lld", r.rc, (long long)(n + 32000), (long long)n);
    freeout(&h, &r);
    bba_source_init(&s, SRC_WAV, clip, n, n, 1, 0);
    s.pcm.total_frames = n - 32000;
    r = run_src(&h, M_V15, "fa", "preferred", &s, NULL);
    save("p14_hint_shorter", r.out);
    record("P14", "declared total_frames 2 s shorter than the stream (hint) -> OK, nothing dropped", r.rc == 0 && src_clean(&s),
           "rc=%d declared=%lld delivered=%lld", r.rc, (long long)(n - 32000), (long long)n);
    freeout(&h, &r);
    /* PH06-H02 F1 (independent QA Q111/C01): output times must stay within transcript.v1's maximum 2^53-1 us. The
     * delivered audio (not the total_frames hint) decides: a stream that would end past the maximum is refused with
     * BBF_E_ARG and an error result (output null), never a clamped or schema-invalid transcript. */
    {
        int64_t dur_us = (n * 1000000 + 15999) / 16000; /* end of the delivered stream, rounded up */
        /* P15: Q111 reproduction - start 2^53-1-1 s, the whole clip (~longer than 1 s) */
        bba_source_init(&s, SRC_WAV, clip, n, n, 1, MAX_US - 1000000);
        r = run_src(&h, M_V15, "fa", "preferred", &s, NULL);
        save("p15_start_near_max_overflow", r.out);
        {
            int got = r.out && has(r.out, "\"output\":null") && has(r.out, "BBF_E_ARG");
            freeout(&h, &r);
            record("P15", "F1/Q111: start_us 2^53-1-1 s + longer stream -> BBF_E_ARG, error result, no transcript, stops reading",
                   r.rc == BBF_E_ARG && got && src_clean(&s) && s.pos < n + 1 && wait_idle(&h, 3000),
                   "rc=%d reads=%d pulled %lld/%lld err=%s", r.rc, s.reads, (long long)s.pos, (long long)n, r.err);
        }
        /* P16: same with unknown length (no hint at all): the delivered audio alone decides */
        bba_source_init(&s, SRC_WAV, clip, n, n, 0, MAX_US - 1000000);
        r = run_src(&h, M_V15, "fa", "preferred", &s, NULL);
        save("p16_start_near_max_unknown_total", r.out);
        {
            int got = r.out && has(r.out, "\"output\":null");
            freeout(&h, &r);
            record("P16", "F1: same with total_frames unknown -> BBF_E_ARG with error result", r.rc == BBF_E_ARG && got && src_clean(&s),
                   "rc=%d err=%s", r.rc, r.err);
        }
        /* P17: valid near-limit request - the stream ends 1 s before the maximum; the declared hint is 10x too long
         * (a hint never rejects); times = p01 + offset exactly (check_outputs T09) */
        bba_source_init(&s, SRC_WAV, clip, n, n, 1, MAX_US - dur_us - 1000000);
        s.pcm.total_frames = n * 10;
        r = run_src(&h, M_V15, "fa", "preferred", &s, NULL);
        save("p17_near_max_valid", r.out);
        record("P17", "F1: valid near-limit start_us (stream ends 1 s before 2^53-1 us; hint 10x too long) -> OK, offsets exact (T09)",
               r.rc == 0 && src_clean(&s), "rc=%d start_us=%lld err=%s", r.rc, (long long)(MAX_US - dur_us - 1000000), r.err);
        freeout(&h, &r);
        /* P18: hint claims a stream that would overflow, delivered audio fits -> OK (the hint is not a bound) */
        bba_source_init(&s, SRC_WAV, clip, n, n, 1, MAX_US - dur_us - 1000000);
        s.pcm.total_frames = (int64_t)16000 * 3600 * 24;
        r = run_src(&h, M_V15, "fa", "preferred", &s, NULL);
        save("p18_hint_overflows_stream_fits", r.out);
        record("P18", "F1: declared total_frames would pass the maximum but the delivered stream fits -> OK (decided by delivered audio)",
               r.rc == 0 && src_clean(&s), "rc=%d err=%s", r.rc, r.err);
        freeout(&h, &r);
        /* P19: stream grows past the maximum mid-way (start 2^53-1 - 2 s, 30-min looped source, unknown length): fails at
         * the first pull that crosses the limit, no decoding of the rest, worker drained */
        {
            bba_source ls;
            int64_t len = (int64_t)30 * 60 * 16000;
            double t0 = bba_now_ms();
            bba_source_init(&ls, SRC_LOOP, clip, n, len, 0, MAX_US - 2000000);
            ls.gap_frames = 16000;
            ls.mode = PULL_TINY;
            r = run_src(&h, M_V15, "fa", "preferred", &ls, NULL);
            save("p19_overflow_midstream", r.out);
            {
                int got = r.out && has(r.out, "\"output\":null");
                freeout(&h, &r);
                record("P19", "F1: stream crossing the maximum mid-stream -> BBF_E_ARG at the crossing pull, no later reads, drained",
                       r.rc == BBF_E_ARG && got && src_clean(&ls) && ls.pos <= 2 * 16000 + 160 && wait_idle(&h, 5000),
                       "rc=%d pulled %lld frames (limit reached after 32000) in %.0f ms", r.rc, (long long)ls.pos, bba_now_ms() - t0);
            }
        }
    }
    bba_source_init(&s, SRC_WAV, clip, n, n / 2, 1, 0);
    s.error_at = n / 4;
    s.error_status = BBF_E_IO;
    r = run_src(&h, M_V15, "fa", "preferred", &s, NULL);
    save("p06_read_error", r.out);
    {
        int got_result = r.out && has(r.out, "BBF_E_IO");
        freeout(&h, &r);
        record("P06", "source read error is propagated (BBF_E_IO), error result, no reads after it", r.rc == BBF_E_IO && got_result &&
               s.reads_after_close == 0 && s.pos == n / 4 && wait_idle(&h, 3000), "rc=%d reads=%d pos=%lld err=%s",
               r.rc, s.reads, (long long)s.pos, r.err);
    }
    bba_source_init(&s, SRC_WAV, clip, n, n, 1, 0);
    s.host_cancel_at = n / 3;
    r = run_src(&h, M_V15, "fa", "preferred", &s, NULL);
    record("P07", "host cancels in read() -> BBF_CANCELLED, no result", r.rc == BBF_CANCELLED && !r.out && src_clean(&s) &&
           wait_idle(&h, 3000), "rc=%d", r.rc);
    bba_source_init(&s, SRC_WAV, clip, n, n, 1, 0);
    s.mode = PULL_TINY;
    s.flag_cancel_at = n / 3;
    {
        double t0 = bba_now_ms();
        r = run_src(&h, M_V15, "fa", "preferred", &s, NULL);
        record("P08", "progress->cancel seen between pulls -> BBF_CANCELLED", r.rc == BBF_CANCELLED && !r.out && src_clean(&s) &&
               s.pos < n, "rc=%d stopped at %lld/%lld after %.0f ms", r.rc, (long long)s.pos, (long long)n, bba_now_ms() - t0);
    }
    wait_idle(&h, 3000);
    bba_source_init(&s, SRC_SILENCE, NULL, 0, 60 * 16000, 1, 0);
    r = run_src(&h, M_V15, "fa", "preferred", &s, NULL);
    save("p09_silence", r.out);
    record("P09", "60 s of silence -> OK, no words", r.rc == 0 && has(r.out, "\"words\":[]") && has(r.out, "\"segments\":[]"), "rc=%d", r.rc);
    freeout(&h, &r);
    bba_source_init(&s, SRC_SILENCE, NULL, 0, 0, 1, 0);
    r = run_src(&h, M_V15, "fa", "preferred", &s, NULL);
    save("p10_empty", r.out);
    record("P10", "immediate end of stream (0 frames) -> OK, empty transcript", r.rc == 0 && has(r.out, "\"words\":[]") && s.reads == 1,
           "rc=%d reads=%d", r.rc, s.reads);
    freeout(&h, &r);
    bba_source_init(&s, SRC_WAV, clip, n, n, 1, 0);
    r = run_src(&h, M_V15, "fa", "none", &s, NULL);
    save("p11_no_timing", r.out);
    record("P11", "word_timing none -> segments only", r.rc == 0 && has(r.out, "\"words\":[]") && has(r.out, "\"word_timing\":\"none\""), "rc=%d", r.rc);
    freeout(&h, &r);

    /* cancellation during inference: latency from flag to return, and drain of the decode worker */
    {
        bba_source ls;
        bba_progress_rec pr;
        cancel_ctx cc;
        bba_thread *t;
        double drain0, lat, drain;
        int64_t len = (int64_t)30 * 60 * 16000; /* long enough that a fast CPU cannot finish before the 1.5 s cancel (decode RTF ~0.01) */
        bba_source_init(&ls, SRC_LOOP, clip, n, len, 1, 0);
        ls.gap_frames = 16000;
        memset(&cc, 0, sizeof cc);
        cc.pr = &pr;
        cc.after_ms = 1500;
        {
            bbf_progress p;
            char *o = NULL;
            double t0;
            bba_progress_init(&p, &pr);
            t = bba_thread_start(canceller, &cc);
            req_transcribe(req, sizeof req, M_V15, "fa", "preferred", len, 0);
            ls.owner_thread = bba_thread_id();
            pr.owner_thread = ls.owner_thread;
            ls.valid = 1;
            t0 = bba_now_ms();
            rc = h.asr->transcribe(h.inst, req, &ls.pcm, &p, &o, err, sizeof err);
            ls.valid = 0;
            lat = bba_now_ms() - cc.set_at;
            (void)t0;
            bba_thread_join(t);
            drain0 = bba_now_ms();
            wait_idle(&h, 10000);
            drain = bba_now_ms() - drain0;
            record("H01", "cancel during inference: returns BBF_CANCELLED within 250 ms, worker drains, no later reads",
                   rc == BBF_CANCELLED && !o && lat <= 250.0 && src_clean(&ls) && h.desc->active_work(h.inst) == 0,
                   "rc=%d cancel latency %.1f ms, decode-worker drain %.0f ms, pulled %lld/%lld frames", rc, lat, drain,
                   (long long)ls.pos, (long long)len);
            {
                char m[128];
                snprintf(m, sizeof m, "{\"cancel_latency_ms\":%.1f,\"drain_ms\":%.0f}", lat, drain);
                save("h01_cancel_latency", m);
            }
        }
    }
    /* cancel_all (host-wide cancel of the module's running calls) */
    {
        bba_source ls;
        ca_ctx ca;
        bba_thread *t;
        int64_t len = (int64_t)30 * 60 * 16000; /* run 48317410261: 3 min finished before cancel_all on windows-2025 */
        bba_source_init(&ls, SRC_LOOP, clip, n, len, 1, 0);
        ls.gap_frames = 16000;
        ca.h = &h;
        ca.after_ms = 1500;
        t = bba_thread_start(cancel_all_after, &ca);
        r = run_src(&h, M_V15, "fa", "preferred", &ls, NULL);
        {
            double t_end = bba_now_ms();
            bba_thread_join(t);
            record("H02", "cancel_all() during inference -> BBF_CANCELLED within 250 ms, worker drains",
                   r.rc == BBF_CANCELLED && !r.out && t_end - ca.set_at <= 250.0 && wait_idle(&h, 10000) && src_clean(&ls),
                   "rc=%d latency %.1f ms", r.rc, t_end - ca.set_at);
        }
        freeout(&h, &r);
    }

    /* ---------------- long recording, bounded memory, absolute timing */
    {
        bba_source ls;
        int64_t gap = 16000, period = n + gap, len = (int64_t)long_min * 60 * 16000;
        bba_mem a, b;
        bba_mem_now(&a);
        bba_source_init(&ls, SRC_LOOP, clip, n, len, 1, 0);
        ls.gap_frames = gap;
        r = run_src(&h, M_V15, "fa", "preferred", &ls, NULL);
        bba_mem_now(&b);
        save("p12_long", r.out);
        {
            char m[512];
            snprintf(m, sizeof m, "{\"minutes\":%d,\"period_frames\":%lld,\"clip_frames\":%lld,\"ms\":%.0f,\"rtf\":%.4f,"
                     "\"ws_before_mb\":%.1f,\"ws_after_mb\":%.1f,\"peak_ws_mb\":%.1f,\"private_after_mb\":%.1f,\"peak_private_mb\":%.1f}",
                     long_min, (long long)period, (long long)n, r.ms, r.ms / 1000.0 / (len / 16000.0), a.ws_mb, b.ws_mb, b.peak_ws_mb,
                     b.private_mb, b.peak_private_mb);
            save("p12_long_meta", m);
        }
        record("P12", "long recording (synthetic loop) with bounded memory; repetition offsets checked by check_outputs",
               r.rc == 0 && src_clean(&ls) && ls.max_req <= BBF_ASR_PCM_MAX_PULL_FRAMES,
               "rc=%d %d min in %.1f s (RTF %.4f), reads=%d, WS %.1f -> %.1f MB, peak WS %.1f MB, private %.1f MB (peak %.1f)",
               r.rc, long_min, r.ms / 1000, r.ms / 1000.0 / (len / 16000.0), ls.reads, a.ws_mb, b.ws_mb, b.peak_ws_mb, b.private_mb,
               b.peak_private_mb);
        freeout(&h, &r);
    }

    /* ---------------- H4: lifecycle */
    {
        static const char *seq[] = { M_ENFA, M_V16, M_V15 };
        char names[3][32] = { "l02_enfa", "l02_v16", "l02_v15_again" };
        int ok = 1;
        bbf_mod_resources res;
        for (i = 0; i < 3; i++) {
            double t0 = bba_now_ms();
            bba_source_init(&s, SRC_WAV, clip, n, n, 1, 0);
            r = run_src(&h, seq[i], "fa", "preferred", &s, NULL);
            save(names[i], r.out);
            memset(&res, 0, sizeof res);
            res.abi = 1; res.size = sizeof res;
            h.desc->resources(h.inst, &res);
            printf("     switch to %s: rc=%d %.0f ms, resident %llu bytes, worker threads %d\n", seq[i], r.rc, bba_now_ms() - t0,
                   (unsigned long long)res.bytes_reserved, res.worker_threads);
            ok &= r.rc == 0 && res.bytes_reserved > 0;
            freeout(&h, &r);
        }
        record("L02", "model switching v1.5 -> en-fa -> v1.6 -> v1.5 (one resident model)", ok, "see outputs l02_*");
    }
    {
        int ok = 1, k;
        double ws0 = 0, ws1 = 0;
        for (k = 0; k < 10; k++) {
            bba_source_init(&s, SRC_WAV, clip, n, n, 1, 0);
            s.mode = (k & 1) ? PULL_RANDOM : PULL_FULL;
            r = run_src(&h, M_V15, "fa", "preferred", &s, NULL);
            ok &= r.rc == 0;
            if (k == 1) { save("l03_repeat1", r.out); bba_mem_now(&m1); ws0 = m1.private_mb; }
            if (k == 9) { save("l03_repeat9", r.out); bba_mem_now(&m1); ws1 = m1.private_mb; }
            freeout(&h, &r);
        }
        record("L03", "10 repeated transcriptions (alternating pull patterns)", ok,
               "private memory after #2 %.1f MB, after #10 %.1f MB (delta %+.1f MB)", ws0, ws1, ws1 - ws0);
    }
    {
        conc_ctx a, b;
        bba_thread *ta, *tb;
        memset(&a, 0, sizeof a); memset(&b, 0, sizeof b);
        a.h = b.h = &h; a.clip = b.clip = clip; a.n = b.n = n;
        ta = bba_thread_start(conc_worker, &a);
        tb = bba_thread_start(conc_worker, &b);
        bba_thread_join(ta);
        bba_thread_join(tb);
        save("l04_conc_a", a.r.out);
        save("l04_conc_b", b.r.out);
        record("L04", "two concurrent transcribe() calls: serialised (max_concurrent_jobs 1), both succeed",
               a.r.rc == 0 && b.r.rc == 0, "rc %d/%d, %.0f ms / %.0f ms", a.r.rc, b.r.rc, a.r.ms, b.r.ms);
        freeout(&h, &a.r);
        freeout(&h, &b.r);
    }
    {
        int ar;
        bba_source_init(&s, SRC_WAV, clip, n, n, 1, 0);
        r = run_src(&h, M_V15, "fa", "preferred", &s, NULL);
        {   /* a decode worker may still be exiting right after transcribe returns (it is counted until it has exited):
             * wait for it, so what remains is exactly the result string the host still holds */
            double t0 = bba_now_ms();
            while (h.desc->active_work(h.inst) > 1 && bba_now_ms() - t0 < 5000) bba_sleep_ms(2);
        }
        ar = h.desc->active_work(h.inst);
        h.desc->destroy(h.inst); /* host contract violation on purpose: must be refused while a result is held */
        record("L05", "unreleased result keeps active_work > 0; destroy() refused; free_mem(NULL/foreign) ignored",
               r.rc == 0 && ar == 1 && h.desc->active_work(h.inst) == 1, "active_work=%d", ar);
        h.asr->free_mem(NULL);
        {
            static char foreign[8];
            h.asr->free_mem(foreign);
        }
        freeout(&h, &r);
    }
    rc = bba_host_unload(&h);
#ifdef _WIN32
    record("L06", "unload: active_work 0, destroy, FreeLibrary; module image unmapped",
           rc == BBF_OK && !bba_lib_is_loaded(g_dll), "rc=%d still mapped=%d", rc, bba_lib_is_loaded(g_dll));
#else
    /* glibc keeps a library that registered thread-local destructors (Rust std) mapped after dlclose (NODELETE);
     * the unmapping requirement is checked on Windows only */
    record("L06", "unload: active_work 0, destroy, dlclose (Linux: image stays mapped by glibc TLS-dtor rule, informational)",
           rc == BBF_OK, "rc=%d still mapped=%d", rc, bba_lib_is_loaded(g_dll));
#endif
    {
        int ok = 1, k;
        bba_mem a, b, c;
        bba_mem_now(&a);
        for (k = 0; k < cycles; k++) {
            if (bba_host_load(&h, g_dll, err, sizeof err) != BBF_OK) { ok = 0; break; }
            bba_source_init(&s, SRC_WAV, clip, n, n, 1, 0);
            r = run_src(&h, k % 2 ? M_ENFA : M_V15, "fa", "preferred", &s, NULL);
            ok &= r.rc == 0;
            freeout(&h, &r);
            ok &= bba_host_unload(&h) == BBF_OK;
            if (k == 0) bba_mem_now(&b);
        }
        bba_mem_now(&c);
        {
            char m[512];
            snprintf(m, sizeof m, "{\"cycles\":%d,\"private_start_mb\":%.2f,\"private_after_1_mb\":%.2f,\"private_end_mb\":%.2f,"
                     "\"ws_end_mb\":%.2f,\"threads_start\":%d,\"threads_end\":%d,\"handles_start\":%d,\"handles_end\":%d}",
                     cycles, a.private_mb, b.private_mb, c.private_mb, c.ws_mb, a.threads, c.threads, a.handles, c.handles);
            save("l07_cycles", m);
        }
        record("L07", "repeated load/transcribe/unload cycles (cold model each time)", ok && c.threads <= a.threads,
               "%d cycles: private %.1f -> %.1f -> %.1f MB, threads %d -> %d, handles %d -> %d", cycles, a.private_mb, b.private_mb,
               c.private_mb, a.threads, c.threads, a.handles, c.handles);
    }
    (void)m0;
done:
    fprintf(g_res, "\n], \"pass\": %d, \"fail\": %d}\n", g_pass, g_fail);
    fclose(g_res);
    free(clip);
    printf("selftest: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

/* ------------------------------------------------------------------ bench: one transcription per list row */
static int bench(const char *packages, const char *model, const char *list, const char *out_path, const char *lang) {
    bba_host h;
    char err[512], line[4096];
    FILE *f = fopen(list, "r"), *o = fopen(out_path, "w");
    int k = 0, rc;
    bba_mem m;
    snprintf(g_packages_root, sizeof g_packages_root, "%s", packages);
    if (!f || !o) { fprintf(stderr, "cannot open list/out\n"); return 2; }
    {
        double t0 = bba_now_ms();
        if ((rc = bba_host_load(&h, g_dll, err, sizeof err)) != BBF_OK) { fprintf(stderr, "load: %d %s\n", rc, err); return 2; }
        bba_mem_now(&m);
        fprintf(o, "{\"event\":\"loaded\",\"model\":\"%s\",\"module_load_ms\":%.1f,\"ws_mb\":%.1f,\"private_mb\":%.1f}\n", model,
                bba_now_ms() - t0, m.ws_mb, m.private_mb);
    }
    while (fgets(line, sizeof line, f)) {
        char *id = line, *wav = strchr(line, '\t'), *nl;
        int64_t n;
        float *clip;
        bba_source s;
        run_res r;
        if (!wav) continue;
        *wav++ = 0;
        if ((nl = strpbrk(wav, "\r\n"))) *nl = 0;
        clip = read_wav(wav, &n);
        if (!clip) { fprintf(o, "{\"id\":\"%s\",\"rc\":-2}\n", id); continue; }
        bba_source_init(&s, SRC_WAV, clip, n, n, 1, 0);
        r = run_src(&h, model, lang, "preferred", &s, NULL);
        bba_mem_now(&m);
        fprintf(o, "{\"id\":\"%s\",\"rc\":%d,\"ms\":%.2f,\"audio_s\":%.3f,\"first\":%d,\"ws_mb\":%.1f,\"peak_ws_mb\":%.1f,"
                   "\"private_mb\":%.1f,\"peak_private_mb\":%.1f,\"result\":%s}\n",
                id, r.rc, r.ms, n / 16000.0, k == 0, m.ws_mb, m.peak_ws_mb, m.private_mb, m.peak_private_mb, r.out ? r.out : "null");
        fflush(o);
        freeout(&h, &r);
        free(clip);
        k++;
    }
    fclose(f);
    fclose(o);
    rc = bba_host_unload(&h);
    printf("bench %s: %d files, unload rc=%d\n", model, k, rc);
    return rc ? 1 : 0;
}

static int one(const char *packages, const char *model, const char *wav, const char *lang) {
    bba_host h;
    char err[512];
    int64_t n;
    float *clip = read_wav(wav, &n);
    bba_source s;
    run_res r;
    int rc;
    snprintf(g_packages_root, sizeof g_packages_root, "%s", packages);
    if (!clip) { fprintf(stderr, "cannot read %s\n", wav); return 2; }
    if ((rc = bba_host_load(&h, g_dll, err, sizeof err)) != BBF_OK) { fprintf(stderr, "load: %d %s\n", rc, err); return 2; }
    bba_source_init(&s, SRC_WAV, clip, n, n, 1, 0);
    r = run_src(&h, model, lang, "preferred", &s, NULL);
    printf("%s\n", r.out ? r.out : r.err);
    fprintf(stderr, "rc=%d %.0f ms for %.2f s\n", r.rc, r.ms, n / 16000.0);
    freeout(&h, &r);
    bba_host_unload(&h);
    free(clip);
    return r.rc ? 1 : 0;
}


/* ------------------------------------------------------------------ forced-cut coverage (PH06-H02 R3, QA finding F6)
 * Decodes a pause-free continuous-speech fixture (tests/forced_cut/make_fixture.py) so the window cut has to fall back
 * to the quietest point inside speech. Writes DIR/out/fc_*.json (transcripts), DIR/fc_runs.json (per run: rc, window
 * cuts as logged by the module, summary diagnostic) and DIR/results.json; tests/forced_cut/check_forced_cut.py
 * analyses them against the single-window reference. BB_ASR_WINDOW_S is the module's documented test-only knob
 * (30..600 s): unset = product 120 s windows; 600 = one window over the whole fixture (reference); 30 = more cuts. */
typedef struct fc_run { const char *name; int rc; char cuts[2048], diag[1024]; double ms; int forced, windows; } fc_run;
static fc_run g_fc[16];
static int g_nfc;

static void fc_parse(fc_run *f) {
    const char *w = strstr(f->diag, " windows (");
    const char *b = w;
    f->forced = w ? atoi(w + 10) : -1;
    while (b && b > f->diag && b[-1] != ' ') b--;
    f->windows = w ? atoi(b) : -1;
}

static fc_run *fc_do(bba_host *h, const char *name, const char *window_s, bba_source *s, bba_progress_rec *pr, run_res *keep) {
    fc_run *f = &g_fc[g_nfc++];
    run_res r;
    memset(f, 0, sizeof *f);
    f->name = name;
    g_cuts[0] = g_diag[0] = 0;
    bba_setenv("BB_ASR_WINDOW_S", window_s);
    r = run_src(h, M_V15, "fa", "preferred", s, pr);
    bba_setenv("BB_ASR_WINDOW_S", NULL);
    f->rc = r.rc;
    f->ms = r.ms;
    snprintf(f->cuts, sizeof f->cuts, "%s", g_cuts);
    snprintf(f->diag, sizeof f->diag, "%s", g_diag);
    fc_parse(f);
    {
        char nm[128];
        snprintf(nm, sizeof nm, "fc_%s", name);
        if (r.out) save(nm, r.out);
    }
    printf("     %s: rc=%d %.0f ms; cuts: %s; %s\n", name, r.rc, r.ms, f->cuts[0] ? f->cuts : "-", f->diag);
    if (keep) *keep = r; else freeout(h, &r);
    return f;
}

static int forcedcut(const char *packages, const char *wav) {
    bba_host h;
    char err[512], p[1200];
    int64_t n;
    float *x;
    bba_source s;
    bba_progress_rec pr;
    run_res r;
    fc_run *f;
    int i, rc;
    snprintf(p, sizeof p, "%s/out", g_out);
    bba_mkdirs(p);
    snprintf(p, sizeof p, "%s/results.json", g_out);
    g_res = fopen(p, "w");
    fprintf(g_res, "{\"tests\": [\n");
    snprintf(g_packages_root, sizeof g_packages_root, "%s", packages);
    x = read_wav(wav, &n);
    if (!x) { record("F00", "fixture readable", 0, "cannot read %s", wav); goto done; }
    if ((rc = bba_host_load(&h, g_dll, err, sizeof err)) != BBF_OK) { record("F00", "load", 0, "rc=%d %s", rc, err); goto done; }

    /* F01: product windows (120 s), full pulls, declared length -> the forced-cut fallback must run */
    bba_source_init(&s, SRC_WAV, x, n, n, 1, 0);
    f = fc_do(&h, "w120", NULL, &s, NULL, NULL);
    record("F01", "product 120 s windows on pause-free speech: forced cut(s) executed (window cut inside speech)",
           f->rc == 0 && f->forced >= 1 && src_clean(&s), "rc=%d, %d windows, %d forced cuts; cuts %s; %.1f s audio in %.0f ms",
           f->rc, f->windows, f->forced, f->cuts, n / 16000.0, f->ms);
    /* F02: single-window reference on identical audio (BB_ASR_WINDOW_S=600 > fixture length) */
    bba_source_init(&s, SRC_WAV, x, n, n, 1, 0);
    f = fc_do(&h, "w600", "600", &s, NULL, NULL);
    record("F02", "single 600 s window reference on identical audio (no cut)", f->rc == 0 && f->windows == 1 && f->forced == 0 && n <= 600 * 16000,
           "rc=%d, %d window(s)", f->rc, f->windows);
    /* F03: 30 s windows: many cuts, most of them forced (seam statistics) */
    bba_source_init(&s, SRC_WAV, x, n, n, 1, 0);
    f = fc_do(&h, "w30", "30", &s, NULL, NULL);
    record("F03", "30 s windows (test knob): many cuts inside speech", f->rc == 0 && f->forced >= 3,
           "rc=%d, %d windows, %d forced; cuts %s", f->rc, f->windows, f->forced, f->cuts);
    /* F04: identity under other pull patterns / unknown length / nonzero start_us (exact offsets, check_forced_cut FC03) */
    bba_source_init(&s, SRC_WAV, x, n, n, 0, 3600000000LL);
    s.mode = PULL_TINY;
    f = fc_do(&h, "w120_tiny_unknown_start1h", NULL, &s, NULL, NULL);
    record("F04", "same stream: 160-frame pulls, unknown length, start_us 1 h -> same cuts, same forced count", f->rc == 0 && src_clean(&s) &&
           !strcmp(f->cuts, g_fc[0].cuts), "rc=%d cuts %s", f->rc, f->cuts);
    {
        int64_t dur_us = (n * 1000000 + 15999) / 16000;
        bba_source_init(&s, SRC_WAV, x, n, n, 1, MAX_US - dur_us - 1000000);
        s.mode = PULL_RANDOM;
        f = fc_do(&h, "w120_random_nearmax", NULL, &s, NULL, NULL);
        record("F05", "same stream: random pulls, start_us near 2^53-1 (ends 1 s before) -> OK, same cuts", f->rc == 0 && src_clean(&s) &&
               !strcmp(f->cuts, g_fc[0].cuts), "rc=%d start_us=%lld", f->rc, (long long)(MAX_US - dur_us - 1000000));
    }
    /* F06/F07: cancellation while a forced-cut window is being decoded, then in the last window; drain + clean */
    {
        static const char *nm[2] = {"cancel_after_first_cut", "cancel_last_window"};
        int64_t at[2];
        /* the first window is cut (and handed to the decode worker) once 120 s are buffered: cancel 5 s later, while
         * that forced-cut window is decoding and the next one is being read */
        at[0] = (int64_t)125 * 16000;
        at[1] = n - 16000;
        for (i = 0; i < 2; i++) {
            double t0, drain;
            bba_source_init(&s, SRC_WAV, x, n, n, 1, 0);
            s.mode = PULL_TINY;
            s.flag_cancel_at = at[i];
            f = fc_do(&h, nm[i], NULL, &s, &pr, &r);
            t0 = bba_now_ms();
            {
                int idle = wait_idle(&h, 10000);
                drain = bba_now_ms() - t0;
                record(i ? "F07" : "F06", i ? "cancel in the last window -> BBF_CANCELLED, no result, worker drained, active_work 0"
                                            : "cancel right after a forced cut was dispatched -> BBF_CANCELLED, no result, drained",
                       r.rc == BBF_CANCELLED && !r.out && src_clean(&s) && idle && h.desc->active_work(h.inst) == 0 && f->forced >= 1,
                       "rc=%d cancel at frame %lld (pulled %lld) after %d forced cut(s), drain %.0f ms", r.rc, (long long)at[i],
                       (long long)s.pos, f->forced, drain);
            }
            freeout(&h, &r);
        }
    }
    /* F08: after the cancellations the next call reproduces F01 exactly (check_forced_cut FC03) */
    bba_source_init(&s, SRC_WAV, x, n, n, 1, 0);
    f = fc_do(&h, "w120_after_cancel", NULL, &s, NULL, NULL);
    record("F08", "after cancellations: identical cuts (transcript identity checked by FC03)", f->rc == 0 && !strcmp(f->cuts, g_fc[0].cuts),
           "rc=%d cuts %s", f->rc, f->cuts);
    rc = bba_host_unload(&h);
    record("F09", "clean unload after the forced-cut runs (active_work 0, destroy)", rc == BBF_OK, "rc=%d", rc);
    {
        FILE *o;
        snprintf(p, sizeof p, "%s/fc_runs.json", g_out);
        o = fopen(p, "w");
        fprintf(o, "{\"frames\": %lld, \"runs\": [\n", (long long)n);
        for (i = 0; i < g_nfc; i++)
            fprintf(o, "%s  {\"name\": \"%s\", \"rc\": %d, \"windows\": %d, \"forced\": %d, \"cuts\": \"%s\", \"ms\": %.0f}", i ? ",\n" : "",
                    g_fc[i].name, g_fc[i].rc, g_fc[i].windows, g_fc[i].forced, g_fc[i].cuts, g_fc[i].ms);
        fprintf(o, "\n]}\n");
        fclose(o);
    }
done:
    fprintf(g_res, "\n], \"pass\": %d, \"fail\": %d}\n", g_pass, g_fail);
    fclose(g_res);
    free(x);
    printf("forcedcut: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

static const char *opt(int argc, char **argv, const char *name, const char *def) {
    int i;
    for (i = 2; i < argc - 1; i++) if (!strcmp(argv[i], name)) return argv[i + 1];
    return def;
}

int main(int argc, char **argv) {
    const char *cmd = argc > 1 ? argv[1] : "";
    g_dll = opt(argc, argv, "--module", NULL);
    if (!g_dll) { fprintf(stderr, "usage: see bba_main.c\n"); return 2; }
    if (!strcmp(cmd, "selftest")) {
        g_out = opt(argc, argv, "--out", ".");
        return selftest(opt(argc, argv, "--packages", ""), opt(argc, argv, "--clip", ""), atoi(opt(argc, argv, "--long-min", "30")),
                        atoi(opt(argc, argv, "--cycles", "5")));
    }
    if (!strcmp(cmd, "bench"))
        return bench(opt(argc, argv, "--packages", ""), opt(argc, argv, "--model", M_V15), opt(argc, argv, "--list", ""),
                     opt(argc, argv, "--out", "bench.jsonl"), opt(argc, argv, "--language", "fa"));
    if (!strcmp(cmd, "forcedcut")) {
        g_out = opt(argc, argv, "--out", ".");
        return forcedcut(opt(argc, argv, "--packages", ""), opt(argc, argv, "--wav", ""));
    }
    if (!strcmp(cmd, "one"))
        return one(opt(argc, argv, "--packages", ""), opt(argc, argv, "--model", M_V15), opt(argc, argv, "--wav", ""),
                   opt(argc, argv, "--language", "fa"));
    fprintf(stderr, "unknown command %s\n", cmd);
    return 2;
}
