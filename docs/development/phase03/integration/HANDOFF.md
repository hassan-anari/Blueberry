## Current owner disposition after PH03-INT-QA02 (2026-12-10)

Independent final #61 `8b99c51f40cd63f7b6ee3cb839306be9b01e0312`: foundation GO, R1–R5 technically accepted, product completeness/activation still gated. A04 48418719773 completed 6/6. Owner decisions P03-D-24…31 recorded; OD-10 approved for combined native 1.5.0, origin policy approved without actual staging/production endpoint, Phase 04 approval UI deferral approved, exact O-OD2 digests confirmed, automated Windows TLS evidence accepted only, C-STORAGE acknowledgement required (not received), independent guard approved/applied at `81d4de6f0b25db1e42486f28456e03f2900e4390` (new CI evidence pending). Historical guard failures preserved. No new standalone INT03; #71 is the remaining combined-acceptance checklist. QA02-F1 must close before combined acceptance with a forward migration and regression evidence. No engine adoption before combined acceptance; no merge or activation approval. The older handoffs below remain historical.

---

# PH03-INT02 — remediation handoff (A) — supersedes the PH03-INT01 status below

| Field | Value |
|---|---|
| Branch / PR | `phase03/integration-candidate` (continued) / Draft PR #55 → `phase03/integration` |
| Start | `d9d12f0e58016af39d41163994aaa6e20c5571d1`; QA input PR #61 @ `650bc2e` (run 48399946718), not modified |
| Final tested SHA / CI | see the newest `[PH03][INT02]` PR #55 comment (this file cannot carry its own SHA); later commits are docs-only `[skip ci]` |
| Status | **READY-FOR-TARGETED-COMBINED-DELTA-REVIEW** |
| Merges / force-push on the candidate / deploy / provider calls / signing / engine activation / owner profile | none |

## Done (details: REMEDIATION_INT02.md; matrix: int02/MATRIX_INT02.md; decisions: int02/OWNER_DECISIONS_INT02.md)
- **R1** F-INT-01 fixed (committed-only outs, COMMIT failure covered, real error text); `test_f_int_01`; QA copy 20/20;
  F-INT-03 obligation recorded on C-STORAGE.
- **R2** server origin (setting + empty build default, policy for approval), register, verification, close, reopen
  last, link, sync now, live updates, export, truthful status/errors/conflicts — through the product UI. Non-ABI part
  `9bd31ec`; OD-10 ABI proposal isolated in `1e19d69` (ODR-INT02-01). `test_e2e_ui` drives it through the shell.
- **R3** O-OD2 applied as one candidate: policy + fixtures + re-pin + refmodel/validator parity + m0007 + statement;
  `test_storage_m0007` 118/118, mutation-checked.
- **R4** decision IDs P03-D-18…23; F-INT-05 wording; approval UI route = ODR-INT02-03 (not approved); OD-5 kept.
- **R5** `phase03-win-e2e`: Windows desktop ↔ real backend over TLS (WinHTTP, test CA + CRL, hard-fail revocation
  kept, untrusted negative control): composition 17/17 and UI 12/12.

## Exact next actions (owner / E-QA)
1. Targeted combined delta review of the final SHA (E-QA): R1–R5 + the E-owned guard update (ODR-INT02-07).
2. Owner decisions ODR-INT02-01…06 (OWNER_DECISIONS_INT02.md).
3. Manual Windows ZIP smoke of the online flows once a staging origin exists (REMEDIATION §R5).
4. Auxiliary branch `phase03/int02-win-e2e-probe` may be deleted by the owner after review (probe runs only).

## Commands
- Local: `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_FETCH_DEPS=ON -DBB_ASSERTS=ON -DBB_FAULT_INJECTION=ON`;
  `ctest -j2` (F-INT-08 `test_file` fails only on the JuiceFS sandbox FS).
- E2E (needs the backend stack): `BB_E2E_ORIGIN=… BB_E2E_HARNESS="<venv python> tests/e2e/harness.py" build/tests/e2e/test_e2e_ui`.
- Contracts: `python tools/contracts/validate.py --native-abi …`; `python server/scripts/contract_delta.py 001b5419…`.

---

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

## INT02 final checkpoint — 2026-12-10T01:58+03:30 (session ended at owner request)

Status: **READY-FOR-TARGETED-COMBINED-DELTA-REVIEW** (pending one in-progress run, see below).

Final executable candidate SHA: `5382803f9ccf28b11e01c0cba7bfa5a22b523f7d` (executable source identical to `5cb9e42`; this checkpoint commit is docs-only).

### Final-head CI on `5382803f` (snapshot 2026-12-10T01:57+03:30; no reruns started)
| Run | Workflow | Result |
|---|---|---|
| 48418707291 | phase03-build (Windows release/debug/stubs) | success |
| 48418707493 | phase03-win-e2e (Windows TLS E2E, exact SHA) | success |
| 48418707359 | phase03-e2e (Linux real backend) | success |
| 48418707348 | server-ci | success |
| 48418707323 / 48418697603 | contracts-v1 (PR / push) | success |
| 48418726894 | phase03-native-remediation | success |
| 48418732982 | phase03-n13-script | success |
| 48418719773 | phase03-native-a04 | **in progress at checkpoint — result not collected; next session must record it** |
| 48418707305 | qa-phase03-backend-validation | failure — expected: 49 passed / 1 failed, `test_qa_contract_compat.py::test_delta_is_exactly_the_pinned_files` (E-owned guard does not yet admit the two O-OD2 contract files). Preserved as evidence; guard not modified. ODR-INT02-07. |

### Evidence classes (kept distinct)
- Windows probe-tree evidence: run 48417271283 on auxiliary `phase03/int02-win-e2e-probe` (`187feb2`): backend 17/17 steps 112 assertions; UI 12/12 steps 81 assertions; TLS negative control refused; WinHTTP validation + CRL revocation enforced.
- Final candidate exact-SHA evidence: table above (win-e2e 48418707493 on `5382803f`).
- Linux real-backend evidence: phase03-e2e 48418707359.
- Automated headless product UI evidence: `tests/e2e/test_e2e_ui.c` (Linux and Windows runs above).
- Physical/manual GUI acceptance: **not done** — person must repeat UI steps on the Windows ZIP once an owner-approved staging origin exists.
- Production readiness: **not claimed**. Differences from production: Windows test-only Celery broker on PostgreSQL (`BLUEBERRY_CELERY_BROKER_URL`) instead of Redis; `--pool=solo`; loopback-only services; throw-away CA in runner LocalMachine Root; test-only extra lock `tests/e2e/win-test-extra.lock`; no real staging/production origin; no signing.

### Dispositions
R1 DONE · R2 DONE (OD-10 ABI part isolated in `1e19d69`, not adopted) · R3 DONE (re-pin awaiting confirmation) · R4 DONE · R5 DONE as arrangement evidence.

### Owner decisions open
ODR-INT02-01 OD-10 adoption — version step must be coordinated with the CR-002 1.5.0 foundation, not assigned independently; ODR-INT02-02 server-origin policy (no production origin invented); ODR-INT02-03 approval UI route (proposed Phase 04 deferral, not approved); ODR-INT02-04 O-OD2 digest confirmation; ODR-INT02-05 Windows TLS arrangement acceptance; ODR-INT02-06 C-STORAGE ownership (F-INT-03); ODR-INT02-07 E-QA guard update. Preserved: offline startup, explicit network authorization, OD-5 whole-workspace deletion deferral (P03-D-17); owner-profile recovery, DEC-009 signing, PH03-CR-002 separate gates; engine activation disabled.

### Incidents
One non-fast-forward push to auxiliary probe branch (replaced empty commit `19e258c`). No further force-pushes on any branch. Candidate never force-pushed.

### Next steps
1. Record conclusion of phase03-native-a04 48418719773; if failure, investigate only that regression.
2. Targeted combined delta review of R1–R5 diff vs PR #61 head `650bc2e`.
3. Owner decisions ODR-INT02-01…07; manual Windows GUI smoke.
