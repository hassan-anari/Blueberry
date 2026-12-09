/* Heavy suite (label heavy, CI dispatch only): module lifecycle soak over the real DLL boundary (TB-004 / TB-007).
 * N load -> require -> job -> unload cycles; after a warm-up the process must not accumulate threads, handles,
 * mapped modules or working set. Reports measured numbers; thresholds are deliberately generous engineering bounds,
 * not product targets. Owner: A-CORE. */
#include "bbf/bbf_host.h"
#include "bbf/bbf_platform.h"
#include "../contract/bbf_check.h"
#include <stdlib.h>
#include <string.h>

static int fx_verify(void *u, const char *pkg, char *dll, size_t cap, bbf_error *err) {
    (void)u; (void)err; (void)pkg;
    bbf_strlcpy(dll, BB_TEST_MODULE_PATH, cap);
    return BBF_OK;
}
static int fx_state(void *u, const char *pkg, char *ver, size_t vcap) { (void)u; (void)pkg; bbf_strlcpy(ver, "1.0.0", vcap); return BBF_CAP_INSTALLED; }
static int job(bbf_job *j, void *arg) { (void)j; (*(volatile int *)arg)++; return BBF_OK; }

int main(int argc, char **argv) {
    bbf_error e;
    bbf_jobs_config jc;
    bbf_host_config hc;
    bbf_trust_gate tg;
    bbf_jobs *js;
    bbf_host *h;
    bbf_proc_stats warm, end;
    volatile int ran = 0;
    int cycles = argc > 1 ? atoi(argv[1]) : 300, i;
    double t0;
    CHECK(bbf_platform_init(&e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 2;
    js = bbf_jobs_new(&jc, &e);
    BBF_STRUCT_INIT_HEADER(tg, bbf_trust_gate, 1);
    tg.verify_native_entry = fx_verify;
    tg.package_state = fx_state;
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1);
    hc.jobs = js;
    hc.trust = &tg;
    h = bbf_host_new(&hc, &e);
    CHECK(h && bbf_host_declare(h, "bb.test.echo", "pkg.echo", NULL) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(warm, bbf_proc_stats, 1);
    BBF_STRUCT_INIT_HEADER(end, bbf_proc_stats, 1);
    t0 = bbf_now();
    for (i = 0; i < cycles; i++) {
        bbf_module_inst *inst;
        bbf_job *j;
        if (!bbf_host_require(h, "echo@1", &inst, &e)) { CHECK(0); break; }
        j = bbf_host_submit(h, "bb.test.echo", "soak", job, (void *)&ran, &e);
        bbf_job_wait(j, 5000);
        bbf_job_release(j);
        if (bbf_host_unload(h, "bb.test.echo", 5000, &e) != BBF_OK) { CHECK(0); break; }
        if (i == 20) bbf_proc_stats_get(&warm);
    }
    bbf_proc_stats_get(&end);
    printf("soak cycles=%d elapsed_s=%.2f ran=%d\n", cycles, bbf_now() - t0, (int)ran);
    printf("soak warm: threads=%d handles=%d modules=%d ws=%llu\n", warm.threads, warm.handles, warm.loaded_modules,
           (unsigned long long)warm.working_set);
    printf("soak end:  threads=%d handles=%d modules=%d ws=%llu\n", end.threads, end.handles, end.loaded_modules,
           (unsigned long long)end.working_set);
    CHECK(ran == cycles);
    CHECK(!bbf_dl_is_loaded(BB_TEST_MODULE_FILE));
    CHECK(end.threads <= warm.threads);
    CHECK(end.handles <= warm.handles + 8);
    CHECK(end.loaded_modules <= warm.loaded_modules);
    CHECK(end.working_set <= warm.working_set + 8u * 1024u * 1024u);
    bbf_host_free(h);
    bbf_jobs_free(js);
    return CHECK_DONE("test_lifecycle_soak");
}
