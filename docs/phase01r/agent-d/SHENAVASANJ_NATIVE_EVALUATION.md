# ShenavaSanj native evaluation

Model: https://huggingface.co/Reza2kn/ShenavaSanj-v1.0 @ `c1f2c771b50e3febf38c095d2c2093063128e195` (`shenavasanj/PIN.txt`).
Architecture: BERT-style encoder + per-token regression head; 162,842,113 parameters (encoder 162,841,344 of which embeddings 77,196,288; head 769).
Tokenizer: WordPiece (vocab sha `8d960672…`), trained `max_length=64`, 512 position embeddings.

## Pipeline (reproducible, no weights in Git)

1. Dev-time (Linux CI job "ShenavaSanj FP32/INT8 ONNX", Python/torch/onnxruntime): download pinned revision → export FP32 ONNX →
   ORT dynamic INT8 quantisation → parity vs PyTorch → `onnx_census.py` → SHA-256 → internal artifact.
2. Runtime: `engines/shenavasanj_tract/` Rust cdylib on tract (static CRT on Windows, imports only KERNEL32/ntdll/bcryptprimitives), loaded by
   libbbsi on demand; native C WordPiece tokenizer (115/115 identical ids and word maps vs HF, Windows CI).

## Artifacts and hashes (CI run 47660968279)

| File | Bytes | SHA-256 |
|---|---|---|
| shenavasanj_fp32.onnx | 649,245,700 | 189cd1a588b9c7c18bb564a51638d0a5c65646d6d3aa4342a75e3eee89e3f6c2 |
| shenavasanj_int8.onnx | 163,044,341 | ae0fce4fb1f818bac30efeaa7af2a2c3ecc1bd47947c69a8a7e71380a3694168 |

Byte sizes are identical to the previous agent's conversion. ORT parity vs PyTorch (Linux x64 CI): FP32 max |Δ| 0.0, INT8 max |Δ| 0.0275 (mean of per-text max 0.0123).

## Why INT4 (362,599,538 B) is larger than INT8 (163,044,341 B)

The INT4 path used ORT `MatMulNBits` (block-wise 4-bit, block 32) which quantises **only MatMul weights** (≈ 85.6 M params → ~43 MB + scales).
The word/position embeddings (77.2 M params, 47 % of the model) are `Gather` inputs and stay **FP32** (≈ 309 MB). 309 + 43 + scales ≈ 362 MB,
matching the file. Dynamic INT8 quantises all weights including the embedding table to 1 byte/param ≈ 163 MB. INT4 therefore gives no size benefit
here and was not carried into the Windows pipeline (the CI INT4 step is skipped because `onnx_ir` is not installed; no further compression work done, per scope).

## Performance

Previous agent, **Linux aarch64** (2 threads, `results/shenavasanj/sem_bench_local_aarch64_int8_t2.json`): cold load 1.305 s, first short 49.6 ms,
warm short (8 words) 40.98 ms, warm long (220 words) 1081.1 ms, peak 350 MB, loaded 264 MB, after unload 165 MB.

**Windows x64 CI** (run 47663681173, source 9cceb5d, windows-2025 runner, `results/windows_ci_run2/semantic/`):

| Variant | threads | load ms | warm short (8 w) ms | warm long (220 w) ms | peak WS MB | WS after unload MB |
|---|---|---|---|---|---|---|
| INT8 | 1 | 1492 | 2512.8 | 56953 | 346 | 2.9 |
| INT8 | 2 | 1477 | 1286.6 | 29281 | 346 | 7.8 |
| INT8 | 4 | 1420 | 728.9 | 16860 | 346 | 9.3 |
| FP32 | 2 | 1021 | 31.3 | 940 | 1323 | 8.7 |

Parity on Windows (115 texts, vs committed PyTorch FP32): INT8 Pearson 0.9999, top-30 % 0.9928, max |Δ| 0.0338, P@K 0.7487; FP32 identical to reference (1.0);
word alignment 115/115 for every provider. Lab `--auto` with the model: analysis, unload (WS 226 → 40 MB), reload, edit during analysis, re-analysis all pass.

**Material issue found: INT8 latency on Windows x64.** On this runner tract's dynamic-INT8 path is ~40x slower than FP32 (1.29 s vs 31 ms per short caption,
29 s for a 220-word text) and scales roughly linearly with threads, i.e. it runs a generic (non-SIMD) integer kernel. An earlier run on another runner
(47660968279) measured a mean of 61 ms/text for the same INT8 model, so the slowdown depends on the runner CPU's instruction set — it must be measured on the
owner's PC. The previous agent's ARM64 INT8 figures (41 ms short) used tract's NEON int8 kernels.

## Recommendation (revised by Windows evidence)

- Quality: INT8 ≈ FP32 (no quality reason to prefer FP32).
- Windows x64 latency: FP32 is the only variant that was fast on every runner (31 ms short / 0.94 s long), at the cost of a 649 MB download and 1.3 GB peak memory.
- Provisional: keep **INT8 as the package format** (artifact D, 163 MB) **only after** confirming acceptable latency on the owner's PC with
  `bbsi sem-bench`; if it is slow there, ship FP32 or run the INT8 model through ONNX Runtime (ORT INT8 measured 3.9 ms on the Linux x64 conversion job)
  — a runtime decision for the Unified Foundation, not another compression study. Rules remain the default without any model.
- Unload returns the process to ~8 MB above baseline (in-process plugin is acceptable; no isolated worker needed on this evidence).
