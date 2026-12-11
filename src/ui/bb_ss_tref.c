/* PH06-SS-I04 — transcript_ref verification / reassembly / summary / edits (consumer side). See bb_ss_tref.h.
 * Mirrors tools/contracts/transcript_ref.py (PR #115 executable e76354bf, admitted) check by check; rule ids in the
 * comments and in bb_ss_tref_result.rule are TRANSCRIPT_REF.md section 3. */
#include "bb_ss_tref.h"
#include "bbf/bbf_core.h"
#include "bbf/bbf_crypto.h"
#include "../core/bbf_jcs.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const SAME[] = { "transcript_id", "content_id", "language", "direction", "engine", "low_confidence_threshold", "created_at", NULL };
static const char *const SAME_SOURCE[] = { "asset_id", "asset_sha256", "audio_stream", NULL };

static const char *js(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : NULL; }
static int streq(const char *a, const char *b) { return a && b && !strcmp(a, b); }
static long long ll(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(v) ? (long long)v->valuedouble : 0; }
static int is_int(const cJSON *v, long long want) { return cJSON_IsNumber(v) && v->valuedouble == (double)want; }

#if defined(__GNUC__)
__attribute__((format(printf, 5, 6)))
#endif
static int refuse(bb_ss_tref_result *r, int st, const char *reason, const char *rule, const char *fmt, ...) {
    va_list ap;
    r->status = st;
    snprintf(r->reason, sizeof r->reason, "%s", reason);
    snprintf(r->rule, sizeof r->rule, "%s", rule);
    va_start(ap, fmt); vsnprintf(r->detail, sizeof r->detail, fmt, ap); va_end(ap);
    return st;
}

/* canonical text of a strict-reader value (NULL value = "null", Python's canonical(None)) */
static char *canon(const bj_val *v) {
    char *t, *r; size_t n;
    if (!v) { r = (char *)malloc(5); if (r) memcpy(r, "null", 5); return r; }
    t = bbf_jcs_text(v);
    if (!t) return NULL;
    n = strlen(t) + 1; r = (char *)malloc(n);
    if (r) memcpy(r, t, n);
    bbf_free(t);
    return r;
}
static int canon_eq(const bj_val *a, const bj_val *b) {
    char *x = canon(a), *y = canon(b); int eq = x && y && !strcmp(x, y);
    free(x); free(y);
    return eq;
}
static int sha_of(const bj_val *v, char out[65], size_t *len) {
    char *t;
    out[0] = 0;
    if (!v) return BBF_E_FORMAT;
    t = bbf_jcs_text(v);
    if (!t) return BBF_E_FORMAT;
    if (len) *len = strlen(t);
    bbf_sha256_hex(t, strlen(t), out);
    bbf_free(t);
    return BBF_OK;
}

int bb_ss_jcs_sha_text(const char *json, size_t len, char out[65]) { return bb_ss_jcs_member(json, NULL, out, NULL); (void)len; }
int bb_ss_jcs_member(const char *json, const char *member, char out_sha[65], size_t *out_len) {
    bbf_error e; bj_doc *d; const bj_val *v; int st;
    out_sha[0] = 0;
    if (!json) return BBF_E_ARG;
    memset(&e, 0, sizeof e);
    d = bj_parse(json, strlen(json), 64, &e);
    if (!d) return BBF_E_FORMAT;
    v = member ? bj_get(bj_root(d), member) : bj_root(d);
    st = sha_of(v, out_sha, out_len);
    bj_free(d);
    return st;
}

typedef struct part_row {
    char *text;              /* the stored row text (owned); bj and cJSON views below reference / mirror it */
    bj_doc *bj;
    cJSON *row;
} part_row;
static void row_free(part_row *p) { if (p->bj) bj_free(p->bj); cJSON_Delete(p->row); free(p->text); memset(p, 0, sizeof *p); }

/* JSON integer test (the reference's _is_int: an integral number, never a bool) */
static int is_integer(const cJSON *v) { return cJSON_IsNumber(v) && v->valuedouble == (double)(long long)v->valuedouble; }
static int range_ok(const cJSON *r) {
    const cJSON *a = cJSON_GetObjectItemCaseSensitive(r, "start_us"), *b = cJSON_GetObjectItemCaseSensitive(r, "end_us");
    return cJSON_IsObject(r) && cJSON_GetArraySize(r) == 2 && is_integer(a) && is_integer(b) && a->valuedouble >= 0 && a->valuedouble < b->valuedouble;
}
int bb_ss_tref_commitment_ok(const cJSON *c) {
    const cJSON *sc = cJSON_GetObjectItemCaseSensitive(c, "scope"), *e = cJSON_GetObjectItemCaseSensitive(c, "extent_us"), *pc = cJSON_GetObjectItemCaseSensitive(c, "part_count");
    if (!cJSON_IsObject(c) || cJSON_GetArraySize(c) != 3 || !sc || !e || !pc) return 0;
    if (!cJSON_IsString(sc) || (strcmp(sc->valuestring, "whole_source") && strcmp(sc->valuestring, "requested_range"))) return 0;
    if (!is_integer(pc) || pc->valuedouble < 1 || pc->valuedouble > BB_SS_TREF_MAX_PARTS) return 0;
    if (cJSON_IsNull(e)) return 1;
    if (!range_ok(e)) return 0;
    return strcmp(sc->valuestring, "whole_source") || ll(e, "start_us") == 0;
}

int bb_ss_tref_verify(const cJSON *ref, const char *project_content_id, size_t snap_max, bb_ss_tref_get_fn get, bb_ss_tref_list_fn list,
                      void *user, cJSON **out_whole, bb_ss_tref_result *r) {
    const cJSON *parts = cJSON_GetObjectItemCaseSensitive(ref, "parts"), *p, *com = cJSON_GetObjectItemCaseSensitive(ref, "commitment");
    part_row rows[BB_SS_TREF_MAX_PARTS];
    int n, i, j, st = BBF_OK;
    const char *ref_cid = js(ref, "content_id"), *ref_tid = js(ref, "transcript_id");
    memset(r, 0, sizeof *r);
    memset(rows, 0, sizeof rows);
    r->range_start_us = r->range_end_us = r->extent_start_us = r->extent_end_us = -1;
    if (out_whole) *out_whole = NULL;
    if (!get || !list) return refuse(r, BBF_E_ARG, "reader", "", "the store cannot be read and enumerated");
    /* R0a..R0d: the reference itself, no store access */
    if (!streq(js(ref, "digest_basis"), BB_SS_TREF_BASIS)) return refuse(r, BBF_E_FORMAT, "digest_basis", "R0a", "digest_basis is not %s", BB_SS_TREF_BASIS);
    n = cJSON_IsArray(parts) ? cJSON_GetArraySize(parts) : -1;
    if (n < 1 || n > BB_SS_TREF_MAX_PARTS) return refuse(r, BBF_E_FORMAT, "part_count", "R0b", "%d parts (1..%d)", n, BB_SS_TREF_MAX_PARTS);
    if (!bb_ss_tref_commitment_ok(com)) return refuse(r, BBF_E_FORMAT, "commitment", "R0c", "no valid completeness commitment");
    if (project_content_id && !streq(ref_cid, project_content_id)) return refuse(r, BBF_E_VERIFY, "cross_content", "R0d", "transcript_ref.content_id != project content_id");
    /* R1 */
    for (i = 0; i < n; i++)
        for (j = i + 1; j < n; j++)
            if (streq(js(cJSON_GetArrayItem(parts, i), "document_id"), js(cJSON_GetArrayItem(parts, j), "document_id")))
                return refuse(r, BBF_E_VERIFY, "duplicate_part", "R1", "part %d and %d name the same document", i, j);
    r->nparts = n;
    /* R2..R10, part-major: every rule of part 0 before part 1 */
    for (i = 0; i < n && st == BBF_OK; i++) {
        const bj_val *data, *body, *body0 = NULL; const cJSON *cdata, *cbody; char actual[65], bs[65]; size_t dlen = 0; bbf_error e;
        p = cJSON_GetArrayItem(parts, i);
        /* R2 */
        if (!is_int(cJSON_GetObjectItemCaseSensitive(p, "rev"), 1)) { st = refuse(r, BBF_E_VERIFY, "transcript_mutated", "R2", "part %d rev %lld", i, ll(p, "rev")); break; }
        /* R3 */
        rows[i].text = js(p, "document_id") ? get(user, js(p, "document_id"), 1) : NULL;
        if (!rows[i].text) { st = refuse(r, BBF_E_NOT_FOUND, "missing_part", "R3", "part %d", i); break; }
        memset(&e, 0, sizeof e);
        rows[i].bj = bj_parse(rows[i].text, strlen(rows[i].text), 64, &e);
        rows[i].row = cJSON_Parse(rows[i].text);
        if (!rows[i].bj || !rows[i].row) { st = refuse(r, BBF_E_VERIFY, "revision_tampered", "R4", "part %d: stored row unreadable", i); break; }
        data = bj_get(bj_root(rows[i].bj), "data");
        cdata = cJSON_GetObjectItemCaseSensitive(rows[i].row, "data");
        /* R4 storage-revision digest: stored row digest == recomputed == referenced */
        if (sha_of(data, actual, &dlen) != BBF_OK || !streq(js(rows[i].row, "sha256"), actual)) { st = refuse(r, BBF_E_VERIFY, "revision_tampered", "R4", "part %d: stored row digest != SHA-256(JCS(data))", i); break; }
        if (!streq(js(p, "revision_sha256"), actual)) { st = refuse(r, BBF_E_VERIFY, "revision_digest", "R4", "part %d", i); break; }
        /* R5 */
        if (!streq(js(cdata, "doc_kind"), "transcript") || !streq(js(cdata, "schema"), "blueberry.transcript.v1")) { st = refuse(r, BBF_E_VERIFY, "not_a_transcript", "R5", "part %d", i); break; }
        body = bj_get(data, "body");
        cbody = cJSON_GetObjectItemCaseSensitive(cdata, "body");
        /* R6 source-body digest (an absent body is {} in the reference: never equal to a real digest) */
        if (!body || sha_of(body, bs, NULL) != BBF_OK || !streq(js(p, "body_sha256"), bs)) { st = refuse(r, BBF_E_VERIFY, "body_digest", "R6", "part %d", i); break; }
        /* R7 */
        if (!streq(js(cdata, "content_id"), ref_cid) || !streq(js(cbody, "content_id"), ref_cid)) { st = refuse(r, BBF_E_VERIFY, "cross_content", "R7", "part %d", i); break; }
        /* R8 */
        if (!streq(js(cbody, "transcript_id"), ref_tid)) { st = refuse(r, BBF_E_VERIFY, "cross_transcript", "R8", "part %d", i); break; }
        if (i > 0) {
            int k, same = 1;
            const bj_val *s0, *s1;
            body0 = bj_get(bj_get(bj_root(rows[0].bj), "data"), "body");
            for (k = 0; SAME[k] && same; k++) same = canon_eq(bj_get(body, SAME[k]), bj_get(body0, SAME[k]));
            s1 = bj_get(body, "source"); s0 = bj_get(body0, "source");
            for (k = 0; SAME_SOURCE[k] && same; k++) same = canon_eq(bj_get(s1, SAME_SOURCE[k]), bj_get(s0, SAME_SOURCE[k]));
            if (!same) { st = refuse(r, BBF_E_VERIFY, "cross_transcript", "R8", "part %d: header differs from part 0", i); break; }
        }
        /* R9 */
        {   bbf_error e2; bj_doc *pd; char *pt = cJSON_PrintUnformatted(cJSON_GetObjectItemCaseSensitive(p, "range_us")); int eq;
            const cJSON *pr = cJSON_GetObjectItemCaseSensitive(p, "range_us");
            memset(&e2, 0, sizeof e2);
            pd = pt ? bj_parse(pt, strlen(pt), 8, &e2) : NULL;
            eq = canon_eq(pd ? bj_root(pd) : NULL, bj_get(bj_get(body, "source"), "range_us"));
            bj_free(pd); cJSON_free(pt);
            if (!eq) { st = refuse(r, BBF_E_VERIFY, "range_mismatch", "R9", "part %d", i); break; }
            if ((!pr || cJSON_IsNull(pr)) && n != 1) { st = refuse(r, BBF_E_VERIFY, "range_mismatch", "R9", "null range in a multi-part set"); break; }
        }
        /* R10 */
        if (dlen > snap_max) { st = refuse(r, BBF_E_ARG, "part_size", "R10", "part %d: %lu bytes", i, (unsigned long)dlen); break; }
    }
    /* R11 pair by pair (i-1, i): a order, b gap, c overlap */
    for (i = 1; i < n && st == BBF_OK; i++) {
        const cJSON *a = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(parts, i - 1), "range_us"), *b = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(parts, i), "range_us");
        if (ll(b, "start_us") < ll(a, "start_us")) st = refuse(r, BBF_E_VERIFY, "part_order", "R11a", "part %d", i);
        else if (ll(b, "start_us") > ll(a, "end_us")) st = refuse(r, BBF_E_VERIFY, "range_gap", "R11b", "part %d", i);
        else if (ll(b, "start_us") < ll(a, "end_us")) st = refuse(r, BBF_E_VERIFY, "range_overlap", "R11c", "part %d", i);
    }
    /* R12 part-major: the part's segments in array order (a within the part's range, b unique and ordered), then its
     * words in array order (c unique and ordered, d naming a segment of THEIR OWN part) */
    if (st == BBF_OK) {
        long long last_s = -1, last_w = -1; int ns = 0, nw = 0, cap = 0, k, have_s = 0, have_w = 0;
        const char **seen_s = NULL, **seen_w = NULL;   /* ids are unique in the set: linear scans are bounded by the counts */
        for (i = 0; i < n; i++) {
            const cJSON *body = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(rows[i].row, "data"), "body"), *s, *w;
            const cJSON *rg = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(parts, i), "range_us");
            int own0 = ns;   /* this part's segment ids are seen_s[own0 .. ns) */
            const char **grown;
            cap += cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(body, "segments")) + cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(body, "words"));
            grown = (const char **)realloc((void *)seen_s, sizeof *seen_s * (size_t)(cap + 1));
            if (grown) seen_s = grown;
            grown = (const char **)realloc((void *)seen_w, sizeof *seen_w * (size_t)(cap + 1));
            if (grown) seen_w = grown;
            if (!seen_s || !seen_w) { st = refuse(r, BBF_E_INTERNAL, "reader", "", "out of memory"); goto done12; }
            cJSON_ArrayForEach(s, cJSON_GetObjectItemCaseSensitive(body, "segments")) {
                const char *sid = js(s, "id");
                if (cJSON_IsObject(rg) && !(ll(rg, "start_us") <= ll(s, "start_us") && ll(s, "end_us") <= ll(rg, "end_us"))) { st = refuse(r, BBF_E_VERIFY, "segment_split", "R12a", "part %d %s", i, sid ? sid : "?"); goto done12; }
                for (k = 0; k < ns; k++) if (streq(seen_s[k], sid)) break;
                if (k < ns || (have_s && ll(s, "start_us") < last_s)) { st = refuse(r, BBF_E_VERIFY, "segment_order", "R12b", "part %d %s", i, sid ? sid : "?"); goto done12; }
                seen_s[ns++] = sid ? sid : "";
                last_s = ll(s, "start_us"); have_s = 1;
            }
            cJSON_ArrayForEach(w, cJSON_GetObjectItemCaseSensitive(body, "words")) {
                const char *wid = js(w, "id"), *seg = js(w, "segment_id"); int in_part = 0;
                for (k = 0; k < nw; k++) if (streq(seen_w[k], wid)) break;
                if (k < nw || (have_w && ll(w, "start_us") < last_w)) { st = refuse(r, BBF_E_VERIFY, "word_order", "R12c", "part %d %s", i, wid ? wid : "?"); goto done12; }
                for (k = own0; k < ns; k++) if (streq(seen_s[k], seg)) { in_part = 1; break; }
                if (!in_part) { st = refuse(r, BBF_E_VERIFY, "word_segment", "R12d", "part %d %s -> %s", i, wid ? wid : "?", seg ? seg : "?"); goto done12; }
                seen_w[nw++] = wid ? wid : "";
                last_w = ll(w, "start_us"); have_w = 1;
            }
        }
    done12:
        free((void *)seen_s); free((void *)seen_w);
        r->nsegments = ns; r->nwords = nw;
    }
    /* R13 completeness commitment against the referenced parts */
    if (st == BBF_OK) {
        int pc = (int)ll(com, "part_count");
        const cJSON *ext = cJSON_GetObjectItemCaseSensitive(com, "extent_us");
        const cJSON *first = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(parts, 0), "range_us"), *last = cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(parts, n - 1), "range_us");
        if (pc > n) st = refuse(r, BBF_E_VERIFY, "incomplete_set", "R13a", "commitment names %d parts, ref has %d", pc, n);
        else if (pc < n) st = refuse(r, BBF_E_VERIFY, "extent_mismatch", "R13a", "commitment names %d parts, ref has %d", pc, n);
        else if (cJSON_IsNull(ext) || !cJSON_IsObject(first)) {
            if (!(cJSON_IsNull(ext) && !cJSON_IsObject(first) && n == 1 && streq(js(com, "scope"), "whole_source")))
                st = refuse(r, BBF_E_VERIFY, "extent_mismatch", "R13b", "null extent only for one whole-source part with a null range");
        }
        else if (ll(first, "start_us") > ll(ext, "start_us")) st = refuse(r, BBF_E_VERIFY, "incomplete_set", "R13c", "parts start after the committed extent");
        else if (ll(first, "start_us") < ll(ext, "start_us")) st = refuse(r, BBF_E_VERIFY, "extent_mismatch", "R13c", "parts start before the committed extent");
        else if (ll(last, "end_us") < ll(ext, "end_us")) st = refuse(r, BBF_E_VERIFY, "incomplete_set", "R13d", "parts end before the committed extent");
        else if (ll(last, "end_us") > ll(ext, "end_us")) st = refuse(r, BBF_E_VERIFY, "extent_mismatch", "R13d", "parts end after the committed extent");
    }
    /* R14 the stored part set of (content_id, transcript_id) is exactly the referenced set */
    if (st == BBF_OK) {
        char *lt = list(user, ref_cid, ref_tid); cJSON *ids = lt ? cJSON_Parse(lt) : NULL; const cJSON *x; int extra = 0;
        free(lt);
        if (!cJSON_IsArray(ids)) st = refuse(r, BBF_E_UNAVAILABLE, "reader", "", "the stored part set cannot be enumerated");
        else cJSON_ArrayForEach(x, ids) {
            int found = 0;
            if (!cJSON_IsString(x)) continue;
            cJSON_ArrayForEach(p, parts) if (streq(js(p, "document_id"), x->valuestring)) { found = 1; break; }
            extra += !found;
        }
        cJSON_Delete(ids);
        if (st == BBF_OK && extra) st = refuse(r, BBF_E_VERIFY, "unreferenced_part", "R14", "%d stored part(s) not referenced", extra);
    }
    /* section 4: reassembly (in memory only); source.range_us = the committed extent */
    if (st == BBF_OK) {
        cJSON *whole = cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(rows[0].row, "data"), "body"), 1);
        cJSON *src = cJSON_GetObjectItemCaseSensitive(whole, "source"), *segs = cJSON_CreateArray(), *words = cJSON_CreateArray(), *x;
        const cJSON *ext = cJSON_GetObjectItemCaseSensitive(com, "extent_us");
        cJSON *rg;
        if (cJSON_IsNull(ext)) rg = cJSON_CreateNull();
        else {
            rg = cJSON_CreateObject();
            cJSON_AddNumberToObject(rg, "start_us", (double)ll(ext, "start_us")); cJSON_AddNumberToObject(rg, "end_us", (double)ll(ext, "end_us"));
            r->range_start_us = r->extent_start_us = ll(ext, "start_us"); r->range_end_us = r->extent_end_us = ll(ext, "end_us");
        }
        if (cJSON_GetObjectItemCaseSensitive(src, "range_us")) cJSON_ReplaceItemInObjectCaseSensitive(src, "range_us", rg);
        else if (n == 1 && cJSON_IsNull(rg)) cJSON_Delete(rg);   /* a single whole-source part without the member stays byte-equal (compose digest == body_sha256) */
        else cJSON_AddItemToObject(src, "range_us", rg);
        for (i = 0; i < n; i++) {
            const cJSON *body = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(rows[i].row, "data"), "body");
            cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(body, "segments")) cJSON_AddItemToArray(segs, cJSON_Duplicate(x, 1));
            cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(body, "words")) cJSON_AddItemToArray(words, cJSON_Duplicate(x, 1));
        }
        cJSON_ReplaceItemInObjectCaseSensitive(whole, "segments", segs);
        cJSON_ReplaceItemInObjectCaseSensitive(whole, "words", words);
        {   /* compose digest: the reassembled body is a cJSON value, so its numbers are taken from the stored text's
             * values (microsecond integers < 2^53 and doubles that cJSON round-trips) */
            char *t = cJSON_PrintUnformatted(whole);
            if (!t || bb_ss_jcs_member(t, NULL, r->transcript_sha256, NULL) != BBF_OK) st = refuse(r, BBF_E_FORMAT, "reassembly", "", "reassembled transcript not canonicalisable");
            cJSON_free(t);
        }
        if (st == BBF_OK) {   /* section 4a: what the Studio reports for the verified set (P1-P3) */
            const cJSON *thr = cJSON_GetObjectItemCaseSensitive(whole, "low_confidence_threshold"), *w;
            snprintf(r->scope, sizeof r->scope, "%s", js(com, "scope"));
            r->part_count = (int)ll(com, "part_count");
            r->low_threshold = cJSON_IsNumber(thr) ? thr->valuedouble : 0;
            snprintf(r->word_timing, sizeof r->word_timing, "%s", js(cJSON_GetObjectItemCaseSensitive(whole, "engine"), "word_timing") ? js(cJSON_GetObjectItemCaseSensitive(whole, "engine"), "word_timing") : "");
            cJSON_ArrayForEach(w, cJSON_GetObjectItemCaseSensitive(whole, "words")) {
                const cJSON *c = cJSON_GetObjectItemCaseSensitive(w, "confidence");
                if (!cJSON_IsNumber(c)) r->conf_unknown++;
                else if (c->valuedouble < r->low_threshold) r->conf_low++;
            }
        }
        if (st == BBF_OK && out_whole) *out_whole = whole; else cJSON_Delete(whole);
    }
    for (i = 0; i < n; i++) row_free(&rows[i]);
    if (st == BBF_OK) { r->status = BBF_OK; r->reason[0] = 0; r->rule[0] = 0; }
    return st;
}

int bb_ss_tref_check_edits(const cJSON *edits, const cJSON *whole, char reason[40], char *detail, size_t dcap) {
    const cJSON *e, *f, *w; int i = 0;
    reason[0] = 0;
    if (detail && dcap) detail[0] = 0;
    cJSON_ArrayForEach(e, edits) {
        const char *k = js(e, "word_id"); int seen = 0, j = 0, exists = 0;
        const cJSON *a = cJSON_GetObjectItemCaseSensitive(e, "start_us"), *b = cJSON_GetObjectItemCaseSensitive(e, "end_us");
        cJSON_ArrayForEach(f, edits) { if (j++ >= i) break; if (streq(js(f, "word_id"), k)) seen = 1; }
        i++;
        if (seen) { snprintf(reason, 40, "duplicate_edit"); if (detail) snprintf(detail, dcap, "%s", k ? k : "?"); return BBF_E_FORMAT; }
        cJSON_ArrayForEach(w, cJSON_GetObjectItemCaseSensitive(whole, "words")) if (streq(js(w, "id"), k)) { exists = 1; break; }
        if (!exists) { snprintf(reason, 40, "unknown_word"); if (detail) snprintf(detail, dcap, "%s", k ? k : "?"); return BBF_E_VERIFY; }
        if ((a != NULL) != (b != NULL) || (a && ll(e, "end_us") < ll(e, "start_us"))) { snprintf(reason, 40, "edit_timing"); if (detail) snprintf(detail, dcap, "%s", k); return BBF_E_FORMAT; }
    }
    return BBF_OK;
}

int bb_ss_tref_apply_edits(cJSON *whole, const cJSON *edits) {
    cJSON *words = cJSON_GetObjectItemCaseSensitive(whole, "words"), *w;
    const cJSON *e;
    cJSON_ArrayForEach(e, edits) {
        int idx = 0, found = -1;
        cJSON_ArrayForEach(w, words) { if (streq(js(w, "id"), js(e, "word_id"))) { found = idx; break; } idx++; }
        if (found < 0) return BBF_E_VERIFY;
        w = cJSON_GetArrayItem(words, found);
        if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(e, "deleted"))) { cJSON_DeleteItemFromArray(words, found); continue; }
        if (js(e, "text")) cJSON_ReplaceItemInObjectCaseSensitive(w, "text", cJSON_CreateString(js(e, "text")));
        if (cJSON_GetObjectItemCaseSensitive(e, "start_us")) {
            cJSON_ReplaceItemInObjectCaseSensitive(w, "start_us", cJSON_CreateNumber((double)ll(e, "start_us")));
            cJSON_ReplaceItemInObjectCaseSensitive(w, "end_us", cJSON_CreateNumber((double)ll(e, "end_us")));
        }
    }
    return BBF_OK;
}

int bb_ss_tref_diff(const cJSON *source, const cJSON *edited, cJSON **out) {
    const cJSON *sw, *ew;
    cJSON *a = cJSON_CreateArray();
    *out = NULL;
    /* every edited word must be a source word (same stable id) */
    cJSON_ArrayForEach(ew, cJSON_GetObjectItemCaseSensitive(edited, "words")) {
        int ok = 0;
        cJSON_ArrayForEach(sw, cJSON_GetObjectItemCaseSensitive(source, "words")) if (streq(js(sw, "id"), js(ew, "id"))) { ok = 1; break; }
        if (!ok) { cJSON_Delete(a); return BBF_E_ARG; }
    }
    cJSON_ArrayForEach(sw, cJSON_GetObjectItemCaseSensitive(source, "words")) {
        const cJSON *m = NULL; cJSON *e;
        cJSON_ArrayForEach(ew, cJSON_GetObjectItemCaseSensitive(edited, "words")) if (streq(js(sw, "id"), js(ew, "id"))) { m = ew; break; }
        if (!m) { e = cJSON_CreateObject(); cJSON_AddStringToObject(e, "word_id", js(sw, "id")); cJSON_AddTrueToObject(e, "deleted"); cJSON_AddItemToArray(a, e); continue; }
        {   int dt = !streq(js(sw, "text"), js(m, "text")), dm = ll(sw, "start_us") != ll(m, "start_us") || ll(sw, "end_us") != ll(m, "end_us");
            if (!dt && !dm) continue;
            e = cJSON_CreateObject();
            cJSON_AddStringToObject(e, "word_id", js(sw, "id"));
            if (dt) cJSON_AddStringToObject(e, "text", js(m, "text") ? js(m, "text") : "");
            if (dm) { cJSON_AddNumberToObject(e, "start_us", (double)ll(m, "start_us")); cJSON_AddNumberToObject(e, "end_us", (double)ll(m, "end_us")); }
            cJSON_AddItemToArray(a, e); }
    }
    *out = a;
    return BBF_OK;
}

static int only(const cJSON *o, const char *const *allowed, const char **bad) {
    const cJSON *x; int k;
    cJSON_ArrayForEach(x, o) {
        for (k = 0; allowed[k]; k++) if (!strcmp(x->string, allowed[k])) break;
        if (!allowed[k]) { *bad = x->string; return 0; }
    }
    return 1;
}
static int hex64(const char *s) { int i; if (!s || strlen(s) != 64) return 0; for (i = 0; i < 64; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0; return 1; }
static int word_id_ok(const char *s) { size_t n, i; if (!s || s[0] != 'w') return 0; n = strlen(s + 1); if (n < 6 || n > 9) return 0; for (i = 1; s[i]; i++) if (s[i] < '0' || s[i] > '9') return 0; return 1; }

int bb_ss_project_check(const cJSON *b, char *why, size_t wcap) {
    static const char *const TOP[] = { "schema", "document_id", "content_id", "transcript_ref", "edits", "media", "language", "style_ref", "style", "rules", "semantic", "overrides", NULL };
    static const char *const REF[] = { "transcript_id", "content_id", "digest_basis", "commitment", "parts", NULL };
    static const char *const PART[] = { "document_id", "rev", "revision_sha256", "body_sha256", "range_us", NULL };
    static const char *const EDIT[] = { "word_id", "text", "start_us", "end_us", "deleted", NULL };
    static const char *const SEM[] = { "provider", "model_pin", NULL };
    const char *bad = NULL; const cJSON *ref, *x; int k;
#define NO(...) do { snprintf(why, wcap, __VA_ARGS__); return BBF_E_FORMAT; } while (0)
    if (!cJSON_IsObject(b)) NO("body is not an object");
    if (!only(b, TOP, &bad)) NO("member not allowed: %s", bad);
    for (k = 0; TOP[k]; k++) if (!cJSON_GetObjectItemCaseSensitive(b, TOP[k])) NO("required member missing: %s", TOP[k]);
    if (!streq(js(b, "schema"), BB_SS_PROJECT_SCHEMA)) NO("schema");
    ref = cJSON_GetObjectItemCaseSensitive(b, "transcript_ref");
    if (!cJSON_IsObject(ref) || !only(ref, REF, &bad)) NO("transcript_ref member not allowed: %s", bad ? bad : "?");
    for (k = 0; REF[k]; k++) if (!cJSON_GetObjectItemCaseSensitive(ref, REF[k])) NO("transcript_ref.%s missing", REF[k]);
    if (!streq(js(ref, "digest_basis"), BB_SS_TREF_BASIS)) NO("transcript_ref.digest_basis");
    if (!bb_ss_tref_commitment_ok(cJSON_GetObjectItemCaseSensitive(ref, "commitment"))) NO("transcript_ref.commitment");
    k = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(ref, "parts"));
    if (!cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(ref, "parts")) || k < 1 || k > BB_SS_TREF_MAX_PARTS) NO("transcript_ref.parts count %d", k);
    cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(ref, "parts")) {
        const cJSON *rg = cJSON_GetObjectItemCaseSensitive(x, "range_us");
        if (!only(x, PART, &bad)) NO("part member not allowed: %s", bad);
        for (k = 0; PART[k]; k++) if (!cJSON_GetObjectItemCaseSensitive(x, PART[k])) NO("part.%s missing", PART[k]);
        if (!is_int(cJSON_GetObjectItemCaseSensitive(x, "rev"), 1)) NO("part.rev is not 1");
        if (!hex64(js(x, "revision_sha256")) || !hex64(js(x, "body_sha256"))) NO("part digest");
        if (!cJSON_IsNull(rg) && !(cJSON_IsObject(rg) && cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(rg, "start_us")) && cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(rg, "end_us")))) NO("part.range_us");
    }
    if (!cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(b, "edits"))) NO("edits");
    cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(b, "edits")) {
        if (!only(x, EDIT, &bad)) NO("edit member not allowed: %s", bad);
        if (!word_id_ok(js(x, "word_id"))) NO("edit.word_id");
        if (cJSON_GetArraySize(x) < 2) NO("edit with no change");
        if (cJSON_GetObjectItemCaseSensitive(x, "deleted") && !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(x, "deleted"))) NO("edit.deleted");
    }
    x = cJSON_GetObjectItemCaseSensitive(b, "semantic");
    if (!cJSON_IsObject(x) || !only(x, SEM, &bad) || !cJSON_GetObjectItemCaseSensitive(x, "provider") || !cJSON_GetObjectItemCaseSensitive(x, "model_pin")) NO("semantic");
    if (!cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(b, "overrides"))) NO("overrides");
#undef NO
    if (why && wcap) why[0] = 0;
    return BBF_OK;
}
