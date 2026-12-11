# PH03-W04-I01 — Content Board and Content Detail product completion — HANDOFF

Branch `phase03/plan-board-detail-w04`, Draft PR #108 (do not merge). Original base: promoted `phase03/integration`
`3e549f73d4c601c2b55a6092db02d38ce9b8ce89` (includes PR #103). Inputs: Issue #79, W02-INT01 NATIVE_ADMISSION.md and
PRODUCT_HANDOFF.md, BB-UX01 PR #106 @ `3f7866c8` (PLAN-01-1..4, PLAN-04-1..3), design PLAN-01 / PLAN-04 layouts.
Final correction round PH03-W04-R01: QA verdict PH03-W04-QA01 (FINAL-PLANNING-BOARD-DETAIL-VERDICT, ACCEPTED WITH
CONDITIONS), shared UX foundation PR #109 @ `bfe92ae3`, promoted baseline `phase03/integration` @ `07efc78e`
(Calendar W03-A). Record of that round: [`R01_CLOSURE.md`](R01_CLOSURE.md).
Final integration PH03-W04-INT01 (after QA02 ACCEPTED / INTEGRATE): candidate `integration/w04-planning-int01` on promoted
`d41a7017`, board scroll at 1600 as the disposition, one canonical wrapper set, #115 adoption prepared — record
[`INT01_RECORD.md`](INT01_RECORD.md) (`READY-FOR-PLANNING-PROMOTION`).

## Plan (finite) — all steps landed
| Step | Scope | State |
|---|---|---|
| A | N-7..N-13 engineering candidate (wrappers, declarations, stub parity, tests), 1.6.0 admission proposal. N-1..N-6 are the unchanged W02-I01 proposal (`bbf_storage_revision.h`) | done — checkpoint 1 `7361639b` |
| B | PLAN-01 board: canonical stage move (menu + keyboard), exact base, approve/revoke (unlinked), approval badges, authority-driven read-only/unavailable, visual cards, flexible columns, filters | done — `12bc42b8` (WIP) + `1b27e95e` |
| C | PLAN-04 detail: stage stepper, history + exact compare, restore with confirmation + undo, stale-base recovery, approval binding, truthful Director/Subtitle/Media entries | done — `1b27e95e` |
| D | Windows populated screenshots (`test_ui_plan_w04_window`, `phase03-w01-content.yml`), reference comparison | done — run 48669115809 artifacts (I01); R01 run on the R01 head (R01_CLOSURE.md) |
| E | PLAN-03 finite handoff (all-or-nothing plan application boundary) | done — `PLAN03_HANDOFF.md` (`94b85775`) |
| R01 | D-1 fix + BB-UX02 adoption (board columns, card containment, overflow, local timestamps, page title/context, Undo/compare placement), baseline + #109 merged forward | done — checkpoints 7–10 |

## Checkpoints (remote SHAs)
| # | SHA | Content | Windows CI |
|---|---|---|---|
| 1 | `7361639b5fcad7e6543c82fff3c6e00976c72f36` | A: N-7..N-13 candidate wrappers + stubs + tests, 1.6.0 admission proposal | [skip ci]; Linux local PASS |
| 2 | `12bc42b8` | B: board WIP | [skip ci] |
| 3 | `1b27e95e` | B + C complete; Issue #90 exact-id fix | — |
| 4 | `94b85775` | `bb_fmt` wrapper (GCC -Werror=format-truncation); PLAN-03 handoff | FAIL 48664610715 (fixed in 5/6) |
| 5 | `0251048c` | window fixture approves `rooftops` after its media is attached | FAIL 48666838281 (BBF_E_ARG, fixed in 6) |
| 6 | `2a41a133f531292c908f608b76e8596f7354e969` | window fixture initialises the gated out ref before `bbf_content_approve` | all green (48669115765 / 48669115809 / 48669126846 …); QA01 verdict head |
| 7 | `20fae2657dc7af8cf9f49b0c29553aaf878cea1e` | R01: merge promoted baseline `07efc78e` (Calendar W03-A) forward; CMake lists unioned | [merge, no own run] |
| 8 | `b8a9438d9eaf4f96fdb79f40fbb9bb5be202245e` | R01: merge #109 (BB-UX02) @ `bfe92ae3`; i18n tables + CMake list unioned | [merge, no own run] |
| 9 | `ed654e6796fee8a24b32b92ce7005cfab650298a` | R01: D-1 + BB-UX02 adoption + regressions | w01-content release FAIL 48685023691 (MinGW -O3 -Wmaybe-uninitialized in the new P09 test rects; debug-asserts PASS); runs cancelled |
| 10 | `c69d3b574e4c8103ddd79627bc4748fbbc78a6b3` | R01: test rects initialised | all green: w01-content 48686006067, build 48686006064 (158/158 rel + dbg-asserts, stubs 67/67), PR merge 48686015901, cr002-linux ASan+UBSan 48686021972 |
| 11 | `ecfc27e775dbe1667b7d644f5cf2b8e7668fb21a` | R01: W04 fixtures bind read-only workspace ops (display names in captures) (**final candidate**) | see R01_CLOSURE.md |

Records commits after the candidate carry `[skip ci]` and change docs only, so the verified head stays exact.

## Local commands (Linux dev; CI on Windows is authoritative)
```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_FETCH_DEPS=ON -DBB_ASSERTS=ON -DBB_WERROR=ON
cmake --build build && ctest --test-dir build -R "test_ui_plan_w04$|test_ui_content|test_storage_policy_api|test_ui_foundation|test_ui_present"
# sanitizers: add -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer"
```

## Results
- I01 (head `2a41a133`): see the PR checkpoint comment and QA01 verdict (151/151 release + debug-asserts, W01+W04 8/8,
  `test_ui_plan_w04` 98/98, `test_ui_plan_w04_window` 63/63, UIA PASS).
- R01 (head `ecfc27e7`): R01_CLOSURE.md (local gcc 14 Debug+asserts+Werror full CTest, ASan+UBSan targeted suites,
  Windows CI runs, artifacts).

## Boundaries (unchanged)
No shared contract admission: `BBF_CONTRACT_VERSION` stays 1.5.0; N-1..N-6 (W02-I01) and N-7..N-13 (this branch) remain
an opt-in engineering candidate (ADMISSION_PROPOSAL.md, obligations O-1..O-6 in §5). O-7 and schema-9 / m0009 release
decisions pending. Linked approval unavailable until W-5. Seven-day authority ceiling and local-first unchanged. PLAN-03 is
a handoff only (batch option a/b is the owner's decision). PLAN-04 Director / Subtitle / Media entries stay truthfully
disabled until #86 / #93 provide exact-UUID launch (O-6). No production activation, signing, deployment or merge.

## Issue #90 — nondeterministic `newest_item()` in `test_ui_content_bounds` (fixed on this branch, unchanged by R01)
- Root cause (verified in source): `bbf_entity_list_json` orders by `h.created_ms, h.id` (`src/storage/bb_stg_entity.c`).
  Two quick adds in the same millisecond tie on `created_ms` and are ordered by their random UUID, so "last list row"
  could be the earlier emoji `t500` item instead of the `fa500` item (Windows run 48600482991, job 149344975875).
- Fix: the page records the exact id its create returned (`bb_content_last_created()`, test hook in `bb_shell_priv.h`);
  B05 reads that exact entity with `bbf_entity_get_json`. No delays, retries, or ordering assumptions.
- Assertions: every original CHECK kept; added: the fa500 id differs from the t500 id, and the content_item count is
  unchanged after the two refused adds. Evidence line `W01B-B05 issue90: created=… list_last=… same=0|1` (no assertion).
- Product ordering is unchanged (same-millisecond cards still tie-break by id); not in Issue #90 scope.
