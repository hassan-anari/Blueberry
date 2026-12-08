# Checkpoint 1: F-23 storage unblock (E-QA, 2026-12-08)

**Status: F-23 RESOLVED (QA defect, fixed in E-owned code).** This is not final Storage acceptance, which remains a separate milestone with its integration dependencies.

## Change (`phase02/qa@9cfa928`, Draft PR #23)
| Item | Detail |
|---|---|
| Sync | Normal merge `b6f9892`, parents `252ef3b` and integration `57cd39a`. Nothing was rewritten |
| F-23 | `tests/acceptance/qa_storage_mp.c`: `rel[700]` → `rel[720]` in `child_hold` and `main`. `ready[700]` + ".release" + NUL needs up to 708 bytes. No assertion or logic change; `-Werror` kept |
| F14-28 | Tightened to require `BBF_E_FORBIDDEN`. Raw `IO_REPARSE_TAG_SYMLINK` data with `SYMLINK_FLAG_RELATIVE` covers four targets: drive-relative `C:Windows` (28), root-relative `\Windows` (28b), stream `sub:stream` (28c), and UNC with the relative flag (28d). If the reparse data cannot be written the case reports BLOCKED, never PASS |
| C evidence branch | `phase02/storage-evidence@9dd9d9e` reviewed: it merges storage `4dc4887` into `49ef0f6`, which is only the same two-line widening. It matches E's fix in effect and was **not merged** |

## Verification
**Linux:** integration plus suite in debug, release and stubs: 33/33/32. Storage `599fdae` plus suite: 42/42/32.

**Windows, heavy=true:**

| Review commit | Run | Config | Result |
|---|---|---|---|
| R6I `b4a661f` = integration `57cd39a` + suite | [48077895400](https://github.com/hassan-anari/Blueberry/actions/runs/48077895400) | release, debug-asserts | 32 tests: 27 passed, 5 skipped (storage, settings, packages, UI and storage_mp are BLOCKED because v1.0.0 stubs are in the tree); heavy 1/1; soak 300 |
| R6I | 48077895400 | stubs | 31 tests: 25 passed, 6 skipped |
| R6S `5f65d68` = storage `599fdae` + suite | [48077901673](https://github.com/hassan-anari/Blueberry/actions/runs/48077901673) | release, debug-asserts | **41 tests: 39 passed, 2 skipped (packages, UI)**; heavy 1/1; soak 300 |
| R6S | 48077901673 | stubs | 31 tests: 25 passed, 6 skipped |

- On R6S release and debug-asserts: qa_storage 34/0, qa_settings 13/0 (SET-02/09/12 fall-back values 0/1/2 now pass), qa_storage_mp 7/0 (two-process exclusion).
- qa_net_policy is 69/0 in every config.
- Evidence logs: `evidence/f23/`.

## Remaining storage dependencies (not waived; not E's to fix)
C's handoff items:
- CR-C-05: A's long-path and sharing-violation helpers, and the package-registry interface;
- DEC-011: the final registry layout, decided between C and D;
- TB-009 live sync, which stays in Phase 03.

Asset-open checks (`bbf_path_is_local` at use) are reviewed in the full Storage acceptance.
