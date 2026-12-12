# BB-PRODUCT-INT04 — Combined Package Distribution and Product Navigation promotion

Status: **PACKAGE-DISTRIBUTION-AND-INTEGRATED-PRODUCT-NAVIGATION-PROMOTED** (2026-12-12, +03:30). Owner decision
(BB-PRODUCT-INT04): PR #130 (PH09 package distribution) and PR #127 (product navigation) combined into one candidate and
one promotion. No main merge, signing, activation, release, contract admission or production-trust change.

## 1. Identities

| | SHA |
|---|---|
| Promoted baseline (unchanged before the fast-forward) | `bbbab5af44a2ed1597f9cb8c06985f71f25066a3` |
| PR #127 INT03 candidate (accepted, comment 7651953313) | `f04112db0bf6e3541bba0eb9a18e5b5e6f61879d` |
| PR #130 executable/workflow · records | `de05a8835ed92214634b9fb0079498ff406ca4a4` · `a7d899a89a7c5d36a932ea3c1aea537405df9226` |
| Combined merge (parents `f04112db` + `a7d899a8`, verified by API) | `f38716346b0d07bae281f99ff9cf2f15d3422400` |
| Consumer boundary completion | `5969b7ab5d8f1180a557af709541d95a94fc93ea` |
| **Final executable/workflow candidate** (w05 trigger comment only) | **`ad3668e6cf8cdb779d94147785da13233af8245b`** |
| Records (this commit, docs only) | promoted head of `phase03/integration` |

Merge: merge base `3e6a2517`; no conflicts; each side's +/- line set against the merge base is carried unchanged
(sorted-diff comparison, 0 differences in both directions). No common history replayed, no force push, no package
identity recreated. Baseline ancestry: `bbbab5af` is an ancestor through `f04112db`.

## 2. I04 harness provenance (258e6177 vs de05a883)

Runs 48973941499 (ph09-pkg-release-access) and 48973941567 (ph09-pkg-preserve) ran on push to `ci/ph09-pkg-i02-harness`
at `258e617780b4d073024117dadfbaef60b60c0695`. That commit is a harness merge with parents `c9a1d2b7` (previous harness
tip) and `de05a883`, message "tree identical to de05a883", and its tree is `ae3132895027137e6e408b3d15845934bac1bb14`,
**byte-identical to the tree of `de05a883`** (verified via the Git Data API). So both runs executed exactly the
workflows and sources of `de05a883`, under a different commit identity; run 48973924089 (Director) is head-exact on
`de05a883` by dispatch. They are recorded as "tree-identical to de05a883 (harness commit 258e6177)", not head-exact.
In this task both workflows were re-run head-exact on the final candidate (§4).

## 3. Consumer changes (one acquisition implementation)

`packaging/distribution/recovery/director/stage_from_release.py` gains two parts on the same Draft Release store with the
same verification (release record + canonical inventory + workflow pins):

| Part | Packages | Pins |
|---|---|---|
| `subtitle` | bb.subtitle 1.1.0, bb.tpl.core 1.0.0, font.base 1.0.0 | `SUBTITLE_SUMS` = accepted run's `import/` sums of artifact 16424446582 (9 files incl. signatures) |
| `media` | runtime.ffmpeg-min 8.1.4-bb.4 + module.media 1.1.1 (`media/packages/<id>/`), module.asr 1.1.0 (`asr/module.asr/`) | `MEDIA_SUMS` / `ASR_SUMS` = SHA256SUMS of issued artifacts 16423014801 / 16425675775 |

Before the change the recovered bytes were compared locally with the retained sources: Subtitle 9/9 and Media/ASR 9/9
byte-identical to preservation 16431312166 / bundle 16438076294, Director `canon` byte-identical to run 48769611455
`director-combined-packages-0.8.2` (artifact 16514246940).

| Workflow | Change |
|---|---|
| phase05-director-studio | I04 release-only implementation, unchanged |
| phase06-ma-i01 | Windows job recovers `media,subtitle` (replaces bundle 16438076294 read; MA-06 kit packages from the release); `ma06-studio-kit` carries TEST key + samples only (pins checked equal to EXPECT_I02); before/after token confined to a download-only step |
| phase06-subtitle-studio | Windows job recovers `subtitle`; kit = TEST key + samples (pins checked equal to the accepted `import/` sums); engineering zip without packages + ACQUIRE_PACKAGES.txt |
| product-i01-integrated | Windows job recovers `canon,subtitle,media`; run-id download of 48769611455 and the bundle read retired; `product-i02-live-kits` = Subtitle TEST key + samples; Director identity checks as before; engineering build without packages + ACQUIRE_PACKAGES.txt + Subtitle TEST key/samples |

All three: `contents: write` only for the Windows consumer job (one GET-only recovery step, token in that step only,
tooling from a `_trusted` sparse checkout of the workflow commit, `persist-credentials: false`, skipped for
`pull_request`); no pull_request trigger; a `restricted-boundary` job scans every artifact of the run and the workflow
trust boundary. Unique non-package members (Subtitle TEST key `test-bb-subtitle-ci`, accepted sums, the Media drivers
and older identities in the bundle) stay in the retained artifacts 16431312166 / 16438076294 (Subtitle TEST key is
still read from 16431312166). Legacy automatic triggers: the four workflows on this tree run only on push to their
listed branches or dispatch; on this branch only product-i01-integrated (new version) and w05 run on push.

Owner acquisition: `packaging/distribution/recovery/acquire_integrated_engineering.py` (reads the gate pins from
`product-i01-integrated.yml`, calls stage_from_release) and
`docs/development/phase09/package-distribution/ACQUIRE_INTEGRATED_ENGINEERING_PACKAGES.txt`.

## 4. Verification on `ad3668e6` (one cycle; every run head-exact)

| Workflow | Run | Result |
|---|---|---|
| phase03-build (dispatch, ref) | 48979687729 | success |
| phase03-cr002-linux (dispatch, ref) | 48979690342 | success |
| phase03-e2e (dispatch, ref) | 48979692675 | success |
| phase03-win-e2e (dispatch, ref) | 48979694994 | success |
| phase03-w01-content | 48979705312 | success |
| phase03-w03a-calendar | 48979708227 | success |
| phase03-w05-brand (push) | 48979679584 | success |
| phase04-agent-ui (dispatch, ref) | 48979697550 | success |
| phase04-win-agent-e2e (dispatch, ref) | 48979699979 | success |
| phase04-m1-r01 | 48979710762 | success (attempt 2; attempt 1 job `Windows x64 debug-asserts` killed by its 60-min timeout inside CTest, normally ~20 min; m1-r01's code is identical to `f04112db`, where it passed; failed job re-run in the same run, not waived) |
| qa-phase03-backend-validation | 48979713349 | success |
| qa-phase04-agent-backend-validation | 48979715940 | success |
| contracts-v1 | 48979718596 | success |
| server-ci | 48979721336 | success |
| phase05-director-studio (dispatch, ref) | 48979702547 | success, 6/6 jobs incl. restricted-boundary |
| phase06-ma-i01 | 48979723953 | success, 5/5 jobs incl. restricted-boundary |
| phase06-subtitle-studio | 48979727132 | success, 4/4 jobs incl. restricted-boundary |
| product-i01-integrated (push) | 48979679518 | success, 4/4 jobs incl. restricted-boundary |
| ph09-pkg-release-access (access, recovery drills, custody-audit) | 48979729799 | success (attempt 2 of job `anonymous-and-read-only`; attempt 1 HTTP 429) |
| ph09-pkg-preserve | 48979732634 | success |

The four INT03-blocked workflows are among these and actually succeeded.

Boundary: every artifact of the four package-consuming runs and both PH09 runs re-downloaded and scanned with
`check_restricted_boundary.py artifacts` (nested zips): 0 hits in all 20 runs (Director 1920 files, ma-i01 408, subtitle-studio 347, product 295, release-access 14, preserve 6, m1-r01 1441, phase03-build 1393, w03a 1459, cr002 872, agent-ui 779, w01 455, w05 440, the rest small). Each of the four workflows' own
restricted-boundary job passed; workflow trust check PASS. Caches: 73 before and after, no key created during the cycle;
custody-audit (release-access) PASS.

Verified properties: N09 (test_ui_product_nav in four Linux configurations + Windows) and L00a–L07c 32/32 cases
(test_ui_product_live 53 checks, 0 failed) on release-recovered packages; F1/R1 cases L06d–L06o; UX03 focus lifetime
(cr002-linux ASan, phase03-build UX03 suite); INT02-F1 (ma_keyboard 10 traversals PASS, 83 screenshots); exact package
recovery (CANON+PACK 9/9, SUBTITLE 9/9, MEDIA 6/6, ASR 3/3, check_issued 6/0, ma_func 41/0, Director 6/6 jobs);
Semantic C-1 custody unchanged (custody-audit PASS, no `sem-*` cache).

The one infrastructure failure: ph09-pkg-release-access job `anonymous-and-read-only` first attempt got HTTP 429
(unauthenticated rate limit on the shared runner IP) for 12 drafts; rerun of that job (same run, same head) PASS.

## 5. Historical custody (E)

Not reopened: the 158 ambiguous artifacts. Kept: 16429669848 (expires 2027-01-09 20:25 +0330, two identities held
nowhere else), 16438076294, 16431312166.

Director artifacts 16514246940, 16514311812, 16456518930, 16456417253: **RETAINED**. The supported consumers on this
tree are removed, but workflows on other live branches still download them by run id 48769611455 / 48646656304, e.g.
`phase05/director-studio`, `phase05/director-admission-candidate` (push-triggered), `ph06-ms-int02-media-subtitle`,
`phase09/release-foundation` (also `phase09-release.yml`), `qa/phase05/ds-qa02` (`qa-phase05-ds-qa02-f4.yml`) and
fourteen other feature/probe branches based on older baselines. Deletion needs those branches retired or rebased onto
the promoted baseline (owner decision).
