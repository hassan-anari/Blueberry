# PH03-CR002-I01 — test evidence (author evidence only; NOT independent acceptance)

Status: see §0 (I01 continuation). Earlier checkpoint stop (2026-12-10 01:58 +0330) recorded in §1–§3. No case below is claimed as accepted. Platforms: W = Windows x64 MinGW UCRT64
(phase03-build.yml), L = Linux x64.

## 0. I01 continuation (2026-12-10 02:03–, this session) — author evidence, NOT independent acceptance

Remote head at start `ac643844eecad4f9e1be651ae2116718e6558f01` (verified). Code commits of this session (each pushed as
a fast-forward, remote tree compared with the local tree after every push): `4bfa0334220e728e0a98f474bcc339b3dbebcbec`,
`d7cfd438ee37f474c301dd285fd3487ec6a6ec0d` (plus `[skip ci]` part-commits `85097aa`, `3b74760` of the first, needed
only because one push request is size-limited). Final docs head: see the PR #64 body.

### 0.1 Recovery of the in-progress CI (runs on `b632563`, inspected before anything was dispatched; kept, not re-run)
| Run / job | Result | Finding | Disposition |
|---|---|---|---|
| 48420377283 / W stubs | success | — | — |
| 48420377283 / W release | **success** | first W release result for I01 | — |
| 48420377283 / W debug-asserts (job 148719878799) | **failure** 127/128 | `test_pkg_native_pkgreg_fx` ***Exception: SegFault 0.31 s; no output (stdout buffered) | OPEN — see 0.3 |
| 48420377153 / L gcc ASan+UBSan (job 148719888305) | **failure** 120/126 | 0 ASan memory errors, 0 UBSan errors; LeakSanitizer in test code of `test_storage_sync` and `test_pkg_native(_pkgreg_fx)` (cJSON root never freed, `t_contract`); `test_pkg_cr002_interop(_pkgreg_fx)` 125 failures because the instrumented runtime fixtures import `libasan.so.8`, correctly refused as an undeclared system import; `qa_dll` DLL-13 private bytes +4.4 MB over 150 cycles (handles/threads/modules flat) | fixed in `4bfa033` (CONTRACT_DELTA §12.9) |
Logs of both jobs were retrieved through the Actions API (job logs) and are summarised here; the runs stay in GitHub.

### 0.2 CI on this session's commits
| Commit | Run | Job | Result | Evidence |
|---|---|---|---|---|
| `4bfa033` | 48425317794 | contracts-v1 | success | |
| `4bfa033` | 48425317742 | W stubs 148737234472 | success | |
| `4bfa033` | 48425317742 | W release 148737234571 | **success, 128/128, skipped=0** | artifact `blueberry-ph03-win64-4bfa0334220e` id 16342754477, zip SHA-256 `bea5800798c44270088d719e7f039ad25624ef23eafe6d889dc9306dd0655e33`; `interop_abi=checked platform=windows … trust_gate_v1_5=112`; `jcs_parity=120/120 echo_parity=44/44`; `cr002_tmp02=checked platform=windows`; N12-C `ok=95 busy=217 bad=0` → `qa_e03_n12` 89/0 PASS; `qa_e03_n13` 126/0 PASS |
| `4bfa033` | 48425317742 | W debug-asserts 148737234115 | **failure 127/128** | same `test_pkg_native_pkgreg_fx` SegFault (0.31 s); evidence artifact id 16345248359 (zip SHA-256 `61fea533863f7c692af1370055e7d5914839199b3e19f0405f1c7424cd4f5ae7`); the first crash-trace attempt under cdb did not fault |
| `4bfa033` | 48425317599 | L gcc ASan+UBSan 148737234073 | **success** | sanitizers fatal, leak detection on; markers incl. jcs/echo parity and `val_fuzz=100000` |
| `d7cfd43` | 48428259244 | contracts-v1 | success | |
| `d7cfd43` | 48428259199 | W stubs 148747621370 | success | |
| `d7cfd43` | 48428259199 | W release 148747621390 | **failure 129/130** | `test_pkg_native_pkgreg_fx` 0xC0000005 (0.23 s); every other suite passed incl. `cr002_echo_e2e=checked`, `engine_imports=clean` (both test engines) / `flagged … LoadLibraryExW` (self-test), N12-C `ok=82 bad=0` |
| `d7cfd43` | 48428259199 | W debug-asserts 148747621013 | **failure 129/130** | same test (0.25 s); N12-C `ok=77 bad=0` |
| `d7cfd43` | 48428259206 | L gcc ASan+UBSan 148747621103 | **success** | |
| **`3b77cfb`** | 48430554554 | contracts-v1 148755698806 | **success** | |
| **`3b77cfb`** | 48430554539 | W release 148755699014 | **success 130/130, skipped=0** | artifact `blueberry-ph03-win64-3b77cfba37d2` id 16347384785, zip SHA-256 `cdd5739664417473e633be538f039ddb215e270fec1fd83cfea76c436dc1fa6b`; `test_pkg_native_pkgreg_fx` Passed; N12-C `ok=80 busy=230 bad=0`; `qa_e03_n13` 126/0; ABI/JCS/echo/VAL-07/TMP-09 markers present |
| **`3b77cfb`** | 48430554539 | W debug-asserts 148755698530 | **success 130/130, skipped=0** | evidence artifact id 16348160066, zip SHA-256 `5a3c1934f78e90bd759641b9f051f1638a948b49af965cd1ccff5579ca7ab730`; N12-C `ok=117 busy=206 bad=0`; `qa_e03_n13` 126/0 |
| **`3b77cfb`** | 48430554539 | W stubs 148755699033 | **success 63/63, skipped=8** | skips are the E suites UNAVAILABLE-BY-CONFIG in a stub build (qa_crypto, qa_storage, qa_settings, qa_packages, qa_ui, qa_storage_mp, qa_registry_real, qa_g3), as gated by the workflow; artifact id 16347059046, SHA-256 `49a441b5e8e56a6e9abafe0e2d542c9a350dccdaf869f67e231a7af0a8991930` |
| **`3b77cfb`** | 48430554673 | L gcc ASan+UBSan 148755699356 | **success** (127/128 + 1 classified) | `qa_dll` DLL-13 SANITIZER-ENVIRONMENT (sole failing check, classified by the workflow rule of CONTRACT_DELTA §12.9 — **not a pass**); 0 ASan/UBSan/LSan findings otherwise; N12-C `ok=1 busy=125 refused=538 bad=0` (passed, marginal); `qa_e03_n13` 102/0; artifact `cr002-linux-sanitizers-1` id 16346813353, SHA-256 `a6a3f4c41df342d5b52cbe3a310c7e91274a72ed93e20b80f5b56f029bac3cb0` |

**Final tested executable SHA: `3b77cfba37d236c4055ce865f5cb4facef78556a`** — every configuration green (W release /
debug-asserts / stubs, L gcc ASan+UBSan with the one classified DLL-13, contracts-v1). Local guards on the same content:
`validate.py --native-abi` 3942 passed / 0 failed (13 checks), `gen_schema_parity.py --check` current,
`gen_jcs_vectors.py --check` current, `server/scripts/contract_delta.py 001b5419…` OK (20 pinned files, no contract file
changed in this session). server-ci was not triggered by these pushes (no server/ or contracts/ path changed); its
last run is `f8abf9a` 48419558141 success.

### 0.3 Resolved: Windows `test_pkg_native_pkgreg_fx` 0xC0000005 (green on `3b77cfb` in all W configurations)
Deterministic in both debug-asserts runs (0.31 s, the same duration as the passing non-fixture variant, i.e. at or near
the end of the suite); release and stubs pass the same source; Linux (zig/clang Debug with asserts + fault injection, and
gcc ASan/UBSan) passes it repeatedly with no sanitizer finding. The suite is the N-12 owner/loader suite with the
TEST-ONLY fixture registry. `d7cfd43` adds plain re-runs and a cdb run without the debug heap (`-hd`) with event
commands on access violation / heap corruption / stack overflow to the failure branch of the Tests step (diagnostics
only; the verdict is unchanged). Root cause: **found and fixed after `d7cfd43`.** The diagnostics showed the crash is intermittent, not configuration-specific
(release: plain re-runs exit 0, 0, then 0xC0000005 with no stdout; it passed in release on `4bfa033`). Reading the owner
code: `c714f85` changed `enter_mode()`'s second argument from a wait *flag* to a wait *bound in ms* (0 never, −1 unbounded,
>0 at most that long) for the 1.5.0 bounded service waits, but left the literal `1` in `pkg_owner_close()` and in the test
hook `bbf_pkg__test_hold_owner()`. `bbf_pkg_close()` therefore waited **at most 1 ms** for the current owner and could
retire and free a manager that another thread still owned — exactly `test_pkg_native`'s "close while a job waits" case
(N-12 single-owner), a real use-after-free window in product code, not only in the test. Fix: both call sites pass −1
(unbounded, the pre-1.5 meaning). This is an I01 regression of an N-12 guarantee and is recorded for E's N-12
re-acceptance. Linux could not show it because the window needs the closing thread to be descheduled for > 1 ms between
taking its deadline and its first owner check (Windows 15.6 ms quantum).

### 0.4 N-12 / registry under parallel load (investigated, not accepted from isolated success)
- `qa_e03_n12` N12-C asserts safety (`bad == 0`: only 1.0.0's descriptor ever loads, echo always correct) **and** a
  liveness condition `ok > 0` (the main thread, which never waits for the package-manager owner, wins at least one
  load in 4 s against a worker that holds the owner almost continuously).
- Windows release (authoritative): `ok=95 busy=217 refused=1 bad=0` — PASS.
- Linux 2-vCPU sandbox, same binary sequence alternated with the unmodified base `53c92ec` (zig/clang Debug), 5 + 3/4
  runs each: **safety held in every run (bad=0, ready_while_other_active=0)**; the liveness check failed (ok=0) in 4 of
  8 branch runs and 1 of 9 base runs (branch ok 0–3, base ok 0–4); after the close fix (`3b77cfb` content) 2 of 5
  (ok 0,1,0,2,1) — 6 of 13 branch runs overall. So the failure mode exists on the base, and the
  branch makes it more likely on a starved 2-core machine — consistent with a longer main-thread load path between
  owner acquisitions (mapping audit snapshots, 1.5.0 gate). Not a correctness defect; the criterion is E's, and it is
  not changed here. Recorded for E's N-12 re-acceptance (mandatory later gate).
- Full local CTest `-j2` on `4bfa033` content: 125/126, the one failure `test_ui_overlay` Timeout (sandbox UI, also on
  the base); `qa_e03_n12_validation` and `qa_registry_real` passed in that run. Sandbox UI timeouts are never counted
  as Windows evidence.

### 0.5 New coverage added in this session
| Case | Where | Result |
|---|---|---|
| VAL-03 (transcript digest, template pin, scene revision, output handle, job_id, model-pin provenance) | `bbf_host_echo.c`; `test_interop_validate` echo parity 44/44 (30 rejections) vs Python reference; end to end through the host: `render_preview` handle mismatch → `BBF_E_FORMAT` + quarantine → idle unload → reload (`cr002_echo_e2e=checked`) | PASS on W (release) and L (ASan, local) for `4bfa033`; e2e from `d7cfd43` |
| JCS digest (host) | `test_interop_validate` jcs_parity 120/120 | PASS W/L |
| VAL-07 | 10^5 malformed inputs (byte flips, truncation, invalid/truncated UTF-8, duplicated bytes) + depth bomb + 2^53 | PASS W/L (`val_fuzz=100000`) |
| TMP-09 | `tools/ci/check_engine_imports.py` (PE import directory / ELF undefined dynsyms, no external tool); `test_engine_imports` (test engines clean) + `test_engine_imports_selftest` (suite exe flagged) | PASS L local; PE parser checked on cross-built DLLs (clean / `LoadLibraryExW` flagged); W from `d7cfd43` |

## 1. Local Linux evidence (sandbox, zig cc 0.17.1 = clang, `-DBB_FETCH_DEPS=ON`, Debug, `BB_WERROR=OFF`)
Not CI, not gcc, no sanitizers. Source = working tree of the commits listed (final local run on `b632563` content).

| Suite | Result | Covers |
|---|---|---|
| `test_interop_abi` | **PASS 43/43**, executed: media_v1 64, media_v1_1 72, host_api_v1 56, host_api 72, services_v1 96, trust_gate v1/v1.4/v1.5 32/56/112, asset_ref 56, asset_info 48, asset_view 96, runtime_info 40, engine_call 56; frozen prefix equal to `contracts/v1/native/bbf_interop_v1.h` | ABI-01/02/03 (L only) |
| `test_interop_validate` | **PASS**: `schema_parity=532/532 regex_parity=59/59 val_fuzz=4004` (+ depth bomb, 2^53 integer, unknown schema) | VAL parity with the reference model (jsonschema 4.23.0 + Python re); VAL-07 (reduced: 4 004 cases, not 10^5) |
| `tools/contracts/validate.py --native-abi` | **3942 passed, 0 failed, 13 checks** (unpinned venv of the same versions; the hash-pinned lock has no wheel for the sandbox) | FIX-01 + new fixtures |
| `gen_schema_parity.py` | vectors generated from the current contract (CI runs `--check`) | — |
| `test_pkg_cr002_interop` / `_pkgreg_fx` | **PASS 579/0** (interop backend, final run); `_pkgreg_fx` PASS 166/0 on the previous revision (not re-run after the last additions) | install, assets, runtime, dispatch, lifecycle, recovery, ABI-06 manifest rule, CAN-04/05, TMP-05, LC-05 (50 cycles) — markers `cr002_*=checked` |
| full CTest (`-j8`, heavy excluded), revision `a9e8696` content | 118/126 passed; failures: 6 UI tests **Timeout** (sandbox: also time out on the unmodified base `53c92ec`), `qa_e03_n12_validation` and `qa_registry_real` failed under `-j8` load and **PASS when re-run alone** (N12-C stress is timing-marginal on the base too: ok=1 of ~880 attempts) | FIX-02 (local only) |

## 2. CI runs (latest known state at stop; no run was waited for after the stop instruction)
| Commit | Run | Workflow | State | Note |
|---|---|---|---|---|
| `a9e8696` | 48418078035 | phase03-build (W release / debug-asserts / stubs) | **failure** | build: ninja "multiple rules generate test-runtimes/lib/libbbtestrt_a.dll.a" (conflict fixture import library) — fixed in `ce3b005` |
| `a9e8696` | 48418078414 | phase03-cr002-linux (gcc ASan+UBSan) | **failure** | gcc `-Werror=format-truncation` in the test engine; build failure was masked by `tee` (no pipefail) so CTest ran on a partial tree (0/126) — both fixed in `ce3b005` |
| `a9e8696` | 48418088127 | server-ci (PR) | **failure** | contract pin guard: I01 contract files not pinned — re-pinned in `ce3b005` (OD-1) |
| `a9e8696` | 48418078053 / 48418088187 | contracts-v1 (push / PR) | success | |
| `ce3b005` | 48418729337 | phase03-build | cancelled (superseded) | **stubs job: success** (full CTest incl. new interop markers); debug-asserts had passed Build before cancellation |
| `ce3b005` | 48418729532 | phase03-cr002-linux | **failure** | link: `floor` needs libm in `bbf_jschema.c` — fixed in `f8abf9a` |
| `ce3b005` | 48418729655 | contracts-v1 | success | |
| `f8abf9a` | 48419558141 | server-ci (workflow_dispatch) | **success** | contract pin guard + server suites |
| `f8abf9a` | 48419536540 / 48419536352 | phase03-build / phase03-cr002-linux | cancelled (superseded by `b632563`) | |
| `f8abf9a` | 48419536391 | contracts-v1 | success | |
| `b632563` | **48420377283** | phase03-build | **in_progress at stop** | the authoritative Windows result for the final code |
| `b632563` | **48420377153** | phase03-cr002-linux | **in_progress at stop** | the authoritative sanitizer result for the final code |
| `b632563` | 48420377072 | contracts-v1 | success | |

Failed-run evidence is kept: the runs above are not re-run or deleted; their logs stay in GitHub Actions.

## 3. Acceptance-matrix mapping (author view; E decides)
| Group | Author status |
|---|---|
| ABI-01/02/03 | PASS on L (executed) and **on W** (release run 48425317742, `4bfa033`: identical sizes, trust gate v1.5 = 112) |
| ABI-04 (frozen v1 module under 1.5 host) | existing test_pkg_host_cr / N-12 suites pass on L |
| ABI-05 / ABI-07 / REC-06 (old gate → no services) | PASS on L (`cr002_recovery`) |
| ABI-06 | manifest side PASS on L; host-side `cancel` use NOT RUN (no media engine; adoption task) |
| VAL-01/02/04/05 | PASS on L and W (director@1 via the test engine) |
| VAL-03 | **implemented** (CONTRACT_DELTA §12.8): echo/identity rules for every operation, parity 44/44 with the reference rules on all 13 fixture pairs + mutations (W + L); end to end through the host for render_preview (`d7cfd43`). Compose/transcribe/export_shot_list are exercised at rule level only (no subtitle/asr test engine in I01) |
| VAL-06 | gates implemented for asr model_pin, subtitle semantic, preview warnings (all CONTRACT_DELTA §8.3 gated members); exercised for the director preview gate only — **PARTIAL**: no subtitle/asr test engine, so the asr/subtitle gates are not driven end to end (adoption tasks or a later test engine) |
| VAL-07 | **PASS** W/L: 10^5 malformed cases + depth bomb + 2^53 integers |
| VAL-08 | amended by Amendment A: first violation quarantines; PASS on L (5 invalid-result modes) |
| CAN-01/03 | PASS on L (caller cancel; host-armed deadline → TIMEOUT) |
| CAN-02 | NOT RUN (media adoption) |
| CAN-04/05 | PASS on L (main thread 0.0 ms BUSY; job thread 2.00 s then BUSY) |
| CAN-06 | **PARTIAL**: services refuse after the generation ended (STATE) and without a v1.5 gate; per-call/per-thread binding not enforced |
| ID-01..05, ID-09 (mechanism) | PASS on L; ID-06/07/08 engine-specific → adoption tasks |
| ID-10 | **limitation**: a module holding another module's real `module_ctx` pointer is not distinguishable in-process (Amendment C: not a sandbox) |
| TMP-01, 05, 07, 08, 11 | PASS on L |
| TMP-02 | Windows-only check written, **W pending**; L not applicable |
| TMP-09 | **implemented** (`check_engine_imports.py` + CTest pair); L PASS, W from `d7cfd43` |
| TMP-03 (swap race harness), TMP-06 (impostor search paths) | NOT RUN (mechanism present: held handles + mapping audit + System32-only search; no harness written in I01) |
| TMP-10 (production trust) | not re-tested for leases (existing production/F-04 tests extended with the new test capability string) |
| LC-01, 02, 04, 05 (mechanism) | PASS on L; LC-03 (threaded runtime), LC-06, LC-07 NOT RUN |
| REC-01 | PARTIAL (reopen, not a process kill); REC-02/03/05 NOT RUN; REC-04 existing suites |
| DIST | unchanged Core-only distribution not re-checked beyond the existing CI import/artifact steps (pending W) |
