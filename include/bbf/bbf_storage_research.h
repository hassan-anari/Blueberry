/* Blueberry local research storage API — PROPOSED, NOT ADOPTED (PH04-DISC-I01, Discovery DISC-01 / DISC-02 / DISC-03).
 *
 * Status: candidate for the next coordinated native contract change. It is NOT part of native contract 1.5.0, does not
 * change BBF_STORAGE_SYNC_ABI (1), bbf_rev_ref, any 1.5.0 function, contracts/v1 or the wire, and is not included by any
 * other public header: a consumer opts in by including this header. Delta and rationale:
 * docs/development/phase04/discovery-i01/INTERFACE_DELTA.md.
 *
 * What it stores: the user's own research records of ONE brand of ONE workspace, on this device only (workspace schema
 * step 10). They never enter the sync outbox and are never sent anywhere. Nothing here fetches a URL, calls a provider or
 * produces a metric: every value is what the user entered.
 *   kind "research_session"  data blueberry.research.session.v1  {title, status "open"|"archived", topic?, notes?,
 *                                                                  content_id? (Uuid|null), source_ids? [Uuid] }
 *   kind "research_source"   data blueberry.research.source.v1   {url, label, basis "user_provided", media_type,
 *                                                                  availability, verification, author_label?, note?,
 *                                                                  metrics? {views,likes,comments,saves,shares: int>=0|null},
 *                                                                  metrics_basis? "user_entered", observed_on? (Date|null),
 *                                                                  checked_on? (Date|null), tags? [token]}
 *   kind "research_finding"  data blueberry.research.finding.v1  {session_id, topic, intent, text, status "draft"|"ready",
 *                                                                  source_ids? [Uuid]}
 * Exact member rules: INTERFACE_DELTA.md §2. Unknown members are refused (BBF_E_ARG), so a record can never claim a
 * provider basis, a provider metric or an availability check the product did not perform.
 *
 * Conventions (as bbf_storage_sync.h 1.5.0): UTF-8; owned char* (bbf_free); err may be NULL; out-parameters cleared on
 * every path; every bbf_rev_ref output must have abi == BBF_STORAGE_SYNC_ABI and size >= sizeof(bbf_rev_ref) as compiled
 * by the caller, else BBF_E_ARG and nothing is written. Revision identity is (kind, id, rev, sha256), sha256 = SHA-256 of
 * the RFC 8785 (JCS) form of data (the tombstone digest is that of JSON null).
 * Statuses: scope of another workspace BBF_E_FORBIDDEN (bb_stg_check_scope), record absent from the workspace
 * BBF_E_NOT_FOUND, record of another brand BBF_E_FORBIDDEN, stale base rev or sha256 BBF_E_CONFLICT (never retried),
 * tombstone BBF_E_STATE, invalid data BBF_E_ARG / BBF_E_FORMAT, a second live source with the same canonical key
 * BBF_E_CONFLICT (out_id = the existing source), the store's authority refuses BBF_E_FORBIDDEN, workspace below schema 10
 * BBF_E_STATE. Stub configuration (no SQLite): BBF_E_NOT_IMPLEMENTED. */
#ifndef BBF_STORAGE_RESEARCH_H
#define BBF_STORAGE_RESEARCH_H
#include "bbf/bbf_storage_sync.h"
BBF_EXTERN_C_BEGIN

#define BBF_STORAGE_RESEARCH_PROPOSAL 1   /* proposal marker, not a contract version */
#define BBF_STORAGE_SCHEMA_RESEARCH 10    /* workspace schema step m0010 */
#define BBF_RESEARCH_KEY_MAX 2049         /* canonical source key buffer (<= 2048 bytes + NUL) */

/* create a record; out_id receives the new id, or for a duplicate source (BBF_E_CONFLICT) the existing live source */
BBF_API int   bbf_research_create(bbf_store *s, const bbf_scope *sc, const char *kind, const char *data_json, char out_id[37],
                                  bbf_rev_ref *out, bbf_error *err);
/* exact-base update: base_rev AND base_sha256 must name the current head */
BBF_API int   bbf_research_update(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev,
                                  const char *base_sha256, const char *data_json, bbf_rev_ref *out, bbf_error *err);
/* exact-base tombstone. A session with live findings is refused (BBF_E_STATE: archive it, or delete its findings first) */
BBF_API int   bbf_research_delete(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev,
                                  const char *base_sha256, bbf_error *err);
/* envelope {kind,id,workspace_id,brand_id,rev,parent_rev,sha256,created_at,updated_at,deleted_at,identity_key,data} */
BBF_API char *bbf_research_get_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err);
/* array of envelopes of the scope's brand, newest update first */
BBF_API char *bbf_research_list_json(bbf_store *s, const bbf_scope *sc, const char *kind, int include_deleted, bbf_error *err);
/* revisions oldest first: [{rev,sha256,parent_sha256,op,deleted,changed_fields,created_at,data}] */
BBF_API char *bbf_research_history_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err);
/* the canonical identity key storage derives from a source URL (pure; no network): BBF_OK, or BBF_E_ARG with the reason */
BBF_API int   bbf_research_source_key(const char *url, char out[BBF_RESEARCH_KEY_MAX], bbf_error *err);

BBF_EXTERN_C_END
#endif
