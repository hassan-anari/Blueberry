# [PH03][B] B-UI — Workspace Experience and Native UI Refinement — HANDOFF

Task: PH03-B01. Branch `phase03/native-ui`, cut from the accepted baseline `001b5419ecad1b202c7d56b09a9263e18f31ed44` (main).
Owner instruction 2026-12-09: independent development session; multi-agent coordination is managed by the owner.
Draft PR target: `phase03/integration` **does not exist on the remote** (verified `git ls-remote`, 2026-12-09); the Draft
PR targets `main` until the owner creates it. Nothing is merged by B.

## Frozen inputs
- AGENTS.md (2026-12-06), docs/design/** (approved specifications, NAVIGATION_ROUTING.json), docs/development/phase02/
  NEXT_VERSION_UI_BACKLOG.md (PH02-DEC-027), PHASE02_DISPOSITION_REGISTER.md.
- Retained: UI-POLISH-01..03 (PR #14).

## Status (updated at every checkpoint; latest first)
See the checkpoint log below. Remote SHAs are recorded in the PR body / next checkpoint (a commit cannot carry its own SHA).

| Item | Status |
|---|---|
| UI-POLISH-04 RTL tooltips | IMPLEMENTED (CUI patch 0006 + bb_tooltip); headless PASS; Windows CI pending |
| UI-POLISH-05 compact header search + icon hit areas | IMPLEMENTED (bb_icon_btn 38x38, glyph 20, Search opens OV-02, Ctrl K); headless PASS |
| UI-POLISH-06 shared Back control | IMPLEMENTED (bb_back_control, one per frame on all 46 routes, glyph 22, resolver direction); headless PASS |
| UI-POLISH-07 Overview header | IMPLEMENTED (Back + title only; subtitle/date/"Continue working" removed; cards kept); headless PASS |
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
- CP6 (this commit): native selftest shots for Phase 03 pages; handoff update. Local Linux headless: 98/98 ctest PASS.

## Owner decisions requested
1. UI-POLISH-07: the Overview's page actions "Ask Agent" and "New content" (disabled) are kept beside the global header
   icons; the header block itself is Back + title only. If "exactly the same header" also means removing those actions,
   say so (Ctrl J still opens the agent dock).
2. AUTH-01/02/03 are now AVAILABLE routes (honest pages), like SET-02/05; router availability count 8 -> 11.
3. FA strings added in this PR are B translations pending owner review (catalog note).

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

## BLOCKED (product)
Workspace list/create/open and brand list/create (REQ-B-A-01/02, REQ-B-C-01), account/session/sync (REQ-B-A-03):
UI complete, shown unavailable until the APIs land.

## Status: READY-FOR-REVIEW (draft, not merged)

## Next action
Run Windows x64 CI on the exact head (workflow_dispatch phase02-build, ref = head SHA), review native screenshots
(evidence/ui-selftest) and UIA TSVs, record run/artifact URLs + SHA-256 here, then mark READY-FOR-REVIEW.

## Baseline verification (local, Linux headless — NOT a Windows result)
`cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBB_WERROR=ON -DBB_FETCH_DEPS=ON` + `ctest -LE heavy`:
96/96 passed on 001b541 (headless software-rendered shell; Win32 window and UIA are Windows-only).

## Push mechanism note
`git push` over https is not authenticated in this sandbox; checkpoints are published through the GitHub Git Data API
(blobs/trees/commits with identical content, fast-forward ref update, verified by reading the ref back).
