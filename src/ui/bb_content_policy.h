/* PH03-W04-I01 Content Domain product services (owner: B-UI, internal). PLAN-01 stage / approval controls and PLAN-04
 * revision history, exact comparison, restore and undo call ONLY the native 1.6.0 public forms
 * (include/bbf/bbf_content_policy.h N-7..N-13, include/bbf/bbf_storage_revision.h N-1..N-6), admitted with PR #115
 * (CONTRACT_DELTA_1_6_0.md). The N-12 authority writer is storage-private and never called here.
 *
 * Rules carried from PRODUCT_HANDOFF.md: a control is enabled only when the store authority view lists its action;
 * never-linked workspaces are the local owner (every local control, no sign-in, no expiry); linked approval, restore and
 * undo are unavailable (W-2..W-5); every refusal is the storage status + its reason code, and leaves nothing written;
 * no direct /stage write exists here. Main (UI) thread only. */
#ifndef BB_CONTENT_POLICY_H
#define BB_CONTENT_POLICY_H
#include "bb_content.h"

/* ---------------------------------------------------------------- authority (P-02 view) */
enum { BB_ACT_READ = 1u << 0, BB_ACT_WRITE = 1u << 1, BB_ACT_DELETE = 1u << 2, BB_ACT_APPROVE = 1u << 3, BB_ACT_EXPORT = 1u << 4 };
typedef struct bb_authz {
    int available;                   /* the authority view answered (0: candidate API unavailable -> fail closed: read only) */
    char basis[24];                  /* local_owner | linked_cached | linked_live | unknown */
    char role[16];
    char reason[32];                 /* unknown: awaiting_membership | stale | signed_out | other_account | future_dated | ... */
    unsigned actions;                /* BB_ACT_* */
    int linked;                      /* the workspace is linked (any linked_* basis or a linked unknown) */
} bb_authz;
int bb_content_authz(const bb_content_service *s, bb_authz *out, bbf_error *err);
/* the i18n key that explains an authority state to the user ("cnt.auth.<reason>"), NULL when nothing needs saying */
const char *bb_authz_reason_key(const bb_authz *a);

/* refusal reason code of a storage error: the leading [a-z_] token of its message ("stale_revision", "not_an_edge",
 * "linked_approval_unavailable", "permission_unknown", "forbidden", ...); "" when none */
void bb_refusal_code(const bbf_error *e, char *out, size_t cap);

/* ---------------------------------------------------------------- stage (N-7 / N-8) */
typedef struct bb_stage_verdict {
    int allowed;
    char from[24], to[24], event[48], reason[48];   /* reason: first refusal code ("" when allowed) */
    long long head_rev;
    char head_sha[65];
} bb_stage_verdict;
int bb_content_stage_check(const bb_content_service *s, const char *id, long long base_rev, const char *base_sha,
                           const char *to_stage, bb_stage_verdict *out, bbf_error *err);
/* exact-base move through the canonical policy; new head returned */
int bb_content_stage_move(const bb_content_service *s, const char *id, long long base_rev, const char *base_sha,
                          const char *to_stage, long long *new_rev, char new_sha[65], bbf_error *err);

/* ---------------------------------------------------------------- approval (N-9 / N-11 / admitted revoke) */
#define BB_APPROVALS_MAX 8
typedef struct bb_approval_row {
    char id[37], approver[96], state[32], granted_at[32];
    long long bound_rev;             /* 0: unbound */
} bb_approval_row;
typedef struct bb_approval_view {
    int loaded, rc;
    int effective;                   /* an effective approval bound to the CURRENT head exists */
    int claims_without;              /* stage_claims_approved_without_approval (pre-I02 data) */
    int n, total;                    /* newest BB_APPROVALS_MAX of total */
    bb_approval_row a[BB_APPROVALS_MAX];
    char head_stage[24];
    long long head_rev;
    int effective_idx;               /* index of the newest effective approval (-1 none) */
    int linked_unavailable;          /* some approval reads linked_approval_unavailable */
} bb_approval_view;
int bb_content_approval(const bb_content_service *s, const char *id, bb_approval_view *out, bbf_error *err);
int bb_content_approve_head(const bb_content_service *s, const char *id, long long rev, const char *sha, const char *approver,
                            long long *new_rev, char new_sha[65], bbf_error *err);
int bb_content_revoke(const bb_content_service *s, const char *approval_id, bbf_error *err);
/* the badge an approval state gets: "cnt.appr.<state>" */
const char *bb_approval_state_key(const char *state);

/* ---------------------------------------------------------------- revisions (N-1..N-6) */
typedef struct bb_rev_row {
    long long rev;
    char sha256[65], op[16], origin[16], created_at[32], stage[24];
    int on_head, deleted, purged;
    char restored_from[24];          /* provenance: "r<rev>" of a restore/undo source, "" otherwise */
    char kind_of[16];                /* provenance kind: restore | undo | "" */
} bb_rev_row;
/* newest cap rows of history_ex, oldest of them first (head last); *total = all rows */
int bb_rev_rows(const char *history_ex_json, bb_rev_row *out, int cap, int *total);
char *bb_content_history_ex(const bb_content_service *s, const char *kind, const char *id, bbf_error *err);
/* exact revision data object (owned JSON of the revision's "data", or NULL); *state = available | purged | tombstone | ... */
char *bb_content_revision_data(const bb_content_service *s, const char *kind, const char *id, long long rev, const char *sha,
                               char state[16], bbf_error *err);
/* field-level comparison of two data documents: one line per differing top-level member, "key" + both values
 * (strings shown as-is, other JSON compact); returns rows written (>= 0) */
typedef struct bb_diff_row { char key[48]; char a[512], b[512]; int only_a, only_b; } bb_diff_row;
int bb_content_diff(const char *data_a, const char *data_b, bb_diff_row *out, int cap, int *total);
int bb_content_head_check(const bb_content_service *s, const char *kind, const char *id, long long rev, const char *sha,
                          long long *head_rev, char head_sha[65], bbf_error *err);
int bb_content_restore(const bb_content_service *s, const char *kind, const char *id, long long src_rev, const char *src_sha,
                       long long base_rev, const char *base_sha, long long *new_rev, char new_sha[65], bbf_error *err);
int bb_content_undo(const bb_content_service *s, const char *kind, const char *id, long long applied_rev, const char *applied_sha,
                    long long prev_rev, const char *prev_sha, long long *new_rev, char new_sha[65], bbf_error *err);

/* ---------------------------------------------------------------- PRV-R06 content operations (admitted 1.4.0/1.5.0
 * bbf_entity_get_json / bbf_entity_update / bbf_entity_delete / bbf_entity_list_json; no new contract)
 *
 * Rename (PRV-012): the exact head the page shows (rev AND sha256) gets ONE content_item revision whose data is the
 * head's data with only /title replaced (every other member kept: stage, format, pillar, tags, unknown members). The
 * title is validated as at creation (1..500 code points, strict UTF-8). An unchanged title writes nothing (*unchanged).
 * A stale base, a deleted item, scheduled / published content (storage: publication_active /
 * published_content_protected) and the authority policy refuse with storage's reason; nothing is retried. Approved
 * content is returned to review by storage in that same revision (OD-CD-04); the page asks first. The id never
 * changes, so every link (brief, plan, calendar, documents, assets, approvals) keeps pointing at the same item. */
int bb_content_rename(const bb_content_service *s, const char *id, long long base_rev, const char *base_sha, const char *title,
                      long long *new_rev, char new_sha[65], int *unchanged, bbf_error *err);
/* Records that point at a content item (live, in scope). Delete (PRV-017) never cascades: only an item whose only
 * dependents are its own brief and approvals can be deleted; anything else (a post draft, a Director/Subtitle/Analytics
 * document, a media asset, a calendar entry, a plan item) blocks the delete and the user is told what and why
 * (Archive is offered instead). */
typedef struct bb_content_deps {
    int briefs, documents, assets, calendar, plans;
    int rc;                          /* BBF_OK when every list was read (a failed read blocks a delete) */
} bb_content_deps;
int bb_content_dependents(const bb_content_service *s, const char *id, bb_content_deps *out, bbf_error *err);
int bb_content_deps_blocking(const bb_content_deps *d);   /* documents + assets + calendar + plans, or 1 when unread */
/* PRV-R06-D02: permanent delete of a content_item is NOT admitted and fails closed. The admitted contracts (SPEC.md
 * Deletion, sync.v1 Blocked dependency_missing, the server's _check_refs/_check_stage_policy and the native
 * bb_stg_policy child rule) require a referenced content_item to EXIST, not to be LIVE: storage and server both accept a
 * new or updated brief/document/asset whose content_id names a tombstoned content_item. Enforcing "live parent" is a
 * new policy/contract admission (native storage + server writer + sync refusal code), an owner decision, so the UI
 * does not offer a delete that would let new work attach to deleted content. Archive stays. When the owner admits the
 * live-parent rule at both writers, build with BB_CONTENT_DELETE_ADMITTED=1 to restore the D01 atomic path. */
#ifndef BB_CONTENT_DELETE_ADMITTED
#define BB_CONTENT_DELETE_ADMITTED 0
#endif
/* Delete (PRV-017): one tombstone revision of content_item on the exact head (rev AND sha256) through the admitted
 * bbf_entity_delete; storage checks the "delete" authority and protects scheduled / published content. The exact-head
 * check, the dependent reads and the tombstone run in ONE storage transaction (bbf_tx_begin, BEGIN IMMEDIATE; PRV-R06-D01),
 * so no writer can add a dependent between the check and the write; any blocking dependent refuses with BBF_E_STATE
 * "has_dependents" and nothing is written. A delete cannot be undone (no resurrection, OD-RU); its history stays. Files on disk are never touched. */
/* Not admitted (BB_CONTENT_DELETE_ADMITTED 0): refuses with BBF_E_UNSUPPORTED "delete_not_admitted", nothing read or written. */
int bb_content_delete(const bb_content_service *s, const char *id, long long base_rev, const char *base_sha, bbf_error *err);
/* tests only: called inside the delete transaction after the dependent check, before the tombstone write */
void bb_content_delete_set_test_hook(void (*fn)(const char *content_id, void *ctx), void *ctx);

/* ---------------------------------------------------------------- card media (admitted bbf_entity_list_json("asset") +
 * bbf_asset_get_json). One entry per live asset bound to a content item, newest last. kind: image | video | audio | ...;
 * path/status come from the device-local asset registry when the asset entity's id is registered on this device (else
 * path is "" and no picture is drawn: a tile never pretends to show media it cannot read). */
typedef struct bb_media_row {
    char asset_id[37], content_id[37], kind[16], name[96], status[16];
    long long duration_us;           /* media_info.duration_us, 0 unknown */
    char path[1024];
} bb_media_row;
int bb_content_media(const bb_content_service *s, bb_media_row **out, int *n, bbf_error *err);   /* bbf_free(*out) */
#endif
