# PH03-W06-I01 — PLAN-03 Plan Builder product slice: HANDOFF

Status: **IN PROGRESS** — source complete through the Windows window test; CI not yet run on this branch.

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

| cp6 | (this commit) | CI: new `phase03-w06-plan.yml` (W06 suites, Windows x64 portable deliverable + separate evidence); branch added to the push lists of phase03-build, phase03-cr002-linux, phase03-win-e2e (jobs unchanged) |

## Local results (Linux, zig cc; not CI)
- `test_storage_batch` 87/87 (BA-05 k = 0, 1, 3, 5, 6 of n = 6: storage unchanged each time).
- `test_ui_plan_w06` 157/157; `test_ui_router`, `test_ui_i18n`, `test_ui_plan_w04` pass.
- Windows sources (`bb_uia_selftest_win32.c`, `bb_shell.c` with `BB_UI_WIN32`, `test_ui_plan_w06_window.c`) pass
  `-fsyntax-only -Wall -Wextra -Wpedantic` for x86_64-windows-gnu; never executed locally (no Windows host).

## Pending
1. CI workflow for W06 (Windows x64 portable deliverable + separate evidence artifacts), push, run, fix gcc/MinGW findings.
2. Final CI on the exact executable head: W06 workflow, phase03-build, phase03-cr002-linux, phase03-win-e2e, contracts-v1.
3. I01_RECORD.md + final HANDOFF + PR description (docs-only commits after the CI head).

## Exact next action
Watch the CI runs on the cp6 head (`tools: watch.sh SHA`); fix gcc/MinGW findings; re-run on the final head.

## Commands
```
cmake -S . -B ../b06 -G Ninja -DCMAKE_C_COMPILER=zcc   # zig cc wrapper
ninja -C ../b06 && ../b06/tests/storage/test_storage_batch && ../b06/tests/ui/test_ui_plan_w06
```
