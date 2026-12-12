/* Shared transcript conformance (native 1.6.0 / transcript admission candidate, BB-PRODUCT-ADMISSION02 B, B-1 closure
 * BB-PRODUCT-ADMISSION03). Consumes contracts/v1/fixtures/transcript/ (tools/contracts/gen_transcript_conformance.py,
 * reference model tools/contracts/transcript_ref.py) with the C canonicalisers the products link:
 *   TC-01 jcs.json: bbf_jcs_text(input) == jcs byte for byte, SHA-256 equal, and never equal to the non-canonical digest
 *   TC-02 store.json: SOURCE-BODY digest SHA-256(JCS(data.body)) and STORAGE-REVISION digest SHA-256(JCS(data)) of every
 *         row equal the reference ("computed"); the two digests differ for every row; the stored digest equals the
 *         recomputed revision digest exactly for the rows not marked "tampered" and differs from it for every row marked
 *         "tampered" (executed here since ADMISSION03; the ADMISSION02 text claimed this check without executing it)
 *   TC-03 cases.json: the reassembled transcript of the accepted three-part case hashes to expect.transcript_sha256
 *         (the compose transcript_sha256), and every part digest named by an accepted ref is reproduced
 *   TC-05 projects.json: the host schema validator (bbf_jschema, embedded subtitle_project.v1.json) reaches the reference
 *         verdict on every project body, and accepts every transcript_ref the reference accepts
 *   TC-06 cases.json: a C model of TRANSCRIPT_REF.md section 3 (R0a..R14, normative precedence) reproduces every
 *         outcome (status, reason and rule); accepted cases reassemble to expect.transcript_sha256 and report the expected
 *         unknown/low confidence counts and timing/engine provenance (Media P1-P3)
 *   TC-04 (BB_TC_STORAGE build only) the storage canonicaliser bb_jcs_sha256 reproduces every revision digest
 * Markers: transcript_conformance=checked jcs=<n> rows=<n> */
#include "bbf_check.h"
#include "bbf_jcs.h"
#include "bbf_jschema.h"
#include "../net/bbf_json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(BB_TC_STORAGE)
#include "bb_stg_json.h"
#endif

static char *slurp(const char *name, size_t *n) {
    char p[1200];
    FILE *f;
    char *b;
    long l;
    snprintf(p, sizeof p, "%s/contracts/v1/fixtures/transcript/%s", BB_SOURCE_DIR, name);
    f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); l = ftell(f); fseek(f, 0, SEEK_SET);
    b = (char *)malloc((size_t)l + 1);
    if (b && fread(b, 1, (size_t)l, f) != (size_t)l) { free(b); b = NULL; }
    if (b) b[l] = 0;
    fclose(f);
    if (n) *n = (size_t)l;
    return b;
}
static int eq(const char *a, const char *b) { return a && b && !strcmp(a, b); }
static bj_doc *load(const char *name, char **text, bbf_error *e) {
    size_t n = 0;
    *text = slurp(name, &n);
    return *text ? bj_parse(*text, n, 256, e) : NULL;
}

/* TC-06: C model of TRANSCRIPT_REF.md section 3 (R0a..R14, normative precedence), written from the text. Every
 * cases.json outcome (status, reason AND rule) must be reproduced; accepted cases must reassemble to
 * expect.transcript_sha256 and report the expected confidence (null = unknown) and timing provenance. */
typedef struct { const char *status, *reason, *rule; } tc_out;
#define TC_FAIL(s, r, u) do { o.status = (s); o.reason = (r); o.rule = (u); goto out; } while (0)
static int jeq(const bj_val *a, const bj_val *b) {
    if (!a || !b) return a == b;
    return bbf_jcs_equal(a, b);
}
static int64_t iv(const bj_val *v) { int64_t x = -1; if (!bj_int(v, &x)) return -1; return x; }
static int isnull(const bj_val *v) { return !v || bj_is(v, BJ_NULL); }
static size_t jcs_len(const bj_val *v) { char *t = bbf_jcs_text(v); size_t n = t ? strlen(t) : 0; free(t); return n; }
static int digest_is(const bj_val *v, const char *hex) { char h[65] = ""; return hex && bbf_jcs_sha256(v, h) == BBF_OK && !strcmp(h, hex); }
static int range_ok(const bj_val *r) {
    const bj_val *m; int n = 0; int64_t a, b;
    if (!bj_is(r, BJ_OBJ)) return 0;
    for (m = r->child; m; m = m->next) n++;
    if (n != 2 || !bj_int(bj_get(r, "start_us"), &a) || !bj_int(bj_get(r, "end_us"), &b)) return 0;
    return a >= 0 && a < b;
}
static const bj_val *view_get(const bj_val **view, int nv, const char *doc, int64_t rev) {
    int i;
    for (i = 0; i < nv; i++) if (eq(bj_str(bj_get(view[i], "document_id")), doc) && iv(bj_get(view[i], "rev")) == rev) return view[i];
    return NULL;
}
static int in_list(const char **l, int n, const char *s) { int i; for (i = 0; i < n; i++) if (eq(l[i], s)) return 1; return 0; }

static tc_out tc06_verify(const bj_val *ref, const bj_val **view, int nv, const char *pcid, int64_t limit, const bj_val **bodies) {
    static const char *hdr[] = {"transcript_id", "content_id", "language", "direction", "engine", "low_confidence_threshold", "created_at"};
    static const char *src[] = {"asset_id", "asset_sha256", "audio_stream"};
    tc_out o = {"BBF_OK", NULL, NULL};
    const bj_val *parts = bj_get(ref, "parts"), *c = bj_get(ref, "commitment"), *p, *ext;
    const char *docs[64], *segs[4096], *words[4096], *cid = bj_str(bj_get(ref, "content_id")), *tid = bj_str(bj_get(ref, "transcript_id"));
    int n = 0, i, j, ns = 0, nw = 0, good;
    int64_t pc = 0, last_s = -1, last_w = -1;
    if (!eq(bj_str(bj_get(ref, "digest_basis")), "sha256-jcs-rfc8785")) TC_FAIL("BBF_E_FORMAT", "digest_basis", "R0a");
    if (bj_is(parts, BJ_ARR)) for (p = parts->child; p; p = p->next) n++;
    if (!bj_is(parts, BJ_ARR) || n < 1 || n > 64) TC_FAIL("BBF_E_FORMAT", "part_count", "R0b");
    {   /* R0c */
        int nm = 0; const bj_val *m;
        const char *sc = bj_str(bj_get(c, "scope"));
        good = bj_is(c, BJ_OBJ);
        if (good) for (m = c->child; m; m = m->next) nm++;
        ext = bj_get(c, "extent_us");
        good = good && nm == 3 && (eq(sc, "whole_source") || eq(sc, "requested_range")) && bj_int(bj_get(c, "part_count"), &pc) &&
               pc >= 1 && pc <= 64 && ext && (isnull(ext) || (range_ok(ext) && (eq(sc, "requested_range") || iv(bj_get(ext, "start_us")) == 0)));
        if (!good) TC_FAIL("BBF_E_FORMAT", "commitment", "R0c");
    }
    if (pcid && !eq(cid, pcid)) TC_FAIL("BBF_E_VERIFY", "cross_content", "R0d");
    for (i = 0, p = parts->child; p; p = p->next, i++) {   /* R1 */
        docs[i] = bj_str(bj_get(p, "document_id"));
        if (in_list(docs, i, docs[i])) TC_FAIL("BBF_E_VERIFY", "duplicate_part", "R1");
    }
    for (i = 0, p = parts->child; p; p = p->next, i++) {   /* R2..R10 part-major */
        const bj_val *row, *data, *body, *pr = bj_get(p, "range_us");
        char h[65] = "";
        if (iv(bj_get(p, "rev")) != 1) TC_FAIL("BBF_E_VERIFY", "transcript_mutated", "R2");
        row = view_get(view, nv, docs[i], 1);
        if (!row) TC_FAIL("BBF_E_NOT_FOUND", "missing_part", "R3");
        data = bj_get(row, "data");
        CHECK(bbf_jcs_sha256(data, h) == BBF_OK);
        if (!eq(bj_str(bj_get(row, "sha256")), h)) TC_FAIL("BBF_E_VERIFY", "revision_tampered", "R4");
        if (!eq(bj_str(bj_get(p, "revision_sha256")), h)) TC_FAIL("BBF_E_VERIFY", "revision_digest", "R4");
        if (!eq(bj_str(bj_get(data, "doc_kind")), "transcript") || !eq(bj_str(bj_get(data, "schema")), "blueberry.transcript.v1"))
            TC_FAIL("BBF_E_VERIFY", "not_a_transcript", "R5");
        body = bj_get(data, "body");
        if (!digest_is(body, bj_str(bj_get(p, "body_sha256")))) TC_FAIL("BBF_E_VERIFY", "body_digest", "R6");
        if (!eq(bj_str(bj_get(data, "content_id")), cid) || !eq(bj_str(bj_get(body, "content_id")), cid)) TC_FAIL("BBF_E_VERIFY", "cross_content", "R7");
        if (!eq(bj_str(bj_get(body, "transcript_id")), tid)) TC_FAIL("BBF_E_VERIFY", "cross_transcript", "R8");
        if (i) {
            for (j = 0; j < 7; j++) if (!jeq(bj_get(body, hdr[j]), bj_get(bodies[0], hdr[j]))) TC_FAIL("BBF_E_VERIFY", "cross_transcript", "R8");
            for (j = 0; j < 3; j++) if (!jeq(bj_get(bj_get(body, "source"), src[j]), bj_get(bj_get(bodies[0], "source"), src[j]))) TC_FAIL("BBF_E_VERIFY", "cross_transcript", "R8");
        }
        if (!jeq(pr, bj_get(bj_get(body, "source"), "range_us")) || (isnull(pr) && n != 1)) TC_FAIL("BBF_E_VERIFY", "range_mismatch", "R9");
        if ((int64_t)jcs_len(data) > limit) TC_FAIL("BBF_E_ARG", "part_size", "R10");
        bodies[i] = body;
    }
    for (p = parts->child; p && p->next; p = p->next) {   /* R11 pair by pair */
        const bj_val *a = bj_get(p, "range_us"), *b = bj_get(p->next, "range_us");
        int64_t as = iv(bj_get(a, "start_us")), ae = iv(bj_get(a, "end_us")), bs = iv(bj_get(b, "start_us"));
        if (bs < as) TC_FAIL("BBF_E_VERIFY", "part_order", "R11a");
        if (bs > ae) TC_FAIL("BBF_E_VERIFY", "range_gap", "R11b");
        if (bs < ae) TC_FAIL("BBF_E_VERIFY", "range_overlap", "R11c");
    }
    for (i = 0, p = parts->child; p; p = p->next, i++) {   /* R12 part-major: segments, then words */
        const bj_val *r = bj_get(p, "range_us"), *s, *w;
        int own0 = ns;
        for (s = bj_get(bodies[i], "segments")->child; s; s = s->next) {
            int64_t ss = iv(bj_get(s, "start_us")), se = iv(bj_get(s, "end_us"));
            const char *id = bj_str(bj_get(s, "id"));
            if (!isnull(r) && (ss < iv(bj_get(r, "start_us")) || se > iv(bj_get(r, "end_us")))) TC_FAIL("BBF_E_VERIFY", "segment_split", "R12a");
            if (in_list(segs, ns, id) || ss < last_s) TC_FAIL("BBF_E_VERIFY", "segment_order", "R12b");
            CHECK(ns < 4096);
            if (ns < 4096) segs[ns++] = id;
            last_s = ss;
        }
        for (w = bj_get(bodies[i], "words")->child; w; w = w->next) {
            int64_t ws = iv(bj_get(w, "start_us"));
            const char *id = bj_str(bj_get(w, "id"));
            if (in_list(words, nw, id) || ws < last_w) TC_FAIL("BBF_E_VERIFY", "word_order", "R12c");
            if (!in_list(segs + own0, ns - own0, bj_str(bj_get(w, "segment_id")))) TC_FAIL("BBF_E_VERIFY", "word_segment", "R12d");
            CHECK(nw < 4096);
            if (nw < 4096) words[nw++] = id;
            last_w = ws;
        }
    }
    {   /* R13 */
        const bj_val *lo, *hi;
        for (p = parts->child; p->next; p = p->next) {}
        lo = bj_get(parts->child, "range_us"); hi = bj_get(p, "range_us");
        if (pc > n) TC_FAIL("BBF_E_VERIFY", "incomplete_set", "R13a");
        if (pc < n) TC_FAIL("BBF_E_VERIFY", "extent_mismatch", "R13a");
        if (isnull(ext) || isnull(lo)) {
            if (!(isnull(ext) && isnull(lo) && n == 1 && eq(bj_str(bj_get(c, "scope")), "whole_source"))) TC_FAIL("BBF_E_VERIFY", "extent_mismatch", "R13b");
        } else {
            int64_t es = iv(bj_get(ext, "start_us")), ee = iv(bj_get(ext, "end_us")), ls = iv(bj_get(lo, "start_us")), he = iv(bj_get(hi, "end_us"));
            if (ls > es) TC_FAIL("BBF_E_VERIFY", "incomplete_set", "R13c");
            if (ls < es) TC_FAIL("BBF_E_VERIFY", "extent_mismatch", "R13c");
            if (he < ee) TC_FAIL("BBF_E_VERIFY", "incomplete_set", "R13d");
            if (he > ee) TC_FAIL("BBF_E_VERIFY", "extent_mismatch", "R13d");
        }
    }
    for (i = 0; i < nv; i++) {   /* R14 */
        const bj_val *d = bj_get(view[i], "data"), *b = bj_get(d, "body");
        if (iv(bj_get(view[i], "rev")) == 1 && eq(bj_str(bj_get(d, "doc_kind")), "transcript") && eq(bj_str(bj_get(d, "schema")), "blueberry.transcript.v1") &&
            eq(bj_str(bj_get(d, "content_id")), cid) && eq(bj_str(bj_get(b, "transcript_id")), tid) && !in_list(docs, n, bj_str(bj_get(view[i], "document_id"))))
            TC_FAIL("BBF_E_VERIFY", "unreferenced_part", "R14");
    }
out:
    return o;
}

typedef struct { char *p; size_t n, cap; int bad; } tc_buf;
static void tb_put(tc_buf *b, const char *s, size_t n) {
    if (b->bad) return;
    if (b->n + n + 1 > b->cap) {
        size_t nc = (b->cap ? b->cap * 2 : 4096); char *np;
        while (nc < b->n + n + 1) nc *= 2;
        np = (char *)realloc(b->p, nc);
        if (!np) { b->bad = 1; return; }
        b->p = np; b->cap = nc;
    }
    memcpy(b->p + b->n, s, n); b->n += n; b->p[b->n] = 0;
}
static void tb_s(tc_buf *b, const char *s) { tb_put(b, s, strlen(s)); }
/* reassembled transcript text (section 4): part 0's members, source.range_us = commitment.extent_us, segments and words concatenated */
static char *tc06_reassemble(const bj_val *ref, const bj_val **bodies, int n) {
    tc_buf b = {0, 0, 0, 0};
    const bj_val *m, *x;
    int i, first = 1, k;
    tb_s(&b, "{");
    for (m = bodies[0]->child; m; m = m->next) {
        if (!strcmp(m->key, "source") || !strcmp(m->key, "segments") || !strcmp(m->key, "words")) continue;
        if (!first) tb_s(&b, ",");
        tb_put(&b, m->member_raw, m->member_rawlen); first = 0;
    }
    tb_s(&b, ",\"source\":{");
    first = 1;
    for (m = bj_get(bodies[0], "source")->child; m; m = m->next) {
        if (!strcmp(m->key, "range_us")) continue;
        if (!first) tb_s(&b, ",");
        tb_put(&b, m->member_raw, m->member_rawlen); first = 0;
    }
    x = bj_get(bj_get(ref, "commitment"), "extent_us");
    tb_s(&b, ",\"range_us\":"); tb_put(&b, x->raw, x->rawlen); tb_s(&b, "}");
    for (k = 0; k < 2; k++) {
        tb_s(&b, k ? ",\"words\":[" : ",\"segments\":[");
        first = 1;
        for (i = 0; i < n; i++)
            for (x = bj_get(bodies[i], k ? "words" : "segments")->child; x; x = x->next) {
                if (!first) tb_s(&b, ",");
                tb_put(&b, x->raw, x->rawlen); first = 0;
            }
        tb_s(&b, "]");
    }
    tb_s(&b, "}");
    if (b.bad) { free(b.p); return NULL; }
    return b.p;
}
static int tc06_cases(const bj_val *cases_root, const bj_val *rows) {
    const bj_val *k, *r;
    int64_t limit = iv(bj_get(cases_root, "snapshot_max_bytes"));
    int agree = 0, total = 0;
    for (k = bj_get(cases_root, "cases")->child; k; k = k->next) {
        const bj_val *view[64], *bodies[64], *v, *ex = bj_get(k, "expect");
        int nv = 0, np = 0;
        tc_out o;
        const char *name = bj_str(bj_get(k, "name"));
        for (v = bj_get(k, "store_view")->child; v; v = v->next) {
            const char *d = bj_str(v->child);
            int64_t rv = iv(v->child->next);
            for (r = rows->child; r; r = r->next)
                if (eq(bj_str(bj_get(r, "document_id")), d) && iv(bj_get(r, "rev")) == rv && nv < 64) view[nv++] = r;
        }
        o = tc06_verify(bj_get(k, "transcript_ref"), view, nv, bj_str(bj_get(k, "project_content_id")), limit, bodies);
        total++;
        if (!eq(o.status, bj_str(bj_get(ex, "status"))) || !(o.reason ? eq(o.reason, bj_str(bj_get(ex, "reason"))) : isnull(bj_get(ex, "reason"))) ||
            !(o.rule ? eq(o.rule, bj_str(bj_get(ex, "rule"))) : isnull(bj_get(ex, "rule")))) {
            printf("TC-06 %s: C model %s %s %s != fixture\n", name, o.status, o.reason ? o.reason : "-", o.rule ? o.rule : "-");
            CHECK(0);
            continue;
        }
        if (eq(o.status, "BBF_OK")) {
            const bj_val *p, *w;
            char *txt, h[65] = "";
            bj_doc *wd;
            bbf_error e;
            int64_t unknown = 0, low = 0;
            double thr = strtod(bj_get(bodies[0], "low_confidence_threshold")->s, NULL);
            memset(&e, 0, sizeof e);
            for (p = bj_get(bj_get(k, "transcript_ref"), "parts")->child; p; p = p->next) np++;
            txt = tc06_reassemble(bj_get(k, "transcript_ref"), bodies, np);
            wd = txt ? bj_parse(txt, strlen(txt), 64, &e) : NULL;
            CHECK(wd && bbf_jcs_sha256(bj_root(wd), h) == BBF_OK && eq(h, bj_str(bj_get(ex, "transcript_sha256"))));
            if (wd) {
                for (w = bj_get(bj_root(wd), "words")->child; w; w = w->next) {
                    const bj_val *cf = bj_get(w, "confidence");
                    if (bj_is(cf, BJ_NULL)) unknown++;          /* P1: null is unknown, never low and never 0 */
                    else if (strtod(cf->s, NULL) < thr) low++;
                }
                CHECK(unknown == iv(bj_get(bj_get(ex, "confidence"), "unknown")));
                CHECK(low == iv(bj_get(bj_get(ex, "confidence"), "low")));
                CHECK(eq(bj_str(bj_get(bj_get(bj_root(wd), "engine"), "word_timing")), bj_str(bj_get(bj_get(ex, "provenance"), "word_timing"))));   /* P2 */
                CHECK(jeq(bj_get(bj_root(wd), "engine"), bj_get(bj_get(ex, "provenance"), "engine")));                                                /* P3 */
                bj_free(wd);
            }
            free(txt);
        }
        agree++;
    }
    printf("TC-06 C model: %d/%d cases (status, reason, rule)\n", agree, total);
    return agree == total && total > 0;
}

int main(void) {
    bbf_error e;
    char *t1 = NULL, *t2 = NULL, *t3 = NULL;
    bj_doc *jd, *sd, *cd;
    const bj_val *x;
    int nj = 0, nr = 0, nc = 0, nt = 0;
    memset(&e, 0, sizeof e);
    jd = load("jcs.json", &t1, &e);
    sd = load("store.json", &t2, &e);
    cd = load("cases.json", &t3, &e);
    CHECK(jd && sd && cd);
    if (!jd || !sd || !cd) return CHECK_DONE("test_transcript_conformance");
    /* TC-01 */
    for (x = bj_get(bj_root(jd), "vectors")->child; x; x = x->next) {
        const char *in = bj_str(bj_get(x, "input"));
        bj_doc *d = in ? bj_parse(in, strlen(in), 64, &e) : NULL;
        char h[65] = "", *c = d ? bbf_jcs_text(bj_root(d)) : NULL;
        CHECK(d && c);
        if (d && c) {
            CHECK(eq(c, bj_str(bj_get(x, "jcs"))));
            CHECK(bbf_jcs_sha256(bj_root(d), h) == BBF_OK && eq(h, bj_str(bj_get(x, "sha256"))));
            CHECK(!eq(h, bj_str(bj_get(x, "noncanonical_sha256"))));
            if (!eq(c, bj_str(bj_get(x, "jcs")))) printf("JCS text mismatch %s: %s\n", bj_str(bj_get(x, "name")), c);
        }
        free(c);
        if (d) bj_free(d);
        nj++;
    }
    /* TC-02 / TC-04 */
    for (x = bj_get(bj_root(sd), "rows")->child; x; x = x->next) {
        const bj_val *data = bj_get(x, "data"), *cp = bj_get(x, "computed");
        char rh[65] = "", bh[65] = "";
        CHECK(bbf_jcs_sha256(data, rh) == BBF_OK && eq(rh, bj_str(bj_get(cp, "revision_sha256"))));
        CHECK(bbf_jcs_sha256(bj_get(data, "body"), bh) == BBF_OK && eq(bh, bj_str(bj_get(cp, "body_sha256"))));
        CHECK(strcmp(rh, bh) != 0);                       /* body digest != revision digest, always */
        if (bj_is(bj_get(x, "tampered"), BJ_TRUE)) {
            CHECK(!eq(rh, bj_str(bj_get(x, "sha256"))));  /* tampered: stored digest != SHA-256(JCS(stored data)) */
            nt++;
        } else {
            CHECK(bj_is(bj_get(x, "tampered"), BJ_FALSE) && eq(rh, bj_str(bj_get(x, "sha256"))));
        }
        if (!eq(rh, bj_str(bj_get(cp, "revision_sha256")))) printf("revision digest mismatch %s\n", bj_str(bj_get(x, "document_id")));
#if defined(BB_TC_STORAGE)
        {
            char *raw = (char *)malloc(data->rawlen + 1), sh[65] = "";
            CHECK(raw != NULL);
            if (raw) {
                memcpy(raw, data->raw, data->rawlen);
                raw[data->rawlen] = 0;
                CHECK(bb_jcs_sha256(raw, sh) == 0 && eq(sh, rh));
                free(raw);
            }
        }
#endif
        nr++;
    }
    /* TC-03 */
    for (x = bj_get(bj_root(cd), "cases")->child; x; x = x->next) {
        const bj_val *ex = bj_get(x, "expect"), *ra = bj_get(ex, "reassembled"), *p;
        if (!eq(bj_str(bj_get(ex, "status")), "BBF_OK")) continue;
        nc++;
        if (ra) {
            char h[65] = "";
            CHECK(bbf_jcs_sha256(ra, h) == BBF_OK && eq(h, bj_str(bj_get(ex, "transcript_sha256"))));
        }
        for (p = bj_get(bj_get(x, "transcript_ref"), "parts")->child; p; p = p->next) {   /* every accepted part digest */
            const bj_val *r;
            int found = 0;
            for (r = bj_get(bj_root(sd), "rows")->child; r; r = r->next) {
                char rh[65] = "", bh[65] = "";
                int64_t rv = 0, pr = 0;
                bj_int(bj_get(r, "rev"), &rv);
                bj_int(bj_get(p, "rev"), &pr);
                if (!eq(bj_str(bj_get(r, "document_id")), bj_str(bj_get(p, "document_id"))) || rv != pr) continue;
                found = 1;
                CHECK(bbf_jcs_sha256(bj_get(r, "data"), rh) == BBF_OK && eq(rh, bj_str(bj_get(p, "revision_sha256"))));
                CHECK(bbf_jcs_sha256(bj_get(bj_get(r, "data"), "body"), bh) == BBF_OK && eq(bh, bj_str(bj_get(p, "body_sha256"))));
            }
            CHECK(found);
        }
    }
    {   /* TC-05 */
        char *t4 = NULL, msg[256];
        bj_doc *pd = load("projects.json", &t4, &e);
        int np = 0;
        CHECK(pd != NULL);
        if (pd) {
            for (x = bj_get(bj_root(pd), "projects")->child; x; x = x->next) {
                int want = bj_is(bj_get(x, "valid"), BJ_TRUE), r = bbf_jschema_validate("native/subtitle_project.v1.json#/$defs/SubtitleProject", bj_get(x, "body"), msg, sizeof msg);
                CHECK(want ? r == BBF_OK : r == BBF_E_ARG);
                if ((r == BBF_OK) != want) printf("project %s: host validator %d (%s)\n", bj_str(bj_get(x, "name")), r, msg);
                np++;
            }
            bj_free(pd);
        }
        free(t4);
        for (x = bj_get(bj_root(cd), "cases")->child; x; x = x->next)
            if (eq(bj_str(bj_get(bj_get(x, "expect"), "status")), "BBF_OK"))
                CHECK(bbf_jschema_validate("native/subtitle_project.v1.json#/$defs/TranscriptRef", bj_get(x, "transcript_ref"), msg, sizeof msg) == BBF_OK);
        CHECK(np >= 11);
    }
    CHECK(tc06_cases(bj_root(cd), bj_get(bj_root(sd), "rows")));   /* TC-06 */
    CHECK(nj >= 7 && nr >= 27 && nc >= 4 && nt >= 1);
    printf("transcript_conformance=checked jcs=%d rows=%d tampered=%d accepted_cases=%d storage_jcs=%s\n", nj, nr, nt, nc,
#if defined(BB_TC_STORAGE)
           "checked"
#else
           "not-built"
#endif
    );
    bj_free(jd); bj_free(sd); bj_free(cd);
    free(t1); free(t2); free(t3);
    return CHECK_DONE("test_transcript_conformance");
}
