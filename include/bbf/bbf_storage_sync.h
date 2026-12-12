/* Blueberry storage sync API — native contract 1.4.0, owner decision OD-1 (S-1) + OD-4 (S-4) (P03-D-22, P03-D-13).
 *
 * Owner: A-CORE (header, published with the 1.4.0 adoption); implementation and stubs: C-STORAGE (src/storage).
 * Normative text: CR-C-P03-01 §1 and the function comments of src/storage/bb_storage_sync.h; every bbf_<x> below is the
 * 1:1 rename of the storage-private bb_<x> with identical behaviour, argument order and status codes.
 *
 * Conventions (bbf_contract.h): UTF-8; int bbf_status; every returned char* is owned (bbf_free) and NULL on failure with
 * err set; err may be NULL; out-parameters (out_id, out_op_id, out_state, *purged, *applied, *fell_back, the size-gated
 * structs within their size) are cleared on EVERY path, failure included. Thread: the bbf_store owner thread; several
 * threads on separate handles of one workspace are safe (WAL, BEGIN IMMEDIATE, busy timeout). No network: storage builds
 * and consumes contracts/v1 bodies, the transport (bbf_api) sends them.
 *
 * Scope (CR-C-P03-01 §1.3, schema >= 6): brand scope = that brand's rows plus the workspace entity's rows; workspace
 * scope = bbf_scope with brand_id "" — accepted only by the sync/outbox/conflict functions and bbf_workspace_rename,
 * every other brand-data API answers it with BBF_E_ARG.
 *
 * Not in this header by owner decision: deletion markers / whole-workspace deletion (OD-5 deferred), bbf_brand_rename
 * (OD-7: brand listing is bbf_brand_list_json only). The F-1 obsolete classification keeps its interim form
 * (blocked + reason "obsoleted_by_resolution") until the coordinated OD-2 amendment (integration/OD2_F1_DELTA.md). */
#ifndef BBF_STORAGE_SYNC_H
#define BBF_STORAGE_SYNC_H
#include "bbf/bbf_storage_ext.h"
#include <stddef.h>
BBF_EXTERN_C_BEGIN

#define BBF_STORAGE_SCHEMA_SYNC  5
#define BBF_STORAGE_SCHEMA_SCOPE 6
#define BBF_STORAGE_SYNC_ABI 1

/* size-gated (bbf_contract.h): abi = 1, size = sizeof as compiled by the caller. Storage writes only fields wholly within
 * size; abi != 1 or size < the v1 layout is BBF_E_ARG and nothing is written. NULL = "not wanted". */
typedef struct bbf_rev_ref { uint32_t abi, size; int64_t rev; char sha256[65]; } bbf_rev_ref;
typedef struct bbf_pull_stats { uint32_t abi, size; int applied, unchanged, cached, quarantined; } bbf_pull_stats;
#define BBF_REV_REF_V1_SIZE ((uint32_t)sizeof(bbf_rev_ref))
#define BBF_PULL_STATS_V1_SIZE ((uint32_t)sizeof(bbf_pull_stats))

/* ---- entities (common.v1 EntityKind; data = domain.v1 <Kind>Data kept verbatim; sha256 = SHA-256(JCS(data))) */
BBF_API int   bbf_entity_create(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const char *data_json,
                                char out_id[37], bbf_rev_ref *out, char out_op_id[37], bbf_error *err);
BBF_API int   bbf_entity_update(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev,
                                const char *base_sha256, const char *data_json, bbf_rev_ref *out, char out_op_id[37], bbf_error *err);
BBF_API int   bbf_entity_delete(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev,
                                const char *base_sha256, char out_op_id[37], bbf_error *err);
BBF_API char *bbf_entity_get_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err);
BBF_API char *bbf_entity_list_json(bbf_store *s, const bbf_scope *sc, const char *kind, int include_deleted, bbf_error *err);
BBF_API char *bbf_entity_history_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err);

/* ---- autosave */
BBF_API int   bbf_autosave_save(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev,
                                const char *base_sha256, const char *data_json, bbf_error *err);
BBF_API int   bbf_autosave_commit(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_rev_ref *out,
                                  char out_op_id[37], bbf_error *err);
BBF_API int   bbf_autosave_discard(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err);
BBF_API char *bbf_autosave_list_json(bbf_store *s, const bbf_scope *sc, bbf_error *err);

/* ---- workspace / brand lifecycle and selection */
BBF_API int   bbf_workspace_rename(bbf_store *s, const bbf_scope *sc, int64_t base_rev, const char *name, bbf_rev_ref *out,
                                   char out_op_id[37], bbf_error *err);
BBF_API int   bbf_workspace_set_archived(bbf_store *s, int archived, bbf_error *err);
BBF_API int   bbf_brand_set_archived(bbf_store *s, const bbf_scope *sc, int archived, bbf_rev_ref *out, char out_op_id[37],
                                     bbf_error *err);
BBF_API char *bbf_brand_list_json(bbf_store *s, bbf_error *err);
BBF_API int   bbf_selection_set(const bbf_store_config *cfg, const char *workspace_id, const char *brand_id, bbf_error *err);
BBF_API int   bbf_selection_restore(const bbf_store_config *cfg, char out_workspace_id[37], char out_brand_id[37], int *fell_back,
                                    bbf_error *err);

/* ---- sync metadata and account separation */
BBF_API char *bbf_sync_state_json(bbf_store *s, bbf_error *err);
BBF_API int   bbf_sync_link(bbf_store *s, const char *account_id, const char *tenant_id, const char *device_id, bbf_error *err);
BBF_API int   bbf_sync_pause(bbf_store *s, const char *reason, bbf_error *err);
BBF_API int   bbf_sync_resume(bbf_store *s, const char *account_id, bbf_error *err);
BBF_API int   bbf_sync_account_check(bbf_store *s, const char *account_id, bbf_error *err);
BBF_API int   bbf_sync_logout(bbf_store *s, bbf_error *err);

/* ---- push, exact ACK, reconcile, conflicts */
BBF_API char *bbf_sync_push_begin(bbf_store *s, const bbf_scope *sc, int64_t now_ms, int max_ops, bbf_error *err);
BBF_API int   bbf_sync_push_result(bbf_store *s, const bbf_scope *sc, const char *op_id, const char *result_json, int64_t now_ms,
                                   int64_t retry_at_ms, char out_state[16], bbf_error *err);
BBF_API int   bbf_outbox_ack_exact(bbf_store *s, const bbf_scope *sc, const char *op_id, int64_t acked_rev, const char *acked_sha256,
                                   int64_t server_seq, bbf_error *err);
BBF_API char *bbf_sync_reconcile_request(bbf_store *s, const bbf_scope *sc, bbf_error *err);
BBF_API int   bbf_sync_reconcile_result(bbf_store *s, const bbf_scope *sc, const char *op_id, const char *result_json,
                                        char out_state[16], bbf_error *err);
BBF_API char *bbf_conflict_list_json(bbf_store *s, const bbf_scope *sc, int include_resolved, bbf_error *err);
BBF_API int   bbf_conflict_resolve(bbf_store *s, const bbf_scope *sc, const char *conflict_id, const char *resolution,
                                   const char *data_json, bbf_rev_ref *out, char out_op_id[37], bbf_error *err);
BBF_API int   bbf_sync_cache_entity(bbf_store *s, const char *entity_json, bbf_error *err);
BBF_API int   bbf_outbox_unblock(bbf_store *s, const bbf_scope *sc, const char *op_id, bbf_error *err);

/* ---- pull, snapshot, quarantine */
BBF_API int   bbf_sync_apply_changes(bbf_store *s, const char *page_json, bbf_pull_stats *out, bbf_error *err);
BBF_API int   bbf_sync_snapshot_begin(bbf_store *s, bbf_error *err);
BBF_API int   bbf_sync_apply_snapshot_page(bbf_store *s, const char *page_json, bbf_pull_stats *out, bbf_error *err);
BBF_API int   bbf_sync_snapshot_finish(bbf_store *s, int64_t watermark, const char *cursor, bbf_error *err);
BBF_API int   bbf_sync_quarantine_retry(bbf_store *s, int *applied, bbf_error *err);
BBF_API char *bbf_sync_quarantine_list_json(bbf_store *s, bbf_error *err);

/* ---- retention (O-2) */
BBF_API int   bbf_purge_tombstoned_payloads(bbf_store *s, int64_t cutoff_ms, int *purged, bbf_error *err);

/* ---- OD-4 (S-4): approvals bound to an exact entity RevisionRef (schema >= 6; brand scope; content_item).
 * grant_ref: approves exactly the revision the caller displayed. ref->rev AND ref->sha256 must equal the content's
 * CURRENT entity head; anything else (an older revision, the same number with another digest, a tombstone, a purged
 * payload) is refused — BBF_E_CONFLICT (not the head) / BBF_E_STATE (deleted or purged) — and nothing is written. The
 * binding is frozen with the approval (approval_binding, immutable).
 * check_ref: BBF_OK only when the approval is unrevoked, bound to a RevisionRef, and that ref equals the content's current
 * entity head exactly (rev and sha256); BBF_E_CONFLICT when the head is another revision; BBF_E_STATE when revoked,
 * purged or when the approval has no RevisionRef binding. An approval without a RevisionRef binding (granted before
 * schema 6, the unbound legacy case) never passes this check. A counter grant made through bbf_approval_grant on
 * schema >= 6 is bound by the schema to that revision's exact entity RevisionRef: it passes only while that ref is the
 * head and goes stale exactly like a grant_ref approval (F-INT-05; identity stays exact, so this is not a bypass).
 * out_bound (may be NULL, size-gated) receives the bound ref whenever the approval exists, else is cleared. */
BBF_API int   bbf_approval_grant_ref(bbf_store *s, const bbf_scope *sc, const char *content_id, const bbf_rev_ref *ref,
                                     const char *approver, char out_id[37], bbf_error *err);
BBF_API int   bbf_approval_check_ref(bbf_store *s, const bbf_scope *sc, const char *approval_id, bbf_rev_ref *out_bound,
                                     bbf_error *err);

BBF_EXTERN_C_END
#endif
