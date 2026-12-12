# PH06-SEM-FP32-I04 — Deterministic Semantic runtime recovery: results

Delivery: **READY-FOR-SEMANTIC-FP32-RECOVERY-ACCEPTANCE** — engineering candidate only. Not merged, not promoted, not
activated, not production-signed, not published. Rules stays the default and the only provider in product builds; FP32
stays unavailable in product builds; no public `semantic@1`. Historical QA4 stays **FAIL**. Everything here is
**author verification**, not independent QA. Criteria: `RECOVERY_FP32_I04_CRITERIA.md` (declared at `94bdd10e` before
any run; amendment A1 appended for staging only).

## 1. Exact inputs and SHAs
| Item | Identity |
|---|---|
| Baseline | `phase03/integration` @ `3e6a251760f2e2cc28b5b74516d53533f934c375` (verified at branch creation) |
| Branch / PR | `phase06/semantic-fp32-recovery`, Draft PR #131 into `phase03/integration` |
| Checkpoint 1 (criteria before run, workflow, tools, preserved evidence) `[skip ci]` | `94bdd10e718a9beb9a4b288ed1ef1bdd89157afd` |
| **Executable SHA** (recorded run) | `4454b6961e99e106ef7422f908bea1c60da64842` |
| A1 staging (no rebuild, no measurement) | `035e74789b67df71a2cf6858b3e10f1cb1045239` |
| Recorded run | [48957649165](https://github.com/hassan-anari/Blueberry/actions/runs/48957649165) attempt 1 — convert, build a, build b, compare, fp32: **success**; stage: failed before any upload (A1) |
| Staging run | [48965209455](https://github.com/hassan-anari/Blueberry/actions/runs/48965209455) `phase06-semantic-fp32-recovery-stage` @ `035e7478`: **success** |
| ORT source | `v1.32.0` → `fab30a46491a40f5e4c968b80e8a59acbbb91b53`; deps.txt `55d7f2e164b3df46db354d945c028993e301c3dc73b8b8c53b9eae8fd0c129cf`; submodules `cmake/external/emsdk` `c0bb220c…`, `libprotobuf-mutator` `4373c81c…`, `onnx` `e1ac8e74b620bbdc7ba07f0440806bd93f651a28` (both legs identical) |
| Model | upstream `Reza2kn/ShenavaSanj-v1.0@c1f2c771…e195` (PIN.txt digests verified) → unchanged `reference.py --export` → `189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2`, 649 245 700 B = frozen pin (**PASS**) |

## 2. Build configuration (both legs)
| | Value |
|---|---|
| Image | `win25-vs2026/20261207.335.1` (both legs) |
| VS / MSVC / SDK / CMake | VS 18.12.1 (`18.12.12412.261`, generator "Visual Studio 18 2026") / MSVC tools `14.52.37025` / Windows SDK `10.0.26100.0` / CMake 4.5.0 |
| ORT flags | `build.py --build_dir C:\o\b --config Release --build_shared_lib --parallel --skip_tests --enable_msvc_static_runtime --compile_no_warning_as_error --cmake_generator "Visual Studio 18 2026" --cmake_extra_defines onnxruntime_BUILD_UNIT_TESTS=OFF`; environment `CL=/Brepro`, `_LINK_=/Brepro`; source `C:\o\s`; Python 3.12.10, `numpy==2.2.6 packaging==24.2` |
| Plugin | `bbss_ort.c` unchanged; locked MSYS2 UCRT64 gcc 16.2.0 (Rev7), GNU ld 2.47.20260726, CMake 4.5.1, Ninja; `-ffile-prefix-map=C:/o/p=. -ffile-prefix-map=/c/o/p=.`; `-static-libgcc -static -Wl,--no-insert-timestamp`; ORT headers from the official zip `aaa1d04f…d127`; `SOURCE_DATE_EPOCH=1765411200` |
| Machines | leg a AMD EPYC 7763 (Zen 3), 59.1 min; leg b AMD EPYC 9V45, 37.9 min — two runners, two CPU families |
Full per-leg records: artifacts `fp32-recovery-build-a` 16611879869 (`sha256:9b0cccb4…f8dd1ae`), `fp32-recovery-build-b`
16610779985 (`sha256:cde04478…12dc17a0`), and `ort_build_config.json` / `plugin_build_config.json` in the staged assets.

## 3. Reproducibility (RP1–RP5)
| Id | Result | Evidence |
|---|---|---|
| RP1 | **PASS** — `onnxruntime.dll` byte-identical, a = b = `67beeb1e504c8b2ea42d5cefd60ef01d0bc3080dd9e6fac72f39e4f653d1b11e`, 24 392 192 B | `reproducibility.json` (artifact 16612147242, `sha256:dd35d945e06b3ed148c3063ce1cc398a184873e97a06db4903b17400f6d7ada3`) |
| RP2 | **PASS** — `bbss_ort.dll` byte-identical, a = b = `2b90e559ed365f4208394a9d24496bcfd35d42bc9ec6ad039713fb0be6fe1b00`, 32 302 B | same |
| RP3 | **PASS** — ORT debug directory types 13, 16 (REPRO), 20; PE TimeDateStamp `3892392100` is the /Brepro content hash, not a clock time. Plugin: TimeDateStamp 0 (`--no-insert-timestamp`) | `identity.json` per leg |
| RP4 | **PASS** — commit, deps.txt, submodules, toolchain and flags equal; the only configuration differences are `leg` and `runner` | `reproducibility.json` |
| RP5 | **PASS** — imports: Windows system DLLs + `api-ms-win-core-path` (ORT) and UCRT API sets (plugin); no `vcruntime*`/`msvcp*`/`concrt*`/`vcomp*`/`ucrtbase` | `identity.json`, `sysimports_static.json` |
Scope of the claim: two independent hosted runners on the **same image** produced identical bytes. A later image with a
different MSVC/SDK/CMake may produce different bytes; durable recovery of the measured bytes therefore rests on the
staged copy (§6), with the recipe as the reproducibility evidence. Neither binary equals a historical digest
(`5ce3f3fa…` / `e9cb84df…`); they are **new** identities (the new ORT is 17 408 B smaller than the historical one).

## 4. Real Windows verification on the recovered candidate (leg-a bytes; budgets unchanged)
Machine: GitHub `windows-2025`, AMD EPYC 9V74, 4 logical, 16 GiB (17 174 360 064 B). Artifact `fp32-recovery-measurement`
16612378767 (`sha256:e408992e45a07bf52208c4b4ee61a6015725c3d4c4a54c890d73f981d06ca8f7`, text/JSON only).
Component tests 24/0; services-route fake probe pass; restored bytes checked = leg-a identity before use.

| Id | Budget | Recovered (run 48957649165) | Historical (48616018911, for reference) | Verdict |
|---|---|---|---|---|
| J10 admission 2048/7168 + load (L3) | ≤ 15 s | 7 563 ms | 8 950 ms | PASS |
| M1 | ≤ 1700 MiB | 1 564.0 | 1 563.7 | PASS |
| M2 | ≤ 800 MiB | 660.2 | 660.2 | PASS |
| M3 | ≤ 1900 MiB | 1 574.0 | 1 571.1 | PASS |
| M4 (**calculated**, not measured) | ≤ 2100 MiB | 1 752.0 | 1 749.1 | arithmetic only |
| M5 | ≤ +64 MiB | +17.0 | +17.5 | PASS |
| L1 p50 / p95 | < 100 ms | 14.2 / 27.3 ms | 14.4 / 23.4 | PASS |
| L2 p50 / p95 | < 2000 ms | 344.4 / 376.1 ms | 365.3 / 378.2 | PASS |
| L4 | ≤ 2 s | 21.9 ms | 25.7 | PASS |
| C1 / C2 / C3 | — | E_CANCELLED before load / cancel latency 1.6 ms / cancel-and-unload 23.8 ms | 0.1 ms / 29.1 ms | PASS |
| E2 / E1 (forced) | E_NOMEM before any byte | E_NOMEM, Rules remains available | same | PASS |
| F1 / F2 / F3 | truthful unavailable / explicit Rules / visible fallback | E_UNAVAILABLE result=none; provider rules; fallback "model not loaded" | same | PASS |
| R2 | growth < 8 MiB | 0.3 MiB (20 cycles, policy process) | 3.4 | PASS |
| Q1 vs frozen PyTorch FP32 | ≤ 1e-4, 0 mismatches | max 5.1e-6, 115 cases / 1 152 words, 0 top-word, 0 null | 5.2e-6 | PASS |
| Q2 services vs path | ≤ 5e-6 | 4.906e-6 | 4.906e-6 | PASS |
| OF offline repeat (CI scope) | identical, 0 FAIL | blocked control exit 7; 115-case scores identical; J3 offline 26 PASS / 0 FAIL | not measured | PASS |
| I1 packaging reproducibility | rebuilt twice identical | model 1.0.0-bb.1 and runtime 1.32.0-bb.1 both identical | — | PASS |
All 26 J3 rows PASS. fa001 services-route scores are bit-for-bit the historical values. The J11/J13 result digests
(`1b9dc00f…`) differ from the historical `48c26d79…` because the digest covers the run's provenance/identity inputs;
the scores themselves agree within Q1/Q2 tolerance. Package-manager installation, load, inference, cancellation,
unload and offline behaviour are established **for CI only** (real PM with test trust, real gate, real host). The
J3 runtime/model packages are test fixtures (manifest `f21e29e7…` for the model fixture), as in J-MODEL03.

## 5. New engineering candidate identities (never the historical ones)
| Item | Identity |
|---|---|
| Runtime `bb_onnxruntime_mt.dll` | `67beeb1e504c8b2ea42d5cefd60ef01d0bc3080dd9e6fac72f39e4f653d1b11e`, 24 392 192 B |
| Plugin `bbss_ort.dll` | `2b90e559ed365f4208394a9d24496bcfd35d42bc9ec6ad039713fb0be6fe1b00`, 32 302 B |
| Runtime id | `ort-1.32.0-cpu-win-x64-staticcrt-brepro-bb.1-engineering` (inner `runtime.manifest.json` `2005ec0eb448c396e617bb6dc0a988be50fb06429996fb995c16e0d8c638379d`, `unload_policy` process) |
| Runtime package `runtime.semantic-ort` **1.32.0-bb.1** | archive `0e40d40bb3bbae7ee06e906ba515cbee41b3b2c8d2d57985c3683efe1fe111f7`, 8 587 311 B; installed 24 767 793 B; manifest `da8b607938b32e507bf552e9ba5989c630043a5d1afdea0d294123d2440e267e`; signature file `0559c35ef6f18cb10a5e5bf862c1ad24fafffd6acc9d81c9c663a89b714d43a6` — ENGINEERING TEST key `test-j-semantic-runtime` (public key `7b9eb51f1a40781728ccb5e606bec1b11b4af0dba7acaf25e13ac2a70142a5c2`, public seed, refused by production builds). Contains ORT ThirdPartyNotices + LICENSE (closes evidence gap E-2 for this candidate; C3 itself stays open) |
| Model package (test trust, measurement only, **never uploaded**) `bb.semantic.shenavasanj-fp32` **1.0.0-bb.1** | manifest `afc80cf59b0431d44cd6cc224af6b911dc109588de1f165901caa3ba42a74763`; archive `b33d6ccd…af12`, 600 570 165 B, installed 650 474 106 B. The archive bytes equal the historical archive (content = pinned ONNX + vocab + descriptor + licence + provenance, no version inside); the identity is the new manifest. Content pin unchanged `189cd1a5…` |
| User disclosure (if this candidate were activated) | download 609 157 476 B = **609.2 MB** (581.0 MiB), installed 675 241 899 B = **675.2 MB** (644.0 MiB) — within the existing 609 MB / 675 MB copy after rounding |
Historical `5ce3f3fa…3794`, `e9cb84df…b3ca`, payload `84a0486d…3d03`, `runtime.semantic-ort` 1.32.0, model 1.0.0
manifest `87616216…7414`: unchanged, not reused, not relabelled. I2 `ffdff52f…` stays NOT FOR USE.

## 6. Durable package identity (PR #130 coordination)
Staged by run 48965209455 in an access-restricted **draft** release (release id `479392646`, name "STAGING (draft, not
published) - Semantic FP32 recovery r1 - run 48957649165", intended tag `staging/semantic-fp32-recovery-r1-run48957649165`,
not created; unauthenticated API 403 / page 404). 18 assets: `bb_onnxruntime_mt.dll`, `bbss_ort.dll`,
`runtime.semantic-ort-1.32.0-bb.1.{zip,manifest.json,manifest.json.sig}`, `test-trust-runtime.json`,
`ThirdPartyNotices-onnxruntime.txt`, `LICENSE-onnxruntime.txt`, `ort_build_config.json`, `plugin_build_config.json`,
`reproducibility.json`, `VERDICTS.md`, `package_identity.json`, `RECOVERY_IDENTITY.json`
(`d7014cc36a8ea0cf4db7763b349b81b482e4a170a8638e17b78fa4bc7ee446dd`), `SHA256SUMS.txt`, `RELEASE_NOTES.md`,
`verify_recovery_assets.py`, `ed25519_ref.py`. **No weights.** The staging job required the restored leg-a and leg-b
bytes to equal the recorded identities and rebuilt the runtime package to the recorded I1 identity before upload. The
assets were re-downloaded through the API and verified offline (`verify_recovery_assets.py … --expect-runtime 67beeb1e…
--expect-plugin 2b90e559…` → RESULT OK). This is a custody copy: the package-distribution workstream (PR #130) owns
canonical publication (its `pkg/<id>/v<ver>` layout), the inventory entry and recovery integration.
Model acquisition for personal use stays local: pinned upstream snapshot + unchanged `reference.py` (`model/PIN.txt`),
reproduced by this run's convert job.
Run artifacts (text/JSON only) expire 2027-03-12 12:56 +0330; the historical FP32 evidence of run 48616018911 is now
preserved verbatim in git (`evidence/fp32-run-48616018911/`, zip `a18d7f4c…4a12`), independent of its 2027-01-09 expiry.

## 7. Defects found and handled
- Recorded run's stage job: output dir `assets/` collided with the repository's `assets/` → failed before any upload;
  remedied by A1 without rebuilding or re-measuring.
- Cross-OS zip header byte (`create_system`) made a Linux-built runtime package differ from the Windows-built one
  (same size); pinned to 0 in `make_recovery_runtime_package.py`; the staged package is the Windows build = I1 identity.

## 8. Remaining activation conditions (OPEN, unchanged by I04)
- Physical 8 GB RD-A / RD-B acceptance on **these** new identities (#105 A1–A10: cold load, commit, measured
  concurrent full-application peak, low-memory refusal, install peak, uninstall, network-disabled offline, call-site
  admission). Hosted-runner figures above do not substitute.
- Persian human-quality review (#58, #105 B1).
- Licensing/redistribution C1–C3 (weights G11, static MSVC CRT in the new runtime, notices); commercial distribution
  review deferred, not approved.
- Owner D4: choose whether D1/D2 pin these new identities (`2b90e559…`, `67beeb1e…`) — fresh targeted acceptance of the
  recovered candidate; D3 runtime manifest identity is now issued in engineering form (`da8b6079…`, TEST key) and needs a
  production-signed successor (new identity) at D6.
- Production signing/trust, public `semantic@1` decision, activation, release/deployment (E1–E5).
- Canonical publication and recovery integration in the package store (PR #130).
