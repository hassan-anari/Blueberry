# PH03-A03 — native activation and registry recovery remediation (R1–R6)

Branch `phase03/native-activation` (Draft PR #38 → `phase03/packages`), from `d51d406`. Independent review: PR #41
(`phase03/qa-native-activation` @ `f1b69b9`, QA executable `3e62afe`, Windows run 48243788874) — **not modified**.
Not modified either: PR #35 / `phase03/packages`, PR #34 / `phase03/storage`, PR #36 / `phase03/core`.
SHAs and CI run ids of the final state: the `[PH03][A][READY-FOR-DELTA-REVIEW]` comment on PR #38 and `NATIVE_ACTIVATION.md`.

## Remediation matrix (finite)

| Id | Finding | Change | Where | Regression |
|---|---|---|---|---|
| R1 | QA-N12-1 TOCTOU: loaded ≠ verified | The package manager hashes the entry and every package-local native binary **through open handles** (Windows `FILE_SHARE_READ` only) and appends the signed entry hash after the path (`"<path>\0sha256=<hex>;bytes=<n>"`, v1.4 path only). The host opens the entry itself without write/delete sharing, re-hashes **through that handle**, refuses on any difference **before LoadLibrary** (no DllMain/constructor runs), and loads exactly the held file (Windows: canonical final path of the handle — aliases, junctions, 8.3 names resolved; Linux: `/proc/self/fd/N`; other OS: fail closed). After load, the mapped image's identity (volume+file id / dev+inode via `GetModuleFileNameW`/`dladdr`) must equal the held file's. An engine entry without the bound hash is refused. Handle closed after the pre-READY check or on every failure path (`load_fail`). | `pkg_ops.c` (`native_entry_impl`), `bbf_host.c`, `bbf_file.c` (`bbf_file_identity/load_path`, `bbf_path_identity`), `bbf_proc.c` (`bbf_dl_path`) | E03 N12-A (validation copy: strict); `test_pkg_native` tamper case |
| R2 | QA-N12-2 package changed while LOADING | `bbf_host_is_loaded` counts **LOADING** as in use. **Activation lease** per package id, created under the single owner by `bbf_pkg_native_entry_ex`, kept while the host reports the module loaded; remove / rollback / import / install of that id → `BBF_E_BUSY` ("activation lease"). Swept when the host no longer reports it loaded (failure, cancel, unload), dropped on close and on a new loaded-query. **Immediately before READY** the host re-reads the exact active version (`package_state`) and re-runs the descriptor check, which re-resolves the dependency binding; any change → instance destroyed, DLL unloaded, FAILED (CONFLICT; BUSY when the manager is busy). Main thread never waits (owner semantics unchanged). | `bbf_host.c`, `pkg_ops.c`, `pkg_engine.c`, `pkg_mgr.c` | E03 N12-B (both passes), N12-C stress (bad=0), N12-D BUSY |
| R3 | QA-N12-3 legacy bypass | `bbf_pkg_native_entry` verifies as before and then **refuses** every signed engine package (`BBF_E_INCOMPATIBLE`); only `bbf_pkg_native_entry_ex` hands out engines (with the lease + bound hash), and the host requires `verify_descriptor` + `verify_table` for them. Non-engine/data rules unchanged (data → UNTRUSTED). **Behaviour change of a 1.3.0 function: recorded for the coordinated 1.4.0 adoption** (CR-D123 §R3). | `pkg_owner.c`, `bbf_pkg_gate.c` | E03 N12-E; `test_pkg_lifecycle`, `test_pkg_native` (spec change) |
| R4 | QA-N13-1/2 interrupted set-aside | Durable transaction under the exclusive `packages.lock`: (1) `recovered/<ms>-<class>/` + `RECOVERY.json` + journal `SET_ASIDE.json` (name, size, SHA-256 of every file, state); (2) root marker `set-aside.pending.json` (atomic, flushed) — from here **every open refuses the root** (package manager and registry storage); (3) each file re-hashed and renamed **without replace**, companions first, `packages.db` **last**, journal progress after each rename; (4) journal/record `complete`, marker removed = commit point. Move failure → every moved file renamed back, recorded `rolled_back` (O1). Crash anywhere: state derived from the file system (presence + hash vs journal), diagnosis `interrupted_recovery` with a token over marker + per-file state; `bbf_pkg_set_aside_resume(root, token, COMPLETE|ROLLBACK)`; ambiguous (both places), missing, altered or damaged → refused (`STATE`), stale token → `CONFLICT`. Orphan `-wal/-shm/-journal` without `packages.db` and a hot `-journal` are blocking (`incomplete`), never adopted or deleted, and may be set aside explicitly. Nothing is deleted anywhere. | `pkg_diagnose.c`, `pkg_mgr.c`, `bb_stg_pkgreg.c` (pre-open check), `bbf_fs.c` (`bbf_rename_noreplace`) | `test_pkg_setaside_crash`: **real subprocess termination** (`BBF_CRASH_AT`, `_Exit`) at all 10 set-aside checkpoints × {complete, rollback}, plus a crash inside each resume, on a prototype held in a **real SQLite WAL**; E03 N13-E (strict) |
| R5 | QA-N13-3 WAL-held prototype → fresh | `bbf_sqlite_peek`: SQLite-free, read-only replay of the WAL like SQLite's recovery (magic/version/header checksum, salts, cumulative frame checksums, last commit frame; torn tail ignored); newest committed page 1 wins. Invalid header / ambiguous (size cap 64 MiB, page-size mismatch, committed page 1 not a header) → blocking `incomplete`/`unknown`. Same rules in the PowerShell script (5.1/7) and `--diagnose-packages`. | `bbf_sqlite_peek.c`, `pkg_diagnose.c`, `n13_profile_diagnose.ps1` | E03 N13-H (strict); `test_pkg_setaside_crash` (WAL diag, torn tail); CI parity on 11 profiles |
| R6 | QA-N13-4 refused open mutates | Package manager: blocking diagnosis / marker / orphans refused **before anything is created, locked or opened through SQLite**, re-checked under the shared lock. Registry storage: byte-level `pre_open_check` before any SQLite connection (replaces the former read-only SQLite `peek_newer`); same checks in the fence and membership probes. Supported registries open/migrate as before. | `pkg_mgr.c`, `bb_stg_pkgreg.c` | E03 N13-H (strict: db, -wal, -shm unchanged); `test_pkg_setaside_crash` refused-open snapshot |

| Observation | Disposition |
|---|---|
| O1 | Fixed: `RECOVERY.json` state `in_progress` → `complete` / `rolled_back` / `rollback_incomplete` with detail and time. |
| O2 | Fixed: `bbf_pkg_active_ex` and `bbf_pkg_native_entry_ex` return `BBF_E_ARG` for an invalid/closed handle; BUSY only for real owner contention. |
| O3 | Not material in the activation path: handles are created/closed on the owner (main) thread in the composition; `pkg_handle_live` is re-checked under the owner mutex in `enter_mode`. ABA on freed-address reuse remains a documented limitation (unchanged, no new exposure). |
| O4 | Fixed on Windows: `packages.lock` opened without `FILE_SHARE_DELETE` (cannot be deleted/renamed/replaced while held). POSIX: advisory `flock`; an unrelated process can still unlink the name (documented limitation; Windows is the product target). |
| O5 | Fixed: after ABI/size, every function-pointer slot covered by the signed `table_min_size` (one per signed operation) must be non-NULL. |
| O6 | Fixed for the product path: import/install of a loaded (leased) id is BUSY, so the active version cannot diverge from the loaded one; `bbf_host_require` re-verification therefore always checks against the loaded version's binding. |
| O7 | The dependency binding is re-resolved at every descriptor check (load and pre-READY). Host-level evidence with a module declaring `requires_caps` is still package-side only (`test_pkg_native` dependency cases); no host fixture module with dependencies exists — documented limitation. |

## Validation copy (acceptance rule)
`tests/qa_validation/e03/` = the PR #41 suites byte-for-byte except `QA_KNOWN` (strict correct-behaviour check) and
target names; documented in its README; CI prints the full diff. The original suites run **unchanged** in CI
(`phase03-native-remediation`, checked out from `f1b69b9`, never committed) and must report all 10 markers
"NOT reproduced" with no `QA-FAIL`.

## Shared integration notes / contract (1.4.0, not bumped here)
- New v1.4 additive API: `bbf_pkg_set_aside_resume` + `BBF_PKG_RESUME_*`; `bbf_file_identity/rewind/load_path`,
  `bbf_path_identity`, `bbf_sqlite_peek` (+ info/enums); `bbf_rename_noreplace`; `bbf_dl_path`.
- Behaviour changes: R3 (`bbf_pkg_native_entry` refuses engines); `bbf_pkg_native_entry_ex` output carries the bound hash
  after the path's NUL; `bbf_host_is_loaded` true while LOADING; new diagnosis class `interrupted_recovery` and member
  `recovery{}`; `incomplete` may be set aside explicitly; storage refuses orphan companions / pending marker
  (`BBF_E_STATE`) and foreign schemas (`BBF_E_FORMAT`) before SQLite.
- Storage (C-owned file `src/storage/bb_stg_pkgreg.c`) was changed under the explicit R4/R6 authorisation; PR #34 /
  `phase03/storage` must take the same `pre_open_check` (or this branch's version) at integration — expected conflict
  region: `bbf_pkgreg_open`, `bb_stg_fence_probe`, `bb_stg_member_probe`.
- D-owned files changed under the authorisation: `pkg_ops.c`, `pkg_owner.c`, `pkg_engine.c`, `pkg_diagnose.c`,
  `pkg_mgr.c`, `pkg_internal.h`, `pkg_nodeps_stub.c`, D tests (`test_pkg_lifecycle`, `test_pkg_native`: R3 spec change)
  and the D script. PR #35 is unchanged; integration takes this branch's versions.

## Windows evidence (executable `3e276f2`)
Remediation acceptance run 48256832516 (release + debug-asserts, green); build + heavy run 48255454020 (release 109/109,
debug-asserts 109/109, stubs 53/53, heavy 1/1); release artifact id 16261256996, `blueberry.exe` SHA-256
`8a59cae4ce0f52797075fc58b5fc1d8996deaedd29f4d203f795e5fc06301d6f`. Full table, counts and digests: `NATIVE_ACTIVATION.md`
(A03 section). Session fixes `212d3b4`, `d1fe873`, `64ac9ed` (R6 observer open, Windows sharing), `3e276f2` (R6 moving
file set), `31e8c33` (CI gates).

## Remaining limitations
- POSIX lock-file deletion (O4) and handle ABA (O3) as above; non-Windows/non-Linux hosts refuse engine loads (no
  load-path binding). WAL inspection cap 64 MiB (larger → blocking unknown).
- R6 pre-open check observes a file set peers may be writing: transient outcomes are re-examined; a refusal that
  persists beside live connections is reported (fail closed), never silently adopted. **Corrected by A04 (QA ΔO2):** in
  `3e276f2` the "~400 ms" was 80 × `Sleep(5)` and measured 1.08–1.18 s on Windows; since A04 the bound is 0.4 s of
  elapsed monotonic time plus one final examination (Windows 400–416 ms). See `REMEDIATION_A04.md`.
- **A04 follow-ups:** QA-D-2 (the A03 observer/diagnosis interfering with a live peer's commit on Windows) and QA-D-1
  (concurrent first creation/migration) are fixed in `8b32db7`; see `REMEDIATION_A04.md`.
- Recovery UI (B), owner-profile test, coordinated 1.4.0, CR-002, production signing and independent delta acceptance
  remain separate gates. Engine activation stays disabled (no engine package in any catalogue or trust store).
