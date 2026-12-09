/* Reproduces the E04 call sequence against an unmodified core with a builtin module (no engine needed). */
#include "bbf/bbf_registry.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
struct bbf_module_inst { int dummy; };
static int create(const bbf_host_api *h, const char *d, bbf_module_inst **o, char *e, size_t el) { (void)h;(void)d;(void)e;(void)el; *o = calloc(1, sizeof **o); return 0; }
static void destroy(bbf_module_inst *m) { free(m); }
static const void *query(bbf_module_inst *m, const char *c) { (void)m; (void)c; return "cap"; }
static int aw(bbf_module_inst *m) { (void)m; return 0; }
static void ca(bbf_module_inst *m) { (void)m; }
static void res(bbf_module_inst *m, bbf_mod_resources *r) { (void)m; (void)r; }
static const bbf_module_desc D = { BBF_MODULE_ABI, sizeof(bbf_module_desc), "fake", "1.0.0", 1, 0, "fake@1", "", create, destroy, query, aw, ca, res };
static volatile int ran;
static int job(bbf_job *j, void *a) { (void)a; ran = 1; while (!bbf_job_cancelled(j)) bbf_sleep_ms(1); return BBF_CANCELLED; }
int main(void) {
    bbf_jobs *js = bbf_jobs_new(1); bbf_registry *r = bbf_registry_new(NULL, js, NULL); bbf_error e; bbf_module_inst *inst; bbf_job *j; int rc;
    bbf_registry_declare(r, "fake", NULL, &D);
    printf("require -> %p\n", bbf_registry_require(r, "fake@1", &inst, &e));
    j = bbf_registry_submit(r, "fake", "t1", job, NULL);
    rc = bbf_registry_unload(r, "fake", 50, &e);
    printf("unload(50) during job -> %s (%d); job ran=%d done=%d result=%s\n", bbf_status_name(rc), rc, ran, bbf_job_done(j), bbf_status_name(bbf_job_result(j)));
    bbf_job_release(j);
    j = bbf_registry_submit(r, "fake", "t2", job, NULL);
    printf("second submit -> %p\n", (void *)j); fflush(stdout);
    bbf_job_wait(j, 1000);   /* E04 does this unconditionally */
    printf("not reached\n");
    return 0;
}
