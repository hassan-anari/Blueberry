/* BB-SYNC-I01 — the CANONICAL storage emission boundary (storage-private; owner: storage).
 *
 * One mechanism decides what of a workspace may leave the device, for every caller and every path. It replaces the
 * module-specific filters (PLAN-03 link gate, PUB-I02 BB_STG_LOCAL_ONLY_SQL, ANL-I02 emission checkpoint) with one
 * declarative registry and one held-operation computation. Nothing here changes a public header, a contract file, the
 * outbox state machine (state-machines.v1 outbox_op) or the workspace schema: a held operation is an ordinary durable
 * 'pending' row that the claim/push paths do not select; nothing is ever rewritten, dropped or failed by the boundary.
 *
 * 1. Classification (what an entity IS)
 *    - local-only classes (bb_emit_class, BB_STG_EMIT_CLASSES in bb_stg_emit_classes.c): an entity is local-only when
 *      ANY stored revision of (kind, id) carries data.schema == schema_id (schema classification; stable because a
 *      class's schema is immutable at write), or a storage-managed ownership marker "<marker_prefix><id>" exists in
 *      workspace_setting (ownership classification). A local-only entity is never queued by link, never enqueued by a
 *      local write (refused fail-closed, BBF_E_UNSUPPORTED "local_only"), and an op of it that an older build queued is
 *      held (reason local_only).
 *    - held-pending classes (BB-SYNC-I02, QA01-C1: bb_emit_class with hold_cond set, schema_id and marker_prefix NULL): an
 *      entity whose entity_head row h satisfies hold_cond and that no local-only class claims is UNRESOLVED: it is NOT
 *      local-only. Its local writes are enqueued normally (never refused by the boundary); its ops are held (reason
 *      ownership_unresolved) and every op that structurally references it or follows it on the same entity is held
 *      (reason dependency); link is refused "<dependency_refusal>: ... (ownership_unresolved, class <name>)" while a
 *      live never-acknowledged one exists. Explicit local ownership (a local-only class) takes precedence. When hold_cond
 *      stops matching (the user allowed it to sync) its ops are sendable in their original order, unchanged.
 *      Three ownership states result: unresolved (ownership_unresolved) / explicit local (local_only) / allowed (ordinary).
 *    - version-gated members (bb_emit_gate, BB_STG_EMIT_GATES): an op whose revision data carries any listed member of
 *      its kind is emitted only when the capability evidence (2.) establishes blueberry.domain >= since. Otherwise it is
 *      held (reason version_gated): kept exactly as stored, counted, never sent, never rewritten.
 * 2. Capability evidence (bound, fresh, fail closed)
 *    The evidence is {origin, account_id, tenant_id, domain_version, read_ms} recorded by the composition root from a
 *    real GET /capabilities answer of `origin` (bb_sync_capability_record), bound to the authenticated account and
 *    tenant of that origin's session (the record is "unbound" until both are known), stored durably in the reserved
 *    workspace setting BB_STG_EMIT_CAP_KEY (callers cannot write it: bb_stg_setting_reserved) AND held in the store
 *    handle as this process's session evidence. It establishes compatibility only when ALL hold:
 *      - this handle recorded it in this process (a restart, a re-open, a workspace switch and another handle start
 *        with none: unknown until the next real capabilities read);
 *      - the durable record still equals the session (same origin, version, read_ms: a newer record or an invalidation
 *        by another handle wins);
 *      - it is bound (account and tenant known) and, for a linked/paused workspace, account and tenant equal the
 *        workspace's sync_state (link: the account/tenant being linked);
 *      - it was not invalidated (bb_sync_capability_invalidate: failed capabilities read, sign-out, origin change,
 *        workspace close/switch, stream reset);
 *      - the version parses as x.y.z and is >= the gate's since.
 *    Any other case is "unknown" and fails closed. The legacy key "sync.server.domain_version" is no longer read by
 *    anything and is reserved (no caller can set compatibility by writing a setting).
 * 3. Structural dependencies
 *    An op whose revision data STRUCTURALLY references (BB_STG_EMIT_REF_TREE / BB_STG_EMIT_REF_COND: the schemas'
 *    reference members, depends_on items, RevisionRef ids) an entity that is local-only, or an entity with a held op
 *    (earlier in the queue, or never acknowledged at all), is held (reason dependency, blocker = the root held op or
 *    the local-only id). Holds propagate transitively and along each entity's own op order, so an incompatible op can
 *    never let a later dependent op escape. Free text containing an id is not a reference.
 * 4. Application points (all in storage; every caller passes through them)
 *    link (bb_sync_link): bb_stg_emit_link_check inside the link transaction BEFORE anything is updated or queued:
 *      refuses "plan_schema_unsupported"-style "version_gated: ..." (BBF_E_INCOMPATIBLE) when a never-acknowledged live
 *      entity carries gated members and the evidence for THIS account/tenant is not compatible, and
 *      "local_dependency: ..." (BBF_E_STATE) when a never-acknowledged synchronisable entity references a local-only
 *      one; local-only entities are excluded from the queue (temp.bb_emit_lo).
 *    enqueue (bb_stg_enqueue_rev, bbf_outbox_enqueue): bb_stg_emit_enqueue_check refuses a local-only entity.
 *    claim (bbf_outbox_claim) and push (bb_sync_push_begin): bb_stg_emit_prepare materialises temp.bb_emit_held for
 *      the workspace inside the caller's write transaction; the claim predicates add BB_STG_EMIT_NOT_HELD("o").
 *    diagnostics: bb_stg_emit_held_json (per op), bb_stg_emit_summary_json (counts), bb_sync_capability_json.
 */
#ifndef BB_STG_EMIT_H
#define BB_STG_EMIT_H
#include "bb_storage_sync.h"
#include <stddef.h>

#define BB_STG_EMIT_FORMAT "bb.emit.v1"
#define BB_STG_EMIT_CAP_KEY "syncap/v1"                       /* reserved workspace setting: the durable evidence */
#define BB_STG_EMIT_CAP_NS "syncap/"
#define BB_STG_EMIT_LEGACY_VERSION_KEY "sync.server.domain_version"   /* I03 key: reserved, never authoritative */

/* reasons (stable tokens; diagnostics, refusals and tests use them verbatim) */
#define BB_EMIT_LOCAL_ONLY "local_only"
#define BB_EMIT_VERSION_GATED "version_gated"
#define BB_EMIT_DEPENDENCY "dependency"
#define BB_EMIT_UNRESOLVED "ownership_unresolved"

/* a class row. Exactly one of schema_id / marker_prefix / hold_cond is set. hold_cond is appended (BB-SYNC-I02): a row
 * written with the six earlier fields leaves it NULL (C zero-initialisation) and keeps its meaning exactly; the storage
 * target compiles bb_stg_emit_classes.c with -Wno-missing-field-initializers (src/storage/CMakeLists.txt) so such rows
 * (PH08-ANL #123 on d57530f8) are accepted under -Wall -Wextra -Werror. New rows spell all seven fields. */
typedef struct bb_emit_class {
    const char *name;            /* stable token, e.g. "publication_draft" */
    const char *owner;           /* owning workstream, e.g. "PH07-PUB" (diagnostics) */
    const char *kind;            /* entity kind the class applies to */
    const char *schema_id;       /* schema classification: data.schema of any revision (and of data about to be written) */
    const char *marker_prefix;   /* ownership classification: workspace_setting k = marker_prefix || id (storage-managed) */
    const char *dependency_refusal;  /* reason token leading a link refused for a reference to this class (NULL:
                                      * "local_dependency"), so a consumer keeps its EN/FA reason, e.g.
                                      * "publication_local_dependency"; the message always also names local_dependency */
    const char *hold_cond;       /* BB-SYNC-QA01 C-1 (optional, appended: existing 6-field rows are unchanged): a
                                  * "held pending the user" class, NOT local-only. SQL boolean over the entity_head row
                                  * aliased h (h.kind, h.id, h.workspace_id); schema_id and marker_prefix are NULL. A
                                  * matching entity's ops are enqueued normally and HELD (reason ownership_unresolved),
                                  * dependants held as for any held op, link refused with dependency_refusal; a local
                                  * write is never refused by the boundary. When the condition stops matching (the user
                                  * resolved it) the ops become sendable in their original order. */
} bb_emit_class;

/* version-gated members of one kind */
typedef struct bb_emit_gate {
    const char *name;            /* stable token, e.g. "plan.s_w06_1" */
    const char *kind;
    const char *since;           /* blueberry.domain version that first carries the members ("1.2.0") */
    const char *const *members;  /* top-level members of the revision data, NULL-terminated */
    const char *refusal;         /* reason token of a refused link / write ("plan_schema_unsupported", I03 compatible) */
} bb_emit_gate;

/* the registries (bb_stg_emit_classes.c): the ONE integration point of every consumer */
extern const bb_emit_class BB_STG_EMIT_CLASSES[];
extern const size_t BB_STG_EMIT_NCLASSES;
extern const bb_emit_gate BB_STG_EMIT_GATES[];
extern const size_t BB_STG_EMIT_NGATES;

/* structural references of a revision body D (an SQL expression of a JSON object): the string atoms that ARE references
 * by the schemas (contracts/v1/schemas/domain.v1.json and the native schemas): members asset_id, document_id,
 * transcript_id, content_id at any depth, the items of depends_on, and the id of a RevisionRef-shaped object (kind + rev
 * beside id: ApprovalData.target, PlanData.derived_from, ...). json_tree never parses a string. (Canonical form of
 * PUB-INT01 BB_STG_REF_TREE / BB_STG_REF_COND, which #120 replaces by these on adoption.) */
#define BB_STG_EMIT_REF_TREE(D, T) " json_tree(" D ") " T " "
#define BB_STG_EMIT_REF_COND(D, T) \
    "(" T ".type='text' AND (" T ".key IN ('asset_id','document_id','transcript_id','content_id')" \
    " OR (" T ".key='id' AND " T ".path<>'$' AND json_type(" D ", " T ".path||'.kind')='text' AND json_type(" D ", " T ".path||'.rev')='integer')" \
    " OR (json_type(" D ", " T ".path)='array' AND " T ".path LIKE '%.depends_on')))"

/* claim/push predicate: op alias A is not held (requires bb_stg_emit_prepare in the same transaction) */
#define BB_STG_EMIT_NOT_HELD(A) " AND " A ".op_id NOT IN (SELECT op_id FROM temp.bb_emit_held)"

/* ------------------------------------------------------------------ capability evidence */
enum { BB_EMIT_CAP_UNKNOWN = 0, BB_EMIT_CAP_COMPATIBLE = 1, BB_EMIT_CAP_INCOMPATIBLE = 2 };
/* records a real GET /capabilities answer of `origin` (non-empty, <= 255 bytes). domain_version NULL/"" = the server
 * advertised none (unknown). account_id / tenant_id: the authenticated identity of the same origin's session, NULL/""
 * while not known yet (the record is then unbound = unknown). Durable + this handle's session. */
int bb_sync_capability_record(bbf_store *s, const char *origin, const char *domain_version, const char *account_id, const char *tenant_id,
                              bbf_error *err);
/* invalidates the evidence (durable record state "invalidated" with reason, session cleared). reason: a short token
 * ("capabilities_failed", "signed_out", "origin_changed", "workspace_closed", "stream_reset", ...). Idempotent. */
int bb_sync_capability_invalidate(bbf_store *s, const char *reason, bbf_error *err);
/* the decision for `since` (e.g. "1.2.0"); account/tenant NULL = the workspace's linked identity (local: none required
 * beyond being bound). why (may be NULL, >= 96 bytes): the reason token of an unknown/incompatible answer;
 * version (may be NULL, >= 24 bytes): the recorded version ("" none). */
int bb_sync_capability_check(bbf_store *s, const char *since, const char *account_id, const char *tenant_id, char *why, char *version);
/* {"format":"bb.emit.v1","state":"compatible|incompatible|unknown","reason":..,"origin":..,"domain_version":..,
 *  "account_id":..,"tenant_id":..,"read_at":..,"session":bool,"gates":[{"name","since","state"}]} owned */
char *bb_sync_capability_json(bbf_store *s, bbf_error *err);

/* ------------------------------------------------------------------ classification */
/* 1 when (kind, id) is local-only by its stored history / ownership marker, or when data_json (may be NULL) carries a
 * class schema of that kind; the matching class is returned in *cls (may be NULL) */
int bb_stg_emit_local_only(bbf_store *s, const char *kind, const char *id, const char *data_json, const bb_emit_class **cls);
/* 1 when data_json of `kind` carries a member of a gate; the gate in *gate (may be NULL) */
int bb_stg_emit_gated(bbf_store *s, const char *kind, const char *data_json, const bb_emit_gate **gate);

/* ------------------------------------------------------------------ application points */
/* link: inside bb_sync_link's write transaction, before anything is updated or queued; also fills temp.bb_emit_lo */
int bb_stg_emit_link_check(bbf_store *s, const char *account_id, const char *tenant_id, bbf_error *err);
/* enqueue: BBF_OK, or BBF_E_UNSUPPORTED "local_only: ..." (nothing queued) */
int bb_stg_emit_enqueue_check(bbf_store *s, const char *kind, const char *id, const char *data_json, bbf_error *err);
/* claim/push: (re)builds temp.bb_emit_lo and temp.bb_emit_held for the workspace in the caller's write transaction.
 * BBF_E_DB when the computation cannot run: the caller then claims NOTHING (fail closed). */
int bb_stg_emit_prepare(bbf_store *s, bbf_error *err);
/* [{"op_id","seq","entity","entity_id","rev","op","reason","blocker"}...] held ops of the scope (brand "" = workspace
 * scope ops); owned */
char *bb_stg_emit_held_json(bbf_store *s, const bbf_scope *sc, bbf_error *err);
/* {"format":"bb.emit.v1","held":N,"local_only":a,"version_gated":b,"dependency":c,"ownership_unresolved":u,
 *  "local_only_entities":k,"ownership_unresolved_entities":p,
 *  "capability":<bb_sync_capability_json>} for the whole workspace; owned */
char *bb_stg_emit_summary_json(bbf_store *s, bbf_error *err);

/* "x.y.z" >= "a.b.c" (decimal parts, <= 6 digits each); 0 for anything unparsable (fail closed) */
int bb_stg_emit_version_ge(const char *v, const char *since);

#ifdef BB_STG_TEST_HOOKS
/* tests only: an extra local-only class (NULL removes it), so the mechanism is proven on #119 where no product class is
 * registered yet (Publishing and Analytics register theirs in bb_stg_emit_classes.c on adoption) */
void bb_stg_test_emit_class(const bb_emit_class *extra);
/* tests only (BB-SYNC-I02): up to 4 extra classes at once (NULL / 0 removes them), after the registered rows, so the three
 * ownership states (schema class, marker class, hold_cond class) are proven together as a consumer registers them */
void bb_stg_test_emit_classes(const bb_emit_class *const *extra, size_t n);
/* tests only: drop this handle's session evidence as a process restart would (the durable record stays) */
void bb_stg_test_emit_forget_session(bbf_store *s);
#endif
#endif
