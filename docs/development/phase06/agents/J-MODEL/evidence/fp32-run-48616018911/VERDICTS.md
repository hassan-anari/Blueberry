| Id | Verdict | Detail |
|---|---|---|
| J00 | PASS | measure process: packages prepared by a separate process (runtime.semantic-ort = bbss_ort + static-CRT ORT, NO VC++ package; FP32 model data package; engineering host module) found in the real PM root — model bb.semantic.shenavasanj-fp32 manifest e048c6e1427f9b90e299fc78ef5c36a1ebcb9801e8a87cb7ffb58 |
| J01 | PASS | R1 on-demand: host + component up, no model loaded, no model memory — OK loaded=0 active=0 leases=0 / H0 ws 7.2 MiB, private 2.4 MiB, peak 7.3 MiB |
| J02 | PASS | F1 explicit model request with no model: error, no result object (no silent Rules) — E_UNAVAILABLE result=none ms=0.1 semantic model not loaded (Rules remains available) cancel_latency_ms=-1.0 |
| J03 | PASS | F3 AUTO (host-internal): Rules with a visible fallback reason — OK provider=rules variant=- fallback=model not loaded ms=0.0 words=8 model_scored=0 digest=29b66619fbb4eff1 cancel_latency_ms=-1.0 |
| J04 | PASS | F2 explicit Rules: provider rules, no fallback reason — OK provider=rules variant=- fallback=- ms=0.0 words=8 model_scored=0 digest=66198f8c1a1ee3a7 cancel_latency_ms=-1.0 |
| J05 | PASS | C1 cancel before load: E_CANCELLED, nothing loaded — OK loaded=0 active=0 leases=0 |
| J06 | PASS | E2 load-time admission (forced: required available memory above this machine's): E_NOMEM before any byte read, Rules-capable — OK loaded=0 active=0 leases=0 |
| J07 | PASS | F1 after a refusal: explicit model request still errors with no result — E_UNAVAILABLE result=none ms=0.0 semantic model not loaded (Rules remains available) cancel_latency_ms=-1.0 |
| J08 | PASS | after the refusal an explicit Rules request is served (provider rules) — OK provider=rules variant=- fallback=- ms=0.0 words=8 model_scored=0 digest=66198f8c1a1ee3a7 cancel_latency_ms=-1.0 |
| J09 | PASS | E1 device suitability (forced: required total memory above this machine's): E_NOMEM — OK loaded=0 active=0 leases=0 |
| J10 | PASS | load with the product admission values (2048 MiB available, 7168 MiB total): FP32 loads through exact pin + leased static runtime — OK loaded load_ms=8950.4 wall_ms=8950.4 |
| J11 | PASS | first 220-word analysis: model output (provider shenavasanj, fp32, every word model-scored) — OK provider=shenavasanj variant=fp32 fallback=- ms=378.8 words=220 model_scored=220 digest=48c26d79e2418993 cancel_latency_ms=-1.0 |
| M1 | PASS | model-attributable peak (process peak after load + first 220-word analysis - WS before load) <= 1700 MiB — 1563.7 MiB (peak 1571.1, before load 7.3) |
| L1 | PASS | 8-word analysis p50 < 100 ms (services route, 4 threads, warm, 9 runs) — p50 14.40 ms, p95 23.40 ms |
| L2 | PASS | 220-word analysis p50 < 2000 ms (same) — p50 365.30 ms, p95 378.20 ms |
| M2 | PASS | loaded steady state: WS increment after settle <= 800 MiB — 660.2 MiB (ws 667.5, before load 7.3) |
| J12 | PASS | Q2 input: fa001 model scores through the services route (compared with the path route by the workflow) — OK fp32 0.077961415 0.826134086 0.891517997 0.641045094 0.120232344 0.823731780 0.738467216 0.028564572 0.748574078 0.320921540 0.899912119 0.408670455 |
| J13 | PASS | P2 two concurrent 220-word model analyses on one loaded session: both model output — OK OK provider=shenavasanj variant=fp32 fallback=- ms=655.4 words=220 model_scored=220 digest=48c26d79e2418993 / B: OK provider=shenavasanj variant=fp32 fallback=- ms=702.8 words=220 model_scored=220 digest=48c26d79 |
| C2 | PASS | cancel 50 ms into a 2200-word analysis: E_CANCELLED, no result, within 1000 ms of the request — E_CANCELLED result=none ms=53.5 analysis cancelled cancel_latency_ms=0.1 |
| J14 | PASS | after cancellation the loaded model serves the next request — OK provider=shenavasanj variant=fp32 fallback=- ms=14.1 words=8 model_scored=8 digest=ced84be1fdbdef0b cancel_latency_ms=-1.0 |
| C3 | PASS | cancel-and-unload with an analysis in flight: OK, unloaded, analysis cancelled — OK unload_ms=29.1 analysis=[E_CANCELLED result=none ms=48.3 analysis cancelled] loaded=0 |
| L4 | PASS | unload (session + runtime lease) <= 2000 ms — OK in 25.7 ms |
| M5 | PASS | release: private bytes after unload <= private before first load + 64 MiB — 19.9 MiB after unload vs 2.4 before load (+17.5) |
| R2 | PASS | bounded retention: 20 FP32 load/analyse/unload cycles, every call OK, private growth cycle 10 -> 20 < 8 MiB — policy process, 20 cycles: cycle 1 21.1, cycle 10 22.4, cycle 20 25.8, max 26.2 MiB (growth 3.4) |
| M3 | PASS | full host-process peak over the whole sequence (incl. two concurrent analyses) <= 1900 MiB — 1571.1 MiB |
| M4 | PASS | combined machine budget M3 + 50 MiB UI + 128 MiB concurrent ASR <= 2100 MiB (arithmetic) — 1749.1 MiB |
| Q1 | PASS | {"label": "Q1 static-CRT ORT FP32 vs PyTorch FP32 (frozen reference, G3 tolerance)", "examples": 115, "words_compared": 1152, "max_abs_diff": 5.2e-06, "worst": "fa115[14] مطمئن", "tolerance": 0.0001, "top_word_mismatch": 0, "null_mismatch": 0, "failures": 0, "first_failures": []} |
| Q2 | PASS | max_abs_diff 4.906e-06 |
| I1 | PASS | download 609124781 B, installed 674916008 B |
