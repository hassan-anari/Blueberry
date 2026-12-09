# A1 independent review: PR #13 (A-CORE core foundation)

**Verdict: `[PH02][E-QA][READY] A1-GO`, conditional.** It applies to candidate `phase02/core@e3de6c7ca79cb47a20171068b07a7e3cd1821471` only. Any new commit on #13 needs a re-review.
Reviewer: E-QA. Date: 2026-12-08. No production code was changed, nothing was merged, and main is unchanged (`dc5f72968cca36cfa4dddab76f097c0c2eb1bc1e`).

GO means A1 may be merged into integration when the owner instructs it, subject to the conditions in section 6. It is not release acceptance, and it is not G3.

## 1. Exact inputs
| Item | SHA |
|---|---|
| Candidate (PR #13 head) | `e3de6c7ca79cb47a20171068b07a7e3cd1821471`, branched from G0-GO `0b499421cc89db648535dce2583aa41826ffb998` |
| PR base (`phase02/integration`) | `8678d12043cfd19339c62e7ee9833fe911e80ddc`. Docs only since `0b49942`; no change under `src/`, `include/` or `cmake/` |
| Contract | v1.0.0. `include/bbf/**` is unchanged between `0b49942` and `e3de6c7`, so no contract re-review is needed |
| QA suite under test | `phase02/qa@0cff76fe839e6bcefa435fffc3b08b755562f709` (`tests/acceptance/**`) |
| Combined review commit (not on any branch; review only) | `758c5378fafbffcb652ee1d5e41d5ee7843e0c67`, tree `6492932c8c7a9a8701cba0755e2fb3907729f807`, parents `e3de6c7` and `0cff76f`. Diff vs candidate is `tests/acceptance/**` only (19 files) |

How to reproduce: dispatch `phase02-build.yml` on `ref: phase02/core` (A's workflow at the candidate) with `inputs.ref=<combined SHA>` and `heavy=true`. Locally, `git archive e3de6c7` plus `tests/acceptance` from `0cff76f`, then Debug with `-DBB_ASSERTS=ON -DBB_FAULT_INJECTION=ON -DBB_FETCH_DEPS=ON`, and Release with both OFF.

## 2. Executed results
**Windows x64, run 47960387727** (dispatch, `source_sha=758c5378…`; locked toolchain verified, GCC 16.2.0 Rev7, lock sha256 `bf0b0b5e…f5f2`):
- **release config:** CTest 29/29 passed, plus heavy 1/1.
- **debug-asserts config:** CTest 29/29 passed, plus heavy 1/1.
- **Artifact:** `blueberry-ph02-win64-758c5378fafb` (Actions artifact 16121364893, digest `sha256:521854db…efae7`). ZIP sha256 `3606ef2a…0587`. Unsigned engineering build.
- **Imports:** bcrypt, KERNEL32, api-ms-win-crt-* only.
- **Smoke:** `network access: none`, and the GUI reports NOT_IMPLEMENTED (exit 3).

**Linux host** (gcc 14.2, aarch64; host only, not a Windows pass): Debug+asserts+fault and Release both pass 30/30, plus heavy.

| E suite (Windows, both configs) | Pass/Fail/Blocked/Open | Note |
|---|---|---|
| qa_abi | 47/0/0/2 | ABI 1 layout on **LLP64 Windows** = PR #9 (F-07). F-08 OPEN |
| qa_crypto | 26/0/0/0 | RFC 8032 vectors, tamper, non-canonical S, small-order key; CSPRNG; UUID v4; UTF-8 file hash |
| qa_net_policy | 34/0/0/0 | **F-02 fixed**. The same tests **fail on integration `8678d12`** (push run 47959628629: 9 fails), so they are proven regression tests |
| qa_platform | 30/0/0/0 (dbg), 29+FI-01 (rel) | Threads, condvar timeout with no spin, UTF-8 FS, atomic write, DISK_FULL keeps the old file (dbg), fault hooks refuse in release, bare DLL name refused |
| qa_jobs | 16/0/0/0 | Cancel, timeouts, bounded queue, idle wait with no CPU, 300-job race, shutdown |
| qa_host | 28/0/0/0 | Unload contract A–D, TIMEOUT keeps module loaded, dependents, create-failure retry, DEC-017 |
| qa_dll | 15/0/0/0 (dbg), 14 (rel) | **Real DLL** via E trust gate: refusal, missing path and id mismatch all leave it unmapped; retry; require across the boundary; non-cooperative work gives TIMEOUT and stays mapped; drained unload unmaps; **150 cycles: threads 6→6, handles 58→58, modules 9→9, private bytes +0 B**; thread-affinity **abort** in the assert build (child exit 0xC0000409) |
| qa_app | 8/0/0/0 | Headless start, truthful status, no network at launch |
| qa_storage/settings/packages/ui | BLOCKED (C1/D1/B1) | Not A1 scope |

A's heavy soak (300 cycles) gave the same numbers on Windows: threads 6→6, handles 58→58, modules 9→9, working set +32 KiB.

## 3. Findings re-validated
| ID | Status | Evidence |
|---|---|---|
| F-02 URL policy (P1) | **RESOLVED** | Code review of `parse_authority` and the local-path checks; qa_net_policy 34/34 on Windows; fails pre-A1. Residual P2 (new **F-09**): a drive letter mapped to a network share (`DRIVE_REMOTE`) is still treated as local |
| F-03 thread affinity asserts (P1) | **RESOLVED (debug-asserts config)** | CI matrix `debug-asserts` with `asserts=on`; E's DLL-15 child process aborts on Windows and Linux. Release builds do not check, by design (contract: main-thread only) |
| F-07 LLP64 ABI layout (P1) | **RESOLVED** | `test_abi_layout` static asserts (`pointer_bits=64 platform=windows`); E's ABI-05…08 pass on Windows |
| PF-03 toolchain pin (P1) | **RESOLVED with residual** | `tools/ci/msys2-ucrt64.lock` (58 packages, SHA-256 + size); CI fails on any unlocked `mingw-w64-ucrt` package ("toolchain matches lock"). Residual P2 (**F-10**): the MSYS2 base (msys-2.0, bash, pacman, curl via setup-msys2 `release`) and the runner image are not pinned |
| F-05 return conventions (P2) | **RESOLVED (doc)** | `contracts/README.md` on integration `8678d12` |
| F-06 `--capabilities` doc (P2) | **RESOLVED** | INTEGRATION_PLAN fixed on `378ec7b` |
| F-01 scope register (P1) | **DOC RESOLVED / OWNER DECISION OPEN** | See section 5 |
| F-04 trust_add production policy (P1, D) | OPEN (D1) | Not A1 |
| F-08 SemVer strictness (P2 → **P1**) | **OPEN, required before D1** | See section 4 |

## 4. F-08 and its compatibility implications
`bbf_version_valid` accepts `1`, `1.2`, `v1.2.3`, `01.2.3` and `1.2.3-01`. `bbf_version_cmp` treats `01.2.3`, `v1.2.3` and `1.2.3` as **equal**, and `1.2.3-01` equal to `1.2.3-1`. `bbf_version_satisfies("v1.2.3", "=1.2.3")` returns 1.

The impact is that distinct strings collapse to one version identity. Once D uses versions for install directories, pins, downgrade/replay protection and catalogue entries, two manifests could claim "the same" version with different strings. That is an integrity ambiguity, so the severity is raised to **P1, required before D1 GO**.

Compatibility: no shipped module, package, manifest or catalogue exists yet. PR #9 fixtures use canonical versions. Making `bbf_version_valid` strict (SemVer 2.0: no `v`, no leading zeros, three components) breaks nothing released.

Proposed fix:
- Strict validity for identity versions (module descriptors, manifests, catalogue).
- Keep the lenient grammar only for constraint expressions, and document it.
- This changes behaviour but not the header signature, so it is a PH02-CR with E re-review of `bbf_core.h` semantics.

A1 itself uses the version only for display and negotiation format, so F-08 does not block A1.

## 5. Phase 02 progress register (reviewed separately)
- `PROGRESS_REGISTER.md` on `8678d12`: 31 rows. This equals the frozen inventory's `phase: 2` rows exactly (no missing or extra IDs, and every priority matches). `docs/freeze` is unchanged (baseline 36/36 on the candidate).
- Dispositions: 17 IMPLEMENT (several partial, local or fixture-only), 2 CONTRACT-ONLY, 3 UI-UNAVAILABLE, 9 DEFERRED-OWNER.
- **16 P0 rows are not planned for full implementation**: BB-CORE-004/006/008/009/013/015/017 (partial, local or fixture-only) and BB-ACC-001/002/003/005/007/008/010/011/012 (deferred, unavailable or local only).
- The register itself says these are **A's proposal**. `DECISION_LOG` has no owner decision approving them. **E does not treat them as approved waivers.** F-01 stays OPEN-OWNER until the owner records a decision. Until then, G3 cannot claim these P0 rows, and E2 will report them as residuals. This does not block A1, which implements none of them.

## 6. Conditions and remaining items
**Conditions of this GO:**
1. Valid only for `e3de6c7`. Any change on #13 means re-review.
2. The merge into integration must keep `include/bbf/**` unchanged.
3. A heavy dispatch on the merged integration head is still required. Push and PR runs skip `heavy`, so the merge gate must cite a `heavy=true` dispatch.

**Not blocking A1:**
- **F-08** (P1, A): before D1 GO.
- **F-09** (P2, A): reject or flag remote drive letters (`GetDriveTypeW == DRIVE_REMOTE`) in `bbf_net_url_policy`, or document the risk.
- **F-10** (P2, A): pin the MSYS2 base or record its versions per run as evidence.
- **F-11** (P3, A): the CI Tests step runs `ctest … > log` under `bash -e`. A failure exits before the summary greps, so console diagnostics are lost (the artifact keeps them, and the failure is **not** hidden). Use `ctest … || rc=$?`.
- **F-12** (P3, A): the build identity still reads `0.2.0-ph02-g0` on the A1 candidate.

**Failure-hiding review:**
- MSYS2 steps run under `bash -leo pipefail` (setup-msys2 @ 3c51bf69, `msys2.cmd`), so `| tee` and `| tail` pipelines propagate failures.
- `msys2_install_locked.sh` runs with `set -euo pipefail`.
- The CI gate requires ≥17 test cases plus markers (`ed25519=monocypher-4.0.2`, `asserts=on`, `fault_injection=on`, `abi_layout … windows`). A stub Ed25519 build (`BB_FETCH_DEPS=OFF`) therefore cannot pass CI.
- A1 tests have no skip codes.
- E's suites now run **strict**: once the implementation files are present, BLOCKED becomes FAIL, so a delivered service cannot regress into a CTest skip. OPEN (F-08) stays a skip by design.

**Deferred cross-workstream checks:**
- Real trust gate and test-key isolation (D1, F-04).
- Storage, settings and crash recovery (C1).
- UI routes, GUI, IME, DPI and UIA (B1/G2).
- Footprint and startup gates (need the CUI shell).
- Production HTTPS transport (absent, so `UNAVAILABLE`).
- Signing, OS minimum and license (DEC-007/008/009, owner).
- Clean-machine launch (G3).

## 7. QA-side defects found and fixed (E paths only; separated from candidate results)
1. `bbf_mod_info` {abi,size} was not initialised by the E tests. The implementation correctly returned INCOMPATIBLE, which made the tests report false FAILs.
2. HST-18 assumed load-time rejection of an incompatible builtin. Rejection at declare time is equally fail-closed.
3. DISK-02 reported BLOCKED in release builds, where fault injection is compiled out by design. FI-01 now verifies that the hooks refuse.
4. On Windows the test file helpers used narrow `fopen()`, which goes through the ANSI code page. This caused a false FAIL in SHA-06 (Windows run 47959636821; excerpt kept as `evidence/a1/win-47959636821-dbg-ctest-excerpt-QA-DEFECT.log`) and a potential false PASS in FS-06.

All are fixed in `phase02/qa@0cff76f`. The final results in section 2 come from that suite version.

## 8. Static review notes (pass)
- The trust gate is the only route to a native binary. With no gate, loading fails with BBF_E_FORBIDDEN.
- Every load failure path closes the library (`load_fail`).
- The descriptor id must equal the declared id.
- `LoadLibraryExW(LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | DEFAULT_DIRS)` refuses relative names.
- `rmtree` does not follow reparse points (Windows code), and does not follow symlinks (Linux executed).
- Atomic write uses `FlushFileBuffers` + `MoveFileExW(REPLACE_EXISTING | WRITE_THROUGH)`.
- Dependencies are fetched with `EXPECTED_HASH SHA256` and TLS verify.
- Monocypher 4.0.2 is BSD-2/CC0.
- All 38 changed files are A-owned under OWNERSHIP.md. Secrets scan is clean.
