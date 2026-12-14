# Agent contract 1.1.0 — candidate (PH04-AB-M1, M1.3)

Status: **CANDIDATE on `phase04/agent-bridge-m1`** — applied to `contracts/v1` on this branch only so that the
implementation is validated against it. Approved direction: "Agent contract 1.1.0" (owner, 2026-12-10, Amendment C).
Adoption into the accepted baseline is decided by contract review; it is not implied by this branch.

## Guard

- `tools/contracts/validate.py` (contracts-v1): passes with the candidate (local run: 4084 assertions, 0 failed,
  13 checks; CI run recorded in HANDOFF).
- `server/scripts/contract_delta.py` (server-ci): unchanged rule for the Phase 03 delta; the candidate files are pinned
  file-by-file in `CONTRACT_DELTA_AGENT_1_1_0.sha256` (this directory). Any further edit of a candidate file fails
  server-ci until re-pinned with `--write-candidate` and recorded here. This is a reviewable record, not a bypass.

## Changes (all additive within API major v1)

| Id | File | Change | Compat |
|---|---|---|---|
| C1 | `schemas/agent.v1.json` | `x-contract.version` 1.0.0 → **1.1.0**. New `$defs` (x-since 1.1.0): `RouteId`, `CapabilityState` (extensible), `CapabilityOp`, `CapabilitySnapshot`, `SurfaceContext`, `DeviceBinding`. `SendMessage.context` gains optional nullable `surface`, `capabilities`, `device` | 1.0 readers ignore unknown members; 1.1 clients emit them only when the server advertises agent ≥ 1.1.0 (`refmodel.may_emit`) |
| C2 | `schemas/agent.v1.json` | `BlockKind` + `local_action` (extensible enum; old readers render `fallback_text` / `unavailable`) with payload `{request: LocalActionRequest, display_name}`; new `LocalActionState` (extensible), `LocalActionRequest`, `LocalActionAck`, `LocalActionOutcomeState` (extensible), `LocalActionOutcome`, `LocalAction`; `AgentCapabilities.local_ops` | Additive |
| C2 | `openapi/blueberry-api.v1.yaml` | `GET /agent/local-actions/{action_id}` (`getLocalAction`), `POST …/ack` (`ackLocalAction`), `POST …/outcome` (`reportLocalActionOutcome`); parameter `LocalActionId` | New endpoints; Idempotency-Key on both POSTs |
| CP-K6 | `openapi/blueberry-api.v1.yaml` | `POST /agent/proposals/{proposal_id}/revert` (`revertProposal`) → 201 Proposal | New endpoint (needed for M1.5 user Undo without a model turn) |
| CP-K8 | `SPEC.md` §6 | Run completion/approval clarification (runs complete after `proposal_ref`/`local_action`; decisions and outcomes never resume generation) | Text only |
| — | `SPEC.md` | Counts 51 → 55 paths, 60 → 64 operations; §6 block list + local-action and revert paragraphs | Text |
| — | `policy/compat.v1.json` | Classifies the new enums: `CapabilityState`, `LocalActionState`, `LocalActionOutcomeState` extensible; `LocalActionRequest.requires_confirmation` closed (unknown ⇒ refuse, security) | Required by the compat check |
| — | `examples/` | 3 valid (`agent-local-action`, `agent-local-action-outcome`, `agent-send-message-context`), 2 invalid (unknown confirmation; outcome without digest) | |

## CP-K items not in this candidate

CP-K1 (route modes), CP-K2 (chat export), CP-K3 (memory history), CP-K4 (artifact versions/delete), CP-K5
(`Run.provider_error`), CP-K7 (operator reconcile of `unknown` runs) are **not needed by M1** and stay unapplied;
they can join the same 1.1.0 review without conflict (all additive). Rationale: Amendment C — do not silently expand
admitted scope.

## Native side

No native contract (`include/bbf/*`, `contracts/v1/native/*`) change is required by C1/C2: the desktop speaks the
1.1.0 wire format through the existing `bbf_api` client. CR-002 remains an abstract dependency (no signatures).
