# Director Studio — 3D previsualization evaluation

Owner-directed evaluation target for Phase 05; no implementation or vendor lock-in now. Related baseline BB-DIR-004/005/006/007/008/009/011/012/015.

## Candidate engines (reviewed 2026-12-05)
- Forma (https://github.com/wrong-nebula/forma), v0.4.5: GPL-3.0-or-later; Rust CLI/MCP/WASM; geometry, primitives, transforms, material, GLB/OBJ and static PNG. Upstream claims ~1.7–1.8 MB native, ~6–14 MB RSS for its benchmarks; not Blueberry measurements. Release assets inspected are Linux, so native Windows x64 build and packaging are NOT RUN.
- Jolteon (https://github.com/wrong-nebula/jolteon): MIT; headless lighting, camera and PBR rendering. Upstream claims ~1 MB binary. GPU path described for Apple Metal; Windows CPU and any Windows GPU paths must be evaluated separately.
- BoneDry (https://github.com/wrong-nebula/bonedry): MIT OR Apache-2.0; optional rigging, poses, procedural movement and animated GLB. No requirement to integrate it for first static scene preview.
- All three are headless; an interactive CUI viewport requires a separate renderer/viewer and interaction layer. Use GLB/glTF as candidate interchange, and keep a Blueberry-owned scene schema independent of all engine DSLs.

## Candidate feature targets (new IDs, pending inventory reconciliation)
| ID | Target | Acceptance |
|---|---|---|
| BB-3D-001 | V1 | Versioned scene schema with units, axes, object IDs, cameras, lights, actors and shot IDs. |
| BB-3D-002 | V1 | Agent generates editable scene from approved script/equipment with validated parameters. |
| BB-3D-003 | V1 | Approximate location layout from consented photos and owner measurements; uncertainty explicit, never claim exact reconstruction. |
| BB-3D-004 | V1 | Small licensed low-poly asset library; camera, phone, tripod, ring light, softbox, mannequin, furniture and mic. |
| BB-3D-005 | V1 | CUI interactive viewport with orbit/pan/zoom/select and no continuous processing when inactive. |
| BB-3D-006 | V1 | Camera transform, FOV, framing and distance editable; consistent coordinates. |
| BB-3D-007 | V1 | Portrait 9:16 camera preview consistent with scene data. |
| BB-3D-008 | V1 | Light placement and orientation, explicitly illustrative rather than calibrated photometry. |
| BB-3D-009 | V1 | Link scene revisions and shots to approved script and content ID. |
| BB-3D-010 | V1 | Manual edits and agent proposals preserve revisions and user approvals. |
| BB-3D-011 | V1 | Export still storyboard and shot setup images. |
| BB-3D-012 | V1 | Show planned camera movement path, no mandatory animation engine. |
| BB-3D-013 | Later | Evaluate character rigging and animation. |
| BB-3D-014 | Later | Evaluate animated scene playback/previs. |

## Phase 05 validation
Use a synthetic or consented small shop/cafe scene with actor, table, camera and one/two lights. Test generation, GLB import, scene editing, 9:16 camera view, asset reuse, dimensions, repeated regeneration, deterministic scene reload, offline rendering, CPU-only fallback and Windows x64 builds. Record binary/asset sizes, startup, peak RAM/VRAM, render latency, input responsiveness and idle behavior. Compare minimal procedural primitives + native viewport against Forma/Jolteon before selecting; BoneDry is optional. Validate license compatibility and provenance of assets. Treat agent-generated inputs as untrusted: validate schema, constrain resources, paths and execution, no arbitrary code. All tests NOT RUN at this stage. No new dependency or implementation added.
