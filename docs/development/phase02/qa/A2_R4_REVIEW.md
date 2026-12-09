# A2 final delta review: PR #17, F-21 (CR-001 r4)

**Verdict: `[PH02][E-QA][PASS] A2-GO`** for the exact current PR head `phase02/core@70e762dd133fd00942e4a0cbbd9e863bb3078eff`. Tested executable `0309cf9bb974c13ee712441403fbacd61de6b14b`.
Reviewer: E-QA. Date: 2026-12-08. This is a delta review against `A2_R3_REVIEW.md` (NO-GO on `9e0dfdb`, F-21). Evidence accepted earlier for unchanged components is reused. No production code changed, nothing merged, main unchanged (`dc5f729`), Phase 03 not started.

## 1. Delta scope
| Item | Result |
|---|---|
| `0309cf9` → `70e762d` | **HANDOFF.md only** (`docs/development/phase02/agents/A-CORE/HANDOFF.md`, +36 lines) |
| `9e0dfdb` → `0309cf9`, production | `src/platform/bbf_fs.c`, `src/platform/bbf_platform_internal.h` (internal seam), `tests/core/test_url_policy.c`. The rest is documentation (CR-001 r4, INTEGRATION_ENABLEMENT F-22) and the integration sync of PR #19 |
| Public interfaces | `include/bbf/**` unchanged since `9e0dfdb` (212 functions: 175 from v1.0.0 kept, 37 added; layouts and ABI unchanged) |
| Reparse parser | `bbf__reparse_parse` and `read_reparse` unchanged (bounds checks and copy-out ownership as accepted in A2_R3 section 3) |
| E paths | `tests/acceptance/**` and E docs identical to integration `ce331fd` (PR #19) |
| Warnings and CI gates | Unchanged from r3. `-Werror` was not weakened |

## 2. F-21 implementation review: **RESOLVED**
`bbf__nt_target_classify` uses an allow-list and fails closed:
- **Absolute targets** must begin with exactly `\??\` or `\\?\`. The remainder must be either:
  - `X:` or `X:\…` (A–Z or a–z), giving DRIVE;
  - `Volume{8-4-4-4-12 hex}` (case-insensitive, strict GUID shape), giving VOLUME.

  Everything else is FORBIDDEN:
  - UNC in any case, `Global`, `GLOBALROOT`, `GLOBAL??`, `\Device\`, `\\.\`, pipes;
  - a rooted path with no namespace, an empty remainder, `X:x` or `X:/`;
  - malformed GUIDs and embedded NULs.

  An unknown prefix is **never stripped** or reinterpreted as relative.
- **Relative symlinks:** a leading `\` or `/`, or any `:`, is FORBIDDEN (no drive-relative paths or streams). Plain relative paths resolve against the link's parent directory, as before.
- **DRIVE:** `X:` is completed to `X:\`, then the walk re-checks the drive type and the SUBST target. Mapped, remote, unknown, SUBST-to-UNC and `Mup`/`LanmanRedirector` drives are refused.
- **VOLUME:**
  - Walked verbatim as `\\?\Volume{GUID}\…`, component by component.
  - `GetDriveTypeW` must not report remote, unknown or no-root.
  - `.`, `..`, empty, `/` and `:` components are refused, because Win32 does not normalise `\\?\` paths.
  - Links found inside the volume path are classified again, up to depth 16.
- **Memory:** every allocation is freed on every return path. Static buffers are bounded (`vroot[64]` checked by `vt + 6 ≤ 64`).
- **Independent probe** of the classifier on 29 spellings, under ASan and UBSan: results match the specification (`evidence/a2r4/nt-classify-probe*`).
- **Linux:** release 33/33 and stubs 32/32 with `-Werror`. ASan+UBSan on test_url_policy, test_version, test_jobs, qa_net_policy, qa_version, qa_jobs_list and qa_abi: 7/7.
  - qa_dll is excluded under ASan: the allocator quarantine inflates private bytes (DLL-13). That is a tooling artefact; it passes in normal builds and on Windows.

## 3. Windows execution
- **A's heavy run** [47986047997](https://github.com/hassan-anari/Blueberry/actions/runs/47986047997): `source_sha=0309cf9…` in all 3 configs. Release and debug-asserts 32/32, heavy 1/1, soak 300; stubs 31/31. qa_net_policy 55/0 (F14-01..18 included, `f14_network_links_ran=13`).
- **E review revision R5** `cd0b70d8b81211da9d527c74c383e1ab3e7c5bb1` = `70e762d` tree + `tests/acceptance@6ccd334` (adds F14-19..29). Parents [`70e762d`, `6ccd334`]. Run **[47988845236](https://github.com/hassan-anari/Blueberry/actions/runs/47988845236)**, heavy=true, `source_sha=cd0b70d8…` in all jobs.

| Config | Tests | Passed | Failed | Skipped (BLOCKED / UNAVAILABLE-BY-CONFIG) | Heavy |
|---|---|---|---|---|---|
| release | 32 | 27 | 0 | 5 (storage, settings, packages, ui, storage_mp) | 1/1 PASS, soak 300 cycles |
| debug-asserts | 32 | 27 | 0 | 5 | 1/1 PASS, soak 300 cycles |
| stubs | 31 | 25 | 0 | 6 (adds qa_crypto UNAVAILABLE-BY-CONFIG) | not run (stubs never run heavy) |

- **qa_net_policy 66/0** in every config: F14-01..18 (unchanged suite from PR #19) plus E's new F14-19..29:
  - Refused: junctions to `\??\UnC\…`, `\??\GLOBAL??\UNC\…`, `\??\gLoBaLrOoT\Device\Mup\…`, `\??\pipe\x`, `\??\Volume{not-a-guid}\` and `\??\Device\Mup\…`.
  - Allowed: the runner's local volume GUID in upper and lower case, walked through.
  - Refused: a volume-GUID junction into a directory holding a symlink to UNC.
  - Allowed: a lower-case drive junction.
  - F14-28 (drive-relative `d:`) is robustness only: the OS stored it as an absolute target and it resolved locally.
- **Previously failing cases:** F14-03, F14-05, F14-06, F14-07, F14-09 and F14-10 now PASS.
- **No false positives on local links:** F14-15, F14-16, F14-25, F14-26 and F14-29 PASS.
- **Other A suites unchanged:** abi 49/0, crypto 26/0 (real) or 17 + UNAVAILABLE-BY-CONFIG (stubs), version 17/0, jobs_list 13/0, host 28/0, dll 15/0 (debug) and 14/0 (release), app, platform and jobs PASS.

## 4. F-22 disposition: **accepted**
- Cloud placeholders and every other unsupported reparse tag remain `BBF_E_FORBIDDEN`.
- The check reads attributes (`GetFileAttributesW`) and reparse data through `CreateFileW(…, 0, …, FILE_FLAG_OPEN_REPARSE_POINT)` with no data access. It never opens placeholder content, so it causes **no implicit hydration** and no download. That preserves local-first.
- The user-facing message ("make the file available on this device", FA/EN, retry) is a downstream B requirement and is not waived.

## 5. Verdict
**A2-GO for `phase02/core@70e762dd133fd00942e4a0cbbd9e863bb3078eff` only.** It covers the Core contract v1.1.0 (CR-001 r4) and A's A2 implementation. Any change to non-documentation content invalidates this verdict.

**Downstream acceptance conditions** (separate milestones; not part of A2; not waived):
- **C (storage):**
  - adopt the `bbf_` storage-extension names in real and stub configurations;
  - `fell_back` 0/1/2 (SET-02, SET-09, SET-12);
  - cross-process restore/downgrade lock, so `qa_storage_mp` MP-01..07 PASS on Windows;
  - `bbf_path_is_local` before every asset open, re-checked at use;
  - JSON shapes per r3.
- **B (UI):**
  - recovery banner only for `fell_back == 2`;
  - the F-22 online-only placeholder message;
  - CUI UIA/IME requirements (`A2_REVIEW.md` section 9).
- **D (packages):**
  - identity via `bbf_version_package_valid`/`bbf_version_identical`, not `bbf_version_cmp`;
  - ranges via `bbf_version_range_valid`;
  - `bbf_path_is_local` before extract/install;
  - D-01..D-08 per dispositions (CR-002 items, D-08 BLOCKED, not waived);
  - F-04.
- **Owner:** DEC-007, DEC-008, DEC-009; F-01 P0 scheduling (DEC-018).
