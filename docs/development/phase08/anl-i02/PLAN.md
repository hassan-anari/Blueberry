# PH08-ANL-I02 — plan (final Analytics boundary and calculation closure)

Input: PR #123, executable `1c12627e`, records `254206ad`; ADMISSION04 defect AN-D1 and findings F01–F08.

Baseline: promoted `phase03/integration` `3c5b00ea`, forward-integrated.

- **A.** Storage-side Analytics classification (`local_only`) and a fail-closed emission checkpoint at link, reconnect, push and claim, plus the record write policy (authority, provenance, identity). There is no competing outbox filter, and the adoption of the storage-owned filter is prepared.
- **B.** Inclusion rules R1–R7 (zero reach, duplicate remote ids, provenance, exact arithmetic, missing, cohort identities) with deterministic findings.
- **C.** Identity immutability, ANL-F01/F02, and ANL-CR-01/02 r2 schemas, examples and fixtures. No DocumentKind and no public contract change.

Gates:
- Linux ASan+UBSan on the focused suites (local and CI);
- negative controls with each fix disabled;
- Windows Analytics CI head-exact (phase08-anl-i01, phase03-build, win-e2e).

Out of scope: live Insights, provider activation, fabricated metrics, general QA repetition, promotion and merge.
