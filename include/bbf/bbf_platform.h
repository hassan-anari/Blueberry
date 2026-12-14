/* Blueberry platform seam — threads, sync, dynamic loading, filesystem, data roots, disk space, network transport,
 * fault injection, process statistics.
 *
 * Owner: A-CORE (src/platform/). Contract v1.0.0. Conventions: bbf_contract.h. All paths UTF-8; the Win32
 * implementation converts to UTF-16 internally and uses W APIs only.
 * Provenance: PR #9 include/bbf/bbf_core.h platform section + bbf_pkg.h network boundary @ e078bf7.
 * Additions: condition variable (TB-004 no idle spin), disk-space query (TB-006), fault injection (tests).
 * G0 status: declarations only; implementations return BBF_E_NOT_IMPLEMENTED except where noted (A1 ports PR #9).
 */
#ifndef BBF_PLATFORM_H
#define BBF_PLATFORM_H
#include "bbf_core.h"
BBF_EXTERN_C_BEGIN

/* ------------------------------------------------------------------ threads and synchronisation (thread: any) */
typedef struct bbf_thread bbf_thread;
typedef struct bbf_mutex bbf_mutex;
typedef struct bbf_cond bbf_cond;
BBF_API bbf_thread *bbf_thread_start(void (*fn)(void *), void *arg);   /* NULL on failure */
BBF_API int bbf_thread_join(bbf_thread *t);
BBF_API int bbf_thread_is_main(void);                 /* 1 on the thread that called bbf_platform_init */
BBF_API bbf_mutex *bbf_mutex_new(void);
BBF_API void bbf_mutex_lock(bbf_mutex *m);
BBF_API void bbf_mutex_unlock(bbf_mutex *m);
BBF_API void bbf_mutex_free(bbf_mutex *m);
BBF_API bbf_cond *bbf_cond_new(void);
/* waits with the mutex held; returns BBF_OK when signalled, BBF_E_TIMEOUT after timeout_ms (<0: infinite).
 * Spurious wake-ups are possible: callers loop on their predicate. */
BBF_API int bbf_cond_wait(bbf_cond *c, bbf_mutex *m, int timeout_ms);
BBF_API void bbf_cond_signal(bbf_cond *c);
BBF_API void bbf_cond_broadcast(bbf_cond *c);
BBF_API void bbf_cond_free(bbf_cond *c);
BBF_API void bbf_sleep_ms(int ms);

/* ------------------------------------------------------------------ dynamic loading (thread: main) */
BBF_API void *bbf_dl_open(const char *path, bbf_error *err);  /* LoadLibraryExW with a restricted search path */
BBF_API void *bbf_dl_sym(void *lib, const char *name);
/* v1.4 additive (PH03 A03 R1): the file the loader actually mapped for lib (GetModuleFileNameW / dladdr of a symbol) */
BBF_API int bbf_dl_path(void *lib, const char *symbol, char *out, size_t cap);
BBF_API int bbf_dl_close(void *lib);
BBF_API int bbf_dl_is_loaded(const char *basename);   /* 1 if a module with this file name is mapped */
/* ---- native contract 1.5.0 (PH03-CR-002 I01) - constrained loading and mapping audit (RUNTIME_TRUST §3).
 * BBF_DL_MODULE:  Windows LoadLibraryExW(LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32) - no application
 *                 directory, no AddDllDirectory entries, no PATH/CWD; Linux dlopen(RTLD_NOW|RTLD_LOCAL).
 * BBF_DL_RUNTIME: Windows LoadLibraryExW(LOAD_LIBRARY_SEARCH_SYSTEM32) - imports bind to images already mapped by base
 *                 name (the closure is preloaded in order) or to System32; Linux dlopen(RTLD_NOW|RTLD_LOCAL), DT_NEEDED
 *                 bound by soname to the preloaded objects. */
#define BBF_DL_MODULE  1
#define BBF_DL_RUNTIME 2
BBF_API void *bbf_dl_open_ex(const char *path, int mode, bbf_error *err);
/* every image mapped in the process: fn(user, utf8_path) for each (Windows EnumProcessModules; Linux dl_iterate_phdr,
 * entries without a name skipped); returns the count or a negative status. Thread: any. */
BBF_API int bbf_dl_enum(void (*fn)(void *user, const char *path), void *user);
/* 1 when path is a platform system image a runtime may import without being in its closure (Windows: System32 or
 * WinSxS of the running Windows; Linux: /lib, /lib64, /usr/lib, /usr/lib64 and the dynamic loader). Pure. */
BBF_API int bbf_dl_is_system_path(const char *path);
/* 1 when a system library with this base name exists (Windows: <System32>\name; Linux: /lib, /lib64, /usr/lib,
 * /usr/lib64 and their x86_64-linux-gnu subfolders). Used for the "no shadowing" rule. */
BBF_API int bbf_dl_system_has(const char *base_name);

/* ------------------------------------------------------------------ filesystem (thread: any) */
BBF_API int bbf_mkdirs(const char *path);
BBF_API int bbf_rmtree(const char *path);
BBF_API int bbf_exists(const char *path);
BBF_API int bbf_rename(const char *src, const char *dst);              /* replaces an existing file */
/* v1.4 additive (PH03 A03): never replaces; BBF_E_CONFLICT when dst exists */
BBF_API int bbf_rename_noreplace(const char *src, const char *dst);
BBF_API int bbf_remove(const char *path);
BBF_API int bbf_read_file(const char *path, char **data, size_t *len); /* owned, NUL-terminated; bbf_free */
/* writes a NEW uniquely named temporary file in the same directory, flushes + fsyncs it and renames it over path
 * (v1.2.0 r2 F-26; text corrected in v1.3.0, F-34). Temporary name: "<path>.<pid>-<n>.tmp", where <pid> is the writer's
 * process id and <n> a per-process sequence number, both lowercase hexadecimal without leading zeros (e.g.
 * "settings.json.1a2c-3.tmp"). It is created exclusively (CREATE_NEW / O_EXCL|O_NOFOLLOW), so an existing file or link
 * at that name is never opened. On success and on every reported failure the temporary is removed; only a crash (or
 * power loss) between creation and rename can leave one behind. Sweepers must match the full pattern and must not
 * remove a temporary whose <pid> is a live process (C's bb_stg_tmp_orphan rule). The legacy name "<path>.tmp" is never
 * written by v1.2.0+. Windows replacement (F-37, v1.3.0): the temporary is renamed over path through its own handle with
 * POSIX semantics (FileRenameInfoEx REPLACE_IF_EXISTS|POSIX_SEMANTICS), so it succeeds while readers that share delete
 * (every bbf_read_file / bbf_sha256_file reader) hold path open; they keep reading the old object. Where the volume or
 * OS lacks that operation it falls back to MoveFileExW(REPLACE_EXISTING|WRITE_THROUGH) (v1.2.0 behaviour).
 * BBF_E_DISK_FULL on ENOSPC; BBF_E_BUSY when the destination is held open without delete sharing (e.g. a bbf_file writer,
 * another program) — callers that must not fail on that keep a bounded retry. */
BBF_API int bbf_write_file_atomic(const char *path, const void *data, size_t len);
BBF_API int bbf_path_join(char *out, size_t cap, const char *a, const char *b);
BBF_API int bbf_disk_free_bytes(const char *path, uint64_t *free_bytes);
/* removes files older than max_age_s from the temp root; returns count removed or a negative status */
BBF_API int bbf_temp_cleanup(const char *temp_root, int64_t max_age_s);

/* ------------------------------------------------------------------ data roots */
typedef enum bbf_root_kind {
    BBF_ROOT_BASE = 0, BBF_ROOT_USER, BBF_ROOT_PACKAGES, BBF_ROOT_SHARED, BBF_ROOT_CACHE, BBF_ROOT_TEMP,
    BBF_ROOT_LOGS, BBF_ROOT_BACKUPS, BBF_ROOT_COUNT
} bbf_root_kind;
typedef struct bbf_paths { char root[BBF_ROOT_COUNT][1024]; int portable; } bbf_paths;
/* base NULL: portable if "<exe>/portable.flag" exists (data in <exe>/BlueberryData), else per-user
 * (%LOCALAPPDATA%\Blueberry on Windows). Product display name never changes these paths (THEME_AND_BRANDING). */
BBF_API int bbf_paths_init(bbf_paths *p, const char *base, bbf_error *err);
/* v1.4 additive (PH03 CR-D1): the same resolution as bbf_paths_init, creating nothing (read-only diagnostics) */
BBF_API int bbf_paths_resolve(bbf_paths *p, const char *base, bbf_error *err);
BBF_API const char *bbf_root(const bbf_paths *p, bbf_root_kind k);
BBF_API const char *bbf_exe_dir(void);

/* ------------------------------------------------------------------ network (A owns transport; D consumes)
 * Policy (PR #9): http:// only for loopback fixture hosts; https:// through the registered transport (WinHTTP,
 * TLS 1.2+, system certificate validation, proxy, Range) — absent at G0 -> BBF_E_UNAVAILABLE; any other scheme
 * refused. Integrity never depends on TLS: payloads are verified against signed manifests (D). No startup network.
 * Local paths (v1.1.0, F-02/F-09/F-14): UNC, device and NT-namespace paths, paths on a remote/mapped drive, and paths
 * whose existing links resolve to a network share are refused with BBF_E_FORBIDDEN (bbf_path_is_local) — local-only
 * operations never reach SMB implicitly. */
typedef struct bbf_transport {
    uint32_t abi, size;             /* abi = 1 */
    const char *name;
    int (*download)(void *user, const char *url, const char *dst_part, int resume, volatile int *cancel,
                    void (*progress)(void *pu, uint64_t done, uint64_t total), void *pu, bbf_error *err);
    int (*get_small)(void *user, const char *url, size_t max_bytes, char **data, size_t *len, bbf_error *err);
    void *user;
} bbf_transport;
BBF_API int bbf_net_set_transport(const bbf_transport *t);  /* NULL removes; tests inject fixtures here */
BBF_API int bbf_net_url_policy(const char *url, bbf_error *err);
/* v1.1.0 (F-09, F-14, D-04): BBF_OK only when `path` (absolute or relative) is on a local volume through every
 * existing component: drive not remote/unknown/SUBST-to-UNC, and every symbolic link or junction resolves (without
 * being followed for I/O, depth <= 16) to a local target; links to UNC shares or devices, unsupported reparse tags
 * (cloud placeholders, AppExecLink, ...) and components that cannot be inspected give BBF_E_FORBIDDEN; NULL/empty
 * BBF_E_ARG. Non-existent trailing components are allowed (files about to be created). bbf_net_url_policy() applies
 * it to every local path. Security-sensitive callers (package install, extraction, asset registration) call it
 * again immediately before opening. POSIX hosts resolve symlinks but do not classify network filesystems. */
BBF_API int bbf_path_is_local(const char *path, bbf_error *err);
/* v1.2.0 (B REQ-7): the same check with a stable refusal reason for localized guidance (never parse err->message).
 * Returns exactly what bbf_path_is_local returns; *reason (may be NULL) is BBF_PATH_LOCAL on BBF_OK, else one of the
 * values below. The reason is derived only from metadata the check already reads: directory entries, attributes,
 * reparse tags and link targets. A cloud placeholder is never opened, recalled or hydrated to classify it. */
typedef enum bbf_path_reason {
    BBF_PATH_LOCAL = 0,
    BBF_PATH_ONLINE_ONLY = 1,        /* cloud placeholder whose content is not on this device (offline / recall) */
    BBF_PATH_NETWORK = 2,            /* UNC share, mapped/remote drive, SUBST to a share, link to a share */
    BBF_PATH_DEVICE = 3,             /* \\?\, \\.\, \??\, \Device\, GLOBALROOT, pipes and other device namespaces */
    BBF_PATH_UNSUPPORTED_LINK = 4,   /* unsupported reparse tag (AppExecLink, WCI, ...), link loop/depth, unresolvable */
    BBF_PATH_INVALID = 5,            /* empty, not UTF-8, unresolvable, non-existent drive, ambiguous volume path */
    BBF_PATH_UNKNOWN_OR_UNSAFE = 6,  /* a component exists but cannot be inspected, unknown drive type, internal */
    BBF_PATH_CLOUD_PROVIDER = 7      /* file managed by a cloud sync provider whose content is local (still refused, F-22) */
} bbf_path_reason;
BBF_API int bbf_path_check_local(const char *path, int *reason, bbf_error *err);
BBF_API const char *bbf_path_reason_name(int reason);   /* "LOCAL", "ONLINE_ONLY", ... (static) */
BBF_API int bbf_net_available(void);                       /* best-effort OS hint, never a network call */

/* ------------------------------------------------------------------ fault injection (tests only)
 * Disabled unless the build defines BBF_FAULT_INJECTION and the process sets it up; production builds compile the
 * hooks to no-ops. */
typedef enum bbf_fault {
    BBF_FAULT_NONE = 0,
    BBF_FAULT_DISK_FULL = 1,        /* next write under prefix fails with BBF_E_DISK_FULL */
    BBF_FAULT_IO = 2,
    BBF_FAULT_NETWORK_DOWN = 3,
    BBF_FAULT_CLOCK_OFFSET = 4      /* adds arg ms to bbf_unix_ms */
} bbf_fault;
BBF_API int bbf_fault_set(bbf_fault f, const char *path_prefix, int64_t arg);
BBF_API void bbf_fault_clear_all(void);
/* crash injection: if env BBF_CRASH_AT == point the process exits with code 77, no cleanup */
BBF_API void bbf_crash_point(const char *point);

/* ------------------------------------------------------------------ process statistics (TB-007) */
typedef struct bbf_proc_stats {
    uint32_t abi, size;             /* abi = 1 */
    uint64_t working_set, peak_working_set, private_bytes, peak_private_bytes;
    int handles, threads, loaded_modules;
    double cpu_user_s, cpu_kernel_s;
} bbf_proc_stats;
BBF_API int bbf_proc_stats_get(bbf_proc_stats *s);

/* ------------------------------------------------------------------ init */
BBF_API int bbf_platform_init(bbf_error *err);   /* records the main thread; G0: implemented (records thread id only) */
BBF_API const char *bbf_platform_tag(void);      /* "windows-x64", "linux-x64", ... (implemented) */

BBF_EXTERN_C_END
#endif
