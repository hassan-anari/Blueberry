/* PH03-CR-001: SSE byte parser + envelope/seq tracker against every contracts/v1/fixtures/sse case, whole and in
 * 1/2/3/7/64/1000-byte chunks (1 byte splits every UTF-8 sequence and every CRLF). Owner: A-CORE. Pure code: the same
 * functions run inside the transport (test_api_transport covers them over real sockets / WinHTTP). */
#include "bbf/bbf_api.h"
#include "bbf/bbf_platform.h"
#include "../contract/bbf_check.h"
#include "../../src/net/bbf_json.h"
#include "../../src/net/bbf_sse.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct run {
    const char *stream;
    int64_t last;
    int64_t applied[64], dups[64], ignored[64];
    int na, nd, ni;
    const char *result;
    unsigned frames;
} run;

static int on_frame(void *u, const char *id, const char *event, const char *data, size_t len) {
    run *r = (run *)u;
    bbf_api_frame_info fi;
    int res = bbf_api_sse_frame(r->stream, &r->last, id, event, data, len, &fi);
    r->frames++;
    switch (res) {
        case BBF_API_FRAME_APPLY: if (r->na < 64) r->applied[r->na++] = fi.seq; return 0;
        case BBF_API_FRAME_DUPLICATE: if (r->nd < 64) r->dups[r->nd++] = fi.seq; return 0;
        case BBF_API_FRAME_IGNORED: if (r->ni < 64) r->ignored[r->ni++] = fi.seq; return 0;
        case BBF_API_FRAME_RESET: if (r->na < 64) r->applied[r->na++] = fi.seq; r->result = "reset"; return 1;
        case BBF_API_FRAME_GAP: r->result = "gap"; return 1;
        case BBF_API_FRAME_UNSUPPORTED: if (r->ni < 64) r->ignored[r->ni++] = fi.seq; r->result = "unsupported"; return 1;
        default: r->result = "malformed"; return 1;
    }
}

static int list_eq(const bj_val *want, const int64_t *got, int n) {
    const bj_val *c;
    int i = 0;
    if (!want) return n == 0;
    for (c = want->child; c; c = c->next, i++) { int64_t v; if (i >= n || !bj_int(c, &v) || v != got[i]) return 0; }
    return i == n;
}

int main(void) {
    char path[1024], *cases = NULL;
    size_t clen = 0;
    bj_doc *d;
    const bj_val *s;
    int ncase = 0, nrun = 0;
    static const size_t chunks[] = { 0, 1, 2, 3, 7, 64, 1000 };
    snprintf(path, sizeof path, "%s/fixtures/sse/cases.json", BB_CONTRACTS_DIR);
    CHECK(bbf_read_file(path, &cases, &clen) == BBF_OK);
    d = bj_parse(cases, clen, 32, NULL);
    CHECK(d != NULL);
    if (!d) return CHECK_DONE("test_api_sse");
    for (s = bj_get(bj_root(d), "streams")->child; s; s = s->next) {
        const char *file = bj_str(bj_get(s, "file")), *stream = bj_str(bj_get(s, "stream"));
        const bj_val *ex = bj_get(s, "expect");
        const char *want = bj_str(bj_get(ex, "result"));
        int64_t last0 = 0, lm = 65536, em = 65536;
        char *raw = NULL;
        size_t rl = 0, k;
        bj_int(bj_get(s, "last_seq"), &last0);
        bj_int(bj_get(s, "line_max"), &lm);
        bj_int(bj_get(s, "event_max"), &em);
        snprintf(path, sizeof path, "%s/fixtures/sse/%s", BB_CONTRACTS_DIR, file);
        CHECK(bbf_read_file(path, &raw, &rl) == BBF_OK);
        ncase++;
        for (k = 0; k < sizeof chunks / sizeof chunks[0]; k++) {
            run r;
            bbf_sse_parser p;
            size_t off = 0, step = chunks[k] ? chunks[k] : (rl ? rl : 1);
            int perr = 0;
            memset(&r, 0, sizeof r);
            r.stream = stream;
            r.last = last0;
            r.result = "ok";
            CHECK(bbf_sse_init(&p, (size_t)lm, (size_t)em, on_frame, &r) == BBF_OK);
            while (off < rl && !perr) {
                size_t n = rl - off < step ? rl - off : step;
                perr = bbf_sse_feed(&p, raw + off, n);
                off += n;
            }
            if (!perr) perr = bbf_sse_end(&p);
            if (perr == BBF_SSE_ERR_UTF8) r.result = "invalid_utf8";
            else if (perr == BBF_SSE_ERR_OVERSIZED) r.result = "oversized";
            bbf_sse_free(&p);
            nrun++;
            if (strcmp(r.result, want) != 0) printf("case %s chunk %u: result %s, expected %s\n", file, (unsigned)step, r.result, want);
            CHECK(!strcmp(r.result, want));
            if (bj_get(ex, "applied") || !strcmp(want, "ok")) {
                int ok = list_eq(bj_get(ex, "applied"), r.applied, r.na);
                if (!ok) printf("case %s chunk %u: applied mismatch (%d)\n", file, (unsigned)step, r.na);
                CHECK(ok);
            }
            if (bj_get(ex, "duplicates")) CHECK(list_eq(bj_get(ex, "duplicates"), r.dups, r.nd));
            if (bj_get(ex, "ignored")) CHECK(list_eq(bj_get(ex, "ignored"), r.ignored, r.ni));
            if (bj_get(ex, "heartbeats")) { int64_t hb; bj_int(bj_get(ex, "heartbeats"), &hb); CHECK(p.comments == (unsigned)hb); }
        }
        bbf_free(raw);
    }
    printf("sse_fixture_cases=%d runs=%d chunkings=1,2,3,7,64,1000,whole\n", ncase, nrun);
    CHECK(ncase >= 20);
    /* tracker unit rules beyond the fixtures */
    {
        int64_t last = 0;
        const char *st = "scope:6f1c2a4e-8b7d-4c3e-9a21-5d4e3f2a1b0c";
        const char *ok = "{\"schema_version\":1,\"stream\":\"scope:6f1c2a4e-8b7d-4c3e-9a21-5d4e3f2a1b0c\",\"seq\":1,\"type\":\"job.updated\",\"created_at\":\"2026-12-09T06:00:00.123Z\",\"data\":{}}";
        CHECK_EQ_INT(bbf_api_sse_frame(st, &last, "1", "job.updated", ok, strlen(ok), NULL), BBF_API_FRAME_APPLY);
        CHECK_EQ_INT(last, 1);
        last = 0;
        CHECK_EQ_INT(bbf_api_sse_frame(st, &last, "01", "job.updated", ok, strlen(ok), NULL), BBF_API_FRAME_MALFORMED);   /* id must equal seq exactly */
        CHECK_EQ_INT(bbf_api_sse_frame(st, &last, NULL, "job.updated", ok, strlen(ok), NULL), BBF_API_FRAME_MALFORMED);
        CHECK_EQ_INT(bbf_api_sse_frame("scope:6f1c2a4e-8b7d-4c3e-9a21-5d4e3f2a1b0d", &last, "1", "job.updated", ok, strlen(ok), NULL), BBF_API_FRAME_MALFORMED);
        {
            const char *dup = "{\"schema_version\":1,\"schema_version\":1,\"stream\":\"scope:6f1c2a4e-8b7d-4c3e-9a21-5d4e3f2a1b0c\",\"seq\":1,\"type\":\"job.updated\",\"created_at\":\"2026-12-09T06:00:00Z\",\"data\":{}}";
            const char *badts = "{\"schema_version\":1,\"stream\":\"scope:6f1c2a4e-8b7d-4c3e-9a21-5d4e3f2a1b0c\",\"seq\":1,\"type\":\"job.updated\",\"created_at\":\"2026-12-09T06:00:00+00:00\",\"data\":{}}";
            const char *mu = "{\"schema_version\":1,\"stream\":\"scope:6f1c2a4e-8b7d-4c3e-9a21-5d4e3f2a1b0c\",\"seq\":1,\"type\":\"job.updated\",\"created_at\":\"2026-12-09T06:00:00Z\",\"data\":{},\"must_understand\":\"yes\"}";
            CHECK_EQ_INT(bbf_api_sse_frame(st, &last, "1", "job.updated", dup, strlen(dup), NULL), BBF_API_FRAME_MALFORMED);
            CHECK_EQ_INT(bbf_api_sse_frame(st, &last, "1", "job.updated", badts, strlen(badts), NULL), BBF_API_FRAME_MALFORMED);
            CHECK_EQ_INT(bbf_api_sse_frame(st, &last, "1", "job.updated", mu, strlen(mu), NULL), BBF_API_FRAME_MALFORMED);
        }
        CHECK(bbf_api_event_type_known("stream.reset") && !bbf_api_event_type_known("plan.teleported"));
    }
    bj_free(d);
    bbf_free(cases);
    return CHECK_DONE("test_api_sse");
}
