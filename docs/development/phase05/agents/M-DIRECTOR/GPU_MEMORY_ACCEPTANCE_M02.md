# PH05-M02 F4 — GPU memory acceptance criterion (FROZEN before the experiments)

Status: **frozen**. Committed before any PH05-M02 GPU memory experiment ran. It is never relaxed after a series has been
seen; any later edit of this file is visible in git history and invalidates the verdict it would serve. Experiments,
numbers and the verdict are recorded in `REMEDIATION_M02.md` (§F4), never here.

Basis: the independent QA rule (PR #54, `qa/phase05/director/tools/qa_gpu_mem.py`, REVIEW.md §6), adopted unchanged and
applied to more cycles, more metrics and to negative controls. Implementation: `tools/director/gpu_mem_rule.py`
(a port of the QA rule; the windowing, thresholds and warm-up below are the only parameters).

## Measured series
Each experiment runs in a fresh process on the CI Windows runner with the pinned Mesa llvmpipe 26.3.1 (software GL), using
the EXACT `bb3d_gpu_r3d.dll` of the `bb.director.gpu.r3d` package built in the same workflow run (SHA-256 recorded).
After every iteration the harness records: committed private bytes (`PrivateUsage`), working set, threads, handles,
GDI objects, USER objects, loaded-module count, and whether `opengl32.dll` / the backend DLL are mapped.

| Experiment | What one iteration is | Role |
|---|---|---|
| `switch` | product path: `dir_gpu_open` (load DLL, GL thread, precheck, create) → 2 viewport + 2 shot frames → `dir_gpu_close` → one CPU frame | **acceptance series** |
| `raw` | backend `create → render → destroy` on the calling thread, DLL loaded once | control: R3D/raylib per-create ownership without the engine's DLL / thread lifecycle |
| `precheck` | backend `precheck` only (WGL context create/destroy on Mesa, no raylib / R3D) | negative control: driver-attributable churn |
| `cpu` | the `switch` loop with no backend installed (refused at open → CPU frame) | negative control: engine-side CPU path |
| diagnostic variants (`switch_pinned`, `raw_threads`) | as `switch` with the DLL kept mapped by the harness / as `raw` with one fresh thread per iteration | attribution only; never an acceptance series |

## Rule (per metric: private bytes AND working set)
1. The first 2 iterations are warm-up and excluded.
2. The remaining series is cut into consecutive windows of 25 iterations (a trailing partial window is ignored).
3. Per window: minimum (floor envelope) and maximum (plateau envelope).
4. **CONTINUED GROWTH** if either envelope rises by **≥ 8 MB from the first to the last window AND** its least-squares
   slope across windows is **≥ 2 MB per 100 iterations**.
5. Settled memory: after the last close the harness sleeps 2 s; settled private bytes must be ≤ the first window's
   maximum + 8 MB.
6. OS resources: at the end versus after warm-up — threads +0, handles ≤ +8, GDI +0, USER +0, loaded modules +0; after
   the last close `opengl32.dll` and the backend DLL are not mapped (product path).

## Acceptance (product path)
GPU memory acceptance is **GO** only if the `switch` series with **≥ 500 iterations** satisfies rules 4 (private bytes and
working set: no continued growth), 5 and 6, AND the same holds for its first 150 iterations (the QA length). Anything else
is **NO-GO**, whatever the controls show. Controls explain, they never excuse: a growing `switch` series stays NO-GO even
if the precheck control grows too. If accumulation on Windows software GL cannot be excluded by this rule, the optional
GPU path stays disabled for product activation and CPU-only remains the accepted renderer. A physical-GPU / owner-hardware
run is a separate gate (TB-012) and is not claimed here.

## Scope limits (fixed in advance)
No R3D replacement, no renderer redesign, no open-ended Mesa investigation. Inspection is limited to per-create /
per-destroy ownership in `bb3d_gpu_r3d.c`, `dir_gpu.c` and the R3D v0.11.0 / raylib init–close pairs they call; a defect
is fixed only if it is reproduced by the series above.
