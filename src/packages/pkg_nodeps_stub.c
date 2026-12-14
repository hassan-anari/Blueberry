/* Built only when BB_FETCH_DEPS=OFF (no cJSON/miniz): every package operation fails closed with
 * BBF_E_NOT_IMPLEMENTED; predicates return 0. Owner: D-PACKAGES. Never part of a CI artifact (CI uses
 * BB_FETCH_DEPS=ON). */
#include "bbf/bbf_pkg.h"
#define ARGCHK(pm) do { if (!(pm)) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle"); } while (0)
#define NI(name) bbf_err(err, BBF_E_NOT_IMPLEMENTED, "pkg", name " needs BB_FETCH_DEPS=ON (cJSON/miniz)")
bbf_pkgmgr *bbf_pkg_open(const bbf_pkg_config *cfg, bbf_error *err) { (void)cfg; NI("bbf_pkg_open"); return NULL; }
void bbf_pkg_close(bbf_pkgmgr *pm) { (void)pm; }
const char *bbf_pkg_recovery_report(bbf_pkgmgr *pm) { (void)pm; return ""; }
int bbf_pkg_trust_add(bbf_pkgmgr *pm, const char *k, const char *p, const char *a, bbf_error *err) { ARGCHK(pm); (void)k; (void)p; (void)a; return NI("trust_add"); }
int bbf_pkg_trust_count(bbf_pkgmgr *pm) { return pm ? BBF_E_NOT_IMPLEMENTED : BBF_E_ARG; }
int bbf_pkg_catalog_fetch(bbf_pkgmgr *pm, const char *u, bbf_error *err) { ARGCHK(pm); (void)u; return NI("catalog_fetch"); }
int bbf_pkg_catalog_load_cached(bbf_pkgmgr *pm, bbf_error *err) { ARGCHK(pm); return NI("catalog_load_cached"); }
char *bbf_pkg_catalog_json(bbf_pkgmgr *pm, bbf_error *err) { if (!pm) { bbf_err(err, BBF_E_ARG, "pkg", "NULL handle"); return NULL; } NI("catalog_json"); return NULL; }
int bbf_pkg_plan(bbf_pkgmgr *pm, const char *i, const char *c, char **o, bbf_error *err) { ARGCHK(pm); (void)i; (void)c; if (o) *o = NULL; return NI("plan"); }
int bbf_pkg_install(bbf_pkgmgr *pm, const char *i, const char *c, const bbf_progress *pr, bbf_error *err) { ARGCHK(pm); (void)i; (void)c; (void)pr; return NI("install"); }
int bbf_pkg_import(bbf_pkgmgr *pm, const char *d, const char *i, const char *v, const bbf_progress *pr, bbf_error *err) { ARGCHK(pm); (void)d; (void)i; (void)v; (void)pr; return NI("import"); }
int bbf_pkg_remove(bbf_pkgmgr *pm, const char *i, const char *v, int f, char *im, size_t ic, bbf_error *err) { ARGCHK(pm); (void)i; (void)v; (void)f; (void)im; (void)ic; return NI("remove"); }
int bbf_pkg_rollback(bbf_pkgmgr *pm, const char *i, bbf_error *err) { ARGCHK(pm); (void)i; return NI("rollback"); }
int bbf_pkg_verify(bbf_pkgmgr *pm, const char *i, bbf_error *err) { ARGCHK(pm); (void)i; return NI("verify"); }
int bbf_pkg_active(bbf_pkgmgr *pm, const char *i, char *v, size_t vc, char *d, size_t dc) { (void)pm; (void)i; (void)v; (void)vc; (void)d; (void)dc; return 0; }
char *bbf_pkg_list_json(bbf_pkgmgr *pm, bbf_error *err) { if (!pm) { bbf_err(err, BBF_E_ARG, "pkg", "NULL handle"); return NULL; } NI("list_json"); return NULL; }
int bbf_pkg_provider(bbf_pkgmgr *pm, const char *c, char *p, size_t n) { if (!pm) return BBF_E_ARG; (void)c; (void)p; (void)n; return BBF_E_NOT_IMPLEMENTED; }
int bbf_pkg_pin(bbf_pkgmgr *pm, const char *pr, const char *i, const char *v, bbf_error *err) { ARGCHK(pm); (void)pr; (void)i; (void)v; return NI("pin"); }
void bbf_pkg_set_loaded_query(bbf_pkgmgr *pm, int (*q)(void *, const char *), void *u) { (void)pm; (void)q; (void)u; }
int bbf_pkg_native_entry(bbf_pkgmgr *pm, const char *i, char *d, size_t c, bbf_error *err) { ARGCHK(pm); (void)i; (void)d; (void)c; return NI("native_entry"); }
int bbf_extract_zip_safe(const char *z, const char *d, const bbf_extract_limits *l, int a, bbf_error *err) { (void)z; (void)d; (void)l; (void)a; return NI("extract"); }
int bbf_path_component_safe(const char *rel) { (void)rel; return 0; }
/* v1.3.0 (PH02-CR-003, REQ D-09/D-10): stub configuration -> BBF_E_NOT_IMPLEMENTED, owned outputs NULL */
int bbf_pkg_bind_storage(bbf_pkgmgr *pm, const bbf_store_config *cfg, bbf_error *err) { (void)pm; (void)cfg; return NI("bind_storage"); }
int bbf_pkg_reconcile_pins(bbf_pkgmgr *pm, const char *pins, char **report_json, bbf_error *err) { (void)pm; (void)pins; if (report_json) *report_json = NULL; return NI("reconcile_pins"); }
int bbf_pkg_registry_restore(const bbf_pkg_config *cfg, const char *backup, bbf_error *err) { (void)cfg; (void)backup; return NI("registry_restore"); }

/* bbf_update.h (v1.2.0) in the stub configuration: fail closed, never touches anything */
#include "bbf/bbf_update.h"
const char *bbf_update_state_name(int state) { (void)state; return "unknown"; }
bbf_update *bbf_update_open(const bbf_update_config *cfg, const bbf_update_hooks *hooks, bbf_pkgmgr *pm, bbf_error *err) {
    (void)cfg; (void)hooks; (void)pm;
    bbf_err(err, BBF_E_NOT_IMPLEMENTED, "update", "update manager not in this build (BB_FETCH_DEPS=OFF)");
    return NULL;
}
void bbf_update_close(bbf_update *u) { (void)u; }
int bbf_update_check(bbf_update *u, int force, int *found, bbf_error *err) { (void)u; (void)force; if (found) *found = 0; return bbf_err(err, BBF_E_ARG, "update", "NULL handle"); }
int bbf_update_download_and_stage(bbf_update *u, const bbf_progress *pr, bbf_error *err) { (void)u; (void)pr; return bbf_err(err, BBF_E_ARG, "update", "NULL handle"); }
int bbf_update_apply(bbf_update *u, bbf_error *err) { (void)u; return bbf_err(err, BBF_E_ARG, "update", "NULL handle"); }
int bbf_update_postpone(bbf_update *u, int64_t until_ms) { (void)u; (void)until_ms; return BBF_E_ARG; }
int bbf_update_health_ok(bbf_update *u, bbf_error *err) { (void)u; return bbf_err(err, BBF_E_ARG, "update", "NULL handle"); }
int bbf_update_health_failed(bbf_update *u, const char *reason, bbf_error *err) { (void)u; (void)reason; return bbf_err(err, BBF_E_ARG, "update", "NULL handle"); }
int bbf_update_recover_last_known_good(bbf_update *u, bbf_error *err) { (void)u; return bbf_err(err, BBF_E_ARG, "update", "NULL handle"); }
char *bbf_update_status_json(bbf_update *u) { (void)u; return NULL; }
int bbf_update_state_get(bbf_update *u) { (void)u; return BBF_E_ARG; }
const char *bbf_update_current(bbf_update *u) { (void)u; return ""; }
int bbf_update_resume_restore(const bbf_update_config *cfg, const bbf_update_hooks *hooks, int *resumed, bbf_error *err) {
    (void)cfg; (void)hooks;
    if (resumed) *resumed = 0;   /* a build without D's update manager cannot have persisted a plan */
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "update", "update manager not in this build (BB_FETCH_DEPS=OFF)");
}

/* PH03 CR-D1/D2/D3 (v1.4 additive): not implemented in the no-dependency build; fail closed */
int bbf_pkg_active_ex(bbf_pkgmgr *pm, const char *i, char *v, size_t vc, char *d, size_t dc, bbf_error *err) { (void)pm; (void)i; if (v && vc) v[0] = 0; if (d && dc) d[0] = 0; bbf_err_clear(err); return 0; }
int bbf_pkg_native_entry_ex(bbf_pkgmgr *pm, const char *i, char *d, size_t c, uint32_t *f, bbf_error *err) { if (f) *f = 0; return bbf_pkg_native_entry(pm, i, d, c, err); }
int bbf_pkg_check_module_desc(bbf_pkgmgr *pm, const char *i, const bbf_module_desc *d, bbf_error *err) { (void)pm; (void)i; (void)d; return NI("check_module_desc"); }
int bbf_pkg_check_cap_table(bbf_pkgmgr *pm, const char *i, const char *c, const void *t, bbf_error *err) { (void)pm; (void)i; (void)c; (void)t; return NI("check_cap_table"); }
char *bbf_pkg_native_binding_json(bbf_pkgmgr *pm, const char *i, bbf_error *err) { (void)pm; (void)i; NI("native_binding_json"); return NULL; }
char *bbf_pkg_diagnose_json(const char *r, const char *a, bbf_error *err) { (void)r; (void)a; NI("diagnose_json"); return NULL; }
int bbf_pkg_set_aside_registry(const char *r, const char *c, char **rep, bbf_error *err) { (void)r; (void)c; if (rep) *rep = NULL; return NI("set_aside_registry"); }
int bbf_pkg_set_aside_resume(const char *r, const char *c, int a, char **rep, bbf_error *err) { (void)r; (void)c; (void)a; if (rep) *rep = NULL; return NI("set_aside_resume"); }

/* native contract 1.5.0 (PH03-CR-002 I01): runtime/asset leases - not in the no-dependency build; fail closed */
int bbf_pkg_lease_runtime(bbf_pkgmgr *pm, const char *c, const char *r, uint32_t f, bbf_pkg_lease **o, char **j, bbf_error *err) { (void)pm; (void)c; (void)r; (void)f; if (o) *o = NULL; if (j) *j = NULL; return NI("lease_runtime"); }
int bbf_pkg_lease_asset(bbf_pkgmgr *pm, const char *c, const char *p, const char *v, const char *s, bbf_pkg_lease **o, char **j, bbf_error *err) { (void)pm; (void)c; (void)p; (void)v; (void)s; if (o) *o = NULL; if (j) *j = NULL; return NI("lease_asset"); }
int bbf_pkg_lease_file(bbf_pkgmgr *pm, bbf_pkg_lease *l, const char *r, struct bbf_file **h, char s[65], uint64_t *b, bbf_error *err) { (void)pm; (void)l; (void)r; (void)s; (void)b; if (h) *h = NULL; return NI("lease_file"); }
char *bbf_pkg_lease_inventory_json(bbf_pkgmgr *pm, bbf_pkg_lease *l, bbf_error *err) { (void)pm; (void)l; NI("lease_inventory_json"); return NULL; }
char *bbf_pkg_lease_list_json(bbf_pkgmgr *pm, const char *c, const char *k, bbf_error *err) { (void)pm; (void)c; (void)k; NI("lease_list_json"); return NULL; }
void bbf_pkg_lease_release(bbf_pkgmgr *pm, bbf_pkg_lease *l) { (void)pm; (void)l; }
int bbf_pkg_lease_count(bbf_pkgmgr *pm, const char *id) { (void)pm; (void)id; return 0; }
