/* BB-SYNC-I01 — the registries of the canonical emission boundary (bb_stg_emit.h). This file is the ONE integration point
 * of every consumer: a workstream that needs an entity to stay on the device adds a bb_emit_class row, a contract
 * transition that adds members with x-since adds a bb_emit_gate row. No consumer filters link, enqueue, claim or push
 * itself. Adoption instructions (exact rows for PH07-PUB #120 and PH08-ANL #123):
 * docs/development/phase03/workstreams/W06-I04-canonical-sync/CONSUMER_ADOPTION.md. */
#include "bb_stg_emit.h"

/* local-only classes. #119 registers none: local_only is reserved for Publishing (#120) and Analytics (#123), which add
 * their rows here when they adopt this checkpoint (ADMISSION04 OD-6). Discovery research is structurally local-only
 * (own tables, never entity_head, never the outbox) and needs no row. The sentinel keeps the array non-empty in C89. */
const bb_emit_class BB_STG_EMIT_CLASSES[] = {
    { 0, 0, 0, 0, 0, 0 }
};
const size_t BB_STG_EMIT_NCLASSES = 0;

/* version-gated members. S-W06-1 (domain.v1 1.2.0, x-since 1.2.0): the four PLAN-03 PlanData members. */
static const char *const k_plan_s_w06_1[] = { "horizon_kind", "publishing_days", "item_format", "blocked_dates", 0 };
const bb_emit_gate BB_STG_EMIT_GATES[] = {
    { "plan.s_w06_1", "plan", "1.2.0", k_plan_s_w06_1, "plan_schema_unsupported" },
};
const size_t BB_STG_EMIT_NGATES = sizeof BB_STG_EMIT_GATES / sizeof BB_STG_EMIT_GATES[0];
