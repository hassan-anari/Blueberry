# Cloud Architecture and Cost Model (Gate G13; G12 cloud-sync part; G11 AI/data/cloud licensing part)
Phase 01C | 2026-12-04 | Agent C | Model: `spikes/intelligence/scripts/cost_model.py` → `evidence/cost_model.json` | Status: **ESTIMATE — nothing deployed, nothing purchased**

## 0. Measured vs estimated
| Kind | What | Source |
|---|---|---|
| **MEASURED** (deterministic, CI) | Prompt characters and heuristic token estimates of the exact prompts the prototype builds from fixtures | `evidence/context_measurements.json` (method: Perso-Arabic 2.5 chars/token, other 4; **not a vendor tokenizer**) |
| **PRICING-BASED ESTIMATE** | Model prices, server/storage prices, SaaS tiers | Official pages retrieved 2026-12-04 (`evidence/ai_providers_research_2026-12-04.md`, `evidence/cloud_pricing_research_2026-12-04.md`); EUR→USD 1.0827 (ECB 2026-12-03); 294,050 toman/USD (Tehran free market 2026-12-04, volatile) |
| **ASSUMPTION** | Calls per user, tokens per call, retry factor, sizing per user bucket | Stated below; to be replaced by pilot telemetry |
| **NOT MEASURED** | Live latency, real token counts, CPU/RAM load per user, storage per user, egress | Requires deployment (forbidden in Phase 01) |

## 1. Measured prompt sizes (fixtures)
| Run | Model calls | Prompt chars | Est. input tokens | Est. output tokens |
|---|---:|---:|---:|---:|
| ideas.generate(3) +5 refs | 1 | 3,876 | 1,154 | 243 |
| script.create | 1 | 2,330 | 654 | 174 |
| caption.prepare | 1 | 2,272 | 638 | 111 |
| location.analyze (text part only) | 1 | 2,335 | 650 | 417 |
| create_30_day_plan (13 slots) | 1 | 2,262 | 632 | 707 |

Fixture prompts exclude the JSON schema (sent separately by adapters) and use a small brand memory. Planning figures below are therefore set **4–7× higher** per call.

## 2. Formulas
```
ai_cost_per_user = Σ_task calls(task, profile) × RETRY_FACTOR × (in_tok(task) × price_in(tier) + out_tok(task) × price_out(tier)) / 1e6
ai_cost_total    = ai_cost_per_user × active_users
infra_usd        = Σ EUR components × 1.0827 + Σ USD components
total            = infra_usd + ai_cost_total
RETRY_FACTOR     = 1.15 (assumption: schema-invalid retries and user regenerations)
```
Payment-processing fees are revenue-proportional and excluded from opex (Zarinpal 0.5% capped at 16,000 T + 500 T; Zibal 1% capped at 20,000 T + VAT on fee).

## 3. AI usage assumptions (per active user per month)
| Task | Input tok/call | Output tok/call | Routed tier | Price in/out per 1M (USD) | Calls low / medium / high |
|---|---:|---:|---|---|---|
| ideas | 4,000 | 1,500 | economy | $0.10 / $0.50 | 4 / 10 / 30 |
| script | 4,500 | 1,200 | efficient | $1.00 / $5.00 | 6 / 20 / 60 |
| revision | 5,000 | 1,200 | efficient | $1.00 / $5.00 | 4 / 20 / 60 |
| caption | 3,500 | 600 | economy | $0.10 / $0.50 | 6 / 20 / 60 |
| plan_chunk | 6,000 | 4,000 | efficient | $1.00 / $5.00 | 2 / 4 / 8 |
| location | 8,800 | 1,200 | efficient | $1.00 / $5.00 | 1 / 4 / 12 |
| chat | 5,000 | 700 | economy | $0.10 / $0.50 | 10 / 40 / 150 |
| review | 12,000 | 2,000 | mid_batch | $1.00 / $5.00 | 1 / 4 / 8 |

Tier price references (list prices 2026-12-04): economy = Claude Haiku 5.5 (≤100k prompt) / gpt-6-luna $0.10/$0.50; efficient = gpt-6.1-terra $1/$5; mid = gpt-6.2-sol / Claude Sonnet 5.5 $2/$10; mid_batch = mid with documented 50% Batch discount. **These are reference prices for an eligible operator only; they are not provider selections.** Persian tokenization may raise counts (Anthropic documents ~30% more tokens for its newer tokenizer; Persian unmeasured) — apply ×1.3 sensitivity.

| Profile | Input tok/user | Output tok/user | All-economy | **Routed** | All-mid |
|---|---:|---:|---:|---:|---:|
| low | 191,816 | 45,769 | $0.04 | **$0.24** | $0.84 |
| medium | 698,278 | 151,570 | $0.15 | **$0.85** | $2.91 |
| high | 2,184,537 | 451,260 | $0.44 | **$2.36** | $8.88 |

## 4. Monthly operating cost — international, non-sanctioned operator (Hetzner EU + AI API)
Infra buckets: 100 users — 1x CPX22 app+worker+PostgreSQL: €16.99; Object Storage (1 TB incl.): €6.49; Storage Box BX11 backups: €3.20; Sentry Developer (free): $0.00; Grafana Cloud free: $0.00. 1,000 users — 3x CPX22 (app, worker, PostgreSQL): €50.97; Volume 100 GB: €5.72; Object Storage (1 TB incl.): €6.49; Storage Box BX11 backups: €3.20; Sentry Team: $26.00; Grafana Cloud free: $0.00. 10,000 users — 6x CPX22 (2 app, 2 worker, PG primary, PG replica): €101.94; Volumes 500 GB: €28.60; Object Storage x2 (2 TB incl.): €12.98; Extra egress ~2 TB at EUR1/TB: €2.00; Storage Box BX11 x2 backups: €6.40; Sentry Business: $80.00; Grafana Cloud Pro base: $19.00. Sizing is an assumption (no load test); Hetzner offers no managed PostgreSQL/Redis, so they are self-operated on VMs (ops time not costed).

| Active users | AI profile | Infra (USD) | AI routed (USD) | **Total routed (USD/mo)** | Per user | AI all-mid (USD) | Total all-mid |
|---:|---|---:|---:|---:|---:|---:|---:|
| 100 | low | 28.89 | 24.47 | **53.36** | 0.534 | 84.13 | 113.02 |
| 100 | medium | 28.89 | 85.07 | **113.95** | 1.140 | 291.23 | 320.11 |
| 100 | high | 28.89 | 236.05 | **264.94** | 2.649 | 888.17 | 917.05 |
| 1,000 | low | 97.87 | 244.72 | **342.59** | 0.343 | 841.34 | 939.21 |
| 1,000 | medium | 97.87 | 850.65 | **948.52** | 0.949 | 2,912.26 | 3,010.13 |
| 1,000 | high | 97.87 | 2,360.49 | **2,458.36** | 2.458 | 8,881.68 | 8,979.55 |
| 10,000 | low | 263.48 | 2,447.20 | **2,710.68** | 0.271 | 8,413.40 | 8,676.88 |
| 10,000 | medium | 263.48 | 8,506.55 | **8,770.03** | 0.877 | 29,122.60 | 29,386.08 |
| 10,000 | high | 263.48 | 23,604.90 | **23,868.38** | 2.387 | 88,816.80 | 89,080.28 |

Reading: AI dominates beyond ~100 users. Routing (economy for ideas/captions/chat, efficient for scripts/plans/vision, Batch for reviews) cuts AI cost ~3.4–3.8× vs all-mid. Per-user monthly cost ranges **$0.27–2.65** routed, **$0.87–9.17** all-mid. Plan entitlements (BB-ACC-007) must cap calls; "unlimited AI" is not modelled and must not be sold.

## 5. Monthly infrastructure — Iran-hosted (ArvanCloud), AI unavailable
| Active users | Toman / month | USD (free market) | AI |
|---:|---:|---:|---|
| 100 | 5,029,560 | $17.10 | BLOCKED (no eligible provider for Iran-located users) |
| 1,000 | 12,489,120 | $42.47 | BLOCKED (no eligible provider for Iran-located users) |
| 10,000 | 37,563,120 | $127.74 | BLOCKED (no eligible provider for Iran-located users) |

ArvanCloud prices from its official pricing (mirror arvanlive.ir), 2026-12-04; Iranian providers re-price frequently. ArvanCloud is OFAC-designated (2023-06-02) — relevant to any non-Iranian party in the structure. With no eligible AI API for Iran-located users, Blueberry's agent features degrade to manual tools (BB-AGT-014) unless self-hosted open weights on lawful GPU capacity are approved later (out of scope: no GPU server assumed).

## 6. Architecture evaluation
| Component | Recommendation | Justification / evidence |
|---|---|---|
| API | **FastAPI modular monolith** (single deployable; modules identity, brand, agent, discovery, scheduling, instagram, insights, audit) | Load at ≤10k users fits a few VMs; prototype modules map 1:1; microservices add ops cost without evidence of need |
| DB | **PostgreSQL 16+** with row-level security on `(tenant_id, workspace_id)`; Alembic migrations; JSONB for versioned AI outputs | Tenant isolation is a P0 requirement; RLS gives defence in depth behind service checks (prototype isolation tests define the behaviour) |
| Queue/workers | **PostgreSQL-backed durable jobs + transactional outbox** (e.g. `SELECT … FOR UPDATE SKIP LOCKED`) at launch | Exactly the semantics needed for scheduling/publishing idempotency; removes Redis as a launch dependency |
| Redis | **Not at launch.** Add only for rate-limit counters or cache if p95 DB load shows need | No measured need; managed Valkey adds ≥$15/mo per DO pricing |
| Object storage | S3-compatible; stores **only final exports for scheduled publishing** (temporary, lifecycle-deleted after publish + grace) and short-lived consented location images for vision calls | Raw media stays local (ARCHITECTURE §6) |
| AI adapters | Provider-independent adapter + router + budget (implemented in spike); live adapters behind secrets; ZDR-capable provider preferred | AI_PROVIDER_EVALUATION §6 |
| Auth | Self-hosted (FastAPI + Argon2id passwords, short-lived access JWT + rotating refresh tokens, device sessions) | SaaS auth vendors are US companies (sanctions) and unreachable during Iranian shutdowns; Auth0/Clerk/Supabase free tiers noted as alternatives for an international-only deployment |
| Secrets | Server-side envelope encryption (KMS where available; otherwise self-hosted Infisical or sealed env files with age/sops); Windows DPAPI on client | Never in repo/CI logs; spike uses env vars only, live adapter disabled by default |
| Sync/offline (G12 cloud part) | Metadata-only sync; per-entity revision + ETag; idempotency keys on every mutation; server authority for approvals/schedules; **no last-write-wins for scripts/approved schedule** — conflicts surfaced; approval bound to content hash | Prototype: approval digest binding, stale-revision rejection, all-or-nothing apply with rollback |
| Monitoring | Structured logs + OpenTelemetry; Sentry (Team $26) / Grafana Cloud free tier internationally; self-hosted (GlitchTip/Prometheus) for Iran-hosted | |
| Backups | Nightly logical + WAL archiving to separate provider (Hetzner Storage Box €3.20/TB/mo; Backblaze B2 $6.95/TB); quarterly restore drill | ROADMAP Phase 02 exit criteria |

### 6.1 Cloud transmission of user data (explicit list)
| Data | Leaves device? | Purpose | Control |
|---|---|---|---|
| Brand profile, approved facts, plans, scripts, captions (text) | Yes → API → AI provider | Agent features | Per-workspace AI opt-in; provider with no-training default/ZDR; prompts contain only approved facts of active brand |
| Location photos | Only with per-request `consent_id` → AI vision provider | Director location assessment | Explicit consent per batch; not stored after call beyond retention policy |
| Final exported video | Yes → object storage | Server-side scheduled publishing while desktop off | Upload only after approval; deleted after publish + grace |
| Raw footage, project files, audio | **No** (default) | — | Local processing; optional audio-only cloud ASR is a separate consented feature (Agent A) |
| Insights/metrics | Provider → server | Analytics | Retained as snapshots; deletable with account |

## 7. Hosting and payment eligibility
| Option | Serves Iran-located users? | Notes |
|---|---|---|
| Hetzner | Unclear (no explicit ban; US export compliance clause §4.5; secondary reports of failed Iranian sign-ups) | Cheapest EU option; no managed DB |
| DigitalOcean | **No** — §5.7 bars access by persons in sanctioned regions | |
| Render | **No** — names Iran | |
| AWS, Cloudflare, Fly.io | **No** for Iran-resident customers (US sanctions clauses) | |
| ArvanCloud / Liara / Pars Pack (Iran) | Yes (domestic) | Domestic hosting; foreign API calls may fail during shutdowns; ArvanCloud OFAC-designated |
| Stripe / Paddle / Lemon Squeezy | **No** (Iran prohibited/unsupported; Lemon Squeezy stops processing 2027-03-31) | |
| Zarinpal / Zibal (Iran) | Yes | Enamad + tax file + Iranian national/company ID; server IP must be Iranian (Zibal rejects foreign IPs; Zarinpal IP registration mandatory) |

Operational risk: Iran's nationwide shutdown from 2026-01-08 (tightened 2026-02-28, partial restoration from 2026-05-26) made foreign-hosted services unreachable from Iran and Iranian hosts unreachable from abroad. A foreign-hosted backend cannot guarantee scheduled publishing for Iranian users during shutdowns; an Iran-hosted backend may be unable to reach Meta and AI APIs.

## 8. Licensing (G11 — AI/data/cloud portion)
- Prototype runtime dependency: pydantic 2.10.6 (MIT); test: pytest 8.3.4 (MIT). No AI SDKs bundled (HTTP via stdlib).
- Location fixtures: 3 images, CC0 1.0 (Wikimedia Commons, URLs + SHA-256 in `fixtures/locations/manifest.json`).
- All other fixtures: original, CC0, synthetic.
- Open-weight candidates: Gemma 4 / Qwen3.8-27B / gpt-oss Apache-2.0, DeepSeek V4.1-Flash MIT; Llama 4 custom licence (700M MAU cap, branding, AUP) — least preferred; Mistral Small 4 licence ambiguity must be resolved before use.
- Data licences: Meta Platform Terms forbid selling/licensing Platform Data and pooling across clients; vendor redistribution requires contracts (DISCOVERY_PROVIDER_MATRIX).
- Jupitrr Cut is GPL-3.0 — **must not be copied** into Blueberry.
