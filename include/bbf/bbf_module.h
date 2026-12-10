/* Blueberry native module ABI, version 1.
 *
 * Owner: A-CORE. Contract v1.0.0. Conventions: bbf_contract.h.
 * Provenance: PR #9 include/bbf/bbf_module.h @ e078bf7 — descriptor, host table, progress and resources structs are
 * kept field-for-field (binary compatible with PR #9 modules such as tests/bbf_echo_module.c). Phase 02 adds only the
 * negotiation helpers at the bottom (core-side functions, not part of the DLL boundary).
 *
 * A native module is a DLL shipped in an approved native module package (signed by a key the trust store allows to
 * sign native code, see bbf_pkg.h). It exports exactly one symbol:
 *
 *     const bbf_module_desc *bbf_module_entry(uint32_t host_abi);
 *
 * which returns NULL if it cannot serve host_abi. Everything else is reached through versioned capability tables
 * identified by "<name>@<major>". Tables start with {abi,size} and only grow by appending fields (minor = compatible,
 * major = new id). Memory a module returns is released through the same module's free function.
 *
 * Lifetime: the host calls create() once per load on the main thread and destroy() once before FreeLibrary. A table
 * pointer returned by query() is valid until destroy(); the host never caches it past an unload. destroy() is only
 * called when active_work() == 0 and the module's host jobs have finished. Callbacks into the host happen only inside
 * a host call or a host job; a module never keeps a host callback past the call that gave it. Host services are valid
 * from create() until destroy() returns.
 *
 * Threading: create/destroy/query/cancel_all/resources run on the host main thread. Capability functions state their
 * own thread rules; long operations take a bbf_progress (cancel + progress) and run on host jobs.
 */
#ifndef BBF_MODULE_H
#define BBF_MODULE_H
#include "bbf_core.h"
BBF_EXTERN_C_BEGIN

#define BBF_MODULE_ABI 1
#define BBF_MODULE_ENTRY_SYMBOL "bbf_module_entry"

typedef struct bbf_module_inst bbf_module_inst;   /* opaque, owned by the module */

/* Progress/cancel pair handed to long operations; called from the job thread that runs the operation. */
typedef struct bbf_progress {
    void *user;
    void (*report)(void *user, double fraction, const char *stage);
    volatile int *cancel;                          /* non-zero: stop as soon as possible, return BBF_CANCELLED */
} bbf_progress;

/* Services the host gives a module. */
typedef struct bbf_host_api {
    uint32_t abi, size;
    uint32_t core_api;                             /* BBF_CORE_API_VERSION of the host */
    void (*log)(int level, const char *module_id, const char *msg);
    /* another capability (possibly from another module, loaded lazily); NULL when unavailable. *provider receives
     * the instance for the table's functions. Valid until the calling module's destroy(). Main thread only. */
    const void *(*require)(const char *module_id, const char *cap_id, bbf_module_inst **provider);
    const char *(*path)(int root_kind);            /* bbf_root_kind directory */
    const char *(*locale)(void);                   /* "fa" or "en" */
    int (*network_available)(void);                /* local-first: modules must not assume network */
    /* ---- native contract 1.5.0 (PH03-CR-002 interop minor 1), size-gated: read only when size >= BBF_HOST_API_V1_1_SIZE.
     * The host gives every module load generation its own copy of this table (the functions above are process-wide and
     * behave identically for every copy). module_ctx: host-owned, opaque, distinct per load generation, valid from
     * create() until destroy() returns; first argument of every services function. services: NULL when the host offers
     * none (e.g. a trust gate older than BBF_TRUST_GATE_V1_5_SIZE): asset/runtime-dependent features are then
     * BBF_E_UNAVAILABLE. From 1.5.0, path(BBF_ROOT_PACKAGES) returns NULL to modules of signed engine packages (OD-10). */
    void *module_ctx;
    const struct bbf_host_services_v1 *services;   /* bbf_interop.h */
} bbf_host_api;
#define BBF_HOST_API_V1_SIZE   (offsetof(bbf_host_api, network_available) + sizeof(void (*)(void)))
#define BBF_HOST_API_V1_1_SIZE (offsetof(bbf_host_api, services) + sizeof(void *))

typedef struct bbf_mod_resources {
    uint32_t abi, size;
    int worker_threads;                            /* threads the module started that are alive */
    int open_handles;                              /* module-owned open objects */
    uint64_t bytes_reserved;                       /* large buffers held (models, frames, caches) */
    int rendering;                                 /* 1 if continuously rendering / inferring */
} bbf_mod_resources;

typedef struct bbf_module_desc {
    uint32_t abi, size;
    const char *id;                                /* "media", "asr", "director3d" */
    const char *version;                           /* SemVer */
    uint32_t core_api_min, core_api_max;
    const char *provides;                          /* comma list "media@1,..." */
    const char *requires_caps;                     /* comma list of capabilities needed from other modules */
    int (*create)(const bbf_host_api *host, const char *package_dir, bbf_module_inst **out, char *err, size_t el);
    void (*destroy)(bbf_module_inst *m);
    const void *(*query)(bbf_module_inst *m, const char *cap_id);
    int (*active_work)(bbf_module_inst *m);       /* threads, callbacks or async operations still in flight */
    void (*cancel_all)(bbf_module_inst *m);
    void (*resources)(bbf_module_inst *m, bbf_mod_resources *out);
} bbf_module_desc;

typedef const bbf_module_desc *(*bbf_module_entry_fn)(uint32_t host_abi);

/* ------------------------------------------------------------------ negotiation (core side, Phase 02)
 * Minimum descriptor size the host accepts: every field through resources (the PR #9 v1 layout). */
#define BBF_MODULE_DESC_MIN_SIZE (offsetof(bbf_module_desc, resources) + sizeof(void (*)(void)))

/* Validates a descriptor returned by bbf_module_entry(host_abi) before create() is called:
 *   NULL desc                          -> BBF_E_INCOMPATIBLE ("module refused host ABI")
 *   desc->abi != host_abi              -> BBF_E_INCOMPATIBLE
 *   desc->size < BBF_MODULE_DESC_MIN_SIZE -> BBF_E_INCOMPATIBLE
 *   core_api not in [core_api_min, core_api_max] or min > max -> BBF_E_INCOMPATIBLE
 *   missing id/version/create/destroy/query/active_work/cancel_all/resources, invalid SemVer -> BBF_E_FORMAT
 * Pure function, thread: any. Implemented at G0. */
BBF_API int bbf_module_negotiate(const bbf_module_desc *desc, uint32_t host_abi, uint32_t core_api, bbf_error *err);

/* Validates a capability table header returned by query(): abi must equal expected_abi and size must be at least
 * min_size. Implemented at G0. */
BBF_API int bbf_cap_table_check(const void *table, uint32_t expected_abi, size_t min_size, bbf_error *err);

/* 1 if the comma list `list` contains capability id `cap` exactly. Implemented at G0. */
BBF_API int bbf_cap_list_contains(const char *list, const char *cap);

BBF_EXTERN_C_END
#endif
