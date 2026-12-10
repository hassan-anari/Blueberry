/* PH06-J-MODEL01 TEST-ONLY engine module (never staged, never shipped; signed only with test-trust fixture keys).
 * Hosts the PRIVATE semantic component (engines/semantic, static) inside a native module exactly as Subtitle will
 * (OD-6: no public semantic@1), and drives its Foundation 1.5.0 services route from inside the module:
 *   "services"                                   -> "size=<n>" | "none"
 *   "load <pkg> <ver> <msha|-> <rt> <plugin> <runtime_lib> <threads>"
 *                                                -> "<BBSEM_STATUS> <message>"   (bbsem_ctx_load_model_services)
 *   "analyze <w1,w2,...>"                        -> "<BBSEM_STATUS> <provider> <score_source0> <importance0..>"
 *   "prov"                                       -> runtime_id | handoff | trust | model_variant | onnx sha
 *   "unload"                                     -> "<BBSEM_STATUS>"  (bbsem_ctx_unload_if_idle; releases the runtime lease)
 * PH06-J-MODEL03 (J-MODEL03_CRITERIA.md): "load ... <threads> [<min_available_mib> [<min_total_mib>]]" (admission check),
 *   "loadc ..." (same, pre-cancelled token), "mem", "state", "run <rules|model|auto> <n> [<cancel_after_ms>]",
 *   "par2 <n>" (two concurrent model analyses), "cancelunload <n> <delay_ms> <timeout_ms>", "scores" (fa001, 9 decimals).
 * Variants (compile definitions): BB_SEMHOST_ID (module id). The component library linked decides the build kind:
 * engineering (BBSEM_ENGINEERING_RUNTIME) or product (refuses the model route; Rules only). */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_interop.h"
#include "bbsem.h"
#include "bbsem_plat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef BB_SEMHOST_ID
#define BB_SEMHOST_ID "bb.test.semhost"
#endif
#ifndef BB_SEMHOST_CAP
#define BB_SEMHOST_CAP "bb.test.semhost@1"
#endif
BBF_MODULE_EXPORT const bbf_module_desc *bbf_module_entry(uint32_t host_abi);

typedef struct bb_semhost_ctl_v1 {
    uint32_t abi, size;
    int (*ctl)(bbf_module_inst *m, const char *cmd, char *out, size_t cap);
} bb_semhost_ctl_v1;

struct bbf_module_inst {
    const bbf_host_api *host;
    const bbf_host_services_v1 *svc;
    void *ctx;
    bbsem_ctx *sem;
};

/* PH06-J-MODEL03: one analysis job of n deterministic Persian words (the fa001 sentence repeated) with an explicit
 * provider; the result never substitutes providers (F1): an explicit model request either returns model output or an
 * error with no result. */
typedef struct { bbf_module_inst *m; int n; bbsem_provider_kind prov; bbsem_cancel *cancel; int rc; double t_end, t_cancel; char out[700]; } run_job;
static void job_body(void *arg) {
    static const char *const W[12] = { "این", "کرم", "ضدآفتاب", "جدید", "تا", "دوازده", "ساعت", "از", "پوست", "شما", "محافظت", "می‌کند." };
    run_job *j = (run_job *)arg; bbsem_word *ws; char (*ids)[16]; bbsem_input *in; bbsem_options op; bbsem_result *r = NULL; bbsem_err e;
    int i, sc = 0; double t0; char dg[65];
    memset(&e, 0, sizeof e);
    ws = (bbsem_word *)calloc((size_t)j->n, sizeof *ws); ids = (char (*)[16])calloc((size_t)j->n, 16);
    if (!ws || !ids) { free(ws); free(ids); j->rc = BBSEM_E_NOMEM; snprintf(j->out, sizeof j->out, "E_NOMEM"); j->t_end = bbsem_now(); return; }
    for (i = 0; i < j->n; i++) { snprintf(ids[i], 16, "w%06d", i + 1); ws[i].id = ids[i]; ws[i].text = W[i % 12]; ws[i].segment_id = "s000001"; ws[i].start_us = (int64_t)i * 300000; ws[i].end_us = ws[i].start_us + 250000; }
    in = bbsem_input_from_words("00000000-0000-4000-8000-000000000003", "fa", "rtl", ws, j->n, NULL, NULL, &e);
    if (!in) { j->rc = e.code; snprintf(j->out, sizeof j->out, "%s %s", bbsem_status_name(e.code), e.msg); free(ws); free(ids); j->t_end = bbsem_now(); return; }
    bbsem_options_default(&op); op.provider = j->prov;
    t0 = bbsem_now();
    j->rc = bbsem_analyze(j->m->sem, in, &op, NULL, 0, 1, j->cancel, &r, &e);
    j->t_end = bbsem_now();
    if (j->rc) snprintf(j->out, sizeof j->out, "%s result=%s ms=%.1f %s", bbsem_status_name(j->rc), r ? "PRESENT" : "none", (j->t_end - t0) * 1000, e.msg);
    else {
        const bbsem_provenance *p = bbsem_result_provenance(r);
        for (i = 0; i < bbsem_result_count(r); i++) if (bbsem_result_rec(r, i)->score_source == BBSEM_SRC_MODEL) sc++;
        bbsem_result_digest(r, 4, dg);
        snprintf(j->out, sizeof j->out, "OK provider=%s variant=%s fallback=%s ms=%.1f words=%d model_scored=%d digest=%.16s",
                 p->provider_id, p->model_variant && p->model_variant[0] ? p->model_variant : "-",
                 p->fallback_reason && p->fallback_reason[0] ? p->fallback_reason : "-", (j->t_end - t0) * 1000, j->n, sc, dg);
    }
    if (r) bbsem_result_release(r);
    bbsem_input_release(in); free(ws); free(ids);
}

static int ctl(bbf_module_inst *m, const char *cmd, char *out, size_t cap) {
    bbsem_err e; memset(&e, 0, sizeof e);
    if (!strcmp(cmd, "services")) {
        if (m->svc) snprintf(out, cap, "size=%u", (unsigned)m->svc->size); else snprintf(out, cap, "none");
        return BBF_OK;
    }
    if (!strncmp(cmd, "load ", 5) || !strncmp(cmd, "loadc ", 6)) {
        char pkg[160], ver[64], msha[80], rt[160], plug[160], rlib[160]; int th = 1, rc, mina = 0, mint = 0, pre = cmd[4] == 'c';
        bbsem_model_services_spec sp; bbsem_cancel *cn = NULL; double t0;
        if (sscanf(cmd + (pre ? 6 : 5), "%159s %63s %79s %159s %159s %159s %d %d %d", pkg, ver, msha, rt, plug, rlib, &th, &mina, &mint) < 6) { snprintf(out, cap, "ARG"); return BBF_E_ARG; }
        memset(&sp, 0, sizeof sp);
        sp.struct_size = (int)sizeof sp; sp.services = m->svc; sp.module_ctx = m->ctx;
        sp.model_package_id = pkg; sp.model_package_version = ver; sp.model_manifest_sha256 = strcmp(msha, "-") ? msha : NULL;
        sp.runtime_id = rt; sp.plugin_library = plug; sp.runtime_library = rlib; sp.threads = th;
        sp.min_available_mib = mina; sp.min_total_mib = mint;
        if (pre) { cn = bbsem_cancel_new(); bbsem_cancel_request(cn); }
        t0 = bbsem_now();
        rc = bbsem_ctx_load_model_services(m->sem, &sp, cn, &e);
        if (rc) snprintf(out, cap, "%s %s", bbsem_status_name(rc), e.msg);
        else snprintf(out, cap, "OK loaded load_ms=%.1f wall_ms=%.1f", bbsem_ctx_model_load_ms(m->sem), (bbsem_now() - t0) * 1000);
        if (cn) bbsem_cancel_free(cn);
        return BBF_OK;
    }
    if (!strcmp(cmd, "mem")) {
        int64_t t = -1, a = -1; int r = bbsem_system_memory_mib(&t, &a);
        snprintf(out, cap, "%s total_mib=%lld available_mib=%lld", r ? "E_IO" : "OK", (long long)t, (long long)a);
        return BBF_OK;
    }
    if (!strcmp(cmd, "state")) {
        snprintf(out, cap, "OK loaded=%d active=%d leases=%d", bbsem_ctx_model_loaded(m->sem), bbsem_ctx_active(m->sem), bbsem_ctx_model_leases(m->sem));
        return BBF_OK;
    }
    if (!strncmp(cmd, "run ", 4)) {
        char pv[16]; int n = 8, cms = -1; run_job j;
        if (sscanf(cmd + 4, "%15s %d %d", pv, &n, &cms) < 2 || n < 1 || n > 4096) { snprintf(out, cap, "ARG"); return BBF_E_ARG; }
        memset(&j, 0, sizeof j); j.m = m; j.n = n;
        j.prov = !strcmp(pv, "model") ? BBSEM_PROVIDER_MODEL : !strcmp(pv, "auto") ? BBSEM_PROVIDER_AUTO : BBSEM_PROVIDER_RULES;
        if (cms >= 0) {
            bbsem_thread *th; j.cancel = bbsem_cancel_new(); th = bbsem_thread_start(job_body, &j);
            bbsem_sleep_ms(cms); j.t_cancel = bbsem_now(); bbsem_cancel_request(j.cancel);
            bbsem_thread_join(th); bbsem_cancel_free(j.cancel);
        } else job_body(&j);
        snprintf(out, cap, "%s cancel_latency_ms=%.1f", j.out, cms >= 0 ? (j.t_end - j.t_cancel) * 1000 : -1.0);
        return BBF_OK;
    }
    if (!strncmp(cmd, "par2 ", 5)) {
        run_job a, b; bbsem_thread *ta, *tb; double t0; int n = atoi(cmd + 5);
        if (n < 1 || n > 4096) { snprintf(out, cap, "ARG"); return BBF_E_ARG; }
        memset(&a, 0, sizeof a); a.m = m; a.n = n; a.prov = BBSEM_PROVIDER_MODEL; b = a;
        t0 = bbsem_now(); ta = bbsem_thread_start(job_body, &a); tb = bbsem_thread_start(job_body, &b);
        bbsem_thread_join(ta); bbsem_thread_join(tb);
        snprintf(out, cap, "%s %s | B: %s | wall_ms=%.1f", a.rc == BBSEM_OK && b.rc == BBSEM_OK ? "OK" : "FAIL", a.out, b.out, (bbsem_now() - t0) * 1000);
        return BBF_OK;
    }
    if (!strncmp(cmd, "cancelunload ", 13)) {
        run_job j; bbsem_thread *th; int n = 0, d = 0, to = 0, r; double t0;
        if (sscanf(cmd + 13, "%d %d %d", &n, &d, &to) < 3 || n < 1 || n > 4096) { snprintf(out, cap, "ARG"); return BBF_E_ARG; }
        memset(&j, 0, sizeof j); j.m = m; j.n = n; j.prov = BBSEM_PROVIDER_MODEL;
        th = bbsem_thread_start(job_body, &j); bbsem_sleep_ms(d);
        t0 = bbsem_now(); r = bbsem_ctx_cancel_and_unload(m->sem, to);
        bbsem_thread_join(th);
        snprintf(out, cap, "%s unload_ms=%.1f analysis=[%s] loaded=%d", bbsem_status_name(r), (bbsem_now() - t0) * 1000, j.out, bbsem_ctx_model_loaded(m->sem));
        return BBF_OK;
    }
    if (!strcmp(cmd, "scores")) {
        static const char *const FA001[12] = { "این", "کرم", "ضدآفتاب", "جدید", "تا", "دوازده", "ساعت", "از", "پوست", "شما", "محافظت", "می‌کند." };
        bbsem_word ws[12]; char ids[12][16]; int i, rc; size_t o; bbsem_input *in; bbsem_options op; bbsem_result *r = NULL;
        memset(ws, 0, sizeof ws);
        for (i = 0; i < 12; i++) { snprintf(ids[i], 16, "w%06d", i + 1); ws[i].id = ids[i]; ws[i].text = FA001[i]; ws[i].segment_id = "s000001"; ws[i].start_us = (int64_t)i * 300000; ws[i].end_us = ws[i].start_us + 250000; }
        if (!(in = bbsem_input_from_words("00000000-0000-4000-8000-000000000001", "fa", "rtl", ws, 12, NULL, NULL, &e))) { snprintf(out, cap, "%s %s", bbsem_status_name(e.code), e.msg); return BBF_OK; }
        bbsem_options_default(&op); op.provider = BBSEM_PROVIDER_MODEL;
        rc = bbsem_analyze(m->sem, in, &op, NULL, 0, 1, NULL, &r, &e);
        if (rc) { snprintf(out, cap, "%s %s", bbsem_status_name(rc), e.msg); bbsem_input_release(in); return BBF_OK; }
        o = (size_t)snprintf(out, cap, "OK %s", bbsem_result_provenance(r)->model_variant);
        for (i = 0; i < 12 && o < cap; i++) o += (size_t)snprintf(out + o, cap - o, " %.9f", bbsem_result_rec(r, i)->importance);
        bbsem_result_release(r); bbsem_input_release(in);
        return BBF_OK;
    }
    if (!strncmp(cmd, "analyze ", 8)) {
        const char *w[64]; char buf[1024], *p, *s; int n = 0, i, rc; bbsem_word ws[64]; char ids[64][16];
        bbsem_input *in; bbsem_options op; bbsem_result *r = NULL; size_t o;
        snprintf(buf, sizeof buf, "%s", cmd + 8);
        for (p = buf; n < 64 && (s = strtok(n ? NULL : p, ",")); ) w[n++] = s;
        memset(ws, 0, sizeof ws);
        for (i = 0; i < n; i++) { snprintf(ids[i], 16, "w%06d", i + 1); ws[i].id = ids[i]; ws[i].text = w[i]; ws[i].segment_id = "s000001"; ws[i].start_us = (int64_t)i * 300000; ws[i].end_us = ws[i].start_us + 250000; }
        if (!(in = bbsem_input_from_words("00000000-0000-4000-8000-000000000001", "fa", "rtl", ws, n, NULL, NULL, &e))) { snprintf(out, cap, "%s %s", bbsem_status_name(e.code), e.msg); return BBF_OK; }
        bbsem_options_default(&op); op.provider = BBSEM_PROVIDER_AUTO;
        rc = bbsem_analyze(m->sem, in, &op, NULL, 0, 1, NULL, &r, &e);
        if (rc) { snprintf(out, cap, "%s %s", bbsem_status_name(rc), e.msg); bbsem_input_release(in); return BBF_OK; }
        o = (size_t)snprintf(out, cap, "OK %s", bbsem_result_provenance(r)->provider_id);
        for (i = 0; i < n && o < cap; i++) { const bbsem_rec *x = bbsem_result_rec(r, i); o += (size_t)snprintf(out + o, cap - o, " %s:%.5f", bbsem_source_name(x->score_source), x->importance); }
        bbsem_result_release(r); bbsem_input_release(in);
        return BBF_OK;
    }
    if (!strcmp(cmd, "prov")) {
        snprintf(out, cap, "%s", bbsem_ctx_model_loaded(m->sem) ? "loaded" : "not-loaded");
        return BBF_OK;
    }
    if (!strcmp(cmd, "unload")) { snprintf(out, cap, "%s", bbsem_status_name(bbsem_ctx_unload_if_idle(m->sem))); return BBF_OK; }
    snprintf(out, cap, "ARG unknown command");
    return BBF_E_ARG;
}
static const bb_semhost_ctl_v1 g_ctl = { 1, (uint32_t)sizeof(bb_semhost_ctl_v1), ctl };

static int create(const bbf_host_api *host, const char *package_dir, bbf_module_inst **out, char *err, size_t errcap) {
    bbsem_ctx_config cc; bbf_module_inst *m = (bbf_module_inst *)calloc(1, sizeof *m);
    (void)package_dir; (void)err; (void)errcap;
    if (!m) return BBF_E_INTERNAL;
    m->host = host;
    if (BBF_TABLE_HAS(host, bbf_host_api, services) && host->services && host->services->size >= (uint32_t)BBF_HOST_SERVICES_V1_SIZE) {
        m->svc = host->services; m->ctx = host->module_ctx;
    }
    memset(&cc, 0, sizeof cc); cc.max_concurrent = 2;
    if (!(m->sem = bbsem_ctx_create(&cc))) { free(m); return BBF_E_INTERNAL; }
    *out = m;
    return BBF_OK;
}
static void destroy(bbf_module_inst *m) {
    if (!m) return;
    bbsem_ctx_unload_if_idle(m->sem);   /* closes the session, then releases the runtime lease (instance-owned) */
    bbsem_ctx_destroy(m->sem);
    free(m);
}
static const void *query(bbf_module_inst *m, const char *cap) { (void)m; return !strcmp(cap, BB_SEMHOST_CAP) ? &g_ctl : NULL; }
static int active_work(bbf_module_inst *m) { return m ? bbsem_ctx_active(m->sem) : 0; }
static void cancel_all(bbf_module_inst *m) { (void)m; }
static void resources(bbf_module_inst *m, bbf_mod_resources *r) { (void)m; (void)r; }
static const bbf_module_desc g_desc = {
    BBF_MODULE_ABI, (uint32_t)sizeof(bbf_module_desc), BB_SEMHOST_ID, "1.0.0", 1, 1, BB_SEMHOST_CAP, "", create, destroy, query,
    active_work, cancel_all, resources
};
const bbf_module_desc *bbf_module_entry(uint32_t host_abi) { return host_abi == BBF_MODULE_ABI ? &g_desc : NULL; }
