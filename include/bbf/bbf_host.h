/* Blueberry native host — module registry, lazy load, version negotiation, trust handshake, safe unload.
 *
 * Owner: A-CORE (src/core/). Contract v1.0.0. Conventions: bbf_contract.h. Thread: main (UI thread) unless noted.
 * Provenance: PR #9 include/bbf/bbf_registry.h @ e078bf7 — module states and the A/B/C/D unload contract are kept
 * verbatim; renamed bbf_registry -> bbf_host; PR #9 functions map 1:1 (bbf_registry_load -> bbf_host_load, ...).
 * Phase 02 additions: trust handshake hook (D), debug thread-affinity assertion (R3), NOT_IMPLEMENTED state.
 * G0 status: declarations only; bbf_host_new returns NULL + BBF_E_NOT_IMPLEMENTED (A1).
 *
 * Unload lifecycle contract (TB-004):
 * A. Normal completion: a job submitted with bbf_host_submit runs to its own result.
 * B. Explicit job cancellation: bbf_job_cancel(job) sets that job's token only; the module stays loaded.
 * C. Non-destructive check: bbf_host_unload_check() never cancels, never changes state.
 *    bbf_host_unload_if_idle() unloads only when that check says OK, else BBF_E_BUSY untouched.
 * D. Cancel-and-unload: bbf_host_unload() requests cancellation of every queued/running job owned by the module and
 *    calls cancel_all(), then waits up to timeout_ms for jobs and active_work() to drain.
 *      - drained: destroy(), FreeLibrary, unmap check, BBF_OK. Every bbf_module_inst* and table pointer obtained
 *        earlier is INVALID from here; re-acquire through bbf_host_require(). bbf_mod_info.loads is a generation.
 *        A queued job cancelled this way never runs and completes with BBF_CANCELLED.
 *      - not drained in time: BBF_E_TIMEOUT, the module STAYS LOADED (state BUSY, pointers valid); delivered cancel
 *        requests are not withdrawn. (PR #9 returned BBF_E_BUSY here; Phase 02 uses the dedicated TIMEOUT code.)
 *      - a module other loaded modules depend on: BBF_E_BUSY immediately, nothing cancelled.
 *    Never use D as a busy probe.
 */
#ifndef BBF_HOST_H
#define BBF_HOST_H
#include "bbf_core.h"
#include "bbf_module.h"
#include "bbf_jobs.h"
#include "bbf_caps.h"
BBF_EXTERN_C_BEGIN

typedef enum bbf_mod_state {
    BBF_MOD_UNAVAILABLE = 0,   /* package not installed (or broken) */
    BBF_MOD_INSTALLED,         /* package present, binary not mapped */
    BBF_MOD_LOADING,
    BBF_MOD_READY,
    BBF_MOD_BUSY,
    BBF_MOD_CANCELLING,
    BBF_MOD_UNLOADING,
    BBF_MOD_FAILED,            /* load/initialise failed; message kept; retry allowed */
    BBF_MOD_NOT_IMPLEMENTED    /* declared by the shell, no implementation in this build (Phase 02 addition) */
} bbf_mod_state;
BBF_API const char *bbf_mod_state_name(int s);           /* implemented at G0 */

typedef struct bbf_mod_info {
    uint32_t abi, size;        /* abi = 1 (Phase 02: header added; PR #9 struct had none) */
    char id[64], package_id[128], version[64], provides[512], message[480];
    int state;                 /* bbf_mod_state */
    int jobs_active, loads, unloads;
    double last_load_ms, last_unload_ms;
    bbf_mod_resources res;
    int builtin;               /* logical module compiled into the core (no binary boundary) */
} bbf_mod_info;

/* Trust handshake (D implements): called right before LoadLibrary. Must re-verify the entry binary against the
 * signed inventory of an installed native-class package and write its absolute path. Anything but BBF_OK aborts the
 * load (fail-closed). Thread: main. */
typedef struct bbf_trust_gate {
    uint32_t abi, size;        /* abi = 1 */
    void *user;
    int (*verify_native_entry)(void *user, const char *package_id, char *dll_path, size_t cap, bbf_error *err);
    int (*package_state)(void *user, const char *package_id, char *version, size_t vcap);  /* bbf_cap_state */
    /* ---- v1.4 additive (PH03 CR-D2/CR-D3), size-gated: the host reads a member only when `size` covers it and treats
     * a gate of BBF_TRUST_GATE_V1_SIZE as a legacy gate. package_state may return BBF_CAP_BUSY (CR-D3): the package
     * manager is busy, the host keeps the module's last known state instead of reporting it not installed.
     * verify_native_entry_ex: like verify_native_entry, and sets *flags (BBF_TRUST_ENTRY_ENGINE for a signed native
     * engine package). When present the host calls it instead of verify_native_entry.
     * verify_descriptor: called after bbf_module_negotiate and the id check, BEFORE create(); non-OK refuses the load.
     * verify_table: called for every capability table the loaded module exposes (all of `provides`, right after
     * create(), before READY; again whenever query() returns a different table); non-OK refuses it.
     * Fail closed: an entry flagged BBF_TRUST_ENTRY_ENGINE with verify_descriptor or verify_table missing never loads. */
    int (*verify_native_entry_ex)(void *user, const char *package_id, char *dll_path, size_t cap, uint32_t *flags, bbf_error *err);
    int (*verify_descriptor)(void *user, const char *package_id, const struct bbf_module_desc *desc, bbf_error *err);
    int (*verify_table)(void *user, const char *package_id, const char *cap_id, const void *table, bbf_error *err);
} bbf_trust_gate;
#define BBF_TRUST_ENTRY_ENGINE 1u
#define BBF_TRUST_GATE_V1_SIZE (offsetof(bbf_trust_gate, package_state) + sizeof(void (*)(void)))

typedef struct bbf_host_config {
    uint32_t abi, size;        /* abi = 1 */
    bbf_jobs *jobs;            /* shared pool (required) */
    const bbf_trust_gate *trust;   /* NULL: no native module can load (fail-closed) */
    const char *const *root_paths; /* BBF_ROOT_COUNT entries (bbf_paths.root) */
    const char *locale;        /* "fa" | "en" */
} bbf_host_config;

BBF_API bbf_host *bbf_host_new(const bbf_host_config *cfg, bbf_error *err);
BBF_API void bbf_host_free(bbf_host *h);                  /* unloads everything (cancels jobs first) */

/* declare a module: id, carrying package, or a builtin descriptor (package_id may be NULL then) */
BBF_API int bbf_host_declare(bbf_host *h, const char *module_id, const char *package_id, const bbf_module_desc *builtin);
BBF_API int bbf_host_count(bbf_host *h);
BBF_API int bbf_host_info(bbf_host *h, int index, bbf_mod_info *out);
BBF_API int bbf_host_info_by_id(bbf_host *h, const char *id, bbf_mod_info *out);
BBF_API void bbf_host_refresh(bbf_host *h);               /* re-read package states and module resources */

/* lazy load: trust gate -> LoadLibrary -> entry(host_abi) -> bbf_module_negotiate -> create() */
BBF_API int bbf_host_load(bbf_host *h, const char *id, bbf_error *err);
/* capability table, loading the provider when needed; NULL + err (BBF_E_UNAVAILABLE when no provider installed) */
BBF_API const void *bbf_host_require(bbf_host *h, const char *cap_id, bbf_module_inst **inst, bbf_error *err);
BBF_API int bbf_host_unload(bbf_host *h, const char *id, int timeout_ms, bbf_error *err);
BBF_API int bbf_host_unload_check(bbf_host *h, const char *id, int *jobs_active, int *module_work, int *dependents);
BBF_API int bbf_host_unload_if_idle(bbf_host *h, const char *id, bbf_error *err);
/* job owned by the module (module stays loaded while it runs). NULL when not loaded or unloading. Thread: any. */
BBF_API bbf_job *bbf_host_submit(bbf_host *h, const char *module_id, const char *title, bbf_job_fn fn, void *arg,
                                 bbf_error *err);
BBF_API int bbf_host_is_loaded(bbf_host *h, const char *module_id);
/* diagnostics JSON (owned, bbf_free): modules, states, resources, loaded binaries */
BBF_API char *bbf_host_diag_json(bbf_host *h);

BBF_EXTERN_C_END
#endif
