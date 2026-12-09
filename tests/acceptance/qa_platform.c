/* E-QA platform seam: init/main thread, threads + sync (TB-004 no idle spin), UTF-8 filesystem, atomic write,
 * disk space + disk-full fault (TB-006), data roots, dynamic loading negatives, crash point, process stats (TB-007).
 * Contract: bbf_platform.h. Services declared NOT_IMPLEMENTED at G0 report BLOCKED. */
#include "qa.h"
#include "bbf/bbf_platform.h"

static int other_is_main = -1;
static void probe_main(void *a) { (void)a; other_is_main = bbf_thread_is_main(); }

typedef struct { bbf_mutex *m; bbf_cond *c; volatile int flag; } qa_sig;
static void signaller(void *p) { qa_sig *s = (qa_sig *)p; qa_sleep_ms(50); bbf_mutex_lock(s->m); s->flag = 1; bbf_cond_signal(s->c); bbf_mutex_unlock(s->m); }
static volatile int thread_ran;
static void set_flag(void *p) { (void)p; thread_ran = 1; }

int main(void) {
    bbf_error e; char dir[512], p1[700], p2[1024]; int st;
    qa_begin("platform");
    qa_expect_status("PLT-01", bbf_platform_init(&e), BBF_OK, "bbf_platform_init");
    qa_expect("PLT-02", bbf_platform_tag() && (strcmp(bbf_platform_tag(), "windows-x64") == 0 || strncmp(bbf_platform_tag(), "linux-", 6) == 0),
              "platform tag %s", bbf_platform_tag() ? bbf_platform_tag() : "NULL");
    {
        double t0 = bbf_now(); int64_t u = bbf_unix_ms(); qa_sleep_ms(20);
        qa_expect("PLT-03", bbf_now() - t0 >= 0.015 && u > 1735689600000LL, "monotonic clock advances; UTC ms plausible (>2025)");
    }
    qa_expect("THR-01", bbf_thread_is_main() == 1, "init thread is main");
    qa_run_thread(probe_main, NULL);
    if (other_is_main == 0) qa_pass("THR-02", "foreign thread is not main (thread-affinity basis, TB-004)");
    else qa_fail("THR-02", "bbf_thread_is_main() returned %d on a foreign thread", other_is_main);

    {
        bbf_thread *t; thread_ran = 0; t = bbf_thread_start(set_flag, NULL);
        if (!t) qa_blocked("THR-03", "bbf_thread_start returned NULL (not implemented at G0)");
        else qa_expect("THR-03", bbf_thread_join(t) == BBF_OK && thread_ran == 1, "thread start/join");
        qa_expect("THR-04", bbf_thread_join(NULL) == BBF_E_ARG, "join(NULL) -> ARG");
    }
    {
        qa_sig s; s.m = bbf_mutex_new(); s.c = bbf_cond_new(); s.flag = 0;
        if (!s.m || !s.c) qa_blocked("SYNC-01", "mutex/condition variable not implemented (A1); TB-004 wait semantics not run");
        else {
            double w0 = qa_wall(), c0 = qa_cpu(); int r;
            bbf_mutex_lock(s.m); r = bbf_cond_wait(s.c, s.m, 200); bbf_mutex_unlock(s.m);
            qa_expect("SYNC-01", r == BBF_E_TIMEOUT && qa_wall() - w0 >= 0.15, "cond_wait times out with BBF_E_TIMEOUT after ~200 ms");
            qa_expect("SYNC-02", qa_cpu() - c0 < 0.05, "timed wait does not spin (cpu %.3f s)", qa_cpu() - c0);
            {
                bbf_thread *t = bbf_thread_start(signaller, &s); double w1 = qa_wall();
                bbf_mutex_lock(s.m); while (!s.flag) { if (bbf_cond_wait(s.c, s.m, 2000) == BBF_E_TIMEOUT) break; } bbf_mutex_unlock(s.m);
                qa_expect("SYNC-03", s.flag == 1 && qa_wall() - w1 < 1.5, "signal wakes the waiter");
                if (t) bbf_thread_join(t);
            }
        }
        if (s.c) bbf_cond_free(s.c);
        if (s.m) bbf_mutex_free(s.m);
        qa_expect("SYNC-04", bbf_cond_wait(NULL, NULL, 0) == BBF_E_ARG, "cond_wait(NULL) -> ARG");
    }

    if (qa_tmpdir(dir, sizeof dir, "fs") != 0) { qa_fail("FS-00", "temp dir"); return qa_end(); }
    snprintf(p1, sizeof p1, "%s/\xd9\xbe\xd8\xb1\xd9\x88\xda\x98\xd9\x87/sub", dir);   /* پروژه/sub */
    st = bbf_mkdirs(p1);
    if (qa_gate("FS-01", st, "bbf_mkdirs (UTF-8 Persian path)", "FS-02..FS-09")) {
        snprintf(p2, sizeof p2, "%s/\xd9\x81\xd8\xa7\xdb\x8c\xd9\x84.json", p1);
        qa_expect("FS-02", bbf_exists(p1) == 1 && bbf_exists(p2) == 0, "exists() on created dir and absent file");
        qa_expect_status("FS-03", bbf_write_file_atomic(p2, "{\"v\":1}", 7), BBF_OK, "atomic write new file");
        {
            char *d = NULL; size_t n = 0; char tmp[1100];
            qa_expect("FS-04", bbf_read_file(p2, &d, &n) == BBF_OK && n == 7 && d && memcmp(d, "{\"v\":1}", 7) == 0 && d[7] == 0,
                      "read back, NUL-terminated");
            bbf_free(d);
            qa_expect_status("FS-05", bbf_write_file_atomic(p2, "{\"v\":2}", 7), BBF_OK, "atomic replace existing file");
            snprintf(tmp, sizeof tmp, "%s.tmp", p2);
            qa_expect("FS-06", !qa_file_exists(tmp), "no .tmp residue after atomic write");
        }
        {
            char p3[800]; snprintf(p3, sizeof p3, "%s/renamed.json", p1);
            qa_expect("FS-07", bbf_rename(p2, p3) == BBF_OK && bbf_exists(p3) && !bbf_exists(p2), "rename");
            qa_expect("FS-08", bbf_remove(p3) == BBF_OK && !bbf_exists(p3), "remove");
        }
        qa_expect("FS-09", bbf_rmtree(dir) == BBF_OK && !bbf_exists(dir), "rmtree removes the whole tree");
    }
    {
        char j[64]; int r = bbf_path_join(j, sizeof j, "a", "b");
        if (r == BBF_E_NOT_IMPLEMENTED) qa_blocked("FS-10", "bbf_path_join not implemented");
        else qa_expect("FS-10", r == BBF_OK && (strcmp(j, "a/b") == 0 || strcmp(j, "a\\b") == 0) &&
                       bbf_path_join(j, 4, "aaaa", "bbbb") != BBF_OK, "path_join joins and refuses truncation");
    }
    {
        uint64_t fb = 0; char d2[512]; qa_tmpdir(d2, sizeof d2, "df");
        st = bbf_disk_free_bytes(d2, &fb);
        if (st == BBF_E_NOT_IMPLEMENTED) qa_blocked("DISK-01", "bbf_disk_free_bytes not implemented (TB-006 preflight)");
        else qa_expect("DISK-01", st == BBF_OK && fb > 0, "free bytes %llu", (unsigned long long)fb);
#if defined(QA_NO_FAULT_INJECTION)
        /* hooks compiled out by design (release/artifact config): DISK-02 runs in the fault-injection config; FI-01 below
         * verifies the hooks refuse instead of silently doing nothing (QA fix 2026-12-08: no BLOCKED for a by-design gap) */
        st = -1000;
        printf("   note: DISK-02 runs only with BB_FAULT_INJECTION=ON\n");
#else
        st = bbf_fault_set(BBF_FAULT_DISK_FULL, d2, 0);
#endif
        if (st == -1000) { /* not applicable in this configuration */ }
        else if (st == BBF_E_NOT_IMPLEMENTED || st == BBF_E_UNSUPPORTED)
            qa_blocked("DISK-02", "fault injection unavailable in this build (%s); disk-full path not run", bbf_status_name(st));
        else if (st != BBF_OK) qa_fail("DISK-02", "bbf_fault_set -> %s", bbf_status_name(st));
        else {
            char f[700]; snprintf(f, sizeof f, "%s/keep.json", d2);
            bbf_fault_clear_all(); bbf_write_file_atomic(f, "orig", 4); bbf_fault_set(BBF_FAULT_DISK_FULL, d2, 0);
            st = bbf_write_file_atomic(f, "new-content", 11);
            bbf_fault_clear_all();
            {
                char *d = NULL; size_t n = 0; bbf_read_file(f, &d, &n);
                qa_expect("DISK-02", st == BBF_E_DISK_FULL && d && n == 4 && memcmp(d, "orig", 4) == 0,
                          "disk full -> BBF_E_DISK_FULL and the previous file survives intact (%s)", bbf_status_name(st));
                bbf_free(d);
            }
        }
    }
    {
        bbf_paths p; char base[512]; int k, distinct = 1, under = 1;
        qa_tmpdir(base, sizeof base, "roots");
        st = bbf_paths_init(&p, base, &e);
        if (qa_gate("ROOT-01", st, "bbf_paths_init(explicit base)", "ROOT-02")) {
            for (k = 0; k < BBF_ROOT_COUNT; k++) {
                const char *r = bbf_root(&p, (bbf_root_kind)k); int m;
                if (!r || strncmp(r, base, strlen(base)) != 0) under = 0;
                for (m = 0; m < k; m++) if (k != BBF_ROOT_BASE && m != BBF_ROOT_BASE && r && bbf_root(&p, (bbf_root_kind)m) &&
                                            strcmp(r, bbf_root(&p, (bbf_root_kind)m)) == 0) distinct = 0;
            }
            qa_expect("ROOT-02", under && distinct, "all %d data roots under the base and distinct", BBF_ROOT_COUNT);
        }
    }
    {
        void *lib = bbf_dl_open("bbqa-does-not-exist.dll", &e);
        if (!lib && e.code == BBF_E_NOT_IMPLEMENTED) qa_blocked("DL-01", "dynamic loading not implemented (A1)");
        else qa_expect("DL-01", lib == NULL && (e.code == BBF_E_MODULE || e.code == BBF_E_NOT_FOUND),
                       "missing module -> NULL with MODULE/NOT_FOUND (%s)", bbf_status_name(e.code));
        qa_expect("DL-02", bbf_dl_sym(NULL, "x") == NULL && bbf_dl_close(NULL) != BBF_OK, "dl_sym/dl_close NULL-safe");
    }
#if defined(QA_NO_FAULT_INJECTION)
    {   int r = bbf_fault_set(BBF_FAULT_DISK_FULL, "x", 0);
        qa_expect("FI-01", r != BBF_OK, "fault injection compiled out: bbf_fault_set refuses (%s), never a silent no-op", bbf_status_name(r)); }
#endif
#if defined(_WIN32)
    {   void *lib = bbf_dl_open("version.dll", &e);   /* bare name: must not use the legacy DLL search order */
        qa_expect("DL-03", lib == NULL, "bare (non-absolute) DLL name refused by the restricted search path");
        if (lib) bbf_dl_close(lib); }
#endif
    bbf_crash_point("qa.never.set");   /* env BBF_CRASH_AT is not set: must be a no-op */
    qa_pass("CRASH-01", "crash point without BBF_CRASH_AT is a no-op");
    {
        bbf_proc_stats s; memset(&s, 0, sizeof s); s.abi = 1; s.size = (uint32_t)sizeof s;
        st = bbf_proc_stats_get(&s);
        if (st == BBF_E_NOT_IMPLEMENTED) qa_blocked("STAT-01", "process statistics not implemented (TB-007 measurements need it)");
        else qa_expect("STAT-01", st == BBF_OK && s.working_set > 0 && s.threads >= 1, "process stats: ws=%llu threads=%d handles=%d",
                       (unsigned long long)s.working_set, s.threads, s.handles);
    }
    return qa_end();
}
