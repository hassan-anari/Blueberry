# FINAL-MEDIA-ASR-IDENTITY-VERDICT — PH06-GH-QA03

This is the independent identity recheck of PR #53. It continues the PR #56 QA record. New files only, under `qa/phase06/media-asr/gh-qa03/`. The GH-QA01 and GH-QA02 records are unchanged.

Scope: B-1, B-2, B-3 and C-1 of `gh-qa02/VERDICT.md` (`9f304e3a`). There was no engine or ASR-quality re-audit. Nothing was implemented, merged, signed, activated or deployed.

## 0. Verdict

**ENGINEERING ACCEPTANCE: Media GO, ASR GO (test trust).**

* B-1, B-2, B-3 and C-1 are **CLOSED**, and each was verified independently.
* The combined Media→PCM→ASR adoption is cleared for product integration on the identities in §1.
* There is no remaining engineering blocker.
* One **time-bound operational gate** remains: durable storage of the issued binaries before **2027-01-08** (§5).
* The legal, physical and release gates are unchanged (§7).

| Item | QA02 status | QA03 result | Independent basis |
|---|---|---|---|
| B-1 model identity | open | **CLOSED** | Same model manifests in runs 48602652701 and 48604879717. **Local rebuild on a third platform with a bogus checkout SHA reproduces all 3 model manifests, signatures and archives byte for byte.** |
| B-2 ASR reproducibility | open | **CLOSED** | 1.1.0 is taken only from the issued artifact; its bytes are identical (`cf5a7698…`). /Brepro gives 1 distinct DLL across **6** independent builds: 3 per run × 2 runs, two runner images. Rebuilding 1.1.0 from another DLL is refused (local negative control). |
| B-3 fixture expiry | open | **CLOSED** | Local regeneration from google/fleurs@70bb2e84 on Linux aarch64 is **120/120 PCM-identical** to the expiring artifact 16295073378 (byte-verified copy), ref.jsonl identical, pins OK. The workflow contains no download of that artifact, and a guard enforces this. |
| C-1 Media/runtime identity | condition | **CLOSED** | Deliverables are byte-identical to the issued ones in 2 runs. T15 returns `BBF_E_CONFLICT`. `check_issued.py` refuses the pre-guard same-version bytes (local negative control, exit 1). |

## 1. Exact accepted identities (canonical, `pins.json` → `issued`)

| Package | Manifest SHA-256 | Signature SHA-256 | Archive SHA-256 | Entry |
|---|---|---|---|---|
| runtime.ffmpeg-min 8.1.4-bb.4 | `9d9eb3eef6bc64d22f837c86892b0b533f24563734ba0908f5badf251eac816f` | `522bc7ed0d7c77d9ee03214bc9a155cd5d3274ddfd86ab715aa0ab8576799839` | `6921126d7b7661fc7f3e318ce9a6fd3ff2e453e59c6bd03303cd5e8316893b50` | six DLLs = accepted 8.1.4-bb.3 |
| module.media 1.1.1 | `589837560a54d20443ad09f4d2d4350a8ed37907cafd35949ea2bb628e0ccd18` | `62d72ce3e2ceb62ad12048a89d562c81decb7136abe471d3d71b1070b613d603` | `3da78ea4d0b25781c249e17da4a8cb03fd9a2bca0fe835fb807753dfff3c5ff4` | `bb_media.dll` `70ae9d21727ee9885c6d40f1d3656391cb81b93e28d8a64e650024f3e5efb4e3` |
| module.asr 1.1.0 | `6459b72e6aa3d62d704e4f63a85821885382115bc96b131fd6f9931559a7020e` | `92e9cc244e16c39988c702596887aa421ef9de55cdeb76581e185c5a988f6c7d` | `a06bbf07dedc8f18f552d22edfd145a6b94d4f546e88efbee9d236129f5e21af` | `bb_asr.dll` `cf5a769887f1b7e5ac2117860ba5c8279c52836cbb4c0b03e421179a9cba7d8b` |
| bb.asr.fa.shenava-rizeh-v1.5 1.5.0 | `17bfef4a3307f8ee82a93100f76d5fb6fb9e471b4db7b4aa95ffd48d6fbcc1b9` | `094d35b88cf757d35906aab93d7e35fbc7d841770f69690af4cc465be74bbf62` | `193216658f347c4c446315454c89cdd7b09bf2f51000bd107df5f59b7b50624e` | weights not uploaded |
| bb.asr.fa.shenava-rizeh-v1.6 1.6.0 | `7d9cd9fe10b359d555b1420b1b8e289f1367d4bba2b9395b9d73a3471848205c` | `624d9a126479b07c83445d74f68be36e8eba5252796edd7ee326454bba59a2d3` | `410e79429c46456dd8a17b702e0580969e7509d930ab4433434bdaa40118d641` | — |
| bb.asr.fa.tinyasr-en-fa 2026.12.5 | `760bd60d1dc5732d9631040f9c147e31819758670a503d3952b8710702a9e10c` | `7a7fc9cf597e4552aba62b6d6122527d4a46246c347ed7837e7b5b5718fd0c4e` | `7100e39835a830de6e9466a6566d9c4167162915e8b1aa3d2a1892676b4f8343` | — |

The /Brepro evaluation DLL `a85747fe00226369aef971bced6b2a6e90fdc67dd427fc553d341d31d7fa0195` (COFF stamp `0xe8bba5f4`) is **not packaged**. Its first issuance must take a new version (1.1.1 or later).

## 2. Inputs and evidence identities

* Executable `ca21e7d0772193a2acfb7330c5e2435132d1a8bd` and records `c29a9e2976e3de684752cbd26e8bf7155e279887` are both forward commits on `ad6aca35`.
* **Engine sources are unchanged since `3ed2ee57`:** `git diff 3ed2ee57 ca21e7d0 -- engines/media engines/asr/src engines/asr/Cargo.* engines/asr/harness engines/asr/scripts` is empty.
* The only `engines/` change is `engines/asr/packaging/make_packages.py`: issuance guards, the issuing model revision, and `--module-package`.
* `ca21e7d0` changes only the T14 report in `ph_e2e.c`. The lease count is now read after the unload returns. Before, it was read in the same call's argument list, where evaluation order is unspecified. The fix is correct.

All 21 artifacts of the three runs were re-downloaded; every zip SHA-256 equals its GitHub digest (`evidence/artifact_digests_recomputed.txt`). Authoritative run **48604879717** @ `ca21e7d0`: 6/6 jobs green.

| Artifact | id | Digest |
|---|---|---|
| media packages + driver (`ph_e2e.exe` `b79a7c25…a244`) | 16431669912 | `sha256:3e66e8ccab6ce41c87242c5501dd6b1bdd5cc5867ad27b91c9ab34fc5ca9aa2b` |
| ASR package (= issued 1.1.0 bytes) | 16433029875 | `sha256:6f04c1a710bcfaffc43d3a4add2af70cfcafa0695c33455997c228a1f0ecb50d` |
| media evidence (29/29) | 16433538443 | `sha256:9298df8b5072043d2e5c47795e5b8001087c7bd1ca1407d3238f8bca8cc3dd2c` |
| ASR evidence (20/20) | 16432414678 | `sha256:4c04a0c829f4a2294b1eb988355d30ecc9156e91854230d1319f73c49309c9aa` |
| Linux evidence | 16433691237 | `sha256:6392f08c464b8d72ea95c44fc611198ede8561dc8fc0e0b6e5bd540a7e33a4df` |
| /Brepro evidence 1 / 2 / compare | 16431039610 / 16433061392 / 16434750195 | `a868e4b7…566e` / `ccfad6eb…6fc6` / `142dcafc…3334` |

The supporting runs are 48599159398 @ `e1829389` (green; pre-guard B-3 checkpoint) and 48602652701 @ `12fc0c24` (red, preserved).

## 3. Scope items

1. **Stable model identities and pins.**
   * `asr_SHA256SUMS.txt` holds the same 3 manifests and 3 signatures in runs 48602652701 and 48604879717. They equal the GH02 run 48585386164 identities, which `check_issued` reports as ISSUED.
   * T03c PASS. Every pinned case uses registry pins.
   * T03b still holds: wrong SHA, missing version and unknown package are never substituted.
   * Pre-guard run 48599159398 had different manifests (`360e7332…`, `8132934b…`, `a7ef6b11…`). They are recorded as NOT FOR USE.
   * **Independent:** the local rebuild with checkout `ffff…` and run URL `example.invalid` reproduced all 12 ASR package files. The model manifest therefore does not depend on the checkout.
2. **ASR 1.1.0 bytes and the issuance guard.**
   * The delivered manifest, signature and archive are byte-identical (cmp) to issued artifact 16425675775 in both guarded runs, and the entry is `cf5a7698…`.
   * `take_issued_module` verifies the manifest, signature, Ed25519 signature, inventory and entry.
   * `issuance_guard` refuses a rebuilt 1.1.0. Local negative control: DLL `35672487…` gives manifest `8de03967…`, which is refused with exit 1.
3. **/Brepro.**
   * Run 48604879717: 3 independent builds, 1 distinct hash (`a85747fe…`).
   * Run 48602652701: 3 builds, the same hash.
   * Runner images were win25-vs2026/20261129.326.1 and 20261207.335.1; rustc 1.100.1.
   * **No changed DLL bytes are republished under 1.1.0 from the guarded candidate on.** The pre-guard checkpoint run 48599159398 did publish a third 1.1.0 (`bb_asr.dll` `85e111a6…`, manifest `86a1354a…`). It is listed NOT FOR USE and refused by `check_issued` (§6, N-3).
4. **FLEURS.**
   * Every generation in the three runs (9) reports `set_pcm_sha256 92f05048…08d8`, pins OK.
   * The 29 derived adoption fixtures and `fixtures.json` are byte-identical to accepted run 48585386164.
   * `b3_guard`: no `asr-fixtures` download.
   * Local Linux aarch64 regeneration: 120/120 PCM-identical to 16295073378, ref.jsonl identical, pins OK, in 63 s.
5. **Media/runtime identity and conflict refusal.**
   * The media deliverables of both guarded runs are byte-identical to issued 16423014801.
   * T15: a validly re-signed module.media 1.1.1 and model 1.5.0 under the same version give `BBF_E_CONFLICT` ("installed with different content: versions are immutable"), and the issued version is kept.
   * The `check_issued` self-test PASS covers three cases: issued accepted, same-version conflict refused, unissued refused.
   * Local: the pre-guard dist was refused (module.media 1.1.1 `192632b4…`, module.asr 1.1.0 `86a1354a…`) and the final dists accepted.
   * A00/T00 downgrade refusals still hold.
6. **C06 / T14 (raw JSON).**
   * C06: an oplock held the engine inside the FFmpeg open (`oplock_break_seen` 1, `open_done_before_release` 0).
     * The control returns `BBF_OK`.
     * Cancel returns `BBF_CANCELLED` ("open: cancelled"), 62.5 ms from break to cancel. Jobs and module work drain to 0, then unload returns `BBF_OK`.
     * This closes QA02 N-1 on Windows.
   * T14: while leased, removal returns `BBF_E_BUSY` and 1.6.0 is kept. After unload, leases are 0 and removal returns `BBF_OK`. The same exact pin then returns `BBF_E_NOT_FOUND` with no output. This closes QA02 N-2.
7. **T03c, T15, historical evidence.**
   * T03c and T15 PASS as above.
   * Red run 48602652701 is preserved, with T14 FAIL "after unload leases 1 remove -> BBF_OK". That is the report-order bug, consistent with the fix.
   * All earlier red runs of the workflow (12 of them) are kept.
   * The historical QA01/QA02 records and the NOT-FOR-USE identities are kept, not deleted.
8. **Engine sources** are unchanged (§2).

## 4. Integration

**Trial merge** (`evidence/trial_merge.txt`):

* `8fbe9f6d` + `c29a9e29` merged cleanly; the merged tree is `17a9503a…`.
* 116 paths are added. 0 baseline paths are modified or deleted, and 0 paths change outside PH06.
* `21c995f5..8fbe9f6d` adds Director, Subtitle and Semantic but touches no `src/`, `include/`, `contracts/`, `cmake/` or `tests/packages`. The product-host driver inputs are therefore unchanged.
* Local build of the merged tree: `ph_e2e` links, and `mpcm_unit` gives 21/21.
* There is no package identity collision. The baseline contract fixtures use schema examples only (`module_id "bb.asr"`, `bb.asr.fa.zipformer-small`); updating them to `module.asr` is a contract-owner follow-up, non-blocking.

**Consolidation record** (`R03_IDENTITY_CLOSURE.md` §7): confirmed.

* #39 (`56f7a924`) and #46 (`d623737e`) are fully contained in #53. Close them as superseded **after** #53 is promoted by its owner, and keep their branches.
* #44: tag `qa/ph06-media-qa03-000e614a` exists and points to `000e614a`. Close as a report.
* #50: **the tag for `75ecc321` is not created yet**. Create it before closing, then close as a report.
* #56: report, never merged. **Close after this verdict.**
* #53: promote into `phase03/integration` only through the normal gate, by its owner. QA does not merge.
* Stale records are corrected: the #53 description is current, FILE_HANDOFF_MEDIA says 1.1.1, and REISSUE.json marks NOTICE as modified.

## 5. Durable storage plan for issued artifacts (operational gate, time-bound)

**Dependencies that still expire.** The adoption workflow downloads by run-id:

| Artifact | Expires |
|---|---|
| issued module.asr 1.1.0 (16425675775) | **2027-01-09** |
| `G-MEDIA-packages-win64` 16297403212 (the accepted bb.3/1.0.2 source of the runtime DLLs) | **2027-01-08** |
| ASR 1.0.1 test artifact (run 48352372352) | **2027-01-08** |
| issued media packages 16423014801 / 16431669912 | 2027-01-09 |

`asr-fixtures` is no longer a dependency.

**Constraints:**

* The repository is **public**, and artifact retention is capped at 90 days.
* A public GitHub Release would publicly distribute FFmpeg (LGPL) and module.asr (GPL-3.0-or-later) binaries before the legal gates (written offer, source mirror, GPL boundary) are cleared. It is **not authorised**.
* Model weights and model packages are never stored (G11). They are rebuilt from pinned upstream revisions; §6 N-1 makes that rebuild portable.
* No binary goes into Git.

**Plan:**

1. **Now, in Git (text only, authorised).** Commit the six issued `*.manifest.json` + `*.sig` files and `test-trust.json` under `integrations/media_asr/issued/`.
   * These are small JSON files with no weights or binaries.
   * Identity verification then survives artifact expiry.
   * `pins.json` stays the registry.
2. **Before 2027-01-08 (interim, authorised now).** Add an owner-run `workflow_dispatch` job, `preserve-issued`. It:
   * downloads the issued artifacts by id;
   * verifies each against `pins.json`, including `check_issued`;
   * re-uploads them as one bundle `ph06-issued-engineering-bundle` with `retention-days: 90`;
   * records the new artifact id and digest in the PR #53 record.
   Repeat it within each 90-day window until step 3 exists. The adoption workflow then reads the bundle, which is verified by digest and never trusted by run-id.
3. **Durable (owner decision; release-only gate).** An owner-controlled **private** store with immutability or legal hold, content-addressed by SHA-256. Options are a private `Blueberry-artifacts` repository's releases or the organisation's object storage.
   * It holds the runtime 8.1.4-bb.4, module.media 1.1.1 and module.asr 1.1.0 packages, the `ph_e2e` driver, and the evidence bundles.
   * Alongside them go the FFmpeg n8.1.4 source (commit `b591b1fc…`, LGPL source mirror) and the tinyasr source revision (GPL corresponding source).
   * It holds no model weights.
   * Public distribution waits for the legal gates and production signing (#80 R-1).

## 6. Non-blocking findings

* **N-1: ASR package bytes depend on the build OS.**
  * `zip_payload()` leaves `ZipInfo.create_system` at CPython's per-OS default: 0 on Windows, 3 on POSIX.
  * An unpatched Linux build gives different archive bytes. The guard refuses it loudly (shown locally), so integrity is intact, but model packages, which can only be rebuilt and never stored, are reproducible only on Windows builders.
  * With `create_system = 0` the Linux build reproduced all 12 files.
  * Hardening: set `zi.create_system` explicitly in `engines/asr/packaging/make_packages.py`, and likewise in `engines/media/packaging/make_packages.py` `zip_payload()`, which `reissue_media.py` reuses, to the value the issuing builder used. This is **byte-neutral for the issuing builders**, so no issued identity changes.
* **N-2: the next `module.asr` version is not package-reproducible yet.**
  * `build_module()` still writes the checkout SHA and run URL into the module manifest.
  * /Brepro makes the DLL reproducible but not the package.
  * Before issuing 1.1.1 or later, either pin the issuing revision as the models do, or follow the 1.1.0 rule: issue once, then take it from the stored artifact.
* **N-3: the pre-guard checkpoint run 48599159398 holds same-version conflicting packages** (module.asr 1.1.0 `86a1354a…` / DLL `85e111a6…`, module.media 1.1.1 `192632b4…`, models `360e7332…`/`8132934b…`/`a7ef6b11…`). They are recorded NOT FOR USE and refused by `check_issued`. Delete these artifacts, together with the eleven GH02 ones, with owner approval, or let them expire on 2027-01-09.
* **N-4: upstream availability.** Model weights and FLEURS depend on pinned Hugging Face revisions that cannot be re-hosted (G11, CC BY 4.0 attribution). If upstream removes them, rebuilds stop (fail-closed). This is an owner risk acceptance item.

## 7. Gates that stay open (not waived)

* **Foundation #80:** R-1 production signing and trust (everything here is test-signed), R-6, R-7 DLL-13, and N-12 activation and catalogue entries.
* **Legal:** FFmpeg LGPL written offer and source mirror; the module.asr GPL-3.0-or-later boundary; G11 model-weight redistribution (not authorised); FLEURS CC BY 4.0 attribution if fixtures are ever distributed.
* **Owner sign-off:** /Brepro for the next module.asr version, and QA-N4.
* **Physical:** Media hardware decode, owner machines, owner corpus and performance.
* **Release-only:** step 3 of §5.

## 8. Closure plan

1. The owner records §5 step 1 (issued manifests in Git) and runs the §5 step 2 preservation job **before 2027-01-08**.
2. Apply N-1 hardening (byte-neutral) at the owner's discretion. N-2 is due before the next module.asr version.
3. Create the #50 tag.
4. The owner promotes #53 into `phase03/integration` through the normal gate.
5. After promotion, close #39 and #46 as superseded, and close #44 and #50 as reports.
6. Close #56, the QA record, after this verdict.
7. Product work (Job Center, UI, persistence) follows `gh-qa02/VERDICT.md` §7, pinning §1 by `(id, version, manifest_sha256)`.

## Evidence index (this directory)

* `evidence/artifact_digests_recomputed.txt`: all 21 artifacts of the three runs.
* `evidence/asr_package_local_reproduction.txt`: 12/12 files reproduced off-platform, plus negative controls.
* `evidence/fleurs_regen_local_aarch64.log`: B-3 independent regeneration.
* `evidence/trial_merge.txt`: §4.
