# Gate Register — Agent C (Phase 01C)
2026-12-04 | Statuses: PASS (evidence closes gate) · PARTIAL (some criteria evidenced) · BLOCKED (needs external authorization/eligibility) · NOT RUN (could run with access) · N/A

Phase 00 gate definitions: `docs/phase00/TECHNICAL_FEASIBILITY.md` §1. Agent C owns G01, G10, G13; the AI/data/cloud licensing portion of G11; the cloud-synchronization portion of G12. G02–G09 are owned by Agents A/B and are not assessed here.

| Gate | Criterion (Phase 00) | Evidence produced | Status | Blocker / what closes it | Owner action | Feature IDs |
|---|---|---|---|---|---|---|
| **G01** Discovery data | Eligible commercial provider, contract, Persian IG search coverage, dates, views, freshness, quotas, storage, licence, cost | Provider matrix (16 sources), terms/sanctions clauses quoted, cost/user, 14 Persian queries drafted, fallback contracts + tests (`discovery.py`) | **BLOCKED** | No eligible provider for an Iran-located operator/users; for a non-sanctioned operator, only watchlist-based (Business Discovery) and per-user hashtag search are lawful; platform-wide reel search not available lawfully | Decide operating entity + user geography; sanctions counsel; Meta app + Business Verification + test account if non-sanctioned | BB-DISC-001..016 |
| G01.q | ≥10 Persian queries, manual relevance | Queries + hashtags + normalization ready | **NOT RUN** | No lawful credential | Provide Meta dev app/test account (non-sanctioned entity) or vendor test credits via sales | BB-DISC-001/004 |
| **G10** AI | Provider eligibility for entity and users | Official country lists/terms for 13 providers | **BLOCKED** | Iran excluded/unsupported by OpenAI, Anthropic, Gemini, Mistral (named), xAI, Cohere; US hosts; DeepSeek/Qwen unclear | Entity/geography decision + counsel | BB-AGT-001 |
| G10.cap | Structured output, tools, multimodal, context | Official docs comparison | PARTIAL (doc-only) | Live measurement | Approve eval budget (< USD 5 est.) once eligible | BB-AGT-001/003/006 |
| G10.fa | Persian quality | 12-case dataset, validated checkers, rubric, 3 CC0 vision fixtures with ground truth | **NOT RUN** (live) | Eligible provider + 2 native reviewers | Nominate reviewers | BB-AGT-015, BB-DIR-001/006 |
| G10.cost | Latency/cost | Pricing-based model; measured fixture prompt sizes | PARTIAL | Live usage telemetry | — | BB-AGT-004 |
| G10.ret | Retention terms | Documented per provider | PASS (documentation) | Contract/DPA review at selection | Legal review | BB-CORE-014 |
| G10.safety | Tool-call safety / red-team | 55 deterministic tests: invalid outputs, tool errors, conflicts, unauthorized ops, FA/EN prompt injection, poisoned research, cross-brand leakage, approvals, audit tamper | **PASS (prototype, mock)** | Repeat with live models (behaviour under real model outputs) | — | BB-AGT-003/008/011 |
| **G13** Commerce/hosting | Lawful hosting, TLS, provider terms, payment sandbox, backup restore, deletion, security | Hosting + payment eligibility table with quoted clauses; cost model 100/1k/10k × low/med/high; architecture recommendation | **BLOCKED** (legal/commercial) / PARTIAL (analysis) | Entity decision; Iranian gateways need Enamad + Iranian IP; Western processors exclude Iran; no deployment allowed in Phase 01 | Entity decision; Enamad/tax file if Iran route; approve Phase 02 sandbox | BB-ACC-008/010/011 |
| G13.sandbox | Payment sandbox, backup restore | — | **NOT RUN** | Requires accounts/infrastructure (forbidden) | — | BB-ACC-008 |
| **G11** (AI/data/cloud part) | Licences of AI/data/cloud deps | Dependency licences (pydantic/pytest MIT), fixture licences (CC0 w/ SHA-256), open-weight licence table, data-terms constraints, GPL-3.0 Jupitrr Cut warning | **PARTIAL** | Contract review of selected AI/data vendors; Mistral Small 4 licence ambiguity | Legal review at selection | BB-TPL-002 (pattern), BB-DISC-016 |
| **G12** (cloud sync part) | Divergent revisions, outbox dedupe, no duplicate external effect | Design (CLOUD_COST_MODEL §6); prototype: digest-bound single-use approvals, stale revision rejection, atomic apply + rollback, no mutation on failure | **PARTIAL** | Real PostgreSQL outbox + client sync tests (Phase 02/03) | — | BB-CORE-009, BB-AGT-009 |

## NOT RUN register (explicit)
1. All live Persian Discovery queries (14) — no credentials, eligibility unresolved.
2. All live AI model calls (Persian writing, structured output rate, tool selection, vision on 3 fixtures, latency, token counts).
3. Native-speaker rubric scoring.
4. Account-level Jupitrr audit (paid trial not purchased per rules).
5. Hosting deployment, TLS, backup-restore drill, payment sandbox (deployment/purchase forbidden).
6. Live `OpenAICompatAdapter` request (code path implemented; disabled without `BLUEBERRY_LIVE_EVAL=1`).

## Owner requirements (actionable)
| # | Decision / input | Unblocks |
|---|---|---|
| O1 | Legal operating entity and country; target user geography (inside/outside Iran) | G01, G10, G13 |
| O2 | Sanctions counsel opinion (OFAC ITSR incl. §560.540 scope; EU 267/2012; Meta Commercial Terms) | G01, G10, G13 |
| O3 | If non-sanctioned entity: Meta developer app, Business Verification, Instagram professional test account; Advanced Access request with allowed-use narrative | G01.q, G06 (Agent B) |
| O4 | Approve AI eval budget (est. < USD 5) and one eligible provider account; credentials via secret store, never chat/repo | G10.fa, G10.cap |
| O5 | Nominate two native Persian reviewers | G10.fa |
| O6 | Optional: request Modash/HypeAuditor test credits via sales (no purchase) | G01 enrichment |
| O7 | Approve that BB-DISC-002/003/004 remain disabled unless O1–O3 succeed; approve proposed IDs in JUPITRR_FEATURE_RECONCILIATION §3 | Scope |
| O8 | If Iran route: Enamad, tax file, domestic hosting choice; accept AI degradation or approve future GPU/open-weight study | G13, G10 |
| O9 | Optional: authorized Jupitrr trial for account-level audit | Parity evidence |
