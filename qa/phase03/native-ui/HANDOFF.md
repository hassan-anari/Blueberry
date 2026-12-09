# E-QA — PH03-E05 independent Native UI acceptance of PR #33 — handoff

| Field | Value |
|---|---|
| Review target | PR #33 `phase03/native-ui` → `phase03/integration` (PH03-B01) |
| Candidate HEAD | `fbedc2be530409c689b3a2696241d24fb458a486` (docs-only over the tested executable) |
| Tested executable | `02a378c807c1af3a14a097917242ed1a454200d6` |
| Review branch / Draft PR | `phase03/qa-native-ui` → `phase03/native-ui` (do not merge) |
| QA paths | `qa/phase03/native-ui/**` (+ minimal E-QA build hook in `tests/acceptance/CMakeLists.txt`, if needed) |
| Last verified remote SHA | newest `[PH03][E05][CP-NN]` comment on the QA Draft PR |

## Rules
Implementation, shared contracts and repository settings are NOT modified. Windows claims only from real phase03-build
jobs; headless, Linux and adapter evidence are labelled as such. Hardware Narrator, physical IME, multi-monitor DPI and
manual pointer acceptance are NOT RUN unless actually performed.

## Progress
- [x] CP-01 (2026-12-09): branch + Draft PR; provenance noted (b9d48a3 merges phase03/core at d39267b = the pre-fix
      Core NO-GO candidate, not the accepted 1cd0c21/a8984d8).
- [x] Author run 48233535930 verified: 105/105, screenshots 31/31, UIA walks 11/11; artifact digest matches.
- [x] qa_ph03_ui (43 + 1 FINDING) and UIA TSV analysis; visual review.
- [x] Windows 48311826100 (SHA 40e1e39) and 48311839725 (combined with Core a8984d8, SHA b3fe581): all green.
- [x] FINAL-QA-VERDICT in PH03_NATIVE_UI_REVIEW.md: GO, conditional on landing after PR #36. QA-PH03-UI-01 Low.

## Status: STOPPED at FINAL-QA-VERDICT
No further E-QA work unless PR #33 changes after 02a378c. Then rerun qa_ph03_ui on Windows on the exact SHA.
`validation/ph03-e05-combined` is temporary and not for merge.


## PH03-E05-DELTA (2026-12-09): FINAL-DELTA-VERDICT, STOPPED

**Reviewed:** candidate `bf29a61`, executable `f9c1eaa`. Core `a8984d8` was merged at `415c577`.

**Decisions:**
1. QA-PH03-UI-01: CLOSED.
2. Core alignment: ALIGNED. Core trees are equal to `1cd0c21`.
3. PR #33: GO at `bf29a61`. The ordering condition is resolved in-branch.
4. Service integration: OPEN, unchanged.

**Evidence:**
- Author run 48318971114 verified: merge ref `76b0e35` has the same tree as `f9c1eaa`. `blueberry.exe` SHA-256 `03e7d0f4…5fdf` was recomputed and matches.
- E-QA run 48323077071 on `622af5a` (`validation/ph03-e05-delta`, temporary, not for merge): `qa_ph03_ui` 51/0 in release and debug-asserts.
- Negative control on the `02a378c` `bb_shell_workspace.c`: `test_ui_workspace` 10 failures; `qa_ph03_ui` DLT-01/03 FAIL with a GRD-03b FINDING.

**New observation:** O-6, the AUTH-01 e-mail edit has an empty accessibility value.

**Next:** none. Rerun `qa_ph03_ui` on Windows only if #33 changes after `f9c1eaa` (other than docs).
