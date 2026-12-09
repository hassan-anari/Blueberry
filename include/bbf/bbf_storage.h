/* Blueberry local storage contract — workspace/brand scope, transactions, revisions, transactional outbox (F03).
 *
 * Interface owner: A-CORE (this header). Implementation owner: C-STORAGE (src/storage/). Contract v1.0.0.
 * Provenance: PR #9 include/bbf/bbf_project.h + bbf_sync.h @ e078bf7 — scope struct, optimistic revisions,
 * BEGIN IMMEDIATE outbox atomicity, operation states. This header is the minimal shared subset other roles compile
 * against; C extends it through PH02-CR requests. Domain entities beyond workspace/brand/content are Phase 03.
 * G0 status: all functions return BBF_E_NOT_IMPLEMENTED (seed stub in src/storage/, owned by C after G0 GO).
 *
 * Rules: one SQLite WAL database per workspace; only C opens databases (PH02-DEC-011). Every entity row carries
 * workspace_id + brand_id; every call takes a bbf_scope and refuses reads/writes outside it with BBF_E_FORBIDDEN
 * (including same-workspace cross-brand). Media stays outside the DB. Revisions are int64, strictly increasing per
 * entity; a mutation states base_rev and fails with BBF_E_CONFLICT when stale.
 * Thread: a bbf_store handle belongs to the thread that opened it ("owner"); jobs open their own handle.
 */
#ifndef BBF_STORAGE_H
#define BBF_STORAGE_H
#include "bbf_core.h"
BBF_EXTERN_C_BEGIN

#define BBF_STORAGE_SCHEMA_CONTRACT 1        /* schema contract generation (C owns migrations) */

typedef struct bbf_store bbf_store;
typedef struct bbf_scope { char workspace_id[37]; char brand_id[37]; } bbf_scope;

typedef struct bbf_store_config {
    uint32_t abi, size;        /* abi = 1 */
    const char *user_root;     /* BBF_ROOT_USER */
    const char *backups_root;  /* BBF_ROOT_BACKUPS (backup before migration) */
    const char *temp_root;     /* BBF_ROOT_TEMP */
} bbf_store_config;

/* workspace lifecycle */
BBF_API int bbf_store_create_workspace(const bbf_store_config *cfg, const char *name, char out_workspace_id[37], bbf_error *err);
/* open runs crash recovery and migrations (backup first); report via bbf_store_open_report */
BBF_API bbf_store *bbf_store_open(const bbf_store_config *cfg, const char *workspace_id, bbf_error *err);
BBF_API void bbf_store_close(bbf_store *s);
BBF_API int bbf_store_schema_version(bbf_store *s);
BBF_API const char *bbf_store_open_report(bbf_store *s);  /* borrowed */
/* owned: [ {"id","name","schema":N,"state":"ok"|"missing_database"|"unreadable"|"newer_schema"}, ... ]; read-only */
BBF_API char *bbf_store_list_workspaces_json(const bbf_store_config *cfg, bbf_error *err);

/* brands and scope */
BBF_API int bbf_brand_create(bbf_store *s, const char *name, const char *locale, char out_brand_id[37], bbf_error *err);
BBF_API int bbf_scope_for(bbf_store *s, const char *brand_id, bbf_scope *out, bbf_error *err);

/* transactions: BEGIN IMMEDIATE; nested calls use SAVEPOINTs */
BBF_API int bbf_tx_begin(bbf_store *s, bbf_error *err);
BBF_API int bbf_tx_commit(bbf_store *s, bbf_error *err);
BBF_API int bbf_tx_rollback(bbf_store *s);

/* canonical content item (the shared identity across modules) */
BBF_API int bbf_content_create(bbf_store *s, const bbf_scope *sc, const char *title, char out_id[37], int64_t *rev, bbf_error *err);
BBF_API char *bbf_content_get_json(bbf_store *s, const bbf_scope *sc, const char *content_id, bbf_error *err);  /* owned */
BBF_API int bbf_content_update(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t base_rev,
                               const char *patch_json, int64_t *new_rev, bbf_error *err);
BBF_API int bbf_content_delete(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t base_rev, bbf_error *err);

/* transactional outbox (states as PR #9 bbf_sync.h) */
#define BBF_OP_PENDING   "pending"
#define BBF_OP_IN_FLIGHT "in_flight"
#define BBF_OP_SUCCEEDED "succeeded"
#define BBF_OP_RETRY     "retry_wait"
#define BBF_OP_FAILED    "failed"
#define BBF_OP_UNKNOWN   "unknown"
#define BBF_OP_CONFLICT  "conflict"
#define BBF_OP_BLOCKED   "blocked"
/* joins the caller's transaction when one is open; otherwise its own */
BBF_API int bbf_outbox_enqueue(bbf_store *s, const bbf_scope *sc, const char *entity, const char *entity_id, int64_t entity_rev,
                               const char *kind, const char *payload_json, char out_op_id[37], bbf_error *err);
/* atomic local change + outbox record in one transaction (all or nothing) */
BBF_API int bbf_content_update_synced(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t base_rev,
                                      const char *patch_json, const char *op_kind, int64_t *new_rev, char out_op_id[37], bbf_error *err);
/* owned. Shape (F-18.1, v1.1.0 r3; JSON keys differ from bbf_outbox_op field names):
 * [ {"op":<op_id>,"seq","entity","entity_id","rev":<entity_rev>,"kind","key":<idempotency_key>,"state":BBF_OP_*,
 *    "attempts","last_error"|null,"remote_ref"|null,"acked_rev"|null}, ... ] ordered by seq; [] when empty.
 * Readers ignore unknown keys; absent optional values are null. */
BBF_API char *bbf_outbox_list_json(bbf_store *s, const bbf_scope *sc, bbf_error *err);

BBF_EXTERN_C_END
#endif
