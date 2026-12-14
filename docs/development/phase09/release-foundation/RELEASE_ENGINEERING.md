# PH09-REL-I01 — Release engineering and distribution foundation

Engineering foundation only: **unsigned, not a release, not published, not deployed.** Normative inputs:
[DISTRIBUTION_AND_UPDATES](../../../design/DISTRIBUTION_AND_UPDATES.md) D01–D05, [trust policy](../../../../packaging/manifests/trust-policy.md),
[update-manifest.v1](../../../../packaging/manifests/update-manifest.v1.md), Core versioned activation (`include/bbf/bbf_activation.h`, CR-002 D-08).

## 1. What was added (and what was reused)

| Need | Implementation | Reused mechanism |
|---|---|---|
| Installer / uninstaller / recovery | `src/setup/` → `blueberry-setup.exe` (C99, links only `bbf_core` + `bbf_platform`, like the launcher) | Core activation record + launcher, `bbf_sha256_file`, strict JSON `bj_*`, `bbf_write_file_atomic`, `bbf_rename_noreplace`, `bbf_file_lock_acquire`, `bbf_crash_point` |
| Release/install manifest | none new: the bundle carries an **update-manifest.v1** document (`release-manifest.json`) | the same document `bbf_update` verifies for in-app updates (proven in CI with the real N+1 build, §7) |
| Build identity | `--version` gains `release=… build=…`; new `--build-info` JSON; `BUILD_CONFIG.txt` gains `release_version`, `build_id` | `bbf_build()` (core version, contract, ABI, source SHA) |
| Reproducibility | `cmake/BBReleaseIdentity.cmake`: `-ffile-prefix-map`, `-Wl,--no-insert-timestamp`, deterministic build id; deterministic ZIPs | existing locked toolchain + dependency lock |
| Core-only gate, inventories, fixtures | `tools/release/bbrel.py`, `packaging/release/distribution-inventory.v1.json` | `THIRD_PARTY_NOTICES.md`, `cmake/BBDepsLock.cmake`, engine manifests / NOTICEs |
| Lifecycle tests | `tools/release/install_scenarios.py`, `tests/release/test_rel_inapp_update.c`, `.github/workflows/phase09-release.yml` | `tests/packages` fixture keys/transport (test-trust only) |

No second package manager, update channel, trust store or updater runtime was created. Optional modules are installed
only by the existing package manager; the installer never installs, removes or touches them.

## 2. Identity

- **Release (distribution) version** `BB_RELEASE_VERSION` (CMake cache, default `PROJECT_VERSION` = 0.2.0): the
  `versions/<v>/` directory, the manifest `version`, the Apps & features `DisplayVersion`. Independent of
  `BBF_CORE_VERSION` (core implementation SemVer, D02 "independent SemVer").
- **Build id** `b` + 16 hex of SHA-256 over the build recipe (source SHA, release version, build type, switches,
  `BBDepsLock.cmake` hash, toolchain lock hash, compiler id/version). Same recipe → same id; the CI run id is
  provenance (`evidence/provenance.json`), never compiled in.
- Visible from the app/CLI: `blueberry.exe --version`, `blueberry.exe --build-info`, `blueberry-setup.exe --version`,
  `blueberry-setup.exe status`, `install.json`, `BUILD_CONFIG.txt`. The startup report (`--status`) keeps
  "ENGINEERING BUILD - NOT A RELEASE". SET-05 About-page wiring of `--build-info` fields is UI work (not in scope).

## 3. Bundle (the deliverable)

```
Blueberry-<v>-windows-x64-eng-setup.zip
└─ Blueberry-<v>-windows-x64/
   ├─ blueberry-setup.exe
   ├─ release-manifest.json     update-manifest.v1 (+ build_id, source_sha, signing:"unsigned-engineering", release:false)
   ├─ INSTALL.txt
   └─ payload/                  exactly the files listed in the manifest
      ├─ blueberry.exe  blueberry-launcher.exe  BUILD_CONFIG.txt
      └─ licenses/ (THIRD_PARTY_NOTICES.md + every licence text)
```
The in-app update payload `Blueberry-core-windows-x64-<v>.zip` (exactly `payload/`) is produced alongside and is the
`payload` named and hashed by the manifest; it is a controlled fixture asset, not a deliverable.

## 4. Installation and uninstall behaviour

Per-user, no elevation: `%LOCALAPPDATA%\Programs\Blueberry` (override `--prefix`). HKCU Apps & features entry only;
no HKLM, services, PATH, file associations or shortcuts (Start-menu shortcut = open gate). User data lives in
`%LOCALAPPDATA%\Blueberry` (`bbf_paths`), never inside the program folder.

| Command | Behaviour |
|---|---|
| `install` | verify bundle → stage `versions/<v>.staging` → verify copy → atomic rename → activation → launcher/setup copy → `install.json` → registration. First install: `current`. Newer version: `pending` trial. Same version: verify (repair a damaged copy by staging a fresh one). Older version: refused (exit 5; use `rollback`). A version that failed its trial: refused. |
| `uninstall` | in-use fence: refused (exit 5, `stage=in_use`, nothing removed) while any process image runs from the install folder (process scan, `QueryFullProcessImageNameW`) or any `.exe`/`.dll` below it is mapped as a running image (write-access probe); then `versions/` is renamed to `versions.removing` (second guard), unregister, remove program files. Run from the installed copy it re-launches from `%TEMP%` and waits for itself to exit. **User data kept** unless `--remove-user-data` (only a data root named `Blueberry` is removed). |
| `rollback` | `bbf_activation_recover_previous`: the retained known-good version becomes current (one level). |
| `recover` | discard interrupted staging/temporaries, roll back a damaged pending version, recover a damaged current to an intact previous, restore a missing/damaged launcher from the current version, restore registration. |
| `status` | JSON: activation record, each installed version re-verified against its recorded manifest, launcher, registration. |
| `verify` | bundle verification only. |

Exit codes: 0 ok, 2 usage, 3 verification failed, 4 I/O or malformed state, 5 refused by policy, 6 partial (rerun).

## 5. Integrity and manifest verification

Nothing is written before the whole bundle verifies: strict JSON (duplicate keys refused), schema 1, product
`blueberry-core`, canonical package SemVer, platform = this system, channel `stable`, entry `blueberry.exe`,
`registry_format` 1..3, payload object, `core_api`, inventory paths safe (no traversal, absolute/drive paths,
backslashes, device names, trailing dot/space, case-insensitive duplicates), sizes sum to `unpacked_bytes`, and the
payload tree must equal the inventory exactly (SHA-256 + size per file, no extra or missing file, no link/reparse
point). The staged copy is verified again before the switch; `status`/`recover` re-verify installed versions.
**Authenticity is not established**: production trust roots are empty and the engineering bundle is unsigned
(Authenticode and manifest signature are release gates, §9). CI tamper variants: 15 (see `bbrel.py tamper`).

## 6. Interruption safety

| Interrupted after (`BBF_CRASH_AT`) | State left | Effect for the user | Completion |
|---|---|---|---|
| `setup.verified` | nothing written | previous version (if any) runs | rerun install |
| `setup.copy.partial` | `versions/<v>.staging` partial | previous version runs | rerun/`recover` discards staging |
| `setup.staged` | staging complete + verified | previous version runs | rerun/`recover` |
| `setup.switched` | `versions/<v>` complete, not activated | previous version runs | rerun reuses the verified directory |
| `setup.activated` | first install: current; upgrade: pending trial | new version starts as trial; failure → launcher returns to previous | rerun completes launcher/registration |
| `setup.launcher` / `setup.registered` | all but receipt/registration | runs normally | rerun idempotent |
| `uninstall.fenced` / `uninstall.unregistered` | `versions.removing` | not runnable (uninstall in progress) | rerun uninstall, or install completes the removal first |

Interruptions use the existing Core crash hook (`bbf_crash_point`, exit 77, no cleanup) at the same points a power loss
or kill would hit; every one is exercised in CI for both a first install and an N→N+1 upgrade. In-app update
interruptions (network reset, corrupted download) are exercised through `bbf_update` (§7).

## 7. Updates and controlled GitHub-shaped fixtures

`bbrel.py fixture` writes a GitHub REST "list releases" document (with drafts, pre-releases and junk tags the stable
channel must ignore) plus `v<ver>/blueberry-update-windows-x64.json` (the exact bytes the installer verified) and the
payload ZIP, all at the loopback fixture host. `tests/release/test_rel_inapp_update` signs the manifest with the
fixed-seed **test** key and drives the unchanged `bbf_update` against a really installed N: unsigned manifest
refused, empty (production-shaped) trust store offers nothing, interrupted and corrupted downloads refused without
staging, then check → download → verify → stage → apply makes N+1 pending; the real app's first-idle health check
confirms the trial (CI, Windows GUI). No live GitHub request, no publication.

## 8. Rollback and recovery procedures

1. **Automatic (failed upgrade):** a pending version starts as a trial; it becomes current only after its own healthy
   first idle. If it crashes or never confirms, the launcher returns to the previous version after
   `max_attempts` (2) starts and records it as failed (never retried automatically; reinstalling it is refused).
2. **Explicit rollback:** `blueberry-setup.exe rollback` → retained known-good version becomes current. Installer
   upgrades never migrate data, so no data restore is needed; in-app updates with `data_migration:true` restore the
   pre-update backup through `bbf_update_recover_last_known_good` / `bbf_update_resume_restore` (D-PACKAGES).
3. **After an interruption / damage:** `blueberry-setup.exe recover`, or rerun the same bundle's `install`.
4. **Last resort:** `uninstall` (data kept) then `install` the known-good bundle; data is picked up again.

## 9. CI

`.github/workflows/phase09-release.yml` (push to `phase09/release-foundation`): locked toolchain; build A and build B
from different paths → byte comparison of the bundle tree and deliverable ZIP; core-only gate + negative self-test;
DLL import gate; licence inventory; N+1 fixture build; tamper variants; `install_scenarios.py --gui` (S1–S13) on the
clean runner profile; artifacts: deliverable (ZIP only), evidence, release fixture — three separate artifacts.
The existing `phase03-build` / `phase03-win-e2e` PR runs remain the regression suites for the changed CMake/main.c.

## 10. PH09-REL-I02 — final release-safety closure

Continuation of PR #124 on the same branch. Frozen inputs: executable `780ff3a7`, records `07f1d2ae`, integrated
baseline `phase03/integration` @ `3c5b00ea` (Native 1.6.0 + Director, PH05-DS-INT03), forward-integrated by merge
`9ae59d65` (one CMakeLists.txt conflict, resolved additively). The QA findings were taken as the brief states them
(B1–B3, N1–N6); no separate QA record was found on GitHub, so each item below maps the brief's wording to the change.

### 10.1 Safety corrections (B1–B3)
| Item | Change |
|---|---|
| B1 unified verification | `src/setup/setup_verify.c` `st_version_verify` is the only verifier for installed versions. Origin `setup`: the exact verified bundle manifest bytes in `manifests/<v>.json` + exact inventory. Origin `update`: `versions/<v>/update-manifest.json` + `.sig` persisted by bbf_update (signature document well formed, manifest names this version/platform) + exact inventory with only those two files as tolerated extras. `status` reports `state` (intact / damaged / unverifiable), `origin`, `channel`. `recover` rolls back only a **damaged** current version, never an intact in-app update and never on an undecidable result (unverifiable = no change, exit 3). `install` of the same build reuses an intact in-app-installed version (identical signed inventory) instead of "repairing" it. Setup carries no trust roots and never re-decides authenticity; the update manager verified the signature before staging and re-verifies on every use. |
| B2 identity + containment | `uninstall` requires the receipt `install.json` (product `blueberry-core`) recording **this** prefix (canonical path comparison), a local, non-link, non-root prefix that does not overlap the user data root, no link/reparse point anywhere in `versions/` (stage `containment`), the in-use fence, and the installation lock; otherwise exit 5 and nothing is removed. The receipt and lock are removed last, so an interrupted uninstall stays identifiable. |
| B2 registry | the HKCU entry is deleted only when its `InstallLocation` is the uninstalled prefix (`st_reg_delete_if_location`); install/rollback/recover write it only when absent or pointing at the same prefix. |
| B3 data fence | `--remove-user-data` first checks (before anything is removed): the resolved data root is named exactly `Blueberry`/`blueberry` directly below `%LOCALAPPDATA%`/`$XDG_DATA_HOME`, is not a link, does not overlap the prefix, equals the receipt's `user_data_root`, and no Blueberry process runs anywhere (fail-closed). Any failure: exit 5 `stage=data_fence`, nothing removed. |
| B3 deletion boundary | **Program files**: `versions/`, `versions.removing/`, `manifests/`, `blueberry-launcher[.exe]`, `blueberry-setup[.exe]`, `install.json`, `install.lock`, `activation.json`, `activation.lock`, `update-state.json`, the update manager's **`packages-db-before-<v>.bak` registry backup copies**, `*.setup-new` temporaries, legacy `setup.lock`, and `bbf_write_file_atomic` temporaries (`<owned>.<hex>-<hex>.tmp`) of those files. **User data** (only with `--remove-user-data`): `user/`, `packages/`, `shared/`, `cache/`, `temp/` (incl. `update-dl/`), `logs/`, **`backups/` (every workspace backup copy `upd-*`)**, `app/`, `exports/`. Anything else is reported and **kept**; a folder is removed only when nothing unrelated is left. |

### 10.2 Concurrency and trust (N1–N6)
| Item | Change |
|---|---|
| N1 coordination | `<prefix>/install.lock` (bbf_file_lock) is the one coordination lock: setup holds it exclusively for install/upgrade, uninstall, rollback and recover; the launcher holds it **shared** while it selects and starts a version (waits ≤ 30 s, exit 5 when busy; released once a detached child is started); bbf_update holds it exclusively while it extracts/stages, makes a version pending, recovers last-known-good, prunes versions, or discards an interrupted staging at start (never waits: `BBF_E_BUSY`, nothing changed). |
| N2 fail-closed probes | `st_tree_in_use` reports in use when it cannot decide (snapshot/enumeration failure, unresolvable prefix, incomplete listing or link, an image open error other than not-found, a Blueberry-named process that cannot be queried); `st_any_product_running` fences data removal. |
| N3 staging | setup discards only `<canonical version>.staging|.damaged` directories, never links, and only under the installation lock (so never a live in-app staging); other names are left alone. |
| N4 health probe | the installer's post-upgrade probe runs under the exclusive lock (no launcher can start the trial concurrently, no in-app apply can change `pending`) and refuses before counting an attempt when anything already runs from the new version's directory. |
| N5 exact bytes | setup reads the bundle manifest once, verifies those bytes and persists exactly them (read back and compared); bbf_update writes the manifest and signature it has just re-verified with `write_exact` (read back and compared) and fails the staging otherwise (previously write errors were ignored). |
| N6 channel/trust | manifests carry `channel` `engineering` (setup and bundles), `trust`, `production:false`, `label`. Engineering setup accepts only `engineering`; a `stable` setup would refuse everything (no production signature). bbf_update production library accepts only `stable`; the test-trust library additionally accepts `engineering`. Tamper variant `manifest-stable-channel` proves the boundary. |

### 10.3 Integrated distribution
- Build identity: `cmake/BBBuildIdentity.cmake` hashes the complete recipe (source, release version, contract 1.6.0, build type, every configuration switch incl. tests/WERROR/UI/storage/packages/Director Studio/API origin, linker and C flags, trust mode, channel, dependency lock, toolchain lock, compiler, target). CI asserts A = B (same recipe, other path), A ≠ T (test build), N ≠ N+1.
- `BUILD_CONFIG.txt`, `--version`, `--build-info`, `blueberry-setup --version` and the receipt report `contract`, `channel`, `trust`.
- Engineering-unified test-trust builds (`BB_ENG_DIRECTOR_STUDIO=ON`) are labelled `engineering-test-trust`, bundled as `*-eng-testtrust-setup.zip`, and labelled in the manifest and INSTALL.txt; nothing is called stable or production.
- `distribution-inventory.v1.json`: integrated baseline, trust section, Director 0.8.2 / packs 1.0.1 / GPU runtime 0.7.0 **accepted identities (reuse only; 0.8.2 is never re-issued)**. Director, GPU, ASR, Semantic, media and model packages stay optional; the core-only gate is unchanged.

### 10.4 Verification added
S14 (in-app update ↔ setup recovery, 13 checks) and S15 (identity, foreign receipt, link containment, wrong data root, concurrent update holding the installation, launcher wait, interrupted-update staging, trust labels, cleanup) in `install_scenarios.py`; `manifest-stable-channel` tamper variant (S3). All earlier scenarios are unchanged.

## 11. PH09-REL-INT01 — pilot safety residuals and unified engineering installation path

Inputs: accepted executable `fdaa19e8`, records `2faccb9f`, acceptance PH09-REL-QA02 (PR #124 comment 7647461985, residuals
R0–R6). Product inputs read, **not merged**: PR #125 (Media/Subtitle), #126 (shared UX), #127 (integrated workflow,
handoff `docs/development/product/bb-product-i01/HANDOFF.md`, dependency sequence: #125 promoted first, then #127). At
the time of this work `phase03/integration` is still `3c5b00ea`, so no promoted product baseline with Media/Subtitle exists.

### 11.1 Residual corrections (no installer redesign)
| Item | Change | Regression |
|---|---|---|
| R0 | Repair probes `st_tree_in_use(versions/<v>)` (and an existing `.damaged`) before renaming; discarding an unactivated version probes first; the leftover sweep keeps a `.staging/.damaged` directory something runs from; uninstall re-probes `versions.removing` right after the rename and puts it back (refusal) if anything runs. The wrong "rename fails while it runs" comment is replaced. | S16.R0.* (3) |
| R1/R2 | A build declares `"coordination":"install.lock/1"` in its manifest (bbrel; carried into update manifests). Setup treats a version whose metadata lacks it, any `<v>.staging`, and an installed launcher whose bytes are not the launcher of a lock-aware installed version as **legacy**. install / recover / rollback refuse (`stage=legacy_active`, nothing changed) while any legacy party is in use or cannot be probed. On upgrade the legacy launcher is replaced **before** `set_pending`; if it cannot be replaced (running) the upgrade refuses before any trial exists. Setup refuses to install a bundle without the declaration. | S16.R1.* (2), S16.R2.* (2), tamper `manifest-no-coordination` |
| R3 | `--remove-user-data` removes data only after a **complete** program removal, with `data_fence` (incl. the any-Blueberry-process check) re-run immediately before deletion while the installation lock is still held; otherwise `user_data=kept_partial|kept_fence`, exit 6, receipt kept. | S16.R3.* (2) |
| R4 | Setup accepts only bundles whose `trust` equals its own (`engineering-unsigned` setup ↔ `engineering-unsigned` bundle; test-trust ↔ test-trust); an installation keeps the trust in its receipt (switch = uninstall first); the receipt records the **bundle's** trust. bbf_update: `engineering` channel requires an engineering trust declaration; a manifest declaring an engineering trust is never accepted as `stable` in any build; unknown trust is malformed. | S16.R4.* (2), tamper `manifest-other-trust`, `manifest-unknown-trust` |
| R5 | `st_version_verify` evaluates the in-app updater's metadata first when present: intact → `origin=update` with `stale_setup_record=true` if a setup record also exists; recover and same-version install remove the stale record (never a rollback). | S16.R5.* (3) |
| R6 | Launcher: every non-OK `install.lock` acquisition refuses (exit 5, nothing started); setup refuses on every error (`stage=lock`); bbf_update already did. | S16.R6.* (2) |

POSIX supplement: `st_tree_in_use` / `st_any_product_running` now also scan `/proc` on POSIX so the local Linux contract
run exercises the same fences (Windows remains the supported platform).

### 11.2 Unified engineering installation path (prepared)
- Configuration: `-DBB_ENG_DIRECTOR_STUDIO=ON` (what the promoted baseline contains) → trust `engineering-test-trust`,
  bundle `*-eng-testtrust-setup.zip`, labelled ENGINEERING-UNIFIED TEST-TRUST. When #125/#127 are promoted, the same job
  adds `-DBB_ENG_MEDIA_WORKFLOW=ON -DBB_ENG_SUBTITLE_STUDIO=ON` (#127 §3) and the media/subtitle checks switch from NOT RUN.
- `tools/release/unified_scenarios.py` + `tests/release/test_rel_unified_pkg.c` + job `windows-x64-unified-testtrust`:
  U1 clean per-user install; U2 test-trust identity (bundle, receipt, runtime) and cross-trust refusal by the unsigned
  setup; U3 core-only; U4 optional packages imported through `bbf_pkg_import` into the installed core's package root from
  the **accepted** Director kit (run 48769611455: bb.director 0.8.2 `e2aec990…`, manifest `53c2c2dd…`, sig `60ae5997…`;
  packs 1.0.1; verified byte for byte, never rebuilt); U5 `bbf_pkg_verify` + the product's `--diagnose-packages`;
  U6 launch + `director_view@1` through the native host; U7 in-app update (existing update manager, test-trust fixture),
  repair, rollback, each followed by a package/module re-check; U8 workspace and installed package store preserved;
  U9 uninstall boundary. GPU runtime 0.7.0 is not installed (activation not authorized).
