# G-4 independent classifier controls (C-1 closure, PH03-INT03)

| File | Provenance |
|---|---|
| `g4_controls.py` | byte copy of `qa/phase03/cr002-interop/g4/g4_controls.py` at PR #75 head `9817c341939b0f8a4e48f7f5e4f76349262e4b74` (QA-owned, unmodified; sha256 `8382628bb2428f3b2d588819fdfdd5565fe1b9f26cfa714b21d4abb95faa63e9`) |
| `run48520501096_asan_ctest.log.gz` | `evidence/ctest.log` of artifact 16392577042 `cr002-linux-sanitizers-1` (run 48520501096, job 149061847817, source `097c4b9`; artifact zip sha256 `e6ef3b22…434b`); gzip -n -9 |
| `run48520501096_native_ctest.log.gz` | `evidence/ctest.log` of artifact 16393115399 `cr002-linux-native-1` (same run; zip sha256 `a69b9a9b…26a6`); gzip -n -9 |

`SHA256SUMS` pins the uncompressed logs. The CI gate (`phase03-cr002-linux.yml`) runs `tools/ci/test_dll13_classify.py`
and `g4_controls.py` against `tools/ci/dll13_classify.py` and refuses to use the classifier unless the self-test passes
and the controls are exactly 17/17. Unmodified `097c4b9` classifier: 15/17 (N8, N9 classified away = C-1);
corrected classifier: 17/17.
