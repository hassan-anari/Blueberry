# OpenRouter development gateway — initial model selection
Research date 2026-12-08. Owner selected OpenRouter for initial free-model development. Provisional capability-based shortlist, NOT measured Persian quality ranking, legal/production approval, or live test result.

| Model ID | Role | Public evidence and limitations |
|---|---|---|
| nvidia/nemotron-3.5-super-vl:free | Primary development candidate: agent planning, tool calls, structured output, multimodal photo/document analysis | OpenRouter lists free text/image/video input, function calling, JSON schema, long context. Use text/images only initially. NVIDIA endpoint restrictions: synthetic/non-confidential non-personal fixtures only. Verify actual model listing, provider terms and availability before use. |
| google/gemma-4-31b-it:free | Challenger/fallback for Persian copy, scripts, chat and image understanding | Public listing: multilingual text/image model, native function calling, 262K advertised context. Verify actual endpoint supports all required parameters (especially JSON schema); do not silently substitute unsupported features. |
| google/gemma-4-26b-a4b-it:free | Optional speed/quality challenger | Listed free; capability, latency and quota check required before admission. |
| MockProvider | Mandatory deterministic CI | Scripted responses/errors, tool calls, streaming and usage fixtures. No internet/credentials. |

Do not choose solely by popularity, parameter count or advertised context. Default Nemotron candidate pending evaluation, Gemma 31B challenger; production provider undecided. No random openrouter/free routing in reproducible tests, no paid auto-router. The free list can change daily; revalidate models/endpoint metadata and terms before each live evaluation. If unavailable, disable capability or explicitly approve a new free candidate. No scraping Duck.ai or browser-session emulation.

## Adapter and no-spend guard
Backend-only OpenRouter API key, base https://openrouter.ai/api/v1, POST /chat/completions, streaming SSE normalized into Blueberry events. Preserve provider-independent domain request/response (capabilities, structured schema, tools, images, usage and errors). Do not expose OpenRouter key, provider endpoint or provider-specific payload to Desktop. Use a simple adapter to start, no mandatory LiteLLM dependency.
development-free-only policy: explicit approved :free model IDs, validate live metadata and all price dimensions (input/output/request/image/other), zero-only; fail closed on missing/unknown/nonzero price or unavailable eligibility. Disable paid fallback and billable plugins/web search/translation/external processing. Use require_parameters and zero max_price where supported and verified; do not assume provider selection/privacy controls available on free accounts. If necessary restrictions cannot be enforced, do not call endpoint. Separate dev key/account/environment and egress allowlist; no credits purchased automatically, no secret in GitHub/CI, bounded token/attempt/deadline limits. Record actual model/provider/usage and actual billed amount when available; unknown cost not treated as zero. Only synthetic non-personal non-confidential fixtures; no real user content, media, credentials or private repo data. Review current privacy/retention/provider terms and eligibility before live testing, even with no-spend guard.
Current published free :free caps: 20 RPM, 50 requests/day without qualifying purchased credits; failed calls count. Up to 1000/day with qualifying credit purchase (not authorized here). One agent turn can consume several calls. Queue/degrade gracefully, no limit evasion; account-wide counters and retry-after/backoff. CI exclusively mock, no paid model ever selected under dev policy.

## Evaluation before selecting default
First smoke: availability, 0-price metadata, text stream, JSON schema, one typed tool, vision image, cancellation/timeout/429 handling. Then bounded paired synthetic evaluation across primary and challenger (budget per day; record exact model/version/provider/date/prompt hash, no hidden live calls). 12 core prompts per model initially: 3 natural Persian scripts/captions, 2 constrained content plans, 2 tool/proposal tasks, 2 synthetic photo/shot analyses, 1 long mixed-script conversation, 1 hostile document, 1 invalid/failure recovery. Expand after smoke within quota; reserve calls for retries. Human Persian review (natural tone, ZWNJ, culturally appropriate brand copy, instruction adherence), validate schema/constraints deterministically, source grounding and uncertainty, latency/TTFT, output length, token usage, tool-call correctness and rate-limit failures. Score quality 35%, constraint/schema 25%, tool reliability 20%, vision 10%, latency/reliability 10% as initial proposed rubric; security/authorization/no-spend are hard gates not averaged. Any real side effect, cross-brand leak or paid call fails. Select capability-specific winners only after evidence; report NOT RUN for unavailable. Separate provider error from model quality. Free endpoints not production SLA; G10 remains BLOCKED until eligible provider, privacy, quality, cost and adversarial tests pass.

## Sources (checked 2026-12-08)
- https://openrouter.ai/nvidia/nemotron-3.5-super-vl:free (model capability listing)
- https://openrouter.ai/google/gemma-4-31b-it:free
- https://openrouter.ai/collections/free-models
- https://openrouter.ai/docs/api/api-reference/models/get-models
- https://openrouter.ai/pricing
- https://openrouter.ai/blog/insights/model-routing/
- https://openrouter.ai/blog/tutorials/how-to-get-the-lowest-cost-llm-inference-on-openrouter/
No authenticated API requests made; published metadata may differ from actual endpoint.

## Follow-up routing and evidence
Use [PROVIDER_OPERATIONS.md](PROVIDER_OPERATIONS.md) for task-mode routing and operational controls. [OPENROUTER_EVIDENCE.md](OPENROUTER_EVIDENCE.md) records the dated public listing evidence and runtime admission checklist. Public model-page claims are not actual endpoint capability proofs. Do not select any unavailable candidate solely on a cached listing.
