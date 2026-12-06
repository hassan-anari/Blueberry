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

**Windows x64 CI** (run 47660968279, 2 threads, 115 texts): INT8 mean 61.31 ms/text, FP32 run mean 20.45 ms/text (see note), hybrid 61.99 ms, rules 0.01 ms.
Note: the FP32 figure is lower than INT8 on the AVX2 runner — tract's FP32 matmul kernels are better optimised there than its dynamic-INT8 path.
Thread scaling, cold load and memory from the Windows benchmark step: GATE_REGISTER.md / PERFORMANCE_REPORT.md (from the re-run).

## Recommendation

INT8 as the provisional optional model: 4x smaller download than FP32 with Pearson 0.9999 to FP32 and equal P@K. If Windows latency matters more than download
size, FP32 is a valid alternative; no material quality issue found. Model is never bundled with the core app (artifact D is separate). Offline: the plugin and model
need no network once extracted.
