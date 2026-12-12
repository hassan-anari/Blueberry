/* Blueberry atomic plan application + exact local plan approval — ADMITTED in native contract 1.7.0 (BB-PRODUCT-INT05,
 * owner decision OD-1 of BB-PRODUCT-ADMISSION04; engineering origin PH03-W06-I01..I03, proposals N-14..N-16).
 *
 * Status: part of native contract 1.7.0 (BBF_CONTRACT_VERSION "1.7.0"). Additive: BBF_STORAGE_SYNC_ABI (1), bbf_rev_ref
 * and every 1.6.0 signature are unchanged; no other public header includes this one (a consumer opts in) and
 * contracts/v1/native mirrors it byte for byte (test_native_mirror_bbf_content_batch.h). Layouts are pinned by
 * tools/contracts/native_abi_test.c (A-C2) and are identical on LP64 and LLP64 (int64_t failed_index, A-C1). Capacity
 * bounds (OD-5, OD-8): BBF_CONTENT_BATCH_MAX 200 items per application, 500 PlanData.items, BBF_BOARD_MAX 10000 heads,
 * BBF_BATCH_EXPECT_MAX 10500; the storage test hook exists only under BB_STG_TEST_HOOKS. Background record:
 * docs/development/phase03/workstreams/W06-I01-plan-builder/BATCH_ADMISSION_PROPOSAL.md; admission record:
 * docs/development/phase03/contracts/native-1.7.0/CONTRACT_DELTA_1_7_0.md.
 *
 * N-14 bbf_content_create_staged_batch: one canonical storage transaction for one plan application, all or nothing.
 *   Every precondition is checked BEFORE any write, on the state the caller's preview read: store authority lists "write";
 *   every expected head is at exactly (rev AND sha256) (rev 0 = must not exist); the plan record is at its exact base; the
 *   plan approval (when given) is an effective approval bound to exactly that base, on an unlinked store (OD-PL-02;
 *   linked: linked_approval_unavailable, OD-PL-04). Then each item goes through the accepted per-item path
 *   bbf_content_create_staged(data, to_stage) (OD-CD-02 B: draft + one valid transition, same authority and stage policy)
 *   and the plan record (optional) gets one PlanItem {content_id, slot_date} per created item. Any refusal rolls the
 *   whole application back: no content item, no plan revision, outs cleared. Refusal messages lead with a reason code
 *   ("stale_base", "forbidden", "permission_unknown", "approval_not_exact", "linked_approval_unavailable",
 *   "batch_invalid", "plan_too_large", "board_too_large", or the per-item path's own code). No existing content item is ever
 *   overwritten. I02: board_digest is REQUIRED and is recomputed inside the write transaction before any write: any
 *   content_item or plan head created, changed or deleted in the scope after the preview -> "stale_base", nothing
 *   written (this also refuses a second "first Apply" of the same preview: its plan record changed the board).
 * N-15 bbf_plan_approve: exact local approval of one plan revision: an approval entity (domain.v1 ApprovalData) whose
 *   target is {kind:"plan", id, rev, sha256}; requires "approve"; unlinked stores only.
 * N-16 bbf_plan_approval_state_json: {"plan_id","head":{"rev","sha256","deleted"},"linked","effective","approvals":[
 *   {"id","approver","granted_at","revoked_at","bound":{"rev","sha256"},"state"}]}, state in effective | stale |
 *   revoked | linked_approval_unavailable.
 *
 * Conventions are those of bbf_storage_sync.h 1.5.0: UTF-8, owned char* (bbf_free), err may be NULL, out-parameters
 * cleared on EVERY path; size-gated structs (abi == 1, size >= the v1 layout as compiled by the caller, else BBF_E_ARG and
 * nothing is read or written). Stub configuration (no SQLite): BBF_E_NOT_IMPLEMENTED, outs cleared. */
#ifndef BBF_CONTENT_BATCH_H
#define BBF_CONTENT_BATCH_H
#include "bbf/bbf_storage_sync.h"
BBF_EXTERN_C_BEGIN

#define BBF_CONTENT_BATCH_MAX 200       /* items per plan application */
#define BBF_BOARD_MAX 10000             /* PH03-W06-I02 provisional owner bound: content_item + plan heads of one scope */
/* PH03-W06-I03 (QA02 admission note): expected-head inventory bound enforced by storage (BB_BATCH_EXPECT_MAX):
 * nexpect <= BBF_BOARD_MAX + 500 (PlanData.items maxItems) = 10 500 diagnostic heads (every board head + the preview rows);
 * a larger inventory is refused as a whole with "board_too_large" (BBF_E_STATE), never truncated. */
#define BBF_BATCH_EXPECT_MAX (BBF_BOARD_MAX + 500)

/* Exact admitted v1 layout (native 1.7.0; BB-SYNC-I01, A-C1/A-C2; identical on LP64 Linux x64 and LLP64 Windows x64, maintained probe
 * tools/contracts/native_abi_test.c section "PLAN-03" and tests/storage/test_storage_batch.c BA-ABI):
 *   bbf_batch_expect          32: kind @0, id @8, rev @16, sha256 @24
 *   bbf_content_batch         96: abi @0, size @4, n @8, data_json @16, slot_dates @24, to_stage @32, nexpect @40,
 *                                 expect @48, plan_id @56, plan_base @64, plan_data_json @72, plan_approval_id @80,
 *                                 board_digest @88
 *   bbf_content_batch_result 152: abi @0, size @4, created @8, failed_index @16 (int64_t), plan_id @24 (37 B),
 *                                 plan_ref @64 (bbf_rev_ref, 88)
 * Admitted ABI layout (PH03-W06-I03, QA02; native 1.7.0): the v1 layout of bbf_content_batch is EXACTLY the I02 layout
 * below (board_digest last, required). It is the only admitted layout: the size gate (size >= sizeof) refuses an
 * I01-layout caller (no board_digest) with BBF_E_ARG; there is no second admitted layout. */

typedef struct bbf_batch_expect {
    const char *kind;                   /* entity kind ("content_item", "plan", ...) */
    const char *id;
    int64_t rev;                        /* 0: the entity must not exist */
    const char *sha256;                 /* required when rev > 0 */
} bbf_batch_expect;

typedef struct bbf_content_batch {
    uint32_t abi, size;                 /* abi = 1, size = sizeof(bbf_content_batch) */
    size_t n;                           /* 1..BBF_CONTENT_BATCH_MAX */
    const char *const *data_json;       /* n ContentItemData objects */
    const char *const *slot_dates;      /* n Gregorian YYYY-MM-DD dates or NULL (plan items) */
    const char *to_stage;               /* "planned" for a plan application */
    size_t nexpect;
    const bbf_batch_expect *expect;
    const char *plan_id;                /* NULL: plan_data_json (if any) creates a new plan record */
    const bbf_rev_ref *plan_base;       /* exact base of plan_id (size-gated) */
    const char *plan_data_json;         /* NULL: no plan write */
    const char *plan_approval_id;       /* NULL or an approval that must be exact on plan_base (unlinked only) */
    const char *board_digest;           /* I02, REQUIRED: "board_digest" of the bbf_board_snapshot_json the preview rendered */
} bbf_content_batch;

typedef struct bbf_content_batch_result {
    uint32_t abi, size;                 /* abi = 1, size = sizeof(bbf_content_batch_result) */
    size_t created;                     /* n on success, 0 on every refusal */
    int64_t failed_index;               /* -1 none / precondition; k item k; n the plan record write. BB-SYNC-I01 (A-C1):
                                         * fixed width, so the layout is 152 bytes, failed_index @16 (8 B), on LP64 and LLP64 */
    char plan_id[37];
    bbf_rev_ref plan_ref;               /* abi/size set by the callee */
} bbf_content_batch_result;

/* out_ids: n entries, each cleared on refusal */
BBF_API int   bbf_content_create_staged_batch(bbf_store *s, const bbf_scope *sc, const bbf_content_batch *batch, char (*out_ids)[37],
                                              bbf_content_batch_result *out, bbf_error *err);
BBF_API int   bbf_plan_approve(bbf_store *s, const bbf_scope *sc, const char *plan_id, const bbf_rev_ref *displayed, const char *approver,
                               char out_approval_id[37], bbf_error *err);
BBF_API char *bbf_plan_approval_state_json(bbf_store *s, const bbf_scope *sc, const char *plan_id, bbf_error *err);
/* PH03-W06-I02 (part of N-14): the preview snapshot and its board digest, from ONE storage read snapshot:
 * {"format":"bb.board_digest.v1","board_digest","heads","content_items":[...],"plans":[...]} (live envelopes, as
 * bbf_entity_list_json). The digest is SHA-256 over every content_item and plan head of the scope (kind, id, rev,
 * revision sha256, deleted) in (kind, id) order plus their count (canonical form: src/storage/bb_stg_batch.h).
 * Refuses "board_too_large" (BBF_E_STATE) above BBF_BOARD_MAX heads: nothing is ever omitted. */
BBF_API char *bbf_board_snapshot_json(bbf_store *s, const bbf_scope *sc, bbf_error *err);
BBF_API int   bbf_board_digest(bbf_store *s, const bbf_scope *sc, char out[65], int64_t *heads, bbf_error *err);

BBF_EXTERN_C_END
#endif
