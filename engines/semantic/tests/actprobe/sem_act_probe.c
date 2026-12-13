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
 *   sem_act_probe optiona DLL fake|ort [DIST]  PH06-SEM-ACT03, the real engineering provider path (Option A): the
 *                                      bb.subtitle FP32 variant (built with -DBBS_SEMANTIC_MODEL=test) as a signed engine
 *                                      package, the real host with its trust gate and verified services, BB-CORE-RA02
 *                                      Resource Admission through bbsem_ra_adapter, and the activation controller with the
 *                                      SAME backend semantics as the Studio (prepare = host load of bb.subtitle, request
 *                                      = subtitle@1 compose with provider "model", release = unloading bb.subtitle on the
 *                                      main thread). fake: the fake plugin as runtime package (a model result through the
 *                                      whole path); ort (Windows): the canonical runtime.semantic-ort 1.32.0-bb.2 from DIST,
 *                                      whose real ONNX Runtime rejects the 112 B fake model (truthful refusal). O00-O15.
 * Fake model fixtures prove routing, identity, lifecycle and refusal only. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbsem_act.h"
#include "bbsem_install.h"
#include "bbsem_ra_adapter.h"
#include "bbf_admission.h"
#include "pkg_fixture.h"
#include "cJSON.h"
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
/* ACT03: admitted-submit and reconciliation hooks of the fake (the real ones are bbsem_ra_adapter over RA02, mode optiona) */
typedef struct { fake_ra ra; bbf_jobs *js; int submits, admits_at_submit, held; uint64_t submitted_res; } fake_ra2;
static bbf_job *ra2_submit(void *u, uint64_t res, const char *title, bbf_job_fn fn, void *arg, bbf_error *err) {
    fake_ra2 *r = (fake_ra2 *)u; r->submits++; r->admits_at_submit = r->ra.admits; r->submitted_res = res;
    return bbf_job_submit(r->js, BBSEM_ACT_JOB_OWNER, title, fn, arg, err);
}
static int ra2_held(void *u, uint64_t res) { (void)res; return ((fake_ra2 *)u)->held; }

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
static bbsem_act *mk2(bbf_jobs *js, fake_be *b, fake_ra2 *ra, int64_t retain, int on_main) {
    bbsem_act_config c; char err[200];
    memset(&c, 0, sizeof c); c.abi = 1; c.size = sizeof c; c.jobs = js;
    c.backend.user = b; c.backend.installed = fb_installed; c.backend.load = fb_load; c.backend.run = fb_run;
    c.backend.unload_if_idle = fb_unload; c.backend.cancel_and_unload = fb_cunload; c.backend.prepare = fb_prepare; c.backend.after_release = fb_give;
    c.admission.user = ra; c.admission.admit = ra_admit; c.admission.release = ra_release; c.admission.submit = ra2_submit; c.admission.held = ra2_held;
    c.settings.get = set_get; c.settings.set = set_set; c.settings.free_str = set_free;
    c.retain_ms = retain; c.release_on_main = on_main;
    { bbsem_act *a = bbsem_act_new(&c, err, sizeof err); if (!a) printf("new: %s\n", err); return a; }
}
static volatile int g_ublock;
static int ublocker(bbf_job *j, void *a) { (void)a; while (g_ublock && !bbf_job_cancelled(j)) bbf_sleep_ms(5); return BBF_OK; }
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
    rec("U17", "after install (metadata refresh) without the RA-1 hook: load proceeds with zero admission calls (component check stays the final defence)",
        r == BBF_OK && s.admits == 0 && b.loads == 1, "%s admits %d", bbf_status_name(r), s.admits);
    bbsem_act_free(a);

    /* ---- PH06-SEM-ACT03 (RA02 final adapter contract §2): admission on the main thread before the job, admitted submit,
     * queued cancellation, release on the main thread, D3 end notification and reconciliation */
    {   fake_ra2 r2; bbf_job *bl[3]; int i; uint64_t jid = 0;
        memset(&b, 0, sizeof b); memset(&r2, 0, sizeof r2); b.installed = 1; r2.js = js; r2.held = 1; snprintf(g_set_val, sizeof g_set_val, "1");
        a = mk2(js, &b, &r2, 0, 0);
        r = bbsem_act_request(a, NULL, err, sizeof err); bbsem_act_wait(a, 3000, &r, msg, sizeof msg); bbsem_act_tick(a);
        rec("U18", "admission happens on the main thread BEFORE the job exists; the job is submitted through the admitted-submit hook with that reservation (D2)",
            r == BBF_OK && r2.submits == 1 && r2.admits_at_submit == 1 && r2.submitted_res == r2.ra.next && r2.ra.live == 0 && r2.ra.releases == 1,
            "result %s, submits %d, admits at submit %d, reservation %llu/%llu, live %d", bbf_status_name(r), r2.submits, r2.admits_at_submit,
            (unsigned long long)r2.submitted_res, (unsigned long long)r2.ra.next, r2.ra.live);
        g_ublock = 1;
        for (i = 0; i < 3; i++) bl[i] = bbf_job_submit(js, "test.blocker", "blocker", ublocker, NULL, &e);
        bbf_sleep_ms(50);
        { int loads0 = b.loads, rel0 = r2.ra.releases, cr = -1;
          bbsem_act_request(a, NULL, err, sizeof err);
          if (find_job(js, &jid, title, sizeof title)) cr = bbf_jobs_cancel_id(js, jid);
          /* a cancelled queued job reaches DONE when the pool takes it (without running it): free the workers first */
          g_ublock = 0; for (i = 0; i < 3; i++) if (bl[i]) { bbf_job_wait(bl[i], 3000); bbf_job_release(bl[i]); }
          bbsem_act_wait(a, 3000, &r, msg, sizeof msg);
          bbsem_act_get_stats(a, &s);
          rec("U19", "queued cancellation: the job never ran, its unused reservation is released exactly once, nothing loaded",
              cr == BBF_OK && b.loads == loads0 && r2.ra.releases == rel0 + 1 && r2.ra.live == 0 && !s.reservations_held,
              "cancel %s, loads %d->%d, releases %d->%d, live %d", bbf_status_name(cr), loads0, b.loads, rel0, r2.ra.releases, r2.ra.live); }
        bbsem_act_free(a);

        memset(&b, 0, sizeof b); memset(&r2, 0, sizeof r2); b.installed = 1; r2.js = js; r2.held = 1;
        a = mk2(js, &b, &r2, 0, 1);
        bbsem_act_request(a, NULL, err, sizeof err); bbsem_act_wait(a, 3000, &r, msg, sizeof msg);
        { int kept = b.session && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_READY && r2.ra.live == 1 && b.unloads == 0;
          bbsem_act_tick(a);
          rec("U20", "release_on_main (Option A): the job never releases; retention 0 releases at the next tick on the main thread, then the reservation once",
              r == BBF_OK && kept && !b.session && b.unloads == 1 && r2.ra.live == 0 && r2.ra.releases == 1 && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_INSTALLED_INACTIVE,
              "kept %d, session %d, unloads %d, live %d, releases %d, state %s", kept, b.session, b.unloads, r2.ra.live, r2.ra.releases, st(a)); }
        b.run_rc = BBF_E_BUSY;
        bbsem_act_request(a, NULL, err, sizeof err); bbsem_act_wait(a, 3000, &r, msg, sizeof msg);
        rec("U21", "release_on_main: a failed request leaves no session (the engine keeps none), the reservation is released once; a resource refusal (BBF_E_BUSY) shows Insufficient Resources",
            r == BBF_E_BUSY && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_INSUFFICIENT_RESOURCES && r2.ra.live == 0 && r2.ra.releases == 2 && b.unloads == 1,
            "result %s, state %s, live %d, releases %d", bbf_status_name(r), st(a), r2.ra.live, r2.ra.releases);
        b.run_rc = 0;
        bbsem_act_free(a);

        memset(&b, 0, sizeof b); memset(&r2, 0, sizeof r2); b.installed = 1; r2.js = js; r2.held = 1;
        a = mk2(js, &b, &r2, 600000, 1);
        bbsem_act_request(a, NULL, err, sizeof err); bbsem_act_wait(a, 3000, &r, msg, sizeof msg);
        { int ready = bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_READY;
          bbsem_act_session_ended(a, r2.ra.next + 7);   /* stale: another reservation */
          int still = bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_READY;
          bbsem_act_session_ended(a, r2.ra.next); bbsem_act_get_stats(a, &s);
          rec("U22", "D3 end notification (host unloaded the hosting module): not Ready any more, no backend release, no release call; a stale notification is ignored",
              ready && still && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_INSTALLED_INACTIVE && b.unloads == 0 && r2.ra.releases == 0 && !s.reservations_held && s.ended_by_host == 1,
              "ready %d, stale ignored %d, state %s, unloads %d, releases %d, ended_by_host %d", ready, still, st(a), b.unloads, r2.ra.releases, s.ended_by_host); }
        bbsem_act_request(a, NULL, err, sizeof err); bbsem_act_wait(a, 3000, &r, msg, sizeof msg);
        r2.held = 0;
        { int ready = r == BBF_OK && r2.ra.admits == 2;
          rec("U23", "D3 reconciliation when the state is read (no timer): an ended reservation means no session -> Installed-Inactive, no release call",
              ready && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_INSTALLED_INACTIVE && r2.ra.releases == 0, "readmitted %d, state %s, releases %d", ready, st(a), r2.ra.releases); }
        bbsem_act_free(a);
    }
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

/* ================================================================== PH06-SEM-ACT03 Option A: real bb.subtitle FP32 variant */
#define OA_MOD "bb.subtitle"
static char g_oa_req_model[16384], g_oa_ver[64];
typedef struct oa_be { int prepares, loads, runs, unloads, cunloads; int last_st; char last_msg[700]; char *last_res; const char *provider; } oa_be;
static int oa_installed(void *u, char *d, size_t cap) { (void)u; (void)d; (void)cap; return 1; }   /* packages imported by the probe */
static int oa_prepare(void *u, char *msg, size_t cap) {
    oa_be *b = (oa_be *)u; bbf_error e; int rc; memset(&e, 0, sizeof e); b->prepares++;
    if (bbf_host_is_loaded(g_h, OA_MOD)) return BBF_OK;
    rc = bbf_host_load(g_h, OA_MOD, &e);
    if (rc != BBF_OK) snprintf(msg, cap, "%s", e.message);
    return rc;
}
static int oa_load(void *u, volatile int *c, int *memref, char *msg, size_t cap) { (void)memref; (void)msg; (void)cap; ((oa_be *)u)->loads++; return *c ? BBF_CANCELLED : BBF_OK; }
/* the Studio's model_work: one subtitle@1 compose through the host (validation, signed-feature gate, engine) */
static int oa_compose(const char *req, char **res, char *msg, size_t cap) {
    bbf_engine_call c; bbf_error e; int st;
    memset(&c, 0, sizeof c); memset(&e, 0, sizeof e);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.cap_id = "subtitle@1"; c.request_json = req;
    *res = NULL;
    st = bbf_host_engine_call(g_h, &c, res, &e);
    msg[0] = 0;
    if (*res) { cJSON *j = cJSON_Parse(*res); const cJSON *m = cJSON_GetObjectItemCaseSensitive(j, "message"); if (cJSON_IsString(m)) snprintf(msg, cap, "%s", m->valuestring); cJSON_Delete(j); }
    if (!msg[0]) snprintf(msg, cap, "%s", e.message);
    return st;
}
static int oa_run(void *u, void *rq, volatile int *c, char *msg, size_t cap) {
    oa_be *b = (oa_be *)u; (void)rq; (void)c; b->runs++;
    if (b->last_res) { bbf_free(b->last_res); b->last_res = NULL; }
    b->last_st = oa_compose(g_oa_req_model, &b->last_res, b->last_msg, sizeof b->last_msg);
    snprintf(msg, cap, "%s", b->last_msg);
    return b->last_st;
}
static int oa_unload(void *u) { bbf_error e; memset(&e, 0, sizeof e); ((oa_be *)u)->unloads++; if (!bbf_host_is_loaded(g_h, OA_MOD)) return BBF_OK; return bbf_host_unload_if_idle(g_h, OA_MOD, &e); }
static int oa_cunload(void *u, int t) { bbf_error e; memset(&e, 0, sizeof e); ((oa_be *)u)->cunloads++; if (!bbf_host_is_loaded(g_h, OA_MOD)) return BBF_OK; return bbf_host_unload(g_h, OA_MOD, t, &e); }
static bbsem_act *mk_oa(oa_be *b, bbsem_ra_adapter **ad, int64_t retain) {
    bbsem_act_config c; char err[200]; bbsem_act *a;
    memset(&c, 0, sizeof c); c.abi = 1; c.size = sizeof c; c.jobs = g_js;
    c.backend.user = b; c.backend.installed = oa_installed; c.backend.load = oa_load; c.backend.run = oa_run;
    c.backend.unload_if_idle = oa_unload; c.backend.cancel_and_unload = oa_cunload; c.backend.prepare = oa_prepare;
    c.settings.get = set_get; c.settings.set = set_set; c.settings.free_str = set_free; c.retain_ms = retain; c.release_on_main = 1;
    *ad = bbsem_ra_adapter_new(g_h, OA_MOD); bbsem_ra_adapter_bind(*ad, &c);
    a = bbsem_act_new(&c, err, sizeof err); if (!a) printf("new: %s\n", err);
    bbsem_ra_adapter_attach(*ad, a);
    return a;
}
static void oa_free(bbsem_act *a, bbsem_ra_adapter *ad) { bbsem_act_free(a); bbsem_ra_adapter_free(ad); }
/* compose request: the frozen contract fixture + input.semantic {provider, overrides [], model_pin null} */
static int oa_request(const char *provider, char *out, size_t cap) {
    size_t n; char *t = fx_read(BB_COMPOSE_FIXTURE, &n), *p; cJSON *j, *in, *sem;
    if (!t) return BBF_E_IO;
    j = cJSON_Parse(t); free(t);
    in = cJSON_GetObjectItemCaseSensitive(j, "input");
    if (!cJSON_IsObject(in)) { cJSON_Delete(j); return BBF_E_FORMAT; }
    sem = cJSON_AddObjectToObject(in, "semantic");
    cJSON_AddStringToObject(sem, "provider", provider); cJSON_AddArrayToObject(sem, "overrides"); cJSON_AddNullToObject(sem, "model_pin");
    p = cJSON_PrintUnformatted(j); cJSON_Delete(j);
    if (!p) return BBF_E_INTERNAL;
    snprintf(out, cap, "%s", p); free(p);
    return BBF_OK;
}
/* the bb.subtitle variant as a signed engine package: the accepted engine manifest + (with_feature) the existing feature
 * semantic_model, the runtime package as optional "runtime" package and the "semantic-model" consumes kind */
static int oa_engine_pkg(const char *dll, const char *ver, const char *rt_id, int with_feature) {
    size_t n; char *t = fx_read(BB_SUB_ENGINE_MANIFEST, &n), *em, *bin, extra[600], ename[200], msha[65]; cJSON *m, *pv, *x, *o; fx_entry f[2]; int rc;
    if (!t) return BBF_E_IO;
    m = cJSON_Parse(t); free(t);
    cJSON_ReplaceItemInObjectCaseSensitive(m, "version", cJSON_CreateString(ver));
    pv = cJSON_GetObjectItemCaseSensitive(m, "provides");
    cJSON_ArrayForEach(x, pv) if (with_feature) cJSON_AddItemToArray(cJSON_GetObjectItemCaseSensitive(x, "features"), cJSON_CreateString("semantic_model"));
    o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "package_id", rt_id); cJSON_AddStringToObject(o, "purpose", "runtime");
    cJSON_AddItemToArray(cJSON_GetObjectItemCaseSensitive(m, "optional_packages"), o);
    cJSON_AddItemToArray(cJSON_GetObjectItemCaseSensitive(m, "consumes"), cJSON_CreateString("semantic-model"));
    em = cJSON_PrintUnformatted(m); cJSON_Delete(m);
    if (!(bin = fx_read(dll, &n))) { free(em); return BBF_E_IO; }
    snprintf(ename, sizeof ename, "%s", base_of(dll));
    f[0].name = ename; f[0].data = bin; f[0].len = n; f[1].name = "engine.manifest.json"; f[1].data = em; f[1].len = strlen(em);
    snprintf(extra, sizeof extra, "\"module_abi\":1,\"entry\":\"%s\",\"capabilities\":[\"subtitle@1\"],", ename);
    rc = fx_package(g_repo, &g_key, OA_MOD, ver, "native_module", extra, f, 2, msha);
    if (rc == BBF_OK) rc = bbf_pkg_import(g_pm, g_repo, OA_MOD, ver, NULL, NULL);
    free(bin); free(em);
    return rc;
}
static int oa_new_host(void) {
    bbf_host_config hc; bbf_error e;
    if (bbf_pkg_trust_gate(g_pm, &g_gate, &e) != BBF_OK) return 1;
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1); hc.jobs = g_js; hc.trust = &g_gate; hc.locale = "en";
    if (!(g_h = bbf_host_new(&hc, &e))) { printf("host: %s\n", e.message); return 1; }
    bbf_pkg_set_loaded_query(g_pm, is_loaded_cb, g_h);
    bbf_host_declare(g_h, OA_MOD, OA_MOD, NULL);   /* as the Studio does (bb_subtitle.c) */
    return 0;
}
static int adm(bbf_adm_stats *s) { memset(s, 0, sizeof *s); s->abi = 1; s->size = (uint32_t)sizeof *s; return bbf_adm_stats_get(g_h, 0, s); }
static int retained(void) { int64_t mib = 0; return bbf_adm_retained_mib(g_h, OA_MOD, BBSEM_RA_RETAIN_KEY, &mib) == BBF_OK; }
static volatile int g_block;
static int blocker(bbf_job *j, void *a) { (void)a; while (g_block && !bbf_job_cancelled(j)) bbf_sleep_ms(5); return BBF_OK; }
/* the newest FP32 job (any_state: also a finished one, since a fast job may already be DONE when listed) */
static int oa_find_fp32x(uint64_t *id, int any_state, char *owner, size_t ocap) {
    bbf_job_info in[60]; int n, i, f = 0; memset(in, 0, sizeof in); in[0].abi = 1; in[0].size = sizeof in[0];
    n = bbf_jobs_list(g_js, in, 60);
    for (i = 0; i < n && i < 60; i++) if (!strcmp(in[i].title, BBSEM_ACT_JOB_TITLE) && (any_state || in[i].state != BBF_JOB_DONE) && (!f || in[i].id > *id)) {
        *id = in[i].id; f = 1; if (owner) snprintf(owner, ocap, "%s", in[i].owner); }
    return f;
}
static int oa_find_fp32(uint64_t *id) { return oa_find_fp32x(id, 0, NULL, 0); }

static int oa_setup_runtime(const char *mode, const char *dist, char m_model[65], char m_rt[65]) {
    int ok = !model_pkg(g_user, "bb.semantic.model.fake", "1.0.0", NULL, m_model) && bbf_pkg_import(g_pm, g_user, "bb.semantic.model.fake", "1.0.0", NULL, NULL) == BBF_OK;
    if (!strcmp(mode, "fake")) {
        ok = ok && !rt_pkg(g_user, "bb.semantic.rt.fake", "1.0.0", BB_SEM_FAKE_PLUGIN, m_rt) && bbf_pkg_import(g_pm, g_user, "bb.semantic.rt.fake", "1.0.0", NULL, NULL) == BBF_OK;
    } else {
        static const char *const ext[3] = { ".zip", ".manifest.json", ".manifest.json.sig" }; char s1[1200], s2[1200]; bbf_error e; int i;
        memset(&e, 0, sizeof e);
        bbf_pkg_trust_add(g_pm, "test-j-semantic-runtime", "7b9eb51f1a40781728ccb5e606bec1b11b4af0dba7acaf25e13ac2a70142a5c2", "native", &e);
        for (i = 0; i < 3 && dist; i++) { snprintf(s1, sizeof s1, "%s/runtime.semantic-ort-1.32.0-bb.2%s", dist, ext[i]); snprintf(s2, sizeof s2, "%s/runtime.semantic-ort-1.32.0-bb.2%s", g_user, ext[i]); copy_file(s1, s2); }
        ok = ok && dist && bbf_pkg_import(g_pm, g_user, "runtime.semantic-ort", "1.32.0-bb.2", NULL, NULL) == BBF_OK;
        snprintf(m_rt, 65, "83129ba3db8b24d248f6c3e23fd237bcd72dd2e66608c139624b891e1fec630d");
    }
    return ok;
}

static int run_optiona(const char *dll, const char *mode, const char *dist) {
    const int fake = !strcmp(mode, "fake");
    const char *rt_id = fake ? "bb.semantic.rt.fake" : "runtime.semantic-ort";
    char m_model[65] = "", m_rt[65] = "", err[700], msg[700], req_rules[16384], req_off[16384]; bbf_adm_stats s0, s1; bbsem_act_stats as; bbsem_ra_adapter_stats rs;
    oa_be b; bbsem_ra_adapter *ad = NULL; bbsem_act *a; int r = 0, sub;
    snprintf(g_oa_ver, sizeof g_oa_ver, "%s", fake ? "1.2.0-eng.1.test-fake" : "1.2.0-eng.1.test-ort");
#ifndef _WIN32
    setenv("BBSS_FAKE_ABI", "3", 1);
#else
    _putenv_s("BBSS_FAKE_ABI", "3");
#endif
    if (oa_request("model", g_oa_req_model, sizeof g_oa_req_model) || oa_request("rules", req_rules, sizeof req_rules) || oa_request("off", req_off, sizeof req_off)) {
        rec("O00", "compose requests", 0, "fixture %s unreadable", BB_COMPOSE_FIXTURE); return 1; }

    /* ---- signed-feature gate (fresh store): the SAME engine binary signed WITHOUT semantic_model is refused by the host */
    if (setup("semact-oa-gate")) return 1;
    {   int ok = oa_setup_runtime(mode, dist, m_model, m_rt) && oa_engine_pkg(dll, g_oa_ver, rt_id, 0) == BBF_OK && !oa_new_host();
        memset(&b, 0, sizeof b); snprintf(g_set_val, sizeof g_set_val, "1");
        a = ok ? mk_oa(&b, &ad, 0) : NULL;
        sub = a ? bbsem_act_request(a, NULL, err, sizeof err) : -1;
        if (sub == BBF_OK) bbsem_act_wait(a, 30000, &r, msg, sizeof msg);
        if (a) bbsem_act_tick(a);
        adm(&s1);
        rec("O00", "signed-feature gate: the same engine signed WITHOUT semantic_model -> the host refuses provider \"model\" before the engine runs; truthful Error, no model or runtime lease, reservation released, no Rules result",
            ok && sub == BBF_OK && r != BBF_OK && strstr(msg, "semantic_model") && a && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_ERROR &&
            bbf_pkg_lease_count(g_pm, "bb.semantic.model.fake") == 0 && bbf_pkg_lease_count(g_pm, rt_id) == 0 && s1.inflight_tickets == 0 && s1.retained_sessions == 0,
            "setup %d submit %s result %s: %s; inflight %d retained %d", ok, bbf_status_name(sub), bbf_status_name(r), msg, s1.inflight_tickets, s1.retained_sessions);
        if (a) oa_free(a, ad);
        if (g_h) { bbf_host_free(g_h); g_h = NULL; }
        bbf_jobs_free(g_js); bbf_pkg_close(g_pm); g_js = NULL; g_pm = NULL;
    }

    /* ---- the engineering variant WITH semantic_model */
    if (setup("semact-oa")) return 1;
    {   int ok = oa_setup_runtime(mode, dist, m_model, m_rt), e1 = oa_engine_pkg(dll, g_oa_ver, rt_id, 1), h = ok && e1 == BBF_OK ? oa_new_host() : 1;
        rec("O01", "engineering engine bb.subtitle (FP32 variant, distinct immutable identity) imported as a signed package declaring the existing subtitle@1 feature semantic_model; fake model + runtime packages installed (TEST trust)",
            ok && e1 == BBF_OK && !h, "engine %s %s, runtime %s %.12s, model %.12s", g_oa_ver, bbf_status_name(e1), rt_id, m_rt, m_model);
        if (!ok || e1 != BBF_OK || h) goto out;
    }
    /* RA-5 + zero eager initialisation: launch and workspace restore */
    snprintf(g_set_val, sizeof g_set_val, "1");
    for (int launch = 1; launch <= 2; launch++) {
        char id[8]; memset(&b, 0, sizeof b);
        a = mk_oa(&b, &ad, 0); bbsem_act_get_stats(a, &as); adm(&s0);
        snprintf(id, sizeof id, "O0%d", 1 + launch);
        rec(id, launch == 1 ? "launch (FP32 installed, opt-in persisted): no bb.subtitle load, no runtime/model lease, no job; Resource Admission: 0 probes, 0 in flight, 0 retained (RA-5)"
                            : "workspace restore (second launch): still zero heavy initialisation and zero resource probes (RA-5)",
            !bbf_host_is_loaded(g_h, OA_MOD) && bbf_pkg_lease_count(g_pm, rt_id) == 0 && bbf_pkg_lease_count(g_pm, "bb.semantic.model.fake") == 0 && !as.jobs_submitted && !as.admits &&
            !b.prepares && s0.probes == 0 && s0.inflight_tickets == 0 && s0.retained_sessions == 0 && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_INSTALLED_INACTIVE,
            "loaded %d, leases rt %d model %d, jobs %d, admits %d, RA probes %llu inflight %d retained %d, state %s", bbf_host_is_loaded(g_h, OA_MOD),
            bbf_pkg_lease_count(g_pm, rt_id), bbf_pkg_lease_count(g_pm, "bb.semantic.model.fake"), as.jobs_submitted, as.admits, (unsigned long long)s0.probes, s0.inflight_tickets, s0.retained_sessions, st(a));
        if (launch == 1) oa_free(a, ad);
    }
    /* the full path: request -> admitted job -> gate -> host services -> runtime -> result/refusal (retention 0) */
    {   uint64_t jid = 0; int found; char title[128] = "";
        double t0 = now_s();
        sub = bbsem_act_request(a, NULL, err, sizeof err);
        adm(&s1); found = oa_find_fp32x(&jid, 1, title, sizeof title); bbsem_ra_adapter_stats_get(ad, &rs);
        rec("O04", "explicit request: reserved on the main thread BEFORE the job exists (RA-1, 1564 MiB), then ONE FP32 job submitted bound to it, owned by bb.subtitle (D1/D2)",
            sub == BBF_OK && found && !strcmp(title, OA_MOD) && s1.admitted == 1 && rs.reserves == 1 && rs.submits == 1 && s1.probes >= 1,
            "submit %s, job %d owner %s, RA admitted %llu probes %llu inflight %d (%lld MiB), adapter reserves %d submits %d",
            bbf_status_name(sub), found, title, (unsigned long long)s1.admitted, (unsigned long long)s1.probes, s1.inflight_tickets, (long long)s1.inflight_mib, rs.reserves, rs.submits);
        bbsem_act_wait(a, 120000, &r, msg, sizeof msg);
        adm(&s1);
        if (fake)
            rec("O05", "the engine's FP32 provider through the host's verified services: compose with provider \"model\" returns the model result (fake runtime plugin; NOT FP32 quality evidence); provenance names the model; no Rules substitute",
                r == BBF_OK && strstr(msg, "provider model (FP32") && strstr(msg, "bb.semantic.model.fake") && b.last_res && strstr(b.last_res, "\"emphasis\"") &&
                bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_READY, "result %s in %.1f ms: %s; state %s", bbf_status_name(r), (now_s() - t0) * 1000, msg, st(a));
        else
            rec("O05", "the engine reaches the REAL runtime through the host's verified services (runtime.semantic-ort 1.32.0-bb.2); the real ONNX Runtime rejects the FAKE model -> truthful refusal, no session, no Rules result; NOT FP32 inference acceptance",
                r == BBF_E_UNAVAILABLE && strstr(msg, "E_INFERENCE") && strstr(msg, "nothing substituted") && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_ERROR &&
                bbf_host_is_loaded(g_h, OA_MOD),   /* a truthful refusal, never a quarantine of the engine */
                "result %s in %.1f ms: %s; state %s", bbf_status_name(r), (now_s() - t0) * 1000, msg, st(a));
        if (fake)
            rec("O06", "after the job (retention 0): the session is resident in bb.subtitle until the main thread releases it, so it is the retained account (bb.subtitle / semantic.session); nothing is double counted",
                retained() && bbf_host_is_loaded(g_h, OA_MOD) && s1.inflight_tickets == 0 && s1.retained_sessions == 1, "retained %d, module loaded %d, inflight %d, retained sessions %d (%lld MiB)",
                retained(), bbf_host_is_loaded(g_h, OA_MOD), s1.inflight_tickets, s1.retained_sessions, (long long)s1.retained_mib);
        else
            rec("O06", "a failed request is never retained: the reservation is released at DONE (once), no retained account",
                !retained() && s1.inflight_tickets == 0 && s1.retained_sessions == 0, "retained %d inflight %d", retained(), s1.inflight_tickets);
        bbsem_act_tick(a);
        adm(&s1); bbsem_act_get_stats(a, &as); bbsem_ra_adapter_stats_get(ad, &rs);
        rec("O07", fake ? "release (retention 0, next tick on the main thread): bb.subtitle unloaded, session ended, retained account ended, model lease returned; state Installed-Inactive; one reservation, never released twice"
                        : "after the refusal: no session, no retained account, no model lease; the Error stays shown; one reservation, never released twice",
            (!fake || !bbf_host_is_loaded(g_h, OA_MOD)) && !retained() && s1.retained_sessions == 0 && s1.inflight_tickets == 0 && bbf_pkg_lease_count(g_pm, "bb.semantic.model.fake") == 0 &&
            bbsem_act_get_state(a, NULL, 0) == (fake ? BBSEM_ACT_INSTALLED_INACTIVE : BBSEM_ACT_ERROR) && rs.reserves == 1 && rs.release_ok <= 1 && !as.reservations_held,
            "loaded %d retained %d inflight %d, model leases %d, state %s, adapter reserves %d release ok %d noop %d listener %d",
            bbf_host_is_loaded(g_h, OA_MOD), retained(), s1.inflight_tickets, bbf_pkg_lease_count(g_pm, "bb.semantic.model.fake"), st(a), rs.reserves, rs.release_ok, rs.release_noop, rs.listener_calls);
    }
    oa_free(a, ad);
    /* host unload while retained (D3): the listener and, without it, reconciliation; reuse without a second reservation */
    if (fake) {
        bbf_error e; int rr;
        memset(&b, 0, sizeof b); a = mk_oa(&b, &ad, 600000);
        bbsem_act_request(a, NULL, err, sizeof err); bbsem_act_wait(a, 60000, &r, msg, sizeof msg);
        bbsem_act_request(a, NULL, err, sizeof err); bbsem_act_wait(a, 60000, &r, msg, sizeof msg);
        bbsem_ra_adapter_stats_get(ad, &rs); adm(&s1);
        rec("O08", "bounded retention: a second request reuses the resident session with NO second heavy reservation (one load, two composes); one retained account",
            r == BBF_OK && rs.reserves == 1 && b.runs == 2 && retained() && s1.retained_sessions == 1 && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_READY,
            "result %s, reserves %d, composes %d, retained %d", bbf_status_name(r), rs.reserves, b.runs, retained());
        memset(&e, 0, sizeof e); rr = bbf_host_unload_if_idle(g_h, OA_MOD, &e);
        bbsem_ra_adapter_stats_get(ad, &rs); bbsem_act_get_stats(a, &as);
        rec("O09", "the host unloads bb.subtitle (D3): RA ends the retained account and its end listener tells the controller -> no stale Ready, no backend release and no release call (nothing left)",
            rr == BBF_OK && rs.listener_calls >= 1 && !retained() && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_INSTALLED_INACTIVE && b.unloads == 0 && b.cunloads == 0 && as.ended_by_host >= 1 && !as.reservations_held,
            "unload %s, listener %d, retained %d, state %s, backend unloads %d, ended_by_host %d", bbf_status_name(rr), rs.listener_calls, retained(), st(a), b.unloads, as.ended_by_host);
        bbsem_act_request(a, NULL, err, sizeof err); bbsem_act_wait(a, 60000, &r, msg, sizeof msg);
        bbf_adm_set_end_listener(g_h, NULL, NULL);
        memset(&e, 0, sizeof e); rr = bbf_host_unload_if_idle(g_h, OA_MOD, &e);
        rec("O10", "without the listener, reconciliation when the state is read (bbf_adm_reservation_state, no OS query) still ends Ready after an unload",
            r == BBF_OK && rr == BBF_OK && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_INSTALLED_INACTIVE, "request %s, unload %s, state %s", bbf_status_name(r), bbf_status_name(rr), st(a));
        oa_free(a, ad);
    }
    /* queued cancellation: the FP32 job waits behind bb.subtitle's RA-2 slots (signed max_concurrent_jobs 4) and is cancelled */
    {   bbf_job *bl[4]; bbf_error e; uint64_t jid = 0; int i, nb = 0, cr = -1, queued = 0;
        memset(&b, 0, sizeof b); a = mk_oa(&b, &ad, 0);
        memset(&e, 0, sizeof e); bbf_host_load(g_h, OA_MOD, &e);
        g_block = 1;
        for (i = 0; i < 4; i++) if ((bl[i] = bbf_host_submit(g_h, OA_MOD, "blocker", blocker, NULL, &e)) != NULL) nb++;
        bbf_sleep_ms(100);
        sub = bbsem_act_request(a, NULL, err, sizeof err);
        bbf_sleep_ms(100);
        if (oa_find_fp32(&jid)) { bbf_job_info in[60]; int n, k; memset(in, 0, sizeof in); in[0].abi = 1; in[0].size = sizeof in[0]; n = bbf_jobs_list(g_js, in, 60);
            for (k = 0; k < n && k < 60; k++) if (in[k].id == jid) queued = in[k].state == BBF_JOB_QUEUED;
            cr = bbf_jobs_cancel_id(g_js, jid); }
        g_block = 0;   /* the cancelled queued job reaches DONE when a slot frees (it never runs) */
        for (i = 0; i < 4; i++) if (bl[i]) { bbf_job_wait(bl[i], 5000); bbf_job_release(bl[i]); }
        bbsem_act_wait(a, 10000, &r, msg, sizeof msg);
        bbsem_act_tick(a); adm(&s1); bbsem_act_get_stats(a, &as);
        rec("O11", "queued cancellation: an FP32 job waiting for a bb.subtitle slot is cancelled from its Job Center row -> its unused reservation is released (once), the work never ran, nothing loaded",
            nb == 4 && sub == BBF_OK && queued && cr == BBF_OK && b.runs == 0 && s1.inflight_tickets == 0 && s1.retained_sessions == 0 && !as.reservations_held &&
            bbf_pkg_lease_count(g_pm, "bb.semantic.model.fake") == 0, "blockers %d, submit %s, queued %d, cancel %s, runs %d, inflight %d, held %d",
            nb, bbf_status_name(sub), queued, bbf_status_name(cr), b.runs, s1.inflight_tickets, as.reservations_held);
        oa_free(a, ad);
        memset(&e, 0, sizeof e); bbf_host_unload_if_idle(g_h, OA_MOD, &e);
    }
    /* Rules / off compatibility through the same engine variant (no controller, no admission, no model) */
    {   char *res = NULL; int r1, r2; bbf_error e0; memset(&e0, 0, sizeof e0);
        bbf_host_load(g_h, OA_MOD, &e0);   /* as the Studio does (bbf_host_require) before its first engine call */
        r1 = oa_compose(req_rules, &res, msg, sizeof msg); { int ok1 = r1 == BBF_OK && strstr(msg, "provider rules"); bbf_free(res); res = NULL;
        r2 = oa_compose(req_off, &res, err, sizeof err); bbf_free(res);
        rec("O12", "Rules and off stay unchanged through the FP32 variant: provider rules / off compose OK without any model, runtime or reservation",
            ok1 && r2 == BBF_OK && strstr(err, "provider off") && bbf_pkg_lease_count(g_pm, "bb.semantic.model.fake") == 0, "rules %s (%s) | off %s (%s)", bbf_status_name(r1), msg, bbf_status_name(r2), err); }
        memset(&s1, 0, sizeof s1); bbf_error e; memset(&e, 0, sizeof e); bbf_host_unload_if_idle(g_h, OA_MOD, &e);
    }
    /* not opted in: refused before anything (no admission, no job) */
    {   memset(&b, 0, sizeof b); snprintf(g_set_val, sizeof g_set_val, "0"); a = mk_oa(&b, &ad, 0); adm(&s0);
        sub = bbsem_act_request(a, NULL, err, sizeof err); adm(&s1); bbsem_ra_adapter_stats_get(ad, &rs);
        rec("O13", "explicit FP32 request without opt-in: BBF_E_STATE, no reservation, no job, never routed to Rules",
            sub == BBF_E_STATE && rs.reserves == 0 && s1.admitted == s0.admitted && !b.prepares, "%s %s", bbf_status_name(sub), err);
        oa_free(a, ad); snprintf(g_set_val, sizeof g_set_val, "1");
    }
    adm(&s1);
    rec("O14", "end: no reservation in flight, no retained account, bb.subtitle not loaded (RA-5 at rest)",
        s1.inflight_tickets == 0 && s1.retained_sessions == 0 && !bbf_host_is_loaded(g_h, OA_MOD), "inflight %d retained %d loaded %d", s1.inflight_tickets, s1.retained_sessions, bbf_host_is_loaded(g_h, OA_MOD));
out:
    if (b.last_res) bbf_free(b.last_res);
    if (g_h) { bbf_host_free(g_h); g_h = NULL; }
    if (g_js) bbf_jobs_free(g_js);
    if (g_pm) bbf_pkg_close(g_pm);
    printf("sem_act_probe optiona %s: %d PASS, %d FAIL\n", mode, g_pass, g_fail);
    return g_fail ? 1 : 0;
}

/* ================================================================== BB-PRODUCT-INT06: the ISSUED engineering engine
 * bb.subtitle 1.2.0-eng.1 (restricted draft pkg/bb.subtitle/v1.2.0-eng.1) through the PRODUCT installer pins: the accepted
 * bb.subtitle 1.1.0 is active first (as the Studio kit installs it); the user's folder holds the issued engine, the canonical
 * runtime 1.32.0-bb.2 (both recovered from their drafts, unchanged) and a FAKE model (cloud CI never has weights, so the
 * model content pins are the fixture's; engine and runtime pins are the product's). The issued engine looks for the REAL
 * pinned model bb.semantic.shenavasanj-fp32 1.0.0-bb.1, which is not installed: an explicit FP32 request passes admission,
 * Job Center and the signed-feature gate and ends in the engine's truthful refusal (no Rules substitute). NOT FP32 inference
 * acceptance (that needs the locally built real model: owner-run A1-A10). */
static bbsem_install_pins g_is_pins;
static int is_installed(void *u, char *d, size_t cap) { (void)u; return bbsem_install_status(g_pm, &g_is_pins, d, cap); }
static bbsem_act *mk_is(oa_be *b, bbsem_ra_adapter **ad) {
    bbsem_act_config c; char err[200]; bbsem_act *a;
    memset(&c, 0, sizeof c); c.abi = 1; c.size = sizeof c; c.jobs = g_js;
    c.backend.user = b; c.backend.installed = is_installed; c.backend.load = oa_load; c.backend.run = oa_run;
    c.backend.unload_if_idle = oa_unload; c.backend.cancel_and_unload = oa_cunload; c.backend.prepare = oa_prepare;
    c.settings.get = set_get; c.settings.set = set_set; c.settings.free_str = set_free; c.retain_ms = 0; c.release_on_main = 1;
    *ad = bbsem_ra_adapter_new(g_h, OA_MOD); bbsem_ra_adapter_bind(*ad, &c);
    a = bbsem_act_new(&c, err, sizeof err); if (!a) printf("new: %s\n", err);
    bbsem_ra_adapter_attach(*ad, a);
    return a;
}
static int run_issued(const char *dist, const char *engine_msha) {
    static const char *const EV = "1.2.0-eng.1", *const RV = "1.32.0-bb.2";
    static const char *const ext[3] = { ".zip", ".manifest.json", ".manifest.json.sig" };
    char m_model[65] = "", err[700], msg[700], req_rules[16384], s1p[1200], s2p[1200], v[64] = "", bad[1000];
    bbsem_install_plan pl; bbsem_install_pins wrong; bbf_adm_stats a0, a1; bbsem_ra_adapter_stats rs; bbsem_act_stats as;
    oa_be b; bbsem_ra_adapter *ad = NULL; bbsem_act *a = NULL; int r = 0, sub, i, ok; bbf_error e;
    memset(&b, 0, sizeof b);
    if (oa_request("model", g_oa_req_model, sizeof g_oa_req_model) || oa_request("rules", req_rules, sizeof req_rules)) { rec("I00", "compose requests", 0, "%s", BB_COMPOSE_FIXTURE); return 1; }
    if (setup("semact-issued")) return 1;
    memset(&e, 0, sizeof e);
    /* the Studio kit's TEST key and the accepted engine 1.1.0, as bb_subtitle.c install_kit does */
    bbf_pkg_trust_add(g_pm, "test-bb-subtitle-ci", "e22288d87e20a53cbba0c98db69193a2cd17aa6835a5fb95c374dbc131705751", "native,data", &e);
    ok = bbf_pkg_import(g_pm, dist, "bb.subtitle", "1.1.0", NULL, &e) == BBF_OK;
    bbf_pkg_active(g_pm, "bb.subtitle", v, sizeof v, NULL, 0);
    /* the user's folder: issued engine + canonical runtime (unchanged bytes) + fake model */
    for (i = 0; i < 3; i++) {
        snprintf(s1p, sizeof s1p, "%s/bb.subtitle-%s%s", dist, EV, ext[i]); snprintf(s2p, sizeof s2p, "%s/bb.subtitle-%s%s", g_user, EV, ext[i]); ok = ok && copy_file(s1p, s2p) == BBF_OK;
        snprintf(s1p, sizeof s1p, "%s/runtime.semantic-ort-%s%s", dist, RV, ext[i]); snprintf(s2p, sizeof s2p, "%s/runtime.semantic-ort-%s%s", g_user, RV, ext[i]); ok = ok && copy_file(s1p, s2p) == BBF_OK;
    }
    ok = ok && !model_pkg(g_user, "bb.semantic.model.fake", "1.0.0", NULL, m_model);
    rec("I00", "accepted bb.subtitle 1.1.0 active (Studio kit, TEST key test-bb-subtitle-ci); the folder holds the ISSUED engine 1.2.0-eng.1 and the canonical runtime 1.32.0-bb.2 unchanged, plus a FAKE model (no weights)",
        ok && !strcmp(v, "1.1.0"), "active %s, model manifest %.12s, %s", v, m_model, e.message);
    memset(&g_is_pins, 0, sizeof g_is_pins);
    g_is_pins.runtime_id = "runtime.semantic-ort"; g_is_pins.runtime_version = RV; g_is_pins.runtime_manifest_sha256 = "83129ba3db8b24d248f6c3e23fd237bcd72dd2e66608c139624b891e1fec630d";
    g_is_pins.model_id = "bb.semantic.model.fake"; g_is_pins.model_version = "1.0.0"; g_is_pins.model_onnx_name = "fake_int8.onnx";
    g_is_pins.model_onnx_sha256 = "61ea2f7c6b7060e3d71965b68c5f24f6bb38993eb1e7e3e36f6bad5139594dab"; g_is_pins.model_vocab_sha256 = "d793fedeade4adb8e2f77f9eb7f353abc4c6da9603f039cd1e572e47e3b0f90c";
    g_is_pins.engine_id = "bb.subtitle"; g_is_pins.engine_version = EV; g_is_pins.engine_manifest_sha256 = engine_msha;
    g_is_pins.runtime_key_id = "test-j-semantic-runtime"; g_is_pins.runtime_key_pub = "7b9eb51f1a40781728ccb5e606bec1b11b4af0dba7acaf25e13ac2a70142a5c2";
    g_is_pins.model_key_id = "test-j-semantic-model"; g_is_pins.model_key_pub = "ffd2c15259d9fd734b98f9994d4b298034c28b2edd67eb71dce40497ba37039b";
    wrong = g_is_pins; wrong.engine_manifest_sha256 = "0000000000000000000000000000000000000000000000000000000000000000";
    r = bbsem_install_plan_from(g_user, &wrong, &pl, bad, sizeof bad);
    rec("I01", "plan refuses an engine whose manifest is not the pinned identity (BBF_E_VERIFY), nothing installed",
        r == BBF_E_VERIFY && strstr(bad, "not the pinned identity") && !active("runtime.semantic-ort"), "%s %s", bbf_status_name(r), bad);
    r = bbsem_install_plan_from(g_user, &g_is_pins, &pl, err, sizeof err);
    rec("I02", "plan: issued engine manifest equals the product pin; sizes disclosed from the three manifests (engine + runtime + model)",
        r == BBF_OK && !strcmp(pl.engine_manifest_sha256, engine_msha) && pl.engine_download > 0 && pl.engine_installed > 0 && pl.download_bytes == pl.runtime_download + pl.model_download + pl.engine_download,
        "%s engine %.12s %lld/%lld B, total download %lld B %s", bbf_status_name(r), pl.engine_manifest_sha256, (long long)pl.engine_download, (long long)pl.engine_installed, (long long)pl.download_bytes, err);
    r = bbsem_install_run(g_pm, g_root, g_user, &g_is_pins, &pl, NULL, err, sizeof err);
    v[0] = 0; bbf_pkg_active(g_pm, "bb.subtitle", v, sizeof v, NULL, 0);
    rec("I03", "user-initiated install through the real package manager: engineering keys added, runtime + model + engine verified and imported; bb.subtitle 1.2.0-eng.1 active, 1.1.0 retained",
        r == BBF_OK && bbsem_install_status(g_pm, &g_is_pins, NULL, 0) == 1 && !strcmp(v, EV), "%s active %s %s", bbf_status_name(r), v, err);
    if (r != BBF_OK || oa_new_host()) goto out;
    /* launch and workspace restore: zero heavy initialisation (opted in, installed) */
    snprintf(g_set_val, sizeof g_set_val, "1");
    a = mk_is(&b, &ad); bbsem_act_get_stats(a, &as); adm(&a0);
    rec("I04", "launch / restore with the issued engine installed and opt-in persisted: Installed-Inactive, bb.subtitle not loaded, no lease, no job, 0 RA probes (installed, opted in and loaded are independent)",
        bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_INSTALLED_INACTIVE && !bbf_host_is_loaded(g_h, OA_MOD) && bbf_pkg_lease_count(g_pm, "runtime.semantic-ort") == 0 &&
        !as.jobs_submitted && a0.probes == 0 && a0.inflight_tickets == 0, "state %s loaded %d jobs %d probes %llu", st(a), bbf_host_is_loaded(g_h, OA_MOD), as.jobs_submitted, (unsigned long long)a0.probes);
    {   uint64_t jid = 0; char owner[128] = ""; int found;
        sub = bbsem_act_request(a, NULL, err, sizeof err);
        adm(&a1); found = oa_find_fp32x(&jid, 1, owner, sizeof owner); bbsem_ra_adapter_stats_get(ad, &rs);
        rec("I05", "explicit FP32 request: shared admission reserves on the main thread, then ONE Job Center job owned by bb.subtitle (admitted submit)",
            sub == BBF_OK && found && !strcmp(owner, OA_MOD) && rs.reserves == 1 && rs.submits == 1, "submit %s, job %d owner %s, reserves %d submits %d", bbf_status_name(sub), found, owner, rs.reserves, rs.submits);
        bbsem_act_wait(a, 120000, &r, msg, sizeof msg);
        v[0] = 0; bbf_pkg_active(g_pm, "bb.subtitle", v, sizeof v, NULL, 0);
        rec("I06", "the host loads the ISSUED engine 1.2.0-eng.1 under TEST trust, the signed-feature gate admits provider \"model\" (semantic_model is signed), the engine asks the host services for the pinned REAL model, which is not installed -> truthful refusal, nothing substituted, no Rules result, engine not quarantined",
            r != BBF_OK && !strcmp(v, EV) && !strstr(msg, "needs the signed feature") && strstr(msg, "nothing substituted") &&
            !(b.last_res && strstr(b.last_res, "provider rules")) && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_ERROR && bbf_host_is_loaded(g_h, OA_MOD),
            "result %s, active %s, state %s: %s", bbf_status_name(r), v, st(a), msg);
        bbsem_act_tick(a); adm(&a1); bbsem_act_get_stats(a, &as);
        rec("I07", "after the refusal: reservation released once, no retained session, no model or runtime lease",
            a1.inflight_tickets == 0 && a1.retained_sessions == 0 && !as.reservations_held && bbf_pkg_lease_count(g_pm, "bb.semantic.model.fake") == 0,
            "inflight %d retained %d held %d", a1.inflight_tickets, a1.retained_sessions, as.reservations_held);
    }
    {   char *res = NULL; int r1 = oa_compose(req_rules, &res, msg, sizeof msg);
        rec("I08", "Rules works by default through the issued engine: provider rules composes without admission, model or runtime", r1 == BBF_OK && strstr(msg, "provider rules"), "%s %s", bbf_status_name(r1), msg);
        bbf_free(res); }
    oa_free(a, ad); a = NULL;
    /* removal (the Optional card unloads an idle bb.subtitle on the main thread first) */
    memset(&e, 0, sizeof e); bbf_host_unload_if_idle(g_h, OA_MOD, &e);
    r = bbsem_install_remove(g_pm, NULL, &g_is_pins, err, sizeof err);
    v[0] = 0; bbf_pkg_active(g_pm, "bb.subtitle", v, sizeof v, NULL, 0);
    rec("I09", "user removal: the FP32 engine is removed first and the package manager re-activates the retained accepted 1.1.0; model removed; runtime removed or, when its process-lifetime library is still mapped, reported truthfully",
        (r == BBF_OK || (r == BBF_E_BUSY && (strstr(err, "restart") || strstr(err, "next starts")))) && !strcmp(v, "1.1.0") && !active("bb.semantic.model.fake") &&
        bbsem_install_status(g_pm, &g_is_pins, NULL, 0) == 0, "%s active %s: %s", bbf_status_name(r), v, err);
    {   char *res = NULL; int r1; memset(&e, 0, sizeof e); bbf_host_load(g_h, OA_MOD, &e);
        r1 = oa_compose(req_rules, &res, msg, sizeof msg); bbf_free(res);
        if (b.last_res) bbf_free(b.last_res);
        memset(&b, 0, sizeof b); a = mk_is(&b, &ad); adm(&a0);
        sub = bbsem_act_request(a, NULL, err, sizeof err); adm(&a1);
        rec("I10", "after removal: Rules still composes on 1.1.0; an FP32 request is refused truthfully (not installed) with no reservation and no Rules substitute",
            r1 == BBF_OK && strstr(msg, "provider rules") && sub == BBF_E_UNAVAILABLE && a1.admitted == a0.admitted && bbsem_act_get_state(a, NULL, 0) == BBSEM_ACT_NOT_INSTALLED,
            "rules %s, request %s (%s), state %s", bbf_status_name(r1), bbf_status_name(sub), err, st(a));
        oa_free(a, ad); a = NULL; memset(&e, 0, sizeof e); bbf_host_unload_if_idle(g_h, OA_MOD, &e); }
    adm(&a1);
    rec("I11", "end: no reservation in flight, no retained account, bb.subtitle not loaded", a1.inflight_tickets == 0 && a1.retained_sessions == 0 && !bbf_host_is_loaded(g_h, OA_MOD),
        "inflight %d retained %d loaded %d", a1.inflight_tickets, a1.retained_sessions, bbf_host_is_loaded(g_h, OA_MOD));
out:
    if (b.last_res) bbf_free(b.last_res);
    if (a) oa_free(a, ad);
    if (g_h) { bbf_host_free(g_h); g_h = NULL; }
    if (g_js) bbf_jobs_free(g_js);
    if (g_pm) bbf_pkg_close(g_pm);
    printf("sem_act_probe issued: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

int main(int argc, char **argv) {
    if (argc >= 2 && !strcmp(argv[1], "unit")) return run_unit();
    if (argc >= 2 && !strcmp(argv[1], "host")) return run_host();
    if (argc >= 3 && !strcmp(argv[1], "real")) return run_real(argv[2], argc >= 4 ? argv[3] : NULL);
    if (argc >= 3 && !strcmp(argv[1], "real-restart")) return run_restart(argv[2]);
    if (argc >= 4 && !strcmp(argv[1], "optiona")) return run_optiona(argv[2], argv[3], argc >= 5 ? argv[4] : NULL);
    if (argc >= 4 && !strcmp(argv[1], "issued")) return run_issued(argv[2], argv[3]);
    fprintf(stderr, "usage: sem_act_probe unit | host | real DIST_DIR [RESTART_STATE] | real-restart RESTART_STATE | optiona ENGINE_DLL fake|ort [DIST_DIR] | issued DIST_DIR ENGINE_MANIFEST_SHA256\n");
    return 2;
}
