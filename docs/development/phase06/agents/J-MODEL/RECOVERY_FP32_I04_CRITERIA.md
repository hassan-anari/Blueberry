# PH06-SEM-FP32-I04 — Deterministic Semantic runtime recovery: criteria (declared before any I04 run)

Authority: owner decision **D-FP32 approved** (PH06-SEM-FP32-I04 brief, 2026-12-12), answering the availability finding
Issue #105 comment 7648052933 (PR #130, PH09-PKG-I01). Baseline `phase03/integration` @
`3e6a251760f2e2cc28b5b74516d53533f934c375`, branch `phase06/semantic-fp32-recovery`. This file is committed **before**
`phase06-semantic-fp32-recovery` first runs; any later amendment is appended with its commit and reason, never rewritten.

## 0. Fixed facts (not reopened)
- The accepted static-CRT runtime `bb_onnxruntime_mt.dll` `5ce3f3fa46c48c85e15158d8282ebe3af1e0281a66e0f3f643cac62c925f3794`,
  the measured plugin `bbss_ort.dll` `e9cb84dfb9b87b8e5b4b65e82f381f7c85a5450914c2e466de014ee0e5f2b3ca` and the runtime
  payload `84a0486d…3d03` are **unrecoverable** (cache evicted, never uploaded). They are not rebuilt "as" themselves:
  any rebuilt byte gets a **new** identity. The I2 rebuild `ffdff52f…` stays NOT FOR USE.
- Historical evidence stays as recorded: run 48616018911 (copy preserved verbatim in
  `evidence/fp32-run-48616018911/`), J-MODEL03 / INT01 / QA03 records unchanged, **historical QA4 FAIL**.
- Model: frozen FP32 content pin `189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2` re-derived from
  upstream `Reza2kn/ShenavaSanj-v1.0@c1f2c771…e195` with the unchanged `model/reference.py` (PR #8 versions). No
  training, quantization, ORT format or architecture work. Weights never in Git, artifacts or release assets.
- Rules stays the default and the only provider in product builds; FP32 stays unavailable in product builds; no public
  `semantic@1`; no Subtitle UI or Subtitle package byte change; the accepted Rules engine is untouched.

## 1. Build inputs (exact)
| Input | Pin |
|---|---|
| ONNX Runtime source | tag `v1.32.0` must resolve to `fab30a46491a40f5e4c968b80e8a59acbbb91b53`; `cmake/deps.txt` SHA-256 `55d7f2e164b3df46db354d945c028993e301c3dc73b8b8c53b9eae8fd0c129cf` (FetchContent archives are pinned by deps.txt hashes); submodule SHAs recorded |
| ORT build | `tools/ci_build/build.py --config Release --build_shared_lib --parallel --skip_tests --enable_msvc_static_runtime --compile_no_warning_as_error --cmake_generator <VS of the image> --cmake_extra_defines onnxruntime_BUILD_UNIT_TESTS=OFF` (= the accepted route) **plus** `CL=/Brepro`, `_LINK_=/Brepro` (environment; the CMake flag set is unchanged); canonical paths `C:\o\s` (source), `C:\o\b` (build); build Python deps pinned `numpy==2.2.6 packaging==24.2` |
| Toolchain | runner image `windows-2025`; VS / MSVC tools / Windows SDK / CMake versions recorded per leg (not pinnable on hosted runners; an unexpected difference between legs is reported) |
| Plugin | `engines/semantic/providers/ort/bbss_ort.c` (unchanged), headers from the official `onnxruntime-win-x64-1.32.0.zip` (SHA-256 `aaa1d04f…d127`), locked MinGW-w64 UCRT (`tools/ci/msys2-ucrt64.lock`, gcc 16.2.0-7), canonical path `C:\o\p`, `-ffile-prefix-map`, `-static-libgcc -static -Wl,--no-insert-timestamp`, `SOURCE_DATE_EPOCH=1765411200` |

## 2. Reproducibility gates (reported as found)
| Id | Criterion |
|---|---|
| RP1 | `onnxruntime.dll` from two independent legs (separate hosted runners, no shared cache of build outputs) is **byte-identical** |
| RP2 | `bbss_ort.dll` from the same two legs is byte-identical |
| RP3 | both ORT outputs carry the PE `IMAGE_DEBUG_TYPE_REPRO` (16) entry (evidence that `/Brepro` reached the link) |
| RP4 | sources = §1 pins in both legs; build-configuration differences between legs limited to runner identity |
| RP5 | import closure of runtime + plugin: no VC++ runtime / UCRT redistributable DLL |
If RP1 or RP2 fails, the workflow's PE diagnosis (header, sections, debug directory, differing byte ranges with
context) is reported and **no reproducibility claim is made**; the leg-a bytes may still be measured and staged as a
single-build engineering identity, labelled as such, for an owner decision.

## 3. Real Windows verification on the recovered candidate (leg-a bytes; budgets UNCHANGED from J-MODEL03)
Same probes, same thresholds, same tolerances as `J-MODEL03_CRITERIA.md` / run 48616018911:
J3 through the services route with the REAL package manager (test trust), REAL trust gate, REAL host, `unload_policy`
process — R1, F1–F3, C1–C3, E1/E2 (forced) and admission with the product values **2048 MiB available / 7168 MiB
total** (J10), M1 ≤ 1700 MiB, M2 ≤ 800 MiB, M3 ≤ 1900 MiB, M5 ≤ +64 MiB, L1 p50 < 100 ms, L2 p50 < 2000 ms,
L3 load ≤ 15 s, L4 ≤ 2 s, R2 growth < 8 MiB; M4 stays a **calculated** figure. Q1 vs `eval/fp32_reference.jsonl` at
1e-4 with 0 top-word and 0 null mismatches; Q2 services vs path ≤ 5e-6. Every J3 row must PASS.
Added (CI scope only): **OF** — repeat of the 115-case eval and the J3 measure process with outbound network blocked
for `bbsem.exe` and `sem_svc_probe.exe` by Windows Firewall program rules (a blocked control process must fail to reach
github.com); scores must be identical and J3 0 FAIL. This does not close A9 (network-disabled physical device).
**I1** — model package rebuilt twice under the new version `1.0.0-bb.1` and the engineering runtime package rebuilt
twice: byte-identical.
Hosted-runner figures are engineering evidence only and never substitute for RD-A/RD-B acceptance.

## 4. New identities (engineering candidates only; never the historical ones)
- runtime id `ort-1.32.0-cpu-win-x64-staticcrt-brepro-bb.1-engineering`; package `runtime.semantic-ort` **1.32.0-bb.1**
  (manifest + Ed25519 signature with the ENGINEERING TEST key `test-j-semantic-runtime`, public seed; not production)
- model package (test trust, measurement only, never uploaded) `bb.semantic.shenavasanj-fp32` **1.0.0-bb.1**
- historical `runtime.semantic-ort` 1.32.0 and `bb.semantic.shenavasanj-fp32` 1.0.0 are never re-issued.

## 5. Durability (PR #130 coordination)
The exact measured runtime + plugin bytes, the runtime package (zip, manifest, TEST signature), notices, build
configurations, identity record, reproducibility record and SHA256SUMS are staged by the run in an access-restricted
**draft** release of this repository (never published, no tag created) as a custody copy; the package-distribution
workstream (PR #130) owns canonical publication, layout and recovery integration. An evictable cache is used only to
move bytes between jobs of one run. No weights in any asset.

## 6. Recorded-run rule
One recorded run of `phase06-semantic-fp32-recovery` is reported. A re-run is allowed only for an infrastructure failure
before any measurement step and is recorded with its reason; no result is picked from several measured attempts.

## 7. Explicitly open (not addressed by I04)
Physical 8 GB RD-A/RD-B measurements (#105 A1–A10), Persian human-quality review (#58, B1), licensing/redistribution
(C1–C3; commercial distribution review deferred, not approved), production pins/signing/trust (D/E), activation.

## Amendment A1 (appended after the recorded run; staging only, no measurement change)
Recorded run [48957649165](https://github.com/hassan-anari/Blueberry/actions/runs/48957649165) (attempt 1) completed
convert, both build legs, the comparison and the fp32 verification; its `stage` job then failed **before any upload**
because its output directory `assets/` collided with the repository's own `assets/` folder (`IsADirectoryError:
assets/help`). Nothing was staged. Its Linux-built runtime package also differed from the Windows I1 build only through
the zip "create system" header byte (Python writes 0 on Windows, 3 elsewhere; same 8 587 311 B). Remedy, without
rebuilding or re-measuring anything: `phase06-semantic-fp32-recovery-stage.yml` restores the run's exact leg-a and
leg-b cache entries, requires them to equal the recorded identities, rebuilds the runtime package on Windows (the OS of
the recorded I1) and requires the recorded I1 package identity, then stages the draft release.
`make_recovery_runtime_package.py` now pins `create_system = 0` (no effect on Windows output; makes Linux output equal).
