# Blueberry Phase 01C — AI Agent, Discovery and Cloud Feasibility Report
Revision 0.1.0 | 2026-12-04 | Agent C (intelligence) | Branch `feasibility/phase01-c-intelligence` | Base `main` @ `04964720fe5229d01b0efa18bfacb961a6421e05`

> Feasibility only. No production module, deployment, purchase, sign-up, scraping, private API or live model call was made. Mock AI outputs are **not** evidence of model quality. Not legal advice — sanctions conclusions quote public terms and require counsel.

## 1. Executive summary
| Area | Verdict | One-line reason |
|---|---|---|
| **G01 Discovery data** | **BLOCKED** | No lawful, eligible source for platform-wide Instagram reel search; for an Iran-located operator/users no commercial source is eligible at all. Transparent fallback designed and prototyped. |
| **G10 AI provider** | **BLOCKED (eligibility)**; architecture **ready**; live eval **NOT RUN** | Iran unsupported/excluded by all major US/EU APIs incl. end users; only self-hosted permissive open weights avoid provider country lists (needs GPU — out of scope). |
| Agent prototype (BB-AGT) | **FEASIBLE (prototype)** | 8 tools + approval-only apply tool, typed contracts, provenance memory, digest-bound approvals, hash-chained audit, tenant isolation; 55 deterministic tests green without network. |
| Director Studio (BB-DIR) | **FEASIBLE deterministic half; multimodal unproven** | Planner produces timed scenes, inventory-constrained shots, B-roll, checklist, batching and propagated uncertainty; vision labelling forced to observed/inferred/unknown with over-claim rejection. |
| Adaptive strategy (BB-ANL) | **FEASIBLE (logic)**; live insights **NOT RUN** | Age-normalized, sample-gated, association-only recommendations that propose experiments requiring approval; missing metrics stay null. |
| **G13 Commerce/hosting** | **BLOCKED (entity/legal)**; costs **estimated** | Western clouds/payments exclude Iran; Iranian gateways need Enamad + Iranian server IP; shutdown risk. Cost model: routed AI $0.27–2.65 per active user per month at list prices. |
| G11 (AI/data/cloud licensing) | PARTIAL | Dependencies MIT; fixtures CC0/original; data-terms constraints recorded; vendor contracts pending. |
| G12 (cloud sync) | PARTIAL | Design + prototype guarantees (approval binding, stale-revision rejection, atomic apply/rollback); real outbox tests are Phase 02/03. |

**The single decision that unblocks or reshapes everything: the legal operating entity and where users are located (owner items O1/O2).**

## 2. Jupitrr audit (public-source only)
Jupitrr markets a full "VideoOS" (research → AI CMO planning → script → teleprompter → edit → publish → analytics). Its Discovery outlier score is **undocumented** (two conflicting definitions) and its **data source is undisclosed**; Instagram filters are not described; analytics cover YouTube + Instagram; performance-to-plan feedback is manual; an MCP server exposes ~41 tools (per third-party directories). Persian appears in transcription only, not in AI CMO script languages; no RTL statement. 21 capabilities reconciled to Phase 00 IDs; 4 inventory additions proposed (not applied). **No account-level verification** was performed. → JUPITRR_FEATURE_RECONCILIATION.md

## 3. Discovery (G01) → DISCOVERY_PROVIDER_MATRIX.md
- Meta Hashtag Search: 30 unique hashtags/IG account/7 days, `recent_media` 24 h, **no views, no username**; not available with Instagram Login; App Review allowed uses exclude generic trend discovery.
- Meta Business Discovery: exact-username lookup; **only official source of reel `view_count`** → watchlist outliers feasible.
- Meta Content Library: academic/non-profit only; sanctioned jurisdictions excluded.
- Modash ($10k–16.2k/yr), HypeAuditor (from $200/mo), insightIQ: creator discovery with contract-bound redistribution; Persian coverage unverified.
- Scraping vendors (Apify, Bright Data, Data365, EnsembleData, RapidAPI): conflict with Instagram ToS §4.2; Bright Data and Apify exclude/require sanctions compliance.
- Iranian listening vendors: best Persian coverage, crawl-based, terms unpublished.
- 14 Persian queries prepared; **all NOT RUN**.
- **Cannot deliver** (any eligible source): platform-wide reel keyword search ranked by views, outlier score on arbitrary accounts, query-less trend feed, third-party transcripts, pooled index.

## 4. AI providers (G10) → AI_PROVIDER_EVALUATION.md
Capabilities (strict schemas, tools, vision, ≥500k context) are commoditized across OpenAI, Anthropic, Google, Mistral, xAI; DeepSeek/Qwen comparable but with unclear sanctions posture and (DeepSeek) training-by-default. Persian quality of current frontier APIs has **no public benchmark**; Blueberry's 12-case Persian eval + rubric is ready. Adapter/routing strategy implemented; CI needs no paid access.

## 5. Agent prototype → AGENT_ARCHITECTURE.md
Pipeline: scoped context (approved facts with fact_ids, history, untrusted data blocks) → router → model tool calls → input validation → role/brand authorization → approval gate → execution → output validation → audit. Tested: invalid outputs (12 kinds), tool/provider errors, conflicting constraints, unauthorized operations, FA/EN prompt injection, poisoned research (fabricated sources), cross-brand leakage (5 paths), memory provenance, approval tamper/replay, audit tamper.

## 6. Director Studio → PERSIAN_EVALUATION_REPORT.md §4
For کافه نارنج (iPhone 13, lav mic, tabletop tripod, LED panel) and a CC0 window-counter location: 3 scenes / 24.0 s estimated for a 30-s target; close/medium/insert framings with no gimbal moves; window key + LED fill; room-tone capture because noise is not determinable from images; checklist questions (permission, outlet); batch opportunities; uncertainties for dimensions, noise, light intensity.

## 7. Adaptive strategy
Synthetic deterministic insights (28 posts, effect embedded by construction): recommender proposes "test more `mistake_list` hooks on reels" with **low** confidence (n=10 in compared groups), evidence medians/MAD, explicit caveats, and an `[experiment]` calendar addition that requires approval. Exclusions listed: unavailable metric (saves=null), paid post, too-young post, objective mismatch, groups below n=4. Approved/scheduled items are never altered without the approval flow; removal is soft unschedule with rollback.

## 8. Cloud and cost → CLOUD_COST_MODEL.md
Recommend FastAPI modular monolith, PostgreSQL (RLS, outbox, Postgres job queue; no Redis at launch), S3-compatible storage for final exports only, self-hosted auth/secrets, metadata-only sync with revisions/idempotency, Sentry/Grafana or self-hosted monitoring, off-provider backups.

| Active users | Low (USD/mo) | Medium | High |
|---:|---:|---:|---:|
| 100 | 53.36 | 113.95 | 264.94 |
| 1,000 | 342.59 | 948.52 | 2,458.36 |
| 10,000 | 2,710.68 | 8,770.03 | 23,868.38 |

International non-sanctioned scenario, routed AI tiers at list prices (2026-12-04), Hetzner EU infra; all-mid-tier sensitivity is ~3.4–3.8× higher AI cost. Iran-hosted infra (ArvanCloud) ≈ 5.0M / 12.5M / 37.6M toman per month for 100/1k/10k users, **with AI unavailable**. All figures are pricing-based estimates; only fixture prompt sizes were measured.

## 9. Limitations
Public-source research only; vendor pages change; sanctions analysis is not legal advice; token counts heuristic; sizing not load-tested; mock outputs authored by the agent; vision ground truth annotated by one annotator; Persian checkers are orthographic, not semantic.

## 10. Owner requirements
See GATE_REGISTER.md "Owner requirements" O1–O9. Highest priority: O1 entity + user geography, O2 sanctions counsel, then O3/O4 to run the NOT RUN evaluations.

## 11. Stop point
Phase 01C ends here. No Phase 02 foundation work was started.
