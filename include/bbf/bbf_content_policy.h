/* Blueberry Content Domain policy API — ENGINEERING CANDIDATE, NOT ADMITTED (PH03-W04-I01, N-7..N-13).
 *
 * Status: isolated engineering candidate of the public forms listed in
 * docs/development/phase03/workstreams/W02-INT01-content-domain-integration/NATIVE_ADMISSION.md §1 (N-7..N-13). It is NOT
 * part of native contract 1.5.0: BBF_CONTRACT_VERSION, BBF_STORAGE_SYNC_ABI (1), bbf_rev_ref and every admitted
 * signature are unchanged, no other public header includes it and contracts/v1/native does not mirror it. A consumer opts
 * in by including this header. Admission (proposed coordinated minor 1.6.0, shared with Director Studio director_view@1)
 * is the native-contract owner's decision: docs/development/phase03/workstreams/W04-I01-board-detail/ADMISSION_PROPOSAL.md.
 *
 * Every bbf_<x> below is the 1:1 public form of the storage-private bb_<x> (src/storage/bb_stg_policy.h; normative
 * behaviour, status codes and JSON shapes: W02-I01-revision-restore/INTERFACE_DELTA.md §5/§6). Conventions are those of
 * bbf_storage_sync.h 1.5.0: UTF-8, owned char* (bbf_free), err may be NULL, out-parameters cleared on EVERY path. Every
 * bbf_rev_ref argument (input or output) must have abi == BBF_STORAGE_SYNC_ABI and size >= sizeof(bbf_rev_ref) as
 * compiled by the caller, else BBF_E_ARG and nothing is read or written; a required input ref that is NULL is BBF_E_ARG.
 * Stub configuration (no SQLite): BBF_E_NOT_IMPLEMENTED, NULL results, cleared outs. Authority semantics (D-1 fixed
 * seven-day ceiling, D-2 verified membership, local-first boundary) are those of the implementation and are not changed
 * by these wrappers. */
#ifndef BBF_CONTENT_POLICY_H
#define BBF_CONTENT_POLICY_H
#include "bbf/bbf_storage_sync.h"
BBF_EXTERN_C_BEGIN

#define BBF_CONTENT_POLICY_CANDIDATE 1   /* engineering-candidate marker, not a contract version */

/* N-7 read-only verdict for moving content_id from the exact head *base to to_stage:
 * {"allowed":bool,"from","to","event","via","head":{"rev","sha256"},"reasons":[{"code"}]} (closed reason list incl.
 * stale_revision, tombstoned, forbidden, permission_unknown, not_an_edge, approval_required, linked_approval_unavailable) */
BBF_API char *bbf_content_stage_check_json(bbf_store *s, const bbf_scope *sc, const char *content_id,
                                           const bbf_rev_ref *base, const char *to_stage, bbf_error *err);
/* N-8 the only path that changes /stage for user transitions: exact base (rev AND sha256), canonical policy, one revision */
BBF_API int   bbf_content_stage_set(bbf_store *s, const bbf_scope *sc, const char *content_id, const bbf_rev_ref *base,
                                    const char *to_stage, bbf_rev_ref *out, char out_op_id[37], bbf_error *err);
/* N-9 review -> approved revision + approval bound to it, one transaction; BBF_E_UNSUPPORTED
 * "linked_approval_unavailable" on a sync-active (linked/paused) store (OD-PL-04, until W-5) */
BBF_API int   bbf_content_approve(bbf_store *s, const bbf_scope *sc, const char *content_id, const bbf_rev_ref *displayed,
                                  const char *approver, bbf_rev_ref *out, char out_approval_id[37], char out_op_id[37],
                                  bbf_error *err);
/* N-10 OD-CD-02 B: draft revision + one user transition to to_stage in one transaction (all or nothing) */
BBF_API int   bbf_content_create_staged(bbf_store *s, const bbf_scope *sc, const char *data_json, const char *to_stage,
                                        char out_id[37], bbf_rev_ref *out, bbf_error *err);
/* N-11 {"content_id","head":{rev,sha256,stage,deleted},"effective":bool,"stage_claims_approved_without_approval":bool,
 * "approvals":[{"id","approver","granted_at","revoked_at","bound":{rev,sha256}|null,"state"}]}; state in effective | stale |
 * revoked | purged | unbound | deleted | stage_not_approved | linked_approval_unavailable */
BBF_API char *bbf_content_approval_state_json(bbf_store *s, const bbf_scope *sc, const char *content_id, bbf_error *err);
/* N-12 (P-01) composition-root writer only (refresh_authority from a verified /me); UI and Agent never call it.
 * role NULL clears (-> unknown); live = confirmed by the server in this session; account must be the link's. */
BBF_API int   bbf_store_set_authority(bbf_store *s, const char *role, int live, const char *account_id, int64_t as_of_ms,
                                      bbf_error *err);
/* N-12 (P-02) permissions view: {"basis":"local_owner"|"linked_cached"|"linked_live"|"unknown","role","account_id",
 * "as_of_ms","reason","actions":[...]} (roles.v1 order; unknown -> ["read"]) */
BBF_API char *bbf_store_get_authority(bbf_store *s, bbf_error *err);
/* N-12 reclaim form: only on a confirmed unlink whose recorded binding equals account_id + device_id, with user consent */
BBF_API int   bbf_store_authority_reclaim_local(bbf_store *s, const char *account_id, const char *device_id, int user_consent,
                                                bbf_error *err);
/* N-13 [{"content_id","briefs":[{"id","rev","sha256","origin"}]}] for every content item with > 1 live brief */
BBF_API char *bbf_brief_duplicates_json(bbf_store *s, const bbf_scope *sc, bbf_error *err);

BBF_EXTERN_C_END
#endif
