# PH03-CR002-QA01 — independent decision review: handoff

Status: **IN PROGRESS** (checkpoint 1: plan, predeclared N-12 protocol, ABI probe tools; no result recorded yet).

| Item | Value |
|---|---|
| Branch | `phase03/qa-cr002-interop`, created from the reviewed docs head `91fee534c18a9245b169666bab021c1a6b483b15` |
| Exact tested code | `3b77cfba37d236c4055ce865f5cb4facef78556a` (91fee53 differs only in 4 docs files under `docs/development/phase03/contracts/cr002-design/`) |
| Reviewed PR | #64 (Draft) → `phase03/integration-candidate` |
| QA PR | Draft → `phase03/cr002-implementation` |
| Owned paths | `qa/phase03/cr002-interop/**`, `.github/workflows/qa-cr002-interop.yml` only |
| Not done by QA | implementation edits, the 1.5.0 transition, signing, production trust, provider calls, activation, merge, force-push |

Scope: Q1 ABI, Q2 1.5.0 transition + OD-10 reconciliation, Q3 N-12 lifecycle and N12-C liveness, Q4 Amendment C /
CAN-06 / ID-10 / DLL-13, Q5 evidence integrity. Not a comprehensive audit. Final mechanism acceptance of the completed
candidate stays a later, separate obligation.

## Checkpoints
| # | Content | Remote SHA |
|---|---|---|
| 1 | plan, N-12 PROTOCOL (predeclared before any run), ABI probe generator/comparator/expectations | `0f6a6dfb39626a26110b08020ab26afeb37cfcc4` |
| 2 | DLL-13 PROTOCOL (predeclared), QA workflow `qa-cr002-interop.yml` (ABI W/L executed, N-12 S2-S4, DLL-13 D1-D5) | `b54d276cebee58e94255c332a6d89ec87c2dca3c` (QA run 48503920295) |
| 3 | N-12 stratum S1 results (20/20 runs kept) + recorded deviation (S1 is aarch64) | `9dcd77a06c4ac6ff2a4d935475178ac2e7deb24a` |
| 4 | results of QA run 48503920295 (ABI W/L, N-12 S2-S4, DLL-13 D1/D4/D5); DLL-13 deviation; follow-up job for the never-executed D2/D3 only | `a389ebbd6cdf407051fdf9b1f920e2a73f21ea35` (D2/D3 run 48506139973) |
| 5 | DLL-13 D2/D3 results; N-12 RESULTS.md; owner close-wait probe + predeclared protocol + W/L job (fixed + pre-fix mutation) | `1a6eb79499c0e6e97fa91239036fe44addd97346` (run 48506881223) |
| 6 | close-wait Linux x64 results; Windows preparation fix (follow-up runs only the never-executed W job); GUARD_AMENDMENTS, RECONCILIATION_1_5_0 drafts | see git log |
