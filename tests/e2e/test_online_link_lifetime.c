/* PH03-INT03 Foundation regression (A-CORE): shared lifetime defect in the link body (reported by the M1 remediation,
 * PR #67, at bbf_app_online.c:687). bj_val raw spans point into the parsed input; the earlier bb_online_link freed the
 * entity list right after bj_parse and then copied dv->raw (heap use-after-free). bb_online__link_body builds the body
 * while the input is alive and frees it after bj_free.
 * Detection: the ASan+UBSan job reports any use after free; on glibc the freed memory is additionally perturbed
 * (M_PERTURB) so a re-introduced early free yields a wrong body in the strict non-sanitized jobs too. No network. */
#include "bbf_app_online.h"
#include "bbf/bbf_core.h"
#include "bbf_check.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__GLIBC__)
#include <malloc.h>
#endif

#define SHA "3abb7c286d63c81eb4181314bfa7f874d9871e2464744183e7efcfc4d8bbc7ab"
#define TENANT "6f1c2a52-6b1e-4f0e-9d6c-2d6a8f0b1c11"

static int body_of(const char *ents_json, char **body, bbf_error *e) {
    char *ents = bbf_strdup(ents_json);   /* owned and consumed by the helper, like bbf_entity_list_json's result */
    return bb_online__link_body(ents, TENANT, body, e);
}

int main(void) {
    bbf_error e;
    char *body = NULL, *big, *ents, *want;
    size_t i, n;
#if defined(__GLIBC__) && defined(M_PERTURB)
    mallopt(M_PERTURB, 0x5a);   /* freed bytes are overwritten: an early free is visible without a sanitizer */
#endif
    /* 1. exact body; data kept verbatim (escapes, nesting, Persian text, spacing) */
    {
        static const char *data = "{\"name\":\"Ws \\\"\\u0645\\\" \xd8\xa8\xd9\x84\xd9\x88\xd8\xa8\xd8\xb1\xdb\x8c\",\"n\":12, \"tags\":[1,2,{\"a\":null}]}";
        char in[1024], exp[1024];
        snprintf(in, sizeof in, "[{\"entity\":\"workspace\",\"entity_id\":\"x\",\"sha256\":\"" SHA "\",\"data\":%s}]", data);
        snprintf(exp, sizeof exp, "{\"tenant_id\":\"" TENANT "\",\"data\":%s,\"sha256\":\"" SHA "\"}", data);
        CHECK_EQ_INT(body_of(in, &body, &e), BBF_OK);
        CHECK(body != NULL && !strcmp(body, exp));
        if (body && strcmp(body, exp)) printf("got  %s\nwant %s\n", body, exp);
        bbf_free(body); body = NULL;
    }
    /* 2. large entity data (the freed block is a large allocation, reused/unmapped differently) */
    n = 300000;
    big = (char *)malloc(n + 64);
    ents = (char *)malloc(n + 256);
    want = (char *)malloc(n + 256);
    CHECK(big && ents && want);
    if (big && ents && want) {
        size_t k = 0;
        big[k++] = '"';
        for (i = 0; i < n; i++) big[k++] = (char)('a' + (i % 26));
        big[k++] = '"';
        big[k] = 0;
        snprintf(ents, n + 256, "[{\"sha256\":\"" SHA "\",\"data\":{\"blob\":%s}}]", big);
        snprintf(want, n + 256, "{\"tenant_id\":\"" TENANT "\",\"data\":{\"blob\":%s},\"sha256\":\"" SHA "\"}", big);
        CHECK_EQ_INT(body_of(ents, &body, &e), BBF_OK);
        CHECK(body != NULL && strlen(body) == strlen(want) && !strcmp(body, want));
        bbf_free(body); body = NULL;
    }
    free(big); free(ents); free(want);
    /* 3. repeated (allocator reuse between iterations) */
    for (i = 0; i < 200; i++) {
        char in[256];
        snprintf(in, sizeof in, "[{\"sha256\":\"" SHA "\",\"data\":{\"i\":%u}}]", (unsigned)i);
        if (body_of(in, &body, &e) != BBF_OK || !body || !strstr(body, "\"data\":{\"i\":") || !strstr(body, "\"sha256\":\"" SHA "\"}")) { CHECK(0); break; }
        bbf_free(body); body = NULL;
    }
    CHECK_EQ_INT(i, 200);
    /* 4. refusals: no body, input still consumed (no leak under LSan) */
    CHECK_EQ_INT(body_of("[]", &body, &e), BBF_E_STATE);
    CHECK(body == NULL);
    CHECK_EQ_INT(body_of("[{\"data\":{}}]", &body, &e), BBF_E_STATE);
    CHECK(body == NULL);
    CHECK_EQ_INT(body_of("[{\"sha256\":\"" SHA "\"}]", &body, &e), BBF_E_STATE);
    CHECK(body == NULL);
    CHECK_EQ_INT(body_of("[{\"sha256\":", &body, &e), BBF_E_FORMAT);
    CHECK(body == NULL);
    CHECK_EQ_INT(bb_online__link_body(NULL, TENANT, &body, &e), BBF_E_ARG);
    printf("int03_link_lifetime=checked\n");
    return CHECK_DONE("test_online_link_lifetime");
}
