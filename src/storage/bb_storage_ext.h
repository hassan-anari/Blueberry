/* C-STORAGE extended storage API — storage-private, NOT part of the shared contract (include/bbf/ is A-owned).
 *
 * Status: PROPOSED for a contract revision through A (PH02-CR request recorded in the C-STORAGE handoff). Until A
 * publishes it under include/bbf/, other roles must not include this header; it exists so C's primitives and tests
 * are real and reviewable now. Conventions follow bbf_contract.h (UTF-8, int status, owned char* via bbf_free,
 * thread "owner" per bbf_store handle, UTC int64 ms timestamps, canonical lowercase UUID ids).
 *
 * Scope rule: every function taking a bbf_scope refuses rows outside workspace_id AND brand_id with BBF_E_FORBIDDEN
 * (or BBF_E_NOT_FOUND where existence itself must not leak). There is no global/ambient scope.
 */
#ifndef BB_STORAGE_EXT_H
#define BB_STORAGE_EXT_H
#include "bbf/bbf_storage.h"
BBF_EXTERN_C_BEGIN

/* ---------------------------------------------------------------- handle configuration (thread: owner) */
BBF_API int bb_store_set_busy_timeout(bbf_store *s, int ms);       /* bounded lock wait; 0..60000 */
/* cooperative cancel: while *flag != 0 running statements stop with BBF_CANCELLED (tx rolled back). NULL clears. */
BBF_API int bb_store_set_cancel(bbf_store *s, volatile int *flag);
BBF_API const char *bb_store_id(bbf_store *s);                      /* borrowed */
BBF_API const char *bb_store_db_path(bbf_store *s);                 /* borrowed */
BBF_API int bb_store_integrity(bbf_store *s, char *out, size_t cap); /* PRAGMA integrity_check; BBF_OK when "ok" */
BBF_API int bb_store_in_tx(bbf_store *s);                           /* explicit transaction depth */

/* ---------------------------------------------------------------- content revisions (scoped) */
BBF_API char *bb_content_list_json(bbf_store *s, const bbf_scope *sc, int include_deleted, bbf_error *err);
BBF_API char *bb_content_revisions_json(bbf_store *s, const bbf_scope *sc, const char *content_id, bbf_error *err);
/* exact-revision approval primitive (provenance; not a publishing workflow) */
BBF_API int bb_approval_grant(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t content_rev,
                              const char *approver, char out_id[37], bbf_error *err);
BBF_API int bb_approval_revoke(bbf_store *s, const bbf_scope *sc, const char *approval_id, bbf_error *err);
/* BBF_OK when the approval is unrevoked AND bound to the content's current head revision; BBF_E_CONFLICT if stale */
BBF_API int bb_approval_check(bbf_store *s, const bbf_scope *sc, const char *approval_id, bbf_error *err);
/* typed reference from a content revision to a transcript/template/export/publication/asset record (extension point) */
BBF_API int bb_content_ref_add(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t content_rev,
                               const char *ref_kind, const char *ref_id, int64_t ref_rev, char out_id[37], bbf_error *err);

/* ---------------------------------------------------------------- outbox lifecycle (scoped). Network sync is NOT live in
 * Phase 02: the remote side is exercised only through a deterministic fake adapter in tests/storage. */
typedef struct bb_outbox_op {
    uint32_t abi, size;              /* abi = 1 */
    char op_id[37];
    char entity[32];
    char entity_id[37];
    int64_t entity_rev;
    char kind[64];
    char idempotency_key[192];
    int attempts;
    int64_t seq;                     /* durable FIFO order */
} bb_outbox_op;
/* Claims the oldest sendable op (pending, or retry_wait due at now_ms) whose entity has no earlier op still open
 * (in_flight/unknown/conflict/blocked). The op is durably marked in_flight BEFORE this returns. BBF_E_NOT_FOUND when
 * nothing is sendable. */
BBF_API int bb_outbox_claim(bbf_store *s, const bbf_scope *sc, int64_t now_ms, bb_outbox_op *out, bbf_error *err);
/* Exact acknowledgement: acked_rev must equal the op's entity_rev, otherwise BBF_E_CONFLICT and nothing changes. */
BBF_API int bb_outbox_ack(bbf_store *s, const bbf_scope *sc, const char *op_id, int64_t acked_rev, const char *remote_ref,
                          bbf_error *err);
typedef enum bb_outbox_outcome {
    BB_OUT_RETRY = 1,                /* transient failure BEFORE any remote effect; retry at retry_at_ms */
    BB_OUT_FAILED = 2,               /* permanent rejection; needs the user */
    BB_OUT_UNKNOWN = 3,              /* effect may have happened: reconcile, never blind retry */
    BB_OUT_BLOCKED = 4               /* approval/policy/offline-only capability */
} bb_outbox_outcome;
BBF_API int bb_outbox_fail(bbf_store *s, const bbf_scope *sc, const char *op_id, int outcome, const char *reason,
                           int64_t retry_at_ms, bbf_error *err);
/* Explicit typed conflict: op -> conflict, a conflict row is recorded; local data is never overwritten. */
BBF_API int bb_outbox_conflict(bbf_store *s, const bbf_scope *sc, const char *op_id, int64_t remote_rev,
                               const char *detail, char out_conflict_id[37], bbf_error *err);
/* unknown -> succeeded (remote had applied it) or pending (proven not applied) */
BBF_API int bb_outbox_reconcile(bbf_store *s, const bbf_scope *sc, const char *op_id, int remote_applied,
                                const char *remote_ref, bbf_error *err);
BBF_API char *bb_outbox_get_json(bbf_store *s, const bbf_scope *sc, const char *op_id, bbf_error *err);

/* ---------------------------------------------------------------- external asset registry (media stays outside the DB;
 * user files are never deleted, moved or modified by storage) */
#define BB_ASSET_OK       "ok"
#define BB_ASSET_STALE    "stale"     /* size/mtime differ from the record; content not yet re-verified */
#define BB_ASSET_MISSING  "missing"   /* path does not exist */
#define BB_ASSET_MISMATCH "mismatch"  /* re-hashed: SHA-256 differs from the recorded fingerprint */
BBF_API int bb_asset_register(bbf_store *s, const bbf_scope *sc, const char *content_id /* NULL allowed */,
                              const char *kind, const char *path, char out_id[37], bbf_error *err);
/* deep=0: stat only (ok|stale|missing); deep=1: also re-hash (ok|mismatch|missing). Status is persisted. */
BBF_API int bb_asset_check(bbf_store *s, const bbf_scope *sc, const char *asset_id, int deep, char out_status[16],
                           bbf_error *err);
/* Relink to new_path after checksum verification. A different checksum is refused with BBF_E_VERIFY unless
 * accept_changed=1 (then recorded as a new fingerprint with history). The old file is never touched. */
BBF_API int bb_asset_relink(bbf_store *s, const bbf_scope *sc, const char *asset_id, const char *new_path,
                            int accept_changed, bbf_error *err);
BBF_API char *bb_asset_get_json(bbf_store *s, const bbf_scope *sc, const char *asset_id, bbf_error *err);

/* ---------------------------------------------------------------- package-version pins (D consumes through this API;
 * referenced versions must not be garbage-collected) */
BBF_API int bb_pin_add(bbf_store *s, const bbf_scope *sc, const char *holder_kind, const char *holder_id,
                       const char *package_id, const char *version, char out_pin_id[37], bbf_error *err);
BBF_API int bb_pin_release(bbf_store *s, const bbf_scope *sc, const char *pin_id, bbf_error *err);
BBF_API char *bb_pin_list_json(bbf_store *s, const bbf_scope *sc, bbf_error *err);
/* GC guard across ALL workspaces under cfg->user_root: *count = unreleased pins of package_id@version. Any workspace
 * that cannot be read makes the answer BBF_E_DB/BBF_E_INCOMPATIBLE (fail-closed: caller must not collect). */
BBF_API int bb_store_package_referenced(const bbf_store_config *cfg, const char *package_id, const char *version,
                                        int *count, bbf_error *err);

/* ---------------------------------------------------------------- workspace-scope settings (app scope: bbf_settings.h) */
BBF_API char *bb_ws_setting_get(bbf_store *s, const char *key, const char *def);   /* owned */
BBF_API int bb_ws_setting_set(bbf_store *s, const char *key, const char *value, bbf_error *err);

/* ---------------------------------------------------------------- backup / restore / migration rollback (D's updater) */
/* consistent online snapshot (SQLite backup API) to dest_path (must not exist) */
BBF_API int bb_store_backup(bbf_store *s, const char *dest_path, bbf_error *err);
/* Replace the workspace database with a verified backup. Refused with BBF_E_BUSY while any handle to the workspace is
 * open in this process; BBF_E_VERIFY when the backup fails integrity or belongs to another workspace;
 * BBF_E_INCOMPATIBLE when its schema is newer than this build. The replaced database is kept as a backup. */
BBF_API int bb_store_restore(const bbf_store_config *cfg, const char *workspace_id, const char *backup_path, bbf_error *err);
/* {"current":N,"target":M,"reversible":bool,"steps":[...],"backup":"<newest pre-migration backup or empty>"} */
BBF_API char *bb_store_rollback_plan_json(const bbf_store_config *cfg, const char *workspace_id, int target_version,
                                          bbf_error *err);
/* Schema downgrade for updater rollback: only when every step above target is reversible; otherwise
 * BBF_E_UNSUPPORTED (use bb_store_restore with the pre-migration backup). Takes its own backup first. */
BBF_API int bb_store_downgrade(const bbf_store_config *cfg, const char *workspace_id, int target_version, bbf_error *err);

/* ---------------------------------------------------------------- test hooks (tests/storage only; inert by default) */
BBF_API void bb_stg_test_set_target_schema(int version);   /* 0 = latest */
BBF_API void bb_stg_test_set_vfs(const char *vfs_name);     /* NULL = default VFS */
BBF_API void *bb_stg_test_sqlite(bbf_store *s);
BBF_API void bb_stg_test_fail_writes(int n);              /* next n file writes report disk full (partial temp left) */             /* raw sqlite3* for negative tests */
BBF_API int bb_stg_latest_schema(void);

BBF_EXTERN_C_END
#endif
