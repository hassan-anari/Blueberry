# AI model providers for a Persian-first creator agent

**Retrieved:** 2026-12-04, from official pricing, docs and terms pages only, except where a row is marked *third-party*. No sign-ups.
**Scope:** script writing in Persian, structured JSON output, tool calling, image understanding (location photos), long context.
**Raw page captures:** `(raw page captures kept in the research workspace, not committed)` (plain-text dumps of every page cited below). 

> Not legal advice. Sanctions questions (OFAC ITSR, EU Reg. 267/2012) need counsel before launch. Below, "eligible" means only what the provider's own published pages say.

---

## 0. Key findings

1. **Iran is not a supported country for any US or EU first-party API we checked (OpenAI, Anthropic, Google Gemini API, Mistral, xAI, Cohere).** Iran is missing from each published country list, and the terms bar use by or for anyone in embargoed or comprehensively sanctioned countries. This covers the app's **end users**, not just the company:
   - OpenAI Services Agreement §16.11: *"Customer may not use the Services in or for the benefit of, or export or re-export the Services to, any U.S. embargoed countries … Customer represents and warrants that Customer and End Users are not located in any U.S. embargoed countries"*. §16.12: *"Customer and End Users may not access or offer access to the Services outside of the Supported Countries and Territories."* Iran is absent from the supported list.
   - Anthropic Supported Regions Policy (effective Nov 12, 2026): *"Any country or region not listed is unsupported. This includes: Use by persons while physically located in an unsupported region… Use by entities incorporated or headquartered in an unsupported region… Use by entities that are majority-owned or controlled … by persons or entities in unsupported regions…"* Iran is not listed.
   - Mistral Commercial ToS §14.13 is the only page that **names Iran**: *"neither Customer nor any of its personnel are located in or organized under the laws of any country or region subject to comprehensive sanctions or embargoes by the European Union, United States, or Singapore (including, as of the Effective Date, Cuba, Iran, North Korea, Syria, and the Crimea, Donetsk, and Luhansk regions of Ukraine)"*.
   - Google's Gemini API available-regions list leaves out Iran. It does include Syria, Venezuela and Yemen. Terms: *"You may use the Services (or make API Clients available to users) within an available region."*
2. **Inference hosts (Together, Fireworks, Groq, OpenRouter) are US companies.** Their website ToS pages that I could fetch have only general "comply with export law" wording, with no country list. OpenRouter §5.7 also forbids reaching region-restricted models "by using virtual private networks and proxies". US sanctions law applies to all of them either way. Treat them as **not eligible** for Iran-based users.
3. **The Chinese providers (DeepSeek, Alibaba Model Studio international) are not a clean way around this.** DeepSeek's terms bar use "in or for the benefit of … any country subject to comprehensive sanctions under Export Control and Sanctions Laws". Alibaba's international terms require compliance with "international or country-specific sanctions programs" and let Alibaba limit or deny access by region. Neither publishes a list naming Iran, so eligibility is **unclear and risky, not confirmed**.
4. **The one route that clearly does not depend on a provider's country list is self-hosting permissively licensed open weights:** Qwen3.8-27B (Apache-2.0), Gemma 4 (Apache-2.0), DeepSeek V4.x (MIT), Mistral Small 4 (Apache-2.0), gpt-oss (Apache-2.0). Downloading weights and renting GPUs still involves platforms with their own sanctions terms (Hugging Face, cloud GPU vendors), which is a separate check. Of the open-weight families, Llama is the weakest fit: custom license, 700M MAU cap, "Built with Llama" branding, Acceptable Use Policy.
5. **Persian quality signals:** only Cohere names Persian explicitly as a supported language in its official docs (Command A family, Aya). Anthropic publishes Global-MMLU relative scores, but its table has no Persian row; Arabic is 98.3% of English for Sonnet 5.5. Third-party Persian leaderboards rank **Gemma 4 31B (78.5%)** and **Qwen3.8-27B (76.0%)** at the top among open models (Open Persian LLM Leaderboard v2, 21 tasks, Sept 2026, via the llmbench.site aggregator). The MIZAN leaderboard (Persian IFEval/MT-Bench/PerMMLU) covers only older frontier models (o3 74.68, Gemini 2.5 Pro 73.32).

---

## 1. Comparison table (standard / on-demand tier, USD per 1M tokens)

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

## 2. Provider detail with sources (all retrieved 2026-12-04)

### 2.1 OpenAI
- Pricing: https://developers.openai.com/api/docs/pricing. Standard: gpt-6.2-astra $8/$40 (cached $0.40), gpt-6.2-sol $2/$10 ($0.10), gpt-6-astra $10/$50, gpt-6.1-sol $2/$10. Batch is 50% (e.g. gpt-6.2-sol batch $1/$5). Flex: gpt-6.1-terra $0.50/$2.50, gpt-6-luna $0.05/$0.25. Background completion windows: 30% off (2h) and 40% off (8h) for 6.2 Astra/Sol, 6.1 Terra and 6 Luna.
- Model pages: https://developers.openai.com/api/docs/models/gpt-6.2-sol (1,050,000 ctx, 922k max input, 128k out, text+image in, cutoff Jun 01 2026); https://developers.openai.com/api/docs/models/gpt-6.1-terra ($1/$5, cached $0.05); https://developers.openai.com/api/docs/models/gpt-6-luna ($0.10/$0.50, cached $0.01; function calling and structured outputs "Supported").
- Data: https://developers.openai.com/api/docs/guides/your-data. *"data sent to the OpenAI API is not used to train or improve OpenAI models (unless you explicitly opt in)"*; abuse-monitoring logs are *"retained for up to 30 days"*; Zero Data Retention and Modified Abuse Monitoring need prior approval.
- Countries: https://developers.openai.com/api/docs/supported-countries. Iran is absent (Iraq, Israel, Turkey, UAE and Yemen are listed). Terms: https://openai.com/policies/services-agreement/ §16.11–16.12 (quoted in §0).

### 2.2 Anthropic
- Pricing: https://docs.claude.com/en/docs/about-claude/pricing. Fable 5.2 $8/$40 (hit $0.20); Opus 5.5 $4/$20 ($0.20); Sonnet 5.5 $2/$10 ($0.10); Haiku 5.5 $0.10/$0.50 up to a 100k prompt, $0.50/$2.50 above (hits $0.01/$0.05). Batch is 50% (Sonnet 5.5 $1/$5). 1M context at standard price for 4.6+ models (except Haiku 5.5's tiering). US-only inference costs 1.1×.
- Models: https://docs.claude.com/en/docs/about-claude/models/overview. All current models: 1M context, 128K max output, text+image input, vision, tool use.
- Structured outputs: https://docs.claude.com/en/docs/build-with-claude/structured-outputs (JSON outputs via `output_config.format`, plus strict tool use).
- Multilingual: https://docs.claude.com/en/docs/build-with-claude/multilingual-support. Global-MMLU as % of English: Sonnet 5.5 Arabic 98.3%, Hindi 98.5%; Haiku 5.5 Arabic 96.6%. **Persian is not in the table.**
- Retention: https://privacy.claude.com/en/articles/7996866 says *"For Anthropic API users, we automatically delete inputs and outputs on our backend within 30 days"*, with exceptions for ZDR agreements, usage-policy enforcement and law. ZDR options: https://docs.claude.com/en/docs/build-with-claude/zero-data-retention.
- Regions: https://www.anthropic.com/supported-countries (quoted in §0). Commercial Terms M.8 "Export and Sanctions": https://www.anthropic.com/legal/commercial-terms.

### 2.3 Google Gemini (AI Studio / Gemini Developer API; Vertex = "Gemini Enterprise Agent Platform")
- Pricing: https://ai.google.dev/gemini-api/docs/pricing (served from aistudio.google.com/docs/pricing). Values are in the table. Batch is 50%. "Paid Tier: Content **not** used to improve our products"; "Free: Content used to improve our products".
- Model pages: gemini-4-hydrogen (context 1,048,576; structured outputs, function calling, batch supported): https://aistudio.google.com/docs/models/gemini-4-hydrogen. gemini-3.8-flash (input 1,048,576 / output 65,536): https://aistudio.google.com/docs/models/gemini-3.8-flash.
- Structured output (JSON Schema): https://aistudio.google.com/docs/structured-output.
- Retention: https://aistudio.google.com/docs/usage-policies says *"Google retains the following data for fifty-five (55) days for the purposes of detecting and preventing violations of the Prohibited Use Policy"*.
- Terms: https://aistudio.google.com/docs/terms. Use only within an available region; users must be 18+; API clients must not be directed at under-18s.
- Regions: https://aistudio.google.com/docs/available-regions. **Iran absent.** For regions not listed, the page points to Vertex / Gemini Enterprise Agent Platform. Google Cloud's own terms are also subject to US sanctions. Vertex pricing was not fetched; the AI Studio page says "Prices may differ … on Gemini Enterprise Agent Platform."

### 2.4 Mistral
- Pricing FAQ: https://mistral.ai/pricing (Large $0.5/$1.5; batch −50%; cache up to −90%). Model page: https://docs.mistral.ai/models/mistral-large-4 (v26.10, 1M context, $0.7 in / $0.07 cached / $2.1 out, structured outputs, function calling, batching, image input, "natively fluent in 160+ languages", Mistral Ecosystem Open-Weight License, 1050B params / 52B active).
- Terms: https://legal.mistral.ai/terms/commercial-terms-of-service. §4.2 says no training on Customer Data unless opted in; §14.13 names Iran (quoted in §0).

### 2.5 xAI
- Pricing: https://docs.x.ai/docs/pricing. grok-4.7 has a 500k context: $2.00 in / $0.50 cached / $6.00 out, and $4/$1/$12 at 200k+ tokens. Batch discount 20% for grok-4.x. Web/X search tools $5 per 1k calls.
- Model page: https://docs.x.ai/docs/models/grok-4.7 (text+image in; function calling; structured outputs; reasoning).
- Terms: https://x.ai/legal/terms-of-service-enterprise. Bars parties *"organized, resident, or located in … any country or territory that is the target of comprehensive U.S. sanctions or embargoes"*.
- Data-retention page did not render. **Not verified.**

### 2.6 DeepSeek
- Pricing and features: https://api-docs.deepseek.com/quick_start/pricing. Flash: vision ✓, JSON output ✓, tool calls ✓, Anthropic-format API ✓, 1M context, max 384K output. Pro: no vision.
- Terms: https://cdn.deepseek.com/policies/en-US/deepseek-open-platform-terms-of-service.html, "Export Control and Sanctions" (quoted in §0).
- Privacy: https://cdn.deepseek.com/policies/en-US/deepseek-privacy-policy.html. Data is used "to train and improve our technology", with a right to opt out of training. Retention is "as long as necessary". No published ZDR.
- Open weights: DeepSeek-V4.1-Flash(-1017) and V4-Flash on Hugging Face under **MIT**. The older DeepSeek-V3 model license has use-based restrictions (Attachment A; for example "for military use").

### 2.7 Alibaba Qwen (Model Studio / DashScope, international site)
- Pricing: https://www.alibabacloud.com/help/en/model-studio/model-pricing. Values are in the table. Batch calls are half price. New accounts get 1M free tokens per model for 90 days.
- Endpoints and regions: Singapore (`dashscope-intl.aliyuncs.com`), US (Virginia), Frankfurt, Tokyo, Hong Kong (https://www.alibabacloud.com/help/en/model-studio/regions).
- Terms: https://www.alibabacloud.com/help/en/legal/latest/alibaba-cloud-international-website-product-terms-of-service-v-3-8-0 requires compliance with *"international or country-specific sanctions programs"*. The Terms of Use §2.4 let Alibaba *"limit, deny or create different level of access"* by region. No published country list naming Iran was found. Signing up needs a non-mainland phone number that receives SMS.

### 2.8 Hosted open-weight inference
- Together pricing: https://www.together.ai/pricing. ZDR: https://docs.together.ai/docs/zero-data-retention.md says *"Together AI enables zero data retention (ZDR) by default for new organizations"* and training is opt-in.
- Fireworks pricing: https://fireworks.ai/pricing (Flex and Spot are 50% off Standard).
- Groq models and prices: https://console.groq.com/docs/models. Data: https://console.groq.com/docs/your-data says *"By default, Groq does not retain customer data for inference requests."* Llama 3.x on Groq is now "Enterprise / Contact Sales".
- OpenRouter: terms §5.7 at https://openrouter.ai/terms; ZDR tiers at https://openrouter.ai/docs/features/zdr.md.
- Iran: no explicit country list found on the fetched Together, Fireworks or Groq website-terms pages; the Groq page fetched is website terms of use, not its API services agreement. All three are US companies, so treat them as barred by US sanctions law (*inferred*).

### 2.9 Cohere
- Models: https://docs.cohere.com/docs/models. A Command model's language list includes "… Hindi, Hebrew, **Persian**". The Aya Vision list includes Persian. Command A+ (https://docs.cohere.com/docs/command-a-plus.md): MoE, 218B total / 25B active, vision, 48 languages, released May 20 2026.
- Terms: https://cohere.com/terms-of-use, embargo/"terrorist supporting" country clause.
- API price not retrievable from the static page.

---

## 3. Open-weight models for later self-hosting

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

## 4. Persian benchmark sources (third-party; useful for an eval plan, not official provider claims)
- Open Persian LLM Leaderboard v2 (PartAI / AUT NLP Lab), 21 tasks, aggregated at https://llmbench.site/benchmarks/whatmodel/open-persian-llm-v2-avg21/ (runs dated 2026-09-19): Gemma 4 31B 78.5%, GPT-4o 76.3%, Qwen3.8 27B 76.0%, GPT-4.1 74.4%, DeepSeek V3 0324 72.4%. Raw data: https://huggingface.co/spaces/opll-org/Open-Persian-LLM-Leaderboard.
- MIZAN Persian leaderboard (Persian IFEval, MT-Bench, PerMMLU, PerCoR, NLU, NLG): https://mcinext-mizan-llm-leaderboard.hf.space/. Older models only: o3 74.68, Gemini 2.5 Pro 73.32, GPT-5 Mini 71.69.
- ParsBench (EMNLP 2026): https://aclanthology.org/2026.emnlp-main.2635.pdf. Toolkit at https://github.com/ParsBench/ParsBench.
- Khayyam Challenge (PersianMMLU): 20,192 MCQs across 38 domains (cited in TARAZ, LREC 2026: https://aclanthology.org/2026.lrec-1.411.pdf).
- Persian eval harnesses: persianeval (https://pypi.org/project/persianeval/, Apache-2.0; covers ZWNJ/half-space, ي/ی homoglyphs, cultural knowledge) and heyparsadev/persian-llm-eval (https://github.com/heyparsadev/persian-llm-eval, includes Claude Opus/Sonnet 5.5 runs).
- **None of the current frontier API models (GPT-6.x, Claude 5.5, Gemini 4) have a public Persian-specific score that I could find.** Run your own eval (script writing plus a ZWNJ/orthography check) before choosing.

---

## 5. Gaps and caveats
- Not verified: xAI data retention, Alibaba retention/training defaults, Cohere API prices, Mistral Small 4 API price, Vertex AI regional pricing, and Groq's API services agreement (only website ToS fetched).
- Mistral Large price conflict: pricing FAQ $0.5/$1.5 vs model page $0.7/$2.1.
- Gemini 3.8 Flash and Robotics/TTS promo prices end 2026-12-31.
- Token counts in Persian differ by tokenizer (Anthropic says its new tokenizer produces about 30% more tokens). Compare cost per Persian script, not per token.
