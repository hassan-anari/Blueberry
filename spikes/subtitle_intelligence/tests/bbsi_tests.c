/* bbsi synthetic contract tests (no model, no network). Usage: bbsi_tests FONTS_DIR TEMPLATES_DIR WORK_DIR
 * Prints one "CHECK <id> PASS|FAIL <detail>" line per assertion and a summary; exit code = number of failures. */
#include "bbsi.h"
#include "bb_platform.h"
#include "bb_sha256.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_fail, g_pass;
#define CHECK(id, cond, ...) do { int _c = (cond); printf("CHECK %-34s %s ", id, _c ? "PASS" : "FAIL"); printf(__VA_ARGS__); printf("\n"); if (_c) g_pass++; else g_fail++; } while (0)
static const char *FONTS, *TPLS, *WORK;
static char g_buf[1600];
static const char *P(const char *a, const char *b) { bb_path_join(g_buf, sizeof g_buf, a, b); return g_buf; }

static const char *ASR = "{\"schema\":\"blueberry.asr.result/1\",\"engine\":\"tinyasr\",\"package_id\":\"asr.fa.shenava-rizeh-v1.5-tzf\",\"package_version\":\"1.5.0\","
  "\"word_timestamps\":\"native\",\"audio_s\":6.0,\"segments\":[{\"start\":0.2,\"end\":2.9,\"text\":\"قیمت این گوشی فقط ۱۲ میلیون تومان است.\",\"words\":["
  "{\"w\":\"قیمت\",\"s\":0.2,\"e\":0.5},{\"w\":\"این\",\"s\":0.55,\"e\":0.7},{\"w\":\"گوشی\",\"s\":0.75,\"e\":1.1},{\"w\":\"فقط\",\"s\":1.2,\"e\":1.45},"
  "{\"w\":\"۱۲\",\"s\":1.5,\"e\":1.9},{\"w\":\"میلیون\",\"s\":1.95,\"e\":2.3},{\"w\":\"تومان\",\"s\":2.35,\"e\":2.6},{\"w\":\"است.\",\"s\":2.62,\"e\":2.9}]},"
  "{\"start\":3.4,\"end\":5.6,\"text\":\"خب، با iPhone 15 کار می‌کنیم؟\",\"words\":[{\"w\":\"خب،\",\"s\":3.4,\"e\":3.6},{\"w\":\"با\",\"s\":3.7,\"e\":3.8},"
  "{\"w\":\"iPhone\",\"s\":3.85,\"e\":4.3},{\"w\":\"15\",\"s\":4.35,\"e\":4.7},{\"w\":\"کار\",\"s\":4.75,\"e\":5.0},{\"w\":\"می‌کنیم؟\",\"s\":5.05,\"e\":5.6,\"c\":0.81}]}]}";

static void sha_buf(const void *b, size_t n, char out[65]) { bb_sha256_ctx c; uint8_t h[32]; bb_sha256_init(&c); bb_sha256_update(&c, b, n); bb_sha256_final(&c, h); for (int i = 0; i < 32; i++) sprintf(out + i * 2, "%02x", h[i]); }

static void t_doc(void) {
    bbsi_err e = {0};
    bbsi_doc *d = bbsi_doc_import_asr_json(ASR, "fixture.mp4", &e);
    CHECK("DOC-IMPORT-ASR", d && d->nw == 14 && d->nseg == 2, "words=%d segs=%d %s", d ? d->nw : -1, d ? d->nseg : -1, e.msg);
    if (!d) return;
    CHECK("DOC-IDS-STABLE", !strcmp(d->w[0].id, "w000001") && !strcmp(d->w[13].id, "w000014"), "%s..%s", d->w[0].id, d->w[13].id);
    CHECK("DOC-TIMES-INTEGER-US", d->w[4].start_us == 1500000 && d->w[4].end_us == 1900000, "%lld %lld", (long long)d->w[4].start_us, (long long)d->w[4].end_us);
    CHECK("DOC-ASR-CONF-SEPARATE", d->w[13].asr_conf > 0.8 && d->w[0].asr_conf < 0, "conf=%.2f", d->w[13].asr_conf);
    bbsi_analysis_opts o; bbsi_analysis_defaults(&o);
    bbsi_doc_analyze(d, &o, &e);
    CHECK("SEM-SEPARATE-FROM-CONF", d->w[13].semantic >= 0 && fabs(d->w[13].semantic - d->w[13].asr_conf) > 1e-6, "sem=%.3f conf=%.3f", d->w[13].semantic, d->w[13].asr_conf);
    CHECK("SEM-PRICE-TAGGED", (d->w[4].tags & BBSI_TAG_PRICE) && (d->w[6].tags & BBSI_TAG_CURRENCY), "tags=%x", d->w[4].tags);
    CHECK("SEM-FILLER", (d->w[8].tags & BBSI_TAG_FILLER) && !d->w[8].highlight, "خب tags=%x hl=%d", d->w[8].tags, d->w[8].highlight);
    CHECK("SEM-SENTENCES", d->w[7].sentence != d->w[8].sentence, "s7=%d s8=%d", d->w[7].sentence, d->w[8].sentence);
    CHECK("SEM-QUESTION-END", (d->w[13].tags & BBSI_TAG_ENDS_QUESTION) != 0, "tags=%x", d->w[13].tags);
    /* deterministic serialisation + round trip */

    char *s1 = bbsi_doc_serialize(d);
    bbsi_doc *d2 = bbsi_doc_parse(s1, &e);
    char *s2 = d2 ? bbsi_doc_serialize(d2) : NULL;
    CHECK("DOC-ROUNDTRIP-BYTE-IDENTICAL", s2 && !strcmp(s1, s2), "len %zu vs %zu %s", strlen(s1), s2 ? strlen(s2) : 0, e.msg);
    free(s1); free(s2); bbsi_doc_free(d2);
    /* edits */
    char nid[16];
    int rc = bbsi_doc_insert_after(d, "w000003", "جدید", nid, &e);
    int ni = bbsi_doc_find(d, nid);
    CHECK("EDIT-INSERT-ID", !rc && !strcmp(nid, "w000015") && ni == 3, "id=%s at %d", nid, ni);
    CHECK("EDIT-INSERT-TIMING", ni >= 0 && d->w[ni].start_us >= d->w[2].start_us && d->w[ni].end_us <= d->w[4].start_us, "[%lld,%lld]", (long long)d->w[ni].start_us, (long long)d->w[ni].end_us);
    rc = bbsi_doc_replace(d, "w000004", "تنها", &e);
    CHECK("EDIT-REPLACE-KEEPS-TIME", !rc && d->w[bbsi_doc_find(d, "w000004")].start_us == 1200000 && !strcmp(d->w[bbsi_doc_find(d, "w000004")].orig, "فقط"), "orig kept");
    rc = bbsi_doc_delete(d, "w000002", &e);
    CHECK("EDIT-DELETE-SOFT", !rc && d->w[1].deleted && bbsi_doc_find(d, "w000002") == 1, "soft");
    const char *parts[2] = {"می‌", "کنیم؟"};
    rc = bbsi_doc_split(d, "w000014", parts, 2, &e);
    int a = bbsi_doc_find(d, "w000014"), b = a + 1;
    CHECK("EDIT-SPLIT-PROPORTIONAL", !rc && d->w[a].start_us == 5050000 && d->w[b].end_us == 5600000 && d->w[a].end_us == d->w[b].start_us, "%lld|%lld|%lld", (long long)d->w[a].start_us, (long long)d->w[a].end_us, (long long)d->w[b].end_us);
    rc = bbsi_doc_join(d, "w000006", "w000007", &e);
    int j = bbsi_doc_find(d, "w000006");
    CHECK("EDIT-JOIN-UNION", !rc && d->w[j].end_us == 2600000 && d->w[j + 1].deleted && !strcmp(d->w[j + 1].joined_into, "w000006"), "%s", e.msg);
    CHECK("EDIT-NO-ID-REUSE", d->next_word_seq == 17, "next=%d", d->next_word_seq);
    rc = bbsi_doc_validate(d, &e);
    CHECK("EDIT-VALID-AFTER-EDITS", rc == 0, "%s", e.msg);
    char *orig = bbsi_doc_text(d, 1), *cur = bbsi_doc_text(d, 0);
    CHECK("EDIT-ORIGINAL-TEXT-PRESERVED", strstr(orig, "فقط ۱۲ میلیون تومان") != NULL && strstr(cur, "تنها") != NULL, "orig='%s'", orig);
    free(orig); free(cur);
    bbsi_doc_set_highlight(d, "w000003", 1, &e);
    bbsi_doc_group(d, &o);
    CHECK("OVERRIDE-HIGHLIGHT", d->w[bbsi_doc_find(d, "w000003")].highlight == 1, "manual");
    CHECK("REVISIONS", d->nrev >= 8, "nrev=%d", d->nrev);
    char *s3 = bbsi_doc_serialize(d); bbsi_doc *d3 = bbsi_doc_parse(s3, &e); char *s4 = d3 ? bbsi_doc_serialize(d3) : NULL;
    CHECK("DOC-ROUNDTRIP-AFTER-EDITS", s4 && !strcmp(s3, s4), "%s", e.msg);
    free(s3); free(s4); bbsi_doc_free(d3);
    /* invalid documents are rejected */
    bbsi_doc *bad = bbsi_doc_parse("{\"schema\":\"blueberry.caption/9\"}", &e);
    CHECK("DOC-REJECT-SCHEMA", bad == NULL && e.code == BBSI_ESCHEMA, "%s", e.msg);
    snprintf(d->tpl_id, sizeof d->tpl_id, "bb.x"); d->tpl_version[0] = 0;
    CHECK("DOC-TEMPLATE-NEEDS-VERSION", bbsi_doc_validate(d, &e) == BBSI_ESCHEMA, "%s", e.msg);
    bbsi_doc_free(d);
}

static void repl(char *buf, size_t cap, const char *from, const char *to) {
    char *p = strstr(buf, from); if (!p) return; char tail[4096]; snprintf(tail, sizeof tail, "%s", p + strlen(from));
    snprintf(p, cap - (size_t)(p - buf), "%s%s", to, tail);
}
static const char *TPL_MIN = "{\"schema\":\"blueberry.template/1\",\"id\":\"t.min\",\"version\":\"1.0.0\",\"name\":{\"fa\":\"آزمون\",\"en\":\"Test\"},\"category\":\"minimal\","
  "\"languages\":[\"fa\"],\"renderer\":{\"min\":\"0.1.0\"},\"requires\":[\"anim.fade\"],\"provenance\":{\"method\":\"manual\",\"license\":\"CC0-1.0\"},"
  "\"fonts\":[{\"file\":\"Vazirmatn-Bold.ttf\"}],\"animation\":[{\"target\":\"phrase\",\"trigger\":\"in\",\"primitive\":\"fade\",\"duration_ms\":200}]%s}";
static void t_template(void) {
    bbsi_err e = {0}; char j[4096];
    snprintf(j, sizeof j, TPL_MIN, ""); bbsi_tpl *t = bbsi_tpl_parse(j, ".", &e);
    CHECK("TPL-MINIMAL-VALID", t != NULL, "%s", e.msg); bbsi_tpl_free(t);
    snprintf(j, sizeof j, TPL_MIN, ",\"script\":\"alert(1)\""); t = bbsi_tpl_parse(j, ".", &e);
    CHECK("TPL-REJECT-UNKNOWN-KEY(script)", !t && e.code == BBSI_ESCHEMA, "%s", e.msg);
    char k[4096]; snprintf(k, sizeof k, "%s", j);
    snprintf(j, sizeof j, TPL_MIN, ",\"typography\":{\"size\":3}"); t = bbsi_tpl_parse(j, ".", &e);
    CHECK("TPL-REJECT-OUT-OF-RANGE", !t && strstr(e.msg, "range"), "%s", e.msg);
    char *x = strstr(j, "anim.fade"); (void)x;
    snprintf(j, sizeof j, "{\"schema\":\"blueberry.template/1\",\"id\":\"t.cap\",\"version\":\"1.0.0\",\"name\":{\"fa\":\"آ\",\"en\":\"A\"},\"category\":\"minimal\",\"languages\":[\"fa\"],"
             "\"requires\":[\"effect.particles3d\"],\"provenance\":{\"method\":\"manual\",\"license\":\"CC0-1.0\"},\"fonts\":[{\"file\":\"Vazirmatn-Bold.ttf\"}]}");
    t = bbsi_tpl_parse(j, ".", &e);
    CHECK("TPL-REJECT-UNKNOWN-CAPABILITY", !t && e.code == BBSI_ECAP, "%s", e.msg);
    snprintf(j, sizeof j, TPL_MIN, ""); repl(j, sizeof j, "\"min\":\"0.1.0\"", "\"min\":\"9.0.0\"");
    t = bbsi_tpl_parse(j, ".", &e);
    CHECK("TPL-REJECT-RENDERER-VERSION", !t && e.code == BBSI_ECAP, "%s", e.msg);
    snprintf(j, sizeof j, TPL_MIN, ""); repl(j, sizeof j, "\"primitive\":\"fade\"", "\"primitive\":\"explode\"");
    t = bbsi_tpl_parse(j, ".", &e);
    CHECK("TPL-REJECT-PRIMITIVE", !t && strstr(e.msg, "explode"), "%s", e.msg);
    snprintf(j, sizeof j, TPL_MIN, ""); repl(j, sizeof j, "[\"anim.fade\"]", "[\"anim.pop\"]");
    t = bbsi_tpl_parse(j, ".", &e);
    CHECK("TPL-REJECT-UNDECLARED-PRIMITIVE", !t && strstr(e.msg, "not declared"), "%s", e.msg);
    snprintf(j, sizeof j, TPL_MIN, ""); repl(j, sizeof j, "Vazirmatn-Bold.ttf", "../../Windows/Fonts/x.ttf");
    t = bbsi_tpl_parse(j, ".", &e);
    CHECK("TPL-REJECT-FONT-PATH", !t && strstr(e.msg, "bare file name"), "%s", e.msg);
    /* parameters */
    t = bbsi_tpl_load(P(TPLS, "viral-bold/template.json"), &e);
    CHECK("TPL-LOAD-PACKAGE", t != NULL, "%s", e.msg);
    if (t) {
        int rc = bbsi_tpl_set_param(t, "accent", "#00FF88", &e);
        CHECK("PARAM-SET-COLOR", !rc && strstr(bbsi_tpl_json(t), "#00FF88"), "%s", e.msg);
        rc = bbsi_tpl_set_param(t, "size", "9", &e);
        CHECK("PARAM-REJECT-OUT-OF-RANGE", rc != 0, "%s", e.msg);
        rc = bbsi_tpl_set_param(t, "size", "1.5", &e);
        CHECK("PARAM-MUL-BIND", !rc && strstr(bbsi_tpl_json(t), "\"size\":0.087") != NULL, "json size after x1.5");
        char *pj = bbsi_tpl_params_json(t);
        CHECK("PARAM-JSON", strstr(pj, "accent") && strstr(pj, "size"), "%s", pj); free(pj);
        bbsi_tpl_free(t);
    }
}

static void t_render(void) {
    bbsi_err e = {0};
    bbsi_doc *d = bbsi_doc_import_asr_json(ASR, "", &e);
    bbsi_analysis_opts o; bbsi_analysis_defaults(&o); bbsi_doc_analyze(d, &o, &e);
    bbsi_tpl *t = bbsi_tpl_load(P(TPLS, "viral-bold/template.json"), &e);
    bbsi_renderer *r = bbsi_render_new(FONTS, &e);
    int rc = bbsi_render_prepare(r, d, t, 540, 960, &e);
    CHECK("RENDER-PREPARE", rc == 0, "%s", e.msg);
    if (rc) return;
    bbsi_frame f1 = {540, 960, 540 * 4, (uint8_t *)malloc(540 * 960 * 4)}, f2 = {540, 960, 540 * 4, (uint8_t *)malloc(540 * 960 * 4)};
    bbsi_render_stats st;
    bbsi_render_frame(r, 1600000, &f1, NULL, 0, 0, &st); bbsi_render_frame(r, 1600000, &f2, NULL, 0, 0, &st);
    char h1[65], h2[65]; sha_buf(f1.rgba, 540 * 960 * 4, h1); sha_buf(f2.rgba, 540 * 960 * 4, h2);
    CHECK("RENDER-DETERMINISTIC", !strcmp(h1, h2), "%.16s", h1);
    long nz = 0; for (int i = 0; i < 540 * 960; i++) if (f1.rgba[i * 4 + 3]) nz++;
    CHECK("RENDER-DRAWS", nz > 2000 && st.words_drawn == 8, "pixels=%ld words=%d", nz, st.words_drawn);
    CHECK("RENDER-NO-MISSING-GLYPHS", st.missing_glyphs == 0, "missing=%d fallbacks=%d", st.missing_glyphs, st.font_fallbacks);
    bbsi_render_frame(r, 3100000, &f1, NULL, 0, 0, &st);
    long nz2 = 0; for (int i = 0; i < 540 * 960; i++) if (f1.rgba[i * 4 + 3]) nz2++;
    CHECK("RENDER-GAP-EMPTY", nz2 == 0, "pixels between phrases=%ld", nz2);
    /* visual order: phrase 1 is pure Persian => logical order must be right-to-left on a line */
    int n = bbsi_render_word_count(r); float x0, x1; int l0, l1, ph0, ph1;
    bbsi_render_word_info(r, 0, NULL, &x0, NULL, NULL, NULL, &l0, &ph0, NULL, NULL, NULL);
    bbsi_render_word_info(r, 1, NULL, &x1, NULL, NULL, NULL, &l1, &ph1, NULL, NULL, NULL);
    CHECK("BIDI-RTL-ORDER", l0 == l1 && x0 > x1, "x(قیمت)=%.0f x(این)=%.0f", x0, x1);
    /* mixed: "با iPhone 15 کار" -> iPhone and 15 form an LTR island: iPhone left of 15, both left of با */
    int ib = -1, ii = -1, i15 = -1;
    for (int i = 0; i < n; i++) { int di; bbsi_render_word_info(r, i, &di, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
        if (!strcmp(d->w[di].text, "با")) ib = i; if (!strcmp(d->w[di].text, "iPhone")) ii = i; if (!strcmp(d->w[di].text, "15")) i15 = i; }
    float xb = 0, xi = 0, x15 = 0; int li = 0, l15 = 0, lb = 0, rtl_i = 1;
    bbsi_render_word_info(r, ib, NULL, &xb, NULL, NULL, NULL, &lb, NULL, NULL, NULL, NULL);
    bbsi_render_word_info(r, ii, NULL, &xi, NULL, NULL, NULL, &li, NULL, &rtl_i, NULL, NULL);
    bbsi_render_word_info(r, i15, NULL, &x15, NULL, NULL, NULL, &l15, NULL, NULL, NULL, NULL);
    CHECK("BIDI-MIXED-LTR-ISLAND", li == l15 && lb == li && xi < x15 && x15 < xb && !rtl_i, "x(iPhone)=%.0f x(15)=%.0f x(با)=%.0f", xi, x15, xb);
    /* contextual shaping: whole-word shaping must differ from shaping each letter alone (joining forms) */
    unsigned g_word[32]; int ng = bbsi_render_word_glyphs(r, 0, g_word, 32);
    bbsi_doc *iso = bbsi_doc_import_text("ق ی م ت", 0, 300, &e); bbsi_doc_group(iso, &o);
    bbsi_renderer *r2 = bbsi_render_new(FONTS, &e); bbsi_render_prepare(r2, iso, t, 540, 960, &e);
    unsigned g_iso[8]; int same = 0; int ni = 0;
    for (int i = 0; i < bbsi_render_word_count(r2) && i < 4; i++) { unsigned g[4]; if (bbsi_render_word_glyphs(r2, i, g, 4) > 0) g_iso[ni++] = g[0]; }
    for (int i = 0; i < ng && i < ni; i++) if (g_word[ng - 1 - i] == g_iso[i]) same++;
    CHECK("SHAPING-CONTEXTUAL-FORMS", ng == 4 && ni == 4 && same < 4, "word glyphs=%d isolated-equal=%d (connected letters use joining forms)", ng, same);
    bbsi_render_free(r2); bbsi_doc_free(iso);
    /* ZWNJ inside a word: one word, shaped as one cluster sequence with a non-joining break */
    bbsi_doc *z = bbsi_doc_import_text("می‌کنیم", 0, 300, &e); bbsi_doc_group(z, &o);
    bbsi_renderer *r3 = bbsi_render_new(FONTS, &e); bbsi_render_prepare(r3, z, t, 540, 960, &e);
    int zg = 0, zr = 0; bbsi_render_word_info(r3, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, &zg, &zr);
    CHECK("SHAPING-ZWNJ-ONE-WORD", bbsi_render_word_count(r3) == 1 && zr == 1 && zg >= 6, "glyphs=%d runs=%d", zg, zr);
    bbsi_render_free(r3); bbsi_doc_free(z);
    /* safe area */
    int sx0, sy0, sx1, sy1; bbsi_render_safe_area(r, &sx0, &sy0, &sx1, &sy1);
    int inside = 1; for (int i = 0; i < n; i++) { float x, y, w, h; bbsi_render_word_info(r, i, NULL, &x, &y, &w, &h, NULL, NULL, NULL, NULL, NULL); if (x - w / 2 < sx0 - 1 || x + w / 2 > sx1 + 1 || y < sy0 || y > sy1) inside = 0; }
    CHECK("LAYOUT-SAFE-AREA", inside, "safe=[%d,%d]-[%d,%d]", sx0, sy0, sx1, sy1);
    /* missing font => clean error */
    bbsi_tpl *tm = NULL; char j[2048];
    snprintf(j, sizeof j, TPL_MIN, ""); repl(j, sizeof j, "Vazirmatn-Bold.ttf", "NoSuchFont-X.ttf");
    tm = bbsi_tpl_parse(j, ".", &e);
    if (tm) { rc = bbsi_render_prepare(r, d, tm, 540, 960, &e); CHECK("RENDER-MISSING-FONT-ERROR", rc == BBSI_EMISSING, "%s", e.msg); bbsi_tpl_free(tm); }
    else CHECK("RENDER-MISSING-FONT-ERROR", 0, "template did not parse: %s", e.msg);
    /* exports */
    rc = bbsi_render_prepare(r, d, t, 540, 960, &e);
    char rep[4096]; int r1 = bbsi_export_srt(d, P(WORK, "t.srt")), r2b = bbsi_export_ass(d, t, 1080, 1920, P(WORK, "t.ass"), rep, sizeof rep), r3b = bbsi_export_txt(d, P(WORK, "t.txt"));
    char *srt = bb_read_file(P(WORK, "t.srt"), NULL);
    CHECK("EXPORT-SRT-TXT-ASS", !r1 && !r2b && !r3b && srt && strstr(srt, "00:00:00,200 --> "), "srt ok");
    CHECK("EXPORT-ASS-REPORTS-UNSUPPORTED", strstr(rep, "pop/scale") || strstr(rep, "phrase scale-in"), "report lines=%d", (int)(strchr(rep, '\n') ? 1 : 0));
    free(srt);
    free(f1.rgba); free(f2.rgba); bbsi_render_free(r); bbsi_tpl_free(t); bbsi_doc_free(d);
}

static void t_catalog(void) {
    bbsi_err e = {0};
    char src[1300], lib[1300], pk[1300]; snprintf(src, sizeof src, "%s", P(WORK, "cat_src")); snprintf(lib, sizeof lib, "%s", P(WORK, "cat_lib")); snprintf(pk, sizeof pk, "%s", P(WORK, "pkgs"));
    bb_rmtree(src); bb_rmtree(lib); bb_rmtree(pk);
    char a[1300], b[1300]; snprintf(a, sizeof a, "%s", P(pk, "viral")); bb_mkdirs(a);
    const char *files[] = {"template.json", "Vazirmatn-Black.ttf"};
    for (int i = 0; i < 2; i++) { char from[1300], to[1300]; snprintf(from, sizeof from, "%s/viral-bold/%s", TPLS, files[i]); snprintf(to, sizeof to, "%s/%s", a, files[i]); bb_copy_file(from, to); }
    int rc = bbsi_pkg_write_manifest(a, &e);
    CHECK("PKG-MANIFEST", rc == 0, "%s", e.msg);
    CHECK("PKG-VERIFY", bbsi_pkg_verify(a, &e) == 0, "%s", e.msg);
    /* tamper */
    snprintf(b, sizeof b, "%s/evil.dll", a); FILE *f = bb_fopen(b, "wb"); fputs("MZ", f); fclose(f);
    rc = bbsi_pkg_verify(a, &e);
    CHECK("PKG-REJECT-EXECUTABLE", rc == BBSI_EINTEGRITY, "%s", e.msg);
    remove(b);
    bbsi_cat *c = bbsi_cat_open("", lib, &e);
    rc = bbsi_cat_import_dir(c, a, &e);
    CHECK("CAT-IMPORT-OFFLINE", rc == 0, "%s", e.msg);
    char path[1300]; rc = bbsi_cat_installed_path(c, "bb.viral-bold", "1.0.0", path, sizeof path);
    CHECK("CAT-INSTALLED-PATH", rc == 0, "%s", path);
    /* immutability: same id/version, different content */
    char tj[1300]; snprintf(tj, sizeof tj, "%s/template.json", a); char *s = bb_read_file(tj, NULL);
    char *pos = strstr(s, "#FFE14D"); memcpy(pos, "#FF0000", 7); bb_write_file_atomic(tj, s, strlen(s)); free(s);
    bbsi_pkg_write_manifest(a, &e);
    rc = bbsi_cat_import_dir(c, a, &e);
    CHECK("CAT-IMMUTABLE-VERSION", rc == BBSI_EINTEGRITY && strstr(e.msg, "immutable"), "%s", e.msg);
    /* new version 1.1.0 -> update, then rollback */
    s = bb_read_file(tj, NULL); pos = strstr(s, "\"1.0.0\""); memcpy(pos, "\"1.1.0\"", 7); bb_write_file_atomic(tj, s, strlen(s)); free(s);
    bbsi_pkg_write_manifest(a, &e);
    rc = bbsi_cat_import_dir(c, a, &e);
    int act = bbsi_cat_activate(c, "bb.viral-bold", "1.1.0", &e);
    rc |= bbsi_cat_installed_path(c, "bb.viral-bold", "", path, sizeof path);
    CHECK("CAT-UPDATE", rc == 0 && act == 0 && strstr(path, "1.1.0"), "%s", path);
    act = bbsi_cat_activate(c, "bb.viral-bold", "1.0.0", &e); bbsi_cat_installed_path(c, "bb.viral-bold", "", path, sizeof path);
    CHECK("CAT-ROLLBACK", act == 0 && strstr(path, "1.0.0"), "%s", path);
    rc = bbsi_cat_installed_path(c, "bb.viral-bold", "1.1.0", path, sizeof path);
    CHECK("CAT-PINNED-OLD-VERSION-KEPT", rc == 0, "both versions remain installed");
    rc = bbsi_cat_installed_path(c, "bb.viral-bold", "2.0.0", path, sizeof path);
    CHECK("CAT-MISSING-VERSION", rc == BBSI_EMISSING, "pinned version absent -> explicit error");
    /* tampered installed file is detected on activation */
    char inst[1300]; snprintf(inst, sizeof inst, "%s/bb.viral-bold/1.1.0/template.json", lib); s = bb_read_file(inst, NULL); s[10] = s[10] == 'x' ? 'y' : 'x'; bb_write_file_atomic(inst, s, strlen(s)); free(s);
    rc = bbsi_cat_activate(c, "bb.viral-bold", "1.1.0", &e);
    CHECK("CAT-TAMPER-DETECTED", rc == BBSI_EINTEGRITY, "%s", e.msg);
    bbsi_cat_favorite(c, "bb.viral-bold", 1, &e);
    char ids[8][96], vers[8][24]; int n = bbsi_cat_list_installed(c, ids, vers, 8);
    CHECK("CAT-LIST-INSTALLED", n == 2, "n=%d", n);
    bbsi_cat_free(c);
}

/* Phase 01R-D continuation: worker snapshots / stale semantic results / overrides (Lab threading contract) */
static void t_semantic_merge(void) {
    bbsi_err e = {0}; bbsi_analysis_opts o; bbsi_analysis_defaults(&o);
    bbsi_doc *live = bbsi_doc_import_asr_json(ASR, "fixture.mp4", &e);
    bbsi_doc_set_highlight(live, "w000002", 1, &e);     /* user override before analysis */
    char *before = bbsi_doc_text(live, 0); int64_t s5 = live->w[5].start_us, e5 = live->w[5].end_us;
    bbsi_doc *snap = bbsi_doc_clone(live, &e);
    CHECK("SNAP-CLONE-IDENTICAL", snap && !strcmp(snap->document_id, live->document_id) && snap->nw == live->nw, "%s", e.msg);
    bbsi_doc_analyze(snap, &o, &e);                        /* worker side */
    int m = 0, st = 0; int rc = bbsi_doc_merge_semantic(live, snap, &o, &m, &st, &e);
    char *after = bbsi_doc_text(live, 0);
    CHECK("SEM-MERGE-SNAPSHOT", rc == 0 && m == 14 && st == 0 && live->w[3].semantic >= 0, "merged=%d stale=%d", m, st);
    CHECK("SEM-NEVER-CHANGES-WORDS-OR-TIMES", !strcmp(before, after) && live->w[5].start_us == s5 && live->w[5].end_us == e5, "text and timestamps identical");
    CHECK("SEM-OVERRIDE-KEPT-AFTER-MERGE", live->w[1].ov_highlight == 1 && live->w[1].highlight == 1, "ov=%d hl=%d", live->w[1].ov_highlight, live->w[1].highlight);
    free(before); free(after); bbsi_doc_free(snap);
    /* edit while a (second) analysis is running: the edited word's score is stale, the rest merge */
    snap = bbsi_doc_clone(live, &e); bbsi_doc_analyze(snap, &o, &e);
    bbsi_doc_replace(live, "w000004", "دقیقاً", &e); bbsi_doc_delete(live, "w000006", &e);
    rc = bbsi_doc_merge_semantic(live, snap, &o, &m, &st, &e);
    int j4 = bbsi_doc_find(live, "w000004");
    CHECK("SEM-STALE-AFTER-EDIT", rc == 0 && st == 2 && m == 12 && live->w[j4].semantic < 0, "merged=%d stale=%d edited.semantic=%.2f", m, st, live->w[j4].semantic);
    bbsi_doc_free(snap);
    /* the document was replaced (new import) while analysis ran: result discarded */
    snap = bbsi_doc_clone(live, &e); bbsi_doc_analyze(snap, &o, &e);
    bbsi_doc *other = bbsi_doc_import_text("قیمت این گوشی فقط ۱۲ میلیون تومان است", 0, 300000, &e);
    rc = bbsi_doc_merge_semantic(other, snap, &o, &m, &st, &e);
    CHECK("SEM-REPLACED-DOC-DISCARDED", rc == BBSI_EINTEGRITY && m == 0 && other->w[0].semantic < 0, "%s", e.msg);
    /* recompute with overrides: emphasis override survives a fresh analysis */
    live->w[2].ov_emphasis = 0.05; bbsi_doc_analyze(live, &o, &e);
    CHECK("SEM-RECOMPUTE-KEEPS-OVERRIDES", live->w[2].emphasis == 0.05 && live->w[1].highlight == 1, "emph=%.2f", live->w[2].emphasis);
    bbsi_doc_free(snap); bbsi_doc_free(other); bbsi_doc_free(live);
}

/* Phase 01R-D continuation: hostile / malformed inputs are rejected without crashing */
static void t_input_validation(void) {
    bbsi_err e = {0}; char j[8192]; bbsi_tpl *t;
    snprintf(j, sizeof j, TPL_MIN, ""); repl(j, sizeof j, "Vazirmatn-Bold.ttf", "../../Windows/evil.ttf");
    t = bbsi_tpl_parse(j, ".", &e); CHECK("VAL-TPL-FONT-TRAVERSAL", !t, "%s", e.msg);
    snprintf(j, sizeof j, TPL_MIN, ""); repl(j, sizeof j, "Vazirmatn-Bold.ttf", "C:evil.ttf");
    t = bbsi_tpl_parse(j, ".", &e); CHECK("VAL-TPL-FONT-DRIVE-PATH", !t, "%s", e.msg);
    snprintf(j, sizeof j, TPL_MIN, ",\"previews\":{\"image\":\"/etc/passwd\"}");
    t = bbsi_tpl_parse(j, ".", &e); CHECK("VAL-TPL-PREVIEW-ABSOLUTE", !t, "%s", e.msg);
    snprintf(j, sizeof j, TPL_MIN, ",\"typography\":{\"size\":1e400}");
    t = bbsi_tpl_parse(j, ".", &e); CHECK("VAL-TPL-NUMERIC-OVERFLOW", !t, "%s", e.msg);
    t = bbsi_tpl_parse("{\"schema\":\"blueberry.template/1\",\"id\":", ".", &e); CHECK("VAL-TPL-MALFORMED-JSON", !t, "%s", e.msg);
    { size_t n = 300 * 1024; char *big = (char *)malloc(n + 1); memset(big, ' ', n); big[0] = '{'; big[n - 1] = '}'; big[n] = 0;
      t = bbsi_tpl_parse(big, ".", &e); CHECK("VAL-TPL-OVERSIZED", !t && e.code == BBSI_ELIMIT, "%s", e.msg); free(big); }
    /* parameter bindings into animation tracks (renderer 0.2.0): existing track + whitelisted field only */
    snprintf(j, sizeof j, TPL_MIN, ",\"params\":[{\"id\":\"d\",\"type\":\"number\",\"default\":300,\"min\":50,\"max\":900,\"label\":{\"fa\":\"م\",\"en\":\"D\"},\"bind\":[{\"path\":\"animation.0.duration_ms\"}]}]");
    t = bbsi_tpl_parse(j, ".", &e); CHECK("TPL-BIND-ANIMATION-FIELD", t != NULL && strstr(bbsi_tpl_json(t), "\"duration_ms\":300"), "%s", t ? "bound" : e.msg); bbsi_tpl_free(t);
    snprintf(j, sizeof j, TPL_MIN, ",\"params\":[{\"id\":\"d\",\"type\":\"color\",\"default\":\"#FFFFFF\",\"label\":{\"fa\":\"م\",\"en\":\"D\"},\"bind\":[{\"path\":\"animation.5.color_to\"}]}]");
    t = bbsi_tpl_parse(j, ".", &e); CHECK("VAL-TPL-BIND-BAD-TRACK-INDEX", !t, "%s", e.msg);
    snprintf(j, sizeof j, TPL_MIN, ",\"params\":[{\"id\":\"d\",\"type\":\"choice\",\"default\":\"explode\",\"choices\":[\"explode\"],\"label\":{\"fa\":\"م\",\"en\":\"D\"},\"bind\":[{\"path\":\"animation.0.primitive\"}]}]");
    t = bbsi_tpl_parse(j, ".", &e); CHECK("VAL-TPL-BIND-PRIMITIVE-FORBIDDEN", !t, "%s", e.msg);
    snprintf(j, sizeof j, TPL_MIN, ",\"assets\":[{\"file\":\"sticker.png\"}]");
    t = bbsi_tpl_parse(j, WORK, &e); CHECK("VAL-TPL-MISSING-ASSET", !t && strstr(e.msg, "missing"), "%s", e.msg);
    snprintf(j, sizeof j, TPL_MIN, ",\"assets\":[{\"file\":\"run.exe\"}]");
    t = bbsi_tpl_parse(j, WORK, &e); CHECK("VAL-TPL-ASSET-EXECUTABLE", !t, "%s", e.msg);
    snprintf(j, sizeof j, TPL_MIN, ""); repl(j, sizeof j, "Vazirmatn-Bold.ttf", "NoSuchFont-Bold.ttf");
    t = bbsi_tpl_parse(j, WORK, &e);
    { bbsi_renderer *rr = bbsi_render_new(FONTS, &e); bbsi_doc *dd = bbsi_doc_import_asr_json(ASR, "f.mp4", &e); int rc2 = t ? bbsi_render_prepare(rr, dd, t, 360, 640, &e) : -1;
      CHECK("VAL-TPL-MISSING-FONT", t && rc2 == BBSI_EMISSING, "%s", e.msg); bbsi_render_free(rr); bbsi_doc_free(dd); bbsi_tpl_free(t); }
    /* Persian digit display must not touch digits inside Latin terms (MP4, 1080p) but converts standalone numbers */
    { bbsi_doc *dd = bbsi_doc_import_text("فرمت MP4 با کیفیت 1080p و ۲ ساعت 3 دقیقه", 0, 300000, &e);
      bbsi_tpl *tp = NULL, *tk = NULL;
      snprintf(j, sizeof j, TPL_MIN, ",\"typography\":{\"digits\":\"persian\"}"); tp = bbsi_tpl_parse(j, ".", &e);
      snprintf(j, sizeof j, TPL_MIN, ",\"typography\":{\"digits\":\"keep\"}"); tk = bbsi_tpl_parse(j, ".", &e);
      bbsi_renderer *rp = bbsi_render_new(FONTS, &e), *rk = bbsi_render_new(FONTS, &e);
      int ok = tp && tk && !bbsi_render_prepare(rp, dd, tp, 540, 960, &e) && !bbsi_render_prepare(rk, dd, tk, 540, 960, &e);
      int same_latin = 0, changed_num = 0;
      for (int i = 0; ok && i < bbsi_render_word_count(rp); i++) { int di; float x, y, w, h; int ln, ph, rtl, gl, runs; bbsi_render_word_info(rp, i, &di, &x, &y, &w, &h, &ln, &ph, &rtl, &gl, &runs);
          unsigned ga[64], gb[64]; int na = bbsi_render_word_glyphs(rp, i, ga, 64), nb = bbsi_render_word_glyphs(rk, i, gb, 64);
          int eq = na == nb && !memcmp(ga, gb, sizeof(unsigned) * (size_t)(na > 0 ? na : 0));
          if ((!strcmp(dd->w[di].text, "MP4") || !strcmp(dd->w[di].text, "1080p")) && eq) same_latin++;
          if (!strcmp(dd->w[di].text, "3") && !eq) changed_num = 1; }
      CHECK("TYPO-DIGITS-LATIN-TERMS-KEPT", ok && same_latin == 2 && changed_num, "latin terms unchanged=%d/2, standalone 3 -> Persian digit=%d", same_latin, changed_num);
      bbsi_render_free(rp); bbsi_render_free(rk); bbsi_tpl_free(tp); bbsi_tpl_free(tk); bbsi_doc_free(dd); }
    /* caption documents */
    bbsi_doc *d = bbsi_doc_import_asr_json(ASR, "f.mp4", &e); char *s = bbsi_doc_serialize(d); bbsi_doc_free(d);
    char *m1 = (char *)malloc(strlen(s) + 64); m1[0] = 0; strcpy(m1, s); repl(m1, strlen(s) + 64, "\"w000002\"", "\"w000001\"");
    d = bbsi_doc_parse(m1, &e); CHECK("VAL-DOC-DUPLICATE-ID", !d && strstr(e.msg, "duplicate"), "%s", e.msg); bbsi_doc_free(d);
    d = bbsi_doc_parse("{\"schema\":\"blueberry.caption/1\",\"words\":[{", &e); CHECK("VAL-DOC-MALFORMED-JSON", !d, "%s", e.msg);
    { char *w = strstr(s, "\"width\":"); char *q = w ? w + 8 : NULL; while (q && (*q == ' ' || *q == '\t')) q++; char *ds = q; while (q && *q >= '0' && *q <= '9') q++;
      if (w) { size_t pre = (size_t)(ds - s); memcpy(m1, s, pre); strcpy(m1 + pre, "999999"); strcat(m1, q); }
      d = w ? bbsi_doc_parse(m1, &e) : NULL;
      CHECK("VAL-DOC-INVALID-DIMENSIONS", w && !d && e.code == BBSI_ELIMIT, "%s", w ? e.msg : "no width field"); bbsi_doc_free(d); }
    free(m1); free(s);
    /* masks */
    const char *mp = P(WORK, "bad_mask.pgm"); FILE *f = bb_fopen(mp, "wb"); fprintf(f, "P5 70000 70000 255\n"); fclose(f);
    int mw, mh; uint8_t *mk = bbsi_pgm_read(mp, &mw, &mh, &e); CHECK("VAL-MASK-OVERSIZED", !mk && e.code == BBSI_ELIMIT, "%s", e.msg);
    f = bb_fopen(mp, "wb"); fprintf(f, "P5 64 64 255\n"); fputs("short", f); fclose(f);
    mk = bbsi_pgm_read(mp, &mw, &mh, &e); CHECK("VAL-MASK-TRUNCATED", !mk, "%s", e.msg);
    f = bb_fopen(mp, "wb"); fprintf(f, "P5 -4 2147483647 255\n"); fclose(f);
    mk = bbsi_pgm_read(mp, &mw, &mh, &e); CHECK("VAL-MASK-INT-OVERFLOW", !mk, "%s", e.msg);
}

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: bbsi_tests FONTS TEMPLATES WORK\n"); return 99; }
    FONTS = argv[1]; TPLS = argv[2]; WORK = argv[3]; bb_mkdirs(WORK);
    t_doc(); t_template(); t_render(); t_catalog(); t_semantic_merge(); t_input_validation();
    printf("SUMMARY %d passed, %d failed\n", g_pass, g_fail);
    return g_fail;
}
