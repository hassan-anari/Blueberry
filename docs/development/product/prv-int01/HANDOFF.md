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
version, workflow, tests), `1f1fae0d` (Linux format-truncation, workflow pipefail, docs drafts), `ebc0c2b1` (gate/tooling
corrections from the first integrated runs: VERSION.dll allow-list, R02 UIA probe creates the R01 workspace, pinned
acquisition preflight in the trusted checkout, Linux Studio convention) and `4ccc43b8` (scenario-script fix).

**Final executable source: `4ccc43b8ed23f5454efa18e7f926a1daf25a8391`.** Every gate in §5 ran on exactly this SHA. Later
commits are records only (docs). Source branches and every historical artifact are untouched.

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
| | |
|---|---|
| Workflow run | `prv-int01-installed` **49190667752** (push, `4ccc43b8`), job *Windows x64 - integrated suites, engineering installer, combined installed-product boundaries* |
| Artifact | **16708774232** `blueberry-prv-int01-ENGINEERING-TEST-TRUST-win64-4ccc43b8ed23f5454efa18e7f926a1daf25a8391` — https://github.com/hassan-anari/Blueberry/actions/runs/49190667752/artifacts/16708774232 |
| Artifact zip SHA-256 / size | `7ff47627dd942381909307ee3416cbece6410113dbac27579e6b36e0cad0b22e` / 3 840 226 B |
| Expiry | 2027-01-13 05:16 +0330 (30 days) |
| Installer | `Blueberry-0.3.0-windows-x64-eng-testtrust-setup.zip` SHA-256 `3cfb19e45e9adc239b1a425b194af31957e62b539dcd1d49ed1ba42f41921105` (3 857 900 B; < 8 MiB lightweight gate) |
| `blueberry.exe` (payload = installed, I3) | `23bf316265d0ff6c782648c2f54db0398f1820a49bd5f68ea7ce4be1cbb4a114` |
| `blueberry-launcher.exe` / `blueberry-setup.exe` | `084f72c943ba981771d27b44f1fa691e3f6403ccf0b1eccd9e9a5a2465eb8905` / `c37ec0de9c818d820b0f2603c38d1ff5dd4faf0582bd444a080e079e894b209f` |
| Build identity | release **0.3.0**, build_id `b31d335dcfdd4ed34`, source `4ccc43b8`, contract 1.7.0, channel engineering, trust engineering-test-trust, signed false, release false; configuration Director + Media + Subtitle Studio (optional module support), core-only bundle (no package bytes) |
| Distinctness | INT06 0.2.0 (`b01b984e`, build `bd49b7f222c2c3fdd`, artifact 16651401583) is untouched and served as the upgrade source (digests verified in the run) |

Evidence (separate artifacts): Windows **16708858770** `prv-int01-windows-evidence-1` (SHA-256 `9ae46237…5820f`), Linux
**16708585993** `prv-int01-linux-evidence-1` (`a886fa4c…e355`); both expire 2027-01-13. They contain logs, JSON reports
and captures only; the run's restricted-boundary job scanned every artifact (no Draft Release bytes, no weights).

## 5. CI runs on the final executable source `4ccc43b8` (all **success**)
| Gate | Run | Scope |
|---|---|---|
| prv-int01-installed | 49190667752 | Linux integrated suites (ui, prep, provision, media_workflow); Windows integrated CTest **83/83**; installer build/identity/core-only; unified matrix **U1–U10 54/0/0** (clean install, test-trust identity + cross-trust refusal, nine packages, integrity, launch + director_view@1/media@1/asr@1/subtitle@1, in-app update 0.3.0→0.3.1, repair, rollback, workspaces + package store preserved, uninstall, optional Semantic install/removal with fixture model); PRV-INT01 boundaries **25/0/0** (below); restricted boundary |
| phase03-build | 49190673154 | Windows release / debug-asserts / stubs, -Werror, full CTest incl. `test_prep_fixture` on the locked MSYS2 UCRT64 python 3.14.10 / zlib 1.4 (F fixed) |
| contracts-v1 | 49190673176 (PR), 49190667846 (push) | contracts |
| phase03-e2e / phase03-win-e2e | 49190673133 / 49190673150 | desktop-to-backend E2E, Windows E2E |
| qa-phase03-backend-validation / server-ci | 49190673152 / 49190673198, 49190667769 | backend |
| prv-r01-startup | 49190677154 | real startup per registry/workspace case (PRV-001/011) |
| prv-r02-packages | 49190680411 | installed UIA U01–U15 (probe now creates the mandatory R01 workspace first), MSVC atomics, boundary |
| prv-r03-provisioning / prv-r03-compliance | 49190683470 / 49190686777 | installed essential provisioning W1–W17 (tamper, media probe, public route, double-click install), licences/pins |
| prv-r07-overview / prv-r08-director-resources | 49190690342 / 49190694014 | Overview + Calendar (PRV-016/018), Director lifecycle (PRV-019–021) |
| prv-r09-prep | 49190697356 | preparation fixtures, bound root, real pinned runtime, boundary |
| phase06-ma-i01 / phase06-subtitle-studio | 49190700649 / 49190704510 | Media import/probe/preview independent of ASR, Media→Subtitle, SRT/JSON (PRV-006/022) |
| phase05-director-studio / phase03-w01-content | 49190707720 / 49190710908 | Director Studio, content (PRV-012–015/017 fail-closed) |

PRV-INT01 boundaries (`tools/release/prv_int01_scenarios.py`, report in the Windows evidence): I1 INT06 identity + install;
I2 nine packages under INT06, registry current; I3 upgrade → current 0.3.0 / previous 0.2.0, installed build identity =
`4ccc43b8`, installed exe SHA-256 = payload, user data + 160 package-store files preserved, registry current, 9/9 ready via
the R03 service, startup without network or module; I4 ordinary launch through the launcher, native window closed
normally; I5 repair; I6 rollback to INT06 0.2.0 (registry still opens, data kept) and update again (9/9, store unchanged);
P1 clean install + nine identities through the R03 pinned service; P2 dependency refusal, tamper refusal (`archive is not
the accepted identity`), retry after refusals, idempotent rerun; P3 held group refused (exit 6), Director group anonymous
public download verified. Not repeated: historical feasibility/adversarial QA campaigns; R05's push-only `phase03-w05-brand`
(no dispatch trigger) — its suites `test_ui_brand_r05`, `test_ui_brand`, `test_ui_brand_bounds` ran in the integrated CTest
above; R05 standalone evidence 49130121586 reused.

Issue #136 G coverage: 1 U1/P1/I4; 2 I1–I3, I6; 3 prv-r01-startup + phase03-build `test_ui_startup`; 4 P1 + prv-r02 U-cases +
`test_ui_provision`; 5 P3 + R03 W14/W15; 6 P2, `test_ui_pkg_import` (cancel, retry, same-session refresh), R02 U-cases; 7
U6 + `test_ui_pkg_import` + Media caps on revision (source) + R02 U-cases; 8 phase06-ma-i01, R03 W7/W8; 9
phase06-subtitle-studio + `ss_import_path_test`; 10 prv-r09-prep + `test_prep_*` + `test_ui_int01`; 11 `test_ui_int01`
(headless; owner retest on the installed build); 12 R05/R06/R07 suites + U8; 13 I3 `--status` (no network, no module) +
R08 lifecycle + no new startup work in the integration; 14 U7, I5, I6, U8.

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
