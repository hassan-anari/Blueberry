# PH03-INT02 — owner decision records and requests

Nothing in this file is claimed as approved unless it cites an existing owner decision. Requests are open until the
owner records a decision (DECISION_LOG.md, new IDs from P03-D-24).

| ID | Kind | Subject | Status | Exact ask / basis |
|---|---|---|---|---|
| ODR-INT02-01 | Contract addition | OD-10: six size-gated members appended to `bbf_ui_account_ops` (`verify_email`, `link_workspace`, `sync_now`, `set_live`, `export_start`, `status_json`) | **REQUESTED** — implemented in one isolated commit `1e19d69`, not adopted; `BBF_CONTRACT_VERSION` unchanged | OD10_CONTRACT_PROPOSAL.md (exact declaration, rules, evidence). Adopt (owner picks 1.4.1 / 1.5.0) or drop `1e19d69`. |
| ODR-INT02-02 | Configuration policy | Server origin: user setting `api.origin` + empty build default `BB_API_ORIGIN_DEFAULT`; staging/production defaults table | **REQUESTED** | SERVER_ORIGIN_POLICY.md. Until approved every build ships with no server. |
| ODR-INT02-03 | Scope disposition | R-10 approval UI route (RevisionRef approvals: grant/check from the content screens) | **REQUESTED (proposed: DEFER to Phase 04 Agent/content integration)** — NOT approved | Today: API (`bbf_approval_grant_ref/check_ref`) + storage + E2E step 9 only; no approval UI route in Phase 03. The content screens that display a revision belong to Phase 04; a Phase 03 route would be a screen without its content. |
| ODR-INT02-04 | Confirmation | O-OD2 contract re-pin: `contracts/v1/policy/state-machines.v1.json` → `a1fa5d3e…c8a2db`, `contracts/v1/fixtures/state/sequences.json` → `332bdc69…524891` added to `CONTRACT_DELTA_P1_P2.sha256` | **APPLIED under P03-D-15** (OD-2 approved: "wire-policy amendment, forward migration and storage switch applied together"); owner confirmation of the exact digests requested | REMEDIATION_INT02.md §R3; guard refusal before the re-pin and PASS after are both in int02/evidence. |
| ODR-INT02-05 | Test arrangement | G-WIN-E2E arrangement: disposable windows-2025 runner, native backend on loopback, throw-away CA in that runner's Root store, Celery broker via the existing `BLUEBERRY_CELERY_BROKER_URL` setting on PostgreSQL (no Redis on Windows), hash-pinned Windows-only `tzdata` extra | **REQUESTED** (acceptance of the arrangement as G-WIN-E2E evidence) | REMEDIATION_INT02.md §R5 |
| ODR-INT02-06 | Ownership | F-INT-03: C-STORAGE takes ownership of the integration-authored storage code (`da03137`, R1, R3 m0007) | **REQUESTED from C-STORAGE** (acknowledgement recorded as an obligation) | agents/C-STORAGE/HANDOFF.md § Integration-authored storage code |
| ODR-INT02-07 | QA guard | E-QA's `server/qa_validation/tests/test_qa_contract_compat.py::test_delta_is_exactly_the_pinned_files` hard-codes the Phase 03 contract delta set; the approved O-OD2 amendment adds two files, so the E-QA guard fails as designed | **REQUESTED from E-QA** (update PINNED in the targeted delta review; not edited by A — E-owned path) | qa-phase03-backend-validation run on the candidate: 1 failed / 49 passed, exactly this assertion |

## Preserved (unchanged by PH03-INT02)
- **OD-5 (P03-D-17) DEFERRED** — whole-workspace deletion not authorised. R2 adds *close* (and reopen), never delete;
  no deletion path was added anywhere (storage, composition, UI).
- Separate gates unchanged: owner-profile read-only recovery/diagnosis, production signing/trust (DEC-009), PH03-CR-002.
- Engine activation disabled; no Phase 04/05/06 branch integrated.
