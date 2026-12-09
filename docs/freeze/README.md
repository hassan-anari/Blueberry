# Blueberry — Architecture Freeze, 2026-12-07

**Owner-accepted native feasibility baseline; not production or release approval.** All five native workstreams are frozen; no more standalone feasibility iterations unless material new evidence or an explicit owner decision requires one. Cloud/provider gates remain open. This package is the current normative architecture and scope overlay; Phase 00 originals remain immutable historical evidence. All feature implementation statuses remain NOT_IMPLEMENTED in the production inventory.

Read in order:
- [ARCHITECTURE_FREEZE.md](ARCHITECTURE_FREEZE.md): frozen decisions and module contracts.
- [EVIDENCE_AND_GATES.md](EVIDENCE_AND_GATES.md): exact inputs, owner reports, gate status, limitations.
- [DEPENDENCY_REGISTER.md](DEPENDENCY_REGISTER.md): selected stack, source pins and unresolved release provenance.
- [TECHNICAL_BACKLOG.md](TECHNICAL_BACKLOG.md): deferred defects, owners by phase and acceptance.
- [FEATURE_INVENTORY.json](FEATURE_INVENTORY.json) / [FEATURE_INVENTORY.md](FEATURE_INVENTORY.md): reconciled working register; original IDs retained.
- [DELIVERY_AND_DESIGN_HANDOFF.md](DELIVERY_AND_DESIGN_HANDOFF.md): next design stage and proposed implementation DAG.
- [HANDOFF.md](HANDOFF.md): checkpoint and verification instructions.

Authority: explicit owner scope > this freeze > non-conflicting Phase 00 requirements > feasibility proposals. Where a live provider is blocked, do not implement a false success path. New proposals explicitly marked pending are not scope approvals. Root AGENTS.md is mandatory. Nothing here merges a spike or authorizes production work; design and subsequent implementation require owner approval.

## Owner-approved design and distribution supplement (2026-12-07)

[Design direction](../design/VISUAL_DIRECTION.md) and [Core-only distribution/GitHub Releases updates](../design/DISTRIBUTION_AND_UPDATES.md) clarify F02/F11 and CORE-015/017–019 without changing frozen feature IDs or closing release gates. In-app updates are required; optional resources download only by user action. These supplements arrived with design PR #10 (final design closure 2026-12-08; design frozen, see ../design/README.md).

## Owner-approved operational Agent supplement (2026-12-09)

[AGENT_CAPABILITY_BRIDGE.md](AGENT_CAPABILITY_BRIDGE.md) records the V1 product direction: a real operational, context-aware Agent integrated with permitted application modules, including Director and Subtitle, and version-aware in-product guidance/onboarding. It adds cross-phase delivery and acceptance obligations without claiming implementation or changing historical feature counts. The concrete bridge protocol and tool contracts require design approval after Phase 03 combined acceptance; external and release gates are unchanged.
