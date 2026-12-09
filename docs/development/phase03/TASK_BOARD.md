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
