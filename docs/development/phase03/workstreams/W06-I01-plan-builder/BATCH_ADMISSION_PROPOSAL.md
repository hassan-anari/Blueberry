# PH03-W06-I01 — Batch admission proposal N-14..N-16 + schema delta S-W06-1 (PREPARED, NOT ADMITTED)

> **PH03-W06-I03 update (final plan contract compatibility, QA02 AC-1..AC-4, O-1, O-2).** S-W06-1 is now PREPARED on the
> branch exactly as the next coordinated additive admission would land it: the four PlanData members are in
> `contracts/v1/schemas/domain.v1.json` with `x-since: 1.2.0` (domain `x-contract.version` 1.1.0 → 1.2.0), the blocked
> kind is a six-value extensible enum (fallback `other`) in `policy/compat.v1.json`, the server writer accepts them and
> enforces the blocked-range rules in `domain.py`, and the `server-ci` contract pin covers the delta (§4). Native emits
> the members to a linked server only when it advertises `blueberry.domain >= 1.2.0` (§4.2). §7 is the final admission
> inventory and candidate ABI layout. **Nothing is admitted or promoted**: Native 1.6.0 (and 1.5.0) headers, ABI and
> `BBF_CONTRACT_VERSION` are unchanged; `include/bbf/bbf_content_batch.h` remains an opt-in candidate header.

> **PH03-W06-I02 update (preview consistency closure, QA01 B-1..B-4).** N-14 now requires a `board_digest` taken from
> the same storage read snapshot as the preview (`bbf_board_snapshot_json`, part of candidate N-14) and recomputes it
> inside the write transaction before any write; the 1000-head list bound is gone (§3); boards above the provisional
> owner bound of 10 000 content + plan heads refuse `board_too_large`; S-W06-1 `blocked_dates[].kind` is an open string
> (§4). Still a separately tracked candidate: native contract 1.6.0 (and 1.5.0) untouched, nothing admitted.

**Status: engineering candidate + proposal for the native-contract owner. Nothing here admits anything.**
`BBF_CONTRACT_VERSION` stays "1.5.0", `BBF_STORAGE_SYNC_ABI` stays 1, no admitted signature changes. (I03: `contracts/v1`
carries the prepared S-W06-1 domain 1.2.0 candidate delta, §4; the native mirror in `contracts/v1/native` is not
touched.) The candidate is tracked separately from (and is additive to) the W04-I01 proposal N-1..N-13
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

## 4. Schema delta S-W06-1 (PlanData members) — PREPARED on this branch (I03), not admitted

`contracts/v1/schemas/domain.v1.json` `PlanData` (`additionalProperties: false`) gains four OPTIONAL members, each
`x-since: "1.2.0"`; `x-contract.version` 1.1.0 → **1.2.0** (QA02 AC-1). A 1.1 document stays valid unchanged.

| Member | Writer schema (domain 1.2.0) | Written by PLAN-03 |
|---|---|---|
| `horizon_kind` | enum `week` \| `30_days` \| `custom` (extensible, fallback: derive from `horizon`) | the horizon chooser's choice (a 7-day custom range stays custom) |
| `publishing_days` | array of enum `mon`..`sun`, `uniqueItems: true`, `maxItems: 7` (items extensible, fallback: ignore the day, kept verbatim) | selected publishing weekdays (mirrored as `cadence.posts_per_week`) |
| `item_format` | `$ref ContentFormat` (existing extensible enum; PLAN-03 offers `reel`, `carousel`, `image`) | format of the items the plan creates |
| `blocked_dates` | array `maxItems: 64` of `{start_date: Date, end_date: Date, kind, note?: string maxLength 200}`, `additionalProperties: false`, required start/end/kind; `kind` = **six-value enum** `holiday` \| `day_off` \| `crew_unavailable` \| `equipment_unavailable` \| `travel` \| `other`, listed in `policy/compat.v1.json` `extensible_enums` with fallback `other` (AC-3) | typed blocked dates |

- **Reader / writer.** Writers (the server, and native when it emits) use the six kinds only. Readers use the generated
  reader profile: any token of `token_pattern ^[a-z][a-z0-9_.]{0,63}$` is accepted and kept verbatim. Native
  `bb_blk_kind_stored_ok` now matches that pattern exactly (`.` allowed, I03); an unknown valid stored kind is shown and
  written back unchanged; a stored kind outside the pattern is never rewritten (`blocked_kind_unreadable`).
- **Server structural rules (AC-4)**, `server/blueberry_server/domain.py` `plan_structural_errors`, applied by the one
  writer (`apply_op`: push, PUT, restore) after the writer schema: each blocked range `end_date >= start_date`
  (`blocked_range_reversed`) and spans at most **366** days inclusive (`blocked_range_too_long`), as
  `validation_failed` with the field pointer. `<= 64` ranges and unique `publishing_days` are schema rules. The same rule
  is the contract's semantic check for `Entity` examples (`tools/contracts/contractlib.py plan_blocked_errors`).
- **Contract artefacts:** valid example `examples/valid/entity-plan-builder.json`; invalid `entity-plan-days-duplicate`
  (uniqueItems), `entity-plan-blocked-reversed`, `entity-plan-blocked-span` (semantic); compat cases
  `plan-blocked-kind-future-token` (reader yes / writer no), `plan-blocked-kind-not-a-token` (no / no),
  `plan-builder-members-known`; emission cases x-since 1.2.0 to a 1.1.0 server (no) / 1.2.0 server (yes).
  `policy/compat.v1.json` 1.0.0 → 1.1.0 (three enum classifications added). `server-ci` pin
  (`docs/development/phase03/agents/F-BACKEND/CONTRACT_DELTA_P1_P2.sha256`) re-pinned to this delta (27 files).
- Horizon limits stay model rules (not schema): custom horizon ≤ 92 days, Gregorian years 2000–2100.

### 4.2 Native emission gate (AC-2)

`compat.v1.json` "emission": a client emits a member only when the server advertises a schema version ≥ its `x-since`.

- **Recording.** The composition root (`src/app/bbf_app_online.c`) parses `schemas["blueberry.domain"]` from every
  `GET /capabilities` answer (connect and every reconnect) and records it in the open workspace's setting
  `sync.server.domain_version` (also immediately before `bbf_sync_link`). Absent/unusable → `""` (unknown).
- **PLAN-03 Save and Apply** (`bb_plan_emit_check`, called by `bb_plan_save` and `bb_plan_apply` before any write):
  a **local** (never linked) workspace persists normally; a linked workspace needs the recorded version ≥ 1.2.0,
  otherwise `BBF_E_INCOMPATIBLE plan_schema_unsupported` with the EN/FA reason on the page (`pb.why.plan_schema_unsupported`),
  Save and Apply disabled, nothing written, nothing queued, the edited settings stay on the page. Unknown version →
  refused (fail closed). The plan settings are never silently dropped.
- **Later linking** (`bb_stg_plan_link_gate`, called by `bb_sync_link` inside its write transaction before anything is
  updated): when the recorded version is not ≥ 1.2.0 and a never-acknowledged live plan has a revision carrying any of
  the four members, the link is refused `plan_schema_unsupported` (`BBF_E_INCOMPATIBLE`): the workspace stays local, no
  op enters the outbox, the plan is unchanged; the account panel shows `pb.compat.link_refused` (EN/FA). A workspace
  without such a plan links exactly as before (no behaviour change for existing users). Linking to a 1.2.0 server
  queues the plan normally.
- N-14 itself (the storage primitive) is unchanged; the gate is the PLAN-03 client's emission rule plus the link gate.

## 5. Test evidence (real SQLite, isolated roots, no network, no mocks)

`tests/storage/test_storage_batch.c` — **259/259** at I03 (was 87 at I01, 220 at I02; local zig cc Linux aarch64; CI
results in `W06-I03-plan-contract-compat/I03_RECORD.md`). Every "nothing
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

UI-level: `tests/ui/test_ui_plan_w06.c` (PLAN-03 model + page on real storage, **319 checks** at I03; 157 at I01, 215
at I02) and the Windows window test
`tests/ui/test_ui_plan_w06_window.c` (Apply plan invoked through UIA, storage checked directly). Stub parity: the stub
returns `BBF_E_NOT_IMPLEMENTED` with outs cleared.

## 6. Owner decisions required

| Id | Decision | Options (recommendation first) |
|---|---|---|
| D-B1 | Admit N-14..N-16 (+ `bbf_board_snapshot_json`, `bbf_board_digest`) | **(b) recommended (QA02):** admit as ONE separate additive transition AFTER the frozen 1.6.0, not coupled to N-1..N-13; (a) admit in the coordinated transition together with N-1..N-13; (c) reject → PLAN-03 Apply stays engineering-only |
| D-B2 | Admit S-W06-1 | (a) amended (QA02): the four optional PlanData members as PREPARED in §4 (x-since 1.2.0, domain 1.2.0, extensible six-value kind, server structural rules, native emission gate §4.2); (b) move them into a nested `builder` object; (c) reject → the members must be dropped (reopened plans lose blocked dates / days / format) |
| D-B3 | Board-wide precondition bound | **I02: implemented as QA01 recommended** — canonical board digest (§3) + explicit 10 000-head refusal (`board_too_large`); owner confirms the bound number (provisional 10 000) **and acknowledges its permanence (§7.3)** |
| D-B4 | Batch size bounds | confirm 200 items per application and PlanData.items ≤ 500 (domain.v1) |
| D-B5 | Test hook | confirm `bb_stg_test_batch_fail_at` stays compiled only under `BB_STG_TEST_HOOKS` (never in the shipped DLL) |
| W-5 | Linked plan approval | stays unavailable (OD-PL-04) until W-5 is decided; no change proposed here |

Mechanical steps on approval: move the header block (I02 layout, §7.2) into the admitted `include/bbf/` set, mirror in
`contracts/v1/native` (including the `bb.board_digest.v1` byte string), bump `BBF_CONTRACT_VERSION` once (owner's number),
take the S-W06-1 domain 1.2.0 delta and its `server-ci` pin as prepared in §4 (I03; already on this branch — the QA
independent copy `server/qa_validation` still pins domain 1.1.0 and must be re-pinned by QA in the same admission), run
the shared gates on the exact admission head.

## 7. Final admission inventory and candidate ABI layout (I03, for the next coordinated additive admission)

### 7.1 Functions (all candidate, all stubbed `BBF_E_NOT_IMPLEMENTED` with outs cleared in the stub configuration)

| # | Function | Notes for the admitted header |
|---|---|---|
| 1 | `int bbf_content_create_staged_batch(bbf_store *, const bbf_scope *, const bbf_content_batch *, char (*out_ids)[37], bbf_content_batch_result *, bbf_error *)` | `board_digest` REQUIRED (`batch_invalid` when absent / not 64 lowercase hex); recomputed under the write lock (precondition 6) |
| 2 | `int bbf_plan_approve(bbf_store *, const bbf_scope *, const char *plan_id, const bbf_rev_ref *displayed, const char *approver, char out_approval_id[37], bbf_error *)` | unlinked only (OD-PL-04) |
| 3 | `char *bbf_plan_approval_state_json(bbf_store *, const bbf_scope *, const char *plan_id, bbf_error *)` | owned JSON |
| 4 | `char *bbf_board_snapshot_json(bbf_store *, const bbf_scope *, bbf_error *)` | one read transaction; `board_too_large` above 10 000 |
| 5 | `int bbf_board_digest(bbf_store *, const bbf_scope *, char out[65], int64_t *heads, bbf_error *)` | stub: `out[0]=0`, `*heads=0`; format `bb.board_digest.v1` (canonical byte string §3, to be mirrored verbatim in `contracts/v1/native`) |

### 7.2 Candidate ABI layout (only the I02 layout is admissible)

```
bbf_batch_expect         { const char *kind; const char *id; int64_t rev; const char *sha256; }
bbf_content_batch        { uint32_t abi, size; size_t n; const char *const *data_json; const char *const *slot_dates;
                           const char *to_stage; size_t nexpect; const bbf_batch_expect *expect; const char *plan_id;
                           const bbf_rev_ref *plan_base; const char *plan_data_json; const char *plan_approval_id;
                           const char *board_digest; }                    /* I02 layout: board_digest LAST */
bbf_content_batch_result { uint32_t abi, size; size_t created; long failed_index; char plan_id[37]; bbf_rev_ref plan_ref; }
```

Size gate `abi == 1 && size >= sizeof(v1 layout)`: an I01-layout caller (no `board_digest`) is refused `BBF_E_ARG`.
Admission must take exactly this layout as v1 — never two admitted layouts. The candidate header now states it, and the
expected-head bound: `BBF_BATCH_EXPECT_MAX = BBF_BOARD_MAX + 500 = 10 500` (compile-time equal to storage's
`BB_BATCH_EXPECT_MAX`; `BBF_BOARD_MAX == BB_BATCH_BOARD_MAX`, `BBF_CONTENT_BATCH_MAX == BB_BATCH_MAX` likewise).

Preserved bounds: **10 000** board heads (content_item + plan, live and deleted), **200** items per application,
**500** PlanData.items; expected-head inventory **10 500**.

### 7.3 Permanent tombstone-count consequence (D-B3, QA02 O-2)

Tombstones are never purged from `entity_head` (entities are tombstoned, never deleted; `entity_head_no_delete`), and
the bound counts live **and** deleted heads. Therefore a brand whose content_item + plan heads cross 10 000 can
**never** use Apply again — deleting items does not lower the count — until the owner changes the bound (or a later,
separately decided head-compaction design exists). PLAN-03 shows this as its own state (`board_too_large`, EN/FA, Apply
disabled). Evidence: P15 applies at exactly 10 000 heads, then the brand stays `board_too_large` after a deletion.

### 7.4 Test coverage at I03

- `test_storage_batch` **259/259**: BA-01..BA-17 unchanged + BA-18 link gate (absent / empty / 1.1.0 / 1.1.9 / `1.2` /
  `v1.2.0` / `1.2.0-rc1` recorded → refused, still local, no op, no authority row, plan unchanged; 1.2.0 → linked and
  the plan op queued; control: a 1.1 plan and a deleted PLAN-03 plan link as before).
- `test_ui_plan_w06` **319/319**: P01..P13 unchanged (P08 now records a 1.2.0 server) + P14 (old / unknown-version
  linked server refused EN/FA, nothing written or queued, settings kept; 1.2.0 accepted; reconnect 1.2.0 → 1.1.0 refused
  → 1.3.0 accepted; local persistence; later linking refused / accepted) + P15 (O-2: exactly 10 000 heads through
  `bb_plan_apply` with the full 10 000-head diagnostic inventory — a change of head 10 000 after the preview is named by
  the per-row diagnostic; the page's Apply commits at the bound; afterwards permanently `board_too_large`).
- Server `server/tests/test_w06_plan_schema.py` (7 tests): capabilities advertise domain 1.2.0; the members accepted
  and kept verbatim (push and PUT); schema bounds (unique days, 64/65 ranges, six kinds for writers, note ≤ 200,
  required dates); structural rules (reversed, 366 ok, 367 refused, nothing stored); reader keeps `festival.week`.
- `tools/contracts/validate.py`: all 13 checks pass with the new examples and compat cases.

