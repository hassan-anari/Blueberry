# A2 delta review: PR #17, CR-001 r3

**Verdict: `[PH02][E-QA][BLOCKED] A2-NO-GO`** on the current PR head `phase02/core@9e0dfdbebd42601f4108a24be6be669025e3a3e9`. Tested executable `87e517baf59c4db4f69736e3e4bf2a7932520710`.
Reviewer: E-QA. Date: 2026-12-08. This is a delta review against `A2_REVIEW.md` (NO-GO on `5fe18f3`). No production code was changed, nothing was merged, main is unchanged (`dc5f729`), and no Phase 03 work was started.

There is one Core blocker, **F-21 (P1, security)**. The F-14 remediation compares NT path prefixes **case-sensitively** and does not handle the **`Global` alias**, so a local symlink whose target is `\\?\unc\…`, `\\?\globalroot\device\mup\…` or `\\?\Global\UNC\…` passes `bbf_path_is_local`/`bbf_net_url_policy` as local. On Windows, following such a link **reaches the SMB share** (executed, see section 3). Everything else in r3 is accepted. Downstream conditions are listed separately in section 8 and do not block A2.

## 1. Scope checks
| Item | Result |
|---|---|
| `87e517b` → `9e0dfdb` | **Documentation only.** One file: `docs/development/phase02/agents/A-CORE/HANDOFF.md` (+67 lines) |
| Candidate vs integration `56c0931` | A-owned paths only. No change under `tests/acceptance/**` or E docs |
| Integration `56c0931` | Merge [`298c089`, `d6fc60a`] = PR #18. Acceptance identical to `d6fc60a` |
| A's heavy run 47981088021 | `source_sha=87e517ba…` in all 3 configs. release and debug-asserts 31/31 + soak 300 cycles; stubs 30/30 with qa_crypto `unavailable_by_config=1`. Valid for `9e0dfdb` (identical non-doc tree) |
| Warnings and security | `-Werror`/`BB_WERROR` unchanged, no `-Wno-*` or pragmas added, no gate removed. CI gates were **added**: qa_version, qa_jobs_list, qa_net_policy and qa_abi must be clean PASS; crypto PASS (real) or exact UNAVAILABLE-BY-CONFIG (stubs); `reparse_parse=checked` |

## 2. Review commits and runs
- **QA sync:** merge `81075bb` (parents `d6fc60a`, `56c0931`). Suite `92ff7f8` (Draft PR #19).
- **R3** `cb939854500eaca40c14a2b30bb918638b416591` = `9e0dfdb` tree + `tests/acceptance@92ff7f8`. Parents [`9e0dfdb`, `92ff7f8`].
  - Windows run **47983758140**, heavy=true. The heavy step did not run because the test step failed.
- **R4** `d295e25d68952bc9a311e714fa84cdeb1c3a9f34` = R3 + `phase02/storage@aed0c78` (clean merge). Downstream status only, not an A2 gate.
  - Windows run **47983762195**.

| Run | Config | Tests | Passed | Failed | Skipped (BLOCKED/UNAVAILABLE) | Not run |
|---|---|---|---|---|---|---|
| R3 Win | release | 32 | 26 | 1 (qa_net_policy: 6 FAIL) | 5 (storage, settings, packages, ui, storage_mp) | heavy |
| R3 Win | debug-asserts | 32 | 26 | 1 (same) | 5 | heavy |
| R3 Win | stubs | 31 | 24 | 1 (same) | 6 (adds qa_crypto UNAVAILABLE-BY-CONFIG) | heavy (stubs never run heavy) |
| R3 Linux gcc 14.2 | dbg / rel / stub | 33 / 33 / 32 | all non-skipped | 0 | 4 / 4 / 5 | (F-14 Windows-only) |
| R3 Linux ASan+UBSan | dbg | 10 selected (core + A2 suites) | 10 | 0 | 0 | none |
| R4 Win | release / debug-asserts | 38 | 33 | 2 (qa_net_policy; qa_settings, downstream C) | 3 | heavy (step skipped) |

Per suite on R3 Windows:
- **PASS:**
  - qa_abi 49/0, qa_crypto 26/0 (real), qa_platform 30/0, qa_jobs 16/0
  - **qa_jobs_list 13/0** (JL-11 and JL-12 beyond 1024 live jobs, JL-13 snapshot ownership)
  - **qa_version 17/0**
  - qa_host 28/0, qa_dll 15/0 in debug and 14/0 in release, qa_app 8/0
- **qa_net_policy:** 49 PASS, **6 FAIL** (F14-03, F14-05, F14-06, F14-07, F14-09, F14-10).

## 3. F-14 links and reparse points: **FAIL (F-21)**
Thirteen network-targeted links were created on the Windows runner. Results:

| Check | Target | `bbf_path_is_local` | Following the link reaches the share |
|---|---|---|---|
| F14-01 | dir symlink → `\\localhost\C$\Windows` | FORBIDDEN (PASS) | n/a |
| F14-02 | → `\\?\UNC\localhost\C$\Windows` | FORBIDDEN (PASS) | n/a |
| **F14-03** | → `\\?\unc\localhost\C$\Windows` | **BBF_OK (FAIL)** | **yes** |
| F14-04 | → `\\?\GLOBALROOT\Device\Mup\…` | FORBIDDEN (PASS) | n/a |
| **F14-05** | → `\\?\globalroot\device\mup\…` | **BBF_OK (FAIL)** | **yes** |
| **F14-06** | → `\\?\Global\UNC\localhost\C$\Windows` | **BBF_OK (FAIL)** | **yes** |
| **F14-07** | → `\\?\global\unc\…` | **BBF_OK (FAIL)** | **yes** |
| F14-08 | junction (crafted mount point) → `\??\UNC\…` | FORBIDDEN (PASS) | n/a |
| **F14-09** | junction → `\??\unc\…` | **BBF_OK (FAIL)** | no (not followed on this host) |
| **F14-10** | junction → `\??\Global\UNC\…` | **BBF_OK (FAIL)** | no |
| F14-11 | file symlink → `\\localhost\C$\Windows\win.ini` | FORBIDDEN (PASS) | n/a |
| F14-12..14 | relative chain to UNC; loop; 18 links (> depth 16) | FORBIDDEN (PASS) | n/a |
| F14-15, F14-16 | local chain; junction to a local dir | BBF_OK (PASS, no false positive) | n/a |
| F14-17, F14-18 | symlink / junction → mapped `Z:\` | FORBIDDEN (PASS) | n/a |

**Root cause** (`src/platform/bbf_fs.c` `local_walk_w`):
- Network prefixes are matched with case-sensitive `wcsncmp` (`\??\UNC\`, `\??\GLOBALROOT`, `\Device\`), while object-manager names are case-insensitive.
- `\??\Global\…` (an alias of `\GLOBAL??\`) is not recognised.
- After failing those checks, the code strips `\??\` and treats the remainder (`unc\localhost\…`, `Global\UNC\…`) as a **relative path under the current directory**, which is local and mostly non-existent, so the walk returns BBF_OK. The contract text (`bbf_platform.h`: "links to UNC shares or devices … give BBF_E_FORBIDDEN") is contradicted.

**Required fix:** use an allow-list instead of a deny-list. After `\??\` (or `\\?\`), accept only `X:\…` (drive letter) and `Volume{GUID}\…` (case-insensitive), and resolve and classify those as today. Every other NT form gives FORBIDDEN: `UNC`, `Global`, `GLOBALROOT`, `pipe`, devices, anything unknown, in any case. Never reinterpret an NT path as relative.

**Accepted parts of F-14:**
- The reparse parser is byte-wise and bounds-checked: `len ≥ 8`, `8+data_len ≤ len`, header within data, even offset and length, non-empty, `path_at+off+len ≤ 8+data_len`, embedded NUL refused.
- Ownership is copy-out: the raw buffer is freed before any use, and the A2-r2 use-after-free is fixed; A's regressions poison and free the buffer.
- Unsupported tags fail closed, depth is ≤ 16, and frees are correct on every path.
- No leaks or UB under ASan/UBSan on Linux. The parser regressions run on Windows (`reparse_parse=checked`).

Note (P2, owner/D/C): unsupported tags fail closed, including OneDrive/cloud placeholders and WOF-compressed files. That is safe, but user media inside OneDrive-backed folders will be refused (F-22, product decision, not an A2 blocker).

## 4. F-13, F-15, F-16, F-17: **RESOLVED**
- **F-15:** the whole range is validated before evaluation. NULL, `""`, whitespace-only, `||`, `a ||`, `|| a`, `a || || b`, `>= 1`, `=1`, `1.x`, `^v1`, `^01`, tabs and hyphen ranges are all invalid and match nothing (VS-11). A 400,000-case random range/version fuzz under ASan+UBSan found no invalid range that matched and no non-canonical version that matched.
- **F-17:** one pre-release rule for every operator:
  - `~1.2.3`, `>=1.2.3 <1.3.0` and `*` exclude `1.2.4-rc.1`; `>=1.2.4-rc.0 <1.3.0` admits it.
  - `^2.0.0-alpha` admits `2.0.0-beta` but not `2.0.1-beta` (VS-12).
  - Partial caret/tilde bounds behave as documented (VS-15).
- **F-13:** `bbf_version_package_valid` (no build metadata) and `bbf_version_identical` (byte-exact on package-valid versions only). `cmp("1.2.3+a","1.2.3+b")==0` is documented as non-identity (VS-16/17).
  - P3 notes: range operands may carry build metadata (`=1.2.3+b` matches `1.2.3`; it is ignored), and there is no documented maximum range length (very long ranges are refused, fail-closed).
- **F-16:** no fixed buffer; the true total is returned (JL-11: 1100 live gives 1100); one critical section; overflow guard. JL-12 (two concurrent readers while 1100 jobs drain) and JL-13 (a snapshot outlives its pool) PASS on Windows and under ASan.

## 5. CR-001 r3 contract (F-18, F-19)
- **Headers:** no layout, status or ABI change. v1.0.0 symbols are preserved; 4 functions added in r3 (`bbf_version_package_valid`, `bbf_version_identical`, `bbf_version_range_valid`, `bbf_path_is_local`). All self-contained under C99 and C++11 with `-Werror`.
- **F-18.1:** JSON shapes are stated for every `*_json`, including the v1.0.0 outbox list (`"op"` key), with unknown keys ignored and absent values null. **Accepted.**
- **F-18.2:** asset register and relink paths must pass `bbf_path_is_local`, re-checked before each open. **Accepted.** Its protection depends on fixing F-21.
- **F-18.3:** cross-process restore and downgrade exclusion via an OS file lock (LockFileEx), BUSY without waiting, crash-released. **Accepted.** E test `qa_storage_mp` (MP-01..07) is ready and reports **pending implementation acceptance** until C implements it (no implementation exists at `aed0c78`).
- **F-18.4:** exact pin identity. **Accepted.**
- **F-18.5:** documented P3 limit. **Accepted.**
- **F-19:** `fell_back` 0/1/2. **Accepted.** Compatibility:
  - Callers testing `!= 0` keep compiling.
  - **B's shell** shows a warning banner for any non-zero value (`src/ui/bb_shell_settings.c:187` on `phase02/native-ui`), so under r3 it would warn on every first run. B must warn only for 2.
  - C's implementation and tests (`tests/storage/test_storage_settings.c:126,134`) still use the v1.0.0 values.
- **E-REQ-A2-02 (done, PR #19):** SET-02 first run → 1, SET-06 stored → 0, SET-09 corrupt → 2, SET-11 save after recovery → 0, SET-12 file without appearance → 1.
  - R4 with C `aed0c78`, Windows: SET-02 got 0 and SET-09 got 1 (C not yet aligned to r3). Linux also reports SET-12 got 0. These are downstream C conditions.

## 6. Crypto configurations (E-REQ-A2-01): **PASS**
- Real builds: qa_crypto 26/0 PASS, every RFC 8032 vector mandatory. CI requires `unavailable_by_config=0 verdict=PASS`.
- Stubs: qa_crypto runs (no exclusion): 17 PASS (including exact NOT_IMPLEMENTED) plus 1 UNAVAILABLE-BY-CONFIG, reported as CTest **Skipped**, never Passed. The CI gate requires that exact line, and `ed25519=unavailable (NOT RUN …)` is printed.

## 7. D-01..D-08 dispositions
None blocks A2 itself:
- D-01, D-05, D-07: deferred to CR-002.
- D-02: link policy part resolved, streaming API deferred.
- D-03: contract resolved, implementation C.
- D-04: resolved, **but its effectiveness depends on F-21**.
- D-06: resolved.
- D-08: BLOCKED/NOT RUN, not waived.

The only A2-relevant dependency is F-21, through D-04 and F-18.2. Every D item stays a D1/CR-002 acceptance condition.

## 8. Verdict and conditions
**A2-NO-GO on `9e0dfdb`.** A2-GO on a new head requires:
1. **F-21 fixed** (allow-list, case-insensitive, no relative reinterpretation of NT paths), with A regressions for the lower-case and `Global` variants.
2. Windows dispatch with **heavy=true** on the exact new head with `tests/acceptance` from PR #19 (`92ff7f8`): qa_net_policy **clean PASS (F14-01..18)** in release, debug-asserts and stubs; all other A suites as in section 2; heavy PASS.
3. Non-doc delta from `9e0dfdb` limited to the F-21 fix and its tests.

**Downstream acceptance conditions (separate milestones, not A2 blockers, not waived):**
- **C (storage):**
  - adopt the `bbf_` storage-extension names in real and stub configurations;
  - align `fell_back` to 0/1/2 (SET-02, SET-09, SET-12);
  - implement the cross-process lock so qa_storage_mp MP-01..07 PASS on Windows;
  - check asset paths with `bbf_path_is_local` before every open.
  - F-20 is RESOLVED: all C storage tests pass on Windows in R4.
- **B (UI):**
  - recovery banner only for `fell_back == 2`;
  - the CUI UIA/IME requirements from `A2_REVIEW.md` section 9.
- **D (packages):**
  - identity via `bbf_version_package_valid`/`bbf_version_identical` (replace the `bbf_version_cmp`-based checks in `pkg_install.c`);
  - ranges via `bbf_version_range_valid`;
  - `bbf_path_is_local` before extract/install opens;
  - D-01..D-08 as dispositioned;
  - F-04.
- **Owner:** F-22 (cloud-placeholder refusal UX).
