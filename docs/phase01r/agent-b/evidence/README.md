# Evidence — copied from Windows CI

Source: GitHub Actions run **47570979367** (workflow `phase01r-b-director-3d`, event `push`, conclusion **success**)
on commit `27f72214819fcb5d4f2f96ba79f450a57e5a40fc` — https://github.com/hassan-anari/Blueberry/actions/runs/47570979367
Artifact `phase01r-b-evidence-windows` (id 15954651576). The code under `spikes/director_3d/` and the workflow are byte-identical between that
commit and the head of the Draft PR (later commits only add documents and this evidence), so these files describe the code under review.
The final re-run on the PR head is listed in the PR description.

Machine (`ci_machine.txt`): GitHub-hosted `windows-2025`, AMD EPYC 7763, 2 cores / 4 logical processors, *Microsoft Hyper-V Video* (no GPU),
toolchain `gcc 16.2.0 (MSYS2 UCRT64)`, Release, C99 (`toolchain.txt`); engines built with `rustc 1.100.1` (`engines/rust_version.txt`).

| Path | What it is |
|---|---|
| `selftest.txt`, `selftest/selftest.json` | 31 headless self-tests (validation, round trips, determinism, malformed input, limits, cancellation, DLL load/unload) |
| `selftest/roundtrip_*.json` | scene → canonical JSON → reload outputs |
| `ai_sim.txt`, `ai/` | simulated-AI workflow (11 tests), r1/r2 storyboard sheets + manifests, revised scene `cafe-product-01_r2.json` |
| `bench_ci.json/.txt` | headless measurements (load, generation, preview/viewport frame times, exports, RSS, DLL) |
| `lab_bench_ci.json` | interactive-window measurements (startup, 10 s idle CPU, orbit frames, minimized, close/unload) |
| `binary_sizes.txt`, `stage_listing.txt`, `package_SHA256SUMS.txt`, `dll_dependencies.txt` | package sizes, file list, SHA-256 of every packaged file, non-system DLL deps (none) |
| `validate.txt` | `d3dtool validate` of the three built-in scenes |
| `renders/` | perspective / top / isometric overviews of each scene + a 16:9 shot frame |
| `storyboards/` | storyboard sheets + manifests (pixel hashes, camera pose per frame) for the three scenes |
| `glb/inspect.jsonl` | cgltf inspection of the exported GLBs (the GLB files themselves are in the CI artifact) |
| `assets/` | procedural asset inventory (`asset_inventory.json`) and a contact sheet of all 27 assets |
| `engines/` | Forma / Jolteon / BoneDry build summary, `--help` outputs, per-scene adapter inputs (`scene.forma`, `*.jolt`, `actor.bd`), stdout, interop JSON, and PNGs for the cafe scene |

UI screenshots of the Director Lab from the same run are in `../screenshots/` (13 PNG + `lab_shots_log.txt`).
