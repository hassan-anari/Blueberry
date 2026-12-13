# PRV-R02 — Functional Package Management UI and Registry Refresh — HANDOFF

Task: PRV-R02 (issue #136, owner scope comment 7674142840). Owns PRV-004, PRV-008 and the central package-management
UI portion of PRV-002. Branch `remediation/prv-r02-package-manager`, base `phase03/integration`
`90a37f5862730ea2a3fff028adbe0015b795c1c4` (frozen INT06 baseline). Draft PR to `phase03/integration`. Not promoted.

## Status
- Checkpoint 0 (this commit): plan and source analysis only. UNVERIFIED, no code change. [skip ci]

## Source analysis (baseline 90a37f58)
- `src/ui/bb_shell_packages.c`: `OP_IMPORT` exists in `op_fn` (calls `bb_pkg_service.import_dir`) but nothing starts it;
  `bb_view_packages` renders installed rows + pin section only (PRV-004 confirmed).
- `bbf_pkg_import(pm, dir, id, version, ...)` needs an exact id + canonical version and `<id>-<ver>.manifest.json` (+ `.sig`
  and the archive) in `dir`; there is no folder scan, no dependency ordering and no trust bootstrap in the central UI.
- PRV-008 root cause candidates (confirmed by reading): (1) `OP_LIST` is re-read only on `bb_services_generation()`
  changes (handle / workspace replacement); no registry mutation bumps it. (2) Director (`bb_director.c install_kit`) and
  Subtitle (`bb_subtitle.c install_kit`) kit installs call `bbf_pkg_import` directly on their own jobs and never tell the
  central list. (3) Even `OP_INSTALL` (OV-05) completion does not invalidate `OP_LIST`. (4) A list job in flight while a
  mutation completes publishes a pre-mutation snapshot that is then cached until restart.

## Plan
A. Local import: native folder picker (CUI_FILE_FOLDER) + path field in empty and populated states; scan for signed
   manifests (`<id>-<ver>.manifest.json` + `.sig` + archive), validate identity, plan dependency order (topological;
   installed deps reused; missing deps refused with the name), import sequentially through the existing verified
   `bbf_pkg_import` on one Job Center job; truthful per-item progress, cancel between/within items, failure detail, retry.
B. Lifecycle on installed rows: verify, remove (dependents refusal shown), rollback/activation where the registry has a
   previous version; installed / active / in-use kept distinct.
C. Narrow registry-change notification (`bb_pkg_notify_changed` / `bb_pkg_registry_revision`) called after every UI
   mutation path (central import/install/remove/verify, Director kit, Subtitle kit, Semantic optional install/remove);
   `bb_ops_poll` re-reads the list once per revision; an in-flight list started before the change is re-read again.
D. Tests: pure planner unit tests (fixtures), UI-level fixture tests via `bb_services_set`, Windows UIA probe.
