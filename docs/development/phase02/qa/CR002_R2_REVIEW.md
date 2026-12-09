# CR-002 r2 — independent E-QA review (2026-12-08)

## Verdict: **CR-002-GO** on PR #21 @ `78780cef7526c661befd38c27dd3f5a534cdb019`, with recorded conditions

No P0 or P1 finding is open. Nothing is waived. This GO covers only the **production candidate** (core security remediation and the shared interfaces).

It does not cover:
- the DEC-011 registry implementation, which does not exist yet;
- live certificate revocation, cloud placeholders, or PW-03 non-elevated behaviour, which are NOT RUN;
- any release.

Merge and integration remain the owner's decisions.

## Exact sources

| Item | SHA |
|---|---|
| PR #21 head (reviewed) | `78780cef7526c661befd38c27dd3f5a534cdb019` (docs-only on top of `bc3cbaf`) |
| A's tested executable source | `bc3cbafbcb45facbcbfd2a28c20f98ad2c6ca65b` |
| Integration base | `48a2f52ad02cda8fa9b348a5bd061ec94a14ff68` (contains E PR #23 @ `ac62b60`; PR #21 contains it) |
| E acceptance tree | `phase02/qa@787978cb7e164df10ff468003c1ff3541bc333c9` (`qa_cr002` r2 additions) |
| Review commit R11 | `e6c0498b78d6f358e3eedce929c78351aa3d2800` = `78780ce` tree with `tests/acceptance` from `787978c` (parents `78780ce`, `787978c`; review only, not for merge) |

Checks on R11:
- Outside `tests/acceptance`, R11 is identical to `78780ce`.
- Outside `tests/acceptance` and `docs`, it is identical to `bc3cbaf`.
- PR #21 does not modify `tests/acceptance` (`git diff 48a2f52 bc3cbaf -- tests/acceptance` is empty).

## CI evidence

**A's run, independently re-read: [48092221201](https://github.com/hassan-anari/Blueberry/actions/runs/48092221201)**
- Ran on `bc3cbaf`, workflow_dispatch, heavy, success.
- Jobs: release 147568650944, debug-asserts 147568651571, stubs 147568651663.
- qa_cr002: **89/0** in all three configs, confirmed.
- qa_net_policy 69/0; abi 49/0; crypto 26/0 (stubs 17 + UNAVAILABLE-BY-CONFIG).
- Soak 300 cycles; launcher_exit=3.

**E's run: [48095326609](https://github.com/hassan-anari/Blueberry/actions/runs/48095326609)**
- Ran on R11 `e6c0498`, `ref=e6c0498…`, heavy=true, success.

| Config | Job | CTest | qa_cr002 | Skipped (not passes) |
|---|---|---|---|---|
| release | 147579766766 | 39/39 | **126 PASS / 0 FAIL** | qa_storage, qa_settings, qa_packages, qa_ui, qa_storage_mp |
| debug-asserts | 147579766670 | 39/39 | **126 / 0** | same 5 |
| stubs | 147579766156 | 38/38 | **126 / 0** | same 5 + qa_crypto (UNAVAILABLE-BY-CONFIG) |

- **Heavy soak:** 300 cycles, 1/1, in release and debug-asserts.
- **Other suites:** qa_net_policy 69/0 (CR-001 regression, unchanged).
- **Evidence logs** (`evidence/cr002/win-e6c0498-r2-*-qa_cr002.log`):
  - release SHA-256 `079daad3…f5d68a`
  - debug-asserts `83dd7ce1…daeecab`
  - stubs `7380319…d88a2a`

**Blocked or not run (not counted as PASS):**
- **BLOCKED by stub configuration** (the C/D implementations are not in the core tree): qa_storage, qa_settings, qa_packages (3 blocked), qa_ui, qa_storage_mp.
- **NOT RUN:**
  - live certificate revocation against a revoked/unreachable CA (F-30);
  - ONLINE_ONLY / CLOUD_PROVIDER reasons (needs a real provider);
  - PW-03 ACCESS_DENIED on a non-elevated machine;
  - `fault_injection=off` cases;
  - local Linux run (the sandbox has no GCC; local compile check only, clang `-Werror`, native + x86_64-windows-gnu).

## Finding dispositions

| ID | Sev | E disposition | Basis |
|---|---|---|---|
| F-24 | P0 | **CLOSED (reproduced fixed)** | NH-01..06 PASS (CR/LF/NUL/C0/DEL/over-length in Accept and If-None-Match → ARG, nothing on the wire); NH-07 control PASS. Static: validator `bbf__net_header_value_ok` + backend re-check |
| F-25 | P1 | **CLOSED (static)** | SRC-01 PASS. Review: every policy call (TLS protocols, timeouts, DISABLE_FEATURE, AUTOLOGON, revocation, AddRequestHeaders) is checked; failure → `policy_fail` before `WinHttpSendRequest`. Fallbacks are stricter or equal only. No runtime fault injection (accepted: no production test seam) |
| F-26 | P0 | **CLOSED (reproduced fixed)** | FL-11, FL-11b, NF-02, NF-03, AW-01..03 PASS. Link count is checked on the opened handle before truncation. The atomic-write temp is CREATE_NEW, and the destination link is replaced, never written through |
| F-27 | P1 | **CLOSED (reproduced fixed)** | NA-11 PASS. NA-12: 0 bytes after revoke. New: NA-13 (new grant works), NA-14 (revoke + re-grant mid-request never revives it, no redirect hop), NA-15 (grant while authorized does not abort), NA-16 (24 revoke/cancel points; only OK/FORBIDDEN/CANCELLED). See F-36 for the residual handle window |
| F-28 | P1 | **CLOSED (reproduced fixed)** | AC-15/15b/15c PASS |
| F-29 | P1 | **CLOSED (static + partial runtime)** | SRC-02, PW-01, PW-02 PASS. Review: only ERROR_INVALID_PARAMETER / signalled means exited; ACCESS_DENIED → FORBIDDEN; the launcher refuses with exit 4. PW-03 is NOT RUN on a non-elevated host |
| F-30 | P2 | **ACCEPTED (static); live NOT RUN** | `WINHTTP_ENABLE_SSL_REVOCATION` on every https request; CERT_REV_FAILED and CERT_REVOKED → NETWORK with no retry without the check. Operational note: offline or captive networks fail closed on update checks (intended). Live evidence needs a revoked test certificate |
| F-31 | P2 | **ACCEPTED (reproduced)** | NB-08/09 (16 MiB `bbf_net_get` ceiling exact), NB-10 (the adapter refuses a 3 GB Content-Length before any byte, 2 GiB ceiling), NB-11/12 (exact-size `bbf_net_download` bound: exact accepted, one short → UNSAFE, 0 bytes). Downstream: D must use the exact manifest size |
| F-32 | P2 | **DEFERRAL ACCEPTED for the non-elevated threat model only**, plus mandatory pre-release item TD-F32 | See below. Elevated execution is F-33 |
| F-33 | P2 (new) | **OPEN, mandatory before any release; not blocking Phase 02** | No elevation guard. An elevated Blueberry turns the F-32 race into an arbitrary local file write or truncate across the UAC integrity boundary (CI shows the binaries run elevated without refusal) |
| F-34 | P3 (new) | **OPEN, doc + downstream** | `bbf_write_file_atomic` now uses `<path>.<pid>-<n>.tmp`, but `bbf_platform.h:48` (v1.1.0 text) still says `<path>.tmp`. C's `bb_stg_settings.c` removes exactly `<path>.tmp`, so crash orphans are no longer swept there (C's workspace sweep matches `*.tmp` and is fine). A's `test_platform.c:73` leftover check now tests the old name (vacuous). Fix: header text (A) and the settings sweep (C at CR-C-05 adoption) |
| F-35 | P3 (new) | **OPEN** | NH-09 reproduced: `bbf_net_download` opens the destination with TRUNCATE **before** `run()` refuses an invalid header, so the existing partial file is truncated and BBF_E_ARG is returned. No security impact (the caller's own `.part`); resume progress is lost. Validate request fields before opening the file |
| F-36 | P3 (new, static) | **OPEN, recommendation** | The WinHTTP watchdog closes `c->request` only while `in_call`, but there is a window between `call_begin` returning `r` and the worker entering the WinHTTP call. A close there leaves the worker calling with a closed HINTERNET. The normal outcome is ERROR_INVALID_HANDLE, so it fails closed. Theoretical handle-value reuse by a concurrent request is the only residual. Recommendation: keep `in_call` set across the call and cancel only by closing; or use the async callback API in a later CR |

## F-32 — threat model, residual and deferral

**Mitigations present (verified):**
- Locality is checked before opening.
- The final component is opened with `FILE_FLAG_OPEN_REPARSE_POINT` and rejected if it is a reparse point, directory or device.
- `GetFileType` must be DISK.
- After opening, `GetFinalPathNameByHandleW` must give a local drive type, or a volume GUID root for folder mounts. UNC or a failure is refused, and a file created by the open is deleted again through the handle.
- The link count is checked for writers.

**Residual:** between the path walk and the open, a process that can write an **intermediate** directory of the app, staging or workspace tree can replace that directory with a junction (no privilege needed) to another **local** directory. The open then lands there.

**What the residual cannot do (confirmed):**
- **Network:** junctions cannot target UNC, and a directory symlink to a share is caught by the post-open UNC/DRIVE_REMOTE check.
- **Device:** caught by the DISK and final-path checks.
- **Signed package verification:** the attacker controls only where bytes land, never which bytes pass verification. Archives and manifests are verified by signature and hash, and a substituted file fails verification.
- **Hard-link targets:** link count ≠ 1 is refused.

**What it can do:** in a **non-elevated** process, cause a write or truncate of a single-link, user-writable file with the app-chosen file name in another local directory. The attacker must already run as the same user with write access to the tree, and can do that directly. **No privilege boundary is crossed.**

**Deferral accepted** for Phase 02 under that model. Mandatory pre-release technical debt **TD-F32** (release gate, owner A-CORE):
1. Handle-relative creation (`NtCreateFile` with `RootDirectory` per component, no reparse traversal), **or**
2. an elevation guard: refuse writers (or refuse to start) when the process token is elevated or high integrity while data, staging or app roots are writable at medium integrity. This item also covers F-33.

An evidence test with a planted junction race on a non-elevated runner is part of TD-F32.

**Not waived:** if Blueberry is ever launched elevated (installer, "Run as administrator", updater elevation), the residual crosses the integrity boundary and protected files become reachable (F-33). Microsoft does not service same-user UAC as a security boundary, but Blueberry must not rely on that for a release.

## CR-C-05

**Tests that PASS on Windows:**
- **LP-01..07:** a Persian path of 303 UTF-16 units with spaces; mkdirs, atomic write and read, sha256, `bbf_file`, the `is_local` walk, rename and remove; `..` normalised to the same object.
- **SV-01:** a sharing violation gives BBF_E_BUSY in `bbf_read_file`, `bbf_sha256_file` and `bbf_file_open`.
- **AW-01..03:** hard-link-safe atomic write; no temporary file left.

**CR-001 restrictions preserved:**
- LP-08 (long UNC refused, reason NETWORK, never prefixed) and LP-09 (long `\\?\UNC\` refused) PASS.
- qa_net_policy 69/0 is unchanged.
- Review: only drive-letter paths of 240+ units get `\\?\`, after `GetFullPathNameW`; rooted forms pass through verbatim and are refused by policy.

**C's shims:** C **can remove both shims** (the `\\?\` shim in `bb_stg_fs.c` and the sha256 BUSY re-classification). Conditions:
- update the settings `.tmp` sweep (F-34);
- re-run qa_storage/qa_settings on the integrated tree (currently BLOCKED here).

## DEC-011 `bbf_pkgreg.h` — interface review (interface only; implementation NOT ACCEPTED)

**Sound as specified:**
- Storage has exclusive ownership of packages.db.
- CAS on `rev` for every commit, with an all-or-nothing single transaction covering doc, journal and fences.
- Idempotent legacy import that refuses a non-empty legacy journal.
- Bounded BUSY and fail-closed stubs (`fenced` < 0 is treated as fenced).
- No cross-database atomicity is assumed.

**Interleaving analysis (fence-then-count vs pin-then-verify):**
- Pin P1 committed before the remover's count R2 reads that workspace → counted → revert, BUSY.
- P1 committed after R2 read it → P2 starts after R1's commit → the fence is visible → the pin is released.
- A crash between P1 and P3 leaves a pin the caller never got success for (harmless if reported).
- R4 deletes before clearing the fence, so pins stay refused during deletion.

This holds **only if** the implementation meets the conditions below, which C and D must satisfy and E must verify at implementation review:

1. **D11-1 (enumeration):** "all workspaces" in R2 must be a defined, persistent set. Any known workspace that cannot be opened or counted means fail closed (revert, nothing deleted).
2. **D11-2 (fresh read):** P2 must read the fence in a new read transaction started after P1 commits. No cached handle snapshot or long-lived read transaction.
3. **D11-3 (durability):** R1, R3, R4 and P1 must be durable at return (WAL with synchronous=FULL or equivalent) before the next step runs.
4. **D11-4 (deletion):** the fence and journal are cleared only after all files of the version are confirmed deleted. A partial or failed delete (sharing violation, AV lock) keeps "removing:committed" and the fence for recovery.
5. **D11-5 (install vs fence):** install or reinstall of a fenced (id, version) must be refused while the fence exists.
6. **D11-6 (workspace restore/import):** restoring or importing a workspace database brings back pins that never passed P2. After it, reconcile its pins against the registry and fences and report or release stale references. It must never resurrect deleted versions.
7. **D11-7 (packages.db restore):** refuse while removal journal entries or fences are open, or carry them forward. After a restore, verify every installed version's files against its signed inventory, and mark missing or partial versions not installed. Restore and workspace rollback stay separate steps (as specified) with resumable state.
8. **D11-8 (rollback across DEC-011):** an application rollback to a build that predates packages.db would write `registry.json`, which is never re-imported. Either block such rollbacks or record and reconcile divergence on the next open.
9. **D11-9 (dangling pins):** pins left by a crash between P1 and P3, or pins to deleted versions, must be listed as stale (`bbf_pin_list_json`) and be removable. Nothing is garbage-collected silently.

## REQ-6 `bbf_jobs_cancel_id`

**Review:** lookup and flag are under the pool mutex on the live list, so there is no use-after-free. A queued job is skipped by the worker. A DONE job gives STATE, and so does a released job still in the history ring; after eviction the result is NOT_FOUND. The result is idempotent, and BBF_OK never claims the job stopped.

**Tests:** JC-01..09 PASS, including a 500-job submit/finish/release race with 235,493 concurrent `cancel_id` calls (bad 0).

**Accepted.** The B clarification (`STATE` for finished jobs) is consistent with terminal semantics. B must handle both STATE and NOT_FOUND for finished jobs.

## REQ-7 `bbf_path_check_local`

- **PR-01:** the status is identical to `bbf_path_is_local` over a 17-path corpus plus a local file, and the reason is LOCAL iff the status is OK.
- **PR-03..05:** NETWORK, INVALID_PATH and DEVICE as specified.
- **PR-06:** reason names are correct.
- **Accepted.** ONLINE_ONLY / CLOUD_PROVIDER remain **NOT RUN** (needs a real provider placeholder; the no-hydration claim is static review only).

## Additive compatibility with v1.1.0

The header diff `48a2f52..bc3cbaf` contains only additions:
- `bbf_jobs_cancel_id`;
- `bbf_path_reason` / `bbf_path_check_local` / `bbf_path_reason_name`;
- `bbf_pkg_trust_gate`;
- the new headers `bbf_net.h`, `bbf_file.h`, `bbf_update.h`, `bbf_activation.h`, `bbf_pkgreg.h`;
- the `BBF_NET_*` limits;
- `BBF_CONTRACT_VERSION` 1.2.0.

No struct, prototype or status value changed. qa_abi 49/0. The only behaviour difference in a v1.1.0 function is the temp naming of `bbf_write_file_atomic` (F-34, doc mismatch, P3).

## Downstream adoption conditions (not waived)

- **A:**
  - F-34 header text;
  - F-35 ordering;
  - F-36 (recommendation);
  - TD-F32 / F-33 before any release;
  - `bbf_pkgreg_bind_storage` wiring after C/D.
- **C:**
  - remove both shims;
  - fix the settings temp sweep;
  - implement `bbf_pkgreg` with D11-1..9 (D11-2 and D11-3 in `bbf_pin_add`);
  - fail-closed stubs.
- **D:**
  - adopt `bbf_pkgreg`, fence-then-count removal and recovery (D11-1, D11-4..8);
  - exact-size `bbf_net_download`;
  - `bbf_file` staging;
  - remove `bbf_pkg__trust_gate`.
- **B:** `cancel_id` STATE/NOT_FOUND handling; REQ-7 reason mapping.
- **E:**
  - independent review of the C/D registry implementation;
  - manual acceptance of F-30 live revocation, cloud placeholders, PW-03, and the TD-F32 junction race.
