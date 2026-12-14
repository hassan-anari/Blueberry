# PRV-INT01 — Final product remediation integration and installed delivery (HANDOFF)

Issue #136, PM allocation comment 7682453887. Branch `integration/prv-int01-final`, Draft PR #147 → `phase03/integration`.
**Not promoted, not merged.** Engineering build, TEST trust; not a release, not production signed.

## 1. Frozen inputs and provenance
Frozen base `90a37f5862730ea2a3fff028adbe0015b795c1c4` (promoted `phase03/integration`, INT06 records). Every candidate is
merged at its exact frozen head with a `--no-ff` merge commit whose message names the head (first-parent history):

| Workstream | PR | Exact head | Merge commit |
|---|---|---|---|
| R01 startup recovery + workspace context | #137 | `6777a58390c488d2d10a4364dbed7b604825f02a` | `f9f17e09` |
| R02 package manager (SET-02 owner) | #138 | `876f09d6fdb45d3ec46e2fa67ec341839762bbbc` | `b18b8b14` |
| R03 provisioning (pinned service) | #142 | `1cfcfa0d77065a098d65cf8dc60068667894de60` | `eabf0211` |
| R04 Media / Subtitle | #143 | `ba802e760cfc04aef9d3b3b62ebd6745373cca5e` | `cc21ab8b` |
| R05 Brand dates | #139 | `2015c4062c69baa0a137ff8c7beec0bef4c66d16` | `f7da8165` |
| R06 Content | #145 | `91d06cb1237c65bdeeb10f8af7ff5948c3ba6076` | `2e04c9b5` |
| R07 Overview / Calendar | #141 | `84c49394c077c283a2852e45e3bc8ed46ac3048d` | `95edbc9d` |
| R08 Director resources | #144 | `09ad80429928c79e1fa546eb7121afdf33723ff0` | `3ab63373` |
| R09 model preparation | #140 | `b24e4847ebb3a36daf3f36f5d543c6807cadf0a8` | `14d4c712` |
| V2 documentation | #146 | `3027effa31df8deb1dd9525b13f2fc7992da451a` | `7c71990d` |

Integration commits after the merges: `6ce504a0` (duplicate prototype), `981608f5` (cross-module integration, F fix,
version, workflow, tests), `1f1fae0d` (Linux format-truncation, workflow pipefail, docs drafts) and the records commits
listed in §5. Source branches and every historical artifact are untouched.

## 2. Conflict resolution (deliberate, hunk by hunk; no whole-file side taken)
- `assets/i18n/en.json`, `fa.json` (R02, R03, R04, R05, R06, R07, R09 tails): three-way key merge (base/ours/theirs, both
  sides' new keys kept, no key with two different values — the tool refuses such a key), one-space JSON layout unchanged;
  EN and FA have identical key sets (CI-checked).
- `src/ui/CMakeLists.txt`: `bb_ui_core` keeps `bb_startup.c` (R01) and `bb_date_input.c` (R05); `bb_ui` source list is
  the union (R01 `bb_shell_startup.c`, R02 `bb_pkg_import.c`, R05 `bb_shell_date.c`, R07 `bb_overview.c`), order kept.
- `src/ui/bb_shell_packages.c` (R02 × R03, R02 × R09): R02's composition hunks taken (R02 had already adopted R03's card,
  the `bb_ops_refresh_list` hook and R09's placement); R03's non-conflicting quiescence join (`bb_prov_ui_quiesce`)
  auto-merged and kept; R09's second `bb_models_panel` call/prototype dropped (it drew the panel twice).
- `src/ui/bb_shell_priv.h` (R02 × R07): R07's Overview test accessors plus R02's `bb_view_packages` /
  `bb_ops_refresh_list` declarations; one `bb_view_packages` declaration.
- `src/ui/bb_shell_views.c` (R03 × R07): both kept in order — R03's first-use offer, then R07's live Overview model.
- `src/app/bbf_app.c` (R01 × R09): both includes; R09's data-root publication stays right after `open_host` (after the
  package manager is opened on the same `bbf_paths`), then R01's startup gate; R09's withdrawal at shutdown kept.
- Auto-merged shared files reviewed: CMake root, `tests/ui/CMakeLists.txt`, `bb_shell.c`, `bb_director.c`, `bb_subtitle.c`,
  `bb_semantic_opt.c`, `bb_shell_views.c`.

## 3. Cross-module integration (Issue #136 B–F)
- **B one package manager.** SET-02 = R03 *Get packages* → R02 *Add packages from a folder* → *Installed packages* → pins →
  R09 *Models prepared on this device* (CI-asserted order, one card, one Models section: `test_ui_int01`). Redundant path
  removed: R03's card had its own folder field + install buttons; its *Install from a folder* (card and first-use offer)
  now opens R02's import section, whose accepted pinned identities are imported by R03's service
  (`import_pinned` = `bb_prov_plan` + `bb_prov_run`: exact pins, signer, rollback). `test_ui_provision` P03–P08 drive that
  one path (tamper refusal, dependency closure, deep verify, card Ready). Kept deliberately: the Semantic Optional card's
  digest-pinned engine/runtime folder install (R02's planner does not carry those engineering keys; accepted INT06 path),
  and the Director/Subtitle kit actions (accepted; they notify). Quiescence: `bb_ops_quiesce` (handle replacement) and
  `bb_ops_cancel_all` (shell destroy) now join R03 provisioning, R09 preparation (`bb_models_quiesce`: cancel, join,
  notify, close the preparation handle) and the Semantic install job, besides R02's ops and the Studio jobs. Package
  calls stay serialised by the UI serialiser and D's per-manager owner lock (unchanged).
- **C notifications.** R09 `poll_job` notifies `model-preparation` once per ended attempt (installed, refused, failed,
  cancelled, partial); R03 jobs notify through `bb_ops_refresh_list` = `bb_pkg_notify_changed("provision")`; R04 Media
  capability rows (and the Media page's own dependency rows) re-read when `bb_pkg_registry_revision()` changes (one 64-bit
  load per frame, 5 s backstop kept); Director/Subtitle/Semantic already re-resolve on revision (R02). No engine is loaded
  by any of this; installed/active/loaded stay distinct.
- **D preparation.** Bound root and private interface unchanged (`bb_prep_publish_roots` after the package manager is
  opened, withdrawn at shutdown). The ASR picker's *Prepare* (was *Install* → OV-05) and the Subtitle Optional card's
  *Prepare the model on this device* open SET-02 with the Models section scrolled into view (navigation only; no job, no
  network grant — CI-asserted). A *blocked* row whose `requires_missing` id is in the accepted set offers **Get <id>**
  (R03 download of that exact id; refused truthfully while held) and **Add from a folder** (R02). No second downloader,
  registry or service; VC++ ≥ 14.44 prerequisite, path limits, isolated environment, resource checks unchanged.
- **E** preserved as merged (R01, R05, R06, R07, R08, R04); `BB_CONTENT_DELETE_ADMITTED` stays 0 (CI-checked).
- **F** `tests/prep/CMakeLists.txt` chooses the fixture interpreter deterministically: `BB_PREP_FIXTURE_PYTHON` → on
  Windows the locked toolchain's python beside the C compiler (the MSYS2 UCRT64 interpreter of
  `tools/ci/msys2-ucrt64.lock`, the path proven by run 49157475254) → registry-free FindPython. The interpreter identity
  (version, zlib, zlib-ng) is logged at configure. No exclusion, no pin or digest change: an incompatible interpreter still
  fails `gen_prep_recipes.py`'s exact check.
- **I version.** `project(blueberry VERSION 0.3.0)`; release workflows' `REL_N` 0.3.0 / fixture `REL_N1` 0.3.1. INT06's
  0.2.0 identity is never rebuilt or overwritten.

## 4. Engineering installer (deliverable)
See §5 for the run. Filled in by the records commit.

## 5. CI runs on the final executable source
Filled in by the records commit.

## 6. Remaining blockers, deferrals and limitations
- Owner physical retest of every PRV finding on the 0.3.0 installer (`OWNER_PROCEDURE.md`); #105 A1–A10 and B1 pending;
  QA4 FAIL unchanged.
- Public acquisition: held identities (B-1/B-2/B-3) are refused truthfully; native provisioning from the owner's files
  unblocks review only.
- Real-weight preparation/inference (ASR, Semantic FP32) owner-run; CI uses fixtures only (no weights).
- PRV-017 deferred (fail closed); PRV-007A/B, PRV-019/020, PRV-023/024, unsupported Subtitle templates, external
  publishing/scheduling/analytics deferred; production Trust & Signing deferred; V2 documentation only.
- New navigation (ASR picker / Subtitle Optional → Models) is CI-verified headless (`test_ui_int01`), not by a Windows UIA
  probe of the installed build; owner retest covers it.
