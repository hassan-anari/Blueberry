# PH09-REL-I01 — Release Engineering and Distribution Foundation (plan)

Task: PH09-REL-I01. Branch `phase09/release-foundation` from promoted integration baseline
`33631e176d03702f22b77a5499a60167804af8bd` (tip of `phase03/integration` and `integration/plan-brand-int01`).
Draft PR base: `phase03/integration`. No merge, no signing, no publication, no deployment.

Normative inputs: `AGENTS.md`, `docs/design/DISTRIBUTION_AND_UPDATES.md` (D01–D05), `docs/freeze/`,
`docs/phase00/DEVELOPMENT_DECISIONS.md`, `packaging/manifests/*`, `src/update/bbf_update.c`,
`src/platform/bbf_activation.c` + `src/app/launcher_main.c` (CR-002 D-08 versioned activation), `src/packages/*`.

## Reuse (no competing subsystem)
| Need | Existing mechanism reused |
|---|---|
| Install layout, version switch, trial, rollback | Core versioned activation (`bbf_activation.h`, `activation.json`, `versions/<v>/`) + `blueberry-launcher` |
| Release/install manifest | `update-manifest.v1` schema (`blueberry-core`, `files[]` inventory, payload hash/size) — one document for the installer and the in-app updater |
| Hashing / JSON / files / processes | `bbf_sha256_file`, strict `bj_*` JSON reader, `bbf_rename_noreplace`, `bbf_write_file_atomic`, `bbf_process_spawn` |
| Interruption simulation | existing `bbf_crash_point` / `BBF_CRASH_AT` (exit 77, no cleanup) used by the package installer |
| In-app update + data backup/restore | `bbf_update` (unchanged); fixture suite `test_upd_update` |
| Trust | `trust-policy.md`: production roots EMPTY -> engineering artifacts are unsigned; authenticity gate stays open |

## New (missing foundations only)
1. `blueberry-setup` (native C, links only `bbf_core`+`bbf_platform`, like the launcher): per-user install into
   `%LOCALAPPDATA%\Programs\Blueberry`, verify manifest + SHA-256 + exact inventory, stage `versions/<v>.staging`,
   verify again, atomic rename, activation init (first install) or pending trial (upgrade), HKCU uninstall entry,
   `uninstall` (program files only; `--remove-user-data` explicit), `rollback`, `recover`, `status`.
2. Build identity: `--version` adds `release=` and `build=`; `--build-info` JSON.
3. `tools/release/`: deterministic bundle + manifest generation, core-only gate (fails on GPU/ASR/semantic/media
   engines or models), module inventory, license/dependency inventory, reproducibility comparison, fixture GitHub
   release metadata (no publication).
4. `.github/workflows/phase09-release.yml`: Windows build twice (reproducibility), bundle, tamper tests, clean install,
   launch, N->N+1 upgrade with fixture user data, interruption at every stage, rollback, uninstall; deliverable and
   evidence uploaded as separate artifacts.
