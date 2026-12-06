/* Module + capability registry: lazy loading of approved native modules from installed packages, lifecycle state
 * machine, capability lookup, safe unload. Main-thread object (UI thread); jobs it starts run on bbf_jobs. */
#ifndef BBF_REGISTRY_H
#define BBF_REGISTRY_H
#include "bbf_core.h"
#include "bbf_module.h"
#include "bbf_pkg.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef enum bbf_mod_state {
    BBF_MOD_UNAVAILABLE = 0,   /* package not installed (or broken) */
    BBF_MOD_INSTALLED,         /* package present, binary not mapped */
    BBF_MOD_LOADING,
    BBF_MOD_READY,
    BBF_MOD_BUSY,              /* jobs or module-owned work in flight */
    BBF_MOD_CANCELLING,
    BBF_MOD_UNLOADING,
    BBF_MOD_FAILED             /* load/initialise failed; message kept; retry allowed */
} bbf_mod_state;
const char *bbf_mod_state_name(bbf_mod_state s);

typedef struct bbf_registry bbf_registry;
typedef struct bbf_mod_info {
    char id[64], package_id[128], version[64], provides[512], message[480];
    bbf_mod_state state;
    int jobs_active, loads, unloads;
    double last_load_ms, last_unload_ms;
    bbf_mod_resources res;
    int builtin;               /* logical module compiled into the core (no binary boundary) */
} bbf_mod_info;

bbf_registry *bbf_registry_new(bbf_pkgmgr *pm, bbf_jobs *jobs, const bbf_paths *paths);
void bbf_registry_free(bbf_registry *r);             /* unloads everything (cancels jobs first) */

/* declare a module the shell knows about: id, the package that carries it, the capabilities it provides.
 * For a builtin module pass the descriptor directly (desc != NULL, package_id may be NULL). */
int bbf_registry_declare(bbf_registry *r, const char *module_id, const char *package_id, const bbf_module_desc *builtin_desc);
int bbf_registry_count(bbf_registry *r);
int bbf_registry_info(bbf_registry *r, int i, bbf_mod_info *out);
int bbf_registry_info_by_id(bbf_registry *r, const char *id, bbf_mod_info *out);
/* refresh states from the package manager (installed/unavailable) and module-reported resources */
void bbf_registry_refresh(bbf_registry *r);

/* lazy load (verifies entry binary hash, LoadLibrary, ABI + core API negotiation, create()). */
int bbf_registry_load(bbf_registry *r, const char *id, bbf_error *err);
/* returns the capability table, loading the providing module when needed; NULL + err when unavailable */
const void *bbf_registry_require(bbf_registry *r, const char *cap_id, bbf_module_inst **inst, bbf_error *err);
/* ---- Unload lifecycle contract (Phase 01R-E remediation; registry, module ABI, Lab UI and tests share it) ----
 * A. Normal completion: a job submitted with bbf_registry_submit runs to its own result; nothing here interferes.
 * B. Explicit job cancellation: bbf_job_cancel(job) sets that job's token only; the module stays loaded.
 * C. Non-destructive eligibility check: bbf_registry_unload_check() never cancels, never changes state.
 *    bbf_registry_unload_if_idle() unloads only when that check says OK, else returns BBF_E_BUSY untouched.
 * D. Cancel-and-unload: bbf_registry_unload() REQUESTS CANCELLATION of every queued/running job owned by the
 *    module and calls the module's cancel_all(), then waits up to timeout_ms for jobs and active_work() to drain.
 *      - drained: destroy(), FreeLibrary(), DLL-unmap check, returns BBF_OK. Every bbf_module_inst* and capability
 *        table pointer obtained earlier is INVALID from this point; callers must re-acquire through
 *        bbf_registry_require() (bbf_mod_info.loads changes on every load and can be used as a generation).
 *        A queued job cancelled this way never runs its function and completes with BBF_CANCELLED.
 *      - not drained in time: returns BBF_E_BUSY, the module STAYS LOADED (state BUSY, pointers remain valid),
 *        but the cancellation requests already delivered are not withdrawn: those jobs may still end CANCELLED.
 *      - a module other loaded modules depend on: BBF_E_BUSY immediately, nothing cancelled.
 *    Never use D as a busy probe. */
int bbf_registry_unload(bbf_registry *r, const char *id, int timeout_ms, bbf_error *err);
/* C: BBF_OK when unloadable right now (or not loaded), BBF_E_BUSY with counts otherwise, BBF_E_NOT_FOUND. */
int bbf_registry_unload_check(bbf_registry *r, const char *id, int *jobs_active, int *module_work, int *dependents);
int bbf_registry_unload_if_idle(bbf_registry *r, const char *id, bbf_error *err);
/* submit a job owned by the module (module stays loaded while it runs). Returns NULL when the module is not loaded
 * or is being cancelled/unloaded: callers must check before bbf_job_wait/result/release. */
bbf_job *bbf_registry_submit(bbf_registry *r, const char *module_id, const char *title, bbf_job_fn fn, void *arg);
int bbf_registry_is_loaded(bbf_registry *r, const char *package_id);
/* JSON for diagnostics: modules with state, resources, loaded DLLs */
char *bbf_registry_diag_json(bbf_registry *r);

#ifdef __cplusplus
}
#endif
#endif
