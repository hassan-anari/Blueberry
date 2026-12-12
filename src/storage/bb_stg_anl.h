/* C-STORAGE PRIVATE: Analytics write policy (PH08-ANL-I02; proposals ANL-CR-01/02, NOT admitted). Not a public header:
 * not under include/bbf, no BBF_API, no contract version, no new DocumentKind.
 *
 * EMISSION (PH08-ANL-INT01). What may leave the device is decided by the canonical storage emission boundary
 * (bb_stg_emit.h, BB-SYNC-I01) alone. Analytics registers two schema-classified local-only classes in
 * BB_STG_EMIT_CLASSES (bb_stg_emit_classes.c): "performance_record" (BB_STG_ANL_RECORD_SCHEMA) and "analytics_findings"
 * (BB_STG_ANL_FINDINGS_SCHEMA). The boundary never queues them at link, refuses them at enqueue, and HOLDS (durable,
 * counted, never sent, never rewritten) any op of them an older build queued, plus every op that structurally depends
 * on one. This module has no emission predicate, no checkpoint and no outbox filter of its own; the I02 interim
 * checkpoint (link/resume/push/claim refusals) was removed on adoption.
 *
 * SCHEMA IMMUTABILITY keeps the classification stable (CONSUMER_ADOPTION.md rule 2): a document never changes into or
 * out of either schema ("analytics_schema_immutable").
 *
 * LINKED WRITES. A local write of a classified document is refused unless the workspace link_state is exactly 'local'
 * (never linked): BBF_E_UNSUPPORTED "local_only" with the product's own wording, before the boundary's enqueue backstop.
 * Records written while local stay readable after linking; they are not added or edited while linked.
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

struct bb_stg_head;

/* the write side, called by bb_stg_policy_write inside the writer's transaction. *handled = 1 when the entity is
 * classified (the caller then skips the deliverable rule for children). BBF_OK or a refusal (nothing written). */
int bb_stg_anl_policy_write(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const char *op,
                            const struct bb_stg_head *h, const char *data_json, int *handled, bbf_error *err);

#endif
