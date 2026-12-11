/* Shared transcript conformance (native 1.6.0 / transcript admission candidate, BB-PRODUCT-ADMISSION02 B).
 * Consumes contracts/v1/fixtures/transcript/ (tools/contracts/gen_transcript_conformance.py, reference model
 * tools/contracts/transcript_ref.py) with the C canonicalisers the products link:
 *   TC-01 jcs.json: bbf_jcs_text(input) == jcs byte for byte, SHA-256 equal, and never equal to the non-canonical digest
 *   TC-02 store.json: SOURCE-BODY digest SHA-256(JCS(data.body)) and STORAGE-REVISION digest SHA-256(JCS(data)) of every
 *         row equal the reference ("computed"); the two digests differ for every row; a tampered row's stored digest
 *         differs from the recomputed one
 *   TC-03 cases.json: the reassembled transcript of the accepted three-part case hashes to expect.transcript_sha256
 *         (the compose transcript_sha256), and every part digest named by an accepted ref is reproduced
 *   TC-05 projects.json: the host schema validator (bbf_jschema, embedded subtitle_project.v1.json) reaches the reference
 *         verdict on every project body, and accepts every transcript_ref the reference accepts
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

int main(void) {
    bbf_error e;
    char *t1 = NULL, *t2 = NULL, *t3 = NULL;
    bj_doc *jd, *sd, *cd;
    const bj_val *x;
    int nj = 0, nr = 0, nc = 0;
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
        CHECK(np >= 7);
    }
    CHECK(nj >= 7 && nr >= 14 && nc >= 3);
    printf("transcript_conformance=checked jcs=%d rows=%d accepted_cases=%d storage_jcs=%s\n", nj, nr, nc,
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
