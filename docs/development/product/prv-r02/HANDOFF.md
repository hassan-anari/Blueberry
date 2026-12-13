# PRV-R02 — Package Management UI and Registry Refresh — HANDOFF

Branch `remediation/prv-r02-package-manager`, base `90a37f5862730ea2a3fff028adbe0015b795c1c4` (`phase03/integration`),
Draft PR #138. Owns PRV-004, PRV-008 and the central package-management UI portion of PRV-002 (Issue #136, owner scope
7674142840, public-distribution delta 7674350545). Not promoted. D01 status below; the checkpoint 3 section is history.

## PRV-R02-D01 — READY-FOR-INTEGRATION (not promoted, not merged)

**Executable source `dc3d7be3a6f353209458837a9900908a212e8da8`** (records commit on top, `[skip ci]`, docs only).
CI `prv-r02-packages` run **49174633004**: all jobs green.
- **Windows x64** (windows-2025, locked MSYS2 UCRT64 gcc 16.2.0): integrated engineering configuration (Director + Media +
  Subtitle, TEST trust), with the native Win32 pickers compiled in (56 `BB_UI_WIN32` compile lines). Results:
  `test_pkg_import_plan` and `test_ui_pkg_import` PASS 2/2, `ctest -L ui` PASS 66/66. Staged `blueberry.exe` SHA-256
  `5f7487bba6f5cb015dac62d6c0a8f25f860b43375f0cd46919a1b50b47f59c49` (build_id `bddf73bfeaf6285a3`) equals the
  installed copy. Installer zip SHA-256 `e3d1c5afe8224a301138f7fd090a9f6f2a474630a5851c562ffab498bcb44735`.
  Evidence artifact 16702490845.
- **Installed application** (clean per-user profile → `blueberry-setup.exe install` → the nine accepted identities
  recovered into job temp only → the installed `blueberry.exe` driven from outside through UI Automation,
  `tests/ui/installed/prv_r02_installed_probe.ps1`): **U01–U15 PASS, 0 FAIL**. Covered: sections and no second
  catalogue, native folder picker (open/cancel), native file picker (module.media manifest), plan-time dependency
  refusal (module.media without runtime.ffmpeg-min: *Missing dependency*, Import disabled), nine identities planned and
  imported in one job with every row shown in the same session, remove confirmation with Keep, registry refusal of
  `runtime.ffmpeg-min` removal ("required by: module.media@1.1.1"), five confirmed removals refreshing in session,
  cancellation ("Cancelled. Imported before cancelling: 2", exactly 2 rows back), retry to nine, restart persistence.
  UIA dumps and screenshots per step are in the evidence artifact.
- **MSVC** 19.52.37029 x64 (`cl /O2 /std:c11 /W3 /WX`): `bb_services.c` and `bb_pkg_import.c` compile clean. Disassembly
  shows `bb_pkg_notify_changed: lock inc qword ptr [g_reg_rev]` and
  `bb_pkg_registry_revision: lock cmpxchg qword ptr [g_reg_rev],rcx`. Evidence artifact 16701498108.
- Restricted boundary: PASS (no package bytes in artifacts; workflow trust check PASS).

Defects found and fixed in D01 (none had been compiled or run on Windows before):
1. Native pickers did not compile on Windows (`cui_file_dialog_opts` without `<cui/cui_app.h>`).
2. Import actions were truncated at 1024 px.
3. Installed rows overflowed a 1024 px window (actions now wrap below 1280 px).
4. A refused removal used a sentence saying something was missing (it now says other installed packages need it).
5. `test_ui_pkg_import` depended on another suite having created the evidence folder.
6. A `-Wformat-truncation` warning in the planner.

**Composition (R02 owns SET-02):** R03 `bb_prov_card` (`BB_HAVE_PROVISION`) → R02 *Add packages from a folder* → R02
*Installed packages* → pins → R09 `bb_models_panel` (`BB_HAVE_PREP`, R09's placement). `bb_prov_ui_quiesce` is joined in
`bb_ops_quiesce`. No other section downloads or installs.

**One catalogue, one acquisition path:** R02's *Available packages* panel (cached catalogue → OV-05 → `bbf_pkg_install`)
is removed, together with `OP_CATALOG`, `catalog_json` and `bb_cat_rows`. R03's card is the only catalogue and download
path. Accepted pinned identities found by R02's folder planner import through R03's `bb_prov_plan` + `bb_prov_run`
(exact pins, signer, rollback; package-manager serialised) when the build has the service. Other packages still go
through `bbf_pkg_import`.

**Interface:** `bb_pkg_notify_changed(origin)` / `bb_pkg_registry_revision()`. `bb_ops_refresh_list()` (R03's name) =
`bb_pkg_notify_changed("provision")`.
- R03 adopted the card hook and `bb_ops_refresh_list` (#142, comment 7677924563).
- Asks posted to R03, R04 and R09 (#142 7677719315 / 7682008067, #143 7677719685, #140 7677719994 / 7682007756):
  - R03: drop its `bb_shell_packages.c` / `bb_shell_priv.h` hunks; keep or remove the card's folder entry; confirm
    `job_fn` package-manager serialisation.
  - R04: force `bb_media_caps_get` on a revision change.
  - R09: notify after prep and drop its `bb_shell_packages.c` hunk.
- **R04 and R09 have not acknowledged yet.**

Local integration check (Linux; not CI): R02 `dc3d7be` + R03 `1cfcfa0d` + R09 `b24e4847` + R04 `ba802e76`.
- Conflicts were only the i18n tails and the R03/R09 hunks in `bb_shell_packages.c`, resolved by taking R02's. With
  R09's hunk kept, the models panel was drawn twice.
- Builds with `-Werror`. test_prov, test_prov_updater, test_prov_fetch, test_ui_pkg_import, test_pkg_import_plan and
  test_ui_i18n pass.

**Not verified here (integration-time):**
- The pinned-service import path on Windows: R03 is not in this branch, so it is compiled out.
- Media and Subtitle capability state after a mutation in the installed app. Media's refresh is R04's
  `bb_media_caps_get` (requested). Director/Subtitle kit re-resolution on revision change is in R02's
  `bb_director.c` / `bb_subtitle.c`, but the probe doesn't open those pages.

Owner procedure: `docs/development/product/prv-r02/OWNER_PROCEDURE.md`. INT06 §2 points to it.

## Status (checkpoint 3, `5b6dfb282c6b52f24a1fee6e22fea88599cf8dba`)

| Finding | Disposition | Evidence (local Linux; Windows NOT RUN) |
|---|---|---|
| PRV-004 no import UI | fixed in source, Windows unverified | `test_ui_pkg_import` (accessible-control driven, real pm, real signed fixture packages): TEST-trust config 110/0, default production-trust config 56/0; `test_pkg_import_plan` 80/0 |
| PRV-008 stale list after kit install | root cause reproduced + fixed in source | probe section "external kit install": `bbf_pkg_import` on a module path (what Director/Subtitle kits do) leaves the finished list snapshot stale (1 row); `bb_pkg_notify_changed("director-kit")` re-reads it (2 rows). Kits now notify on completion |
| PRV-002 central lifecycle UI | partial | installed/active/in-use badges, deps, Verify, rollback, Remove (confirm, registry refusal reason); Available from the shared cached catalogue -> OV-05. Catalogue fetch/publication = R03 |

Root cause PRV-008: `bb_ops_poll` invalidated the list only on `bbf_ui_context.generation` change; kit installs
(`bb_director.c` / `bb_subtitle.c` `install_kit` -> `bbf_pkg_import` on their own job) never changed it, so the DONE
list stayed until restart. Install is not engine load: the fix only re-reads registry projections.

## Shared interface proposed to R01 / R03 / R04 (src/ui/bb_services.h)
`void bb_pkg_notify_changed(const char *origin)` after any registry mutation attempt ends (success, failure, cancel);
`uint64_t bb_pkg_registry_revision(void)` lock-free counter consumers compare once per frame; re-read only on change.
Not yet acknowledged by R01/R03/R04.

## Files
- `src/ui/bb_pkg_import.{h,c}` planner (pre-flight only; trusts nothing; pinned engineering keys table).
- `src/ui/bb_shell_packages.c` import panel, lifecycle, available panel, revision handling.
- `src/ui/bb_services.{h,c}` lifecycle service members, catalogue rows, notification counter; stub in `bb_shell_stub.c`.
- `src/ui/bb_director.c`, `bb_subtitle.c`, `bb_semantic_opt.c` notify + re-resolve on revision change.
- `assets/i18n/{en,fa}.json` 67 keys each. Tests: `tests/ui/test_pkg_import_plan.c`, `tests/ui/test_ui_pkg_import.c`.

## Not done / next
1. Windows CI build + run (Win32 folder/file dialogs, `_InterlockedIncrement64`) — never compiled on Windows.
2. Installed-build UIA probe with the six kit packages + Media/FFmpeg/ASR imports (restricted packages; Windows job).
3. Owner procedure correction (INT06 §2 -> Packages > Add packages from a folder > `<dest>\engineering` > Check > Import).
4. Coordinate catalogue refresh/fetch with R03 (`catalog_json` reads the cache only), model prep with R09.
5. Local default config `ctest -L ui` (55 tests): 53 passed under -j8; test_ui_ux03 / test_ui_overlay timed out (300 s) under load and PASS re-run serially (79.7 s / 172.6 s). Neither touches SET-02.
