# Viewport Architecture — Director 3D spike
Revision 0.1.0 | 2026-12-05 | Phase 01R-B, Agent B | Status: implemented in `spikes/director_3d/`, measured on Windows CI (PERFORMANCE_REPORT.md)

## 1. Shape of the solution
```
 Blueberry Core (host)                         │  director_3d.dll  (optional module, loaded on demand)
 ───────────────────────                       │  ───────────────────────────────────────────────────────────
 director_lab.exe  (CUI, C99)                  │  bb3d_scene   spec model, strict parser/validator, canonical JSON, hashes
   • panels, lists, sliders, FA/EN, RTL        │  bb3d_assets  procedural low-poly library (27 assets, mannequin poses)
   • 2 canvases: viewport + 9:16 preview       │  bb3d_render  world cache + CPU rasteriser + overlays + picking ids
   • mouse/keyboard → edits of bb3d_scene      │  bb3d_story   shot render, storyboard sheet + manifest, PNG
   • LoadLibrary / FreeLibrary                 │  bb3d_glb     GLB export, bounded GLB import (cgltf)
   • 1 symbol: bb3d_get_api() → fn table       │  bb3d_revise  approved script, constraint update, revision diff
                                               │  bb3d_adapters + bb3d_proc   Forma/Jolteon/BoneDry scripts, argv-only runner
```
The host links **only CUI**; it shares the plain-data scene header and calls everything through `bb3d_api` (`include/director_3d_api.h`).
`d3dtool.exe` links the same core statically for headless tests and measurements.

## 2. Why a CPU rasteriser inside the module (and not OpenGL / D3D / an engine)
| Option | Evaluation | Decision |
|---|---|---|
| **A. Own CPU rasteriser → RGBA → CUI texture** | ~1 000 lines of C99, no GPU/driver dependency, identical pixels for viewport, preview, storyboard and tests; deterministic; works headless on CI; CUI already displays images (`cui_image_update`) and PR #4's Lab used the same pattern for video frames. Cost: CPU time scales with pixels (measured §5). | **Chosen for the spike** |
| B. OpenGL viewport through CUI's GL renderer | Faster per pixel, but: the CI VM has no GPU (Phase 01A finding), GL context sharing with CUI's renderer is not an exposed CUI API, storyboard PNGs would need a second path or GL readback, and pixel output would vary by driver. | Deferred: an optional acceleration backend behind the same `render()` call if measurements on owner hardware require it |
| C. Jolteon as the interactive renderer | Headless CLI renderer; 145–192 ms wall (97–138 ms engine-internal, `fast` mode) per 270×480 frame on CPU (measured, Windows CI); GPU path is Apple Metal only (`jolteon-gpu` is `cfg(target_os = "macos")`). Not an interactive viewport. | Used only as an optional high-quality still renderer through the process boundary |
| D. Three.js / Electron / Unity / Unreal / Blender | Excluded by the assignment (heavy, non-native, or mandatory large runtimes). | Not evaluated |

## 3. Data flow and incremental regeneration (option C "hybrid" in practice)
1. **Scene** (`bb3d_scene`) is the only source of truth; UI edits change numbers in it.
2. **World sync** (`bb3d_world_sync`) turns the scene into *instances* = (cached mesh, transform, entity id). Meshes are cached by a **content key**
   (asset + colour; pose + height + walk phase; fixture type + size + lit state; stand height). Moving or rotating an entity changes only its transform:
   **no geometry is regenerated**. Unreferenced meshes are freed in the same sync (resource release). Measured on the AI revision r1→r2: 2 new meshes,
   20 reused (PERFORMANCE_REPORT §3).
3. **Render** (`bb3d_render`): background → key-light shadow map (1024², reused while only the view changes, keyed by geometry + light hash) → flat-shaded
   triangles with z-buffer and per-pixel shadow test → overlays (grid, axes, frusta, camera paths, blocking paths, light directions, selection box,
   rule-of-thirds + caption-safe guides) → id buffer for picking.
4. **Display**: the host uploads the RGBA buffer with `cui_image_update` and paints it in a `cui_canvas`. It renders **only when dirty** (edit, view change,
   resize, playback); an unchanged or minimized scene costs nothing (measured: viewport renders during 10 s idle and while minimized, PERFORMANCE_REPORT §4).

## 4. Interaction model (all implemented)
| Capability | Implementation |
|---|---|
| Perspective overview, top-down, isometric, through-the-shot-camera | `view_orbit`, `view_top` (ortho), `view_iso` (ortho, 35.26°/45°), `view_shot` |
| Orbit / pan / zoom / reset | RMB-drag orbit, MMB or Ctrl+RMB pan, wheel zoom (`cui_wheel_region`/`cui_wheel_take`), R or button reset |
| Object/actor/camera/light selection | id buffer pick on click; outliner list; selection = cyan bounding box |
| Translation | LMB-drag on the selected entity moves it on the horizontal plane through the grabbed point (ray vs. entity bounds); Shift = vertical; arrows nudge 5/25 cm; numeric X/Y/Z fields |
| Rotation | Rotate tool or Q/E: object/actor yaw; for cameras and lights it pans the aim around the fixture |
| Camera editing | FOV slider (with FF-eq readout), Wide/Medium/Close-up presets, move type + amount, time slider + play; camera height and distance-to-subject readouts |
| Light editing | drag position, rotate aim, intensity, on/off; key light casts the shadow; light-direction lines; ring-light-only setup via the simulated AI revision |
| Grid, axes, frusta, paths | toggles; X red / Y green / Z blue axes at the origin |
| Shot preview | separate 9:16 canvas, same renderer, safe/thirds guides, updates on every edit (screenshots lab_02, lab_03) |

Interaction is exercised headlessly in CI: `director_lab --shots` injects real mouse events (`cui_input_mouse_move/button`) into the CUI context — click to select,
press-drag the actor 0.3 m (result logged on Windows CI: host x = 0.289 m, `screenshots/lab_shots_log.txt`), drag the key light, RMB orbit — then captures the window with CUI's software renderer.

## 5. Cost model (measured, details in PERFORMANCE_REPORT.md)
Frame cost ≈ shadow pass (only when geometry/light changed) + O(pixels covered) raster + O(triangles) transform/shading. Scenes here are 1.5–1.7 k
triangles; the cost is dominated by pixel fill at 960×770 (viewport) and 540×960 (preview). Single-threaded. Obvious next steps if owner hardware
needs it: tile-parallel raster (CUI already uses worker threads for its own software renderer), half-resolution while dragging, or the optional GL backend.

## 6. Consistency guarantees (tested)
* `storyboard_matches_preview[n]`: the storyboard manifest contains the exact pixel hash the interactive preview renders for shot 1.
* `deterministic_render[n]`: original vs. saved-and-reloaded scene in fresh worlds → identical pixel hash.
* `jolteon_framing_agrees`: the same camera rendered by Jolteon from our GLB puts the subject at the same place (top/sides within 0.4 % of the frame).

## 7. Known limits
Flat shading only (no textures, no smooth normals), one shadow-casting light, no anti-aliasing, no transparency, illustrative light falloff, no lens effects.
Picking is pixel-exact but needs a rendered frame. Large imported meshes (≤ 200 k triangles allowed) were not performance-tested.
