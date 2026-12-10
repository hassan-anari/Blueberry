/* bbsem — engineering/test CLI for the component-private semantic interface (PH06-J01). Not a product executable.
 *
 *   bbsem info
 *   bbsem analyze TRANSCRIPT.json [--provider rules|model|auto] [--model DIR --plugin DLL --threads N]
 *                 [--transcript-sha256 HEX] [--host-revision REV] [--overrides OV.json] [--generation G] [--timing] [--out OUT.json]
 *   bbsem tokenize VOCAB EVAL.jsonl OUT.jsonl [--max-len 64]            PR #8 parity format (input_ids, word_ids)
 *   bbsem eval EVAL.jsonl OUT.jsonl [--provider rules|model] [--model DIR --plugin DLL --threads N] [--decisions]
 *                 [--decision-quantum Q]   (J02 R4 decision-policy PROPOSAL evaluation; default 0 = current policy)
 *                 PR #8 sem-eval format per example: id, words, scores (5 dp), tags; rules also writes pr8_base
 *   bbsem bench --model DIR --plugin DLL [--threads N] [--runs N] OUT.json
 *                 PR #8 sem-bench inputs (8-word caption, 220-word text), cold/first/warm p50/p95, memory, unload
 *   bbsem lifecycle --model DIR --plugin DLL [--threads N] OUT.json   real-model cancel latency, concurrency limit, unload refusal
 *   bbsem cycles --model DIR --plugin DLL [--threads N] [--cycles N] OUT.json   repeated load/analyse/unload memory
 *
 * Words for eval/tokenize: the text split on U+0020 with empty items dropped (the transcript word unit; identical to
 * text.split(" ") minus empties as used by the QA reference tools). No cap on the number of words (PH06-J02, QA F12).
 * U+0000 in eval/tokenize inputs: the upstream normaliser deletes U+0000 before anything else, so `tokenize` removes the
 * escape (exact upstream semantics); `eval` removes it from the test input and marks the line "input_adjusted" — a
 * transcript containing U+0000 is refused by the projection (QA F6). bench/cycles check every call and exit non-zero on
 * any failed or mis-classified call (QA F12). */
#include "bbsem.h"
#include "../src/bbsem_plat.h"
#include "cJSON.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

double bbsem_rules_base_score(uint32_t t, int key_len);
double bbsem_ctx_model_verify_ms(bbsem_ctx *c);
double bbsem_ctx_model_runtime_ms(bbsem_ctx *c);

static char *xstrdup(const char *s) { size_t n = strlen(s); char *d = (char *)malloc(n + 1); if (d) memcpy(d, s, n + 1); return d; }
static const char *opt(int argc, char **argv, const char *k, const char *d) {
    int i; for (i = 1; i + 1 < argc; i++) if (!strcmp(argv[i], k)) return argv[i + 1];
    return d;
}
static int flag(int argc, char **argv, const char *k) { int i; for (i = 1; i < argc; i++) if (!strcmp(argv[i], k)) return 1; return 0; }
static void die(const char *what, const bbsem_err *e) {
    fprintf(stderr, "bbsem: %s: %s (%s)\n", what, e ? e->msg : "", e ? bbsem_status_name(e->code) : "");
    exit(e && e->code ? 10 + e->code : 1);
}
static bbsem_provider_kind kind(const char *s) { return !strcmp(s, "model") ? BBSEM_PROVIDER_MODEL : !strcmp(s, "auto") ? BBSEM_PROVIDER_AUTO : BBSEM_PROVIDER_RULES; }

static bbsem_ctx *ctx_with_model(int argc, char **argv, int need) {
    bbsem_ctx_config cc; bbsem_ctx *c; bbsem_err e; bbsem_model_spec sp;
    memset(&cc, 0, sizeof cc); memset(&e, 0, sizeof e);
    cc.max_concurrent = 4;
    c = bbsem_ctx_create(&cc);
    if (!c) { fprintf(stderr, "bbsem: context\n"); exit(1); }
    sp.model_dir = opt(argc, argv, "--model", NULL); sp.plugin_path = opt(argc, argv, "--plugin", NULL);
    sp.threads = atoi(opt(argc, argv, "--threads", "4"));
    if (sp.model_dir || need) {
        if (bbsem_ctx_load_model(c, &sp, NULL, &e)) {
            if (need) die("model load", &e);
            fprintf(stderr, "bbsem: model not loaded: %s (%s); Rules remains available\n", e.msg, bbsem_status_name(e.code));
        }
    }
    return c;
}

/* split on U+0020, empty items dropped; *w is malloc'd (caller frees) */
static int split_words(char *buf, const char ***w) {
    int nw = 0, cap = 0; char *p = buf; const char **v = NULL;
    while (*p) {
        while (*p == ' ') *p++ = 0;
        if (!*p) break;
        if (nw == cap) { cap = cap ? cap * 2 : 64; v = (const char **)realloc((void *)v, sizeof(char *) * (size_t)cap); if (!v) { fprintf(stderr, "bbsem: out of memory\n"); exit(1); } }
        v[nw++] = p;
        while (*p && *p != ' ') p++;
    }
    *w = v;
    return nw;
}
/* PH06-IJ-ADOPT01 (#69 N2): JSON string escaping for values the CLI writes into its JSON reports (a Windows plugin path
 * holds backslashes; benchmark JSON was invalid before). RFC 8259: '"', '\\' and control characters are escaped. */
static void json_str(FILE *o, const char *s) {
    fputc('"', o);
    for (; s && *s; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch == '"' || ch == '\\') { fputc('\\', o); fputc((int)ch, o); }
        else if (ch < 0x20) fprintf(o, "\\u%04x", ch);
        else fputc((int)ch, o);
    }
    fputc('"', o);
}

/* remove JSON escapes of U+0000 ("\u0000") from one JSONL line in place; returns how many were removed */
static int strip_nul_escapes(char *s) {
    char *r = s, *w = s; int n = 0;
    while (*r) {
        if (r[0] == '\\' && r[1] == 'u' && r[2] == '0' && r[3] == '0' && r[4] == '0' && r[5] == '0') { r += 6; n++; continue; }
        if (r[0] == '\\' && r[1]) { *w++ = *r++; *w++ = *r++; continue; }
        *w++ = *r++;
    }
    *w = 0;
    return n;
}

/* eval / bench inputs become a canonical projection with synthetic, monotonic ids and timing (test fixture only) */
static bbsem_input *proj_from_words(const char *const *w, int n, bbsem_err *e) {
    bbsem_word *ws = (bbsem_word *)calloc((size_t)(n ? n : 1), sizeof *ws); char (*ids)[16] = calloc((size_t)(n ? n : 1), 16); int i; bbsem_input *in;
    for (i = 0; i < n; i++) {
        snprintf(ids[i], 16, "w%06d", i + 1);
        ws[i].id = ids[i]; ws[i].text = w[i]; ws[i].segment_id = "s000001";
        ws[i].start_us = (int64_t)i * 300000; ws[i].end_us = ws[i].start_us + 250000;
    }
    in = bbsem_input_from_words("00000000-0000-4000-8000-000000000001", "fa", "rtl", ws, n, NULL, NULL, e);
    free(ws); free(ids);
    return in;
}

static int cmd_info(void) {
    printf("{\"component\":\"bbsem\",\"version\":\"%s\",\"interface_version\":%d,\"rules_version\":\"%s\",\"result_schema\":\"%s\"}\n",
           BBSEM_VERSION, BBSEM_IFACE_VERSION, BBSEM_RULES_VERSION, BBSEM_RESULT_SCHEMA);
    return 0;
}

static bbsem_override *load_overrides(const char *path, int *n) {
    size_t len; char *s = path ? bbsem_read_file(path, &len, 16u << 20) : NULL; cJSON *a, *it; bbsem_override *ov; int i = 0;
    *n = 0;
    if (!path) return NULL;
    if (!s || !(a = cJSON_Parse(s)) || !cJSON_IsArray(a)) { fprintf(stderr, "bbsem: bad overrides file\n"); exit(2); }
    free(s);
    ov = (bbsem_override *)calloc((size_t)cJSON_GetArraySize(a) + 1, sizeof *ov);
    cJSON_ArrayForEach(it, a) {
        const cJSON *x;
        ov[i].word_id = xstrdup(cJSON_GetObjectItem(it, "word_id") ? cJSON_GetObjectItem(it, "word_id")->valuestring : "");
        if ((x = cJSON_GetObjectItem(it, "emphasis")) && cJSON_IsNumber(x)) { ov[i].set_emphasis = 1; ov[i].emphasis = x->valuedouble; }
        if ((x = cJSON_GetObjectItem(it, "highlight")) && cJSON_IsBool(x)) { ov[i].set_highlight = 1; ov[i].highlight = cJSON_IsTrue(x); }
        if ((x = cJSON_GetObjectItem(it, "break_after")) && cJSON_IsString(x)) {
            ov[i].set_break = 1; ov[i].break_after = !strcmp(x->valuestring, "sentence") ? BBSEM_BREAK_SENTENCE : !strcmp(x->valuestring, "phrase") ? BBSEM_BREAK_PHRASE : BBSEM_BREAK_NONE; }
        if ((x = cJSON_GetObjectItem(it, "approved")) && cJSON_IsTrue(x)) ov[i].approved = 1;
        i++;
    }
    cJSON_Delete(a);
    *n = i;
    return ov;
}

static int cmd_analyze(int argc, char **argv) {
    size_t len; char *s; bbsem_err e; bbsem_input *in; bbsem_ctx *c; bbsem_options o; bbsem_result *r = NULL; char *js; int rc, nov;
    bbsem_override *ov; FILE *f; const char *outp = opt(argc, argv, "--out", NULL);
    memset(&e, 0, sizeof e);
    if (argc < 3) return 2;
    s = bbsem_read_file(argv[2], &len, 64u << 20);
    if (!s) { fprintf(stderr, "bbsem: cannot read %s\n", argv[2]); return 3; }
    in = bbsem_input_from_transcript_json(s, len, opt(argc, argv, "--transcript-sha256", NULL), opt(argc, argv, "--host-revision", NULL), &e);
    free(s);
    if (!in) die("transcript", &e);
    bbsem_options_default(&o); o.provider = kind(opt(argc, argv, "--provider", "rules"));
    /* an explicit --provider model reports the real load failure (e.g. 14 = E_INCOMPATIBLE); auto/rules keep the fallback */
    c = ctx_with_model(argc, argv, o.provider == BBSEM_PROVIDER_MODEL);
    ov = load_overrides(opt(argc, argv, "--overrides", NULL), &nov);
    rc = bbsem_analyze(c, in, &o, ov, nov, (uint64_t)atoll(opt(argc, argv, "--generation", "1")), NULL, &r, &e);
    if (rc) die("analyze", &e);
    js = bbsem_result_to_json(r, flag(argc, argv, "--timing"));
    f = outp ? bbsem_fopen(outp, "wb") : stdout;
    fprintf(f, "%s\n", js);
    if (outp) fclose(f);
    free(js); bbsem_result_release(r); bbsem_input_release(in);
    bbsem_ctx_cancel_and_unload(c, 5000); bbsem_ctx_destroy(c);
    return 0;
}

static int cmd_tokenize(int argc, char **argv) {
    bbsem_err e; bbsem_wordpiece *wp; size_t len; char *s, *line, *nx; FILE *o; int maxlen, cap = 8192;
    int32_t *ids = (int32_t *)malloc(sizeof(int32_t) * 8192); int *wof = (int *)malloc(sizeof(int) * 8192);
    memset(&e, 0, sizeof e);
    if (argc < 5) return 2;
    if (!(wp = bbsem_wp_load(argv[2], &e))) die("vocab", &e);
    if (!(s = bbsem_read_file(argv[3], &len, 64u << 20))) return 3;
    if (!(o = bbsem_fopen(argv[4], "wb")) || !ids || !wof) return 3;
    maxlen = atoi(opt(argc, argv, "--max-len", "64"));
    for (line = s; line && *line; line = nx) {
        cJSON *j, *r, *a, *b, *tx, *id; const char **w = NULL; int nw, n, i; char *buf; char *js;
        nx = strchr(line, '\n'); if (nx) *nx++ = 0;
        strip_nul_escapes(line); /* the upstream normaliser deletes U+0000 first: identical token ids */
        if (!(j = cJSON_Parse(line))) continue;
        tx = cJSON_GetObjectItem(j, "text"); id = cJSON_GetObjectItem(j, "id");
        if (!cJSON_IsString(tx) || !cJSON_IsString(id)) { cJSON_Delete(j); continue; }
        buf = xstrdup(tx->valuestring);
        nw = split_words(buf, &w);
        while ((n = bbsem_wp_encode(wp, w, nw, maxlen, ids, wof, cap)) > cap) {
            cap = n; ids = (int32_t *)realloc(ids, sizeof(int32_t) * (size_t)cap); wof = (int *)realloc(wof, sizeof(int) * (size_t)cap);
            if (!ids || !wof) { fprintf(stderr, "bbsem: out of memory\n"); return 1; }
        }
        r = cJSON_CreateObject(); cJSON_AddStringToObject(r, "id", id->valuestring);
        a = cJSON_AddArrayToObject(r, "input_ids"); b = cJSON_AddArrayToObject(r, "word_ids");
        for (i = 0; i < n; i++) { cJSON_AddItemToArray(a, cJSON_CreateNumber(ids[i])); cJSON_AddItemToArray(b, cJSON_CreateNumber(wof[i])); }
        js = cJSON_PrintUnformatted(r); fprintf(o, "%s\n", js); free(js); cJSON_Delete(r); cJSON_Delete(j); free(buf); free((void *)w);
    }
    fclose(o); free(s); bbsem_wp_free(wp); free(ids); free(wof);
    return 0;
}

static int cmd_eval(int argc, char **argv) {
    bbsem_err e; size_t len; char *s, *line, *nx; FILE *o; bbsem_ctx *c; bbsem_options op; int n = 0; double tot = 0;
    const char *pv = opt(argc, argv, "--provider", "rules");
    memset(&e, 0, sizeof e);
    if (argc < 4) return 2;
    c = ctx_with_model(argc, argv, !strcmp(pv, "model"));
    bbsem_options_default(&op); op.provider = kind(pv);
    op.decision_quantum = atof(opt(argc, argv, "--decision-quantum", "0"));   /* J02 R4 proposal evaluation only */
    if (!(s = bbsem_read_file(argv[2], &len, 64u << 20))) return 3;
    o = bbsem_fopen(argv[3], "wb");
    for (line = s; line && *line; line = nx) {
        cJSON *j, *r, *ws, *ss, *tg, *pb, *src; const char **w = NULL; int nw, i, adj; char *buf, *js; bbsem_input *in; bbsem_result *res = NULL; double t0, ms;
        nx = strchr(line, '\n'); if (nx) *nx++ = 0;
        adj = strip_nul_escapes(line);
        if (!(j = cJSON_Parse(line))) continue;
        if (!cJSON_IsString(cJSON_GetObjectItem(j, "text")) || !cJSON_IsString(cJSON_GetObjectItem(j, "id"))) { cJSON_Delete(j); continue; }
        buf = xstrdup(cJSON_GetObjectItem(j, "text")->valuestring);
        nw = split_words(buf, &w);
        if (!(in = proj_from_words(w, nw, &e))) die("projection", &e);
        t0 = bbsem_now();
        if (bbsem_analyze(c, in, &op, NULL, 0, 1, NULL, &res, &e)) die("analyze", &e);
        ms = (bbsem_now() - t0) * 1000; tot += ms; n++;
        r = cJSON_CreateObject(); cJSON_AddStringToObject(r, "id", cJSON_GetObjectItem(j, "id")->valuestring);
        ws = cJSON_AddArrayToObject(r, "words"); ss = cJSON_AddArrayToObject(r, "scores"); tg = cJSON_AddArrayToObject(r, "tags");
        pb = cJSON_AddArrayToObject(r, "pr8_base"); src = cJSON_AddArrayToObject(r, "score_source");
        for (i = 0; i < nw; i++) {
            const bbsem_rec *x = bbsem_result_rec(res, i); char key[512]; uint32_t t = bbsem_fa_flags(w[i]);
            cJSON_AddItemToArray(ws, cJSON_CreateString(w[i]));
            cJSON_AddItemToArray(ss, x->importance < 0 ? cJSON_CreateNull() : cJSON_CreateNumber(round(x->importance * 1e5) / 1e5));
            cJSON_AddItemToArray(tg, cJSON_CreateNumber((double)(t & 0x3FFFFu)));
            cJSON_AddItemToArray(src, cJSON_CreateString(bbsem_source_name(x->score_source)));
            /* PR #8 base rules score with PR #8 context (price tag) and no J2 adjustments, for parity */
            t = x->flags & (0x3FFFFu); bbsem_fa_key(w[i], key, sizeof key);
            cJSON_AddItemToArray(pb, cJSON_CreateNumber(round(bbsem_rules_base_score(t, bbsem_utf8_len(key)) * 1e5) / 1e5));
        }
        cJSON_AddStringToObject(r, "provider", bbsem_result_provenance(res)->provider_id);
        if (adj) cJSON_AddStringToObject(r, "input_adjusted", "U+0000 removed from the eval input (a transcript with U+0000 is refused)");
        if (flag(argc, argv, "--decisions")) { /* decision-level outputs (qa_int8.py format: emphasis, highlight, break) */
            cJSON *em = cJSON_AddArrayToObject(r, "emphasis"), *hl = cJSON_AddArrayToObject(r, "highlight"), *bk = cJSON_AddArrayToObject(r, "break");
            for (i = 0; i < nw; i++) { const bbsem_rec *x = bbsem_result_rec(res, i);
                cJSON_AddItemToArray(em, x->emphasis < 0 ? cJSON_CreateNull() : cJSON_CreateNumber(round(x->emphasis * 1e6) / 1e6));
                cJSON_AddItemToArray(hl, cJSON_CreateNumber(x->highlight)); cJSON_AddItemToArray(bk, cJSON_CreateNumber((double)x->break_after)); }
        }
        cJSON_AddNumberToObject(r, "ms", ms);
        js = cJSON_PrintUnformatted(r); fprintf(o, "%s\n", js); free(js); cJSON_Delete(r); cJSON_Delete(j); free(buf); free((void *)w);
        bbsem_result_release(res); bbsem_input_release(in);
    }
    fclose(o); free(s);
    fprintf(stderr, "bbsem eval %s: %d examples, mean %.2f ms\n", pv, n, n ? tot / n : 0);
    bbsem_ctx_cancel_and_unload(c, 10000); bbsem_ctx_destroy(c);
    return 0;
}

static int cmpd(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
static double pct(double *v, int n, double p) { int k; if (n <= 0) return 0; qsort(v, (size_t)n, sizeof *v, cmpd); k = (int)ceil(p * n) - 1; if (k < 0) k = 0; if (k >= n) k = n - 1; return v[k]; }

static const char *SHORTW[] = {"قیمت", "این", "گوشی", "فقط", "دوازده", "میلیون", "تومان", "است."};
static const char *BASEW[] = {"اگر", "می‌خواهید", "کسب‌وکار", "کوچکتان", "را", "در", "اینستاگرام", "رشد", "بدهید،", "باید", "هر", "هفته", "برنامه‌ی",
                              "محتوایی", "داشته", "باشید", "و", "با", "مخاطب‌هایتان", "واقعاً", "حرف", "بزنید."};

static int cmd_bench(int argc, char **argv) {
    bbsem_err e; bbsem_mem m0, m1, m2; bbsem_ctx *c; bbsem_ctx_config cc; bbsem_model_spec sp; bbsem_options op;
    const char *longw[220]; bbsem_input *sh = NULL, *lg = NULL; bbsem_result *r = NULL; int runs = atoi(opt(argc, argv, "--runs", "20")), i;
    double t, load_ms, first_s, first_l, *vs, *vl, ws_loaded, pv_loaded; FILE *o; int unload_rc;
    double verify_ms = 0, runtime_ms = 0;
    memset(&e, 0, sizeof e); memset(&cc, 0, sizeof cc);
    if (runs < 1) runs = 1;
    if (runs > 200) runs = 200;
    for (i = 0; i < 220; i++) longw[i] = BASEW[i % 22];
    if (!(sh = proj_from_words(SHORTW, 8, &e)) || !(lg = proj_from_words(longw, 220, &e))) die("projection", &e);
    bbsem_options_default(&op); op.provider = BBSEM_PROVIDER_MODEL;
    bbsem_proc_memory(&m0);
    cc.max_concurrent = 1; c = bbsem_ctx_create(&cc);
    sp.model_dir = opt(argc, argv, "--model", NULL); sp.plugin_path = opt(argc, argv, "--plugin", NULL); sp.threads = atoi(opt(argc, argv, "--threads", "4"));
    t = bbsem_now();
    if (bbsem_ctx_load_model(c, &sp, NULL, &e)) die("model load", &e);
    load_ms = (bbsem_now() - t) * 1000;
    verify_ms = bbsem_ctx_model_verify_ms(c); runtime_ms = bbsem_ctx_model_runtime_ms(c);
    t = bbsem_now(); if (bbsem_analyze(c, sh, &op, NULL, 0, 1, NULL, &r, &e)) die("analyze", &e); first_s = (bbsem_now() - t) * 1000; bbsem_result_release(r);
    t = bbsem_now(); if (bbsem_analyze(c, lg, &op, NULL, 0, 1, NULL, &r, &e)) die("analyze", &e); first_l = (bbsem_now() - t) * 1000; bbsem_result_release(r);
    vs = (double *)malloc(sizeof(double) * (size_t)runs); vl = (double *)malloc(sizeof(double) * (size_t)runs);
    for (i = 0; i < runs; i++) { t = bbsem_now(); if (bbsem_analyze(c, sh, &op, NULL, 0, 1, NULL, &r, &e)) die("warm analyze (8 words)", &e); vs[i] = (bbsem_now() - t) * 1000; bbsem_result_release(r); r = NULL; }
    for (i = 0; i < runs; i++) { t = bbsem_now(); if (bbsem_analyze(c, lg, &op, NULL, 0, 1, NULL, &r, &e)) die("warm analyze (220 words)", &e); vl[i] = (bbsem_now() - t) * 1000; bbsem_result_release(r); r = NULL; }
    bbsem_proc_memory(&m1);
    ws_loaded = (double)m1.ws; pv_loaded = (double)m1.private_bytes;
    unload_rc = bbsem_ctx_unload_if_idle(c);
    bbsem_proc_memory(&m2);
    if (bbsem_ctx_destroy(c)) { fprintf(stderr, "bbsem: bench context not destroyable\n"); return 1; }
    o = bbsem_fopen(argv[argc - 1], "wb");
    fputs("{\"plugin\":", o); json_str(o, opt(argc, argv, "--plugin", ""));
    fprintf(o, ",\"threads\":%d,\"runs\":%d,\"inputs\":\"PR #8 sem-bench (8-word caption, 220-word text)\","
               "\"load_ms\":%.1f,\"verify_ms\":%.1f,\"runtime_load_ms\":%.1f,\"first_short_8w_ms\":%.2f,\"first_long_220w_ms\":%.2f,",
            sp.threads, runs, load_ms, verify_ms, runtime_ms, first_s, first_l);
    fprintf(o, "\"warm_short_8w_p50_ms\":%.2f,\"warm_short_8w_p95_ms\":%.2f,", pct(vs, runs, 0.5), pct(vs, runs, 0.95));
    fprintf(o, "\"warm_long_220w_p50_ms\":%.2f,\"warm_long_220w_p95_ms\":%.2f,", pct(vl, runs, 0.5), pct(vl, runs, 0.95));
    fprintf(o, "\"ws_before\":%llu,\"private_before\":%llu,\"ws_loaded\":%.0f,\"private_loaded\":%.0f,\"peak_ws\":%llu,\"peak_private\":%llu,"
               "\"unload_rc\":\"%s\",\"ws_after_unload\":%llu,\"private_after_unload\":%llu}\n",
            (unsigned long long)m0.ws, (unsigned long long)m0.private_bytes, ws_loaded, pv_loaded, (unsigned long long)m1.peak_ws,
            (unsigned long long)m1.peak_private, bbsem_status_name(unload_rc), (unsigned long long)m2.ws, (unsigned long long)m2.private_bytes);
    fclose(o);
    printf("load %.0f ms (verify %.0f, runtime %.0f), first 8w %.1f ms, warm 8w p50 %.1f, 220w p50 %.1f ms, peak WS %.0f MB\n",
           load_ms, verify_ms, runtime_ms, first_s, vs[runs / 2], vl[runs / 2], m1.peak_ws / 1e6);
    free(vs); free(vl); bbsem_input_release(sh); bbsem_input_release(lg);
    return unload_rc == BBSEM_OK ? 0 : 1;
}


typedef struct { bbsem_ctx *c; bbsem_input *in; bbsem_cancel *cx; int rc; bbsem_result *r; double ms; } ljob;
static void ljob_main(void *p) {
    ljob *j = (ljob *)p; bbsem_options o; bbsem_err e; double t0 = bbsem_now();
    bbsem_options_default(&o); o.provider = BBSEM_PROVIDER_MODEL; memset(&e, 0, sizeof e);
    j->rc = bbsem_analyze(j->c, j->in, &o, NULL, 0, 1, j->cx, &j->r, &e);
    j->ms = (bbsem_now() - t0) * 1000;
}
static int cmd_lifecycle(int argc, char **argv) {
    bbsem_err e; bbsem_ctx_config cc; bbsem_ctx *c; bbsem_model_spec sp; const char *longw[2200]; bbsem_input *lg; int waited; ljob j[4]; bbsem_thread *th[4];
    int i, busy = 0, okn = 0, u_active, u_owned, u_after, cu, crc; double t_cancel, lat; FILE *o; bbsem_cancel *pre;
    memset(&e, 0, sizeof e); memset(&cc, 0, sizeof cc);
    /* 2200 words (10 x the PR #8 220-word text): long enough that cancellation lands inside model inference on every
     * runtime (a fast runtime finished 220 words before a fixed 300 ms cancel in run 48364215253) */
    for (i = 0; i < 2200; i++) longw[i] = BASEW[i % 22];
    if (!(lg = proj_from_words(longw, 2200, &e))) die("projection", &e);
    cc.max_concurrent = 2; c = bbsem_ctx_create(&cc);
    sp.model_dir = opt(argc, argv, "--model", NULL); sp.plugin_path = opt(argc, argv, "--plugin", NULL); sp.threads = atoi(opt(argc, argv, "--threads", "4"));
    pre = bbsem_cancel_new(); bbsem_cancel_request(pre);
    cu = bbsem_ctx_load_model(c, &sp, pre, &e);           /* cancel before load */
    bbsem_cancel_free(pre);
    if (bbsem_ctx_load_model(c, &sp, NULL, &e)) die("model load", &e);
    /* cancel during a 220-word analysis */
    memset(&j[0], 0, sizeof j[0]); j[0].c = c; j[0].in = lg; j[0].cx = bbsem_cancel_new();
    th[0] = bbsem_thread_start(ljob_main, &j[0]);
    for (waited = 0; waited < 5000 && bbsem_ctx_active(c) < 1; waited++) bbsem_sleep_ms(1); /* job admitted */
    bbsem_sleep_ms(25); t_cancel = bbsem_now(); bbsem_cancel_request(j[0].cx); bbsem_thread_join(th[0]);
    lat = (bbsem_now() - t_cancel) * 1000; crc = j[0].rc; bbsem_result_release(j[0].r);
    bbsem_cancel_free(j[0].cx);
    /* 4 concurrent requests, limit 2 */
    for (i = 0; i < 4; i++) { memset(&j[i], 0, sizeof j[i]); j[i].c = c; j[i].in = lg; th[i] = bbsem_thread_start(ljob_main, &j[i]); bbsem_sleep_ms(30); }
    bbsem_sleep_ms(50);
    u_active = bbsem_ctx_unload_if_idle(c);
    for (i = 0; i < 4; i++) { bbsem_thread_join(th[i]); if (j[i].rc == BBSEM_E_BUSY) busy++; else if (!j[i].rc) okn++; }
    u_owned = bbsem_ctx_unload_if_idle(c);
    for (i = 0; i < 4; i++) bbsem_result_release(j[i].r);
    u_after = bbsem_ctx_unload_if_idle(c);
    o = bbsem_fopen(argv[argc - 1], "wb");
    fprintf(o, "{\"cancel_before_load\":\"%s\",\"cancel_during_2200w_rc\":\"%s\",\"cancel_latency_ms\":%.1f,\"concurrent_ok\":%d,\"concurrent_busy\":%d,"
               "\"unload_with_active_work\":\"%s\",\"unload_with_owned_results\":\"%s\",\"unload_after_release\":\"%s\",\"model_loaded_after\":%d}\n",
            bbsem_status_name(cu), bbsem_status_name(crc), lat, okn, busy,
            bbsem_status_name(u_active), bbsem_status_name(u_owned), bbsem_status_name(u_after), bbsem_ctx_model_loaded(c));
    fclose(o);
    printf("cancel-before-load %s, cancel latency %.1f ms, concurrent ok %d busy %d, unload active %s owned %s after %s\n", bbsem_status_name(cu), lat, okn, busy,
           bbsem_status_name(u_active), bbsem_status_name(u_owned), bbsem_status_name(u_after));
    bbsem_ctx_destroy(c); bbsem_input_release(lg);
    return (cu == BBSEM_E_CANCELLED && crc == BBSEM_E_CANCELLED && lat < 250 && okn == 2 && busy == 2 && u_active == BBSEM_E_BUSY && u_owned == BBSEM_E_BUSY && u_after == BBSEM_OK) ? 0 : 1;
}

static int cmd_cycles(int argc, char **argv) {
    bbsem_err e; int cycles = atoi(opt(argc, argv, "--cycles", "10")), i, bad = 0; bbsem_mem m, ml; FILE *o; bbsem_input *sh; bbsem_options op;
    bbsem_model_spec sp; bbsem_ctx_config cc;
    memset(&e, 0, sizeof e); memset(&cc, 0, sizeof cc);
    if (cycles < 1) cycles = 1;
    if (!(sh = proj_from_words(SHORTW, 8, &e))) die("projection", &e);
    bbsem_options_default(&op); op.provider = BBSEM_PROVIDER_MODEL;
    sp.model_dir = opt(argc, argv, "--model", NULL); sp.plugin_path = opt(argc, argv, "--plugin", NULL); sp.threads = atoi(opt(argc, argv, "--threads", "4"));
    if (!(o = bbsem_fopen(argv[argc - 1], "wb"))) return 3;
    bbsem_proc_memory(&m);
    fprintf(o, "{\"cycles\":%d,\"baseline_ws\":%llu,\"baseline_private\":%llu,\"after\":[", cycles, (unsigned long long)m.ws, (unsigned long long)m.private_bytes);
    for (i = 0; i < cycles; i++) {
        /* every call is checked and accounted per cycle (QA F12): load, analyse, refused unload while the result is
         * owned, unload after release, context destroy. "private" = after destroy; "private_loaded" = model loaded. */
        bbsem_ctx *c = bbsem_ctx_create(&cc); bbsem_result *r = NULL; int lr, ar, u1 = -1, u2 = -1, dr = -1, ok;
        memset(&e, 0, sizeof e);
        lr = c ? bbsem_ctx_load_model(c, &sp, NULL, &e) : BBSEM_E_NOMEM;
        ar = lr ? lr : bbsem_analyze(c, sh, &op, NULL, 0, 1, NULL, &r, &e);
        bbsem_proc_memory(&ml);
        if (!ar) u1 = bbsem_ctx_unload_if_idle(c);   /* must be refused: the result still references the model */
        bbsem_result_release(r);
        if (c) { u2 = bbsem_ctx_unload_if_idle(c); dr = bbsem_ctx_destroy(c); }
        bbsem_proc_memory(&m);
        ok = !lr && !ar && u1 == BBSEM_E_BUSY && u2 == BBSEM_OK && dr == BBSEM_OK;
        if (!ok) bad++;
        fprintf(o, "%s{\"cycle\":%d,\"load\":\"%s\",\"analyze\":\"%s\",\"unload_with_result\":\"%s\",\"unload_after_release\":\"%s\",\"destroy\":\"%s\",\"ok\":%s,"
                   "\"ws\":%llu,\"private\":%llu,\"private_loaded\":%llu}", i ? "," : "", i + 1, bbsem_status_name(lr), bbsem_status_name(ar),
                u1 < 0 ? "NOT_RUN" : bbsem_status_name(u1), u2 < 0 ? "NOT_RUN" : bbsem_status_name(u2), dr < 0 ? "NOT_RUN" : bbsem_status_name(dr), ok ? "true" : "false",
                (unsigned long long)m.ws, (unsigned long long)m.private_bytes, (unsigned long long)ml.private_bytes);
        printf("cycle %d: load=%s analyze=%s refuse=%s unload=%s destroy=%s ws %.1f MB private %.1f MB (loaded %.1f MB)%s\n", i + 1, bbsem_status_name(lr), bbsem_status_name(ar),
               u1 < 0 ? "NOT_RUN" : bbsem_status_name(u1), u2 < 0 ? "NOT_RUN" : bbsem_status_name(u2), dr < 0 ? "NOT_RUN" : bbsem_status_name(dr),
               m.ws / 1e6, m.private_bytes / 1e6, ml.private_bytes / 1e6, ok ? "" : "  <-- FAILED");
        if (lr && e.msg[0]) fprintf(stderr, "bbsem: cycle %d: %s\n", i + 1, e.msg);
    }
    fprintf(o, "],\"failed_cycles\":%d,\"peak_ws\":%llu}\n", bad, (unsigned long long)m.peak_ws);
    fclose(o); bbsem_input_release(sh);
    printf("cycles: %d of %d failed\n", bad, cycles);
    return bad ? 1 : 0;
}

/* #69 N2 regression probe: writes the benchmark report's "plugin" member exactly as cmd_bench does (same json_str), so CI
 * can check that a Windows plugin path (backslashes, quotes, control characters) yields valid JSON without a model. */
static int cmd_json_probe(int argc, char **argv) {
    FILE *o;
    if (argc < 4) { fprintf(stderr, "usage: bbsem json-probe PLUGIN_PATH OUT.json\n"); return 2; }
    o = bbsem_fopen(argv[3], "wb");
    if (!o) return 1;
    fputs("{\"plugin\":", o); json_str(o, argv[2]); fputs("}\n", o);
    fclose(o);
    return 0;
}

int main(int argc, char **argv) {
    const char *c = argc > 1 ? argv[1] : "";
    if (!strcmp(c, "json-probe")) return cmd_json_probe(argc, argv);
    if (!strcmp(c, "info")) return cmd_info();
    if (!strcmp(c, "analyze")) return cmd_analyze(argc, argv);
    if (!strcmp(c, "tokenize")) return cmd_tokenize(argc, argv);
    if (!strcmp(c, "eval")) return cmd_eval(argc, argv);
    if (!strcmp(c, "bench")) return cmd_bench(argc, argv);
    if (!strcmp(c, "cycles")) return cmd_cycles(argc, argv);
    if (!strcmp(c, "lifecycle")) return cmd_lifecycle(argc, argv);
    fprintf(stderr, "usage: bbsem info|analyze|tokenize|eval|bench|cycles ... (see source header)\n");
    return 2;
}
