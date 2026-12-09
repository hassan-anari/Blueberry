# PH03-E03 — Independent Packages + Native Host acceptance (N-12, N-13)

> **2026-12-09 PH03-E03-DELTA:** the remediated heads (`4c3675b`, executable `3e276f2`) are judged in
> [FINAL-DELTA-VERDICT](#final-delta-verdict) at the end of this file. §1–§6 below are the original review of `d51d406`, kept unchanged.

| | |
|---|---|
| Package candidate (PR #35, `phase03/packages`) | `02a57d4c7b99f4c9095a9addc528a5bf830581e1` (untouched) |
| Host candidate (PR #38, `phase03/native-activation`) | `d51d40678588b7217ae3ebf0052e5f6474fe14e8` (untouched) |
| Tested executable revision | `95881828067dd8de7ecd7821e0560393631023aa` — `d51d406` adds only `NATIVE_ACTIVATION.md` (verified `git diff`) |
| Review branch / PR | `phase03/qa-native-activation` (from `d51d406`), Draft PR #41 → `phase03/native-activation`. QA-owned paths only |
| Execution | Windows x64 (`windows-2025`, the locked MSYS2 UCRT64 toolchain of phase02-build, release + debug-asserts) and Linux arm64 (local, non-authoritative) |
| Date | 2026-12-09 |

## FINAL-QA-VERDICT

| # | Question | Verdict |
|---|---|---|
| 1 | PR #35 package-side integration into `phase03/integration` | **GO (conditional)** — every defect below is latent in the shipped composition: production trust is empty, no engine package can be installed, set-aside is not reachable from the UI. Integration must not be read as N-12/N-13 acceptance; R1–R6 are tracked against N-12/N-13. |
| 2 | PR #38 host-side integration | **GO (conditional)** — same reasoning; the CR-D2 hooks, fail-closed paths, BUSY handling and rollback hold on real Windows DLLs. R2 (host half) required before activation. |
| 3 | N-12 technical acceptance | **NO-GO** — QA-N12-1 (Medium: verification and LoadLibrary not bound to the same file) and QA-N12-2 (Medium: package changes complete while the module is LOADING) defeat the "verified at every activation / never while in use" guarantees; QA-N12-3 (Low). |
| 4 | N-13 recovery implementation | **NO-GO (conditional)** — read-only diagnosis, state-bound tokens, cross-process exclusivity, real Windows partial-failure rollback and preservation all PASS; interrupted recovery / safe restart FAIL (QA-N13-1/2, Medium) and WAL-held prototype data is misdiagnosed and modified by a refused open (QA-N13-3/4). Fix before the recovery UI is wired. No owner-profile acceptance is claimed. |
| 5 | Conditions before actual engine activation | R1–R6 closed with these QA suites green on Windows; then the separate gates: coordinated 1.4.0 adoption, PH03-CR-002, UI wiring (B), owner-profile test, production signing/trust (DEC-009), independent re-run of N-12 on the final combined head. See §6. |

Labels: **PASS** executed here; **FAIL** reproduced defect; **NOT RUN** not executed. Author evidence is reused only as
evidence, never as independent acceptance.

## 1. Evidence

| Evidence | Result |
|---|---|
| Author package heavy CI 48232276141 (`02a57d4`) | verified: release / debug-asserts / stubs success |
| Author host heavy CI 48238384566 (`9588182`) | verified: all three success; log: 105/105, soak PASS, markers `cr_d1=checked class=foreign_prototype`, `cr_d2`, `cr_d2_fail_closed`, `cr_d3`, `cross_process`, `app_n13`; `source_sha=9588182…` |
| Author PS CI 48236990874 (`bafd66d`) | verified success (5.1 + 7) — exercised only a **corrupt** synthetic profile |
| Independent suites on Windows x64 | run **48243788874** on QA head `3e62afe` (exact head checked out): release + debug-asserts **success**; `qa_e03_n12` 86 pass / 4 known defects, `qa_e03_n13` 124 pass / 6 known defects, 0 fail, 0 unexpected; every defect below reproduced on Windows |
| Author N-12/N-13 suites re-run on the QA runner | run 48243788874: 9/9 passed in both configs (test_pkg_host_cr/_native/_n13 + `_pkgreg_fx`, test_app_n13, test_pkg_lifecycle) — reuse |
| exe / PowerShell 5.1 / PowerShell 7 cross-check | run 48243788874 (release), PS 5.1.26100 and 7.6.10: 7 synthetic classes (foreign_prototype ×2 incl. -wal/-shm, corrupt, unknown, newer_unsupported, older_supported, current) — `blueberry.exe --diagnose-packages`, PS 5.1 and PS 7 agree with the C diagnosis, profiles byte/mtime-identical: **PASS** |

Suites: `qa/phase03/native-activation/tests/` (`qa_e03_n12.c`, `qa_e03_n13.c`, `qa_e03_common.c`), injected into the
unchanged build with `-DCMAKE_PROJECT_INCLUDE=qa/phase03/native-activation/qa_hook.cmake`. They use the real host
(`src/core/bbf_host.c`), the real product gate adapter (`src/app/bbf_pkg_gate.c`), the real package manager (test-trust
build: fixture keys only), real storage (SQLite registry) and real module DLLs. A reproduced defect prints
`QA-KNOWN <id> reproduced`; if the behaviour becomes correct the suite fails until the marker is removed (strict).

## 2. Findings

### QA-N12-1 — Medium — the binary loaded is not bound to the binary verified (TOCTOU)
* **Where:** `src/packages/pkg_ops.c` `pkg_u_native_entry` hashes the entry by path (L386) and returns the path
  (L406); the owner lock is released; `src/core/bbf_host.c` `bbf_host_load` opens it later by path (L412). No handle
  is held between hash and `LoadLibrary`, and nothing re-checks the image after load.
* **Reproduction:** `qa_e03_n12` N12-A. A wrapping gate calls the real `verify_native_entry_ex`, then replaces the
  verified file with another build of the module that has an identical descriptor (`bb_test_module_swap`). Windows:
  `load=BBF_OK`, loaded file SHA-256 ≠ signed SHA-256; `bbf_pkg_verify` afterwards reports the tampering.
* **Impact:** the "signature and inventory re-verified at every activation" guarantee can be raced by any process with
  write access to the package store (same-user). Descriptor/table checks do not help when the descriptor matches.
* **Remediation (R1):** verify through a handle and keep it across `LoadLibrary`: open the entry with
  `FILE_SHARE_READ` only (no write/delete sharing), hash that handle, load, then close (Windows refuses writes/renames
  while the handle is held and while the image is mapped); or hash again from a handle opened after `LoadLibrary`
  (image section mapped) before `create()`. Keep N12-A as the regression.

### QA-N12-2 — Medium — package operations complete while the module is LOADING
* **Where:** `bbf_host.c` `is_loaded_state` (L64) excludes `BBF_MOD_LOADING`; the product wires
  `bbf_pkg_set_loaded_query` to it (`bbf_app.c`), and the package manager's "never while in use" guards
  (`pkg_ops.c` remove L293, rollback L324) consult only that. Between the gate's verification and READY (L456) a job
  thread can roll back or remove the very version being loaded.
* **Reproduction:** `qa_e03_n12` N12-B: a worker thread completes the operation after the last table verification,
  before READY (the same operation is refused BUSY while READY — control). Windows: rollback → module READY 1.0.0 while
  the active version is 1.0.1; remove → registry commits the removal ("files could not be deleted … retried at the next
  start", BBF_E_BUSY) and the module is READY with no installed package. Linux: remove succeeds outright.
* **Impact:** the version binding and the "never removed while in use" rule are bypassed by an ordinary UI job; the
  host serves capabilities of a version that is no longer installed/active; deferred deletion of a mapped DLL.
* **Remediation (R2):** count LOADING as in use (host `is_loaded`), and/or have the package manager hold an activation
  lease from `verify_native_entry_ex` until the host reports load success/failure; re-check `active == desc->version`
  under the owner immediately before READY. Stress (N12-C) found no other inconsistency (bad=0) under 4 s of
  load/require/unload vs import/rollback/remove.

### QA-N12-3 — Low — the legacy public `bbf_pkg_native_entry` still hands signed engines to an unverifying gate
* **Where:** `src/packages/pkg_owner.c` `bbf_pkg_native_entry` (L228) returns engine binaries; only the product
  adapter's legacy member refuses them (`bbf_pkg_gate.c gate_verify`).
* **Reproduction:** N12-E: a v1-size gate built on the public function loads the undersized-table variant (table 16 <
  signed 24) and `bbf_host_require` serves it. The product gate refuses the same package (control).
* **Disposition:** documented "known limit" in PH03-CR-D123; outside the product composition. **Remediation (R3):**
  before the 1.4.0 freeze make `bbf_pkg_native_entry` refuse `BBF_PKG_ENTRY_ENGINE` packages (as `gate_verify` does)
  so only `_ex` callers obtain engines.

### QA-N13-1/2 — Medium — interrupted set-aside: no safe restart, the next start deletes the remaining prototype files
* **Where:** `src/packages/pkg_diagnose.c` `set_aside_locked` moves `packages.db` first (`DB_FILES`, L432) and its
  companions after; diagnosis then reports `incomplete` (`blocks_open: true`, L118) with `set_aside_allowed: false`;
  but the real storage open does **not** refuse: it creates a fresh registry and deletes the orphan `-wal`/`-shm`.
  N13_RECOVERY.md §2 documents "-wal without db → incomplete, error, never reset".
* **Reproduction:** `qa_e03_n13` N13-E — the exact on-disk state of a crash after the first rename (RECOVERY.json
  written, `packages.db` moved, `-wal`/`-shm` not yet moved), with synthetic and with **real SQLite WAL frames**.
  Windows: `classification=incomplete set_aside_allowed=false open=BBF_OK orphan_wal_kept=0`.
* **Impact:** a crash/power loss inside the recovery leaves a profile the product cannot finish recovering, and the next
  ordinary start destroys un-checkpointed prototype data that the recovery promised never to delete.
* **Remediation (R4):** (a) the registry open fails closed when `packages.db` is absent but `-wal`/`-shm`/`-journal`
  exist (as documented); (b) move the companions first and `packages.db` last (or stage the set in one directory
  rename); (c) diagnosis recognises a `recovered/*/RECOVERY.json` whose moves are incomplete and offers a token-bound
  completion.

### QA-N13-3 — Low/Medium — a prototype whose content lives in its WAL is diagnosed as `fresh`
* **Where:** `pkg_diagnose.c` L149: page 1 without schema and a `-wal` present → `C_FRESH`, non-blocking ("header may
  lag the log").
* **Reproduction:** N13-H — prototype schema and rows in a valid WAL, `packages.db` = header page only: diagnosis
  `fresh`, `blocks_open=false`, no set-aside offered; the open then fails `BBF_E_FORMAT`. The owner's confirmed profile
  (90112-byte main file) is not of this shape.
* **Remediation (R5):** when a `-wal` with valid frames exists and page 1 lacks the schema, read page 1 from the WAL
  frames (read-only) or classify `unknown`/blocking.

### QA-N13-4 — Low/Medium — a refused open rewrites a foreign registry ("existing files left untouched" is not true)
* **Where:** storage's SQLite open runs WAL recovery before the registry check; D appends
  `[registry: …; existing files left untouched]` to the failure.
* **Reproduction:** N13-H: after `BBF_E_FORMAT`, `packages.db` grew 4096 → 45056 bytes (WAL checkpointed into it) and
  `-wal`/`-shm` were deleted (Windows and Linux). Content is preserved inside `packages.db`; bytes are not.
* **Remediation (R6):** probe candidate registries without recovery (read-only/immutable open, or check page 1 in the
  main file and WAL before a read-write open), or stop claiming "untouched" for WAL-mode files. Owner C/D.

**Remediation list (finite):** R1 handle-bound verification; R2 LOADING counts as in use / activation lease; R3 legacy
API refuses engines; R4 fail-closed open on orphan companions + safe set-aside order + completion path; R5 WAL-aware
diagnosis; R6 non-mutating probe or corrected message. None needs a contract change except R3 (behaviour of an existing
1.3.0 function — fold into the 1.4.0 adoption).

## 3. Observations (non-blocking)

| Id | Observation |
|---|---|
| O1 | A failed set-aside leaves `recovered/<ms>-<class>/RECOVERY.json` listing files as moved although they were restored (trace only). Record the rollback in it. |
| O2 | `bbf_pkg_active_ex` maps every owner-entry failure (also a closed handle, `BBF_E_ARG`) to `BBF_E_BUSY`. |
| O3 | `g_live` (handle registry) is read without the owner mutex; freed-address reuse can revive a stale handle (ABA). Benign in the composition (handles closed on the owner thread). |
| O4 | `packages.lock` is opened with `FILE_SHARE_DELETE`; a third-party tool can delete/replace the lock file while held (POSIX delete semantics), defeating exclusivity. Not exercised. |
| O5 | Capability table function pointers are not checked (only ABI and size); the contract leaves table contents to the module. Descriptor pointers are checked by `bbf_module_negotiate`. |
| O6 | Importing a newer version while the old one is READY is allowed by design; `bbf_host_require` re-verifies a re-queried table against the **current** active binding, not the loaded version's. |
| O7 | Host-level dependency binding is not re-tested independently (the test module declares no `requires_caps`); package-side evidence is the author's `test_pkg_native`. |

## 4. Area results

| Area | Result | Evidence |
|---|---|---|
| Signed engine manifest, dependency verification, capability allowlists | PASS (author `test_pkg_native`, re-run on Windows); untrusted signer refused (N12-G) | reuse + N12-G |
| Exact version binding | PASS at load; **FAIL** across the LOADING window (QA-N12-2) | N12-B/C |
| Descriptor before create, ABI / min table sizes, undeclared / substituted tables | PASS (author `test_pkg_host_cr` re-run; undersized table refused by the product gate in N12-E control) | reuse + N12-E |
| Missing hooks / legacy gate | product: PASS (N12-F: flag withheld → still verified); public legacy API: **QA-N12-3** | N12-E/F |
| Single owner, concurrent host access, BUSY | PASS: main never waits, READY module stays usable, state BUSY not NOT_INSTALLED, load BUSY then retry OK (N12-D); stress consistent (N12-C) | N12-C/D |
| Load / unload / rollback / failure cleanup with real Windows DLLs | PASS except QA-N12-1/2 | N12-A..G |
| No activation of unverified / tampered / prototype packages | PASS (tampered on disk while unloaded → refused; prototype rows never listed/active/trusted after recovery) | N12-G, N13-F |
| Read-only diagnosis | PASS (whole-tree snapshot incl. mtimes, no lock file) for 5 classes; exe/PS cross-check | N13-A + workflow |
| Token bound to diagnosed files; stale/invalid refused | PASS: forged class, upper-case, wrong length, missing class, 1-byte same-size change, new journal, other profile's token → refused, nothing changed; single use | N13-B |
| Cross-process exclusivity, manager active elsewhere | PASS: real package manager in a child process → BUSY, also via alias spellings (trailing `/`, `..`, upper-case backslash on Windows) | N13-C |
| Partial rename failure and rollback | PASS on Windows with a real sharing violation on `packages.db`, `-wal`, `-shm`: every moved file restored byte-identical; same token valid afterwards | N13-D |
| Interrupted recovery, safe restart | **FAIL** (QA-N13-1/2) | N13-E |
| Preservation of registry bytes, payloads, user data | PASS for set-aside; **QA-N13-4** for a refused open with WAL | N13-F/H |
| Valid Phase 02 registries; newer/unknown refused | PASS: schema-1 and current never set aside and open; newer refused INCOMPATIBLE with files untouched (empty working dirs only); unknown classified | N13-G |
| PowerShell 5.1 and 7 | PASS: 7 classes incl. exact prototype schema, read-only, agree with exe and C (QA-N13-3 shape not included: script and C share the rule) | workflow |

## 5. Scope statements
* No owner-profile recovery acceptance is claimed; the owner test and the recovery UI remain separate.
* Synthetic profiles only (exact historical schema text from `tests/fixtures/packages/n13`); no owner data.
* No implementation file was edited; the reviewed branches are unchanged.

## 6. Conditions before actual engine activation
1. R1–R6 closed; QA-KNOWN markers removed and `qa-phase03-native-activation` green on Windows x64 on the combined head.
2. Coordinated 1.4.0 adoption (CR-001 + CR-D1/D2/D3) as one commit after both PRs, with R3's behaviour change recorded.
3. PH03-CR-002 interop adoption (separate gate); `bbf_interop.h` only after N-12 acceptance.
4. B: recovery UI per CR-D123 §UI (token from the same diagnosis, BUSY/CONFLICT/STATE handling, never automatic); BUSY
   state in the Packages UI; `bbf_ui` singleton note.
5. Owner-profile validation with the engineering artifact (diagnose → confirmed set-aside → empty registry).
6. Production trust/signing (DEC-009): no engine package in any catalogue or trust store until then.
7. Independent N-12 re-acceptance on the final combined head (this suite + author suites).


---

# PH03-E03-DELTA — independent delta acceptance of the A03 remediation (appended; §1–§6 above are the original review, unchanged)

| | |
|---|---|
| Original reviewed candidate | `d51d40678588b7217ae3ebf0052e5f6474fe14e8` (executable `9588182`, run 48243788874) |
| Remediated implementation HEAD (PR #38) | `4c3675b9c203077a205ff5ee48be000041bea686` |
| Tested executable revision | `3e276f2e36bb59652bd4e40e760a5d04d23d0795` |
| PR #35 package side | `02a57d4c7b99f4c9095a9addc528a5bf830581e1` (unchanged; integration takes PR #38's versions of the D files) |
| Storage candidate (PR #34) | `aa6727f70318d71e01d7eacc243bce090ec916ed` |
| Isolated combined candidate | `git merge 3e276f2 aa6727f` — tree `b06777bf15909c9f7201f8e195ff85beee525779` (built in CI and locally, never pushed) |
| QA heads | delta harness `ff877c7` → D4 fix `ab28a1a` → workflow `c3cfa6e`/`0804fdd`/`1473489` → D-1 split + baseline + combined `fc8ed20` → `48dfc49` |
| Windows x64 runs (QA) | **48316180606** (QA `1473489`), **48318661959** (QA `fc8ed20`), **48323688969** (QA `48dfc49`), **48327435651** (QA `2800c4a`, incl. combined) — workflow `qa-phase03-native-delta.yml` |
| Date | 2026-12-09 |

## FINAL-DELTA-VERDICT

| # | Question | Verdict |
|---|---|---|
| 1 | PR #35 + PR #38 component integration | **GO (conditional)** — every original defect is fixed on Windows; integration must carry PR #38's D-file versions and the storage pre-open check (§Δ5). Engine activation stays disabled (empty production trust). |
| 2 | Closure of R1–R6 | **R1 CLOSED · R2 CLOSED · R3 CLOSED · R4 CLOSED · R5 CLOSED · R6 CLOSED for QA-N13-4** (a refused open changes no byte, Windows). R6's Windows observer open (`64ac9ed`) introduces a new, separate finding **QA-D-2** (Medium) — tracked as a follow-up, it does not reopen QA-N13-4. |
| 3 | N-12 technical acceptance | **GO** (component, on executable `3e276f2`, Windows x64 release + debug-asserts): N12-A..G strict PASS, original markers QA-N12-1/2/3 not reproduced. Final combined-head re-acceptance remains a separate gate. |
| 4 | N-13 recovery component acceptance | **GO (conditional)** — strict N13 PASS, OS-terminated set-aside (D-4) always resumable, every byte exactly once, refusals non-mutating, exe/PS 5.1/PS 7 parity 16/16 incl. the author's exact artifact. Condition: QA-D-2 fixed (or explicitly accepted by the owner) before the recovery UI and multi-process registry use ship. No owner-profile acceptance is claimed. |
| 5 | Storage integration compatibility | **GO** — `3e276f2` + `aa6727f` merge with **no textual conflict** (disjoint file sets; PR #34 does not touch `bb_stg_pkgreg.c`); isolated combined tree `b06777bf…` on Windows debug-asserts: author 113/113 incl. all 15 storage suites (m0005, m0006, sync, contract, pkgreg, membership), original 10/10 NOT reproduced, strict PASS, D-2/D-3/D-4 PASS; D-1 shows only QA-D-1/QA-D-2 exactly as on `3e276f2` alone. |
| 6 | Readiness for coordinated native contract 1.4.0 adoption | **GO (conditional)** — the A03 surface is additive (`bbf_pkg_set_aside_resume`, `BBF_PKG_RESUME_*`, `bbf_file_identity/rewind/load_path`, `bbf_path_identity`, `bbf_sqlite_peek`, `bbf_rename_noreplace`, `bbf_dl_path`) plus the recorded R3 behaviour change and the new `interrupted_recovery` class; adopt as ONE coordinated commit after both PRs. QA-D-1/D-2 need no contract change. |
| 7 | Remaining before actual product engine activation | §Δ7 — QA-D-2 fix; QA-D-1 decision; recovery UI (B); owner-profile test; PH03-CR-002; production signing/trust (DEC-009); coordinated 1.4.0; final combined-head acceptance on Windows. |

Labels as in §1: **PASS** executed here on Windows x64; **FAIL** reproduced; Linux arm64 runs are development aids only.

## Δ1. Harness correction (QA-owned)
D-4 called `fx_open(pk, …)` with the packages directory; `fx_open` takes the **profile root** and appends `/packages`
(`tests/packages/pkg_fixture.c` L231). The call opened a nested `packages/packages/` registry: a spurious successful
open (`pm == NULL` failed) and one extra registry file set (`nn != no`) in each of the 6 interrupted iterations — the 12
local failures. Caller corrected to the profile root (`ab28a1a`); no assertion changed. Local Linux re-run: delta
2070/0, all 12 gone. On Windows D-4 then passed in every run (below).

## Δ2. Windows x64 results on the exact executable revision `3e276f2`

| Gate | release | debug-asserts | Runs |
|---|---|---|---|
| Original suites unchanged (`qa_native`) | 10/10 markers **NOT reproduced**, 0 QA-FAIL; n12 85 pass + 4 unexpected_ok, n13 120 pass + 6 | same | 48316180606, 48318661959, 48323688969, 48327435651 |
| QA strict copy (`qa_native_strict`, generated, `QA_KNOWN` → assertion) | **PASS** n12 89/0, n13 126/0, 10 QA-STRICT-OK, all 12 area markers incl. `qa_n13_partial=checked mode=windows-sharing` | **PASS** same | all four |
| D-3 persisting refusals | **PASS**: invalid WAL / truncated main → FORMAT after bounded re-examination (1.08–1.18 s), hot journal / orphan companions / pending marker → STATE at once (≤0.5 ms); every file set byte- and mtime-identical | **PASS** | all four |
| D-2 one large-WAL writer vs repeated opens | **PASS**: 508–907 opens per job, 0 refused, 0 BUSY, worst open 7.8–9.6 ms; writer 0 errors | **PASS**: 638–809 opens, 0/0, worst 7.9–10.4 ms | all four |
| D-4 OS termination (TerminateProcess) during set-aside, real WAL prototype | **PASS**: 23–24 kills per job; 17–19 before the marker, 0–2 committed before the kill, 5–6 interrupted → resumed (complete 2–3, rollback 2–3), every file exactly once, never split | **PASS** | all four |
| D-1 multi-process registry (4 processes) | **FAIL** — see QA-D-1 (first creation) and QA-D-2 (external observer) | **FAIL** | all four |
| Author suites (every non-heavy test of the build, incl. author validation copy) | **109/109** | **109/109** | 48318661959, 48323688969, 48327435651 |
| exe / PowerShell 5.1.26100 / PowerShell 7.6.10 parity, read-only | **16/16** profiles (7 QA N-13 + 5 QA delta + 4 author A03): `blueberry.exe` built here **and the author's artifact exe** (`8a59cae4…`), PS 5.1, PS 7 agree with the C diagnosis; every profile byte/mtime-identical | n/a (release only) | 48318661959, 48323688969, 48327435651 |

QA delta profiles (QA-stated expectations, generated with real SQLite and a real OS-terminated set-aside):
`d_wal_only_prototype`/`d_large_wal_prototype` → `foreign_prototype`, `d_orphan_companions` → `incomplete`,
`d_invalid_wal_header` → `incomplete`, `d_interrupted_recovery` → `interrupted_recovery` (reached after 4 kills).

**Windows behaviour verified:** handle-bound load (N12-A strict), LOADING counted as in use (N12-B strict), legacy API
refuses engines (N12-E strict), interrupted recovery resumable / orphan companions never adopted (N13-E strict + D-4),
WAL-aware diagnosis (N13-H strict + parity), non-mutating refusal (N13-H strict + D-3), bounded transient re-examination
(D-3 timings), observer opens beside live connections (D-1/D-2 — QA-D-2 below).

## Δ3. Delta findings

### QA-D-1 — Low — concurrent FIRST creation of `packages.db` is refused (pre-existing, storage; not an A03 regression)
* **Reproduction:** D-1 phase `create*`: 4 processes call `bbf_pkgreg_open` on an empty root at once. Refusals at
  iteration 0/1: `migration 1: table pkgreg_meta already exists`, `migration 2/3: … already exists` (BBF_E −18),
  `no verified pre-migration backup of packages.db (schema 1)` (−5), `pre-migration backup name already in use: retry`, and — A03 only — `a hot rollback journal exists
  beside packages.db` (STATE, the creating peer's transient `-journal` before WAL is set).
* **Classification:** the same storm on the **pre-A03 baseline `d51d406`** (Windows run 48318661959 baseline job;
  Linux): 3 of 4 children refused with the migration errors → pre-existing in registry creation/migration (C-owned
  `bb_stg_pkgreg.c` open path). A03 only changes which error the loser sees. Once created, steady-state opens are
  never refused (below).
* **Impact:** only a profile's very first start with several processes racing; the loser fails closed, nothing is
  damaged, the next open succeeds. **Remediation (C):** create/migrate under the exclusive `packages.lock` (or retry
  the open once when the schema changed underneath); treat a `-journal` beside a 0-page main file as transient.

### QA-D-2 — Medium — on Windows an observer of the registry files can make a live peer's commit fail (A03 `64ac9ed`)
* **Where:** `bbf__file_open_observer` (`src/platform/bbf_file.c`, FILE_SHARE_READ|WRITE|DELETE) used by
  `bbf_sqlite_peek`, hence by every R6 `pre_open_check` (`bbf_pkgreg_open`, `bb_stg_fence_probe`,
  `bb_stg_member_probe`), `bbf_pkg_diagnose_json`, startup diagnosis and `--diagnose-packages`.
* **Reproduction:** D-1 phases on a pre-created registry, 4 writer processes × 60 open/CAS-commit/close:
  `steady` (peers only; their own pre-open checks) — **0** errors in 6 exact + 3 baseline + 1 combined Windows jobs
  (≈2400 commit attempts); with a 5th process peeking + diagnosing the live file set (`steady_observe`,
  `create_observe` after creation, and the original single-phase storm; 320–630 peeks each) — **15** commits failed
  `registry commit: I/O: attempt to write a readonly database` (SQLITE_READONLY) in all 8 exact jobs that ran D-1 with
  an observer plus the combined job (48316180606: release 3, debug 1; 48318661959: debug 1, release 0;
  48323688969: release 2, debug 1; 48327435651: release 3, debug 3, combined 1). Never on Linux.
* **Impact:** a legitimate registry commit fails (`BBF_E_IO`) while any other process diagnoses or pre-checks the
  registry; the CAS revision stays consistent and nothing is corrupted (final open + revision count verified). It
  contradicts the `64ac9ed` claim "neither fail on nor obstruct a live SQLite connection".
* **Probable mechanism (not proven):** the observer's handle with delete sharing lets SQLite's `-wal`/`-shm` delete or
  recreate race the observer's open; SQLite's `winOpen` then falls back to a read-only handle → `SQLITE_READONLY` on the
  next write.
* **Remediation (A):** observer opens without delete sharing for `-wal`/`-shm` with the existing bounded retry on a
  sharing violation, or skip opening `-shm` (size only via `GetFileAttributesEx`), and/or treat SQLITE_READONLY on
  commit as BUSY-retryable in storage; keep D-1 `steady_observe` as the regression (strict, Windows).

### Observations (non-blocking)
| Id | Observation |
|---|---|
| ΔO1 | Diagnosis of a **live** registry can transiently report `unknown`/`incomplete` (1–3 of ~50 diagnoses during D-1). The token binding + exclusive lock make a wrong set-aside impossible (BUSY/CONFLICT), but the recovery UI must re-diagnose before offering recovery. |
| ΔO2 | The "bounded ~400 ms" re-examination of `pre_open_check` (80 × `bbf_sleep_ms(5)`) is **1.08–1.18 s** on Windows (timer granularity). Fail-closed; correct the documentation or bound by elapsed time. |
| ΔO3 | POSIX `bbf_rename_noreplace` is `link`+`unlink`: a crash between them leaves both names → diagnosis `ambiguous` → refused (fail closed). Windows (`MoveFileExW` without replace) unaffected. |
| ΔO4 | `pre_open_once` refuses any non-empty `-journal` as hot; it cannot distinguish a live rollback-mode writer (only the creation window and the DELETE-mode backup path in `bb_stg_pkgreg.c` produce one) — part of QA-D-1. |
| ΔO5 | The remediation run 48256832516 built and parity-tested its own `blueberry.exe` (`3b7dc902…`), not the artifact exe (`8a59cae4…`); builds are not byte-reproducible across workflows. This QA run closes that gap: the artifact exe itself passed 16/16. |
| ΔO6 | Local Linux sandbox: `test_file` fails at L140 (APPEND open, sandbox filesystem) on both `3e276f2` and the combined tree; passes on Windows (109/109). Environment-only. |

## Δ4. Remediation delta review (`d51d406..4c3675b`)
* Source delta = `d51d406..3e276f2` (18 source files, +1350/−221; tests + validation copy); `3e276f2..4c3675b` =
  `phase03-native-remediation.yml` (`31e8c33`) + `NATIVE_ACTIVATION.md` + `REMEDIATION_A03.md` only (verified `git diff`).
* R1 (`bbf_host.c` L414–455): signed hash carried after the path NUL, host re-hashes through its own share-read-only
  handle, loads the handle's canonical path, post-load identity check; engine without bound hash refused; handle closed
  on every `load_fail` and after the pre-READY check. Correct.
* R2: `bbf_host_is_loaded` counts LOADING; pre-READY `package_state` + descriptor re-check, instance destroyed on change.
  Correct; N12-B/C/D strict on Windows.
* R3 `pkg_owner.c`: legacy entry refuses engines (`BBF_E_INCOMPATIBLE`); behaviour change recorded for 1.4.0.
* R4/R5/R6: durable set-aside transaction, `bbf_sqlite_peek`, byte-level `pre_open_check` replacing `peek_newer`
  (now also in fence/member probes). `64ac9ed` observer open → QA-D-2. `3e276f2` bounded re-examination of transient
  outcomes only (truncated main, invalid/ambiguous WAL, unreadable); marker/orphans/hot journal/schema refuse at once
  (D-3 confirms) → ΔO2, ΔO4.
* `31e8c33` (CI only): the original-marker count is now a hard gate on the prefixed ctest copy (`== 10`, no QA-FAIL);
  verified in run 48256832516 logs (`original_not_reproduced=10 original_qa_fail=0`). No source change.

## Δ5. Combined Storage compatibility probe
| Item | Result |
|---|---|
| Overlap | `git diff --name-only 178aa2e..aa6727f` ∩ `178aa2e..3e276f2` = **∅**. PR #34 changes `bb_stg_db.c`, `bb_stg_internal.h`, `bb_stg_fs.c`, migrations m0005/m0006, sync/outbox/entity/content/workspace and storage tests — **not** `bb_stg_pkgreg.c`. The A03 docs' "expected conflict region" (`bbf_pkgreg_open`, `bb_stg_fence_probe`, `bb_stg_member_probe`, `pre_open_once`/`pre_open_check`) has no counterpart edit on `phase03/storage`. |
| Combined candidate | `git merge --no-ff 3e276f2 aa6727f` → tree **`b06777bf15909c9f7201f8e195ff85beee525779`** (reproduced locally and in CI; commit ids differ only by merge metadata; never pushed). |
| Windows x64 debug-asserts (run 48327435651, combined job) | build OK (`-Werror`); author **113/113**; `test_storage_m0005/m0006/sync/contract/pkgreg/membership/migrate/core/outbox/assets_pins/settings/faults/ext/winpaths/measure` all PASS; originals 10/10 NOT reproduced, 0 QA-FAIL; strict n12 89/0, n13 126/0; D-2 512 opens 0/0; D-3 refusals unchanged; D-4 24 kills, 6 interrupted all resumed; D-1 QA-D-1 + 1 × QA-D-2 |
| Local Linux arm64 (dev aid) | combined: every storage/packages/acceptance suite PASS except environment-only `test_file` (ΔO6); `qa_abi` BLD-04 needs a real 40-char `BB_SOURCE_SHA` (passes with the merge commit id) |
| Accepted Storage behaviour | intact (all PR #34 suites green on the combined tree) |
| A03 recovery protections | intact (strict N13, D-3, D-4 on the combined tree) |
| **Conflict resolution for the future integration** | none textual. Take **PR #38's `src/storage/bb_stg_pkgreg.c` verbatim** (it is the only side that changes it); keep PR #34's versions of every other storage file. Semantic checks at the integration head: `pre_open_check` must stay the first access in `bbf_pkgreg_open`, `bb_stg_fence_probe`, `bb_stg_member_probe`; any later C change to those functions or to `bb_stg_db_open` must keep "no SQLite connection before the pre-open check"; re-run this workflow on the integration head. QA-D-1 (creation race) belongs to C and should be fixed in that file at integration or after. |

## Δ6. Author evidence and provenance (verified, not repeated)
| Evidence | Verified |
|---|---|
| Heavy build 48255454020 | `phase02-build`, head `3e276f2`, success: release / debug-asserts / stubs; artifact log 109/109 + heavy 1/1 |
| Release artifact 16261256996 | from run 48255454020, head `3e276f2`, zip digest `sha256:ede0f868…c089be`; `blueberry.exe` SHA-256 **`8a59cae4ce0f52797075fc58b5fc1d8996deaedd29f4d203f795e5fc06301d6f`** (recomputed); `--version` → `source=3e276f2…`; re-downloaded and digest-checked inside QA run 48318661959 |
| Remediation 48256832516 | `phase03-native-remediation`, head `31e8c33` (= `3e276f2` + workflow only), logs `source_sha=3e276f2…`, `qa_suites_sha=f1b69b9`, 10 markers NOT reproduced, validation copy 10 QA-FIXED, `setaside_crash=checked points=18`, parity 11 profiles, release + debug-asserts success |
| Provenance chain | `3e276f2` (exe) → `31e8c33` (CI gates only) → `4c3675b` (docs only): the executable revision's source tree is identical to the PR #38 head's source tree |

## Δ7. Remaining obligations before actual engine activation
1. **QA-D-2** fixed by A with `steady_observe` strict on Windows (or an explicit owner risk acceptance).
2. **QA-D-1** decision by C (serialize creation/migration) — not blocking component integration.
3. Integration per §Δ5 (no textual conflict; take PR #38's `bb_stg_pkgreg.c`), then independent re-acceptance of
   N-12/N-13 + this delta suite on the **final combined head** (Windows x64, release + debug-asserts).
4. Coordinated 1.4.0 adoption as one commit (CR-001 + CR-D1/D2/D3 + A03 additive API + R3 behaviour change).
5. PH03-CR-002 interop adoption (separate gate).
6. B: recovery UI (token from the same diagnosis, BUSY/CONFLICT/STATE, `interrupted_recovery` complete/rollback,
   never automatic; re-diagnose — ΔO1).
7. Owner-profile validation with the engineering artifact (diagnose → confirmed set-aside → empty registry).
8. Production signing / trust (DEC-009): no engine package in any catalogue or trust store until then.

---

# PH03-E03-DELTA02 — targeted independent acceptance of PH03-A04 (appended; everything above is unchanged history)

| | |
|---|---|
| Implementation HEAD (PR #38) | `0b2b314efeba68a3435a6d89c949f9c172d0e118` (`8b32db7..0b2b314` = `NATIVE_ACTIVATION.md` + `REMEDIATION_A04.md`, docs only, `[skip ci]`) |
| Tested executable revision | `8b32db756265dd732b9a048691b7efa4b4449eea` (source commits `de9acc1`, `cb9943e`, `c968842`, `8b32db7`) |
| Previous HEAD / negative control | `4c3675b9c203077a205ff5ee48be000041bea686` / executable `3e276f2e36bb59652bd4e40e760a5d04d23d0795` |
| Storage candidate (PR #34) | `aa6727f70318d71e01d7eacc243bce090ec916ed` |
| Isolated combined candidate | `git merge --no-ff 8b32db7 aa6727f`, no conflict → tree **`869f84881b7c71c70d73dfd8f28f5bf656099f14`** = the author's tree (reproduced in CI, merge commits differ only by metadata, never pushed) |
| Previous QA report HEAD | `e6d792b500f8daffcaefe57a6aba2daf45d46c3e` |
| QA heads (this delta) | `15f43d3` (delta02 suite + workflow) → `595fabc` (PR trigger) → `373a6c9` (negative-control build fix, QA file only) |
| QA Windows x64 runs | **48347642221** (QA `595fabc`: 4 candidate/combined jobs PASS; both negative jobs did not compile the new suite — QA `-Werror` unused-function, fixed in `373a6c9`) and **48351956307** (QA `373a6c9`: all 6 jobs, negative jobs reproduce the findings) — workflow `qa-phase03-native-delta02.yml` |
| Date | 2026-12-09 |

## FINAL-TARGETED-DELTA-VERDICT

| # | Question | Verdict |
|---|---|---|
| 1 | QA-D-1 (concurrent first creation / migration) | **CLOSED** — standalone and combined, release + debug-asserts: 0 refusals in 16 creation + 16 creation-under-observer storms and 32 concurrent migrations (schema 1 and 2) per job; exactly one legacy import, exactly one verified pre-migration backup, no extra files; init lock bounded (BUSY at 15.0 s, nothing changed) and released. Negative `3e276f2`: create 0/8, create_observe 0/8, migration 0/16. |
| 2 | QA-D-2 (observer makes a peer's commit fail SQLITE_READONLY) | **CLOSED** — 0 commit errors / 0 readonly in ≈5,120 commit attempts per job (≈2,560 under observer pressure, 5,300–14,900 peeks and 1,300–3,700 diagnoses per job); every final revision = base + successful commits. Root cause (share-read-only diagnosis handle → SQLite `winOpen` read-only fallback) **reproduced**; genuine read-only errors preserved; no retry / no READONLY→BUSY. Negative `3e276f2`: SQLITE_READONLY reproduced (steady_observe 4/8 and 6/8 clean). |
| 3 | ΔO2 (bounded re-examination) | **CLOSED** — re-examined refusals 400.4–416.6 ms (all 4 jobs × 2 runs, 8 reps each), immediate refusals 0.1–0.6 ms, every file set byte/mtime-unchanged. Negative `3e276f2`: 973.7–1159.6 ms. |
| 4 | N-12 technical acceptance | **GO (component)** — unchanged by the A04 delta (no host/loader change); strict N12 89/0 on candidate and combined, release + debug-asserts, both runs. |
| 5 | N-13 recovery component acceptance | **GO (component)** — the QA-D-2 condition of the previous verdict is met; strict N13 126/0, D-3/D-4 PASS, read-only parity 16/16 on the built exe **and the published artifact exe `e6a3c28c…`**, PS 5.1.26100 and PS 7.6.10. Not product activation: recovery UI, re-diagnosis (ΔO1) and owner-profile acceptance remain open. |
| 6 | PR #35 + PR #38 engineering integration | **GO** — every original defect stays fixed (10/10 NOT reproduced, 0 QA-FAIL), both delta findings closed. Integration carries PR #38's D-file versions and PR #38's `bb_stg_pkgreg.c` verbatim. Engine activation stays disabled. |
| 7 | PR #34 combined-storage compatibility | **GO** — no textual conflict, tree `869f848` = author's; combined release + debug-asserts: author 114/114 (incl. all storage suites), strict PASS, A03 delta ×3 PASS, delta02 PASS. |
| 8 | Readiness for coordinated native contract 1.4.0 adoption | **GO (conditional)** — A04 adds no contract surface (`bbf__file_open_observer`, `bbf__path_size` and the init lock are internal; byte 1 of `packages.lock` is a new on-disk locking convention to record in the storage docs). Adopt as ONE coordinated commit with CR-001 + CR-D1/D2/D3 + the A03 additive API + the R3 behaviour change. |

Component acceptance ≠ product activation. Still open (independent gates, unchanged): final combined-head validation
on the real integration head; coordinated native contract 1.4.0; PH03-CR-002; recovery UI (B) incl. re-diagnosis before
offering recovery (ΔO1); owner-profile acceptance; production signing / trust (DEC-009).

## Ε1. Evidence and provenance (author)
| Evidence | Verified |
|---|---|
| Source identities | `0b2b314` → `8b32db7`: docs only (2 files). `4c3675b..8b32db7` source delta = `de9acc1` (fix), `cb9943e` (workflow registration), `c968842` (test control), `8b32db7` (workflow `set +e`): `bbf_file.c`, `bbf_platform_internal.h`, `bbf_sqlite_peek.c`, `pkg_diagnose.c`, `bb_stg_pkgreg.c`, `test_sqlite_observer.c`, CI/cmake only. No contract header, no PR #34 file. |
| Run 48338571465 (`phase03-native-a04`, head `8b32db7`, dispatch, success) | 6 jobs: candidate release 148426345361 / debug 148426345496, combined release 148426345474 / debug 148426345449, negative release 148426345584 / debug 148426344840. **The 8 repetitions are real**: logs show `=== qa_e03_delta rep i/8` with per-rep `rc`, 8 × 3 phases + 8 × create per job (`phase=… clean=8/8`), `a04_delta … reps=8 pass=8 commit_errors=0 open_refusals=0 readonly=0`; negative jobs `pass=0`, readonly 3 / 6, refusals 22 / 17, create clean 1/4–2/4 — a genuine, sensitive negative control. Author suites 110/110 (candidate), 114/114 (combined); `test_sqlite_observer` 31/0 with M1 reproduced and M2 not reproduced. |
| Run 48338577929 (`phase03-native-remediation`, `8b32db7`, QA suites `f1b69b9`) | release 148426370866 + debug 148426370466 success: originals 10 NOT reproduced (n12 85+4, n13 120+6), validation copy n12 89/0, n13 126/0. |
| Run 48338584588 (`phase02-build`, heavy, `8b32db7`) | release 148426396335 / debug 148426396760 110/110, stubs 148426396798 53/53, heavy `test_lifecycle_soak` 1/1. |
| **Artifact 16303046832** `blueberry-ph02-win64-8b32db756265` | from run 48338584588, head `8b32db7`, not expired; outer zip 16,815,322 B, SHA-256 **`99938e84…db88`** = API digest (recomputed); inner `dist/blueberry-ph02-win64-8b32db756265.zip` 2,295,770 B **`a59e23f1…48bc`**; **`blueberry.exe` `e6a3c28c232b10d33a4c8fe750f5b402a78a3501fd80adb5c1415376f549edd5`** (recomputed, = `SHA256SUMS.txt`), embeds `8b32db7…`. Re-downloaded and digest-checked inside QA runs 48347642221 / 48351956307 (`--version` ran). |
| Separately compiled executables | Every CI job compiles its own `blueberry.exe` (not byte-reproducible across workflows). The A04 run's parity table has a column `exe_artifact`, but its workflow sets `$artCls = $cls[0]` (the job's own build) — **the author did not run the published exe** (ΔP1). QA ran the published `e6a3c28c…` exe itself: 16/16 read-only parity (below). |

## Ε2. Source review (`4c3675b..8b32db7`)
**QA-D-2.** `bbf__file_open_observer` now shares `READ|WRITE` (never DELETE); `-shm`/`-journal` sizes come from
`GetFileAttributesExW`/`lstat` (no handle, reparse/dir/device refused); the diagnosis' `file_contains` (the former
`BBF_FILE_READ` = share-READ-only handle on `packages.db`/`-wal`) and every finding hash use the observer open. R1 binding
keeps `BBF_FILE_READ` (correct: a verified binary must not be writable). No change to commit paths: no retry, no error
translation. Root cause: the A04 explanation (SQLite `winOpen` read-only fallback after a sharing violation) is consistent
with SQLite's `os_win.c` and is **reproduced** independently by QA E-4b (an external share-read-only handle → the peer's
commit fails `attempt to write a readonly database` 8/8, Windows) and the author's M1. That the A03 diagnosis handle was
*the* cause in D-1 is supported by elimination (failures only in phases running `bbf_pkg_diagnose_json`; 0 after removing
that handle; negative still fails) — strong but circumstantial. **M2 (delete sharing / delete-pending) remains
unconfirmed** (not reproduced on `windows-2025` NTFS); removing delete sharing is a hardening, not a proven fix.

**QA-D-1.** `pre_open_gate`: one unlocked examination; clean + no setup → open without the init lock (steady state
unchanged); creation/migration **or any refusal** → EXCLUSIVE byte 1 of the existing `packages.lock` (bounded 15 s →
`BBF_E_BUSY`, nothing changed), then the full `pre_open_check` re-run under it; released after create / quick_check /
migrate / import (also on every error path: `init_release` before the error return; refusal paths release inside the
gate). Order byte 0 SHARED → byte 1 EXCLUSIVE; restore / set-aside take only byte 0 → no inversion. `import_legacy`
re-checks `legacy_checked` inside `BEGIN IMMEDIATE` (fast-path openers can reach import while a creator imports). Probes
never create and release at once. No new file. Linux `F_OFD_SETLK`; other POSIX process-scoped (documented).

**ΔO2.** Bound by `bbf_now()` elapsed: 0.4 s + at most one final examination, 2 ms sleeps; immediate classes unchanged.

## Ε3. QA-owned delta02 suite (`delta/qa_e03_delta2.c`, label `qa_native_delta2`, QA_REPS=8)
E-1 storm accounting (4 processes × 40 open/get/CAS-commit/close; create from empty root + legacy `registry.json`,
create+observer, steady+observer, steady; final rev = base + Σ successful commits, schema 3, exactly one `legacy_import`
member event, `legacy_checked`, 0 backups, no extra files, both lock bytes free) · E-2 concurrent migration of exact
historical schema-1/-2 registries (+ legacy file, + observer): 4/4 opens, exactly one pre-migration backup, steps 1–3 once
each, exactly one import, doc rev 1 · E-3 init lock held by another process: steady open not delayed, creating open BUSY
after the bound with the file set unchanged, open after release, lock bytes free, persistent refusal under a held lock ·
E-4 genuine errors: read-only attribute, external share-read-only handle (QA-D-2 mechanism on purpose) · E-5 ΔO2 timing ·
E-6 50 diagnoses + 50 peeks of a quiescent registry, byte/mtime-identical. The A03 delta suite `qa_e03_delta.c` is unchanged
and run ×3 per job.

## Ε4. Windows x64 results (QA runs 48347642221 and 48351956307)
| Gate | candidate release | candidate debug | combined release | combined debug | negative `3e276f2` (run 48351956307) |
|---|---|---|---|---|---|
| Originals (10 markers) | NOT reproduced 10/10, 0 QA-FAIL | same | same | same | n/a |
| Strict copy | n12 89/0, n13 126/0, 10 STRICT-OK | same | same | same | n/a |
| A03 delta suite ×3 (D-1..D-4) | 3/3, 0 commit err, 0 refused, 0 readonly | 3/3 | 3/3 | 3/3 | 0/3 (recorded) |
| E-1 (32 phases) | 32/32 OK | 32/32 | 32/32 | 32/32 | release 12/32, debug 14/32: create 0/8, create_observe 0/8, steady_observe 4/8 / 6/8, steady 8/8; 9 / 2 commit errors (SQLITE_READONLY), 34 / 46 refused opens |
| E-2 migrations (16) | 16/16 | 16/16 | 16/16 | 16/16 | 0/16 both (`table … already exists`, `backup name already in use`, `no verified pre-migration backup`, and a migration-3 SQLITE_READONLY) |
| E-3 init lock | steady open 1.0 ms; creating open BUSY 15,004 ms unchanged; released | 1.3 ms; 15,007 ms | 1.0 ms; 15,008 ms | 1.7 ms; 15,008 ms | n/a (no init lock) |
| E-4 genuine errors | RO attribute → `BBF_E_IO` readonly in 1.1 ms; share-RO handle → commit FAIL 8/8, BUSY 0 | same | same | same | same (unchanged behaviour) |
| E-5 re-examined (min–max ms, run 48347642221) | 403.5–407.8 | 402.0–411.8 | 403.2–408.4 | 400.4–416.6 | **973.7–1159.6** |
| E-5 immediate (hot journal / orphans / marker) | 0.1–0.5 ms | 0.1–0.6 | 0.1–0.5 | 0.2–0.6 | 0.1–1.0 |
| E-6 quiescent diagnosis | unchanged | unchanged | unchanged | unchanged | — |
| Author suites (all but heavy) | 110/110 | 110/110 | 114/114 | 114/114 | n/a |
| Read-only parity (release candidate) | **16/16**: built exe + **artifact exe `e6a3c28c…`** + PS 5.1.26100.33822 + PS 7.6.10 agree, every profile byte/mtime-identical | | | | |

Volumes (run 48347642221, per job): ≈5,120 commit attempts in E-1 (4,267–4,608 committed), observer phases 5,312–14,922
peeks and 1,340–3,741 diagnoses; E-2 899–1,502 peeks. Run 48351956307 repeats every candidate/combined gate with the same
results (E-5 re-examined in that run: candidate release 401.9–409.7, candidate debug 400.6–415.8, combined 400.9–415.0 ms; parity 16/16 again incl. the artifact exe). Linux aarch64 (sandbox): delta02 224/0,
development aid only.

## Ε5. Remaining findings / observations
| Id | Severity | Observation |
|---|---|---|
| ΔP1 | Info (provenance) | The A04 workflow's parity column `exe_artifact` is a copy of the job's own build (`$artCls = $cls[0]`); the published exe was not executed by the author. Closed by QA (artifact exe 16/16). Fix the column or download the artifact in future author workflows. |
| ΔO7 | Low (obs) | Not every diagnosis read uses the observer open: `pkg_diag_confirmation` (confirmation token over `packages.db`/`-wal`/`-shm`/`-journal`) and `read_json` use `bbf_sha256_file`/`bbf_read_file` → `bbf__read_chunks` (`READ|WRITE|DELETE` sharing). WRITE sharing means the reproduced mechanism cannot occur; only the unconfirmed delete-pending (M2) path remains, and the token is computed only for foreign/corrupt/unknown/incomplete classes (on a live registry only during the transient ΔO1 window). No failure observed. Route these through the observer open for consistency with the A04 comment. |
| ΔO8 | Low (obs) | Persistent refusals are re-judged under the init lock: with another process holding it, a hot-journal refusal returned STATE after 4.0 s (holder's duration), and would become `BBF_E_BUSY` after 15 s. Fail closed and documented; the recovery UI must treat BUSY as "retry, then re-diagnose". |
| ΔO1, ΔO3, ΔO4 | as before | unchanged (ΔO4 now only reachable after a crashed creator: a hot `-journal` left behind is refused, never adopted). |

No material finding remains against A04.
