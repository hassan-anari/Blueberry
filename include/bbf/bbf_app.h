/* Blueberry application composition root — the one place that wires core services, storage, packages and UI.
 * Used identically by the GUI entrypoint, the CLI and tests. Startup performs NO network access and installs nothing.
 *
 * Owner: A-CORE (src/app/). Contract v1.0.0; Phase 02 final composition (CR-003 r2 §6 wired, REQ-9; contracts/CR-004.md)
 * adds the size-gated config fields, BBF_SVC_UPDATE and the workspace / restore entry points below (additive).
 * Provenance: PR #9 include/bbf/bbf_app.h @ e078bf7 (single wiring point, offline startup report); settings moved to
 * bbf_settings.h; registry -> bbf_host.
 * Modes:
 *   probe    headless and no data_root (blueberry --status): read-only probes only. No data root is created, nothing
 *            is written, no recovery runs, the network stays denied. Services report the probe result.
 *   compose  a data_root is given, or the GUI runs: CR-003 r2 §6 in order (recovery, quarantine, registry binding,
 *            settings, storage config, package manager + storage binding, update manager, trust gate, host, UI).
 * It never claims a service is ready: every status is the step's real result.
 */
#ifndef BBF_APP_H
#define BBF_APP_H
#include "bbf_core.h"
#include <stddef.h>
BBF_EXTERN_C_BEGIN

typedef enum bbf_service {
    BBF_SVC_PLATFORM = 0, BBF_SVC_LOG, BBF_SVC_JOBS, BBF_SVC_HOST, BBF_SVC_STORAGE, BBF_SVC_SETTINGS,
    BBF_SVC_PACKAGES, BBF_SVC_UI, BBF_SVC_UPDATE /* REQ-9, additive */, BBF_SVC_COUNT
} bbf_service;

typedef struct bbf_app bbf_app;   /* opaque in Phase 02 (PR #9 exposed the struct) */

typedef struct bbf_app_config {
    uint32_t abi, size;           /* abi = 1; size >= BBF_APP_CONFIG_V1_SIZE; later fields read only when covered */
    const char *data_root;        /* NULL: portable flag / per-user default */
    int headless;                 /* 1: no window (CLI, tests) */
    int locale;                   /* bbf_locale, -1: from settings */
    /* ---- final composition (additive) */
    const char *launch_version;   /* "--bb-version <v>" from the launcher; NULL: started directly (no activation) */
    int trial;                    /* 1: "--bb-trial" (the launcher counted this attempt durably, D-08) */
    const char *app_root;         /* versions/ + activation.json; NULL: derived (launcher layout or <data>/app) */
} bbf_app_config;
#define BBF_APP_CONFIG_V1_SIZE ((uint32_t)offsetof(bbf_app_config, launch_version))   /* the v1.0.0 struct */

BBF_API bbf_app *bbf_app_init(const bbf_app_config *cfg, bbf_error *err);
BBF_API void bbf_app_shutdown(bbf_app *a);
BBF_API const char *bbf_app_service_name(int svc);
/* bbf_status of the service's initialisation */
BBF_API int bbf_app_service_status(bbf_app *a, int svc);
/* human-readable startup report (borrowed) */
BBF_API const char *bbf_app_startup_report(bbf_app *a);
/* GUI: runs the UI (B) */
BBF_API int bbf_app_run(bbf_app *a, bbf_error *err);

/* ---- final composition (additive). Main thread only; compose mode only (probe mode: BBF_E_STATE). */
/* 1 when this run is registry-quarantined (no registry binding, no package manager, no package pin), else 0 */
BBF_API int bbf_app_registry_quarantined(bbf_app *a);
/* the open workspace context the UI uses for pins. Opening replaces (closes) the current one; brand_id NULL: the
 * workspace's default brand (created once, named "Default", when it has none recorded). Pins of the UI are held by the
 * workspace itself (holder_kind "workspace", holder_id = workspace id): Phase 02 has no project entity.
 * The selection is persisted (setting "app.workspace") so the user's last workspace is known after a restart; it is
 * never opened by startup. After every open, pins are reconciled (bbf_pkg_reconcile_pins) and the report is kept. */
BBF_API int bbf_app_workspace_open(bbf_app *a, const char *workspace_id, const char *brand_id, bbf_error *err);
BBF_API int bbf_app_workspace_close(bbf_app *a);
/* the last reconcile report of the open workspace (borrowed, NULL when none) */
BBF_API const char *bbf_app_pin_report(bbf_app *a);
/* workspace restore/import: closes that workspace (UI quiesced first), bbf_store_restore, reopens it with the same
 * scope when it was open, then reconciles its pins. Never releases a pin. */
BBF_API int bbf_app_workspace_restore(bbf_app *a, const char *workspace_id, const char *backup_path, bbf_error *err);
/* exclusive packages.db restore (CR-003 §6 "Restore exclusivity"): UI package views quiesced -> update manager ->
 * host (native modules unloaded) -> package manager closed; bbf_pkg_registry_restore; then steps 3-5 reopened.
 * BBF_E_BUSY (nothing changed) while a UI operation or a job still runs. Refused in a quarantined run. */
BBF_API int bbf_app_registry_restore(bbf_app *a, const char *backup_path, bbf_error *err);

/* ---- v1.4 additive (PH03 CR-D1, N-13) */
/* The package diagnosis (bbf_pkg_diagnose_json) taken when the package manager failed to open in this run (borrowed,
 * valid until the next workspace/registry reopen or shutdown); "" when it opened or was BUSY. Thread: main. */
BBF_API const char *bbf_app_packages_diagnosis(bbf_app *a);
/* Read-only diagnosis of the default (or data_root) profile without composing any service: resolves the roots with
 * bbf_paths_resolve (creates nothing), no lock, no SQLite, no network. Owned JSON (bbf_free). blueberry --diagnose-packages */
BBF_API char *bbf_app_diagnose_packages(const char *data_root, bbf_error *err);
/* Explicit user-confirmed set-aside of the blocking registry (bbf_pkg_set_aside_registry) for the failed state of
 * this run: requires that no package manager is open (the run's failed open guarantees it), the confirmation string
 * of the diagnosis the user was shown, and then reopens packages, update manager and trust gate like a fresh registry.
 * Nothing in the set-aside registry is trusted or activated. *report_json owned. Thread: main. */
BBF_API int bbf_app_packages_set_aside(bbf_app *a, const char *confirmation, char **report_json, bbf_error *err);

/* ---- 1.4.0 additive (OD-9, P03-D-12): composition counterpart of bbf_pkg_set_aside_resume. Completes
 * (BBF_PKG_RESUME_COMPLETE) or rolls back (BBF_PKG_RESUME_ROLLBACK) an interrupted set-aside found by a FRESH diagnosis
 * (class interrupted_recovery): requires no open package manager, the confirmation of that fresh diagnosis (a token
 * that no longer matches is BBF_E_CONFLICT: re-diagnose; BBF_E_BUSY: another process holds the registry, retry then
 * re-diagnose; BBF_E_STATE: nothing to resume), then reopens packages, update manager and trust gate. Never deletes the
 * evidence; nothing is trusted or activated. *report_json owned. Thread: main. */
BBF_API int bbf_app_packages_resume(bbf_app *a, const char *confirmation, int action, char **report_json, bbf_error *err);

BBF_EXTERN_C_END
#endif
