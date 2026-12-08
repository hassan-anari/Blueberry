# A2 + PH02-CR-001 (contract v1.1.0) independent review: PR #17

**Verdict: `[PH02][E-QA][BLOCKED] A2-NO-GO`** on `phase02/core@5fe18f3e03e0badec4e039919745746ae5572d04`.
Reviewer: E-QA. Date: 2026-12-08. No production code was changed, nothing was merged, main is unchanged (`dc5f729`), and no Phase 03 work was started.

The candidate fails 2 mandatory E checks against its own v1.1.0 header text, on Windows and Linux in every configuration:
- **F-15 (P1):** a constraint with an empty `||` alternative matches every version (fail-open).
- **F-16 (P2):** `bbf_jobs_list` under-reports its total above 1024 live jobs.

The rest of A2 is sound. Both fixes are small. GO conditions are listed in section 8.

## 1. Inputs and reproducible review commits
| Item | SHA |
|---|---|
| Candidate (PR #17 head, verified remote) | `5fe18f3e03e0badec4e039919745746ae5572d04`, one commit on integration `298c0892ebaa0f1dd406a1f66590dd8502a4f759` |
| QA branch | Synced by normal merge `23a3651` (parents `9db2c99`, `298c089`). Suite commit `b14d6915`; PR #18 (Draft) |
| **R1** (review only, on no branch) | `5a8232447d09ec27ebd475eaa01f8672ecef71c9` = candidate tree + `tests/acceptance` @ `b14d691`. Tree `7c152e3d`, parents [`5fe18f3`, `b14d691`] |
| **R2** (storage reproduction) | `e7a3606d90d7c639450520184570e2fc4a5b1974` = R1 + `phase02/storage@a425f98` (clean merge, 26 files). Parents [`5fe18f3`, `a425f98`, `b14d691`] |
| Windows runs | R1: **47974752209** (dispatch on `phase02/core`, heavy=true). R2: **47974756342** (heavy=false). A's own run 47971949747 was also inspected |

QA head after this review: `b14d691` plus one commit that adds the v1.0.0-tree guard for F09-01..03 (no effect on v1.1.0 trees; found on integration push run 47974644448) and these documents.

## 2. Previous merges (verified)
- **A1 merge** `f7d700e` = parents [`8678d12`, `e3de6c7`]. Tree vs `e3de6c7` differs in docs only; `include/`, `src/`, `cmake/` are identical to the reviewed A1 head. Heavy run **47968565188**: `source_sha=f7d700ed…` in both configs, CTest 17/17 plus soak 300 cycles.
- **QA merge** `389e203` = parents [`f7d700e`, `9db2c99`]. `tests/acceptance` is identical to `9db2c99`; nothing outside E paths changed. Heavy run **47969125258**: `source_sha=389e203e…` in both configs, CTest 29/29 plus soak.
- `298c089` is owner docs only (DEC-005/007/008/009/018). DEC-018 records P0 partial and deferred dispositions as scheduling, **not waivers**; E keeps it that way.

## 3. Executed results
Windows uses A's workflow at the candidate (locked toolchain, `Z:` mapped with `net use`). Linux is a host-only run (gcc 14.2, aarch64) and is not a Windows pass.

| Run | Config | Tests | Passed | Failed | Skipped | Not run |
|---|---|---|---|---|---|---|
| R1 Win 47974752209 | release | 31 | 24 | **2** (qa_jobs_list, qa_version) | 5 (qa_net_policy OPEN F09-04; storage, settings, packages, ui BLOCKED) | heavy (step skipped after test failure) |
| R1 Win | debug-asserts | 31 | 24 | **2** (same) | 5 | heavy |
| R1 Win | stubs | 29 | 22 | **2** (same) | 5 | qa_crypto (excluded by A's workflow, E-REQ-A2-01), heavy |
| R1 Linux | dbg / rel | 31 | 24 | **2** | 5 | none (heavy 1/1 PASS) |
| R1 Linux | stub | 30 | 21 | **2** | 7 (adds qa_crypto UNAVAILABLE-BY-CONFIG) | none |
| R2 Win 47974756342 | release / debug-asserts | 37 | 27 | **7** (C: test_storage_migrate/outbox/faults/measure; E: qa_jobs_list, qa_version, qa_settings SET-02) | 3 | heavy (dispatch heavy=false) |
| R2 Linux | dbg | 37 | 32 | 3 (qa_jobs_list, qa_version, qa_settings) | 2 | none |

Per suite on the candidate (Windows, both real configs):
- **PASS:** qa_abi 49/0/0/0 (F-08 VER-02b now PASS), qa_crypto 26/0, qa_platform 30/0, qa_jobs 16/0, qa_host 28/0, qa_dll 15/0 in debug and 14/0 in release (the thread-affinity check needs asserts), qa_app 8/0.
  - qa_dll retention: threads 6→6, handles 58→58, modules 9→9, private +0 B.
- **qa_net_policy:** 37 PASS and 1 OPEN. All F-09 checks pass with `Z:`.
- **qa_jobs_list:** 10 PASS, **1 FAIL (JL-11)**.
- **qa_version:** 10 PASS, **1 FAIL (VS-10)**, 2 OPEN (VS-11, VS-12).

A's heavy soak on the exact candidate (47971949747) passed: 300 cycles, threads 6→6, handles 58→58.

## 4. Contract v1.1.0
- **Headers:** diff = CR-001 items 1–6 only. 175 v1.0.0 `BBF_API` functions are all preserved with unchanged prototypes (only comments changed); 33 were added (`bbf_jobs_list` + 32 storage-ext). Every header is self-contained under C99 and C++11 with `-Wall -Wextra -pedantic -Werror`.
- **ABI:** layouts unchanged (`test_abi_layout` on Windows, E qa_abi ABI-05..08). Status values, module ABI 1 and core API 1 are unchanged.
- **Strict SemVer (item 4):** a corrective narrowing of v1.0.0 behaviour, as E requested in F-08. Accepted as a minor revision because no released or packaged consumer exists. Verified:
  - canonical validity
  - SemVer §11 precedence chain
  - overflow-free numeric pre-release
  - non-canonical spellings never equal (`cmp("01.2.3","1.2.3")≠0`)
  - total order
- **Defects and gaps found in item 4:**
  - **F-15 (P1, FAIL VS-10):** `bbf_version_satisfies("0.5.0", ">=1.0.0 ||")`, `"|| >=1.0.0"`, `"||"` and `">=1.0.0 || || <0.1.0"` all return 1. Any empty alternative matches every version. This contradicts the v1.1.0 header ("anything else fails closed") and would let D accept an incompatible dependency or update target. It is inherited from PR #9, but A rewrote this function in CR-001.
  - **F-13 (P1 for D1, contract text):** build metadata is ignored for precedence (correct per §10), so `1.2.3+a`, `1.2.3+b` and `1.2.3` compare equal. Package identity (pins, install dirs, manifests, catalogue, downgrade checks) must be the **exact canonical string**, or build metadata must be forbidden in package versions. `bbf_core.h`/`bbf_storage_ext.h` must say which, before D1.
  - **F-17 (P2, OPEN VS-11/VS-12):**
    - An empty or whitespace-only constraint matches everything, and this is undocumented.
    - Pre-release admission differs by operator: `~1.2.3` excludes `1.2.4-rc.1`, while `>=1.2.3 <1.3.0` admits it, and `>=1.2.3` admits `1.3.0-beta`.
    - Partial `~1` means `~1.0.0`, not npm `~1`.
    - D update eligibility depends on these rules, so the header must state them.
- **Job list (item 2):**
  - Verified: negotiation (ARG/INCOMPATIBLE), larger caller stride, order, states/results, cancel_requested, history bound 32 after handle release, and 1,920 jobs under 2 concurrent listing threads with every snapshot consistent (no duplicates, no DONE in the live part, terminated strings, ordered).
  - **F-16 (P2, FAIL JL-11):** `live[1024]` truncates silently. With `max_queued=2000` and 1100 live jobs, the returned total is 1024, but the contract says "total available". `max_queued` has no upper bound. Fix: count without the fixed array, or bound `max_queued` in the contract.
- **F-09 (item 6):** RESOLVED on Windows.
  - `Z:` mapped to `\\localhost\C$` is refused in every spelling (`Z:\`, `Z:/`, drive-relative `Z:x`, bare `Z:`, `Z:\..\..`, lower case).
  - A nonexistent drive letter fails closed; `C:` stays allowed.
  - **F-14 (P2, OPEN F09-04):** a path through a local directory **symlink to `\\localhost\C$`** is allowed (`BBF_OK`). The policy is lexical plus a drive classification and does not resolve reparse points. Junctions cannot target UNC. The contract text does not promise resolution, so this is not a FAIL. A must document the limit, or resolve reparse targets (`GetFinalPathNameByHandleW` / `FSCTL_GET_REPARSE_POINT` without following) for asset and package paths.
- **Version label (item 5, F-12):** `0.2.0-ph02.dev` RESOLVED.

## 5. Storage extension (`bbf_storage_ext.h`) review
The interface is sound: scope on every scoped call, exact acknowledgement, explicit unknown and conflict, fail-closed GC guard, verified restore, reversible-only downgrade with backup first, and test hooks excluded. Contract-only: no implementation exists yet, so nothing is executed. Requested changes (**F-18, P2**):
1. State the JSON shape of `*_json` results, including v1.0.0 `bbf_outbox_list_json`. The struct says `op_id` while C's JSON says `op`; this mismatch caused E's OUT-* test defect.
2. `bbf_asset_register` must also state the `bbf_net_url_policy` rule (the header says it only for relink).
3. `bbf_store_restore`: state behaviour while another **process** holds the workspace (the busy check covers this process only).
4. `bbf_pin_add`/`bbf_store_package_referenced`: identity is the exact canonical version string (F-13).
5. (P3) `bbf_ws_setting_get` has no error channel, so a failure cannot be told from the default.

## 6. Builds, dependencies, licences, CI
- **Configurations:** real (`BB_FETCH_DEPS=ON`) and `stubs` (`OFF`) are both in CI. `BUILD_CONFIG.txt` is recorded.
  - `test_stubs` is configuration-aware: it passes with C's real store merged (R2 Linux; Windows R2 `test_stubs` passed) and in stubs.
  - The stubs gate requires `ed25519=unavailable` and real=0 flags.
- **Dependencies:** `bbf_sqlite3` replaces `bb_dep_sqlite3` (alias kept) with C's PUBLIC options. Note that `SQLITE_ENABLE_FTS5` was dropped (any future search needs a CR). Downloads are SHA-256 + TLS verified.
- **F-10:** RESOLVED (record option). MSYS2 base list with SHA-256 per run (84 packages), installer pinned by setup-msys2, toolchain lock enforced.
- **F-11:** RESOLVED. `set +e; ctest | tee; rc=${PIPESTATUS[0]}`; failing tests are printed to the console, as these review runs show.
- **Licences:** the ZIP ships `licenses/` with Monocypher, SQLite, cJSON, miniz and `THIRD_PARTY_NOTICES.md`. B-staged licences (CUI, Inter, Vazirmatn, Lucide) are listed. (P3) The mingw-w64 runtime/CRT notice is not listed; add one line.
- **E-REQ-A2-01 (done in E paths, PR #18):** `qa_crypto` keys on the Monocypher target.
  - Real build: every RFC 8032 vector is mandatory, and NOT_IMPLEMENTED is a FAIL.
  - Stub build: Ed25519 must be exactly NOT_IMPLEMENTED, and the vectors are UNAVAILABLE-BY-CONFIG (a CTest skip; strict mode does not convert it).
  - Verified on Linux stub (17 PASS + 1 UNAVAILABLE) and real (26 PASS).
  - **A must remove `-E ^qa_crypto$` from the `stubs` matrix after PR #18 is integrated.**

## 7. Storage acceptance failures (C, reproduced: R2 Windows 47974756342, Linux R2, and integration `298c089` + `a425f98`)
| Check | Reproduced | Classification | Disposition |
|---|---|---|---|
| OUT-01, OUT-02, OUT-04, PER-02 | yes | **QA test defect**: E counted entries by key `"op_id"`, which `bbf_storage.h` does not specify (C emits `"op"`). Plus a contract gap (F-18.1) | Fixed in E paths. PASS on Linux and Windows (qa_storage 34/0) |
| OUT-03 | yes | **QA test defect**: the out buffer `op` was reused by a deliberately failing call; a cleared buffer made `strstr(j, "")` match | Fixed. PASS |
| SET-02 | yes | **Contract mismatch (ambiguous header)**. `bbf_settings.h`: "fills defaults when missing/corrupt and reports that through `*fell_back` (1)". C reports `fell_back=0` for a missing file ("first run is not a fallback"), which is defensible UX but contradicts the literal text | Not a QA defect, not changed. **F-19**: A clarifies first-run semantics in CR-001, then C or E aligns |
| C's own `test_storage_migrate/outbox/faults/measure` (Windows only) | new | C test/harness on Windows: crash-point child processes exit 2 instead of 77; follow-on assertions fail. Linux passes | **F-20** (C): investigate before C's Windows gate. Not attributed to A2 (Linux, same tree, passes) |

## 8. Verdict and GO conditions
**A2-NO-GO** on `5fe18f3`. A2-GO on a new head requires:
1. **F-15 fixed:** an empty alternative, and anything that is not a well-formed clause list, fails closed. State whether an empty or NULL constraint means "any" or is refused (VS-11), and document pre-release admission per operator (VS-12). E `qa_version` must pass with VS-10 PASS; VS-11/12 may stay OPEN only if the header states the rule.
2. **F-16 fixed:** `bbf_jobs_list` returns the true total for any `max_queued`, or the contract bounds `max_queued`. E JL-11 PASS.
3. **Contract text in CR-001:** F-13 version identity = exact canonical string (or no build metadata in package versions); F-18 items 1–4; F-19 settings first-run semantics; F-14 reparse limitation stated (or resolved).
4. **Windows dispatch with heavy=true** on the new exact head plus E's suite (`phase02/qa` at PR #18 head): every A-owned suite PASS in release and debug-asserts; stubs with `qa_crypto` included once PR #18 is integrated.
5. `include/bbf/**` unchanged apart from these fixes; v1.0.0 symbols and layouts preserved (E re-runs the symbol and ABI checks).

Integration order: PR #18 (E) is reviewed by A and integrated on owner instruction. A2 is integrated only after E GO on the fixed head. C and B adopt v1.1.0 only after that.

## 9. B REQ-4 CUI UIA/IME plan (BB-CUI-003/004/005): reviewed, not waived
The plan keeps TB-001/TB-002/G07 as P0 acceptance; E reports these as BLOCKED or NOT RUN until implemented. Additions E requires before it can pass them:
- **UIA:** Edit and multi-line controls need the **Text pattern** (`ITextProvider`/`ITextRangeProvider`) for Narrator caret, selection and reading; the Value pattern alone is insufficient. Also needed: correct reading order for RTL, `UIA_LiveRegionChangedEvent` for job-center and notification updates, and focus-changed events per fragment.
- **IME:** IMM32 composition is necessary but the plan must also cover:
  - TSF-only input methods (the current Windows IMEs run through TSF; test at least Microsoft Japanese/Chinese IME in TSF mode)
  - reconversion (`WM_IME_REQUEST`/`IMR_*`)
  - candidate and composition windows at per-monitor DPI
  - composition inside RTL Persian text
  - the Persian keyboard layout (no composition) and Persian Standard
- **Evidence E will require:** in-process UIA tree walk on every AVAILABLE route, an Accessibility Insights FastPass (or equivalent automated rule check) on CI, and manual Narrator plus a Persian keyboard and CJK IME session recorded on a provisional target (Windows 10 22H2 / Windows 11, DEC-008). High contrast and keyboard-only navigation are also required.
- Lucide: one icon version (0.468.0) shipped; E checks the 272-icon inventory when B delivers.

## 10. Finding register delta
| ID | Status |
|---|---|
| F-08 | RESOLVED for spelling identity (VER-02b PASS); follow-ups F-13, F-15, F-17 |
| F-09 | RESOLVED (Windows executed with mapped `Z:`) |
| F-10 / F-11 / F-12 | RESOLVED |
| F-13 | Version identity with build metadata: P1, contract text, before D1 |
| F-14 | Reparse (symlink-to-UNC) path-policy bypass: P2, OPEN |
| F-15 | Empty constraint alternative fails open: **P1, A2 blocker** |
| F-16 | `bbf_jobs_list` total truncated above 1024: **P2, A2 blocker (contract FAIL)** |
| F-17 | Empty-constraint and pre-release admission semantics undocumented: P2, OPEN |
| F-18 | Storage-ext contract gaps: P2 |
| F-19 | `bbf_settings` first-run `fell_back` semantics: P2, A/C |
| F-20 | C storage tests fail on Windows (crash-point child exit 2): C |
| F-04 | D, OPEN. F-01: owner recorded scheduling, not waiver (DEC-018) |
