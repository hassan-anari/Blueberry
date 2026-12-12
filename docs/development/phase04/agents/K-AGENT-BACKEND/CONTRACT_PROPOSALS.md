# Additive contract proposals (NOT applied)

`contracts/v1` is unchanged by this branch (server-ci contract delta guard). The implementation stays inside the
accepted 1.0.0 (+P-1/P-2) surface. Each item below is an **exact additive proposal** for owner/API review; none is
required for what is implemented, each closes a documented gap. All are optional members / new operations under
`x-since: 1.1.0`; 1.0 readers are unaffected (reader profile ignores unknown members).

| Id | Gap (requirement) | Proposal |
|---|---|---|
| CP-K1 | Fast/Auto/Advanced is server-config only; the desktop cannot choose (PROVIDER_OPERATIONS, AGENT_CHAT_UX composer) | `agent.v1.json#/$defs/SendMessage.properties.route_mode`: `{"type":"string","enum":["fast","auto","advanced"],"x-since":"1.1.0"}` (optional, default server `auto`); same on `EditMessage` and `Regenerate`; `AgentCapabilities.properties.route_modes` (array of the same enum, x-since 1.1.0) advertising the admitted modes. Extensible enum, fallback `auto`. Server column `agent_runs.route_mode` already exists. |
| CP-K2 | BB-AGT-013 export of own chats (Markdown/JSON) has no operation | `POST /conversations/{conversation_id}/exports` (Idempotency-Key; body `{"format":"markdown"\|"json","branch_id":Uuid\|null}`) → `201 Artifact` (kind `generated_file`, produced by the existing deterministic exporters, downloadable through `createArtifactDownloadIntent`). Never blocked by quota. |
| CP-K3 | BB-BRAND-012 memory history (source vs inference, who/when) is stored but not readable | `GET /brands/{brand_id}/memories/{memory_id}/revisions` → page of `MemoryRevision {fact_id, revision, change (create\|correct\|approve\|disable\|enable\|status\|delete\|source_deleted), status, origin, source, actor_account_id, redacted, created_at, value\|null}`. |
| CP-K4 | AGENT_OUTPUT_CONTRACT lists `GET /artifacts/{id}/versions` and revision-guarded `DELETE /artifacts/{id}`; OpenAPI does not | Add both operations; DELETE requires `If-Match: "rev-N"` and Idempotency-Key, answers 202 Artifact (status `deleted`). Server tombstone function exists (`artifacts.tombstone`). |
| CP-K5 | Run failure detail carries the provider class only as text in `Problem.detail` | `Run.provider_error`: `oneOf [ProviderError, null]` (x-since 1.1.0), filled when `error.code` is `provider_error`/`rate_limited`. |
| CP-K6 | Internal undo exists only as a model-proposed `proposal.revert` | `POST /agent/proposals/{proposal_id}/revert` (owner, `approve` permission, Idempotency-Key) → `201 Proposal` (new pending revert proposal bound to current heads); 409 when not revertible. |
| CP-K7 | `unknown` runs (uncertain external effect) have no reconcile operation (Phase 07 relevance) | Operator-plane `POST /admin/agent/runs/{run_id}/reconcile` per PROVIDER_OPERATIONS minimal admin plane (no desktop route). Until then reconciliation is an operator action; `retry` is refused for `unknown`. |
| CP-K8 | `waiting_approval` exists in the run state machine but V1 decides proposals out of run | Clarify in SPEC §6: V1 runs complete after emitting `proposal_ref`/`approval.required`; the decision is independent of the run and never resumes generation. No schema change. |

No contract file was edited. Desktop adoption follows the normal `x-since`/capabilities negotiation once approved.
