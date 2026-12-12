/* PH03-W02-I02 storage-private: content-stage gate, authority, transitions, approval, brief uniqueness (bb_stg_policy.c).
 * Not a public interface (no include/bbf header; proposal only, INTERFACE_DELTA.md N-7..N-12). */
#ifndef BB_STG_POLICY_H
#define BB_STG_POLICY_H
#include "bb_storage_sync.h"

/* permission_cache_max_age: owner decision D-1 APPROVED (2026-12-10, OWNER_DECISION_D1.md): a cached linked-workspace
 * authority is valid for at most seven days (604800 s) after its last server confirmation; older -> unknown/read-only
 * ("stale") until /me confirms the role again. Pinned: no build may override it (O-8; enforced here and by
 * tests/storage/test_storage_d1.c D1-01). Applies only to linked workspace operations that need verified membership:
 * never-linked local workspaces are the device owner with no authority record and no expiry (local-first boundary). */
#if defined(BB_AUTHORITY_MAX_AGE_MS) || defined(BB_AUTHORITY_MAX_AGE_S)
#error "BB_AUTHORITY_MAX_AGE is pinned by owner decision D-1 (604800 s); compile-time overrides are not permitted"
#endif
#define BB_AUTHORITY_MAX_AGE_S 604800LL
#define BB_AUTHORITY_MAX_AGE_MS (BB_AUTHORITY_MAX_AGE_S * 1000LL)
/* R01 B-2: tolerated backwards clock step (NTP correction) before a cached authority fails closed as clock_rollback */
#define BB_AUTHORITY_CLOCK_SKEW_MS (5LL * 60 * 1000)
/* R01 B-2: the reserved workspace_setting namespace (trusted internal authority management only; refused by the public
 * bbf_ws_setting_set and dropped from a restored backup) */
#define BB_AUTHORITY_NS "authority/"

/* gate(from, to, via, linked) -> "ok" or a refusal code (tests/storage/fixtures/content_stage_vectors.json) */
const char *bb_stage_gate(const char *from, const char *to, const char *via, int linked);
const char *bb_stage_create_gate(const char *stage);
/* B-1: the stage a conflict resolution based on the remote revision may write ("ok" or a refusal code) */
const char *bb_stage_resolution_gate(const char *remote, const char *local, const char *resolved, int linked);
const char *bb_stage_edge_event(const char *from, const char *to);   /* the edge's `on`, NULL when no edge */
const char *bb_role_actions(const char *role);                       /* " a b c " (roles.v1 order); contributor = editor */

typedef struct bb_authority {
    char basis[24];      /* local_owner | linked_cached | linked_live | unknown */
    char role[16];       /* "" when unknown */
    char account_id[37];
    char reason[32];     /* unknown: no_authority | awaiting_membership | other_account | signed_out | stale | future_dated |
                          * clock_rollback | unlink_unconfirmed */
    int64_t as_of_ms;
} bb_authority;
int bb_store_authority(bbf_store *s, bb_authority *out);
/* role NULL clears (-> unknown); live: confirmed by the server in this session (else cached); account must be the link's */
int bb_store_set_authority(bbf_store *s, const char *role, int live, const char *account_id, int64_t as_of_ms, bbf_error *err);
/* R01 B-2: only on a confirmed unlink (link_state unlinked) whose recorded binding equals account_id + device_id (the former
 * link's), with the user's explicit consent; the record is bound to this workspace, account and device and re-validated */
int bb_store_authority_reclaim_local(bbf_store *s, const char *account_id, const char *device_id, int user_consent, bbf_error *err);
int bb_stg_setting_reserved(const char *key);   /* 1 when key is in the reserved authority namespace */
char *bb_store_authority_json(bbf_store *s, bbf_error *err);
int bb_stg_authz(bbf_store *s, const char *action, bbf_error *err);   /* BBF_E_FORBIDDEN "permission_unknown:"/"forbidden:" */

int bb_content_stage_set(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t base_rev, const char *base_sha256,
                         const char *to_stage, bb_rev_ref *out, char out_op_id[37], bbf_error *err);
char *bb_content_stage_check_json(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t base_rev, const char *base_sha256,
                                  const char *to_stage, bbf_error *err);
int bb_content_create_staged(bbf_store *s, const bbf_scope *sc, const char *data_json, const char *to_stage, char out_id[37],
                             bb_rev_ref *out, bbf_error *err);
int bb_content_approve(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t displayed_rev, const char *displayed_sha256,
                       const char *approver, bb_rev_ref *out, char out_approval_id[37], char out_op_id[37], bbf_error *err);
char *bb_content_approval_state_json(bbf_store *s, const bbf_scope *sc, const char *content_id, bbf_error *err);
char *bb_brief_duplicates_json(bbf_store *s, const bbf_scope *sc, bbf_error *err);

/* PH07-PUB-I02 / INT01 publication local-only boundary (QA-B1/B2/M1; proposals PUB-CR-01/02, NOT admitted).
 * A LOCAL-ONLY entity is one whose body no admitted contract describes yet, so it must never reach the outbox:
 *   - a `document` any revision of which carries data.schema == BB_STG_PUB_DRAFT_SCHEMA (a local publication draft);
 *   - an `asset` that carries the PUBLICATION OWNERSHIP MARKER (workspace_setting "pubown/asset/<id>", bb_storage_pub.h),
 *     written only by the publication attach (bb_stg_pub_attach) for the new row it creates (an unmarked row is never
 *     adopted, also not by the recovery scan). INT01: a registry row alone no longer makes an asset local-only;
 *     admitted bbf_asset_register rows and asset entities keep their baseline behaviour exactly.
 * The classification is stable: the schema cannot be changed into or out of the draft schema; markers are never
 * removed and their namespace is reserved to storage. Enforced at the canonical layer: bb_sync_link never queues them,
 * the push / Phase 02 claim predicates never send an op of theirs (ops a pre-I02 build queued stay held, visible, never
 * discarded), and while a workspace is linked (or paused) every local write of them is refused ("publication_local_only").
 * A synchronisable write (or link) whose data REFERENCES a local-only id through a reference field of the domain /
 * native schemas (BB_STG_REFS_LOCAL_ONLY_SQL: *_id reference members, depends_on items, RevisionRef ids) is refused
 * ("publication_local_dependency"); the same UUID in free text, an escaped JSON string or any other member is not a
 * reference and is accepted. */
#define BB_STG_PUB_DRAFT_SCHEMA "blueberry.publication_draft.v1"
#define BB_STG_LOCAL_ONLY_SQL(K, I, W) \
    "((" K "='document' AND EXISTS (SELECT 1 FROM entity_revision lo_r WHERE lo_r.kind='document' AND lo_r.id=" I \
    " AND json_extract(lo_r.data,'$.schema')='" BB_STG_PUB_DRAFT_SCHEMA "')) OR (" K "='asset' AND EXISTS (SELECT 1 FROM workspace_setting lo_m" \
    " WHERE lo_m.k='pubown/asset/'||" I ")))"
/* structural references of a revision body D (SQL expression of a JSON object): the string atoms that ARE references by
 * the schemas (contracts/v1/schemas/domain.v1.json and the native schemas): members asset_id, document_id, transcript_id,
 * content_id (BriefData.references[], Transcript.source, SubtitleDocument.media/transcript, RenderRequest.source /
 * subtitle, Shot.script_ref, ...), the items of depends_on (CalendarEntryData), and the id of a RevisionRef-shaped
 * object (members kind + rev beside id: ApprovalData.target, PlanData.derived_from, Scene.script, RenderRequest.content).
 * BB_STG_REF_TREE(D, T) is the json_tree table to join as T; BB_STG_REF_COND(D, T) selects its reference atoms (T.atom).
 * Matching is by exact equality of the whole atom with an entity id; json_tree never parses a string, so an escaped
 * JSON document inside a string is text. */
#define BB_STG_REF_TREE(D, T) " json_tree(" D ") " T " "
#define BB_STG_REF_COND(D, T) \
    "(" T ".type='text' AND (" T ".key IN ('asset_id','document_id','transcript_id','content_id')" \
    " OR (" T ".key='id' AND " T ".path<>'$' AND json_type(" D ", " T ".path||'.kind')='text' AND json_type(" D ", " T ".path||'.rev')='integer')" \
    " OR (json_type(" D ", " T ".path)='array' AND " T ".path LIKE '%.depends_on')))"
/* PH07-PUB-INT02 legacy ownership boundary. An asset whose publication ownership is UNRESOLVED: it carries neither the
 * ownership marker nor an explicit resolution record ("pubown/resolution/<id>", written only by bb_stg_pub_resolve_asset
 * on the user's choice), no server ever acknowledged it, and a revision of a local publication draft of the same
 * workspace references it through a reference field (BB_STG_REF_COND: media[].asset_id). Typically an I02-era composer
 * attach that an I02-era draft uses; storage cannot tell it from an admitted caller's asset, so it is neither adopted
 * (marked local-only) nor transmitted: bb_sync_link refuses ("publication_asset_unresolved") until the user resolves
 * it, and the emission predicates hold its ops (never sent, never discarded). Every other asset keeps its baseline
 * behaviour exactly. */
#define BB_STG_PUB_UNRESOLVED_SQL(K, I, W) \
    "(" K "='asset' AND NOT EXISTS (SELECT 1 FROM workspace_setting un_m WHERE un_m.k IN ('pubown/asset/'||" I ",'pubown/resolution/'||" I "))" \
    " AND NOT EXISTS (SELECT 1 FROM entity_head un_h WHERE un_h.kind='asset' AND un_h.id=" I " AND un_h.synced_rev IS NOT NULL)" \
    " AND EXISTS (SELECT 1 FROM entity_revision un_r JOIN json_tree(un_r.data) un_t WHERE un_r.workspace_id=" W " AND un_r.kind='document'" \
    " AND un_r.data IS NOT NULL AND json_extract(un_r.data,'$.schema')='" BB_STG_PUB_DRAFT_SCHEMA "' AND un_t.atom=" I \
    " AND " BB_STG_REF_COND("un_r.data", "un_t") "))"
/* THE Publishing emission predicate (one filter, two reasons: local_only, unresolved): an entity / op matching it is
 * never queued by bb_sync_link and never selected by the push or Phase 02 claim. It is the single call-site expression
 * the canonical storage emission filter (ADMISSION04 B.4 / overlapping responsibilities) replaces on adoption. */
#define BB_STG_PUB_EMIT_HOLD_SQL(K, I, W) "(" BB_STG_LOCAL_ONLY_SQL(K, I, W) " OR " BB_STG_PUB_UNRESOLVED_SQL(K, I, W) ")"
/* 1 when (kind, id) is local-only by its stored history / ownership marker, or (document) data_json carries the schema */
int bb_stg_local_only(bbf_store *s, const char *kind, const char *id, const char *data_json);
/* link guard: BBF_OK, or BBF_E_STATE "publication_local_dependency: ..." when a never-synchronised live entity's revision
 * data structurally references a local-only id (BBF_E_DB when the check cannot run: fail closed) */
int bb_stg_local_dependency_check(bbf_store *s, bbf_error *err);
/* [{"kind","id","content_id"|null,"deleted":bool,"held_ops":N}, ...] local-only entities of the scope (diagnostics/tests) */
char *bb_stg_local_only_json(bbf_store *s, const bbf_scope *sc, bbf_error *err);
/* PH07-PUB-INT02 link guard: BBF_OK, or BBF_E_STATE "publication_asset_unresolved: asset <id>" when a live asset matches
 * BB_STG_PUB_UNRESOLVED_SQL (BBF_E_DB when the check cannot run: fail closed) */
int bb_stg_pub_unresolved_check(bbf_store *s, bbf_error *err);

/* internal hooks */
struct bb_stg_head;
int bb_stg_policy_write(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const char *op, const char *origin,
                        const struct bb_stg_head *h, const char *data_json, char **out_data, bbf_error *err);
int bb_stg_authority_on_link(bbf_store *s, bbf_error *err);
int bb_stg_after_revoke(bbf_store *s, const bbf_scope *sc, const char *content_id, bbf_error *err);
int bb_stg_demote(bbf_store *s, const bbf_scope *sc, const char *content_id, bbf_error *err);
#ifdef BB_STG_TEST_HOOKS
void bb_stg_test_legacy_stage_writes(bbf_store *s, int on);
/* R01 B-3: lets a test reach the approval binding layer (grant/check primitives) on a linked fixture, i.e. the records a
 * pre-R01 build could have written there; the product build always refuses them (linked_approval_unavailable) */
void bb_stg_test_linked_approval_primitives(bbf_store *s, int on);
#endif
#endif
