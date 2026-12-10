/* Blueberry storage revision API — PROPOSED, NOT ADOPTED (PH03-W02-I01, Content Domain R-01/R-02).
 *
 * Status: isolated proposal for the next coordinated native contract change (issue #79: "Combine reviewed native
 * additions in one coordinated subsequent contract version"). It is NOT part of native contract 1.5.0, does not change
 * BBF_STORAGE_SYNC_ABI (1), bbf_rev_ref, or any 1.5.0 function, and is not included by any other public header: a
 * consumer opts in by including this header. Delta, guards and rationale:
 * docs/development/phase03/workstreams/W02-I01-revision-restore/INTERFACE_DELTA.md.
 *
 * Every bbf_<x> below is the 1:1 public form of the storage-private bb_<x> (src/storage/bb_storage_sync.h, section
 * "PH03-W02-I01", normative behaviour and status codes) with the 1.5.0 conventions of bbf_storage_sync.h: UTF-8, owned
 * char* (bbf_free), err may be NULL, out-parameters cleared on EVERY path. Guards: every bbf_rev_ref argument (input or
 * output) must have abi == BBF_STORAGE_SYNC_ABI and size >= sizeof(bbf_rev_ref) as compiled by the caller, else
 * BBF_E_ARG and nothing is read or written; a required input ref that is NULL is BBF_E_ARG. Stub configuration
 * (no SQLite): BBF_E_NOT_IMPLEMENTED. Revision identity is (kind, id, rev, sha256): the digest is always required. */
#ifndef BBF_STORAGE_REVISION_H
#define BBF_STORAGE_REVISION_H
#include "bbf/bbf_storage_sync.h"
BBF_EXTERN_C_BEGIN

#define BBF_STORAGE_REVISION_PROPOSAL 1   /* proposal marker, not a contract version */
#define BBF_STORAGE_SCHEMA_PROVENANCE 9   /* workspace schema step m0009 required by restore/undo */

/* revision state token: "available" | "tombstone" | "purged" | "mismatched" | "unavailable" (BBF_OK for each) */
BBF_API int   bbf_entity_revision_state(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id,
                                        const bbf_rev_ref *ref, char out_state[16], bbf_error *err);
/* exact read; unavailable -> BBF_E_NOT_FOUND, mismatched -> BBF_E_VERIFY; purged/tombstone returned with data null */
BBF_API char *bbf_entity_revision_get_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id,
                                           const bbf_rev_ref *ref, bbf_error *err);
/* R-02: bbf_entity_history_json rows + "payload" + "provenance" (the 1.5.0 function is unchanged) */
BBF_API char *bbf_entity_history_ex_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id,
                                         bbf_error *err);
/* compare: BBF_OK when the live head is exactly *expect; BBF_E_CONFLICT / BBF_E_STATE; out_head (may be NULL) */
BBF_API int   bbf_entity_head_check(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id,
                                    const bbf_rev_ref *expect, bbf_rev_ref *out_head, bbf_error *err);
/* manual restore of *source as a new revision on the exact current head *base (schema >= 9) */
BBF_API int   bbf_entity_restore(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id,
                                 const bbf_rev_ref *source, const bbf_rev_ref *base, const char *actor, bbf_rev_ref *out,
                                 char out_op_id[37], bbf_error *err);
/* compare-and-apply undo of the change whose result is *applied; expect_prev may be NULL (schema >= 9) */
BBF_API int   bbf_entity_undo(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id,
                              const bbf_rev_ref *applied, const bbf_rev_ref *expect_prev, const char *actor, bbf_rev_ref *out,
                              char out_op_id[37], bbf_error *err);

BBF_EXTERN_C_END
#endif
