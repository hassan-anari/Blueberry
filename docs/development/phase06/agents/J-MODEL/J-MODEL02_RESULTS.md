# PH06-J-MODEL02 — bounded runtime and performance closure: results

Criteria: `J-MODEL02_CRITERIA.md` (committed at `3a87938` before any J-MODEL02 run; amended only to name the packaged
static DLL `bb_onnxruntime_mt.dll`). Optional model stays **unavailable**; Rules stays default. No weights uploaded or
committed; no merge, signing, activation or deployment. PR #51 and shared native contracts untouched.

## Runs and identities
| Item | Value |
|---|---|
| Static-CRT run 1 | [48581093626](https://github.com/hassan-anari/Blueberry/actions/runs/48581093626), head `48551bf7` — build PASS, closure PASS, admission FAIL (harness defect: delay import `SHELL32.dll` not counted as a system import; no trust bypass), official baseline evals exited 16 (placeholder Authenticode records). Superseded by run 2; not used for any verdict except provenance. |
| Static-CRT run 2 (recorded) | [48593536597](https://github.com/hassan-anari/Blueberry/actions/runs/48593536597), head `0e4746dcf3fef266fe133c590fef5412e27f7dd9`, conclusion success; artefact `semantic-model-ortstatic` zip SHA-256 `92886c78bf9b02fb2880fbd6a4b083076e1c87b69120c5153f2f78afe1aa9119` |
| Machine (run 2) | Windows Server 2025 10.0.26100, AMD EPYC 7763 (`amd-zen3-milan`, F2 family A), 2 cores / 4 logical |
| Static ORT source | tag `v1.32.0`, commit `fab30a46491a40f5e4c968b80e8a59acbbb91b53`, `cmake/deps.txt` SHA-256 `55d7f2e164b3df46db354d945c028993e301c3dc73b8b8c53b9eae8fd0c129cf` |
| Toolchain | VS 18.12.12412.261 (generator "Visual Studio 18 2026"), MSVC 14.52.37025, CMake 4.5.0, Python 3.12.10 |
| Flags | `--config Release --build_shared_lib --parallel --skip_tests --enable_msvc_static_runtime --compile_no_warning_as_error --cmake_extra_defines onnxruntime_BUILD_UNIT_TESTS=OFF` (run 2 = cache hit of run 1's build, same commit/deps.txt) |
| Static `onnxruntime.dll` | SHA-256 `5ce3f3fa46c48c85e15158d8282ebe3af1e0281a66e0f3f643cac62c925f3794`, 24 409 600 B, FileVersion 1.32.0; packaged as `bb_onnxruntime_mt.dll` (bytes unchanged) |
| `bbss_ort.dll` (static bundle) | `d65cd509e68f0234382e21020553f0bf496356c42714440af220f1af82c3f1b0`, 32 302 B |
| Official bundle (baseline) | manifest `c42d98949df25718f9deced4976c2e7868648b6a1e9efdacd98ef10b498e699a`, zip `d6997dac42a0588de56feb06f05b6c33ae162bcd20860c2db289ebbaa817f0ec` (7 528 441 B), real Authenticode records (VC++ 14.44.35211.0, status Valid) |
| int8w model | `a5dfc3e7695f2d881a6b9f4cd120717be32ea093c6ed70c9df0de4a9f2009e50`, 405 067 298 B (unchanged; not uploaded) |
| Runtime regression run (#51×#82 + services route) | [48595760385](https://github.com/hassan-anari/Blueberry/actions/runs/48595760385), head `543908dc47a6a91df81079357c075c6f43fdbf55`, artefact zip `59acb5a3177db0983d9c9b21b76c3a397293264caa8f9168d7c782af4a10c6be` (Windows), `4682a2e620a4b48ad52850d770dfd95398dfa0cfb7ca657d2a0f109211a90a06` (Linux) |

## Decision 1 — ORT format: NOT FEASIBLE (decided by arithmetic, no candidate created)
int8w weight bytes alone (386.3 MiB) exceed the 359.8 MiB footprint cap; int8w 8-word p50 misses the speed cap by > 3×;
FP32 weights (619.2 MiB) exceed the cap further. Authorization not used. (Details in the criteria file.)

## Decision 2 — static-CRT ONNX Runtime
| Gate | Verdict | Evidence (run 2 unless stated) |
|---|---|---|
| R1 provenance | **PASS** (recorded) | `ort_static_provenance.json`, `ort_static_identity.txt`. Bit-for-bit rebuild reproducibility **NOT RUN** (no second independent build). |
| R2 dependency closure | **PASS** | `ort_static_closure.json`: imports advapi32, api-ms-win-core-path-l1-1-0, crypt32, dbghelp, dxgi, iphlpapi, kernel32, ole32, setupapi, user32, version, winhttp; delay import shell32; **no VC/UCRT redistributable imports; none outside System32**. (`api-ms-win-crt-*` in the package import set come from the MinGW-UCRT `bbss_ort.dll`; UCRT is an OS component on Windows 10+.) |
| R3 Windows package admission | **PASS** | `runtime.semantic-ort` = `bbss_ort.dll` + `bb_onnxruntime_mt.dll`, **vcredist files 0**, imports (incl. delay imports) declared from PE tables, real package manager, test trust, real trust gate: O00–O04 PASS under both policies. No trust bypass, no System32 shadowing (OD-7 unchanged), no unrestricted DLL loading; plugin reaches `OrtGetApiBase` only via `runtime_symbol`. |
| R3 control: official ORT + VC++ package (OD-4) | **FAIL as expected** (the original blocker) | run 48595760385: `runtime.vcredist-x64@14.44.0 -> BBF_E_UNSAFE: library vcruntime140.dll shadows a system library of the same name (OD-7)`. |
| R4 runtime-identity equivalence (321 cases, same machine) | **PASS** | official vs static: FP32 and int8w **bit-identical** (max_abs_diff 0.0, 0 top-1 changes, 0 flips, 100.000 %). |
| R4 F2 recomputed on the static runtime (fp32st vs int8wst) | **PASS** | highlight 99.955 % (2 flips of 4 443), strict top-1 99.688 % (1 change), max_abs_diff 0.0034, p99 0.00202, null_mismatch 0 — identical to run 1 and to F2 run 48562110849. |
| R5 latency/peak, 4 threads (informational for QA4) | measured | table below |
| Redistribution (G11/D3) | **NOT RUN / open** | MIT ORT licence + ThirdPartyNotices carried; static MSVC runtime redistribution terms recorded, not decided. |

### R5 / QA4 measurements (run 2, EPYC 7763, 4 threads, one run each)
| Model | Runtime | 8 w p50 | 220 w p50 | Loaded WS | Peak WS | vs Tract (A: 738.7 ms / 16 862 ms / 327.1 MiB) |
|---|---|---|---|---|---|---|
| int8w | official | 255.81 ms | 1 836.72 ms | 432.2 MiB | 1 104.0 MiB | 2.89× / 9.18× / 338 % |
| int8w | static | 267.03 ms | 1 820.28 ms | 430.7 MiB | 1 102.3 MiB | 2.77× / 9.26× / 337 % |
| FP32 | official | 15.94 ms | 428.50 ms | 665.8 MiB | 1 569.7 MiB | 46.3× / 39.4× / 480 % |
| FP32 | static | 16.06 ms | 416.08 ms | 664.2 MiB | 1 567.9 MiB | 46.0× / 40.5× / 479 % |

The static runtime does not change speed or footprint materially (same kernels, same bytes).

## Lifecycle — process-pinned runtime ownership
| Gate | Verdict | Evidence |
|---|---|---|
| L1 `unload_policy: "process"` admitted (OD-8) | **PASS** | O00–O04 PASS with policy process |
| L2 30 cycles, policy process | **PASS** | private after unload: cycle 1 19.8 MiB, cycle 15 26.8, cycle 30 26.2, max 27.7; second-half growth −0.7 MiB (bound 8 MiB); every call OK |
| L3 30 cycles, policy lease (informational) | **PASS** | cycle 1 20.3, cycle 15 24.4, cycle 30 27.4, max 29.8; second-half growth 3.0 MiB |
| Long soak | **NOT RUN** | |

Open observations: (a) the Linux local O05 (6 cycles) showed an unexplained steady-state step 105 → 179 MiB between
cycles 3 and 4, not reproduced on Windows; (b) Windows private bytes rise ~6–7 MiB over the first ~15 cycles under both
policies before flattening. The O tests load the current INT8 model package (`bb.semantic.shenavasanj-int8`), which
exercises the runtime path; int8w through the services route is not separately measured.

## #51 × #82 consolidation compatibility (independent Subtitle adoption QA request)
Problem reproduced: with #51's `bbsem_model_none.c` (`9d3a2d70`), the Rules-only source set that `bb.subtitle` compiles
leaves `bbsem_model_open_services` (called by #82's `bbsem_core.c`) undefined.
Correction (checkpoint 4 `440fb61`, verdict fix checkpoint 5 `543908dc`):
- `engines/semantic/src/bbsem_model_none.c` = #51's file + `bbsem_model_open_services` stub returning
  `BBSEM_E_UNAVAILABLE` (no host service touched, nothing loaded).
- `bbsem_plat.c` (BBSEM_RULES_ONLY guards) and `tools/bbsem_cli.c` (N2 JSON escaping, `json-probe`) are
  **blob-identical** to #51 `9d3a2d70`.
- New target `bbsem_rules_only` = exactly #51's `bbs_semantic_rules` source set and define; `bbsem_tests_rules_only`
  (T01–T10, T20–T22 + R01) and `bbsem_ro` (unchanged CLI) as harnesses. Optional-model code stays in `bbsem_model.c`
  (not in the Rules-only set); runtime availability stays separately gated (product build S15 still refuses).
- Local trial merge of `9d3a2d70` into #82: `engines/semantic` add/add conflicts resolve to #82's side (a superset of
  #51's semantic files); the `bbs_semantic_rules` set links with `-Wl,--no-undefined` and imports no loader symbol;
  negative control with #51's stub reproduces `undefined reference to bbsem_model_open_services`.

| Check (Windows, run 48595760385) | Verdict |
|---|---|
| Rules-only objects reference no `LoadLibrary*`/`GetProcAddress`/`FreeLibrary`/`dl*`/psapi/`bbf_*`/`OrtGetApiBase` (85 undefined symbols scanned) | **PASS** |
| Rules-only tests 14/14 incl. T09 manual overrides, T22 digest v2 (`3d8cdbbc…a1a0`), T06 (`b33217d3…46c0`, same as full build), R01 path+services → `E_UNAVAILABLE` | **PASS** |
| Rules parity vs `pr8_win_rules.jsonl`: 115 examples, 1 152 words, 0 mismatches | **PASS** |
| Rules-only output identical to the full build (all fields except timing) | **PASS** |
| N2: Windows plugin path with backslashes and a quote yields valid JSON | **PASS** |
| `--provider model` on the Rules-only build: `E_UNAVAILABLE` (exit 19) | **PASS** |
Run 48594931166 (`440fb61`) had every check PASS but its verdict step matched the literal "0 FAIL" summary (harness
defect, fixed in `543908dc`). PR #51 not modified.

## QA4 (unchanged): FAIL
No artefact of the accepted semantics meets QA4: int8w speed 2.77×/9.26× (≥ 10× required) and peak 337 % (≤ 110 %);
FP32 passes speed, fails footprint (479 %). ORT format cannot fix footprint for int8w or FP32 (Decision 1).

## Remaining blockers (owner decisions)
1. QA4: accept FP32 with its footprint, revise criteria, or accept different semantics with a new F2 measurement.
2. Whether the static-CRT runtime (R1–R4 PASS) is the accepted OD-4/OD-7 resolution; redistribution (G11/D3).
3. NOT RUN: bit-for-bit rebuild reproducibility, long soak, physical-machine benchmark, human Persian quality,
   production pins, signing, activation.
