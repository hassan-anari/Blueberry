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

## PH03-A03 remediation — READY-FOR-DELTA-REVIEW
Details: `REMEDIATION_A03.md` (matrix, design, observations, integration notes, Windows evidence).

**Executable revision: `3e276f2e36bb59652bd4e40e760a5d04d23d0795`.** Later commits on the branch change only CI
gates and documentation (`31e8c33` workflow, then the handoff commit); the final remote SHA is in the
`[PH03][A][READY-FOR-DELTA-REVIEW]` comment on PR #38.

| Item | Windows x64 (locked MinGW UCRT64, GCC `-Werror`) |
|---|---|
| R1 handle-bound verification | PASS (original N12 marker NOT reproduced; validation copy strict) |
| R2 LOADING in use + activation lease + pre-READY recheck | PASS (N12-B both passes, N12-C stress, N12-D BUSY) |
| R3 legacy entry refuses engines | PASS (N12-E) |
| R4 durable set-aside + resume | PASS (`test_pkg_setaside_crash`, both registry variants: `setaside_crash=checked points=18`, real subprocess termination, real SQLite WAL) |
| R5 WAL-aware diagnosis (C + PS 5.1/7) | PASS (N13-H; parity exe = PS 5.1.26100 = PS 7.6.10 on 11 profiles, all read-only) |
| R6 non-mutating refused open | PASS (`wal_diag=checked refused_open_unchanged=checked`; N13-H strict) |

Windows evidence (all on source `3e276f2`):
- `phase03-native-remediation` run **48256832516** (workflow from `31e8c33`, input ref `3e276f2`), release + debug-asserts:
  original PR #41 suites @ `f1b69b9` unchanged: 10/10 markers NOT reproduced, 0 QA-FAIL, n12 pass=85 fail=0 unexpected_ok=4,
  n13 pass=120 fail=0 unexpected_ok=6 (their verdict=FAIL is the suites' "remove the marker" signal); validation copy
  n12 89/0 PASS, n13 126/0 PASS, 10 QA-FIXED, all 12 markers; author suites 31/31; parity `a03_parity=checked profiles=11`.
  Validation-copy diff vs `f1b69b9`: 3 files, 29+/8- (QA_KNOWN macro + target names/labels) + README.
  Evidence artifacts `a03-evidence-release-1` id 16261880303 (`sha256:28080676740e2883d6803cb9febc13729f2542a80e7790527b7004d0c47e732b`),
  `a03-evidence-debug-asserts-1` id 16260603804 (`sha256:2f91ea3be03167cff36c3531827b3a2bacd74a00c933149a9cf275bd92ab15c7`).
  (Run 48255448695 on the same source with the previous workflow gates: also green.)
- `phase02-build` run **48255454020** (`heavy=true`): release 109/109, debug-asserts 109/109, stubs 53/53,
  heavy `test_lifecycle_soak` 1/1 (8/0) in release and debug-asserts.
  **Release artifact** `blueberry-ph02-win64-3e276f2e36bb` id **16261256996** (zip digest
  `sha256:ede0f868187c87c1d72bf8e307ebd79e87d3f81dccd92628a356bdf4f9c089be`); inner zip
  `973ecdbaf20dad0bb2f4b012ec77d1c61dd0922a96d515c7782327d7e1edd516`; **`blueberry.exe` SHA-256
  `8a59cae4ce0f52797075fc58b5fc1d8996deaedd29f4d203f795e5fc06301d6f`** (verified by download against `SHA256SUMS.txt`;
  `--version` reports `source=3e276f2e…`). Unsigned engineering build, NOT A RELEASE.
- contracts-v1 (PR, `3e276f2`) 48255450407 success; phase03-n13-script (PR) 48255450357 success. Contract stays 1.3.0.

Fixes made in this session (only material failures in the remediation scope):
- `212d3b4` workflow YAML unparseable (unquoted `: ` in a step name) — the cause of run 48251411016 (no jobs).
- `d1fe873` GCC `-Werror=misleading-indentation` in `test_pkg_setaside_crash.c` (no behaviour change).
- `64ac9ed` **R6 Windows regression**: `bbf_sqlite_peek` opened the file set share-read-only, so the pre-open check hit a
  sharing violation whenever another SQLite connection held `packages.db` and refused every concurrent open
  (6 storage/package suites failed on Windows only). Now an internal observer open (`bbf__file_open_observer`: read-only,
  READ|WRITE|DELETE sharing on Windows, POSIX unchanged); R1 binding keeps `BBF_FILE_READ`. Also a release
  `-Werror=format-truncation` in `sa_crash`.
- `3e276f2` R6 pre-open check against a moving file set (peers' live WAL): unreadable/truncated/unusable-WAL outcomes are
  re-examined for at most ~400 ms; only a persisting result refuses (MB-13 two-process pins failed otherwise).
- `31e8c33` remediation workflow gates made real (marker count was a no-op under `set -e`; diff(1) missing in msys2).

Local (Linux aarch64, zig cc): `-DBB_WERROR=ON` stops on a pre-existing `bbf_proc.c` line (PH02, zig/glibc headers'
`_Generic` under C99 pedantic) — toolchain-specific, not evidence; GCC `-Werror` acceptance is the Windows MinGW CI.
Linux results are not used as Windows acceptance.

Preserved obligations: storage integration conflict with PR #34 / `phase03/storage` (`bbf_pkgreg_open`,
`bb_stg_fence_probe`, `bb_stg_member_probe`, now also `pre_open_once`/`pre_open_check`); coordinated 1.4.0 adoption
(R3 behaviour change, new additive APIs; `bbf__file_open_observer` is internal, not contract); D-owned files taken by
integration from this branch; recovery UI (B); owner-profile recovery NOT RUN (out of scope); CR-002; production signing;
engine activation stays disabled (no engine package in any catalogue or trust store; no production trust roots added).
PR #41 / `phase03/qa-native-activation` not modified. Next: independent E-QA delta review of `14ea200..3e276f2`.

## PH03-A04 registry-concurrency remediation — READY-FOR-TARGETED-DELTA-REVIEW

Full record: [`REMEDIATION_A04.md`](REMEDIATION_A04.md). Executable revision **`8b32db756265dd732b9a048691b7efa4b4449eea`**
(A03 `3e276f2` kept as the negative control).

| Finding | Root cause | Fix |
|---|---|---|
| QA-D-2 (Medium) SQLITE_READONLY in a live peer while the registry is observed (Windows) | SQLite `winOpen` reopens an existing file READ-ONLY, without retry, when its read-write `CreateFile` fails; the N-13 diagnosis held share-read-only handles (`file_contains`) on `packages.db`/`-wal`. Negative control M1 reproduces it deterministically; the QA's delete-pending theory (M2) does not reproduce on `windows-2025` | observer open `FILE_SHARE_READ|WRITE`, never DELETE; diagnosis reads only through it; `-shm`/`-journal` sized by path (no handle). No READONLY→BUSY mapping, no commit retry |
| QA-D-1 (Low) concurrent first creation / migration refused | migration outside any cross-process exclusion (pre-existing since `d51d406`) | init lock = exclusive byte 1 of `packages.lock` (order byte 0 shared → byte 1); creation, migration + backup, legacy import and every refusal verdict under it; bounded 15 s then BUSY |
| ΔO2 "~400 ms" = 1.08–1.18 s | 80 × Sleep(5) at Windows timer granularity | bound = 0.4 s elapsed monotonic + one final examination (Windows 400–416 ms) |

| Run | Result |
|---|---|
| `phase03-native-a04` **48338571465** (8 repetitions/job, QA `e6d792b`) | candidate + combined (`8b32db7`+`aa6727f`, tree `869f8848…`) release/debug-asserts: QA delta 8/8 PASS, D-1 create 8/8, create_observe/steady/steady_observe 8/8 clean, 0 commit errors, 0 refusals, revisions exact; originals 10 NOT reproduced; strict n12 89/0, n13 126/0; author 110/110 (combined 114/114). Negative 3e276f2: 3 + 6 SQLITE_READONLY, create phases 0/8 |
| `phase03-native-remediation` **48338577929** | green: originals 10/10, validation copy, author 31/31, parity 11/11 read-only (exe, PS 5.1, PS 7) |
| `phase02-build` heavy **48338584588** | release 110/110, debug-asserts 110/110, stubs, soak 8/0 |
| Release artifact **16303046832** | zip `sha256:99938e84…db88`; **`blueberry.exe` SHA-256 `e6a3c28c232b10d33a4c8fe750f5b402a78a3501fd80adb5c1415376f549edd5`**; unsigned, NOT A RELEASE |

Preserved: contracts 1.3.0, engine loading, signing/trust, UI, storage sync and every PR #34 file, QA source/PR #41,
owner profile; engine activation disabled. Next gate: independent targeted delta review of `4c3675b..8b32db7`.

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
