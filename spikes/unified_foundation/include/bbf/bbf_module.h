/* Blueberry native module ABI, version 1 (Phase 01R-E feasibility contract).
 *
 * A native module is a DLL shipped in an *approved native module package* (signed by a key the trust store
 * allows to sign native code). It exports exactly one symbol:
 *
 *     const bbf_module_desc *bbf_module_entry(uint32_t host_abi);
 *
 * which returns NULL if it cannot serve `host_abi`. Everything else is reached through versioned function
 * tables ("capabilities", identified by a string id plus a major version, e.g. "media.audio@1").
 *
 * Binary rules
 *   - Plain C, no C++ types, no CRT objects (FILE*, malloc'd memory) cross the boundary. Memory a module returns
 *     is released through the same module's free function (bbf_mod_free in the capability table).
 *   - Every table starts with { uint32_t abi; uint32_t size; } and only grows by appending fields; a caller checks
 *     `size` before touching a field added in a later minor revision (minor = compatible, major = new id@N).
 *   - Strings are UTF-8, NUL-terminated. Integers have fixed width. Enums are passed as int32_t.
 *   - Time positions are int64 microseconds (rational time bases are converted at the media boundary).
 *
 * Lifetime rules
 *   - The host calls create() once per load, on the UI/main thread, and destroy() once before FreeLibrary.
 *   - A capability table pointer returned by query() is valid until destroy(); the host never caches it past an
 *     unload.
 *   - Module worker threads and callbacks: a module must report them through active_work(); the host only calls
 *     destroy() when active_work() == 0 and host jobs owned by the module have finished (after cancel_all()).
 *     Callbacks into the host are only made from inside a host call or from a host job; a module never keeps a
 *     host callback past the call that gave it.
 *   - Host services (bbf_host_api) are valid from create() until destroy() returns.
 *
 * Threading: create/destroy/query/cancel_all/resources run on the host's main thread. Capability functions state
 * their own thread rules; long operations take a bbf_cancel token and a progress callback and run on host jobs.
 */
#ifndef BBF_MODULE_H
#define BBF_MODULE_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

#define BBF_MODULE_ABI 1
#define BBF_MODULE_ENTRY_SYMBOL "bbf_module_entry"
#if defined(_WIN32)
#define BBF_MODULE_EXPORT __declspec(dllexport)
#else
#define BBF_MODULE_EXPORT __attribute__((visibility("default")))
#endif

typedef struct bbf_module_inst bbf_module_inst;   /* opaque, owned by the module */

/* Progress/cancel pair handed to long operations; may be called from the job thread that runs the operation. */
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
    /* another capability (possibly from another module, loaded lazily by the host); NULL when unavailable.
     * *provider receives the instance to pass as the first argument of the table's functions.
     * The returned table stays valid until the calling module's destroy(); the host keeps the provider loaded
     * while a dependent module is loaded. */
    const void *(*require)(const char *module_id, const char *cap_id, bbf_module_inst **provider);
    const char *(*path)(int root_kind);            /* bbf_root_kind directory */
    const char *(*locale)(void);                   /* "fa" or "en" */
    int (*network_available)(void);                /* local-first: modules must not assume network */
} bbf_host_api;

typedef struct bbf_mod_resources {
    uint32_t abi, size;
    int worker_threads;                            /* threads the module itself started and that are alive */
    int open_handles;                              /* module-owned open objects (decoders, models, worlds...) */
    uint64_t bytes_reserved;                       /* large buffers the module holds (models, frames, caches) */
    int rendering;                                 /* 1 if it is continuously rendering / inferring */
} bbf_mod_resources;

typedef struct bbf_module_desc {
    uint32_t abi, size;
    const char *id;                                /* "media", "asr", "director3d" */
    const char *version;                           /* SemVer */
    uint32_t core_api_min, core_api_max;
    const char *provides;                          /* comma list "media.probe@1,media.audio@1" */
    const char *requires_caps;                     /* comma list of capabilities it needs from other modules */
    int (*create)(const bbf_host_api *host, const char *package_dir, bbf_module_inst **out, char *err, size_t el);
    void (*destroy)(bbf_module_inst *m);
    const void *(*query)(bbf_module_inst *m, const char *cap_id);
    int (*active_work)(bbf_module_inst *m);       /* threads, callbacks or async operations still in flight */
    void (*cancel_all)(bbf_module_inst *m);
    void (*resources)(bbf_module_inst *m, bbf_mod_resources *out);
} bbf_module_desc;

typedef const bbf_module_desc *(*bbf_module_entry_fn)(uint32_t host_abi);

#ifdef __cplusplus
}
#endif
#endif
