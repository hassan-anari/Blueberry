# G-4 classifier controls — executed 2026-12-10T10:25Z (QA sandbox, Python 3.12.16; classifier is pure Python, platform-independent)

- Classifier under test: `tools/ci/dll13_classify.py` at `097c4b9`, SHA-256 `30589b5a941b96c6467fb490417e0629422de8b3a7d18ab5d0ec3f3d71457e38` (unmodified)
- Base logs: run 48520501096 — ASan job 149061847817 `cr002-linux-sanitizers-1` (16392577042) `ctest.log` SHA-256 `32f19591d29fb5792000b2a77af64e43d36607a280316aab96577a146265defb`; native job 149061847396 `cr002-linux-native-1` (16393115399) `ctest.log` SHA-256 `0a03dbb79be310e96b7268e2a8e5f4be794da140e5a604cedf8245f480951098`
- Controls predeclared at `477668a` (expected outcomes fixed before execution); executed once.

| Control | Expected | Classifier | Verdict |
|---|---|---|---|
| P1 real ASan log unmodified (DLL-13 only, flat, +4.69 MB) | SANITIZER-DIAGNOSTIC | SANITIZER-DIAGNOSTIC (rc 0) | as expected |
| P2 real strict linux-native log (all pass) | none | none (rc 0) | as expected |
| N1 AddressSanitizer report inside qa_dll | REFUSED | REFUSED (rc 1) | as expected |
| N2 LeakSanitizer report | REFUSED | REFUSED (rc 1) | as expected |
| N3 UBSan runtime error | REFUSED | REFUSED (rc 1) | as expected |
| N4 unrelated test failed | REFUSED | REFUSED (rc 1) | as expected |
| N5 unrelated test crashed | REFUSED | REFUSED (rc 1) | as expected |
| N6 unrelated test timed out | REFUSED | REFUSED (rc 1) | as expected |
| N7 second qa_dll check failing (DLL-12) | REFUSED | REFUSED (rc 1) | as expected |
| N8 qa_dll STRICT failure (BLOCKED check in an implemented suite) | REFUSED | SANITIZER-DIAGNOSTIC (rc 0) | **CLASSIFIER DEFECT** |
| N9 qa_dll BLOCKED check hidden behind DLL-13 | REFUSED | SANITIZER-DIAGNOSTIC (rc 0) | **CLASSIFIER DEFECT** |
| N10 growth above 8 MiB cap | REFUSED | REFUSED (rc 1) | as expected |
| N11 thread growth | REFUSED | REFUSED (rc 1) | as expected |
| N12 handle growth | REFUSED | REFUSED (rc 1) | as expected |
| N13 module growth | REFUSED | REFUSED (rc 1) | as expected |
| N14 no growth but DLL-13 failing | REFUSED | REFUSED (rc 1) | as expected |
| N15 retention line missing | REFUSED | REFUSED (rc 1) | as expected |
g4_controls=15/17 as expected
