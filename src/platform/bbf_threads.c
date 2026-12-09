/* Threads, mutexes, condition variables, sleep. Owner: A-CORE.
 * Provenance: PR #9 spikes/unified_foundation/src/core/bbf_platform.c @ e078bf7 (thread/mutex wrappers:
 * _beginthreadex / CRITICAL_SECTION, pthreads). Phase 02 additions: condition variables (Win32 CONDITION_VARIABLE /
 * pthread_cond with CLOCK_MONOTONIC) for TB-004 no-idle-spin waits; join returns a status. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_platform.h"
#include <stdlib.h>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <process.h>
#else
#include <errno.h>
#include <pthread.h>
#include <time.h>
#endif

struct bbf_thread {
#if defined(_WIN32)
    HANDLE h;
#else
    pthread_t t;
#endif
    void (*fn)(void *);
    void *arg;
};

#if defined(_WIN32)
static unsigned __stdcall thr_main(void *p) { bbf_thread *t = (bbf_thread *)p; t->fn(t->arg); return 0; }
#else
static void *thr_main(void *p) { bbf_thread *t = (bbf_thread *)p; t->fn(t->arg); return NULL; }
#endif

bbf_thread *bbf_thread_start(void (*fn)(void *), void *arg) {
    bbf_thread *t;
    if (!fn) return NULL;
    t = (bbf_thread *)calloc(1, sizeof *t);
    if (!t) return NULL;
    t->fn = fn;
    t->arg = arg;
#if defined(_WIN32)
    t->h = (HANDLE)_beginthreadex(NULL, 0, thr_main, t, 0, NULL);
    if (!t->h) { free(t); return NULL; }
#else
    if (pthread_create(&t->t, NULL, thr_main, t) != 0) { free(t); return NULL; }
#endif
    return t;
}

int bbf_thread_join(bbf_thread *t) {
    if (!t) return BBF_E_ARG;
#if defined(_WIN32)
    WaitForSingleObject(t->h, INFINITE);
    CloseHandle(t->h);
#else
    pthread_join(t->t, NULL);
#endif
    free(t);
    return BBF_OK;
}

struct bbf_mutex {
#if defined(_WIN32)
    SRWLOCK l;
#else
    pthread_mutex_t m;
#endif
};

bbf_mutex *bbf_mutex_new(void) {
    bbf_mutex *m = (bbf_mutex *)calloc(1, sizeof *m);
    if (!m) return NULL;
#if defined(_WIN32)
    InitializeSRWLock(&m->l);
#else
    if (pthread_mutex_init(&m->m, NULL) != 0) { free(m); return NULL; }
#endif
    return m;
}
void bbf_mutex_lock(bbf_mutex *m) {
    if (!m) return;
#if defined(_WIN32)
    AcquireSRWLockExclusive(&m->l);
#else
    pthread_mutex_lock(&m->m);
#endif
}
void bbf_mutex_unlock(bbf_mutex *m) {
    if (!m) return;
#if defined(_WIN32)
    ReleaseSRWLockExclusive(&m->l);
#else
    pthread_mutex_unlock(&m->m);
#endif
}
void bbf_mutex_free(bbf_mutex *m) {
    if (!m) return;
#if !defined(_WIN32)
    pthread_mutex_destroy(&m->m);
#endif
    free(m);
}

struct bbf_cond {
#if defined(_WIN32)
    CONDITION_VARIABLE cv;
#else
    pthread_cond_t c;
#endif
};

bbf_cond *bbf_cond_new(void) {
    bbf_cond *c = (bbf_cond *)calloc(1, sizeof *c);
    if (!c) return NULL;
#if defined(_WIN32)
    InitializeConditionVariable(&c->cv);
#else
    {
        pthread_condattr_t a;
        pthread_condattr_init(&a);
        pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
        if (pthread_cond_init(&c->c, &a) != 0) { pthread_condattr_destroy(&a); free(c); return NULL; }
        pthread_condattr_destroy(&a);
    }
#endif
    return c;
}

int bbf_cond_wait(bbf_cond *c, bbf_mutex *m, int timeout_ms) {
    if (!c || !m) return BBF_E_ARG;
#if defined(_WIN32)
    if (!SleepConditionVariableSRW(&c->cv, &m->l, timeout_ms < 0 ? INFINITE : (DWORD)timeout_ms, 0))
        return GetLastError() == ERROR_TIMEOUT ? BBF_E_TIMEOUT : BBF_E_INTERNAL;
    return BBF_OK;
#else
    if (timeout_ms < 0) return pthread_cond_wait(&c->c, &m->m) == 0 ? BBF_OK : BBF_E_INTERNAL;
    {
        struct timespec ts;
        int r;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        ts.tv_sec += timeout_ms / 1000;
        ts.tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
        if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
        r = pthread_cond_timedwait(&c->c, &m->m, &ts);
        return r == 0 ? BBF_OK : (r == ETIMEDOUT ? BBF_E_TIMEOUT : BBF_E_INTERNAL);
    }
#endif
}

void bbf_cond_signal(bbf_cond *c) {
    if (!c) return;
#if defined(_WIN32)
    WakeConditionVariable(&c->cv);
#else
    pthread_cond_signal(&c->c);
#endif
}
void bbf_cond_broadcast(bbf_cond *c) {
    if (!c) return;
#if defined(_WIN32)
    WakeAllConditionVariable(&c->cv);
#else
    pthread_cond_broadcast(&c->c);
#endif
}
void bbf_cond_free(bbf_cond *c) {
    if (!c) return;
#if !defined(_WIN32)
    pthread_cond_destroy(&c->c);
#endif
    free(c);
}
