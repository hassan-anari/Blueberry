# Personal AI Agent — Prototype Architecture
Phase 01C | 2026-12-04 | Agent C | Code: `spikes/intelligence/blueberry_intel/` | Status: **PROTOTYPE (mock domain services; not production)**

Feature scope exercised: BB-AGT-001..015 (except 013 conversation history UI), BB-BRAND-003/005/008/009/010/011/012, BB-PLAN-001/004/005/011/012, BB-DIR-001..010/012/013, BB-SUB-024, BB-ANL-005/006/010/011/012, BB-DISC-005..009/012/016. The prototype does **not** implement production Workspace, Instagram, sync or persistence modules (owned by other phases/agents); it talks to them through explicit contracts (`models.py`) implemented by in-memory mocks (`store.py`).

## 1. Turn pipeline
```
user request ──► assemble_context (tenant/workspace/brand scoped)
                   POLICY (p0) · BRAND_PROFILE (p0) · APPROVED_FACTS[fact_id] (p1)
                   CONTENT_HISTORY (p2) · <untrusted_data> blocks, scanned (p3) · USER_REQUEST (p0)
                   └─ token budget: drop p3→p1 first; record `dropped`; never drop p0
            ──► ModelRouter (capabilities + budget + fallback) ──► model proposes tool calls
            ──► per call:
                  reject if tool unknown / not model-callable / args contain tenant_id|workspace_id|brand_id
                  1 validate input (Pydantic, extra=forbid)          → invalid_input  (no model call, no mutation)
                  2 authorize role + brand ∈ principal's workspace   → unauthorized
                  3 approval gate (sensitive or needs_approval)      → needs_approval (ApprovalRequest bound to sha256(tool,args))
                  4 execute handler (generative step via router + JSON schema; deterministic steps in code)
                  5 validate output (schema + business rules)       → invalid_output (nothing mutated)
                  6 audit (hash-chained) incl. provenance ids + usage (mock/measured flags)
```
Max 6 tool calls per model turn. A model can never choose tenant, workspace or brand; they come from the authenticated session (`Principal`).

## 2. Components
| Module | Responsibility | Feature IDs |
|---|---|---|
| `models.py` | Versioned contracts (`phase01c.v1`): Principal/roles, BrandProfile (goals, personas, pillars with share sum check, equipment, constraints), BrandFact with source/status/revision, ContentItem with stage + approved flag, typed tool outputs (IdeasResult, ContentPlan, Script, Scene/Shot, LocationAssessment with observed/inferred/unknown, ShootingPlan, Caption with IG limits, CalendarProposal, Recommendation) | BRAND, PLAN, DIR, AGT-003 |
| `store.py` | `MemoryStore` (profile + facts; approve/disable/delete/correct; history; grounding returns **only APPROVED facts of this brand/workspace**; deletion redacts history), `ContentRepo` (mock content service + plan revision), `ApprovalGateway` (digest-bound, single-use, editor+ decides), `AuditLog` (append-only SHA-256 chain, `verify_chain()`) | BRAND-012, AGT-007/008, WORK-005 |
| `context.py` | Context assembly, provenance list, untrusted-data wrapping, FA/EN injection scanner, budget-based dropping | AGT-002/011/012 |
| `providers/` | Adapter contract, scripted mock, OpenAI-compatible live adapter (gated), router with budget and fallback | AGT-001/004/014 |
| `tools/registry.py` | ToolSpec: input/output models, min role, sensitivity (READ/PROPOSE/SENSITIVE), `needs_approval`, `model_callable` | AGT-003/008 |
| `tools/impl.py` | 8 prototype tools + `apply_calendar_proposal` (sensitive, user-action-only) | see §3 |
| `orchestrator.py` | `Agent.execute` (single tool) and `Agent.turn` (model-routed) | AGT-002/003/005 |
| `director.py` | Deterministic shooting plan from script + assessment + equipment | DIR-003..013 |
| `analytics.py` | Age-normalized, sample-gated, association-only recommendations | ANL-005/006/010/011/012 |
| `discovery.py` | Discovery contract with legal basis; manual references; hashtag budget; documented outlier score | DISC-005..009/016, G01 |
| `persian.py` | Normalization for matching, digits, Persian ratio, Arabic-variant detection, ZWNJ-aware word count, speaking-time and token estimates | AUTO-005, DIR-003 |

## 3. Tools
| Tool | Sensitivity | Model-callable | Generative step | Deterministic guards |
|---|---|---|---|---|
| `generate_ideas` | PROPOSE | yes | ideas JSON | pillar ∈ profile, count exact, cited `source_refs` ⊆ supplied untrusted refs, prohibited claims |
| `create_30_day_plan` | PROPOSE | yes | ideas in ≤20 chunks | publishing days, blocked dates, posts/week vs slots conflict, pillar shares (largest remainder + spread), **approved/scheduled items locked**, filming session ≥2 days before publish on filming day |
| `create_or_revise_script` | PROPOSE | yes | script JSON | language, hook first, CTA present, prohibited claims, Persian ratio ≥0.8, no Arabic ي/ك, estimated duration within max(5 s, 25%) of target, revision increments |
| `generate_shot_list` | PROPOSE | yes | none (deterministic) | only inventory cameras, contiguous scene timing, B-roll inserts, room-tone when noise unknown, unknowns → uncertainties + checklist questions |
| `analyze_location` | PROPOSE | yes | vision JSON | input requires `consent_id`; dimensions/lux/noise/area **cannot be OBSERVED**; may not cite unsupplied images; routed only to VISION adapters |
| `prepare_caption` | PROPOSE | yes | caption JSON | ≤2,200 chars, ≤30 hashtags well-formed, CTA ∈ approved CTAs, prohibited claims, Persian gates |
| `recommend_changes` | READ | yes | none | see ADAPTIVE section in FEASIBILITY_REPORT |
| `propose_calendar_changes` | PROPOSE | yes | none | stale plan revision rejected, cross-brand/tenant ids rejected, flags `touches_approved_content`, never mutates |
| `apply_calendar_proposal` | SENSITIVE | **no** | none | approval bound to exact proposal digest, single use, editor+ approver, brand match, revision match, all-or-nothing rollback, removal = soft unschedule (never hard delete) |

## 4. Memory and provenance
- Fact sources: `user_stated` (auto-approved), `website`, `imported`, `agent_inference` (PROPOSED until a user approves → becomes `user_approved_inference`).
- Statuses: proposed / approved / disabled / deleted. Only **approved** facts enter context, each prefixed with its `fact_id`; the audit `tool.ok` event stores the provenance id list (`profile:`, `fact:`, `content:`, `ext:`) of every input used.
- Deletion replaces value in current record **and history** with `[deleted]` (tested).

## 5. Isolation
- All stores check `(tenant_id, workspace_id)` from the Principal on every read and write; brand lookups across workspaces return the same "not found" error (no existence oracle).
- Tested leak paths: other-tenant brand, other-tenant content id in a tool argument, other-tenant facts in prompt, model-supplied scope fields, cross-tenant id inside an apply proposal (rolled back).
- Production mapping: PostgreSQL row-level security with `tenant_id` + `workspace_id` on every table, plus service-layer checks (defence in depth).

## 6. Approvals and audit
- Approval = (tool, sha256 of canonical args) → pending → approved/rejected by editor/owner → consumed once. Tampering with args after approval invalidates it (tested).
- Audit: append-only, SHA-256 hash chain over (seq, time, tenant, workspace, actor, action, detail, prev). Tamper-evident (tested), not tamper-proof; production should anchor periodic chain heads to WORM/object-lock storage.

## 7. Safety tests (55 deterministic tests, no network)
| Category | Tests |
|---|---|
| Invalid outputs | non-JSON, schema violation, unknown pillar, prohibited claim, Arabic letter variants, duration mismatch, unapproved CTA, >30 hashtags, location over-claim, unsupplied image ref, fabricated source ref, stale proposal |
| Tool errors | primary timeout → fallback; all providers down → tool_error with no mutation; vision outage never falls back to non-vision; budget exhaustion blocks call before sending |
| Conflicting constraints | posts/week > available publishing days; blocked dates; slots already holding approved content |
| Unauthorized operations | viewer generate; contributor approve; unknown tool; non-model-callable sensitive tool; missing consent |
| Prompt injection | FA and EN patterns detected; poisoned text withheld while clean references kept; injected sensitive call rejected; sensitive tool not offered to model |
| Poisoned research data | fabricated `source_refs` rejected; untrusted blocks lowest priority and dropped first under budget |
| Cross-brand leakage | other tenant brand/content/facts/scope override; apply rollback on cross-tenant id |
| Memory | inference not grounded until approved; deleted facts not grounded and redacted in history; provenance id in prompt |
| Audit | chain verifies; tamper detected |

## 8. Known limitations (prototype)
- In-memory stores; no persistence, sync, concurrency control or multi-process approvals.
- Regex injection scanner is a **defence-in-depth signal, not a guarantee**; primary defences are untrusted-data separation, no secrets in context, typed tools, and approval gating of sensitive actions.
- Token counts are heuristic estimates; live adapters report measured usage.
- Persian quality gates are orthographic, not semantic; semantic quality requires live eval + native reviewers.
- Recommendations use medians and MAD over small samples; no statistical significance claimed by design.
