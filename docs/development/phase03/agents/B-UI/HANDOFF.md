# [PH03][B] B-UI — Workspace Experience and Native UI Refinement — HANDOFF

Task: PH03-B01. Branch `phase03/native-ui`, cut from the accepted baseline `001b5419ecad1b202c7d56b09a9263e18f31ed44` (main).
Owner instruction 2026-12-09: independent development session; multi-agent coordination is managed by the owner.
Draft PR #33 targets `phase03/integration` (retargeted from the `main` placeholder on 2026-12-09 at the owner's request,
branch and commits preserved). It is stacked on PR #36 (`phase03/core` merged in at b9d48a3 for the N-11 grant API).
Nothing is merged by B.

## Frozen inputs
- AGENTS.md (2026-12-06), docs/design/** (approved specifications, NAVIGATION_ROUTING.json), docs/development/phase02/
  NEXT_VERSION_UI_BACKLOG.md (PH02-DEC-027), PHASE02_DISPOSITION_REGISTER.md.
- Retained: UI-POLISH-01..03 (PR #14).

## Status (updated at every checkpoint; latest first)
See the checkpoint log below. Remote SHAs are recorded in the PR body / next checkpoint (a commit cannot carry its own SHA).

| Item | Status |
|---|---|
| UI-POLISH-04 RTL tooltips | IMPLEMENTED (CUI patch 0006 + bb_tooltip); headless PASS; Windows CI PASS (02a378c) |
| UI-POLISH-05 compact header search + icon hit areas | IMPLEMENTED (bb_icon_btn 38x38, glyph 20, Search opens OV-02, Ctrl K); headless + Windows CI PASS |
| UI-POLISH-06 shared Back control | IMPLEMENTED (bb_back_control, one per frame on all 46 routes, glyph 22, resolver direction); headless + Windows CI PASS |
| UI-POLISH-07 Overview header | IMPLEMENTED (shared Back + title; subtitle/date/"Continue working" removed; contextual Ask Agent / New content kept in place, owner-approved); headless + Windows CI PASS |
| UI-POLISH-08 semantic icon audit | IMPLEMENTED (ICON_AUDIT.md; font regenerated, same package/version; gate PASS) |
| Workspace / brand management (AUTH-03, sidebar switcher) | UI IMPLEMENTED; product ops BLOCKED on REQ-B-A-01/02, REQ-B-C-01 (shown unavailable); adapter-driven tests PASS |
| AUTH-01 / AUTH-02 account + session UI | UI IMPLEMENTED; product BLOCKED on REQ-B-A-03 (no account/sync API; shown unavailable) |
| Interface requirements to A/C | see INTERFACE_REQUIREMENTS.md |
| Windows x64 CI + native screenshots | PASS on 02a378c (phase03-build run 48233535930: release, debug-asserts, stubs) |

## Checkpoint log
- CP0 44d9aac: plan + handoff + interface requirements (docs only, [skip ci]).
- CP1 fd0ed91: UI-POLISH-05/06/07 (shared header icon button, shared Back, Overview header).
- CP2 b778830: UI-POLISH-04 tooltips (CUI patch 0006), test_ui_header.
- CP3 a076a97: UI-POLISH-08 icon audit, regenerated Hugeicons font.
- CP4 df01407: workspace/brand chooser, account and recovery views, sidebar identity, guarded switch.
- CP5 2a424cd: test_ui_workspace (labelled adapter), scrollable sidebar module list.
- CP6 60a38fd: native selftest shots for Phase 03 pages; handoff update. Local Linux headless: 98/98 ctest PASS.
- CP7 ad45091: Windows build fix (test helper clashed with the CRT's `dup`).
- b9d48a3: merge of `phase03/core` (PR #36) for the reviewed N-11 network grant API.
- CP8 fa27e7f: package/update actions use bbf_net_grant_acquire/release (legacy bbf_net_authorize removed from the UI).
- CP9 02a378c: MinGW -Werror=maybe-uninitialized fix in test_ui_workspace. Last code change; Windows CI PASS.
- 12b5b33 and this commit: documentation only ([skip ci]; CI not repeated for docs).

## Owner decisions (approved 2026-12-09)
1. Overview header: Ask Agent and New content stay exactly where they are. Every page may carry its own contextual
   header actions beside the shared Back control and page title; no relocation, no layout change.
2. AUTH-01/02/03 route availability approved (router availability count 8 -> 11).
3. The new Persian (FA) translations added in this PR are approved.
No further UI implementation or redesign is required at this stage.

## Files (B-owned)
- src/ui/bb_shell_chrome.c (icon button, Back, tooltip helper), src/ui/bb_workspace.{h,c} (services + parsers),
  src/ui/bb_shell_workspace.c (AUTH-01/02/03 views, sidebar identity, switch guard), src/ui/third_party/cui/0006-*.patch
- tests/ui/test_ui_header.c, tests/ui/test_ui_workspace.c; assets/ui/icons/*; assets/i18n/*.json

## Commands
`PATH=$HOME/.local/bin:$PATH cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBB_WERROR=ON -DBB_FETCH_DEPS=ON &&
cmake --build build -j8 && ctest --test-dir build -LE heavy` · icon font: see HUGEICONS.lock `regenerate=`.

## Windows CI (head 02a378c, PR merge ref c174bc5)
- Run https://github.com/hassan-anari/Blueberry/actions/runs/48233535930 — release, debug-asserts, stubs: success.
- Release ctest: 105/105 passed (test_ui_header 373, test_ui_workspace, test_ui_services 84 incl. N-11 grant checks).
- Native Win32 selftest: 31/31 screenshots (incl. HOME-01 1280x720 FA/EN, AUTH-01/02/03), UIA walks 11/11 PASS.
- Artifact blueberry-ph03-win64-c174bc5803b4 (id 16252335673), zip sha256 7283714697f0edd8227e47d43ed9cb9f2ff45c50d6b26b691f2934e696fd3bb3.
- Earlier failures fixed: CRT `dup` clash (CP7), MinGW maybe-uninitialized (CP9).
- Integration: PR #33 retargeted to phase03/integration; phase03/core (PR #36) merged in at b9d48a3 for the grant API
  (stacked on #36). UI uses bbf_net_grant_acquire/release only.

## NOT RUN
Physical-display Narrator session, Persian IME on hardware, per-monitor DPI changes on real monitors, manual tooltip
hover on a real pointer (tooltip direction is covered headless only).

## BLOCKED (product) — service integration requirements remain OPEN
Workspace list/create/open and brand list/create (REQ-B-A-01/02, REQ-B-C-01), account/session/sync (REQ-B-A-03):
UI complete, shown unavailable until the APIs land.

## Status: READY-FOR-REVIEW (draft, not merged)

## Next action
Owner review of Draft PR #33 (READY-FOR-REVIEW). No further B implementation is planned at this stage. When A/C deliver
REQ-B-A-01/02/03 or REQ-B-C-01, bind them in `bb_workspace.c` (product binding) and re-run Windows CI. Re-check the PR
diff once PR #36 lands (A's commits then drop out of #33's diff). Do not merge.

## Baseline verification (local, Linux headless — NOT a Windows result)
`cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBB_WERROR=ON -DBB_FETCH_DEPS=ON` + `ctest -LE heavy`:
96/96 passed on 001b541 (headless software-rendered shell; Win32 window and UIA are Windows-only).

## Push mechanism note
`git push` over https is not authenticated in this sandbox; checkpoints are published through the GitHub Git Data API
(blobs/trees/commits with identical content, fast-forward ref update, verified by reading the ref back).
