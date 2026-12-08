# Packages acceptance checkpoint (E-QA, 2026-12-08) — PKG-10 / PKG-11 on PR #16

**Status: PKG-10 and PKG-11 PASS on the exact D candidate in release and debug-asserts, with heavy.** This is a
checkpoint for the owner, not a merge decision. D's other conditions (registry layout DEC-011, CR-C-05 interfaces,
CR-002 consumers) are outside this checkpoint and are not waived.

| Item | Value |
|---|---|
| D candidate | PR #16 `phase02/packages@2dd15b1601a4d8d26e47de697f08453826d3f309` |
| QA suite | `phase02/qa@5105a9121ca7a49e81174ec42108cee384391ca1` |
| Review commit | R9 `c44f3eb430a95ddc6502dde12759a8e8103d4848` (REVIEW-ONLY, not for merge). Parents `2dd15b1`, `5105a91`. Verified: tree outside `tests/acceptance` identical to `2dd15b1`; `tests/acceptance` identical to `5105a91` |
| Windows CI | [run 48083730363](https://github.com/hassan-anari/Blueberry/actions/runs/48083730363), dispatch `ref=c44f3eb`, `heavy=true` — **success** in all three configs |
| Engineering artifact | `blueberry-ph02-win64-c44f3eb430a9.zip` SHA-256 `54f20cc1f40f136a3846456f070a2063649c416912e34a83c05f21b94264ee64`; `blueberry.exe` `faf5115df68c9618d72f78e0def98a82c226be854f5611c2f161627efb0c150e` (artifact 16177863743, unsigned, review only) |

## What was fixed (QA-owned only)
The previous run [48080094566](https://github.com/hassan-anari/Blueberry/actions/runs/48080094566) (R8 `1178d7d`) passed debug-asserts and stubs but **release failed to compile**: GCC `-Werror=format-truncation` at `tests/acceptance/qa_pkg_sign.h:48` (`zp`) and `:73` (`mp`). Fixed in `5105a91`:
- `qa_fmt_checked()`: `vsnprintf` with the result checked; truncation empties the buffer and returns 0. All archive, manifest and signature paths, the file list, the manifest body and the signature envelope go through it. `-Werror` is unchanged.
- `build_pkg()` now returns 0 **and records `QA-FIXTURE` FAIL** on any fixture failure. Before, every caller ignored the return value, so a negative case (PKS-05..11, 13) could have passed on a package that was never written. This strengthens the suite; no assertion was changed or removed.
- PKS-03: its message printed `count 0` on Windows because argument evaluation order is unspecified. The values are now evaluated in order before reporting (`data BBF_OK, native BBF_OK, count 2`). Assertion unchanged.

## Results on R9 (run 48083730363)
| Case | release (147538432246) | debug-asserts (147538431770) | stubs (147538432370) |
|---|---|---|---|
| PKG-10a production refuses a `test-*` key | PASS (FORBIDDEN, count 0) | PASS | BLOCKED by config (stub packages) |
| PKG-10b production refuses any runtime root | PASS | PASS | BLOCKED by config |
| PKG-10c fixture-signed package UNTRUSTED in production | PASS | PASS | BLOCKED by config |
| PKG-10d artifact isolation (`qa_pkg_isolation`) | PASS: markers in `bb_packages_testtrust`, absent from `bb_packages` and `blueberry.exe` | PASS | not built (no test-trust library) |
| D's own `test_pkg_f04_artifacts` | PASS | PASS | n/a |
| PKG-11 = `qa_packages_signed` PKS-01..19 | **19/0 PASS** | **19/0 PASS** | not built (no test-trust library) |
| `qa_packages` overall | 33/0 PASS | 33/0 PASS | 6 pass / 3 BLOCKED (expected in stubs) |
| heavy `test_lifecycle_soak` | 1/1, 300 cycles | 1/1, 300 cycles | NOT RUN (heavy is release/debug only) |
| ctest | 42 tests, 0 failed | 42 tests, 0 failed | 31 tests, 0 failed |

Skipped (not counted as PASS): release and debug-asserts — qa_storage, qa_settings, qa_ui, qa_storage_mp (v1.0.0 storage/UI stubs in D's tree), qa_cr002 (UNAVAILABLE-BY-CONFIG: v1.1.0 tree has no `bbf_net.h`). Stubs — additionally qa_crypto (UNAVAILABLE-BY-CONFIG) and qa_packages.

PKS coverage: test-trust store starts empty (01), non-`test-` key ids refused (02), fixture keys only in the test library (03), signed install (04), manifest/archive tamper, cross-document replay, missing signature (05..08), unknown signer and class separation (09, 10), executable in a data package (11), update, downgrade floor, replay, rollback (12..15), on-disk tamper (16), crash recovery at staged / moved / committed (17..19).

Evidence: `evidence/pkg/win-c44f3eb-{release,debug-asserts,stubs}-<job>.log`. SHA-256 of the full downloaded job logs: release `767e57ab…5f3078693`, debug-asserts `768a654a…869278b4dea`, stubs `03af9286…aed162c3c35c`.

## Not covered here
Local Linux execution: NOT RUN in this session (no GCC in the sandbox; a clang/zig build compiled the suite with `-Werror` but its runtime crashed for every suite including A's own tests, so it is not evidence). Windows CI above is the evidence of record.
