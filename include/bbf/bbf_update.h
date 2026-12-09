/* Blueberry core update manager — public interface (PH02-CR-002 D-07, contract v1.2.0; v1.3.0 adds
 * bbf_update_resume_restore, PH02-CR-003 REQ D-10).
 *
 * Interface owner: A-CORE (this header). Implementation owner: D-PACKAGES (src/update/, derived from the reviewed
 * private interface src/update/bbu_update.h on phase02/packages @ bdfc901). Until D's implementation is integrated this
 * header has no implementation in the tree (like bbf_storage_ext.h); nothing in core calls it.
 *
 * Dependency boundaries (exact):
 *   - network: only bbf_net (bbf_net.h) — explicit authorization, URL policy, TLS, bounds; D adds no HTTP stack and
 *     never calls bbf_net_authorize itself (the UI does, on the user's "Check for updates" / "Download" action);
 *   - trust: the package manager's trust store (bbf_pkgmgr), key permission "update", signature domain
 *     "blueberry.core-update-manifest.v1"; production roots are EMPTY in Phase 02 (PH02-DEC-009), so every production
 *     update verification fails closed (BBF_E_UNTRUSTED);
 *   - files: bbf_file / bbf_write_file_atomic / bbf_path_is_local; staging writes only a NEW
 *     <app_root>/versions/<version>/ directory, never the running version's files;
 *   - activation: bbf_activation.h (Core) — apply calls bbf_activation_set_pending; the launcher's
 *     bbf_activation_select replaces D's bbu_boot_select; health_ok -> bbf_activation_confirm; health_failed ->
 *     bbf_activation_fail; recover_last_known_good -> bbf_activation_recover_previous. D restores its data backup when
 *     bbf_activation_read reports last_event ROLLED_BACK / RECOVERED for a version it backed up;
 *   - data backup/restore, job deferral, save: hooks below (C storage / B UI / A jobs supply them in the composition
 *     root).
 * Policy (D): stable channel only (allow_prerelease must be 0 in Phase 02 -> BBF_E_UNSUPPORTED), strict "vX.Y.Z" tags,
 * drafts ignored, highest compatible release newer than the running core and not previously failed; never checks at
 * startup by itself; downloads only after explicit user approval; rate-limit backoff persisted.
 * Thread: a bbf_update is used by one thread at a time (main, or one host job for check/download).
 */
#ifndef BBF_UPDATE_H
#define BBF_UPDATE_H
#include "bbf_core.h"
#include "bbf_module.h"   /* bbf_progress */
#include "bbf_pkg.h"      /* bbf_pkgmgr: trust store source */
BBF_EXTERN_C_BEGIN

typedef enum bbf_update_state {
    BBF_UPD_IDLE = 0, BBF_UPD_AVAILABLE = 1, BBF_UPD_STAGED = 2, BBF_UPD_PENDING_RESTART = 3, BBF_UPD_TRIAL = 4,
    BBF_UPD_UPDATED = 5, BBF_UPD_ROLLED_BACK = 6, BBF_UPD_FAILED = 7
} bbf_update_state;

typedef struct bbf_update bbf_update;

typedef struct bbf_update_hooks {
    uint32_t abi, size;             /* abi = 1 */
    void *user;
    int (*active_jobs)(void *user);                                   /* > 0: apply deferred (BBF_E_BUSY) */
    int (*save_work)(void *user, bbf_error *err);                     /* projects + durable jobs saved */
    int (*backup_data)(void *user, const char *from_ver, const char *to_ver, char *backup_id, size_t cap, bbf_error *err);
    int (*restore_data)(void *user, const char *backup_id, bbf_error *err);
    int (*version_in_use)(void *user, const char *version);           /* 1: a process of that version is running */
} bbf_update_hooks;

typedef struct bbf_update_config {
    uint32_t abi, size;             /* abi = 1 */
    const char *app_root;           /* versions/ + activation.json (bbf_activation.h) + D's update-state.json */
    const char *temp_root;
    const char *current_version;    /* running core, bbf_version_package_valid */
    const char *platform;           /* bbf_platform_tag() */
    uint32_t core_api;
    const char *releases_url;       /* GitHub REST "list releases" (public, no token); https only */
    int allow_prerelease;           /* must be 0 in Phase 02 */
    int64_t check_interval_ms;      /* 0: 24 h */
    int max_boot_attempts;          /* 0: BBF_ACTIVATION_DEFAULT_ATTEMPTS */
} bbf_update_config;

BBF_API const char *bbf_update_state_name(int state);
/* pm: trust store source (borrowed; must outlive the update manager). Opening never touches the network. */
BBF_API bbf_update *bbf_update_open(const bbf_update_config *cfg, const bbf_update_hooks *hooks, bbf_pkgmgr *pm,
                                    bbf_error *err);
BBF_API void bbf_update_close(bbf_update *u);
/* explicit or interval-gated check (force = user's "Check for updates"; still honours rate-limit backoff).
 * BBF_OK + *found; BBF_E_FORBIDDEN when network access is not authorized; BBF_E_BUSY when rate limited. */
BBF_API int bbf_update_check(bbf_update *u, int force, int *found, bbf_error *err);
/* user-approved download + verification (signed manifest: SHA-256 + size) + staging into versions/<v>/ */
BBF_API int bbf_update_download_and_stage(bbf_update *u, const bbf_progress *pr, bbf_error *err);
/* refuses while jobs are active (BBF_E_BUSY); saves work, backs up data, marks the staged version pending
 * (bbf_activation_set_pending). The caller then offers the restart (bbf_restart_via_launcher). */
BBF_API int bbf_update_apply(bbf_update *u, bbf_error *err);
BBF_API int bbf_update_postpone(bbf_update *u, int64_t until_ms);
/* called by the running version: a trial reports health once its startup checks passed / failed */
BBF_API int bbf_update_health_ok(bbf_update *u, bbf_error *err);
BBF_API int bbf_update_health_failed(bbf_update *u, const char *reason, bbf_error *err);
/* explicit last-known-good recovery (the only downgrade): previous version + its data backup */
BBF_API int bbf_update_recover_last_known_good(bbf_update *u, bbf_error *err);
/* v1.3.0 (PH02-CR-003, REQ D-10): resume a persisted restore plan (an updater rollback / last-known-good recovery
 * interrupted by a crash or by a package manager that had to stay open) WITHOUT a package manager handle. Static: call
 * at startup BEFORE bbf_pkg_open and before any bbf_store_open; no package manager or workspace handle may be open in any
 * process (else BBF_E_BUSY, nothing changed; storage's locks never wait). Steps, each atomic and idempotent and recorded
 * in D's update state as it completes: packages.db first (bbf_pkg_registry_restore semantics, including the
 * verify-required marker), then each workspace (hooks->restore_data). A crash between steps is resumed by repeating the
 * remaining steps. A rollback to a build whose storage predates the current packages.db schema (r2, CR3-01) always
 * includes the packages.db step, restoring the compatible pre-update registry (pre-migration backup) before the older
 * build may use it; a plan whose packages.db step cannot be completed leaves the registry quarantined, never shared
 * with the older build. *resumed = number of steps performed now (0 when no plan was pending). BBF_OK when no plan is pending
 * or it completed; on any failure the plan stays pending, the error is returned, and the composition root must not
 * open the package manager on that registry (fail closed: no package-backed capability, no native module). cfg is used
 * for the call only (app_root, temp_root, current_version); no network; trust is not needed (backups are local and
 * verified by storage). hooks may be NULL only when no workspace step is pending (else BBF_E_ARG). Stub configuration:
 * BBF_E_NOT_IMPLEMENTED with *resumed = 0 (a build without D's update manager cannot have persisted a plan). */
BBF_API int bbf_update_resume_restore(const bbf_update_config *cfg, const bbf_update_hooks *hooks, int *resumed,
                                      bbf_error *err);
BBF_API char *bbf_update_status_json(bbf_update *u);   /* owned (bbf_free); typed state for the settings page */
BBF_API int bbf_update_state_get(bbf_update *u);         /* bbf_update_state; BBF_E_ARG for NULL */
BBF_API const char *bbf_update_current(bbf_update *u);   /* borrowed */

BBF_EXTERN_C_END
#endif
