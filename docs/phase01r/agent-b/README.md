# Phase 01R-B — 3D Director and cinematic previsualization (Agent B)
Branch `feasibility/phase01r-b-director-3d` · base `main` @ `04964720fe5229d01b0efa18bfacb961a6421e05` · code in `spikes/director_3d/` ·
CI `.github/workflows/phase01r-b-director-3d.yml`

| Document | Content |
|---|---|
| [FEASIBILITY_REPORT.md](FEASIBILITY_REPORT.md) | Verdict, recommendation, what was built, what is proven / claimed / simulated / untested |
| [ENGINE_COMPARISON.md](ENGINE_COMPARISON.md) | Architectures A/B/C, Forma / Jolteon / BoneDry / small C libraries, licences |
| [ENGINE_INTEROPERABILITY_REPORT.md](ENGINE_INTEROPERABILITY_REPORT.md) | Windows builds of the engines, adapters, GLB round trips, framing agreement |
| [SCENE_SPECIFICATION.md](SCENE_SPECIFICATION.md) | `blueberry.director3d.scene` v1, conventions, validation rules |
| [VIEWPORT_ARCHITECTURE.md](VIEWPORT_ARCHITECTURE.md) | Module boundary, renderer, caching, interaction |
| [PERFORMANCE_REPORT.md](PERFORMANCE_REPORT.md) | Sizes, latencies, frame times, memory, idle behaviour (Windows CI) |
| [ASSET_INVENTORY.md](ASSET_INVENTORY.md) | Procedural low-poly library and third-party provenance |
| [WINDOWS_VALIDATION_GUIDE.md](WINDOWS_VALIDATION_GUIDE.md) | Owner hands-on checklist |
| [ADR_PROPOSALS.md](ADR_PROPOSALS.md) | Proposed decisions B01–B11 |
| [GATE_REGISTER.md](GATE_REGISTER.md) | Gate-by-gate status with evidence |
| [VISUAL_FIDELITY_REPORT.md](VISUAL_FIDELITY_REPORT.md) | Final validation: causes of the blocky look, renderer/asset changes, before/after |
| [RENDERER_COMPARISON.md](RENDERER_COMPARISON.md) | A/B/C/D (legacy, improved, Forma geometry, Jolteon) on identical framing; GLB normal loss; Forma as baked asset source |
| [PHOTO_TO_SCENE_FEASIBILITY.md](PHOTO_TO_SCENE_FEASIBILITY.md) | Real photos → AI location layer → editable 3D room → shot plan |
| [MULTIMODAL_SCENE_GENERATION_CONTRACT.md](MULTIMODAL_SCENE_GENERATION_CONTRACT.md) | Schema, conventions, asset ids, limits, valid/invalid examples, errors, import workflow |
| [PHOTO_TO_SCENE_AI_PROMPT.md](PHOTO_TO_SCENE_AI_PROMPT.md) | Ready-to-use multimodal prompt (+ review) |
| [UPDATED_PERFORMANCE_REPORT.md](UPDATED_PERFORMANCE_REPORT.md) | Before/after Windows measurements |
| `evidence_final/`, `screenshots/final_validation/` | CI evidence and public images of the final validation (run 47649776805) |
| `evidence/` | CI outputs copied from Windows run 47570979367 (JSON, logs, renders, storyboards, engine outputs) — see `evidence/README.md` |
| `screenshots/` | Director Lab UI screenshots captured on Windows CI |

**Status (2026-12-06):** final validation complete — visual refinement + photo-to-scene workflow added, hybrid architecture kept. Feasibility spike complete; recommendation = architecture C (hybrid), see FEASIBILITY_REPORT.md. Everything is a proposal; nothing is
approved for shipping. Owner hands-on validation is the open item (WINDOWS_VALIDATION_GUIDE.md).
