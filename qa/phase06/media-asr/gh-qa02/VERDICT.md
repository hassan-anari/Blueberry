# FINAL-MEDIA-ASR-ADOPTION-VERDICT — PH06-GH-QA02

Independent targeted acceptance of the combined Media + ASR adoption onto native 1.5.0 (PR #53).
QA continuation of PR #56 (branch `phase06/qa-media-asr`); new files only under `qa/phase06/media-asr/gh-qa02/`. The PH06-GH-QA01 records (`REVIEW.md`, `HANDOFF.md`, `evidence/`) are unchanged.
Report only. Nothing here modifies an implementation branch, merges into the shared baseline, activates, signs or deploys anything.

## 0. Verdicts

| Component | Verdict | Scope |
|---|---|---|
| **Media** (`runtime.ffmpeg-min 8.1.4-bb.4` + `module.media 1.1.1`) | **GO**, engineering, test trust | Cleared for product integration. Pin the exact identities in §1. Condition C-1 (identity guard) applies before the next build that is published anywhere. |
| **ASR** (`module.asr 1.1.0` + three model packages) | **CONDITIONAL GO**, engineering, test trust | The engine behaviour is accepted, and so are `module.asr 1.1.0` manifest `6459b72e…` and `bb_asr.dll` `cf5a7698…`. The model packages are **not cleared** for product integration until **B-1** freezes their identity. **B-2** and **B-3** are CI-durability blockers for any re-validation. |
| **Combined Media→PCM→ASR on the product host** | **GO** for the behaviour (17/17 + 28/28 re-verified) | Inherits the ASR identity conditions. |
| **Integration compatibility** (trial merge onto `phase03/integration` `21c995f5`) | **GO** | Clean, additive only, zero file overlap, no Foundation/W01 regression attributable to PR #53. |

## 1. Exact inputs and accepted identities

Shared baseline read at task start: `phase03/integration` = `21c995f507a5d31a1eed7c4160638daf6d445de3`. This is promoted Foundation `c2572623` + W01 (Content Workspace).

The executable candidate `3ed2ee57` is an ancestor of the docs head `ad6aca35`. The docs delta `3ed2ee5..ad6aca3` is 3 Markdown files under `docs/development/phase06/agents/GH-MEDIA-ASR/` and no executable change. The Media checkpoint `cc34052` is an ancestor of `3ed2ee5`.

CI runs. Every artifact digest was re-downloaded and recomputed. All match the GitHub digests and the PR #53 handoff:

| Artifact | id | sha256 (zip) | Source |
|---|---|---|---|
| media packages + driver | 16423014801 | `2e0fda64609bdfb7e38c71b908bf041d99aeb2dc94e24368a4c62a9ed55ef46b` | run 48585386164 @ `3ed2ee57` |
| ASR package | 16425675775 | `2b04c45b91a0245af2c7dc6604493af20b2acaa86dfa3cb1420f358139b21cc9` | same |
| media evidence | 16423909489 | `ec2864f925071df3f8d41e8df694e9ced31cb001c5a30d4935de98f62c8062ab` | same |
| ASR evidence | 16425636625 | `219537f94cfa57fcc38042e68261e4d1e8a74fc4b21acd5a8ec4016a0026b21c` | same |
| Linux evidence | 16422634725 | `134596507bc2f1e154b98a9022ae33404aa7db251100bea7dd599b9dc0941c1e` | same |
| media checkpoint packages | 16417892839 | `5464b729306f36ed5a3fdd1c88336e4c551d3680246aa1950f5ca8e78bb7594b` | run 48573437112 @ `cc34052a` |

**Accepted identities.** Bind to these exact bytes. A different byte set under the same version is not this identity.

| Package | Manifest SHA-256 | Archive SHA-256 | Entry binary |
|---|---|---|---|
| runtime.ffmpeg-min **8.1.4-bb.4** | `9d9eb3eef6bc64d22f837c86892b0b533f24563734ba0908f5badf251eac816f` | `6921126d7b7661fc7f3e318ce9a6fd3ff2e453e59c6bd03303cd5e8316893b50` | six DLLs byte-identical to accepted 8.1.4-bb.3 (verified) |
| module.media **1.1.1** | `589837560a54d20443ad09f4d2d4350a8ed37907cafd35949ea2bb628e0ccd18` | `3da78ea4d0b25781c249e17da4a8cb03fd9a2bca0fe835fb807753dfff3c5ff4` | `bb_media.dll` `70ae9d21727ee9885c6d40f1d3656391cb81b93e28d8a64e650024f3e5efb4e3` |
| module.asr **1.1.0** | `6459b72e6aa3d62d704e4f63a85821885382115bc96b131fd6f9931559a7020e` | `a06bbf07dedc8f18f552d22edfd145a6b94d4f546e88efbee9d236129f5e21af` | `bb_asr.dll` `cf5a769887f1b7e5ac2117860ba5c8279c52836cbb4c0b03e421179a9cba7d8b` (run 48585386164 only) |
| bb.asr.fa.shenava-rizeh-v1.5 1.5.0 | **open (B-1)**; GH02 build `17bfef4a…cc1b9` | `193216658f347c4c446315454c89cdd7b09bf2f51000bd107df5f59b7b50624e` (unchanged) | weights not uploaded |
| bb.asr.fa.shenava-rizeh-v1.6 1.6.0 | **open (B-1)**; GH02 `7d9cd9fe…205c` | `410e79429c46456dd8a17b702e0580969e7509d930ab4433434bdaa40118d641` (unchanged) | — |
| bb.asr.fa.tinyasr-en-fa 2026.12.5 | **open (B-1)**; GH02 `760bd60d…a9e10c` | `7100e39835a830de6e9466a6566d9c4167162915e8b1aa3d2a1892676b4f8343` (unchanged) | — |

The earlier immutable identities are preserved and untouched: runtime 8.1.4-bb.3 (`50bfd312…c910`, archive `0dd81119…8eb1`), module.media 1.0.2 (`b0ca5d28…d7d8`) and module.asr 1.0.1/1.0.0. The 1.5.0 package manager refuses them as downgrades: A00 and T00 return `BBF_E_CONFLICT`. module.media 1.1.0 (`77be30a3…`) is superseded and not reused.

Evidence: `evidence/identity_verification.txt`.

## A — Identity and consolidation

* **runtime.ffmpeg-min 8.1.4-bb.4 is VERIFIED.**
  * The payload equals the accepted 8.1.4-bb.3 byte for byte: the six DLLs and every licence file.
  * Only two things differ: `runtime.manifest.json` is new, and `licenses/NOTICE.txt` gains a four-line re-issue preface in front of the unchanged old text.
  * Minor: `REISSUE.json` lists NOTICE.txt as "new". In fact the file is modified, not new.
  * The zip, manifest and signature are byte-identical across runs 48573437112 and 48585386164. The issue guard in `reissue_media.py` (`RT_ISSUED_MANIFEST_SHA256`) enforces this.
* **module.media 1.1.1 is VERIFIED.**
  * Engine manifest: `module_id` = package id, `table_min_size` 72, `reader_cancel`, depends `=8.1.4-bb.4`.
  * `bb_media.dll` is reproducible: the bytes are identical in runs 48582858417 and 48585386164.
* **module.asr 1.1.0 is VERIFIED.** The signed binding and `consumes: ["asr-model"]` are correct, and so is the `pinned_model` feature.
* **Model packages: archive bytes unchanged; signed identity NOT preserved (B-1).** See §C.
* **FILE_HANDOFF_MEDIA.md** is stale.
  * It names `BBM_VERSION 1.1.0`, engine manifest 1.1.0 and harness expectation 1.1.0. The code is 1.1.1.
  * Its table is split by a paragraph, so three rows fall outside it.
  * The full delta is `git diff 63c67513 3ed2ee5 -- engines/media`: 6 files, +38/−19. That delta is complete and matches the listed intent.
* **FILE_HANDOFF_ASR.md** is accurate. `git diff 4a96d3b9 3ed2ee5 -- engines/asr`: 11 files, +495/−27, all listed.
* **Consolidation.** PR #53 contains the complete histories of both implementation PRs:
  * #39: head `56f7a924` and tested `63c67513` are ancestors of `ad6aca3`.
  * #46: head `d623737e` and tested `4a96d3b9` are ancestors.
  * PR #53 also carries the adoption deltas.
  * **No implementation change is missing.**
  * QA branches #44 (`000e614a`) and #50 (`75ecc321`) are reports and are correctly not merged.
* **Hidden dependency.** The adoption workflow runs `git show 000e614a:qa/phase06/media/tools/qa_fixtures.py`. If the PR #44 branch is deleted on closure, the commit can become unreachable and the workflow breaks. Disposition §6 tags it first.

## B — Targeted adoption verification

All 28 Media cases and all 17 ASR cases were re-checked in `results.json` and the per-run JSON. Nothing was taken from Markdown alone, and every case is PASS. The Windows evidence is the CI evidence of record: run 48585386164 on `windows-2025`, real native 1.5.0 package manager (test-trust build), real trust gate, real host (`ph_e2e.exe` `9983e2d9…b50a`).

| Requirement | Evidence | QA finding |
|---|---|---|
| Verified runtime/model acquisition | A02: runtime leased and six libraries mapped from the verified store before the module. T02: `asset_list` gives exactly three packs. T03: leased reads. | VERIFIED. Code reviewed: `assets.rs` uses exact `asset_acquire` and streamed verified reads, never a path. |
| Exact package selection and identity | A00/T00 import of the new identities. T09: pinned v1.6 and en-fa each match their own reference. | VERIFIED |
| Manifest naming / module identity | A01/T01: `engine.manifest.json`; `module_id` = package id. | VERIFIED |
| No silent model substitution | T03b: a wrong SHA gives `BBF_E_VERIFY` with the leases at 0. Missing version 1.4.0 gives `NOT_FOUND` ("never substituted"). An unknown package gives `NOT_FOUND`. | VERIFIED. Code: `catalog::resolve` has no fallback. Unpinned requests take the *active* version of the same id. Product hosts must always pin (§7). |
| PCM identity, offsets, gaps, overlap, seeking | M01–M12 report 0 differing samples. T04–T07 transcripts are identical to the references (text and µs). M03/T05 +12 345 000 µs. | VERIFIED. Adapter unit tests on the trial merge: 21/21 locally. |
| Per-reader cancel / concurrent isolation | C02: gate `BBF_OK`, 3.1 ms, sticky. C04/T12: reader B is byte- or transcript-identical. | VERIFIED |
| **Cancellation status during open (F-GH02-1)** | The CI has **no** case for it: C05 was changed to wait until both readers decode. | **Independently VERIFIED by a QA probe**: `probes/qa_openc.c`, a FIFO-fed source with `cancel_all()` landing inside `avformat_open_input`. module.media **1.1.0 returns `BBF_E_FORMAT` (-4)**; **1.1.1 returns `BBF_CANCELLED` (1)**. The no-cancel control and open-after-cancel_all both return `BBF_OK`, with `active_work` 0. Linux aarch64 build of the exact sources, system FFmpeg 7.1: mechanism evidence, not Windows evidence. Non-blocking gap N-1. |
| Lifecycle, lease release, safe unload | L01 runs 5 cycles: the module is unmapped, the runtime is process-pinned, WS is flat at 11.1–11.8 MiB. L02 unloads during a job. T13: model lease 1 then 0 at unload, both DLLs unmapped. Code: the lease is released on model switch and in `destroy()`. | VERIFIED |
| BUSY / VERIFY refusal | L03: removing the runtime while it is leased gives `BBF_E_BUSY`. L04: a tampered store DLL gives `BBF_E_VERIFY`, marks the version broken and leaves the module FAILED and unmapped. T03b covers VERIFY on a model pin. | VERIFIED. Model removal while leased is not exercised by an adoption case. It shares `pkg_leases_busy()` with L03. Probe recommended (N-2). |
| Quarantine | T13b shows 0 quarantines. **That is not proof of quarantine behaviour** and is not used as proof. The mechanism comes from Foundation: `test_pkg_cr002_mech` quarantines an invalid `director@1`/`subtitle@1` result (seen in this QA's local ctest log), plus the accepted Foundation evidence. | Mechanism reused, not re-proven |
| Transcript preservation, timestamps | Lossless paths are identical. AAC WER 0.007 with a +618 ms shift preserved. Opus WER 0.096. | VERIFIED |
| Performance / memory vs accepted adapter | Same-run ratio Media→ASR / ASR-alone = **0.966×** (GH01 accepted: 1.003×). Peak WS 126 MiB (GH01: 122–139 MB). Absolute RTF 0.01736 against GH01 0.01084 is runner-side: the ASR's own record shows 0.0109–0.0167 for the same module, so cross-run absolute RTF is not comparable. | **No regression** |

Minor observations, non-blocking:

* M04's title says start 600000 µs, but the measured value is 578000 µs (AAC priming; the check tolerance holds).
* The T03b error text is cut at 255 characters (`bbf_error.message[256]`). `assets.rs` repeats the `id@version: ` prefix, which cuts off the pinned hash. Drop the duplicate prefix.
* After F-GH02-1, the `err` text still says "invalid or corrupt media" alongside `BBF_CANCELLED`.

## C — Package reproducibility and CI durability

**C-a. ASR DLL non-reproducibility is confirmed and characterised.** Two identities named `module.asr 1.1.0` exist:

* run 48582858417 @ `ae2e0c7`, whose `engines/asr` is identical to `3ed2ee5`: manifest `3b1d53ce…`, archive `24eb2382…`, `bb_asr.dll` `35672487…`;
* run 48585386164: the accepted identity.

The two DLLs differ in **23 bytes**:

* the COFF TimeDateStamp;
* three debug-directory TimeDateStamps;
* the CodeView PDB GUID.

Code and data are identical. See `evidence/bb_asr_dll_byte_diff.txt`.

* **Acceptance binds to `bb_asr.dll` `cf5a7698…` / manifest `6459b72e…` only.**
* **Finite correction (B-2):** link with `/Brepro`. Add `-C link-arg=/Brepro` to the existing `RUSTFLAGS` of the ASR build step; MSVC link.exe then writes a content hash in place of the timestamp and a deterministic GUID.
* Then add the same issue-once guard the runtime has: `ASR_ISSUED_MANIFEST_SHA256` in `make_packages.py`, so the build fails if `module.asr 1.1.0` would come out different.
* If the owner declines `/Brepro`, every rebuild must take a new version, 1.1.1 and up.

**C-b. Same-version byte drift is wider than ASR (C-1, B-1).** The retained CI artifacts of `phase06-media-asr-adoption` carry these identities (`evidence/same_version_identities_in_ci_artifacts.txt`):

* **12 distinct signed `runtime.ffmpeg-min 8.1.4-bb.4` manifests**, of which only `9d9eb3ee…` was issued. All other runs come before the guard.
* 10 distinct `module.media 1.1.0`.
* **3 distinct `module.media 1.1.1`**.
  * Runs 48582858417 and 48581677922 differ from the accepted one only by the revision and run URL in the manifest and NOTICE.
  * The DLL is the same.
  * The module has **no issue guard**.
* 2 distinct `module.asr 1.1.0`.

All of these are test-signed and engineering-only, but the same version maps to different bytes. Required:

* **C-1, Media, before any further build or any publication:** issue-guard `module.media 1.1.1` at `58983756…`, as `reissue_media.py` already does for the runtime. Mark every non-accepted same-version artifact void (list in §6); delete it with owner approval.
* **B-1, ASR models, blocks clearing the model packages for product integration:**
  * `make_packages.py model_manifest()` embeds the building commit (`source.blueberry.revision`). Every build therefore re-signs a **different manifest for an unchanged model version**:
    * v1.5 1.5.0 is `45986541…` in GH01, `4ae6b361…` in ASR run 48352372352 (the identity QA #50/#56 accepted) and `17bfef4a…` in GH02;
    * v1.6 1.6.0 and en-fa 2026.12.5 have the same problem.
  * Native 1.5.0 `model_pin` includes `manifest_sha256`, so a pin taken from one build is refused (`BBF_E_VERIFY`) by the next build. That is exactly what T03b shows for a wrong hash.
  * Finite fix, packaging only, with no engine or weight change:
    1. Owner decision: pick one issued manifest per model version. Recommended: the GH02 identities `17bfef4a…`, `7d9cd9fe…` and `760bd60d…`, which are the ones validated by 17/17.
    2. Freeze the model manifest's blueberry revision to the issuing commit, as `RT_ISSUE_REVISION` does for the runtime.
    3. Add issue-once guards.
    4. Record the issued model manifests (not the weights) as a pinned input in `integrations/media_asr/tests/pins.json`. Today it pins only the pre-1.5 identities and the model archives.
    5. Re-run the workflow once to show the guards hold.

**C-c. Fixture expiry (B-3, time-critical).**

* The adoption workflow downloads `asr-fixtures` from run 48327097364: artifact 16295073378, `sha256:6c736568…8bf4`, **expiring Fri 2026-12-11 18:13 +0330**.
* The copy in run 48352372352 (16309605737) expires 20:14 +0330 the same day.
* After that, the ASR job **cannot re-run**.
* These are not model weights. They are FLEURS fa_ir (CC BY 4.0) WAVs prepared by `engines/asr/bench/prepare.py` from a **pinned** HF revision with SHA-256 checks. The model weights are fetched from pinned upstream revisions on each run (`make_packages.py fetch`, `models.lock.json`) and are never uploaded.
* Validation is therefore reproducible from pinned inputs **in method**. It is **not byte-reproducible**, because the WAV conversion uses the unpinned Ubuntu `ffmpeg`. The adoption checks are relative (Media path vs ASR-alone on the same fixtures), so a regenerated set is valid evidence but carries new fixture hashes.
* QA holds a byte-verified local copy of 16295073378 (sha256 equal to the GitHub digest). It cannot be re-attached to GitHub without a workflow run.
* **Finite correction:** make the adoption workflow regenerate the `fleurs_core` subset itself. Use `prepare.py --sets fleurs_core` with the SHA-256-pinned BtbN FFmpeg CLI the Media QA already uses, and pin the expected WAV hashes in `pins.json`. Alternatively, upload a small derived fixture with 30-day+ retention and CC BY 4.0 attribution; that is permitted, since it is not weights.
* Until one of these lands, any re-validation must happen before 2026-12-11 18:13 +0330.
* Other inputs:
  * `G-MEDIA-packages-win64` (run 48328783730) and the ASR 1.0.1 artifact expire 2027-01-08.
  * The GH02 deliverables expire 2027-01-09; the Linux evidence expires 2027-03-10.
  * The deliverables must be copied to durable storage before product integration depends on them.

**C-d. Stale claims, corrected here without rewriting history:**

| Where | Stale claim | Current fact |
|---|---|---|
| PR #53 description body | "READY-FOR-INDEPENDENT-REVIEW … ASR acceptance pending"; tested `efc9c0a`, run 48349148746; module.media 1.0.2 / runtime 8.1.4-bb.3 / module.asr 1.0.0 | The title is correct (GH02). The tested executable is `3ed2ee57`, run 48585386164; identities as in §1. ASR acceptance (#50, #56 Gate A) is done. |
| PR #56 description / `REVIEW.md` | Gate B on PR #53 `efc9c0a` with module.asr 1.0.1 and module.media 1.0.2 | Historical and valid for that head. Superseded for the product host by this verdict (GH02 `3ed2ee57`). |
| PR #53 HANDOFF (GH02) | "three unchanged model packages" | The archives are unchanged; the signed manifests changed (B-1). |
| HANDOFF (GH02) | "`bb_media.dll` reproducible: identical in two runs" | True for the DLL. The **package** `module.media 1.1.1` has 3 identities (C-1). |
| FILE_HANDOFF_MEDIA.md | 1.1.0 values | 1.1.1 |
| REISSUE.json | NOTICE.txt "new" | modified (prefixed) |

## D — Integration compatibility

The trial merge was local and never pushed (`evidence/trial_merge.txt`):

* `21c995f5` + `ad6aca3` merged cleanly.
* It adds 113 files and modifies or deletes **none**. The merged tree is `5e5448bd…`.
* **0 paths** changed outside the PH06-owned paths, so the Foundation and W01 sources and build graph are byte-identical to the baseline.
* W01 changes `src/ui/*` only. `ph_e2e` builds from `src/core`, `src/packages` and `src/app/bbf_pkg_gate.c`, so the Windows evidence carries over unchanged.

The QA build of the merged tree was a local Linux aarch64 build with clang 22.1.8:

* All 592 targets build, and `ph_e2e` links.
* ctest: 138/141 pass.
* The 3 failures (`test_pkg_cr002_mech*`, `test_pkg_production_cr002`) are **identical on the unmerged baseline with the same toolchain**. They come from the QA toolchain, not a regression.
* Baseline CI on Windows is all green.

**Overlaps with other workstreams.** There is no file overlap with any of them. Semantic overlaps to carry:

* **Subtitle (#51/#57)**
  * Its QA cases name the ASR engine as `bb.asr 1.0.1 / module.asr 1.0.1`.
  * It, and **Semantic (#52)**, carry the shared contract fixture `contracts/v1/fixtures/native/manifest-asr.json` with `module_id: "bb.asr"`.
  * Under 1.5.0 the module id must be `module.asr`.
  * The transcript `engine` block is unchanged (`tinyasr`, model package/version), so transcript consumers are unaffected. The fixtures and QA expectations need the new module id and version when those branches adopt 1.5.0.
* **Agent bridge (#67, based on integration-candidate)**
  * Its `contracts/v1/SPEC.md` still describes native 1.3.0, and a rule that `table_min_size` must equal `*_MIN_SIZE` (media@1 64).
  * Under 1.5.0, module.media declares 72 with `reader_cancel`, and the Foundation host enforces that pairing (Foundation `bb.test.media72x` case).
  * #67 must rebase its SPEC text onto 1.5.0. It should not reintroduce the 64-only rule.
* **Director (#86)**
  * `tools/director/check_packages.py` knows the `asr-model` kind. There is no conflict.
  * Its fixtures already list `media@1` and `asr@1` as foreign capabilities.

## 4. Genuine blockers

1. **B-1 (ASR models): no single stable signed identity for the three model packages.** This blocks clearing the model packages, and so a product ASR integration that pins models. The fix is packaging only (§C-b).
2. **B-2 (ASR module): `bb_asr.dll` is not byte-reproducible.** Acceptance is bound to `cf5a7698…`. Before any rebuild of 1.1.0, apply `/Brepro` + an issue guard, or bump the version.
3. **B-3 (CI durability): `asr-fixtures` expires Fri 2026-12-11 18:13 +0330.** Re-validation is impossible after that until the workflow regenerates pinned fixtures (§C-c).

These are not blockers. The accepted bytes behave correctly on Windows; the blockers concern identity and reproducibility.

* C-1: module.media issue guard, and voiding the same-version artifacts.
* N-1: add a Windows-runnable cancelled-open case. The FIFO probe is POSIX-only; suggest a test-only interrupt hook in the harness.
* N-2: a model-removal-while-leased BUSY probe.
* Cosmetic: error-text truncation, the stale `err` text after cancel, the M04 title.

## 5. Next validation, the smallest set that closes B-1..B-3

On one new head of PR #53, with packaging and workflow changes only:

* regenerate the fixtures from pinned inputs;
* `/Brepro` + guards;
* issued model manifests in `pins.json`;
* add the N-1 and N-2 probes.

Pass criteria:

* `module.asr 1.1.0` reproduces `6459b72e…` or is bumped;
* `module.media 1.1.1` reproduces `58983756…`;
* the runtime reproduces `9d9eb3ee…`;
* the models reproduce their issued manifests;
* 28/28 + 17/17 still pass.

QA then re-checks identity only. Behaviour does not need re-testing unless engine bytes change.

## 6. Disposition plan

| PR | Disposition |
|---|---|
| **#39** (Media impl) | Superseded by #53, which holds its full history (`56f7a924`) plus the adoption delta. Close as superseded **after** #53 merges, not before. Keep the branch, because the Media owner adopts or replaces the FILE_HANDOFF_MEDIA delta there. |
| **#44** (Media QA) | Its acceptance stands for module.media 1.0.2. **Tag `000e614a` before closing** (e.g. `qa/ph06-media-qa03`), since the adoption workflow reads `qa_fixtures.py` from it. Then close as a report. |
| **#46** (ASR impl) | Same as #39: history held in #53 (`d623737e`). Close after #53 merges. The ASR owner applies FILE_HANDOFF_ASR on `phase06/asr` or accepts #53 as the carrier. |
| **#50** (ASR QA) | Its acceptance stands for module.asr 1.0.0. Tag `75ecc321` and close as a report. |
| **#53** (adoption) | **Media: GO. ASR: hold for B-1..B-3** (packaging and workflow only), then the identity re-check in §5. Fix the stale PR body and FILE_HANDOFF_MEDIA. Merge into `phase03/integration` only through the normal promotion gate, by its owner. QA does not merge. |
| **#56** (combined QA) | Continued here. GH-QA01 records preserved, GH-QA02 added. It stays a report and is never merged. Close after the §5 re-check closes. |

**Artifacts to mark void** (same version, non-accepted bytes): every `ph06-gh02-media-packages-win64` except 16423014801, namely 16423592588, 16423516060, 16418479840, 16419172523, 16416858929, 16416872695, 16415084414, 16414134887, 16415401433, 16414202267 and 16414400645. Keep 16417892839 for the superseded 1.1.0 checkpoint record. Also void ASR package 16421539870.

## 7. Job Center, UI and persistence handoff (product host)

* **Install.** Six packages install through the package manager as optional, explicit on-demand installs, offline after install. Nothing is bundled into the base application. Pin the identities in §1 by `(id, version, manifest_sha256)`, with the models after B-1.
* **Jobs.** The Job Center owns jobs, not the engines. One media + one ASR instance per process (`max_concurrent_jobs` asr 1).
  * Per-job cancel goes through the job flag + host-gated `media@1.cancel` on that job's reader.
  * `cancel_all` is reserved for process stop or unload (C05).
  * A cancel during open must surface as Cancelled, not Failed.
* **Model selection.** Always send `model_pin`. Never send an unpinned request in product, because it resolves to the active version. Surface `VERIFY`, `NOT_FOUND` and `UNAVAILABLE` as "model missing or damaged — reinstall", never as a silent fallback.
* **Leases and unload.**
  * Removing or updating the runtime or a model while it is leased returns BUSY. The UI offers "stop transcription first".
  * Unload only at `active_work`=0.
  * The runtime is process-pinned (`unload_policy: process`).
* **Persistence.**
  * Store transcripts with their absolute media times (µs). The adapter keeps media time across gaps and offsets.
  * Store the model `(package_id, version, manifest_sha256)` and the `module.asr` identity alongside each transcript, for re-transcribe and provenance.
  * `confidence` is null.
  * Latin-word recall is low; show that in the UI copy.
* **UI.** Show progress through the asr progress callback. Cancellation latency is under 20 ms (T10: 16.3 ms). Lossy sources (AAC/Opus) are acceptable but carry codec WER.
* **Subtitles.** Subtitle and Semantic consume the unchanged Transcript schema. Update their `module.asr` id and version fixtures (§D).

## 8. Remaining legal, physical and release-only gates (not waived)

* Foundation release gates (#80): R-1 production signing and trust (everything here is test-signed), R-6 version label, R-7 DLL-13, and N-12 activation and catalogue entries.
* Legal:
  * FFmpeg LGPL: written offer and source mirror.
  * module.asr is GPL-3.0-or-later; its boundary needs review.
  * Model weights: redistribution **not authorised** (G11).
  * FLEURS CC BY 4.0 attribution if fixtures are ever uploaded.
  * Owner acceptance of the QA-N4 resolution (8.1.4-bb.4 re-issues the run 48328783730 FFmpeg bytes).
* Physical: Media hardware decode on owner machines, the owner corpus, and owner hardware performance.
* Release-only: B-2 `/Brepro` sign-off, durable storage of the accepted deliverables beyond artifact retention, and voiding or deleting the same-version artifacts.

## Evidence index (this directory)

* `evidence/identity_verification.txt`: artifact digests, every package and payload hash, runtime bb.3↔bb.4 comparison, cross-run runtime identity, the two module.asr 1.1.0 identities.
* `evidence/bb_asr_dll_byte_diff.txt`: 23-byte PE diff classified.
* `evidence/model_manifest_identities.txt`: B-1.
* `evidence/same_version_identities_in_ci_artifacts.txt`: C-1/B-2 inventory.
* `evidence/trial_merge.txt`: section D.
* `evidence/f_gh02_1_open_cancel_linux.log` + `probes/qa_openc.c`: F-GH02-1 probe.
