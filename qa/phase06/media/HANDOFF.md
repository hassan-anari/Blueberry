# PH06-G-QA01 — Independent acceptance of the native Media Engine (PR #39) — QA handoff

Status: **IN PROGRESS** (checkpoint 1: plan only, unverified, `[skip ci]`).

## Frozen review inputs

| Input | Revision |
|---|---|
| Review target | PR #39 `phase06/media` |
| Candidate HEAD | `9519eadbea7d707c067d1c87a6e18b859580b5c3` (docs-only after the tested revision) |
| Tested executable revision | `f4d6742ecd6568c3934d9601f289717af4a22325` |
| Accepted baseline | `001b5419ecad1b202c7d56b09a9263e18f31ed44` |
| Author CI | run 48244650868 |
| QA branch | `phase06/qa-media` (from candidate HEAD) → Draft PR into `phase06/media` |

## Rules for this review

No engine, host, contract or trust-root changes. QA material only under `qa/phase06/media/` (plus a QA-only workflow
file if Windows execution is needed). No merge, deployment or provider calls.

## Plan

1. Verify author CI run, artifacts and hashes; diff tested revision vs HEAD (docs-only).
2. Static review: contract/ABI conformance, status mapping, ownership/lifecycle, path disclosure, packaging scripts.
3. Independent tests against the CI-built bundle on Windows x64 (QA harness, independent expected values).
4. Packaging/licence verification from the CI packages artifact.
5. Verdict report `qa/phase06/media/QA_REPORT.md`.

## Checkpoints

| SHA | Content |
|---|---|
| `7500276` | QA branch scaffold + plan |
| `22635be` | artifact verification + static review notes |
| (this commit) | independent QA host, fixtures, driver, Windows QA workflow; local-dev defect localisation |

## Next action

Verify CI run 48244650868 and download artifacts.
