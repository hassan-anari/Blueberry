/* Blueberry Unified Foundation (Phase 01R-E) - core services, C99.
 *
 * One header for the services every module and the shell share. All functions use UTF-8 strings.
 *
 * Ownership rules (also NATIVE_MODULE_ABI.md):
 *   - `const char *` returned by the core is borrowed and valid until the owning object is freed or, for
 *     static tables, for the life of the process. Never free it.
 *   - `char *` returned by a function named ..._dup / ..._json / ..._read is heap memory the CALLER frees with bbf_free().
 *   - Opaque handles (bbf_pkgmgr, bbf_ws, ...) are created by ..._open/..._new and destroyed only by the
 *     matching ..._close/..._free on the thread that owns them (see threading notes per service).
 *   - Buffers passed in by the caller are never retained after the call returns, unless documented.
 *   - Callbacks may be invoked from worker threads; each callback documents its thread.
 *   - bbf_error is a caller-owned value struct: no allocation, fixed-size message.
 */
#ifndef BBF_CORE_H
#define BBF_CORE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define BBF_CORE_API_VERSION 1          /* bumped on any incompatible change of a host-facing contract */
#define BBF_CORE_VERSION "0.1.0-phase01r-e"

/* ------------------------------------------------------------------ structured errors */
typedef enum bbf_status {
    BBF_OK = 0,
    BBF_CANCELLED = 1,
    BBF_E_ARG = -1,
    BBF_E_IO = -2,
    BBF_E_NOT_FOUND = -3,
    BBF_E_FORMAT = -4,          /* malformed JSON / manifest / archive */
    BBF_E_VERIFY = -5,          /* hash or signature mismatch */
    BBF_E_UNTRUSTED = -6,       /* signer not trusted for this package class */
    BBF_E_INCOMPATIBLE = -7,    /* OS / arch / core API / version constraint */
    BBF_E_DEPENDENCY = -8,      /* missing dependency or cycle */
    BBF_E_UNSAFE = -9,          /* archive safety violation (traversal, symlink, bomb, executable in data) */
    BBF_E_BUSY = -10,           /* resource in use (loaded module, active job) */
    BBF_E_STATE = -11,          /* operation invalid in current lifecycle state */
    BBF_E_NETWORK = -12,
    BBF_E_INTERRUPTED = -13,    /* transfer interrupted; resumable */
    BBF_E_CONFLICT = -14,       /* revision conflict / stale approval */
    BBF_E_FORBIDDEN = -15,      /* ownership / tenant boundary violation */
    BBF_E_OFFLINE = -16,        /* capability needs a network service that is unavailable */
    BBF_E_UNKNOWN_OUTCOME = -17,/* external effect may have happened: needs reconciliation, never blind retry */
    BBF_E_DB = -18,
    BBF_E_MODULE = -19,         /* native module failed to load / initialise */
    BBF_E_UNSUPPORTED = -20,
    BBF_E_INTERNAL = -99
} bbf_status;

typedef struct bbf_error {
    int code;                   /* bbf_status */
    char domain[32];            /* "pkg", "project", "module", "sync", ... */
    char message[480];
} bbf_error;

const char *bbf_status_name(int code);
/* sets err (if non-NULL) and returns code */
int bbf_err(bbf_error *err, int code, const char *domain, const char *fmt, ...);
void bbf_err_clear(bbf_error *err);

/* ------------------------------------------------------------------ memory */
void bbf_free(void *p);
char *bbf_strdup(const char *s);
size_t bbf_strlcpy(char *dst, const char *src, size_t cap);

/* ------------------------------------------------------------------ logging (thread-safe) */
typedef enum bbf_log_level { BBF_LOG_DEBUG = 0, BBF_LOG_INFO, BBF_LOG_WARN, BBF_LOG_ERROR } bbf_log_level;
void bbf_log_open(const char *path);   /* NULL: stderr only */
void bbf_log_close(void);
void bbf_log(bbf_log_level lv, const char *domain, const char *fmt, ...);
/* last N log lines for the diagnostics panel; copies into buf, returns count */
int bbf_log_tail(char *buf, size_t cap, int max_lines);

/* ------------------------------------------------------------------ platform */
double bbf_now(void);                  /* monotonic seconds */
int64_t bbf_unix_ms(void);             /* wall clock UTC ms */
void bbf_sleep_ms(int ms);
typedef struct bbf_thread bbf_thread;
bbf_thread *bbf_thread_start(void (*fn)(void *), void *arg);
void bbf_thread_join(bbf_thread *t);
typedef struct bbf_mutex bbf_mutex;
bbf_mutex *bbf_mutex_new(void);
void bbf_mutex_lock(bbf_mutex *m);
void bbf_mutex_unlock(bbf_mutex *m);
void bbf_mutex_free(bbf_mutex *m);
int bbf_atomic_add(volatile int *p, int v);   /* returns new value */
int bbf_atomic_get(volatile int *p);

void *bbf_dl_open(const char *path, char *err, size_t el);
void *bbf_dl_sym(void *lib, const char *name);
void *bbf_dl_add_search_dir(const char *dir);      /* returns a cookie for bbf_dl_remove_search_dir */
void bbf_dl_remove_search_dir(void *cookie);
void bbf_dl_close(void *lib);
int bbf_dl_is_loaded(const char *basename);   /* 1 if a module with this file name is mapped in the process */

int bbf_mkdirs(const char *path);
int bbf_rmtree(const char *path);
int bbf_exists(const char *path);
int bbf_is_dir(const char *path);
int bbf_is_reparse_or_link(const char *path);  /* symlink / junction / reparse point */
int64_t bbf_file_size(const char *path);
int bbf_rename(const char *src, const char *dst);          /* replaces an existing file; dirs: dst must not exist */
int bbf_remove(const char *path);
int bbf_copy_file(const char *src, const char *dst);
uint64_t bbf_tree_bytes(const char *dir);
int bbf_dir_list(const char *dir, void (*fn)(const char *name, int is_dir, void *user), void *user);
char *bbf_read_file(const char *path, size_t *len);        /* caller frees; NUL terminated */
int bbf_write_file(const char *path, const void *data, size_t len);
/* write to <path>.tmp, flush + fsync, rename over path */
int bbf_write_file_atomic(const char *path, const void *data, size_t len);
void bbf_path_join(char *out, size_t cap, const char *a, const char *b);
const char *bbf_exe_dir(void);
int bbf_getpid(void);
/* deterministic crash injection for recovery tests: if env BBF_CRASH_AT equals `point`, the process exits
 * immediately with code 77 (no cleanup, no atexit, files left as they are) */
void bbf_crash_point(const char *point);

/* process resource counters (Windows: PSAPI/Toolhelp; Linux: /proc) */
typedef struct bbf_proc_stats {
    uint64_t working_set, peak_working_set, private_bytes, peak_private_bytes;
    int handles;            /* Windows handle count; Linux open fds */
    int threads;
    int loaded_modules;     /* DLLs / shared objects mapped */
    double cpu_user_s, cpu_kernel_s;
} bbf_proc_stats;
void bbf_proc_stats_get(bbf_proc_stats *s);
/* writes the loaded module file names (one per line) into buf */
int bbf_proc_modules(char *buf, size_t cap);

/* ------------------------------------------------------------------ hashing / signatures */
typedef struct bbf_sha256_ctx { uint32_t s[8]; uint64_t n; uint8_t buf[64]; size_t bl; } bbf_sha256_ctx;
void bbf_sha256_init(bbf_sha256_ctx *c);
void bbf_sha256_update(bbf_sha256_ctx *c, const void *d, size_t n);
void bbf_sha256_final(bbf_sha256_ctx *c, uint8_t out[32]);
void bbf_sha256_hex(const void *d, size_t n, char out[65]);
int bbf_sha256_file(const char *path, char out[65], uint64_t *bytes);
/* Ed25519 (RFC 8032, Monocypher 4.0.2 ed25519 variant). Keys/signatures as lowercase hex. */
int bbf_ed25519_verify(const char *pub_hex, const void *msg, size_t n, const char *sig_hex);
int bbf_ed25519_sign(const char *seed_hex /*32 bytes*/, const void *msg, size_t n, char sig_hex[129]);
int bbf_ed25519_pub_from_seed(const char *seed_hex, char pub_hex[65]);
void bbf_random_bytes(void *buf, size_t n);
void bbf_uuid_v4(char out[37]);
int bbf_hex_decode(const char *hex, uint8_t *out, size_t n);
void bbf_hex_encode(const uint8_t *in, size_t n, char *out);

/* ------------------------------------------------------------------ versions */
/* SemVer 2.0 precedence: MAJOR.MINOR.PATCH[-pre][+build]; build metadata is ignored. Returns <0, 0, >0.
 * Missing MINOR/PATCH count as 0. Returns -2 in *ok=0 on parse error. */
int bbf_version_cmp(const char *a, const char *b);
int bbf_version_valid(const char *v);
/* constraint grammar: space-separated AND of clauses; a clause is OP VERSION with OP in = == > >= < <= ^ ~ or
 * a bare version (=), "*" matches anything. "||" separates alternatives. */
int bbf_version_satisfies(const char *version, const char *constraint);

/* ------------------------------------------------------------------ data roots */
typedef enum bbf_root_kind {
    BBF_ROOT_BASE = 0, BBF_ROOT_USER, BBF_ROOT_PACKAGES, BBF_ROOT_SHARED, BBF_ROOT_CACHE, BBF_ROOT_TEMP,
    BBF_ROOT_LOGS, BBF_ROOT_BACKUPS, BBF_ROOT_COUNT
} bbf_root_kind;
typedef struct bbf_paths { char root[BBF_ROOT_COUNT][1024]; int portable; } bbf_paths;
/* base == NULL: portable if "<exe>/portable.flag" exists (data in <exe>/BlueberryData), else the per-user
 * location (%LOCALAPPDATA%\Blueberry on Windows, $XDG_DATA_HOME/blueberry elsewhere). */
int bbf_paths_init(bbf_paths *p, const char *base, bbf_error *err);
const char *bbf_root(const bbf_paths *p, bbf_root_kind k);

/* ------------------------------------------------------------------ localisation */
typedef enum bbf_locale { BBF_LOCALE_EN = 0, BBF_LOCALE_FA = 1 } bbf_locale;
void bbf_l10n_set(bbf_locale l);
bbf_locale bbf_l10n_get(void);
int bbf_l10n_is_rtl(void);
const char *bbf_tr(const char *key);   /* falls back to English, then to the key */
/* Persian digits for display only (canonical data keeps ASCII digits) */
void bbf_digits_fa(const char *in, char *out, size_t cap);

/* ------------------------------------------------------------------ jobs (background work + cancellation) */
typedef struct bbf_jobs bbf_jobs;
typedef struct bbf_job bbf_job;
typedef struct bbf_cancel { volatile int requested; } bbf_cancel;
typedef int (*bbf_job_fn)(bbf_job *job, void *arg);        /* runs on a worker thread; returns bbf_status */
/* Every bbf_job_* accessor accepts a NULL handle (submission failure): done/wait return 0, result BBF_E_ARG.
 * Observing done via bbf_job_done/bbf_job_wait synchronises with the worker: the result and everything the job
 * function wrote to its argument before returning are visible afterwards. A job argument must stay valid until
 * the job is done (not merely until cancellation was requested). */
bbf_jobs *bbf_jobs_new(int workers);
void bbf_jobs_free(bbf_jobs *js);                          /* cancels and joins everything */
/* owner: module id ("core" for the core); title: for the UI. arg is owned by the caller until the job ends. */
bbf_job *bbf_job_submit(bbf_jobs *js, const char *owner, const char *title, bbf_job_fn fn, void *arg);
void bbf_job_progress(bbf_job *j, double frac, const char *stage);   /* worker side */
int bbf_job_cancelled(const bbf_job *j);                             /* worker side */
bbf_cancel *bbf_job_cancel_token(bbf_job *j);
void bbf_job_cancel(bbf_job *j);
int bbf_job_done(const bbf_job *j);
int bbf_job_wait(bbf_job *j, int timeout_ms);              /* 1 done, 0 timeout (or NULL handle) */
int bbf_job_result(const bbf_job *j);                      /* BBF_E_STATE while not done, BBF_E_ARG for NULL */
double bbf_job_fraction(const bbf_job *j);
const char *bbf_job_stage(const bbf_job *j);
const char *bbf_job_title(const bbf_job *j);
const char *bbf_job_owner(const bbf_job *j);
void bbf_job_release(bbf_job *j);                          /* caller drops its reference */
int bbf_jobs_active(bbf_jobs *js, const char *owner);      /* owner NULL: all */
int bbf_jobs_cancel_owner(bbf_jobs *js, const char *owner);
int bbf_jobs_workers(bbf_jobs *js);
/* snapshot for the UI: one line per job "owner|title|fraction|stage|state" */
int bbf_jobs_snapshot(bbf_jobs *js, char *buf, size_t cap);

#ifdef __cplusplus
}
#endif
#endif
