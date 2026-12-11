# PH03-W06-I01 — Batch admission proposal N-14..N-16 + schema delta S-W06-1 (PREPARED, NOT ADMITTED)

> **PH03-W06-I02 update (preview consistency closure, QA01 B-1..B-4).** N-14 now requires a `board_digest` taken from
> the same storage read snapshot as the preview (`bbf_board_snapshot_json`, part of candidate N-14) and recomputes it
> inside the write transaction before any write; the 1000-head list bound is gone (§3); boards above the provisional
> owner bound of 10 000 content + plan heads refuse `board_too_large`; S-W06-1 `blocked_dates[].kind` is an open string
> (§4). Still a separately tracked candidate: native contract 1.6.0 (and 1.5.0) untouched, nothing admitted.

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
| N-14 (I02) | `char *bbf_board_snapshot_json(bbf_store *s, const bbf_scope *sc, bbf_error *err)`; `int bbf_board_digest(bbf_store *s, const bbf_scope *sc, char out[65], int64_t *heads, bbf_error *err)` | `bb_board_snapshot_json`, `bb_board_digest` | idem | idem |

Structs (size/abi-gated exactly like N-1..N-13: `abi == 1 && size >= sizeof` of the v1 layout, else `BBF_E_ARG` and
nothing is read or written; out-parameters cleared on every path):

- `bbf_content_batch { abi, size, n (1..BBF_CONTENT_BATCH_MAX = 200), data_json[n], slot_dates[n] (YYYY-MM-DD or NULL),
  to_stage, nexpect, expect[nexpect] ({kind, id, rev, sha256}; rev 0 = must not exist), plan_id, plan_base
  (bbf_rev_ref*), plan_data_json, plan_approval_id, board_digest (I02, required) }`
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
   5. structural guards: `1 ≤ n ≤ 200`, data and `to_stage` present, `board_digest` present (64 lowercase hex),
      `nexpect ≤ 10 000 + 500` (else `board_too_large`, never truncated), slot dates valid, resulting PlanData.items ≤ 500
      (domain.v1 `maxItems`);
   6. **(I02) board digest**, checked last so the specific reasons above win: `bb_board_digest` is recomputed under the
      write lock and must equal the preview's `board_digest`; any difference → `stale_base` ("the board changed after
      the preview"), nothing written. Above 10 000 heads → `board_too_large`.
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
| `stale_base` | an expected head or the plan base moved / was deleted / an "absent" entity exists; (I02) the board digest differs: any content_item or plan head of the scope created, changed or deleted after the preview, including a plan created by a duplicate first Apply | `BBF_E_CONFLICT` |
| `board_too_large` | (I02) the scope holds more than 10 000 content_item + plan heads (live and deleted), or the expected-head list exceeds 10 500 | `BBF_E_STATE` |
| `forbidden` | authority lacks `write` (or `approve` for N-15), e.g. linked viewer | the shared authority check's rc (`bb_stg_authz`, unchanged) |
| `permission_unknown` | linked store, membership not yet verified | idem |
| `tombstoned` | N-15: the plan is not live in this scope | `BBF_E_STATE` |
| `approval_not_exact` | approval target ≠ the exact plan base, revoked or deleted | `BBF_E_STATE` |
| `linked_approval_unavailable` | any plan approval on a linked store (OD-PL-04) | `BBF_E_UNSUPPORTED` |
| per-item code | the N-10 path's own refusal (e.g. title length, unreachable stage) at item k | its rc, `failed_index = k` |

(rc mapping as implemented in `bb_stg_batch.c`; the codes are the stable part. Test builds only: `injected_failure` → `BBF_E_IO` from the BA-05 hook.)

## 3. Board-wide precondition: canonical board digest (I02; replaces the 1000-head list)

The QA01 verdict rejected the 1000-head list (D-B3 (a)): a head list can only express records that existed at preview
time, so content or a plan created after the preview, and anything past head 1000, went unchecked (B-1, B-2, B-3).

**Digest.** `bb_board_digest` = SHA-256 (lowercase hex) over the canonical byte string

```
bb.board_digest.v1\n
scope\t<workspace_id>\t<brand_id>\n
<kind>\t<id>\t<rev>\t<revision sha256>\t<0 live | 1 deleted>\n     one line per head, kind in {content_item, plan},
...                                                            exactly this scope, live AND deleted, ORDER BY kind, id (bytewise)
count\t<number of head lines>\n
```

Every field comes from a closed alphabet without TAB/LF (kind tokens, 36-character ids, decimal, 64 hex, 0/1), so the
representation is unambiguous; the count line makes any truncation visible. Computed on demand from `entity_head`: no
table, no migration, no schema change.

**Snapshot.** `bbf_board_snapshot_json` opens ONE read transaction (`BEGIN DEFERRED`; WAL gives every statement in it the
same snapshot) and returns `{"format":"bb.board_digest.v1","board_digest","heads","content_items":[...],"plans":[...]}`
(live envelopes as `bbf_entity_list_json`). PLAN-03 builds its preview rows, the stored plan and the digest it passes to
Apply from this one object, so the rows shown and the digest checked describe the same state.

**Application.** `board_digest` is required. Inside `BEGIN IMMEDIATE`, after the other preconditions and before the first
write, the digest is recomputed and compared: mismatch → `stale_base`, zero writes. This closes B-1 (creation after the
preview), B-2 (a duplicate first Apply of one preview: the first application changed the board, so the second is
stale; two processes released together → exactly one commits) and B-3 (no list bound). Independently generated plans
from a fresh valid preview remain supported: there is no one-plan-per-workspace rule.

**Bound.** `BBF_BOARD_MAX` / `BB_BATCH_BOARD_MAX` = **10 000** heads (provisional owner number): above it the snapshot,
the digest and the application refuse `board_too_large` (localized EN/FA in PLAN-03, Apply disabled). Records are never
omitted. The per-row expected heads stay as diagnostics that name the exact record that changed; `bb_plan_apply` now
sends every live board head (no 1000 cap), and the storage list bound is 10 500 (board + rows) with the same refusal.

**Scope note.** Approval entities are not board heads: the plan approval stays an exact separate precondition (N-15/16).
If a caller already holds `bbf_tx_begin`, the batch becomes a savepoint in the caller's transaction (QA01 note).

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
| `blocked_dates` | array (≤ 64) of `{start_date: Date, end_date: Date (≥ start, span ≤ 366 days), kind: string, pattern ^[a-z][a-z0-9_]{0,63}$ (open: known values holiday \| day_off \| crew_unavailable \| equipment_unavailable \| travel \| other), note?: string ≤ 200 code points}` | typed blocked dates. **I02 resolution (QA01 D-B2):** `kind` is an OPEN string, not a closed enum, so "kept verbatim" is schema-valid. Readers keep an unknown schema-valid kind verbatim, show it as stored and write it back unchanged; new user input offers (and the model accepts) only the six known values. A stored kind outside the pattern (not a string, too long, other characters) is not rewritten: Save and Apply refuse `blocked_kind_unreadable` and the plan stays exactly as stored. |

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
| BA-05 (I02) | k-of-n injection at **every** k = 0..n (n = 6) |
| BA-07L (I02) | every k = 0..n on a **linked** verified-editor store: items, revisions, plan revisions and queued ops unchanged |
| BA-10 (I02) | board digest: canonical form recomputed independently in SQL; deterministic; moves on content/plan create, update, delete (tombstone counted); not on approvals or another brand; snapshot carries the same digest |
| BA-11 (I02) | a SECOND connection creates / changes / deletes a content item or creates a plan after the preview → `stale_base`, zero writes, with no per-row heads (the digest alone); one changed digest character → `stale_base` |
| BA-12 (I02) | duplicate first Apply from one preview: two sessions sequentially, then two processes released together → exactly one commits (1 plan, n items) |
| BA-13 (I02) | a separate legitimate plan from a fresh preview commits |
| BA-14 (I02) | real `SQLITE_FULL` (`max_page_count`): every refusal leaves nothing, transaction state clean; commits once it fits |
| BA-15 (I02) | process death (`BBF_CRASH_AT`, exit 77) at after_preconditions / after_draft / after_item / after_plan / tx.before_commit, restart: nothing survives, integrity ok; the same application then commits |
| BA-16 (I02) | exactly 10 000 heads → snapshot + apply ok; 10 002 → `board_too_large` in digest, snapshot and application, zero writes; deleting does not lower the count; inventory past 10 500 → `board_too_large` |
| BA-17 (I02) | another connection commits INSIDE the snapshot: rows and digest still describe one state; the application made from it is stale; control: two separate reads straddling a commit disagree |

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
| D-B2 | Admit S-W06-1 | (a) add the four optional PlanData members as in §4 (I02: `blocked_dates[].kind` an open string, QA01 fix); (b) move them into a nested `builder` object; (c) reject → the members must be dropped (reopened plans lose blocked dates / days / format) |
| D-B3 | Board-wide precondition bound | **I02: implemented as QA01 recommended** — canonical board digest (§3) + explicit 10 000-head refusal (`board_too_large`); owner confirms the bound number (provisional 10 000) |
| D-B4 | Batch size bounds | confirm 200 items per application and PlanData.items ≤ 500 (domain.v1) |
| D-B5 | Test hook | confirm `bb_stg_test_batch_fail_at` stays compiled only under `BB_STG_TEST_HOOKS` (never in the shipped DLL) |
| W-5 | Linked plan approval | stays unavailable (OD-PL-04) until W-5 is decided; no change proposed here |

Mechanical steps on approval: move the header block into the admitted `include/bbf/` set, mirror in
`contracts/v1/native`, apply S-W06-1 to `domain.v1.json`, bump `BBF_CONTRACT_VERSION` once (owner's number), update the
`server-ci` pin, run the shared gates on the exact admission head.
