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
struct bbf_file;
struct bbf_pcm_source_v1;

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
    /* ---- native contract 1.5.0 (PH03-CR-002 I01), size-gated (BBF_TRUST_GATE_V1_5_SIZE). A gate smaller than that
     * gives modules no services (fail closed). All four run under the package manager's N-12 owner; leases are
     * pm-owned objects whose lifetime the host owns (cr002-design RUNTIME_TRUST §3-§4, ASSET_RESOLUTION §3).
     * lease_runtime: runtime_id NULL + BBF_TRUST_LEASE_LOADTIME = every exact-bound load-time runtime dependency of the
     * consumer's active version (may yield a lease with no library); a named runtime_id + BBF_TRUST_LEASE_ONDEMAND = an
     * optional companion listed in the consumer's signed engine manifest. *manifest_json (owned, bbf_free):
     * {"runtimes":[{"runtime_id","version","manifest_sha256","unload_policy","interface":{..}|null,
     *   "libraries":[{"path","base","sha256","bytes","load_path","volume","file_id"}]}]} in load order (dependencies
     * first). The files stay held (deny write/delete/rename) until lease_release.
     * lease_asset: version NULL = active version; *info_json (owned): {"package_id","version","manifest_sha256","kind",
     *   "class","files":N}. lease_file: opens one inventory file of a lease through a NEW held handle (owned by the caller,
     *   bbf_file_close), hashed through that handle against the signed inventory. lease_release: once, any thread. */
    int (*lease_runtime)(void *user, const char *consumer_id, const char *runtime_id, uint32_t flags, void **lease,
                         char **manifest_json, bbf_error *err);
    int (*lease_asset)(void *user, const char *consumer_id, const char *package_id, const char *version,
                       const char *manifest_sha256, void **lease, char **info_json, bbf_error *err);
    int (*lease_file)(void *user, void *lease, const char *rel_path, struct bbf_file **held, char sha256[65],
                      uint64_t *bytes, bbf_error *err);
    /* owned JSON {"files":[{"path","bytes","sha256"}]} of an asset lease's signed inventory */
    int (*lease_inventory)(void *user, void *lease, char **json, bbf_error *err);
    /* owned JSON {"packages":[...]}: active verified packages whose kind the consumer's signed manifest consumes */
    int (*list_assets)(void *user, const char *consumer_id, const char *kind_filter, char **json, bbf_error *err);
    /* owned JSON: the consumer's verified binding (bbf_pkg_native_binding_json: provides[] with signed operations and
     * features, consumes, optional_packages) - the host dispatches and gates members from it, never from the module */
    int (*binding_json)(void *user, const char *package_id, char **json, bbf_error *err);
    void (*lease_release)(void *user, void *lease);
} bbf_trust_gate;
#define BBF_TRUST_LEASE_LOADTIME 1u
#define BBF_TRUST_LEASE_ONDEMAND 2u
#define BBF_TRUST_GATE_V1_4_SIZE (offsetof(bbf_trust_gate, verify_table) + sizeof(void (*)(void)))
#define BBF_TRUST_GATE_V1_5_SIZE (offsetof(bbf_trust_gate, lease_release) + sizeof(void (*)(void)))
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

/* ---- native contract 1.5.0 (PH03-CR-002 I01): strict host-side dispatch and validation of engine calls.
 * The host validates the request (engine.v1.json EngineRequest + the (capability, operation) input schema, embedded
 * contracts/v1 schemas), refuses an operation the provider's SIGNED engine manifest does not list (BBF_E_UNSUPPORTED,
 * engine not called), refuses a quarantined/unloading provider (BBF_E_STATE), calls bbf_engine_v1.run (or
 * bbf_asr_v1.transcribe when call->pcm is set), then validates the result (schema, request_id/capability/operation echo,
 * status == return value, output non-null iff BBF_OK, operation output schema). An invalid result: BBF_E_FORMAT, the
 * module's free_mem releases it, nothing is returned, and the module is QUARANTINED (new calls refused at once; unloaded
 * only through the idle path, Amendment A). *result_json is a host copy (bbf_free) of a validated result, or NULL.
 * The engine's own status is returned (BBF_OK, BBF_CANCELLED, BBF_E_*). Thread: any except the main thread (long call);
 * the provider must already be loaded (bbf_host_require on the main thread). */
typedef struct bbf_engine_call {
    uint32_t abi, size;                       /* abi = 1 */
    const char *cap_id;                       /* "subtitle@1", ... (media@1 has no JSON operations) */
    const char *request_json;                 /* blueberry.engine_request.v1 */
    const char *const *local_paths;           /* host-validated (bbf_path_check_local by the caller) */
    int32_t local_path_count;
    const struct bbf_pcm_source_v1 *pcm;      /* asr@1 transcribe only */
    const bbf_progress *progress;             /* cancel flag: per-call cancellation */
} bbf_engine_call;
BBF_API int bbf_host_engine_call(bbf_host *h, const bbf_engine_call *call, char **result_json, bbf_error *err);
/* 1 when the module is quarantined (invalid result seen in this load generation) */
BBF_API int bbf_host_is_quarantined(bbf_host *h, const char *module_id);
/* diagnostics JSON (owned, bbf_free): modules, states, resources, loaded binaries */
BBF_API char *bbf_host_diag_json(bbf_host *h);

BBF_EXTERN_C_END
#endif
