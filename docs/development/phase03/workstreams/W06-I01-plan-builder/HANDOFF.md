# PH03-W06-I01 — PLAN-03 Plan Builder product slice: HANDOFF

> **PH03-W06-I02 (final preview consistency closure): READY-FOR-PLAN-BUILDER-FINAL-ADMISSION** on executable head
> `257794d35e0d815f68ba497e4ea37aa2be292cff` — QA01 B-1..B-4 closed (canonical board digest from one read snapshot,
> recomputed under the write lock; 10 000-head `board_too_large`; duplicate first Apply refused; truthful approval scope;
> S-W06-1 open blocked kind), all gates green on that head. Record:
> [../W06-I02-preview-consistency/I02_RECORD.md](../W06-I02-preview-consistency/I02_RECORD.md). The I01 sections below
> are history.

Status: **READY-FOR-PLAN-BUILDER-ACCEPTANCE** — final executable head `933c606953ac79dba854b298c108f9dc379806b8`, all CI green on it. Full record: [I01_RECORD.md](I01_RECORD.md).

| | |
|---|---|
| Task | PH03-W06-I01 — PLAN-03 Plan Builder (horizons, typed blocked dates, preview diff, one Apply plan, atomic batch option A) |
| Branch | `phase03/plan-builder-w06` |
| Base | `origin/integration/w04-planning-int01` @ `f980c75cf2df6e0ffe59499c2412b5af7e625174` |
| Draft PR | https://github.com/hassan-anari/Blueberry/pull/119 |
| Normative inputs | `../W04-I01-board-detail/PLAN03_HANDOFF.md` §1–4, `INT01_RECORD.md`, `ADMISSION_PROPOSAL.md` (N-1..N-13, O-1..O-6), `R01_CLOSURE.md`; Issue #79 OD-CD-02 B, OD-PL-01..04; design `docs/design/layouts/PLAN-03-Plan-Builder-Review.png`, `docs/design/prototype/src/screens/03-planning.mjs` |
| Proposal | [BATCH_ADMISSION_PROPOSAL.md](BATCH_ADMISSION_PROPOSAL.md) — N-14..N-16, S-W06-1, 1000-head bound, owner decisions D-B1..D-B5 |

## Checkpoints (remote SHAs verified with `git ls-remote`)

| # | Remote SHA | Content |
|---|---|---|
| cp0 | `6a985e5c` | plan + handoff skeleton |
| cp1 | `22b32561` | N-14..N-16 storage candidate, `include/bbf/bbf_content_batch.h`, k-of-n hook, `test_storage_batch` 87/87 local |
| cp2 | `d9722fea` | PLAN-03 model `bb_plan.{h,c}`, page `bb_shell_plan.{h,c}`, route, 107 `pb.*` EN/FA strings, `test_ui_plan_w06` 155/157 local |
| cp3 | `a7cbc33e` | a11y fix: id-0 notes after non-widget text attached to the last widget (week headings, reason lines, proposed summary, blocked rows) — overwrote "Apply plan" at 1280×720; `test_ui_plan_w06` 157/157 local |
| cp4 | `a3611e7f`, `96316c43` | BATCH_ADMISSION_PROPOSAL.md (docs-only) |
| cp5 | `83930571` | opt-in UIA invoke-by-name (`bb_uia_walk_start_invoke`, `bb_shell_selftest_invokes`, route-NULL shots); `tests/ui/test_ui_plan_w06_window.c` |
| cp6 | `7871616c` | CI: new `phase03-w06-plan.yml` (W06 suites, Windows x64 portable deliverable + separate evidence); branch added to the push lists of phase03-build, phase03-cr002-linux, phase03-win-e2e (jobs unchanged) |
| cp7 | `933c6069` | gcc `-Wformat-truncation` fix in `test_ui_plan_w06.c` — **final executable head** |
| docs | (after `933c6069`) | I01_RECORD.md + this HANDOFF (docs-only) |

## Local results (Linux, zig cc; not CI)
- `test_storage_batch` 87/87 (BA-05 k = 0, 1, 3, 5, 6 of n = 6: storage unchanged each time).
- `test_ui_plan_w06` 157/157; `test_ui_router`, `test_ui_i18n`, `test_ui_plan_w04` pass.
- Windows sources (`bb_uia_selftest_win32.c`, `bb_shell.c` with `BB_UI_WIN32`, `test_ui_plan_w06_window.c`) pass
  `-fsyntax-only -Wall -Wextra -Wpedantic` for x86_64-windows-gnu; never executed locally (no Windows host).

## CI on the final head `933c6069` (details, job URLs and artifact SHA-256 in I01_RECORD.md §3–§4)
- phase03-w06-plan [48771328333](https://github.com/hassan-anari/Blueberry/actions/runs/48771328333): release + debug-asserts success (8/8 W06 suites; window test 23/23, UIA invokes OK).
- phase03-build [48771328434](https://github.com/hassan-anari/Blueberry/actions/runs/48771328434): release 154/154, debug-asserts 154/154, stubs 67/67.
- phase03-cr002-linux [48771328457](https://github.com/hassan-anari/Blueberry/actions/runs/48771328457): gcc native 154/154; ASan+UBSan success (pre-existing DLL-13 G-4 diagnostic).
- phase03-win-e2e [48771328769](https://github.com/hassan-anari/Blueberry/actions/runs/48771328769), contracts-v1 [48771328462](https://github.com/hassan-anari/Blueberry/actions/runs/48771328462) / [48771342158](https://github.com/hassan-anari/Blueberry/actions/runs/48771342158), server-ci [48771342378](https://github.com/hassan-anari/Blueberry/actions/runs/48771342378): success.
- Deliverable: [blueberry-w06-win64-933c606953ac](https://github.com/hassan-anari/Blueberry/actions/runs/48771328333/artifacts/16516167889) `86009037e704a1e0832467c59f5398458a5f3f365be1284b834b3cd68717b405` (exe `0e046feb…7ce4f`). Evidence: [blueberry-w06-evidence-release-1](https://github.com/hassan-anari/Blueberry/actions/runs/48771328333/artifacts/16516058221) `1f5fa8ac…994d2`, [blueberry-w06-evidence-debug-asserts-1](https://github.com/hassan-anari/Blueberry/actions/runs/48771328333/artifacts/16517486957) `7886fa1a…96d3`.

## Remaining obligations (finite)
1. Owner admission decision on N-14..N-16 and S-W06-1 (BATCH_ADMISSION_PROPOSAL.md D-B1..D-B5).
2. W-5 linked plan approval (unavailable, OD-PL-04).
3. G-OWNER physical test of PLAN-03.
4. Existing O-1..O-7 and schema 9 / m0009 release decisions.

## Exact next action
Owner review of PR #119 (Draft) and decisions D-B1..D-B5; then, on explicit merge approval, integrate into
`integration/w04-planning-int01` and re-run the shared gates on the combined head. No further engineering work is
pending on this branch.

## Commands
```
cmake -S . -B ../b06 -G Ninja -DCMAKE_C_COMPILER=zcc   # zig cc wrapper
ninja -C ../b06 && ../b06/tests/storage/test_storage_batch && ../b06/tests/ui/test_ui_plan_w06
```
