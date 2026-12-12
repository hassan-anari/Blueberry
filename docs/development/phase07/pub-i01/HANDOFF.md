# PH07-PUB-I01 / I02 / INT01 / INT02 / INT03 — HANDOFF

Status: **READY-FOR-PUBLISHING-FINAL-ADMISSION** (PH07-PUB-INT03). Final executable
`42023cadc4310af705a77b7b0c446cc28433f40e` (adoption merge `5977244cd68d79e620ed1aca4dcfd49675b14343`, parents
`720f08e9` + `416fc06f`, plus a workflow-only commit). Records: the docs-only `[skip ci]` commit after it. Draft PR
[#120](https://github.com/hassan-anari/Blueberry/pull/120) into `phase03/integration`, still Draft, not merged.

## PH07-PUB-INT03 summary
- **Adopted** the canonical emission boundary of PR #119 at the corrected checkpoint `44df926b` (records `416fc06f`,
  acceptance comment 7650373473) by a genuine merge, following CONSUMER_ADOPTION.md §2: three rows in
  `bb_stg_emit_classes.c` (`publication_draft`, `publication_asset`, `publication_asset_unresolved`); E1/E2/E3 Publishing
  predicates, `BB_STG_PUB_EMIT_HOLD_SQL` and `bb_stg_local_dependency_check` removed; canonical interface untouched.
  EMISSION_ADOPTION.md.
- **Product behaviour preserved:** unresolved (writes durable, ops held `ownership_unresolved`, link refused with
  `publication_asset_unresolved`), Keep on this device (marker wins, held `local_only`, never sent), Allow it to sync
  (held ops released unchanged in `seq` order); resolution, reserved `pubown/`, atomic attach, structural references,
  linked-write guards, schema immutability, duplicates, hashtags, ordinary assets and free text unchanged.
- **Verification:** test_pub_boundary 736/0 (release 707/0) with INT03-C; canonical emit suites 65/0, 108/0, 51/0;
  storage 30/30, UI 45/45 under ASan/UBSan/LSan; negative controls 45/45 detected. CI on `42023cad` all success:
  phase07-pub-i01 49000326332, phase03-build 49000471343 (76/76, 186/186, 186/186), phase03-win-e2e 49000326317, phase03-e2e 49000326289,
  contracts-v1 49000326282. ACCEPTANCE.md, PH07-PUB-INT03.
- **Contracts:** PUB-CR-01/02 NOT ADMITTED. No contract, pin, server, provider, Native 1.7.0, Analytics, Discovery or
  baseline change.

## Remaining blockers (owner steps, not Publishing defects)
1. Final combined consumer integration onto `phase03/integration` (coordinated after this handoff; PR #120 is `dirty`
   against the moved base; not forward-integrated here by instruction). The pull_request runs will build that merge ref.
2. Publishing final admission decision, including PUB-CR-01/02 (NOT ADMITTED) and G-OWNER (owner visual sign-off).
3. Known limitations carried: PUB-F01 residual (Persian-first hashtag paragraph under UAX #9), local sanitizer host is
   aarch64 Linux (Windows covered by CI), CI artifacts expire 30 days after the runs (about 2027-01-11).

---
## (record) PH07-PUB-INT02 status
PUBLISHING-MODULE-CLOSURE-COMPLETE on `688ee4310c7c9036811e220150333b44661dc18d`; superseded by INT03 above.

## PH07-PUB-INT02 summary
- **Legacy ownership boundary.** Verified on `bb431339`: a pre-INT01 unmarked export used by an existing local draft was
  queued and pushed on a later link. Now `bb_sync_link` refuses (`publication_asset_unresolved`, EN/FA), its ops are held,
  nothing is adopted or deleted, and only the user resolves it in the composer: Keep on this device (ownership marker by
  `user_resolution`) or Allow it to sync (baseline). Admitted `bbf_asset_register` and every unreferenced asset unchanged.
  Files: `src/storage/bb_stg_policy.{h,c}`, `bb_stg_sync.c`, `bb_stg_outbox.c`, `bb_stg_assets.c`, `bb_storage_pub.h`,
  `bb_stg_pub_stub.c`, `src/ui/bb_publish.{h,c}`, `bb_shell_publish.c`, `bb_shell_workspace.c`, `bb_shell_priv.h`, EN/FA,
  `tests/ui/test_pub_boundary.c` (INT02-L), workflow markers.
- **Negative controls:** 41/41 detected (I02 set re-run, the 20 INT01 controls left open, 11 INT02 controls incl. NC-L0
  reproducing the `bb431339` leak). ACCEPTANCE.md §3.
- **Local ASan/UBSan/LSan:** test_pub_boundary 666/0 (release `-O3 -Werror` 637/0), 26/26 storage/QA, 38/38 UI suites,
  overlay 113/0.
- **CI on `688ee431` (push):** phase07-pub-i01 48955464188, phase03-build 48955464161 (179/179, 179/179, 75/75),
  phase03-win-e2e 48955464224, contracts-v1 48955464181 — all success, attempt 1. ACCEPTANCE.md §6.
- **Emission adoption:** not available; exact requirements and the adoption change in `EMISSION_ADOPTION.md`. Publishing
  has one predicate (`BB_STG_PUB_EMIT_HOLD_SQL`) at the three existing emission sites and created no second filter.
- **Contracts:** PUB-CR-01/02 NOT ADMITTED (CONTRACT_PROPOSALS.md, INT02 item + requirement 7). No `contracts/`, server,
  pin, provider or promotion change.

## Next action (INT02)
1. Owner: forward-integrate PR #120 onto `phase03/integration` `3e6a2517` (moved after the `bb431339` PR runs; PR is
   `dirty`), then let the pull_request runs build the merge ref.
2. Storage owner: land the canonical emission filter per `EMISSION_ADOPTION.md` §3. Then Publishing applies §4 (replace
   the three call sites, re-target NC-B1a/B1b/L2, verify) and returns READY-FOR-PUBLISHING-FINAL-ADMISSION.
3. Independent acceptance of INT01 + INT02 on `blueberry-pub-i01-win64-688ee4310c7c`. Artifacts expire 30 days after
   the run (about 2027-01-11).

---
## Earlier record (I02 / INT01)

## Checkpoints (remote, verified)
| Remote SHA | Content | CI |
|---|---|---|
| `a8f201a613b5e31c8b7f967d1c7c8792e7b70ea2` | plan + handoff (no code) | [skip ci] |
| `f07c43bf95da4e49c315f2d43f8c732d4f0e6463` | cp1: bb_publish model, SOC-02/SOC-03 views, router/shell wiring, EN/FA catalog (unverified) | [skip ci] |
| `535da74818acdd3e1b2be732a474786d6416add3` | cp2: test_ui_publish PUB-T01..T13 (209 checks) | [skip ci] |
| `e8c2ec0a53ec59f18e3d23ea401dd1ecfe3a5203` | cp3: Win32 window evidence test, phase07-pub-i01 workflow, phase03-build branch trigger, contract proposals — **final executable source** | all green |
| `c8c2f631acc7339a619122f81027d3f9c541e08c` | I01 docs only: ACCEPTANCE.md, HANDOFF.md | [skip ci] |
| `11a8b8eb` … `97611e49` (6 commits) | I02 implementation pushed in parts through the GitHub API (argument limit 128 KiB) | [skip ci] |
| `9986dd97f357619717a099eda3c1ee29ccc65b46` | I02 implementation complete: QA-B1 sync exclusion, QA-B2 atomic attach + orphan adoption + deleted-content refusal, QA-M1 one live draft + resolution, PUB-F01, PUB-F02, test_pub_boundary, workflow | release build failed (`-Werror` in the test only) |
| `0037a859786b7459da601565749a245914a1a417` | I02 release `-O3 -Werror` fix in `tests/ui/test_pub_boundary.c` — **final executable source** | all push runs green |
| (this commit) | I02 records only: CONTRACT_PROPOSALS.md, ACCEPTANCE.md, HANDOFF.md | [skip ci] |

## Completed (I01)
- `src/ui/bb_publish.{h,c}` (model, draft body, readiness, verification), `src/ui/bb_shell_publish.c` (SOC-02/SOC-03),
  router/shell/PLAN-04 wiring, EN/FA strings.
- `tests/ui/test_ui_publish.c` (209 checks) and `tests/ui/test_ui_publish_window.c` (34 checks, 16 captures, 6 UIA).
- `.github/workflows/phase07-pub-i01.yml` with separate deliverable and evidence artifacts.
- PLAN.md, CONTRACT_PROPOSALS.md (PUB-CR-01/02, NOT ADMITTED), ACCEPTANCE.md (test matrix per required case).

## PH07-PUB-I02 completed
- `src/storage/bb_stg_policy.{h,c}`: local-only classification of publication drafts and attached exports, write
  refusals while linked/paused, dependency refusal, schema immutability, one live draft per content, asset binding
  check, deleted-content refusal. `bb_stg_sync.c` (link never queues local-only, link dependency check, push claim
  holds their ops), `bb_stg_outbox.c` (Phase 02 claim holds them), `bb_stg_assets.c` (idempotent registration per
  content file, orphan adoption).
- `src/ui/bb_publish.{h,c}`: attach in one transaction, `out_existing`, `bb_pub_drafts_of` / `bb_pub_draft_resolve`,
  `bb_pub_paragraphs`. `src/ui/bb_shell_publish.c`: duplicate-draft resolution panel, per-paragraph preview.
  `bb_ui_kit.{h,c}`: `bb_fit_text` bounded tile names. EN/FA strings (`pub.dup.*`, `pub.err.local_dependency`, …).
- `tests/ui/test_pub_boundary.c` (235 checks with fault injection), `.github/workflows/phase07-pub-i01.yml` (7 suites,
  PB markers required). CONTRACT_PROPOSALS.md PUB-CR-01/02 updated with the exact ownership, uniqueness, sync
  exclusion, recovery and cross-device boundaries (still NOT ADMITTED).

## Final CI, PH07-PUB-I02 (source `0037a859786b7459da601565749a245914a1a417`)
| Workflow (event) | Run | Job | Conclusion |
|---|---|---|---|
| phase07-pub-i01 (push, head-exact) | [48798798876](https://github.com/hassan-anari/Blueberry/actions/runs/48798798876) | [PUB-I01 Windows x64 release](https://github.com/hassan-anari/Blueberry/actions/runs/48798798876/job/150030940115) | success |
| | | [PUB-I01 Windows x64 debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48798798876/job/150030940435) | success |
| phase03-build (push, head-exact) | [48798798932](https://github.com/hassan-anari/Blueberry/actions/runs/48798798932) | [Windows x64 release](https://github.com/hassan-anari/Blueberry/actions/runs/48798798932/job/150030940689) — 167/167 ctest | success |
| | | [Windows x64 debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48798798932/job/150030940248) | success |
| | | [Windows x64 stubs](https://github.com/hassan-anari/Blueberry/actions/runs/48798798932/job/150030941193) — 70/70 ctest | success |
| phase03-win-e2e (push) | [48798798852](https://github.com/hassan-anari/Blueberry/actions/runs/48798798852) | [Windows desktop <-> real backend over TLS](https://github.com/hassan-anari/Blueberry/actions/runs/48798798852/job/150030940597) | success |
| contracts-v1 (push) | [48798798835](https://github.com/hassan-anari/Blueberry/actions/runs/48798798835) | [contracts](https://github.com/hassan-anari/Blueberry/actions/runs/48798798835/job/150030944267) | success |

All attempt 1. Counts from the evidence: phase07-pub-i01 release and debug-asserts both report test_pub_boundary 235/0
(debug-asserts) / 220/0 (release, fault-injection cases compiled out), test_ui_publish 210/0, test_ui_publish_window
34/0 (16 captures, 6/6 UIA walks), test_ui_content 155/0, test_ui_content_bounds 1282/0, test_ui_router 379/0,
test_ui_i18n 3823/0; 7/7 suites, every PUB-T and PB marker present.

**Pull-request runs.** No pull_request runs started for `0037a85`. While this branch was being pushed,
`phase03/integration` moved to `33631e17` (BB-PLAN-BRAND-INT01, including the Agent lifetime fix `6432b12a`), and
PR #120 now conflicts with it (`mergeable_state: dirty`). The conflicts are in 10 files: `phase03-build.yml`,
`phase03-win-e2e.yml`, `src/ui/CMakeLists.txt`, `bb_router.c`, `bb_shell.c`, `bb_shell_content.c`, `bb_shell_priv.h`,
`tests/ui/CMakeLists.txt`, `test_ui_content.c` and `test_ui_router.c`. The last PR-event runs were on the merge ref
of `9986dd97`, whose product source is identical to `0037a85` (the two differ only by 3 lines in
`tests/ui/test_pub_boundary.c`). Their results were: phase03-win-e2e
[48795375685](https://github.com/hassan-anari/Blueberry/actions/runs/48795375685) success, phase03-e2e
[48795375696](https://github.com/hassan-anari/Blueberry/actions/runs/48795375696) success, server-ci
[48795375781](https://github.com/hassan-anari/Blueberry/actions/runs/48795375781) success, contracts-v1
[48795375741](https://github.com/hassan-anari/Blueberry/actions/runs/48795375741) success, and
qa-phase03-backend-validation [48795375821](https://github.com/hassan-anari/Blueberry/actions/runs/48795375821)
success. phase03-build [48795375622](https://github.com/hassan-anari/Blueberry/actions/runs/48795375622) failed with
the release `-Werror` failure described below.

**Failure fixed in this task (one distinct failure, one fix).** On `9986dd97`, phase07-pub-i01
[48795365318](https://github.com/hassan-anari/Blueberry/actions/runs/48795365318), phase03-build push
[48795365405](https://github.com/hassan-anari/Blueberry/actions/runs/48795365405) and phase03-build PR failed only in
the **release** build. `-O3 -Werror` rejected `tests/ui/test_pub_boundary.c`: `rc` is unused when fault injection is
compiled out, and the tile `cui_rect` may be used uninitialized. The release evidence zips were 7–8 KB, i.e. no tests
ran. This was reproduced with a local Linux Release build. `0037a85` fixes it (no product change); a local release run
gave 220/0, and all CI above is green. In the same push, phase03-win-e2e
[48795365374](https://github.com/hassan-anari/Blueberry/actions/runs/48795365374) and contracts-v1
[48795365292](https://github.com/hassan-anari/Blueberry/actions/runs/48795365292) succeeded.

Artifacts, digests, the sanitizer table and the negative-control table: ACCEPTANCE.md (I02 section). Deliverable
`blueberry-pub-i01-win64-0037a859786b` (zip `e5c7d3ab…ff07a`, `blueberry.exe` `8947f0f2…ded12`); evidence
`blueberry-pub-i01-evidence-release-1` (`9cbbb8a3…2b084b`) and `-debug-asserts-1` (`861d399f…a49952`).

## Known failures / limitations, PH07-PUB-I02
- Engineering evidence only. The Win32 captures and UIA walks run the shipped shell on a hidden native window in CI and
  are not the owner GUI gate (G-OWNER stays open). The build is unsigned and not a release. Media is synthetic.
- PR #120 conflicts with the current `phase03/integration` (`33631e17`, 10 files, listed in the CI section), so
  pull_request runs were not produced for `0037a85`. A rebase or merge of the branch onto the new base is an
  integration step for the owner; it was not done here.
- Publication drafts and attached exports are local-only until PUB-CR-01/02 are admitted. Linking a workspace does not
  carry them; once linked they stay on this device, read-only. A pre-I02 op queued for them stays held (visible in
  `held_ops`) and is never sent or discarded; no in-product purge exists.
- The link dependency check matches ids by substring in revision data (`instr`). It is conservative: it can only
  over-refuse, never leak.
- A pre-I02 orphan registry row is adopted only when the same file (same path string and SHA-256) is attached again.
  Otherwise it stays invisible, because no admitted API lists registry rows by content. Paths are not canonicalised.
  `bbf_asset_register` with a content id now answers the existing record (a behaviour change of the admitted v1.1.0
  function, recorded in PUB-CR-02).
- The duplicate-draft resolution lists at most 16 drafts (more: refused, all kept). Remote/adopt revisions do not
  pass the local uniqueness check; this is moot while drafts never sync. The duplicate-resolution UI is covered
  headlessly (PB-M1) but has no Win32 capture.
- PUB-F01 residual: a hashtag paragraph that starts with a Persian tag is one RTL paragraph, so its Latin tags show as
  `travel #kooch#` (standard UAX #9). The caption lines, the saved text and the copied text are correct.
- The local sanitizer run is Linux aarch64; the Windows CI runs are the authoritative final-source results. The
  sidebar focus scroll and G-OWNER stay tracked outside this gate (QA01).

## Next action (PH07-PUB-I02)
1. Bring PR #120 up to date with `phase03/integration` (`33631e17`; 10 conflicting files), then let the pull_request
   runs build the merge ref. This is an owner/integration decision; the branch was not rebased here.
2. Scoped independent re-acceptance of QA01 items 1–4 on `blueberry-pub-i01-win64-0037a859786b` and the evidence above.
3. Raise PUB-CR-01/02 at the next coordinated contract change. Track the hashtag-line bidi residual, PUB-F02 review,
   the sidebar focus scroll and G-OWNER in the UI backlog. Artifacts expire 2027-01-10.

---
## PH07-PUB-I01 record (source `e8c2ec0`, kept for the record)

### Final CI (I01) (source `e8c2ec0a53ec59f18e3d23ea401dd1ecfe3a5203`)
| Workflow (event) | Run | Job | Conclusion |
|---|---|---|---|
| phase07-pub-i01 (push, head-exact) | [48777264129](https://github.com/hassan-anari/Blueberry/actions/runs/48777264129) | [PUB-I01 Windows x64 release](https://github.com/hassan-anari/Blueberry/actions/runs/48777264129/job/149956245221) | success |
| | | [PUB-I01 Windows x64 debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48777264129/job/149956244631) | success |
| phase03-build (push, head-exact) | [48777264021](https://github.com/hassan-anari/Blueberry/actions/runs/48777264021) | [Windows x64 release](https://github.com/hassan-anari/Blueberry/actions/runs/48777264021/job/149956244526) — 166/166 ctest | success |
| | | [Windows x64 debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48777264021/job/149956244563) — 166/166 ctest | success |
| | | [Windows x64 stubs](https://github.com/hassan-anari/Blueberry/actions/runs/48777264021/job/149956243869) — 70/70 ctest | success |
| phase03-build (pull_request, merge ref 6ffceeff14ca) | [48777270980](https://github.com/hassan-anari/Blueberry/actions/runs/48777270980) | [release](https://github.com/hassan-anari/Blueberry/actions/runs/48777270980/job/149956268042) — 166/166 | success |
| | | [debug-asserts](https://github.com/hassan-anari/Blueberry/actions/runs/48777270980/job/149956267662) | success |
| | | [stubs](https://github.com/hassan-anari/Blueberry/actions/runs/48777270980/job/149956268060) | success |
| phase03-win-e2e (push) | [48777264028](https://github.com/hassan-anari/Blueberry/actions/runs/48777264028) | [Windows desktop <-> real backend over TLS](https://github.com/hassan-anari/Blueberry/actions/runs/48777264028/job/149956244427) | success |
| phase03-win-e2e (pull_request) | [48777271075](https://github.com/hassan-anari/Blueberry/actions/runs/48777271075) | [Windows desktop <-> real backend over TLS](https://github.com/hassan-anari/Blueberry/actions/runs/48777271075/job/149956267514) | success |
| phase03-e2e (pull_request) | [48777271179](https://github.com/hassan-anari/Blueberry/actions/runs/48777271179) | [e2e](https://github.com/hassan-anari/Blueberry/actions/runs/48777271179/job/149956267902) | success |
| server-ci (pull_request) | [48777271261](https://github.com/hassan-anari/Blueberry/actions/runs/48777271261) | [test](https://github.com/hassan-anari/Blueberry/actions/runs/48777271261/job/149956268427), [compose](https://github.com/hassan-anari/Blueberry/actions/runs/48777271261/job/149956268862) | success, success |
| contracts-v1 (push) | [48777264232](https://github.com/hassan-anari/Blueberry/actions/runs/48777264232) | [contracts](https://github.com/hassan-anari/Blueberry/actions/runs/48777264232/job/149956245309) | success |
| contracts-v1 (pull_request) | [48777271147](https://github.com/hassan-anari/Blueberry/actions/runs/48777271147) | [contracts](https://github.com/hassan-anari/Blueberry/actions/runs/48777271147/job/149956267884) | success |
| qa-phase03-backend-validation (pull_request) | [48777271079](https://github.com/hassan-anari/Blueberry/actions/runs/48777271079) | [qa](https://github.com/hassan-anari/Blueberry/actions/runs/48777271079/job/149956267847) | success |

All runs are attempt 1. No reruns, no failures, no source fixes were needed after `e8c2ec0`.

### Artifacts
SHA-256 is the GitHub artifact digest (SHA-256 of the artifact zip). The three PUB-I01 zips were downloaded and
`sha256sum` matched the digest exactly. Retention 30 days (expire 2027-01-10).

**Deliverable (runnable Windows x64 portable engineering build — unsigned, NOT a release):**

| Artifact | URL | SHA-256 (zip) |
|---|---|---|
| `blueberry-pub-i01-win64-e8c2ec0a53ec` (2,956,579 B) | https://github.com/hassan-anari/Blueberry/actions/runs/48777264129/artifacts/16520428180 | `d1a03d874867e1d9a6101cb5932a4041540adfaad929bc26a47d6e29a670f868` |

Contents: `blueberry.exe` (SHA-256 `01f43bb2fb49437ad4435a70c69822727fc799412b6275666ca3dd2616f741e1`, equal to
`runnable_exe.sha256` in the release evidence), `BUILD_CONFIG.txt`, `ENGINEERING_BUILD.txt`, `licenses/` (14 files),
`SHA256SUMS.txt`. No screenshots, logs or evidence. `--version` reports `source=e8c2ec0a53ec59f18e3d23ea401dd1ecfe3a5203`.

**Evidence (separate artifacts):**

| Artifact | URL | SHA-256 (zip) |
|---|---|---|
| `blueberry-pub-i01-evidence-release-1` | https://github.com/hassan-anari/Blueberry/actions/runs/48777264129/artifacts/16521730762 | `1e1609819250191a868a5ce2c7b10d94893f681e6858638142ac47e1bb4123f4` |
| `blueberry-pub-i01-evidence-debug-asserts-1` | https://github.com/hassan-anari/Blueberry/actions/runs/48777264129/artifacts/16518268580 | `bbb29378c4ad5468e0638a111cbd44f9a4b6b9fb1e9ae085c31bab597dc826bb` |

Each holds toolchain/configure/build logs, `ctest-pub.log` + JUnit, `pub_summary.txt`, 18 headless `ui/PUB_*.png`,
16 Win32 captures + 6 UIA walks + `manifest.tsv` in `ui-window-pub/`, the shell self-test (`ui-selftest/`, 55 shots,
17 UIA walks), smoke output and `SHA256SUMS.txt`.

Supporting artifacts of the same source (regression; not PUB-I01 deliverables):

| Run | Artifact | URL | SHA-256 (zip) |
|---|---|---|---|
| phase03-build push | `blueberry-ph03-win64-e8c2ec0a53ec` (phase03 build of the same SHA) | https://github.com/hassan-anari/Blueberry/actions/runs/48777264021/artifacts/16520781583 | `0a57ba650543416a71826472d2ff42b07d5c12307683b8e4fd2ac9ea4d2a630c` |
| phase03-build push | `blueberry-ph03-evidence-release-1` | https://github.com/hassan-anari/Blueberry/actions/runs/48777264021/artifacts/16521287602 | `063c038a94743f69f14f510e17ee05b38d1766210c73892f0ce705c4c078867d` |
| phase03-build push | `blueberry-ph03-evidence-debug-asserts-1` | https://github.com/hassan-anari/Blueberry/actions/runs/48777264021/artifacts/16521432943 | `45f574009beffe8c55cc3ad538b20439573ad38a63ce3a215f5f72c54cf299fc` |
| phase03-build push | `blueberry-ph03-evidence-stubs-1` | https://github.com/hassan-anari/Blueberry/actions/runs/48777264021/artifacts/16519312916 | `f7d4f94e3108d5ea496c648e0a5fd3a2ee59560263209102f8d97029a3aeb341` |
| phase03-win-e2e push | `phase03-win-e2e-evidence` | https://github.com/hassan-anari/Blueberry/actions/runs/48777264028/artifacts/16518694816 | `9791e2c90b4a8bbfb26b3abeb9fa5c3dbde285298c881fe87f1eef06847032a4` |
| phase03-e2e PR | `phase03-e2e-evidence` | https://github.com/hassan-anari/Blueberry/actions/runs/48777271179/artifacts/16519434817 | `9e9eac3e071fa2e342640bda58b8bea9f7ea7443b81191cc12935c9ed6ce5f42` |
| server-ci PR | `server-ci-evidence` | https://github.com/hassan-anari/Blueberry/actions/runs/48777271261/artifacts/16519944197 | `1f8ab4f5b05d30109e575dad827e5ed6e64be710ef0be6eced5ff97dbed7f03c` |
| contracts-v1 push | `contracts-v1-report` | https://github.com/hassan-anari/Blueberry/actions/runs/48777264232/artifacts/16519689053 | `2fc1b02ad71dd5264197d4ef588b7625a14d98800adc8ab4d3f77b19d47e3154` |
| qa-phase03-backend-validation PR | `qa-phase03-backend-validation-evidence` | https://github.com/hassan-anari/Blueberry/actions/runs/48777271079/artifacts/16518748524 | `317de5538ca412d758eec38a7327151d4c38b227f9415468d6ed8487f25b3750` |

### Gated / not admitted
Shown as BLOCKED rows or disabled controls. They are never simulated:
Instagram account connection, upload, scheduling, first comment, Stories publishing (DD-011 / BE-009 / SOC-01),
approval requests to a server (W-5), the server publication record (`PublicationRef`), linked-workspace draft sync,
AI caption suggestions.

Contract proposals, **NOT ADMITTED** (see `CONTRACT_PROPOSALS.md`): **PUB-CR-01** for the `blueberry.publication_draft.v1`
document body, and **PUB-CR-02** for the asset entity ↔ local registry binding by identical id. No `contracts/v1/**`,
public header or native contract version changed. contracts-v1 is green on push and PR.

### Known failures / limitations
No failing check. Limitations:
- Engineering evidence only. The Win32 captures and UIA walks run the shipped shell on a hidden native window in CI;
  they are not the owner GUI gate (G-OWNER stays open). The build is unsigned and not a release.
- Media is synthetic: a generated PNG gradient and opaque "mp4" bytes. Video frames are not decoded in the preview,
  which says so. Cover frame extraction is not implemented.
- The ASan/UBSan run (209/209, `test_ui_publish`) was done on Linux in an earlier sandbox at the cp2/cp3 source. It
  was not repeated in this session; the Windows CI runs above are the authoritative final-source results.
- PR-event runs build the merge ref `6ffceeff14ca` (e8c2ec0 merged into `phase03/integration`). Push runs are head-exact on `e8c2ec0`.
- Drafts are written only in never-linked local workspaces. Linked workspaces show drafts read-only until PUB-CR-01/02
  are admitted.
- Non-blocking findings from reviewing the screenshots (cosmetic, no data, authority or integrity effect; tracked for
  the next UI pass, not fixed here):
  - **PUB-F01:** In the phone preview, the whole caption takes one paragraph direction from its first strong character.
    In a Persian-first mixed caption, the English line shows its final period on the left, and the hashtag line
    reorders Latin tags under the RTL base (for example, `travel #kooch# …#`). The caption editor sets direction per line.
    The saved and copied text is exact in logical order (PUB-T04/T11); only the preview's visual order is affected.
  - **PUB-F02:** At 1600x1000, a long media filename (`travel-promo-final-r2.mp4`) overflows the selected media tile's
    outline. The "File missing" status chip is truncated with an ellipsis, and the full reason appears under the tiles.

### Reproduce
- Windows: `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBB_WERROR=ON -DBB_FETCH_DEPS=ON` (MSYS2 UCRT64,
  `tools/ci/msys2-ucrt64.lock`), `cmake --build build`, then
  `ctest --test-dir build -R "^(test_ui_publish|test_pub_boundary|test_ui_publish_window|test_ui_content|test_ui_content_bounds|test_ui_router|test_ui_i18n)$" -V`.
- Linux headless (ASan/UBSan, as previously run): `cmake -S . -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_FETCH_DEPS=ON
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer"`, build, then `ctest --test-dir build-asan -R test_ui_publish -V`
  (the window test is Windows-only).
- CI: push to the branch (paths in `phase07-pub-i01.yml`) or use workflow_dispatch.

### Next action
Independent acceptance (one focused pass) on `blueberry-pub-i01-win64-e8c2ec0a53ec` plus the evidence artifacts.
If it passes, ask the owner for scoped merge approval into `phase03/integration`. Track PUB-F01 (mixed-direction preview paragraph
direction) and PUB-F02 (media tile filename overflow) in the UI backlog. Raise PUB-CR-01/02 at the next
coordinated contract change. Artifacts expire 2027-01-10; record durable copies before then if needed.
