/* PH06-SS-I04 — Subtitle Studio consumer conformance to the ADMITTED shared transcript contract (PR #115 executable
 * e76354bfa2bb93b651224072f1a025902db294aa, records 9703abf2; owner decision Issue #79 comment 7618496309). Consumes
 * contracts/v1/fixtures/transcript/{jcs,store,cases,projects}.json of e76354bf VERBATIM
 * (tests/subtitle_studio/fixtures/transcript_pr115/, git blob ids in GIT_BLOBS, checked against PR #115 by the workflow)
 * and runs the PRODUCT implementation (src/ui/bb_ss_tref.c):
 *   J*  every jcs.json vector: exact JCS text, SHA-256, and the non-canonical digest never equal
 *   S*  every store.json row: computed revision_sha256, body_sha256, jcs_bytes; a row flagged tampered stores a digest
 *       that differs from the recomputed one, every other row stores exactly the recomputed one
 *   C*  every cases.json case against the store its store_view selects (R14 sees exactly that store): status, reason AND
 *       rule (R0a..R14, the first failing check); accepted: transcript_sha256, words, segments, range (= committed
 *       extent), reassembled body (canonically equal), confidence {unknown, low, threshold} and provenance
 *       (word_timing, engine, scope, extent, part count) of section 4a
 *   P*  every projects.json body: schema verdict (valid / invalid); valid ones verify against store.json
 *   E*  every edit_cases outcome on the verified ok_three_parts transcript; edits_ok applied in memory
 * One CASE line per fixture item; the count is the fixture count (no repeats).
 * usage: ss_tref_conformance FIXTURE_DIR */
#include "bb_ss_tref.h"
#include "bbf/bbf_core.h"
#include "bbf/bbf_platform.h"
#include "../../src/core/bbf_jcs.h"
#include <cJSON.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_pass, g_fail;
static void rep(const char *id, int ok, const char *fmt, ...) {
    char b[600]; va_list ap;
    va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    printf("CASE %s %s %s\n", id, ok ? "PASS" : "FAIL", b);
    if (ok) g_pass++; else g_fail++;
}
static cJSON *load(const char *dir, const char *name) {
    char p[1200], *t = NULL; size_t n = 0; cJSON *o;
    snprintf(p, sizeof p, "%s/%s", dir, name);
    if (bbf_read_file(p, &t, &n) != BBF_OK) { fprintf(stderr, "cannot read %s\n", p); exit(2); }
    o = cJSON_ParseWithLength(t, n);
    bbf_free(t);
    if (!o) { fprintf(stderr, "cannot parse %s\n", p); exit(2); }
    return o;
}
static const char *js(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : NULL; }
static int streq(const char *a, const char *b) { return (!a && !b) || (a && b && !strcmp(a, b)); }
static const char *status_name(int st) { static char b[32]; snprintf(b, sizeof b, "%s", bbf_status_name(st)); return b; }

static cJSON *g_rows;   /* store.json rows */
/* a row is visible when the case's store_view ([[document_id, rev], ...]) names it */
static int in_view(const cJSON *view, const char *doc, long long rev) {
    const cJSON *x;
    cJSON_ArrayForEach(x, view) if (streq(cJSON_GetArrayItem(x, 0)->valuestring, doc) && (long long)cJSON_GetArrayItem(x, 1)->valuedouble == rev) return 1;
    return 0;
}
static char *store_get(void *user, const char *doc, long long rev) {
    const cJSON *r, *view = (const cJSON *)user;
    cJSON_ArrayForEach(r, g_rows) {
        if (streq(js(r, "document_id"), doc) && (long long)cJSON_GetObjectItemCaseSensitive(r, "rev")->valuedouble == rev && in_view(view, doc, rev)) {
            cJSON *o = cJSON_CreateObject(); char *t, *c;
            cJSON_AddStringToObject(o, "sha256", js(r, "sha256"));
            cJSON_AddItemToObject(o, "data", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(r, "data"), 1));
            t = cJSON_PrintUnformatted(o); cJSON_Delete(o);
            c = (char *)malloc(strlen(t) + 1); memcpy(c, t, strlen(t) + 1); cJSON_free(t);
            return c;
        }
    }
    return NULL;
}
/* R14 enumeration over the case's store: revision-1 transcript documents of (content_id, transcript_id) */
static char *store_list(void *user, const char *cid, const char *tid) {
    const cJSON *r, *view = (const cJSON *)user; cJSON *a = cJSON_CreateArray(); char *t, *c;
    cJSON_ArrayForEach(r, g_rows) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(r, "data"), *b = cJSON_GetObjectItemCaseSensitive(d, "body");
        if ((long long)cJSON_GetObjectItemCaseSensitive(r, "rev")->valuedouble != 1 || !in_view(view, js(r, "document_id"), 1)) continue;
        if (!streq(js(d, "doc_kind"), "transcript") || !streq(js(d, "schema"), "blueberry.transcript.v1") || !cid || !tid || !streq(js(d, "content_id"), cid) || !streq(js(b, "transcript_id"), tid)) continue;
        cJSON_AddItemToArray(a, cJSON_CreateString(js(r, "document_id")));
    }
    t = cJSON_PrintUnformatted(a); cJSON_Delete(a);
    c = (char *)malloc(strlen(t) + 1); memcpy(c, t, strlen(t) + 1); cJSON_free(t);
    return c;
}
static int jcs_equal_cjson(const cJSON *a, const cJSON *b) {
    char *x = cJSON_PrintUnformatted(a), *y = cJSON_PrintUnformatted(b), s1[65], s2[65]; int eq;
    eq = x && y && bb_ss_jcs_member(x, NULL, s1, NULL) == BBF_OK && bb_ss_jcs_member(y, NULL, s2, NULL) == BBF_OK && !strcmp(s1, s2);
    cJSON_free(x); cJSON_free(y);
    return eq;
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : "tests/subtitle_studio/fixtures/transcript_pr115";
    cJSON *jcs = load(dir, "jcs.json"), *store = load(dir, "store.json"), *cases = load(dir, "cases.json"), *projects = load(dir, "projects.json");
    const cJSON *v, *ok_view = NULL; char id[96]; size_t snap = (size_t)cJSON_GetObjectItemCaseSensitive(cases, "snapshot_max_bytes")->valuedouble;
    cJSON *whole3 = NULL;
    cJSON_ArrayForEach(v, cJSON_GetObjectItemCaseSensitive(cases, "cases")) if (streq(js(v, "name"), "ok_three_parts")) ok_view = cJSON_GetObjectItemCaseSensitive(v, "store_view");
    g_rows = cJSON_GetObjectItemCaseSensitive(store, "rows");
    /* J: RFC 8785 vectors */
    cJSON_ArrayForEach(v, cJSON_GetObjectItemCaseSensitive(jcs, "vectors")) {
        const char *in = js(v, "input"); char sha[65] = ""; bbf_error e; bj_doc *d; char *t = NULL; int ok;
        memset(&e, 0, sizeof e);
        d = bj_parse(in, strlen(in), 64, &e);
        if (d) t = bbf_jcs_text(bj_root(d));
        bb_ss_jcs_member(in, NULL, sha, NULL);
        ok = t && streq(t, js(v, "jcs")) && streq(sha, js(v, "sha256")) && !streq(sha, js(v, "noncanonical_sha256"));
        snprintf(id, sizeof id, "J.%s", js(v, "name"));
        rep(id, ok, "jcs %s sha %s", t && streq(t, js(v, "jcs")) ? "exact" : "DIFFERS", sha);
        bbf_free(t); bj_free(d);
    }
    /* S: stored rows and computed digests */
    cJSON_ArrayForEach(v, g_rows) {
        const cJSON *c = cJSON_GetObjectItemCaseSensitive(v, "computed"); char *t = cJSON_PrintUnformatted(cJSON_GetObjectItemCaseSensitive(v, "data")), rs[65], bs[65]; size_t n = 0; int ok;
        bb_ss_jcs_member(t, NULL, rs, &n);
        bb_ss_jcs_member(t, "body", bs, NULL);
        ok = streq(rs, js(c, "revision_sha256")) && streq(bs, js(c, "body_sha256")) && (double)n == cJSON_GetObjectItemCaseSensitive(c, "jcs_bytes")->valuedouble && strcmp(rs, bs) &&
             (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(v, "tampered")) ? !streq(js(v, "sha256"), rs) : streq(js(v, "sha256"), rs));
        snprintf(id, sizeof id, "S.%s@%d", js(v, "document_id"), (int)cJSON_GetObjectItemCaseSensitive(v, "rev")->valuedouble);
        rep(id, ok, "revision %s body %s bytes %lu; stored digest %s", rs, bs, (unsigned long)n, streq(rs, js(v, "sha256")) ? "equal" : "tampered row");
        cJSON_free(t);
    }
    /* C: verification cases (status AND reason, normative order) */
    cJSON_ArrayForEach(v, cJSON_GetObjectItemCaseSensitive(cases, "cases")) {
        const cJSON *ex = cJSON_GetObjectItemCaseSensitive(v, "expect"), *view = cJSON_GetObjectItemCaseSensitive(v, "store_view"); bb_ss_tref_result r; cJSON *whole = NULL; int st, ok;
        const char *want_reason = js(ex, "reason"), *want_rule = js(ex, "rule");
        st = bb_ss_tref_verify(cJSON_GetObjectItemCaseSensitive(v, "transcript_ref"), js(v, "project_content_id"), snap, store_get, store_list, (void *)view, &whole, &r);
        ok = cJSON_IsArray(view) && streq(status_name(st), js(ex, "status")) && (want_reason ? streq(r.reason, want_reason) : r.reason[0] == 0) &&
             (want_rule ? streq(r.rule, want_rule) : r.rule[0] == 0);
        if (ok && st == BBF_OK) {
            const cJSON *rg = cJSON_GetObjectItemCaseSensitive(ex, "range_us");
            ok = streq(r.transcript_sha256, js(ex, "transcript_sha256")) && r.nwords == (int)cJSON_GetObjectItemCaseSensitive(ex, "words")->valuedouble &&
                 r.nsegments == (int)cJSON_GetObjectItemCaseSensitive(ex, "segments")->valuedouble &&
                 (cJSON_IsNull(rg) ? r.range_start_us < 0 : (r.range_start_us == (long long)cJSON_GetObjectItemCaseSensitive(rg, "start_us")->valuedouble &&
                                                              r.range_end_us == (long long)cJSON_GetObjectItemCaseSensitive(rg, "end_us")->valuedouble)) &&
                 (!cJSON_GetObjectItemCaseSensitive(ex, "reassembled") || jcs_equal_cjson(whole, cJSON_GetObjectItemCaseSensitive(ex, "reassembled")));
            if (ok) {   /* section 4a: P1 unknown confidence, P2 timing provenance, P3 complete-set provenance */
                const cJSON *cf = cJSON_GetObjectItemCaseSensitive(ex, "confidence"), *pv = cJSON_GetObjectItemCaseSensitive(ex, "provenance"), *ext = cJSON_GetObjectItemCaseSensitive(pv, "extent_us");
                ok = cf && pv && r.conf_unknown == (int)cJSON_GetObjectItemCaseSensitive(cf, "unknown")->valuedouble && r.conf_low == (int)cJSON_GetObjectItemCaseSensitive(cf, "low")->valuedouble &&
                     r.low_threshold == cJSON_GetObjectItemCaseSensitive(cf, "threshold")->valuedouble && streq(r.word_timing, js(pv, "word_timing")) &&
                     streq(js(cJSON_GetObjectItemCaseSensitive(whole, "engine"), "word_timing"), js(pv, "word_timing")) &&
                     jcs_equal_cjson(cJSON_GetObjectItemCaseSensitive(whole, "engine"), cJSON_GetObjectItemCaseSensitive(pv, "engine")) &&
                     streq(r.scope, js(pv, "scope")) && r.part_count == (int)cJSON_GetObjectItemCaseSensitive(pv, "part_count")->valuedouble &&
                     (cJSON_IsNull(ext) ? r.extent_start_us < 0 : (r.extent_start_us == (long long)cJSON_GetObjectItemCaseSensitive(ext, "start_us")->valuedouble &&
                                                                  r.extent_end_us == (long long)cJSON_GetObjectItemCaseSensitive(ext, "end_us")->valuedouble));
            }
        }
        snprintf(id, sizeof id, "C.%s", js(v, "name"));
        rep(id, ok, "%s %s %s (want %s %s %s) %s", status_name(st), r.reason[0] ? r.reason : "-", r.rule[0] ? r.rule : "-", js(ex, "status"), want_reason ? want_reason : "-",
            want_rule ? want_rule : "-", r.detail);
        if (st == BBF_OK && streq(js(v, "name"), "ok_three_parts")) whole3 = whole; else cJSON_Delete(whole);
    }
    /* P: project bodies */
    cJSON_ArrayForEach(v, cJSON_GetObjectItemCaseSensitive(projects, "projects")) {
        const cJSON *b = cJSON_GetObjectItemCaseSensitive(v, "body"); char why[200]; int st = bb_ss_project_check(b, why, sizeof why), valid = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(v, "valid")), ok;
        bb_ss_tref_result r; memset(&r, 0, sizeof r);
        ok = valid ? st == BBF_OK : st != BBF_OK;
        if (ok && valid) {
            cJSON *w = NULL; char reason[40];
            ok = bb_ss_tref_verify(cJSON_GetObjectItemCaseSensitive(b, "transcript_ref"), js(b, "content_id"), snap, store_get, store_list, (void *)ok_view, &w, &r) == BBF_OK &&
                 bb_ss_tref_check_edits(cJSON_GetObjectItemCaseSensitive(b, "edits"), w, reason, NULL, 0) == BBF_OK;
            cJSON_Delete(w);
        }
        snprintf(id, sizeof id, "P.%s", js(v, "name"));
        rep(id, ok, "%s: %s%s", valid ? "valid" : "invalid", st == BBF_OK ? "accepted" : "refused ", st == BBF_OK ? "" : why);
    }
    /* E: edits on the verified three-part transcript */
    cJSON_ArrayForEach(v, cJSON_GetObjectItemCaseSensitive(projects, "edit_cases")) {
        const cJSON *ex = cJSON_GetObjectItemCaseSensitive(v, "expect"); char reason[40], det[120]; int st, ok;
        st = whole3 ? bb_ss_tref_check_edits(cJSON_GetObjectItemCaseSensitive(v, "edits"), whole3, reason, det, sizeof det) : BBF_E_STATE;
        ok = whole3 && streq(status_name(st), js(ex, "status")) && (js(ex, "reason") ? streq(reason, js(ex, "reason")) : reason[0] == 0);
        if (ok && st == BBF_OK) {   /* applied in memory: the source transcript is not changed, the edited copy is */
            cJSON *c = cJSON_Duplicate(whole3, 1); const cJSON *e; int n0 = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(c, "words")), dels = 0;
            cJSON_ArrayForEach(e, cJSON_GetObjectItemCaseSensitive(v, "edits")) dels += cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(e, "deleted"));
            ok = bb_ss_tref_apply_edits(c, cJSON_GetObjectItemCaseSensitive(v, "edits")) == BBF_OK && cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(c, "words")) == n0 - dels;
            if (ok) { cJSON *back = NULL; ok = bb_ss_tref_diff(whole3, c, &back) == BBF_OK && cJSON_GetArraySize(back) == cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(v, "edits")); cJSON_Delete(back); }
            cJSON_Delete(c);
        }
        snprintf(id, sizeof id, "E.%s", js(v, "name"));
        rep(id, ok, "%s %s %s", status_name(st), reason[0] ? reason : "-", det);
    }
    {   /* the fixture counts are the published set: a missing case is a failure, never a smaller pass */
        int nc = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(cases, "cases")), nr = cJSON_GetArraySize(g_rows);
        rep("N.fixture_counts", nc == 63 && nr == 29, "cases %d (63) rows %d (29)", nc, nr); }
    cJSON_Delete(whole3);
    cJSON_Delete(jcs); cJSON_Delete(store); cJSON_Delete(cases); cJSON_Delete(projects);
    printf("ss_tref_conformance: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
