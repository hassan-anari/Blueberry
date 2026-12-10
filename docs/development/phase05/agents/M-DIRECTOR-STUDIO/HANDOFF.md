# PH05-DS-I01 — Director Studio product implementation — handoff

| Field | Value |
|---|---|
| Task | PH05-DS-I01: Director Studio in the real Blueberry desktop application (DS-01..DS-08 of `DIRECTOR_STUDIO_TRACKING.md`) |
| Baseline (frozen input) | `1b9270d0e1011bf7f86df5ca2b210d786cdddd20` (= `phase03/integration` = `integration/director-cpu-int01`, PR #84 merge) |
| Accepted inputs | PR #49, PR #84, PR #54 (run 48581801588), CONTRACT_DELTA §9 |
| Branch / PR | `phase05/director-studio` → Draft PR #86 into `phase03/integration` (**no merge, no activation, no signing, no deployment**) |
| Accepted 0.6.0 artifact | archive `1dde7de8…0d9a`, manifest `060b8ea6…8d27`, DLL `0ba9d9e3…233f` — untouched, never rebuilt or re-signed |
| Last verified remote SHA | recorded in the PR #86 comment / owner handover message (a commit cannot embed its own SHA) |
| **Status** | **STOPPED BY OWNER (handover). NOT READY-FOR-DIRECTOR-STUDIO-I01-ACCEPTANCE.** All work is committed; no Windows CI has run; every commit is `[skip ci]` / unverified on Windows. |

## Uncommitted-work status
None. Every local change (including `engines/director/studio/tests/ds_studio_ui.c`, `bb_ds_pending()`, the BB_UI_SELFTEST
frame-wait for Studio captures in `src/ui/bb_shell.c`) is in the final handover commit. Failing tests are preserved as they
are (not weakened, not skipped). Local build directories and the locally produced canonical packages (`canon7/`) were
scratch only and are NOT in the repository (they are reproducible with the commands below).

## What exists (by DS item)
| DS | State | Where |
|---|---|---|
| DS-01 candidate | Implemented in isolated engineering config; baseline isolation proven locally (A000 3/3) | `contracts/proposals/director_view_v1/bbf_director_view_v1.h`; `src/packages/pkg_engine.c` `ENG_CANDIDATES` (only under `BBF_ENG_DIRECTOR_VIEW`); `engines/director/studio/eng_config.cmake`; root option `BB_ENG_DIRECTOR_STUDIO` (default OFF). `ADMISSION.md` NOT written. |
| DS-02 0.7.0 | Implemented; produced locally only (linux-arm64, not a canonical identity). Windows canonical 0.7.0 NOT produced, no digests recorded | `engines/director/CMakeLists.txt` `DIR_ADVERTISE_VIEW` (refused for version ≤ 0.6.0); `dir_engine.c` query/descriptor/manifest; `tools/director/package.py` `--task`, capabilities from engine manifest, packs keep task "PH05-M01/M02" |
| DS-03/04/05 | `ds_lifecycle` 37/37 locally (ASCII + Persian/mixed-Unicode roots, byte-identical orbit PNG across roots, X002 byte-identical) — Linux arm64 only | `engines/director/studio/tests/ds_lifecycle.c`, `ds_inject.cmake`, `ds_targets.cmake` |
| DS-04 UI | Studio page + host binding implemented; headless UI suite partially failing (below); real Win32 window part never run | `src/ui/bb_director.{c,h}`, `src/ui/bb_shell_director.c`, `bb_shell.c` / `bb_router.c` / `bb_shell_packages.c` / `bb_shell_priv.h` hooks (all `#ifdef BB_ENG_DIRECTOR_STUDIO`), EN/FA `ds.*` keys (111) in `assets/i18n/{en,fa}.json` |
| DS-06 | Implemented on admitted storage only: domain.v1 `document` entity (`doc_kind` director_scene, schema `blueberry.director_scene.v1`) with exact (rev, sha256) base; verified pins `bbf_pin_add_verified` holder `content`. No migration, no storage policy change | `src/ui/bb_director.c` (`persist`, `doc_head`, `pin_packs`, `bb_ds_save`) |
| DS-07 | Gated (UI note only) | — |
| DS-08 | Assessed, owner-decision document NOT written: the scene contract has no lights → `set_light` session-only; UI labels it ("Lighting: session only", unsaved banner), reopen drops it | `bb_shell_director.c` lighting panel |
| CI | NOT written (no Windows workflow, no artifacts) | — |

### Finding to record (DS-05)
The real host never destroys a module with an open Studio session: `bbf_host_unload` drains and returns `BBF_E_TIMEOUT`
(module stays loaded, session usable); `bbf_host_free` would leave it mapped. The engine's "destroy() closes sessions"
guard is therefore defence in depth the product never reaches. S022 is redefined (host path): refuse → close → unload.
The app closes the session itself (`bb_ds_quiesce` from `bb_ops_quiesce` and `bb_shell_destroy`).

## Test results (local, Linux arm64, headless; NOT Windows)
- `ds_lifecycle engineering` — **37 pass / 0 fail** (ASCII root and `/tmp/dsl u/پوشه‌ها ü ✓/root`).
- `ds_lifecycle baseline` (shared-baseline build) — **3 pass / 0 fail** (A000: 0.7.0 refused, "director_view@1 is not an approved capability").
- `ds_studio_ui` — **partially failing** (last full run before the final edits). PASS: U000–U031, U035, U040, U042, U044–U047,
  U062, U063, U071, U090. **FAIL (preserved):**
  | Case | Observed | Likely cause (not fixed) |
  |---|---|---|
  | U032 move via inspector | x unchanged (2.30) | typing into `cui_number` via click + Ctrl+A + `cui_input_text` + Enter does not change the value, or "X" resolves to another node |
  | U033 shot preview | shot -1, preview 0x0 | name "Camera close" first matches the toolbar segment, not the list item (use nth = 1) |
  | U034 shot FOV | fov 40 | same as U032 (number typing) |
  | U036 / U043 light | lights_edited 0 | "Apply light" is below the visible area of the content scroll; inspector needs its own scroll area or the test must scroll it into view |
  | U041 pins | pins_status -24 (UNAVAILABLE) | the TEST does not call `bbf_pkgreg_bind_storage(packages_root)` (the app does, `bbf_app.c:498`) |
  | U050–U05x variants | viewport 0x0 after second reopen + resize | after reopen the session's viewport render is not re-queued when `want_w/h` is unchanged (`queue_open`/`drop_session_state` should set `q_vp = 1` on open success — it does on OPEN completion; check `bb_ds_viewport` dedupe vs. drop) |
  | U060 / U061 refusal pages | status -4 (FORMAT) instead of NOT_FOUND / VERIFY | injected scene body in the test (scene_id replaced, version/sha edited) makes the scene invalid (likely `revision`/`parent_revision` or duplicate content); pack-state detection itself is correct (pack0 states 2 / 3) |
  | U070 repeated open/close | cycles 1 | follows from the reopen viewport issue / state after U06x |
  Snapshots of that run (local only, not committed): `/tmp/dsu/ev/*.png`.

## Exact reproduction commands (Linux; Windows equivalents use MSYS2 UCRT64 as in phase05-director-adopt.yml)
```
# toolchain: gcc, cmake >= 3.24, ninja, python3; repo at $R = checkout of phase05/director-studio
# 1. engine 0.7.0 with director_view@1 + canonical-format packages (TEST signature test-director-ci)
cmake -S $R/engines/director -B bd7 -G Ninja -DDIR_ENGINE_VERSION=0.7.0 -DDIR_ADVERTISE_VIEW=ON && ninja -C bd7 bb_director dir_describe
bd7/dir_describe em7.json
python3 $R/tools/director/package.py --engine-dll bd7/bb_director.so --engine-entry bb_director.so --platform linux-arm64 \
   --engine-manifest em7.json --packs $R/engines/director/packs --version 0.7.0 --out canon7 --source-sha local \
   --packs-source-sha 0f17e0b3abd540a715f055a57aecc098a82a8bdd --task PH05-DS-I01
#    (Windows: --engine-dll build/bb_director.dll --platform windows-x64; verify packs against PACK_CANONICAL_SUMS — NOT yet verified)
# 2. engineering configuration (candidate admitted, TEST trust) + tests
cmake -S $R -B be -G Ninja -DBB_FETCH_DEPS=ON -DBB_BUILD_TESTS=ON -DBB_WERROR=OFF -DBB_ENG_DIRECTOR_STUDIO=ON \
   -DCMAKE_PROJECT_INCLUDE=$R/engines/director/studio/tests/ds_inject.cmake
ninja -C be blueberry ds_lifecycle ds_studio_ui
be/ds_lifecycle engineering /tmp/dsl/root "$PWD/canon7" /tmp/dsl/out 0.7.0 1.0.1
be/ds_lifecycle engineering "/tmp/dsl u/پوشه‌ها ü ✓/root" "$PWD/canon7" "/tmp/dsl u/خروجی" 0.7.0 1.0.1
be/ds_studio_ui /tmp/dsu/root "$PWD/canon7" /tmp/dsu/ev          # headless; on Windows also runs the Win32 window part
# 3. shared baseline (option OFF): isolation probe
cmake -S $R -B bf -G Ninja -DBB_FETCH_DEPS=ON -DBB_BUILD_TESTS=ON -DBB_WERROR=OFF -DCMAKE_PROJECT_INCLUDE=$R/engines/director/studio/tests/ds_inject.cmake
ninja -C bf ds_lifecycle && bf/ds_lifecycle baseline /tmp/dsb/root "$PWD/canon7" /tmp/dsb/out 0.7.0 1.0.1
# 4. engineering app (runnable): be/stage/Blueberry/blueberry with <exe>/engineering/director/ = canon7 contents
#    (or BB_ENG_DIRECTOR_KIT=<dir>); Director Studio in the sidebar opens DIR-03.
```

## Checkpoints
| CP | Content | Remote SHA | CI |
|---|---|---|---|
| DS-1 | branch + plan + handoff | `45eaf8853e876e5647fcc2aeca995a3cb8f82336` | `[skip ci]` |
| DS-2 | candidate header, engineering pkg row, engine 0.7.0, Studio binding + DIR-03, EN/FA | `afb4b00a7aac5e0428f7c799fdb3177617f3e5fb` | `[skip ci]` |
| DS-3 | ds_lifecycle (37/37 + 3/3 local) | `51de6da7bf5cf484abdba0cbd1c9e1896df567d2` | `[skip ci]` |
| DS-4 | handover: ds_studio_ui (partially failing), bb_ds_pending, self-test frame wait, this handoff | see PR #86 | `[skip ci]` |

## Exact next actions (for the next agent)
1. Fix the `ds_studio_ui` failures listed above (test harness: pkgreg bind, nth match, scrolling/typing; product: inspector scroll area, viewport re-render after reopen; refusal scene construction).
2. Write the Windows workflow (engine 0.7.0 build + canonical packaging + pack identity check; `ds_lifecycle` ASCII + Unicode + compare; baseline probe; `ds_studio_ui` headless + Win32 window; engineering app kit) with separate deliverable and evidence artifacts.
3. Write `contracts/proposals/director_view_v1/ADMISSION.md` and the DS-08 owner-decision record; update `DIRECTOR_STUDIO_TRACKING.md`.
4. Record canonical 0.7.0 Windows digests once produced; then report status.
