# PH06-GH-INT01: Media/ASR integration closure

Status: **READY-FOR-MEDIA-ASR-PROMOTION**, pending scoped owner approval. Engineering test trust only. No activation, signing, deployment, public release or merge to `main`. Prepared 2026-12-10 (+0330).

## 1. Inputs (exact)

| Item | Identity |
|---|---|
| Baseline `phase03/integration` | `8fbe9f6da1a6635c669bf7589eaf3d89b60f6f83` (PH06-IJ-INT01) |
| Implementation PR #53 (records head) | `c29a9e2976e3de684752cbd26e8bf7155e279887` |
| Accepted executable | `ca21e7d0772193a2acfb7330c5e2435132d1a8bd`; `c29a9e29` adds only `R03_IDENTITY_CLOSURE.md` |
| Authoritative author CI | phase06-media-asr-adoption run **48604879717** @ `ca21e7d0`: 6/6 jobs green, Media 29/29, ASR 20/20, /Brepro 3 builds = 1 hash |
| Independent QA PR #56 | `3b802dd875f50ad5f6618bd18b4ac61557f03257`: `qa/phase06/media-asr/gh-qa03/VERDICT.md`, ENGINEERING ACCEPTANCE **Media GO, ASR GO** (test trust) |

## 2. Candidate

* Branch `integration/media-asr-int01` is a `--no-ff` merge of `c29a9e29` onto `8fbe9f6d`.
  * The merged tree is `17a9503a70877cc30f0384591b2cc9eb7fb8f8c4`, the same as the QA03 trial merge.
  * The merge adds 116 paths and modifies or deletes 0 baseline paths. No path overlaps Director, Subtitle or Semantic.
* One records commit follows, with no executable change. It adds:
  * this file;
  * `MEDIA_ASR_PRODUCT_TRACKING.md`;
  * `integrations/media_asr/issued/` (six issued manifest/signature JSON files and a README; no binaries, no weights).
* Engine sources, packaging guards, workflows, `src/`, `include/`, `contracts/`, `cmake/` and tests are byte-identical to the accepted `ca21e7d0` / `8fbe9f6d` trees.
* The exact candidate SHA and CI identities are recorded in the promotion PR description and on PR #53.

## 3. Bound package identities (`integrations/media_asr/tests/pins.json` → `issued`)

| Package | Manifest SHA-256 | Signature | Archive | Entry |
|---|---|---|---|---|
| runtime.ffmpeg-min 8.1.4-bb.4 | `9d9eb3eef6bc64d22f837c86892b0b533f24563734ba0908f5badf251eac816f` | `522bc7ed…9839` | `6921126d…3b50` | six DLLs = accepted 8.1.4-bb.3 |
| module.media 1.1.1 | `589837560a54d20443ad09f4d2d4350a8ed37907cafd35949ea2bb628e0ccd18` | `62d72ce3…d603` | `3da78ea4…5ff4` | `bb_media.dll` `70ae9d21…b4e3` |
| module.asr 1.1.0 | `6459b72e6aa3d62d704e4f63a85821885382115bc96b131fd6f9931559a7020e` | `92e9cc24…6c7d` | `a06bbf07…21af` | `bb_asr.dll` `cf5a7698…7d8b`: **issued artifact 16425675775 only, never rebuilt** |
| bb.asr.fa.shenava-rizeh-v1.5 1.5.0 | `17bfef4a3307f8ee82a93100f76d5fb6fb9e471b4db7b4aa95ffd48d6fbcc1b9` | `094d35b8…bf62` | `19321665…624e` | weights not stored |
| bb.asr.fa.shenava-rizeh-v1.6 1.6.0 | `7d9cd9fe10b359d555b1420b1b8e289f1367d4bba2b9395b9d73a3471848205c` | `624d9a12…a2d3` | `410e7942…d641` | weights not stored |
| bb.asr.fa.tinyasr-en-fa 2026.12.5 | `760bd60d1dc5732d9631040f9c147e31819758670a503d3952b8710702a9e10c` | `7a7fc9cf…0c4e` | `7100e398…8343` | weights not stored |

* The candidate's own CI re-delivers module.asr 1.1.0 from 16425675775 and must reproduce the other five identities byte for byte. `check_issued` refuses anything else.
* The /Brepro DLL `a85747fe…0195` is evaluation evidence only and is never packaged under 1.1.0.
* Historical identities are untouched and still refused as downgrades: runtime 8.1.4-bb.3, module.media 1.0.2, module.asr 1.0.0 / 1.0.1.
* The NOT FOR USE identities of `R03_IDENTITY_CLOSURE.md` §4 are kept, not deleted.

## 4. Preserved guards and evidence

* **Immutable issuance:** `make_packages.py` (model issuing revision `3ed2ee57`, `--module-package`, 1.1.0 rebuild refused), `reissue_media.py` (C-1), `check_issued.py`, T15 (`BBF_E_CONFLICT`).
* **Fixture regeneration (B-3):** `regen_asr_fixtures.py` from `google/fleurs @ 70bb2e84`, `set_pcm_sha256 92f05048…08d8`, plus the no-download guard.
* **Historical negative evidence:**
  * Red run 48602652701 is kept: T14 report-order bug, fixed in `ca21e7d0`.
  * The 12 earlier red adoption runs are kept.
  * The pre-guard run 48599159398 conflicting identities are kept (N-3).
  * The QA01/QA02 records are kept.
* **Evidence tags:**

| Tag | Target |
|---|---|
| `evidence/ph06-media-asr-pr53-head` | `c29a9e29` |
| `evidence/ph06-media-asr-accepted-exec` | `ca21e7d0` |
| `evidence/ph06-gh-qa03-media-asr` | `3b802dd8` (PR #56) |
| `evidence/ph06-media-pr39-head` | `56f7a924` |
| `evidence/ph06-asr-pr46-head` | `d623737e` |
| `qa/ph06-media-qa03-000e614a` (existing) | `000e614a` (PR #44, read by the adoption workflow) |
| `evidence/ph06-qa-asr-pr50-head` | `75ecc321` (PR #50) |
| `baseline/phase03-integration-pre-media-asr` | `8fbe9f6d` |

## 5. Artifact durability inventory (as of 2026-12-10)

The repository is public. Artifact retention is capped at 90 days. Binaries (FFmpeg LGPL, `bb_asr.dll` GPL-3.0-or-later) and model weights are **not** committed to Git, publicly released or redistributed.

| Dependency | Artifact id | Digest | Expires (+0330) | Read by |
|---|---|---|---|---|
| Accepted Media bb.3 / 1.0.2 packages (run 48328783730) | 16297403212 `G-MEDIA-packages-win64` | `95a705bc…9900` | **2027-01-08 18:23** | adoption workflow `MEDIA_RUN` (runtime DLL source) |
| ASR 1.0.1 test artifact (run 48352372352) | 16311140382 `phase06-asr-win64-test-artifact` | `220bf18c…06a1` | **2027-01-08 20:27** | adoption workflow (downgrade/negative cases) |
| Issued media packages (run 48585386164) | 16423014801 | `2e0fda64…f46b` | 2027-01-09 19:25 | C-1 reference |
| **Issued module.asr 1.1.0** (run 48585386164) | 16425675775 | `2b04c45b…1cc9` | **2027-01-09 19:32** | adoption workflow (B-2; only source of 1.1.0) |
| Final media packages + `ph_e2e.exe` (run 48604879717) | 16431669912 | `3e66e8cc…aa2b` | 2027-01-09 21:04 | deliverable |
| Final ASR package (= issued bytes) | 16433029875 | `6f04c1a7…0b50d` | 2027-01-09 21:08 | deliverable |
| Evidence media / ASR / Linux | 16433538443 / 16432414678 / 16433691237 | `9298df8b…dd2c` / `4c04a0c8…c9aa` / `6392f08c…33a4df` | 2027-01-09 / 2027-01-09 / 2027-03-10 | evidence |
| /Brepro evidence 1 / 2 / compare | 16431039610 / 16433061392 / 16434750195 | `a868e4b7…566e` / `ccfad6eb…6fc6` / `142dcafc…3334` | 2027-01-09 | evidence |
| `asr-fixtures` (run 48352372352) | 16309605737 | `4dd61b29…d1c2` | 2026-12-11 20:14 | **no longer a dependency** (B-3); not preserved |

**DUR-1 (interim, authorised): preservation bundle.** The candidate's CI harness re-downloads every non-expired dependency and deliverable above (excluding `asr-fixtures`). It verifies each zip against the digest above and re-uploads them unchanged as one Actions artifact with `retention-days: 90`. This keeps them in the same repository's access-controlled Actions storage: no new distribution, no Release, no weights. The bundle id and digest go on PR #53 and in the promotion record.

**DUR-2 (retention extension procedure; repeat while no private store exists):** within each 90-day window, at least 14 days before the bundle's expiry:
1. Dispatch the preserve job.
2. Download the previous bundle by id and verify its digest and every inner zip digest.
3. Re-upload with `retention-days: 90`.
4. Record the new id, digest and expiry on the tracking issue.

Never rebuild instead of preserving: module.asr 1.1.0 cannot be reproduced.

**DUR-3 (durable, owner decision, release-only gate):** an owner-controlled **private** store with immutability or legal hold, content-addressed by SHA-256. Examples are a private `Blueberry-artifacts` repository's releases or organisation object storage.
* It holds the three issued packages, `ph_e2e`, the evidence bundles, the FFmpeg n8.1.4 corresponding source, and the tinyasr GPL corresponding source.
* It holds no weights.
* Recovery: download by digest, run `check_issued.py` against `pins.json`, and verify the signatures with the test trust in `pins.json test_keys`.
* Public distribution waits for the legal gates and #80 R-1.

**DUR-4:** capture the three model manifests and signatures as text in `integrations/media_asr/issued/`. They are rebuilt in CI, never uploaded, and their identities are pinned.

**DUR-5:** before **2027-01-08**, switch the adoption workflow's run-id downloads (`MEDIA_RUN` 48328783730, 48352372352, 48585386164) to the digest-verified preservation bundle. Otherwise the exact-candidate gate stops running after expiry, failing closed.

## 6. Consolidation plan (executed only after promotion approval)

| PR | Action | Basis |
|---|---|---|
| #53 | Close as **integrated** (contained in promoted `phase03/integration`); keep the branch | §2 |
| #39 `56f7a924` (tested `63c67513`) | Close as **superseded and incorporated** by #53; keep the branch | full history in #53, delta in FILE_HANDOFF_MEDIA |
| #46 `d623737e` (tested `4a96d3b9`) | Close as **superseded and incorporated** by #53; keep the branch | history in #53, delta in FILE_HANDOFF_ASR |
| #44 `000e614a` | Close as **completed QA record**, unmerged; acceptance stands for module.media 1.0.2 | tag `qa/ph06-media-qa03-000e614a` |
| #50 `75ecc321` | Close as **completed QA record**, unmerged; acceptance stands for module.asr 1.0.0 | tag `evidence/ph06-qa-asr-pr50-head` |
| #56 `3b802dd8` | Close as **completed QA record**, unmerged | tag `evidence/ph06-gh-qa03-media-asr` |

No superseded artifact is deleted. N-3 deletion needs explicit owner approval; otherwise those artifacts expire on 2027-01-09.

## 7. Future package-issuance requirements (finite, not blocking)

* **N-1:** set `ZipInfo.create_system` explicitly in the ASR and Media `zip_payload()`. This is byte-neutral for the issuing builders, so model packages become reproducible off Windows.
* **N-2:** before issuing module.asr 1.1.1 or later, pin the issuing revision in its manifest, or issue once and take it from stored artifacts only. /Brepro needs owner sign-off.
* **N-3:** the pre-guard same-version artifacts of run 48599159398 and the eleven GH02 checkpoint artifacts stay NOT FOR USE. Delete them only with owner approval, or let them expire on 2027-01-09.
* **N-4:** model weights and FLEURS depend on pinned Hugging Face revisions that cannot be re-hosted (G11, CC BY 4.0). If upstream removes them, the build fails closed. This needs owner risk acceptance.

## 8. Gates that stay open (not waived)

* Foundation #80: R-1 production signing and trust, R-6, R-7 DLL-13, and N-12 activation and catalogue entries.
* Legal: FFmpeg LGPL written offer and source mirror; module.asr GPL-3.0-or-later boundary; G11 weights redistribution; FLEURS attribution.
* Physical hardware, the owner corpus and performance.
* DUR-1..DUR-5.
* Contract fixtures: change `bb.asr` to `module.asr` (contract-owner follow-up).
* Product work: `MEDIA_ASR_PRODUCT_TRACKING.md` (MA-01..MA-08).
