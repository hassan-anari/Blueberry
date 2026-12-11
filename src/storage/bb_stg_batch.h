/* PH03-W06-I01 storage-private: atomic plan application (batch staged create) and exact local plan approval.
 * ENGINEERING CANDIDATE, NOT ADMITTED: proposals N-14 / N-15 / N-16 in
 * docs/development/phase03/workstreams/W06-I01-plan-builder/BATCH_ADMISSION_PROPOSAL.md. Public candidate form:
 * include/bbf/bbf_content_batch.h. Native contract 1.5.0 is unchanged.
 *
 * N-14 bb_content_create_staged_batch: ONE canonical storage transaction (BEGIN IMMEDIATE ... COMMIT) that
 *   1. checks every precondition BEFORE any write, on the state the caller's preview read:
 *      - authority: the store authority lists "write" (bb_stg_authz, the same check as the per-item path);
 *      - every expected head: (kind, id) at exactly (rev AND sha256), live and in scope; rev == 0 = "must not exist";
 *      - the plan record (when plan_id is given): head at exactly (plan_base_rev, plan_base_sha256);
 *      - the plan approval (when plan_approval_id is given): an approval entity of this scope whose target is exactly
 *        {kind:"plan", id:plan_id, rev:plan_base_rev, sha256:plan_base_sha256}, not revoked, not deleted, on an
 *        UNLINKED store (OD-PL-02); a linked store refuses linked_approval_unavailable (OD-PL-04, until W-5);
 *   2. creates every item through bb_content_create_staged(data, to_stage) - the per-item OD-CD-02 B path itself (draft
 *      revision + one valid user transition, same authority and stage policy, nested savepoint);
 *   3. optionally writes the plan record (create, or update on the exact base) with one PlanItem
 *      {content_id, slot_date} appended per created item (references, never copies);
 *   4. commits all of it, or nothing: any refusal rolls the whole transaction back (0 created items, no plan revision).
 *   Refusals carry a reason code as the message prefix ("stale_base: ...", "forbidden: ...", "permission_unknown: ...",
 *   "approval_not_exact: ...", "linked_approval_unavailable: ...", "batch_invalid: ...", or the per-item path's own).
 *   It never overwrites an existing content item, never writes /stage directly and never creates "planned" directly.
 * N-15 bb_plan_approve: an exact local approval of one plan revision = an approval entity (domain.v1 ApprovalData, the
 *   existing kind, immutable target/approver/granted_at) bound to {kind:"plan", id, rev, sha256}; unlinked only.
 * N-16 bb_plan_approval_state_json: {"plan_id","head":{"rev","sha256","deleted"},"linked":bool,"effective":bool,
 *   "approvals":[{"id","approver","granted_at","revoked_at","bound":{"rev","sha256"},"state"}]} with state in
 *   effective | stale | revoked | linked_approval_unavailable (newest first). */
#ifndef BB_STG_BATCH_H
#define BB_STG_BATCH_H
#include "bb_storage_sync.h"
#include <stddef.h>

#define BB_BATCH_MAX 200          /* items per plan application */
#define BB_PLAN_ITEMS_MAX 500     /* domain.v1 PlanData.items maxItems */
#define BB_BATCH_BOARD_MAX 10000  /* PH03-W06-I02 provisional owner bound: content_item + plan heads (live AND deleted) of
                                   * one workspace + brand scope a plan application may be preconditioned on; above it the
                                   * preview and the application refuse "board_too_large" (nothing is ever omitted) */
#define BB_BATCH_EXPECT_MAX (BB_BATCH_BOARD_MAX + BB_PLAN_ITEMS_MAX)   /* diagnostic per-row heads: every board head + rows */
#define BB_BOARD_DIGEST_FORMAT "bb.board_digest.v1"

/* PH03-W06-I03 (QA02 AC-2, later linking): the four PLAN-03 PlanData members (horizon_kind, publishing_days, item_format,
 * blocked_dates) are domain.v1 members with x-since 1.2.0. The composition root records the server's advertised
 * blueberry.domain version (GET /capabilities "schemas") in the workspace setting BB_STG_DOMAIN_VERSION_KEY (same key as
 * the PLAN-03 model's BB_PLAN_DOMAIN_VERSION_KEY). bb_stg_plan_link_gate is called by bb_sync_link inside its write
 * transaction BEFORE anything is updated or queued: when the recorded version is not >= 1.2.0 (older, or unknown: fail
 * closed) and a never-acknowledged live plan has a revision carrying any of the four members, the link is refused with
 * BBF_E_INCOMPATIBLE "plan_schema_unsupported: ..." - the workspace stays local, nothing enters the outbox, the plan is kept
 * exactly as stored. Workspaces without such a plan link exactly as before (no behaviour change for them). */
#define BB_STG_DOMAIN_VERSION_KEY "sync.server.domain_version"
#define BB_STG_PLAN_MEMBERS_SINCE "1.2.0"
int bb_stg_plan_link_gate(bbf_store *s, bbf_error *err);

/* PH03-W06-I02 board digest (closes QA01 B-1..B-3). The canonical byte string, hashed with SHA-256 (lowercase hex):
 *   "bb.board_digest.v1\n"
 *   "scope\t<workspace_id>\t<brand_id>\n"
 *   one line per head of kind content_item or plan in exactly that scope, live AND deleted, ordered by (kind, id) bytewise:
 *     "<kind>\t<id>\t<rev decimal>\t<revision sha256>\t<0 live | 1 deleted>\n"
 *   "count\t<number of head lines>\n"
 * Every field comes from a closed alphabet without TAB or LF (kind tokens, 36-char ids, decimal, 64 hex, 0/1), so the
 * representation is unambiguous; the count line makes truncation detectable. Computed on demand (no table, no migration).
 * bb_board_digest reads inside whatever transaction the caller holds; *heads gets the count even when it refuses
 * board_too_large (BBF_E_STATE, out cleared). */
int bb_board_digest(bbf_store *s, const bbf_scope *sc, char out[65], int64_t *heads, bbf_error *err);
/* the preview snapshot: ONE read transaction (or the caller's) yields
 *   {"format":"bb.board_digest.v1","board_digest":hex,"heads":n,"content_items":[live envelopes as bbf_entity_list_json],
 *    "plans":[live envelopes]}
 * so the rows a preview renders and the digest it passes to the application describe the same storage state.
 * Refuses board_too_large (BBF_E_STATE) above BB_BATCH_BOARD_MAX. owned, NULL on refusal. */
char *bb_board_snapshot_json(bbf_store *s, const bbf_scope *sc, bbf_error *err);

typedef struct bb_batch_expect {
    const char *kind;             /* "content_item" | "plan" | ... (entity kind) */
    const char *id;
    int64_t rev;                  /* 0: the entity must not exist */
    const char *sha256;           /* required when rev > 0 */
} bb_batch_expect;

typedef struct bb_batch_in {
    size_t n;                                 /* 1..BB_BATCH_MAX */
    const char *const *data_json;             /* n ContentItemData objects ("stage" is set by the staged path) */
    const char *const *slot_dates;            /* n Gregorian dates (YYYY-MM-DD) or NULL; used for the plan items */
    const char *to_stage;                     /* target stage of every item (the plan builder passes "planned") */
    size_t nexpect;
    const bb_batch_expect *expect;
    const char *plan_id;                      /* NULL/"" with plan_data_json: create a new plan record */
    int64_t plan_base_rev;                    /* exact base of plan_id */
    const char *plan_base_sha256;
    const char *plan_data_json;               /* NULL: no plan write; else the full new PlanData (items appended) */
    const char *plan_approval_id;             /* NULL: none; else must be exact on the plan base (unlinked only) */
    const char *board_digest;                 /* REQUIRED (I02): the preview snapshot's board digest; recomputed inside the
                                               * write transaction before any write, any difference -> stale_base */
} bb_batch_in;

typedef struct bb_batch_out {
    size_t created;               /* n on success, 0 on every refusal */
    long failed_index;            /* -1: none / a precondition; k: item k was refused; n: the plan record write */
    char plan_id[37];             /* plan record written ("" none) */
    bb_rev_ref plan_ref;
} bb_batch_out;

/* out_ids: n entries (each cleared on refusal); out may be NULL */
int bb_content_create_staged_batch(bbf_store *s, const bbf_scope *sc, const bb_batch_in *in, char (*out_ids)[37], bb_batch_out *out,
                                   bbf_error *err);
int bb_plan_approve(bbf_store *s, const bbf_scope *sc, const char *plan_id, int64_t rev, const char *sha256, const char *approver,
                    char out_approval_id[37], bbf_error *err);
char *bb_plan_approval_state_json(bbf_store *s, const bbf_scope *sc, const char *plan_id, bbf_error *err);

#ifdef BB_STG_TEST_HOOKS
/* failure injection (tests only): k in [0, n) refuses item k just before its write (after items 0..k-1 were written in
 * the transaction); k == n refuses the plan record write; -1 turns it off. Applies to every following batch call. */
void bb_stg_test_batch_fail_at(long k);
/* called inside bb_board_snapshot_json between the digest and the list reads (tests only; NULL turns it off): another
 * connection may commit here, and the snapshot must still describe one state */
void bb_stg_test_snapshot_hook(void (*fn)(void *), void *user);
#endif
#endif
