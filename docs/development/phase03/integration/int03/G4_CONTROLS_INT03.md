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
| N8 qa_dll STRICT failure (BLOCKED check in an implemented suite) | REFUSED | REFUSED (rc 1) | as expected |
| N9 qa_dll BLOCKED check hidden behind DLL-13 | REFUSED | REFUSED (rc 1) | as expected |
| N10 growth above 8 MiB cap | REFUSED | REFUSED (rc 1) | as expected |
| N11 thread growth | REFUSED | REFUSED (rc 1) | as expected |
| N12 handle growth | REFUSED | REFUSED (rc 1) | as expected |
| N13 module growth | REFUSED | REFUSED (rc 1) | as expected |
| N14 no growth but DLL-13 failing | REFUSED | REFUSED (rc 1) | as expected |
| N15 retention line missing | REFUSED | REFUSED (rc 1) | as expected |
g4_controls=17/17 as expected
