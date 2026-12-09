# PH03-E03 — Independent Packages + Native Host acceptance (N-12, N-13)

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
