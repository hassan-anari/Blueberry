/* PH06-SEM-ACT01 activation probe (TEST/CI only; never shipped).
 *   sem_act_probe unit                 controller on the real Job Center pool with an in-memory backend (timing, cancel,
 *                                      admission, retention, release triggers, opt-in, shutdown)
 *   sem_act_probe host                 real package manager (test trust) + real native host + the test engine module
 *                                      hosting engines/semantic (TEST pins) + the fake runtime plugin: user-initiated
 *                                      install, zero eager initialization at launch and restore, first-use load
 *                                      through the Job Center, release, removal; product variant refuses truthfully
 *   sem_act_probe real DIST            Windows: the canonical engineering runtime runtime.semantic-ort 1.32.0-bb.2
 *                                      (DIST = flat folder recovered from draft 479658993) installed through the
 *                                      activation installer with the 112 B FAKE test model: real runtime acquisition
 *                                      and symbol resolution on first use, truthful ERROR when the real ONNX Runtime
 *                                      rejects the fake model. NEVER FP32 inference acceptance. With RESTART_STATE the
 *                                      base folder and pid are handed to:
 *   sem_act_probe real-restart STATE   a separate, genuinely fresh process: the package manager's open-time recovery
 *                                      finishes the committed removal of the process-lifetime runtime (R30-R33).
 * Fake model fixtures prove routing, identity, lifecycle and refusal only. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbsem_act.h"
#include "bbsem_install.h"
#include "pkg_fixture.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_crypto.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#define SFX ".dll"
#else
#define SFX ".so"
#endif

static int g_fail, g_pass;
static void rec(const char *id, const char *title, int ok, const char *fmt, ...) {
    char d[2048]; va_list ap; va_start(ap, fmt); vsnprintf(d, sizeof d, fmt, ap); va_end(ap);
    printf("%s %-4s %s — %s\n", ok ? "PASS" : "FAIL", id, title, d); fflush(stdout);
    if (ok) g_pass++; else g_fail++;
}
#ifdef _WIN32
#include <process.h>
#define bbf_getpid_probe() _getpid()
#else
#include <unistd.h>
#define bbf_getpid_probe() getpid()
#endif
static double now_s(void) { return (double)bbf_unix_ms() / 1000.0; }

/* ------------------------------------------------------------------ settings (in memory, persisted across "launches") */
static char g_set_val[16] = "";
static char *set_get(void *u, const char *k) { (void)u; if (strcmp(k, BBSEM_ACT_OPT_IN_KEY) || !g_set_val[0]) return NULL; { char *s = (char *)malloc(16); strcpy(s, g_set_val); return s; } }
static int set_set(void *u, const char *k, const char *v) { (void)u; if (strcmp(k, BBSEM_ACT_OPT_IN_KEY)) return BBF_E_ARG; snprintf(g_set_val, sizeof g_set_val, "%s", v); return BBF_OK; }
static void set_free(char *s) { free(s); }

/* ------------------------------------------------------------------ admission (RA-1 stand-in with live accounting) */
typedef struct { int refuse, live, admits, releases; uint64_t next; } fake_ra;
static int ra_admit(void *u, const char *owner, const char *cls, int64_t mib, uint64_t *res, char *msg, size_t cap) {
    fake_ra *r = (fake_ra *)u;
    if (r->refuse) { snprintf(msg, cap, "Resource Admission: %s %s needs %lld MiB; refused (another heavy job holds the budget)", owner, cls, (long long)mib); return BBF_E_BUSY; }
    r->admits++; r->live++; *res = ++r->next; return BBF_OK;
}
static void ra_release(void *u, uint64_t res) { fake_ra *r = (fake_ra *)u; (void)res; r->releases++; r->live--; }

/* ------------------------------------------------------------------ unit backend */
typedef struct { int installed, load_ms, load_rc, memref, run_rc, run_ms, session, loads, runs, unloads, forced, prepares, gives; } fake_be;
static void sleep_cancellable(int ms, volatile int *c) { int t; for (t = 0; t < ms && !(c && *c); t += 10) bbf_sleep_ms(10); }
static int fb_installed(void *u, char *d, size_t cap) { fake_be *b = (fake_be *)u; if (!b->installed) snprintf(d, cap, "runtime not installed, model not installed"); return b->installed; }
static int fb_load(void *u, volatile int *c, int *memref, char *msg, size_t cap) {
    fake_be *b = (fake_be *)u; b->loads++;
    sleep_cancellable(b->load_ms, c);
    if (*c) return BBF_CANCELLED;
    if (b->memref) { *memref = 1; snprintf(msg, cap, "E_NOMEM available memory below the admission threshold"); return BBF_E_BUSY; }
    if (b->load_rc) { snprintf(msg, cap, "E_INFERENCE runtime could not open the model"); return b->load_rc; }
    b->session = 1; return BBF_OK;
}
static int fb_run(void *u, void *rq, volatile int *c, char *msg, size_t cap) {
    fake_be *b = (fake_be *)u; (void)rq; b->runs++;
    sleep_cancellable(b->run_ms, c);
    if (*c) return BBF_CANCELLED;
    if (b->run_rc) { snprintf(msg, cap, "E_INFERENCE"); return b->run_rc; }
    snprintf(msg, cap, "OK shenavasanj (fake backend)"); return BBF_OK;
}
static int fb_unload(void *u) { fake_be *b = (fake_be *)u; if (b->session) { b->session = 0; b->unloads++; } return BBF_OK; }
static int fb_cunload(void *u, int t) { fake_be *b = (fake_be *)u; (void)t; b->forced++; return fb_unload(u); }
static int fb_prepare(void *u, char *m, size_t c) { (void)m; (void)c; ((fake_be *)u)->prepares++; return BBF_OK; }
static void fb_give(void *u) { ((fake_be *)u)->gives++; }

static int64_t g_clock;
static int64_t fake_now(void) { return g_clock; }

static bbsem_act *mk(bbf_jobs *js, fake_be *b, fake_ra *ra, int64_t retain, int use_clock) {
    bbsem_act_config c; char err[200];
    memset(&c, 0, sizeof c); c.abi = 1; c.size = sizeof c; c.jobs = js;
    c.backend.user = b; c.backend.installed = fb_installed; c.backend.load = fb_load; c.backend.run = fb_run;
    c.backend.unload_if_idle = fb_unload; c.backend.cancel_and_unload = fb_cunload; c.backend.prepare = fb_prepare; c.backend.after_release = fb_give;
    if (ra) { c.admission.user = ra; c.admission.admit = ra_admit; c.admission.release = ra_release; }
    c.settings.get = set_get; c.settings.set = set_set; c.settings.free_str = set_free;
    c.retain_ms = retain; c.now_ms = use_clock ? fake_now : NULL;
    { bbsem_act *a = bbsem_act_new(&c, err, sizeof err); if (!a) printf("new: %s\n", err); return a; }
}
static const char *st(bbsem_act *a) { return bbsem_act_state_key(bbsem_act_get_state(a, NULL, 0)); }
static int wait_state(bbsem_act *a, bbsem_act_state s, int ms) { int t; for (t = 0; t < ms; t += 5) { if (bbsem_act_get_state(a, NULL, 0) == s) return 1; bbf_sleep_ms(5); } return 0; }
static int find_job(bbf_jobs *js, uint64_t *id, char *title, size_t tcap) {
    bbf_job_info in[40]; int n, i; memset(in, 0, sizeof in); in[0].abi = 1; in[0].size = sizeof in[0];
    n = bbf_jobs_list(js, in, 40);
    for (i = 0; i < n && i < 40; i++) if (!strcmp(in[i].owner, BBSEM_ACT_JOB_OWNER) && in[i].state != BBF_JOB_DONE) { *id = in[i].id; snprintf(title, tcap, "%s", in[i].title); return 1; }
    return 0;
}

static int run_unit(void) {
    bbf_error e; bbf_jobs_config jc; bbf_jobs *js; bbsem_act *a; bbsem_act_stats s; fake_be b; fake_ra ra; int r = 0; char msg[600], err[400], title[128]; uint64_t id;
    bbf_platform_init(&e);
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1); jc.workers = 3;
    js = bbf_jobs_new(&jc, &e);

    /* U01 launch with FP32 installed and the opt-in persisted: metadata only */
    memset(&b, 0, sizeof b); memset(&ra, 0, sizeof ra); b.installed = 1; b.load_ms = 300; snprintf(g_set_val, sizeof g_set_val, "1");
    a = mk(js, &b, &ra, 0, 0); bbsem_act_get_stats(a, &s);
    rec("U01", "launch with FP32 installed + persisted opt-in: one metadata query; no load, prepare, job, reservation or session",
        s.metadata_queries == 1 && !s.loads && !s.jobs_submitted && !s.admits && !s.reservations_held && !s.session_loaded && !b.prepares &&
        bbf_jobs_active(js, NULL) == 0 && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_INSTALLED_INACTIVE && bbsem_act_opted_in(a),
        "state %s, metadata %d, loads %d, jobs %d, admits %d, prepares %d", st(a), s.metadata_queries, s.loads, s.jobs_submitted, s.admits, b.prepares);

    /* U05 first use: Job Center job, LOADING -> PROCESSING -> released (retention 0) */
    r = bbsem_act_request(a, NULL, err, sizeof err);
    { int seen_loading = wait_state(a, BBSEM_ACT_LOADING, 200), seen_job = find_job(js, &id, title, sizeof title);
      int done = bbsem_act_wait(a, 5000, &r, msg, sizeof msg); bbsem_act_tick(a); bbsem_act_get_stats(a, &s);
      rec("U02", "explicit FP32 request: one Job Center job (owner bb.semantic, title sem.job.fp32), LOADING shown, model result returned",
          seen_loading && seen_job && !strcmp(title, BBSEM_ACT_JOB_TITLE) && done && r == BBF_OK && strstr(msg, "shenavasanj"), "loading %d job %d (%s) result %s %s", seen_loading, seen_job, title, bbf_status_name(r), msg);
      rec("U03", "retention 0 (constrained default): session released after the work, reservation held exactly for the session lifetime then released",
          !s.session_loaded && b.unloads == 1 && ra.admits == 1 && ra.releases == 1 && ra.live == 0 && b.gives >= 1 && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_INSTALLED_INACTIVE,
          "state %s unloads %d admits %d releases %d live %d", st(a), b.unloads, ra.admits, ra.releases, ra.live); }

    /* U04 concurrent request refused while one runs */
    b.load_ms = 400; bbsem_act_request(a, NULL, err, sizeof err);
    r = bbsem_act_request(a, NULL, err, sizeof err);
    rec("U04", "a second FP32 request while one runs is refused (BBF_E_BUSY), not queued silently", r == BBF_E_BUSY, "%s %s", bbf_status_name(r), err);
    /* U05 Job Center row cancel during load */
    { int ok = find_job(js, &id, title, sizeof title); int cr = ok ? bbf_jobs_cancel_id(js, id) : -1; int done = bbsem_act_wait(a, 3000, &r, msg, sizeof msg);
      bbsem_act_tick(a);
      rec("U05", "Job Center per-row cancel during the load: BBF_CANCELLED, no session, reservation released, back to Installed-Inactive",
          ok && cr == BBF_OK && done && r == BBF_CANCELLED && !b.session && ra.live == 0 && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_INSTALLED_INACTIVE,
          "cancel %s result %s live %d state %s", bbf_status_name(cr), bbf_status_name(r), ra.live, st(a)); }

    /* U06 shared admission refusal */
    ra.refuse = 1; b.load_ms = 0; { int loads0 = b.loads;
    bbsem_act_request(a, NULL, err, sizeof err); bbsem_act_wait(a, 3000, &r, msg, sizeof msg); bbsem_act_get_state(a, err, sizeof err);
    rec("U06", "shared Resource Admission refuses: Insufficient Resources with the reason, nothing loaded, no Rules substitute",
        bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_INSUFFICIENT_RESOURCES && r == BBF_E_BUSY && b.loads == loads0 && ra.live == 0 && !strstr(msg, "rules"),
        "state %s result %s detail %s", st(a), bbf_status_name(r), err); }
    ra.refuse = 0;
    /* U07 component memory refusal (the final defence inside engines/semantic) */
    b.memref = 1; bbsem_act_request(a, NULL, err, sizeof err); bbsem_act_wait(a, 3000, &r, msg, sizeof msg);
    rec("U07", "component admission check (final defence) refuses: Insufficient Resources, reservation released",
        bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_INSUFFICIENT_RESOURCES && ra.live == 0 && !b.session, "state %s result %s %s", st(a), bbf_status_name(r), msg);
    b.memref = 0;
    /* U08 load error */
    b.load_rc = BBF_E_MODULE; bbsem_act_request(a, NULL, err, sizeof err); bbsem_act_wait(a, 3000, &r, msg, sizeof msg);
    rec("U08", "load failure: Error state with the component message, reservation released, explicit request not substituted",
        bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_ERROR && r == BBF_E_MODULE && strstr(msg, "E_INFERENCE") && ra.live == 0, "state %s %s", st(a), msg);
    b.load_rc = 0;
    /* U09 run error releases the session */
    b.run_rc = BBF_E_INTERNAL; bbsem_act_request(a, NULL, err, sizeof err); bbsem_act_wait(a, 3000, &r, msg, sizeof msg); bbsem_act_tick(a);
    rec("U09", "request failure after load: Error, session and reservation released", bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_ERROR && !b.session && ra.live == 0,
        "state %s session %d live %d", st(a), b.session, ra.live);
    b.run_rc = 0;
    /* U10 opt-out refuses further requests; no silent Rules */
    bbsem_act_set_opt_in(a, 0);
    r = bbsem_act_request(a, NULL, err, sizeof err);
    rec("U10", "opt-out persisted (\"0\"); an explicit FP32 request is then refused (BBF_E_STATE), never routed to Rules",
        r == BBF_E_STATE && !strcmp(g_set_val, "0") && strstr(err, "opt-in"), "%s %s", bbf_status_name(r), err);
    bbsem_act_free(a);

    /* U11 retention with brief reuse (capable system), expiry and memory pressure */
    memset(&b, 0, sizeof b); memset(&ra, 0, sizeof ra); b.installed = 1; snprintf(g_set_val, sizeof g_set_val, "1"); g_clock = 1000;
    a = mk(js, &b, &ra, 5000, 1);
    bbsem_act_request(a, NULL, err, sizeof err); bbsem_act_wait(a, 3000, &r, msg, sizeof msg);
    g_clock += 1000; bbsem_act_request(a, NULL, err, sizeof err); bbsem_act_wait(a, 3000, &r, msg, sizeof msg);
    bbsem_act_get_stats(a, &s);
    rec("U11", "bounded retention: consecutive requests reuse the session (one load, two runs); state Ready; reservation held while the session lives",
        b.loads == 1 && b.runs == 2 && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_READY && ra.live == 1 && s.reservations_held, "loads %d runs %d state %s live %d", b.loads, b.runs, st(a), ra.live);
    g_clock += 4000; bbsem_act_tick(a); { int kept = b.session;
    g_clock += 1001; bbsem_act_tick(a);
    rec("U12", "retention expiry (host tick): kept before expiry, released after it; reservation released with the session",
        kept && !b.session && ra.live == 0 && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_INSTALLED_INACTIVE, "kept %d session %d live %d", kept, b.session, ra.live); }
    bbsem_act_request(a, NULL, err, sizeof err); bbsem_act_wait(a, 3000, &r, msg, sizeof msg);
    b.run_ms = 400; bbsem_act_request(a, NULL, err, sizeof err); wait_state(a, BBSEM_ACT_PROCESSING, 300);
    { int busy = bbsem_act_memory_pressure(a), rem = bbsem_act_prepare_remove(a); bbsem_act_wait(a, 3000, &r, msg, sizeof msg);
      int mp = bbsem_act_memory_pressure(a);
      rec("U13", "memory pressure / removal while processing: BBF_E_BUSY (nothing torn down under work); when idle: released",
          busy == BBF_E_BUSY && rem == BBF_E_BUSY && mp == BBF_OK && !b.session && ra.live == 0, "busy %s remove %s idle %s live %d", bbf_status_name(busy), bbf_status_name(rem), bbf_status_name(mp), ra.live); }
    /* U14 opt-out releases a retained session */
    b.run_ms = 0; bbsem_act_request(a, NULL, err, sizeof err); bbsem_act_wait(a, 3000, &r, msg, sizeof msg);
    { int held = b.session; bbsem_act_set_opt_in(a, 0);
      rec("U14", "disable (opt-out) releases the retained session and its reservation", held && !b.session && ra.live == 0 && b.forced >= 1, "held %d session %d forced %d live %d", held, b.session, b.forced, ra.live); }
    bbsem_act_set_opt_in(a, 1);
    /* U15 shutdown during a load */
    b.load_ms = 3000; bbsem_act_request(a, NULL, err, sizeof err); wait_state(a, BBSEM_ACT_LOADING, 300);
    { double t0 = now_s(); bbsem_act_free(a);
      rec("U15", "shutdown during a first-use load: the job is cancelled, nothing stays loaded or reserved, bounded wait",
          !b.session && ra.live == 0 && bbf_jobs_active(js, BBSEM_ACT_JOB_OWNER) == 0 && now_s() - t0 < 2.5, "session %d live %d %.2f s", b.session, ra.live, now_s() - t0); }

    /* U16 not installed / RA-1 absent */
    memset(&b, 0, sizeof b); snprintf(g_set_val, sizeof g_set_val, "1");
    a = mk(js, &b, NULL, 0, 0);
    r = bbsem_act_request(a, NULL, err, sizeof err); bbsem_act_get_stats(a, &s);
    rec("U16", "not installed: state Not Installed, request BBF_E_UNAVAILABLE, no job", bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_NOT_INSTALLED && r == BBF_E_UNAVAILABLE && !s.jobs_submitted,
        "state %s %s", st(a), bbf_status_name(r));
    b.installed = 1; bbsem_act_refresh(a);
    bbsem_act_request(a, NULL, err, sizeof err); bbsem_act_wait(a, 3000, &r, msg, sizeof msg); bbsem_act_get_stats(a, &s);
    rec("U17", "after install (metadata refresh) without the RA-1 hook in this build: load proceeds with zero admission calls (component check stays the final defence)",
        r == BBF_OK && s.admits == 0 && b.loads == 1, "%s admits %d", bbf_status_name(r), s.admits);
    bbsem_act_free(a);
    bbf_jobs_free(js);
    printf("sem_act_probe unit: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

/* ================================================================== host + real package manager */
static fx_key g_key; static char g_base[700], g_repo[900], g_user[900], g_root[800]; static bbf_pkgmgr *g_pm; static bbf_host *g_h; static bbf_jobs *g_js; static bbf_trust_gate g_gate;
static const char *base_of(const char *p) { const char *b = p, *q; for (q = p; *q; q++) if (*q == '/' || *q == '\\') b = q + 1; return b; }
#define SYSIMP "[\"libc.so.6\",\"libpthread.so.0\",\"libdl.so.2\",\"libm.so.6\",\"kernel32.dll\",\"msvcrt.dll\",\"ucrtbase.dll\"]"
static int rt_pkg(const char *dir, const char *id, const char *ver, const char *path, char msha[65]) {
    fx_entry f[2]; char *bin, name[200], man[4096], extra[256]; size_t bl; int rc;
    if (!(bin = fx_read(path, &bl))) return BBF_E_IO;
    snprintf(name, sizeof name, "bin/%s", base_of(path));
    f[0].name = name; f[0].data = bin; f[0].len = bl;
    snprintf(man, sizeof man, "{\"schema\":\"blueberry.runtime_manifest.v1\",\"runtime_id\":\"%s\",\"version\":\"%s\",\"platform\":\"%s\",\"libraries\":[{\"path\":\"%s\",\"role\":\"library\"}],"
             "\"interface\":null,\"system_imports\":%s,\"unload_policy\":\"lease\",\"shadows_system\":[],\"provenance\":{\"builder\":\"engines/semantic/tests/actprobe (test trust)\"}}",
             id, ver, bbf_platform_tag(), name, SYSIMP);
    f[1].name = "runtime.manifest.json"; f[1].data = man; f[1].len = strlen(man);
    snprintf(extra, sizeof extra, "\"module_abi\":1,\"entry\":\"runtime.manifest.json\",");
    rc = fx_package(dir, &g_key, id, ver, "runtime", extra, f, 2, msha);
    free(bin); return rc;
}
static int model_pkg(const char *dir, const char *id, const char *ver, const char *bad, char msha[65]) {
    char p[1200]; fx_entry f[3]; char *d[3]; size_t n[3]; int i, rc; const char *names[3] = { "bbsem-model.json", "vocab.txt", "fake_int8.onnx" };
    for (i = 0; i < 3; i++) { snprintf(p, sizeof p, "%s/fake_model/%s", BB_SEM_FIXTURES, names[i]); if (!(d[i] = fx_read(p, &n[i]))) return BBF_E_IO; f[i].name = names[i]; f[i].data = d[i]; f[i].len = n[i]; }
    if (bad) { free(d[2]); d[2] = (char *)malloc(strlen(bad) + 1); strcpy(d[2], bad); f[2].data = d[2]; f[2].len = strlen(bad); }
    rc = fx_package(dir, &g_key, id, ver, "semantic-model", "", f, 3, msha);
    for (i = 0; i < 3; i++) free(d[i]);
    return rc;
}
static int mod_pkg(const char *id, const char *cap, const char *dll, const char *opt) {
    char em[4096], extra[1024], ename[300], msha[65]; size_t n = 0; char *bin = fx_read(dll, &n); fx_entry f[2]; int rc;
    if (!bin) return BBF_E_IO;
    snprintf(em, sizeof em, "{\"schema\":\"blueberry.engine_manifest.v1\",\"module_id\":\"%s\",\"version\":\"1.0.0\",\"module_abi\":1,\"core_api\":{\"min\":1,\"max\":1},"
             "\"provides\":[{\"id\":\"%s\",\"table_abi\":1,\"table_min_size\":%u,\"features\":[],\"operations\":[\"ctl\"]}],\"requires\":[],"
             "\"optional_packages\":[%s],\"threading\":{\"max_concurrent_jobs\":2,\"uses_gpu\":false},\"license\":\"CC0-1.0\",\"consumes\":[\"semantic-model\"]}",
             id, cap, (unsigned)(8 + sizeof(void *)), opt);
    snprintf(ename, sizeof ename, "bin/%s", base_of(dll));
    f[0].name = ename; f[0].data = bin; f[0].len = n; f[1].name = "engine.manifest.json"; f[1].data = em; f[1].len = strlen(em);
    snprintf(extra, sizeof extra, "\"module_abi\":1,\"entry\":\"%s\",\"capabilities\":[\"%s\"],", ename, cap);
    rc = fx_package(g_repo, &g_key, id, "1.0.0", "native_module", extra, f, 2, msha);
    free(bin); return rc;
}
static int active(const char *id) { char v[64], d[1024]; return bbf_pkg_active(g_pm, id, v, sizeof v, d, sizeof d); }
static int is_loaded_cb(void *u, const char *id) { return bbf_host_is_loaded((bbf_host *)u, id); }
static int setup(const char *tag) {
    bbf_error e; bbf_jobs_config jc;
    bbf_platform_init(&e);
    fx_key_make(&g_key, "test-semsvc", 41);
    fx_root(g_base, sizeof g_base, tag);
    snprintf(g_root, sizeof g_root, "%s/root", g_base); snprintf(g_repo, sizeof g_repo, "%s/repo", g_base); snprintf(g_user, sizeof g_user, "%s/user-folder", g_base);
    bbf_rmtree(g_base); bbf_mkdirs(g_repo); bbf_mkdirs(g_user); bbf_mkdirs(g_root);
    if (!(g_pm = fx_open(g_root, &e))) { printf("pm: %s\n", e.message); return 1; }
    if (bbf_pkg_trust_add(g_pm, g_key.id, g_key.pub, "native,data,model,asset", &e) != BBF_OK) { printf("trust: %s\n", e.message); return 1; }
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1); jc.workers = 3;
    g_js = bbf_jobs_new(&jc, &e);
    return g_js ? 0 : 1;
}
static int new_host(const char *mod) {
    bbf_host_config hc; bbf_error e;
    if (bbf_pkg_trust_gate(g_pm, &g_gate, &e) != BBF_OK) return 1;
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1); hc.jobs = g_js; hc.trust = &g_gate; hc.locale = "en";
    if (!(g_h = bbf_host_new(&hc, &e))) { printf("host: %s\n", e.message); return 1; }
    bbf_pkg_set_loaded_query(g_pm, is_loaded_cb, g_h);
    bbf_host_declare(g_h, mod, mod, NULL);
    return 0;
}

/* backend over the real host module (component inside the module; Foundation services route) */
typedef struct { uint32_t abi, size; int (*ctl)(bbf_module_inst *m, const char *cmd, char *out, size_t cap); } semhost_ctl;
typedef struct { const char *mod; char load_cmd[900]; const semhost_ctl *ctl; bbf_module_inst *inst; bbsem_install_pins pins; int prepares, gives; } host_be;
static int hb_installed(void *u, char *d, size_t cap) { host_be *b = (host_be *)u; return bbsem_install_status(g_pm, &b->pins, d, cap); }
static int hb_prepare(void *u, char *msg, size_t cap) {
    host_be *b = (host_be *)u; bbf_error e; memset(&e, 0, sizeof e); b->prepares++;
    if (bbf_host_load(g_h, b->mod, &e) != BBF_OK) { snprintf(msg, cap, "%s", e.message); return e.code ? e.code : BBF_E_MODULE; }
    b->ctl = (const semhost_ctl *)bbf_host_require(g_h, "bb.test.interop@1", &b->inst, &e);
    if (!b->ctl) { snprintf(msg, cap, "%s", e.message); return BBF_E_MODULE; }
    return BBF_OK;
}
static int hb_load(void *u, volatile int *c, int *memref, char *msg, size_t cap) {
    host_be *b = (host_be *)u; char out[1024] = "";
    if (*c) return BBF_CANCELLED;
    b->ctl->ctl(b->inst, b->load_cmd, out, sizeof out);
    printf("  ctl load -> %.300s\n", out);
    if (!strncmp(out, "OK", 2)) return BBF_OK;
    if (!strncmp(out, "E_NOMEM", 7)) *memref = 1;
    snprintf(msg, cap, "%s", out);
    return !strncmp(out, "E_UNAVAILABLE", 13) ? BBF_E_UNAVAILABLE : !strncmp(out, "E_CANCELLED", 11) ? BBF_CANCELLED : BBF_E_MODULE;
}
static int hb_run(void *u, void *rq, volatile int *c, char *msg, size_t cap) {
    host_be *b = (host_be *)u; char out[1024] = ""; (void)rq; (void)c;
    b->ctl->ctl(b->inst, "analyze سلام,دنیا", out, sizeof out);
    snprintf(msg, cap, "%s", out);
    return !strncmp(out, "OK shenavasanj", 14) ? BBF_OK : BBF_E_MODULE;   /* an explicit model request never accepts "OK rules" */
}
static int hb_unload(void *u) { host_be *b = (host_be *)u; char out[200] = ""; if (!b->ctl) return BBF_OK; b->ctl->ctl(b->inst, "unload", out, sizeof out); return !strncmp(out, "OK", 2) ? BBF_OK : BBF_E_BUSY; }
static int hb_cunload(void *u, int t) { (void)t; return hb_unload(u); }
static void hb_give(void *u) { host_be *b = (host_be *)u; bbf_error e; b->gives++; if (bbf_host_is_loaded(g_h, b->mod) && bbf_host_unload_if_idle(g_h, b->mod, &e) == BBF_OK) { b->ctl = NULL; b->inst = NULL; } }

static bbsem_act *mk_host(host_be *b, int64_t retain) {
    bbsem_act_config c; char err[200]; bbsem_act *a;
    memset(&c, 0, sizeof c); c.abi = 1; c.size = sizeof c; c.jobs = g_js;
    c.backend.user = b; c.backend.installed = hb_installed; c.backend.load = hb_load; c.backend.run = hb_run;
    c.backend.unload_if_idle = hb_unload; c.backend.cancel_and_unload = hb_cunload; c.backend.prepare = hb_prepare; c.backend.after_release = hb_give;
    c.settings.get = set_get; c.settings.set = set_set; c.settings.free_str = set_free; c.retain_ms = retain;
    a = bbsem_act_new(&c, err, sizeof err); if (!a) printf("new: %s\n", err);
    return a;
}
typedef struct { int n; double last; int cancel_at; volatile int cflag; } prog;
static void pr_cb(void *u, double f, const char *s) { prog *p = (prog *)u; (void)s; p->n++; p->last = f; if (p->cancel_at && p->n >= p->cancel_at) p->cflag = 1; }
static int plugin_mapped(const char *base) { return bbf_dl_is_loaded(base); }

static int lifecycle(host_be *b, const char *rt_id, const char *plugin_base, const char *pfx, int expect_model_ok, int rt_process) {
    bbsem_act *a; bbsem_act_stats s; char err[400], msg[700], id[16]; int r = 0;
    /* launch 1 and "workspace restore" (launch 2): opt-in persisted, packages installed */
    snprintf(g_set_val, sizeof g_set_val, "1");
    for (int launch = 1; launch <= 2; launch++) {
        double t0 = now_s(); a = mk_host(b, 0); double t1 = now_s(); bbsem_act_get_stats(a, &s);
        snprintf(id, sizeof id, "%s%d", pfx, launch);
        rec(id, launch == 1 ? "launch with FP32 installed and opt-in persisted: no module, runtime, plugin, lease, job or reservation"
                            : "workspace restore (second launch, same persisted preference): still nothing initialized",
            !bbf_host_is_loaded(g_h, b->mod) && bbf_pkg_lease_count(g_pm, rt_id) == 0 && !plugin_mapped(plugin_base) && !s.loads && !s.jobs_submitted &&
            !s.admits && !b->prepares && bbf_jobs_active(g_js, NULL) == 0 && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_INSTALLED_INACTIVE,
            "state %s, module loaded %d, runtime leases %d, %s mapped %d, metadata queries %d, loads %d, controller startup %.1f ms (startup measured separately from first use)",
            st(a), bbf_host_is_loaded(g_h, b->mod), bbf_pkg_lease_count(g_pm, rt_id), plugin_base, plugin_mapped(plugin_base), s.metadata_queries, s.loads, (t1 - t0) * 1000);
        if (launch == 1) bbsem_act_free(a);
    }
    {   /* first use */
        double t0 = now_s(), t1; int sub = bbsem_act_request(a, NULL, err, sizeof err);
        int done = bbsem_act_wait(a, 60000, &r, msg, sizeof msg); t1 = now_s();
        int leases_during = 0; (void)leases_during;
        bbsem_act_get_stats(a, &s);
        snprintf(id, sizeof id, "%s3", pfx);
        if (expect_model_ok)
            rec(id, "first explicit FP32 request: Job Center job loads module + runtime + model on first use and returns model output",
                sub == BBF_OK && done && r == BBF_OK && strstr(msg, "OK shenavasanj") && s.loads == 1, "result %s %s, first-use %.1f ms", bbf_status_name(r), msg, (t1 - t0) * 1000);
        else
            rec(id, "first explicit request reaches the real runtime (acquisition + symbol resolution); the FAKE model is rejected by the real ONNX Runtime -> truthful Error, no Rules substitute; NOT FP32 inference acceptance",
                sub == BBF_OK && done && r != BBF_OK && strstr(msg, "E_INFERENCE") && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_ERROR, "result %s %s", bbf_status_name(r), msg);
    }
    bbsem_act_tick(a);
    snprintf(id, sizeof id, "%s4", pfx);
    if (!rt_process)
        rec(id, "after the work (retention 0): session released, runtime lease released, hosting module given back",
            !bbf_host_is_loaded(g_h, b->mod) && bbf_pkg_lease_count(g_pm, rt_id) == 0 && bbf_pkg_lease_count(g_pm, b->pins.model_id) == 0 && !s.session_loaded,
            "module loaded %d, runtime leases %d, model leases %d", bbf_host_is_loaded(g_h, b->mod), bbf_pkg_lease_count(g_pm, rt_id), bbf_pkg_lease_count(g_pm, b->pins.model_id));
    else
        rec(id, "after the work (retention 0): model session and model lease released, hosting module given back; the runtime library stays leased for the process lifetime (its manifest's unload_policy \"process\", PR #31: released session vs retained runtime DLL)",
            !bbf_host_is_loaded(g_h, b->mod) && bbf_pkg_lease_count(g_pm, b->pins.model_id) == 0 && bbf_pkg_lease_count(g_pm, rt_id) == 1 && !s.session_loaded,
            "module loaded %d, model leases %d, runtime leases %d (process-lifetime)", bbf_host_is_loaded(g_h, b->mod), bbf_pkg_lease_count(g_pm, b->pins.model_id), bbf_pkg_lease_count(g_pm, rt_id));
    return 0;
    (void)a;
}

static int run_host(void) {
    static const char *const MOD = "bb.test.semhost";
    char m_rt[65], m_model[65], m_bad[65], m_other[65], err[600], d2[900]; bbsem_install_plan pl; bbsem_install_pins pins; host_be hb; bbsem_act *a; int r; prog pg; bbf_progress pr;
    if (setup("semact-host")) return 1;
#ifndef _WIN32
    setenv("BBSS_FAKE_ABI", "3", 1);
#else
    _putenv_s("BBSS_FAKE_ABI", "3");
#endif
    snprintf(d2, sizeof d2, "%s/bad-folder", g_base); bbf_mkdirs(d2);
    rec("H00", "user folder prepared (fake runtime + fake model packages, test-signed) and the hosting engine module imported",
        !rt_pkg(g_user, "bb.semantic.rt.fake", "1.0.0", BB_SEM_FAKE_PLUGIN, m_rt) && !model_pkg(g_user, "bb.semantic.model.fake", "1.0.0", NULL, m_model) &&
        !rt_pkg(d2, "bb.semantic.rt.fake", "1.0.0", BB_SEM_FAKE_PLUGIN, m_other) && !model_pkg(d2, "bb.semantic.model.fake", "1.0.0", "FAKE-ONNX-1 tampered-bytes-not-the-pin", m_bad) &&
        !mod_pkg(MOD, "bb.test.interop@1", BB_SEMHOST_MOD, "{\"package_id\":\"bb.semantic.rt.fake\",\"purpose\":\"runtime\"}") &&
        bbf_pkg_import(g_pm, g_repo, MOD, "1.0.0", NULL, NULL) == BBF_OK, "runtime manifest %.12s, model manifest %.12s", m_rt, m_model);
    memset(&pins, 0, sizeof pins);
    pins.runtime_id = "bb.semantic.rt.fake"; pins.runtime_version = "1.0.0"; pins.runtime_manifest_sha256 = m_rt;
    pins.model_id = "bb.semantic.model.fake"; pins.model_version = "1.0.0"; pins.model_onnx_name = "fake_int8.onnx";
    pins.model_onnx_sha256 = "61ea2f7c6b7060e3d71965b68c5f24f6bb38993eb1e7e3e36f6bad5139594dab"; pins.model_vocab_sha256 = "d793fedeade4adb8e2f77f9eb7f353abc4c6da9603f039cd1e572e47e3b0f90c";
    r = bbsem_install_plan_from(g_user, &pins, &pl, err, sizeof err);
    rec("H01", "install plan from the user's folder: exact runtime manifest pin and model content pins verified; size disclosure from the manifests",
        r == BBF_OK && pl.download_bytes > 0 && pl.installed_bytes > 0 && pl.required_bytes == pl.installed_bytes + pl.download_bytes + BBSEM_INSTALL_MARGIN_BYTES,
        "%s download %lld B, installed %lld B, required free %lld B %s", bbf_status_name(r), (long long)pl.download_bytes, (long long)pl.installed_bytes, (long long)pl.required_bytes, err);
    { bbsem_install_plan p2; char e2[400]; bbsem_install_pins wrong = pins; wrong.runtime_manifest_sha256 = "0000000000000000000000000000000000000000000000000000000000000000";
      int r1 = bbsem_install_plan_from(g_user, &wrong, &p2, e2, sizeof e2);
      int r2 = bbsem_install_plan_from(d2, &pins, &p2, err, sizeof err);
      rec("H02", "wrong runtime identity and a validly signed model without the content pin are refused before anything is installed",
          r1 == BBF_E_VERIFY && r2 == BBF_E_VERIFY && active("bb.semantic.rt.fake") == 0, "runtime: %s | model: %s", e2, err); }
    { bbsem_install_plan big = pl; big.required_bytes = (int64_t)1 << 62;
      r = bbsem_install_run(g_pm, g_root, g_user, &pins, &big, NULL, err, sizeof err);
      rec("H03", "disk-space preflight: not enough free space -> BBF_E_DISK_FULL with the figures, nothing installed",
          r == BBF_E_DISK_FULL && active("bb.semantic.rt.fake") == 0, "%s", err); }
    memset(&pg, 0, sizeof pg); pg.cancel_at = 1; pr.user = &pg; pr.report = pr_cb; pr.cancel = &pg.cflag;
    r = bbsem_install_run(g_pm, g_root, g_user, &pins, &pl, &pr, err, sizeof err);
    rec("H04", "cancel during installation: BBF_CANCELLED and the runtime this run added is removed again (no half install)",
        r == BBF_CANCELLED && active("bb.semantic.rt.fake") == 0 && active("bb.semantic.model.fake") == 0,
        "%s after %d progress reports", bbf_status_name(r), pg.n);
    memset(&pg, 0, sizeof pg); pr.user = &pg; pr.cancel = &pg.cflag; err[0] = 0;
    r = bbsem_install_run(g_pm, g_root, g_user, &pins, &pl, &pr, err, sizeof err);
    rec("H05", "user-initiated installation through the real package manager (signature, archive, every file verified by it), progress to 100%",
        r == BBF_OK && bbsem_install_status(g_pm, &pins, NULL, 0) == 1 && pg.last >= 0.999, "%s, %d progress reports, last %.3f %s", bbf_status_name(r), pg.n, pg.last, err);
    if (new_host(MOD)) { rec("H06h", "host", 0, "no host"); return 1; }
    memset(&hb, 0, sizeof hb); hb.mod = MOD; hb.pins = pins;
    snprintf(hb.load_cmd, sizeof hb.load_cmd, "load bb.semantic.model.fake 1.0.0 %s bb.semantic.rt.fake bbss_fake" SFX " bbss_fake" SFX " 1", m_model);
    lifecycle(&hb, "bb.semantic.rt.fake", "bbss_fake" SFX, "H1", 1, 0);
    /* removal guarded while in use, then removed through the package manager */
    a = mk_host(&hb, 0);
    { int rr = bbsem_install_remove(g_pm, a, &pins, err, sizeof err);
      rec("H20", "safe removal (idle): both packages removed through the package manager; state Not Installed; requests refused",
          rr == BBF_OK && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_NOT_INSTALLED && bbsem_act_request(a, NULL, err, sizeof err) == BBF_E_UNAVAILABLE, "%s", bbf_status_name(rr)); }
    bbsem_act_free(a);
    bbf_host_free(g_h); g_h = NULL;
    /* product variant: truthful refusal (model not activated in product builds) */
    {
        static const char *const PMOD = "bb.test.semhost.prod";
        host_be pb; bbsem_act *p; char msg[700];
        mod_pkg(PMOD, "bb.test.interop@1", BB_SEMHOST_PROD_MOD, "{\"package_id\":\"bb.semantic.rt.fake\",\"purpose\":\"runtime\"}");
        bbf_pkg_import(g_pm, g_repo, PMOD, "1.0.0", NULL, NULL);
        memset(&pg, 0, sizeof pg); bbsem_install_run(g_pm, g_root, g_user, &pins, &pl, NULL, err, sizeof err);
        new_host(PMOD);
        memset(&pb, 0, sizeof pb); pb.mod = PMOD; pb.pins = pins;
        snprintf(pb.load_cmd, sizeof pb.load_cmd, "load bb.semantic.model.fake 1.0.0 %s bb.semantic.rt.fake bbss_fake" SFX " bbss_fake" SFX " 1 2048 7168", m_model);
        snprintf(g_set_val, sizeof g_set_val, "1");
        p = mk_host(&pb, 0);
        bbsem_act_request(p, NULL, err, sizeof err); bbsem_act_wait(p, 10000, &r, msg, sizeof msg); bbsem_act_tick(p);
        rec("H30", "product build: an explicit FP32 request is refused truthfully (E_UNAVAILABLE: not activated in this build) -> Error state, no silent Rules",
            r == BBF_E_UNAVAILABLE && strstr(msg, "not activated") && bbsem_act_get_state(p, NULL, 0) == BBSEM_ACT_ERROR && bbf_pkg_lease_count(g_pm, "bb.semantic.rt.fake") == 0, "%s %s", bbf_status_name(r), msg);
        bbsem_act_free(p);
        bbf_host_free(g_h); g_h = NULL;
    }
    bbf_jobs_free(g_js); bbf_pkg_close(g_pm);
    printf("sem_act_probe host: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

/* ================================================================== real engineering runtime (Windows) */
static int copy_file(const char *src, const char *dst) { size_t n; char *d = fx_read(src, &n); int r; if (!d) return BBF_E_IO; r = fx_write(dst, d, n); free(d); return r; }
static int run_real(const char *dist, const char *state) {
    static const char *const MOD = "bb.test.semhost";
    static const char *const V = "1.32.0-bb.2";
    char m_model[65], err[600], s1[1200], s2[1200]; bbsem_install_plan pl; bbsem_install_pins pins; host_be hb; int r; const char *ext[3] = { ".zip", ".manifest.json", ".manifest.json.sig" };
    if (setup("semact-real")) return 1;
    rec("R00", "hosting module (TEST pins + engineering runtime support) and the fake model package built; canonical runtime files copied into the user folder unchanged",
        !model_pkg(g_user, "bb.semantic.model.fake", "1.0.0", NULL, m_model) &&
        !mod_pkg(MOD, "bb.test.interop@1", BB_SEMHOST_MOD, "{\"package_id\":\"runtime.semantic-ort\",\"purpose\":\"runtime\"}") &&
        bbf_pkg_import(g_pm, g_repo, MOD, "1.0.0", NULL, NULL) == BBF_OK, "model manifest %.12s", m_model);
    for (int i = 0; i < 3; i++) { snprintf(s1, sizeof s1, "%s/runtime.semantic-ort-%s%s", dist, V, ext[i]); snprintf(s2, sizeof s2, "%s/runtime.semantic-ort-%s%s", g_user, V, ext[i]); copy_file(s1, s2); }
    {   bbf_error e; memset(&e, 0, sizeof e);
        bbf_pkg_trust_add(g_pm, "test-j-semantic-runtime", "7b9eb51f1a40781728ccb5e606bec1b11b4af0dba7acaf25e13ac2a70142a5c2", "native", &e); }
    memset(&pins, 0, sizeof pins);
    pins.runtime_id = "runtime.semantic-ort"; pins.runtime_version = V; pins.runtime_manifest_sha256 = "83129ba3db8b24d248f6c3e23fd237bcd72dd2e66608c139624b891e1fec630d";
    pins.model_id = "bb.semantic.model.fake"; pins.model_version = "1.0.0"; pins.model_onnx_name = "fake_int8.onnx";
    pins.model_onnx_sha256 = "61ea2f7c6b7060e3d71965b68c5f24f6bb38993eb1e7e3e36f6bad5139594dab"; pins.model_vocab_sha256 = "d793fedeade4adb8e2f77f9eb7f353abc4c6da9603f039cd1e572e47e3b0f90c";
    r = bbsem_install_plan_from(g_user, &pins, &pl, err, sizeof err);
    rec("R01", "plan: canonical runtime.semantic-ort 1.32.0-bb.2 matches the D4 services-route pin 83129ba3; sizes disclosed from its manifest",
        r == BBF_OK && pl.runtime_download == 8587578 && pl.runtime_installed == 24768339, "%s runtime %lld B download / %lld B installed %s", bbf_status_name(r), (long long)pl.runtime_download, (long long)pl.runtime_installed, err);
    r = bbsem_install_run(g_pm, g_root, g_user, &pins, &pl, NULL, err, sizeof err);
    rec("R02", "user-initiated install of the canonical engineering runtime through the real package manager (TEST trust)", r == BBF_OK && bbsem_install_status(g_pm, &pins, NULL, 0) == 1, "%s %s", bbf_status_name(r), err);
    if (new_host(MOD)) return 1;
    memset(&hb, 0, sizeof hb); hb.mod = MOD; hb.pins = pins;
    snprintf(hb.load_cmd, sizeof hb.load_cmd, "load bb.semantic.model.fake 1.0.0 %s runtime.semantic-ort bbss_ort.dll bb_onnxruntime_mt.dll 1", m_model);
    lifecycle(&hb, "runtime.semantic-ort", "bb_onnxruntime_mt.dll", "R1", 0, 1);
    {   bbsem_act *a = mk_host(&hb, 0); int rr = bbsem_install_remove(g_pm, a, &pins, err, sizeof err);
        rec("R20", "removal while the process still holds the process-lifetime runtime: the model is removed, the runtime removal is refused truthfully (finish after restart); state Not Installed",
            rr == BBF_E_BUSY && !active(pins.model_id) && active(pins.runtime_id) && strstr(err, "restart") && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_NOT_INSTALLED, "%s %s", bbf_status_name(rr), err);
        bbsem_act_free(a); }
    /* end of the host's ownership. NOT a restart: the process-lifetime runtime images stay mapped in this process
     * (bbf_host_interop.c host_interop_free: "images stay mapped until process exit"), only the package-manager lease
     * is given back. On Windows a mapped DLL cannot be deleted, so the package manager commits the removal (version
     * unregistered, never selected again) and keeps the files for its own recovery at the next open. */
    bbf_host_free(g_h); g_h = NULL;
    {   int rr = bbsem_install_remove(g_pm, NULL, &pins, err, sizeof err); char sd[1200];
        snprintf(sd, sizeof sd, "%s/packages/store/%s/%s", g_root, pins.runtime_id, pins.runtime_version);
        rec("R21", "same process after the host is freed: runtime lease released, library still mapped (process lifetime); the removal is committed (not active) and its file deletion is left to the package manager's recovery at the next start - reported truthfully, nothing claimed removed from disk",
            bbf_pkg_lease_count(g_pm, pins.runtime_id) == 0 && bbf_dl_is_loaded("bb_onnxruntime_mt.dll") && rr == BBF_E_BUSY && !active(pins.runtime_id) && bbf_exists(sd) && strstr(err, "next starts"),
            "leases %d, mapped %d, %s, active %d, store dir present %d: %s", bbf_pkg_lease_count(g_pm, pins.runtime_id), bbf_dl_is_loaded("bb_onnxruntime_mt.dll"), bbf_status_name(rr), active(pins.runtime_id), bbf_exists(sd), err); }
    bbf_jobs_free(g_js); bbf_pkg_close(g_pm);
    if (state && *state) {   /* hand-off to the genuine restart: a separate process (sem_act_probe real-restart) */
        char line[1400]; snprintf(line, sizeof line, "%d\n%s\n", (int)bbf_getpid_probe(), g_base);
        rec("R22", "restart hand-off written (base folder and this process id) for the fresh-process phase", fx_write(state, line, strlen(line)) == BBF_OK, "%s", state);
    }
    printf("sem_act_probe real: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

/* genuine restart: a NEW process opens the same packages root. bbf_pkg_open runs the package manager's own crash/
 * pending-removal recovery (pkg_registry.c: a "removing:committed" journal entry is finished, R4), with no host, no
 * lease and no runtime image mapped. Nothing is removed by the probe itself. */
static int run_restart(const char *state) {
    char *d; size_t n; int ppid = 0; char base[700] = "", sd[1200]; bbf_error e; const char *rep; int rr; char err[600] = "";
    static const char *const RT = "runtime.semantic-ort", *const V = "1.32.0-bb.2";
    bbf_platform_init(&e);
    if (!(d = fx_read(state, &n))) { rec("R30", "restart hand-off readable", 0, "%s", state); return 1; }
    sscanf(d, "%d\n%699[^\n]", &ppid, base); free(d);
    snprintf(g_base, sizeof g_base, "%s", base); snprintf(g_root, sizeof g_root, "%s/root", g_base);
    snprintf(sd, sizeof sd, "%s/packages/store/%s/%s", g_root, RT, V);
    rec("R30", "genuine fresh process: a different process id, and neither runtime library is mapped before anything is opened",
        ppid > 0 && ppid != (int)bbf_getpid_probe() && !bbf_dl_is_loaded("bb_onnxruntime_mt.dll") && !bbf_dl_is_loaded("bbss_ort.dll"),
        "previous pid %d, this pid %d, mapped ort %d bbss %d", ppid, (int)bbf_getpid_probe(), bbf_dl_is_loaded("bb_onnxruntime_mt.dll"), bbf_dl_is_loaded("bbss_ort.dll"));
    rec("R31", "before the open the committed removal is still pending on disk (the previous process could not delete the mapped files)", bbf_exists(sd), "store dir %s", sd);
    memset(&e, 0, sizeof e);
    if (!(g_pm = fx_open(g_root, &e))) { rec("R32", "package manager opens on the same root", 0, "%s", e.message); return 1; }
    rep = bbf_pkg_recovery_report(g_pm);
    rec("R32", "the package manager's open-time recovery finished the pending removal of runtime.semantic-ort 1.32.0-bb.2 (files deleted, journal retired)",
        rep && strstr(rep, "completed removal of runtime.semantic-ort@1.32.0-bb.2") && !bbf_exists(sd), "store dir present %d; report: %.600s", bbf_exists(sd), rep ? rep : "(none)");
    {   bbsem_install_pins pins; memset(&pins, 0, sizeof pins);
        pins.runtime_id = RT; pins.runtime_version = V; pins.model_id = "bb.semantic.model.fake"; pins.model_version = "1.0.0";
        rr = bbsem_install_remove(g_pm, NULL, &pins, err, sizeof err);
        rec("R33", "final state: neither package installed, active or leased; a further removal has nothing to do (BBF_OK, no error)",
            rr == BBF_OK && !active(RT) && !active(pins.model_id) && bbf_pkg_lease_count(g_pm, RT) == 0 && bbf_pkg_lease_count(g_pm, pins.model_id) == 0 && bbsem_install_status(g_pm, &pins, NULL, 0) != 1,
            "%s %s", bbf_status_name(rr), err); }
    bbf_pkg_close(g_pm);
    bbf_rmtree(g_base);
    printf("sem_act_probe real-restart: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

int main(int argc, char **argv) {
    if (argc >= 2 && !strcmp(argv[1], "unit")) return run_unit();
    if (argc >= 2 && !strcmp(argv[1], "host")) return run_host();
    if (argc >= 3 && !strcmp(argv[1], "real")) return run_real(argv[2], argc >= 4 ? argv[3] : NULL);
    if (argc >= 3 && !strcmp(argv[1], "real-restart")) return run_restart(argv[2]);
    fprintf(stderr, "usage: sem_act_probe unit | host | real DIST_DIR [RESTART_STATE] | real-restart RESTART_STATE\n");
    return 2;
}
