# BB-UX03 — Finite shared UI corrections: HANDOFF

Branch `ux/ux03-shared-corrections` · Draft PR (title "BB-UX03: Finite shared UI corrections (Draft, do not merge)") into `phase03/integration`.
Owner scope: shared UI kit / shell only (`src/ui/bb_ui_kit.*`, `src/ui/bb_shell.c` sidebar, shared tests, CI self-test, docs under `docs/development/ux03/`
and the UX02 obligation register rows). No Director / Subtitle / Media / Publishing implementation file is edited. No contract, engine, route, storage or design-system change. No merge, no promotion.

## Frozen inputs
| Input | SHA / reference |
|---|---|
| **Baseline = current promoted `phase03/integration`** | `33631e176d03702f22b77a5499a60167804af8bd` (BB-PLAN-BRAND-INT01 records, PLANNING-AND-BRAND-INTEGRATED on gated candidate `47efe557`) |
| BB-UX02 integration (ancestor of baseline, verified `git merge-base --is-ancestor`) | `48edf0f5ab469bc21d915116a863760da8808c48`; PR #109 executable `bfe92ae3`, records `78a8c23f` |
| UX02 obligation register | `docs/development/ux02/PROMOTION_RECORD.md` (O-1…O-5, L-1…L-3) and `docs/development/ux02/SHARED_UI_HANDOFF.md` §2 + integration notes |
| Director finding (L-1, L-2) | PR #109 comment 7605763327 (from PH05-DS-QA03, #86 `fd131600`, QA record #111 `95dc234a`); #86 workaround `ds_notice` anchor and own uncropped 9:16 card |
| Media finding (I05-F1) | PR #117 comment 7621115917 (PH06-MA-I04-R01, executable `1158758e`): shell sidebar "Packages"/"Settings" outside the window when keyboard-focused at 1280×720 |
| Publishing finding | PR #120 comment 7620718787 (PH07-PUB-QA01 on `e8c2ec0a`): sidebar "Packages"/"Settings" take focus below the fold (y=711/753) without scrolling |

## Plan
1. Sidebar: reveal the keyboard-focused nav item inside the sidebar scroll viewport (keyboard focus only; pointer, collapsed rail and focused-editor rail unchanged).
2. `bb_capability_notice`: own id'd accessible node (CUI_A11Y_TEXT / group) carrying title + body; never annotate a preceding control. Inspect `bb_region_unavailable` (it delegates to the notice). Consumer anchors (`ds_notice`) stay; removal conditions in MIGRATION.md.
3. `bb_thumb_tile`: opt-in uncropped 9:16 (default 1.2:1 clamp unchanged byte-for-byte in layout).
4. Tests with negative controls (fail on baseline code, pass on fix); Windows UIA + keyboard evidence via existing phase03-build self-test, EN/FA × light/dark at 1280×720 (+1366×768, 1600×1000).
5. Docs: MIGRATION.md, REVIEW.md (evidence), register update.

## Checkpoints
| # | Remote SHA | Content | CI |
|---|---|---|---|
| 0 | `8a240c6f` | plan + frozen inputs | [skip ci], unverified |
| 1 | `cc7072f2` | sidebar keyboard reveal, notice/region own accessible element, opt-in uncropped 9:16, `test_ui_ux03` | [skip ci], unverified |
| 2 | `a5dd3f3a` | Windows self-test UX03 checks (Tab posted to the window + UIA bounds; notice naming read by the UIA client; 9:16 specimen), kit probe negative control, MIGRATION.md | PR CI started (phase03-build 48816144326 …) |
| 3 | `6a772acd` | **final executable**: 5th probe case (region without header icon, L-1b), Linux headless evidence logs, register L-1/L-1b/L-2/L-4 | head-exact dispatch: all gates PASS (REVIEW §2) |
| 4 | (records, `[skip ci]`) | REVIEW.md, Windows `ux03_checks` TSVs, HANDOFF | docs only |

## Local commands (Linux headless, aarch64 sandbox; zig cc 0.x as C compiler, BB_WERROR=OFF — CI keeps -Werror with GCC)
```
cmake -S . -B ../ux03-build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=zcc -DBB_WERROR=OFF -DBB_FETCH_DEPS=ON -DBB_ASSERTS=ON -DBB_DEPS_DIR=../deps-cache
ninja -C ../ux03-build test_ui_ux03 && TZ=Asia/Tehran ../ux03-build/tests/ui/test_ui_ux03
# negative control: baseline 33631e17 worktree + tests/ui/test_ui_ux03.c, compiled with -DBB_UX03_NEGCTL_BASELINE=1
```

## Final status (2026-12-11)
- Final executable `6a772acd9552343c001e1fcc6c95db394dd99e4f`: phase03-build run 48821269125 (release, debug-asserts, stubs PASS; UX03 34/34, UIA 31/31, CTest 172/172), contracts-v1 48821289751, qa-phase03-backend-validation 48821296605, phase03-e2e 48821275712, phase03-win-e2e 48821282919, server-ci 48821301160 — all PASS (head-exact `workflow_dispatch`, because the PR conflicts with the advanced `phase03/integration` and gets no `pull_request` runs).
- Windows negative control: branch `ux/ux03-negctl` `37a8c9ba` (no PR), run 48821765369: release + debug-asserts FAIL as expected, UX03 0/34, Packages y=711–751 / Settings y=753–793 below viewport 615.3, LIB-01 "Retry" renamed.
- Local `ctest -L ui`: 42/43 PASS, `test_ui_overlay` timed out at 300 s locally (solo PASS 113/0 in 454 s); `test_ui_ux03` PASS 233/0.
- Evidence and hashes: `REVIEW.md`.

## Next action
Owner: final shared-UX delta acceptance of `6a772acd`. Integrator (after explicit approval): resolve the single `src/ui/bb_shell.c` hunk against current `phase03/integration` `3c5b00ea` (keep both the UX03 summary/condition and `studio_detach_ctx()`), re-run gates on the combined tree. Delete `ux/ux03-negctl` when no longer needed as evidence.


## BB-UX03-I02 — focus-name lifetime correction (2026-12-12)
- Blocker: phase03-cr002-linux run 48836839604 on integration checkpoint `2a6b77d8` — ASan stack-use-after-return (`bb_ws_sidebar` stack `tip` kept by `bb_note_focus`, read by `test_ui_ux03` tab_to).
- Fix: shell-owned bounded focus name (`BB_FOCUS_NAME_MAX` 320, UTF-8-safe copy) covering every `bb_note_focus` caller; permanent regression `tests/ui/test_ui_focus_lifetime.c` (negative control on `2a6b77d8`: ASan abort).
- **Corrected integration checkpoint `ae72f2ef6cf71cb6451898cbaefa6805a3aabe9c`** — phase03-cr002-linux 48949379276 PASS (ASan+UBSan and native), phase03-build 48949381904 PASS (release/debug-asserts 178/178, UX03 UIA+keyboard 34/34; stubs 75/75).
- Verdict **SHARED-UX-FINAL-DELTA-ACCEPTED**. Record: [I02_FOCUS_LIFETIME.md](I02_FOCUS_LIFETIME.md).
- Next action: integrator lands `ae72f2ef` into `phase03/integration` only after the Media/Subtitle promotions (their priority holds); re-gate once on the combined tree then. No independent UX03 promotion.

## BB-UX03-INT02 — final integration and promotion (2026-12-12)
Record: [INT02_INTEGRATION.md](INT02_INTEGRATION.md). Final gated executable `4308e5bba0aee50ceaa7aa3c3844a75daa11b57b`
(`integration/ux03-final-delta-int02`: forward integration of promoted `3e6a2517`, PR #93 records, Media keyboard oracle
adaptation INT02-F1); 17/17 gates green; fast-forward promotion of `phase03/integration` from `3e6a2517`. SHARED-UX-INTEGRATED.
