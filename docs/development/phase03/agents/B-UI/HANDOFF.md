# [PH03][B] B-UI — Workspace Experience and Native UI Refinement — HANDOFF

Task: PH03-B01. Branch `phase03/native-ui`, cut from the accepted baseline `001b5419ecad1b202c7d56b09a9263e18f31ed44` (main).
Owner instruction 2026-12-09: independent development session; multi-agent coordination is managed by the owner.
Draft PR #33 targets `phase03/integration` (retargeted from the `main` placeholder on 2026-12-09 at the owner's request,
branch and commits preserved). It is stacked on PR #36: accepted Core `a8984d8` merged in at 415c577 (PH03-B02; earlier d39267b came in at b9d48a3).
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
- 12b5b33, fbedc2b: documentation only ([skip ci]).
- PH03-B02 772d0d3: QA-PH03-UI-01 fix (failed confirmed switch keeps drafts) + regression.
- PH03-B02 415c577: history-preserving merge of accepted Core a8984d8 (PR #36, PH03-A02 R-1/R-2). No conflicts.
- PH03-B02 f9c1eaa: regression assertions corrected; UI_POLISH_BACKLOG.md. **Executable revision; Windows CI PASS.**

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

## PH03-B02 — QA-PH03-UI-01 fix and accepted Core alignment (2026-12-09)
- Fix (`bb_shell_workspace.c`, `bb_ws_overlay`): on Switch the typed password is still wiped before the attempt; the
  workspace/brand name drafts and the e-mail are no longer cleared up front. On `do_switch() == BBF_OK` the scoped drafts
  are cleared by `clear_scoped()` (as before) and the e-mail is cleared; on failure (quiesce BUSY, service error) the
  dialog stays open with the error and the drafts stay. Stay keeps them; retry behaves the same. Quiescence before
  `open()`, `clear_scoped()`, `preserve_context()` and scoped-history drop are unchanged.
- Regression `test_ui_workspace` §4b (labelled adapter, `open()` -> BBF_E_IO): failed confirm keeps "Half typed" + "Draft
  Brand", workspace and brand unchanged, one service call per attempt, dialog open with `ws.switch_failed`; Stay keeps
  drafts; failing retry identical; successful retry clears drafts and none appear in workspace B.
- Core: `a8984d8` merged with `--no-ff` (415c577); `bbf_api.c` R-1 cancelled-refresh waiter and R-2 exact loopback
  authority/port, with `test_api_transport` / `test_api_origin`. Core branch untouched; no history rewritten.
- Windows x64 phase03-build run https://github.com/hassan-anari/Blueberry/actions/runs/48318971114 on f9c1eaa
  (PR merge ref 76b0e35 = f9c1eaa into phase03/integration 823c40a): release 106/106, debug-asserts 106/106, stubs 58/58,
  all `success`. test_ui_workspace 137/137, test_ui_services 84/84 (N-11 grants), test_ui_header 373/373,
  test_api_origin, test_api_transport, test_net_grants PASS. Native selftest: screenshots 31/31, UIA walks 11/11,
  gui_exit=0 (release, debug-asserts); stubs gui_exit=3 by design (no native UI). contracts-v1 run 48318971068 success.
- Artifact `blueberry-ph03-win64-76b0e3561583` (id 16292898286, 23,368,277 bytes, zip sha256
  `982239b96506d73c5b823cbb1e9856c979e4d13ae55b7ec18a1dafc97145a92b` as downloaded); inner dist zip sha256
  `437900d34d2de1e597e96c70d19a4ae2a796f7e0041c8b388b83817486ce7929`; **blueberry.exe sha256
  `03e7d0f4204d6420a36b78de6cfc66c347be2eab97131c64363fc84a39d15fdf`**.
- Negative control: run 48316781880 on 415c577 failed test_ui_workspace 135/2 on the new §4b assertions (test
  expectations, corrected in f9c1eaa; product unchanged). Independent combined-tree evidence: QA run 48311839725 (PR #47).
- Local Linux headless: NOT RUN this task (sandbox has no system C compiler after reset; Windows CI is the evidence).
- Non-blocking observations O-1..O-5 recorded in UI_POLISH_BACKLOG.md.

## Remaining integration obligations (OPEN, not part of PH03-B02)
REQ-B-A-01/02/03, REQ-B-C-01 (A composes workspace_ops/account_ops; B binds in bb_workspace.c; brand `archived` +
storage selection after S-1); sync/offline and 409 snapshot_required / SSE reset mapping (never a synthetic "synced");
service-level package BUSY and recovery; real root-context replacement and second-instance singleton; hardware
Narrator, IME, per-monitor DPI, manual pointer. Legacy `bbf_net_authorized()` read remains in a diagnostics row only.

## Status: READY-FOR-TARGETED-DELTA-REVIEW (draft, not merged)

## Next action
Targeted delta review of PH03-B02 (f9c1eaa / exe 03e7d0f4…5fdf). No further B implementation planned. Do not merge.

## Baseline verification (local, Linux headless — NOT a Windows result)
`cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBB_WERROR=ON -DBB_FETCH_DEPS=ON` + `ctest -LE heavy`:
96/96 passed on 001b541 (headless software-rendered shell; Win32 window and UIA are Windows-only).

## Push mechanism note
`git push` over https is not authenticated in this sandbox; checkpoints are published through the GitHub Git Data API
(blobs/trees/commits with identical content, fast-forward ref update, verified by reading the ref back).

## PH03-INT01 integration update (2026-12-09)
REQ-B-A-01/02/03 landed as OD-6/OD-8 (`bbf_ui_workspace_ops`, `bbf_ui_account_ops`; size-gated context members).
`bb_workspace.c` now binds them when the context's size covers them (an older root still reports unavailable). The
packages page shows an explicit registry-recovery panel through OD-9 `bbf_ui_recovery_ops` (fresh diagnosis on
request, token + confirmation, BUSY → retry = re-diagnose, CONFLICT → new diagnosis, Complete/Roll back only);
`test_ui_live_services` covers both. New i18n keys `rec.*` (EN/FA parity). No link/sync-now/export control exists yet:
that needs OD-10. REQ-B-C-01's optional `bbf_brand_rename` is not introduced (OD-7).
