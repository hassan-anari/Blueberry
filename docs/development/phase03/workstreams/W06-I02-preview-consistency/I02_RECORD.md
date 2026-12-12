# PH03-W06-I02 — Final Preview Consistency Closure: record

**Verdict: READY-FOR-PLAN-BUILDER-FINAL-ADMISSION** — executable head `257794d35e0d815f68ba497e4ea37aa2be292cff`
(branch `phase03/plan-builder-w06`, Draft PR #119), every gate green on that exact head.

Input: QA01 verdict https://github.com/hassan-anari/Blueberry/pull/119#issuecomment-7620341060 (BLOCKED: B-1..B-3 +
B-4 evidence) on executable `933c6069`, records `ac2165c8`. Preserved unchanged: the batch transaction implementation
(one `BEGIN IMMEDIATE`, per-item savepoint path, rollback), stage policy, authority checks, UI layouts and navigation.
Native contract 1.6.0 / 1.5.0 untouched; N-14..N-16 and S-W06-1 stay separately tracked candidates; nothing admitted,
nothing promoted.

## A — B-1..B-3 closed

| Item | Change |
|---|---|
| Canonical board digest | `bb_board_digest` (`src/storage/bb_stg_batch.c`): SHA-256 over `bb.board_digest.v1\n`, `scope\t<ws>\t<brand>\n`, one `<kind>\t<id>\t<rev>\t<sha256>\t<0/1 deleted>\n` per content_item and plan head of the exact scope (live and deleted, ORDER BY kind, id bytewise), `count\t<n>\n`. Closed alphabets, no separators inside fields: unambiguous; the count exposes truncation. Computed from `entity_head` (no table, no migration). |
| Same snapshot | `bbf_board_snapshot_json` (candidate N-14 addition): ONE read transaction yields digest, heads, live content rows and plans. PLAN-03 `load()` builds rows, stored plan and digest from it (`bb_plan_snapshot_load`). |
| Recomputed under the write lock | `bb_content_create_staged_batch` requires `board_digest`; after the other preconditions and before the first write it recomputes the digest inside `BEGIN IMMEDIATE`; mismatch → `stale_base`, zero writes. |
| No truncation | `bb_plan_apply` sends every live board head (the 1000 cap is gone); storage list bound 10 500 (board + rows); above → `board_too_large`, never truncated. |
| Bound | `BBF_BOARD_MAX` = `BB_BATCH_BOARD_MAX` = `BB_PLAN_BOARD_MAX` = 10 000 (provisional owner number). Digest, snapshot and application refuse `board_too_large` above it; PLAN-03 shows it as its own state (EN/FA), Apply disabled and refused. Deleted heads count. |
| Duplicate first Apply | Closed by the digest: the first application changes the board, any second application of the same preview is `stale_base`. Two processes released together: exactly one commits. |
| Separate plans | No one-plan-per-workspace rule: a fresh valid preview creates a further plan record (BA-13, P12). |

## B — approval and schema

- Approval panel: "Plan settings approved: exact revision rN" + "The approval covers the plan settings (horizon,
  publishing days, blocked dates, format), not item titles or which rows are selected."; Apply line says titles and
  selection are applied as shown and are not part of the approval; when the user typed a title or changed a selection
  the panel adds "You changed titles or the selection. Those changes have not been approved." (EN/FA).
- S-W06-1 `blocked_dates[].kind`: an OPEN string `^[a-z][a-z0-9_]{0,63}$` (six known values documented). Unknown valid
  stored kinds are shown and written back verbatim; new input offers/accepts only the six; a stored kind outside the
  pattern is never rewritten (Save/Apply refuse `blocked_kind_unreadable`, EN/FA). Proposal §4 updated.
- `BATCH_ADMISSION_PROPOSAL.md` (W06-I01 folder) updated in place: §1 surface, §2 precondition 6 and refusal table, §3
  digest replaces the 1000-head list, §4 kind, §5 tests, §6 D-B2/D-B3.

## C — permanent regression coverage

`tests/storage/test_storage_batch.c` **220/220** (was 87): BA-05 every k = 0..6; BA-07L every k = 0..3 on a linked
verified-editor store (items, revisions, plan revisions and queued ops unchanged); BA-10 digest (independent SQL
recomputation, determinism, create/update/delete/plan move it, approvals and other brands do not, tombstones counted);
BA-11 second-connection creation / revision change / deletion / plan creation after the preview → `stale_base` with the
digest alone; BA-12 duplicate first Apply (two sessions; two processes together → exits {0, 3}, 1 plan); BA-13 separate
plan from a fresh preview; BA-14 real `SQLITE_FULL` via `max_page_count` (refusals at +0, +1 pages leave nothing, clean
tx state; +2 commits whole); BA-15 process death at after_preconditions / after_draft / after_item / after_plan /
tx.before_commit (exit 77, restart: nothing survives, integrity ok; then commits); BA-16 exactly 10 000 heads ok,
10 002 → `board_too_large` everywhere, deleting does not lower the count, inventory > 10 500 refused; BA-17 a commit
from another connection INSIDE the snapshot: rows and digest still one state, application stale; control with two
separate reads shows the inconsistency the single snapshot removes.

`tests/ui/test_ui_plan_w06.c` **215/215** (was 157): P03 approval scope + edited-payload line; P10 `board_too_large`
(10 001 heads) page state, disabled + refused Apply, nothing written, EN and FA (RTL) text, PNGs; P11 FA `stale_base` after
a post-preview creation; P12 duplicate first Apply through the model (two sessions, one plan) + separate plan from a
fresh preview + page digest == storage digest; P13 kind preservation / `blocked_kind_unreadable` EN/FA.

Negative controls against the original candidate `933c6069` (`negative_controls_933c6069.c` in this folder, built in
place of `test_storage_batch.c` in a 933c6069 checkout, local zig cc): NC-1 creation after preview commits (B-1
reproduced), NC-2 duplicate first Apply commits twice → 2 plans (B-2 reproduced), NC-3 change to head 1001 with the
1000-head inventory commits (B-3 reproduced); 9/9. The same scenarios refuse on `257794d3` (BA-11, BA-12, BA-16).

## CI on the exact head `257794d3`

| Workflow | Run | Result |
|---|---|---|
| phase03-w06-plan (dedicated Windows) | [48790853641](https://github.com/hassan-anari/Blueberry/actions/runs/48790853641) | release + debug-asserts success; 8/8 suites each: test_storage_batch 220/220, test_ui_plan_w06 215/215, test_ui_plan_w06_window 23/23 (UIA invoke "Apply plan" OK, "Open Reel for Sat 12 Dec" OK, 20 window PNGs, 14 headless W06 PNGs), test_ui_plan_w04 132/132, test_ui_plan_w04_window 63/63, test_storage_policy_api 36/36, test_ui_router 348/348, test_ui_i18n 3883/3883 |
| phase03-cr002-linux (sanitizer gate) | [48790853526](https://github.com/hassan-anari/Blueberry/actions/runs/48790853526) | ASan+UBSan success (153/154; sole failure the pre-existing qa_dll DLL-13 G-4 diagnostic, classified by the gate; no sanitizer report; test_storage_batch 220/220, test_ui_plan_w06 215/215); gcc native strict 154/154 |
| phase03-build | [48790853480](https://github.com/hassan-anari/Blueberry/actions/runs/48790853480) | release 161/161, debug-asserts 161/161, stubs 67/67 |
| phase03-win-e2e | [48790853453](https://github.com/hassan-anari/Blueberry/actions/runs/48790853453) | success |
| contracts-v1 (push / PR), server-ci (PR) | 48790853580 / 48790862741, 48790862737 | success (contracts untouched) |

Artifacts (Actions API digests): `blueberry-w06-win64-257794d35e0d` sha256:da80455ccaf416320ee29bc4a0a15287e6116994884062ddd3d8ef5e59b50dbf;
`blueberry-w06-evidence-release-1` sha256:3f7fbf8229e250b836baede5aafcad9a6b949bc50c76d00dbf55b02673f24b1f;
`blueberry-w06-evidence-debug-asserts-1` sha256:84ba2d481111069ec273a8765a529acb708569b2433677c1d84bf21ac1793686;
`cr002-linux-sanitizers-1` sha256:9b871d04702ff14c0eadffdf0ee17a5994068491cc9fdf8685c9643d0495d6ef;
`cr002-linux-native-1` sha256:eb70393acb32d560bbce19ae671424b5c6f46ff45c488acccaf3f6e07f80906f.

## Notes
- BA-16 / P10 fill the board with labelled fixture rows (one API-created item's revision + head rows cloned under new ids
  in SQL); 10 000 API creates take minutes on slow disks and the digest reads exactly these tables either way.
- With `board_too_large` the page still lists the proposed slots (no board to diff against) but marks the state, disables
  Apply and refuses it; nothing is written.
- Local sandbox only: `test_file` (core, untouched) fails identically on 933c6069 (filesystem), UI suites time out under
  `-j4`; CI is authoritative and green.

## Remaining owner obligations (unchanged, not engineering blockers)
D-B1 (separate additive transition after 1.6.0), D-B2 (S-W06-1 with the open kind), D-B3 (confirm 10 000), D-B4, D-B5,
W-5 (OD-PL-04), G-OWNER physical test, O-1..O-7, schema 9 / m0009.
