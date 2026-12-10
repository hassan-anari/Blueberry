/* PH04-AB-M1-QA01 (owner: E-QA) — root-cause probe for the intermittent Windows access violation of the author's
 * test_bridge_ctl (QA run 48507044041) and the QA run-1 crash of qa_m1_bridge.
 * Hypothesis QA-M1-F06: bb_brc_free() leaves the controller's raw requests in flight inside the model; when the model
 * later drops them (bb_agent_free / bb_agent_set_transport / completion) it calls bb_brc's completion callback on freed
 * memory. Built twice from the author's UNCHANGED test (included):
 *   qa_ctl_teardown_asis   : the author's test as is, stdout unbuffered (shows the last step reached)
 *   qa_ctl_teardown_defer  : identical, except every bb_brc_free() is deferred until after the last bb_agent_free()
 * Run with freed-memory poisoning (glibc MALLOC_PERTURB_ on Linux; the Windows heap does it by chance): if as-is
 * crashes and defer passes, the teardown order is the cause. */
#include <stdio.h>
#include <stdlib.h>
#include "bb_bridge_ctl.h"   /* declared before the redirect below (include guard keeps the real prototype) */
#if QA_DEFER
static bb_brc *qa_deferred[64];
static int qa_ndeferred;
static void qa_defer_brc_free(bb_brc *c) { if (c && qa_ndeferred < 64) qa_deferred[qa_ndeferred++] = c; }
#define bb_brc_free qa_defer_brc_free
#endif
#define main qa_author_bridge_ctl_main
#include "test_bridge_ctl.c"
#undef main
#if QA_DEFER
#undef bb_brc_free
#endif
int main(void) {
    int rc;
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    rc = qa_author_bridge_ctl_main();
#if QA_DEFER
    {
        int i;
        for (i = 0; i < qa_ndeferred; i++) bb_brc_free(qa_deferred[i]);
        printf("QA INFO deferred %d controller frees until after the models were freed\n", qa_ndeferred);
    }
#endif
    printf("QA-SUMMARY qa_ctl_teardown defer=%d author_rc=%d\n", QA_DEFER, rc);
    return rc;
}
