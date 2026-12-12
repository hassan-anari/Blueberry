# BB-PRODUCT-I01 — Integrated Content Workflow and Navigation Closure (HANDOFF)

Status: **PROMOTED (BB-PRODUCT-INT04, 2026-12-12)**: combined with PR #130 and fast-forwarded onto `phase03/integration`; record `INT04_COMBINED_PROMOTION.md`. Earlier status: engineering candidate on Draft PR #127 (branch `bb-product-i01-integrated-navigation`). Nothing promoted,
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

### 5.1 Findings on the gated heads

On `65a7bc2b` (17 of 18 green, incl. product-i01-integrated Linux + Windows and phase06-subtitle-studio):
- **phase05-director-studio Studio suite FAIL — caused by I01, fixed.** In the standalone (sidebar) mode the first I01
  revision treated the content key it had written into the route as an origin, so a scene opened by the Studio's own
  paths (hidden-view resume, repeated open/close) was closed as "another item's" and a route scene could be reopened
  after a direct close (ds_studio_ui U070, U111-U120, U150). Now only an explicit origin (`?cnt`) scopes Director; a
  route this page wrote is never an open request (`g_open_for`). Local reproduction of the Linux Studio suite on a local
  engineering engine build (not issued): `PASS ds_studio_ui: 168 passed, 0 failed`.

On the first gated head `d7ffd5a6`:

- 15 of 18 runs green (phase03-build, -e2e, -win-e2e, qa-phase03-backend-validation, contracts-v1, server-ci,
  phase03-w01-content, -w03a-calendar, -w05-brand, phase04-agent-ui, -win-agent-e2e, qa-phase04-agent-backend-validation,
  phase06-ma-i01; Linux job of product-i01-integrated, four configurations).
- **Integrated Windows GUI self-test segfault — pre-existing, fixed here.** `bb_shell_run` indexed `selftest_shots[]`
  (NULL with the built-in shot list) in the Media self-test hook. Reproduced on the unmodified #125 head `538d4db2` in the
  integrated configuration (probe run 48845508936, own diagnostic branch `bb-product-i01-probe`, gdb backtrace
  `bb_shell.c:1367`). One-line fix: `st_shot(cap.shot)` (§2, `bb_shell.c`).
- **phase06-subtitle-studio Linux sanitizer job — pre-existing, not I01.** The same three cases (U185b, U186, U187) fail
  identically on #125's own head `3933bb15` (run 48832753661, a workflow-only commit over `538d4db2`); the Windows x64
  Subtitle Studio acceptance job is green on `d7ffd5a6`. Owner: #125 / PH06-MS-INT02.
- #125 advanced from `538d4db2` to `3933bb15` (trigger-only change to `phase03-w05-brand.yml`, the same kind of
  change I01 makes); the forward integration in §1 step 2 resolves that one-line union.

## 6. Open, unchanged

Long-transcript editing (gated), production activation / signing / release / main, PLAN-03, W-5 linked approval,
Publish (Phase 07), DIR-01/02/04/05 (not in the build; Director tabs other than Scene editor stay not implemented),
G-OWNER physical GUI test. (The live-engine product walk is closed by I02, §7.)

## 7. BB-PRODUCT-I02 — QA01-F1 / QA01-R1 closure checkpoint (2026-12-12)

Ticket BB-PRODUCT-I02 over the accepted executable `468e377e` (QA01 verdict ACCEPTED, PR #127 comment 7647490713).
Nothing promoted, merged, issued, signed or activated; no contract, schema, engine, package pin or `65a7bc2b` change.

**QA01-F1 closed** (`src/ui/bb_shell_subtitle.c`, one i18n key `ss.ctx.other_open` EN/FA). With `?cnt=X` the Subtitle
Studio / Export tabs (SUB-02 / SUB-04) never show a project bound to another item, as Director's origin mode:
- the origin is resolved before the route opens anything; a deleted, unknown, other-brand or invalid origin stops the
  page on every tab (context bar only: no project opened, listed or shown);
- a clean, stored project of another item left open is closed (`bb_ss_close`, nothing lost); one with unsaved changes is
  stated (`ss.ctx.other_open`) and not shown, and is kept: never discarded (it is saved or closed from the standalone page);
- a `?cnt` route naming another item's project (restart, Back, link) is refused: the stored project is opened read-only to
  learn its binding and closed at once (`ss.ctx.other_project`); the tabs never put another item's project into a `?cnt`
  route; the header actions (Save, Undo, Export ...) are hidden while it is not shown;
- a file import started from `SUB-01?cnt=X` (it creates its own item) opens on the standalone route, not under X;
- standalone navigation (no `?cnt`) is unchanged by construction (every new branch requires `?cnt`); restart reopens the
  item's own project on `SUB-02/<p>?cnt=X`; *Back to content* unchanged.
Regression: `test_ui_product_nav` **N09** (headless, all four configurations: non-live origins on SUB-02/SUB-04 stop the
page, live and standalone unchanged, restart round trip) and the live cases L06d–L06o below.

**QA01-R1 closed** (`tests/ui/test_ui_product_live.c`, `tests/ui/product_live_targets.cmake`, workflow
`product-i01-integrated.yml` jobs `live-kits` + `windows-x64`). The shipped shell (integrated configuration, headless) on the
real package manager / trust gate / native host / jobs / workspace storage of a Windows x64 runner, with the ACCEPTED
identities installed by each module's own path and recovered by the existing mechanisms (never rebuilt or reissued):
bb.director 0.8.2 + packs 1.0.1 = designated bytes of run 48769611455 (CANON_SUMS verified); bb.subtitle 1.1.0 +
bb.tpl.core 1.0.0 + font.base 1.0.0 = preservation artifact 16431312166 / inner 16424446582 (package, manifest and DLL
digests verified); runtime.ffmpeg-min 8.1.4-bb.4 + module.media 1.1.1 + module.asr 1.1.0 = preservation bundle inner
16423014801 / 16425675775 (`recover_from_bundle.py`). Every case checks stored records:

| Case | Path (ticket B) | Stored evidence checked |
|---|---|---|
| L01 | 1 PLAN-04 -> Director exact UUID | route `cnt` and DIR-03 content key = X; resolver LIVE X; newest item absent |
| L02 | 2 scene creation bound to X | saved `document` (doc_kind director_scene) `data.content_id` = `body.content_id` = X; content items unchanged; scenes of X +1 |
| L03a-c | 3 refusal of another item's scene | `bb_ds_open_scene_of(scene of Y, X)` = VERIFY; route naming it stated, nothing opened; clean Y scene closed under X |
| L04 | 4 Media import into X | registry asset `content_id` = X, `sha256` = the file's; Media record bound to X; content items unchanged |
| L05a-e | 5 deleted / other brand / unknown target | Media import job refused (STATE / FORBIDDEN / NOT_FOUND), nothing registered, no content item; Director creation refused (deleted: FORMAT, the tombstone is no live item; other brand: FORBIDDEN), no scene document |
| L06a-o | 6 Subtitle filtering on persisted projects + F1 | project `data.content_id` per item; SUB-01?cnt lists only that item's projects; F1 clean / dirty / route / Export / non-live / standalone / restart cases; dirty edits saved afterwards (rev +1) |
| L07a-c | 7 Back to the exact origin | Director, Media, Subtitle -> `work/content/<X>` |

### 7.1 Gates on the F1/R1 code head `a81488ce60f31fa3a2cc2281f2fe98a6f11764ab`

| Workflow | Run | Result |
|---|---|---|
| product-i01-integrated (live-kits, Linux 4 configurations + N09, Windows x64 suites + smoke + **test_ui_product_live**) | 48952272207 | success (attempt 1) |
| phase03-w05-brand | 48952272218 | success (attempt 1) |
| contracts-v1 | 48952276458 | success (attempt 1) |
| server-ci | 48952276480 | success (attempt 1) |
| phase03-build | 48952276430 | success (attempt 1) |
| phase03-e2e | 48952276400 | success (attempt 1) |
| phase03-win-e2e | 48952276394 | success (attempt 1) |
| qa-phase03-backend-validation | 48952276428 | success (attempt 1) |

Artifacts of 48952272207: Windows evidence `b0c4476c…` (16606839476), Linux evidence `8b5d7388…` (16607612998), kit
evidence `dbe8090a…` (16607322722), engineering build `blueberry-product-i01-integrated-eng-win64-a81488ce60f3` `e6f8e7ca…`
(16606774700). The first push `8a581771` failed to build (N09 `snap()` arity, fixed in `a81488ce`).
On the records head `ccd8558d` the live run (product-i01-integrated 48954746489, Windows job) reported every case as a
check-run annotation: L00a-c, L01, L02, L03a-c, L04, L05a-e, L06a-o (L06o ran: the deleted origin stops the page), L07a-c
all PASS, with the stored identities of the run (workspace, brands, items, scene, asset and project ids). The L07 evidence
strings there printed the route read before the click (C argument order); the pass condition already checked PLAN-04 of
the exact uuid after it. The final commit only evaluates the click first.
Not re-run here: the ten workflow_dispatch-only gates of the I01 table (phase05-director-studio, phase06-ma-i01,
phase06-subtitle-studio, phase03-cr002-linux, -w01-content, -w03a-calendar, phase04-agent-ui, -m1-r01, -win-agent-e2e,
qa-phase04-agent-backend-validation): dispatch needs the owner's credentials. They run on the forward-integrated head.

### 7.2 Stop rule (ticket C) — lifted

PR #125 was merged into `phase03/integration` (2026-12-12 12:21 +0330); its promoted head is `3e6a2517` (carries
SS-INT-1 and the `65a7bc2b` crash fix adopted verbatim). The stop rule no longer applies; §7.3 records the forward integration.

### 7.3 Forward integration of the promoted #125 baseline `3e6a251760f2e2cc28b5b74516d53533f934c375`

No force push. Merge base `538d4db2`. Overlapping files and resolution:
- `.github/workflows/phase03-w05-brand.yml` — the only textual conflict (both sides appended a branch to the push
  trigger): resolved as the union (`ph06-ms-int02-media-subtitle`, `bb-product-i01-integrated-navigation`).
- `assets/i18n/en.json`, `fa.json` — clean three-way merge (SS-INT-1 keys + `ss.ctx.other_open`); no duplicate or lost key.
- `src/ui/bb_shell.c` — the `65a7bc2b` self-test hunk is identical on both sides: kept once, not duplicated.
- `src/ui/bb_subtitle.c`, `tests/subtitle_studio/ss_studio_ui.c`, `MS_INT02_STATUS.md` — #125 only (SS-INT-1), taken as is.
The GitHub token available to the agent has no Git Data API write, so the merge commit was made by GitHub's
update-branch, which refuses a conflicting merge. Sequence: `7f093917` (prep: the w05-brand trigger line set to the
base's) -> `ebf3a3fc` (real merge commit, parents `7f093917` + `3e6a2517`) -> **`53c81ef3`** (union trigger restored;
combined executable). Tree of `53c81ef3` = I01/I02 tree of `31983349` + #125 changes, verified file by file.

#### Gates on the combined head `53c81ef360d49d1c36fe0a3083e3e0a85775004c`

All runs started automatically by the push/PR events of `53c81ef3`; every job concluded success on attempt 1.

| Workflow | Run | Jobs | Conclusion |
|---|---|---|---|
| product-i01-integrated | 48957002409 | I02 accepted kits; Linux four configurations + N09 + shared suites; Windows x64 integrated (engineering build, navigation suite, smoke, **test_ui_product_live** L00–L07) | success |
| phase03-w05-brand | 48957002395 | W05 Windows x64 release, debug-asserts; Linux ASan+UBSan | success |
| phase03-build | 48957007144 | Windows x64 release, debug-asserts, stubs | success |
| phase03-e2e | 48957007020 | e2e | success |
| phase03-win-e2e | 48957006997 | Windows desktop <-> real backend over TLS | success |
| contracts-v1 | 48957007009 | contracts | success |
| server-ci | 48957006965 | test, compose | success |
| qa-phase03-backend-validation | 48957007036 | qa | success |

F1/R1 on the combined head: N09 passed in all four Linux configurations and on Windows (run 48957002409), and the
live suite `test_ui_product_live` (QA01-R1 paths 1–7 + the F1 cases L06d–L06o, accepted kits installed by the
`live-kits` job) passed in the Windows job; the job fails on any live-case failure (`::error::` step).

**Not yet run on the combined head — workflow_dispatch only; the agent's token cannot dispatch (REST 401), owner
dispatch required:** phase05-director-studio, phase06-ma-i01, phase06-subtitle-studio, phase03-cr002-linux,
phase03-w01-content, phase03-w03a-calendar, phase04-agent-ui, phase04-m1-r01, phase04-win-agent-e2e,
qa-phase04-agent-backend-validation (and a manual run of product-i01-integrated if a dispatch record is wanted; its
push run above already covers the I02 live suite). Dispatch them on `bb-product-i01-integrated-navigation`: the branch
head after this records commit changes only this file relative to `53c81ef3`.

**Verdict: NOT YET READY-FOR-INTEGRATED-PRODUCT-PROMOTION.** Forward integration done, every automatic gate green on
the exact combined head; the verdict becomes READY when the ten dispatch-only gates above are green on it. No
integration failure was found, so no fix iteration was needed.

## Checkpoints

| # | Remote SHA | Content |
|---|---|---|
| 0 | `4421fa89` | plan |
| 1 | `3c97d3ea` | exact content context across the modules (unverified) |
| 2 | `f6d0d5f3` | navigation suite, configuration-aware expectations, CI workflow (unverified) |
| 3 | `ce2ca615` | records |
| 4 | `e2e6e112` | product-i01-integrated on every push |
| 5 | `d7ffd5a6` | w05-brand trigger on this branch; first gated head (§5.1) |
| 6 | `468e377e` | self-test fix + records; accepted executable (QA01 ACCEPTED) |
| 7 | `8a581771` | I02: QA01-F1 Subtitle scoping + N09, QA01-R1 live suite + workflow (build failed: N09 `snap()`) |
| 8 | `a81488ce` | I02: N09 fix + failure annotations; F1/R1 code head, gated (§7.1) |
| 9 | `ccd8558d` | I02 records + live-case annotations (product-i01-integrated 48954746489) |
| 10 | `31983349` | L07 evidence order in test_ui_product_live; F1/R1 gated head (run ids on PR #127) |
| 11 | `7f093917` | I02 forward-integration prep (w05-brand trigger line = base's) |
| 12 | `ebf3a3fc` | merge of promoted `phase03/integration` `3e6a2517` (#125) — parents `7f093917`, `3e6a2517` |
| 13 | `53c81ef3` | w05-brand union trigger; **combined executable**, all automatic gates green (§7.3) |
| 14 | this commit | records (§7.2–7.3) |

## 8. BB-PRODUCT-INT03 / INT04 — forward integration, combined promotion (2026-12-12)

- INT03: genuine merge `527acbac` (parents `76af51da` + promoted `bbbab5af`), records `f04112db`; 14 gates green; four
  package consumers held at the PH09 boundary (PR #127 comment 7651953313).
- INT04 (owner: one combined candidate): merge `f3871634` (parents `f04112db` + PR #130 records `a7d899a8`), consumer
  boundary completion `5969b7ab`, final candidate **`ad3668e6cf8cdb779d94147785da13233af8245b`**; 20 runs green
  (18 product/shared + PH09 access and preserve); 0 restricted bytes in every artifact; then the records commit was
  fast-forwarded onto `phase03/integration` (no force). Details, run ids, custody and the owner acquisition procedure:
  `INT04_COMBINED_PROMOTION.md`.
- The engineering build carries no restricted packages: `blueberry-product-i01-integrated-eng-win64-ad3668e6cf8c`
  (run 48979679518) + `ACQUIRE_PACKAGES.txt`
  (`docs/development/phase09/package-distribution/ACQUIRE_INTEGRATED_ENGINEERING_PACKAGES.txt`).
- Unchanged limits: G-OWNER physical validation, physical screen reader and non-100% DPI not run; no signing,
  activation, release or main merge.

## 9. BB-PRODUCT-INT05 — Native 1.7.0 coordinated integration promoted (2026-12-12/13)

- `phase03/integration` fast-forwarded from `829e4509` to the INT05 records commit over the gated executable
  **`13effd277224b245f7a737d44ebba1bb1cf953ad`** (26/26 workflows head-exact, post-matrix custody audit 636 artifacts,
  0 restricted bytes). Inputs: #119, #121, #123, #129, #128, Native 1.7.0 admission, E-QA pin `530ba8f5`, #120
  Publishing (`1ef3419f`), #132 Semantic (`a88880e7`, bb.2). Record:
  `docs/development/product/bb-product-int05/INT05_COORDINATED_INTEGRATION.md`.
- Navigation: the content page's "Publish" entry now opens SOC-03 on the exact content id and revision; 26 available
  routes in the product configuration.
- Remaining Personal V1 optional-Semantic scope (no shared Resource Admission exists yet):
  `docs/development/product/bb-product-int05/RESOURCE_ADMISSION_HANDOFF.md`.
- Unchanged limits: G-OWNER physical validation, physical screen reader, non-100% DPI, Semantic physical 8 GB RD-A/RD-B
  not run; no signing, activation, release or main merge.
