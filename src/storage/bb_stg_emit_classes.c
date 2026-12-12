/* BB-SYNC-I01 — the registries of the canonical emission boundary (bb_stg_emit.h). This file is the ONE integration point
 * of every consumer: a workstream that needs an entity to stay on the device adds a bb_emit_class row, a contract
 * transition that adds members with x-since adds a bb_emit_gate row. No consumer filters link, enqueue, claim or push
 * itself. Adoption instructions (exact rows for PH07-PUB #120 and PH08-ANL #123):
 * docs/development/phase03/workstreams/W06-I04-canonical-sync/CONSUMER_ADOPTION.md. */
#include "bb_stg_emit.h"
#include "bb_stg_policy.h"   /* PH07-PUB: BB_STG_PUB_DRAFT_SCHEMA, BB_STG_PUB_UNRESOLVED_SQL */

/* local-only classes (ADMISSION04 OD-6). Discovery research is structurally local-only (own tables, never entity_head,
 * never the outbox) and needs no row.
 * PH07-PUB-INT03 (#120, CONSUMER_ADOPTION.md §2 at 44df926b): the local publication draft (document schema), the
 * explicitly publication-owned export (ownership marker written only by bb_stg_pub_attach and by the user's "Keep on
 * this device" resolution; never the registry row alone), and the held-pending legacy export whose ownership storage
 * cannot establish (PH07-PUB-INT02; released only by the user's explicit resolution, bb_stg_pub_resolve_asset).
 * PH08-ANL-INT01 (#123, CONSUMER_ADOPTION.md section 3): the Analytics classes, schema classification. Both schemas are
 * immutable at write (bb_stg_anl_policy_write "analytics_schema_immutable"), so the classification is stable (rule 2).
 * PUB-CR-01/02 and ANL-CR-01/02 stay unadmitted proposals; these rows keep those entities on the device.
 * BB-PRODUCT-INT05: union of both adoptions, rows byte-identical to each consumer's own. */
const bb_emit_class BB_STG_EMIT_CLASSES[] = {
    { "publication_draft", "PH07-PUB", "document", BB_STG_PUB_DRAFT_SCHEMA, NULL, "publication_local_dependency", NULL },
    { "publication_asset", "PH07-PUB", "asset", NULL, "pubown/asset/", "publication_local_dependency", NULL },
    { "publication_asset_unresolved", "PH07-PUB", "asset", NULL, NULL, "publication_asset_unresolved",
      BB_STG_PUB_UNRESOLVED_SQL("h.kind", "h.id", "h.workspace_id") },
    { "performance_record", "PH08-ANL", "document", "blueberry.performance_record.v1", NULL, NULL },
    { "analytics_findings", "PH08-ANL", "document", "blueberry.analytics_findings.v1", NULL, NULL },
};
const size_t BB_STG_EMIT_NCLASSES = sizeof BB_STG_EMIT_CLASSES / sizeof BB_STG_EMIT_CLASSES[0];

/* version-gated members. S-W06-1 (domain.v1 1.2.0, x-since 1.2.0): the four PLAN-03 PlanData members. */
static const char *const k_plan_s_w06_1[] = { "horizon_kind", "publishing_days", "item_format", "blocked_dates", 0 };
const bb_emit_gate BB_STG_EMIT_GATES[] = {
    { "plan.s_w06_1", "plan", "1.2.0", k_plan_s_w06_1, "plan_schema_unsupported" },
};
const size_t BB_STG_EMIT_NGATES = sizeof BB_STG_EMIT_GATES / sizeof BB_STG_EMIT_GATES[0];
