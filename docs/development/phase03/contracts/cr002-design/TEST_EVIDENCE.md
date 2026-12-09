# PH03-CR002-I01 — test evidence (author evidence only; NOT independent acceptance)

Status at checkpoint stop (owner instruction 2026-12-10 01:58 +0330): **IN PROGRESS — implementation checkpoint, not
verified on Windows/sanitizer CI.** No case below is claimed as accepted. Platforms: W = Windows x64 MinGW UCRT64
(phase03-build.yml), L = Linux x64.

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
| ABI-01/02/03 | PASS on L (executed); **W pending** (run 48420377283; stubs passed on `ce3b005`) |
| ABI-04 (frozen v1 module under 1.5 host) | existing test_pkg_host_cr / N-12 suites pass on L |
| ABI-05 / ABI-07 / REC-06 (old gate → no services) | PASS on L (`cr002_recovery`) |
| ABI-06 | manifest side PASS on L; host-side `cancel` use NOT RUN (no media engine; adoption task) |
| VAL-01/02/03/04/05 | PASS on L for director@1 validate_scene via the test engine; op-specific echo (transcript sha, template pin, scene revision) **not implemented** beyond request_id/capability/operation/status + schema |
| VAL-06 | gates implemented for asr model_pin, subtitle semantic, preview warnings; fuzz over all features NOT RUN |
| VAL-07 | PARTIAL (4 004 cases, not 10^5) |
| VAL-08 | amended by Amendment A: first violation quarantines; PASS on L (5 invalid-result modes) |
| CAN-01/03 | PASS on L (caller cancel; host-armed deadline → TIMEOUT) |
| CAN-02 | NOT RUN (media adoption) |
| CAN-04/05 | PASS on L (main thread 0.0 ms BUSY; job thread 2.00 s then BUSY) |
| CAN-06 | **PARTIAL**: services refuse after the generation ended (STATE) and without a v1.5 gate; per-call/per-thread binding not enforced |
| ID-01..05, ID-09 (mechanism) | PASS on L; ID-06/07/08 engine-specific → adoption tasks |
| ID-10 | **limitation**: a module holding another module's real `module_ctx` pointer is not distinguishable in-process (Amendment C: not a sandbox) |
| TMP-01, 05, 07, 08, 11 | PASS on L |
| TMP-02 | Windows-only check written, **W pending**; L not applicable |
| TMP-03 (swap race harness), TMP-06 (impostor search paths), TMP-09 (engine static import check) | NOT RUN |
| TMP-10 (production trust) | not re-tested for leases (existing production/F-04 tests extended with the new test capability string) |
| LC-01, 02, 04, 05 (mechanism) | PASS on L; LC-03 (threaded runtime), LC-06, LC-07 NOT RUN |
| REC-01 | PARTIAL (reopen, not a process kill); REC-02/03/05 NOT RUN; REC-04 existing suites |
| DIST | unchanged Core-only distribution not re-checked beyond the existing CI import/artifact steps (pending W) |
