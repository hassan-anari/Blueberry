# PRV-R09: integration handoff for the final integrator (D02)

PRV-R09 adds no public ABI and no contract. Everything below is composition-internal. Nothing on R02, R03 or R04
branches was modified, and none of their merges is assumed.

## 1. Data-root binding (done on this branch, keep it at integration)
| Where | What |
|---|---|
| `src/app/bbf_app.c` compose step, right after `open_host(a)` | `bb_prep_publish_roots(a->paths.root)`, under `#ifdef BB_HAVE_PREP`, only when `a->have_paths` |
| `src/app/bbf_app.c` `bbf_app_shutdown`, right after `bbf_ui_free(a->ui)` | `bb_prep_publish_roots(NULL)` |
| `CMakeLists.txt`, after `bbf_app` | `if(TARGET bb_prep)`: link `bb_prep`, define `BB_HAVE_PREP=1` for `bbf_app` |
| `src/ui/bb_shell_models.c` `ensure_open` | `bb_prep_bound_work_root()`. While unbound, the panel reports unavailable; it never resolves a root itself |
| Interface | `src/prep/api/bb_prep.h`: `bb_prep_publish_roots`, `bb_prep_bound_work_root`, `bb_prep_bound_packages_root`. Not in `include/bbf` |

- The integrator may move the publish call, but it must stay after the package manager is opened on the same `bbf_paths`.
  The preparation area (`<data>/cache/prep`) then always sits beside the registry it installs into (`<data>/packages`).
- Evidence: `tests/prep/test_prep_binding.c` covers a custom root, a restart, cleanup, withdrawal at shutdown, a probe
  binding nothing, and the default root.

## 2. R02: package mutation notification
- **Call site:** `src/ui/bb_shell_models.c` `poll_job()`, at the `INTEGRATION (final integrator, R02 PRV-008)` marker,
  after the job is released and before `refresh_list(1)`. Call it once per finished attempt (installed, failed or
  cancelled), as R02's contract asks: `bb_pkg_notify_changed("model-preparation");`
- **Interface (R02, PR #138, `src/ui/bb_services.h`):** `void bb_pkg_notify_changed(const char *origin);`
- The cleanup buttons (`prep.discard`, `prep.remove_tools`) touch only `<data>/cache/prep`, never the registry.
  They need no notification.

## 3. R02: shared Packages UI composition
- **Call site:** `src/ui/bb_shell_packages.c` `bb_view_packages()` calls `bb_models_panel(sh)` after R02's
  `pin_section(sh, svc)`, under `#ifdef BB_HAVE_PREP`.
- The panel is one self-contained section, *Models prepared on this device*, so R02 can place it anywhere in its
  composition. It reads `bb_services_pkg()` / the live context's `pkgmgr`. It runs as one Job Center job
  (`prep.stage.*` stage keys, rendered by `src/ui/bb_shell_jobs.c`). Its strings are the `prep.*` keys in
  `assets/i18n/en.json` and `fa.json`.

## 4. R03: acquisition catalogue
- Preparation never acquires engine, module or runtime packages. It **reports** them:
  - `bbf_prep_list_json()` → `items[].requires_missing`: install first, e.g. `module.asr >=1.0.0` for the ASR packs.
  - `items[].needs_for_use_missing`: `runtime.semantic-ort 1.32.0-bb.2`, `bb.subtitle 1.2.0-eng.1` for FP32 use.
- **Integration point:** where the panel shows `install first: …` (state `blocked`), the integrator links R03's catalogue
  entry for those exact ids and versions. There is no second catalogue, downloader or registry. Preparation installs
  only through `bbf_pkg_import` on the shared manager.

## 5. R04: ASR model picker and Subtitle Optional entrypoints
- Prepared models are ordinary installed packages (`bb.asr.fa.*`, `bb.semantic.shenavasanj-fp32`). R04's pickers already
  read the registry and need no preparation API to use them.
- **Integration point:** when the picker or Subtitle Optional finds the pinned model absent, it should navigate to Packages,
  *Models prepared on this device* (the Packages route). It should not start a preparation itself: the panel holds the
  user's consent dialog and the network grant (`bbf_net_grant_acquire`, released when the job ends).
- To show state in place, use `bbf_prep_list_json()` (state `installed` / `partial` / `available` / `blocked`, with
  `detail`) on a handle opened with `bb_prep_bound_work_root()` and the context's `pkgmgr`. Call `bbf_prep_run`
  only from the panel's job.

## 6. Operating-system preflight (refused before any download)
- **Windows paths** (`src/prep/prep_os.c`):
  - With long paths off, the deepest path must be ≤ 259 characters. The deepest path is the recipe's
    `max_path_chars` (toolchain) or its job files.
  - Two hard limits apply even with long paths on: the interpreter path (≤ 259) and the working folder (≤ 258).
    The preparation folder is therefore ≤ 228 characters.
  - Failure: `BBF_E_INCOMPATIBLE`, with the allowed length and the LongPathsEnabled option.
- **Microsoft runtime:** `toolchains[].system_requirements` requires the Visual C++ Redistributable x64 ≥ 14.44
  (msvcp140, msvcp140_1, vcruntime140_threads in System32). Otherwise `BBF_E_DEPENDENCY`, with
  https://aka.ms/vc14/vc_redist.x64.exe. Nothing is installed or elevated.
