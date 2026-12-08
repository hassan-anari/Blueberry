/* D-PACKAGES core update manager (D03/D04) — PRIVATE interface (no public contract exists yet; REQ D-07 asks A for
 * a bbf_update.h contract). Owner: D-PACKAGES. Only src/update, src/packages and tests/packages include this.
 *
 * Model (controlled fixtures only in Phase 02; no publication, no live provider integration):
 *   check      : explicit or interval-gated (never at startup by itself) GitHub Releases metadata query through the
 *                injected transport; stable channel; drafts and pre-releases ignored; tag must be strict "vX.Y.Z";
 *                highest compatible release newer than the running core and not previously failed.
 *   verify     : the release asset "blueberry-update-<platform>.json" is a signed update manifest (domain
 *                "blueberry.core-update-manifest.v1", key permission "update"); its version must equal the tag; the
 *                payload is accepted only by SHA-256 + size from that manifest. Release metadata alone is never trust.
 *   stage      : user-approved download into <app_root>/versions/<version>/ (new directory; the running version's
 *                files are never written), inventory verified.
 *   apply      : refused (BBF_E_BUSY) while jobs are active; saves work and backs up data through hooks, then marks
 *                the staged version "pending". The process restart / launcher is A's (REQ D-08): BLOCKED on Windows
 *                evidence, so Phase 02 tests drive bbu_boot_select as the launcher would.
 *   boot       : bbu_boot_select picks pending (trial, attempt counted BEFORE launch), else current; a trial that
 *                exceeds max attempts or reports failure is rolled back to the retained known-good version and its
 *                data backup restored, and that version is never retried automatically (no retry loop).
 *   health     : bbu_health_ok promotes the trial to current and keeps the previous version as known-good.
 */
#ifndef BBU_UPDATE_H
#define BBU_UPDATE_H
#include "pkg_internal.h"

typedef enum bbu_state {
    BBU_IDLE = 0, BBU_AVAILABLE, BBU_STAGED, BBU_PENDING_RESTART, BBU_TRIAL, BBU_UPDATED, BBU_ROLLED_BACK, BBU_FAILED
} bbu_state;
const char *bbu_state_name(int s);

typedef struct bbu_hooks {
    void *user;
    int (*active_jobs)(void *user);                                   /* >0: apply deferred */
    int (*save_work)(void *user, bbf_error *err);                     /* projects + durable jobs saved */
    /* data backup before an incompatible migration (C storage backup/restore API; REQ D-03) */
    int (*backup_data)(void *user, const char *from_ver, const char *to_ver, char *backup_id, size_t cap, bbf_error *err);
    int (*restore_data)(void *user, const char *backup_id, bbf_error *err);
    int (*version_in_use)(void *user, const char *version);           /* loaded EXE/DLL of that version */
} bbu_hooks;

typedef struct bbu_config {
    const char *app_root;           /* versions/ + update-state.json */
    const char *temp_root;
    const char *current_version;    /* running core (strict SemVer) */
    const char *platform;           /* bbf_platform_tag() */
    uint32_t core_api;
    const char *releases_url;       /* GitHub REST "list releases" URL (public; no token, D03) */
    int allow_prerelease;           /* future opt-in; must be 0 in Phase 02 (BBF_E_UNSUPPORTED otherwise) */
    int64_t check_interval_ms;      /* 0: default 24 h */
    int max_boot_attempts;          /* 0: default 2 */
} bbu_config;

typedef struct bbu bbu;
bbu *bbu_open(const bbu_config *cfg, const bbu_hooks *hooks, const pkg_trust *trust, const bbf_transport *transport, bbf_error *err);
void bbu_close(bbu *u);
/* force = manual "Check for updates" (ignores interval, still honours rate-limit backoff). BBF_OK + *found */
int bbu_check(bbu *u, int force, int *found, bbf_error *err);
int bbu_download_and_stage(bbu *u, const bbf_progress *pr, bbf_error *err);
int bbu_apply(bbu *u, bbf_error *err);
int bbu_postpone(bbu *u, int64_t until_ms);
/* launcher side: which version directory to start; counts the trial attempt durably before returning it */
int bbu_boot_select(bbu *u, char *version, size_t cap, bbf_error *err);
int bbu_health_ok(bbu *u, bbf_error *err);
int bbu_health_failed(bbu *u, const char *reason, bbf_error *err);
/* explicit signed last-known-good recovery: back to the retained previous version (the only allowed downgrade) */
int bbu_recover_last_known_good(bbu *u, bbf_error *err);
/* retention: removes recorded version directories other than current, known-good, pending/staged and the running
 * one, and only those the in-use hook reports unused; without the hook nothing is removed (fail-closed) */
int bbu_gc(bbu *u, int *removed, bbf_error *err);
char *bbu_status_json(bbu *u);      /* owned; SET-05 typed state */
int bbu_state_get(bbu *u);
const char *bbu_current(bbu *u);

const pkg_trust *pkg_mgr_trust(bbf_pkgmgr *pm);
#endif
