# Evidence — final validation (copied from Windows CI)

Source: GitHub Actions run **47649776805** (workflow `phase01r-b-director-3d`, event `push`, conclusion **success**) on commit
`af4c247f60930f26df3f7f47441d76070f3dd1c7` — https://github.com/hassan-anari/Blueberry/actions/runs/47649776805.
Artifacts of that run: evidence `phase01r-b-evidence-windows` (id 15988345821), package `BlueberryDirectorLab-phase01r-b-win64` (id 15988156181,
zip SHA-256 `a2caf9ea7b67bf4bd95cca25100c38320e5bf50ef044201932f87753e1b9022b`), engines `phase01r-b-optional-engines-win64` (id 15988305827).
Code under `spikes/director_3d/` and the workflow are identical between `af4c247` and the PR head except `spikes/director_3d/package/README.txt`
(text). Re-runs on the later commit `cee2995` (push run 47651686370, workflow_dispatch run 47652632122) were also green with the same test counts; the PR description cites the workflow_dispatch run on the exact head SHA. The earlier `../evidence/` folder is the **before** state
(run 47570979367, renderer of `1bb1044`).

Machine: `windows-2025`, Intel Xeon Platinum 8370C, 2 cores / 4 logical, Microsoft Hyper-V Video (no GPU) — `ci_machine.txt`, `toolchain.txt`.

| Path | What |
|---|---|
| `selftest.txt`, `selftest.json` | 44 self-tests (incl. location layer validation/round trip/import/constraint, quality determinism, GLB normals) — 44/44 PASS |
| `ai_sim.txt` | simulated AI workflow — 11/11 PASS |
| `bench_ci.json/.txt` | headless measurements, 3 built-in scenes + 4 photo rooms, interactive + quality |
| `compare/bench_A_legacy.json/.txt` | the same measurements with the legacy `1bb1044` renderer built in the same job (before/after on one VM) |
| `compare/abcd/` | A/B/C/D per asset: `abcd.json` (tris, timings, normals), `*.txt`, Jolteon scripts (`*.jolt`), `forma_glb_inspect.jsonl`, `blueberry_glb_inspect.jsonl` |
| `lab_bench_ci.json` | Director Lab window: startup, idle CPU, orbit frames, minimized, close/unload |
| `lab_shots_log.txt` | log of the 22 Lab UI screenshots (lab_00–lab_21) (drag test, AI revision, import results, reference panel messages) |
| `locations/` | `validate.txt` (4 plans VALID), `import.txt` (Cabinet Room import), `import_invalid.txt` (17 rejections with messages) |
| `assets/asset_inventory.json` | 52-asset procedural library |
| `glb/inspect.jsonl` | cgltf inspection of the exported scene GLBs |
| `engines/build_summary.json` | Forma / Jolteon / BoneDry pinned commits, cargo exit 0, exe sizes |
| `binary_sizes.txt`, `package_SHA256SUMS.txt`, `stage_listing.txt`, `dll_dependencies.txt`, `validate.txt` | package sizes and checksums, file list, DLL deps |

Images from the same run (public only: synthetic scenes, public-domain room, UI) are in `../screenshots/final_validation/`.
**Not copied (deliberately):** renders and Lab screenshots of the three owner rooms (`lab_13`–`lab_18`, `evidence/locations/owner_*`). They contain no
photo pixels and are in the CI evidence artifact, but the owner rooms are only shown to the owner. No owner photo exists in the repository or in
any artifact (SHA-256 scan: 0 matches).
