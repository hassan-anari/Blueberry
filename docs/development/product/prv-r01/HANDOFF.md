# PRV-R01 — Startup Recovery and Mandatory Workspace Context — HANDOFF

Owner findings: PRV-001 (startup recovery), PRV-011 (mandatory workspace / initial Brand / last-used restore), Issue #136,
binding scope decision comment 7674142840 (corrective wave only).

- Branch: `remediation/prv-r01-startup-workspace`
- Frozen base: `phase03/integration` @ `90a37f5862730ea2a3fff028adbe0015b795c1c4`
- Draft PR target: `phase03/integration` (no independent promotion / merge)

## Status
Checkpoint 0: plan only, unverified [skip ci].

## Plan
A. Startup gate (src/app, src/ui): classify critical startup failures (data roots, storage, settings, package registry
   open blocked by a diagnosis with blocks_open:true, quarantine) before normal workspace entry; dedicated recovery
   screen reusing the existing diagnosis / set-aside / resume controller (bbf_app_recovery, bbf_ui_recovery_ops);
   explicit confirmation; retry / exit; health recheck before normal entry. Optional packages missing, offline and
   remote unavailability are not blockers.
B. Workspace entry: zero valid -> setup (workspace name + explicit initial Brand name, atomic or recoverable);
   one -> open; many -> last successfully used valid workspace+brand; invalid last -> chooser. No automatic
   "Default" brand for new workspaces; legacy workspaces/brands preserved. No sign-in required.
