# Jupitrr AI — Feature Reconciliation against Phase 00 Inventory
Phase 01C | 2026-12-04 | Agent C (intelligence) | Status: PUBLIC-SOURCE ONLY

## Evidence policy
- **Every Jupitrr row is UNVERIFIED at account level.** No Jupitrr account was created, purchased or logged into (execution rule: no purchases). Evidence levels: `PUBLIC_DOC` (vendor page claim), `PUBLIC_DEMO` (public video/tutorial title or description; transcripts not reviewed), `NOT_FOUND` (searched, no public evidence).
- Full audit with quotes, URLs and an 18-item inconsistency list: [`evidence/jupitrr_public_audit_2026-12-04.md`](evidence/jupitrr_public_audit_2026-12-04.md).
- Reconciliation verdicts: **COVERED** (Phase 00 ID already captures it), **PARTIAL** (ID exists, acceptance or scope differs), **GAP-PROPOSED** (no ID; proposed addition below, not added to the frozen inventory), **DIVERGE** (Blueberry intentionally differs), **DEFERRED** (V2/future, record only).
- The Phase 00 inventory files are **not modified** by this PR. Proposed additions are listed for owner approval.

## 1. Capability reconciliation

| # | Jupitrr capability (public claim) | Evidence | Blueberry IDs | Verdict | Notes / Blueberry position |
|---|---|---|---|---|---|
| 1 | Viral Video Search across YT/IG/TT by topic; one platform at a time; ranked by views | PUBLIC_DOC | BB-DISC-001, -002, -005, -007 | PARTIAL | Blueberry is Instagram-only V1. Equivalent IG reel search at scale has **no lawful eligible data source identified** (see DISCOVERY_PROVIDER_MATRIX). BB-DISC-002 stays gated/disabled. |
| 2 | "Outlier score" filter; views vs subscribers (feature page) **or** vs creator's own baseline (how-to) — formula unpublished | PUBLIC_DOC (claim) / NOT_FOUND (formula) | BB-DISC-006 | DIVERGE (documented) | Blueberry publishes its formula: `views / median(views of same author's other reels of same type)`, min baseline 8, unknown stays unknown (`spikes/intelligence/blueberry_intel/discovery.py`). Requires views → only Business Discovery on a known-account list. |
| 3 | Data source for research | NOT_FOUND | BB-DISC-016 | DIVERGE | Blueberry must display source, basis and collection date per item (contract `DiscoveryItem.basis`). |
| 4 | Instagram filters | NOT_FOUND (only YT/TT filters described) | BB-DISC-005 | COVERED | Filters limited to fields actually returned; unavailable filters disabled. |
| 5 | Competitor/niche keyword search; "remix competitor video" | PUBLIC_DOC | BB-DISC-003, BB-DISC-010, BB-DISC-014 | PARTIAL | Watchlist via Business Discovery is feasible only for professional accounts and only for a non-sanctioned operator with Advanced Access. "Remix" must produce original work (PRODUCT_SPEC §5). |
| 6 | Transcript fetch of third-party videos (MCP `research_get_transcript`, third-party listing) | PUBLIC_DOC (scope) | BB-DISC-010 | GAP / DIVERGE | No official Instagram API returns transcripts of others' reels. Blueberry: only user-supplied text/media with consent. Cannot match. |
| 7 | AI CMO: website intake → business, ICP, tone, language, pillars | PUBLIC_DOC | BB-BRAND-001, -002, -003, -005, -008 | COVERED | Prototype: typed `BrandProfile`; website facts enter memory as `PROPOSED` with `source=website` until approved. |
| 8 | AI CMO researches TT/IG videos in niche, writes hook+script per posting day; "Inspired by" credit with creator and view count | PUBLIC_DOC | BB-PLAN-001, BB-DIR-001, BB-AGT-012 | PARTIAL | Plan/script generation covered. "Inspired by" with views depends on G01. Prototype enforces that cited `source_refs` must be in supplied context (fabricated refs rejected). |
| 9 | 21 script languages; Persian not named for AI CMO | PUBLIC_DOC | BB-CORE-003, BB-DIR-001 | DIVERGE (advantage) | Persian-first is Blueberry's differentiator; Persian quality must be proven by live eval (NOT RUN). |
| 10 | AI Persona / voice card from recent transcripts; sliders (warmth, confidence, humour, directness, formality) | PUBLIC_DOC | BB-BRAND-005, BB-BRAND-006 | PARTIAL | **GAP-PROPOSED BB-BRAND-013** "Tunable voice dimensions" (below). Transcript-derived persona exists as BB-BRAND-006 with consent. |
| 11 | Script writer: hook/body/CTA, multiple hooks, line-level rewrite accept/reject, remix from link, blog-to-video | PUBLIC_DOC | BB-DIR-001, -002, BB-DISC-014 | COVERED / PARTIAL | Prototype: create + revise with revision numbers, duration check, prohibited-claim and Persian orthography gates. Line-level accept/reject is UI (Phase 05). |
| 12 | Per-platform captions from script | PUBLIC_DOC | BB-SUB-024, BB-PUB-006 | COVERED | Prototype `prepare_caption`: approved CTA only, ≤30 hashtags, ≤2,200 chars. |
| 13 | Calendar month/week, pillar tags, statuses Draft→…→Published, drag reschedule, owners | PUBLIC_DOC, PUBLIC_DEMO | BB-PLAN-006, BB-WORK-002, BB-ACC-006 | COVERED | Owned by Workspace (Phase 03); agent only proposes changes (`propose_calendar_changes`). |
| 14 | "Generate New Scripts" plans next weeks | PUBLIC_DOC | BB-PLAN-001, -002, -012 | COVERED | Prototype keeps approved/scheduled items locked; reports conflicts. |
| 15 | Teleprompter (Jupitrr Cut, free GPL-3.0 mobile app): scene split, per-scene retake, auto jump-cut | PUBLIC_DOC | BB-DIR-014, BB-DIR-017 (future), BB-FUT-004 | PARTIAL / DEFERRED | Desktop teleprompter V1 (BB-DIR-014). Mobile recording and jump-cut deferred. GPL-3.0 code must **not** be copied into Blueberry (licence). |
| 16 | Analytics: YT + IG only; views, likes, comments, shares, saves, watch time, AVD, retention, traffic source | PUBLIC_DOC | BB-ANL-001, -002, -007 | COVERED (gated G06) | Prototype treats missing metrics as `None`. Which IG metrics exist is Agent B / G06 scope. |
| 17 | Performance-driven recommendations: manual "spot winner and remix"; no automatic loop described | PUBLIC_DOC / NOT_FOUND (auto loop) | BB-ANL-010, -011, -012, BB-AGT-010 | DIVERGE (advantage) | Prototype `analytics.recommend`: age-normalized, per media type, min sample, association-only wording, experiment proposals requiring approval. |
| 18 | MCP server `mcp.jupitrr.com/mcp` (Streamable HTTP; OAuth for Claude/ChatGPT; Bearer key with per-key permissions); ~41 tools per third-party directories; no editing via MCP | PUBLIC_DOC (vendor: scopes only) | BB-AGT-003, BB-AGT-008 | GAP-PROPOSED | **BB-AGT-016** "External agent access (MCP) with scoped keys" proposed as V1/P2 or V2 — not needed for V1 desktop. Tool list is third-party, not vendor-confirmed. |
| 19 | Publishing to YT/TT/IG/LI | PUBLIC_DOC | BB-PUB-*, BB-FUT-010..012 | DIVERGE | Instagram only in V1 (owner decision). |
| 20 | Bilingual subtitles (31 languages; Persian absent); Persian in transcription list; no RTL statement | PUBLIC_DOC / NOT_FOUND (RTL) | BB-SUB-001, -019 | DIVERGE (advantage) | Outside Agent C scope (Agent A media). Recorded for context. |
| 21 | Pricing: Lite $15, Starter $17/mo annual, Pro $34/mo annual, Team $89/mo annual (not on /pricing); credits only for editing agent (500/3,000/10,000) | PUBLIC_DOC, inconsistent | BB-ACC-007 | INFO | Price reference for willingness-to-pay research only; not a Blueberry pricing decision. |

## 2. Deferred video-editing capabilities (record only — NOT implemented)
| Jupitrr capability | Evidence | Blueberry ID | Status |
|---|---|---|---|
| AI talking-head editor, auto B-roll insertion, stock media | PUBLIC_DOC | BB-FUT-005, BB-FUT-006 | V2 deferred |
| Auto jump-cut / silence removal | PUBLIC_DOC | BB-FUT-004 | V2 deferred |
| Long-video clipping, audio-to-video | PUBLIC_DOC | BB-FUT-007 | V2 deferred |
| Music, SFX, advanced audio | PUBLIC_DOC | BB-FUT-008 | V2 deferred |
| Levio editing agent (credit-metered) | PUBLIC_DOC | BB-FUT-009 | V2 deferred |
| Animated captions, brand presets | PUBLIC_DOC | BB-SUB-012, BB-TPL-006 | V1 (Agent A scope) |
| Transitions, overlays, green screen | PUBLIC_DOC | BB-FUT-003, BB-FUT-006 | V2 deferred |

## 3. Proposed inventory additions (owner approval required; not applied)
| Proposed ID | Title | Target | Acceptance (proposed) | Source |
|---|---|---|---|---|
| BB-BRAND-013 | Tunable voice dimensions | V1/P1 | User sets 5 bounded voice sliders; generated scripts record slider values used; changes versioned. | J (AI Persona) |
| BB-AGT-016 | External agent access (MCP) | V2/P2 | Scoped, revocable keys; same tool registry and approval gateway; no publish/send without in-app approval. | J (MCP) |
| BB-DISC-017 | Discovery source transparency label | V1/P0 | Every discovery item shows legal basis, provider, collected_at and unavailable fields. | B (from Jupitrr non-disclosure) |
| BB-AGT-017 | Non-model-callable sensitive tools | V1/P0 | Tools that mutate approved/scheduled content are invocable only by explicit user action; never exposed to the model. | B (prototype finding) |

## 4. Parity statement
Blueberry **cannot claim parity** with Jupitrr Discovery (items 1, 2, 5, 6, 8-inspiration) until G01 closes. Blueberry can plausibly **exceed** Jupitrr on: Persian-first writing (pending live eval), documented outlier formula, automated but approval-gated analytics→plan loop, and location-aware direction. All parity statements are public-source only; account-level audit remains an owner action (paid trial, see GATE_REGISTER owner requirements).
