# PH03-W02-INT01 — Content Domain integration closure — READY-FOR-CONTENT-DOMAIN-PROMOTION

Integration candidate for `phase03/integration`. **Not promoted**: updating `phase03/integration` waits for the owner's
scoped approval. No merge to main, no contract admission, no production activation, signing or deployment.

## Identities
| Item | Value |
|---|---|
| Baseline `phase03/integration` (unchanged during INT01) | `ac7f57bfc85978a27d2343b7bb54ac5f97ef0c0c` (tree `210f7556`) |
| Accepted executable / records (#81) | `823c1d83b73752a0319fb661964a9e5673d23b4b` / `1da60031fdad5993124018e52caa25362cf2230d` |
| Independent QA (#83, QA-only, unmerged) | `1c58887dc02af7ed76b1b48b06df37f1dd158fda` — ACCEPTED |
| Candidate branch / PR | `phase03/content-domain-int01` / Draft PR #103 |
| Integration merge (no-ff, accepted history preserved) | `f5cb1d82b36886656c6949da2fd2d06d5c3af521` = `ac7f57b` + `1da6003` |
| D-1 (separate commit) | `63a81850183f6ee1ca6a854b308d336037586f0e` |
| CI wiring (push trigger lists only) | `f4f0faced30460ad20aa893a3ec1458f0f1a83c1` — **tested executable head**, tree `bf3212c0e2c646408604e214ba8ba53fbc83e091` |
| Combined merge ref of PR #103 | `982ea3b2f2330e3f9582f9119202baf51174139a` (parents `ac7f57b` + `f4f0fac`), tree `bf3212c0` = head tree (head already contains baseline) |
| Later commits | records only, `[skip ci]` |

## Tree verification
- `git merge-tree --write-tree ac7f57b 823c1d8` = `b3dc25502df32ed1aa8803fd8c1fb5eed9adeccf` = accepted merge tree (QA VERDICT §8.2, merge ref `7fe269c`).
- `f5cb1d8^{tree}` = `26ca532a6977c7743b5be1135edff60d4f344ed7` = accepted tree with records.
- `b3dc255 → f5cb1d8`: records only (`HANDOFF.md`, `R01_REMEDIATION.md`).
- `b3dc255 → f4f0fac`: records above + D-1 (`bb_stg_policy.{h,c}`, `test_storage_d1.c`, `tests/storage/CMakeLists.txt`, `OWNER_DECISION_D1.md`) + four workflow trigger lists. No other executable path differs; accepted revision/restore/stage/conflict/authority code untouched.

## Shared regression gates (all completed/success, none cancelled)
| Gate | Exact head `f4f0fac` (push) | Combined baseline merge ref `982ea3b` (pull_request) |
|---|---|---|
| phase03-build Windows x64 release / debug-asserts / stubs | 48640448769 (jobs 149488262193 / 149488261619 / 149488261945) | 48640517951 (149488507467 / 149488508330 / 149488507978) |
| phase03-e2e (Linux, real PostgreSQL, connected E2E) | 48640448744 | 48640518076 |
| phase03-win-e2e (Windows desktop ↔ real backend, TLS) | 48640448809 | 48640517906 |
| server-ci (test + compose, PostgreSQL) | 48640448657 | 48640518085 |
| contracts-v1 | 48640448672 | 48640517669 |
| qa-phase03-backend-validation | — (PR only) | 48640517780 |

`test_storage_d1` (63/0) executed in every Windows release and debug-asserts leg; AU-06 and R2-* suites pass unchanged.
Local: `test_storage_d1`, `test_storage_stage`, `test_storage_i02r01` pass; negative controls (30-day value; `-D` override) fail as required.

## Owner decisions (2026-12-10)
D-1 APPROVED (7 days, 604800 s, pinned), D-2 APPROVED (unknown/read-only until verified `/me`), mandatory local-first
boundary — `W02-I02-stage-approval-authority/OWNER_DECISION_D1.md`.

## Coordination
- Baseline did not advance during INT01. If `phase03/integration` moves (Calendar #87, Semantic #52/#82, Media #101,
  Subtitle #93, Director Studio #86) before promotion: merge the new baseline into this branch, re-run all gates above
  (uncancelled), record the new tree.
- Native admission: `NATIVE_ADMISSION.md` (one coordinated version with Director Studio `director_view@1`; no
  independent bump). Product: `PRODUCT_HANDOFF.md`.

## Promotion step (requires scoped owner approval)
Fast-forward `phase03/integration` from `ac7f57b` to the final records head of `phase03/content-domain-int01` (no
rewrite; executable tree = `bf3212c0` + records), then re-run the push gates on `phase03/integration`.

## Prepared closures (apply after promotion)
- **#81** — close as *integrated*: "Integrated into `phase03/integration` via PH03-W02-INT01 (#103), merge `f5cb1d8` (history preserved, tree `26ca532` = accepted `b3dc255` + records). Accepted by QA #83. D-1 applied separately (`63a8185`)."
- **#83** — close as *completed QA-only, unmerged*: "FINAL-CONTENT-DOMAIN-I02-DELTA-VERDICT ACCEPTED; verdict preserved on `phase03/qa-content-domain-r01-r02` @ `1c58887`. Not merged by design."
- **#103** — close after the fast-forward (its commits are then on the base).

## Remaining dependencies (not waived)
Native admission N-1..N-13 (F-01) and §2/§5–§8 text; release decision schema 9 (F-07); server runbook (F-08); W-1..W-5
(F-03, F-06, G-01, O-2); Agent S-02 (F-05); G-02 Phase 02 writer gating; G-04..G-06; physical owner GUI test (G-OWNER);
PLAN-01/04/03 product slices after admission.

**Verdict: READY-FOR-CONTENT-DOMAIN-PROMOTION** (candidate `phase03/content-domain-int01`, tested executable `f4f0fac`).

## Re-baseline and promotion (2026-12-11)

The promoted baseline moved from `ac7f57bf` to `64f033ffc5d1b9cb181279a6e7cde7d6d20ac441` (Semantic FP32, PR #104). The records head `eb4db01` was **not** promoted against the superseded baseline.

- Combined merge `ade3575fd288059f21f341b6622c1abd2b7af0ff` (parents `eb4db01`, `64f033f`, no-ff, both histories kept), tree `8529a3484b874c6a6d6f256900f0c02572af3c7f`.
- Disjointness: FP32 changed 84 paths (`engines/semantic`, `.github/workflows`, `docs`). Content Domain changed 70. They share none.
- Integrity: `diff 64f033f..ade3575` equals the Content Domain path set, with content byte-identical to `eb4db01`. `diff eb4db01..ade3575` equals the FP32 path set, with content byte-identical to `64f033f`.
- D-1 is unchanged (`BB_AUTHORITY_MAX_AGE_S 604800LL`, override `#error`). D-2 is fail-closed, and the local-first boundary is unchanged.
- The PR #103 merge ref `344c0514d931439612723d9410ce6a92dc910fec` has tree `8529a34`, the same as the exact head.

| Gate | Push (exact head ade3575) | pull_request (merge ref 344c051) |
|---|---|---|
| phase03-build Windows release / debug-asserts / stubs | n/a, path filter (delta engines/semantic only) | 48644230778 success; release and debug 148/148, test_storage_d1 passed |
| phase03-e2e (real PostgreSQL) | 48644220750 success | 48644230806 success |
| phase03-win-e2e | 48644220668 success | 48644230560 success |
| server-ci (test + compose) | 48644220950 success | 48644230544 success |
| contracts-v1 | 48644220948 success | 48644230824 success |
| qa-phase03-backend-validation | n/a | 48644230793 success |

Nothing was cancelled. The executable tree validated is `8529a34`. This records commit changes only this file.

Promotion: owner-authorized scoped engineering promotion. `phase03/integration` was fast-forwarded from `64f033f` to this records head after re-verifying the baseline. Closures: #81 integrated, #83 completed QA-only and unmerged, #103 promoted by fast-forward.

Still open, not waived: F-01 coordinated native admission N-1..N-13 (shared with Director Studio, owner-chosen version number), F-03/F-05/F-06 (W-1..W-5, S-02), F-07 schema 9 release decision, F-08 runbook, G-02, G-04..G-06, and G-OWNER physical GUI test. There's no contract version change and no production activation, and linked approval stays unavailable (W-5).

Verdict: **CONTENT-DOMAIN-INTEGRATED**.
