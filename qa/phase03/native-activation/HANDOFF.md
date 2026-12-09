# PH03-E03 — Independent Packages + Native Host acceptance (N-12, N-13) — handoff

Branch `phase03/qa-native-activation` (based on the exact PR #38 candidate `d51d40678588b7217ae3ebf0052e5f6474fe14e8`),
Draft review PR → `phase03/native-activation`. Not for merge. QA-owned paths only: `qa/phase03/native-activation/`,
`.github/workflows/qa-phase03-native-activation.yml`.

| Candidate | SHA |
|---|---|
| PR #35 package side (`phase03/packages`) | `02a57d4c7b99f4c9095a9addc528a5bf830581e1` |
| PR #38 host side (`phase03/native-activation`) | `d51d40678588b7217ae3ebf0052e5f6474fe14e8` |
| Tested executable revision | `95881828067dd8de7ecd7821e0560393631023aa` (d51d406 differs only in NATIVE_ACTIVATION.md) |

## PH03-E03-DELTA02 — FINAL-TARGETED-DELTA-VERDICT delivered (2026-12-09) — see REVIEW.md "PH03-E03-DELTA02"

| Item | SHA / id |
|---|---|
| Implementation HEAD (PR #38) | `0b2b314efeba68a3435a6d89c949f9c172d0e118` (docs only over the executable) |
| Tested executable | `8b32db756265dd732b9a048691b7efa4b4449eea`; artifact 16303046832 zip `99938e84…db88`, inner `a59e23f1…48bc`, `blueberry.exe` `e6a3c28c…edd5` (recomputed; QA ran it: parity 16/16) |
| Negative control | `3e276f2e36bb59652bd4e40e760a5d04d23d0795` |
| Combined | `8b32db7` + `aa6727f` → tree `869f84881b7c71c70d73dfd8f28f5bf656099f14` (= author's, no conflict) |
| Author runs verified | 48338571465 (6 jobs, 8 genuine reps each), 48338577929, 48338584588 |
| QA Windows x64 runs | 48347642221 (QA `595fabc`), 48351956307 (QA `373a6c9`) — `qa-phase03-native-delta02.yml` |

Verdicts: QA-D-1 **CLOSED** · QA-D-2 **CLOSED** · ΔO2 **CLOSED** (400.4–416.6 ms; negative 973.7–1159.6 ms) · N-12
**GO (component)** · N-13 recovery **GO (component)** · PR #35 + #38 integration **GO** · PR #34 combined compatibility
**GO** · 1.4.0 adoption **GO (conditional, one coordinated commit)**. Component acceptance only — no product activation.
Open gates: final combined-head validation, coordinated 1.4.0, PH03-CR-002, recovery UI + re-diagnosis (ΔO1),
owner-profile acceptance, production signing/trust. New low/info items: ΔP1 (author parity column did not run the
artifact exe), ΔO7 (confirmation-token hashing still uses the delete-sharing reader), ΔO8 (refusals wait for a held init lock).

QA-owned additions: `delta/qa_e03_delta2.c` (E-1..E-6) + target in `delta/delta_targets.cmake` (label `qa_native_delta2`),
`.github/workflows/qa-phase03-native-delta02.yml` (6 jobs), `evidence/delta02/` (provenance + per-job summaries/logs);
`qa-phase03-native-delta.yml` is now dispatch-only (historical A03 delta).

## PH03-E03-DELTA — FINAL-DELTA-VERDICT delivered (2026-12-09) — see REVIEW.md "FINAL-DELTA-VERDICT"

| Item | SHA / id |
|---|---|
| Original reviewed candidate | `d51d40678588b7217ae3ebf0052e5f6474fe14e8` |
| Remediated implementation HEAD (PR #38) | `4c3675b9c203077a205ff5ee48be000041bea686` (`3e276f2..4c3675b`: CI workflow `31e8c33` + 2 docs only) |
| Tested executable revision | `3e276f2e36bb59652bd4e40e760a5d04d23d0795`; artifact 16261256996 `blueberry.exe` SHA-256 `8a59cae4ce0f52797075fc58b5fc1d8996deaedd29f4d203f795e5fc06301d6f` (verified) |
| PR #35 package side | `02a57d4c7b99f4c9095a9addc528a5bf830581e1` (unchanged) |
| Storage candidate (PR #34) | `aa6727f70318d71e01d7eacc243bce090ec916ed`; isolated combined tree `b06777bf15909c9f7201f8e195ff85beee525779` |
| QA Windows x64 runs | 48316180606, 48318661959, 48323688969, 48327435651 (`qa-phase03-native-delta.yml`) |
| Author evidence verified | 48256832516 (remediation, head `31e8c33`), 48255454020 (heavy, head `3e276f2`), artifact 16261256996 |

Verdicts: 1. PR #35 + #38 integration **GO (conditional)** · 2. R1–R5 **CLOSED**, R6 **CLOSED** for QA-N13-4 (new
follow-up QA-D-2) · 3. N-12 **GO** (component) · 4. N-13 recovery **GO (conditional)** on QA-D-2 · 5. Storage
compatibility **GO** (no textual conflict; take PR #38's `bb_stg_pkgreg.c`) · 6. 1.4.0 adoption **GO (conditional)**
· 7. activation obligations: REVIEW §Δ7.

New findings: **QA-D-2** (Medium, A, Windows): a registry observer (`bbf_sqlite_peek`/`bbf__file_open_observer`,
`64ac9ed`) in another process makes live peers' commits fail SQLITE_READONLY (15 occurrences in 9 Windows jobs, 0
without the observer). **QA-D-1** (Low, C, pre-existing at `d51d406`): concurrent first creation/migration of
`packages.db` refuses losers.

Counts (Windows x64, exact `3e276f2`, release + debug-asserts): originals 10/10 NOT reproduced, 0 QA-FAIL (n12 85+4,
n13 120+6); strict n12 89/0, n13 126/0; D-2/D-3/D-4 PASS every job; D-1 FAIL (QA-D-1/D-2); author 109/109; parity 16/16
(exe built + author artifact exe + PS 5.1.26100 + PS 7.6.10, read-only). Combined (debug-asserts): author 113/113.
Historical Linux arm64 runs (incl. the earlier 922/12 and the post-fix 2070/0) are development aids only.

QA-owned additions this session: D4 caller fix (`fx_open` takes the profile root); D-1 split
(create/steady/steady+observe); baseline storm-only build (`QA_HAVE_A03=0` when the source lacks `bbf_sqlite_peek.c`);
`qa_e03_delta --make-profiles` (5 A03 shapes); workflow `.github/workflows/qa-phase03-native-delta.yml` (matrix exact
release/debug-asserts, combined debug-asserts, baseline release; author artifact download + digest check); the original
`qa-phase03-native-activation.yml` is now dispatch-only (historical).

Delta commands:
```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_FETCH_DEPS=ON \
  -DCMAKE_PROJECT_INCLUDE=$PWD/qa/phase03/native-activation/qa_delta_hook.cmake   # on a 3e276f2 tree + this qa/ dir
cmake --build build && ctest --test-dir build -L "^qa_native(_strict|_delta)?$" --output-on-failure -V
build/qa_e03_delta --make-profiles <dir>
```

Next actions: A fixes QA-D-2 (keep D-1 `steady_observe` strict); C decides QA-D-1; integration takes PR #38's
`bb_stg_pkgreg.c`; QA re-runs `qa-phase03-native-delta` on the final combined head (D-1 must be green); separate gates
unchanged (1.4.0 adoption, CR-002, recovery UI, owner-profile test, production signing).

---
Original E03 handoff (historical, `d51d406`):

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
