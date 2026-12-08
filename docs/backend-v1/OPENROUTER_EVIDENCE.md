# OpenRouter public evidence snapshot — 2026-12-08
Dated public-page review, not raw authenticated endpoint snapshot. No inference request or paid operation made. Free catalog changes; model presence and advertised capabilities do not prove availability from our account. Capture actual metadata at Phase 04 admission.

| Candidate ID | Public listing observation | Endpoint evidence status |
|---|---|---|
| nvidia/nemotron-3.5-super-vl:free | Free variant indexed on OpenRouter; prior selection advertised long context, multimodal, tools and schema | Direct page retrieval failed in follow-up review; exact context, prices, supported parameters and provider endpoint NOT VERIFIED in this pass; treat as provisional |
| google/gemma-4-31b-it:free | Listing advertises 262K context, text/image input, text output, native function calling, free input | Public page retrieved; endpoint structured output and zero price dimensions NOT VERIFIED |
| google/gemma-4-26b-a4b-it:free | Listing advertises 262K context, multimodal, native function calling, structured outputs, free input | Public page retrieved; exact endpoint capabilities/prices NOT VERIFIED |

## Sources
- https://openrouter.ai/collections/free-models — published free-variant limits 20 RPM, 50/day, 1000/day after qualifying credit purchase; do not purchase automatically.
- https://openrouter.ai/pricing — Free plan does not include data-policy-based routing; do not assume ZDR control.
- https://openrouter.ai/nvidia/nemotron-3.5-super-vl%3Afree — indexed model page; direct retrieval unsuccessful this pass.
- https://openrouter.ai/google/gemma-4-31b-it:free
- https://openrouter.ai/google/gemma-4-26b-a4b-it:free
- https://openrouter.ai/docs/api/api-reference/models/get-models — public model metadata API.
- https://openrouter.ai/docs/api/api-reference/endpoints/list-endpoints — per-model endpoint metadata API.
- https://openrouter.ai/providers — provider retention/training, terms/privacy links; not all endpoint policies implied by provider-wide listing.
- https://openrouter.ai/privacy — provider-specific retention differs; review individual terms.
- https://openrouter.ai/terms — file input transmitted to selected provider.
- https://openrouter.ai/docs/guides/routing/provider-selection — provider selection settings; verify applicability to actual account.
- https://openrouter.ai/blog/insights/nemotron-3-5-lightning/ — NVIDIA free endpoint notice restricting confidential/personal information (related model, not proof of Super VL endpoint terms).

## Runtime evidence checklist (mandatory before each candidate admission)
Fetch GET /api/v1/models and GET /api/v1/models/{author}/{slug}/endpoints for exact requested variant, using documented API form. Store sanitized dated JSON snapshot, response hash, model/endpoint identifiers, actual supported_parameters, input/output modalities, context and output limits, price dimensions, provider name/region and eligibility. Store direct endpoint/provider terms/privacy URLs and dated reviewed restrictions, account-level data controls and proof of no paid routing. Unknown/missing capability or price -> fail closed. Explicit :free only; no paid plugins, require_parameters/allowlist/max_price controls if supported, verified with mock and controlled smoke; unknown actual cost not zero. NVIDIA restriction conservative synthetic-only policy for all free tests; no private/user data even if a listing suggests favorable terms. Do not claim current endpoint-specific terms or zero all price dimensions from this public snapshot. Record raw metadata at Phase 04, not invented JSON today. No model benchmark has been run.
