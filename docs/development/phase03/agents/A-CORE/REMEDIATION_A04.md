# PH03-A04 — native registry concurrency remediation (QA-D-1, QA-D-2, ΔO2)

Status: **READY-FOR-TARGETED-DELTA-REVIEW**. Branch `phase03/native-activation`, Draft PR #38 (not merged).
Input: PH03-E03-DELTA (`qa/phase03/native-activation/REVIEW.md` delta sections, QA head `e6d792b`; runs 48316180606,
48318661959, 48323688969, 48327435651). Accepted A03 behaviour (R1–R6, N-12 GO) is preserved; the QA source is used
read-only and is not modified.

| | |
|---|---|
| Previous executable | `3e276f2e36bb59652bd4e40e760a5d04d23d0795` (A03; kept as the negative control) |
| **A04 executable revision** | **`8b32db756265dd732b9a048691b7efa4b4449eea`** |
| Source commits | `de9acc1` (fixes), `cb9943e` (workflow registration), `c968842` (test control corrected), `8b32db7` (workflow `set +e`) |
| QA source used (read-only overlay) | `e6d792b500f8daffcaefe57a6aba2daf45d46c3e` (delta suite) / `f1b69b9` (original suites, remediation workflow) |
| Storage candidate | `aa6727f70318d71e01d7eacc243bce090ec916ed`; combined `git merge --no-ff 8b32db7 aa6727f` → tree `869f84881b7c71c70d73dfd8f28f5bf656099f14` (CI only, never pushed, no conflict) |

## A04-R1 — QA-D-2: observer makes a live peer's commit fail SQLITE_READONLY (Windows)

**Mechanism (established, with a deterministic negative control).** SQLite's Windows VFS (`os_win.c`, `winOpen`) does
not retry a failed read-write `CreateFile` of an *existing* file: after the failure it calls `winAccess(READ)`, which
reports the file readable, breaks the retry loop and reopens the file **read-only**. The connection opens "successfully"
and its next write fails `SQLITE_READONLY` — exactly the QA message `registry commit: I/O: attempt to write a readonly
database`. Any handle an observer holds that does not share WRITE with SQLite's `FILE_SHARE_READ|FILE_SHARE_WRITE` open
causes that failed `CreateFile`.

The handle in the A03 code: the N-13 diagnosis (`pkg_diagnose.c`, `file_contains`, used on `packages.db` and
`packages.db-wal` to look for `legacy_checked`) opened with `BBF_FILE_READ` = **share READ only**. Beside a live
connection that open itself is refused (it would deny the writer), so it succeeds in the instants in which no peer
holds `packages.db` — exactly the open/commit/close cadence of D-1 — and a peer opening in that window becomes a
read-only connection. This matches the QA evidence: `steady` (peers only; their own pre-open checks never run the
diagnosis) had 0 failures in ≈2400 commits; every failing phase had the external observer running
`bbf_pkg_diagnose_json` (every 8th peek).

Negative controls (`tests/core/test_sqlite_observer.c`, Windows, every A04 job): **M1** a share-read-only handle on
`packages.db` while no connection holds it → the next peer's write fails `attempt to write a readonly database (8)`
(reproduced in all 4 candidate/combined jobs); the same window with the A04 observer open → 20/20 writes OK. **M2**
(delete sharing on `-wal`/`-shm` across the last close, the theory in the QA report) → **not reproduced** on
`windows-2025` (`DeleteFileW` on NTFS uses POSIX delete semantics, the name disappears at once); kept as recorded
evidence, not asserted. The fix removes delete sharing anyway (no dependence on the OS delete semantics).

**Change.**
- `src/platform/bbf_file.c`: `bbf__file_open_observer` shares `FILE_SHARE_READ|FILE_SHARE_WRITE`, **never DELETE**
  (an SQLite delete of `-wal`/`-shm` during the microseconds a handle is held fails with a sharing violation, which
  SQLite's `winDelete` retries in 25 ms steps; a failed WAL delete is benign). New internal `bbf__path_size` (size by
  path, no handle; links/directories/devices refused).
- `src/platform/bbf_sqlite_peek.c`: sizes of `packages.db`, `-wal`, `-shm`, `-journal` come from the path (no handle);
  only `packages.db` page 1 and the WAL are read, through the observer open.
- `src/packages/pkg_diagnose.c`: `file_contains` and every finding hash (`observe_sha256`) read through the observer
  open. Diagnosis stays read-only (parity profiles byte/mtime-identical).
- Not done, deliberately: no translation of `SQLITE_READONLY` into BUSY and no commit retry (a genuine read-only or
  permission failure still fails the commit); transaction semantics unchanged.

## A04-R2 — QA-D-1: concurrent first creation / migration

**Cause (pre-existing since `d51d406`).** `bbf_pkgreg_open` holds `packages.lock` byte 0 SHARED and migrates outside
any cross-process exclusion: two processes read `user_version` 0, both run migration 1 (`table pkgreg_meta already
exists`), a loser sees schema 1/2 mid-creation and asks for a pre-migration backup (`no verified pre-migration backup`,
`backup name already in use`), and with A03 a loser's pre-open check sees the creator's transient rollback `-journal`
(before `journal_mode=WAL`) and refuses it as hot.

**Change (`src/storage/bb_stg_pkgreg.c` only; PR #34 untouched).** A registry **init lock**: EXCLUSIVE lock on byte 1
of the existing `packages.lock` (no new file, so a refused open still leaves the file set exactly as it was).
- Lock order is always byte 0 SHARED (already held by every handle, probe and package manager) → byte 1 EXCLUSIVE.
  Restore and set-aside take only byte 0; the package manager's own byte-0 shared handle is compatible. No inversion,
  no recursive acquisition (an exclusive byte-0 upgrade was rejected for exactly that reason: the package manager holds
  byte 0 shared around `bbf_pkgreg_open`).
- `pre_open_gate`: one unlocked examination; if it is clean and no setup is needed (main file present, effective
  WAL-aware `user_version` = 3) the open proceeds without the init lock (steady state unchanged). Otherwise — creation
  (absent/empty main file), migration (older schema) **or any refusal** — the init lock is taken (bounded wait 15 s,
  then `BBF_E_BUSY`, fail closed) and the full pre-open check is re-run under it, where no creator or migrator can be
  mid-way. A hot journal, orphan companions, a pending set-aside marker, a newer or foreign schema are still refused
  (D-3: STATE in ≤ 0.8 ms, unchanged bytes) — the safeguards are judged, not weakened.
- Creation, `quick_check`, migration (with its verified pre-migration backup) and the one-time legacy import run under
  the init lock; it is released before the handle is returned. `import_legacy` also re-checks `legacy_checked` inside
  its `BEGIN IMMEDIATE` (exactly once even against a fast-path opener). Fence/membership probes use the same gate
  (never create; refusal verdict under the lock).
- POSIX: Linux `F_OFD_SETLK` (per open file description); other POSIX `F_SETLK` (process-scoped; documented).

## A04-R3 — ΔO2 bounded re-examination

`pre_open_check` is now bounded by **elapsed monotonic time** (`bbf_now`): 0.4 s from the first examination plus at
most one final examination, sleeping 2 ms between examinations. Windows D-3: invalid WAL / truncated main refused
after **400.3–415.9 ms** (4 jobs) (A03 negative control on the same runners: 926–1127 ms). Persistent refusals that do not depend
on a moving file stay immediate. No scheduler change.

## Windows x64 evidence (locked MSYS2 UCRT64, GCC `-Werror`)

**A04 acceptance run 48338571465** (`phase03-native-a04`, ref `8b32db7`, QA `e6d792b`, 8 repetitions per job):

| Job | QA delta ×8 (D-1 create_observe / steady / steady_observe, D-2, D-3, D-4) | D-1 create ×8 | Commit errors / open refusals | Originals / strict | Author |
|---|---|---|---|---|---|
| candidate debug-asserts (148426345496) | 8/8 PASS; phases 8/8 clean each | 8/8 | 0 / 0 (readonly 0) | 10 NOT reproduced, 0 QA-FAIL; n12 89/0, n13 126/0 | 110/110 |
| candidate release (148426345361) | 8/8 PASS; phases 8/8 clean each | 8/8 | 0 / 0 (readonly 0) | 10 / 0; 89/0, 126/0 | 110/110; parity 16/16 read-only (exe, PS 5.1, PS 7) |
| combined debug-asserts (148426345449) | 8/8 PASS | 8/8 | 0 / 0 | 10 / 0; 89/0, 126/0 | 114/114 |
| combined release (148426345474) | 8/8 PASS | 8/8 | 0 / 0 | 10 / 0; 89/0, 126/0 | 114/114 |
| **negative 3e276f2** debug-asserts (148426344840) | 0/8; create_observe 0/8, steady 8/8, steady_observe 7/8 | 0/8 | **3 SQLITE_READONLY / 22+27 refusals** | n/a | n/a |
| **negative 3e276f2** release (148426345584) | 0/8; create_observe 0/8, steady 8/8, steady_observe 7/8 | 0/8 | **6 SQLITE_READONLY / 17+21 refusals** | n/a | n/a |

- Observer pressure in `steady_observe` (candidate/combined): 760–5760 peeks and 114–721 diagnoses per phase (the
  negative control managed 287–419 peeks). Per job ≈5,760 commit attempts in the D-1 phases (≈3,840 with the observer),
  0 failures; every phase's final revision = its successful commits (+1 pre-created), 0 mismatches in 40 phases per job.
- D-2: 522–1027 opens per run, 0 refused, 0 BUSY, worst open 5.7–46.1 ms (candidate release ≤ 13.3 ms). D-4: 23–24 kills per run, interrupted
  set-asides all resumed (complete 2–3, rollback 2–3), every byte exactly once (`qa_d_kill=checked`).
- `test_sqlite_observer`: M1 control reproduced, fixed observer 20/20 + 20/20 + 200 interleaved cycles, M2 not
  reproduced (recorded).

Evidence artifacts of run 48338571465: candidate release 16304891564, candidate debug-asserts 16305235356, combined release 16304081024, combined debug-asserts 16304380386, negative release 16304086096, negative debug-asserts 16303862036.

**Remediation run 48338577929** (`phase03-native-remediation`, `8b32db7`, original QA suites `f1b69b9`): release +
debug-asserts success — originals 10 NOT reproduced / 0 QA-FAIL (n12 85 + 4 unexpected_ok, n13 120 + 6), validation
copy n12 89/0, n13 126/0, author A03 suites 31/31 (`setaside_crash=checked points=18`, `wal_diag=checked`), parity
11/11 profiles read-only, exe = PS 5.1 = PS 7. Jobs 148426370866 (release), 148426370466 (debug-asserts).

**Build + heavy run 48338584588** (`phase02-build`, `heavy=true`, `8b32db7`): release 110/110, debug-asserts
110/110, stubs success, heavy `test_lifecycle_soak` 8/0. Jobs 148426396335 / 148426396760 / 148426396798.
**Release artifact `blueberry-ph02-win64-8b32db756265` id 16303046832**, zip digest
`sha256:99938e84417285780bf1fd30599227470199d92e25291c49ba330081a864db88`; inner zip
`a59e23f12f2cfb7cfebc2508c6646bbff4a32174c4359bd41542978dac9348bc`; **`blueberry.exe` SHA-256
`e6a3c28c232b10d33a4c8fe750f5b402a78a3501fd80adb5c1415376f549edd5`** (matches `SHA256SUMS.txt`). Unsigned, NOT A
RELEASE. Exes built inside the A04/remediation jobs are separate builds (not byte-reproducible across workflows).

Superseded runs on record: 48336136973 (cancelled; `test_sqlite_observer` M1 control placed beside a live connection,
where a share-read-only open cannot be made — corrected in `c968842`; its candidate debug-asserts delta 6/6 PASS), 48336152667
(same test), 48336145938 (green). Local Linux aarch64 compile only; nothing here is Linux acceptance.

## Scope kept
No change to native contracts (1.3.0; `bbf__file_open_observer`/`bbf__path_size` are internal), engine loading,
signing/trust, UI, storage synchronisation or any PR #34 file; QA source, findings and PR #41 untouched; no owner
profile; engine activation stays disabled.

## Remaining obligations
1. Independent targeted delta review of `4c3675b..8b32db7` (QA-D-1/QA-D-2/ΔO2) on Windows.
2. Integration: take PR #38's `bb_stg_pkgreg.c` verbatim; `pre_open_gate` must stay the first access in
   `bbf_pkgreg_open` and both probes; re-run QA delta + this workflow on the final combined head.
3. ΔO1 (a live registry can transiently diagnose `unknown`/`incomplete`) is unchanged: the recovery UI (B) must
   re-diagnose before offering recovery. ΔO3/ΔO4 unchanged (fail closed).
4. Coordinated 1.4.0 adoption, PH03-CR-002, recovery UI, owner-profile test, production signing/trust — separate.
5. Limitations: init-lock wait bound 15 s then BUSY; non-Linux POSIX init lock is process-scoped; pre-open bound
   0.4 s + one examination (≤ 64 KiB main page + ≤ 64 MiB WAL).
