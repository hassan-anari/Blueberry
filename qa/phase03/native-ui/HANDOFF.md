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
- [ ] Verify run 48233535930 artifacts (screenshots, UIA walks).
- [ ] Independent headless tests + native screenshot review; combined-tree validation with accepted Core a8984d8.
- [ ] Report `qa/phase03/native-ui/PH03_NATIVE_UI_REVIEW.md` → FINAL-QA-VERDICT.
