/* Blueberry local research storage API — ADMITTED in native contract 1.7.0 (BB-PRODUCT-INT05, owner decisions OD-3..OD-6
 * and DA-1..DA-8 of BB-PRODUCT-ADMISSION04; engineering origin PH04-DISC-I01 / I02, Discovery DISC-01 / DISC-02 / DISC-03).
 *
 * Status: part of native contract 1.7.0 (BBF_CONTRACT_VERSION "1.7.0"). Additive: BBF_STORAGE_SYNC_ABI (1), bbf_rev_ref,
 * every 1.6.0 function, the contracts/v1 wire and the EntityKind set are unchanged; no other public header includes this
 * one (a consumer opts in); contracts/v1/native mirrors it byte for byte (test_native_mirror_bbf_storage_research.h).
 * No new struct (DA-8). Workspace schema step 10 = 0010_research (OD-4, DA-7). Listings and histories are bounded keyset
 * pages (DA-1, L-B; OD-5): at most BBF_RESEARCH_PAGE_MAX items and BBF_RESEARCH_PAGE_BYTES_MAX bytes, no creation cap.
 * Delta and rationale: docs/development/phase04/discovery-i01/INTERFACE_DELTA.md, DISCOVERY_ADMISSION_PACKAGE.md.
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
 * BBF_E_STATE, a page request out of bounds or an invalid cursor BBF_E_ARG. Stub configuration (no SQLite): every function
 * that needs a store is BBF_E_NOT_IMPLEMENTED (a bbf_rev_ref failing the abi / size gate is BBF_E_ARG first, as in the
 * real build); bbf_research_source_key answers exactly as in the real build. */
#ifndef BBF_STORAGE_RESEARCH_H
#define BBF_STORAGE_RESEARCH_H
#include "bbf/bbf_storage_sync.h"
BBF_EXTERN_C_BEGIN

#define BBF_STORAGE_SCHEMA_RESEARCH 10    /* workspace schema step m0010 */
#define BBF_RESEARCH_KEY_MAX 2049         /* canonical source key buffer (<= 2048 bytes + NUL) */
/* PH04-DISC-I02 (admission point DA-1, option L-B): bounded keyset retrieval of listings and histories */
#define BBF_RESEARCH_PAGE_MAX 100              /* max_items of one page: 1..100, anything else BBF_E_ARG */
#define BBF_RESEARCH_PAGE_BYTES_MAX 1048576    /* a page's whole owned JSON string is at most this many bytes */
#define BBF_RESEARCH_CURSOR_MAX 96             /* a cursor is at most 95 bytes (printable ASCII) */

/* create a record; out_id receives the new id, or for a duplicate source (BBF_E_CONFLICT) the existing live source */
BBF_API int   bbf_research_create(bbf_store *s, const bbf_scope *sc, const char *kind, const char *data_json, char out_id[37],
                                  bbf_rev_ref *out, bbf_error *err);
/* exact-base update: base_rev AND base_sha256 must name the current head */
BBF_API int   bbf_research_update(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev,
                                  const char *base_sha256, const char *data_json, bbf_rev_ref *out, bbf_error *err);
/* exact-base tombstone. A session with live findings is refused (BBF_E_STATE: archive it, or delete its findings first).
 * The result is fully determined by the call, so there is no bbf_rev_ref out-parameter (as bbf_entity_delete): on
 * BBF_OK the head is (base_rev + 1, SHA-256 of JCS "null" = 74234e98afe7498fb5daf1f36ac2d78acc339464f950703b8c019892f982b90b). */
BBF_API int   bbf_research_delete(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev,
                                  const char *base_sha256, bbf_error *err);
/* envelope {kind,id,workspace_id,brand_id,rev,parent_rev,sha256,created_at,updated_at,deleted_at,identity_key,data} */
BBF_API char *bbf_research_get_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err);
/* Bounded retrieval (PH04-DISC-I02). Both reads answer ONE page as an owned object
 *     {"items":[...],"next_cursor":"<opaque>"|null}
 * cursor NULL or "" = first page; otherwise the next_cursor of the previous page of the SAME call shape (scope, kind,
 * include_deleted / id), unchanged. max_items 1..BBF_RESEARCH_PAGE_MAX. A page holds at most max_items items and its
 * whole string at most BBF_RESEARCH_PAGE_BYTES_MAX bytes; a page ends early only at an item boundary, and whenever any
 * item remains next_cursor is non-null: nothing is ever truncated or omitted, every record and every revision is
 * reachable by following next_cursor until it is null. An empty listing is {"items":[],"next_cursor":null}.
 * A cursor that is malformed, longer than BBF_RESEARCH_CURSOR_MAX - 1, altered, produced by another scope / kind /
 * include_deleted / record, or not produced by this store's current revision evidence (e.g. after bbf_store_restore)
 * is BBF_E_ARG "invalid_cursor" and nothing is returned: start again from the first page. Cursors carry no secret and
 * name no record; they are bound to their listing by a SHA-256 tag over the scope and the revisions they stand on.
 *
 * list: envelopes (as get_json) of the scope's brand, LAST CHANGE FIRST: ordered by the record's latest revision in the
 * per-(workspace, brand, kind) revision sequence, descending. The sequence is storage-assigned, dense and strictly
 * increasing (no two revisions share a position), so the order is total and does not depend on wall-clock timestamps
 * (equal or stepped-back clocks cannot tie or reorder). A traversal is a SNAPSHOT taken by its first page: it returns
 * every record that existed at that instant exactly once, each in the revision that was its head then (a real stored
 * revision: its (rev, sha256) is a valid exact base only while it is still the head). Writes made during the
 * traversal (create, update, delete, on this or another handle) neither move, duplicate nor hide a record of the
 * snapshot; they are seen by the next traversal. include_deleted = 0 omits records whose snapshot revision is a
 * tombstone. */
BBF_API char *bbf_research_list_json(bbf_store *s, const bbf_scope *sc, const char *kind, int include_deleted, const char *cursor,
                                     int max_items, bbf_error *err);
/* history: revisions of one record, oldest first, [{rev,sha256,parent_sha256,op,deleted,changed_fields,created_at,data}]
 * per page, keyed by rev. Revisions are append-only and never change, so a history traversal never moves or repeats a
 * revision; a revision appended during the traversal (an update or the tombstone) appears on a later page. */
BBF_API char *bbf_research_history_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const char *cursor,
                                        int max_items, bbf_error *err);
/* the canonical identity key storage derives from a source URL (pure; no network, no store): BBF_OK, or BBF_E_ARG with
 * the reason. Identical in the real and the stub configuration (one source file, bb_stg_research_key.c). */
BBF_API int   bbf_research_source_key(const char *url, char out[BBF_RESEARCH_KEY_MAX], bbf_error *err);

BBF_EXTERN_C_END
#endif
