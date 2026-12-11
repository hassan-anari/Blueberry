# PH08-ANL-I01 — handoff

> Superseded for admission by **PH08-ANL-I02** (`../anl-i02/HANDOFF.md`, executable `cb8bfb7c`, READY-FOR-ANALYTICS-FINAL-ADMISSION). The foundation below is preserved.

**Disposition: READY-FOR-ANALYTICS-FOUNDATION-ACCEPTANCE** (self-verified; the independent acceptance and any owner merge
approval are still pending). Draft PR #123 into `phase03/integration`. No merge, baseline promotion, live provider
activation, deployment or merge to main.

## Identity
- Branch: `phase08/anl-i01-analytics-workspace`
- Task-start baseline: `d64b27b4919062ade047cfb8a4f85ea6c2b34fd3` (promoted `phase03/integration` at task start).
- The promoted baseline advanced during the task to `33631e176d03702f22b77a5499a60167804af8bd` (BB-PLAN-BRAND-INT01,
  Planning + Brand). It was forward-integrated with a merge commit (`abbbbb9668a8104ac6e1516c42b494c4f32d7dc4`);
  conflicts were unions only (route list, shell dispatch, `bb_shell_priv.h`, CMake source/test lists, workflow triggers,
  router test = 20 AVAILABLE routes). The PR is mergeable without conflicts.
- **Final executable source: `1c12627e486bf879e2a5114abe5c0f9899d90d5a`**. The docs-only commit after it changes only
  `docs/development/phase08/anl-i01/*` (`[skip ci]`).

## Deliverable (runnable Windows x64 portable engineering build — unsigned, NOT a release)
| Artifact | URL | SHA-256 (zip) |
|---|---|---|
| `blueberry-anl-i01-win64-1c12627e486b` (3,049,671 B) | https://github.com/hassan-anari/Blueberry/actions/runs/48809809583/artifacts/16537762352 | `890d7ddd91798f56d94f6ba545987b8077dbec87ace77a8c5718063aed1c7ce7` |

`blueberry.exe` SHA-256 `93e5ebe00895ab39984e34b3126ad38e16cbe9053aa818ff4d66519927f4c11f`; `--version` →
`blueberry 0.2.0-ph02.dev contract=1.5.0 … source=1c12627e486bf879e2a5114abe5c0f9899d90d5a`. The archive holds only the
exe, BUILD_CONFIG, ENGINEERING_BUILD notes, licences and SHA256SUMS.

## Evidence (separate artifacts)
| Artifact | URL | SHA-256 (zip) |
|---|---|---|
| `blueberry-anl-i01-evidence-release-1` | https://github.com/hassan-anari/Blueberry/actions/runs/48809809583/artifacts/16537653803 | `60974adb8016f71f7f42c3899ac774610c4cebc988915516de89d43865501e26` |
| `blueberry-anl-i01-evidence-debug-asserts-1` | https://github.com/hassan-anari/Blueberry/actions/runs/48809809583/artifacts/16537516976 | `63adb327393483f037d8f64aac680eb90199177c907bb780864d4111d90fe15f` |

Digests are the GitHub artifact digests (the release ones re-verified by download + sha256sum). Contents: ctest logs +
junit, `anl_summary.txt`, 25 headless captures (`ui/ANL_*.png`), 19 Win32 window captures + 7 UIA walks
(`ui-window-anl/`), smoke `--version`, shell self-test (55/55 screenshots, 17/17 UIA walks), SHA256SUMS.

## CI on 1c12627 (all attempt 1, all success)
| Workflow (event) | Run | Jobs |
|---|---|---|
| phase08-anl-i01 (push, head-exact) | [48809809583](https://github.com/hassan-anari/Blueberry/actions/runs/48809809583) | [release](https://github.com/hassan-anari/Blueberry/actions/runs/48809809583/job/150069860135), [debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48809809583/job/150069859459) — 6/6 suites, ANL-T01..T11 markers, 19 window PNG, 7 UIA, 25 headless PNG |
| phase03-build (push, head-exact) | [48809809521](https://github.com/hassan-anari/Blueberry/actions/runs/48809809521) | [release 173/173](https://github.com/hassan-anari/Blueberry/actions/runs/48809809521/job/150069867300), [debug-asserts 173/173](https://github.com/hassan-anari/Blueberry/actions/runs/48809809521/job/150069867120), [stubs 71/71](https://github.com/hassan-anari/Blueberry/actions/runs/48809809521/job/150069866672) |
| phase03-build (pull_request, merge ref) | [48809819293](https://github.com/hassan-anari/Blueberry/actions/runs/48809819293) | [release 173/173](https://github.com/hassan-anari/Blueberry/actions/runs/48809819293/job/150069903948), [debug-asserts 173/173](https://github.com/hassan-anari/Blueberry/actions/runs/48809819293/job/150069903097), [stubs 71/71](https://github.com/hassan-anari/Blueberry/actions/runs/48809819293/job/150069903922) |
| phase03-win-e2e (push) | [48809809582](https://github.com/hassan-anari/Blueberry/actions/runs/48809809582) | [Windows desktop ↔ real backend over TLS](https://github.com/hassan-anari/Blueberry/actions/runs/48809809582/job/150069866325) |
| phase03-win-e2e (pull_request) | [48809819284](https://github.com/hassan-anari/Blueberry/actions/runs/48809819284) | [Windows desktop ↔ real backend over TLS](https://github.com/hassan-anari/Blueberry/actions/runs/48809819284/job/150069901671) |
| phase03-e2e (pull_request) | [48809819299](https://github.com/hassan-anari/Blueberry/actions/runs/48809819299) | [e2e](https://github.com/hassan-anari/Blueberry/actions/runs/48809819299/job/150069898358) |
| server-ci (pull_request) | [48809819501](https://github.com/hassan-anari/Blueberry/actions/runs/48809819501) | [test](https://github.com/hassan-anari/Blueberry/actions/runs/48809819501/job/150069903524), [compose](https://github.com/hassan-anari/Blueberry/actions/runs/48809819501/job/150069903768) |
| contracts-v1 (push / pull_request) | [48809810804](https://github.com/hassan-anari/Blueberry/actions/runs/48809810804) / [48809819308](https://github.com/hassan-anari/Blueberry/actions/runs/48809819308) | contracts / contracts |
| qa-phase03-backend-validation (pull_request) | [48809819395](https://github.com/hassan-anari/Blueberry/actions/runs/48809819395) | [qa](https://github.com/hassan-anari/Blueberry/actions/runs/48809819395/job/150069900039) |

Superseded runs of earlier checkpoints of this branch were cancelled (own runs only). Checkpoint 2 (`31664594`) failed to
compile under MinGW GCC -O3 (`-Werror=format-truncation`); fixed in `febdb2d9` (display strings composed through a
bounded vsnprintf wrapper) — every later run compiled clean.

## What was built
See PLAN.md (scope), ACCEPTANCE.md (per-case matrix), CONTRACT_PROPOSALS.md (ANL-CR-01/02, not admitted).
- `src/ui/bb_analytics.{h,c}` — model: performance record = `document` (doc_kind `note`, schema
  `blueberry.performance_record.v1`) bound to the exact content id + revision + digest; validation; integer ppm
  calculations with explicit parts; range selection; summaries; cohort comparison; deterministic findings + JSON;
  storage service (write gate: never-linked local workspaces; create/update on exact base; autosave).
- `src/ui/bb_shell_analytics.c` — ANL-01 overview, ANL-02 content insights (records, entry/revision editor,
  calculations, provenance + history, gated retention/outcomes), ANL-03 review (findings, Copy findings, gated AI
  review / plan proposal / experiments); router, shell dispatch and header wiring; EN/FA catalog (~200 keys).
- Tests: `tests/ui/test_ui_analytics.c` (278 checks), `tests/ui/test_ui_analytics_window.c` (Win32, 27 checks);
  workflow `.github/workflows/phase08-anl-i01.yml`.
- Reviewed adjustments to others' fixtures (anticipated by PH04-AB-INT02 IP-3): the "not implemented route" refusal
  fixtures moved from ANL-03 to AUTO-01 in `test_bridge.c`, `test_ui_local_action.c`, `agent_preview_main.c`,
  `test_e2e_agent_ui.c`, `test_e2e_backend.c`. `phase03-build.yml` also triggers on `assets/i18n/**` (compiled in).

## Commands (Linux sandbox reproduction; Windows CI is authoritative)
```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_WERROR=ON -DBB_FETCH_DEPS=ON -DBB_ASSERTS=ON
cmake --build build -j2
ctest --test-dir build -R "^(test_ui_analytics|test_ui_router|test_ui_i18n|test_bridge|test_ui_local_action|test_ui_brand|test_ui_plan_w04|test_ui_content)$"
```
Sandbox (zig clang, aarch64 Linux) on the merged tree: all of the above passed. Known sandbox-only: `test_ui_overlay`
exceeds its 300 s timeout in this slow sandbox (not touched by this slice; passes in Windows CI 173/173).

## Limitations / findings (non-blocking, tracked)
- Engineering evidence only; G-OWNER stays open. Unsigned; not a release.
- All metric values in tests and captures are synthetic fixtures labelled in their provenance; no Instagram data exists
  in this build and none is fetched.
- **ANL-F01** (cosmetic): in FA, a Latin content title inside a comparison row is laid out at its own LTR start rather
  than the RTL row start (same family as PUB-F01). Data, order and accessibility values are unaffected.
- **ANL-F02** (cosmetic): at 1280 px the fifth KPI card wraps to a second row; the engagement card is taller because it
  states its numerator and denominator.
- Date entry is a typed `YYYY-MM-DD` field (Gregorian, validated); the pages show dates in the user's calendar. A date
  picker is a later UI pass.
- Comparisons use the latest observation per content inside the range and post age at observation (±3 days, n ≥ 3);
  they are descriptive only.

## Next action
Independent ANL foundation acceptance of PR #123 at `1c12627e`; then owner decisions on ANL-CR-01/02 admission (would
lift the linked-workspace read-only gate) and on Phase 08 agent operations (`analytics.summarize`,
`plan.propose_adaptive`) once DD-011 / model admission allow.
