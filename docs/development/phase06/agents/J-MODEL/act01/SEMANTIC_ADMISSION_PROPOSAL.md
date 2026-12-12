# PH06-SEM-ACT01 A1 — `semantic@1` capability admission: decision-ready proposal

Status: **PROPOSAL — not admitted.** Exact contract admission is an owner decision (#105 E3). Nothing in this branch
changes an admitted contract, a capability table, the native ABI or `bb.subtitle` 1.1.0.

## 1. What the admitted contract already provides (verified on `c0de6494`, native contract 1.7.0)

- `operations.v1.json#/$defs/SemanticOptions` (x-since 1.1.0; 1.5.0 description): `provider` ∈ {off, rules, model,
  auto}, `model_pin` (`PackagePin` or null), `overrides[]`. It travels only inside `subtitle@1 compose`.
- Feature vocabulary (`include/bbf/bbf_interop.h`, 1.5.0): `semantic_rules` and **`semantic_model`**.
- Host gate (`src/core/bbf_host_interop.c` `gated_ok`, VAL-06): `provider` model/auto or a non-null `model_pin` is sent
  only to an engine whose **signed** manifest declares `semantic_model`; `semantic_rules` alone admits rules/off only.
- Foundation 1.5.0 host services (`bbf_host_services_v1`): `asset_acquire` (model package, exact pin) and
  `runtime_acquire` / `runtime_symbol` (runtime package lease through the trust gate) — the route the Semantic component
  already uses (`bbsem_ctx_load_model_services`, accepted in INT06/INT07).

So the model route needs **no new table, no new ABI and no new operation**: the missing pieces are an engine build that
declares `semantic_model` and the owner decisions below.

## 2. Options

| | Option A (recommended): `semantic_model` feature on `subtitle@1` | Option B: public `semantic@1` capability |
|---|---|---|
| Interface | none new: existing `SemanticOptions` + `semantic_model` feature | new table `semantic@1` (load / analyze / release / state), JSON schemas, fixtures |
| ABI | unchanged (feature string in the signed engine manifest) | new capability ABI 1, `table_min_size`, contract minor bump |
| Provider module | a **new immutable** `bb.subtitle` version (e.g. 1.2.0) whose signed manifest declares `semantic_rules` + `semantic_model`, linking the Semantic component's services-route build (product variant + production pins) and declaring `runtime.semantic-ort` as an optional runtime package | a new module `bb.semantic` (native) providing `semantic@1`; Subtitle Studio and Media call it through the host |
| Consumers | Subtitle Studio compose (provider choice already in this branch), Media via the Studio handoff (no duplicate UI) | every consumer must add `semantic@1` calls |
| Compatibility | `bb.subtitle` 1.1.0 and every existing project keep working (rules/off); documents asking `model` are refused by the gate with a truthful message by older engines | same, plus a second module lifecycle to manage |
| Owner surface | OD-6 kept ("Semantic is not a capability") | reverses OD-6 |
| Cost | one engine build + signing of a new version | contract wave + module + schemas + fixtures |

**Recommendation: Option A.** It reuses the admitted contract exactly, keeps one provider UI, and the host gate already
enforces "no `model` request to an engine that does not declare it" (no silent substitution).

## 3. Minimal interface of Option A (exact)

- Engine manifest `provides[subtitle@1].features`: `["semantic_rules", "semantic_model"]`;
  `optional_packages`: `[{"package_id": "runtime.semantic-ort", "purpose": "runtime"}]`; `consumes`: `["semantic-model"]`.
- Request (unchanged schema): `input.semantic = {"provider": "model", "model_pin": {"package_id":
  "bb.semantic.shenavasanj-fp32", "version": "<production version>", "manifest_sha256": null | "<sha>"}, "overrides": [...]}`.
  `model_pin.manifest_sha256` is optional because the locally constructed model package is accepted by its **content
  pins** (ONNX `189cd1a5…`, vocab `8d960672…`; `bbsem_pins.h`), not by one global manifest digest (see the trust
  proposal, local model trust path).
- Engine behaviour: `provider model` → component `BBSEM_PROVIDER_MODEL` through `bbsem_ctx_load_model_services` with the
  mandatory product admission (`min_available_mib` 2048 / `min_total_mib` 7168); any refusal is returned as the compose
  error (`BBF_E_UNAVAILABLE` / `BBF_E_BUSY`), **never** a Rules result (F1). `auto` stays host-internal and reports
  `fallback_reason`; the Studio never sends `auto` for an explicit FP32 choice.
- Session lifetime: the component session lives inside the `bb.subtitle` instance; it is released by
  `bbsem_ctx_unload_if_idle` after the work (retention policy) and at the latest by the host's
  `bbf_host_unload_if_idle("bb.subtitle")` / destroy, which also releases the runtime lease (S13, accepted).
- Engineering pins in the product variant: `BBSEM_PIN_ORT_STATIC_*` must be re-pinned to the **production-signed**
  successor identity (trust proposal §2) before the product variant admits the runtime.

## 4. Consumer mapping

| Consumer | Today (this branch) | After admission (Option A) |
|---|---|---|
| Subtitle Studio (#93) | provider select: Rules + manual / Off / **FP32 model + manual** (offered only when installed and opted in); choosing FP32 submits the explicit request (Job Center) and writes `provider: model` | compose with `provider: model` to `bb.subtitle` ≥ 1.2.0; Job Center row while loading; Ready/Processing states from the controller |
| Media Workflow (#101) | no Semantic UI of its own; its subtitle step hands off to the Studio document (MA-06), so the same provider choice applies | unchanged (no duplicated provider UI) |
| Agent / other | none | none (not in scope) |

## 5. Compatibility and refusal matrix

| Engine | Document provider | Result |
|---|---|---|
| bb.subtitle 1.1.0 (`semantic_rules`) | rules / off | unchanged |
| bb.subtitle 1.1.0 | model | host gate refuses: "needs the signed feature semantic_model" (truthful Error; no Rules) |
| bb.subtitle ≥ 1.2.0 (`semantic_model`), product trust | model, packages absent | `BBF_E_UNAVAILABLE` (not installed) |
| same | model, packages present, memory below admission | `BBF_E_BUSY`/`E_NOMEM` → Insufficient Resources |
| same | model, all gates pass | FP32 result, provenance names the model |

## 6. Decision requested (E3)

1. Adopt Option A (keep OD-6; `semantic_model` feature on a new immutable `bb.subtitle` version), or Option B.
2. Authorise the new `bb.subtitle` version that declares `semantic_model` (engine build + signing, after E1/E2).
