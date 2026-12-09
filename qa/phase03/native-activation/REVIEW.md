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
