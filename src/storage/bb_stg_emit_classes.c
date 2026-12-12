/* BB-SYNC-I01 — the registries of the canonical emission boundary (bb_stg_emit.h). This file is the ONE integration point
 * of every consumer: a workstream that needs an entity to stay on the device adds a bb_emit_class row, a contract
 * transition that adds members with x-since adds a bb_emit_gate row. No consumer filters link, enqueue, claim or push
 * itself. Adoption instructions (exact rows for PH07-PUB #120 and PH08-ANL #123):
 * docs/development/phase03/workstreams/W06-I04-canonical-sync/CONSUMER_ADOPTION.md. */
#include "bb_stg_emit.h"

/* local-only classes. local_only is reserved for Publishing (#120) and Analytics (#123) (ADMISSION04 OD-6), each adding
 * its rows here when it adopts this checkpoint. Discovery research is structurally local-only (own tables, never
 * entity_head, never the outbox) and needs no row.
 * PH08-ANL-INT01 (#123, CONSUMER_ADOPTION.md section 3): the Analytics classes, schema classification. Both schemas are
 * immutable at write (bb_stg_anl_policy_write "analytics_schema_immutable"), so the classification is stable (rule 2).
 * ANL-CR-01/02 stay unadmitted proposals; these rows keep both document schemas on the device. */
const bb_emit_class BB_STG_EMIT_CLASSES[] = {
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
