# PH03-W04-I01 — Content Board and Content Detail product completion — HANDOFF

Branch `phase03/plan-board-detail-w04`, Draft PR (do not merge). Base: promoted `phase03/integration`
`3e549f73d4c601c2b55a6092db02d38ce9b8ce89` (includes PR #103). Inputs: Issue #79, W02-INT01 NATIVE_ADMISSION.md and
PRODUCT_HANDOFF.md, BB-UX01 PR #106 @ `3f7866c8` (PLAN-01-1..4, PLAN-04-1..3), design PLAN-01 / PLAN-04 layouts.

## Plan (finite)
| Step | Scope | State |
|---|---|---|
| A | N-1..N-13 engineering candidate (wrappers, declarations, stub parity, tests), 1.6.0 admission proposal | checkpoint 1 |
| B | PLAN-01 board: canonical stage move (menu + keyboard), exact base, approve/revoke (unlinked), approval badges, authority-driven read-only/unavailable, visual cards, flexible columns, filters | pending |
| C | PLAN-04 detail: stage stepper, history + exact compare, restore with confirmation + undo, stale-base recovery, approval binding, truthful Director/Subtitle/Media entries | pending |
| D | Windows populated screenshots (reuse `test_ui_content_window`, `phase03-w01-content.yml`), reference comparison | pending |
| E | PLAN-03 finite handoff (all-or-nothing plan application boundary) | pending |

## Checkpoints
(remote SHAs recorded in the PR description after each push)

## Local commands (Linux dev; CI on Windows is authoritative)
```
CC=zcc cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_FETCH_DEPS=ON -DBB_ASSERTS=ON -DBB_WERROR=OFF
cmake --build build && ctest --test-dir build -R "test_storage_(policy_api|stage|d1|i02r01|revision)$"
```
BB_WERROR=OFF only locally (zig clang flags glibc `_Generic` under -Wpedantic); Windows CI keeps -Werror.

## Results
- A: `test_storage_policy_api` 36/36 PASS (Linux, local); stage/d1/i02r01/revision regression PASS (Linux, local).
  Windows: NOT RUN yet.

## Issue #90 — nondeterministic `newest_item()` in `test_ui_content_bounds` (fixed on this branch)
- Root cause (verified in source): `bbf_entity_list_json` orders by `h.created_ms, h.id` (`src/storage/bb_stg_entity.c`).
  Two quick adds in the same millisecond tie on `created_ms` and are ordered by their random UUID, so "last list row"
  could be the earlier emoji `t500` item instead of the `fa500` item (Windows run 48600482991, job 149344975875).
- Fix: the page records the exact id its create returned (`bb_content_last_created()`, test hook in `bb_shell_priv.h`);
  B05 reads that exact entity with `bbf_entity_get_json`. No delays, retries, or ordering assumptions.
- Assertions: every original CHECK kept (title byte-exact for t500 and fa500, board card name, detail hero, refused
  t501 / invalid UTF-8 write nothing, plain-language reason). Added: the fa500 id differs from the t500 id, and the
  content_item count is unchanged after the two refused adds. An evidence line `W01B-B05 issue90: created=… list_last=…
  same=0|1` records whether the old selection would have picked the right item on that run (no assertion on it).
- Product ordering is unchanged (same-millisecond cards still tie-break by id); not in Issue #90 scope.
