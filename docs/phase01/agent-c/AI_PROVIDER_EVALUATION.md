# AI Model and Provider Evaluation (Gate G10)
Phase 01C | 2026-12-04 | Agent C | Gate status: **BLOCKED (eligibility) — architecture ready, live evaluation NOT RUN**

> Sources: official pricing, model, data-usage and supported-region pages retrieved 2026-12-04 (third-party benchmark rows marked). No sign-ups, no paid calls. **No live model was called; mock responses in CI are NOT evidence of model quality.** Not legal advice. Full research with all URLs and quotes: [`evidence/ai_providers_research_2026-12-04.md`](evidence/ai_providers_research_2026-12-04.md).

## 1. Findings
1. **Eligibility is the binding constraint, not capability.** Iran is absent from the published supported-country lists of OpenAI, Anthropic and the Gemini API; Mistral's Commercial ToS §14.13 names Iran; xAI and Cohere bar comprehensively sanctioned countries. OpenAI §16.11 and Anthropic's Supported Regions Policy extend the restriction to **end users** physically located in unsupported regions and to entities headquartered in or majority-controlled from them. US inference hosts (Together, Fireworks, Groq, OpenRouter) are subject to US sanctions law (inferred: not eligible); OpenRouter §5.7 bans VPN/proxy access to region-restricted models.
2. **DeepSeek and Alibaba (intl)** carry sanctions clauses without a published list naming Iran → **unclear and risky**; DeepSeek's privacy policy allows training on data (opt-out), data processed in the PRC.
3. **Only self-hosted permissive open weights avoid a provider country list** (Gemma 4 Apache-2.0, Qwen3.8-27B Apache-2.0, DeepSeek V4.1-Flash MIT, gpt-oss Apache-2.0). Weight download and GPU hosting have their own sanctions terms. The brief forbids assuming a GPU server, so this is a **future option**, not the V1 plan.
4. **Capability is no longer a differentiator** among current frontier/mid models: all major APIs offer strict JSON-schema output, tool calling, image input and ≥500k context. Differences that matter for Blueberry: Persian quality (unmeasured), Persian token efficiency (Anthropic states its newer tokenizer yields ~30% more tokens; Persian unmeasured), retention terms, price.
5. **No public Persian score exists for current frontier API models** (searched). Third-party Open Persian LLM Leaderboard v2 tops out with Gemma 4 31B 78.5% and Qwen3.8-27B 76.0% (open models). A Blueberry-specific Persian eval is mandatory before selection (PERSIAN_EVALUATION_REPORT).

## 2. Comparison table (official pages, 2026-12-04) (standard / on-demand tier, USD per 1M tokens)

"Cached" means the cache-read or hit price. Iran column: ❌ = officially excluded or barred; ⚠️ = no explicit list, sanctions clause applies, treat as not eligible.

| Provider · model | Role | Input | Cached in | Output | Context | JSON schema / strict | Tools | Vision | Batch | Default retention / training | Iran |
|---|---|---|---|---|---|---|---|---|---|---|---|
| **OpenAI** gpt-6.2-astra | flagship | $8.00 | $0.40 | $40.00 | (see note) | Structured Outputs (strict JSON schema) | ✅ | ✅ | −50% | abuse logs ≤30 days; no training by default; ZDR / Modified Abuse Monitoring on approval | ❌ |
| **OpenAI** gpt-6.2-sol | mid / workhorse | $2.00 | $0.10 | $10.00 | 1,050,000 (922k max input) | ✅ | ✅ | ✅ text+image | −50% | same | ❌ |
| **OpenAI** gpt-6.1-terra | cost-efficient | $1.00 | $0.05 | $5.00 | 1,050,000 | ✅ | ✅ | ✅ | −50% (Flex too) | same | ❌ |
| **OpenAI** gpt-6-luna | cheapest | $0.10 | $0.01 | $0.50 | 1,050,000; 128k out | ✅ | ✅ | ✅ | −50% | same | ❌ |
| **Anthropic** Claude Fable 5.2 | flagship | $8 | $0.20 | $40 | 1M | JSON outputs (`output_config.format`) + strict tool use (`strict: true`) | ✅ | ✅ | −50% | deleted ≤30 days; ZDR by agreement | ❌ |
| **Anthropic** Claude Sonnet 5.5 | mid | $2 | $0.10 | $10 | 1M (128k out) | ✅ | ✅ | ✅ | −50% | same | ❌ |
| **Anthropic** Claude Haiku 5.5 | cheap | $0.10 (≤100k prompt) / $0.50 (>100k) | $0.01 / $0.05 | $0.50 / $2.50 | 1M | ✅ | ✅ | ✅ | −50% | same | ❌ |
| **Google** gemini-4-carbon | flagship | $4.00 | $0.20 | $20.00 | 1M class | JSON Schema structured outputs | ✅ | ✅ | −50% | paid tier: not used to improve products; logged 55 days for abuse | ❌ |
| **Google** gemini-4-hydrogen | mid | $1.50 | $0.075 | $7.50 | 1,048,576 | ✅ | ✅ | ✅ | ✅ −50% | same; **free tier is used to improve products** | ❌ |
| **Google** gemini-3.8-flash | cost-efficient | $0.75 → **$1.50 from 2027-01-01** | $0.075 → $0.15 | $3.75 → **$7.50** | 1,048,576 in / 65,536 out | ✅ | ✅ | ✅ | −50% | same | ❌ |
| **Google** gemini-3.5-flash-lite | cheapest | $0.30 (text/image/video/audio) | $0.03 | $2.50 | — | ✅ | ✅ | ✅ | −50% | same | ❌ |
| **Mistral** Mistral Large 4 (open-weight, 1T/52B active) | flagship | $0.70 | $0.07 | $2.10 | 1M | ✅ Structured Outputs | ✅ | ✅ | −50% | no training on API Customer Data unless opted in; EEA hosting default | ❌ (Iran named) |
| **xAI** grok-4.7 | flagship (only current text model) | $2.00 (≥200k: $4.00) | $0.50 | $6.00 (≥200k: $12.00) | 500,000 | ✅ structured outputs | ✅ | ✅ | −20% | not verified (data-privacy page did not render) | ❌ (comprehensive US sanctions clause) |
| **DeepSeek** deepseek-flash (V4.1-Flash-1017) | cheap, vision | $0.30 peak / $0.15 off-peak | $0.006 / $0.003 | $1.20 / $0.60 | 1M; 384K max out | JSON Output ✓ (JSON mode; strict schema not stated) | ✅ | ✅ | off-peak −50% | privacy policy allows training use with opt-out; data in PRC (see §2.6) | ⚠️ |
| **DeepSeek** deepseek-v4-pro | flagship | $1.32 peak / $0.66 off | $0.044 / $0.022 | $3.96 / $1.98 | 1M | ✓ | ✅ | ❌ | off-peak −50% | same | ⚠️ |
| **Alibaba** qwen4-max (Model Studio, "International" scope) | flagship | $1.50 | context-cache discount | $4.50 | ≤1M per request | (JSON mode; not verified) | ✅ | text | −50% | not verified | ⚠️ |
| **Alibaba** qwen3.8-flash (International) | cheap | $0.15 | discount | $0.47 | ≤1M | — | ✅ | text | −50% | not verified | ⚠️ |
| **Alibaba** qwen3-vl-plus (International) | vision | $0.20 (≤32K) / $0.30 (≤128K) / $0.60 (≤256K) | discount | $1.60 / $2.40 / $4.80 | 256K | — | ✅ | ✅ | — | not verified | ⚠️ |
| **Together** Qwen4 Max / DeepSeek V4.1 Flash 1017 / Qwen3.8 Flash / gpt-oss-120B | hosted open weights | $1.50 / $0.30 / $0.15 / $0.15 | $0.075 / $0.006 / – / – | $4.50 / $1.20 / $0.47 / $0.60 | model-dependent | model-dependent | ✅ | some | Batch listed | **ZDR on by default for new orgs**; training is opt-in | ⚠️/❌ (US co.) |
| **Fireworks** Qwen 3.8 Max / DeepSeek V4.1 Flash / GPT-OSS-120B | hosted open weights | $2.00 / $0.30 / $0.15 | $0.25 / $0.006 / $0.015 | $6.00 / $1.20 / $0.60 | — | — | ✅ | some | Flex/Spot −50% | not verified | ⚠️/❌ (US co.) |
| **Groq** gpt-oss-120b / gpt-oss-20b | fast inference | $0.33 / $0.17 (as shown on models page) | — | $0.71 / $0.36 | 131,072 | Structured Outputs doc exists | ✅ | — | Batch, Flex | **does not retain inference data by default**; batch files 30 days | ⚠️/❌ (US co.) |
| **OpenRouter** | router | pass-through per model | — | — | — | per model | per model | per model | — | per-endpoint tiers: ZDR / Safety Retention / Retention+Training; endpoints with unclear policy assumed to retain and train | ⚠️/❌ (§5.7 bans VPN/proxy access to region-restricted models) |
| **Cohere** Command A+ (MoE 218B/25B active) | multilingual agentic | price not retrievable (JS page) | — | — | (A family: 256k) | ✅ | ✅ | ✅ | — | — | ❌ (embargo clause) |

Notes on the table:
- OpenAI pricing for all GPT-6.x models: prompts over 272K input tokens cost 2× input and 1.5× output for the whole request. Regional/data-residency endpoints add 10%. Fast mode costs 2×. The gpt-6.2-astra context window is not on the pricing page; it's likely 1.05M like its siblings (*inferred*).
- OpenAI gpt-6.1-terra: the pricing page lists only Flex ($0.50/$2.50). Standard $1/$5 comes from the model page.
- Anthropic: Claude 4.7+ models use a new tokenizer that produces "approximately 30% more tokens for the same text". For Persian this probably shifts the real cost a lot, so measure it.
- Gemini: 3.8 Flash's current price is a **promo that ends 2026-12-31**. Budget for $1.50/$7.50.
- Mistral: two official numbers disagree. The pricing FAQ says "Mistral Large costs $0.5 /M tokens in and $1.5 /M tokens out". The Large 4 model page lists $0.7 / $2.1 (cached $0.07). The table uses the model page. Mistral Small 4 API price was not retrievable (doc page is JS-only).
- DeepSeek peak hours: 01:00–04:00 and 06:00–10:00 UTC, Mon–Fri. All other hours are off-peak at half price.
- Alibaba "International" scope prices are shown. The "Global" scope is cheaper (qwen4-max $1.413/$4.24; qwen3.8-flash $0.113/$0.382) but can route inference to "any available node, including Chinese mainland and overseas".

---



## 3. Evaluation against Blueberry criteria
| Criterion | Evidence available now | Status | How to close |
|---|---|---|---|
| Persian writing & reasoning | Third-party leaderboards for open models only | **NOT RUN** | Run 12 Persian cases × 3 samples × candidate models via `evals/persian_eval.py --mode live`; 2 native reviewers score rubric |
| Long context | All shortlisted ≥500k tokens (official) | DOC-ONLY | Not needed in V1: measured agent prompts are 0.6–1.2k est. tokens (fixtures); budget 6k |
| Structured output reliability | Strict schema documented for OpenAI, Anthropic, Gemini, Mistral, xAI; DeepSeek = JSON mode | DOC-ONLY; validator in place | Measure schema-valid rate on 100 calls/model; prototype rejects invalid outputs regardless |
| Tool calling | Documented for all shortlisted | DOC-ONLY | Live tool-selection accuracy on scripted turns |
| Multimodal image understanding | Documented vision for OpenAI, Anthropic, Gemini, Mistral L4, xAI, DeepSeek Flash, Qwen-VL | **NOT RUN** | 3 CC0 location fixtures with manual ground truth (`fixtures/locations/manifest.json`); score observed/inferred/unknown labelling and over-claims |
| Latency & tokens | None measured live | **NOT RUN** | Harness records `latency_ms` and provider-reported usage (`Usage.measured=True`) |
| Cost | Official list prices (table above) | PRICING-BASED | CLOUD_COST_MODEL |
| Retention/privacy | OpenAI ≤30 d abuse logs, no training default, ZDR on approval; Anthropic ≤30 d, ZDR by agreement; Gemini paid 55 d, free tier trains; Together ZDR default; Groq no retention default; DeepSeek trains unless opt-out | DOC | Prefer ZDR-capable provider; never use free tiers that train on data |
| Eligibility | See §1 | **BLOCKED** | Owner legal entity + counsel |
| Portability / lock-in | Prototype adapter + OpenAI-compatible adapter covers most vendors and self-hosted servers | DESIGNED | Keep schemas provider-neutral; no vendor-specific prompt features in domain code |

## 4. Open-weight models for later self-hosting

| Family / latest checked | License (HF tag, 2026-12-04) | Restrictions to note | Persian signal |
|---|---|---|---|
| **Qwen3.8-27B** (Qwen/Qwen3.8-27B) | Apache-2.0 | Permissive. Note: Qwen3.8-Flash-Next and Qwen3.8-2.4T-A95B are tagged "other", so check each repo. | 76.0% on Open Persian LLM LB v2 (third-party) |
| **Gemma 4** (31B-it, 26B-A4B-it, E4B, E2B) | Apache-2.0 on HF repos (older Gemma used the "Gemma Terms of Use" at https://ai.google.dev/gemma/terms) | Permissive for Gemma 4 per HF tags | **78.5% (top)** on Open Persian LLM LB v2; Gemma 4 26B-A4B 70.7% (third-party) |
| **DeepSeek V4.1-Flash / -1017** | MIT | Permissive. Very large MoE, so heavy to host. | DeepSeek V3-0324 72.4% (third-party) |
| **Mistral Small 4** (119B, 2603) | Apache-2.0 | Note: the pricing FAQ claims commercial deployments "require a Mistral license", which contradicts the Apache tag. Confirm before relying on it. | none published |
| **Mistral Large 4** (1T-A52B) | "Mistral Ecosystem Open-Weight License" (other) | Custom license, not reviewed in full | none |
| **gpt-oss-120b / 20b** | Apache-2.0 | Permissive | gpt-oss-120B 66.33 on MIZAN (third-party) |
| **Llama 4** (Scout / Maverick) | Llama 4 Community License (https://www.llama.com/llama4/license/) | 700M MAU threshold needs a separate Meta license; "Built with Llama" display; derived model names must start with "Llama"; Acceptable Use Policy (https://www.llama.com/llama4/use-policy/) | Llama 3.3 70B 70.36 on the older Open Persian LB v1 (third-party) |

Source for licenses: Hugging Face model API tags (https://huggingface.co/api/models?author=…), retrieved 2026-12-04.

---



## 5. Persian benchmark sources (third-party; useful for an eval plan, not official provider claims)
- Open Persian LLM Leaderboard v2 (PartAI / AUT NLP Lab), 21 tasks, aggregated at https://llmbench.site/benchmarks/whatmodel/open-persian-llm-v2-avg21/ (runs dated 2026-09-19): Gemma 4 31B 78.5%, GPT-4o 76.3%, Qwen3.8 27B 76.0%, GPT-4.1 74.4%, DeepSeek V3 0324 72.4%. Raw data: https://huggingface.co/spaces/opll-org/Open-Persian-LLM-Leaderboard.
- MIZAN Persian leaderboard (Persian IFEval, MT-Bench, PerMMLU, PerCoR, NLU, NLG): https://mcinext-mizan-llm-leaderboard.hf.space/. Older models only: o3 74.68, Gemini 2.5 Pro 73.32, GPT-5 Mini 71.69.
- ParsBench (EMNLP 2026): https://aclanthology.org/2026.emnlp-main.2635.pdf. Toolkit at https://github.com/ParsBench/ParsBench.
- Khayyam Challenge (PersianMMLU): 20,192 MCQs across 38 domains (cited in TARAZ, LREC 2026: https://aclanthology.org/2026.lrec-1.411.pdf).
- Persian eval harnesses: persianeval (https://pypi.org/project/persianeval/, Apache-2.0; covers ZWNJ/half-space, ي/ی homoglyphs, cultural knowledge) and heyparsadev/persian-llm-eval (https://github.com/heyparsadev/persian-llm-eval, includes Claude Opus/Sonnet 5.5 runs).
- **None of the current frontier API models (GPT-6.x, Claude 5.5, Gemini 4) have a public Persian-specific score that I could find.** Run your own eval (script writing plus a ZWNJ/orthography check) before choosing.

---



## 6. Provider-independent adapter and routing strategy (implemented in spike)
- **Contract** (`blueberry_intel/providers/base.py`): `ModelRequest{task, system, user, json_schema, tools, images(consent_id), max_output_tokens, workspace_id, idempotency_key}` → `ModelResponse{text, tool_calls, usage(measured flag), latency_ms, is_mock}`; typed `ProviderError(kind, retryable)`.
- **Adapters**: `ScriptedMockProvider` (CI); `OpenAICompatAdapter` (chat-completions shape used by OpenAI, DeepSeek, Mistral, Together, Fireworks, Groq, OpenRouter, Qwen intl, Gemini's compat layer, and self-hosted vLLM/llama.cpp) — **disabled unless `BLUEBERRY_LIVE_EVAL=1` and a key env var exist; never runs in CI**. Native Anthropic/Gemini adapters are Phase 04 work.
- **Router** (`providers/router.py`): rules by task prefix → required capabilities (VISION for `location.*`, JSON_SCHEMA when a schema is supplied) → ordered adapters. Fallback only on retryable/transient errors; never routes a vision task to a non-vision model (tested). Per-workspace USD budget checked with **worst-case pre-call cost** (`est_input × price_in + max_output × price_out`) — a request that could exceed budget is not sent (BB-AGT-004/014).
- **Validation is model-independent**: every output is parsed and validated with Pydantic + business rules (pillars, prohibited claims, approved CTAs, Persian orthography, duration, no unsupplied sources, no over-claimed location properties). Invalid → no mutation.
- **Proposed tiering** (once an eligible provider exists): cheap tier for captions/ideas/classification; mid tier for scripts, plans and vision; flagship only on explicit user request. Batch API (−50%) for scheduled analytics reviews (BB-AGT-010).
- **CI never needs paid access**: all 55 tests use mocks/fixtures; live evaluation is a manually-triggered, gated job.

## 7. Recommendation
1. **Do not select a provider in Phase 01.** Selection depends on the operating entity and user geography decision (owner).
2. If a non-sanctioned entity serves users outside sanctioned territory: shortlist **one mid-tier with strict schemas + vision + ZDR path** (e.g. OpenAI gpt-6.2-sol / gpt-6.1-terra, Anthropic Sonnet 5.5 / Haiku 5.5, Gemini 4 Hydrogen) and **one open-weight model via an eligible host** (Gemma 4 or Qwen3.8-27B) for portability; run the Persian eval; choose by Persian rubric score per USD.
3. If users are in Iran: no US/EU API is usable; the only candidate path is **self-hosted Apache/MIT open weights on infrastructure whose own terms allow it** — this requires a GPU budget the brief excluded and is therefore **out of Phase 01 scope**; AI features degrade to manual tools (BB-AGT-014 fallback).
