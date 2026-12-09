/* E-QA real native module boundary (TB-003/TB-004/TB-007, BB-CORE-018): the A-owned injectable test module is loaded
 * as a real DLL/shared object through bbf_host with an E-authored trust gate. Checks: fail-closed gate outcomes and
 * unmapping on every failure path, id mismatch, retry after failure, require(), non-cooperative work -> TIMEOUT keeps
 * the binary mapped, drained unload unmaps it, repeated lifecycle retention (threads, handles, mapped modules, private
 * bytes) and main-thread affinity (child process, assert builds). Contract: bbf_host.h, bbf_module.h, bbf_platform.h. */
#include "qa.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_platform.h"

#ifndef QA_TEST_MODULE_PATH
#define QA_TEST_MODULE_PATH ""
#define QA_TEST_MODULE_FILE ""
#endif

typedef struct bb_echo_v1 { uint32_t abi, size; char *(*echo)(bbf_module_inst *m, const char *s); void (*free_mem)(void *p); } bb_echo_v1;
typedef struct bb_work_v1 { uint32_t abi, size; void (*set_busy)(bbf_module_inst *m, int n); void (*set_cooperative)(bbf_module_inst *m, int on);
                            int (*cancel_calls)(bbf_module_inst *m); } bb_work_v1;

static const char *gate_path = QA_TEST_MODULE_PATH;   /* what the QA gate hands back */
static int gate_status = BBF_OK, gate_calls;
static int qa_verify(void *u, const char *pkg, char *dll, size_t cap, bbf_error *err) {
    (void)u; (void)pkg; gate_calls++;
    if (gate_status != BBF_OK) return bbf_err(err, gate_status, "trust", "qa gate: refused");
    bbf_strlcpy(dll, gate_path, cap); return BBF_OK;
}
static int qa_state(void *u, const char *pkg, char *v, size_t vc) { (void)u; (void)pkg; if (v && vc) bbf_strlcpy(v, "1.0.0", vc); return BBF_CAP_INSTALLED; }

static bbf_host *g_h;
static int foreign_rc = 12345;
static void foreign_load(void *a) { bbf_error e; (void)a; foreign_rc = bbf_host_load(g_h, "bb.test.echo", &e); }

static bbf_host *mk(bbf_jobs **js, bbf_trust_gate *tg, bbf_error *e) {
    bbf_jobs_config jc; bbf_host_config hc;
    memset(&jc, 0, sizeof jc); jc.abi = 1; jc.size = (uint32_t)sizeof jc; jc.workers = 2;
    *js = bbf_jobs_new(&jc, e);
    memset(tg, 0, sizeof *tg); tg->abi = 1; tg->size = (uint32_t)sizeof *tg; tg->verify_native_entry = qa_verify; tg->package_state = qa_state;
    memset(&hc, 0, sizeof hc); hc.abi = 1; hc.size = (uint32_t)sizeof hc; hc.jobs = *js; hc.trust = tg; hc.locale = "fa";
    return bbf_host_new(&hc, e);
}

int main(int argc, char **argv) {
    bbf_error e; bbf_jobs *js; bbf_trust_gate tg; bbf_host *h; bbf_mod_info mi; int i;
    bbf_platform_init(&e);
    if (argc > 1 && strcmp(argv[1], "--affinity-child") == 0) {
        /* child: main-only call from a foreign thread; with asserts compiled in this must not return normally */
        h = g_h = mk(&js, &tg, &e);
        bbf_host_declare(h, "bb.test.echo", "pkg.echo", NULL);
        qa_run_thread(foreign_load, NULL);
        printf("child: foreign-thread bbf_host_load returned %d\n", foreign_rc);
        return 0;
    }
    qa_begin("dll");
    /* QA fix 2026-12-08: callers must initialise the {abi,size} header (bbf_contract.h); v1 of this suite did not */
    memset(&mi, 0, sizeof mi); mi.abi = 1; mi.size = (uint32_t)sizeof mi;
    if (!QA_TEST_MODULE_PATH[0]) { qa_blocked("DLL-00", "bb_test_module target not available in this build"); return qa_end(); }
    h = mk(&js, &tg, &e);
    if (!h) { qa_gate("DLL-01", e.code == BBF_OK ? BBF_E_INTERNAL : e.code, "bbf_host_new with trust gate", "DLL-02..DLL-14"); return qa_end(); }
    qa_pass("DLL-01", "host with E-authored trust gate");
    qa_expect_status("DLL-02", bbf_host_declare(h, "bb.test.echo", "pkg.echo", NULL), BBF_OK, "declare native module bb.test.echo (package pkg.echo)");
    qa_expect("DLL-03", !bbf_host_is_loaded(h, "bb.test.echo") && !bbf_dl_is_loaded(QA_TEST_MODULE_FILE) && gate_calls == 0,
              "declared: not loaded, not mapped, gate not consulted (lazy)");

    gate_status = BBF_E_VERIFY;
    qa_expect("DLL-04", bbf_host_load(h, "bb.test.echo", &e) == BBF_E_VERIFY && gate_calls == 1 && !bbf_dl_is_loaded(QA_TEST_MODULE_FILE) &&
              bbf_host_info_by_id(h, "bb.test.echo", &mi) == BBF_OK && mi.state == BBF_MOD_FAILED && mi.message[0],
              "gate refusal (tampered inventory) -> VERIFY, FAILED, binary never mapped");
    gate_status = BBF_OK; gate_path = "bbqa-missing-module.dll";
    {   int r = bbf_host_load(h, "bb.test.echo", &e);
        qa_expect("DLL-05", r != BBF_OK && !bbf_dl_is_loaded(QA_TEST_MODULE_FILE), "gate returns a relative/missing path -> load fails (%s)", bbf_status_name(r)); }
    gate_path = QA_TEST_MODULE_PATH;
    bbf_host_declare(h, "bb.test.other", "pkg.other", NULL);
    {   int r = bbf_host_load(h, "bb.test.other", &e);
        qa_expect("DLL-06", r == BBF_E_INCOMPATIBLE && !bbf_dl_is_loaded(QA_TEST_MODULE_FILE),
                  "binary whose descriptor id differs from the declared module -> INCOMPATIBLE and unmapped again (%s)", bbf_status_name(r)); }
    qa_expect("DLL-07", bbf_host_load(h, "bb.test.echo", &e) == BBF_OK && bbf_dl_is_loaded(QA_TEST_MODULE_FILE) &&
              bbf_host_info_by_id(h, "bb.test.echo", &mi) == BBF_OK && mi.state == BBF_MOD_READY && mi.builtin == 0,
              "retry after failures loads the verified DLL (%s)", e.message);
    {
        bbf_module_inst *inst = NULL; char *s = NULL;
        const bb_echo_v1 *t = (const bb_echo_v1 *)bbf_host_require(h, "echo@1", &inst, &e);
        if (t) s = t->echo(inst, "\xd8\xb3\xd9\x84\xd8\xa7\xd9\x85");
        qa_expect("DLL-08", t && s && strcmp(s, "echo:\xd8\xb3\xd9\x84\xd8\xa7\xd9\x85") == 0, "require(echo@1) across the DLL boundary; UTF-8 round trip");
        if (t && s) t->free_mem(s);   /* module-allocated memory freed by the module (allocator ownership) */
    }
    {   /* non-cooperative module work: cancel-and-unload must TIME OUT and keep the binary mapped */
        bbf_module_inst *inst = NULL; const bb_work_v1 *w = (const bb_work_v1 *)bbf_host_require(h, "bb.test.work@1", &inst, &e);
        if (!w) qa_fail("DLL-09", "bb.test.work@1 unavailable (%s)", e.message);
        else {
            int r; w->set_busy(inst, 1); w->set_cooperative(inst, 0);
            r = bbf_host_unload(h, "bb.test.echo", 150, &e);
            qa_expect("DLL-09", r == BBF_E_TIMEOUT && w->cancel_calls(inst) >= 1 && bbf_host_is_loaded(h, "bb.test.echo") &&
                      bbf_dl_is_loaded(QA_TEST_MODULE_FILE), "non-cooperative work -> TIMEOUT, module + binary stay (%s)", bbf_status_name(r));
            qa_expect("DLL-10", w->cancel_calls(inst) >= 1 && bbf_host_unload_if_idle(h, "bb.test.echo", &e) == BBF_E_BUSY,
                      "after TIMEOUT the instance is still callable and unload_if_idle stays BUSY");
            w->set_busy(inst, 0); w->set_cooperative(inst, 1);
            r = bbf_host_unload(h, "bb.test.echo", 2000, &e);
            qa_expect("DLL-11", r == BBF_OK && !bbf_host_is_loaded(h, "bb.test.echo") && !bbf_dl_is_loaded(QA_TEST_MODULE_FILE),
                      "drained unload -> OK and the binary is unmapped");
        }
    }
    {   /* retention over repeated real DLL lifecycles (TB-007) */
        bbf_proc_stats a, b; int ok = 1, sa, sb;
        memset(&a, 0, sizeof a); a.abi = 1; a.size = (uint32_t)sizeof a; b = a;
        for (i = 0; i < 10; i++) { bbf_host_load(h, "bb.test.echo", &e); bbf_host_unload(h, "bb.test.echo", 1000, &e); }   /* warm-up */
        sa = bbf_proc_stats_get(&a);
        for (i = 0; i < 150 && ok; i++) {
            bbf_module_inst *inst = NULL;
            if (bbf_host_load(h, "bb.test.echo", &e) != BBF_OK || !bbf_host_require(h, "echo@1", &inst, &e)) ok = 0;
            if (bbf_host_unload(h, "bb.test.echo", 1000, &e) != BBF_OK || bbf_dl_is_loaded(QA_TEST_MODULE_FILE)) ok = 0;
        }
        sb = bbf_proc_stats_get(&b);
        qa_expect("DLL-12", ok, "150 load -> require -> unload cycles over the DLL boundary, unmapped after each");
        if (sa != BBF_OK || sb != BBF_OK) qa_fail("DLL-13", "process statistics unavailable (%s)", bbf_status_name(sa != BBF_OK ? sa : sb));
        else {
            long long dpriv = (long long)b.private_bytes - (long long)a.private_bytes;
            printf("   retention: threads %d->%d handles %d->%d modules %d->%d private %llu->%llu ws %llu->%llu\n", a.threads, b.threads,
                   a.handles, b.handles, a.loaded_modules, b.loaded_modules, (unsigned long long)a.private_bytes,
                   (unsigned long long)b.private_bytes, (unsigned long long)a.working_set, (unsigned long long)b.working_set);
            qa_expect("DLL-13", b.threads == a.threads && b.loaded_modules == a.loaded_modules && b.handles <= a.handles + 2 &&
                      dpriv < 1024 * 1024, "no thread, module or handle growth; private bytes growth %lld B < 1 MiB", dpriv);
        }
    }
    bbf_host_load(h, "bb.test.echo", &e);
    bbf_host_free(h); bbf_jobs_free(js);
    qa_expect("DLL-14", !bbf_dl_is_loaded(QA_TEST_MODULE_FILE), "host_free unmaps loaded native modules");
#if defined(QA_ASSERTS)
    {
        int code = 0, r = qa_spawn_self(argv[0], "--affinity-child", &code);
        qa_expect("DLL-15", r == 1, "main-only bbf_host_load from a foreign thread aborts in an assert build (F-03): spawn=%d code=%d", r, code);
    }
#else
    printf("   note: DLL-15 thread-affinity assert runs only in BB_ASSERTS builds (asserts compiled out here by design)\n");
#endif
    return qa_end();
}
