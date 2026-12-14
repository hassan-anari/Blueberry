# Remaining release gates after PH09-REL-I01 and PH09-REL-I02 (owner / pilot)

Completed here = engineering foundations with CI evidence (see HANDOFF.md). NOT completed and NOT claimed:

| Gate | Owner | What is needed |
|---|---|---|
| Production signing authority (PH02-DEC-009) | Owner | signing identity, key custody (HSM/offline root), rotation/revocation; production trust roots added by reviewed source change |
| Authenticode signing of setup/launcher/app | Owner | code-signing certificate + signing step in an approved release workflow (no keys in CI of PRs) |
| Signed update manifest + catalogue in production | Owner + D-PACKAGES | `update` key in the production trust store; release workflow producing `.sig` assets |
| Live GitHub Releases channel (D03) | Owner | approved release repository/visibility, release workflow with explicit approval, `releases_url` configured in the composition root (currently NULL by decision) |
| Real published-release upgrade on clean supported Windows (D05 Phase 09) | Owner/pilot | install the published N, update in-app to published N+1, network/disk failures on physical machines |
| Pilot install acceptance | Pilot | clean physical Windows 10/11 machines, non-admin accounts, AV/SmartScreen behaviour (unsigned builds are flagged), uninstall in Apps & features |
| Installer UX | Owner/UI | Start-menu shortcut, first-run UI, SET-05 About page showing `--build-info` fields, in-app "Update available" flow wiring |
| Distribution licence + rights review (PH02-DEC-007, G11) | Owner/legal | licence choice; GPL-3.0 tinyasr and model licences for optional modules; font OFL notices reviewed |
| Size/RAM budgets (D01 goals) | Owner | accept measured core sizes (evidence/provenance.json) against goals ≤5 MB ZIP / ≤20 MB installed |
| Hosting/commerce (G13) | Owner | out of scope here |
| Data-migration rollback with real workspaces | D-PACKAGES/C-STORAGE + pilot | first release with `data_migration:true` must exercise backup/restore on real workspaces |


## PH09-REL-INT03 update (2026-12-13)
- **Closed (engineering):** the full unified matrix on the Native 1.7.0 baseline. Head `8046ab8e` (over `c0de6494`), run 49035401794: U1–U9 45/0/0, core 127/0/0 REPRODUCIBLE, boundary 0 hits. Result: NATIVE-1.7.0-UNIFIED-INSTALLER-ACCEPTED.
- **Still open:** every production gate below; a physical Windows pilot; Semantic/Resource Admission delta verification once those integrate.

## PH09-REL-INT02 update (2026-12-12)
- **UNIFIED-INSTALLER-READY-FOR-FINAL-BASELINE.** The branch carries promoted baseline `829e4509`. Optional packages come only from the restricted Draft Releases (owner acquisition), and no legacy artifact dependency is left.
- **Verified checkpoint `c3dbc484`:**
  - Core lifecycle 127/0/0, reproducible.
  - Prep checks P1–P5 PASS.
  - Restricted boundary: 0 hits.
- **Still open:** the final full unified matrix (dispatch, on the Native 1.7.0 baseline) and every production gate listed below.

## PH09-REL-INT01 update (2026-12-12)
The QA02 pilot condition on R0–R6 is addressed on `7e32ecc8` (HANDOFF.md §3): setup now refuses install / recover /
rollback while a pre-I02 (lock-unaware) launcher, app or updater is active, replaces a legacy launcher before any trial,
and removes user data only after a complete program removal with the fence re-checked under the lock. Physical pilot
verification of a real pre-I02 installation remains an owner/pilot gate. The full unified distribution waits for the
promoted product baseline (HANDOFF.md §5).
