# BB-PRODUCT-I01 — Integrated Content Workflow and Navigation Closure (HANDOFF)

Status: **engineering candidate on Draft PR #127** (branch `bb-product-i01-integrated-navigation`). Nothing promoted,
issued, signed, activated or merged. PR #125 is not modified.

## 1. Frozen inputs and baseline dependency

| Input | Identity |
|---|---|
| Promoted baseline | `phase03/integration` `3c5b00eab3b6940042c1a04f34f2ec0f534a8bbb` (PH05-DS-INT03, Native 1.6.0 + Director; gated executable `0cb21e06`) |
| Accepted Media/Subtitle candidate | PR #125 head `538d4db202f93c8bc3ba7990f64b0f8cc9cbdac3` (already forward-integrated over `3c5b00ea`) |
| Navigation specification | `docs/design/navigation/NAVIGATION_ROUTING.md` §1 (cross-module links carry `cnt`), §2 Director identity, §3 Subtitle identity, §4 rows PLAN-04, DIR-03, MEDIA-01/02, SUB-01/02/04 |
| Open obligation closed here | Issue #79, W04 O-6: PLAN-04 module entries switch to exact-UUID launch when #86 (Director) / #93 (Subtitle) land |

This branch starts at `538d4db2`. The I01 delta is every commit after it. **Dependency sequence** (existing promotion
records; nothing here advances a baseline):

1. #125 completes its own record (`docs/development/phase06/agents/MA-I01/MS_INT02_STATUS.md` §4) and is promoted to `phase03/integration`.
2. This branch is forward-integrated (merge, no force) onto that promoted head; if #125 is promoted byte-identical to
   `538d4db2`, the I01 delta applies unchanged.
3. The applicable gates (§5) re-run on that exact combined head, then an I01 promotion record is written.

## 2. What changed (I01 delta)

| Area | Change | Files |
|---|---|---|
| Router (existing `bb_router.c`) | Optional `?cnt=<canonical lowercase UUID>` on any screen route = the originating content item. Any other or malformed query matches nothing. `bb_router_navigate_ctx`. Saved/restored with `ui.route`. `drop_scoped` drops `cnt` entries too. `director/<uuid>/scene/:scene` (content key present, scene open) is the one partial route that restores. | `bb_router.c`, `bb_ui_core.h` |
| Exact resolver + context bar | `bb_nav_resolve` reads exactly the id through the Content Domain (`bb_content_get_json`, scoped): LIVE / DELETED (tombstone) / NOT_FOUND (other workspace) / OTHER_SCOPE (other brand = FORBIDDEN) / INVALID / NO_SERVICE / ERROR. Never another item. `bb_nav_context_bar` names the item or why it cannot be used, with *Back to content* (`work/content/<uuid>`) or the Content Board. `bb_nav_go` keeps `?cnt` on in-module navigation. | `bb_nav.h`, `bb_shell_nav.c` |
| Shell | Page crumbs and module tabs keep the route's `?cnt`; sidebar navigation starts clean. Workspace/brand switch: a route carrying `?cnt` falls back to its module root like an entity route. | `bb_shell.c`, `bb_shell_workspace.c` |
| PLAN-04 (closes O-6) | Director / Subtitle Studio / Media entries open their module on THIS UUID when the module is in the build; otherwise the existing "not in this build". A deleted item opens no module. Publish stays Phase 07. | `bb_shell_content.c` |
| Director (DIR-03) | `director/:id/scene/:scene`: `:id` = content key. Entered from an item: that item's scenes only; *New scene* binds to that exact live item (`bb_ds_new_scene_for`; no new content item); a route scene opens only when bound to that item (`bb_ds_open_scene_of`, else stated). A stored open scene becomes the route, so restart reopens it exactly. A scene of another item left open is closed (or, with unsaved edits, stated and not shown). Sidebar entry unchanged. | `bb_director.c/.h`, `bb_shell_director.c` |
| Media (MEDIA-01/02) | `media?cnt=` / `media/<asset>?cnt=`: the library shows exactly that item's assets; import attaches to that item (`bb_ma_import_into`: the job re-reads the item on its own handle and refuses deleted / other brand / unknown; nothing registered). Header *Import* disabled for an unusable item. Transcript handoff opens Subtitle Studio on the processed asset's exact content item. | `bb_media.h`, `bb_media_run.c`, `bb_shell_media.c` |
| Subtitle (SUB-01/02/04) | `subtitles?cnt=`: that item's bound projects only (several are listed, never the first auto-opened); opening/tabs keep `?cnt`; a project not bound to the item is stated. | `bb_shell_subtitle.c` |
| i18n | 19 EN/FA keys `nav.ctx.*`, `cnt.module_item_deleted`, `ds.ctx.*`, `ma.ctx.*`, `ss.ctx.*`. | `assets/i18n/*.json` |

Unchanged: contracts, schemas, server, storage, package manager and trust, engines, Agent lifetime files, accepted
package identities. No new storage or update mechanism, no issuance, no provider path.

Deviation from the routing table, recorded: PLAN-04 *Open Subtitle Studio* lands on the item's bound-project list
(SUB-01?cnt) rather than auto-opening SUB-02, so several bound projects are never resolved by picking one.

## 3. Integrated engineering configuration

`-DBB_ENG_DIRECTOR_STUDIO=ON -DBB_ENG_MEDIA_WORKFLOW=ON -DBB_ENG_SUBTITLE_STUDIO=ON` (TEST trust; existing accepted
package identities installed through each module's own engineering-kit action; never a release). Director's sources
carry pre-existing GCC `-Wformat-nonliteral` / `-Wmisleading-indentation` warnings, so configurations with Director build
with `BB_WERROR=OFF` as Director's own CI does; the I01 sources are checked warning-free in CI.

## 4. Verification (local, Debian 13 / GCC 14, headless)

| Suite | Integrated config | Default config |
|---|---|---|
| `test_ui_product_nav` (new, N01–N08, real storage) | PASS (director=1 media=1 subtitle=1) | PASS (all entries "not in this build") |
| `test_ui_router`, `test_ui_i18n`, `test_ui_content`, `test_ui_plan_w04`, `test_ui_workspace`, `test_ui_shell` | PASS | PASS (router, i18n, content, plan_w04) |
| Full ctest (175) | all PASS except the 5 production-trust suites, which refuse a TEST-trust build by construction (excluded the same way by phase06-ma-i01) | -Werror build clean |

`test_ui_product_nav` covers: exact-UUID entries vs a newer item; *Back to content* from each module; deleted item;
other-brand item; unknown UUID; malformed / foreign query refused; restart recovery of Director (with and without a
scene), Media and Subtitle routes; brand switch drops scoped history and states the old item as another brand's.
Engine-backed paths (scene creation bound to an item, import into an item, project filtering with live projects)
compile and are reached through the same code, but are **NOT RUN** against live engines here: that needs the accepted
kits on Windows and belongs to the module workflows (not repeated).

## 5. CI

Workflow `.github/workflows/product-i01-integrated.yml` (push on this branch): Linux four configurations + Windows x64
integrated build, navigation/Planning suites, smoke, separate engineering-build and evidence artifacts. The PR to
`phase03/integration` runs phase03-build, phase03-e2e, phase03-win-e2e and qa-phase03-backend-validation. Run ids and
outcomes are recorded on PR #127.

## 6. Open, unchanged

Long-transcript editing (gated), production activation / signing / release / main, PLAN-03, W-5 linked approval,
Publish (Phase 07), DIR-01/02/04/05 (not in the build; Director tabs other than Scene editor stay not implemented),
G-OWNER physical GUI test, live-engine product walk of the integrated build.

## Checkpoints

| # | Remote SHA | Content |
|---|---|---|
| 0 | `4421fa89` | plan |
| 1 | `3c97d3ea` | exact content context across the modules (unverified) |
| 2 | `f6d0d5f3` | navigation suite, configuration-aware expectations, CI workflow (unverified) |
| 3 | this commit | records; CI runs on it |
