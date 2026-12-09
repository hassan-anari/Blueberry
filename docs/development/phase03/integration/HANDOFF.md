# PH03-INT01 — integration handoff (A)

| Field | Value |
|---|---|
| Branch | `phase03/integration-candidate` (from `823c40a62c5a132a29c6cbaee1296cb4587d6d27`) |
| Draft PR | #55 → `phase03/integration` (umbrella #31 unchanged) |
| Tested candidate | **`7ab4fbf50d3330ecbf3b73c0e64e23a33882d4a9`** (later commits are docs-only, `[skip ci]`) |
| Status | **READY-FOR-INDEPENDENT-COMBINED-REVIEW** |
| Merges into integration/main | none · force-push: none · signing/deploy/provider calls: none · owner profile: untouched |

## Done
- **INT1** assembly of the six accepted inputs (unchanged; COMPONENT_BASELINES.md, INTEGRATION_SEQUENCE.md).
- **INT2** native contract **1.4.0**: the approved Phase 03 set (`33d235a`) plus the owner decisions of 2026-12-09
  (DECISION_LOG P03-D-22, P03-D-23, P03-D-11..17): OD-1 `bbf_storage_sync.h`, OD-4 RevisionRef approvals (`da03137`); OD-6/OD-8/OD-9
  context ops + `bbf_app_packages_resume` (`22eb96f`); OD-3 SPEC §4.3 text (`7ab4fbf`). All additive and size-gated;
  no existing layout/prototype/status/ABI number changed; stubs export every new function (CONTRACT_1_4_ADOPTION.md §B).
- **INT3** composition online services (`src/app/bbf_app_online.{h,c}`): `bbf_api` client (offline default, grant only
  from user actions, released on sign-out/switch), account/session, explicit link, sync engine (durable push, exact
  ACK, unknown → reconcile, pull, 409 → snapshot, conflict heads), scope stream with the recovery driver, verified
  account export, Job Center trackers with truthful results; UI binding of OD-6/OD-8 in `bb_workspace.c`.
- **INT4** recovery: controller + OD-9 ops + UI recovery panel (fresh diagnosis on request, token + explicit
  confirmation, BUSY → retry = re-diagnose, CONFLICT → new diagnosis, Complete/Roll back only, nothing automatic).
- **INT5** final evidence on `7ab4fbf` (TEST_EVIDENCE.md): Windows release 124/124, debug-asserts 124/124, stubs
  61/61; desktop-to-backend E2E 17/17 steps (Linux, real backend); A04 6/6, A03 remediation, n13 script, contracts-v1,
  server-ci, backend QA all PASS.
- **INT6** closure checklist R-1..R-11 all ✅ (PHASE03_CLOSURE_CHECKLIST.md §4).

## Explicitly open (not blocking the combined review)
- **O-OD2** — coordinated F-1 amendment (F policy → C m0007 → QA); interim behaviour kept as decided (OD2_F1_DELTA.md).
- **OD-10** — requested owner decision: UI entry points for link / sync now / live updates / export (CONTRACT_1_4_ADOPTION.md §B.1).
  The behaviour exists and is E2E-validated in the composition; no UI control reaches it until decided.
- OD-5 deferred; R-10 has no approval UI route in the Phase 03 build (API + storage + E2E only).
- E2E is Linux evidence (the backend stack and the plain-HTTP non-Windows transport); Windows transport/TLS evidence
  remains `test_api_transport` on windows-2022. A Windows-hosted desktop ↔ staging-backend run needs a TLS backend
  origin (not deployed by decision).

## Separate gates (unchanged)
Independent combined-head acceptance (E-QA) of `7ab4fbf`; owner-profile read-only diagnosis; PH03-CR-002; production
signing/trust (DEC-009). Engine activation disabled; no Phase 04/05/06 branch integrated.
