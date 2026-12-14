# PH04-AB-M1 — Owner decisions and amendments (record)

Recorded 2026-12-10 from the owner's PH04-AB-M1 instruction. Architecture record: PR #63 @
`0f62d45d6ed4054f80960910b3279f052346e951` (preserved; this branch starts from it).

## Decisions

OD-AB-01..OD-AB-16 (OWNER_DECISIONS.md) are **approved as recommended**, amended as follows. Where an amendment
differs, the amendment governs.

## Amendment A — Bounded multi-step execution

| Item | Decision | Where designed |
|---|---|---|
| M1 execution model | Independent cloud run + local action (OD-AB-01 A); one-tap continuation when another model run is required | EXECUTION_PROTOCOL §3–§6 |
| User-facing modes | **Answer · Plan · Execute** (`answer_only`, `plan`, `auto`) | PERMISSIONS §3 |
| Declared local workflow | One action may run several deterministic steps without repeated confirmations | EXECUTION_PROTOCOL §6 |
| Bounded execution session | Future, **milestone M1b (after M1, within V1)**; not implemented in M1 | below; IMPLEMENTATION_PLAN §2a |

Bounded execution session — reserved design (not implemented in M1):

- `ExecutionSession {session_id, plan_digest, scope, permitted_ops[], max_actions, max_duration_s, model_budget
  (tokens/requests), state, created_by, approved_at}` created only from an explicit user approval of one plan card.
- Continuation: the server may start the next model run itself when a local outcome of that session arrives, as long
  as the next call is in `permitted_ops`, inside scope, and within all budgets; the session's durable progress is the
  sequence of its actions (EXECUTION_PROTOCOL §12 states apply to each).
- Cancel: one session cancel stops further runs and cancels its pending/running actions.
- Any new authority (op outside `permitted_ops`, another brand/content), sensitive egress (consent kinds) or external
  effect requires a separate approval and never extends the session silently.
- M1 keeps the hooks compatible: local actions carry `run_id`; a future optional `session_id` is additive.

## Amendment B — Delivery and effect correctness

Normative in EXECUTION_PROTOCOL §12: explicit `requested / acknowledged / delivery_uncertain / effect_unknown /
terminal:*` states; missing ack ≠ non-delivery; durable reconciliation before any retry; recovery boundary
B0–B5 (temp → verified final → revision commit → ledger → report); full-identity digest binding; attributable late
outcomes; no cross-account disclosure; no automatic replay of uncertain effects. Tests: interruption injected at each
boundary (ACCEPTANCE_MATRIX 05-03 extended).

## Amendment C — Defaults and contract review

- TTL, concurrency and action limits are configurable initial defaults (EXECUTION_PROTOCOL §12.6).
- Keyboard shortcuts checked against the shell registry; OD-AB-13 amended (F1 help; no global walkthrough keys).
- Agent contract **1.1.0** is the approved direction. The exact additive C1/C2 changes and the applicable CP-K
  amendments are prepared as one coherent candidate in `contract/` with its own guard record; contract validation is
  not bypassed.
