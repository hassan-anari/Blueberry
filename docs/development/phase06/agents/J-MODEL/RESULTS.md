# PH06-J-MODEL01 — results (optional Semantic model V1 closure)

Engineering evidence only. Rules remains the default path. Nothing here is a model acceptance by a human Persian
reviewer, a physical-machine result, a redistribution clearance, a signing decision or a release/activation decision.

## 1. Runs and exact identities
| Item | Identity |
|---|---|
| F2 run | [48562110849](https://github.com/hassan-anari/Blueberry/actions/runs/48562110849), workflow_dispatch, source `75220dd6ca1d96f7a62c6675980b859b7c56c6bb` (criteria `F2_CRITERIA.md` committed at `29cd8b9` before any measurement; amendment A1 before any measurement). The only earlier F2 run, 48560587453, stopped in `convert` (C1 pin mismatch) and measured nothing. |
| Jobs | convert 149206966912 · eval-a 149208081236 · eval-b 149225913186 (same family as a: recorded the CPU, measured nothing) · eval-c 149226248009 · verdict 149247048754 — all SUCCESS |
| Artifacts | eval-a 16416475684 `sha256:1a2122b981d03d8faa1e3a5d032d6b51a62350f8819bdde86cf2b62336f56062` · eval-b 16416216900 `sha256:2654ee0f…3025abf` · eval-c 16418318163 `sha256:ec653a93d14fa26c4b9e6ca70a6941486b88af5fe2d66f44d3889068c4be1b4d` · summary 16417849845 `sha256:4a2c0575ebd8bea2b61d4bfdea0667c03c06c1302ffec7793dac932e510545ff` · refs 16412698004 `sha256:2241dbff…144b7a` (JSON/text only; no weights) |
| CPU family A | AMD EPYC 7763 (Zen 3 "Milan"), 4 logical, ISA avx2/fma/f16c (no AVX-512, no VNNI), Windows Server 2025 (eval-a; eval-b landed on the same model and skipped) |
| CPU family B | Intel Xeon Platinum 8573C (Emerald Rapids), 4 logical, ISA avx2 + avx512f/bw/vl + **avx512vnni** (eval-c). Family key `model:intel-r-xeon-r-platinum-8573c` (the table's Intel regex is case-sensitive and missed the upper-case name; the key is still distinct from A, which is all the rule needs). |
| Model snapshot | ShenavaSanj-v1.0 @ `c1f2c771…` (PIN.txt verified) |
| FP32 reference | `189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2`, 649 245 700 B (reproduced in CI) |
| C1 `int8w` | `a5dfc3e7695f2d881a6b9f4cd120717be32ea093c6ed70c9df0de4a9f2009e50`, 405 067 298 B (MatMulNBits 8-bit, block 32, symmetric, accuracy_level 0; embeddings FP32) |
| C2 `int8pc` | `fad041ca27f0d82bf29afafa0bc939cfac8feada8cb6a8ca85547c8538be7aa1`, 163 459 425 B (dynamic QInt8 per-channel) |
| Current INT8 (context, not re-scored) | `ae0fce4f…4168`, 163 044 341 B |
| Vocab | `8d960672…3a3c`, 1 215 509 B |
| Corpus | `eval/f2_corpus_321.jsonl` `4d75ec1a…c366` = QA #58 refs `all_cases.jsonl`; regenerated in CI and compared (PASS) |
| Runtime | ONNX Runtime 1.32.0 win-x64 official zip `aaa1d04f…d127`, `onnxruntime.dll` `348c3d29…f042`; bundle with app-local VC++ closure (engineering path route), 4 threads |
| Binaries (family A / B) | built from the same source with the locked MSYS2 UCRT64 toolchain (not bit-reproducible: PE timestamps): `bbsem.exe` `8eaa8388…5714` / `f107d6da…c551`; `bbss_ort.dll` `965ad72c…4246` / `49e59679…e8009`. Component tests 24/24 PASS on both. |
| Measurement tool | QA's `qa_int8.py` and `qa_cycles.py`, blob-identical to QA head `0bdc47f` (checked in each run) |

## 2. F2 objective quality (pre-declared gates, one recorded run per candidate per family)
| Candidate | Family | Highlight agreement (≥ 99 %) | Strict top-1 (≥ 97 %) | max / p99 \|Δ\| | 0.62 crossings | Verdict |
|---|---|---|---|---|---|---|
| **C1 int8w** | A Zen 3 | **99.955 %** (2 flips / 4 443) | **99.688 %** (1 / 321) | 0.0034 / 0.0020 | 1 | PASS |
| **C1 int8w** | B Emerald Rapids | **99.955 %** (2 / 4 443) | **99.688 %** (1 / 321) | 0.0034 / 0.0020 | 1 | PASS |
| C2 int8pc | A Zen 3 | 93.293 % (298 flips) | 75.389 % (79 changes) | 0.416 / 0.239 | 504 | FAIL |
| C2 int8pc | B Emerald Rapids | 98.695 % (58 flips) | 97.819 % | 0.076 / 0.015 | 10 | FAIL (highlight) |

Null alignment 0 mismatches everywhere; all 321 cases, no word-list mismatch. **Objective quality verdict: C1 int8w
PASSES F2 on two CPU families (identical results on both); C2 int8pc FAILS on both.** C2's collapse on Zen 3 is the
known u8×s8 saturation of non-VNNI AVX2 integer kernels with full-range per-channel weights (it is much better on the
VNNI CPU); it confirms the integer-kernel path is ISA-sensitive, while C1 (FP32 compute) is bit-identical across the two
families. No reference, corpus, policy, threshold or tie-band change; no training.

## 3. Runtime / memory (same runs; QA4/QA5 criteria unchanged)
Bench = `bbsem bench`, 7 warm runs, separate processes; ms = p50.

| Model | Family | 8 w @4 thr | 220 w @4 thr | Loaded private | Peak WS | Tract INT8 @4 (ref) 8 w / 220 w / peak |
|---|---|---|---|---|---|---|
| FP32 | A | 15.7 ms | 424.7 ms | 654 MiB | 1 570 MiB | 738.7 ms / 16 862 ms / 327 MiB |
| FP32 | B | 18.4 ms | 328.3 ms | 654 MiB | 1 570 MiB | 1 032.9 ms / 23 474 ms / 327 MiB |
| C1 int8w | A | 257.3 ms | 1 809.5 ms | 422 MiB | 1 104 MiB | |
| C1 int8w | B | 330.6 ms | 2 116.7 ms | 422 MiB | 1 104 MiB | |
| C2 int8pc | A | 9.4 ms | 237.6 ms | 191 MiB | 425 MiB | |
| current INT8 | A / B | 23.4 / 28.6 ms | 674.8 / 358.1 ms | 190 MiB | 424 MiB | |

QA4 (ORT ≥ 10× Tract for both inputs at 4 threads, peak WS ≤ 110 % of Tract, same machine):
- **C1 int8w: FAIL** — speed 2.9× (8 w, A) / 3.1× (8 w, B); 220 w 9.3× (A) / 11.1× (B); peak WS 337 % of Tract.
  MatMulNBits with accuracy_level 0 dequantises every weight per run on these CPUs: C1 is 6–16× slower than FP32.
- **FP32: speed PASS** (8 w 47× / 56×, 220 w 40× / 71×), **footprint FAIL** (1 570 MiB = 480 % of Tract; 649 MB download).
- Current INT8 / C2: footprint FAIL (130 %); quality already FAIL.
- **Runtime/memory verdict: no model variant meets QA4 as declared.** The only F2-passing candidate fails QA4 speed
  (8-word input) and footprint; FP32 fails footprint.

### Memory diagnosis (ort_mem_probe, fresh process per mode, int8 unless stated; both families equal within 1 MiB)
| Handoff | Peak WS | After load | Verdict |
|---|---|---|---|
| copy = today's ABI-3 verified buffer → CreateSessionFromArray | 420 MiB | 199 MiB | the reported 424 MiB = 172 MiB verified buffer + ~250 MiB session construction (protobuf + initializers + prepack) |
| copy + session.disable_prepacking | 420 MiB | 194 MiB | does not lower the peak (peak is before prepacking) |
| path load (runtime re-opens the file) | 264 MiB | 198 MiB | lower peak but **not F10-safe**; informational only |
| ORT-format model, verified bytes used directly for the session lifetime | **276 MiB (−34 %)** | 276 MiB | F10-safe (session runs on the verified bytes); needs a NEW pinned artefact identity (ORT-format conversion is not byte-deterministic: CI `f62e8d27…e745`, local `93f1c532…`) → owner decision; quality must be re-measured on the new artefact |
| int8w copy / fp32 copy | 1 099 / 1 565 MiB | 428 / 659 MiB | same mechanism scaled by model size |
The Foundation asset service view is itself a host-private verified copy, so adopting it does not change the peak.

Retention (QA5's 100-cycle runs, recorded): int8w CONTINUING ACCUMULATION on A and STABLE RETENTION on B; int8pc STABLE
(A) / INCONCLUSIVE (B); FP32 INCONCLUSIVE on both. The classification flips between families for the same model, so it
was diagnosed (bounded, one run per mode, runtime CI run 48570578348 at `2023e25`, Windows, AMD EPYC 7763):
- runtime DLL unloaded every cycle: private bytes after unload + HeapCompact + 1 s settle alternate between ~4 MiB and
  30–46 MiB and repeatedly return to ~4–5 MiB over 30 cycles (bimodal, reclaimed, no monotonic growth);
- runtime kept mapped (Foundation `unload_policy: process`): 17.6–23.2 MiB every cycle, no bimodality, a small upward
  drift of ~0.1 MiB/cycle over 30 cycles (not conclusive at that length);
- in-process session release without DLL unload returns to ~18 MiB on both families.
**Diagnosis: the retained block is tied to unloading/reloading onnxruntime.dll per cycle (deferred runtime teardown),
not to the session or the model bytes; it is not a monotonic leak in the observed window.** Safe mitigation within the
approved mechanisms: ship `runtime.semantic-ort` with `unload_policy: "process"` (OD-8) so the runtime maps once per
process; sessions still unload. Long soak NOT RUN.

## 4. Runtime closure (F4): Foundation 1.5.0 route adopted in the private component
`bbsem_ctx_load_model_services()` (new, separate spec; every existing caller unchanged): exact model pin through
`asset_acquire(PIN_EXACT [+ manifest pin] + content pin = compiled ONNX pin)`, descriptor/vocab/ONNX through verified
views or held-handle streaming, re-hashed against the compiled pins; runtime only through `runtime_acquire` +
`runtime_symbol` (plugin `bbss_*`, `OrtGetApiBase`) — no path, no LoadLibrary, no environment; runtime lease released
after the session closes (instance-owned, Amendment A). Product builds refuse the route (`E_UNAVAILABLE`); Rules,
manual overrides and projection digest v2 code paths untouched (component tests 24/24 on both F2 families and LOCAL).

`sem_svc_probe` through the REAL package manager (test trust), REAL trust gate and REAL host:
| Run | Platform | Fake route S00–S16 | Real ORT route O00–O04 |
|---|---|---|---|
| 48563422867 (`5ba318a`) / 48570578348 (`2023e25`) | Linux x64 | 17/17 PASS | **5/5 PASS** — ShenavaSanj INT8 via `runtime.semantic-ort` lease; fa001 scores equal the path route |
| same | Windows x64 (EPYC 9V45 in 48563422867; EPYC 7763 in 48570578348) | 17/17 PASS | **BLOCKED**: `runtime.vcredist-x64` import refused `BBF_E_UNSAFE … vcruntime140.dll shadows a system library of the same name (OD-7)`; System32 carries all four VC++ DLLs on the runner |
Refusals proven: absent version (E_MISSING, never substituted), package identity pin (E_CORRUPT), content pin (E_CORRUPT),
runtime absent (E_UNAVAILABLE), unknown library (E_INCOMPATIBLE), product build (E_UNAVAILABLE), Rules kept after each.

**Genuine blocker (owner decision):** OD-4 (a) shared `runtime.vcredist-x64` and OD-7 (no System32 shadowing) cannot both
hold on a Windows machine that already has the VC++ runtime in System32, and the package manager never accepts VC++
DLLs as system imports. On such machines no `runtime.semantic-ort` built on the official (dynamic-CRT) onnxruntime.dll
can be installed. Options: (B) ONNX Runtime 1.32.0 built from source with the static MSVC runtime (no VC++ imports;
new pinned runtime identity; CI cost), or an owner exception to OD-7 for the VC++ runtime package, or treating an
installed VC++ runtime as an approved system dependency (reverses F15). Not decided here.

## 5. Package / install requirements (if the owner proceeds)
- Core stays Rules-only; nothing is installed by default.
- Model data package (kind `semantic-model`, class model): `bb.semantic.shenavasanj-int8w` 1.0.0 = `shenavasanj_int8w.onnx`
  (405 067 298 B, `a5dfc3e7…9e50`) + `vocab.txt` + `bbsem-model.json` (variant `int8w`); exact pin. Production pins for
  `int8w` are currently engineering-only (`BBSEM_ENGINEERING_RUNTIME`); a product pin needs the owner's model decision.
- Runtime package `runtime.semantic-ort` 1.32.0 (kind runtime): `bbss_ort.dll` + official `onnxruntime.dll`;
  `unload_policy: "process"` recommended; VC++ dependency route blocked (§4).
- Download ≈ 405 MB model + ≈ 21 MB runtime (`onnxruntime.dll` 20 602 168 B, `bbss_ort.dll` ~32 KB); installed ≈ 427 MB; RAM: 422 MiB loaded, 1.1 GiB peak during load.
- Weights never committed or uploaded (checked in every run); model/runtime/VC++ redistribution (G11/D3, OD-4) open.

## 6. Gate summary
| Gate | Verdict |
|---|---|
| F2 objective quality | **PASS — C1 int8w** (2 families); C2 FAIL |
| QA4 speed / footprint (int8w) | **FAIL / FAIL** |
| QA4 (FP32, evaluated for completeness) | speed PASS / footprint FAIL |
| 424 MiB peak | diagnosed; safe F10-preserving reduction exists only with a new ORT-format artefact (−34 %) |
| 100-cycle retention | diagnosed: per-cycle runtime DLL unload; process-pinned runtime removes the bimodal block |
| F4 runtime trust route | Linux PASS end to end; **Windows BLOCKED by OD-4/OD-7** |
| Rules default, overrides, digest v2, private architecture | preserved |
| Human Persian quality, physical machine, redistribution, signing, activation | **NOT RUN / open** |
