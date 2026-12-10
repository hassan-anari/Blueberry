/* C-STORAGE Phase 03 storage API: revisioned domain entities, workspace/brand lifecycle and selection, autosave, and the
 * persistent side of desktop sync (outbox push/ACK, reconcile mapping, remote change application, quarantine, cursor,
 * account separation, purge). Workspace schema 5 (m0005).
 *
 * PUBLISHED (native contract 1.4.0, owner decision OD-1, P03-D-22) as include/bbf/bbf_storage_sync.h: the bbf_ names are
 * the 1:1 public renames (src/storage/bbf_storage_sync.c adds the size gates). Consumers outside src/storage and
 * tests/storage include the public header only; this header stays storage-private.
 *
 * Conventions (bbf_contract.h): UTF-8, int bbf_status, owned char* freed with bbf_free, thread "owner" per bbf_store,
 * canonical lowercase UUIDs. Wire shapes (PushOp, OpResult, ReconcileQuery/Result, Entity) are contracts/v1 exactly;
 * storage never invents a wire format: it builds PushRequest / ReconcileRequest bodies and consumes result items and
 * change pages as the transport (A) receives them. Storage performs no network activity.
 *
 * Revisions: an entity revision is a RevisionRef (kind, id, rev, sha256); sha256 = SHA-256 of the RFC 8785 form of data
 * (tombstone: of JCS null). Phase 02 content revisions (bbf_content_*, content_revision) remain the local, strictly
 * increasing history of a content item; its entity revision follows the server's numbering and can be rebased when
 * unacknowledged local revisions lose a conflict. Both are written in the same transaction. */
#ifndef BB_STORAGE_SYNC_H
#define BB_STORAGE_SYNC_H
#include "bbf/bbf_storage_ext.h"
BBF_EXTERN_C_BEGIN

#define BB_STG_SCHEMA_SYNC 5
#define BB_STG_SCHEMA_SCOPE 6
#define BB_STG_SCHEMA_OBSOLETE_FAILED 7   /* m0007 (O-OD2): obsoleted_by_resolution is pending|blocked -> failed */
#define BB_STG_OBSOLETE_REASON "obsoleted_by_resolution"   /* F-1 reason (last_error); schema 6 interim: blocked, schema >= 7: failed */   /* m0006: explicit outbox scope, effect evidence, legacy purge, approval binding */

typedef struct bb_rev_ref { int64_t rev; char sha256[65]; } bb_rev_ref;

/* ---------------------------------------------------------------- entities (all kinds of common.v1 EntityKind)
 * data: the complete JSON object document (domain.v1 <Kind>Data), stored verbatim; members storage does not know are
 * kept. Storage validates what it projects or guards (content title/stage/legacy_status, brand name/locale/archived_at,
 * workspace name, brand_profile id = brand id, size <= entity.snapshot_max_bytes, merge.v1 immutable_fields on update).
 * Create with an existing id (live or tombstoned) is BBF_E_CONFLICT ("already_exists": no resurrection). Update/delete
 * need base_rev (and base_sha256 when given) to equal the head: else BBF_E_CONFLICT ("stale_base"); a tombstoned head is
 * BBF_E_STATE ("deleted"). When the workspace is linked (or paused) the revision and its outbox op are written in ONE
 * transaction; out_op_id (may be NULL) receives it, "" when the workspace is local-only. workspace-kind entities are
 * written with bb_workspace_rename; brands may also be created with bbf_brand_create. */
int bb_entity_create(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id /* NULL = generate */,
                     const char *data_json, char out_id[37], bb_rev_ref *out, char out_op_id[37], bbf_error *err);
int bb_entity_update(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev,
                     const char *base_sha256 /* NULL = rev only */, const char *data_json, bb_rev_ref *out,
                     char out_op_id[37], bbf_error *err);
int bb_entity_delete(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev,
                     const char *base_sha256, char out_op_id[37], bbf_error *err);
/* domain.v1 Entity envelope (exact keys: kind,id,workspace_id,brand_id,rev,parent_rev,sha256,created_at,updated_at,
 * deleted_at,origin_device_id,data) plus "local":{"origin","synced_rev"|null,"synced_sha256"|null,"pending_ops"} */
char *bb_entity_get_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err);
/* [ envelope, ... ] of one kind in scope (workspace kind: the workspace), ordered by created, id */
char *bb_entity_list_json(bbf_store *s, const bbf_scope *sc, const char *kind, int include_deleted, bbf_error *err);
/* [ {"rev","sha256","parent_rev"|null,"parent_sha256"|null,"op","deleted","payload_purged","origin","op_id"|null,
 *    "changed_fields"|null,"created_at","on_head":bool}, ... ] ordered by rev, created */
char *bb_entity_history_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err);

/* ---------------------------------------------------------------- autosave (no revision per keystroke)
 * save: replaces the draft of (kind, id) bound to the head it started from; refused (BBF_E_CONFLICT) when the head moved
 * since the draft's base. commit: the draft becomes ONE revision (+ outbox op when linked) and the draft is removed in
 * the same transaction; a head that moved is BBF_E_CONFLICT and the draft is kept. Drafts survive crashes and
 * restarts. discard removes a draft. */
int bb_autosave_save(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev,
                     const char *base_sha256, const char *data_json, bbf_error *err);
int bb_autosave_commit(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bb_rev_ref *out,
                       char out_op_id[37], bbf_error *err);
int bb_autosave_discard(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err);
/* [ {"kind","id","base_rev","base_sha256","saves","updated_ms","stale":bool,"data":{...}}, ... ] in scope */
char *bb_autosave_list_json(bbf_store *s, const bbf_scope *sc, bbf_error *err);

/* ---------------------------------------------------------------- workspace / brand lifecycle and selection */
int bb_workspace_rename(bbf_store *s, const bbf_scope *sc, int64_t base_rev, const char *name, bb_rev_ref *out,
                        char out_op_id[37], bbf_error *err);
int bb_workspace_set_archived(bbf_store *s, int archived, bbf_error *err);   /* local lifecycle, not synced */
int bb_brand_set_archived(bbf_store *s, const bbf_scope *sc, int archived, bb_rev_ref *out, char out_op_id[37],
                          bbf_error *err);   /* BrandData.archived_at revision */
/* [ {"id","name","locale","archived":bool,"deleted":bool,"rev","sha256"}, ... ] of the open workspace, by created */
char *bb_brand_list_json(bbf_store *s, bbf_error *err);
/* persistent selection <user_root>/storage-selection.json (atomic write). select verifies the workspace opens and the
 * brand exists, is not deleted and is not archived BEFORE writing; on any failure the previous selection is kept.
 * restore returns the stored selection when it is still valid; otherwise it falls back to the first openable,
 * unarchived workspace and its first live, unarchived brand (*fell_back = 1, the stored file is left untouched until the
 * next select); BBF_E_NOT_FOUND when nothing is selectable. */
int bb_selection_set(const bbf_store_config *cfg, const char *workspace_id, const char *brand_id, bbf_error *err);
int bb_selection_restore(const bbf_store_config *cfg, char out_workspace_id[37], char out_brand_id[37], int *fell_back,
                         bbf_error *err);

/* ---------------------------------------------------------------- sync metadata and account separation */
/* {"workspace_id","link_state","account_id"|null,"tenant_id"|null,"device_id"|null,"cursor"|null,"snapshot_state",
 *  "snapshot_watermark"|null,"paused_reason"|null,"outbox":{<state>:count,...},"quarantined","remote_cached"} */
char *bb_sync_state_json(bbf_store *s, bbf_error *err);
/* local -> linked: binds account/tenant/device (immutable afterwards: relinking to another account is "link as copy",
 * not storage), and queues the full revision chain of every live entity that was never acknowledged (workspace first,
 * then brands, brand profiles and the rest by creation) as create/update ops in ONE transaction. Tombstoned entities that
 * never reached the server are not uploaded. Needs at least one brand (outbox rows are brand-scoped). */
int bb_sync_link(bbf_store *s, const char *account_id, const char *tenant_id, const char *device_id, bbf_error *err);
int bb_sync_pause(bbf_store *s, const char *reason, bbf_error *err);
int bb_sync_resume(bbf_store *s, const char *account_id, bbf_error *err);   /* BBF_E_FORBIDDEN for another account */
/* BBF_OK when the workspace may sync for account_id (local or linked to it); BBF_E_FORBIDDEN otherwise */
int bb_sync_account_check(bbf_store *s, const char *account_id, bbf_error *err);
/* logout (SPEC §4.7): purges cached server-only data (remote revision cache, quarantined server payloads; the cursor is
 * reset when quarantined items are purged so they are fetched again), pauses sync, keeps linked data and the outbox. */
int bb_sync_logout(bbf_store *s, bbf_error *err);

/* ---------------------------------------------------------------- push (SPEC §4.2) */
/* claims up to max_ops sendable synced ops of the scope (seq order, one per entity, per-entity ordering kept), marks
 * them in_flight durably BEFORE returning, and returns the PushRequest body {"device_id","workspace_id","brand_id",
 * "ops":[PushOp]}. BBF_E_NOT_FOUND when nothing is sendable; BBF_E_STATE when the workspace is not linked. */
char *bb_sync_push_begin(bbf_store *s, const bbf_scope *sc, int64_t now_ms, int max_ops, bbf_error *err);
/* applies ONE OpResult item (reader profile) to its in_flight op:
 *   accepted  exact ACK: acked_rev = entity_rev AND acked_sha256 = sha256 (null for delete) -> succeeded; a mismatch
 *             is not an ACK -> unknown (reconcile)
 *   conflict  -> conflict (reason, server head cached, merge proposal kept); local data untouched
 *   rejected  -> failed;  blocked -> blocked;  retry -> retry_wait at retry_at_ms (0: bounded backoff)
 *   anything unprocessable (bad JSON, other op_id, unknown status or closed-enum value) -> unknown
 * out_state (may be NULL) receives the resulting BBF_OP_* state. */
int bb_sync_push_result(bbf_store *s, const bbf_scope *sc, const char *op_id, const char *result_json, int64_t now_ms,
                        int64_t retry_at_ms, char out_state[16], bbf_error *err);

/* ---------------------------------------------------------------- reconcile (SPEC §4.6) */
/* ReconcileRequest body {"workspace_id","device_id","ops":[ReconcileQuery]} for every unknown synced op of the scope
 * (legacy Phase 02 rows without revision identity are listed under "legacy_op_ids" and never queried) */
char *bb_sync_reconcile_request(bbf_store *s, const bbf_scope *sc, bbf_error *err);
/* maps ONE ReconcileResult item onto its unknown op (table §4.6): applied (exact) -> succeeded; superseded -> conflict
 * (same_effect -> resolved automatically, conflict -> failed, never resent); not_applied (revision_history evidence
 * only) -> pending with the same key; in_progress -> stays unknown; indeterminate, an unknown state value, or any
 * contradictory answer -> conflict, never resent. A malformed item leaves the op unknown. */
int bb_sync_reconcile_result(bbf_store *s, const bbf_scope *sc, const char *op_id, const char *result_json,
                             char out_state[16], bbf_error *err);

/* ---------------------------------------------------------------- conflicts (OV-04 storage side) */
/* [ {"id","op","entity","entity_id","local_rev","local_sha256"|null,"remote_rev"|null,"remote_sha256"|null,
 *    "remote_deleted"|null,"reason"|null,"merge"|null,"resolution"|null,"resolved_ms"|null,"created_ms"}, ... ] */
char *bb_conflict_list_json(bbf_store *s, const bbf_scope *sc, int include_resolved, bbf_error *err);
/* resolution: "take_remote" (local head := cached server head), "keep_local" (data_json NULL = the local head's data,
 * written as a NEW revision on the server head), "merged" (data_json = the server MergeProposal.merged_data, accepted only
 * when it satisfies policy/merge.v1.json against the cached heads and its digest equals merged_sha256). The conflicted op
 * moves conflict -> failed (resolved_by_new_revision); keep_local/merged queue the new revision's op. */
int bb_conflict_resolve(bbf_store *s, const bbf_scope *sc, const char *conflict_id, const char *resolution,
                        const char *data_json, bb_rev_ref *out, char out_op_id[37], bbf_error *err);
/* caches a server Entity fetched for a conflict (reconcile answers carry only a HeadRef); fills the server head of
 * unresolved conflicts of that entity that have none */
int bb_sync_cache_entity(bbf_store *s, const char *entity_json, bbf_error *err);
/* blocked -> pending (Phase 03 transition): the blocking cause (approval, dependency, earlier op) was cleared */
int bb_outbox_unblock(bbf_store *s, const bbf_scope *sc, const char *op_id, bbf_error *err);
/* O-4 exact ACK for a revision-aware op (in_flight or unknown -> succeeded): acked_rev AND acked_sha256 must equal the op's
 * revision identity (acked_sha256 NULL, or the tombstone digest, only for a delete). Mismatch: BBF_E_CONFLICT and nothing
 * changes (the caller treats the outcome as unknown and reconciles). A repeat of the same exact ACK is BBF_OK. Legacy-only
 * use keeps bbf_outbox_ack (ops without revision identity; Phase 02 transport of a never-linked workspace); it refuses
 * revision-aware ops of a linked workspace. server_seq 0 = not reported. */
int bb_outbox_ack_exact(bbf_store *s, const bbf_scope *sc, const char *op_id, int64_t acked_rev, const char *acked_sha256, int64_t server_seq,
                        bbf_error *err);

/* ---------------------------------------------------------------- pull (SPEC §4.7) */
/* applies one ChangesResponse page (verbatim JSON) and stores next_cursor in the SAME transaction. Per item: reader
 * profile check, digest check, scope check; unprocessable items are quarantined (cursor still advances). Equal heads
 * are no-ops (duplicate replay); newer heads fast-forward entities without unacknowledged local work; divergent heads are
 * cached (remote_revision) and local data is never overwritten; tombstones apply and are never resurrected. out
 * counters (may be NULL): applied, unchanged, cached, quarantined. */
typedef struct bb_pull_stats { int applied, unchanged, cached, quarantined; } bb_pull_stats;
int bb_sync_apply_changes(bbf_store *s, const char *page_json, bb_pull_stats *out, bbf_error *err);
/* 409 snapshot_required: marks the cursor unusable; snapshot pages (GET /workspaces/{id}/entities items, EntityPage
 * JSON) are applied with the same rules; finish stores the Blueberry-Sync-Seq watermark (and the cursor the transport
 * resumes with, may be NULL) atomically. A crash mid-snapshot resumes as "in_progress". */
int bb_sync_snapshot_begin(bbf_store *s, bbf_error *err);
int bb_sync_apply_snapshot_page(bbf_store *s, const char *page_json, bb_pull_stats *out, bbf_error *err);
int bb_sync_snapshot_finish(bbf_store *s, int64_t watermark, const char *cursor, bbf_error *err);
/* re-processes quarantined items with this build (after a client update); items still unprocessable stay */
int bb_sync_quarantine_retry(bbf_store *s, int *applied, bbf_error *err);
/* [ {"id","source","kind"|null,"entity_id"|null,"rev"|null,"reason","detail"|null,"state","attempts","received_ms"}, ...] */
char *bb_sync_quarantine_list_json(bbf_store *s, bbf_error *err);

/* ---------------------------------------------------------------- deletion and purge foundations (SPEC §7) */
/* payloads of revisions of entities tombstoned before cutoff_ms are purged (data -> NULL, payload_purged = 1);
 * the content-free evidence (kind, id, rev, sha256, parent, op, origin) stays. *purged = revisions changed. Only
 * acknowledged tombstones of linked workspaces (or any tombstone of a local-only workspace) are purged. */
int bb_purge_tombstoned_payloads(bbf_store *s, int64_t cutoff_ms, int *purged, bbf_error *err);

/* ---------------------------------------------------------------- utilities shared with tests */
int bb_stg_ms_to_utc(int64_t ms, char out[32]);           /* RFC 3339 "YYYY-MM-DDTHH:MM:SS.mmmZ" */
int bb_stg_utc_to_ms(const char *utc, int64_t *out_ms);   /* accepts only the contract's UtcTimestamp form */

/* OD-4 (S-4, 1.4.0): RevisionRef-bound approvals; public as bbf_approval_grant_ref / bbf_approval_check_ref */
int bb_approval_grant_ref(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t ref_rev, const char *ref_sha256,
                          const char *approver, char out_id[37], bbf_error *err);
int bb_approval_check_ref(bbf_store *s, const bbf_scope *sc, const char *approval_id, int64_t *out_rev, char out_sha256[65],
                          bbf_error *err);

/* ---------------------------------------------------------------- PH03-W02-I01: exact revision read, restore, undo
 * (Content Domain R-01/R-02; design #78 REVISION_AND_UNDO; owner disposition #79 OD-RU-01/02/03). STORAGE-PRIVATE:
 * not part of native contract 1.5.0. The proposed public form is isolated in include/bbf/bbf_storage_revision.h and
 * docs/development/phase03/workstreams/W02-I01-revision-restore/INTERFACE_DELTA.md (not adopted).
 *
 * Revision identity is (kind, id, rev, sha256): a rev number alone is ambiguous before acknowledgement, so every
 * function below REQUIRES the digest. Scope rules are those of bb_entity_get_json (another brand -> BBF_E_FORBIDDEN;
 * absent or another workspace -> BBF_E_NOT_FOUND); the revision row itself must also lie in the caller's scope.
 * Nothing here reads remote_revision, reconstructs a payload or contacts the server.
 *
 * Revision state (exactly one):
 *   available    stored payload present and SHA-256(JCS(data)) equals the recorded sha256
 *   tombstone    the delete revision (op delete): no payload by definition; never restorable (no resurrection)
 *   purged       payload removed by retention (payload_purged = 1); identity and digest kept
 *   mismatched   payload present but no longer hashes to the recorded digest: never returned, never restored
 *   unavailable  no such (rev, sha256) stored on this device for this entity (e.g. only on the server)
 * Workspace schema 9 (m0009) is required by restore/undo (provenance); the reads need schema 5. */
#define BB_STG_SCHEMA_PROVENANCE 9
/* state of one exact revision; out_state receives one of the tokens above; BBF_OK for every state (including
 * unavailable) once the entity itself is in scope */
int bb_entity_revision_state(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t rev,
                             const char *sha256, char out_state[16], bbf_error *err);
/* {"kind","id","rev","sha256","parent_rev"|null,"parent_sha256"|null,"op","origin","op_id"|null,"origin_device_id"|null,
 *  "created_at","changed_fields"|null,"state":<state>,"payload":"present"|"purged"|"tombstone","data":{..}|null,
 *  "is_head":bool,"acknowledged":true|false|null,"provenance":{..}|null}
 * data is the stored document verbatim (unknown members kept) and only when state is available. acknowledged: true when
 * this exact revision lies on the acknowledged chain (entity_head.synced_rev/synced_sha256 and its parents), false when
 * it does not (or nothing was acknowledged), null when the stored chain cannot prove either (a missing link): never
 * guessed. provenance: the m0009 row of this revision ({"action","source":{"rev","sha256"}|null,"base":{"rev","sha256"},
 * "actor","kept_fields":[..],"op_id"|null,"created_at"}) or null.
 * Errors: unavailable -> BBF_E_NOT_FOUND ("unavailable"); mismatched -> BBF_E_VERIFY; purged and tombstone are NOT
 * errors (state tells, data null). */
char *bb_entity_revision_get_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t rev,
                                  const char *sha256, bbf_error *err);
/* R-02 (additive, without changing bb_entity_history_json of contract 1.5.0): the history rows of bb_entity_history_json
 * plus "payload":"present"|"purged"|"tombstone" and "provenance":{"action","source_rev"|null,"source_sha256"|null,
 * "base_rev","base_sha256"}|null (schema >= 9; null below). Lets a UI disable Compare/Restore on purged/tombstone rows
 * without a read. A digest mismatch is detected only by the exact read (state "mismatched"). */
char *bb_entity_history_ex_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err);
/* compare primitive: BBF_OK when the live head is exactly (rev, sha256); BBF_E_CONFLICT ("stale_base") when the head
 * is another revision; BBF_E_STATE ("deleted") when the head is a tombstone. out_head (may be NULL) receives the head
 * ref whenever the entity is in scope, else is cleared. */
int bb_entity_head_check(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t rev, const char *sha256,
                         bb_rev_ref *out_head, bbf_error *err);
/* manual restore: ONE transaction (BEGIN IMMEDIATE): the head must be exactly (base_rev, base_sha256) (else
 * BBF_E_CONFLICT "stale_base", BBF_E_STATE "deleted"); the source (source_rev, source_sha256) must be available
 * (unavailable -> BBF_E_NOT_FOUND, purged/tombstone -> BBF_E_STATE, mismatched -> BBF_E_VERIFY); merge.v1 immutable
 * fields must be equal in source and head (else BBF_E_STATE "immutable_differs", nothing written); stage-controlled
 * fields (content_item /stage, /legacy_status) are taken from the head, never from the source; a result equal to the
 * head is BBF_E_STATE ("no_change"). Kinds workspace, brand and approval are BBF_E_UNSUPPORTED (their lifecycle is
 * not a document restore). Success writes the new revision (rev = base_rev + 1, origin local, the Phase 02 projection,
 * the outbox op when linked) and its provenance row (action restore) in the same transaction. actor: 1..200 bytes.
 * Approvals are never touched: an approval bound to any earlier revision stays bound to it (no equal-digest rebinding,
 * OD-RU-01). Nothing is retried. Out-parameters are cleared on every failure. */
int bb_entity_restore(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t source_rev,
                      const char *source_sha256, int64_t base_rev, const char *base_sha256, const char *actor, bb_rev_ref *out,
                      char out_op_id[37], bbf_error *err);
/* compare-and-apply undo of ONE exactly identified applied change (applied = the result ref the applier recorded):
 * ONE transaction; the head must still be exactly applied (else BBF_E_CONFLICT "target_changed_since_apply", nothing
 * written: also when only a later edit of other fields moved it, and for the undo of a create). expect_prev_rev /
 * expect_prev_sha256 (0/NULL = not checked) must equal the applied revision's parent (else BBF_E_CONFLICT
 * "previous_mismatch"). applied op create -> the entity is tombstoned (base = applied); applied op update -> the parent
 * payload is restored under the same rules as bb_entity_restore (stage-controlled fields kept from the head; parent
 * purged/mismatched/unavailable refused; "nothing_to_undo" when only stage-controlled fields changed); applied op
 * delete -> BBF_E_STATE ("not_undoable": no resurrection). Provenance action undo (source = parent, NULL for a create). */
int bb_entity_undo(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t applied_rev,
                   const char *applied_sha256, int64_t expect_prev_rev, const char *expect_prev_sha256, const char *actor,
                   bb_rev_ref *out, char out_op_id[37], bbf_error *err);

BBF_EXTERN_C_END
#endif
