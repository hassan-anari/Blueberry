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
