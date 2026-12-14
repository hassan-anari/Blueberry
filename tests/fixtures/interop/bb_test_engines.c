/* CR-002 I01 (final) TEST-ONLY asr@1 + subtitle@1 engine (A-CORE). Never staged, never shipped; signed only with
 * test-trust fixture keys. No recognition, no layout: every call returns the canned result the suite set (the contract
 * fixtures' result documents), so the HOST's dispatch is what is tested:
 *   VAL-06  the engine records every request it receives ("last", "calls"), so the suite proves that a feature-gated
 *           member never reaches an engine whose signed manifest lacks the feature (engine call counter unchanged)
 *   CAN-06  call-scoped authority: during asr@1 transcribe the engine pulls PCM on the call thread ("pulls <n>"), from
 *           another thread ("thread_pcm"), and keeps the call's PCM source and progress record ("stash") to use them
 *           after the call returned ("stale_pcm", "stale_report") - the host must refuse the last two kinds.
 * Control table bb.test.interop@1 (TEST-ONLY capability): ctl(cmd) with
 *   "result <json>" | "pulls <n>" | "thread_pcm" | "stash" | "stale_pcm" | "stale_report" | "last" | "calls" | "rc"
 * Build variants: bb_test_eng_all (features pinned_model, semantic_rules, semantic_model, preview_warnings),
 * bb_test_eng_none (no features), bb_test_eng_rules (semantic_rules + preview_warnings only); the manifests are written
 * by the suite, the binaries differ only by module id. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_interop.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <pthread.h>
#endif
#ifndef BB_ENG_ID
#define BB_ENG_ID "bb.test.eng.all"
#endif

BBF_MODULE_EXPORT const bbf_module_desc *bbf_module_entry(uint32_t host_abi);

typedef struct bb_interop_ctl_v1 { uint32_t abi, size; int (*ctl)(bbf_module_inst *m, const char *cmd, char *out, size_t cap); } bb_interop_ctl_v1;

struct bbf_module_inst {
    char *result, *last;
    int calls, pulls, thread_pcm, stash;
    int active;   /* atomic */
    int pcm_rc, thread_rc, pulled;
    const bbf_pcm_source_v1 *st_pcm;   /* kept from a finished call (contract violation fixture) */
    const bbf_progress *st_pg;
};

static char *dup(const char *s) { size_t n = strlen(s); char *o = (char *)malloc(n + 1); if (o) memcpy(o, s, n + 1); return o; }

typedef struct pcm_job { const bbf_pcm_source_v1 *pcm; int rc; } pcm_job;
static void pcm_once(pcm_job *j) { float b[160]; uint32_t got = 0; j->rc = j->pcm->read(j->pcm->ctx, b, 160, &got); }
#if defined(_WIN32)
static DWORD WINAPI pcm_thr(LPVOID p) { pcm_once((pcm_job *)p); return 0; }
static void run_thread(pcm_job *j) { HANDLE t = CreateThread(NULL, 0, pcm_thr, j, 0, NULL); if (t) { WaitForSingleObject(t, INFINITE); CloseHandle(t); } }
#else
static void *pcm_thr(void *p) { pcm_once((pcm_job *)p); return NULL; }
static void run_thread(pcm_job *j) { pthread_t t; if (!pthread_create(&t, NULL, pcm_thr, j)) pthread_join(t, NULL); }
#endif

static int finish(bbf_module_inst *m, const char *req, char **out) {
    free(m->last);
    m->last = dup(req);
    m->calls++;
    *out = m->result ? dup(m->result) : NULL;
    return m->result ? BBF_OK : BBF_E_INTERNAL;
}
static int e_describe(bbf_module_inst *m, char **out) { (void)m; *out = dup("{}"); return BBF_OK; }
static int e_run(bbf_module_inst *m, const char *req, const char *const *lp, int32_t n, const bbf_progress *pg, char **out, char *err, size_t errcap) {
    int r;
    (void)lp; (void)n; (void)err; (void)errcap;
    __atomic_add_fetch(&m->active, 1, __ATOMIC_SEQ_CST);
    if (pg && pg->report) pg->report(pg->user, 0.5, "test");
    if (m->stash) { m->st_pg = pg; m->st_pcm = NULL; }
    r = finish(m, req, out);
    __atomic_add_fetch(&m->active, -1, __ATOMIC_SEQ_CST);
    return r;
}
static int a_transcribe(bbf_module_inst *m, const char *req, const bbf_pcm_source_v1 *pcm, const bbf_progress *pg, char **out, char *err, size_t errcap) {
    int i, r;
    (void)err; (void)errcap;
    __atomic_add_fetch(&m->active, 1, __ATOMIC_SEQ_CST);
    m->pcm_rc = BBF_OK;
    m->pulled = 0;
    for (i = 0; i < m->pulls && pcm; i++) {   /* on the call thread: legitimate */
        float b[1600];
        uint32_t got = 0;
        if ((m->pcm_rc = pcm->read(pcm->ctx, b, 1600, &got)) != BBF_OK) break;
        m->pulled += (int)got;
        if (pg && pg->report) pg->report(pg->user, (double)i / m->pulls, "pcm");
    }
    if (m->thread_pcm && pcm) { pcm_job j; j.pcm = pcm; j.rc = -999; run_thread(&j); m->thread_rc = j.rc; }
    if (m->stash) { m->st_pcm = pcm; m->st_pg = pg; }
    r = finish(m, req, out);
    __atomic_add_fetch(&m->active, -1, __ATOMIC_SEQ_CST);
    return r;
}
static void e_free(void *p) { free(p); }
static const bbf_asr_v1 g_asr = { BBF_INTEROP_ABI, (uint32_t)sizeof(bbf_asr_v1), e_describe, e_run, e_free, a_transcribe };
static const bbf_engine_v1 g_sub = { BBF_INTEROP_ABI, (uint32_t)sizeof(bbf_engine_v1), e_describe, e_run, e_free };

static int ctl(bbf_module_inst *m, const char *cmd, char *out, size_t cap) {
    out[0] = 0;
    if (!strncmp(cmd, "result ", 7)) { free(m->result); m->result = dup(cmd + 7); snprintf(out, cap, "OK"); return BBF_OK; }
    if (!strncmp(cmd, "pulls ", 6)) { m->pulls = atoi(cmd + 6); snprintf(out, cap, "OK"); return BBF_OK; }
    if (!strcmp(cmd, "thread_pcm")) { m->thread_pcm = 1; snprintf(out, cap, "OK"); return BBF_OK; }
    if (!strcmp(cmd, "stash")) { m->stash = 1; snprintf(out, cap, "OK"); return BBF_OK; }
    if (!strcmp(cmd, "plain")) { m->stash = m->thread_pcm = 0; m->pulls = 0; snprintf(out, cap, "OK"); return BBF_OK; }
    if (!strcmp(cmd, "stale_pcm")) {
        float b[16];
        uint32_t got = 77;
        int r;
        if (!m->st_pcm) { snprintf(out, cap, "none"); return BBF_E_STATE; }
        r = m->st_pcm->read(m->st_pcm->ctx, b, 16, &got);
        snprintf(out, cap, "rc=%d got=%u", r, (unsigned)got);
        return r;
    }
    if (!strcmp(cmd, "stale_report")) { if (!m->st_pg || !m->st_pg->report) { snprintf(out, cap, "none"); return BBF_E_STATE; } m->st_pg->report(m->st_pg->user, 1.0, "late"); snprintf(out, cap, "OK"); return BBF_OK; }
    if (!strcmp(cmd, "last")) { snprintf(out, cap, "%s", m->last ? m->last : ""); return BBF_OK; }
    if (!strcmp(cmd, "calls")) { snprintf(out, cap, "%d", m->calls); return BBF_OK; }
    if (!strcmp(cmd, "rc")) { snprintf(out, cap, "pcm=%d thread=%d pulled=%d", m->pcm_rc, m->thread_rc, m->pulled); return BBF_OK; }
    snprintf(out, cap, "ARG");
    return BBF_E_ARG;
}
static const bb_interop_ctl_v1 g_ctl = { 1, (uint32_t)sizeof(bb_interop_ctl_v1), ctl };

static int create(const bbf_host_api *host, const char *dir, bbf_module_inst **out, char *err, size_t errcap) {
    (void)host; (void)dir; (void)err; (void)errcap;
    *out = (bbf_module_inst *)calloc(1, sizeof **out);
    return *out ? BBF_OK : BBF_E_INTERNAL;
}
static void destroy(bbf_module_inst *m) { if (m) { free(m->result); free(m->last); free(m); } }
static const void *query(bbf_module_inst *m, const char *cap) {
    (void)m;
    if (!strcmp(cap, BBF_CAP_ASR_V1)) return &g_asr;
    if (!strcmp(cap, BBF_CAP_SUBTITLE_V1)) return &g_sub;
    if (!strcmp(cap, "bb.test.interop@1")) return &g_ctl;
    return NULL;
}
static int active_work(bbf_module_inst *m) { return m ? __atomic_load_n(&m->active, __ATOMIC_SEQ_CST) : 0; }
static void cancel_all(bbf_module_inst *m) { (void)m; }
static void resources(bbf_module_inst *m, bbf_mod_resources *r) { (void)m; (void)r; }
static const bbf_module_desc g_desc = {
    BBF_MODULE_ABI, (uint32_t)sizeof(bbf_module_desc), BB_ENG_ID, "1.0.0", 1, 1, "asr@1,subtitle@1,bb.test.interop@1", "",
    create, destroy, query, active_work, cancel_all, resources
};
const bbf_module_desc *bbf_module_entry(uint32_t host_abi) { return host_abi == BBF_MODULE_ABI ? &g_desc : NULL; }
