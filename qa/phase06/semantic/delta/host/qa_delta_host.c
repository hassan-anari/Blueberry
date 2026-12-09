/* PH06-J-QA02 (QA-owned) — targeted delta host for PH06-J02 (engines/semantic @ 48c124848abd, tested executable source).
 * Written by QA from include/bbsem.h and the J02 documents for the delta review; built with MSVC (second compiler) over
 * the exact component source of the tested revision. It does not modify the component.
 *
 *   qa_delta_host suite FIXDIR FAKE_PLUGIN CASES.jsonl OUT.json      build: BBSEM_TEST_PINS + BBSEM_ENGINEERING_RUNTIME
 *       F5 segments, F6 U+0000, F7 original collision, F8 provenance invariants (Rules/MODEL fake/AUTO, overrides),
 *       Q3 Rules-only identity/override/determinism checks.
 *   qa_delta_host digest IN.jsonl OUT.jsonl                          any build
 *       per line {"id","tid","lang","dir","words":[[id,start,end,seg,text],...],"json":TRANSCRIPT}: projection digest
 *       through bbsem_input_from_words AND bbsem_input_from_transcript_json (F7 cross-check against QA's own encoder).
 *   qa_delta_host prodgate MODEL_DIR MARKER OUT.json PLUGIN [PLUGIN...]   build: PRODUCT (no ENGINEERING_RUNTIME)
 *       Q5: the product library must refuse every runtime plugin with E_UNAVAILABLE, never load it (module absent,
 *       marker absent), MODEL fails truthfully and AUTO falls back to Rules.
 * Exit 0 when every check is PASS. Prints "PASS|FAIL|INFO id — detail". */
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
static void qsetenv(const char *k, const char *v) { SetEnvironmentVariableA(k, v && *v ? v : NULL); }
static int module_loaded(const char *base) { return GetModuleHandleA(base) != NULL; }
#else
static void qsetenv(const char *k, const char *v) { if (v && *v) setenv(k, v, 1); else unsetenv(k); }
static int module_loaded(const char *base) { (void)base; return 0; }
#endif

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
static const char *TID = "3f1c2a4e-8b7d-4c1e-9a2b-5d6e7f8a9b0c";

/* a schema-complete transcript header (frozen Transcript schema required members); segments and words are supplied */
static const char *HDR = "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"3f1c2a4e-8b7d-4c1e-9a2b-5d6e7f8a9b0c\",\"content_id\":null,"
    "\"source\":{\"asset_id\":\"7a8b9c0d-1e2f-4a7b-8c8d-9e0f1a2b3c4d\",\"asset_sha256\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\",\"audio_stream\":0,\"range_us\":null},"
    "\"language\":\"fa\",\"direction\":\"rtl\",\"engine\":{\"id\":\"qa\",\"version\":\"1\",\"package_id\":\"qa\",\"package_version\":\"1\",\"word_timing\":\"native\"},"
    "\"low_confidence_threshold\":0.5,\"created_at\":\"2026-12-10T00:00:00Z\"";
static const char *SEG1 = "\"segments\":[{\"id\":\"s000001\",\"start_us\":0,\"end_us\":5000000,\"text\":\"t\",\"confidence\":null}]";
static char *doc(const char *extra_members, const char *segments, const char *words) {
    size_t n = strlen(HDR) + strlen(extra_members) + (segments ? strlen(segments) : 0) + strlen(words) + 64; char *s = (char *)malloc(n);
    snprintf(s, n, "%s%s%s%s,\"words\":[%s]}", HDR, extra_members, segments ? "," : "", segments ? segments : "", words);
    return s;
}
static bbsem_input *parse(const char *js, bbsem_err *e) { memset(e, 0, sizeof *e); return bbsem_input_from_transcript_json(js, strlen(js), NULL, NULL, e); }
static bbsem_input *parse_n(const char *js, size_t n, bbsem_err *e) { memset(e, 0, sizeof *e); return bbsem_input_from_transcript_json(js, n, NULL, NULL, e); }
static bbsem_ctx *ctxn(int n) { bbsem_ctx_config c; memset(&c, 0, sizeof c); c.max_concurrent = n; return bbsem_ctx_create(&c); }
static bbsem_result *an(bbsem_ctx *c, bbsem_input *in, bbsem_provider_kind p, const bbsem_override *ov, int nov, uint64_t g, int *rc, bbsem_err *e) {
    bbsem_options o; bbsem_result *r = NULL; bbsem_options_default(&o); o.provider = p; memset(e, 0, sizeof *e);
    *rc = bbsem_analyze(c, in, &o, ov, nov, g, NULL, &r, e); return r;
}
static bbsem_input *mkw(const char *const *t, int n, bbsem_err *e) {
    bbsem_word w[256]; char ids[256][16]; int i;
    for (i = 0; i < n && i < 256; i++) { snprintf(ids[i], 16, "w%06d", i + 1); w[i].id = ids[i]; w[i].text = t[i]; w[i].start_us = (int64_t)i * 300000; w[i].end_us = w[i].start_us + 250000; w[i].segment_id = "s000001"; }
    memset(e, 0, sizeof *e);
    return bbsem_input_from_words(TID, "fa", "rtl", w, n, NULL, NULL, e);
}

/* ================================================================== F5 */
static void f5(void) {
    bbsem_err e; bbsem_input *in; char *d; int i, okk;
    const char *W1 = "{\"id\":\"w000001\",\"text\":\"a\",\"start_us\":0,\"end_us\":10,\"confidence\":null,\"segment_id\":\"s000001\"}";
    d = doc("", SEG1, "{\"id\":\"w000001\",\"text\":\"a\",\"start_us\":0,\"end_us\":10,\"confidence\":null,\"segment_id\":\"s000002\"}");
    in = parse(d, &e); CHK("DF5-1", !in && e.code == BBSEM_E_SCHEMA, "word naming an unknown segment refused: %s (%s)", bbsem_status_name(e.code), e.msg); bbsem_input_release(in); free(d);
    d = doc("", NULL, W1); in = parse(d, &e); CHK("DF5-2", !in && e.code == BBSEM_E_SCHEMA, "segments member missing refused: %s", e.msg); bbsem_input_release(in); free(d);
    d = doc("", "\"segments\":[{\"id\":\"s000001\",\"start_us\":0,\"end_us\":9,\"text\":\"\",\"confidence\":null},{\"id\":\"s000001\",\"start_us\":9,\"end_us\":20,\"text\":\"\",\"confidence\":null}]", W1);
    in = parse(d, &e); CHK("DF5-3", !in && e.code == BBSEM_E_SCHEMA, "duplicate segment id refused: %s", e.msg); bbsem_input_release(in); free(d);
    d = doc("", "\"segments\":[{\"id\":\"seg1\",\"start_us\":0,\"end_us\":9,\"text\":\"\",\"confidence\":null}]", W1);
    in = parse(d, &e); CHK("DF5-4", !in && e.code == BBSEM_E_SCHEMA, "segment id outside the s###### pattern refused: %s", e.msg); bbsem_input_release(in); free(d);
    d = doc("", "\"segments\":{}", W1); in = parse(d, &e); CHK("DF5-5", !in && e.code == BBSEM_E_SCHEMA, "segments as object refused: %s", e.msg); bbsem_input_release(in); free(d);
    d = doc("", "\"segments\":[{\"id\":\"s000001\",\"start_us\":0,\"end_us\":9,\"text\":\"\",\"confidence\":2}]", W1);
    in = parse(d, &e); CHK("DF5-6", !in && e.code == BBSEM_E_SCHEMA, "segment confidence outside 0..1 refused: %s", e.msg); bbsem_input_release(in); free(d);
    d = doc("", "\"segments\":[{\"id\":\"s000001\",\"start_us\":0,\"end_us\":299999,\"text\":\"x\",\"confidence\":0.5},{\"id\":\"s000002\",\"start_us\":300000,\"end_us\":600000,\"text\":\"y\",\"confidence\":null}]",
            "{\"id\":\"w000001\",\"text\":\"a\",\"start_us\":0,\"end_us\":10,\"confidence\":null,\"segment_id\":\"s000001\"},{\"id\":\"w000002\",\"text\":\"b\",\"start_us\":300000,\"end_us\":300010,\"confidence\":0.9,\"segment_id\":\"s000002\"}");
    in = parse(d, &e);
    CHK("DF5-7", in && bbsem_input_count(in) == 2 && !strcmp(bbsem_input_word(in, 0)->segment_id, "s000001") && !strcmp(bbsem_input_word(in, 1)->segment_id, "s000002")
        && !strcmp(bbsem_input_word(in, 1)->id, "w000002") && bbsem_input_word(in, 1)->start_us == 300000,
        "valid two-segment transcript accepted; ids, segment ids and timing preserved (%s)", in ? "accepted" : e.msg);
    bbsem_input_release(in); free(d);
    {   /* each required member removed -> refused (header rebuilt without it) */
        static const char *M[] = {"\"schema\":\"blueberry.transcript.v1\"", "\"transcript_id\":\"3f1c2a4e-8b7d-4c1e-9a2b-5d6e7f8a9b0c\"", "\"content_id\":null",
            "\"source\":{\"asset_id\":\"7a8b9c0d-1e2f-4a7b-8c8d-9e0f1a2b3c4d\",\"asset_sha256\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\",\"audio_stream\":0,\"range_us\":null}",
            "\"language\":\"fa\"", "\"direction\":\"rtl\"", "\"engine\":{\"id\":\"qa\",\"version\":\"1\",\"package_id\":\"qa\",\"package_version\":\"1\",\"word_timing\":\"native\"}",
            "\"low_confidence_threshold\":0.5", "\"created_at\":\"2026-12-10T00:00:00Z\"", NULL};
        int k, refused = 0, total = 0;
        for (k = 0; M[k]; k++) {
            char s[4096]; size_t used; int m;
            used = (size_t)snprintf(s, sizeof s, "{");
            for (m = 0; M[m]; m++) if (m != k) used += (size_t)snprintf(s + used, sizeof s - used, "%s,", M[m]);
            snprintf(s + used, sizeof s - used, "%s,\"words\":[%s]}", SEG1, W1);
            in = parse(s, &e); total++; if (!in && (e.code == BBSEM_E_SCHEMA)) refused++; bbsem_input_release(in);
        }
        okk = refused == total;
        { char s[4096]; size_t used = (size_t)snprintf(s, sizeof s, "{"); int m;
          for (m = 0; M[m]; m++) used += (size_t)snprintf(s + used, sizeof s - used, "%s,", M[m]);
          snprintf(s + used, sizeof s - used, "%s,\"words\":[%s]}", SEG1, W1); in = parse(s, &e); okk = okk && in != NULL; bbsem_input_release(in); }
        CHK("DF5-8", okk, "each of the 9 required header members removed -> refused E_SCHEMA (%d/%d); complete header accepted", refused, total);
    }
}

/* ================================================================== F6 */
static void f6(void) {
    bbsem_err e; bbsem_input *in; char *d; int i, okk = 1;
    const char *pos[] = {"\\u0000ab", "a\\u0000b", "ab\\u0000"};
    char w[512];
    for (i = 0; i < 3; i++) {
        snprintf(w, sizeof w, "{\"id\":\"w000001\",\"text\":\"%s\",\"start_us\":0,\"end_us\":10,\"confidence\":null,\"segment_id\":\"s000001\"}", pos[i]);
        d = doc("", SEG1, w); in = parse(d, &e);
        if (in || e.code != BBSEM_E_SCHEMA || !strstr(e.msg, "U+0000")) okk = 0; bbsem_input_release(in); free(d);
    }
    CHK("DF6-1", okk, "\\u0000 at word start/middle/end refused E_SCHEMA with an explicit U+0000 message (never truncated)");
    d = doc("", "\"segments\":[{\"id\":\"s000001\",\"start_us\":0,\"end_us\":9,\"text\":\"x\\u0000y\",\"confidence\":null}]",
            "{\"id\":\"w000001\",\"text\":\"a\",\"start_us\":0,\"end_us\":10,\"confidence\":null,\"segment_id\":\"s000001\"}");
    in = parse(d, &e); CHK("DF6-2", !in && e.code == BBSEM_E_SCHEMA, "\\u0000 in segment text refused: %s", e.msg); bbsem_input_release(in); free(d);
    d = doc(",\"x_unknown\":\"p\\u0000q\"", SEG1, "{\"id\":\"w000001\",\"text\":\"a\",\"start_us\":0,\"end_us\":10,\"confidence\":null,\"segment_id\":\"s000001\"}");
    in = parse(d, &e); rec("INFO", "DF6-3", "\\u0000 inside an unknown (ignored) member: %s", in ? "accepted" : e.msg); bbsem_input_release(in); free(d);
    /* escaped backslash followed by the literal text u0000: legal, must be preserved exactly (6 bytes \u0000) */
    d = doc("", SEG1, "{\"id\":\"w000001\",\"text\":\"\\\\u0000\",\"start_us\":0,\"end_us\":10,\"confidence\":null,\"segment_id\":\"s000001\"}");
    in = parse(d, &e);
    CHK("DF6-4", in && !strcmp(bbsem_input_word(in, 0)->text, "\\u0000"), "escaped backslash + literal 'u0000' accepted and preserved byte-exact (%s)", in ? bbsem_input_word(in, 0)->text : e.msg);
    bbsem_input_release(in); free(d);
    /* escaped backslash immediately followed by a real \u0000 escape: must be refused */
    d = doc("", SEG1, "{\"id\":\"w000001\",\"text\":\"a\\\\\\u0000b\",\"start_us\":0,\"end_us\":10,\"confidence\":null,\"segment_id\":\"s000001\"}");
    in = parse(d, &e); CHK("DF6-5", !in && e.code == BBSEM_E_SCHEMA, "escaped backslash followed by a real \\u0000 refused: %s", in ? "ACCEPTED" : e.msg); bbsem_input_release(in); free(d);
    /* raw NUL byte inside the buffer (length covers it) */
    {
        char *s = doc("", SEG1, "{\"id\":\"w000001\",\"text\":\"aZb\",\"start_us\":0,\"end_us\":10,\"confidence\":null,\"segment_id\":\"s000001\"}");
        size_t n = strlen(s); char *z = strstr(s, "aZb"); z[1] = 0;
        in = parse_n(s, n, &e); CHK("DF6-6", !in && (e.code == BBSEM_E_SCHEMA || e.code == BBSEM_E_ARG), "raw NUL byte inside the JSON buffer refused: %s", in ? "ACCEPTED" : e.msg);
        bbsem_input_release(in); free(s);
    }
    /* U+0001 (other C0 control, schema-valid string): accepted only if preserved byte-exact */
    d = doc("", SEG1, "{\"id\":\"w000001\",\"text\":\"a\\u0001b\",\"start_us\":0,\"end_us\":10,\"confidence\":null,\"segment_id\":\"s000001\"}");
    in = parse(d, &e);
    CHK("DF6-7", !in || (strlen(bbsem_input_word(in, 0)->text) == 3 && bbsem_input_word(in, 0)->text[1] == 1), "\\u0001 %s", in ? "accepted and preserved byte-exact (3 bytes)" : e.msg);
    bbsem_input_release(in); free(d);
}

/* ================================================================== F7 (original A5 pair; the full cross-check is the digest command) */
static void f7(void) {
    bbsem_word w1[2], w2[1]; bbsem_input *p, *q; bbsem_err e;
    w1[0].id = "w000001"; w1[0].text = "a"; w1[0].segment_id = "s000001"; w1[0].start_us = 0; w1[0].end_us = 250000;
    w1[1].id = "w000002"; w1[1].text = "b"; w1[1].segment_id = "s000001"; w1[1].start_us = 300000; w1[1].end_us = 550000;
    w2[0].id = "w000001"; w2[0].text = "a\nw000002\t300000\t550000\ts000001\tb"; w2[0].segment_id = "s000001"; w2[0].start_us = 0; w2[0].end_us = 250000;
    memset(&e, 0, sizeof e); p = bbsem_input_from_words(TID, "fa", "rtl", w1, 2, NULL, NULL, &e);
    memset(&e, 0, sizeof e); q = bbsem_input_from_words(TID, "fa", "rtl", w2, 1, NULL, NULL, &e);
    CHK("DF7-1", p && q && strcmp(bbsem_input_projection_sha256(p), bbsem_input_projection_sha256(q)), "original QA01 A5 collision pair now distinct: %s / %s",
        p ? bbsem_input_projection_sha256(p) : "-", q ? bbsem_input_projection_sha256(q) : e.msg);
    {   /* length-prefix adversarial: text "1:a" vs text "1" + following field shift */
        bbsem_word a[1], b[1]; bbsem_input *x, *y;
        a[0] = w1[0]; a[0].text = "7:s0000011:a"; b[0] = w1[0]; b[0].segment_id = "s000001"; b[0].text = "a";
        x = bbsem_input_from_words(TID, "fa", "rtl", a, 1, NULL, NULL, &e); y = bbsem_input_from_words(TID, "fa", "rtl", b, 1, NULL, NULL, &e);
        CHK("DF7-2", x && y && strcmp(bbsem_input_projection_sha256(x), bbsem_input_projection_sha256(y)), "text carrying a forged length prefix does not collide");
        bbsem_input_release(x); bbsem_input_release(y);
    }
    bbsem_input_release(p); bbsem_input_release(q);
}

/* ================================================================== F8 + Q3 */
static int inv_check(const bbsem_result *r, const unsigned char *hl_ov, int *viol, char *why, size_t wn) {
    int i, n = bbsem_result_count(r), v = 0;
    for (i = 0; i < n; i++) {
        const bbsem_rec *x = bbsem_result_rec(r, i);
        int a = (x->importance < 0) == (x->score_source == BBSEM_SRC_UNAVAILABLE);
        int b = (x->emphasis < 0) == (x->emphasis_source == BBSEM_SRC_UNAVAILABLE);
        int c = (x->highlight < 0) == (x->highlight_source == BBSEM_SRC_UNAVAILABLE);
        int d = hl_ov && hl_ov[i] ? x->highlight_source == BBSEM_SRC_OVERRIDE : x->highlight_source == x->emphasis_source;
        int f = hl_ov && hl_ov[i] ? 1 : ((x->emphasis < 0) == (x->highlight < 0));
        if (!(a && b && c && d && f)) { v++; if (why && !why[0]) snprintf(why, wn, "word %s imp %.3f(%s) emp %.3f(%s) hl %d(%s)", x->word_id, x->importance, bbsem_source_name(x->score_source),
                                                                  x->emphasis, bbsem_source_name(x->emphasis_source), x->highlight, bbsem_source_name(x->highlight_source)); }
    }
    *viol += v; return v == 0;
}
static int split_words(char *text, const char **out, int cap) {
    int n = 0; char *p = text;
    while (*p && n < cap) { while (*p == ' ') *p++ = 0; if (!*p) break; out[n++] = p; while (*p && *p != ' ') p++; }
    return n;
}
static void f8_q3(const char *fixdir, const char *plug, const char *cases) {
    bbsem_ctx *c = ctxn(4); bbsem_model_spec s; bbsem_err e; int rc; bbsem_result *r; const bbsem_rec *x;
    const char *t[] = {"سلام", "\xD9\x8B", "خیلی", "مهم"}; bbsem_input *zi; bbsem_override z[2];
    /* ---------- Q3 Rules-only before any model exists in the context */
    {
        const char *rt[] = {"قیمت", "این", "کتاب", "۲۵۰", "هزار", "تومان", "است", "!"}; bbsem_input *ri = mkw(rt, 8, &e); char d0[65], d1[65]; int k, same = 1, idok = 1;
        r = an(c, ri, BBSEM_PROVIDER_RULES, NULL, 0, 1, &rc, &e);
        CHK("DQ3-1", r && !rc && !strcmp(bbsem_result_provenance(r)->provider_id, "rules") && !bbsem_result_provenance(r)->model_repo[0], "Rules analysis with no model/runtime in the process: %s provider %s",
            bbsem_status_name(rc), r ? bbsem_result_provenance(r)->provider_id : "-");
        if (r) { bbsem_result_digest(r, 6, d0); for (k = 0; k < bbsem_result_count(r); k++) { x = bbsem_result_rec(r, k); if (strcmp(x->word_id, bbsem_input_word(ri, k)->id)) idok = 0; } }
        CHK("DQ3-2", r && idok && bbsem_result_count(r) == 8 && !strcmp(bbsem_input_projection_sha256(bbsem_result_input(r)), bbsem_input_projection_sha256(ri)),
            "Rules result binds the same projection; word ids 1:1 in order");
        bbsem_result_release(r);
        for (k = 0; k < 50 && same; k++) { r = an(c, ri, BBSEM_PROVIDER_RULES, NULL, 0, 1, &rc, &e); if (!r) { same = 0; break; } bbsem_result_digest(r, 6, d1); same = !strcmp(d0, d1); bbsem_result_release(r); }
        CHK("DQ3-3", same, "Rules deterministic over 50 analyses, same generation (digest %.16s)", d0);
        r = an(c, ri, BBSEM_PROVIDER_AUTO, NULL, 0, 99, &rc, &e);
        CHK("DQ3-4", r && !strcmp(bbsem_result_provenance(r)->provider_id, "rules") && bbsem_result_provenance(r)->fallback_reason[0], "AUTO without a model = rules (fallback \"%s\")", r ? bbsem_result_provenance(r)->fallback_reason : e.msg);
        bbsem_result_release(r);
        {   /* overrides preserved across re-analysis and provider choice (Rules/AUTO), orphan counted */
            bbsem_override ov[3]; bbsem_result *a, *b2; const bbsem_rec *xa, *xb; int ok3 = 1;
            memset(ov, 0, sizeof ov);
            ov[0].word_id = "w000003"; ov[0].set_emphasis = 1; ov[0].emphasis = 0.11; ov[0].set_highlight = 1; ov[0].highlight = 0; ov[0].approved = 1;
            ov[1].word_id = "w000005"; ov[1].set_highlight = 1; ov[1].highlight = 1; ov[1].set_break = 1; ov[1].break_after = BBSEM_BREAK_SENTENCE;
            ov[2].word_id = "w009999"; ov[2].set_emphasis = 1; ov[2].emphasis = 0.5;
            a = an(c, ri, BBSEM_PROVIDER_RULES, ov, 3, 200, &rc, &e); b2 = an(c, ri, BBSEM_PROVIDER_AUTO, ov, 3, 201, &rc, &e);
            if (!a || !b2) ok3 = 0;
            else {
                xa = bbsem_result_find(a, "w000003"); xb = bbsem_result_find(b2, "w000003");
                ok3 = xa && xb && xa->emphasis == 0.11 && xb->emphasis == 0.11 && xa->highlight == 0 && xa->approved && xa->emphasis_source == BBSEM_SRC_OVERRIDE && xa->highlight_source == BBSEM_SRC_OVERRIDE;
                xa = bbsem_result_find(a, "w000005"); xb = bbsem_result_find(b2, "w000005");
                ok3 = ok3 && xa && xb && xa->highlight == 1 && xb->highlight == 1 && xa->break_after == BBSEM_BREAK_SENTENCE && xa->break_source == BBSEM_SRC_OVERRIDE;
                ok3 = ok3 && bbsem_result_orphan_overrides(a) == 1 && bbsem_result_orphan_overrides(b2) == 1;
            }
            CHK("DQ3-5", ok3, "Rules/AUTO: emphasis+highlight+approval, highlight+break overrides preserved and sourced 'override'; orphan kept and counted");
            bbsem_result_release(a); bbsem_result_release(b2);
        }
        bbsem_input_release(ri);
    }
    /* ---------- F8 with the fake model provider */
    s.model_dir = fixdir; s.plugin_path = plug; s.threads = 1; memset(&e, 0, sizeof e);
    rc = bbsem_ctx_load_model(c, &s, NULL, &e);
    CHK("DF8-0", rc == BBSEM_OK, "fake model loaded (test pins, engineering build): %s %s", bbsem_status_name(rc), e.msg);
    zi = mkw(t, 4, &e);
    memset(z, 0, sizeof z); z[0].word_id = "w000002"; z[0].set_emphasis = 1; z[0].emphasis = 0.95;
    r = an(c, zi, BBSEM_PROVIDER_MODEL, z, 1, 1, &rc, &e); x = r ? bbsem_result_find(r, "w000002") : NULL;
    CHK("DF8-1", x && x->importance < 0 && x->score_source == BBSEM_SRC_UNAVAILABLE && x->emphasis == 0.95 && x->emphasis_source == BBSEM_SRC_OVERRIDE && x->highlight >= 0 && x->highlight_source == BBSEM_SRC_OVERRIDE,
        "QA01 F3 case: zero-token word + emphasis override 0.95 -> importance unavailable, emphasis override, automatic highlight %d sourced %s", x ? x->highlight : -9, x ? bbsem_source_name(x->highlight_source) : "-");
    bbsem_result_release(r);
    r = an(c, zi, BBSEM_PROVIDER_MODEL, NULL, 0, 2, &rc, &e); x = r ? bbsem_result_find(r, "w000002") : NULL;
    CHK("DF8-2", x && x->importance < 0 && x->emphasis < 0 && x->highlight < 0 && x->score_source == BBSEM_SRC_UNAVAILABLE && x->emphasis_source == BBSEM_SRC_UNAVAILABLE && x->highlight_source == BBSEM_SRC_UNAVAILABLE,
        "zero-token word without override: importance/emphasis/highlight all null and 'unavailable' (override removed -> automatic state restored)");
    bbsem_result_release(r);
    memset(z, 0, sizeof z); z[0].word_id = "w000002"; z[0].set_highlight = 1; z[0].highlight = 1;
    r = an(c, zi, BBSEM_PROVIDER_MODEL, z, 1, 3, &rc, &e); x = r ? bbsem_result_find(r, "w000002") : NULL;
    CHK("DF8-3", x && x->highlight == 1 && x->highlight_source == BBSEM_SRC_OVERRIDE && x->emphasis < 0 && x->emphasis_source == BBSEM_SRC_UNAVAILABLE,
        "zero-token word + highlight override only -> highlight 1 (override), emphasis null (unavailable)");
    bbsem_result_release(r);
    memset(z, 0, sizeof z); z[0].word_id = "w000002"; z[0].set_emphasis = 1; z[0].emphasis = 0.10;
    r = an(c, zi, BBSEM_PROVIDER_MODEL, z, 1, 4, &rc, &e); x = r ? bbsem_result_find(r, "w000002") : NULL;
    CHK("DF8-4", x && x->highlight == 0 && x->highlight_source == BBSEM_SRC_OVERRIDE, "zero-token word + emphasis override 0.10 -> automatic highlight 0 sourced override");
    bbsem_result_release(r); bbsem_input_release(zi);
    {   /* invariant sweep over every QA01 case (words = text split on U+0020), 3 providers x 3 override sets */
        FILE *f = bbsem_fopen(cases, "rb"); char *line = (char *)malloc(1 << 20); int nca = 0, nres = 0, viol = 0, skipped = 0; char why[512] = {0};
        unsigned int seed = 12345;
        while (f && fgets(line, 1 << 20, f)) {
            cJSON *j = cJSON_Parse(line); const cJSON *tx = j ? cJSON_GetObjectItemCaseSensitive(j, "text") : NULL; char *buf; const char *wd[256]; int nw, pv, os;
            if (!cJSON_IsString(tx)) { cJSON_Delete(j); continue; }
            buf = bbsem_strdup(tx->valuestring); nw = split_words(buf, wd, 256);
            zi = nw ? mkw(wd, nw, &e) : NULL;
            if (!zi) { skipped++; free(buf); cJSON_Delete(j); continue; }
            nca++;
            for (pv = 0; pv < 3; pv++) for (os = 0; os < 3; os++) {
                bbsem_override ov[8]; char idb[8][16]; unsigned char hl[256], used[256]; int k, nov = 0;
                memset(hl, 0, sizeof hl); memset(used, 0, sizeof used); memset(ov, 0, sizeof ov);
                for (k = 0; os && k < 8 && k < nw; k++) {
                    int wi; seed = seed * 1103515245u + 12345u; wi = (int)((seed >> 8) % (unsigned)nw);
                    if (used[wi]) continue; used[wi] = 1;
                    snprintf(idb[nov], 16, "w%06d", wi + 1); ov[nov].word_id = idb[nov];
                    if (os == 1 || (seed & 1)) { ov[nov].set_emphasis = 1; ov[nov].emphasis = ((seed >> 4) % 100) / 100.0; }
                    if (os == 2 && (seed & 2)) { ov[nov].set_highlight = 1; ov[nov].highlight = (int)((seed >> 3) & 1); hl[wi] = 1; }
                    if (!ov[nov].set_emphasis && !ov[nov].set_highlight) { ov[nov].set_break = 1; ov[nov].break_after = BBSEM_BREAK_PHRASE; }
                    nov++;
                }
                r = an(c, zi, pv == 0 ? BBSEM_PROVIDER_RULES : pv == 1 ? BBSEM_PROVIDER_MODEL : BBSEM_PROVIDER_AUTO, ov, nov, 10, &rc, &e);
                if (r) { nres++; inv_check(r, hl, &viol, why, sizeof why); bbsem_result_release(r); }
                else if (rc != BBSEM_E_ARG) { viol++; if (!why[0]) snprintf(why, sizeof why, "analysis failed %s", e.msg); }
            }
            bbsem_input_release(zi); free(buf); cJSON_Delete(j);
        }
        if (f) fclose(f); free(line);
        CHK("DF8-5", nca > 100 && viol == 0, "provenance invariants on %d cases / %d results (Rules, MODEL fake, AUTO x none/emphasis/mixed overrides): %d violations %s (skipped %d inputs the projection refuses)",
            nca, nres, viol, why, skipped);
    }
    bbsem_ctx_unload_if_idle(c); bbsem_ctx_destroy(c);
}

static int cmd_suite(int argc, char **argv) {
    FILE *o; char *js; cJSON *root;
    if (argc < 6) return 2;
    g_out = cJSON_CreateArray();
    f5(); f6(); f7(); f8_q3(argv[2], argv[3], argv[4]);
    printf("qa_delta_host suite: %d PASS, %d FAIL, %d INFO\n", g_pass, g_fail, g_info);
    root = cJSON_CreateObject(); cJSON_AddNumberToObject(root, "pass", g_pass); cJSON_AddNumberToObject(root, "fail", g_fail); cJSON_AddNumberToObject(root, "info", g_info);
    cJSON_AddItemToObject(root, "checks", g_out); js = cJSON_Print(root);
    if ((o = bbsem_fopen(argv[5], "wb"))) { fputs(js, o); fclose(o); }
    free(js); cJSON_Delete(root);
    return g_fail ? 1 : 0;
}

/* ================================================================== digest cross-check (F7) */
static int cmd_digest(int argc, char **argv) {
    FILE *f, *o; char *line; int n = 0, bad = 0;
    if (argc < 4) return 2;
    f = bbsem_fopen(argv[2], "rb"); o = bbsem_fopen(argv[3], "wb"); if (!f || !o) return 3;
    line = (char *)malloc(1 << 22);
    while (fgets(line, 1 << 22, f)) {
        cJSON *j = cJSON_Parse(line), *ws; bbsem_word w[64]; int k = 0; bbsem_err e; bbsem_input *a, *b; const cJSON *it, *js;
        if (!j) continue;
        ws = cJSON_GetObjectItemCaseSensitive(j, "words");
        cJSON_ArrayForEach(it, ws) {
            if (k >= 64) break;
            w[k].id = cJSON_GetArrayItem(it, 0)->valuestring; w[k].start_us = (int64_t)cJSON_GetArrayItem(it, 1)->valuedouble; w[k].end_us = (int64_t)cJSON_GetArrayItem(it, 2)->valuedouble;
            w[k].segment_id = cJSON_GetArrayItem(it, 3)->valuestring; w[k].text = cJSON_GetArrayItem(it, 4)->valuestring; k++;
        }
        memset(&e, 0, sizeof e);
        a = bbsem_input_from_words(cJSON_GetObjectItemCaseSensitive(j, "tid")->valuestring, cJSON_GetObjectItemCaseSensitive(j, "lang")->valuestring,
                                   cJSON_GetObjectItemCaseSensitive(j, "dir")->valuestring, w, k, NULL, NULL, &e);
        js = cJSON_GetObjectItemCaseSensitive(j, "json"); b = NULL;
        if (cJSON_IsString(js)) { bbsem_err e2; memset(&e2, 0, sizeof e2); b = bbsem_input_from_transcript_json(js->valuestring, strlen(js->valuestring), NULL, NULL, &e2); }
        fprintf(o, "{\"id\":\"%s\",\"words_digest\":%s%s%s,\"json_digest\":%s%s%s}\n", cJSON_GetObjectItemCaseSensitive(j, "id")->valuestring,
                a ? "\"" : "", a ? bbsem_input_projection_sha256(a) : "null", a ? "\"" : "", b ? "\"" : "", b ? bbsem_input_projection_sha256(b) : "null", b ? "\"" : "");
        if (!a) bad++;
        n++; bbsem_input_release(a); bbsem_input_release(b); cJSON_Delete(j);
    }
    fclose(f); fclose(o); free(line);
    printf("qa_delta_host digest: %d projections, %d refused by bbsem_input_from_words\n", n, bad);
    return 0;
}

/* ================================================================== product gate (Q5) */
static const char *base_of(const char *p) { const char *b = p, *q; for (q = p; *q; q++) if (*q == '/' || *q == '\\') b = q + 1; return b; }
static int cmd_prodgate(int argc, char **argv) {
    int i; FILE *o; char *js; cJSON *root;
    if (argc < 6) return 2;
    g_out = cJSON_CreateArray();
#ifdef BBSEM_ENGINEERING_RUNTIME
    rec("FAIL", "DQ5-build", "prodgate must be built WITHOUT BBSEM_ENGINEERING_RUNTIME");
#endif
    for (i = 5; i < argc; i++) {
        bbsem_ctx *c = ctxn(2); bbsem_model_spec s; bbsem_err e; int rc, rr, marker, mods; bbsem_result *r = NULL; bbsem_input *in; const char *t[] = {"قیمت", "مهم", "است"}; FILE *mf;
        char id[64];
        remove(argv[3]); qsetenv("QA_IMPOSTOR_MARKER", argv[3]);
        s.model_dir = argv[2]; s.plugin_path = argv[i]; s.threads = 2; memset(&e, 0, sizeof e);
        rc = bbsem_ctx_load_model(c, &s, NULL, &e);
        mf = bbsem_fopen(argv[3], "rb"); marker = mf != NULL; if (mf) fclose(mf);
        mods = module_loaded(base_of(argv[i])) + module_loaded("onnxruntime.dll") + module_loaded("qa_impostor.dll") + module_loaded("vcruntime140.dll") + module_loaded("msvcp140.dll");
        in = mkw(t, 3, &e);
        snprintf(id, sizeof id, "DQ5-%d", i - 4);
        r = an(c, in, BBSEM_PROVIDER_AUTO, NULL, 0, 1, &rr, &e);
        CHK(id, rc == BBSEM_E_UNAVAILABLE && !marker && mods == 0 && r && !strcmp(bbsem_result_provenance(r)->provider_id, "rules") && !bbsem_ctx_model_loaded(c),
            "product library + %s: load %s, plugin code executed=%s, plugin/runtime modules in process=%d, AUTO=%s (fallback \"%s\")", argv[i], bbsem_status_name(rc),
            marker ? "YES" : "no", mods, r ? bbsem_result_provenance(r)->provider_id : "-", r ? bbsem_result_provenance(r)->fallback_reason : "-");
        bbsem_result_release(r); r = NULL;
        r = an(c, in, BBSEM_PROVIDER_MODEL, NULL, 0, 2, &rr, &e);
        snprintf(id, sizeof id, "DQ5-%dm", i - 4);
        CHK(id, !r && rr == BBSEM_E_UNAVAILABLE, "MODEL request after the refused load: %s (no partial result)", bbsem_status_name(rr));
        bbsem_result_release(r); bbsem_input_release(in); bbsem_ctx_destroy(c);
    }
    printf("qa_delta_host prodgate: %d PASS, %d FAIL\n", g_pass, g_fail);
    root = cJSON_CreateObject(); cJSON_AddNumberToObject(root, "pass", g_pass); cJSON_AddNumberToObject(root, "fail", g_fail);
    cJSON_AddItemToObject(root, "checks", g_out); js = cJSON_Print(root);
    if ((o = bbsem_fopen(argv[4], "wb"))) { fputs(js, o); fclose(o); }
    free(js); cJSON_Delete(root);
    return g_fail ? 1 : 0;
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "suite")) return cmd_suite(argc, argv);
    if (argc > 1 && !strcmp(argv[1], "digest")) return cmd_digest(argc, argv);
    if (argc > 1 && !strcmp(argv[1], "prodgate")) return cmd_prodgate(argc, argv);
    fprintf(stderr, "usage: qa_delta_host suite FIXDIR FAKE_PLUGIN CASES.jsonl OUT.json | digest IN.jsonl OUT.jsonl | prodgate MODEL_DIR MARKER OUT.json PLUGIN...\n");
    return 2;
}
