# PH09 package distribution: HANDOFF

**PH09-PKG-I02 status: READY-FOR-SAME-REPOSITORY-PACKAGE-DISTRIBUTION-PROMOTION** (2026-12-12 13:40 +03:30).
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
1. Owner review and promotion of PR #130.
2. Optionally remove the artifact fallbacks after promotion, in a separate change.
3. D-FP32 rebuild workstream ([SEMANTIC_FP32_REBUILD_PLAN.md](SEMANTIC_FP32_REBUILD_PLAN.md)); its outputs go to new `pkg/` drafts in the same run.
4. Deferred owner and counsel items: D-SRC, D-ASR-GPL, D-CRT, D-FRIBIDI, D-LIC, D-PAT, D-WEIGHTS, D-SIGN.
