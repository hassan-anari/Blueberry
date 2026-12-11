# PH03-W06-I01 — Batch admission proposal N-14..N-16 + schema delta S-W06-1 (PREPARED, NOT ADMITTED)

**Status: engineering candidate + proposal for the native-contract owner. Nothing here admits anything.**
`BBF_CONTRACT_VERSION` stays "1.5.0", `BBF_STORAGE_SYNC_ABI` stays 1, `contracts/` is not touched, no admitted signature
changes. The candidate is tracked separately from (and is additive to) the W04-I01 proposal N-1..N-13
(`../W04-I01-board-detail/ADMISSION_PROPOSAL.md`); it does not depend on a 1.6.0 number being chosen.

Purpose: PLAN-03 "Apply plan" (PLAN03_HANDOFF §4, batch option A) needs one all-or-nothing application of a reviewed
plan to the board. Without N-14 the UI would have to loop the per-item N-10 path and could leave a half-applied plan.

## 1. Candidate surface (isolated, opt-in)

| Id | Public form (candidate) | Private implementation | Header | Stub |
|---|---|---|---|---|
| N-14 | `int bbf_content_create_staged_batch(bbf_store *s, const bbf_scope *sc, const bbf_content_batch *batch, char (*out_ids)[37], bbf_content_batch_result *out, bbf_error *err)` | `bb_content_create_staged_batch` (`src/storage/bb_stg_batch.c`) | `include/bbf/bbf_content_batch.h` (new, opt-in; no other public header includes it) | `src/storage/bbf_content_batch_stub.c` → `BBF_E_NOT_IMPLEMENTED`, outs cleared |
| N-15 | `int bbf_plan_approve(bbf_store *s, const bbf_scope *sc, const char *plan_id, const bbf_rev_ref *displayed, const char *approver, char out_approval_id[37], bbf_error *err)` | `bb_plan_approve` | idem | idem |
| N-16 | `char *bbf_plan_approval_state_json(bbf_store *s, const bbf_scope *sc, const char *plan_id, bbf_error *err)` | `bb_plan_approval_state_json` | idem | idem |

Structs (size/abi-gated exactly like N-1..N-13: `abi == 1 && size >= sizeof` of the v1 layout, else `BBF_E_ARG` and
nothing is read or written; out-parameters cleared on every path):

- `bbf_content_batch { abi, size, n (1..BBF_CONTENT_BATCH_MAX = 200), data_json[n], slot_dates[n] (YYYY-MM-DD or NULL),
  to_stage, nexpect, expect[nexpect] ({kind, id, rev, sha256}; rev 0 = must not exist), plan_id, plan_base
  (bbf_rev_ref*), plan_data_json, plan_approval_id }`
- `bbf_content_batch_result { abi, size, created, failed_index (-1 none/precondition, k item k, n the plan write),
  plan_id[37], plan_ref }`
- Marker `BBF_CONTENT_BATCH_CANDIDATE 1` (an engineering marker, not a contract version).

## 2. Semantics

### N-14 atomic plan application
One canonical storage transaction (`BEGIN IMMEDIATE … COMMIT`):

1. **Preconditions, all checked before any write**, on the state the caller's preview read:
   1. store authority lists `write` (`bb_stg_authz`, the same check the per-item path uses);
   2. every expected head `(kind, id)` is live, in scope and at exactly `(rev AND sha256)`; `rev == 0` = must not exist;
   3. the plan record (when `plan_id` is given) is at exactly `plan_base` (rev and sha256);
   4. the plan approval (when `plan_approval_id` is given) is an approval entity of this scope whose target is exactly
      `{kind:"plan", id:plan_id, rev:plan_base.rev, sha256:plan_base.sha256}`, not revoked, not deleted, on an
      **unlinked** store (OD-PL-02). A linked store refuses `linked_approval_unavailable` (OD-PL-04, until W-5);
   5. structural guards: `1 ≤ n ≤ 200`, data and `to_stage` present, `nexpect ≤ 1000`, slot dates valid, resulting
      PlanData.items ≤ 500 (domain.v1 `maxItems`).
2. **Writes**: each item goes through the accepted per-item path `bb_content_create_staged(data, to_stage)` (N-10,
   OD-CD-02 B: draft revision + one valid user transition; same authority, stage policy and title validation, nested
   savepoint). It never writes `/stage` directly, never creates `planned` directly, never overwrites an existing item.
3. **Plan record** (optional): created, or updated on the exact base, with one `PlanItem {content_id, slot_date}`
   appended per created item (references, never copies).
4. **Commit all, or nothing.** Any refusal rolls the whole transaction back: 0 content items, 0 revisions, no plan
   revision, no queued sync operation, `out_ids` and `out` cleared, `failed_index` set.

### N-15 exact local plan approval
Creates an approval entity (existing domain.v1 `ApprovalData`, immutable target/approver/granted_at) bound to
`{kind:"plan", id, rev, sha256}` of the displayed revision. Requires `approve`; the displayed ref must be the head
(else `stale_base`); unlinked stores only (`linked_approval_unavailable`).

### N-16 plan approval state
`{"plan_id","head":{"rev","sha256","deleted"},"linked","effective","approvals":[{"id","approver","granted_at",
"revoked_at","bound":{"rev","sha256"},"state"}]}`; `state` ∈ `effective | stale | revoked |
linked_approval_unavailable`, newest first. Any plan revision (including the one an application writes) makes an
earlier approval `stale`: an approval is never carried to content it did not see.

### Refusal codes (message prefix; rc in parentheses)
| Code | When | rc |
|---|---|---|
| `batch_invalid` | guards in 1.5 (counts, NULLs, dates, expected-head list; a malformed document → `BBF_E_FORMAT`) | `BBF_E_ARG` / `BBF_E_FORMAT` |
| `plan_too_large` | resulting PlanData.items > 500 | `BBF_E_ARG` |
| `stale_base` | an expected head or the plan base moved / was deleted / an "absent" entity exists | `BBF_E_CONFLICT` |
| `forbidden` | authority lacks `write` (or `approve` for N-15), e.g. linked viewer | the shared authority check's rc (`bb_stg_authz`, unchanged) |
| `permission_unknown` | linked store, membership not yet verified | idem |
| `tombstoned` | N-15: the plan is not live in this scope | `BBF_E_STATE` |
| `approval_not_exact` | approval target ≠ the exact plan base, revoked or deleted | `BBF_E_STATE` |
| `linked_approval_unavailable` | any plan approval on a linked store (OD-PL-04) | `BBF_E_UNSUPPORTED` |
| per-item code | the N-10 path's own refusal (e.g. title length, unreachable stage) at item k | its rc, `failed_index = k` |

(rc mapping as implemented in `bb_stg_batch.c`; the codes are the stable part. Test builds only: `injected_failure` → `BBF_E_IO` from the BA-05 hook.)

## 3. Board-wide precondition limit: 1000 expected heads

`BB_BATCH_EXPECT_MAX = 1000` (storage) and the public wrapper both refuse `nexpect > 1000` (`batch_invalid`). The PLAN-03
caller (`bb_plan_apply`, `src/ui/bb_plan.c`) builds the list as: **every preview row's head first** (all heads the
review diff was computed from: unchanged items, conflicts, title-duplicate sources), then the rest of the board's live
heads, de-duplicated, **up to 1000 in total**.

Consequence (stated plainly): on a board with more than ~1000 live content items, board heads beyond the cap that are
*not* in the preview are not preconditioned; a concurrent change to one of them does not refuse the application. Such
an item can only matter to the plan through a title collision, which the per-item path does not police. All heads the
reviewer actually saw are always checked (the preview is bounded by the 92-day horizon and the 200-item cap).
No data is overwritten in any case (the batch only creates).

Owner decision **D-B3** (below) chooses between keeping this bound, refusing Apply on boards above it, or replacing the
board-wide list with a single board-generation precondition in a later storage change.

## 4. Schema delta S-W06-1 (PlanData members) — proposal, not applied

`contracts/v1/schemas/domain.v1.json` `PlanData` has `additionalProperties: false` and the properties
`title, status, horizon, cadence, items, derived_from`. PLAN-03 writes four further members so a saved plan reopens
exactly as built. They are written today by the candidate only (storage does not schema-validate entity documents;
readers ignore unknown members). Admission needs these added to PlanData (all optional, additive):

| Member | Type | Written by PLAN-03 |
|---|---|---|
| `horizon_kind` | enum `week` \| `30_days` \| `custom` | the horizon chooser's choice (a 7-day custom range stays custom) |
| `publishing_days` | array of unique enum `mon`..`sun` | selected publishing weekdays (also mirrored as `cadence.posts_per_week`) |
| `item_format` | enum `reel` \| `carousel` \| `image` (the ContentItem `format` values PLAN-03 offers) | format of the items the plan creates |
| `blocked_dates` | array (≤ 64) of `{start_date: Date, end_date: Date (≥ start, span ≤ 366 days), kind: enum holiday \| day_off \| crew_unavailable \| equipment_unavailable \| travel \| other, note?: string ≤ 200 code points}` | typed blocked dates; an unknown stored `kind` is kept verbatim and shown as stored |

Horizon limits enforced in the model (not proposed as schema): custom horizon ≤ 92 days, Gregorian years 2000–2100.

## 5. Test evidence (real SQLite, isolated roots, no network, no mocks)

`tests/storage/test_storage_batch.c` — **87/87** (local zig cc, Linux; CI results in I01_RECORD.md). Every "nothing
written" claim is checked on the storage tables directly (`entity_head`, `entity_revision`, `pending_operation`).

| Case | Covers |
|---|---|
| BA-01 | guards: abi/size, n = 0, n > max, NULL data, bad slot date, plan_id without base → `BBF_E_ARG`, nothing written |
| BA-02 | success: n items via the per-item staged path (draft r1 + planned r2 each) + one new plan record with one PlanItem per item |
| BA-03 | plan update on the exact base appends; stale plan base → `stale_base`, nothing written |
| BA-04 | expected heads: other-writer change (rev AND sha), deletion, "absent" that exists → `stale_base`, nothing written |
| BA-05 | **k-of-n failure injection** (`bb_stg_test_batch_fail_at(k)`, test-only hook) |
| BA-06 | per-item policy refusal mid-batch (invalid title on item 2 of 4; unreachable stage) → 0 created |
| BA-07 | linked + unknown → `permission_unknown`; linked viewer → `forbidden:write`; linked verified editor applies (ops queued); plan approval on linked → `linked_approval_unavailable` |
| BA-08 | exact local plan approval: effective → reused by apply → the applied revision makes it stale → reuse on new base → `approval_not_exact`; stale approve → `stale_base`; revoked |
| BA-09 | durability across close + reopen |

BA-05 evidence lines (local run of cp3 source):

```
inject k=0 of n=6 (first item):        failed_index=0 created=0 content_items 7->7 revisions 20->20 plan_revisions 2->2 ops 0->0
inject k=1 of n=6:                     failed_index=1 created=0 content_items 7->7 revisions 20->20 plan_revisions 2->2 ops 0->0
inject k=3 of n=6:                     failed_index=3 created=0 content_items 7->7 revisions 20->20 plan_revisions 2->2 ops 0->0
inject k=5 of n=6 (last item):         failed_index=5 created=0 content_items 7->7 revisions 20->20 plan_revisions 2->2 ops 0->0
inject k=6 of n=6 (plan record write): failed_index=6 created=0 content_items 7->7 revisions 20->20 plan_revisions 2->2 ops 0->0
the same application without injection then commits 6 items + 1 plan revision
```

UI-level: `tests/ui/test_ui_plan_w06.c` (PLAN-03 model + page on real storage, 157 checks) and the Windows window test
`tests/ui/test_ui_plan_w06_window.c` (Apply plan invoked through UIA, storage checked directly). Stub parity: the stub
returns `BBF_E_NOT_IMPLEMENTED` with outs cleared.

## 6. Owner decisions required

| Id | Decision | Options (recommendation first) |
|---|---|---|
| D-B1 | Admit N-14..N-16 | (a) admit in the coordinated transition together with N-1..N-13 (one version bump, mirror in `contracts/v1/native`); (b) admit later separately; (c) reject → PLAN-03 Apply stays engineering-only |
| D-B2 | Admit S-W06-1 | (a) add the four optional PlanData members as in §4; (b) move them into a nested `builder` object; (c) reject → the members must be dropped (reopened plans lose blocked dates / days / format) |
| D-B3 | Board-wide precondition bound | (a) keep 1000 with the stated consequence; (b) refuse Apply when the board exceeds the bound; (c) later: one board-generation precondition instead of a head list |
| D-B4 | Batch size bounds | confirm 200 items per application and PlanData.items ≤ 500 (domain.v1) |
| D-B5 | Test hook | confirm `bb_stg_test_batch_fail_at` stays compiled only under `BB_STG_TEST_HOOKS` (never in the shipped DLL) |
| W-5 | Linked plan approval | stays unavailable (OD-PL-04) until W-5 is decided; no change proposed here |

Mechanical steps on approval: move the header block into the admitted `include/bbf/` set, mirror in
`contracts/v1/native`, apply S-W06-1 to `domain.v1.json`, bump `BBF_CONTRACT_VERSION` once (owner's number), update the
`server-ci` pin, run the shared gates on the exact admission head.
