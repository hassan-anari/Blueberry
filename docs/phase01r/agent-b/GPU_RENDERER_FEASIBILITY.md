# GPU Renderer Feasibility (Phase 01R-B)

**Result: feasible as an optional, safely isolated backend; not justified as the default on current evidence.**
Evidence: Windows CI run 47685970156 @ `e765cad` (both jobs GATE PASS).

| Question | Answer | Evidence |
|---|---|---|
| Can an open-source GPU renderer be added without touching Core or the Director v2 ABI? | yes — `bb3d_gpu_r3d.dll`, one exported symbol, loaded on demand; Director v2 table unchanged, additive ext table | CUI_GRAPHICS_INTEGRATION.md |
| Does it build reproducibly for Windows x64? | yes — pinned R3D v0.11.0 + raylib c1ab645, MinGW UCRT, 4,002,006 B, system DLLs only | gpu job build, `dll_dependencies.txt` |
| Does it render the owner scenes correctly (framing parity)? | yes on Mesa llvmpipe 4.6: 3 rooms × persp/iso/9:16, flat + materials | `views_*`, sheets |
| Is it safe where OpenGL is unsupported? | yes — WGL precheck before R3D: GDI Generic GL 1.1 refused ("OpenGL 1.1 < 3.3"), exit 5, Lab stays on CPU | `fallback_system_gl.txt`, `lab_fallback_system_gl/` |
| Was it safe before this pass? | **no** — the old probe crashed (exit 139) and CI reported green via an unconditional `exit 0`; the committed DLL did not even compile on Windows | RENDERER_REFINEMENT_HANDOFF.md §1 |
| Is it faster? | **unknown on hardware.** On CI software GL it is slower than the CPU renderer (Home Office 1280×720: R3D 124.8 ms vs CPU 57.8 ms median) — software GL is not hardware evidence | UPDATED_PERFORMANCE_REPORT.md |
| Is it visibly better? | not decisively; materials give most of the gain | VISUAL_QUALITY_COMPARISON.md |
| Requirements on the user's PC | OpenGL 3.3 + `GL_ARB_texture_cube_map_array` (or GL ≥ 4.0) | precheck |

Open (owner): physical integrated + discrete GPU runs (`gpu_diagnostics.cmd`), 30 FPS target, driver robustness, visual verdict.
