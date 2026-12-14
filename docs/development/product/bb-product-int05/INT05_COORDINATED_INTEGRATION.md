# BB-PRODUCT-INT05 — Final coordinated Native 1.7.0 integration

**Status: NATIVE-1.7.0-COORDINATED-INTEGRATION-PROMOTED.** All accepted inputs are merged by genuine ancestry-preserving
merges. The frozen executable/workflow candidate `13effd277224b245f7a737d44ebba1bb1cf953ad` passed the full final
matrix head-exact (26/26 workflows, every job success), the post-matrix restricted-artifact re-scan and custody audit,
and QA03-C1/C2. `phase03/integration` was fast-forwarded once from `829e4509` to this record's commit (docs only over
the gated executable). No force-push, no main merge, no package issuance, signing, activation or release.

Branch `integration/native-1.7.0-int05`, from the exact promoted baseline `829e4509701991bff978d1bd4fa7e8f94f33a032`.

## 1. Merge provenance (first parent = integration line)

| # | Commit | Parents | Input |
|---|---|---|---|
| M1 | `fe69859fc84e8e8d89c9a112ff28fd16d0eee252` | `829e4509` + `416fc06f` | #119 Canonical Sync + PLAN-03 (exec `44df926b`, records `416fc06f`) |
| M2 | `b575665b3acbe728c6227c8dce82bcaab345ca44` | M1 + `9701cd90` | #121 Discovery (exec `a584f02b`, records `9701cd90`) |
| M3 | `b65f2a467bafd97e59231c01784d3455587ac951` | M2 + `9f1ca66f` | #123 Analytics (exec `74a13470`, records `9f1ca66f`) |
| M4 | `7d2689fe5cdc16ac1c6d5bc9c105e60f2432d08a` | M3 + `68251d25` | #129 Agent persistence B-1..B-3 (exec `8dc8bd93`, records `68251d25`) |
| M5 | `2019f2a5e1ccd48dedf08fcb29093cc4ccdf7636` | M4 + `7e50a32d` | #128 admission records |
| A1 | `26d6338c2cb0e77b950c25c3ba52b53dba9930cd` | M5 | Native 1.7.0 admission (OD-1..OD-9, DA-1..DA-8) |
| R1/R2 | `3dc527f3`, `14e16aa4` | — | records [skip ci] (checkpoint accepted) |
| M6 | `e7b1700857e413600b965042d353dab572e1e6c5` | `14e16aa4` + `530ba8f5` | independent E-QA pin (QA03, run 49000862063) |
| M7 | `def054e20428fb6a4679a657ac4dba53f827e806` | M6 + `1ef3419f` | #120 Publishing (exec `42023cad`, records `1ef3419f`, READY-FOR-PUBLISHING-FINAL-ADMISSION) |
| M8 | `1b9f21490f3b94f7944eafa6326772122b1d0ac3` | M7 + `a88880e7` | #132 Semantic (exec `3119e6f1`, records `a88880e7`, SEMANTIC-ENGINEERING-PINNED-AND-READY-FOR-INTEGRATION) |
| F | `d28a551c9e0ffa1da771912697e36072335a6aa7` | M8 | push triggers (w05, int06-pin); one-shot issuance workflow retired |
| F2 | `fead0a64c58ccf9212b5e9fea8a1734f6a83f7a0` | F | gate-failure resolutions (section 5) |
| F3 | **`13effd277224b245f7a737d44ebba1bb1cf953ad`** (tree `c48758e1`) | F2 | phase06-subtitle restricted boundary (section 5) — **GATED EXECUTABLE** |
| R3 | this record | F3 | records [skip ci]; promoted head |

## 2. Conflicts resolved in M7 (Publishing)

| File | Resolution |
|---|---|
| `src/storage/bb_stg_emit_classes.c` | registry union: the three PH07-PUB rows exactly as CONSUMER_ADOPTION.md §2 plus the two PH08-ANL rows byte-identical to #123 |
| `assets/i18n/en.json`, `fa.json` | key-level union, EN/FA parity 2712 / 2712 (194 new PUB keys, 0 value conflicts) |
| `src/ui/CMakeLists.txt`, `bb_router.c`, `bb_shell.c`, `bb_shell_priv.h`, `bb_ui_kit.{c,h}`, `tests/ui/CMakeLists.txt`, `tests/ui/test_ui_router.c` | unions: Discovery, Analytics and Publishing side by side; 26 available routes in the product configuration |
| `src/ui/bb_shell_content.c` | BB-PRODUCT-I01 module entries kept; the former disabled "Publish (Phase 07)" entry opens SOC-03 on the exact content id and revision (`bb_publish_request`), disabled for a deleted item; `tests/ui/test_ui_product_nav.c` asserts it enabled for a live item |
| `.github/workflows/phase03-build.yml`, `phase03-win-e2e.yml` | trigger-branch unions |

M8 (Semantic) had no textual conflict.

## 3. Preserved invariants (verified on F3)

- Canonical Sync: registry = 5 classes (`publication_draft`, `publication_asset`, `publication_asset_unresolved`,
  `performance_record`, `analytics_findings`) + gate `plan.s_w06_1` (PLAN-03 version gate, since 1.2.0). Discovery
  research structurally local-only (own tables, no row). No consumer-specific emission predicate:
  `BB_STG_PUB_EMIT_HOLD_SQL`, `bb_stg_anl_emission_check`, `BB_STG_ANL_LOCAL_ONLY_SQL` absent from `src/` and `tests/`.
  `pubown/` reservation and `bb_stg_pub_resolve_asset` kept; Publishing outbox bytes unchanged from #120.
- `bbf_asset_register`: function body in `src/storage/bb_stg_assets.c` byte-identical to `829e4509`; Publishing's attach
  is a separate private path appended after it; `include/bbf/bbf_storage_ext.h` unchanged.
- PUB-CR-01/02 and ANL-CR-01/02 remain unadmitted proposals (no contract change).
- QA03-C1: `contracts/` tree `c8f451a6`, `include/bbf/` tree `91faf41f` — identical to `3dc527f3`.
  QA03-C2: `server/qa_validation/tests/test_qa_contract_compat.py` blob `52220543` — identical to `530ba8f5`. The
  independent acceptance stays valid; `qa-phase03-backend-validation` re-run on F3: success.
- Agent persistence B-1..B-3 (#129), Native 1.7.0 admission, INT04 restricted acquisition and immutable identities.
- Semantic: D4 pins on `runtime.semantic-ort` 1.32.0-bb.2 (Draft Release 479658993, manifest
  `83129ba3db8b24d248f6c3e23fd237bcd72dd2e66608c139624b891e1fec630d`, DLLs `2b90e559` / `67beeb1e`); bb.1 (479430840)
  superseded, non-installable evidence; 7 legacy workflows retired, #131 recovery workflows absent; Rules the default
  and only active product provider (product builds refuse every runtime plugin).
- One-shot issuance: `phase06-semantic-int07-issue.yml` and `int07_issue.trigger` removed from the tree (F), recorded
  in `artifact_custody.v1.json` `retired_workflow_paths.retired_one_shot_issuance`; workflow 451321213 disabled in
  Actions (`disabled_manually`, reversible) so no branch can run it; `release_store.upload_spec` also refuses to
  replace an asset.

## 4. Final gate matrix on F3 `13effd27` (head-exact, every job success)

| Workflow | Run | Jobs |
|---|---|---|
| contracts-v1 (push) | 49022181120 | 1/1 |
| server-ci (push) | 49022181148 | 2/2 |
| phase03-w05-brand (push) | 49022181067 | 3/3 |
| phase06-semantic-int06-pin (push, bb.2) | 49022181170 | 3/3 |
| phase03-build | 49022217512 | 3/3 |
| phase03-cr002-linux | 49022220294 | 2/2 |
| phase03-e2e | 49022223147 | 1/1 |
| phase03-win-e2e | 49022226282 | 1/1 |
| phase03-w01-content | 49022244403 | 2/2 |
| phase03-w03a-calendar | 49022247939 | 3/3 |
| phase03-w06-plan | 49022273995 | 2/2 |
| phase04-agent-ui | 49022229116 | 1/1 |
| phase04-win-agent-e2e | 49022232319 | 1/1 |
| phase04-m1-r01 | 49022250961 | 12/12 |
| phase04-discovery-i01 | 49022238258 | 5/5 |
| phase05-director-studio | 49022235260 | 6/6 |
| phase06-ma-i01 | 49026225819 | 5/5 |
| phase06-subtitle | 49022241378 | 3/3 |
| phase06-subtitle-studio | 49022262489 | 4/4 |
| phase07-pub-i01 | 49022279789 | 2/2 |
| phase08-anl-i01 | 49022276794 | 4/4 |
| product-i01-integrated | 49022265379 | 4/4 |
| qa-phase03-backend-validation | 49022253769 | 1/1 |
| qa-phase04-agent-backend-validation | 49022256718 | 1/1 |
| ph09-pkg-release-access | 49022268448 | 4/4 |
| ph09-pkg-preserve | 49022271232 | 2/2 |

phase06-ma-i01 first run 49022259481 failed MA-08 K4 on OV-03 only (Shift+Tab 59 vs Tab 60 and 52 vs 53: the Job
Center drawer's job rows changed between the forward and reverse traversal; the same product code passed K4 60/60 on
d28a551c and fead0a64); classified as environment-dependent drawer content, re-run 49026225819 on the same head passed
60/60. Residual for the Media owner: make the OV-03 traversal fixture's job list static.

## 5. Failures on earlier candidates, classified and resolved (not waived)

| Candidate | Gate | Class | Resolution |
|---|---|---|---|
| d28a551c | phase03-cr002-linux ASan: `test_storage_research` 120 s hang (also voided the accepted DLL-13 sole-failure diagnostic) | test defect: RS-X race arms incremented one shared volatile counter, lost update left the main thread waiting | per-arm flag (F2, `tests/storage/test_storage_research.c`) |
| d28a551c | phase08-anl-i01 negative control: INT01 patch does not apply | integration consequence: registry now also holds the Publishing rows | `ANL_NEGCTL_INT05.patch` removes exactly the two Analytics rows; local: test_storage_anl FAILS 151/31 with it (F2) |
| d28a551c | phase06-subtitle P10/P11 | test defect: removal timed 30 ms after a flag set before the call takes its leases; the module releases the font lease before the PNG encode, so the removal correctly succeeded | removal attempted when `bbf_pkg_lease_count` reports the font lease held (F2); baseline diagnostic run 49013427059 (829e4509, dispatched from this branch) passed |
| d28a551c | phase04-discovery-i01 native: `test_storage_emit_conc` QB-3 `still >= 1` | race window missed (0 violations; safety invariant held) | re-run of the same head green (49011046222 attempt 2) and green in every later run |
| fead0a64 | int06-pin + ph09 custody audits: restricted bytes (font.base@1.0.0, bb.tpl.core@1.0.0) in 3 phase06-subtitle artifacts | boundary defect: the Windows job copied `pkg/import` into `dist/` | `phase06-subtitle.yml` uploads no package bytes (F3); artifacts 16633031632, 16634275674, 16635975895 deleted after recording their zip digests (class INT05-leakage) |

## 6. Package boundary evidence

- `check_restricted_boundary.py workflows`: PASS (0 findings) on F3.
- int06-pin run 49022181170 boundary job: artifact scan 0 restricted hits, workflow check PASS, custody audit PASS.
- ph09-pkg-release-access 49022268448 custody-audit PASS, and the post-matrix audit run (section 7) PASS.
- Supported acquisition uses only `runtime.semantic-ort` 1.32.0-bb.2; bb.1 is recoverable evidence that the package
  manager refuses (int06-pin Windows job). No weights, model or runtime caches, no binary rebuild, no package issuance.

## 7. Post-matrix audit

ph09-pkg-release-access re-dispatched after all 26 completed (run 49029516810, head `13effd27`): **custody-audit PASS**
(every artifact created after the 2026-12-12T12:20:00Z cutoff downloaded and scanned: 636, 0 restricted bytes; ledger-
deleted artifacts absent; caches allowlisted), push-access PASS, release-recovery-drill PASS. Its anonymous visibility
probe got HTTP 429 (anonymous API rate limit on the runner) on both attempts, so it could not observe; classified as
environment, not a visibility change: the same probe passed in the matrix run 49022268448 on the same head, and no
release visibility was changed by INT05.

## 8. Remaining Personal V1 obligations

`RESOURCE_ADMISSION_HANDOFF.md` (this folder): no shared Resource Admission exists in the combined product; bounded
scope RA-1..RA-5 inside the existing host/job layer, plus the owner-run Semantic activation items.
