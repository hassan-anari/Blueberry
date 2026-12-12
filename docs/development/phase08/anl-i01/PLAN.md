# PH08-ANL-I01 — Local Analytics and Content Performance Workspace (plan)

Baseline: `d64b27b4919062ade047cfb8a4f85ea6c2b34fd3` (head of `phase03/integration`, the promoted common baseline at task
start). Branch `phase08/anl-i01-analytics-workspace`, Draft PR into `phase03/integration`. No merge, promotion, deployment,
live provider activation or merge to main.

## Frozen inputs
- Approved Analytics layouts: `docs/design/layouts/ANL-01-Analytics-Overview.png`, `ANL-02-Content-Insights.png`,
  `ANL-03-Review-Experiments.png`; `docs/design/specifications/SCREEN_SPECIFICATIONS.md#ANL-01..03` (routes `analytics`,
  `analytics/content/:id`, `analytics/review`). States: metric unavailable -> "—" with reason, never 0; small sample
  warning; retention not provided -> explicit empty state; revised snapshot keeps the original.
- Roadmap Phase 08 (`docs/phase00/ROADMAP.md`): actual insights with missingness, deterministic metrics, safe
  recommendation and approved plan diff; no causal overclaims.
- Feature inventory BB-ANL-001..014 (`docs/freeze/FEATURE_INVENTORY.md`). BB-ANL-001/002/007 are gated on
  Meta/API entitlement and live validation (DD-011 OPEN).
- Agent operation inventory (`docs/development/phase04/agent-bridge/TOOL_MATRIX.md` #49-#51): `analytics.get_metrics`
  (read; missing vs zero explicit), `analytics.summarize` (every figure traceable to metric rows), `plan.propose_adaptive`
  (proposal only). All three are server operations of Phase 08 and are NOT admitted; this slice exposes no agent tool.
- Provider feasibility: DD-011 (live Meta analytics is an open external gate; mocks are not live evidence),
  `docs/backend-v1/PROVIDER_OPERATIONS.md` (analytics/review needs an admitted capable model).
- Content Domain: native entity API (`bbf_storage_sync.h`: entity list/get/create/update/history, autosave), storage
  stage/authority policy (enforced inside every entity write), `domain.v1` DocumentData / DocumentKind, W01 Content
  Workspace service (`bb_content.h`), Shared UX kit (`bb_ui_kit.h`) and presentation rules (`bb_present.h`).

## Scope (this slice)
1. Performance record = ONE revisioned `document` entity (doc_kind `note`, schema `blueberry.performance_record.v1`)
   bound to the EXACT content identity (content id + the content revision and digest it was entered against). No second
   database. Several records (observation snapshots) per content item.
2. Manual entry and revision of user-verified metrics (views, reach, likes, comments, shares, saves, profile visits,
   follows). Empty = not provided (JSON null), 0 = an observed zero. Revisions bind the exact base (rev + sha256);
   storage history keeps every prior observation (revised values are never rewritten in place silently).
3. Observation period (inclusive start/end calendar dates), observation date, optional user-provided publication date
   and remote media id, provenance (source `manual_entry`, user verification confirmation, free-text reference).
4. Deterministic integer calculations with explicit numerator/denominator: engagement rate, save rate, share rate,
   views per reached account, follows per profile visit; unavailable with a reason when a part is missing or the
   denominator is zero/missing; never a 0 substitute.
5. Summaries for a date range (inclusive): latest record per content within the range, totals with "n of N records
   report this metric", medians; content comparison against the median of the same format and similar post age
   (sample count stated, small-sample warning, no ratio below the minimum sample).
6. Structured findings (deterministic rules, observational caveat on every finding, no causal wording) exportable as
   `blueberry.analytics_findings.v1` JSON for later planning/review.
7. Provider states: live Instagram Insights retrieval, account connection, AI review and plan proposals shown as
   BLOCKED with their gate. Nothing is fetched, simulated or inferred.
8. Write gate: records are written only in never-linked local workspaces (contract proposal ANL-CR-01 not admitted);
   linked workspaces show records read-only with the reason. Unsaved edits of an existing record are autosaved in
   storage for restart recovery.

## Not in scope / gated
Live Insights retrieval, Meta account connection, provider automation, retention/watch-time (provider-only),
keyword/form outcome attribution (Automation module), AI periodic review, adaptive plan proposals, experiments,
report file export, server sync of records.

## Contract position
No public contract is admitted. Proposals are recorded in `CONTRACT_PROPOSALS.md` (ANL-CR-01 record body schema,
ANL-CR-02 findings interchange schema).
