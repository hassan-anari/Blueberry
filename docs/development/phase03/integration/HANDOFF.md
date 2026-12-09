# PH03-INT01 — integration handoff (A)

| Field | Value |
|---|---|
| Branch | `phase03/integration-candidate` (from `823c40a62c5a132a29c6cbaee1296cb4587d6d27`) |
| Draft PR | #55 → `phase03/integration` (umbrella #31 unchanged) |
| Status | **OWNER-APPROVAL GATE (documented)** — combined Windows evidence green on `6d9425b`; see "Gate" |
| Merges into integration/main | none · force-push: none · signing/deploy/provider calls: none · owner profile: untouched |

## Done
- **INT1** assembly: six accepted inputs merged `--no-ff` in plan order; no conflicts; no duplicated Core/PM change;
  `bb_stg_pkgreg.c` verbatim from #38; reference tree `869f848` reproduced; pre-open gate before every registry
  connection; A04 init lock/observer retained. (COMPONENT_BASELINES.md, INTEGRATION_SEQUENCE.md)
- **INT2** native contract **1.4.0** in one commit `33d235a` for the owner-approved set only (CR-001, CR-D1..D3, A03
  additive, R3). Storage S-1..S-5 and REQ-B-* are NOT adopted: consolidated decision table OD-1..OD-9.
  (CONTRACT_1_4_ADOPTION.md)
- **INT4** recovery controller (`src/app/bbf_app_recovery.{h,c}`, composition functions in `bbf_app.c`): fresh
  re-diagnosis for every offer and again before acting (ΔO1), confirmation bound to the shown diagnosis, explicit user
  confirmation required, BUSY→retry-then-re-diagnose (ΔO8), CONFLICT→re-diagnose, STATE→not applicable, interrupted
  set-aside offered only as explicit Complete/Roll back, nothing deleted, evidence (RECOVERY.json + moved bytes) kept.
  `test_app_recovery` on disposable profiles with a real child process terminated at `pkg.setaside.marked`.
  Internal only: reaching it from the UI is OD-9. CI gate `app_recovery=checked` added to phase03-build (real configs).
- **INT5** green: phase03-build 123/123/60 (`6d9425b`), A04 6/6 jobs and A03 remediation on `33d235a`, contracts-v1, server-ci, backend QA, n13 script (TEST_EVIDENCE.md). Release exe SHA-256 per run artifact.

## Gate — material owner decisions (CONTRACT_1_4_ADOPTION.md §B)
INT3 wiring (sync/outbox/reconciliation, workspace/brand services and switching, account/session, stream reset UI,
export download, Job Center sync/export jobs) and the INT4 UI cannot proceed without a public surface that has no
recorded owner approval. Requested: **OD-1** (`bbf_storage_sync.h`, S-1), **OD-6** (`bbf_ui_workspace_ops`),
**OD-8** (`bbf_ui_account_ops`), **OD-9** (`recovery_ops` + `bbf_app_packages_resume`) into 1.4.0; OD-2/OD-3 (F),
OD-4 after OD-1, OD-5 stays out. Exact blocked operations: PHASE03_CLOSURE_CHECKLIST.md §4 (R-1..R-11).

## Next action after approval
Publish the approved headers in one A commit (1.4.0 stays the version if approved before acceptance), C adds the
size-checked `bbf_` storage exports/stubs, A composes `bbf_api` + sync engine + ops in `bbf_app`, B binds the ops in
`bb_workspace.c` / recovery dialog; rerun the phase03-build matrix, A04 and remediation gates on the new head.

Engine activation disabled. PH03-CR-002 separate. No Phase 04/05/06 branch integrated.
