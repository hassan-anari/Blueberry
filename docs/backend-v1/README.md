# Blueberry — Backend and Agent contract supplement v1
Date: 2026-12-08. Owner direction: approved server-side architecture and OpenRouter as initial development gateway; familiar modern native chat UX. This is a documentation-only supplement for review, not implementation, release approval, or a change to Phase 02 scope.

**Executable contract (2026-12-09):** [contracts/v1/SPEC.md](../../contracts/v1/SPEC.md) and its machine sources are normative for identifiers, wire formats, sync, events, agent envelopes, desktop transport and native interop. Where this prose differs, contracts/v1 wins; hand-off state is in [HANDOFF.md](HANDOFF.md).

Read in order:
- [ARCHITECTURE.md](ARCHITECTURE.md): backend boundaries, stack, security and delivery.
- [API_CONTRACT.md](API_CONTRACT.md): frontend/backend interface baseline, resource and event semantics.
- [AGENT_SESSIONS_AND_MEMORY.md](AGENT_SESSIONS_AND_MEMORY.md): durable conversations, model-independent context, execution, memory, approval, data lifecycle.
- [AGENT_CHAT_UX.md](AGENT_CHAT_UX.md): native chat behavior, Markdown, attachments, streaming, interactive typed outputs.
- [OPENROUTER_EVALUATION.md](OPENROUTER_EVALUATION.md): initial free-model shortlist, no-spend policy, evaluation protocol.
- [ACCEPTANCE_AND_HANDOFF.md](ACCEPTANCE_AND_HANDOFF.md): phase boundaries, acceptance matrix, unresolved decisions.

Implementation and decisions:
- [DECISION_REGISTER.md](DECISION_REGISTER.md): authoritative supplement decisions, deferred choices, deadlines and evidence gates.
- [DESKTOP_API_REQUIREMENTS.md](DESKTOP_API_REQUIREMENTS.md): one shared HTTP stack, authenticated API/SSE/upload requirements, CR-002 gap.
- [AGENT_OUTPUT_CONTRACT.md](AGENT_OUTPUT_CONTRACT.md): typed blocks, stream lifecycle, generated files and immutable artifacts.
- [IMPLEMENTATION_ROADMAP.md](IMPLEMENTATION_ROADMAP.md): pre-Phase-03 contract checkpoint and phase sequencing.
- [PROVIDER_OPERATIONS.md](PROVIDER_OPERATIONS.md): task routing, admin controls, budgets and server jobs.
- [OPENROUTER_EVIDENCE.md](OPENROUTER_EVIDENCE.md): dated public metadata, source limits and required runtime evidence.
- [CHAT_VISUAL_SPEC.md](CHAT_VISUAL_SPEC.md): component-level native chat visual implementation specification; existing frozen visuals preserved.

Authority and immutable inputs:
- [Architecture freeze](../freeze/ARCHITECTURE_FREEZE.md), [inventory](../freeze/FEATURE_INVENTORY.json), [gates](../freeze/EVIDENCE_AND_GATES.md), [design](../design/VISUAL_DIRECTION.md), [routing](../design/navigation/NAVIGATION_ROUTING.json), [distribution](../design/DISTRIBUTION_AND_UPDATES.md), and root AGENTS.md.
- Historical AI prototype PR #3 at 520adf1ca572467162771cf1572ddae4f2112378; Instagram PR #2 at b35a95e86509e695b91a89ab17c50f5cc1a654d7. Selective source reuse only; no blanket merge. Prototype tests are not live approvals.
- Original base main dc5f72968cca36cfa4dddab76f097c0c2eb1bc1e; Phase 02.5 reconciled on accepted main 6eaf7681153a06555e82420142e739307f532372. No frozen inventory IDs, design images, route IDs, implementation status or active Phase 02 branches changed.

Status: owner-approved product direction, with engineering defaults selected under owner delegation on 2026-12-08. DECISION_REGISTER.md distinguishes selected decisions, provisional defaults and open gates. Interface details are the engineering baseline to validate before implementation. Actual provider eligibility, privacy/retention, live quality, hosting and production approval remain open. No provider calls, credentials, purchases, deployment, tests or release in this documentation task.
