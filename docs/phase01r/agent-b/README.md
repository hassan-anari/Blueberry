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
| [ADR_PROPOSALS.md](ADR_PROPOSALS.md) | Proposed decisions B01–B08 |
| [GATE_REGISTER.md](GATE_REGISTER.md) | Gate-by-gate status with evidence |
| `evidence/` | CI outputs copied from Windows run 47570979367 (JSON, logs, renders, storyboards, engine outputs) — see `evidence/README.md` |
| `screenshots/` | Director Lab UI screenshots captured on Windows CI |

**Status:** feasibility spike complete; recommendation = architecture C (hybrid), see FEASIBILITY_REPORT.md. Everything is a proposal; nothing is
approved for shipping. Owner hands-on validation is the open item (WINDOWS_VALIDATION_GUIDE.md).
