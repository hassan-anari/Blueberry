# DLL-13 under sanitizers — predeclared protocol (PH03-CR002-QA01, Q4)

Status: **PREDECLARED**, committed before the QA workflow that executes it. Not edited after its first run.

## Question
`qa_dll` DLL-13 (E-owned, `tests/acceptance/qa_dll.c`: 150 load → require → unload cycles, no thread/module/handle
growth and private-byte growth < 1 MiB) fails in the implementer's Linux gcc ASan+UBSan job (run 48430554673:
+4 636 672 B; threads/handles/modules flat) and is classified SANITIZER-ENVIRONMENT by the workflow rule of
CONTRACT_DELTA §12.9. It passes on Windows release and debug-asserts (run 48430554539: growth 0 B). Is the
classification justified, inconclusive, or is there a genuine defect?

## Runs (each exactly once, same ubuntu-24.04 job, same gcc; no repetition, all outcomes kept)
| Id | Tree | Build | Environment |
|---|---|---|---|
| D1 | baseline `53c92ec` | gcc Debug, ASan+UBSan flags exactly as `phase03-cr002-linux.yml` | `ASAN_OPTIONS=detect_leaks=1:abort_on_error=1:strict_string_checks=1` |
| D2 | candidate `3b77cfb` | same | same |
| D3 | candidate `3b77cfb` | same binary as D2 | D2 options + `quarantine_size_mb=0` (diagnostic: removes the allocator quarantine) |
| D4 | baseline `53c92ec` | gcc Debug, no sanitizer (the N-12 S2 build) | — |
| D5 | candidate `3b77cfb` | gcc Debug, no sanitizer (the N-12 S2 build) | — |

Recorded per run: exit code, the DLL-13 line (growth in bytes), the `retention:` line, every FAIL line.

## Decision rules (fixed now)
- **GENUINE DEFECT (candidate)** if D5 fails DLL-13 on Linux without sanitizers, or D2 grows by more than 2× D1 while D1
  also runs under the same sanitizer.
- **JUSTIFIED (sanitizer environment)** only if all hold: D4 and D5 pass DLL-13; D1 shows growth of the same order
  (≤ 2× apart from D2, both ≥ 1 MiB or both < 1 MiB); D3 growth is well below D2 (quarantine-dominated).
- **INCONCLUSIVE** otherwise (e.g. D1 passes while D2 fails with no non-sanitizer failure; D3 does not reduce growth).
- Independently of the verdict, the classification rule itself is reviewed by reading: it must stay "not a pass", be
  limited to DLL-13 as the only failing check of the only failing test, and DLL-13 must stay authoritative on Windows.
