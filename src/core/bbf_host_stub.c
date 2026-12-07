/* G0 stub for bbf_host.h and the bbf_caps.h queries. Owner: A-CORE. Replaced in A1 by the PR #9
 * src/core/bbf_registry.c port (lazy load, trust gate, A/B/C/D unload contract). No host can be created in G0. */
#include "bbf/bbf_host.h"

#define NI "module host is not implemented in G0 (A1)"
#define NULL_OR_NI(h) ((h) ? BBF_E_NOT_IMPLEMENTED : BBF_E_ARG)

bbf_host *bbf_host_new(const bbf_host_config *cfg, bbf_error *err) {
    (void)cfg;
    bbf_err(err, BBF_E_NOT_IMPLEMENTED, "host", NI);
    return NULL;
}
void bbf_host_free(bbf_host *h) { (void)h; }
int bbf_host_declare(bbf_host *h, const char *module_id, const char *package_id, const bbf_module_desc *builtin) {
    (void)module_id; (void)package_id; (void)builtin;
    return NULL_OR_NI(h);
}
int bbf_host_count(bbf_host *h) { return NULL_OR_NI(h); }
int bbf_host_info(bbf_host *h, int index, bbf_mod_info *out) { (void)index; (void)out; return NULL_OR_NI(h); }
int bbf_host_info_by_id(bbf_host *h, const char *id, bbf_mod_info *out) { (void)id; (void)out; return NULL_OR_NI(h); }
void bbf_host_refresh(bbf_host *h) { (void)h; }
int bbf_host_load(bbf_host *h, const char *id, bbf_error *err) {
    (void)id;
    return bbf_err(err, NULL_OR_NI(h), "host", h ? NI : "NULL host");
}
const void *bbf_host_require(bbf_host *h, const char *cap_id, bbf_module_inst **inst, bbf_error *err) {
    (void)cap_id;
    if (inst) *inst = NULL;
    bbf_err(err, NULL_OR_NI(h), "host", h ? NI : "NULL host");
    return NULL;
}
int bbf_host_unload(bbf_host *h, const char *id, int timeout_ms, bbf_error *err) {
    (void)id; (void)timeout_ms;
    return bbf_err(err, NULL_OR_NI(h), "host", h ? NI : "NULL host");
}
int bbf_host_unload_check(bbf_host *h, const char *id, int *jobs_active, int *module_work, int *dependents) {
    (void)id;
    if (jobs_active) *jobs_active = 0;
    if (module_work) *module_work = 0;
    if (dependents) *dependents = 0;
    return NULL_OR_NI(h);
}
int bbf_host_unload_if_idle(bbf_host *h, const char *id, bbf_error *err) {
    (void)id;
    return bbf_err(err, NULL_OR_NI(h), "host", h ? NI : "NULL host");
}
bbf_job *bbf_host_submit(bbf_host *h, const char *module_id, const char *title, bbf_job_fn fn, void *arg, bbf_error *err) {
    (void)module_id; (void)title; (void)fn; (void)arg;
    bbf_err(err, NULL_OR_NI(h), "host", h ? NI : "NULL host");
    return NULL;
}
int bbf_host_is_loaded(bbf_host *h, const char *module_id) { (void)h; (void)module_id; return 0; }
char *bbf_host_diag_json(bbf_host *h) { (void)h; return NULL; }

int bbf_caps_count(bbf_host *h) { return NULL_OR_NI(h); }
int bbf_caps_get(bbf_host *h, int index, bbf_cap_info *out) { (void)index; (void)out; return NULL_OR_NI(h); }
int bbf_caps_find(bbf_host *h, const char *cap_id, bbf_cap_info *out) { (void)cap_id; (void)out; return NULL_OR_NI(h); }
int bbf_caps_subscribe(bbf_host *h, void (*fn)(void *user, const char *cap_id, int state), void *user) {
    (void)fn; (void)user;
    return NULL_OR_NI(h);
}
