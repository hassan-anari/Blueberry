/* PH06-J-MODEL01 TEST-ONLY engine module (never staged, never shipped; signed only with test-trust fixture keys).
 * Hosts the PRIVATE semantic component (engines/semantic, static) inside a native module exactly as Subtitle will
 * (OD-6: no public semantic@1), and drives its Foundation 1.5.0 services route from inside the module:
 *   "services"                                   -> "size=<n>" | "none"
 *   "load <pkg> <ver> <msha|-> <rt> <plugin> <runtime_lib> <threads>"
 *                                                -> "<BBSEM_STATUS> <message>"   (bbsem_ctx_load_model_services)
 *   "analyze <w1,w2,...>"                        -> "<BBSEM_STATUS> <provider> <score_source0> <importance0..>"
 *   "prov"                                       -> runtime_id | handoff | trust | model_variant | onnx sha
 *   "unload"                                     -> "<BBSEM_STATUS>"  (bbsem_ctx_unload_if_idle; releases the runtime lease)
 * Variants (compile definitions): BB_SEMHOST_ID (module id). The component library linked decides the build kind:
 * engineering (BBSEM_ENGINEERING_RUNTIME) or product (refuses the model route; Rules only). */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_interop.h"
#include "bbsem.h"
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

static int ctl(bbf_module_inst *m, const char *cmd, char *out, size_t cap) {
    bbsem_err e; memset(&e, 0, sizeof e);
    if (!strcmp(cmd, "services")) {
        if (m->svc) snprintf(out, cap, "size=%u", (unsigned)m->svc->size); else snprintf(out, cap, "none");
        return BBF_OK;
    }
    if (!strncmp(cmd, "load ", 5)) {
        char pkg[160], ver[64], msha[80], rt[160], plug[160], rlib[160]; int th = 1, rc; bbsem_model_services_spec sp;
        if (sscanf(cmd + 5, "%159s %63s %79s %159s %159s %159s %d", pkg, ver, msha, rt, plug, rlib, &th) < 6) { snprintf(out, cap, "ARG"); return BBF_E_ARG; }
        memset(&sp, 0, sizeof sp);
        sp.struct_size = (int)sizeof sp; sp.services = m->svc; sp.module_ctx = m->ctx;
        sp.model_package_id = pkg; sp.model_package_version = ver; sp.model_manifest_sha256 = strcmp(msha, "-") ? msha : NULL;
        sp.runtime_id = rt; sp.plugin_library = plug; sp.runtime_library = rlib; sp.threads = th;
        rc = bbsem_ctx_load_model_services(m->sem, &sp, NULL, &e);
        snprintf(out, cap, "%s %s", bbsem_status_name(rc), rc ? e.msg : "loaded");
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
