# H-ASR — Phase 06 native Persian ASR Engine (PH06-H01) — handoff

Status: **IN PROGRESS — plan checkpoint (unverified, no executable source yet).** Branch `phase06/asr` from accepted
baseline `001b5419ecad1b202c7d56b09a9263e18f31ed44`; Draft PR → `phase03/integration`. Nothing is enabled in the
product. No merge, deployment, shared-contract change, live provider call, paid resource or published model weight.

## Frozen inputs

| Input | Revision |
|---|---|
| Accepted baseline (branch point) | `001b5419ecad1b202c7d56b09a9263e18f31ed44` |
| Architecture freeze | `docs/freeze/ARCHITECTURE_FREEZE.md` F05, `DEPENDENCY_REGISTER.md`, `EVIDENCE_AND_GATES.md` G09 @ baseline |
| Interop contract | `contracts/v1/native/bbf_interop_v1.h` (`bbf_asr_v1`, `bbf_pcm_source_v1`), `contracts/v1/schemas/native/{engine,operations,transcript}.v1.json`, `fixtures/native/{manifest-asr,op-asr-*,transcript-*}.json` @ baseline — used unmodified |
| Module ABI | `include/bbf/bbf_module.h` @ baseline (module ABI 1) |
| PR #7 Persian ASR feasibility | `03a02128c19406b810ed12cb3151c128bfa93f53` (selective reuse only) |
| PR #9 unified foundation | `e078bf748b17ebceca0beee26d27562adede5b88` |
| Media Engine PR #39 / Media QA PR #44 | `phase06/media` / `phase06/qa-media` documentation (PCM acceptance, D3) |
| tinyasr runtime | `70dc7786290e6481693242ab9f296b6e446576e1` (GPL-3.0-or-later) |
| Default model | Shenava Rizeh v1.5 `1ffa079afe0f093ce9074f1a5cebf8b7101d9813` |
| Fallback model | accepted tinyasr en-fa pack (identity/hashes resolved from the PR #7 catalogue) |
| Optional model | Shenava v1.6 `ba40e475ebb59484ef5ffbfdd7cb030848525e34` |

## Plan (milestones)

| ID | Milestone | State |
|---|---|---|
| H0 | Branch, Draft PR, plan checkpoint | IN PROGRESS |
| H1 | `asr@1` native capability: describe/run(list_models)/free_mem/transcribe, manifests, model discovery/validation, errors, active work | TODO |
| H2 | Bounded `bbf_pcm_source_v1` pull transport, synthetic sources, cancellation, offsets | TODO |
| H3 | `blueberry.transcript.v1` canonical output, Persian/mixed text, timing | TODO |
| H4 | Lifecycle, model switching, concurrency boundaries, corrupt models, unload | TODO |
| H5 | Optional packaging (engine + model packs separate), inventory, licences | TODO |
| H6 | Windows x64 inference, accuracy/RTF/memory/cancel measurements | TODO |

## Next action

Read PR #7 tinyasr plugin/C API and catalogue, scaffold `engines/asr/` (Rust plugin + C ABI shim), push H1.
