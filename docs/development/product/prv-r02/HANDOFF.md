# PRV-R02 — Package Management UI and Registry Refresh — HANDOFF

Branch `remediation/prv-r02-package-manager`, base `90a37f5862730ea2a3fff028adbe0015b795c1c4` (`phase03/integration`),
Draft PR #138. Owns PRV-004, PRV-008 and the central package-management UI portion of PRV-002 (Issue #136, owner scope
7674142840, public-distribution delta 7674350545). Not promoted; not READY.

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
