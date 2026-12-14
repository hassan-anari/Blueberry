# PH09-PKG-I03 — Restricted package acquisition boundary

Status: **RESTRICTED-PACKAGE-DISTRIBUTION-READY-FOR-PROMOTION** (2026-12-12, +03:30). Engineering records only. No new repository, visibility change, publication, weights, reissue, production signing or deployment.

## 1. Defect (identified by the owner, accepted)
In I02, the job `package-release-recovery` in `phase05-director-studio.yml` downloaded restricted Draft Release assets and uploaded them as the Actions artifact `director-release-recovered-packages`, with 1-day retention. The repository is public, and Actions artifacts can be downloaded by any signed-in user with read access. So the hand-off moved restricted bytes into **less-restricted storage**. Short retention is not access control.

The same review found three more downstream copies of the same class in that workflow:
- `director-combined-kit`: canon plus GPU runtime 0.7.0.
- `director-combined-testkit`: `dist/rt` and `dist/fake` held the runtime and the test doubles.
- `director-combined-engineering-win64`: the deliverable embedded the kit.

`director-combined-packages-0.8.2` also re-uploaded the reused canon bytes in reuse mode.

## 2. Correction (final checkpoint `a5a566d1`)
- **No hand-off artifact.** The job `package-release-recovery` is removed. Each job that consumes restricted bytes recovers them itself, directly from the Draft Releases. This covers windows-engine (canon and runtime), windows-studio (canon, runtime, doubles, kit, 0.8.1) and windows-baseline (canon, 0.8.1). The tool is `packaging/distribution/recovery/director/stage_from_release.py`. It verifies each asset against the release record, the inventory and the workflow pins (`CANON_SUMS`, `PACK_CANONICAL_SUMS`, `RT_SUMS`, `FAKE_SUMS`, `HIST_081_SUMS`). It builds the kit locally from the same rules as the engine job, and its file bytes are identical to the I02 kit. It prints names and digests only.
- **No restricted bytes in any artifact:**
  - `director-combined-kit` is no longer uploaded.
  - `director-combined-testkit` carries only this run's freshly built TEST identity (`dist/test`). The accepted packs 1.0.1 that `package.py` places beside it are excluded; consumers restore them from the drafts (`--parts packs --packs-into tk/test`). The first I03 gate run, 48966011546, caught exactly this: its `restricted-boundary` job FAILED on 6 pack files in the testkit. That proves the gate fires, and the fix followed.
  - `director-combined-packages-0.8.2` is uploaded only for a **newly produced** candidate (produce mode, `CANON_RUN_ID` empty), without the accepted packs. The reused accepted bytes never travel.
  - The engineering deliverable carries `engineering/director/ACQUIRE_PACKAGES.txt` instead of packages.
  - `ph09-pkg-preserve.yml` refuses `preserve_director`, because a new plaintext Director bundle would be a readable artifact. The FP32 text-only preservation stays.
- **Gate.** The new job `restricted-boundary` downloads every artifact of the run. It fails if any file, including members of nested zips, equals a restricted asset digest. It also runs the workflow trust check below. Its tool is `packaging/distribution/check_restricted_boundary.py`, which uses only the public digests in `releases.v1.json` and needs no token.

## 3. Credential and workflow safety
- **Privileged jobs.** These have `contents: write` (GitHub serves drafts only to push access, even for GET):
  - `phase05-director-studio.yml`: windows-engine, windows-studio, windows-baseline.
  - `ph09-pkg-release-access.yml`: push-access, release-recovery-drill.
  - Their triggers are `push` (to owner branches) and `workflow_dispatch` only, and both require write access. **No `pull_request` or `pull_request_target` trigger** exists for them, so fork and PR code never runs with the token. `check_restricted_boundary.py workflows` enforces this in CI.
- **Token scope.** In the Director jobs, `GH_TOKEN` is passed **only** to the recovery step. That step runs the tooling from a separate checkout of the workflow's own commit (`_trusted`, `ref: github.sha`), never from the code under test (`inputs.ref`). It is also guarded by `github.event_name != 'pull_request'` and the repository name. Build and test steps get no token in their environment.
- **No persisted credentials.** Every checkout in the privileged workflows uses `persist-credentials: false`, so `.git/config` holds no token.
- **No credentials in products.** The application, manifests, packages, deliverable and release assets hold no credential. Acquisition stays owner-side; see section 5.

## 4. Retained plaintext package artifacts (I03 inventory)

> **PH09-PKG-I04 (D-CLEAN executed 2026-12-12):** 13 of these 19 are deleted; 16514246940, 16514311812 and 16456518930 are BLOCKED by run-id consumers until PR #130 promotion; 16429669848, 16438076294 and 16431312166 are retained as irreplaceable. A further 39 restricted-only copies were deleted and 159 are retained. Ledger: `packaging/distribution/artifact_custody.v1.json`; record: [I04_CUSTODY_CLOSURE.md](I04_CUSTODY_CLOSURE.md). Caches are now covered too (section 4 of that file).
**Method.** I downloaded each artifact created by the PH09 preservation and recovery workflows and by the two I02 Director gate runs, plus the accepted source artifacts. I scanned every file, including members of nested zips, against the restricted asset digests. Expiry times are GitHub's.

| Artifact ID | Name | Role | Restricted content | Expires |
|---|---|---|---|---|
| 16610960984 | `director-combined-engineering-win64` | I02 Director gate output, run 48957813238 | 4 archives / 12 files | 2027-03-12T09:28:07Z |
| 16610705708 | `director-combined-packages-0.8.2` | I02 Director gate output, run 48957813238 | 3 archives / 11 files | 2027-03-12T09:28:07Z |
| 16610536104 | `director-combined-kit` | I02 Director gate output, run 48957813238 | 4 archives / 12 files | 2027-03-12T09:28:07Z |
| 16610456603 | `director-combined-testkit` | I02 Director gate output, run 48957813238 | 5 archives / 20 files | 2027-01-11T09:43:01Z |
| 16609918024 | `director-release-recovered-packages` | I02 hand-off (the defect; run 48957813238) | 6 archives / 27 files | 2026-12-13T09:40:49Z |
| 16609174321 | `director-combined-engineering-win64` | I02 Director gate output, run 48955623139 | 4 archives / 12 files | 2027-03-12T09:03:58Z |
| 16608567293 | `ph09-director-preservation-bundle` | I02 preservation bundle (Director, run 48954964663) | 5 archives / 31 files | 2027-03-12T08:56:42Z |
| 16608333959 | `director-combined-testkit` | I02 Director gate output, run 48955623139 | 5 archives / 20 files | 2027-01-11T09:09:41Z |
| 16608254165 | `director-combined-kit` | I02 Director gate output, run 48955623139 | 4 archives / 12 files | 2027-03-12T09:03:58Z |
| 16608209334 | `director-combined-packages-0.8.2` | I02 Director gate output, run 48955623139 | 3 archives / 11 files | 2027-03-12T09:03:58Z |
| 16514311812 | `director-combined-kit` | accepted source (kit; T-1 fallback by ID) | 4 archives / 12 files | 2027-03-11T11:04:31Z |
| 16514246940 | `director-combined-packages-0.8.2` | accepted source (0.8.2 canon, I01 inventory) | 3 archives / 11 files | 2027-03-11T11:04:31Z |
| 16456518930 | `director-combined-packages-0.8.1` | accepted source (0.8.1 control; HIST_081 fallback) | 3 archives / 9 files | 2027-03-10T21:01:46Z |
| 16438076294 | `ph06-issued-engineering-bundle-gh-int01` | accepted source (Media/ASR bundle; T-2 drill) | 4 archives / 21 files | 2027-03-10T18:16:07Z |
| 16431669912 | `ph06-gh02-media-packages-win64` | accepted source (Media inner; T-2 pin) | 2 archives / 6 files | 2027-01-09T17:34:52Z |
| 16431312166 | `int01-subtitle-rules-accepted-bb.subtitle-1.1.0` | accepted source (Subtitle/font/tpl) | 3 archives / 9 files | 2027-03-10T17:03:15Z |
| 16429669848 | `director-gpu-packages` | accepted source (GPU 0.7.0 primary + doubles) | 5 archives / 31 files | 2027-01-09T16:55:24Z |
| 16425675775 | `ph06-gh02-asr-package-win64` | accepted source (ASR inner) | 1 archives / 3 files | 2027-01-09T16:02:18Z |
| 16423014801 | `ph06-gh02-media-packages-win64` | accepted source (Media inner) | 2 archives / 6 files | 2027-01-09T15:55:50Z |

**Contain no package bytes:**
- All `ph09-evidence-*` artifacts: logs, digests and pins.
- `director-studio-evidence-*` and `director-combined-evidence-win64`. The only match is the combined-index `packages.json`, which is digest metadata.
- `semantic-model-fp32` 16437793813 and its copy 16608995959: text-only measurement evidence, also stored as the evidence draft.

The Linux sanitizer evidence artifacts (about 117 MB) build only a local engineering identity that is never issued. They were not scanned.

**Access property (verified).** Run 48966260350, job `historical-artifact-access`: anonymous zip download is refused, and a read-only token (`actions: read`, no push access) is served the zip (302). So these artifacts are **less restricted than the Draft Releases**, as the owner's cited GitHub documentation states.

**Classification:**
- **Historical engineering artifacts:** the nine accepted source artifacts. They predate the D-ARC decision and are the evidence the drafts were transferred from.
- **Restricted-acquisition leakage:**
  - I02 preservation bundle 16608567293.
  - The I02 hand-off 16609918024, which expires 2026-12-13 13:10 +03:30.
  - The I02 Director gate outputs from runs 48955623139 and 48957813238.

The corrected path creates neither class.

**Disposition.** Nothing is deleted by this task. Once the owner confirms durable recovery from the drafts, the owner may authorize either of two actions. The first deletes the leakage artifacts. The second deletes the accepted source artifacts or lets them expire, because they are no longer recovery sources. Older Director, Subtitle, Product and Media kit artifacts from earlier workstreams (for example `director-combined-kit`, `phase06-subtitle-studio-kit`, `product-i02-live-kits`, `ma06-studio-kit`) are the same class. They were **not enumerated** here and belong to the same cleanup decision.

## 5. Acquisition (unchanged in principle)
The owner runs an authenticated download with their own CLI credential, then imports locally with the existing `bbf_pkg_import`. See RELEASE_STORE_AND_ACQUISITION.md section 4. For the Director engineering kit:
`GH_TOKEN=$(gh auth token) python3 packaging/distribution/recovery/director/stage_from_release.py --root <tmp> --parts canon,rt,kit`
Then copy `<tmp>/kit/*` to `engineering/director` next to `blueberry.exe` and use **Install engineering packages**.

## 6. Verification
See HANDOFF.md, section "I03 verification".
