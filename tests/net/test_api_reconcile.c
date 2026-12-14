/* PH03-CR-001: revision-aware reconciliation boundary. Every (query, answer) pair the contract reference model produces
 * for contracts/v1/fixtures/sync (tests/net/vectors/reconcile_v1.json, tools/ci/gen_reconcile_vectors.py) must map to the
 * SPEC §4.6 outbox transition; tampered answers must never become `succeeded` or `pending`. Owner: A-CORE. */
#include "bbf/bbf_api.h"
#include "bbf/bbf_platform.h"
#include "../contract/bbf_check.h"
#include "../../src/net/bbf_json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int decide(const bj_val *q, const char *ans, size_t len, bbf_api_reconcile_decision *o) {
    bbf_api_reconcile_query rq;
    memset(&rq, 0, sizeof rq);
    rq.abi = 1; rq.size = sizeof rq;
    rq.idempotency_key = bj_str(bj_get(q, "idempotency_key"));
    rq.op_id = bj_str(bj_get(q, "op_id"));
    rq.entity = bj_str(bj_get(q, "entity"));
    rq.entity_id = bj_str(bj_get(q, "entity_id"));
    bj_int(bj_get(q, "entity_rev"), &rq.entity_rev);
    rq.is_delete = !strcmp(bj_str(bj_get(q, "op")), "delete");
    rq.sha256 = bj_str(bj_get(q, "sha256"));
    memset(o, 0, sizeof *o);
    o->abi = 1; o->size = sizeof *o;
    return bbf_api_reconcile_decide(&rq, ans, len, o);
}

static char *replace(const char *s, size_t n, const char *from, const char *to, size_t *on) {
    char *src = (char *)malloc(n + 1), *o;
    const char *p;
    memcpy(src, s, n);
    src[n] = 0;                                 /* raw spans are not NUL-terminated */
    if (!(p = strstr(src, from))) { free(src); return NULL; }
    o = (char *)malloc(n + strlen(to) + 1);
    memcpy(o, src, (size_t)(p - src));
    strcpy(o + (p - src), to);
    strcat(o, p + strlen(from));
    free(src);
    *on = strlen(o);
    return o;
}

int main(void) {
    char path[1024], *raw = NULL;
    size_t rl = 0;
    bj_doc *d;
    const bj_val *v;
    int n = 0, by[6] = { 0 };
    snprintf(path, sizeof path, "%s/vectors/reconcile_v1.json", BB_TESTS_NET_DIR);
    CHECK(bbf_read_file(path, &raw, &rl) == BBF_OK);
    d = bj_parse(raw, rl, 32, NULL);
    CHECK(d != NULL);
    if (!d) return CHECK_DONE("test_api_reconcile");
    for (v = bj_get(bj_root(d), "vectors")->child; v; v = v->next) {
        const bj_val *q = bj_get(v, "query"), *res = bj_get(v, "result");
        const char *outbox = bj_str(bj_get(v, "outbox"));
        int same = bj_is(bj_get(v, "same_effect"), BJ_TRUE), want;
        bbf_api_reconcile_decision o;
        CHECK_EQ_INT(decide(q, res->raw, res->rawlen, &o), BBF_OK);
        want = !strcmp(outbox, "succeeded") ? BBF_API_RECONCILE_SUCCEEDED : !strcmp(outbox, "pending") ? BBF_API_RECONCILE_PENDING :
               !strcmp(outbox, "unknown") ? BBF_API_RECONCILE_STAY_UNKNOWN : same ? BBF_API_RECONCILE_CONFLICT_SAME_EFFECT : BBF_API_RECONCILE_CONFLICT;
        if (o.outcome != want) printf("vector %s: outcome %d, expected %d (%s)\n", bj_str(bj_get(v, "fixture")), o.outcome, want, o.reason);
        CHECK_EQ_INT(o.outcome, want);
        by[o.outcome]++;
        n++;
        if (o.outcome == BBF_API_RECONCILE_SUCCEEDED) {
            int64_t rev = 0;
            bj_int(bj_get(q, "entity_rev"), &rev);
            CHECK_EQ_INT(o.acked_rev, rev);
            /* tamper: another digest, another rev, another op id -> never succeeded */
            {
                size_t tn;
                char revs[64], revt[64];
                char *t;
                snprintf(revs, sizeof revs, "\"acked_rev\": %lld", (long long)rev);
                snprintf(revt, sizeof revt, "\"acked_rev\": %lld", (long long)rev + 1);
                t = replace(res->raw, res->rawlen, revs, revt, &tn);
                CHECK(t != NULL);
                if (t) { CHECK_EQ_INT(decide(q, t, tn, &o), BBF_OK); CHECK_EQ_INT(o.outcome, BBF_API_RECONCILE_CONFLICT); free(t); }
                t = replace(res->raw, res->rawlen, "\"op_id\": \"", "\"op_id\": \"0", &tn);
                if (t) { CHECK_EQ_INT(decide(q, t, tn, &o), BBF_OK); CHECK_EQ_INT(o.outcome, BBF_API_RECONCILE_CONFLICT); free(t); }
            }
        }
        if (o.outcome == BBF_API_RECONCILE_PENDING) {
            size_t tn;
            char *t = replace(res->raw, res->rawlen, "\"evidence\": \"revision_history\"", "\"evidence\": \"none\"", &tn);
            CHECK(t != NULL);
            if (t) { CHECK_EQ_INT(decide(q, t, tn, &o), BBF_OK); CHECK_EQ_INT(o.outcome, BBF_API_RECONCILE_CONFLICT); free(t); }   /* no guessing */
        }
    }
    printf("reconcile_vectors=%d succeeded=%d pending=%d unknown=%d conflict=%d same_effect=%d\n", n, by[1], by[2], by[3], by[4], by[5]);
    CHECK(n >= 14 && by[1] && by[2] && by[3] && by[4] && by[5]);
    /* unknown state, missing members, garbage -> conflict, never resent */
    {
        const bj_val *q = bj_get(bj_get(bj_root(d), "vectors")->child, "query");
        bbf_api_reconcile_decision o;
        char buf[1024];
        snprintf(buf, sizeof buf, "{\"idempotency_key\":\"%s\",\"op_id\":\"%s\",\"state\":\"teleported\",\"evidence\":\"none\",\"acked_rev\":null,"
                 "\"acked_sha256\":null,\"server_seq\":null,\"server_head\":null,\"same_effect\":null}", bj_str(bj_get(q, "idempotency_key")), bj_str(bj_get(q, "op_id")));
        CHECK_EQ_INT(decide(q, buf, strlen(buf), &o), BBF_OK);
        CHECK_EQ_INT(o.outcome, BBF_API_RECONCILE_CONFLICT);
        CHECK_EQ_INT(decide(q, "{\"state\":\"applied\"}", 19, &o), BBF_OK);
        CHECK_EQ_INT(o.outcome, BBF_API_RECONCILE_CONFLICT);
        CHECK_EQ_INT(decide(q, "not json", 8, &o), BBF_OK);
        CHECK_EQ_INT(o.outcome, BBF_API_RECONCILE_CONFLICT);
        CHECK(!strcmp(o.reason, "unprocessable"));
    }
    bj_free(d);
    bbf_free(raw);
    return CHECK_DONE("test_api_reconcile");
}
