# Renderer Refinement — Continuation Handoff (Phase 01R-B, final acceptance pass "01R-B Final")

Branch `feasibility/phase01r-b-director-3d` · Draft PR #6 (open, unmerged — never merge) · base `main @ 04964720fe5229d01b0efa18bfacb961a6421e05`
Original refinement baseline `bbb9a9d39c23a8c475bcda954ea9525401099512`.

> Update after every milestone. Never leave work only in a sandbox. Never force-push. Push mechanism in the agent sandbox:
> GitHub Git Data API (blob → tree → commit → non-force ref PATCH, `force:false`), remote head re-read after every push.

## 0. State

| Item | Value |
|---|---|
| Verified starting revision of this pass | `8bfd70218908848d7f844cc31bb0887b5f74f4eb` (remote HEAD = PR #6 head, verified 2026-12-06 21:16 +0330) |
| Current remote commit | the commit that last touched this file (`git log -1 -- docs/phase01r/agent-b/RENDERER_REFINEMENT_HANDOFF.md`) |
| Current milestone | **F9 — pass complete** (final tested source `e765cad3ac41fe55da199e8140605508a00fee52`, run [47685970156](https://github.com/hassan-anari/Blueberry/actions/runs/47685970156): both jobs GATE PASS) |
| Local build used for quick checks | Linux aarch64, zig cc 0.17.1 (`-mcpu=baseline`), CMake/Ninja from pip, `-DD3_BUILD_LAB=OFF`: `d3dtool selftest` **44/44 PASS** at `8bfd702` |

## 1. What is already on the branch (read from committed source, not narrative)

| Commit | Content |
|---|---|
| `e6dc2fb` | `gpu_r3d` Windows CI job, pinned R3D v0.11.0 `86303391…` + raylib `c1ab645c…`, CI-only Mesa 26.3.1 llvmpipe (SHA-256 pinned) |
| `e3b6b79` | material system: `bb3d_material.c` pack loader, bindings, box UVs, CPU detail textures; `packs/bb.materials.core/1.0.0` (16 materials) + builder |
| `547f7d6` | optional GPU backend `gpu/r3d/bb3d_gpu_r3d.c` → `bb3d_gpu_r3d.dll` (WGL precheck, persistent target, mesh/material/texture cache), host driver `tools/d3dgpu.c` |
| `d385bfd` | `packs/bb.assets.interior/1.0.0` (12 gltfpack-optimised CC0 models), A0/A1/B0/B1 sheets (Linux llvmpipe) in `evidence_refine/` |
| `8bfd702` | Director Lab: Materials + GPU switches, CPU id pass for picking under GPU, GPU loaded on demand, additive `bb3d_get_api_ext` table |

### Verified defects in the committed state (found in this pass)

1. **CI `gpu_r3d` job is stale**: it still builds/runs `bb3d_r3d_probe.exe`, which `547f7d6` removed (the backend is now `bb3d_gpu_r3d.dll` + `d3dgpu.exe`). The last green run (47668801562) tested `e6dc2fb`, i.e. the old probe, not the committed backend.
2. **False-success fallback step**: `t_fallback` ends with `exit 0` whatever the process did; the system-GL run crashed (exit 139) yet the job was green. The Gate only checked `t_r3d`.
3. **Ordinary Windows job skipped** in that run (`scope=gpu`), so the CPU build + 44 tests + Lab were not re-validated after the material/Lab commits.
4. `bb3d_gpu_r3d.dll` is not staged into the Lab folder by CMake; no artifact contains it.
5. Single persistent render target shared by viewport (16:9) and 9:16 preview → recreated on every alternation (Fix B).
6. `d3dtool materials-test`, `--packs-file`, and the GPU drag test fix were never pushed (Fixes A/C).
7. **`bb3d_gpu_r3d.c` could not compile on Windows**: it included `<windows.h>` (WGL precheck) together with `raylib.h`
   (`Rectangle`, `CloseWindow`, `ShowCursor`… clash). Found by a zig `x86_64-windows-gnu` cross-compile; the precheck now
   lives in `gpu/r3d/bb3d_gpu_precheck.c`. (No Windows CI had ever built the committed backend.)
8. `ASSETS.json` mis-stated `shelves_steel_frame` bounds (builder used raw accessor bounds, ignoring the drawers' node
   translations). Corrected metadata (model file unchanged), `pack.json` hash updated, builder fixed.
9. Scenes could not reference 11 of the 12 curated models (only the plant had a procedural override).

## 2. Plan of this pass (assignment §20 order)

| # | Step | Status |
|---|---|---|
| F1 | Verify remote, update this handoff, push | **DONE** (this commit) |
| F2 | Fix A (materials-test + `--packs-file`), Fix B (two persistent targets + recreation counters), Fix C (Lab GPU presenter drag test) — reconstructed (previous sandbox not accessible) | **DONE** (`54c66a3` + next commit); see §5 |
| F3 | Correct CI: real exit codes, gpu job around the DLL + `d3dgpu` + Lab, fallback outcomes required | **DONE** `d1c5af7`, `3688ac6` |
| F4 | Full Windows acceptance run | **DONE** run 47683876215 (found 3 CI-script bugs), 47684848609 (green), 47685970156 (green, final) |
| F5 | Fix failures: msys2 `bash -e` aborting on expected exit 5; relative pack path; `sha256sum` on a dir; A1/B1 evidence silently without the asset pack (MSYS path in a comma list) | **DONE** `3688ac6`, `e765cad` |
| F6 | Post-build pack installation test | **DONE** 8/8 on Windows |
| F7 | Lifecycle + performance | **DONE** (software GL; hardware NOT RUN) |
| F8 | Artifacts A/B/C/D | **DONE** run 47685970156 |
| F9 | Reports + PR #6 body | **DONE** |

## 3. Commands

```
cmake -S spikes/director_3d -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
build/stage/BlueberryDirectorLab/d3dtool.exe selftest scenes fixtures <out> director_3d.dll
```

## 5. F2 details

* **Fix A** (`tools/d3dtool_materials.inc.c`): `d3dtool materials-test <packs_root> <locations_dir> <out>` — 12 tests: pack parse,
  texture load, missing-texture fallback, invalid pack rejection (schema / tampered hash / malformed JSON / unsafe id), version
  resolution (dependency order, duplicate, conflicting version, exact `pack:` refs), UV mapping, binding, asset lookup (12 models
  import at recorded size), CPU render with materials, A0 compatibility, versioned pack refs in a saved/reopened scene
  (missing pack → magenta placeholder), malformed inputs (bad refs, 2048 px texture). Local Linux: **12/12**.
  `--packs-file=<Lab>/packs/INSTALLED` loads the same list as the Lab. New core: `bb3d_matlib_load_installed`,
  `bb3d_matlib_resolve_ref`, `bb3d_pack_ref_parse`; pack `dependencies` and one-version-per-id now enforced.
  Asset references `pack:<model>@x.y.z` (fits `BB3D_ID_LEN` 48; the v2 `bb3d_scene` layout is unchanged).
  Evaluation scene `fixtures/asset_gallery/asset_gallery.json` (labelled: not an owner location).
* **Fix B** (`gpu/r3d/bb3d_gpu_r3d.c`): slot 0 viewport + slot 1 preview targets, each recreated only on its own size change;
  R3D internal buffers sized to cover both and reallocated only when that covering size changes. Counters in
  `bb3d_gpu_stats` (v2 fields) → `BB3D_GPU_API_VERSION` 2 (a v1 DLL is refused by the API check).
  `d3dgpu bench` prints `RESULT gpu_persistent_targets` (0 recreations after warm-up required).
* **Fix C** (`apps/director_lab.c`): `gpu_drag_check()` — selected entity must be the presenter, presenter moves 0.12–0.40 m
  for a 0.25 m drag, every other entity unchanged, scene hash + GPU viewport + GPU 9:16 preview change, CPU-renderer pick
  and GPU-mode (CPU id pass) pick at the same pixel both resolve the presenter. Used by `--shots` (fails the run when
  `BB_LAB_REQUIRE_GPU` is set) and by the new `director_lab --gpu-check OUT [N]` (exit 0 GPU ok / 5 CPU fallback / 1 fail):
  persistent targets, resize, scene switching, N CPU↔GPU cycles, module close/reopen.
* GPU preview render failure now drops the backend like a viewport failure (consistent state).
* `tests/gpu_backend_incompatible.c` → `bb3d_gpu_incompatible.dll` (API v1 test double, not staged) for the fallback gate.
* Windows cross-compile check (zig cc `x86_64-windows-gnu`, Lab ON): all targets except the R3D DLL compile and link.

## 6. Final results (run 47685970156 @ `e765cad`)

| Item | Result |
|---|---|
| selftest | 44/44 (also 44/44 from a clean extraction to `C:\bb clean test` with only System32 on PATH) |
| AI simulation | 11/11 |
| materials-test | 12/12 |
| pack install | 8/8, executables + module SHA-256 unchanged |
| Lab shots (CPU job) | pass (≥ 21 screenshots required, exit 0); Lab shots with `BB_LAB_REQUIRE_GPU` on Mesa: pass |
| Lab `--gpu-check` on Mesa | exit 0: drag, targets, resize, scene switch, 5 cycles, close/reopen |
| fallback | GDI GL 1.1 → "OpenGL 1.1 < 3.3", exit 5 (d3dgpu + Lab); missing DLL exit 5; incompatible DLL exit 5 ("API mismatch"); base Lab without DLL exit 5 |
| artifacts | A `BlueberryDirectorLab-A-win64-phase01r-b-e765cad.zip` 6931524450011f5c67bf76dadcdcffcde3aa3452f35a7555f8375eab0ba60fa2 · B `BlueberryDirectorGPU-R3D-B-win64-phase01r-b-e765cad.zip` f254ff40ce91d5714e6784515441d575145b500093947a938959fa0a7af4a2f2 · C `BlueberryDirectorPacks-C-phase01r-b-e765cad.zip` 468c94b6ff1aa31a6ee523712ef5b635be4dc1a16a663c565091e780aab421fe · D `D-evidence-windows-cpu`, `D-evidence-windows-gpu` |

Commits after `e765cad` change only `docs/phase01r/agent-b/` (no executable source, no workflow), so the artifacts correspond to the final source.

## 4. Exact next action

Owner: run WINDOWS_VALIDATION_GUIDE.md §0 on physical hardware (integrated and discrete GPU if available) and return `gpu_diagnostics*` folders.
Engineering: none in this pass. Do not start another renderer/asset optimisation cycle before the owner's hardware results.
