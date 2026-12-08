/* Blueberry storage extension — outbox lifecycle, external assets, package pins, approvals/references, workspace
 * settings, backup/restore/migration rollback. Contract v1.1.0 (PH02-CR-001, additive; pending independent E review).
 *
 * Interface owner: A-CORE. Implementation owner: C-STORAGE (src/storage/). Consumers: D (pins, GC guard,
 * backup/rollback for the updater), B (content lists, settings), future feature phases (references).
 * Provenance: proposed by C as src/storage/bb_storage_ext.h @ phase02/storage a425f98 (CR-C-01). A review changes:
 * public names use the bbf_ prefix (C maps its bb_ functions 1:1, see docs/development/phase02/contracts/CR-001.md);
 * test hooks (bb_stg_test_*, raw sqlite3* access, latest-schema probe) stay storage-private and are NOT part of the
 * contract; struct headers per bbf_contract.h.
 * Conventions (bbf_contract.h): UTF-8, int bbf_status, owned char* released with bbf_free, thread "owner" per
 * bbf_store handle, UTC int64 milliseconds, canonical lowercase UUID ids (char[37]).
 *
 * Scope rule: every function taking a bbf_scope refuses rows outside workspace_id AND brand_id with BBF_E_FORBIDDEN
 * (or BBF_E_NOT_FOUND where existence itself must not leak). There is no global/ambient scope.
 * Adoption (CR-001): C provides these symbols in both of its configurations — the real store, and the stub
 * configuration where every function returns BBF_E_NOT_IMPLEMENTED (owned pointers: NULL + err). Until C adopts the
 * revision no other workstream may call them.
 */
#ifndef BBF_STORAGE_EXT_H
#define BBF_STORAGE_EXT_H
#include "bbf_storage.h"
BBF_EXTERN_C_BEGIN

/* ---------------------------------------------------------------- handle configuration (thread: owner) */
BBF_API int bbf_store_set_busy_timeout(bbf_store *s, int ms);          /* bounded lock wait, 0..60000 ms */
/* cooperative cancel: while *flag != 0 running statements stop with BBF_CANCELLED (transaction rolled back).
 * NULL clears. The flag must outlive its registration (e.g. bbf_job_cancel_flag of the job using the handle). */
BBF_API int bbf_store_set_cancel(bbf_store *s, volatile int *flag);
BBF_API const char *bbf_store_id(bbf_store *s);                        /* borrowed, valid until close */
BBF_API const char *bbf_store_db_path(bbf_store *s);                   /* borrowed, diagnostics only */
BBF_API int bbf_store_integrity(bbf_store *s, char *out, size_t cap);  /* BBF_OK when the integrity check is "ok" */
BBF_API int bbf_store_tx_depth(bbf_store *s);                          /* explicit transaction depth (>= 0) */

/* ---------------------------------------------------------------- content revisions and approvals (scoped) */
BBF_API char *bbf_content_list_json(bbf_store *s, const bbf_scope *sc, int include_deleted, bbf_error *err);
BBF_API char *bbf_content_revisions_json(bbf_store *s, const bbf_scope *sc, const char *content_id, bbf_error *err);
/* approval bound to one exact revision (provenance primitive, not a publishing workflow) */
BBF_API int bbf_approval_grant(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t content_rev,
                               const char *approver, char out_id[37], bbf_error *err);
BBF_API int bbf_approval_revoke(bbf_store *s, const bbf_scope *sc, const char *approval_id, bbf_error *err);
/* BBF_OK when unrevoked AND bound to the content's current head revision; BBF_E_CONFLICT when stale */
BBF_API int bbf_approval_check(bbf_store *s, const bbf_scope *sc, const char *approval_id, bbf_error *err);
/* typed reference from a content revision to a transcript/template/export/publication/asset record */
BBF_API int bbf_content_ref_add(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t content_rev,
                                const char *ref_kind, const char *ref_id, int64_t ref_rev, char out_id[37],
                                bbf_error *err);

/* ---------------------------------------------------------------- outbox lifecycle (scoped). No live network sync in
 * Phase 02 (TB-009 is Phase 03); remote effects are exercised only by test adapters. */
typedef struct bbf_outbox_op {
    uint32_t abi, size;              /* abi = 1 */
    char op_id[37];
    char entity[32];
    char entity_id[37];
    int64_t entity_rev;
    char kind[64];
    char idempotency_key[192];
    int attempts;
    int64_t seq;                     /* durable FIFO order */
} bbf_outbox_op;
typedef enum bbf_outbox_outcome {
    BBF_OUTBOX_RETRY = 1,            /* transient failure BEFORE any remote effect; retry at retry_at_ms */
    BBF_OUTBOX_FAILED = 2,           /* permanent rejection; needs the user */
    BBF_OUTBOX_UNKNOWN = 3,          /* effect may have happened: reconcile, never blind retry */
    BBF_OUTBOX_BLOCKED = 4           /* approval / policy / offline-only capability */
} bbf_outbox_outcome;
/* Claims the oldest sendable op (pending, or retry due at now_ms) whose entity has no earlier op still open
 * (in flight / unknown / conflict / blocked); durably marked in flight BEFORE returning. BBF_E_NOT_FOUND: none. */
BBF_API int bbf_outbox_claim(bbf_store *s, const bbf_scope *sc, int64_t now_ms, bbf_outbox_op *out, bbf_error *err);
/* exact acknowledgement: acked_rev must equal the op's entity_rev, else BBF_E_CONFLICT and nothing changes */
BBF_API int bbf_outbox_ack(bbf_store *s, const bbf_scope *sc, const char *op_id, int64_t acked_rev,
                           const char *remote_ref, bbf_error *err);
BBF_API int bbf_outbox_fail(bbf_store *s, const bbf_scope *sc, const char *op_id, int outcome /* bbf_outbox_outcome */,
                            const char *reason, int64_t retry_at_ms, bbf_error *err);
/* explicit typed conflict: op -> conflict, a conflict row is recorded; local data is never overwritten */
BBF_API int bbf_outbox_conflict(bbf_store *s, const bbf_scope *sc, const char *op_id, int64_t remote_rev,
                                const char *detail, char out_conflict_id[37], bbf_error *err);
/* unknown -> succeeded (remote applied it) or pending (proven not applied) */
BBF_API int bbf_outbox_reconcile(bbf_store *s, const bbf_scope *sc, const char *op_id, int remote_applied,
                                 const char *remote_ref, bbf_error *err);
BBF_API char *bbf_outbox_get_json(bbf_store *s, const bbf_scope *sc, const char *op_id, bbf_error *err);

/* ---------------------------------------------------------------- external asset registry (media stays outside the
 * database; user files are never deleted, moved or modified by storage) */
#define BBF_ASSET_OK       "ok"
#define BBF_ASSET_STALE    "stale"     /* size/mtime differ; content not yet re-verified */
#define BBF_ASSET_MISSING  "missing"
#define BBF_ASSET_MISMATCH "mismatch"  /* re-hashed: SHA-256 differs from the recorded fingerprint */
BBF_API int bbf_asset_register(bbf_store *s, const bbf_scope *sc, const char *content_id /* may be NULL */,
                               const char *kind, const char *path, char out_id[37], bbf_error *err);
/* deep = 0: stat only (ok|stale|missing); deep = 1: also re-hash (ok|mismatch|missing). Result is persisted. */
BBF_API int bbf_asset_check(bbf_store *s, const bbf_scope *sc, const char *asset_id, int deep, char out_status[16],
                            bbf_error *err);
/* relink after checksum verification; a changed checksum is BBF_E_VERIFY unless accept_changed = 1 (new fingerprint
 * recorded with history). The old file is never touched. Paths are subject to bbf_net_url_policy (no UNC/mapped). */
BBF_API int bbf_asset_relink(bbf_store *s, const bbf_scope *sc, const char *asset_id, const char *new_path,
                             int accept_changed, bbf_error *err);
BBF_API char *bbf_asset_get_json(bbf_store *s, const bbf_scope *sc, const char *asset_id, bbf_error *err);

/* ---------------------------------------------------------------- package-version pins (D: GC guard) */
BBF_API int bbf_pin_add(bbf_store *s, const bbf_scope *sc, const char *holder_kind, const char *holder_id,
                        const char *package_id, const char *version /* canonical SemVer */, char out_pin_id[37],
                        bbf_error *err);
BBF_API int bbf_pin_release(bbf_store *s, const bbf_scope *sc, const char *pin_id, bbf_error *err);
BBF_API char *bbf_pin_list_json(bbf_store *s, const bbf_scope *sc, bbf_error *err);
/* across ALL workspaces under cfg->user_root: *count = unreleased pins of package_id@version. Any unreadable
 * workspace makes the answer an error (fail-closed: the caller must not collect). */
BBF_API int bbf_store_package_referenced(const bbf_store_config *cfg, const char *package_id, const char *version,
                                         int *count, bbf_error *err);

/* ---------------------------------------------------------------- workspace-scope settings (app scope: bbf_settings.h) */
BBF_API char *bbf_ws_setting_get(bbf_store *s, const char *key, const char *def);   /* owned; def copied when unset */
BBF_API int bbf_ws_setting_set(bbf_store *s, const char *key, const char *value, bbf_error *err);

/* ---------------------------------------------------------------- backup / restore / migration rollback (D's updater) */
BBF_API int bbf_store_backup(bbf_store *s, const char *dest_path /* must not exist */, bbf_error *err);
/* replaces the workspace database with a verified backup: BBF_E_BUSY while any handle to it is open in this process,
 * BBF_E_VERIFY for a failed integrity check or another workspace's backup, BBF_E_INCOMPATIBLE for a newer schema.
 * The replaced database is kept as a backup. */
BBF_API int bbf_store_restore(const bbf_store_config *cfg, const char *workspace_id, const char *backup_path,
                              bbf_error *err);
/* {"current":N,"target":M,"reversible":bool,"steps":[...],"backup":"<newest pre-migration backup or empty>"} */
BBF_API char *bbf_store_rollback_plan_json(const bbf_store_config *cfg, const char *workspace_id, int target_version,
                                           bbf_error *err);
/* downgrade only when every step above target is reversible (takes its own backup first); else BBF_E_UNSUPPORTED */
BBF_API int bbf_store_downgrade(const bbf_store_config *cfg, const char *workspace_id, int target_version,
                                bbf_error *err);

BBF_EXTERN_C_END
#endif
