/* PH03-CR002-QA01 (E-QA) deterministic probe for the 3b77cfb fix: bbf_pkg_close must wait for the CURRENT owner of the
 * package manager without a bound (N-12 single owner), from the main thread and from a worker thread.
 * Not part of the product build; compiled against the test-trust package library by qa/phase03/cr002-interop/probes/
 * run_probe.sh. Markers: qa_close_wait=<case>:<ms>:<PASS|FAIL>.
 *
 *   CW-1  main thread closes while a job thread holds the owner for HOLD_MS after close started: close returns only
 *         after the holder released (elapsed >= HOLD_MS - SLACK), holder observed the retired handle, no crash.
 *   CW-2  same with close issued from a worker thread (bbf_pkg_close "may wait on any thread").
 *   CW-3  a second job thread waiting for the owner while close runs: it returns (BBF_OK before close or BBF_E_ARG
 *         "closed"), never touches freed memory (exercised under ASan where available).
 * Pre-fix behaviour (c714f85..d7cfd43: enter_mode(pm, 1) = 1 ms bound) makes CW-1/CW-2 return after ~1 ms -> FAIL. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include "pkg_fixture.h"
#include <stdio.h>
#include <string.h>

void bbf_pkg__test_hold_owner(bbf_pkgmgr *pm, volatile int *release, volatile int *held);

#define HOLD_MS 300
#define SLACK_MS 60

typedef struct hold { bbf_pkgmgr *pm; volatile int release, held; } hold;
static void hold_thread(void *p) { hold *a = (hold *)p; bbf_pkg__test_hold_owner(a->pm, &a->release, &a->held); }
typedef struct timer { hold *h; int ms; } timer;
static void timer_thread(void *p) { timer *t = (timer *)p; bbf_sleep_ms(t->ms); t->h->release = 1; }
typedef struct waiter { bbf_pkgmgr *pm; volatile int done; int ok, code; } waiter;
static void waiter_thread(void *p) {
    waiter *w = (waiter *)p;
    bbf_error e;
    char *s;
    memset(&e, 0, sizeof e);
    s = bbf_pkg_list_json(w->pm, &e);
    w->ok = s != NULL;
    w->code = s ? 0 : e.code;
    bbf_free(s);
    w->done = 1;
}
typedef struct closer { bbf_pkgmgr *pm; double elapsed; } closer;
static void closer_thread(void *p) { closer *c = (closer *)p; double t0 = bbf_now(); bbf_pkg_close(c->pm); c->elapsed = bbf_now() - t0; }

static int fails;
static void verdict(const char *name, double ms, int ok) {
    printf("qa_close_wait=%s:%.1f:%s\n", name, ms, ok ? "PASS" : "FAIL");
    fails += !ok;
}

static void one(const char *name, const char *root, int from_worker, int with_waiter) {
    bbf_error e;
    bbf_pkgmgr *pm = fx_open(root, &e);
    hold h;
    timer t;
    waiter w;
    closer c;
    bbf_thread *th, *tt, *tw = NULL, *tc = NULL;
    double ms;
    int i, ok;
    memset(&w, 0, sizeof w);
    memset(&c, 0, sizeof c);
    memset(&t, 0, sizeof t);
    if (!pm) { printf("open failed: %s\n", e.message); verdict(name, -1, 0); return; }
    memset(&h, 0, sizeof h);
    h.pm = pm;
    th = bbf_thread_start(hold_thread, &h);
    for (i = 0; i < 4000 && h.held != 1; i++) bbf_sleep_ms(1);
    if (h.held != 1) { verdict(name, -1, 0); return; }
    if (with_waiter) {
        w.pm = pm;
        tw = bbf_thread_start(waiter_thread, &w);
        bbf_sleep_ms(20);
    }
    t.h = &h;
    t.ms = HOLD_MS;
    tt = bbf_thread_start(timer_thread, &t);   /* release HOLD_MS after this point, i.e. after close has started */
    if (from_worker) {
        c.pm = pm;
        c.elapsed = -1;
        tc = bbf_thread_start(closer_thread, &c);
        bbf_thread_join(tc);
        ms = c.elapsed * 1000.0;
    } else {
        double t0 = bbf_now();
        bbf_pkg_close(pm);
        ms = (bbf_now() - t0) * 1000.0;
    }
    bbf_thread_join(tt);
    bbf_thread_join(th);
    ok = ms >= HOLD_MS - SLACK_MS && h.held == 2;
    if (with_waiter) {
        bbf_thread_join(tw);
        ok = ok && w.done == 1 && (w.ok == 1 || w.code == BBF_E_ARG);
        printf("   waiter: done=%d ok=%d code=%d\n", w.done, w.ok, w.code);
    }
    verdict(name, ms, ok);
}

int main(void) {
    bbf_error e;
    char base[700], root[800];
    bbf_platform_init(&e);
    fx_root(base, sizeof base, "qa-close-wait");
    snprintf(root, sizeof root, "%s/cw1", base); one("CW-1", root, 0, 0);
    snprintf(root, sizeof root, "%s/cw2", base); one("CW-2", root, 1, 0);
    snprintf(root, sizeof root, "%s/cw3", base); one("CW-3", root, 0, 1);
    printf("QA-SUMMARY suite=close_wait fail=%d verdict=%s\n", fails, fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
