# PH06-J-MODEL02 — bounded runtime and performance closure: criteria (declared before any J-MODEL02 run)

Continues PR #82 from executable `2023e250280d3659e912060b94ca20931fce8e71` / records `8a112bc`. F2 quality result
(C1 int8w, run 48562110849) accepted as engineering evidence; no quantization search, training, threshold relaxation,
corpus or reference-policy change, and no repeated favourable-result selection.

## Decision 1 — ORT format: feasibility first (no run needed to decide)
QA4 (unchanged): highlight ≥ 99 %, strict top-1 ≥ 97 % vs the same-machine FP32 reference on the frozen 321 cases;
ORT ≥ 10× Tract for the 8-word and the 220-word input at 4 threads; peak working set ≤ 110 % of Tract; exact verified
model identity. Tract INT8 peak WS on the F2 families: 327.1 MiB (A, EPYC 7763) and 327.2 MiB (B, Xeon 8573C) →
footprint cap **359.8 MiB**. Tract 8-word p50 at 4 threads: 738.7 ms (A) / 1 032.9 ms (B) → ORT cap **73.9 / 103.3 ms**.

An ORT-format file changes the container, not the operators or the weights: it keeps the graph semantics of its source
model, and "direct bytes" (session uses the verified buffer for its lifetime) removes the second copy, so the
session's peak is bounded below by the bytes of the weights it must hold.

| Semantics (F2 status) | Weight bytes that must stay resident | vs 359.8 MiB cap | 8-word p50 at 4 thr (measured) | vs cap | Feasible? |
|---|---|---|---|---|---|
| C1 int8w (F2 PASS) | 405 067 298 B = **386.3 MiB** (+ runtime, arenas) | exceeds by ≥ 26.5 MiB before any runtime memory | 257.3 ms (A) / 330.6 ms (B) | 3.5× / 3.2× too slow | **No** |
| FP32 reference (F2 reference) | 649 245 700 B = 619.2 MiB | exceeds by ≥ 259 MiB | 15.7 / 18.4 ms | passes | **No** (footprint) |
| current INT8 / C2 int8pc | 163 MB → 276 MiB measured peak (ORT format, direct) | passes | 23.4 / 9.4 ms | passes | **No** (F2 FAIL: these are not the accepted semantics) |

Kernel speed is unaffected by the container: int8w's MatMulNBits (8-bit, accuracy_level 0) dequantises weights in
FP32 compute every run; raising accuracy_level or prepacking to FP32 changes the numerics or the resident bytes
(back toward FP32's 619 MiB), i.e. new semantics or a footprint failure.
**Conclusion declared before running anything: no ORT-format artefact of the accepted semantics can satisfy QA4 on
footprint (int8w bytes alone exceed the cap), and int8w also misses the 8-word speed cap by > 3×. Therefore no
ORT-format candidate is created or evaluated (authorization is not used), per "establish feasibility first".**

## Decision 2 — static-CRT ONNX Runtime (one recorded run, `phase06-semantic-model-ortstatic`, dispatch only)
Gates:
- R1 provenance recorded: release tag `v1.32.0` commit, `cmake/deps.txt` SHA-256, VS/MSVC/CMake/Python versions,
  exact build flags (`--enable_msvc_static_runtime`, Release, shared lib, no tests), output SHA-256 and size.
  Bit-for-bit rebuild reproducibility is NOT claimed unless a second independent build is run (not planned).
- R2 dependency closure: `onnxruntime.dll` imports (incl. delay imports) contain no `vcruntime*`, `msvcp*`, `concrt*`,
  `vcomp*`, `ucrtbase`, `api-ms-win-crt-*`; every non-API-set import exists in System32.
- R3 package admission on Windows through the real package manager (test trust), real trust gate, real host:
  `runtime.semantic-ort` = `bbss_ort.dll` + static `onnxruntime.dll`, no `runtime.vcredist-x64`, imports declared as
  system imports from the PE tables; must import and lease without OD-7 refusal and without any trust bypass, and
  sem_svc_probe ort O00–O04 must PASS. Because some Windows builds ship their own `onnxruntime.dll` in System32, the
  package carries the static runtime under the unique base name `bb_onnxruntime_mt.dll` (bytes unchanged; nothing
  imports it by name — the plugin reaches `OrtGetApiBase` only through `runtime_symbol`). This avoids a name collision;
  it does not weaken OD-7, which still refuses any packaged file whose name matches a System32 file.
- R4 runtime-identity equivalence on the frozen 321 cases (same machine): int8w and FP32 under the official and the
  static runtime with QA's unchanged `qa_int8.py`; the F2 gates recomputed entirely on the static runtime
  (FP32-static vs int8w-static) must still PASS (≥ 99 % / ≥ 97 %). Differences between runtimes are reported as found.
- R5 latency/peak at 4 threads, int8w and FP32, official vs static (one run each) — informational for QA4.
Redistribution (MIT ORT; static MSVC runtime terms; third-party notices) is recorded separately, not decided.

## Lifecycle — process-pinned runtime (same run)
- L1 `unload_policy: "process"` runtime manifest admitted under the existing host policy (OD-8).
- L2 30 load/analyse/unload cycles through the services route: every call OK, session closed each cycle (unload OK),
  runtime lease released each cycle; bounded = private bytes growth over the second half (cycle 15 → 30) < 8 MiB.
- L3 the same 30 cycles with `unload_policy: "lease"` for comparison (informational).
- The ONNX handoff on the services route uses the host's verified view directly (no second private copy) when the
  host provides a view; larger files stream into one private buffer.

## Delivery
`FINAL-SEMANTIC-MODEL-ENGINEERING-CLOSURE`: each gate separately; the optional model remains unavailable unless every
gate passes (QA4 cannot pass per Decision 1, so it remains unavailable).
