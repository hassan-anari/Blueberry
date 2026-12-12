# PH09 package distribution: HANDOFF

**PH09-PKG-I04 status: READY-FOR-FINAL-RESTRICTED-PACKAGE-PROMOTION** (2026-12-12, +03:30). Record: [I04_CUSTODY_CLOSURE.md](I04_CUSTODY_CLOSURE.md).

## I04 checkpoint and verification
- **Final executable/workflow checkpoint:** `de05a8835ed92214634b9fb0079498ff406ca4a4` (first I04 checkpoint `95e69400`: release-only Director recovery, produce mode fails closed, Semantic adoption, storage checks, custody ledger; `de05a883`: cache ratchet and final ledger). Later commits are records only.
- D-CLEAN executed: 52 artifacts deleted (13 of the 19 + 39 bounded-inventory copies), 6 of the 19 retained/blocked, 159 other restricted-bearing artifacts retained (ledger `packaging/distribution/artifact_custody.v1.json`). C-1 caches 12012081031, 12011506507, 12010710666 deleted and absent.
- Semantic: `runtime.semantic-ort` 1.32.0-bb.1 adopted byte-for-byte into `pkg/runtime.semantic-ort/v1.32.0-bb.1` (draft 479430840); authoritative plugin `2b90e559ed365f42…1b00` (the brief's `…ed365e42…` is refused). Not D4, not activation.

| Run | What | Result |
|---|---|---|
| **48973941499** | ph09-pkg-release-access @ harness of `de05a883` | **success, 4/4 jobs.** Anonymous and read-only: 17/17 drafts hidden; push: 17/17 visible. VERIFY-ALL 17 drafts / 88 assets. Media drill (tampered and wrong-digest REFUSED), Director drill, FP32 evidence text-only, **Semantic runtime recovered from 479430840: digests, members, TEST signature valid, tampered manifest REFUSED, no weights.** Workflow check PASS (legacy caches reported). **custody-audit PASS**: 52 deleted artifacts 404, 35 artifacts created after the cutoff scanned clean, all caches allowlisted or reported, C-1 caches ABSENT |
| 48973941567 | ph09-pkg-preserve @ same harness | success (media bundle drill, FP32 evidence; Director job removed) |
| **48973924089** | phase05-director-studio @ `de05a883` (dispatch) | **success, all 6 jobs.** Engine: `RESTRICTED RECOVERY OK (canon,rt)`, artifact fallbacks gone (Draft Release only source), dir_tests 208/0, test_packaging 20/0. Studio: recovery `packs,canon,rt,kit,hist081`, ds_lifecycle 42/0, dir_host_gpu suites 0 failures. Baseline: `canon,hist081`, ds_lifecycle 4/0. All GATE PASS. Linux ASan+UBSan success. **restricted-boundary: 1858 files, 48 restricted digests (now incl. Semantic DLLs and FP32 pin), 0 hits; workflow check PASS.** Artifacts: evidence, engineering deliverable without packages, 350 KB TEST testkit only |

- Reused from I03 unchanged: run 48967828394 acceptance for the executable paths (no engine, Studio or package code changed in I04).
- Baseline `phase03/integration` moved to `bbbab5af` (UX promotion; no PH09 path touched). Not merged here, not advanced.

---

**PH09-PKG-I03 status: RESTRICTED-PACKAGE-DISTRIBUTION-READY-FOR-PROMOTION** (2026-12-12 15:15 +03:30).
PH09-PKG-I02 (READY-FOR-SAME-REPOSITORY-PACKAGE-DISTRIBUTION-PROMOTION) is superseded on the access boundary by I03. See [RESTRICTED_BOUNDARY.md](RESTRICTED_BOUNDARY.md).

## I03 checkpoint and verification
- **Final executable/workflow checkpoint:** `a5a566d1bac9c251a2fc4d5b5bc2c6d1d080861a`. It holds `phase05-director-studio.yml`, `stage_from_release.py` and `check_restricted_boundary.py`. `ph09-pkg-release-access.yml` and `ph09-pkg-preserve.yml` were last changed in `d4ba5adb` and `a29b11a7`. Later commits are records only.
- I03 commits:
  - `a29b11a7`: per-job recovery, trusted tooling checkout, no persisted credentials, boundary gate, Director preservation disabled.
  - `d4ba5adb`: historical artifact access probe and records.
  - `a5a566d1`: packs kept out of the testkit and produced-canon artifacts.

| Run | What | Result |
|---|---|---|
| 48966011546 | phase05-director-studio @ `a29b11a7` | Windows and Linux jobs **success**. `restricted-boundary` **FAILURE**: 6 accepted pack files found in `director-combined-testkit`. The gate fired as designed, and `a5a566d1` fixed the leak |
| **48967828394** | phase05-director-studio @ `a5a566d1` (dispatch) | **success, all 6 jobs.** Engine: `RESTRICTED RECOVERY OK (canon,rt)`, CANON+PACK 9/9, RT 3/3, FAKE 2/2, fallback steps skipped, dir_tests 208/0, test_packaging 20/0. Studio: recovery `packs,canon,rt,kit,hist081`, ds_lifecycle 42/0, ds_studio_ui 194/0 and 45/0 (GPU park). Baseline: `canon,hist081`, ds_lifecycle 4/0. All three GATE PASS. **restricted-boundary: 1858 files scanned, 0 hits; workflow check PASS** |
| 48966011641 / **48966260350** | ph09-pkg-release-access @ harness of `a29b11a7` / `d4ba5adb` | **success**: drafts hidden from anonymous and read-only callers, visible with push. VERIFY-ALL 16 drafts / 83 assets. Media drill PASS (tampered and wrong-digest REFUSED). Director pinned digests OK. 0.8.1 control and FP32 text-only checks PASS. Workflow check PASS. Historical artifacts: anonymous zip 401, read-only token 302 (downloadable) |
| 48966011610 / 48966260360 | ph09-pkg-preserve drills | success |

- The artifacts of run 48967828394 are evidence and logs, the engineering deliverable without packages, and the 350 KB TEST-identity testkit. There is no `director-combined-kit` and no `director-combined-packages-0.8.2`.
- **No publication:** the repository holds 17 releases, all drafts (16 store drafts plus the probe). No tag was created.
- `phase03/integration` is still `3e6a2517`, so no forward-merge was needed. It was not advanced.

**Earlier PH09-PKG-I02 status:** READY-FOR-SAME-REPOSITORY-PACKAGE-DISTRIBUTION-PROMOTION (2026-12-12 13:40 +03:30).
PH09-PKG-I01 (READY-FOR-PACKAGE-DISTRIBUTION-DECISIONS) records remain below in the linked files.
Engineering records and engineering Draft Releases only. Nothing was published, signed for production, activated, rebuilt or merged.

## Identity
- Branch `phase09/package-distribution-readiness`, Draft PR #130 → `phase03/integration`.
- Promoted baseline forward-integrated: `phase03/integration` @ `3e6a251760f2e2cc28b5b74516d53533f934c375` (PR #125 merged, unchanged at closure). Merge commit `db5331f6`. The PR #124 / #125 branches were not touched.
- I02 commits:
  - `1742bb7a`: T-2 pin and preservation workflow.
  - `feeab7a9`: T-1, FP32 pin and Director bundle pin.
  - `36ce1c33`: release store tool and access workflow.
  - `7da68dff`: 16 drafts recorded, release-source Director gate and drills.
  - `9077f6f0`: access-check rate-limit handling.
  - Records commit: see the PR description.

## Owner decisions (binding, 2026-12-12)
OWNER_DECISIONS.md D.0:
- Personal engineering use; same repository; no visibility or settings change.
- **D-ARC = same-repository Draft Releases.**
- D-GPU, D-EV and D-DIR approved and done.
- D-FP32 approved as a separate rebuild workstream.
- Licensing, codec and redistribution items deferred, not blocking.
- No public release, activation or production signing.
- No weights.

## Store
See [RELEASE_STORE_AND_ACQUISITION.md](RELEASE_STORE_AND_ACQUISITION.md). The record is `packaging/distribution/releases.v1.json`, mirrored in `package-inventory.v1.json` under `release_store`.
- 12 package drafts: bb.director 0.8.2 and 0.8.1, bb.materials.core 1.0.1, bb.assets.interior 1.0.1, bb.director.gpu.r3d 0.7.0, runtime.ffmpeg-min 8.1.4-bb.4 and bb.3, module.media 1.1.1, module.asr 1.1.0, bb.subtitle 1.1.0, font.base 1.0.0, bb.tpl.core 1.0.0.
- 2 fixtures: GPU test doubles and the Director 0.8.2 combined index.
- 1 evidence draft: FP32 measurement.
- 1 access probe.
- 83 assets in total.
- ASR model packages (weights) and the unrecoverable Semantic FP32 binaries are **not** stored. They stay identity-only.

## Verification (CI, 2026-12-12)
| Run | What | Result |
|---|---|---|
| 48955623139 | phase05-director-studio @ `feeab7a9`, T-1 kit-by-ID source | **success** (all jobs). kit = historical for all 3 files; GATE PASS |
| 48956691238 | access probe, before any package upload | anonymous 404 and push 200 as expected. The run is marked failure only because the read-only token answered 403 where 404 was expected; 403 is still a denial, so the criterion was widened |
| 48957813556 | access + release drills, 16 drafts | success. 3 anonymous answers were rate-limited, which led to the hardening below |
| **48959767206** | access + release drills @ `9077f6f0` | **success**: anonymous 16/16 hidden, read-only 16/16 hidden, push 16/16 visible. VERIFY-ALL 83 assets; Media drill PASS (check_issued 4/0, tampered and wrong-digest REFUSED); Director 14 pinned digests; 0.8.1 control; FP32 text-only |
| **48957813238** | phase05-director-studio @ `7da68dff`, **release source primary** | **success**, all 6 jobs. Fallback steps skipped. dir_tests 208/0, test_packaging 20/0, GATE PASS |
| 48954964663 | preservation (bundle 16608567293, FP32 16608995959) | uploads succeeded. The director-preserve drill step failed because it ran before the pin commit, so the run concluded failure |
| 48955632018 | drill-only after the pin | success |

Local checks:
- The upload pass verified every file pre-upload and after re-download.
- The idempotent rerun found 82 present and made 0 uploads.
- A mismatched-asset upload was refused.
- `verify_package_inventory.py` self-test PASS; offline RESULT OK.

## Fallbacks retained
These stay until the owner promotes the release source:
- The T-1 kit-by-ID (16514311812) and `CANON_RUN_ID` downloads in the Director gate.
- The Media bundle 16438076294 / `recover_from_bundle.py`.
- Director bundle 16608567293 and FP32 copy 16608995959, both expiring 2027-03-12 12:26.

With the drafts verified, letting these artifacts lapse loses no package. **No renewal is required.** Renew only to keep the fallback alive.

## Pending / next action
1. Owner review and promotion of PR #130 (I03).
1a. D-CLEAN: the owner decides on deleting the retained plaintext package artifacts (RESTRICTED_BOUNDARY.md section 4).
2. Optionally remove the artifact fallbacks after promotion, in a separate change.
3. D-FP32 rebuild workstream ([SEMANTIC_FP32_REBUILD_PLAN.md](SEMANTIC_FP32_REBUILD_PLAN.md)); its outputs go to new `pkg/` drafts in the same run.
4. Deferred owner and counsel items: D-SRC, D-ASR-GPL, D-CRT, D-FRIBIDI, D-LIC, D-PAT, D-WEIGHTS, D-SIGN.

## BB-PRODUCT-INT04 — promoted with Product Navigation (2026-12-12)

PR #130 (`de05a883` / records `a7d899a8`) was merged into the PR #127 candidate (merge `f3871634`) and promoted in one
fast-forward of `phase03/integration` with final candidate `ad3668e6`. phase06-ma-i01, phase06-subtitle-studio and
product-i01-integrated now recover their packages from the Draft Releases inside the consuming job
(`stage_from_release.py` parts `subtitle`, `media`) and carry the restricted-boundary job. Director artifacts
16514246940 / 16514311812 / 16456518930 / 16456417253 remain RETAINED (consumers on other branches). Record:
`docs/development/product/bb-product-i01/INT04_COMBINED_PROMOTION.md`.

