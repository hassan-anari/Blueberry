/* C-STORAGE PRIVATE: Analytics module classification and write policy (PH08-ANL-I02; proposals ANL-CR-01/02, NOT
 * admitted). Not a public header: not under include/bbf, no BBF_API, no contract version, no new DocumentKind.
 *
 * MODULE CLASSIFICATION (reason "local_only", the reason ADMISSION04 reserves for #120/#123 in the one storage emission
 * filter owned by storage). A `document` is ANALYTICS-LOCAL-ONLY when ANY stored revision of it, or the data being
 * written, carries data.schema == BB_STG_ANL_RECORD_SCHEMA (a performance record) or BB_STG_ANL_FINDINGS_SCHEMA (an
 * unadmitted findings interchange; the product never stores one, the class exists so that none can ever be emitted).
 * The classification is stable: a document never changes into or out of these schemas (refused below), so a stored
 * history decides it for every revision, live or deleted.
 *
 * This module adds NO outbox filter and changes NO claim/push/link SELECT. Until the shared emission filter exists
 * (ADMISSION04 "one storage emission filter with reasons local_only and version_gated; owner: storage"), the
 * classification is enforced FAIL-CLOSED at the canonical storage emission points through ONE checkpoint,
 * bb_stg_anl_emission_check():
 *   - write  (bb_stg_policy_write -> bb_stg_anl_policy_write): a local write of a classified document is refused
 *            unless the workspace link_state is exactly 'local' (never linked): BBF_E_UNSUPPORTED "local_only". Nothing
 *            is written and no op is queued. Origins "remote"/"adopt" never reach the policy (they are not emissions).
 *   - link   (bb_sync_link, inside its write transaction, before any op is queued): refused BBF_E_STATE "local_only"
 *            while the workspace holds a live classified document (the link stays local; nothing queued). Deleted
 *            classified documents are never queued by link (baseline: tombstones of never-synchronised entities are
 *            not queued), so they do not block it.
 *   - resume (bb_sync_resume) and push generation (bb_sync_push_begin, bbf_outbox_claim): refused BBF_E_STATE
 *            "local_only" while any non-succeeded op of a classified document exists (only a pre-I02 build or a
 *            foreign writer could have queued one). The op is kept, visible and never discarded or rewritten.
 * Every check runs in SQL over the stored state, so it holds across restart, reconnect, logout/login and every handle.
 *
 * CONSUMPTION. When the storage-owned emission filter lands, BB_STG_ANL_LOCAL_ONLY_SQL is registered as its
 * `local_only` member and the link/resume/push refusals above are replaced by the filter's holding (records stay in
 * the workspace, the link proceeds). The exact adoption delta is docs/development/phase08/anl-i02/EMISSION_ADOPTION.md.
 *
 * WRITE POLICY of a performance record (BB_STG_ANL_RECORD_SCHEMA), applied by storage to every local writer
 * (bbf_entity_create/update, autosave commit, restore, undo, conflict resolution):
 *   - shape: doc_kind "note"; content_id a canonical id of a content item of THIS workspace and brand (FORBIDDEN for
 *     another brand); a create needs a live content item;
 *   - identity (ANL-CR-01, F08): body.content = {id == content_id, rev >= 1, sha256} naming a revision that exists in
 *     the content item's stored history (create); content_id, doc_kind, schema, body.platform and body.content are
 *     immutable across revisions ("analytics_identity_immutable");
 *   - provenance: body.provenance.source == "manual_entry", verified_by_user == true, provider_fetched == false
 *     ("analytics_provenance"); anything else (unverified, provider, unknown source) is refused;
 *   - metrics: body.metrics members views..follows each null or an integer 0..BB_STG_ANL_METRIC_MAX, at least one
 *     integer ("analytics_metrics");
 *   - a performance record is an OBSERVATION of its content item, not a deliverable: it neither demotes approved
 *     content nor is refused for scheduled/published content (the deliverable rule of brief/document/asset children
 *     does not apply to the classified class).
 * A findings-schema document is never accepted while linked and is otherwise an ordinary local note. */
#ifndef BB_STG_ANL_H
#define BB_STG_ANL_H
#include "bbf/bbf_storage.h"

#define BB_STG_ANL_RECORD_SCHEMA "blueberry.performance_record.v1"
#define BB_STG_ANL_FINDINGS_SCHEMA "blueberry.analytics_findings.v1"
#define BB_STG_ANL_REASON "local_only"
#define BB_STG_ANL_METRIC_MAX 1000000000000LL

/* the module classification as an SQL predicate over (kind K, id I); usable in any statement of the workspace db */
#define BB_STG_ANL_LOCAL_ONLY_SQL(K, I) \
    "(" K "='document' AND EXISTS (SELECT 1 FROM entity_revision anl_r WHERE anl_r.kind='document' AND anl_r.id=" I \
    " AND anl_r.data IS NOT NULL AND json_valid(anl_r.data) AND json_extract(anl_r.data,'$.schema') IN ('" \
    BB_STG_ANL_RECORD_SCHEMA "','" BB_STG_ANL_FINDINGS_SCHEMA "')))"

struct bb_stg_head;

/* 1 when (kind, id) is classified by its stored history, or (document) data_json carries a classified schema */
int bb_stg_anl_local_only(bbf_store *s, const char *kind, const char *id, const char *data_json);

/* the single emission checkpoint (see above). point: "link" | "resume" | "push". BBF_OK, BBF_E_STATE "local_only: ...",
 * or BBF_E_DB when the check cannot run (fail closed). */
int bb_stg_anl_emission_check(bbf_store *s, const char *point, bbf_error *err);

/* the write side, called by bb_stg_policy_write inside the writer's transaction. *handled = 1 when the entity is
 * classified (the caller then skips the deliverable rule for children). BBF_OK or a refusal (nothing written). */
int bb_stg_anl_policy_write(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const char *op,
                            const struct bb_stg_head *h, const char *data_json, int *handled, bbf_error *err);

/* diagnostics/tests: [{"id","schema","content_id","deleted":bool,"held_ops":N}, ...] classified documents of the scope */
char *bb_stg_anl_local_only_json(bbf_store *s, const bbf_scope *sc, bbf_error *err);
#endif
