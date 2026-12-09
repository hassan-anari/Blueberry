# PH03-E03 — Independent Packages + Native Host acceptance (N-12, N-13) — handoff

Branch `phase03/qa-native-activation` (based on the exact PR #38 candidate `d51d40678588b7217ae3ebf0052e5f6474fe14e8`),
Draft review PR → `phase03/native-activation`. Not for merge. QA-owned paths only: `qa/phase03/native-activation/`,
`.github/workflows/qa-phase03-native-activation.yml`.

| Candidate | SHA |
|---|---|
| PR #35 package side (`phase03/packages`) | `02a57d4c7b99f4c9095a9addc528a5bf830581e1` |
| PR #38 host side (`phase03/native-activation`) | `d51d40678588b7217ae3ebf0052e5f6474fe14e8` |
| Tested executable revision | `95881828067dd8de7ecd7821e0560393631023aa` (d51d406 differs only in NATIVE_ACTIVATION.md) |

## PH03-E03-DELTA — delta acceptance state (IN PROGRESS, supersedes the status line below for the remediated heads)

| Item | SHA / id |
|---|---|
| Original reviewed candidate | `d51d40678588b7217ae3ebf0052e5f6474fe14e8` |
| Remediated implementation HEAD (PR #38) | `4c3675b9c203077a205ff5ee48be000041bea686` (`3e276f2..4c3675b`: CI workflow + 2 docs only, see REVIEW Δ) |
| Tested executable revision | `3e276f2e36bb59652bd4e40e760a5d04d23d0795` |
| QA checkpoint recovered | `ff877c7` (delta hook, strict copy generator, `delta/qa_e03_delta.c` D1–D4) |
| Author evidence claimed | remediation 48256832516, heavy 48255454020, artifact 16261256996, exe SHA-256 `8a59cae4…06301d6f` |

Recovered state (2026-12-09):
* Delta harness: `qa_delta_hook.cmake` = original suites unchanged (label `qa_native`) + QA-generated strict copy
  (`qa_native_strict`, `QA_KNOWN` → strict assertion, generated in the build tree) + D1–D4 (`qa_native_delta`).
* Preliminary local Linux aarch64 run (development aid, NOT Windows acceptance): 922 passed / 12 failed; D1 4 processes,
  0 refusals, final rev 178, 440 live peeks 0 errors; D2 804 opens 0 refused 0 BUSY; D3 refused unchanged; D4 24 OS kills
  (18 before marker, 6 interrupted: 3 complete + 3 rollback resumed).
* QA harness defect (QA-owned, D4): `fx_open(pk, …)` passed the packages dir; `fx_open` takes the profile root and
  appends `/packages` (tests/packages/pkg_fixture.c L231) → nested `packages/packages/` registry, a spurious successful
  open and a wrong file count (6 interrupted iterations × 2 checks = the 12 failures). Caller corrected to the profile
  root; assertions unchanged.
* D4 fix verified locally (Linux aarch64, dev aid): `qa_e03_delta` 2070 pass / 0 fail; D4 24 kills, 18 before marker,
  6 interrupted → 3 complete + 3 rollback, every file exactly once; originals 10/10 markers NOT reproduced; strict PASS.
* Added (QA-owned): `qa_e03_delta --make-profiles` (5 A03 shapes: WAL-only prototype, large-WAL prototype, orphan
  companions, invalid WAL header, OS-terminated interrupted recovery; QA-stated expected classes) and
  `.github/workflows/qa-phase03-native-delta.yml` (exact `3e276f2` + this QA tree; old workflow now dispatch-only).
* Next: re-run locally, then the Windows x64 delta workflow on the exact executable revision `3e276f2` with this QA tree
  overlaid; Storage combined probe (`aa6727f` + `3e276f2`, isolated, never pushed to an implementation branch).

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
