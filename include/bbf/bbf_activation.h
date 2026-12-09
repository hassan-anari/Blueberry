/* Blueberry versioned activation, launcher and restart (PH02-CR-002 D-08, contract v1.2.0) — Core-owned mechanism.
 *
 * Interface + implementation owner: A-CORE (src/platform/bbf_activation.c, launcher src/app/launcher_main.c).
 * Policy owner: D-PACKAGES (src/update): WHEN a version becomes pending (after signed-manifest verification, staging,
 * job deferral, save and data backup), what a rollback restores (data backup), and what the user is told. D drives
 * this API through the public update interface (bbf_update.h); Core never downloads, verifies or chooses versions.
 *
 * Layout (all under app_root, which is local: bbf_path_is_local, no link at any level):
 *   app_root/<launcher>                 tiny Core launcher (blueberry-launcher[.exe] in Phase 02; product naming is a
 *                                       release decision)
 *   app_root/versions/<version>/        one immutable directory per installed core version (strict package SemVer,
 *                                       bbf_version_package_valid); its entry is BBF_ACTIVATION_ENTRY
 *   app_root/activation.json            activation record, written atomically (bbf_write_file_atomic) under an
 *                                       exclusive cross-process lock file app_root/activation.lock
 * Record: current (known-good running version), pending (trial candidate), previous (retained known-good for explicit
 * recovery), attempts / max_attempts of the pending trial, failed versions (never selected again automatically),
 * last event, rolled_back_from.
 *
 * Selection (launcher, bbf_activation_select): a pending version is started as a TRIAL only after its attempt counter
 * has been incremented durably; when attempts reached max_attempts, or its entry is missing / a link / not local, the
 * pending version is rolled back (recorded as failed, never retried automatically) and current is started. If current
 * is unusable, previous is restored (event RECOVERED). Nothing is ever deleted by Core.
 * Confirmation: the running trial reports health through D (bbf_update_health_ok -> bbf_activation_confirm); a failed
 * trial reports bbf_activation_fail. Malformed records fail closed (BBF_E_FORMAT, nothing launched).
 * Thread: any; every mutating call is serialised across processes by the lock file (BBF_E_BUSY after 5 s).
 */
#ifndef BBF_ACTIVATION_H
#define BBF_ACTIVATION_H
#include "bbf_core.h"
BBF_EXTERN_C_BEGIN

#if defined(_WIN32)
#define BBF_ACTIVATION_ENTRY "blueberry.exe"
#else
#define BBF_ACTIVATION_ENTRY "blueberry"
#endif
#define BBF_ACTIVATION_MAX_FAILED 8
#define BBF_ACTIVATION_DEFAULT_ATTEMPTS 2
#define BBF_ACTIVATION_MAX_ATTEMPTS 5

typedef enum bbf_activation_event {
    BBF_ACT_NONE = 0, BBF_ACT_INSTALLED = 1, BBF_ACT_PENDING = 2, BBF_ACT_TRIAL = 3, BBF_ACT_CONFIRMED = 4,
    BBF_ACT_ROLLED_BACK = 5, BBF_ACT_RECOVERED = 6
} bbf_activation_event;

typedef struct bbf_activation {
    uint32_t abi, size;             /* abi = 1 */
    char current[64], pending[64], previous[64], rolled_back_from[64];
    int attempts, max_attempts;
    int last_event;                 /* bbf_activation_event */
    int failed_count;
    char failed[BBF_ACTIVATION_MAX_FAILED][64];
    int64_t updated_ms;
} bbf_activation;

BBF_API const char *bbf_activation_event_name(int ev);
/* BBF_E_NOT_FOUND when no record exists */
BBF_API int bbf_activation_read(const char *app_root, bbf_activation *out, bbf_error *err);
/* first installation: creates the record with current = version (entry must be valid); same version again is BBF_OK,
 * another version when a record exists is BBF_E_CONFLICT */
BBF_API int bbf_activation_init(const char *app_root, const char *version, bbf_error *err);
/* D after a verified, staged, user-approved update: version must differ from current, not be failed (BBF_E_CONFLICT),
 * have a valid entry (BBF_E_NOT_FOUND / BBF_E_FORBIDDEN); another pending version -> BBF_E_STATE.
 * max_attempts 0 = BBF_ACTIVATION_DEFAULT_ATTEMPTS, else 1..BBF_ACTIVATION_MAX_ATTEMPTS */
BBF_API int bbf_activation_set_pending(const char *app_root, const char *version, int max_attempts, bbf_error *err);
/* launcher: chooses the version to start (see above); *trial = 1 for a pending trial */
BBF_API int bbf_activation_select(const char *app_root, char *version, size_t cap, int *trial, bbf_error *err);
/* running trial is healthy: current <- version, previous <- old current (idempotent once confirmed) */
BBF_API int bbf_activation_confirm(const char *app_root, const char *version, bbf_error *err);
/* running trial failed: rolled back now (recorded as failed) */
BBF_API int bbf_activation_fail(const char *app_root, const char *version, const char *reason, bbf_error *err);
/* explicit last-known-good recovery to previous (the only downgrade Core performs) */
BBF_API int bbf_activation_recover_previous(const char *app_root, bbf_error *err);
/* app_root/versions/<version>/BBF_ACTIVATION_ENTRY after validation (version, locality, no links, regular file) */
BBF_API int bbf_activation_entry_path(const char *app_root, const char *version, char *out, size_t cap, bbf_error *err);

/* processes (Windows: CreateProcessW, no handle inheritance, quoted arguments; POSIX: fork/execv).
 * wait_ms: 0 = do not wait (detached start), < 0 = wait without limit, > 0 = bounded wait (BBF_E_TIMEOUT; the child
 * keeps running). *exit_code is set when the child was waited for. exe must be an absolute local path, not a link. */
BBF_API int bbf_process_spawn(const char *exe, const char *const *args, int nargs, int wait_ms, int *exit_code,
                              bbf_error *err);
BBF_API uint32_t bbf_process_id(void);
/* waits for another process to exit: BBF_OK (exited or not running), BBF_E_TIMEOUT */
BBF_API int bbf_process_wait_exit(uint32_t pid, int timeout_ms);
/* restart: starts the launcher with "--wait-pid <this pid>" plus args, detached. The caller then exits normally; the
 * launcher waits (bounded, 60 s) for it to exit before selecting and starting a version. */
BBF_API int bbf_restart_via_launcher(const char *launcher_path, const char *const *args, int nargs, bbf_error *err);

BBF_EXTERN_C_END
#endif
