#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
/* bbsem_tests — component tests for engines/semantic (PH06-J01). Synthetic fixtures + the fake bbss plugin; no model
 * weights. Linked against the test-pins build of the library (BBSEM_TEST_PINS), so the fake fixture model is the
 * "pinned" model; the production library accepts only the frozen ShenavaSanj hashes (checked by T40).
 *   bbsem_tests FIXTURES_DIR FAKE_PLUGIN TMP_DIR [CONTRACT_FIXTURES_DIR]
 * Prints "PASS|FAIL Txx name — detail" per test and a summary; exit 1 on any FAIL. */
#include "bbsem.h"
#include "../src/bbsem_sha256.h"
#include "../src/bbsem_internal.h"
#include "../src/bbsem_pins.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(BBSEM_TESTS_RULES_ONLY) && defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-function"   /* model tests are compiled but not run in the Rules-only build */
#endif
#ifdef _WIN32
#include <windows.h>
static void setenv_(const char *k, const char *v) { SetEnvironmentVariableA(k, v && *v ? v : NULL); }
#else
static void setenv_(const char *k, const char *v) { if (v && *v) setenv(k, v, 1); else unsetenv(k); }
#endif

static int g_pass, g_fail;
static const char *FIX, *PLUGIN, *TMP, *CFIX;
static void rec(const char *id, const char *name, int ok, const char *fmt, ...) {
    char d[1024]; va_list ap; va_start(ap, fmt); vsnprintf(d, sizeof d, fmt, ap); va_end(ap);
    printf("%s %s %s — %s\n", ok ? "PASS" : "FAIL", id, name, d); fflush(stdout);
    if (ok) g_pass++; else g_fail++;
}
/* PH06-J02: the projection validates every required transcript member and the segment references (QA F5), so the
 * synthetic transcripts in these tests carry the full canonical member set with one segment s000001. */
#define TR_REQ "\"content_id\":null,\"source\":{\"asset_id\":\"7a8b9c0d-1e2f-4a7b-8c8d-9e0f1a2b3c4d\",\"asset_sha256\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\",\"audio_stream\":0,\"range_us\":null}," \
    "\"engine\":{\"id\":\"test\",\"version\":\"1\",\"package_id\":\"test\",\"package_version\":\"1\",\"word_timing\":\"native\"},\"low_confidence_threshold\":0.5," \
    "\"created_at\":\"2026-12-09T00:00:00Z\",\"segments\":[{\"id\":\"s000001\",\"start_us\":0,\"end_us\":100000000,\"text\":\"\",\"confidence\":null}],"
#define TR_HEAD "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"11111111-2222-4333-8444-555555555555\",\"language\":\"fa\",\"direction\":\"rtl\"," TR_REQ

/* the FIRST failed check of a test is reported (it is usually the cause of the rest) */
#define CHECK(c, ...) do { if (!(c)) { if (ok) snprintf(why, sizeof why, __VA_ARGS__); ok = 0; } } while (0)

/* ---------------------------------------------------------------- helpers */
static char *readall(const char *p, size_t *n) { return bbsem_read_file(p, n, 1u << 26); }
static int writeall(const char *p, const void *d, size_t n) { FILE *f = bbsem_fopen(p, "wb"); size_t w; if (!f) return -1; w = fwrite(d, 1, n, f); fclose(f); return w == n ? 0 : -1; }
static void pjoin(char *o, size_t cap, const char *a, const char *b) { snprintf(o, cap, "%s/%s", a, b); }
static int mkdir_(const char *p) {
#ifdef _WIN32
    return CreateDirectoryA(p, NULL) || GetLastError() == ERROR_ALREADY_EXISTS ? 0 : -1;
#else
    char cmd[2048]; snprintf(cmd, sizeof cmd, "mkdir -p '%s'", p); return system(cmd);
#endif
}
static void copyfile(const char *a, const char *b) { size_t n; char *d = readall(a, &n); if (d) { writeall(b, d, n); free(d); } }
/* make a model dir copy under TMP/name from the fixture fake model */
static void make_model(const char *name, char *out, size_t cap) {
    char src[1024], dst[1024]; const char *f[] = {"bbsem-model.json", "vocab.txt", "fake_int8.onnx"}; int i;
    pjoin(out, cap, TMP, name); mkdir_(out);
    for (i = 0; i < 3; i++) { snprintf(src, sizeof src, "%s/fake_model/%s", FIX, f[i]); pjoin(dst, sizeof dst, out, f[i]); copyfile(src, dst); }
}
static bbsem_input *mk(const char *const *texts, int n, const int64_t *gaps_us, const char *const *segs) {
    static bbsem_word w[512]; static char ids[512][16]; int i; int64_t t = 0; bbsem_err e; bbsem_input *in;
    memset(&e, 0, sizeof e);
    for (i = 0; i < n; i++) {
        snprintf(ids[i], 16, "w%06d", i + 1);
        w[i].id = ids[i]; w[i].text = texts[i]; w[i].segment_id = segs ? segs[i] : "s000001";
        w[i].start_us = t; w[i].end_us = t + 200000; t = w[i].end_us + (gaps_us ? gaps_us[i] : 50000);
    }
    in = bbsem_input_from_words("11111111-2222-4333-8444-555555555555", "fa", "rtl", w, n, NULL, NULL, &e);
    if (!in) printf("  mk failed: %s\n", e.msg);
    return in;
}
static bbsem_result *run(bbsem_ctx *c, bbsem_input *in, bbsem_provider_kind k, const bbsem_override *ov, int nov, int *rc, bbsem_err *e) {
    bbsem_options o; bbsem_result *r = NULL; bbsem_options_default(&o); o.provider = k;
    *rc = bbsem_analyze(c, in, &o, ov, nov, 1, NULL, &r, e);
    return r;
}
static bbsem_ctx *ctx_n(int maxc) { bbsem_ctx_config cc; memset(&cc, 0, sizeof cc); cc.max_concurrent = maxc; return bbsem_ctx_create(&cc); }
static int load_fake(bbsem_ctx *c, const char *dir, bbsem_err *e) { bbsem_model_spec sp; sp.model_dir = dir; sp.plugin_path = PLUGIN; sp.threads = 1; return bbsem_ctx_load_model(c, &sp, NULL, e); }
static double fake_score(int64_t id) { return (float)(((id * 37 + 11) % 97) / 97.0); }

/* ---------------------------------------------------------------- J1 projection */
static void t_projection(void) {
    char p[1024], why[512] = ""; size_t n; char *s; bbsem_err e; bbsem_input *in; int ok = 1, i;
    const char *ids[] = {"w000001", "w000002", "w000003", "w000004", "w000005", "w000006"};
    const char *tx[] = {"سلام", "به", "کافه", "بلوبری", "خوش", "آمدید"};
    const int64_t st[] = {120000, 520000, 660000, 1120000, 1900000, 2160000};
    memset(&e, 0, sizeof e);
    pjoin(p, sizeof p, CFIX, "transcript-fa.json"); s = readall(p, &n);
    in = s ? bbsem_input_from_transcript_json(s, n, "a5a5545c25d7453bddb09455f305da942718db177a452275506e0f69512e53b7", "rev-7", &e) : NULL;
    CHECK(in != NULL, "parse failed: %s", e.msg);
    if (in) {
        CHECK(bbsem_input_count(in) == 6, "count %d", bbsem_input_count(in));
        for (i = 0; i < 6 && i < bbsem_input_count(in); i++) {
            const bbsem_word *w = bbsem_input_word(in, i);
            CHECK(!strcmp(w->id, ids[i]) && !strcmp(w->text, tx[i]) && w->start_us == st[i], "word %d differs", i);
        }
        CHECK(!strcmp(bbsem_input_transcript_id(in), "5a6b7c8d-9e0f-4a5b-9c6d-7e8f9a0b1c2d"), "transcript id");
        CHECK(!strcmp(bbsem_input_language(in), "fa"), "language");
        CHECK(!strcmp(bbsem_input_host_revision(in), "rev-7"), "host revision");
        CHECK(strlen(bbsem_input_projection_sha256(in)) == 64, "projection digest");
    }
    rec("T01", "canonical transcript projection preserves id, ids, text bytes, order, timing, language, revision", ok, "%s", ok ? "6 words byte-identical" : why);
    bbsem_input_release(in); free(s);
}
static void t_invalid_inputs(void) {
    struct { const char *name; const char *json; int expect; } cases[] = {
        {"not json", "{", BBSEM_E_SCHEMA},
        {"wrong schema", "{\"schema\":\"blueberry.subtitle.v1\"}", BBSEM_E_SCHEMA},
        {"bad uuid", "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"X\",\"language\":\"fa\",\"direction\":\"rtl\"," TR_REQ "\"words\":[]}", BBSEM_E_SCHEMA},
        {"end<start", "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"11111111-2222-4333-8444-555555555555\",\"language\":\"fa\",\"direction\":\"rtl\"," TR_REQ "\"words\":[{\"id\":\"w000001\",\"text\":\"a\",\"start_us\":5,\"end_us\":4,\"confidence\":null,\"segment_id\":\"s000001\"}]}", BBSEM_E_SCHEMA},
        {"dup id", "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"11111111-2222-4333-8444-555555555555\",\"language\":\"fa\",\"direction\":\"rtl\"," TR_REQ "\"words\":[{\"id\":\"w000001\",\"text\":\"a\",\"start_us\":1,\"end_us\":4,\"confidence\":null,\"segment_id\":\"s000001\"},{\"id\":\"w000001\",\"text\":\"b\",\"start_us\":5,\"end_us\":6,\"confidence\":null,\"segment_id\":\"s000001\"}]}", BBSEM_E_SCHEMA},
        {"unordered", "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"11111111-2222-4333-8444-555555555555\",\"language\":\"fa\",\"direction\":\"rtl\"," TR_REQ "\"words\":[{\"id\":\"w000001\",\"text\":\"a\",\"start_us\":9,\"end_us\":10,\"confidence\":null,\"segment_id\":\"s000001\"},{\"id\":\"w000002\",\"text\":\"b\",\"start_us\":5,\"end_us\":6,\"confidence\":null,\"segment_id\":\"s000001\"}]}", BBSEM_E_SCHEMA},
        {"empty text", "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"11111111-2222-4333-8444-555555555555\",\"language\":\"fa\",\"direction\":\"rtl\"," TR_REQ "\"words\":[{\"id\":\"w000001\",\"text\":\"\",\"start_us\":1,\"end_us\":4,\"confidence\":null,\"segment_id\":\"s000001\"}]}", BBSEM_E_SCHEMA},
        {"confidence>1", "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"11111111-2222-4333-8444-555555555555\",\"language\":\"fa\",\"direction\":\"rtl\"," TR_REQ "\"words\":[{\"id\":\"w000001\",\"text\":\"a\",\"start_us\":1,\"end_us\":4,\"confidence\":1.5,\"segment_id\":\"s000001\"}]}", BBSEM_E_SCHEMA},
        {"bad word id", "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"11111111-2222-4333-8444-555555555555\",\"language\":\"fa\",\"direction\":\"rtl\"," TR_REQ "\"words\":[{\"id\":\"x1\",\"text\":\"a\",\"start_us\":1,\"end_us\":4,\"confidence\":null,\"segment_id\":\"s000001\"}]}", BBSEM_E_SCHEMA},
        {"fractional time", "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"11111111-2222-4333-8444-555555555555\",\"language\":\"fa\",\"direction\":\"rtl\"," TR_REQ "\"words\":[{\"id\":\"w000001\",\"text\":\"a\",\"start_us\":1.5,\"end_us\":4,\"confidence\":null,\"segment_id\":\"s000001\"}]}", BBSEM_E_SCHEMA},
    };
    int i, ok = 1; char why[512] = ""; bbsem_err e; static const char bad_utf8[] = "{\"schema\":\"blueberry.transcript.v1\",\"x\":\"\xC3\x28\"}";
    for (i = 0; i < (int)(sizeof cases / sizeof cases[0]); i++) {
        bbsem_input *in; memset(&e, 0, sizeof e);
        in = bbsem_input_from_transcript_json(cases[i].json, strlen(cases[i].json), NULL, NULL, &e);
        CHECK(!in && e.code == cases[i].expect, "%s: got %s", cases[i].name, in ? "accepted" : bbsem_status_name(e.code));
        bbsem_input_release(in);
    }
    memset(&e, 0, sizeof e);
    CHECK(!bbsem_input_from_transcript_json(bad_utf8, strlen(bad_utf8), NULL, NULL, &e) && e.code == BBSEM_E_SCHEMA, "invalid UTF-8 accepted");
    memset(&e, 0, sizeof e);
    CHECK(!bbsem_input_from_transcript_json("{}", 2, "XYZ", NULL, &e), "bad sha accepted");
    if (CFIX) {
        const char *neg[] = {"transcript-confidence-range.json", "transcript-word-ends-before-start.json"}; char p[1024]; size_t n; char *s;
        for (i = 0; i < 2; i++) { pjoin(p, sizeof p, CFIX, neg[i]); s = readall(p, &n); memset(&e, 0, sizeof e);
            CHECK(s && !bbsem_input_from_transcript_json(s, n, NULL, NULL, &e), "contract negative fixture %s accepted", neg[i]); free(s); }
    }
    rec("T02", "malformed/invalid transcripts rejected (schema, ids, order, timing, UTF-8, ASR confidence range, contract negatives)", ok, "%s", ok ? "13 negative cases" : why);
}

/* ---------------------------------------------------------------- J2 rules */
static void t_rules_basic(void) {
    const char *t[] = {"خب", "قیمت", "این", "گوشی", "فقط", "دوازده", "میلیون", "تومان", "است."};
    bbsem_ctx *c = ctx_n(2); bbsem_input *in = mk(t, 9, NULL, NULL); bbsem_err e; int rc, ok = 1, i, nh = 0; char why[512] = "";
    bbsem_result *r = run(c, in, BBSEM_PROVIDER_RULES, NULL, 0, &rc, &e);
    CHECK(r && rc == 0, "rc %d", rc);
    if (r) {
        const bbsem_rec *f = bbsem_result_find(r, "w000001"), *num = bbsem_result_find(r, "w000006"), *cur = bbsem_result_find(r, "w000008");
        CHECK(f->flags & BBSEM_F_FILLER, "filler not flagged");
        CHECK(f->highlight == 0 && f->emphasis < 0.05, "filler emphasised %.3f", f->emphasis);
        CHECK((num->flags & BBSEM_F_NUMBER) && (num->flags & BBSEM_F_PRICE) && (num->flags & BBSEM_F_QUANTITY), "number/price/quantity flags 0x%x", num->flags);
        CHECK((cur->flags & BBSEM_F_CURRENCY) && (cur->flags & BBSEM_F_PRICE), "currency flags");
        CHECK(num->importance >= 0.9 - 1e-9, "price number importance %.3f", num->importance);
        for (i = 0; i < 9; i++) {
            const bbsem_rec *x = bbsem_result_rec(r, i);
            CHECK(x->score_source == BBSEM_SRC_RULES && x->emphasis_source == BBSEM_SRC_RULES, "source not rules at %d", i);
            CHECK(!strcmp(x->word_id, bbsem_input_word(in, i)->id), "id order broken at %d", i);
            nh += x->highlight == 1;
        }
        CHECK(nh >= 1 && nh <= 3, "highlights %d", nh);
        CHECK(!strcmp(bbsem_result_provenance(r)->provider_id, "rules") && !strcmp(bbsem_result_provenance(r)->rules_version, BBSEM_RULES_VERSION), "provenance");
        CHECK(bbsem_result_rec(r, 8)->break_after == BBSEM_BREAK_SENTENCE, "final sentence boundary");
    }
    rec("T03", "rules: filler, numbers, price/quantity, currency, highlight budget, provenance, id order", ok, "%s", ok ? "ok" : why);
    bbsem_result_release(r); bbsem_input_release(in); bbsem_ctx_destroy(c);
}
static void t_rules_indicators(void) {
    const char *t[] = {"چرا", "نمی‌خوام", "اینو", "ببینم؟", "اصلا", "مهم", "نیست!", "iPhone", "15", "خیلی", "خوبه", "من", "من", "كتاب", "کتاب"};
    bbsem_ctx *c = ctx_n(2); bbsem_input *in = mk(t, 15, NULL, NULL); bbsem_err e; int rc, ok = 1; char why[512] = "";
    bbsem_result *r = run(c, in, BBSEM_PROVIDER_RULES, NULL, 0, &rc, &e);
    if (r) {
        const bbsem_rec *x;
        x = bbsem_result_rec(r, 0); CHECK(x->flags & BBSEM_F_QUESTION_WORD, "question word");
        x = bbsem_result_rec(r, 1); CHECK((x->flags & BBSEM_F_NEGATION) && (x->flags & BBSEM_F_ZWNJ), "negation+zwnj 0x%x", x->flags);
        x = bbsem_result_rec(r, 3); CHECK((x->flags & BBSEM_F_QUESTION_END) && x->break_after == BBSEM_BREAK_SENTENCE, "question end + sentence break");
        x = bbsem_result_rec(r, 6); CHECK((x->flags & BBSEM_F_EXCLAMATION) && (x->flags & BBSEM_F_NEGATION), "exclamation+negation 0x%x", x->flags);
        x = bbsem_result_rec(r, 5); CHECK(x->importance > 0.47 + 0.07, "intensifier target boost %.3f", x->importance);
        x = bbsem_result_rec(r, 7); CHECK((x->flags & BBSEM_F_LATIN) && x->importance >= 0.72 - 1e-9, "latin word floor");
        x = bbsem_result_rec(r, 8); CHECK(x->flags & BBSEM_F_NUMBER, "latin digits number");
        x = bbsem_result_rec(r, 12); CHECK((x->flags & BBSEM_F_REPEAT) && x->highlight != 1 && fabs(x->importance - bbsem_result_rec(r, 11)->importance * 0.5) < 1e-9, "stutter repeat demoted");
        x = bbsem_result_rec(r, 14); CHECK(x->flags & BBSEM_F_REPEAT, "Arabic kaf/yeh variant repeat detected");
        x = bbsem_result_rec(r, 13); CHECK(!strcmp(bbsem_input_word(in, 13)->text, "كتاب"), "source text modified");
    } else CHECK(0, "rc %d %s", rc, e.msg);
    rec("T04", "rules: question/negation/exclamation/intensifier, mixed script, ZWNJ, repeats, Arabic variants, text untouched", ok, "%s", ok ? "ok" : why);
    bbsem_result_release(r); bbsem_input_release(in); bbsem_ctx_destroy(c);
}
static void t_breaks(void) {
    const char *t[] = {"سلام،", "دوستان", "امروز", "دو", "ساعت", "وقت", "داریم.", "بعد", "میریم", "خونه"};
    const char *sg[] = {"s000001", "s000001", "s000001", "s000001", "s000001", "s000001", "s000001", "s000001", "s000002", "s000002"};
    int64_t gaps[] = {50000, 50000, 50000, 400000, 50000, 900000, 50000, 50000, 50000, 50000};
    bbsem_ctx *c = ctx_n(2); bbsem_input *in = mk(t, 10, gaps, sg); bbsem_err e; int rc, ok = 1; char why[512] = "";
    bbsem_result *r = run(c, in, BBSEM_PROVIDER_RULES, NULL, 0, &rc, &e);
    if (r) {
        CHECK(bbsem_result_rec(r, 0)->break_after == BBSEM_BREAK_PHRASE, "comma -> phrase");
        CHECK(bbsem_result_rec(r, 3)->break_after == BBSEM_BREAK_NONE, "number+unit kept together despite pause");
        CHECK(bbsem_result_rec(r, 5)->break_after == BBSEM_BREAK_SENTENCE, "long pause -> sentence");
        CHECK(bbsem_result_rec(r, 6)->break_after == BBSEM_BREAK_SENTENCE, "full stop -> sentence");
        CHECK(bbsem_result_rec(r, 7)->break_after == BBSEM_BREAK_SENTENCE, "segment change -> sentence");
        CHECK(bbsem_result_rec(r, 9)->break_after == BBSEM_BREAK_SENTENCE, "last word");
        CHECK(bbsem_result_rec(r, 2)->break_after == BBSEM_BREAK_NONE, "no spurious break");
    } else CHECK(0, "rc %d", rc);
    rec("T05", "phrase/sentence boundary recommendations (punctuation, pauses, segments, quantities)", ok, "%s", ok ? "ok" : why);
    bbsem_result_release(r); bbsem_input_release(in); bbsem_ctx_destroy(c);
}
static void t_determinism(void) {
    const char *t[] = {"این", "کرم", "ضدآفتاب", "جدید", "تا", "دوازده", "ساعت", "از", "پوست", "شما", "محافظت", "می‌کند."};
    bbsem_ctx *c = ctx_n(4); bbsem_input *in = mk(t, 12, NULL, NULL), *in2; bbsem_err e; int rc, ok = 1, k; char why[512] = "", h0[65], h1[65], p0[65];
    bbsem_result *r0 = run(c, in, BBSEM_PROVIDER_RULES, NULL, 0, &rc, &e), *r1;
    char *j0 = bbsem_result_to_json(r0, 0), *j1;
    bbsem_result_digest(r0, 6, h0); snprintf(p0, sizeof p0, "%s", bbsem_input_projection_sha256(in));
    for (k = 0; k < 50; k++) { r1 = run(c, in, BBSEM_PROVIDER_RULES, NULL, 0, &rc, &e); bbsem_result_digest(r1, 6, h1); CHECK(!strcmp(h0, h1), "run %d differs", k); bbsem_result_release(r1); }
    in2 = mk(t, 12, NULL, NULL); r1 = run(c, in2, BBSEM_PROVIDER_RULES, NULL, 0, &rc, &e); j1 = bbsem_result_to_json(r1, 0);
    CHECK(j0 && j1 && !strcmp(j0, j1), "equal input -> different JSON");
    CHECK(!strcmp(p0, bbsem_input_projection_sha256(in)), "input modified by analysis");
    CHECK(j0 && !strstr(j0, "start_us") && !strstr(j0, "\"text\"") && !strstr(j0, "color") && !strstr(j0, "font"), "result carries timing/text/visual fields");
    rec("T06", "rules deterministic: 50 repeats identical digest, equal inputs identical JSON, input untouched, no timing/text/visual fields", ok, "%s", ok ? h0 : why);
    free(j0); free(j1); bbsem_result_release(r0); bbsem_result_release(r1); bbsem_input_release(in); bbsem_input_release(in2); bbsem_ctx_destroy(c);
}
static void t_asr_conf_independent(void) {
    const char *a = "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"11111111-2222-4333-8444-555555555555\",\"language\":\"fa\",\"direction\":\"rtl\"," TR_REQ "\"words\":[{\"id\":\"w000001\",\"text\":\"قیمت\",\"start_us\":1,\"end_us\":4,\"confidence\":0.1,\"segment_id\":\"s000001\"},{\"id\":\"w000002\",\"text\":\"ده\",\"start_us\":5,\"end_us\":9,\"confidence\":null,\"segment_id\":\"s000001\"}]}";
    const char *b = "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"11111111-2222-4333-8444-555555555555\",\"language\":\"fa\",\"direction\":\"rtl\"," TR_REQ "\"words\":[{\"id\":\"w000001\",\"text\":\"قیمت\",\"start_us\":1,\"end_us\":4,\"confidence\":0.99,\"segment_id\":\"s000001\"},{\"id\":\"w000002\",\"text\":\"ده\",\"start_us\":5,\"end_us\":9,\"confidence\":0.5,\"segment_id\":\"s000001\"}]}";
    bbsem_err e; bbsem_input *ia = bbsem_input_from_transcript_json(a, strlen(a), NULL, NULL, &e), *ib = bbsem_input_from_transcript_json(b, strlen(b), NULL, NULL, &e);
    bbsem_ctx *c = ctx_n(2); int rc, ok = 1; char why[512] = "", ha[65] = "", hb[65] = "";
    bbsem_result *ra = ia ? run(c, ia, BBSEM_PROVIDER_RULES, NULL, 0, &rc, &e) : NULL, *rb = ib ? run(c, ib, BBSEM_PROVIDER_RULES, NULL, 0, &rc, &e) : NULL;
    CHECK(ra && rb, "analysis failed");
    if (ra && rb) { bbsem_result_digest(ra, 6, ha); bbsem_result_digest(rb, 6, hb); CHECK(!strcmp(ha, hb), "ASR confidence changed semantic output"); }
    CHECK(ia && ib && !strcmp(bbsem_input_projection_sha256(ia), bbsem_input_projection_sha256(ib)), "ASR confidence part of projection");
    rec("T07", "semantic output independent of ASR confidence (not carried, not confused)", ok, "%s", ok ? "identical" : why);
    bbsem_result_release(ra); bbsem_result_release(rb); bbsem_input_release(ia); bbsem_input_release(ib); bbsem_ctx_destroy(c);
}
static void t_timing_independent(void) {
    const char *t[] = {"این", "کرم", "جدید", "دوازده", "ساعت", "محافظت", "می‌کند."};
    int64_t g1[] = {10000, 10000, 10000, 10000, 10000, 10000, 10000}, g2[] = {90000, 120000, 60000, 30000, 100000, 150000, 1};
    bbsem_ctx *c = ctx_n(2); bbsem_input *a = mk(t, 7, g1, NULL), *b = mk(t, 7, g2, NULL); bbsem_err e; int rc, ok = 1, i; char why[512] = "";
    bbsem_result *ra = run(c, a, BBSEM_PROVIDER_RULES, NULL, 0, &rc, &e), *rb = run(c, b, BBSEM_PROVIDER_RULES, NULL, 0, &rc, &e);
    for (i = 0; i < 7; i++) {
        const bbsem_rec *x = bbsem_result_rec(ra, i), *y = bbsem_result_rec(rb, i);
        CHECK(x->importance == y->importance && x->emphasis == y->emphasis && x->flags == y->flags && x->break_after == y->break_after, "word %d depends on sub-threshold timing", i);
    }
    CHECK(strcmp(bbsem_input_projection_sha256(a), bbsem_input_projection_sha256(b)) != 0, "timing not bound in projection digest");
    rec("T08", "semantic scores independent of speech timing (timing only read for boundaries, bound in revision digest)", ok, "%s", ok ? "ok" : why);
    bbsem_result_release(ra); bbsem_result_release(rb); bbsem_input_release(a); bbsem_input_release(b); bbsem_ctx_destroy(c);
}

/* ---------------------------------------------------------------- J5 overrides */
static void t_overrides(void) {
    const char *t[] = {"خب", "قیمت", "این", "گوشی", "فقط", "دوازده", "میلیون", "تومان", "است."};
    bbsem_override ov[4]; bbsem_ctx *c = ctx_n(2); bbsem_input *in = mk(t, 9, NULL, NULL); bbsem_err e; int rc, ok = 1, k; char why[512] = "", h0[65], h1[65];
    bbsem_result *r, *r2;
    memset(ov, 0, sizeof ov);
    ov[0].word_id = "w000001"; ov[0].set_emphasis = 1; ov[0].emphasis = 0.95; ov[0].set_highlight = 1; ov[0].highlight = 1; ov[0].approved = 1;
    ov[1].word_id = "w000006"; ov[1].set_highlight = 1; ov[1].highlight = 0;
    ov[2].word_id = "w000003"; ov[2].set_break = 1; ov[2].break_after = BBSEM_BREAK_PHRASE;
    ov[3].word_id = "w999999"; ov[3].set_emphasis = 1; ov[3].emphasis = 0.1;
    r = run(c, in, BBSEM_PROVIDER_RULES, ov, 4, &rc, &e);
    CHECK(r != NULL, "rc %d %s", rc, e.msg);
    if (r) {
        const bbsem_rec *a = bbsem_result_find(r, "w000001"), *b = bbsem_result_find(r, "w000006"), *d = bbsem_result_find(r, "w000003");
        CHECK(a->emphasis == 0.95 && a->highlight == 1 && a->emphasis_source == BBSEM_SRC_OVERRIDE && a->highlight_source == BBSEM_SRC_OVERRIDE && a->approved, "approved filler override lost");
        CHECK(a->score_source == BBSEM_SRC_RULES, "override relabelled provider score");
        CHECK(b->highlight == 0 && b->highlight_source == BBSEM_SRC_OVERRIDE, "highlight-off override lost");
        CHECK(d->break_after == BBSEM_BREAK_PHRASE && d->break_source == BBSEM_SRC_OVERRIDE, "break override lost");
        CHECK(bbsem_result_orphan_overrides(r) == 1, "orphan count %d", bbsem_result_orphan_overrides(r));
        bbsem_result_digest(r, 6, h0);
        for (k = 0; k < 10; k++) { r2 = run(c, in, BBSEM_PROVIDER_RULES, ov, 4, &rc, &e); bbsem_result_digest(r2, 6, h1); CHECK(!strcmp(h0, h1), "re-analysis changed overridden result"); bbsem_result_release(r2); }
    }
    { bbsem_override bad = {0}; bad.word_id = "w000001"; bad.set_emphasis = 1; bad.emphasis = 1.5; r2 = run(c, in, BBSEM_PROVIDER_RULES, &bad, 1, &rc, &e); CHECK(!r2 && rc == BBSEM_E_ARG, "emphasis 1.5 accepted"); }
    { bbsem_override dup[2]; memset(dup, 0, sizeof dup); dup[0].word_id = dup[1].word_id = "w000002"; dup[0].set_emphasis = dup[1].set_emphasis = 1; r2 = run(c, in, BBSEM_PROVIDER_RULES, dup, 2, &rc, &e); CHECK(!r2 && rc == BBSEM_E_ARG, "duplicate override accepted"); }
    { bbsem_override empty = {0}; empty.word_id = "w000002"; empty.approved = 1; r2 = run(c, in, BBSEM_PROVIDER_RULES, &empty, 1, &rc, &e); CHECK(!r2 && rc == BBSEM_E_ARG, "empty approval accepted"); }
    rec("T09", "manual overrides/approved decisions survive re-analysis, sources distinguished, orphans reported, invalid rejected", ok, "%s", ok ? "ok" : why);
    bbsem_result_release(r); bbsem_input_release(in); bbsem_ctx_destroy(c);
}

/* ---------------------------------------------------------------- J3/J4 model path with the fake provider */
static void t_no_model(void) {
    const char *t[] = {"سلام", "به", "کافه"}; bbsem_ctx *c = ctx_n(2); bbsem_input *in = mk(t, 3, NULL, NULL); bbsem_err e; int rc, ok = 1; char why[512] = "";
    bbsem_result *r = run(c, in, BBSEM_PROVIDER_MODEL, NULL, 0, &rc, &e);
    CHECK(!r && rc == BBSEM_E_UNAVAILABLE, "model mode without model: rc %d", rc);
    r = run(c, in, BBSEM_PROVIDER_AUTO, NULL, 0, &rc, &e);
    CHECK(r && !strcmp(bbsem_result_provenance(r)->provider_id, "rules") && strstr(bbsem_result_provenance(r)->fallback_reason, "not loaded"), "auto did not fall back truthfully");
    CHECK(r && bbsem_result_rec(r, 0)->score_source == BBSEM_SRC_RULES, "auto fallback labelled as model");
    bbsem_result_release(r);
    r = run(c, in, BBSEM_PROVIDER_RULES, NULL, 0, &rc, &e);
    CHECK(r && rc == 0, "rules unavailable without model");
    rec("T10", "no model/runtime installed: Rules works, MODEL -> UNAVAILABLE, AUTO -> rules with fallback reason", ok, "%s", ok ? "ok" : why);
    bbsem_result_release(r); bbsem_input_release(in); bbsem_ctx_destroy(c);
}
#ifndef BBSEM_TESTS_RULES_ONLY
static void t_model_alignment(void) {
    /* words chosen to exercise ZWNJ, Arabic variants, diacritics, digits, punctuation, mixed script, unknown pieces */
    const char *t[] = {"سلام", "به", "کافه‌ی", "بلوبری!", "مَن", "كتاب", "iPhone", "۱۵", "15", "abc", "؟", "\xE2\x80\x8C", "خوش", "آمدید"};
    char dir[1024], vocab[1100]; bbsem_ctx *c = ctx_n(2); bbsem_input *in = mk(t, 14, NULL, NULL); bbsem_err e; int rc, ok = 1, i; char why[512] = "";
    bbsem_wordpiece *wp; bbsem_result *r;
    make_model("m_align", dir, sizeof dir); snprintf(vocab, sizeof vocab, "%s/vocab.txt", dir);
    memset(&e, 0, sizeof e);
    rc = load_fake(c, dir, &e); CHECK(rc == 0, "load: %s", e.msg);
    wp = bbsem_wp_load(vocab, &e);
    r = run(c, in, BBSEM_PROVIDER_MODEL, NULL, 0, &rc, &e);
    CHECK(r && rc == 0, "analyze %d %s", rc, e.msg);
    for (i = 0; r && wp && i < 14; i++) {
        int32_t ids[64]; int wof[64], n, t2; const char *one[1]; double expect = -1;
        one[0] = t[i]; n = bbsem_wp_encode(wp, one, 1, 64, ids, wof, 64);
        for (t2 = 0; t2 < n; t2++) if (wof[t2] == 0) { expect = fake_score(ids[t2]); break; }
        if (expect < 0) CHECK(bbsem_result_rec(r, i)->importance < 0 && bbsem_result_rec(r, i)->score_source == BBSEM_SRC_UNAVAILABLE, "zero-token word %d borrowed a neighbour score", i);
        else CHECK(fabs(bbsem_result_rec(r, i)->importance - expect) < 1e-6 && bbsem_result_rec(r, i)->score_source == BBSEM_SRC_MODEL, "word %d (%s) score %.6f != first-subword %.6f", i, t[i], bbsem_result_rec(r, i)->importance, expect);
        CHECK(!strcmp(bbsem_result_rec(r, i)->word_id, bbsem_input_word(in, i)->id), "id shift at %d", i);
    }
    if (r) { const bbsem_provenance *p = bbsem_result_provenance(r);
        CHECK(!strcmp(p->provider_id, "shenavasanj") && !strcmp(p->model_revision, BBSEM_PIN_REVISION) && !strcmp(p->model_file_sha256, BBSEM_PIN_INT8_SHA256) && strstr(p->runtime, "fake"), "model provenance [%s|%s|%s|%s]", p->provider_id, p->model_revision, p->model_file_sha256, p->runtime); }
    rec("T11", "token-to-word alignment: each word gets its own first sub-word score; zero-token words unscored, never shifted", ok, "%s", ok ? "14 words incl. ZWNJ-only word" : why);
    bbsem_wp_free(wp); bbsem_result_release(r); bbsem_input_release(in);
    CHECK(bbsem_ctx_unload_if_idle(c) == 0, "unload"); bbsem_ctx_destroy(c);
}
#endif
#ifndef BBSEM_TESTS_RULES_ONLY
static void t_windows(void) {
    /* long input: 300 words; every word scored exactly once from a window where it is not left context */
    const char *base[] = {"سلام", "به", "کافه", "بلوبری", "خوش", "آمدید", "قیمت", "این", "گوشی", "abc"}; const char *t[300];
    char dir[1024], vocab[1100]; bbsem_ctx *c = ctx_n(2); bbsem_input *in; bbsem_err e; int rc, ok = 1, i, nwin; char why[512] = "";
    bbsem_result *r; bbsem_window w[400]; int cnt[300]; bbsem_wordpiece *wp;
    for (i = 0; i < 300; i++) t[i] = base[(i * 7) % 10];
    in = mk(t, 300, NULL, NULL);
    make_model("m_win", dir, sizeof dir); snprintf(vocab, sizeof vocab, "%s/vocab.txt", dir);
    rc = load_fake(c, dir, &e); r = run(c, in, BBSEM_PROVIDER_MODEL, NULL, 0, &rc, &e);
    CHECK(r && rc == 0, "analyze %d", rc);
    wp = bbsem_wp_load(vocab, &e);
    for (i = 0; r && wp && i < 300; i++) {
        int32_t ids[64]; int wof[64], n, t2; const char *one[1]; double expect = -1;
        one[0] = t[i]; n = bbsem_wp_encode(wp, one, 1, 64, ids, wof, 64);
        for (t2 = 0; t2 < n; t2++) if (wof[t2] == 0) { expect = fake_score(ids[t2]); break; }
        CHECK(fabs(bbsem_result_rec(r, i)->importance - expect) < 1e-6, "word %d mis-scored across windows", i);
        cnt[i] = n - 2;
    }
    nwin = bbsem_plan_windows(cnt, 300, 62, 16, w, 400);
    for (i = 0; i < nwin; i++) { int j, s = 0; for (j = w[i].start; j < w[i].end; j++) s += cnt[j]; CHECK(s <= 62 || w[i].end - w[i].start == 1, "window %d has %d sub-words", i, s);
        CHECK(i == 0 || w[i].first_new == w[i - 1].end, "gap/overlap of scored words at window %d", i); }
    { int big[5] = {70, 3, 60, 61, 2}; bbsem_window w2[16]; int k = bbsem_plan_windows(big, 5, 62, 16, w2, 16), covered = 0; for (i = 0; i < k; i++) covered += w2[i].end - w2[i].first_new; CHECK(covered == 5 && k < 16, "long-word plan coverage %d windows %d (PR #8 would not terminate)", covered, k); }
    rec("T12", "window boundaries: 300 words, <=62 sub-words/window, 16 context, each word scored once; long-word plan terminates", ok, "%s", ok ? "ok" : why);
    bbsem_wp_free(wp); bbsem_result_release(r); bbsem_input_release(in); bbsem_ctx_unload_if_idle(c); bbsem_ctx_destroy(c);
}
#endif
static void t_bad_resources(void) {
    char dir[1024], p[1100], why[512] = ""; bbsem_err e; int ok = 1, rc; size_t n; char *s;
    struct { const char *name; int expect; } exp[11];
    int k = 0;
#define TRY(nm, ex, dirv, plug) do { bbsem_ctx *c = ctx_n(1); bbsem_model_spec sp; sp.model_dir = dirv; sp.plugin_path = plug; sp.threads = 1; memset(&e, 0, sizeof e); \
        rc = bbsem_ctx_load_model(c, &sp, NULL, &e); CHECK(rc == (ex), "%s: got %s (%s)", nm, bbsem_status_name(rc), e.msg); \
        { const char *tt[] = {"سلام"}; bbsem_input *in = mk(tt, 1, NULL, NULL); bbsem_result *r = NULL; bbsem_options o; bbsem_options_default(&o); \
          CHECK(bbsem_analyze(c, in, &o, NULL, 0, 1, NULL, &r, &e) == 0, "%s: rules unavailable after failure", nm); bbsem_result_release(r); bbsem_input_release(in); } \
        CHECK(!bbsem_ctx_model_loaded(c), "%s: model reported loaded", nm); bbsem_ctx_destroy(c); exp[k].name = nm; exp[k++].expect = ex; } while (0)
    TRY("no model dir", BBSEM_E_MISSING, NULL, PLUGIN);
    pjoin(p, sizeof p, TMP, "does-not-exist"); TRY("missing descriptor", BBSEM_E_MISSING, p, PLUGIN);
    make_model("m_noplugin", dir, sizeof dir); pjoin(p, sizeof p, TMP, "no-plugin.dll"); TRY("missing plugin", BBSEM_E_MISSING, dir, p);
    make_model("m_badplugin", dir, sizeof dir); pjoin(p, sizeof p, dir, "vocab.txt"); TRY("plugin not a library", BBSEM_E_INCOMPATIBLE, dir, p);
    make_model("m_noonnx", dir, sizeof dir); pjoin(p, sizeof p, dir, "fake_int8.onnx"); remove(p); TRY("incomplete package (onnx missing)", BBSEM_E_MISSING, dir, PLUGIN);
    make_model("m_trunc", dir, sizeof dir); pjoin(p, sizeof p, dir, "fake_int8.onnx"); s = readall(p, &n); writeall(p, s, n / 2); free(s); TRY("truncated onnx", BBSEM_E_CORRUPT, dir, PLUGIN);
    make_model("m_flip", dir, sizeof dir); pjoin(p, sizeof p, dir, "fake_int8.onnx"); s = readall(p, &n); s[n - 3] ^= 0x41; writeall(p, s, n); free(s); TRY("corrupted onnx (same size)", BBSEM_E_CORRUPT, dir, PLUGIN);
    make_model("m_vocab", dir, sizeof dir); pjoin(p, sizeof p, dir, "vocab.txt"); s = readall(p, &n); s[5] ^= 0x01; writeall(p, s, n); free(s); TRY("corrupted vocab", BBSEM_E_CORRUPT, dir, PLUGIN);
    make_model("m_rev", dir, sizeof dir); pjoin(p, sizeof p, dir, "bbsem-model.json"); s = readall(p, &n);
    { char *q = strstr(s, "c1f2c771"); if (q) q[0] = 'd'; } writeall(p, s, n); free(s); TRY("other model revision", BBSEM_E_INCOMPATIBLE, dir, PLUGIN);
    make_model("m_json", dir, sizeof dir); pjoin(p, sizeof p, dir, "bbsem-model.json"); writeall(p, "{not json", 9); TRY("descriptor not JSON", BBSEM_E_CORRUPT, dir, PLUGIN);
    make_model("m_abi", dir, sizeof dir); setenv_("BBSS_FAKE_ABI", "7"); TRY("plugin ABI 7", BBSEM_E_INCOMPATIBLE, dir, PLUGIN); setenv_("BBSS_FAKE_ABI", "");
    rec("T13", "missing/incompatible/incomplete/corrupt model or runtime rejected truthfully; Rules stays available", ok, "%s", ok ? "11 cases" : why);
    (void)exp;
#undef TRY
}
static void t_model_failure(void) {
    const char *t[] = {"قیمت", "این", "گوشی"}; char dir[1024], why[512] = ""; bbsem_ctx *c = ctx_n(2); bbsem_input *in = mk(t, 3, NULL, NULL); bbsem_err e; int rc, ok = 1;
    bbsem_override ov; bbsem_result *r;
    memset(&ov, 0, sizeof ov); ov.word_id = "w000002"; ov.set_emphasis = 1; ov.emphasis = 0.9; ov.approved = 1;
    make_model("m_fail", dir, sizeof dir); load_fake(c, dir, &e);
    setenv_("BBSS_FAKE_FAIL", "1");
    r = run(c, in, BBSEM_PROVIDER_MODEL, &ov, 1, &rc, &e);
    CHECK(!r && rc == BBSEM_E_INFERENCE, "MODEL failure rc %d", rc);
    r = run(c, in, BBSEM_PROVIDER_AUTO, &ov, 1, &rc, &e);
    CHECK(r && !strcmp(bbsem_result_provenance(r)->provider_id, "rules") && strstr(bbsem_result_provenance(r)->fallback_reason, "model failed"), "AUTO failure not truthful fallback");
    CHECK(r && bbsem_result_find(r, "w000002")->emphasis == 0.9 && bbsem_result_find(r, "w000002")->approved, "override lost on failure");
    CHECK(r && bbsem_result_rec(r, 0)->score_source == BBSEM_SRC_RULES, "rules output labelled model");
    setenv_("BBSS_FAKE_FAIL", "");
    rec("T14", "inference failure: MODEL reports E_INFERENCE, AUTO falls back to rules labelled rules, overrides preserved", ok, "%s", ok ? "ok" : why);
    bbsem_result_release(r); bbsem_input_release(in); bbsem_ctx_unload_if_idle(c); bbsem_ctx_destroy(c);
}

/* ---------------------------------------------------------------- J7 lifecycle */
typedef struct { bbsem_ctx *c; bbsem_input *in; bbsem_cancel *cx; int rc; bbsem_result *r; uint64_t gen; double ms; bbsem_override *ov; int nov; } job;
static void job_main(void *p) {
    job *j = (job *)p; bbsem_options o; bbsem_err e; double t0 = bbsem_now();
    bbsem_options_default(&o); o.provider = BBSEM_PROVIDER_MODEL; memset(&e, 0, sizeof e);
    j->rc = bbsem_analyze(j->c, j->in, &o, j->ov, j->nov, j->gen, j->cx, &j->r, &e);
    j->ms = (bbsem_now() - t0) * 1000;
}
static void t_cancel(void) {
    const char *t[] = {"سلام", "به", "کافه", "بلوبری"}; char dir[1024], why[512] = ""; bbsem_ctx *c = ctx_n(2); bbsem_input *in = mk(t, 4, NULL, NULL);
    bbsem_err e; int ok = 1, rc; job j; bbsem_thread *th; bbsem_cancel *cx; bbsem_result *r = NULL; bbsem_options o; bbsem_override ov; double t0;
    bbsem_options_default(&o); o.provider = BBSEM_PROVIDER_MODEL;
    memset(&ov, 0, sizeof ov); ov.word_id = "w000003"; ov.set_highlight = 1; ov.highlight = 1;
    /* before load */
    { bbsem_model_spec sp; make_model("m_cancel", dir, sizeof dir); sp.model_dir = dir; sp.plugin_path = PLUGIN; sp.threads = 1; cx = bbsem_cancel_new(); bbsem_cancel_request(cx);
      rc = bbsem_ctx_load_model(c, &sp, cx, &e); CHECK(rc == BBSEM_E_CANCELLED && !bbsem_ctx_model_loaded(c), "cancel before load: %s", bbsem_status_name(rc)); bbsem_cancel_free(cx); }
    load_fake(c, dir, &e);
    /* before analysis */
    cx = bbsem_cancel_new(); bbsem_cancel_request(cx); rc = bbsem_analyze(c, in, &o, &ov, 1, 1, cx, &r, &e);
    CHECK(rc == BBSEM_E_CANCELLED && !r, "cancel before analysis"); bbsem_cancel_free(cx);
    /* during analysis: 2 s fake run, interrupted promptly */
    setenv_("BBSS_FAKE_DELAY_MS", "2000");
    memset(&j, 0, sizeof j); j.c = c; j.in = in; j.cx = bbsem_cancel_new(); j.gen = 1; j.ov = &ov; j.nov = 1;
    th = bbsem_thread_start(job_main, &j); bbsem_sleep_ms(150); t0 = bbsem_now(); bbsem_cancel_request(j.cx); bbsem_thread_join(th);
    CHECK(j.rc == BBSEM_E_CANCELLED && !j.r, "cancel during analysis rc %s", bbsem_status_name(j.rc));
    CHECK((bbsem_now() - t0) * 1000 < 250, "cancel latency %.0f ms >= 250", (bbsem_now() - t0) * 1000);
    CHECK(bbsem_ctx_active(c) == 0 && bbsem_ctx_unload_check(c) == 0, "state after cancel");
    bbsem_cancel_free(j.cx);
    setenv_("BBSS_FAKE_DELAY_MS", "");
    /* after completion: cancelling a finished job changes nothing */
    cx = bbsem_cancel_new(); rc = bbsem_analyze(c, in, &o, &ov, 1, 1, cx, &r, &e); bbsem_cancel_request(cx);
    CHECK(rc == 0 && r && bbsem_result_find(r, "w000003")->highlight == 1 && bbsem_result_find(r, "w000003")->highlight_source == BBSEM_SRC_OVERRIDE, "result after late cancel");
    bbsem_cancel_free(cx); bbsem_result_release(r);
    rec("T15", "cancellation before load, before/during analysis (<250 ms, plugin interrupt) and after completion; overrides intact", ok, "%s", ok ? "ok" : why);
    bbsem_input_release(in); bbsem_ctx_unload_if_idle(c); bbsem_ctx_destroy(c);
}
static void t_concurrency(void) {
    const char *t[] = {"سلام", "به", "کافه"}; char dir[1024], why[512] = ""; bbsem_ctx *c = ctx_n(2); bbsem_input *in = mk(t, 3, NULL, NULL); bbsem_err e;
    int ok = 1, i, busy = 0, done = 0; job j[4]; bbsem_thread *th[4];
    make_model("m_conc", dir, sizeof dir); load_fake(c, dir, &e);
    setenv_("BBSS_FAKE_DELAY_MS", "300");
    for (i = 0; i < 4; i++) { memset(&j[i], 0, sizeof j[i]); j[i].c = c; j[i].in = in; j[i].gen = (uint64_t)i + 1; th[i] = bbsem_thread_start(job_main, &j[i]); bbsem_sleep_ms(20); }
    bbsem_sleep_ms(60);
    CHECK(bbsem_ctx_active(c) <= 2, "active %d > limit 2", bbsem_ctx_active(c));
    CHECK(bbsem_ctx_unload_if_idle(c) == BBSEM_E_BUSY, "unload allowed with active work");
    for (i = 0; i < 4; i++) { bbsem_thread_join(th[i]); if (j[i].rc == BBSEM_E_BUSY) busy++; else if (j[i].rc == 0) done++; }
    setenv_("BBSS_FAKE_DELAY_MS", "");
    CHECK(busy == 2 && done == 2, "limit: done %d busy %d", done, busy);
    CHECK(bbsem_ctx_model_leases(c) == 2 && bbsem_ctx_unload_if_idle(c) == BBSEM_E_BUSY, "unload allowed while model results owned");
    CHECK(bbsem_ctx_cancel_and_unload(c, 100) == BBSEM_E_TIMEOUT && bbsem_ctx_model_loaded(c), "cancel_and_unload must time out and stay loaded while results owned");
    CHECK(bbsem_ctx_destroy(c) == BBSEM_E_BUSY, "destroy with owned results");
    for (i = 0; i < 4; i++) bbsem_result_release(j[i].r);
    CHECK(bbsem_ctx_unload_check(c) == 0 && bbsem_ctx_unload_if_idle(c) == 0 && !bbsem_ctx_model_loaded(c), "unload after release");
    rec("T16", "concurrency limit 2 of 4 (excess BUSY), unload refused while work/results owned, cancel_and_unload times out safely", ok, "%s", ok ? "ok" : why);
    bbsem_input_release(in); bbsem_ctx_destroy(c);
}
static void t_stale(void) {
    const char *t1[] = {"سلام", "به", "کافه"}, *t2[] = {"سلام", "به", "کافه", "بلوبری"}; char dir[1024], why[512] = ""; bbsem_ctx *c = ctx_n(2);
    bbsem_input *a = mk(t1, 3, NULL, NULL), *b = mk(t2, 4, NULL, NULL); bbsem_err e; int ok = 1; job ja, jb; bbsem_thread *tha, *thb; bbsem_slot *s = bbsem_slot_new(); bbsem_result *cur;
    make_model("m_stale", dir, sizeof dir); load_fake(c, dir, &e);
    memset(&ja, 0, sizeof ja); memset(&jb, 0, sizeof jb); ja.c = jb.c = c; ja.in = a; jb.in = b;
    ja.gen = bbsem_slot_begin(s);   /* older edit, slow */
    jb.gen = bbsem_slot_begin(s);   /* newer edit, fast */
    setenv_("BBSS_FAKE_DELAY_MS", "300"); tha = bbsem_thread_start(job_main, &ja); bbsem_sleep_ms(30); setenv_("BBSS_FAKE_DELAY_MS", "");
    thb = bbsem_thread_start(job_main, &jb); bbsem_thread_join(thb);
    CHECK(jb.rc == 0 && bbsem_slot_accept(s, jb.r, bbsem_input_projection_sha256(b)) == 0, "newer result refused");
    bbsem_thread_join(tha);
    CHECK(ja.rc == 0 && bbsem_slot_accept(s, ja.r, bbsem_input_projection_sha256(a)) == BBSEM_E_STALE, "stale result replaced newer");
    bbsem_result_release(ja.r);
    cur = bbsem_slot_current(s); CHECK(cur && bbsem_result_generation(cur) == jb.gen && bbsem_result_count(cur) == 4, "current is not newest");
    { uint64_t g = bbsem_slot_begin(s); bbsem_result *r2 = NULL; bbsem_options o; bbsem_options_default(&o); bbsem_analyze(c, a, &o, NULL, 0, g, NULL, &r2, &e);
      CHECK(bbsem_slot_accept(s, r2, bbsem_input_projection_sha256(b)) == BBSEM_E_STALE, "result for another revision accepted"); bbsem_result_release(r2); }
    bbsem_result_release(cur); bbsem_slot_free(s);
    rec("T17", "stale results cannot replace newer analysis (generation + revision digest guard)", ok, "%s", ok ? "ok" : why);
    bbsem_input_release(a); bbsem_input_release(b); bbsem_ctx_unload_if_idle(c); bbsem_ctx_destroy(c);
}
static int g_ui_thread;
static int is_ui(void *u) { (void)u; return g_ui_thread; }
static void t_ui_thread(void) {
    char dir[1024], why[512] = ""; bbsem_ctx_config cc; bbsem_ctx *c; bbsem_err e; int ok = 1, rc; bbsem_model_spec sp; const char *t[] = {"سلام"};
    bbsem_input *in = mk(t, 1, NULL, NULL); bbsem_result *r = NULL; bbsem_options o;
    memset(&cc, 0, sizeof cc); cc.is_ui_thread = is_ui; c = bbsem_ctx_create(&cc);
    make_model("m_ui", dir, sizeof dir); sp.model_dir = dir; sp.plugin_path = PLUGIN; sp.threads = 1;
    g_ui_thread = 1;
    rc = bbsem_ctx_load_model(c, &sp, NULL, &e); CHECK(rc == BBSEM_E_THREAD, "model load accepted on UI thread");
    bbsem_options_default(&o); rc = bbsem_analyze(c, in, &o, NULL, 0, 1, NULL, &r, &e); CHECK(rc == 0, "rules refused on UI thread"); bbsem_result_release(r); r = NULL;
    g_ui_thread = 0;
    rc = bbsem_ctx_load_model(c, &sp, NULL, &e); CHECK(rc == 0, "job-thread load failed");
    g_ui_thread = 1; o.provider = BBSEM_PROVIDER_MODEL; rc = bbsem_analyze(c, in, &o, NULL, 0, 1, NULL, &r, &e); CHECK(rc == BBSEM_E_THREAD, "model analysis on UI thread"); g_ui_thread = 0;
    rec("T18", "model load and model analysis never run on the UI thread (host predicate); Rules allowed", ok, "%s", ok ? "ok" : why);
    bbsem_input_release(in); bbsem_ctx_unload_if_idle(c); bbsem_ctx_destroy(c);
}
static void t_cycles(void) {
    char dir[1024], why[512] = ""; int ok = 1, i; bbsem_mem m0, m1; const char *t[] = {"سلام", "به", "کافه"}; bbsem_input *in = mk(t, 3, NULL, NULL); bbsem_err e;
    make_model("m_cycles", dir, sizeof dir);
    for (i = 0; i < 60; i++) {
        bbsem_ctx *c = ctx_n(2); bbsem_result *r = NULL; bbsem_options o; bbsem_options_default(&o); o.provider = BBSEM_PROVIDER_MODEL;
        if (load_fake(c, dir, &e) || bbsem_analyze(c, in, &o, NULL, 0, 1, NULL, &r, &e)) { CHECK(0, "cycle %d: %s", i, e.msg); break; }
        bbsem_result_release(r); CHECK(bbsem_ctx_unload_if_idle(c) == 0 && bbsem_ctx_destroy(c) == 0, "cycle %d teardown", i);
        if (i == 9) bbsem_proc_memory(&m0);
    }
    bbsem_proc_memory(&m1);
    CHECK((double)m1.private_bytes - (double)m0.private_bytes < 2e6, "private grew %.0f bytes over 50 cycles", (double)m1.private_bytes - (double)m0.private_bytes);
    rec("T19", "60 load/analyse/unload cycles with the fake runtime: no retained growth (cycles 10..60, < 2 MB)", ok, "%s",
        ok ? "ok" : why);
    printf("  private after cycle 10: %llu, after 60: %llu\n", (unsigned long long)m0.private_bytes, (unsigned long long)m1.private_bytes);
    bbsem_input_release(in);
}

/* ---------------------------------------------------------------- PH06-J02 regression tests for QA findings */
static void t_j02_segments(void) { /* F5 */
    char why[512] = "", p[1024]; int ok = 1; bbsem_err e; bbsem_input *in; size_t n; char *s;
    const char *good = TR_HEAD "\"words\":[{\"id\":\"w000001\",\"text\":\"a\",\"start_us\":1,\"end_us\":4,\"confidence\":null,\"segment_id\":\"s000001\"}]}";
    const char *unknown = TR_HEAD "\"words\":[{\"id\":\"w000001\",\"text\":\"a\",\"start_us\":1,\"end_us\":4,\"confidence\":null,\"segment_id\":\"s000002\"}]}";
    const char *noseg = "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"11111111-2222-4333-8444-555555555555\",\"language\":\"fa\",\"direction\":\"rtl\",\"words\":[]}";
    memset(&e, 0, sizeof e); in = bbsem_input_from_transcript_json(good, strlen(good), NULL, NULL, &e); CHECK(in != NULL, "canonical transcript refused: %s", e.msg); bbsem_input_release(in);
    memset(&e, 0, sizeof e); in = bbsem_input_from_transcript_json(unknown, strlen(unknown), NULL, NULL, &e); CHECK(!in && e.code == BBSEM_E_SCHEMA, "word naming an unknown segment accepted"); bbsem_input_release(in);
    memset(&e, 0, sizeof e); in = bbsem_input_from_transcript_json(noseg, strlen(noseg), NULL, NULL, &e); CHECK(!in && e.code == BBSEM_E_SCHEMA, "transcript without required members/segments accepted"); bbsem_input_release(in);
    if (CFIX) {
        pjoin(p, sizeof p, CFIX, "transcript-unknown-segment.json"); s = readall(p, &n); memset(&e, 0, sizeof e);
        in = s ? bbsem_input_from_transcript_json(s, n, NULL, NULL, &e) : NULL;
        CHECK(s && !in && e.code == BBSEM_E_SCHEMA, "contract-invalid transcript-unknown-segment.json accepted"); bbsem_input_release(in); free(s);
    }
    rec("T20", "strict transcript: required members, segments and word->segment references validated (QA F5)", ok, "%s", ok ? "ok" : why);
}
static void t_j02_nul(void) { /* F6 */
    char why[512] = ""; int ok = 1; bbsem_err e; bbsem_input *in;
    const char *nul = TR_HEAD "\"words\":[{\"id\":\"w000001\",\"text\":\"ab\\u0000cd\",\"start_us\":1,\"end_us\":4,\"confidence\":null,\"segment_id\":\"s000001\"}]}";
    const char *lit = TR_HEAD "\"words\":[{\"id\":\"w000001\",\"text\":\"ab\\\\u0000cd\",\"start_us\":1,\"end_us\":4,\"confidence\":null,\"segment_id\":\"s000001\"}]}";
    memset(&e, 0, sizeof e); in = bbsem_input_from_transcript_json(nul, strlen(nul), NULL, NULL, &e);
    CHECK(!in && e.code == BBSEM_E_SCHEMA, "U+0000 in word text not refused (%s)", in ? bbsem_input_word(in, 0)->text : "-"); bbsem_input_release(in);
    memset(&e, 0, sizeof e); in = bbsem_input_from_transcript_json(lit, strlen(lit), NULL, NULL, &e);
    CHECK(in && !strcmp(bbsem_input_word(in, 0)->text, "ab\\u0000cd"), "escaped backslash text not preserved byte-exact"); bbsem_input_release(in);
    rec("T21", "U+0000 in transcript text refused explicitly, never truncated; literal \\\\u0000 text preserved (QA F6)", ok, "%s", ok ? "ok" : why);
}
static void t_j02_digest(void) { /* F7 */
    char why[512] = ""; int ok = 1; bbsem_err e; bbsem_input *p, *q, *p2; bbsem_word w1[2], w2[1];
    memset(&e, 0, sizeof e); memset(w1, 0, sizeof w1); memset(w2, 0, sizeof w2);
    w1[0].id = "w000001"; w1[0].text = "a"; w1[0].segment_id = "s000001"; w1[0].start_us = 0; w1[0].end_us = 250000;
    w1[1].id = "w000002"; w1[1].text = "b"; w1[1].segment_id = "s000001"; w1[1].start_us = 300000; w1[1].end_us = 550000;
    w2[0].id = "w000001"; w2[0].text = "a\nw000002\t300000\t550000\ts000001\tb"; w2[0].segment_id = "s000001"; w2[0].start_us = 0; w2[0].end_us = 250000;
    p = bbsem_input_from_words("11111111-2222-4333-8444-555555555555", "fa", "rtl", w1, 2, NULL, NULL, &e);
    q = bbsem_input_from_words("11111111-2222-4333-8444-555555555555", "fa", "rtl", w2, 1, NULL, NULL, &e);
    p2 = bbsem_input_from_words("11111111-2222-4333-8444-555555555555", "fa", "rtl", w1, 2, NULL, NULL, &e);
    CHECK(p && q && p2, "projection failed");
    if (p && q && p2) {
        CHECK(strcmp(bbsem_input_projection_sha256(p), bbsem_input_projection_sha256(q)) != 0, "LF/TAB text collides with a 2-word projection");
        CHECK(!strcmp(bbsem_input_projection_sha256(p), bbsem_input_projection_sha256(p2)), "equal projections give different digests");
    }
    rec("T22", "projection digest v2 is length-prefixed: LF/TAB text cannot collide; deterministic (QA F7)", ok, "%s", ok ? bbsem_input_projection_sha256(p) : why);
    bbsem_input_release(p); bbsem_input_release(q); bbsem_input_release(p2);
}
static void t_j02_unavailable(void) { /* F8 */
    const char *t[] = {"سلام", "\xE2\x80\x8C", "قیمت", "\xE2\x80\x8C", "تومان"};
    char dir[1024], why[512] = ""; int ok = 1, rc, i, k; bbsem_err e; bbsem_ctx *c = ctx_n(2); bbsem_input *in = mk(t, 5, NULL, NULL); bbsem_result *r;
    bbsem_override ov[1]; memset(ov, 0, sizeof ov); ov[0].word_id = "w000002"; ov[0].set_emphasis = 1; ov[0].emphasis = 0.97;
    make_model("m_unav", dir, sizeof dir); memset(&e, 0, sizeof e);
    CHECK(load_fake(c, dir, &e) == 0, "load: %s", e.msg);
    for (k = 0; k < 2; k++) {
        r = run(c, in, k ? BBSEM_PROVIDER_MODEL : BBSEM_PROVIDER_RULES, ov, 1, &rc, &e);
        CHECK(r && rc == 0, "analyze: %s", e.msg);
        for (i = 0; r && i < 5; i++) {
            const bbsem_rec *x = bbsem_result_rec(r, i);
            CHECK((x->highlight < 0) == (x->highlight_source == BBSEM_SRC_UNAVAILABLE), "word %d highlight %d with source %s", i, x->highlight, bbsem_source_name(x->highlight_source));
            CHECK((x->emphasis < 0) == (x->emphasis_source == BBSEM_SRC_UNAVAILABLE), "word %d emphasis %.3f with source %s", i, x->emphasis, bbsem_source_name(x->emphasis_source));
            CHECK((x->importance < 0) == (x->score_source == BBSEM_SRC_UNAVAILABLE), "word %d importance with source %s", i, bbsem_source_name(x->score_source));
        }
        if (r && k) {
            const bbsem_rec *z = bbsem_result_rec(r, 1), *u = bbsem_result_rec(r, 3);
            CHECK(z->importance < 0 && z->emphasis_source == BBSEM_SRC_OVERRIDE && z->highlight >= 0 && z->highlight_source == BBSEM_SRC_OVERRIDE, "overridden zero-token word: highlight %d source %s", z->highlight, bbsem_source_name(z->highlight_source));
            CHECK(u->importance < 0 && u->emphasis < 0 && u->highlight < 0 && u->highlight_source == BBSEM_SRC_UNAVAILABLE, "zero-token word without override not unavailable");
        }
        bbsem_result_release(r);
    }
    rec("T23", "zero-token/unavailable results: per-field sources always agree with availability; override-derived highlight labelled override (QA F8)", ok, "%s", ok ? "ok" : why);
    bbsem_input_release(in); bbsem_ctx_unload_if_idle(c); bbsem_ctx_destroy(c);
}
static void t_j02_runtime_bundle(void) { /* R3/R5: runtime manifest, verified closure, ABI 3 in-memory model handoff, provenance */
    char dir[1024], rdir[1100], plug[1200], man[1200], why[512] = "", hex[65], buf[4096]; int ok = 1, rc; bbsem_err e; bbsem_ctx *c; size_t n; char *d;
    bbsem_model_spec sp; bbsem_input *in; bbsem_result *r; const char *t[] = {"سلام", "دنیا"};
    const char *base = strrchr(PLUGIN, '/'); base = base ? base + 1 : PLUGIN;
    make_model("m_rt", dir, sizeof dir);
    snprintf(rdir, sizeof rdir, "%s/rt_bundle", TMP); mkdir_(rdir);
    snprintf(plug, sizeof plug, "%s/%s", rdir, base); copyfile(PLUGIN, plug);
    d = readall(plug, &n); bbsem_sha256_hex(d, n, hex); free(d);
    snprintf(man, sizeof man, "%s/bbsem-runtime.json", rdir);
    snprintf(buf, sizeof buf, "{\"schema\":\"blueberry.internal.semantic_runtime.v1\",\"runtime_id\":\"fake-test\",\"activation\":\"engineering-candidate-not-activated\","
             "\"plugin\":{\"name\":\"%s\",\"bytes\":%zu,\"sha256\":\"%s\"},\"load_order\":[]}", base, n, hex);
    writeall(man, buf, strlen(buf));
    in = mk(t, 2, NULL, NULL);
    /* valid bundle, ABI 2 and ABI 3 */
    for (rc = 2; rc <= 3; rc++) {
        char abi[4]; int lr; snprintf(abi, sizeof abi, "%d", rc);
#ifdef _WIN32
        SetEnvironmentVariableA("BBSS_FAKE_ABI", abi);
#else
        setenv("BBSS_FAKE_ABI", abi, 1);
#endif
        c = ctx_n(2); memset(&e, 0, sizeof e); sp.model_dir = dir; sp.plugin_path = plug; sp.threads = 1;
        lr = bbsem_ctx_load_model(c, &sp, NULL, &e); CHECK(lr == 0, "ABI %d bundle load: %s", rc, e.msg);
        r = lr ? NULL : run(c, in, BBSEM_PROVIDER_MODEL, NULL, 0, &lr, &e);
        if (r) {
            const bbsem_provenance *p = bbsem_result_provenance(r); char *js = bbsem_result_to_json(r, 0);
            CHECK(!strcmp(p->runtime_id, "fake-test") && !strcmp(p->runtime_plugin_sha256, hex) && strlen(p->runtime_manifest_sha256) == 64, "runtime identity [%s|%s]", p->runtime_id, p->runtime_plugin_sha256);
            CHECK(!strcmp(p->model_handoff, rc == 3 ? "verified-bytes-in-memory" : "path-reopen-after-verify (ABI 2)"), "ABI %d handoff %s", rc, p->model_handoff);
            CHECK(strstr(p->runtime_trust, "unverified-engineering") != NULL, "trust label %s", p->runtime_trust);
            CHECK(js && strstr(js, "\"activation\":\"engineering-only-not-activated\"") && strstr(js, "\"runtime_identity\":{"), "result JSON lacks activation/runtime identity");
            free(js);
        } else CHECK(0, "ABI %d analysis failed: %s", rc, e.msg);
        bbsem_result_release(r); bbsem_ctx_unload_if_idle(c); bbsem_ctx_destroy(c);
    }
#ifdef _WIN32
    SetEnvironmentVariableA("BBSS_FAKE_ABI", NULL);
#else
    unsetenv("BBSS_FAKE_ABI");
#endif
    /* tampered plugin (manifest hash mismatch) -> CORRUPT; plugin not named by the manifest -> INCOMPATIBLE;
     * manifest with another activation state -> INCOMPATIBLE; missing closure file -> MISSING */
    {
        char alt[1300], b2[4096]; const char *tamper = "\nX"; FILE *f;
        c = ctx_n(2); sp.model_dir = dir; sp.plugin_path = plug; sp.threads = 1;
        f = bbsem_fopen(plug, "ab"); if (f) { fwrite(tamper, 1, 2, f); fclose(f); }
        memset(&e, 0, sizeof e); CHECK(bbsem_ctx_load_model(c, &sp, NULL, &e) == BBSEM_E_CORRUPT, "tampered plugin accepted: %s", e.msg);
        copyfile(PLUGIN, plug);
        snprintf(alt, sizeof alt, "%s/other%s", rdir, BBSEM_DLL_EXT); copyfile(PLUGIN, alt); sp.plugin_path = alt;
        memset(&e, 0, sizeof e); CHECK(bbsem_ctx_load_model(c, &sp, NULL, &e) == BBSEM_E_INCOMPATIBLE, "plugin not declared by the manifest accepted: %s", e.msg);
        sp.plugin_path = plug;
        snprintf(b2, sizeof b2, "{\"schema\":\"blueberry.internal.semantic_runtime.v1\",\"runtime_id\":\"fake-test\",\"activation\":\"product\","
                 "\"plugin\":{\"name\":\"%s\",\"bytes\":%zu,\"sha256\":\"%s\"},\"load_order\":[]}", base, n, hex);
        writeall(man, b2, strlen(b2));
        memset(&e, 0, sizeof e); CHECK(bbsem_ctx_load_model(c, &sp, NULL, &e) == BBSEM_E_INCOMPATIBLE, "manifest claiming activation accepted: %s", e.msg);
        snprintf(b2, sizeof b2, "{\"schema\":\"blueberry.internal.semantic_runtime.v1\",\"runtime_id\":\"fake-test\",\"activation\":\"engineering-candidate-not-activated\","
                 "\"plugin\":{\"name\":\"%s\",\"bytes\":%zu,\"sha256\":\"%s\"},\"load_order\":[{\"name\":\"absent%s\",\"bytes\":1,\"sha256\":\"%s\",\"role\":\"runtime\"}]}", base, n, hex, BBSEM_DLL_EXT, hex);
        writeall(man, b2, strlen(b2));
        memset(&e, 0, sizeof e); CHECK(bbsem_ctx_load_model(c, &sp, NULL, &e) == BBSEM_E_MISSING, "missing closure file accepted: %s", e.msg);
        CHECK(!bbsem_ctx_model_loaded(c), "a refused bundle left a model loaded");
        bbsem_ctx_destroy(c);
    }
    rec("T24", "runtime bundle: manifest-verified plugin/closure, ABI 3 verified in-memory model handoff, runtime identity + unverified-engineering trust in provenance", ok, "%s", ok ? "ok" : why);
    bbsem_input_release(in);
}

#ifndef BBSEM_TESTS_RULES_ONLY
/* PH06-SEM-INT06 owner decision D4 = PIN: a bundle naming the recovered static runtime is accepted only with BOTH
 * accepted DLL digests (plugin 2b90e559..., runtime 67beeb1e...), refused with E_INCOMPATIBLE before any library is
 * loaded otherwise. The official ORT identity (ort-1.32.0-cpu-win-x64, 348c3d29...) keeps its own pin. REAL (optional
 * 5th argument) is a directory holding the accepted bin/bbss_ort.dll and bin/bb_onnxruntime_mt.dll recovered from the
 * canonical Draft Release (Windows CI only; never committed, cached or uploaded). */
static const char *REAL;
static int pin_bundle(const char *tag, const char *runtime_id, const char *plugin_src, const char *runtime_src, int nrt, char *plug_out, size_t cap) {
    char rdir[1100], rt[1300], man[1300], buf[4096], hp[65], hr[65]; size_t np = 0, nr = 0; char *d;
    snprintf(rdir, sizeof rdir, "%s/pin_%s", TMP, tag); mkdir_(rdir);
    snprintf(plug_out, cap, "%s/bbss_ort%s", rdir, BBSEM_DLL_EXT); copyfile(plugin_src, plug_out);
    if (!(d = readall(plug_out, &np))) return 0;
    bbsem_sha256_hex(d, np, hp); free(d);
    snprintf(rt, sizeof rt, "%s/bb_onnxruntime_mt%s", rdir, BBSEM_DLL_EXT); copyfile(runtime_src, rt);
    if (!(d = readall(rt, &nr))) return 0;
    bbsem_sha256_hex(d, nr, hr); free(d);
    snprintf(man, sizeof man, "%s/bbsem-runtime.json", rdir);
    if (nrt)
        snprintf(buf, sizeof buf, "{\"schema\":\"blueberry.internal.semantic_runtime.v1\",\"runtime_id\":\"%s\",\"activation\":\"engineering-candidate-not-activated\","
                 "\"plugin\":{\"name\":\"bbss_ort%s\",\"bytes\":%zu,\"sha256\":\"%s\"},\"load_order\":[{\"name\":\"bb_onnxruntime_mt%s\",\"bytes\":%zu,\"sha256\":\"%s\",\"role\":\"runtime\"}]}",
                 runtime_id, BBSEM_DLL_EXT, np, hp, BBSEM_DLL_EXT, nr, hr);
    else
        snprintf(buf, sizeof buf, "{\"schema\":\"blueberry.internal.semantic_runtime.v1\",\"runtime_id\":\"%s\",\"activation\":\"engineering-candidate-not-activated\","
                 "\"plugin\":{\"name\":\"bbss_ort%s\",\"bytes\":%zu,\"sha256\":\"%s\"},\"load_order\":[]}", runtime_id, BBSEM_DLL_EXT, np, hp);
    writeall(man, buf, strlen(buf));
    return 1;
}
static int pin_try(const char *tag, const char *runtime_id, const char *plugin_src, const char *runtime_src, int nrt, bbsem_err *e) {
    char dir[1024], plug[1300]; bbsem_ctx *c; bbsem_model_spec sp; int rc, loaded;
    make_model("m_pin", dir, sizeof dir);
    if (!pin_bundle(tag, runtime_id, plugin_src, runtime_src, nrt, plug, sizeof plug)) { snprintf(e->msg, sizeof e->msg, "bundle not written"); return -1; }
    c = ctx_n(1); memset(e, 0, sizeof *e); memset(&sp, 0, sizeof sp); sp.model_dir = dir; sp.plugin_path = plug; sp.threads = 1;
    rc = bbsem_ctx_load_model(c, &sp, NULL, e); loaded = bbsem_ctx_model_loaded(c);
    bbsem_ctx_unload_if_idle(c); bbsem_ctx_destroy(c);
    return rc == BBSEM_E_INCOMPATIBLE && loaded ? -2 : rc;
}
static void t_int06_static_pin(void) {
    char why[512] = "", rp[1200], rr[1200]; int ok = 1, rc; bbsem_err e; const char *S = BBSEM_PIN_ORT_STATIC_RUNTIME_ID;
    /* pin constants are exactly the accepted identities */
    CHECK(!strcmp(BBSEM_PIN_ORT_STATIC_PLUGIN_SHA256, "2b90e559ed365f4208394a9d24496bcfd35d42bc9ec6ad039713fb0be6fe1b00") &&
          !strcmp(BBSEM_PIN_ORT_STATIC_DLL_SHA256, "67beeb1e504c8b2ea42d5cefd60ef01d0bc3080dd9e6fac72f39e4f653d1b11e") &&
          !strcmp(BBSEM_PIN_ORT_STATIC_MANIFEST_SHA256, "da8b607938b32e507bf552e9ba5989c630043a5d1afdea0d294123d2440e267e") &&
          !strcmp(BBSEM_PIN_ORT_STATIC_PACKAGE_VERSION, "1.32.0-bb.1") && !strcmp(S, "ort-1.32.0-cpu-win-x64-staticcrt-brepro-bb.1-engineering") &&
          !strcmp(BBSEM_PIN_ORT_DLL_SHA256, "348c3d29d6995eee37e3451825eaddb7ea7400be3afda6ca2286b12bc775f042"), "pin constants differ from the accepted identities");
    /* wrong plugin and wrong runtime (fake bytes for both) -> plugin pin refuses first */
    rc = pin_try("both", S, PLUGIN, PLUGIN, 1, &e);
    CHECK(rc == BBSEM_E_INCOMPATIBLE && strstr(e.msg, "plugin") && strstr(e.msg, "D4-pinned"), "wrong plugin digest: rc %d %s", rc, e.msg);
    /* static runtime declared without its runtime library -> refused (the runtime digest can never be skipped) */
    rc = pin_try("nort", S, PLUGIN, PLUGIN, 0, &e);
    CHECK(rc == BBSEM_E_INCOMPATIBLE, "static runtime without a runtime library: rc %d %s", rc, e.msg);
    /* official ORT identity unchanged: its runtime pin still refuses other bytes */
    rc = pin_try("official", BBSEM_PIN_ORT_RUNTIME_ID, PLUGIN, PLUGIN, 1, &e);
    CHECK(rc == BBSEM_E_INCOMPATIBLE && strstr(e.msg, "is not the pinned ort-1.32.0-cpu-win-x64 build"), "official ORT pin: rc %d %s", rc, e.msg);
    if (REAL) {
        snprintf(rp, sizeof rp, "%s/bbss_ort.dll", REAL); snprintf(rr, sizeof rr, "%s/bb_onnxruntime_mt.dll", REAL);
        /* accepted plugin + wrong runtime -> runtime pin refuses before any library is loaded */
        rc = pin_try("rtwrong", S, rp, PLUGIN, 1, &e);
        CHECK(rc == BBSEM_E_INCOMPATIBLE && strstr(e.msg, "runtime library") && strstr(e.msg, "D4-pinned"), "wrong runtime digest: rc %d %s", rc, e.msg);
        /* wrong plugin + accepted runtime -> plugin pin refuses */
        rc = pin_try("plwrong", S, PLUGIN, rr, 1, &e);
        CHECK(rc == BBSEM_E_INCOMPATIBLE && strstr(e.msg, "plugin") && strstr(e.msg, "D4-pinned"), "wrong plugin digest (accepted runtime): rc %d %s", rc, e.msg);
        /* both accepted digests -> the pin gate passes (the fake test model then fails in the real runtime, never at the pin) */
        rc = pin_try("accepted", S, rp, rr, 1, &e);
        CHECK(!strstr(e.msg, "D4") && rc != BBSEM_E_ARG, "accepted digests refused by the pin: rc %d %s", rc, e.msg);
        printf("  T25 accepted pair past the D4 pin gate -> %s %s\n", bbsem_status_name(rc), e.msg);
    }
    rec("T25", REAL ? "D4 pin: static runtime requires both accepted DLL digests (wrong plugin, wrong runtime, missing runtime refused; accepted pair passes the gate); official ORT pin unchanged"
                    : "D4 pin: static runtime refuses a wrong plugin digest and a missing runtime library; official ORT pin unchanged (accepted-pair cases need the recovered DLLs)",
        ok, "%s", ok ? "ok" : why);
}
#endif

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: bbsem_tests FIXTURES FAKE_PLUGIN TMP [CONTRACT_FIXTURES [RECOVERED_RUNTIME_DIR]]\n"); return 2; }
    FIX = argv[1]; PLUGIN = argv[2]; TMP = argv[3]; CFIX = argc > 4 ? argv[4] : NULL;
#ifndef BBSEM_TESTS_RULES_ONLY
    REAL = argc > 5 && argv[5][0] ? argv[5] : NULL;
#endif
    mkdir_(TMP);
    if (CFIX) t_projection(); else rec("T01", "projection of the contract transcript fixture", 0, "NOT RUN: contract fixtures dir not given");
    t_invalid_inputs(); t_rules_basic(); t_rules_indicators(); t_breaks(); t_determinism(); t_asr_conf_independent(); t_timing_independent();
    t_overrides(); t_no_model();
#ifdef BBSEM_TESTS_RULES_ONLY
    /* PH06-J-MODEL02 (#51 x #82 consolidation): the Rules-only build (bbsem_model_none.c + BBSEM_RULES_ONLY, compiled as
     * bb.subtitle compiles it) runs the Rules, override, digest and strict-input tests unchanged, and every model entry
     * point - path route and Foundation services route - reports BBSEM_E_UNAVAILABLE without loading anything. */
    t_j02_segments(); t_j02_nul(); t_j02_digest();
    { bbsem_ctx *c = ctx_n(1); bbsem_err e; bbsem_model_spec sp; bbsem_model_services_spec ss; int r1, r2, ok = 1; char why[512] = "";
      sp.model_dir = FIX; sp.plugin_path = PLUGIN; sp.threads = 1; memset(&e, 0, sizeof e);
      r1 = bbsem_ctx_load_model(c, &sp, NULL, &e);
      memset(&ss, 0, sizeof ss); ss.struct_size = (int)sizeof ss; ss.model_package_id = "bb.semantic.shenavasanj-int8w"; ss.model_package_version = "1.0.0";
      ss.runtime_id = "runtime.semantic-ort"; ss.plugin_library = "bbss_ort.dll"; ss.runtime_library = "onnxruntime.dll"; ss.threads = 1;
      r2 = bbsem_ctx_load_model_services(c, &ss, NULL, &e);
      CHECK(r1 == BBSEM_E_UNAVAILABLE && r2 == BBSEM_E_UNAVAILABLE && !bbsem_ctx_model_loaded(c), "path %d services %d loaded %d", r1, r2, bbsem_ctx_model_loaded(c));
      rec("R01", "Rules-only build: path route and services route report BBSEM_E_UNAVAILABLE, nothing loaded, Rules unaffected", ok, "%s", ok ? "path/services -> E_UNAVAILABLE" : why);
      bbsem_ctx_destroy(c); }
#else
    t_model_alignment(); t_windows(); t_bad_resources(); t_model_failure(); t_cancel(); t_concurrency(); t_stale();
    t_ui_thread(); t_cycles();
    t_j02_segments(); t_j02_nul(); t_j02_digest(); t_j02_unavailable(); t_j02_runtime_bundle(); t_int06_static_pin();
#endif
    printf("bbsem_tests: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
