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
| Current milestone | **F1 — continuation checkpoint** (see §2) |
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

## 2. Plan of this pass (assignment §20 order)

| # | Step | Status |
|---|---|---|
| F1 | Verify remote, update this handoff, push | **DONE** (this commit) |
| F2 | Fix A (materials-test + `--packs-file`), Fix B (two persistent targets + recreation counters), Fix C (Lab GPU presenter drag test) — reconstructed (previous sandbox not accessible) | TODO |
| F3 | Correct CI: real exit codes, rebuild gpu job around the DLL + `d3dgpu`, unsupported-GL / missing-DLL / incompatible-DLL fallback as required gates | TODO |
| F4 | Full Windows acceptance run (both jobs) | TODO |
| F5 | Fix failures found by F4 | TODO |
| F6 | Post-build pack installation test (hashes unchanged) | TODO |
| F7 | Lifecycle + performance measurements | TODO |
| F8 | Artifacts A (Lab) / B (GPU backend) / C (packs) / D (evidence) | TODO |
| F9 | Reports + PR #6 body | TODO |

## 3. Commands

```
cmake -S spikes/director_3d -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
build/stage/BlueberryDirectorLab/d3dtool.exe selftest scenes fixtures <out> director_3d.dll
```

## 4. Exact next action

F2: implement the three fixes in `tools/d3dtool.c` (materials-test), `gpu/r3d/bb3d_gpu_r3d.c` (targets), `apps/director_lab.c` (drag test), push with `[skip ci]`.
