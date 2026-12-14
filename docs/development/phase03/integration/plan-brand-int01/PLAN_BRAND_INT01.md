# BB-PLAN-BRAND-INT01: combined Planning + Brand promotion

Status: **PLANNING-AND-BRAND-INTEGRATED**. `phase03/integration` was fast-forwarded without force from `d64b27b4` to the records commit that carries this file. This file is the records commit's only change over the gated candidate `47efe557c7a95abd88b0c04d6589771121d3063e` (docs only, `[skip ci]`). Nothing was merged to `main`. Nothing was activated, admitted or deployed.

## 1. Identity
| Item | SHA |
|---|---|
| Promoted baseline before (verified unchanged at promotion) | `d64b27b4919062ade047cfb8a4f85ea6c2b34fd3` (Agent, PR #116 / PH04-AB-INT03) |
| Planning candidate (PR #108; executable `ecfc27e7`, records `49db4830`) | `f980c75cf2df6e0ffe59499c2412b5af7e625174` |
| Brand (PR #114; executable `7d484e2c`, records) | `50ddf0a1` |
| Combined merge, Brand into Planning | `1c4c5e23f2200599d14265ca27f37de18374491f` |
| Forward integration of `d64b27b4` | `c9ffba9f7d3310d3d966bda7b3164d9d31ffbbde` |
| CI trigger: phase03-w05-brand on `integration/plan-brand-int01` | `84a2cff0fedc44a444fedcc3a36bf7fe0a69e314` |
| Canonical Agent lifetime correction `6432b12a` (`fix/agent-lifetime-lsan`, PH05-DS-INT02), merged unchanged | `47efe557c7a95abd88b0c04d6589771121d3063e` = **gated candidate** |
| Draft PR | #122 |

## 2. Mechanical resolutions
- `1c4c5e23`: unions only. These cover the phase03-build.yml push list, en/fa.json (1224 keys each, no duplicates, key sets equal) and the `bb_ui` sources (`bb_content_policy.c` + `bb_brand.c bb_shell_brand.c`).
- `c9ffba9f`:
  - `src/ui/CMakeLists.txt` adds `bb_shell_agent.c`.
  - `bb_router.c` makes BRAND-01, AUTH-04 and AGENT-01 available and keeps `bb_router_route_needs_param`.
  - `test_ui_router.c` keeps the baseline IP-2 list, adds BRAND-01 and AUTH-04 (17 available) and keeps the Brand NOT_IMPLEMENTED checks.
  - `test_ui_content_bounds.c` keeps Planning's Issue #90 exact-created-id fix (`bb_content_last_created`). The baseline O-1 set-difference fixture for the same defect is superseded, so one fixture fix remains. The fix is test-only; the product ORDER BY is unchanged.
- `47efe557`: clean merge. The Agent files are byte-identical to `6432b12a`, and the regression test `tests/ui/agent/test_agent_lifetime.c` is kept.
- One canonical N-7..N-13 wrapper set (#108 `bbf_content_policy*`); `BBF_CONTRACT_VERSION` 1.5.0. Native 1.6.0 (#115) is not promoted, so `INT01_ADMISSION_ADOPTION.patch` is not applied.
- Agent contract pins (CONTRACT_DELTA_AGENT_1_1_0, E-QA pin `d462e44c`), mg01, Shared UX, Calendar, contracts and server are unchanged.

## 3. Blocker history
- **B-2** (phase03-cr002-linux ASan+UBSan, run 48775064540 on `84a2cff0`): LSan in 5 Agent tests. The same failure reproduced on the baseline `d64b27b4` (run 48782677725). The owner did not promote with a failing sanitizer gate. It was cleared by consuming `6432b12a` unchanged (its verification run is 48781464993; coordination is in PR #122 comment 7620936068).
- **O-2** (non-blocking, superseded): on `84a2cff0`, phase04-m1-r01 TLS run 2 attempt 1 failed at `sign_in_ui` after C9. Its rerun passed. On the gated head, all five passed on attempt 1.

## 4. Final gates on `47efe557` (all success, attempt 1)
| Gate | Run |
|---|---|
| phase03-build (Windows stubs 71/71, release 171/171, debug-asserts 171/171) | 48789606418 |
| phase03-e2e | 48789606451 |
| phase03-win-e2e | 48789606555 |
| qa-phase03-backend-validation | 48789606472 |
| server-ci | 48789596704 (push) / 48789606528 (PR) |
| contracts-v1 | 48789596578 (push) / 48789606589 (PR) |
| phase04-m1-r01 | 48789620613 |
| phase04-agent-ui | 48789625829 |
| phase04-win-agent-e2e | 48789630715 |
| phase03-w03a-calendar | 48789635632 |
| phase03-w01-content (Planning W01+W04) | 48789640134 |
| phase03-w05-brand | 48789596587 |
| phase03-cr002-linux (native 164/164; ASan+UBSan 163/164, the only failure qa_dll DLL-13 classified SANITIZER-DIAGNOSTIC; test_agent_lifetime 25/0) | 48789645083 |

Issue #90 evidence (`W01B-B05 issue90 … same=1`) appears in phase03-build release job 149998861333 and debug-asserts job 149998861446, w01-content jobs 149998984098 and 149998984670, and cr002-linux native 149999001643 and ASan 149999001153.

The existing acceptance records are reused. There was no new independent Planning or Brand QA cycle.

## 5. Dispositions
- PRs #108, #110 and #114 are closed as incorporated. #122 is promoted by fast-forward.
- Issue #90 is closed as completed, with the evidence above.
- Issues #31, #79 and #112 are updated. Their open obligations are preserved.
- These obligations carry forward unchanged: PLAN-03 handoff, W-5 linked approval, module entries (#86/#93), O-1..O-7, schema 9 / m0009 release decisions, F-4, Q2-1, Q2-3, #112 QA-O1..O3, D-A1..D-A3, D-B1/D-B2, the Native 1.6.0 adoption patch (on promotion of #115), and the Agent INT03 §5 obligations.
