# PH05-M01 source transfer map (selective, reviewed source only)

Source: PR #6 `feasibility/phase01r-b-director-3d` head `1f7250bf15921bf3b2b47cf7149470a1edf63173`
(tested executable `e765cad3ac41fe55da199e8140605508a00fee52`, Windows run 47685970156). No branch merge.

| Destination | Origin (`spikes/director_3d/…`) | Disposition |
|---|---|---|
| `src/core/bb3d_{json,sys,scene,mesh,assets,render,glb,proc,material}.{c,h}`, `bb3d_math.h`, `bb3d_font6x11.h` | `src/core/` | Transferred; production limit changes recorded in DIRECTOR_ENGINE.md |
| `gpu/r3d/bb3d_gpu_r3d.c`, `bb3d_gpu_precheck.c`, `CMakeLists.txt`, `patches/r3d_v0.11.0_no_assimp.patch` | `gpu/r3d/` | Transferred; include paths adapted |
| `gpu/director_3d_gpu.h` | `include/director_3d_gpu.h` | Transferred (backend boundary v2, unchanged) |
| `gpu/gpu_backend_incompatible.c` | `tests/gpu_backend_incompatible.c` | Transferred (test double, never staged) |
| `packs/bb.materials.core/1.0.0`, `packs/bb.assets.interior/1.0.0` | `packs/` | Transferred byte-identical (CC0, provenance files included) |

Not transferred: `apps/director_lab.c` (Lab UI; Director Studio UI is out of scope), `tools/d3dtool*.c` (Lab CLI),
`src/core/bb3d_{story,revise,adapters}` (storyboard sheets, simulated-AI constraint revision, Forma/Jolteon/BoneDry
process adapters), `src/module/director_3d_module.c` (spike `bb3d_get_api` table — replaced by `bbf_module_entry` +
`director@1`), spike scene/location JSON format and fixtures (replaced by canonical `blueberry.director_scene.v1`),
owner location layers and reference photos, Forma geometry sources, external engines.
