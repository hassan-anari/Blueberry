# A-CORE — native package host integration (CR-D1, CR-D2, CR-D3; N-12 host side, N-13 recovery)

| Field | Value |
|---|---|
| Branch / PR | `phase03/native-activation` → Draft PR #38 to `phase03/packages` |
| Base | package candidate `02a57d4c7b99f4c9095a9addc528a5bf830581e1` (PR #35 head) |
| Not touched | PR #36 / `phase03/core` |
| Record | `docs/development/phase03/contracts/PH03-CR-D123.md` (APIs, behaviour, 1.4.0 sync, UI requirements, singleton) |
| Last verified remote SHA / CI | latest `[PH03][A][CP-NN]` comment on PR #38 (a commit cannot embed its own SHA) |
| Status | IMPLEMENTED; Windows CI evidence in the PR comments; READY-FOR-REVIEW only when that evidence is green |

## Evidence split for N-12
- **Package side (D, unchanged here):** `test_pkg_native` — signed engine manifest, approved capabilities/ops/min sizes,
  dependency binding, single owner; D's own Windows run 48229748379 (phase02-build dispatch, D head).
- **Host side (A, this branch):** `test_pkg_host_cr` (+ `_pkgreg_fx`): real `bbf_host` + real `bbf_pkg_gate.c` + real
  module DLLs (`bb_test_module`, `_small`, `_extra`, `_swap`): activation + capability access, version-binding refusal,
  rollback + re-activation, undersized table (instance destroyed, DLL released, FAILED, never READY), undeclared
  capability (refused before create), table swapped after load (refused at require), missing hooks → refused before
  LoadLibrary, legacy v1-size gate cannot load an engine, BUSY lifecycle (CR-D3). `test_app_n13`: composition root.

## N-13 owner evidence (sanitized; raw report NOT committed)
Owner diagnostic on the affected Windows profile, Windows PowerShell 5.1: classification `foreign_prototype`,
blocks_open true, artifact `packages.db`, 90112 bytes, SHA-256 `4fabf759e4b1fe0d763602551d2e439fbaece12fdd69e5c88e85332ea2a40376`,
origin Phase 01 unified-foundation prototype (meta/installed/active/pins/txlog). Root cause confirmed.
Script fix: `matching_lines` now plain strings (5.1 serialised Get-Content's PS* note properties); CI
`phase03-n13-script` runs it under powershell.exe 5.1 and pwsh 7 on a synthetic profile.

## Owner validation on the affected profile (engineering ZIP from the CP comment)
1. Close Blueberry. Back up `%LOCALAPPDATA%\Blueberry` if desired (copy; nothing will be deleted anyway).
2. `blueberry.exe --diagnose-packages` → expect `foreign_prototype`, sha256 above, a `confirmation` value. Changes nothing.
3. `blueberry.exe --status` → Packages BBF_E_FORMAT plus the `diagnosis:` line.
4. The confirmed set-aside is exposed through `bbf_app_packages_set_aside` (UI button is B's work); until the UI lands
   it is exercised by tests only. Expected effect: `packages.db` renamed into `packages\recovered\<ms>-foreign_prototype\`
   with RECOVERY.json, identical hash; next start Packages BBF_OK, empty registry, nothing from the prototype active.

## Local results (Linux arm64 gcc, fixture/real storage; NOT a Windows PASS)
Full `ctest -LE heavy`: 103/103 PASS. Stub config (BB_FETCH_DEPS=OFF) core+packages: 21/21 PASS. mingw-w64 cross
build of the full tree: compiles (test_pkg_host_cr not built in the cross tree: no fetched deps there).

## Open
- B: UI items in CR-D123 §UI; singleton note in `bbf_ui.h`. C: none required (storage already holds packages.lock shared).
- Coordinated 1.4.0 bump after PR #36 and this PR (CR-D123 §1.4.0). Independent N-12 QA (E). CR-002 stays disabled.
