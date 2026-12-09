# A-CORE — native package host integration (CR-D1, CR-D2, CR-D3; N-12 host side, N-13 recovery)

| Field | Value |
|---|---|
| Branch / PR | `phase03/native-activation` → Draft PR #38 to `phase03/packages` |
| Base | package candidate `02a57d4c7b99f4c9095a9addc528a5bf830581e1` (PR #35 head) |
| Not touched | PR #36 / `phase03/core` |
| Record | `docs/development/phase03/contracts/PH03-CR-D123.md` (APIs, behaviour, 1.4.0 sync, UI requirements, singleton) |
| Last verified remote SHA / CI | latest `[PH03][A][CP-NN]` comment on PR #38 (a commit cannot embed its own SHA) |
| Status | **READY-FOR-REVIEW** on code head `95881828067dd8de7ecd7821e0560393631023aa` (this handoff commit is docs-only, `[skip ci]`) |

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

## Windows CI evidence (code head 95881828067dd8de7ecd7821e0560393631023aa)
- phase02-build dispatch (heavy=true) run **48238384566**: https://github.com/hassan-anari/Blueberry/actions/runs/48238384566
  release **success** (105/105, heavy soak PASS), debug-asserts **success** (105/105, heavy soak PASS), stubs **success**.
  Markers on Windows (release + debug-asserts): `app_n13=checked`, `cr_d1=checked class=foreign_prototype` (exact Phase 01
  schema, real storage), `cross_process=checked`, `cr_d2=checked`, `cr_d2_fail_closed=checked`, `cr_d3=checked`.
- Earlier run 48236999001 on `bafd66d`: debug-asserts success; release/stubs FAILED to build (`-Werror=format-truncation`
  in bbf_host.c at -O2), fixed in `9588182`.
- phase03-n13-script run 48236990874 (and dispatch 48237003000): Windows PowerShell 5.1 + pwsh 7 **success**,
  `matching_lines` plain strings, profile unchanged.
- Engineering artifact (unsigned, review only): `blueberry-ph02-win64-95881828067d` (artifact id 16252939842,
  16789315 bytes, Actions zip SHA-256 `402246d234c481af82fc0a41f06622a2082c6f5795d6a1294979c547afa8ff14`; inner
  `blueberry-ph02-win64-95881828067d.zip` SHA-256 `a2fedc6caee5bd2f370097d290c8401d051c2dae107874bf093022b22a8ce562`).
  **`blueberry.exe` SHA-256 `567e1aedccf4dbbaf13caa769aaeac960ec2c3a683c4b349acb187a369d92cf1`.**

## Known limitations
- Owner-profile recovery NOT RUN yet (needs the owner with the artifact above). UI button for set-aside not built (B).
- Workflow is phase02-build (the candidate predates phase03-build.yml); artifact names say ph02.
- The cross-process proof uses the advisory lock in a child process; a non-Blueberry tool holding packages.db open is
  covered only by Windows rename failure + rollback (D's behaviour), not by the lock.
- 1.4.0 version bump deliberately not done (see CR-D123). CR-002 engine activation disabled.

## PH03-A03 remediation — CHECKPOINT HANDOFF (session ended at capacity; NOT ready for delta review)
Details: `REMEDIATION_A03.md` (matrix, design, observations, integration notes).

| Item | Status |
|---|---|
| R1 handle-bound verification | IMPLEMENTED; Linux PASS (E03 N12-A strict); Windows NOT RUN |
| R2 LOADING in use + activation lease + pre-READY recheck | IMPLEMENTED; Linux PASS (N12-B both passes, N12-C bad=0); Windows NOT RUN |
| R3 legacy entry refuses engines | IMPLEMENTED; Linux PASS (N12-E); D tests updated (spec change) |
| R4 durable set-aside + resume | IMPLEMENTED; Linux PASS (`test_pkg_setaside_crash` 605/0, 18 crash points, real WAL; N13-E strict); Windows NOT RUN |
| R5 WAL-aware diagnosis (C + PS script) | IMPLEMENTED C (Linux PASS N13-H); PS script rewritten, **NOT RUN anywhere** (no pwsh locally) |
| R6 non-mutating refused open | IMPLEMENTED (pkg manager + storage pre-open check); Linux PASS (N13-H strict) |
| O1/O2/O4/O5/O6 | implemented; O3/O7 documented limitations |

Local results (Linux arm64, zig cc, Debug, BB_FETCH_DEPS=ON, WERROR OFF): validation copy `qa_e03_n12_validation`
89/0 PASS, `qa_e03_n13_validation` 102/0 PASS (all 10 former known defects hold correct behaviour); packages+core
labels pass except `test_file` (fails identically at baseline d51d406 on this Linux toolchain: hard-link append case;
passed on Windows CI before). Full ctest of the last commit was still running at checkpoint (unknown).
Not done: Windows CI of any A03 commit; `-DBB_WERROR=ON` gcc build; stubs build; mingw cross build; heavy suites.

### Next steps for a replacement session (in order)
1. Build with gcc `-DBB_WERROR=ON` (Linux) and fix warnings; build stubs (`-DBB_FETCH_DEPS=OFF`).
2. Dispatch `phase03-native-remediation.yml` (new; ref=phase03/native-activation, input ref=<sha>) — runs original
   E03 suites unchanged (expects 10 "NOT reproduced", 0 QA-FAIL), the validation copy, author suites, and exe/PS5.1/PS7
   parity on 11 profiles. Fix the PowerShell script first if parity fails (Read-WalPage1 is untested).
3. Dispatch `phase02-build.yml` {ref: phase03/native-activation, inputs: {ref: <sha>, heavy: true}} for release /
   debug-asserts / stubs + heavy; record run ids, artifact id, blueberry.exe SHA-256.
4. Update `REMEDIATION_A03.md` evidence, post `[PH03][A][READY-FOR-DELTA-REVIEW]` on PR #38. Do not merge.

### Reproduce locally
```sh
git checkout phase03/native-activation
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_FETCH_DEPS=ON -DBB_WERROR=ON
cmake --build build
ctest --test-dir build -L "packages|core|storage" -LE heavy --output-on-failure
build/qa_e03_n12_validation && build/qa_e03_n13_validation
build/tests/packages/test_pkg_setaside_crash
build/tests/packages/test_pkg_setaside_crash --make-profiles /tmp/a03-profiles   # parity fixtures
```
