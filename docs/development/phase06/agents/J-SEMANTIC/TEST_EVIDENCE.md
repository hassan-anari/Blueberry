# PH06-J02 — Test evidence (J-SEMANTIC remediation)

Tested executable source: **`48c124848abda6294d32488b5167b6a32c6bb071`** (branch `phase06/semantic`, Draft PR #52). Its
component, CLI, plugin and author-workflow content is identical to `0e8100882ca16eee6f931402f433af8534a45d39` (later
commits `4a94e25`, `48c1248` touched only the author-validation workflow and J-SEMANTIC docs).
Author CI: run **[48404589903](https://github.com/hassan-anari/Blueberry/actions/runs/48404589903)** `phase06-semantic`
(workflow_dispatch, attempt 1) — **SUCCESS**, convert job 148663250303, Windows job 148664525690, AMD EPYC 9V45 (4 logical),
Windows Server 2025. Pre-final confirmation run [48401796758](https://github.com/hassan-anari/Blueberry/actions/runs/48401796758)
@ `8bfdeaa` (same component code minus the default-off R4 option): SUCCESS, same results except the cycles
classification (below).
Author validation (exact QA harness copy, CORRECTIONS.md): see "Author validation" below.

Evidence classes: **WIN-CI** (author Windows runner), **LINUX-CI** (convert runner), **AV-WIN** (author-validation workflow
on the exact artifacts of 48404589903), **LOCAL** (agent sandbox, linux-aarch64, zig cc; exploratory), **NOT RUN**.

## Artifacts (run 48404589903; API digest = downloaded zip SHA-256)

| Artifact | id | digest | contents |
|---|---|---|---|
| bbsem-engineering-win64 | 16334468619 | `f7919cde…c37` | inner zip `01ff7d4cd22d58fc06c971914f7702b31a4185ae5a1c5ad55cff060e104840c1`; `bbsem.exe` `314e3069495770846bc0b15544cd7cdbebe38e7d5a54c59ff8d5f937b465f2d6`; `bbsem_tests.exe` `0db34308dbac486f30a55ae9e5fb5376d1e4462156a3e3fb3e7b04df96af12bb`; `bbsem_gate_probe.exe` `2ea20e9677f4dc59d9045b46769f3df7f3e3ee54bf4a35d3d6bf7e4bea87782a`; `bbss_fake.dll` `ba640d5caea7c5978a8c05d1b62a85b60b858fa5cef2fbb32900be8e1515e0c5`; `bbss_ort.dll` `357c46bbe7c5fe46e9e17546731fd72d6538b67126910b7b676c05e1bc3a8d56`; `bb_sem_shenavasanj.dll` `2f98cb1fb6edc783d8e45129c3f388057d5381a248ed181f6e4a8fec33ba88c0`; `sem_pkg_probe.exe` `c9f52db30fe9d05a79604feaf5a3666efe69d34dc3554406442b00a0a10a1109`; fixtures; no weights |
| bbsem-evidence | 16335167901 | `8ad79e8a…25a` | inner `bbsem-evidence.zip` `7e9e65e5f4468e405b35457be9806961a824abba71c0a11050e5e5270e3a47b8` |
| bbsem-runtime-ort-engineering | 16335792215 | `9cd7c3d5…869` | bundle `ort-1.32.0-cpu-win-x64/`: `bbsem-runtime.json` `db34e6535da41b157fb5984e594761bd410fac7c5dd7e7aff8fed834dc48d3e9`, `bbss_ort.dll` (= engineering), `onnxruntime.dll` `348c3d29d6995eee37e3451825eaddb7ea7400be3afda6ca2286b12bc775f042` (official 1.32.0), `vcruntime140.dll` `d5e4d9a3e835fa679450145d6a7d94e36573a509317111904d9b3712c30d9066`; `vcruntime140_1.dll` `1f2d41c4aa5db0bc33ebf7b66d72943a817d7ce6cbe880502a9403823633093f`; `msvcp140.dll` `0f885b509a685d2bbfa652fed26b5fb31d88fbdab0a978c641d1c7b8aa460aa9`; `msvcp140_1.dll` `bfad5aef4c63a669e3c140655cdfdf395b6c979b400a447bd5dcb65ed8826c3d`; licences/notice; engineering ZIP `ffce6fc515b17c251bdcfda4f907c27a5353cd85a761776a62ca22f839e7cdd7` (7 528 396 B) |
| semantic-references-json | 16335031626 | `20d07f0f…23dc` | Linux references incl. QA-case and fuzz tokenizer references, table check |

Exact 64-hex values: `SHA256SUMS.txt` inside each artifact and `.github/workflows/phase06-semantic-validation.yml` env.

## Results (author CI, run 48404589903)

| # | Requirement | Evidence | Result |
|---|---|---|---|
| 1 | Frozen model identity | LINUX-CI conversion reproduces FP32 `189cd1a5…` / INT8 `ae0fce4f…`; upstream snapshot = PIN.txt | **PASS** |
| 2 | R1 normaliser table = pinned upstream (F1) | LINUX-CI `gen_bertnorm_table.py --check` (tokenizers 0.23.3, tokenizer.json `7ee3c3a8…`) regenerates the committed table byte-identically | **PASS** |
| 3 | R1 tokenizer parity (F1) | WIN-CI native `bbsem tokenize` vs upstream: 115/115, 36/36, **170/170 independent QA cases** (norm 25/25, zw 22/22, mix 28/28, num 12/12, punct 30/30, unk 21/21, zero 10/10, win 22/22), **20 000/20 000** deterministic fuzz cases | **PASS** |
| 4 | Component tests (fake provider) | WIN-CI 24/24 (T01–T19 + J02 T20 segments, T21 U+0000, T22 digest v2, T23 unavailable/override provenance, T24 runtime bundle ABI 2/3); LOCAL 24/24 | **PASS** |
| 5 | Production pins reject fixture model | exit 14 E_INCOMPATIBLE | **PASS** |
| 6 | Rules-only, isolated folder | parity 115/115 vs PR #8, deterministic | **PASS** |
| 7 | R5 product library refuses runtime plugins | `bbsem_gate_probe` (product variant) + real model + ORT bundle: `E_UNAVAILABLE`, AUTO = rules | **PASS** |
| 8 | ORT FP32 identity / INT8 budget (gating) | G1 native ORT FP32 vs Python ORT FP32 5e-6; G2 J4 5e-6; G3 ORT FP32 vs PyTorch FP32 5.1e-6; G8 ORT INT8 vs PyTorch FP32 0.0275 (0.05 budget); G9 ORT INT8 determinism 0.0 | **PASS** (budget metric; decision-level R4 below) |
| 8r | Tract reference (not gating) | Tract FP32 vs ORT FP32 J4 1e-5; Tract INT8 vs ORT INT8 0.0259 | RECORDED |
| 8i | Cross-machine INT8 (informational) | native ORT INT8 vs Python ORT INT8 (Linux runner) 5e-6 | RECORDED |
| 9 | Machine-assisted metrics (not human) | P@K vs AI references: Rules 0.601, ORT INT8 0.746, Tract INT8 0.753, PyTorch FP32 0.741 | RECORDED |
| 10 | R3 runtime bundle (F15) | Authenticode Valid (Microsoft) for onnxruntime.dll 1.32.0 and VC++ 14.44.35211.0 DLLs (VS redist 14.44.35112); closure check: every import of every bundle DLL resolved by the bundle, Windows API sets or non-VC System32 DLLs, 0 unresolved | **PASS** |
| 11 | R3 bundle negatives | N1 flipped vcruntime140 → 15 E_CORRUPT; N2 msvcp140 removed → 13 E_MISSING; N3 Tract DLL renamed bbss_ort.dll → 15; N4 manifest without closure (no discovery) → 16 E_INFERENCE; N5 manifest claiming activation → 14; AUTO = rules in all | **PASS** |
| 12 | R3 clean machine without VC++ runtime | servercore ltsc2025 container (process isolation): System32 vcruntime140/_1, msvcp140/_1 absent; ORT bundle analysis exit 0, provenance closure = the 5 bundle DLLs; bundle without the VC++ files → 13 E_MISSING; Rules exit 0 | **PASS** (container, not a physical machine) |
| 13 | R6 ORT lifecycle | cancel before load E_CANCELLED; cancel during 2 200 words E_CANCELLED, 0.4 ms; 2 of 4 admitted, 2 E_BUSY; unload refused with active work and owned results, OK after release | **PASS** |
| 14 | R6 ORT 100 cycles, QA5 criteria unchanged, calls accounted (F12) | 100/100 cycles all calls ok; P(1) 2.9, P(50) 79.2, P(100) 72.6 MiB; 2nd-half slope −335 KiB/cycle, growth −6.5 MiB → **STABLE RETENTION**. Pre-final run 48401796758: P(50) 76.1, P(100) 76.7, slope +43 KiB/cycle, growth +0.6 MiB → **INCONCLUSIVE** (formula) | STABLE RETENTION (final run); INCONCLUSIVE in 1 of 2 J02 runs — reported as such |
| 15 | Benchmarks (ORT, 7 warm runs) | 4 threads: 8 w p50 4.06 ms, 220 w p50 71.7 ms; load 841 ms (verify 598 + runtime 243). Tract reference 4 threads: 44.7 / 1 253 ms. Peak WS ORT 424 MiB vs J01 269 MiB (in-memory verified model handoff, see RUNTIME_COMPARISON.md) | MEASURED |
| 16 | Real package manager | P01–P11 incl. ORT bundle analysis from the PM-installed model, removal → AUTO rules | **PASS** |
| 17 | Offline + clean extraction | outbound-blocked, PATH = Windows only: Rules and ORT bundle; provenance shows runtime identity + `unverified-engineering` | **PASS** |
| 18 | Blueberry binaries' imports | system DLLs only (no MinGW/MSYS/VC/ORT import) | **PASS** |
| 19 | Licence inventory (Tract reference) | 110 crates, 0 outside allow list | **PASS** |

Known: 43 `-Wformat-truncation` warnings (bounded `snprintf` of error messages); no functional impact.

## Author validation (exact QA harness copy) — see below, filled from the validation run

Run **[48408147967](https://github.com/hassan-anari/Blueberry/actions/runs/48408147967)** `phase06-semantic-validation`
@ `41b6adf` (attempt 1, refs job 148676007895, Windows job 148677135073, SUCCESS) on the exact artifacts of author run
48404589903 (P step: run/SHA metadata, API digests, inner zips, every binary, runtime manifest — PASS; harness copy
byte-identical to QA head `0bdc47f2` — PASS). Evidence artifact `author-validation-evidence-win64` 16336623652
(`sha256:1af89682…35dc2`), refs 16337875013. A first attempt (48407503096) stopped at the QA-host build step because an
inline comment broke a PowerShell line continuation in the copy (C9); fixed in `41b6adf`, nothing else changed.
**Author validation, not independent QA.**

| QA criterion (unchanged) | J01 QA result (RUN2) | J02 author-validation result |
|---|---|---|
| QA1 suite (fake provider) | 38/3 (A5, A6, F3 fail) | **41/41 PASS** (adapted host C3/C4) |
| QA1 CLI black-box | X3/X7 fail | **19/19 PASS** (X3 unknown segment → 12, X7 U+0000 → 12) |
| QA1 production pins / author tests re-run | PASS / 19/19 | PASS / **24/24** |
| QA2 tokenizer, 170 QA cases | 145/170 (F1) [**N3 correction, PH06-IJ-ADOPT01:** QA01 reported **149/170**; 145 is a misquote] | **170/170** (all 8 categories) |
| QA2 FP32 alignment vs independent windowed FP32 | PASS except tokenizer cases | ORT FP32 321 cases max 5e-6, 0 null/top-1/missing; Tract FP32 170 cases 5e-6 — **PASS** |
| QA3-C1 same-machine determinism | PASS | **PASS** (ORT a/b and 4-vs-1 threads bit-identical; Tract same) |
| QA3-C2 INT8 vs FP32 (ORT) | FAIL 98.63 % / 95.6 % | **FAIL** — highlight agreement 98.63 % (61 flips / 4 443, gate ≥ 99.0 %), strict top-1 changes 14/321 (95.6 %, gate ≥ 97 %), threshold crossings 10 (all within ±0.05), null alignment 0, Spearman mean 0.9932 |
| QA3-C2 (Tract reference) | FAIL | FAIL (99.23 %, top-1 96.6 %) — reference only |
| QA3-C3 Tract INT8 vs ORT INT8 | FAIL | FAIL (reference only, Tract retired) |
| QA3-C4 cross-machine | informational | informational (author vs validation runner ORT INT8 max 0.0103, 0 top-1 changes) |
| QA4 runtime | ORT ≥ 5× faster, peak WS ≤ 110 % [**N3 correction, PH06-IJ-ADOPT01:** the pre-declared QA4 criterion is ORT **≥ 10× faster for both inputs at 4 threads**, peak WS ≤ 110 % of Tract, **and QA3-C3**; "≥ 5×" must not be reused as a threshold] | ORT 9–17× faster; **peak WS now higher than Tract** (in-memory model handoff; see RUNTIME_COMPARISON.md) → footprint condition **not met** |
| QA5 lifecycle (ORT) | PASS | **PASS** (cancel, limit, unload refusal, ownership) |
| QA5 100 cycles (ORT) | RUN1 stable / RUN2 inconclusive | **INCONCLUSIVE** (2nd-half slope 45.7 KiB/cycle, growth −1.6 MiB, retained 74 MiB, all calls ok); author final run STABLE RETENTION, pre-final INCONCLUSIVE → overall **INCONCLUSIVE** |
| QA5 100 cycles (Tract reference) | accumulation | CONTINUING ACCUMULATION (reference, not remediated) |
| QA6 static | FAIL (informational probe) | same: only `sem_pkg_probe.exe` (Core PM: winhttp/bcrypt, informational in QA's own review); Blueberry DLL/EXE system imports only, no network |
| QA6 PM install/remove, prodtrust, tamper, offline | PASS | **PASS** (offline ORT from the verified bundle, PATH = Windows only) |
| QA6 impostor (F4) | accepted, provenance claims model | still **loaded by the engineering CLI** (F4 stays an activation blocker), but provenance is truthful: `runtime_id: undeclared`, impostor's own plugin SHA-256, `runtime_trust: unverified-engineering`, `activation: engineering-only-not-activated`. C12: product library refuses it (exit 19, impostor code not executed); renamed into the verified ORT bundle → exit 15, not executed |
| F14 evidence hashing | step exits 1 | fixed in the copy (C11); SHA256SUMS present |


## Not run / out of scope
Physical owner-machine benchmark NOT RUN · human semantic acceptance NOT RUN · production signing, model/runtime
redistribution, `semantic@1`, activation, merge: not done · heap-level diagnosis of the bimodal ORT retention NOT RUN.

---

# Previous: PH06-J01 evidence (retained unchanged below)

# PH06-J01 — Test evidence

Final executable source: **`1829bfacc33fffc56edf6b7554a3b63274d94fb2`** (branch `phase06/semantic`, Draft PR #52).
Final CI: run **[48366354570](https://github.com/hassan-anari/Blueberry/actions/runs/48366354570)** — `phase06-semantic` **SUCCESS** (attempt 1).
- convert (Linux, ubuntu-24.04): job [148526268608](https://github.com/hassan-anari/Blueberry/actions/runs/48366354570/job/148526268608) SUCCESS
- windows (windows-2025, AMD EPYC 7763, 4 logical CPUs): job [148527521815](https://github.com/hassan-anari/Blueberry/actions/runs/48366354570/job/148527521815) SUCCESS

Commits after the final executable source are documentation-only (`docs/development/phase06/agents/J-SEMANTIC/`), outside the workflow's path filter.

Evidence classes: **WIN-CI** = executed natively on the Windows runner; **LINUX-CI** = executed on the Linux convert runner; **LOCAL** = agent sandbox (Linux aarch64), not acceptance; **NOT RUN** = no execution.

## Artifacts (run 48366354570)

| Artifact | Contents | Artifact digest | Inner file SHA-256 |
|---|---|---|---|
| [bbsem-evidence](https://github.com/hassan-anari/Blueberry/actions/runs/48366354570/artifacts/16318703197) | `bbsem-evidence.zip` (all `ev/` outputs below) + SHA256SUMS | `sha256:45752fcd…cbea46` | zip `2b99f2a6ae09250ebadb3dff0728e6bc88da15d56e0d665d22f675701eb3bc09` |
| [bbsem-engineering-win64](https://github.com/hassan-anari/Blueberry/actions/runs/48366354570/artifacts/16318469007) | `bbsem.exe`, `bbsem_tests.exe`, `bb_sem_shenavasanj.dll`, `bbss_fake.dll`, `sem_pkg_probe.exe`, fake fixture, runtime engineering ZIP (no model weights) | `sha256:d07350a7…6ff0224` | zip `e16df0099b529caec3d81418ab13bec35297a4b0325286a516ba8254c12c1581` |
| [tb016-ort-comparison-plugin](https://github.com/hassan-anari/Blueberry/actions/runs/48366354570/artifacts/16318157991) | `bbss_ort.dll`, ORT MIT licence + ThirdPartyNotices (TB-016 only) | `sha256:0e3b9120…0130a8` | — |
| [semantic-references-json](https://github.com/hassan-anari/Blueberry/actions/runs/48366354570/artifacts/16312974267) | Linux references: ONNX hashes, upstream-tokenizer ids, Python-ORT FP32/INT8 scores, pip freeze | `sha256:de362365…2e00f0` | — |

Binary SHA-256 (from SHA256SUMS.txt): `bbsem.exe` `1963cf607a03669a4c2be128b50f0d2ceae66b4a510ab1f71ecf4610ccbcfb0e` (175 597 B); `bb_sem_shenavasanj.dll` `c2f6530de16413730a3b34f46d57e8351635479f106439453b1c5e8732026de9` (18 403 328 B); `bbsem_tests.exe` `f8d5c65337931b94bca38d806593318a4645c1b5089b4ae3ab77450363b14db9`; `bbss_fake.dll` `0176bd788636ee74198cf5dec0684b35dbd1a4c457b45572f76a292da56aa7f3`; `sem_pkg_probe.exe` `d97b7e2aa1829f3d298aa699fd1a2fd6985e5851f0701ffce970189b30df9f57`.

No artifact contains model weights (the assemble step fails on any `.onnx` > 1 MB, `.safetensors`, `.pt` or file > 50 MB).

## Results

| # | Requirement | Evidence | Result |
|---|---|---|---|
| 1 | Tract plugin compiles (`bail!` fix, no dependency change) | WIN-CI `cargo build --release --locked`, Rust 1.100.1 MSVC, static CRT (`ev/cargo_build.txt`) | **PASS** |
| 2 | Frozen model hashes | LINUX-CI conversion with PR #8 `reference.py`: FP32 `189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2`, INT8 `ae0fce4fb1f818bac30efeaa7af2a2c3ecc1bd47947c69a8a7e71380a3694168` = frozen pins (`ev/onnx_sha256.txt`, `int8_pin.txt`); WIN-CI re-hash of the delivered files identical (`ev/model_files.txt`); upstream snapshot verified against `model/PIN.txt`; regenerated FP32 reference vs committed PR #8 FP32 max \|Δ\| 2.98e-7 | **PASS** (hash files inspected for runs 48350987070, 48362467988 and 48366354570; all identical) |
| 3 | Native build, static, dependency closure | WIN-CI MinGW-w64 UCRT GCC 16.2.0; imports only KERNEL32/ntdll/bcryptprimitives/api-ms-win-crt-* (no libgcc, winpthread, MSYS, vcruntime) (`ev/dll_imports.txt`) | **PASS** |
| 4 | Component tests T01–T19 (fake provider) | WIN-CI `ev/component_tests.txt` 19/19; LOCAL 19/19 | **PASS** |
| 5 | Production pins reject non-pinned model | WIN-CI exit 14 = E_INCOMPATIBLE (`ev/prod_pin_rejects_fake.txt`) | **PASS** |
| 6 | Rules-only, no model/runtime, isolated folder, PATH = Windows | WIN-CI rules parity vs PR #8 Windows 115/115, 0 base mismatches, 21 examples changed by documented R1–R4; deterministic repeat (`ev/rules_parity.txt`) | **PASS** |
| 7 | Tokenizer parity vs upstream HF tokenizer | WIN-CI 115/115 + 36/36 identical ids and word maps (`ev/tokenizer_parity.txt`) | **PASS** |
| 8 | Model inference + word alignment (gating) | WIN-CI G1 native ORT FP32 vs Python ORT FP32 5e-6; G2 J4 5e-6; G3 Tract FP32 vs PyTorch FP32 5.1e-6; G4 Tract vs ORT FP32 multi-window 1e-5 (tol 1e-4); G5/G6 Tract vs ORT INT8 0.0329/0.0271; G7 Tract INT8 vs FP32 0.0338; G8 ORT INT8 vs FP32 0.0356 (tol 0.05); G9 Tract determinism 0.0; all with 0 top-word changes, 0 null mismatches, identical word lists (`ev/model_parity.txt`) | **PASS** |
| 8i | Cross-machine INT8 (informational) | I1 native ORT INT8 vs Python ORT INT8 (Linux runner) 5e-6; I2 Tract INT8 vs PR #8 Windows Tract INT8 0.0 (exact). Earlier on an EPYC 9V45 runner: 0.0307 / 0.0303 — INT8 kernels are ISA dependent, so these do not gate | RECORDED |
| 9 | Machine-assisted semantic metrics (AI-authored references, not human) | WIN-CI `ev/semantic/semantic_results.md`: Pearson vs FP32 Rules 0.769, Tract 0.9999, ORT 0.9998; P@K vs machine ref Rules 0.601, Tract 0.749, ORT 0.747, FP32 0.741 | RECORDED (not human acceptance) |
| 10 | Lifecycle with the real model | WIN-CI Tract and ORT: cancel before load E_CANCELLED; cancel during 2 200 words E_CANCELLED (0.3 / 0.8 ms); 2 of 4 admitted, 2 E_BUSY; unload refused with active work and owned results, OK after release (`ev/lifecycle_*.json`) | **PASS** |
| 11 | TB-016 benchmarks, threads 1/2/4, same inputs | WIN-CI `ev/bench/*.json`; see RUNTIME_COMPARISON.md | **PASS** (measured) |
| 12 | Repeated load/analyse/unload memory, 8 cycles | WIN-CI `ev/bench/cycles_*.json`: unload refused while owned, OK after release, every cycle; private after unload Tract 3.54→9.34 MiB, ORT 3.45→4.87 MiB | **PASS** (behaviour); growth recorded, not concluded |
| 13 | Real package manager | WIN-CI P01–P11 (`ev/pkg_probe.txt`): untrusted signer refused, test key accepted, offline import active, verify, idempotent re-import, tampered archive / altered manifest refused, bbsem loads the PM-installed package, PM removal, AUTO falls back to Rules labelled rules | **PASS** (test-trust build only) |
| 14 | Offline + clean extraction | WIN-CI outbound firewall block on `bbsem.exe`, PATH = Windows only, env scrubbed: Rules and model analysis ran (`ev/offline_clean.txt`) | **PASS** |
| 15 | Dependency licence inventory | WIN-CI regenerated, 110 crates, 0 outside allow list (`ev/license_inventory.*`) → DEPENDENCY_LICENSE_INVENTORY.md | **PASS** |
| 16 | Contract CI | `contracts-v1` on `1829bfac`: push run [48366354634](https://github.com/hassan-anari/Blueberry/actions/runs/48366354634) and PR run [48366368187](https://github.com/hassan-anari/Blueberry/actions/runs/48366368187) | **PASS** (no shared contract files changed) |

## Not run / out of scope

- Owner physical machine benchmark: **NOT RUN** (CI vCPUs only).
- Human-labelled semantic quality: **NOT RUN** (references are machine-assisted).
- Production signing, publication of the model package, `semantic@1` public capability, production activation, merge: **out of scope / not done**.
- Long soak (>8 cycles) memory behaviour: **NOT RUN**.

## Reproduce

```
# Windows acceptance (same workflow as the evidence run)
gh workflow run phase06-semantic --ref phase06/semantic -f bench_runs=7
# Local (Linux) component tests
cmake -S engines/semantic -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build
build/bbsem_tests engines/semantic/tests/fixtures build/bbss_fake.so /tmp/semtests contracts/v1/fixtures/native
# Tract plugin
cargo build --release --locked --manifest-path engines/semantic/providers/tract/Cargo.toml
# Licence inventory
python engines/semantic/ci/license_inventory.py engines/semantic/providers/tract inv.json inv.md
```
