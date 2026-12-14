/* PH04-DISC-I02 (admission point DA-5): the pure canonical source key in BOTH storage configurations.
 * bbf_research_source_key needs no store and no SQLite; bb_stg_research_key.c is compiled into the real store and into
 * the BB_FETCH_DEPS=OFF stub archive, so this test runs the same RS-I vectors (research_key_vectors.h) in both and
 * requires the same keys and the same refusals. In the stub configuration (BB_RS_STUB) it also checks that every
 * function that needs a store is BBF_E_NOT_IMPLEMENTED (never success), owned results NULL, out-parameters cleared, and
 * that a bbf_rev_ref failing the abi / size gate is BBF_E_ARG and left untouched, as in the real build. */
#include "bbf/bbf_storage_research.h"
#include "bbf_check.h"
#include <stdio.h>
#include <string.h>

static int keys(void) {
#include "research_key_vectors.h"
    char k[BBF_RESEARCH_KEY_MAX], k2[BBF_RESEARCH_KEY_MAX];
    bbf_error e;
    size_t i;
    int n = 0;
    for (i = 0; i < sizeof v / sizeof v[0]; i++, n++) {
        int rc = bbf_research_source_key(v[i][0], k, &e);
        CHECK(rc == BBF_OK && !strcmp(k, v[i][1]));
        if (rc || strcmp(k, v[i][1])) printf("  key '%s' -> %d '%s' (want '%s')\n", v[i][0], rc, k, v[i][1]);
    }
    for (i = 0; bad[i]; i++, n++) CHECK(bbf_research_source_key(bad[i], k, &e) == BBF_E_ARG && k[0] == 0);
    for (i = 0; i < sizeof apart / sizeof apart[0]; i++, n++)
        CHECK(bbf_research_source_key(apart[i][0], k, &e) == BBF_OK && bbf_research_source_key(apart[i][1], k2, &e) == BBF_OK && strcmp(k, k2) != 0);
    CHECK(bbf_research_source_key(NULL, k, &e) == BBF_E_ARG);
    return n;
}

int main(void) {
    int n = keys();
#if defined(BB_RS_STUB)
    {
        bbf_error e;
        bbf_scope sc;
        bbf_rev_ref out, bad;
        char id[37];
        memset(&sc, 0, sizeof sc);
        BBF_STRUCT_INIT_HEADER(out, bbf_rev_ref, 1);
        memset(&bad, 0, sizeof bad);
        bad.rev = 7;
        out.rev = 9; id[0] = 'x';
        CHECK(bbf_research_create(NULL, &sc, "research_session", "{}", id, &out, &e) == BBF_E_NOT_IMPLEMENTED && out.rev == 0 && id[0] == 0);
        id[0] = 'x';
        CHECK(bbf_research_create(NULL, &sc, "research_session", "{}", id, &bad, &e) == BBF_E_ARG && bad.rev == 7 && id[0] == 0);
        out.rev = 9;
        CHECK(bbf_research_update(NULL, &sc, "research_session", "x", 1, "x", "{}", &out, &e) == BBF_E_NOT_IMPLEMENTED && out.rev == 0);
        CHECK(bbf_research_update(NULL, &sc, "research_session", "x", 1, "x", "{}", &bad, &e) == BBF_E_ARG && bad.rev == 7);
        CHECK(bbf_research_delete(NULL, &sc, "research_session", "x", 1, "x", &e) == BBF_E_NOT_IMPLEMENTED);
        CHECK(bbf_research_get_json(NULL, &sc, "research_session", "x", &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
        CHECK(bbf_research_list_json(NULL, &sc, "research_session", 0, NULL, BBF_RESEARCH_PAGE_MAX, &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
        CHECK(bbf_research_history_json(NULL, &sc, "research_session", "x", NULL, 1, &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
        printf("RS-K stub: store functions NOT_IMPLEMENTED, rev_ref gate BBF_E_ARG as in the real build\n");
    }
#endif
    printf("RS-K source key (%s configuration): %d vectors identical to the real build\n",
#if defined(BB_RS_STUB)
           "stub",
#else
           "real",
#endif
           n);
    return CHECK_DONE("test_storage_research_key");
}
