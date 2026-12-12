# PH09-REL-INT01 — HANDOFF

**Status: RELEASE-PILOT-SAFETY-AND-ASSEMBLY-PREPARED** (engineering only: unsigned, not production, not a stable release,
not published, not deployed, not merged, no baseline promotion). Draft PR [#124](https://github.com/hassan-anari/Blueberry/pull/124),
branch `phase09/release-foundation`. Earlier handoffs are kept: [HANDOFF_I02.md](HANDOFF_I02.md) (accepted release-safety
delta, 108/108 on `fdaa19e8`) and [HANDOFF_I01.md](HANDOFF_I01.md) (foundation).

## 1. Starting point and inputs
| Item | Value |
|---|---|
| Accepted executable / records | `fdaa19e8c922853e74aa949b8dcf2063907f0c51` / `2faccb9fba64370f4361cc1c5961be5745b32b0a` |
| Acceptance | PH09-REL-QA02, PR #124 comment 7647461985 (B1–B3, N1–N6 closed; residuals R0–R6) |
| Promoted baseline | `phase03/integration` `3c5b00eab3b6940042c1a04f34f2ec0f534a8bbb` (unchanged on 2026-12-12) |
| Product inputs (read, NOT merged) | #125 head `d91312a2`, #126 head `b900e7bd`, #127 head `468e377e`, all open drafts, none promoted |

## 2. Verified checkpoint
**Executable candidate `7e32ecc8c1dacecaa576c79a533347cb399742f2`** (this handoff is a docs-only `[skip ci]` commit on top).

| Run (all on `7e32ecc8`, attempt 1) | Result |
|---|---|
| phase09-release [48952108485](https://github.com/hassan-anari/Blueberry/actions/runs/48952108485), core job 150561532536 | success: lifecycle **127 PASS / 0 FAIL / 0 NOT RUN** (the accepted 108 + 3 trust/coordination tamper cases + 16 S16 residual regressions), Windows runner, clean profile, GUI on |
| same run, unified job 150561532871 | success: unified verification **29 PASS / 0 FAIL / 2 NOT RUN** (media, subtitle: not in the promoted baseline) |
| phase03-build 48952114583, phase03-e2e 48952114517, phase03-win-e2e 48952114735, server-ci 48952114542, contracts-v1 48952114551 (PR) / 48952108507 (push), qa-phase03-backend-validation 48952114499 | all success, attempt 1 |

Artifacts of run 48952108485 (downloaded separately; deliverable stays core-only):
| Artifact | id | digest | content |
|---|---|---|---|
| Deliverable `blueberry-ph09-core-win64-7e32ecc8c1da` | 16607846368 | `sha256:78dd6f0c…03ef` | `Blueberry-0.2.0-windows-x64-eng-setup.zip`, 3,109,033 B, SHA-256 `d2d181ac4a1435cb660471e5dfbc4df956a5e442f6fdcceceafa3c8fe3f47fce`; A = B byte-identical (tree rc 0, deliverable rc 0) |
| Evidence `blueberry-ph09-evidence-1` | 16607632396 | `sha256:3937141b…dba` | install-scenarios.json, logs, identity, licences |
| Fixture (test-trust, not deliverable) `blueberry-ph09-release-fixture-1` | 16607657284 | `sha256:f63365e4…8e3` | GitHub-shaped loopback release fixture |
| Unified evidence `blueberry-ph09-unified-evidence-1` | 16606529880 | `sha256:ff8fa9b9…602` | unified-scenarios.json, logs, kit identity, build identity |
| Unified TEST-TRUST bundle (engineering test artifact, NOT a deliverable) | 16606959254 | `sha256:e5062cb6…fe1` | `Blueberry-0.2.0-windows-x64-eng-testtrust-setup.zip` SHA-256 `be20efa1f07e110dd09de974113afed97c90964e5e8e4a66eb49b481d3bfaf6d`; 14-day retention |

Identity: core A = B `be8f6a91afc17b6ac` (also rebuilt identically by the unified job), T `b270744ea63fe89ff`, unified N
`b38342ffabfb5c4f3`, unified N+1 `b150915b7f385fad9` — all distinct per configuration; contract 1.6.0; core trust
`engineering-unsigned`, unified trust `engineering-test-trust`; `signed:false`, `release:false`, `production:false`.
Installed core payload 9,962,061 B.

## 3. Residuals R0–R6 (part A) — disposition
Full description: [RELEASE_ENGINEERING.md §11.1](RELEASE_ENGINEERING.md). All PASS on Windows CI (run 48952108485) and in
the local Linux supplement (non-authoritative; 117 PASS / 0 FAIL / 5 NOT RUN Windows-only).

| Item | Result | Discriminating regression (Windows CI) |
|---|---|---|
| R0 fenced repair / sweep / uninstall re-probe | PASS | S16.R0.repair_refused_while_version_runs, .repair_after_exit, .sweep_keeps_running_aside_dir |
| R1 legacy staging contention | PASS (refusal until inactive) | S16.R1.legacy_staging_blocks_install_recover_rollback, .running_legacy_version_blocks_upgrade; tamper manifest-no-coordination |
| R2 legacy launcher vs trial | PASS | S16.R2.running_legacy_launcher_refuses_before_trial, .legacy_launcher_replaced_before_trial |
| R3 data fence under lock, never after partial removal | PASS | S16.R3.no_data_removal_after_partial_program_removal (exit 6, data intact), .completes_after_release |
| R4 trust compatibility, truthful receipt, channel separation | PASS | S16.R4.receipt_records_bundle_trust, .installation_trust_mismatch_refused; tamper manifest-other-trust, manifest-unknown-trust; U2.unsigned_setup_refuses_test_trust_bundle |
| R5 stale setup record vs in-app installation | PASS | S16.R5.stale_record_classified, .recover_keeps_valid_inapp_version_and_drops_stale_record, .inapp_version_completes |
| R6 no start without install.lock | PASS | S16.R6.lock_error_refuses_launcher_and_setup, .launcher_starts_with_lock |

Changed sources: `src/setup/setup_main.c`, `setup_verify.c`, `setup_manifest.c`, `setup_fs.c`, `setup.h`,
`src/app/launcher_main.c` (R6), `src/update/bbf_update.c` (R4 channel/trust), `tools/release/bbrel.py`
(`coordination` declaration, 3 tamper variants), `tools/release/install_scenarios.py` (S16).

## 4. Unified engineering installation path (part B) — prepared
[RELEASE_ENGINEERING.md §11.2](RELEASE_ENGINEERING.md). Configuration on the promoted baseline: `-DBB_ENG_DIRECTOR_STUDIO=ON`.

| Requirement | Check(s) | Result |
|---|---|---|
| Clean per-user installation | U1.clean_per_user_install | PASS |
| Explicit engineering-test-trust identity | U2.bundle_labelled_test_trust, .receipt_trust_is_test_trust, .runtime_identity_test_trust, .unsigned_setup_refuses_test_trust_bundle | PASS |
| Optional packages through the existing package manager | U4.kit_is_the_accepted_identity, U4.test_trust_key_accepted, U4.install.{bb.director 0.8.2, bb.materials.core 1.0.1, bb.assets.interior 1.0.1} | PASS (reused kit of run 48769611455, byte-identical; no new package issued) |
| Package integrity | U5.active_and_verified.* (3), U5.product_registry_diagnosis_current, U5.registry_lists_installed_packages | PASS |
| Launch and module availability | U6.launch, U6.module_available.director_view@1 | PASS |
| | U6.module_available.media / .subtitle | NOT RUN (not in the promoted baseline) |
| In-app update, repair, rollback | U7.inapp_update_staged, .inapp_update_confirmed (app's own health check, GUI), .repair, .rollback, packages+module re-checked after each | PASS |
| User workspaces preserved | U8.workspace_preserved, U8.installed_package_store_preserved (79 store files) | PASS |
| Core-only distribution | U3.core_only_bundle (unified bundle), core gate in the core job | PASS |
| Uninstall boundary | U9.uninstall_removes_program_and_requested_data | PASS |

## 5. Integration sequence (part C)
Nothing from #125/#126/#127 is merged into PR #124. When the product baseline is promoted to `phase03/integration`
(#125 first, then #127 per its handoff §1, incl. the coordinated additive admission):
1. forward-merge that exact promoted head into `phase09/release-foundation` (merge, no force);
2. in `phase09-release.yml` job `windows-x64-unified-testtrust`, add `-DBB_ENG_MEDIA_WORKFLOW=ON -DBB_ENG_SUBTITLE_STUDIO=ON`
   to build U and build UT, and replace the two NOT RUN media/subtitle entries in `unified_scenarios.py` with their module
   checks (accepted media/subtitle package identities reused from their own producing runs, never re-issued);
3. re-run phase09-release + the PR workflows on that exact head; report the unified result.
No obsolete integration baseline is rebuilt meanwhile.

## 6. Limitations
- Unsigned engineering builds; production trust roots empty; no Authenticode; nothing published.
- Legacy (pre-I02, lock-unaware) installations: setup refuses install/recover/rollback while any legacy party is active
  (it cannot coordinate with them); the user must close Blueberry. Uninstall's fences were already lock-independent.
- The legacy party in S16 is simulated by a process whose image lives in the relevant folder (a copy of the system's
  PING.EXE) and by metadata without the coordination declaration; no real pre-I02 build is installed in CI.
- The R3 "partial removal" is provoked on Windows by an open handle without delete sharing.
- Unified evidence comes from the hosted Windows runner; the kit's TEST key is used only by test-trust builds. GPU runtime
  0.7.0 is not installed by the unified path (activation not authorized).
- POSIX in-use probing via /proc is a local supplement only.

## 7. CI status on the checkpoint
All 9 runs on `7e32ecc8` completed **success** on attempt 1 (phase09-release both jobs; phase03-build incl. debug-asserts;
phase03-e2e; phase03-win-e2e; server-ci; contracts-v1 PR and push; qa-phase03-backend-validation). Superseded:
48950502099 (`83841929`, unified kit check), 48951197892 (`5052cdfb`, unified U5 expectation); their core jobs passed.

## 8. Remaining gates
[RELEASE_GATES.md](RELEASE_GATES.md): production signing and Authenticode, production-signed update manifests, live
Releases channel, real published-release upgrade, physical Windows 10/11 pilot, installer UX, licence/rights (G11/G13),
size/RAM, hosting/commerce; plus the promoted product baseline for the full unified distribution (§5).

## 9. Checkpoints (remote SHAs)
| # | SHA | Content |
|---|---|---|
| 1 | `83841929` | R0–R6, S16, tamper variants, unified verification job (core job 127/0/0; unified kit check failed: self-listed SHA256SUMS entry) |
| 2 | `5052cdfb` | kit check fix, RELEASE_ENGINEERING §11 (unified 27/1/2: U5 expectation wrong — the product diagnosis is a registry health report) |
| 3 | `7e32ecc8` | U5 corrected — **verified checkpoint** |
| 4 | this commit | HANDOFF (docs-only, `[skip ci]`) |

## 10. Next action
Owner: review the INT01 delta `2faccb9f..7e32ecc8`. After the product baseline is promoted, run §5 on the promoted head.
No merge, signing, publication, deployment, retargeting or promotion without explicit approval.
