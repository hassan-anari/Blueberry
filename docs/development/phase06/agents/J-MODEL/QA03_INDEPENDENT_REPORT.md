# PH06-J-MODEL-QA03 FP32 Targeted Verdict

**FINAL-OPTIONAL-FP32-TARGETED-VERDICT: PASS (CI-establishable scope), CONDITIONAL.** The physical 8 GB device check and the Persian human-quality review are still OPEN. This verdict is not activation, merge or admission.

Scope reviewed: PR #82 (hassan-anari/Blueberry), records `a07ec4c`, executable `2242120`, criteria `24fca13` and A1 in `2242120`, runs 48616018911, 48616019029 and 48619578748, plus Issue #69 comment 7593865922. I worked read-only and changed no repo state. All 7 artifacts were downloaded, and their digests match the API digests. SHA256SUMS in the FP32 artifact verify.

## 1. Predeclaration and integrity

- `24fca13` was committed at 21:47 and the run started at 21:55. A1 is append-only and was committed together with the trigger in `2242120`. The criteria file is unchanged through `a07ec4c`.
- Exactly one `phase06-semantic-model-fp32` run exists, so no result was picked from several attempts.
- **Historical QA4 FAIL is preserved.** It is restated in the criteria, the results and the closure plan, and nothing relabels it.

## 2. Resource and latency gates (CI-W, EPYC 7763, 16 GB; recomputed from j3.txt / j3.json)

| Id | Budget    | Raw                                            | Verdict |
| -- | --------- | ---------------------------------------------- | ------- |
| M1 | ≤1700     | 1571.074 − 7.348 = 1563.7 MiB                  | PASS    |
| M2 | ≤800      | 660.2 MiB                                      | PASS    |
| M3 | ≤1900     | 1571.1 MiB (P2 peak unchanged)                 | PASS    |
| M5 | ≤ +64     | +17.5 MiB                                      | PASS    |
| L1 | p50<100   | 9 samples, p50 14.4 / p95 23.4 ms (recomputed) | PASS    |
| L2 | p50<2000  | p50 365.3 / p95 378.2 ms (recomputed)          | PASS    |
| L3 | ≤15 s     | 8 950 ms (file cache likely warm, see F5)      | PASS    |
| L4 | ≤2 s      | 25.7 ms                                        | PASS    |
| R2 | growth <8 | 22.4 → 25.8 MiB (+3.4)                         | PASS    |

**M4 reconciliation.** 1571.1 + 50 + 128 = 1749.1 MiB, and the arithmetic is correct. Only the 1571.1 term was measured, and it was measured in an engineering host process (`bb.test.semhost.eng`), not in Studio. The 50 MiB term is the UI target, which nobody has measured. The 128 MiB term comes from a different run (ASR 48585386164), and ASR never ran at the same time as the model. **M4 is a calculated figure, not a measured one.** Owner policy calls for a measured full-application peak with concurrent jobs on reference hardware, and that remains OPEN.

## 3. Lifecycle, cancellation, refusal and explicit request

- R1: PASS.
- C1 (J05): PASS. Raw reply `E_CANCELLED`, state `loaded=0 leases=0`.
- C2: PASS. Cancel latency 0.1 ms, and J14 serves the next request.
- C3: PASS in 29.1 ms.
- E2 forced (J06): PASS.
- E1 forced (J09): PASS.
- Product values 2048/7168 were admitted (J10).
- F1 before and after refusal: `E_UNAVAILABLE result=none`. F2 and F3: PASS.
- **Code check (`bbsem_model.c` 583–593):** admission runs before any `asset_acquire` or `runtime_acquire`, so E2's "before any byte or lease" claim holds. The ordering is cancel, then total, then available.

## 4. Static-CRT loading protections and identities

- **ORT runtime:** the workflow throws unless `5ce3f3fa…3794`, commit `fab30a46…`, and deps `55d7f2e1…` all match.
- **Plugin:** `bbss_ort.c` only calls GetProcAddress on the host-supplied module or entry, and never LoadLibrary. The core resolves `OrtGetApiBase` only through `runtime_symbol`.
- **Imports:** the union of package imports holds system DLLs only. The `api-ms-win-crt-*` entries come from the MinGW plugin, which matches the J-MODEL02 R2 record.
- **No VC++ package:** the static route uses none. Foundation loads use `LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|SYSTEM32` / `SYSTEM32`.

**Exact immutable identities**

| Item                                        | Identity                                                                         |
| ------------------------------------------- | -------------------------------------------------------------------------------- |
| Model ONNX                                  | `189cd1a5…f3e6c2`, 649 245 700 B                                                 |
| Vocab                                       | `8d960672…3a3c`                                                                  |
| Static ORT 1.32.0 (`bb_onnxruntime_mt.dll`) | `5ce3f3fa46c48c85e15158d8282ebe3af1e0281a66e0f3f643cac62c925f3794`, 24 409 600 B |
| ORT build inputs                            | VS 18.12.12412.261, MSVC 14.52.37025, `--enable_msvc_static_runtime`             |
| Plugin `bbss_ort.dll` (this run)            | `e9cb84df…b3ca`, 32 302 B (gcc 16.2.0 MSYS2 UCRT64)                              |
| Model data package archive                  | `b33d6ccd…af12`                                                                  |
| Model data package manifest                 | `87616216…7414` (make_packages)                                                  |
| Runtime payload zip                         | `84a0486d…3d03`                                                                  |
| bbsem.exe                                   | `c1c97bcf…7163`                                                                  |

**Non-reproducible build limitations**

- I2 ORT rebuild `ffdff52f…710a` is not bit-identical: only `.rdata` and the TimeDateStamp differ, while `.text`, `.data` and the imports are identical. The debug-directory cause is inferred, not verified.
- MinGW plugin rebuilds differ (`d65cd509…` vs `e9cb84df…`).
- A product pin must name one built artifact (D4).

## 5. Quality coverage and 115 vs 321 reconciliation

- **Q1:** I recomputed it from `fp32_static_eval.jsonl`. Across 115 cases and 1 152 words, max_abs = 5.16e-6 (`fa115[14]`), with 0 top-1, null or word-list mismatches. PASS.
- **Q2:** recomputed max 4.906e-6 against the 5e-6 bound from A1. PASS, but the value is basically the 5-decimal rounding.
- **Independent cross-check:** the services route printed at 9 decimals against the PyTorch reference gives 1.19e-7 on fa001, so the routes agree far more tightly than Q2 shows.
- **How the 115 fit the 321:** the corpus `4d75ec1a…c366` is 115 `fa` + 36 `j4` + 170 `qa`. The 115 Q1 cases are exactly `fa001–fa115`, and their words equal the corpus text.
- **The other 206 cases** (j4 and qa: normalisation, ZWNJ, multi-window) have **no direct PyTorch FP32 anchor**. Their FP32 correctness is transitive:&#x20;
  - static ORT = official ORT, bit-identical on 321 (R4, run 48593536597)
  - ≈ the independent Python-ORT windowed reference within 5e-6 on 321 (QA #58)
  - plus tokenizer parity 321/321
- That is sound for runtime identity. It is ORT-anchored, not PyTorch-anchored, for 64 % of cases.

## 6. Corrected J05/J06/J09 and E1/E2 fields (reporting revalidation only)

- In run 48616018911 the published details and the `E1/E2_refusal_message` JSON fields all read `OK loaded=0 active=0 leases=0`. That was a shared static reply buffer overwritten by `state`.
- Verdicts were computed on the load reply first because `&&` evaluates left to right, so they are unaffected.
- I replayed raw lines 11, 14 and 21 through the corrected logic. Corrected values:&#x20;
  - J05: `E_CANCELLED cancelled before load`
  - J06 / E2: `E_NOMEM insufficient memory … 13426 MiB available < 1073741824 MiB required; Rules remains available`
  - J09 / E1: `E_NOMEM device not suitable … 16378 MiB physical memory < 1073741824 MiB required; Rules remains available`
- The fixed probe was compiled and run in fake mode by run 48620181999 on `cfe8585` (Windows fake 17/0, Rules-only 14/0, Linux success). The results don't cite that run. j3 was not re-executed, and doesn't need to be.

## 7. Installation size, warning, eligibility

| Item      | Bytes         | MiB       |
| --------- | ------------- | --------- |
| Download  | 609 124 781 B | 580.9 MiB |
| Installed | 674 916 008 B | 643.7 MiB |

- Both sums check.
- The proposed warning says "581 MB / 644 MB", but those are MiB figures. In SI units they are 609 MB and 675 MB (F4).
- E1 total ≥7168 MiB and E2 available ≥2048 MiB are verified as logic on CI only.
- **CI vs device:** CI-W (16 GB, 2c/4t EPYC) is an engineering proxy. None of these are established for RD-A (8 GB, 4-core, iGPU):&#x20;
  - latency
  - peak and paging
  - real low-memory refusal
  - E1 on real firmware/iGPU reservations
  - Windows background load
- The proposed eligibility (application minimum unchanged, model gated by E1/E2) is consistent with the #69 policy, but only as a proposal.

## 8. Trial consolidation

- Trial `ef6a5521` has parents `2242120` and `8fbe9f6d`.
- The delta against `8fbe9f6d` is 76 files, all under `engines/semantic`, the J-MODEL docs or the `phase06-semantic*` workflows.
- `bbsem_plat.c/.h`, `rules.c`, `text.c`, `input.c`, `sha256.c` and `bbsem_cli.c` are blob-identical. `bbsem_model_none.c` only gains the services stub, which returns E_UNAVAILABLE.
- Run 48619578748, all 9 steps success:&#x20;
  - selftest 85/0
  - product host 14/0 (frame `89cbca2f…` = layout)
  - semantic 24/0, including T09 overrides and T22 digest v2 `3d8cdbbc…a1a0`
  - N2 escaping round-trips
  - negative control catches 1.0.2
  - closure is KERNEL32 + UCRT only
  - `bb_subtitle.dll` `1ce233f4…81ba` matches the packaged copy
- **Rules-only behaviour, digest v2, overrides and N2 escaping are preserved.**
- **Finding F1:** `8fbe9f6d` is not the newest promoted line. PR #82's base `phase03/integration` is at `ac7f57bf` (GH-INT01, Media/ASR), which is 92 commits ahead of `8fbe9f6d` and contains it. Its 125-file delta has **zero overlap** with the trial delta and touches nothing outside `engines/media`, `engines/asr`, `integrations/media_asr`, docs and their workflows. The consolidation recipe therefore carries over unchanged, but no CI has run on a trial against `ac7f57bf`.

## Findings (none of these block the CI-scope verdict)

- **F1.** The consolidation trial targeted `8fbe9f6d`, not `ac7f57bf`. Static analysis shows they are path-disjoint. A trial run of `phase06-subtitle` against `ac7f57bf` is needed if that is the promoted baseline.
- **F2.** M1 and M3 are working-set peaks. Peak commit (PeakPagefileUsage) during load is not recorded, and on 8 GB that is the figure that decides paging and refusal.
- **F3.** Admission is opt-in: V1-size specs, or 0 values, skip it. The handoff must make 2048/7168 mandatory for every product caller.
- **F4.** The disclosure uses binary figures labelled "MB". State the units or show the larger SI figures (609 MB / 675 MB).
- **F5.** L3 used packages that another process had just written, so the file cache was likely warm. A cold SSD/HDD load on RD-A is OPEN. R2 loads drifted from 8.9 s to 9.9 s in cycles 17–20.
- **F6.** The results claim the regression run 48616019029 covered the Windows "real ORT route". On Windows that step is the recorded OD-4×OD-7 refusal control (INT8, `ort exit 1`, step forced to exit 0), not a pass. Windows real-ORT evidence comes from the FP32 run alone.
- **F7.** No runtime package manifest identity is recorded, only the payload zip. Also, J3 used a fixture model manifest (`e048c6e1…`) that differs from the distribution manifest (`87616216…`). The ONNX content pin is the same.
- **F8.** Package import/verify memory on install is not measured. The fixture signer peaked at 1 652 MiB.
- **F9.** Uninstall, offline use after install, and the measured concurrent full-app peak are required by #69 but are not exercised in CI. They stay OPEN.
- **F10.** The PR #82 description still shows the MODEL01 table and status.

## Prepared, not performed: physical 8 GB device check (RD-A; owner-run)

1. Use a Windows 11 x64 machine with 8 GB RAM, 4 cores and an iGPU, plus normal background apps (browser, AV). Record total and available memory from `bbsem_system_memory_mib` and the iGPU reservation.
2. Install the test-trust packages through the real package manager. Record import peak WS and commit, the time, and the disk delta. Then reboot or flush the cache for a cold load.
3. Run `sem_svc_probe j3` unchanged with the product values 2048/7168 against the same budgets. Also capture PeakPagefileUsage and hard page faults/s.
4. Run concurrently: ASR on a 1 200 s file, the Studio UI idle, and an FP32 load plus a 220-word analysis. Record the **measured** machine peak against 2 100 MiB, replacing calculated M4.
5. Low memory: consume RAM until available memory drops below 2 048 MiB. Expect `E_NOMEM` before any byte is read, Rules served, and no paging storm.
6. Uninstall while loaded is refused, and works after unload, freeing about 644 MiB. Then do an offline load with the network disabled.
7. Repeat on RD-B. Report every id as found, with no budget changes.

## Prepared, not performed: Persian human-quality review (#58)

- **Reviewer:** a native Persian linguist named by the owner, independent of J-MODEL.
- **Set:** FP32 outputs on all 321 frozen cases, plus Rules outputs, blinded and order-randomised.
- **Per case:** rate the highlight correctness of the top-k words (correct / acceptable / wrong) and pick a preference between Rules and FP32.
- **Report:** P\@k against the human references, the agreement rate, and per-category results (zwnj, norm, numbers, mixed script).
- **Acceptance threshold:** the owner predeclares it before the review starts.
- **No reruns:** the model, corpus and policy are fixed, and nothing is re-run on the outcome.

Not done, as instructed: semantic\@1 admission, weights upload, activation, merge, signing, broad model audit, any quantization or optimization.