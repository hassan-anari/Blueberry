/* J-SEMANTIC AUTHOR-VALIDATION ADAPTATION (PH06-J02, see docs/development/phase06/agents/J-SEMANTIC/CORRECTIONS.md C3):
 * the only change to QA's qa_sem_host.c is that its synthetic transcripts now carry the members the frozen transcript
 * schema requires (content_id, source, engine, low_confidence_threshold, created_at) and one segment s000001, because
 * the component now validates required members and word->segment references (QA F5). Every check, input word and
 * expectation is unchanged, except E7 case 0 (C4): the unsupported plugin ABI probed is 4 instead of 3, because J02
 * introduced ABI 3 (verified in-memory model handoff). */
/* PH06-J-QA01 (QA-owned) — independent QA host for the semantic component (engines/semantic @ 1829bfac).
 *
 * Built by QA with a second compiler (MSVC cl on Windows; any C99 compiler locally) directly over the exact component
 * sources of the tested revision; the reviewed binaries themselves (bbsem.exe, plugins) are exercised separately by the
 * QA workflow. Written from the interface (include/bbsem.h) and the J-SEMANTIC documents, not from bbsem_tests.c.
 *
 *   qa_sem_host suite FIXTURE_MODEL_DIR FAKE_PLUGIN TMP_DIR OUT.json      (build with -DBBSEM_TEST_PINS)
 *       QA1 component checks (A projection, B binding, C latest-wins, D determinism, E fallback/provenance,
 *       F overrides, G malformed input, H ASR confidence) + QA5 lifecycle checks (L*) with the fake provider.
 *   qa_sem_host decide --model DIR --plugin DLL [--threads N] [--provider model|rules|auto] CASES.jsonl OUT.jsonl
 *       Loads the model once; for every case (words = text split on U+0020, synthetic ids/timing exactly as bbsem eval)
 *       runs one analysis with default options and writes, per word, the unrounded importance and the decisions
 *       (emphasis, highlight, break, sources). Used for QA2/QA3/QA4 (decision-level INT8 parity, timing).
 *   qa_sem_host prodpin FIXTURE_MODEL_DIR FAKE_PLUGIN                     (build WITHOUT BBSEM_TEST_PINS)
 *       production pins must refuse the fixture model (E_INCOMPATIBLE).
 * Exit: 0 when every check is PASS (suite/prodpin), 0 on completion (decide). Prints "PASS|FAIL|INFO id — detail". */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbsem.h"
#include "../src/bbsem_internal.h"
#include "cJSON.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <direct.h>
static void qsetenv(const char *k, const char *v) { SetEnvironmentVariableA(k, v && *v ? v : NULL); }
static int qmkdir(const char *p) { return _mkdir(p) == 0 || GetLastError() == ERROR_ALREADY_EXISTS ? 0 : 0; }
#else
#include <sys/stat.h>
static void qsetenv(const char *k, const char *v) { if (v && *v) setenv(k, v, 1); else unsetenv(k); }
static int qmkdir(const char *p) { return mkdir(p, 0755); }
#endif

/* ------------------------------------------------------------------ reporting */
static int g_pass, g_fail, g_info;
static cJSON *g_out;
static void rec(const char *kind, const char *id, const char *fmt, ...) {
    char d[2048]; va_list ap; cJSON *o;
    va_start(ap, fmt); vsnprintf(d, sizeof d, fmt, ap); va_end(ap);
    printf("%s %s — %s\n", kind, id, d); fflush(stdout);
    if (!strcmp(kind, "PASS")) g_pass++; else if (!strcmp(kind, "FAIL")) g_fail++; else g_info++;
    if (g_out) { o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "id", id); cJSON_AddStringToObject(o, "result", kind);
        cJSON_AddStringToObject(o, "detail", d); cJSON_AddItemToArray(g_out, o); }
}
#define CHK(id, cond, ...) rec((cond) ? "PASS" : "FAIL", id, __VA_ARGS__)

static const char *FIXDIR, *PLUG, *TMPD;
static const char *TID = "3f1c2a4e-8b7d-4c1e-9a2b-5d6e7f8a9b0c";

/* ------------------------------------------------------------------ helpers */
static char *slurp(const char *p, size_t *n) { return bbsem_read_file(p, n, 1u << 28); }
static int spit(const char *p, const void *d, size_t n) { FILE *f = bbsem_fopen(p, "wb"); size_t w; if (!f) return -1; w = fwrite(d, 1, n, f); fclose(f); return w == n ? 0 : -1; }
static void cp(const char *a, const char *b) { size_t n; char *s = slurp(a, &n); if (s) { spit(b, s, n); free(s); } }
static void model_copy(const char *name, char *out, size_t cap) {
    const char *f[] = {"bbsem-model.json", "fake_int8.onnx", "vocab.txt"}; char a[1200], b[1200]; int i;
    snprintf(out, cap, "%s/%s", TMPD, name); qmkdir(out);
    for (i = 0; i < 3; i++) { snprintf(a, sizeof a, "%s/%s", FIXDIR, f[i]); snprintf(b, sizeof b, "%s/%s", out, f[i]); cp(a, b); }
}
static bbsem_ctx *ctxn(int n) { bbsem_ctx_config c; memset(&c, 0, sizeof c); c.max_concurrent = n; return bbsem_ctx_create(&c); }
static int load(bbsem_ctx *c, const char *dir, const char *plug, bbsem_err *e) {
    bbsem_model_spec s; s.model_dir = dir; s.plugin_path = plug; s.threads = 1; memset(e, 0, sizeof *e);
    return bbsem_ctx_load_model(c, &s, NULL, e);
}
/* words from arrays: ids w000001.., 300 ms slots, one segment unless seg[] given */
static bbsem_input *mk(const char *const *t, int n, const char *sha, const char *rev, bbsem_err *e) {
    bbsem_word *w = (bbsem_word *)calloc((size_t)n + 1, sizeof *w); char (*ids)[16] = calloc((size_t)n + 1, 16); int i; bbsem_input *in;
    for (i = 0; i < n; i++) { snprintf(ids[i], 16, "w%06d", i + 1); w[i].id = ids[i]; w[i].text = t[i]; w[i].segment_id = "s000001";
        w[i].start_us = (int64_t)i * 300000; w[i].end_us = w[i].start_us + 250000; }
    in = bbsem_input_from_words(TID, "fa", "rtl", w, n, sha, rev, e);
    free(w); free(ids); return in;
}
static bbsem_result *an(bbsem_ctx *c, bbsem_input *in, bbsem_provider_kind p, const bbsem_override *ov, int nov, uint64_t g, bbsem_cancel *cx, int *rc, bbsem_err *e) {
    bbsem_options o; bbsem_result *r = NULL; bbsem_options_default(&o); o.provider = p; memset(e, 0, sizeof *e);
    *rc = bbsem_analyze(c, in, &o, ov, nov, g, cx, &r, e); return r;
}
static char *rjson(const bbsem_result *r) { return r ? bbsem_result_to_json(r, 0) : NULL; }
static const char *T8[] = {"قیمت", "این", "گوشی", "فقط", "دوازده", "میلیون", "تومان", "است."};
static const char *TMIX[] = {"سلام", "به", "کافه‌ی", "بلوبری!", "iPhone", "۱۵", "خیلی", "مهم", "است", "؟"};

/* ================================================================== A: projection immutability, stable ids/timestamps */
static void suite_projection(void) {
    bbsem_err e; int i, ok;
    /* A1 caller buffers mutated after creation do not change the projection */
    {
        char t0[64], t1[64], id0[16], id1[16], sg[16]; bbsem_word w[2]; bbsem_input *in; char d0[65];
        strcpy(t0, "می\xE2\x80\x8C" "خواهم"); strcpy(t1, "iPhone\xF0\x9F\x98\x80"); strcpy(id0, "w000010"); strcpy(id1, "w000020"); strcpy(sg, "s000003");
        w[0].id = id0; w[0].text = t0; w[0].segment_id = sg; w[0].start_us = 1000; w[0].end_us = 2000;
        w[1].id = id1; w[1].text = t1; w[1].segment_id = sg; w[1].start_us = 2000; w[1].end_us = 2000; /* zero-length word allowed */
        in = bbsem_input_from_words(TID, "fa", "rtl", w, 2, NULL, "rev-1", &e);
        ok = in != NULL;
        if (in) {
            strcpy(d0, bbsem_input_projection_sha256(in));
            memset(t0, 'X', 10); strcpy(id0, "w999999"); strcpy(sg, "s999999"); w[0].start_us = 5;
            ok = !strcmp(bbsem_input_word(in, 0)->text, "می\xE2\x80\x8C" "خواهم") && !strcmp(bbsem_input_word(in, 0)->id, "w000010") &&
                 !strcmp(bbsem_input_word(in, 0)->segment_id, "s000003") && bbsem_input_word(in, 0)->start_us == 1000 &&
                 !strcmp(bbsem_input_word(in, 1)->text, "iPhone\xF0\x9F\x98\x80") && bbsem_input_word(in, 1)->end_us == 2000 &&
                 !strcmp(d0, bbsem_input_projection_sha256(in));
        }
        CHK("A1", ok, "projection copies ids/text bytes (ZWNJ, emoji)/segment/timing; caller mutation after creation has no effect");
        bbsem_input_release(in);
    }
    /* A2 analysis never rewrites/drops/merges/re-orders words or timestamps; result ids follow input ids 1:1 */
    {
        const char *t[] = {"اگر", "اگر", "۱۲", "میلیون", "تومان", "خب", "\xE2\x80\x8C", "واقعاً!", "Samsung", "است."};
        bbsem_word w[10]; char ids[10][16]; bbsem_input *in; bbsem_ctx *c = ctxn(2); bbsem_result *r[3]; int rc, k, okk = 1; char snap[10][128]; int64_t st[10];
        for (i = 0; i < 10; i++) { snprintf(ids[i], 16, "w%06d", 101 + i * 7); w[i].id = ids[i]; w[i].text = t[i]; w[i].segment_id = i < 5 ? "s000001" : "s000002";
            w[i].start_us = 9007199254000000LL + (int64_t)i * 1000000; w[i].end_us = w[i].start_us + (i == 9 ? 991 : 400000); }
        in = bbsem_input_from_words(TID, "fa", "rtl", w, 10, NULL, NULL, &e);
        for (i = 0; in && i < 10; i++) { snprintf(snap[i], sizeof snap[i], "%s", bbsem_input_word(in, i)->text); st[i] = bbsem_input_word(in, i)->start_us; }
        for (k = 0; k < 3 && in; k++) {
            r[k] = an(c, in, k == 0 ? BBSEM_PROVIDER_RULES : BBSEM_PROVIDER_AUTO, NULL, 0, (uint64_t)k + 1, NULL, &rc, &e);
            okk = okk && r[k] && rc == 0 && bbsem_result_count(r[k]) == 10;
            for (i = 0; r[k] && i < 10; i++) okk = okk && !strcmp(bbsem_result_rec(r[k], i)->word_id, ids[i]) && bbsem_result_find(r[k], ids[i]) == bbsem_result_rec(r[k], i);
        }
        for (i = 0; in && i < 10; i++) okk = okk && !strcmp(bbsem_input_word(in, i)->text, snap[i]) && bbsem_input_word(in, i)->start_us == st[i] && !strcmp(bbsem_input_word(in, i)->id, ids[i]);
        CHK("A2", in && okk, "10 words incl. repeat, zero-token ZWNJ word, timestamps near 2^53: count, order and ids 1:1 in 3 analyses; input unchanged");
        /* A3 result keeps its input alive after the caller releases it (ids remain valid) */
        bbsem_input_release(in);
        okk = r[0] && !strcmp(bbsem_result_rec(r[0], 3)->word_id, ids[3]) && bbsem_result_input(r[0]) && bbsem_input_word(bbsem_result_input(r[0]), 9)->end_us == st[9] + 991;
        CHK("A3", okk, "result retains its bound input: word ids/timestamps valid after the caller's release");
        for (k = 0; k < 3; k++) bbsem_result_release(r[k]);
        bbsem_ctx_destroy(c);
    }
    /* A4 projection digest: changes with every projected field, ignores host revision / transcript digest */
    {
        const char *a[] = {"سلام", "دنیا"}, *b[] = {"سلام", "دنیا "}, *z[] = {"سلام", "دنیا"};
        bbsem_input *x = mk(a, 2, NULL, NULL, &e), *y = mk(b, 2, NULL, NULL, &e),
                    *q = mk(z, 2, "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef", "other-rev", &e);
        bbsem_word w[2]; bbsem_input *p1, *p2, *p3, *p4;
        w[0].id = "w000001"; w[0].text = "سلام"; w[0].segment_id = "s000001"; w[0].start_us = 0; w[0].end_us = 250000;
        w[1].id = "w000002"; w[1].text = "دنیا"; w[1].segment_id = "s000001"; w[1].start_us = 300000; w[1].end_us = 550000;
        p1 = bbsem_input_from_words(TID, "fa", "rtl", w, 2, NULL, NULL, &e);
        w[1].end_us = 550001; p2 = bbsem_input_from_words(TID, "fa", "rtl", w, 2, NULL, NULL, &e); w[1].end_us = 550000;
        w[1].segment_id = "s000002"; p3 = bbsem_input_from_words(TID, "fa", "rtl", w, 2, NULL, NULL, &e); w[1].segment_id = "s000001";
        p4 = bbsem_input_from_words(TID, "fa", "ltr", w, 2, NULL, NULL, &e);
        ok = x && y && q && p1 && p2 && p3 && p4 && strcmp(bbsem_input_projection_sha256(x), bbsem_input_projection_sha256(y)) &&
             !strcmp(bbsem_input_projection_sha256(x), bbsem_input_projection_sha256(q)) && !strcmp(bbsem_input_projection_sha256(x), bbsem_input_projection_sha256(p1)) &&
             strcmp(bbsem_input_projection_sha256(p1), bbsem_input_projection_sha256(p2)) && strcmp(bbsem_input_projection_sha256(p1), bbsem_input_projection_sha256(p3)) &&
             strcmp(bbsem_input_projection_sha256(p1), bbsem_input_projection_sha256(p4));
        CHK("A4", ok, "projection digest changes with text (+1 trailing space), end_us (+1 us), segment, direction; equal for host revision/transcript digest changes");
        bbsem_input_release(x); bbsem_input_release(y); bbsem_input_release(q); bbsem_input_release(p1); bbsem_input_release(p2); bbsem_input_release(p3); bbsem_input_release(p4);
    }
    /* A5 digest injectivity: word text containing TAB/LF is schema-valid; must not collide with a different projection */
    {
        bbsem_word w1[2], w2[1]; bbsem_input *p, *q;
        w1[0].id = "w000001"; w1[0].text = "a"; w1[0].segment_id = "s000001"; w1[0].start_us = 0; w1[0].end_us = 250000;
        w1[1].id = "w000002"; w1[1].text = "b"; w1[1].segment_id = "s000001"; w1[1].start_us = 300000; w1[1].end_us = 550000;
        w2[0].id = "w000001"; w2[0].text = "a\nw000002\t300000\t550000\ts000001\tb"; w2[0].segment_id = "s000001"; w2[0].start_us = 0; w2[0].end_us = 250000;
        p = bbsem_input_from_words(TID, "fa", "rtl", w1, 2, NULL, NULL, &e);
        memset(&e, 0, sizeof e);
        q = bbsem_input_from_words(TID, "fa", "rtl", w2, 1, NULL, NULL, &e);
        if (!q) CHK("A5", 1, "control characters in word text refused (%s) — no digest ambiguity", e.msg);
        else CHK("A5", strcmp(bbsem_input_projection_sha256(p), bbsem_input_projection_sha256(q)) != 0,
                 "2-word projection vs 1-word projection whose text embeds LF/TAB: digests %s / %s", bbsem_input_projection_sha256(p), bbsem_input_projection_sha256(q));
        bbsem_input_release(p); bbsem_input_release(q);
    }
    /* A6 U+0000 inside a JSON word text (schema-valid string): must be refused or preserved byte-exact, never truncated */
    {
        const char *js = "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"3f1c2a4e-8b7d-4c1e-9a2b-5d6e7f8a9b0c\",\"language\":\"fa\",\"direction\":\"rtl\","
                         "\"content_id\":null,\"source\":{\"asset_id\":\"7a8b9c0d-1e2f-4a7b-8c8d-9e0f1a2b3c4d\",\"asset_sha256\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\",\"audio_stream\":0,\"range_us\":null},\"engine\":{\"id\":\"qa\",\"version\":\"1\",\"package_id\":\"qa\",\"package_version\":\"1\",\"word_timing\":\"native\"},\"low_confidence_threshold\":0.5,\"created_at\":\"2026-12-09T00:00:00Z\",\"segments\":[{\"id\":\"s000001\",\"start_us\":0,\"end_us\":9007199254740991,\"text\":\"\",\"confidence\":null}],\"words\":[{\"id\":\"w000001\",\"text\":\"ab\\u0000cd\",\"start_us\":0,\"end_us\":10,\"confidence\":null,\"segment_id\":\"s000001\"}]}";
        bbsem_input *in; memset(&e, 0, sizeof e);
        in = bbsem_input_from_transcript_json(js, strlen(js), NULL, NULL, &e);
        if (!in) CHK("A6", 1, "text with U+0000 refused: %s", e.msg);
        else CHK("A6", 0, "text \"ab\\u0000cd\" accepted and projected as \"%s\" (%d bytes) — not byte-identical to the transcript",
                 bbsem_input_word(in, 0)->text, (int)strlen(bbsem_input_word(in, 0)->text));
        bbsem_input_release(in);
    }
}

/* ================================================================== B: revision and generation binding */
static void suite_binding(void) {
    bbsem_err e; bbsem_ctx *c = ctxn(2); int rc, ok; bbsem_result *r; char *j; const char *sha = "aa00000000000000000000000000000000000000000000000000000000000000";
    bbsem_input *in = mk(T8, 8, sha, "doc-7/rev-42", &e);
    r = an(c, in, BBSEM_PROVIDER_RULES, NULL, 0, 977, NULL, &rc, &e);
    j = rjson(r);
    ok = r && bbsem_result_generation(r) == 977 && bbsem_result_input(r) == in && j && strstr(j, "\"transcript_sha256\":\"aa000000") &&
         strstr(j, "\"host_revision\":\"doc-7/rev-42\"") && strstr(j, "\"generation\":977") && strstr(j, bbsem_input_projection_sha256(in)) &&
         strstr(j, "\"transcript_id\":\"3f1c2a4e-8b7d-4c1e-9a2b-5d6e7f8a9b0c\"");
    CHK("B1", ok, "result carries generation 977, transcript id, host digest, host revision and projection digest verbatim");
    free(j); bbsem_result_release(r); bbsem_input_release(in);
    in = mk(T8, 8, NULL, NULL, &e); r = an(c, in, BBSEM_PROVIDER_RULES, NULL, 0, 1, NULL, &rc, &e); j = rjson(r);
    CHK("B2", j && strstr(j, "\"transcript_sha256\":null") && strstr(j, "\"host_revision\":null"), "no host digest/revision -> null, never fabricated");
    free(j); bbsem_result_release(r); bbsem_input_release(in);
    {
        const char *badsha[] = {"AA00000000000000000000000000000000000000000000000000000000000000", "aa0000", "zz00000000000000000000000000000000000000000000000000000000000000"};
        int i, okb = 1; char longrev[300];
        for (i = 0; i < 3; i++) { memset(&e, 0, sizeof e); in = mk(T8, 8, badsha[i], NULL, &e); okb = okb && !in && e.code == BBSEM_E_ARG; bbsem_input_release(in); }
        memset(longrev, 'r', 299); longrev[299] = 0; memset(&e, 0, sizeof e); in = mk(T8, 8, NULL, longrev, &e); okb = okb && !in; bbsem_input_release(in);
        CHK("B3", okb, "malformed host digest (uppercase, short, non-hex) and over-long host revision rejected E_ARG");
    }
    bbsem_ctx_destroy(c);
}

/* ================================================================== C: latest-wins stale-result rejection */
typedef struct { bbsem_ctx *c; bbsem_input *in; bbsem_slot *s; uint64_t g; int delay; int rc_an, rc_acc; bbsem_provider_kind pk; } sjob;
static void sjob_main(void *p) {
    sjob *j = (sjob *)p; bbsem_err e; bbsem_result *r = NULL;
    r = an(j->c, j->in, j->pk, NULL, 0, j->g, NULL, &j->rc_an, &e);
    if (j->delay) bbsem_sleep_ms(j->delay);
    j->rc_acc = r ? bbsem_slot_accept(j->s, r, bbsem_input_projection_sha256(j->in)) : -1;
    if (j->rc_acc != BBSEM_OK) bbsem_result_release(r);
}
static void suite_slot(void) {
    bbsem_err e; bbsem_ctx *c = ctxn(16); bbsem_slot *s = bbsem_slot_new(); int rc, ok; uint64_t g1, g2, g3; bbsem_result *r1, *r2, *r3, *cur;
    bbsem_input *in = mk(T8, 8, NULL, NULL, &e), *in2 = mk(TMIX, 10, NULL, NULL, &e);
    g1 = bbsem_slot_begin(s); g2 = bbsem_slot_begin(s);
    r1 = an(c, in, BBSEM_PROVIDER_RULES, NULL, 0, g1, NULL, &rc, &e); r2 = an(c, in, BBSEM_PROVIDER_RULES, NULL, 0, g2, NULL, &rc, &e);
    ok = bbsem_slot_accept(s, r2, bbsem_input_projection_sha256(in)) == BBSEM_OK && bbsem_slot_accept(s, r1, bbsem_input_projection_sha256(in)) == BBSEM_E_STALE;
    cur = bbsem_slot_current(s); ok = ok && cur == r2; bbsem_result_release(cur); bbsem_result_release(r1);
    CHK("C1", ok, "older generation completing after a newer one is refused E_STALE; current stays the newer result");
    g3 = bbsem_slot_begin(s); r3 = an(c, in2, BBSEM_PROVIDER_RULES, NULL, 0, g3, NULL, &rc, &e);
    ok = bbsem_slot_accept(s, r3, bbsem_input_projection_sha256(in)) == BBSEM_E_STALE;
    CHK("C2", ok, "newest generation bound to another projection (expected digest mismatch) refused E_STALE");
    ok = bbsem_slot_accept(s, r3, bbsem_input_projection_sha256(in2)) == BBSEM_OK; cur = bbsem_slot_current(s);
    CHK("C3", ok && cur == r3 && bbsem_result_generation(cur) == g3, "matching generation + digest accepted, replaces previous (released by the slot)");
    bbsem_result_release(cur);
    /* C4 race: 12 analyses with interleaved begin(), random completion order; only the newest generation may stay current */
    {
        sjob j[12]; bbsem_thread *th[12]; int i, acc = 0, stale = 0; uint64_t newest = 0;
        for (i = 0; i < 12; i++) { memset(&j[i], 0, sizeof j[i]); j[i].c = c; j[i].in = in; j[i].s = s; j[i].pk = BBSEM_PROVIDER_RULES;
            j[i].g = bbsem_slot_begin(s); newest = j[i].g; j[i].delay = ((i * 7919) % 13) * 7; }
        for (i = 0; i < 12; i++) th[i] = bbsem_thread_start(sjob_main, &j[i]);
        for (i = 0; i < 12; i++) bbsem_thread_join(th[i]);
        for (i = 0; i < 12; i++) { if (j[i].rc_acc == BBSEM_OK) acc++; else if (j[i].rc_acc == BBSEM_E_STALE) stale++; }
        cur = bbsem_slot_current(s);
        CHK("C4", cur && bbsem_result_generation(cur) == newest && acc == 1 && stale == 11, "12 concurrent analyses, completion order shuffled: accepted %d, stale %d, current generation %llu (newest %llu)",
            acc, stale, (unsigned long long)(cur ? bbsem_result_generation(cur) : 0), (unsigned long long)newest);
        bbsem_result_release(cur);
    }
    /* C5 slot accepting a model result keeps the model lease until the slot replaces/frees it */
    bbsem_slot_free(s); bbsem_input_release(in); bbsem_input_release(in2); bbsem_ctx_destroy(c);
}

/* ================================================================== D: rules determinism and independence from the runtime */
static void suite_rules(void) {
    bbsem_err e; bbsem_ctx *c = ctxn(2), *c2 = ctxn(2); int rc, i, ok = 1; char h0[65], h[65], dir[1024]; bbsem_result *r;
    bbsem_input *in = mk(TMIX, 10, NULL, NULL, &e);
    r = an(c, in, BBSEM_PROVIDER_RULES, NULL, 0, 1, NULL, &rc, &e); bbsem_result_digest(r, 6, h0); bbsem_result_release(r);
    for (i = 0; i < 200; i++) { r = an(c, in, BBSEM_PROVIDER_RULES, NULL, 0, 1, NULL, &rc, &e); bbsem_result_digest(r, 6, h); ok = ok && !strcmp(h, h0) && rc == 0; bbsem_result_release(r); }
    model_copy("m_rules", dir, sizeof dir);
    rc = load(c2, dir, PLUG, &e);
    r = an(c2, in, BBSEM_PROVIDER_RULES, NULL, 0, 1, NULL, &rc, &e); bbsem_result_digest(r, 6, h);
    ok = ok && !strcmp(h, h0) && bbsem_ctx_model_leases(c2) == 0 && !strcmp(bbsem_result_provenance(r)->provider_id, "rules");
    bbsem_result_release(r);
    CHK("D1", ok, "Rules: 201 analyses identical digest %.16s; with a model loaded, RULES output identical and takes no model lease", h0);
    bbsem_ctx_unload_if_idle(c2); bbsem_ctx_destroy(c2); bbsem_input_release(in); bbsem_ctx_destroy(c);
}

/* ================================================================== E: provider fallback and truthful provenance */
static void suite_providers(void) {
    bbsem_err e; bbsem_ctx *c = ctxn(2); int rc, ok; bbsem_result *r; char dir[1024], p[1200]; const bbsem_provenance *pv;
    bbsem_input *in = mk(TMIX, 10, NULL, NULL, &e);
    r = an(c, in, BBSEM_PROVIDER_MODEL, NULL, 0, 1, NULL, &rc, &e);
    CHK("E1", !r && rc == BBSEM_E_UNAVAILABLE, "MODEL without a model -> %s (no result)", bbsem_status_name(rc));
    r = an(c, in, BBSEM_PROVIDER_AUTO, NULL, 0, 1, NULL, &rc, &e); pv = bbsem_result_provenance(r);
    CHK("E2", r && !strcmp(pv->provider_id, "rules") && pv->fallback_reason[0] && !pv->model_repo[0] && bbsem_result_rec(r, 0)->score_source == BBSEM_SRC_RULES,
        "AUTO without a model -> rules, fallback_reason \"%s\", no model identity", r ? pv->fallback_reason : "");
    bbsem_result_release(r);
    model_copy("m_prov", dir, sizeof dir); rc = load(c, dir, PLUG, &e);
    r = an(c, in, BBSEM_PROVIDER_AUTO, NULL, 0, 1, NULL, &rc, &e); pv = bbsem_result_provenance(r);
    ok = r && !strcmp(pv->provider_id, "shenavasanj") && !strcmp(pv->model_repo, "Reza2kn/ShenavaSanj-v1.0") && strstr(pv->runtime, "fake") && pv->threads == 1 && !pv->fallback_reason[0];
    CHK("E3", ok, "AUTO with model -> provider %s, runtime \"%s\", variant %s, no fallback reason", r ? pv->provider_id : "-", r ? pv->runtime : "-", r ? pv->model_variant : "-");
    bbsem_result_release(r);
    qsetenv("BBSS_FAKE_FAIL", "1");
    r = an(c, in, BBSEM_PROVIDER_AUTO, NULL, 0, 1, NULL, &rc, &e); pv = bbsem_result_provenance(r);
    ok = r && rc == 0 && !strcmp(pv->provider_id, "rules") && strstr(pv->fallback_reason, "model failed") && !pv->model_repo[0] && bbsem_ctx_model_leases(c) == 0;
    CHK("E4", ok, "AUTO with failing inference -> rules labelled rules, reason \"%s\", no model identity, no lease", r ? pv->fallback_reason : "");
    bbsem_result_release(r);
    r = an(c, in, BBSEM_PROVIDER_MODEL, NULL, 0, 1, NULL, &rc, &e);
    CHK("E5", !r && rc == BBSEM_E_INFERENCE, "MODEL with failing inference -> %s, no partial result", bbsem_status_name(rc));
    qsetenv("BBSS_FAKE_FAIL", NULL);
    CHK("E6", bbsem_ctx_unload_if_idle(c) == BBSEM_OK && bbsem_ctx_active(c) == 0, "no lease/active work left behind by failed analyses");
    /* E7 load failures leave the context Rules-capable and report the class truthfully */
    {
        struct { const char *what; int expect; } k[8]; int i, okk = 1; char d2[1024]; size_t n; char *s;
        k[0].what = "plugin ABI 4"; k[0].expect = BBSEM_E_INCOMPATIBLE; /* J02 adaptation C4: ABI 3 is now supported (bbss_open3); 4 is the first unsupported version */ k[1].what = "plugin open failure"; k[1].expect = BBSEM_E_INFERENCE;
        k[2].what = "descriptor missing"; k[2].expect = BBSEM_E_MISSING; k[3].what = "onnx flipped byte"; k[3].expect = BBSEM_E_CORRUPT;
        k[4].what = "onnx truncated"; k[4].expect = BBSEM_E_CORRUPT; k[5].what = "descriptor revision changed"; k[5].expect = BBSEM_E_INCOMPATIBLE;
        k[6].what = "descriptor file name ../x"; k[6].expect = BBSEM_E_CORRUPT; k[7].what = "plugin path missing"; k[7].expect = BBSEM_E_MISSING;
        for (i = 0; i < 8; i++) {
            bbsem_ctx *c3 = ctxn(1); const char *pl = PLUG; char nm[32];
            snprintf(nm, sizeof nm, "m_bad%d", i); model_copy(nm, d2, sizeof d2);
            if (i == 0) qsetenv("BBSS_FAKE_ABI", "4");
            if (i == 1) qsetenv("BBSS_FAKE_OPEN_FAIL", "1");
            if (i == 2) { snprintf(p, sizeof p, "%s/bbsem-model.json", d2); remove(p); }
            if (i == 3) { snprintf(p, sizeof p, "%s/fake_int8.onnx", d2); s = slurp(p, &n); s[n - 1] ^= 0x01; spit(p, s, n); free(s); }
            if (i == 4) { snprintf(p, sizeof p, "%s/fake_int8.onnx", d2); s = slurp(p, &n); spit(p, s, n - 5); free(s); }
            if (i == 5 || i == 6) { snprintf(p, sizeof p, "%s/bbsem-model.json", d2); s = slurp(p, &n); cJSON *dj = cJSON_Parse(s); free(s);
                if (i == 5) cJSON_ReplaceItemInObject(dj, "revision", cJSON_CreateString("0000000000000000000000000000000000000000"));
                else cJSON_ReplaceItemInObject(cJSON_GetArrayItem(cJSON_GetObjectItem(dj, "files"), 0), "name", cJSON_CreateString("../fake_int8.onnx"));
                s = cJSON_Print(dj); spit(p, s, strlen(s)); free(s); cJSON_Delete(dj); }
            if (i == 7) pl = "Z:/qa/no/such/plugin.dll";
            rc = load(c3, d2, pl, &e);
            qsetenv("BBSS_FAKE_ABI", NULL); qsetenv("BBSS_FAKE_OPEN_FAIL", NULL);
            { int rc2; bbsem_err e2; r = an(c3, in, BBSEM_PROVIDER_AUTO, NULL, 0, 1, NULL, &rc2, &e2); } /* AUTO still works */
            if (rc != k[i].expect || !r || strcmp(bbsem_result_provenance(r)->provider_id, "rules") || bbsem_ctx_model_loaded(c3)) {
                okk = 0; rec("FAIL", "E7", "%s: load %s (expected %s), auto provider %s", k[i].what, bbsem_status_name(rc), bbsem_status_name(k[i].expect), r ? bbsem_result_provenance(r)->provider_id : "none");
            }
            bbsem_result_release(r); bbsem_ctx_destroy(c3);
        }
        if (okk) CHK("E7", 1, "8 load failures (ABI, open, missing descriptor, flipped/truncated ONNX, identity, unsafe name, missing plugin) reported with the right class; AUTO stays rules");
    }
    bbsem_input_release(in); bbsem_ctx_destroy(c);
}

/* ================================================================== F: manual override preservation */
static void suite_overrides(void) {
    bbsem_err e; bbsem_ctx *c = ctxn(2); int rc, ok, i; bbsem_result *r1, *r2, *r3; char dir[1024];
    bbsem_input *in = mk(TMIX, 10, NULL, NULL, &e); bbsem_override ov[3]; const bbsem_rec *x;
    memset(ov, 0, sizeof ov);
    ov[0].word_id = "w000002"; ov[0].set_emphasis = 1; ov[0].emphasis = 0.97; ov[0].set_highlight = 1; ov[0].highlight = 1; ov[0].approved = 1;
    ov[1].word_id = "w000005"; ov[1].set_highlight = 1; ov[1].highlight = 0; ov[1].set_break = 1; ov[1].break_after = BBSEM_BREAK_SENTENCE;
    ov[2].word_id = "w424242"; ov[2].set_emphasis = 1; ov[2].emphasis = 0.1;
    r1 = an(c, in, BBSEM_PROVIDER_RULES, ov, 3, 1, NULL, &rc, &e);
    model_copy("m_ov", dir, sizeof dir); load(c, dir, PLUG, &e);
    r2 = an(c, in, BBSEM_PROVIDER_MODEL, ov, 3, 2, NULL, &rc, &e);
    r3 = an(c, in, BBSEM_PROVIDER_AUTO, ov, 3, 3, NULL, &rc, &e);
    ok = r1 && r2 && r3;
    for (i = 0; ok && i < 3; i++) {
        const bbsem_result *r = i == 0 ? r1 : i == 1 ? r2 : r3;
        x = bbsem_result_find(r, "w000002");
        ok = ok && fabs(x->emphasis - 0.97) < 1e-12 && x->highlight == 1 && x->approved && x->emphasis_source == BBSEM_SRC_OVERRIDE && x->highlight_source == BBSEM_SRC_OVERRIDE;
        x = bbsem_result_find(r, "w000005");
        ok = ok && x->highlight == 0 && x->highlight_source == BBSEM_SRC_OVERRIDE && x->break_after == BBSEM_BREAK_SENTENCE && x->break_source == BBSEM_SRC_OVERRIDE && !x->approved;
        ok = ok && bbsem_result_orphan_overrides(r) == 1;
    }
    CHK("F1", ok, "overrides survive re-analysis and RULES->MODEL->AUTO provider changes; sources 'override'; orphan kept and counted (1)");
    /* F2 invalid overrides rejected */
    {
        bbsem_override b; int codes = 1; double nan_ = sqrt(-1.0);
        memset(&b, 0, sizeof b); b.word_id = "w000001"; b.set_emphasis = 1; b.emphasis = 1.5; bbsem_result_release(an(c, in, BBSEM_PROVIDER_RULES, &b, 1, 1, NULL, &rc, &e)); codes = codes && rc == BBSEM_E_ARG;
        b.emphasis = nan_; bbsem_result_release(an(c, in, BBSEM_PROVIDER_RULES, &b, 1, 1, NULL, &rc, &e)); codes = codes && rc == BBSEM_E_ARG;
        memset(&b, 0, sizeof b); b.word_id = "w000001"; b.set_highlight = 1; b.highlight = 2; bbsem_result_release(an(c, in, BBSEM_PROVIDER_RULES, &b, 1, 1, NULL, &rc, &e)); codes = codes && rc == BBSEM_E_ARG;
        memset(&b, 0, sizeof b); b.word_id = "w000001"; b.approved = 1; bbsem_result_release(an(c, in, BBSEM_PROVIDER_RULES, &b, 1, 1, NULL, &rc, &e)); codes = codes && rc == BBSEM_E_ARG;
        memset(&b, 0, sizeof b); b.word_id = NULL; b.set_emphasis = 1; bbsem_result_release(an(c, in, BBSEM_PROVIDER_RULES, &b, 1, 1, NULL, &rc, &e)); codes = codes && rc == BBSEM_E_ARG;
        { bbsem_override d[2]; memset(d, 0, sizeof d); d[0].word_id = d[1].word_id = "w000003"; d[0].set_emphasis = d[1].set_emphasis = 1;
          bbsem_result_release(an(c, in, BBSEM_PROVIDER_RULES, d, 2, 1, NULL, &rc, &e)); codes = codes && rc == BBSEM_E_ARG; }
        bbsem_result_release(an(c, in, BBSEM_PROVIDER_RULES, ov, -1, 1, NULL, &rc, &e)); codes = codes && rc == BBSEM_E_ARG;
        CHK("F2", codes, "invalid overrides rejected E_ARG: emphasis 1.5, NaN, highlight 2, approved without decision, null id, duplicate id, negative count");
    }
    /* F3 override on a word the model cannot score (zero-token word): decision/source must stay consistent */
    {
        const char *t[] = {"سلام", "\xD9\x8B", "خیلی", "مهم"}; bbsem_input *zi = mk(t, 4, NULL, NULL, &e); bbsem_override z; bbsem_result *rz;
        memset(&z, 0, sizeof z); z.word_id = "w000002"; z.set_emphasis = 1; z.emphasis = 0.95;
        rz = an(c, zi, BBSEM_PROVIDER_MODEL, &z, 1, 1, NULL, &rc, &e);
        x = rz ? bbsem_result_find(rz, "w000002") : NULL;
        if (!x) CHK("F3", 0, "analysis failed: %s", e.msg);
        else {
            int consistent = (x->highlight < 0 && x->highlight_source == BBSEM_SRC_UNAVAILABLE) || (x->highlight >= 0 && x->highlight_source != BBSEM_SRC_UNAVAILABLE);
            CHK("F3", consistent && x->importance < 0 && x->score_source == BBSEM_SRC_UNAVAILABLE && x->emphasis_source == BBSEM_SRC_OVERRIDE,
                "zero-token word with emphasis override 0.95: importance %s, emphasis %.2f (%s), highlight %d (source %s)",
                x->importance < 0 ? "unavailable" : "scored", x->emphasis, bbsem_source_name(x->emphasis_source), x->highlight, bbsem_source_name(x->highlight_source));
        }
        bbsem_result_release(rz); bbsem_input_release(zi);
    }
    bbsem_result_release(r1); bbsem_result_release(r2); bbsem_result_release(r3);
    bbsem_ctx_unload_if_idle(c); bbsem_ctx_destroy(c); bbsem_input_release(in);
}

/* ================================================================== G: malformed input and argument errors */
static void suite_malformed(void) {
    static const char *H = "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"3f1c2a4e-8b7d-4c1e-9a2b-5d6e7f8a9b0c\",\"language\":\"fa\",\"direction\":\"rtl\",\"content_id\":null,\"source\":{\"asset_id\":\"7a8b9c0d-1e2f-4a7b-8c8d-9e0f1a2b3c4d\",\"asset_sha256\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\",\"audio_stream\":0,\"range_us\":null},\"engine\":{\"id\":\"qa\",\"version\":\"1\",\"package_id\":\"qa\",\"package_version\":\"1\",\"word_timing\":\"native\"},\"low_confidence_threshold\":0.5,\"created_at\":\"2026-12-09T00:00:00Z\",\"segments\":[{\"id\":\"s000001\",\"start_us\":0,\"end_us\":9007199254740991,\"text\":\"\",\"confidence\":null}],\"words\":[";
    static const char *W = "{\"id\":\"w000001\",\"text\":\"x\",\"start_us\":0,\"end_us\":10,\"confidence\":null,\"segment_id\":\"s000001\"}";
    struct { const char *name; const char *words; } cs[] = {
        {"id w123", "{\"id\":\"w123\",\"text\":\"x\",\"start_us\":0,\"end_us\":1,\"confidence\":null,\"segment_id\":\"s000001\"}"},
        {"id W000001", "{\"id\":\"W000001\",\"text\":\"x\",\"start_us\":0,\"end_us\":1,\"confidence\":null,\"segment_id\":\"s000001\"}"},
        {"id 10 digits", "{\"id\":\"w0000000001\",\"text\":\"x\",\"start_us\":0,\"end_us\":1,\"confidence\":null,\"segment_id\":\"s000001\"}"},
        {"segment id", "{\"id\":\"w000001\",\"text\":\"x\",\"start_us\":0,\"end_us\":1,\"confidence\":null,\"segment_id\":\"seg1\"}"},
        {"empty text", "{\"id\":\"w000001\",\"text\":\"\",\"start_us\":0,\"end_us\":1,\"confidence\":null,\"segment_id\":\"s000001\"}"},
        {"text number", "{\"id\":\"w000001\",\"text\":5,\"start_us\":0,\"end_us\":1,\"confidence\":null,\"segment_id\":\"s000001\"}"},
        {"start negative", "{\"id\":\"w000001\",\"text\":\"x\",\"start_us\":-1,\"end_us\":1,\"confidence\":null,\"segment_id\":\"s000001\"}"},
        {"start fractional", "{\"id\":\"w000001\",\"text\":\"x\",\"start_us\":0.5,\"end_us\":1,\"confidence\":null,\"segment_id\":\"s000001\"}"},
        {"start string", "{\"id\":\"w000001\",\"text\":\"x\",\"start_us\":\"0\",\"end_us\":1,\"confidence\":null,\"segment_id\":\"s000001\"}"},
        {"end > 2^53-1", "{\"id\":\"w000001\",\"text\":\"x\",\"start_us\":0,\"end_us\":9007199254740993,\"confidence\":null,\"segment_id\":\"s000001\"}"},
        {"end < start", "{\"id\":\"w000001\",\"text\":\"x\",\"start_us\":5,\"end_us\":4,\"confidence\":null,\"segment_id\":\"s000001\"}"},
        {"confidence 1.5", "{\"id\":\"w000001\",\"text\":\"x\",\"start_us\":0,\"end_us\":1,\"confidence\":1.5,\"segment_id\":\"s000001\"}"},
        {"confidence string", "{\"id\":\"w000001\",\"text\":\"x\",\"start_us\":0,\"end_us\":1,\"confidence\":\"0.5\",\"segment_id\":\"s000001\"}"},
        {"confidence missing", "{\"id\":\"w000001\",\"text\":\"x\",\"start_us\":0,\"end_us\":1,\"segment_id\":\"s000001\"}"},
        {"duplicate ids", "{\"id\":\"w000001\",\"text\":\"x\",\"start_us\":0,\"end_us\":1,\"confidence\":null,\"segment_id\":\"s000001\"},{\"id\":\"w000001\",\"text\":\"y\",\"start_us\":2,\"end_us\":3,\"confidence\":null,\"segment_id\":\"s000001\"}"},
        {"unordered", "{\"id\":\"w000001\",\"text\":\"x\",\"start_us\":5,\"end_us\":6,\"confidence\":null,\"segment_id\":\"s000001\"},{\"id\":\"w000002\",\"text\":\"y\",\"start_us\":2,\"end_us\":3,\"confidence\":null,\"segment_id\":\"s000001\"}"},
        {"word not object", "\"w000001\""},
        {"text 201 code points", NULL},
        {"invalid UTF-8", NULL},
    };
    int n = (int)(sizeof cs / sizeof cs[0]), i, refused = 0; char buf[4096]; bbsem_err e; bbsem_input *in;
    for (i = 0; i < n; i++) {
        if (!strcmp(cs[i].name, "text 201 code points")) {
            char t[700]; int k; for (k = 0; k < 201; k++) { t[2 * k] = (char)0xD8; t[2 * k + 1] = (char)0xA8; } t[402] = 0;
            snprintf(buf, sizeof buf, "%s{\"id\":\"w000001\",\"text\":\"%s\",\"start_us\":0,\"end_us\":1,\"confidence\":null,\"segment_id\":\"s000001\"}]}", H, t);
        } else if (!strcmp(cs[i].name, "invalid UTF-8")) {
            snprintf(buf, sizeof buf, "%s{\"id\":\"w000001\",\"text\":\"a\xC3\x28\",\"start_us\":0,\"end_us\":1,\"confidence\":null,\"segment_id\":\"s000001\"}]}", H);
        } else snprintf(buf, sizeof buf, "%s%s]}", H, cs[i].words);
        memset(&e, 0, sizeof e);
        in = bbsem_input_from_transcript_json(buf, strlen(buf), NULL, NULL, &e);
        if (!in && (e.code == BBSEM_E_SCHEMA || e.code == BBSEM_E_ARG)) refused++;
        else rec("FAIL", "G1", "malformed word '%s' accepted or wrong class (%s)", cs[i].name, bbsem_status_name(e.code));
        bbsem_input_release(in);
    }
    CHK("G1", refused == n, "%d/%d malformed word encodings refused with E_SCHEMA/E_ARG", refused, n);
    {
        const char *docs[] = {"", "{", "[]", "null", "{\"schema\":\"blueberry.transcript.v2\"}", "\xEF\xBB\xBF{}",
                              "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"3F1C2A4E-8B7D-4C1E-9A2B-5D6E7F8A9B0C\",\"language\":\"fa\",\"direction\":\"rtl\",\"content_id\":null,\"source\":{\"asset_id\":\"7a8b9c0d-1e2f-4a7b-8c8d-9e0f1a2b3c4d\",\"asset_sha256\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\",\"audio_stream\":0,\"range_us\":null},\"engine\":{\"id\":\"qa\",\"version\":\"1\",\"package_id\":\"qa\",\"package_version\":\"1\",\"word_timing\":\"native\"},\"low_confidence_threshold\":0.5,\"created_at\":\"2026-12-09T00:00:00Z\",\"segments\":[{\"id\":\"s000001\",\"start_us\":0,\"end_us\":9007199254740991,\"text\":\"\",\"confidence\":null}],\"words\":[]}",
                              "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"00000000-0000-0000-0000-000000000000\",\"language\":\"fa\",\"direction\":\"rtl\",\"content_id\":null,\"source\":{\"asset_id\":\"7a8b9c0d-1e2f-4a7b-8c8d-9e0f1a2b3c4d\",\"asset_sha256\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\",\"audio_stream\":0,\"range_us\":null},\"engine\":{\"id\":\"qa\",\"version\":\"1\",\"package_id\":\"qa\",\"package_version\":\"1\",\"word_timing\":\"native\"},\"low_confidence_threshold\":0.5,\"created_at\":\"2026-12-09T00:00:00Z\",\"segments\":[{\"id\":\"s000001\",\"start_us\":0,\"end_us\":9007199254740991,\"text\":\"\",\"confidence\":null}],\"words\":[]}",
                              "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"3f1c2a4e-8b7d-4c1e-9a2b-5d6e7f8a9b0c\",\"language\":\"FA\",\"direction\":\"rtl\",\"content_id\":null,\"source\":{\"asset_id\":\"7a8b9c0d-1e2f-4a7b-8c8d-9e0f1a2b3c4d\",\"asset_sha256\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\",\"audio_stream\":0,\"range_us\":null},\"engine\":{\"id\":\"qa\",\"version\":\"1\",\"package_id\":\"qa\",\"package_version\":\"1\",\"word_timing\":\"native\"},\"low_confidence_threshold\":0.5,\"created_at\":\"2026-12-09T00:00:00Z\",\"segments\":[{\"id\":\"s000001\",\"start_us\":0,\"end_us\":9007199254740991,\"text\":\"\",\"confidence\":null}],\"words\":[]}",
                              "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"3f1c2a4e-8b7d-4c1e-9a2b-5d6e7f8a9b0c\",\"language\":\"fa\",\"direction\":\"up\",\"words\":[]}",
                              "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"3f1c2a4e-8b7d-4c1e-9a2b-5d6e7f8a9b0c\",\"language\":\"fa\",\"direction\":\"rtl\",\"words\":{}}"};
        int k, nd = (int)(sizeof docs / sizeof docs[0]), okd = 0;
        for (k = 0; k < nd; k++) { memset(&e, 0, sizeof e); in = bbsem_input_from_transcript_json(docs[k], strlen(docs[k]), NULL, NULL, &e); if (!in && e.code) okd++; else rec("FAIL", "G2", "document %d accepted", k); bbsem_input_release(in); }
        CHK("G2", okd == nd, "%d/%d malformed documents (empty, truncated, array, null, wrong schema, BOM, uppercase/nil UUID, language FA, direction, words object) refused", okd, nd);
    }
    { /* deep nesting and a large valid transcript: no crash, bounded */
        size_t big = 3u << 20; char *s = (char *)malloc(big + 64); size_t k, p = 0; int okn;
        for (k = 0; k < 200000; k++) s[p++] = '['; for (k = 0; k < 200000; k++) s[p++] = ']'; s[p] = 0;
        memset(&e, 0, sizeof e); in = bbsem_input_from_transcript_json(s, p, NULL, NULL, &e); okn = !in && e.code; bbsem_input_release(in);
        p = (size_t)snprintf(s, big, "%s", H);
        for (k = 0; k < 20000; k++) p += (size_t)snprintf(s + p, big - p, "%s{\"id\":\"w%06u\",\"text\":\"کلمه\",\"start_us\":%u,\"end_us\":%u,\"confidence\":0.9,\"segment_id\":\"s000001\"}",
                                                         k ? "," : "", (unsigned)(k + 1), (unsigned)(k * 100), (unsigned)(k * 100 + 50));
        p += (size_t)snprintf(s + p, big - p, "]}");
        memset(&e, 0, sizeof e); in = bbsem_input_from_transcript_json(s, p, NULL, NULL, &e);
        CHK("G3", okn && in && bbsem_input_count(in) == 20000, "200000-deep nesting refused without crash; 20000-word transcript (%u KiB) projected", (unsigned)(p / 1024));
        bbsem_input_release(in); free(s);
    }
    {
        bbsem_result *r = NULL; int rc; bbsem_options o; bbsem_input *x = mk(T8, 8, NULL, NULL, &e); bbsem_ctx *c = ctxn(1); int okA = 1;
        rc = bbsem_analyze(NULL, x, NULL, NULL, 0, 1, NULL, &r, &e); okA = okA && rc == BBSEM_E_ARG && !r;
        rc = bbsem_analyze(c, NULL, NULL, NULL, 0, 1, NULL, &r, &e); okA = okA && rc == BBSEM_E_ARG;
        rc = bbsem_analyze(c, x, NULL, NULL, 0, 1, NULL, NULL, &e); okA = okA && rc == BBSEM_E_ARG;
        bbsem_options_default(&o); o.provider = (bbsem_provider_kind)7; rc = bbsem_analyze(c, x, &o, NULL, 0, 1, NULL, &r, &e); okA = okA && rc == BBSEM_E_ARG;
        bbsem_options_default(&o); o.highlight_threshold = 1.2; rc = bbsem_analyze(c, x, &o, NULL, 0, 1, NULL, &r, &e); okA = okA && rc == BBSEM_E_ARG;
        bbsem_options_default(&o); o.uncertain_margin = 0.7; rc = bbsem_analyze(c, x, &o, NULL, 0, 1, NULL, &r, &e); okA = okA && rc == BBSEM_E_ARG;
        okA = okA && bbsem_result_count(NULL) == 0 && bbsem_result_rec(NULL, 0) == NULL && bbsem_result_find(NULL, "w000001") == NULL && bbsem_input_word(x, 8) == NULL && bbsem_input_word(x, -1) == NULL;
        bbsem_result_release(NULL); bbsem_input_release(NULL); bbsem_cancel_request(NULL);
        okA = okA && bbsem_ctx_active(c) == 0;
        CHK("G4", okA, "NULL context/input/out, unknown provider, out-of-range options refused E_ARG; NULL-safe accessors/release; no admission leak");
        { bbsem_wordpiece *wp; char p[1200]; snprintf(p, sizeof p, "%s/qa_badvocab.txt", TMPD); spit(p, "a\nb\n", 4); memset(&e, 0, sizeof e); wp = bbsem_wp_load(p, &e);
          CHK("G5", !wp && e.code == BBSEM_E_CORRUPT, "vocabulary without [UNK]/[CLS]/[SEP] refused %s", bbsem_status_name(e.code)); bbsem_wp_free(wp); }
        bbsem_input_release(x); bbsem_ctx_destroy(c);
    }
}

/* ================================================================== H: no semantic score represented as ASR confidence */
static void suite_asr_conf(void) {
    const char *pre = "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"3f1c2a4e-8b7d-4c1e-9a2b-5d6e7f8a9b0c\",\"language\":\"fa\",\"direction\":\"rtl\",\"content_id\":null,\"source\":{\"asset_id\":\"7a8b9c0d-1e2f-4a7b-8c8d-9e0f1a2b3c4d\",\"asset_sha256\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\",\"audio_stream\":0,\"range_us\":null},\"engine\":{\"id\":\"qa\",\"version\":\"1\",\"package_id\":\"qa\",\"package_version\":\"1\",\"word_timing\":\"native\"},\"low_confidence_threshold\":0.5,\"created_at\":\"2026-12-09T00:00:00Z\",\"segments\":[{\"id\":\"s000001\",\"start_us\":0,\"end_us\":9007199254740991,\"text\":\"\",\"confidence\":null}],\"words\":[";
    char a[4096], b[4096]; size_t pa, pb; int i, rc; bbsem_err e; bbsem_input *ia, *ib; bbsem_ctx *c = ctxn(2); bbsem_result *ra, *rb; char *ja, *jb; char dir[1024];
    pa = (size_t)snprintf(a, sizeof a, "%s", pre); pb = (size_t)snprintf(b, sizeof b, "%s", pre);
    for (i = 0; i < 8; i++) {
        pa += (size_t)snprintf(a + pa, sizeof a - pa, "%s{\"id\":\"w%06d\",\"text\":\"%s\",\"start_us\":%d,\"end_us\":%d,\"confidence\":0.123457,\"segment_id\":\"s000001\"}", i ? "," : "", i + 1, T8[i], i * 300000, i * 300000 + 250000);
        pb += (size_t)snprintf(b + pb, sizeof b - pb, "%s{\"id\":\"w%06d\",\"text\":\"%s\",\"start_us\":%d,\"end_us\":%d,\"confidence\":%s,\"segment_id\":\"s000001\"}", i ? "," : "", i + 1, T8[i], i * 300000, i * 300000 + 250000, i % 2 ? "null" : "0.987654");
    }
    snprintf(a + pa, sizeof a - pa, "]}"); snprintf(b + pb, sizeof b - pb, "]}");
    ia = bbsem_input_from_transcript_json(a, strlen(a), NULL, NULL, &e); ib = bbsem_input_from_transcript_json(b, strlen(b), NULL, NULL, &e);
    model_copy("m_conf", dir, sizeof dir); load(c, dir, PLUG, &e);
    for (i = 0; i < 2; i++) {
        bbsem_provider_kind pk = i ? BBSEM_PROVIDER_MODEL : BBSEM_PROVIDER_RULES;
        ra = an(c, ia, pk, NULL, 0, 1, NULL, &rc, &e); rb = an(c, ib, pk, NULL, 0, 1, NULL, &rc, &e); ja = rjson(ra); jb = rjson(rb);
        CHK(i ? "H2" : "H1", ja && jb && !strcmp(ja, jb) && !strstr(ja, "0.123457") && !strstr(jb, "0.987654") && strstr(ja, "\"semantic_scores_are_not_asr_confidence\":true") &&
            !strcmp(bbsem_input_projection_sha256(ia), bbsem_input_projection_sha256(ib)),
            "%s: results identical for ASR confidence 0.123457 vs 0.987654/null; no ASR value echoed; projection excludes ASR confidence; flag present",
            i ? "MODEL (fake)" : "RULES");
        free(ja); free(jb); bbsem_result_release(ra); bbsem_result_release(rb);
    }
    bbsem_input_release(ia); bbsem_input_release(ib); bbsem_ctx_unload_if_idle(c); bbsem_ctx_destroy(c);
}

/* ================================================================== L: lifecycle (fake provider; real model via bbsem.exe) */
typedef struct { bbsem_ctx *c; bbsem_input *in; bbsem_cancel *cx; int rc; bbsem_result *r; double t_end; bbsem_provider_kind pk; } ljob;
static void ljob_main(void *p) { ljob *j = (ljob *)p; bbsem_err e; j->r = an(j->c, j->in, j->pk, NULL, 0, 1, j->cx, &j->rc, &e); j->t_end = bbsem_now(); }
typedef struct { bbsem_ctx *c; volatile int stop; int max_active; } mon;
static void mon_main(void *p) { mon *m = (mon *)p; while (!m->stop) { int a = bbsem_ctx_active(m->c); if (a > m->max_active) m->max_active = a; bbsem_sleep_ms(1); } }
static int uifn(void *u) { (void)u; return 1; }

static void suite_lifecycle(void) {
    bbsem_err e; char dir[1024]; int rc, i, ok; bbsem_ctx *c = ctxn(3); const char *t[400]; bbsem_input *in;
    for (i = 0; i < 400; i++) t[i] = TMIX[i % 10];
    in = mk(t, 400, NULL, NULL, &e);
    model_copy("m_life", dir, sizeof dir); rc = load(c, dir, PLUG, &e);
    /* L1 cancel after admission at several points of a multi-window analysis */
    {
        int delays[4] = {5, 40, 120, 400}, k, okc = 1; double worst = 0;
        qsetenv("BBSS_FAKE_DELAY_MS", "60");
        for (k = 0; k < 4; k++) {
            ljob j; bbsem_thread *th; int w; double tc, lat;
            memset(&j, 0, sizeof j); j.c = c; j.in = in; j.cx = bbsem_cancel_new(); j.pk = BBSEM_PROVIDER_MODEL;
            th = bbsem_thread_start(ljob_main, &j);
            for (w = 0; w < 5000 && bbsem_ctx_active(c) < 1; w++) bbsem_sleep_ms(1);
            bbsem_sleep_ms(delays[k]); tc = bbsem_now(); bbsem_cancel_request(j.cx); bbsem_thread_join(th);
            lat = (j.t_end - tc) * 1000; if (lat > worst) worst = lat;
            okc = okc && j.rc == BBSEM_E_CANCELLED && !j.r && lat < 250 && bbsem_ctx_active(c) == 0 && bbsem_ctx_model_leases(c) == 0;
            bbsem_cancel_free(j.cx);
        }
        CHK("L1", okc, "cancel 5/40/120/400 ms after admission of a 400-word model analysis: E_CANCELLED, no partial result, worst latency %.1f ms, no active work or lease left", worst);
        qsetenv("BBSS_FAKE_DELAY_MS", NULL);
    }
    /* L2 concurrency bound under 10 simultaneous requests (limit 3), measured by an independent monitor */
    {
        ljob j[10]; bbsem_thread *th[10], *mt; mon m; int okn = 0, busy = 0;
        qsetenv("BBSS_FAKE_DELAY_MS", "30");
        memset(&m, 0, sizeof m); m.c = c; mt = bbsem_thread_start(mon_main, &m);
        for (i = 0; i < 10; i++) { memset(&j[i], 0, sizeof j[i]); j[i].c = c; j[i].in = in; j[i].pk = BBSEM_PROVIDER_MODEL; th[i] = bbsem_thread_start(ljob_main, &j[i]); }
        for (i = 0; i < 10; i++) { bbsem_thread_join(th[i]); if (j[i].rc == 0) okn++; else if (j[i].rc == BBSEM_E_BUSY) busy++; }
        m.stop = 1; bbsem_thread_join(mt);
        CHK("L2", m.max_active <= 3 && okn >= 3 && okn + busy == 10 && bbsem_ctx_model_leases(c) == okn, "10 simultaneous requests, limit 3: admitted %d, E_BUSY %d, max observed active %d, leases %d",
            okn, busy, m.max_active, bbsem_ctx_model_leases(c));
        /* L3 result ownership: unload refused while any model result is owned, allowed after the last release */
        ok = bbsem_ctx_unload_check(c) == BBSEM_E_BUSY && bbsem_ctx_unload_if_idle(c) == BBSEM_E_BUSY && bbsem_ctx_destroy(c) == BBSEM_E_BUSY && bbsem_ctx_model_loaded(c);
        for (i = 0; i < 10; i++) { if (j[i].r && i < 9) bbsem_result_release(j[i].r); }
        ok = ok && (j[9].r ? bbsem_ctx_unload_if_idle(c) == BBSEM_E_BUSY : 1);
        bbsem_result_release(j[9].r);
        ok = ok && bbsem_ctx_model_leases(c) == 0 && bbsem_ctx_unload_check(c) == BBSEM_OK;
        CHK("L3", ok, "unload_check/unload_if_idle/destroy refused while model results are owned; OK only after the last release");
        qsetenv("BBSS_FAKE_DELAY_MS", NULL);
    }
    /* L4 a result owned by a latest-wins slot keeps the lease; replacing it with a Rules result frees the lease */
    {
        bbsem_slot *s = bbsem_slot_new(); uint64_t g = bbsem_slot_begin(s); bbsem_result *r = an(c, in, BBSEM_PROVIDER_MODEL, NULL, 0, g, NULL, &rc, &e), *r2;
        int a1 = bbsem_slot_accept(s, r, NULL), l1 = bbsem_ctx_model_leases(c), u1 = bbsem_ctx_unload_check(c);
        g = bbsem_slot_begin(s); r2 = an(c, in, BBSEM_PROVIDER_RULES, NULL, 0, g, NULL, &rc, &e);
        bbsem_slot_accept(s, r2, NULL);
        CHK("L4", a1 == 0 && l1 == 1 && u1 == BBSEM_E_BUSY && bbsem_ctx_model_leases(c) == 0 && bbsem_ctx_unload_check(c) == BBSEM_OK,
            "slot-owned model result holds the lease (unload BUSY); replacing it with a newer Rules result releases the lease");
        bbsem_slot_free(s);
    }
    /* L5 cancel_and_unload: active work cancelled and model unloaded within the timeout; an owned result -> E_TIMEOUT, stays loaded */
    {
        ljob j; bbsem_thread *th; int w, r1, r2; double t0; bbsem_result *own;
        qsetenv("BBSS_FAKE_DELAY_MS", "80");
        memset(&j, 0, sizeof j); j.c = c; j.in = in; j.cx = bbsem_cancel_new(); j.pk = BBSEM_PROVIDER_MODEL;
        th = bbsem_thread_start(ljob_main, &j);
        for (w = 0; w < 5000 && bbsem_ctx_active(c) < 1; w++) bbsem_sleep_ms(1);
        bbsem_sleep_ms(20); t0 = bbsem_now(); r1 = bbsem_ctx_cancel_and_unload(c, 2000); bbsem_thread_join(th);
        CHK("L5", r1 == BBSEM_OK && j.rc == BBSEM_E_CANCELLED && !bbsem_ctx_model_loaded(c), "cancel_and_unload during analysis: %s in %.1f ms, job %s, model unloaded",
            bbsem_status_name(r1), (bbsem_now() - t0) * 1000, bbsem_status_name(j.rc));
        bbsem_cancel_free(j.cx); qsetenv("BBSS_FAKE_DELAY_MS", NULL);
        rc = load(c, dir, PLUG, &e); own = an(c, in, BBSEM_PROVIDER_MODEL, NULL, 0, 1, NULL, &rc, &e);
        t0 = bbsem_now(); r2 = bbsem_ctx_cancel_and_unload(c, 150);
        CHK("L6", r2 == BBSEM_E_TIMEOUT && bbsem_ctx_model_loaded(c) && own && bbsem_result_rec(own, 0)->importance >= 0 && (bbsem_now() - t0) * 1000 < 1000,
            "cancel_and_unload with an owned result: %s after %.0f ms, model stays loaded, result still readable", bbsem_status_name(r2), (bbsem_now() - t0) * 1000);
        bbsem_result_release(own);
        CHK("L7", bbsem_ctx_cancel_and_unload(c, 150) == BBSEM_OK && !bbsem_ctx_model_loaded(c), "after release cancel_and_unload succeeds");
    }
    /* L8 load while loaded refused; UI-thread predicate refuses blocking model work, Rules allowed */
    {
        bbsem_ctx_config cfg; bbsem_ctx *u; bbsem_result *r; int a, b2, d;
        rc = load(c, dir, PLUG, &e); a = load(c, dir, PLUG, &e);
        memset(&cfg, 0, sizeof cfg); cfg.is_ui_thread = uifn; u = bbsem_ctx_create(&cfg);
        b2 = load(u, dir, PLUG, &e);
        r = an(u, in, BBSEM_PROVIDER_RULES, NULL, 0, 1, NULL, &d, &e); bbsem_result_release(r);
        r = an(u, in, BBSEM_PROVIDER_AUTO, NULL, 0, 1, NULL, &rc, &e); bbsem_result_release(r);
        CHK("L8", a == BBSEM_E_BUSY && b2 == BBSEM_E_THREAD && d == 0 && rc == BBSEM_E_THREAD, "second load %s; UI thread: load %s, rules %s, auto %s",
            bbsem_status_name(a), bbsem_status_name(b2), bbsem_status_name(d), bbsem_status_name(rc));
        bbsem_ctx_destroy(u);
    }
    /* L9 stress: 300 analyses with cancellation at pseudo-random points across 4 threads; counters return to zero */
    {
        int k, cancelled = 0, done = 0, busy = 0; qsetenv("BBSS_FAKE_DELAY_MS", "3");
        for (k = 0; k < 75; k++) {
            ljob j[4]; bbsem_thread *th[4];
            for (i = 0; i < 4; i++) { memset(&j[i], 0, sizeof j[i]); j[i].c = c; j[i].in = in; j[i].cx = bbsem_cancel_new(); j[i].pk = BBSEM_PROVIDER_MODEL; th[i] = bbsem_thread_start(ljob_main, &j[i]); }
            bbsem_sleep_ms((k * 37) % 23);
            for (i = 0; i < 4; i += 2) bbsem_cancel_request(j[i].cx);
            for (i = 0; i < 4; i++) { bbsem_thread_join(th[i]); if (j[i].rc == BBSEM_E_CANCELLED) cancelled++; else if (j[i].rc == 0) done++; else if (j[i].rc == BBSEM_E_BUSY) busy++;
                bbsem_result_release(j[i].r); bbsem_cancel_free(j[i].cx); }
        }
        qsetenv("BBSS_FAKE_DELAY_MS", NULL);
        CHK("L9", cancelled + done + busy == 300 && bbsem_ctx_active(c) == 0 && bbsem_ctx_model_leases(c) == 0 && bbsem_ctx_unload_if_idle(c) == BBSEM_OK,
            "300 analyses (4 threads, half cancelled at varying points): completed %d, cancelled %d, busy %d; active 0, leases 0, unload OK", done, cancelled, busy);
    }
    bbsem_input_release(in);
    CHK("L10", bbsem_ctx_destroy(c) == BBSEM_OK, "context destroyed cleanly after the lifecycle suite");
}

static int cmd_suite(int argc, char **argv) {
    FILE *f; char *s; cJSON *root;
    if (argc < 6) return 2;
    FIXDIR = argv[2]; PLUG = argv[3]; TMPD = argv[4]; qmkdir(TMPD);
    g_out = cJSON_CreateArray();
    suite_projection(); suite_binding(); suite_slot(); suite_rules(); suite_providers(); suite_overrides(); suite_malformed(); suite_asr_conf(); suite_lifecycle();
    root = cJSON_CreateObject(); cJSON_AddStringToObject(root, "suite", "qa_sem_host suite (fake provider, test pins)");
    cJSON_AddNumberToObject(root, "pass", g_pass); cJSON_AddNumberToObject(root, "fail", g_fail); cJSON_AddNumberToObject(root, "info", g_info);
    cJSON_AddItemToObject(root, "checks", g_out); s = cJSON_Print(root);
    f = bbsem_fopen(argv[5], "wb"); if (f) { fputs(s, f); fclose(f); }
    printf("qa_sem_host suite: %d PASS, %d FAIL, %d INFO\n", g_pass, g_fail, g_info);
    free(s); cJSON_Delete(root);
    return g_fail ? 1 : 0;
}

/* ================================================================== decide: decision-level outputs for parity / timing */
static const char *optv(int argc, char **argv, const char *k, const char *d) { int i; for (i = 2; i + 1 < argc; i++) if (!strcmp(argv[i], k)) return argv[i + 1]; return d; }
static int cmd_decide(int argc, char **argv) {
    bbsem_ctx *c = ctxn(1); bbsem_model_spec sp; bbsem_err e; bbsem_options o; size_t len; char *s, *line, *nx; FILE *out; int n = 0; double t0;
    const char *pv = optv(argc, argv, "--provider", "model");
    memset(&e, 0, sizeof e);
    sp.model_dir = optv(argc, argv, "--model", NULL); sp.plugin_path = optv(argc, argv, "--plugin", NULL); sp.threads = atoi(optv(argc, argv, "--threads", "2"));
    bbsem_options_default(&o); o.provider = !strcmp(pv, "rules") ? BBSEM_PROVIDER_RULES : !strcmp(pv, "auto") ? BBSEM_PROVIDER_AUTO : BBSEM_PROVIDER_MODEL;
    if (sp.model_dir) { t0 = bbsem_now(); if (bbsem_ctx_load_model(c, &sp, NULL, &e)) { fprintf(stderr, "qa decide: load %s: %s\n", bbsem_status_name(e.code), e.msg); return 10 + e.code; }
        fprintf(stderr, "qa decide: model loaded in %.0f ms\n", (bbsem_now() - t0) * 1000); }
    if (!(s = slurp(argv[argc - 2], &len))) return 3;
    out = bbsem_fopen(argv[argc - 1], "wb");
    for (line = s; line && *line; line = nx) {
        cJSON *j, *r, *a; const char *w[4096]; int nw = 0, i, rc; char *buf, *p, *js; bbsem_input *in; bbsem_result *res = NULL; double t;
        nx = strchr(line, '\n'); if (nx) *nx++ = 0;
        if (!(j = cJSON_Parse(line))) continue;
        buf = bbsem_strdup(cJSON_GetObjectItem(j, "text")->valuestring);
        for (p = buf; *p && nw < 4096;) { while (*p == ' ') *p++ = 0; if (!*p) break; w[nw++] = p; while (*p && *p != ' ') p++; }
        in = mk(w, nw, NULL, NULL, &e);
        r = cJSON_CreateObject(); cJSON_AddStringToObject(r, "id", cJSON_GetObjectItem(j, "id")->valuestring);
        if (!in) { cJSON_AddStringToObject(r, "error", e.msg); }
        else {
            t = bbsem_now(); rc = bbsem_analyze(c, in, &o, NULL, 0, 1, NULL, &res, &e); t = (bbsem_now() - t) * 1000;
            if (rc) cJSON_AddStringToObject(r, "error", e.msg);
            else {
                const bbsem_provenance *pr = bbsem_result_provenance(res);
                cJSON_AddStringToObject(r, "provider", pr->provider_id); cJSON_AddStringToObject(r, "runtime", pr->runtime);
                cJSON_AddNumberToObject(r, "ms", t); cJSON_AddNumberToObject(r, "words", nw);
                a = cJSON_AddArrayToObject(r, "importance");
                for (i = 0; i < nw; i++) { double v = bbsem_result_rec(res, i)->importance; cJSON_AddItemToArray(a, v < 0 ? cJSON_CreateNull() : cJSON_CreateNumber(v)); }
                a = cJSON_AddArrayToObject(r, "emphasis");
                for (i = 0; i < nw; i++) { double v = bbsem_result_rec(res, i)->emphasis; cJSON_AddItemToArray(a, v < 0 ? cJSON_CreateNull() : cJSON_CreateNumber(v)); }
                a = cJSON_AddArrayToObject(r, "highlight");
                for (i = 0; i < nw; i++) cJSON_AddItemToArray(a, cJSON_CreateNumber(bbsem_result_rec(res, i)->highlight));
                a = cJSON_AddArrayToObject(r, "uncertain");
                for (i = 0; i < nw; i++) cJSON_AddItemToArray(a, cJSON_CreateNumber(bbsem_result_rec(res, i)->uncertain));
                a = cJSON_AddArrayToObject(r, "flags");
                for (i = 0; i < nw; i++) cJSON_AddItemToArray(a, cJSON_CreateNumber((double)bbsem_result_rec(res, i)->flags));
                a = cJSON_AddArrayToObject(r, "break");
                for (i = 0; i < nw; i++) cJSON_AddItemToArray(a, cJSON_CreateNumber(bbsem_result_rec(res, i)->break_after));
                { char h[65]; bbsem_result_digest(res, 6, h); cJSON_AddStringToObject(r, "digest6", h); }
            }
            bbsem_result_release(res); bbsem_input_release(in);
        }
        js = cJSON_PrintUnformatted(r); fprintf(out, "%s\n", js); free(js); cJSON_Delete(r); cJSON_Delete(j); free(buf); n++;
    }
    fclose(out); free(s);
    fprintf(stderr, "qa decide: %d cases\n", n);
    bbsem_ctx_cancel_and_unload(c, 10000); bbsem_ctx_destroy(c);
    return 0;
}

static int cmd_prodpin(int argc, char **argv) {
    bbsem_ctx *c = ctxn(1); bbsem_err e; int rc;
    if (argc < 4) return 2;
    rc = load(c, argv[2], argv[3], &e);
    CHK("PP1", rc == BBSEM_E_INCOMPATIBLE, "production-pin QA build refuses the fixture model: %s (%s)", bbsem_status_name(rc), e.msg);
    bbsem_ctx_destroy(c);
    return g_fail ? 1 : 0;
}

int main(int argc, char **argv) {
    const char *c = argc > 1 ? argv[1] : "";
    if (!strcmp(c, "suite")) return cmd_suite(argc, argv);
    if (!strcmp(c, "decide")) return cmd_decide(argc, argv);
    if (!strcmp(c, "prodpin")) return cmd_prodpin(argc, argv);
    fprintf(stderr, "usage: qa_sem_host suite FIXDIR FAKE_PLUGIN TMP OUT.json | decide --model D --plugin P [--threads N] CASES OUT | prodpin FIXDIR FAKE_PLUGIN\n");
    return 2;
}
