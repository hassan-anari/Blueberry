/* Blueberry core services — status/error, memory, logging, versions, IDs, time, locale. C99, UTF-8.
 *
 * Owner: A-CORE. Contract v1.0.0. Conventions: bbf_contract.h.
 * Provenance: PR #9 include/bbf/bbf_core.h @ e078bf7 (status values, bbf_error, ownership rules, SemVer, roots,
 * locale). Platform, jobs and crypto sections moved to bbf_platform.h / bbf_jobs.h / bbf_crypto.h.
 * Change from PR #9: status codes -21..-24 appended (values of existing codes unchanged), bbf_allocator added.
 */
#ifndef BBF_CORE_H
#define BBF_CORE_H
#include "bbf_contract.h"
#include <stdarg.h>
BBF_EXTERN_C_BEGIN

#define BBF_CORE_VERSION "0.2.0-ph02.dev"   /* core implementation version (SemVer), independent of the contract (F-12) */

/* ------------------------------------------------------------------ status (values are frozen; append only) */
typedef enum bbf_status {
    BBF_OK = 0,
    BBF_CANCELLED = 1,              /* cooperative cancel honoured; not an error, not success */
    BBF_E_ARG = -1,                 /* invalid argument (incl. NULL handle, struct too small) */
    BBF_E_IO = -2,
    BBF_E_NOT_FOUND = -3,
    BBF_E_FORMAT = -4,              /* malformed JSON / manifest / archive */
    BBF_E_VERIFY = -5,              /* integrity: hash or signature mismatch */
    BBF_E_UNTRUSTED = -6,           /* trust: signer not trusted for this package class */
    BBF_E_INCOMPATIBLE = -7,        /* OS / arch / ABI / core API / version / struct size constraint */
    BBF_E_DEPENDENCY = -8,          /* missing dependency or cycle */
    BBF_E_UNSAFE = -9,              /* archive safety violation (traversal, link, bomb, executable in data) */
    BBF_E_BUSY = -10,               /* resource in use (loaded module, active job) */
    BBF_E_STATE = -11,              /* operation invalid in the current lifecycle state */
    BBF_E_NETWORK = -12,
    BBF_E_INTERRUPTED = -13,        /* transfer interrupted; resumable */
    BBF_E_CONFLICT = -14,           /* revision conflict / stale approval */
    BBF_E_FORBIDDEN = -15,          /* scope (workspace/brand) or policy boundary violation */
    BBF_E_OFFLINE = -16,            /* needs a network service that is unavailable */
    BBF_E_UNKNOWN_OUTCOME = -17,    /* external effect may have happened: reconcile, never blind retry */
    BBF_E_DB = -18,
    BBF_E_MODULE = -19,             /* native module failed to load / initialise */
    BBF_E_UNSUPPORTED = -20,        /* recognised request this build/platform does not support */
    /* --- appended in contract 1.0.0 (Phase 02) --- */
    BBF_E_TIMEOUT = -21,            /* bounded wait expired; the operation's target state is unchanged */
    BBF_E_DISK_FULL = -22,          /* insufficient space (preflight or ENOSPC/ERROR_DISK_FULL) */
    BBF_E_NOT_IMPLEMENTED = -23,    /* contract exists, implementation does not (stubs) — never success */
    BBF_E_UNAVAILABLE = -24,        /* capability/package/service not installed or not available now */
    BBF_E_INTERNAL = -99
} bbf_status;

#define BBF_STATUS_MIN_VALUE (-24)  /* lowest assigned code other than BBF_E_INTERNAL (contract tests) */

typedef struct bbf_error {
    int code;                       /* bbf_status */
    char domain[32];                /* "core", "host", "pkg", "storage", "ui", "platform", ... */
    char message[480];              /* UTF-8, NUL-terminated, may be truncated */
} bbf_error;

/* "BBF_OK", "BBF_E_TIMEOUT", ...; "BBF_STATUS_UNKNOWN" for an unassigned value. Static string. Thread: any. */
BBF_API const char *bbf_status_name(int code);
/* 1 when code is an assigned bbf_status value. */
BBF_API int bbf_status_is_valid(int code);
/* Fills err (if non-NULL) and returns code. printf-style message. Thread: any. */
BBF_API int bbf_err(bbf_error *err, int code, const char *domain, const char *fmt, ...) BBF_PRINTF(4, 5);
BBF_API int bbf_verr(bbf_error *err, int code, const char *domain, const char *fmt, va_list ap) BBF_PRINTF(4, 0);
BBF_API void bbf_err_clear(bbf_error *err);

/* ------------------------------------------------------------------ memory */
/* Owner-provided allocator. A provider that allocates with an allocator frees with the same allocator. */
typedef struct bbf_allocator {
    uint32_t abi, size;             /* abi = 1 */
    void *user;
    void *(*alloc)(void *user, size_t n);
    void (*free)(void *user, void *p);
} bbf_allocator;
#define BBF_ALLOCATOR_ABI 1
/* Process default allocator (C runtime of the core). Static object. */
BBF_API const bbf_allocator *bbf_default_allocator(void);
/* Allocation through the core allocator; release with bbf_free. bbf_free(NULL) is a no-op. */
BBF_API void *bbf_alloc(size_t n);
BBF_API void bbf_free(void *p);
BBF_API char *bbf_strdup(const char *s);                 /* owned; NULL for NULL */
BBF_API size_t bbf_strlcpy(char *dst, const char *src, size_t cap);

/* ------------------------------------------------------------------ logging (thread: any) */
typedef enum bbf_log_level { BBF_LOG_DEBUG = 0, BBF_LOG_INFO = 1, BBF_LOG_WARN = 2, BBF_LOG_ERROR = 3 } bbf_log_level;
typedef struct bbf_log_config {
    uint32_t abi, size;             /* abi = 1 */
    const char *dir;                /* NULL: stderr only */
    uint64_t max_file_bytes;        /* rotation threshold (0 = implementation default) */
    int max_files;                  /* rotated files kept (0 = implementation default) */
    int min_level;                  /* bbf_log_level */
} bbf_log_config;
BBF_API int bbf_log_open(const bbf_log_config *cfg, bbf_error *err);   /* G0: BBF_E_NOT_IMPLEMENTED */
BBF_API void bbf_log_close(void);
BBF_API void bbf_log(bbf_log_level lv, const char *domain, const char *fmt, ...) BBF_PRINTF(3, 4);   /* G0: stderr */
/* copies the last max_lines lines into buf; returns the count or a negative status */
BBF_API int bbf_log_tail(char *buf, size_t cap, int max_lines);

/* ------------------------------------------------------------------ versions (strict SemVer 2.0.0, v1.1.0 / F-08) */
/* Valid = canonical SemVer 2.0.0 only: MAJOR.MINOR.PATCH all present, no leading zeros in numeric identifiers (max 18
 * digits), no "v" prefix or whitespace, pre-release <= 63 bytes. "v1.2.3", "01.2.3", "1.2" are INVALID.
 * cmp: <0, 0, >0 by SemVer precedence (build metadata ignored). Total order: invalid < valid; two invalid strings
 * compare bytewise, so a non-canonical spelling never equals a canonical version. */
BBF_API int bbf_version_cmp(const char *a, const char *b);
BBF_API int bbf_version_valid(const char *v);
/* constraint grammar (PR #9): space-separated AND of clauses "OP VERSION" with OP in = == > >= < <= ^ ~, a bare
 * version means "=", "*" matches anything, "||" separates alternatives. Returns 1/0. The version argument must be
 * canonical. Clause operands may be partial ("1", "1.2" = 1.0.0, 1.2.0) but otherwise canonical; anything else fails
 * closed. */
BBF_API int bbf_version_satisfies(const char *version, const char *constraint);

/* ------------------------------------------------------------------ IDs and time */
BBF_API int bbf_uuid_v4(char out[37]);                   /* G0: BBF_E_NOT_IMPLEMENTED (needs platform RNG) */
BBF_API int bbf_uuid_is_canonical(const char *s);        /* 1 for lowercase 8-4-4-4-12 hex */
BBF_API double bbf_now(void);                            /* monotonic seconds */
BBF_API int64_t bbf_unix_ms(void);                       /* UTC wall clock, ms since epoch */

/* ------------------------------------------------------------------ locale */
typedef enum bbf_locale { BBF_LOCALE_EN = 0, BBF_LOCALE_FA = 1 } bbf_locale;
BBF_API const char *bbf_locale_tag(bbf_locale l);        /* "en", "fa" */
BBF_API int bbf_locale_is_rtl(bbf_locale l);

/* ------------------------------------------------------------------ build identity */
typedef struct bbf_build_info {
    uint32_t abi, size;             /* abi = 1 */
    const char *core_version;       /* BBF_CORE_VERSION */
    const char *contract_version;   /* BBF_CONTRACT_VERSION */
    uint32_t core_api;              /* BBF_CORE_API_VERSION */
    uint32_t module_abi;            /* BBF_MODULE_ABI */
    const char *source_sha;         /* git SHA injected by the build, "unknown" otherwise */
    const char *platform;           /* "windows-x64", "linux-x64", ... */
    const char *channel;            /* "engineering" in Phase 02 — never a release */
} bbf_build_info;
BBF_API const bbf_build_info *bbf_build(void);

BBF_EXTERN_C_END
#endif
