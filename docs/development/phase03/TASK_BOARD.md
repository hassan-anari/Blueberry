# Phase 03 — task board

| ID | Task | Owner | State | Notes |
|---|---|---|---|---|
| P03-A-00 | Bootstrap: integration branch, umbrella PR #31, coordination records | A | DONE | `178aa2e` |
| P03-A-01 | Phase 03 native CI (`phase03-build.yml`) | A | READY FOR REVIEW | successor of phase02-build; PH03 markers on `phase03/core` |
| P03-A-02 | N-7: revoke network authority before joining undrained pools | A | READY FOR REVIEW | PR #36 |
| P03-A-03 | N-11: reference-counted network grants, concurrent revocation | A | READY FOR REVIEW | core done; B UI migration open |
| PH03-CR-001 | `bbf_api.h` additive contract revision (from `bbf_api_client_v1.h`) | A | READY FOR REVIEW | `contracts/PH03-CR-001.md`; version bump with F/E |
| P03-A-04 | WinHTTP API transport: methods/bodies, bounds, timeouts, cancel, credential isolation | A | READY FOR REVIEW | one HTTP stack |
| P03-A-05 | Auth: TokenPair, single-flight refresh, idempotent replay, Credential Manager | A | READY FOR REVIEW | |
| P03-A-06 | SSE: UTF-8 framing, per-stream seq, replay, reset, unknown events, snapshot recovery, degradation | A | READY FOR REVIEW | |
| P03-A-07 | Upload/download (consent-bound, hashed, bounded) | A | READY FOR REVIEW | consent itself is server-side (`consent_required`) |
| P03-A-08 | Reconciliation integration boundary (revision-aware) | A | READY FOR REVIEW | storage side is C |
| PH03-CR-002 | Interop CR prep (`bbf_interop_v1.h`, PCM source, ASR table) | A + D | TODO | not enabled before N-12 acceptance |
| N-12 | Single pm owner for trust gate | D (+A) | TODO | precondition for engine packages |
| P03-C-* | Storage m0005, sync metadata, outbox transitions | C | TODO | |
| P03-B-* | Workspace/UI requirements | B | TODO | |
| P03-F-* | Backend skeleton | F | TODO | |
| PH03-INT01-1 | Assemble integration candidate (INT1) | A | DONE | `phase03/integration-candidate`, PR #55 |
| PH03-INT01-2 | Coordinated native contract 1.4.0 (INT2) | A | DONE (approved set) | `33d235a` + owner decisions OD-1/4/6/8/9 (`da03137`, `22eb96f`), OD-3 text; OD-2 delta O-OD2; OD-10 requested |
| PH03-INT01-3 | Foundational wiring (INT3) | A/B/C | DONE | R-1..R-8, R-10 (checklist §4); E2E phase03-e2e |
| PH03-INT01-4 | Registry recovery (INT4) | A (+B) | DONE | controller + OD-9 ops + UI panel (R-9) |
| PH03-INT01-5 | Combined validation (INT5) | A | DONE on the final head | integration/TEST_EVIDENCE.md |
| PH03-INT01-6 | Closure checklist (INT6) | A | DONE | integration/PHASE03_CLOSURE_CHECKLIST.md |
| PH03-INT02-QA02 | Targeted delta R1–R5 | E | DONE (foundation GO; technical product acceptance) | #61 `8b99c51` |
| PH03-INT02-OD | Owner dispositions ODR-01…07 | Owner | DECISIONS RECORDED | P03-D-24…31; #71; guard patch 81d4de6f, CI pending |
| PH03-C-QA02-F1 | Storage invariant + ownership acknowledgement | C | OPEN — before combined acceptance | #71; forward migration and targeted independent QA |
| PH03-COMBINED-1.5 | CR-002 + INT02 combined contract, ABI, guards, acceptance | A/C/D/E/F | GATED | #64 independent mechanisms, #71, N-12/N-13; no activation |
