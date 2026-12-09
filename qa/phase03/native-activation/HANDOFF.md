# PH03-E03 — Independent Packages + Native Host acceptance (N-12, N-13) — handoff

Branch `phase03/qa-native-activation` (based on the exact PR #38 candidate `d51d40678588b7217ae3ebf0052e5f6474fe14e8`),
Draft review PR → `phase03/native-activation`. Not for merge. QA-owned paths only: `qa/phase03/native-activation/`,
`.github/workflows/qa-phase03-native-activation.yml`.

| Candidate | SHA |
|---|---|
| PR #35 package side (`phase03/packages`) | `02a57d4c7b99f4c9095a9addc528a5bf830581e1` |
| PR #38 host side (`phase03/native-activation`) | `d51d40678588b7217ae3ebf0052e5f6474fe14e8` |
| Tested executable revision | `95881828067dd8de7ecd7821e0560393631023aa` (d51d406 differs only in NATIVE_ACTIVATION.md) |

Status: **FINAL-QA-VERDICT delivered** — see [REVIEW.md](REVIEW.md).
1. PR #35 package side: GO (conditional) · 2. PR #38 host side: GO (conditional) · 3. N-12 acceptance: NO-GO
(QA-N12-1/2 Medium, -3 Low) · 4. N-13 recovery: NO-GO conditional (QA-N13-1/2 Medium, -3/-4 Low/Medium) ·
5. activation conditions: REVIEW §6.

## Evidence
* Windows x64 run **48243788874** (QA head `3e62afe`, exact head): release + debug-asserts success; independent suites
  PASS with 4 + 6 reproduced known defects; author suites re-run 9/9; exe/PS 5.1/PS 7 cross-check 7/7 read-only.
* Author runs verified: 48232276141, 48238384566, 48236990874 (all success).
* Local Linux arm64 runs are development aids only (not a Windows PASS).

## Files
| Path | Content |
|---|---|
| `REVIEW.md` | verdicts, findings with reproduction/source/remediation, observations, area table, activation conditions |
| `qa_hook.cmake` | `-DCMAKE_PROJECT_INCLUDE` hook: adds the suites after the root build defines its targets (no reviewed build file edited) |
| `tests/qa_targets.cmake` | suite targets (test-trust package library, real host, gate adapter, DLL variants, SQLite for fixtures) |
| `tests/qa_e03_n12.c` | N12-A TOCTOU, N12-B LOADING window, N12-C stress, N12-D BUSY, N12-E/F legacy/flag, N12-G unverified |
| `tests/qa_e03_n13.c` | N13-A read-only, B tokens, C cross-process, D Windows sharing rollback, E interrupted, F preservation, G formats, H WAL prototype; `--make-profiles` generator |
| `tests/qa_e03_common.c/h` | counters (strict known-defect markers), tree snapshot, child processes |
| `../../../.github/workflows/qa-phase03-native-activation.yml` | Windows x64 workflow |

## Commands
```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_FETCH_DEPS=ON \
  -DCMAKE_PROJECT_INCLUDE=$PWD/qa/phase03/native-activation/qa_hook.cmake
cmake --build build && ctest --test-dir build -L qa_native --output-on-failure -V
build/qa_e03_n13 --make-profiles <dir>     # synthetic profiles + expected.txt for the PS/exe cross-check
```
A defect that stops reproducing makes its suite fail ("QA-KNOWN … NOT reproduced"): remove that marker in the fix PR.

## Next actions
1. Owner: decide on R1–R6 (REVIEW §2). 2. D/A/C: fixes on `phase03/packages` / `phase03/native-activation` (storage
part of R4/R6 is C). 3. QA: re-run this workflow on the fixed heads; flip N-12/N-13 verdicts. 4. Separate gates: 1.4.0
adoption, CR-002, UI (B), owner-profile test, production signing.
