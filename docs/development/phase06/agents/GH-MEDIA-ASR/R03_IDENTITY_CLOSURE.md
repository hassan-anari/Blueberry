# PH06-GH-R03 — Package identity and CI durability closure (continuation of PR #53)

Status: **READY-FOR-MEDIA-ASR-IDENTITY-RECHECK.** Not for merge. No shared-baseline merge, no activation, no production
trust, no signing, no deployment. Engineering test trust only. Scope: the B-1, B-2, B-3 and C-1 blockers of the independent
verdict `qa/phase06/media-asr/gh-qa02/VERDICT.md` (PR #56 `9f304e3a`). Packaging, workflow and test-host changes only:
**no engine source changed** (`git diff 3ed2ee57 ca21e7d0 -- engines/media engines/asr/src engines/asr/Cargo.*` is empty).

## 1. Candidate

| Item | Value |
|---|---|
| Candidate executable SHA | **`ca21e7d0772193a2acfb7330c5e2435132d1a8bd`** (branch `phase06/media-asr-integration`, forward commits on `ad6aca35`) |
| Commits | `e1829389` B-3 checkpoint · `12fc0c24` B-1/B-2/C-1 + regressions · `ca21e7d0` T14 report fix (test host). Later commits are docs only. |
| Authoritative CI | [phase06-media-asr-adoption run 48604879717](https://github.com/hassan-anari/Blueberry/actions/runs/48604879717) @ `ca21e7d0`, attempt 1, all 6 jobs green |
| Media (Windows x64, product host) | **29/29 PASS** (28 accepted cases unchanged + C06) |
| ASR + Media→PCM→ASR (Windows x64, product host) | **20/20 PASS** (17 accepted cases unchanged + T03c, T14, T15) |
| Linux | adapter unit 21/21 (gcc + clang, ASan + UBSan), `ph_e2e` compiles, fixture regeneration, issuance-guard self-test |
| Supporting runs | 48599159398 @ `e1829389` (B-3 checkpoint: 28/28 + 17/17, no artifact download); 48602652701 @ `12fc0c24` (29/29, 19/20: T14 report-order bug in the test host, fixed in `ca21e7d0`; kept red) |

## 2. Dispositions

| Blocker | Disposition | Evidence |
|---|---|---|
| **B-3** fixture durability | **CLOSED.** The workflow no longer downloads `asr-fixtures` (run 48327097364, artifact 16295073378, expiring 2026-12-11 18:13 +0330); a Linux guard fails the run if it ever does again. `tests/regen_asr_fixtures.py` regenerates `fleurs_core` in CI from `google/fleurs @ 70bb2e84` with prepare.py's own SRC table, SHA-256-verified fetch and selection (imported, unmodified). The f32→s16 conversion is done exactly in Python (round-half-even = the lrintf of the original Ubuntu FFmpeg conversion), so it does not depend on FFmpeg, OS or CPU. Every clip's PCM and WAV hash and the ref.jsonl hash are pinned in `pins.json asr_fixtures_fleurs_core`; the PCM pins were taken from artifact 16295073378 itself (byte-verified copy, digest `6c736568…8bf4`): **120/120 clips sample-identical**, ref.jsonl byte-identical. | Three independent generations per run (Linux x64, both Windows jobs), each `set_pcm_sha256 92f050487083daa4dfeafe04417c14c1e9c67e79a7f5a17c203d5dfefe3c08d8`, pins OK, in runs 48599159398 and 48604879717. All 29 derived adoption fixtures (`fixture_sha256.txt`) and `fixtures.json` are byte-identical to accepted run 48585386164, so test semantics are unchanged. |
| **B-1** model identity | **CLOSED.** One canonical signed manifest per model version: the GH02 identities validated 17/17 (QA recommendation). `make_packages.py` signs model manifests with the **issuing** revision `3ed2ee57` (never the checkout; no run URL in model manifests) and refuses any other bytes (`MODEL_ISSUED_MANIFEST_SHA256`). The manifests were re-derived exactly from the pinned archives before CI. Product pins = `(package_id, version, manifest_sha256)` from `pins.json issued`; the adoption runner pins from that registry (a pin taken by an earlier workflow), never from the current build. Weights are still fetched from pinned upstream revisions and never uploaded; the upload guard is unchanged. | T03c PASS in runs 48602652701 and 48604879717: each run's model packages reproduce 17bfef4a / 7d9cd9fe / 760bd60d, and every pinned case (T03–T09, T13, P01) uses the registry pins. T03b (wrong SHA, missing version, unknown package → never substituted) unchanged PASS. |
| **B-2** ASR reproducibility | **CLOSED by immutable issuance.** `/Brepro` evaluated and implemented: `RUSTFLAGS … -C link-arg=/Brepro`. Three independent builds on separate runners give **byte-identical** `bb_asr.dll` `a85747fe00226369aef971bced6b2a6e90fdc67dd427fc553d341d31d7fa0195` (1 884 672 B, COFF stamp = content hash `0xe8bba5f4`). The accepted `bb_asr.dll` `cf5a7698…` carries a real link timestamp and PDB GUID, so it **cannot** be reproduced; module.asr 1.1.0 is therefore never rebuilt: `make_packages.py --module-package` takes the issued artifact 16425675775 (run 48585386164), verifies manifest, signature, archive, inventory and entry against `MODULE_ISSUED`, and refuses to build 1.1.0. The `/Brepro` DLL is evaluation evidence only and is not packaged; the first `/Brepro`-built issuance must take a new version (1.1.1 or later). | `asr-brepro` ×2 + `windows-asr` build → `asr-brepro-compare`: 1 distinct hash out of 3. Delivered module.asr 1.1.0 = issued bytes (`check_issued` ISSUED). |
| **C-1** Media/runtime identity | **CLOSED.** `reissue_media.py`: module.media 1.1.1 names its issuing revision `3ed2ee57` and run 48585386164 (manifest + NOTICE), refuses any `bb_media.dll` other than `70ae9d21…` and any manifest other than `58983756…`; runtime 8.1.4-bb.4 guard kept (`9d9eb3ee…`); the six FFmpeg DLLs must equal the accepted identities. `check_issued.py` refuses any same-version bytes in every dist. | Run 48604879717 rebuilt both packages byte-identical to the issued ones (SHA256SUMS below). T15: a validly re-signed different manifest under module.media 1.1.1 and model 1.5.0 → package manager `BBF_E_CONFLICT`, issued version kept; `check_issued` refuses. Linux self-test PASS. |

## 3. Canonical engineering identities (`integrations/media_asr/tests/pins.json` → `issued`)

All reproduced or re-delivered byte-identically by run 48604879717.

| Package | Manifest SHA-256 | Signature SHA-256 | Archive SHA-256 | Entry |
|---|---|---|---|---|
| runtime.ffmpeg-min 8.1.4-bb.4 | `9d9eb3eef6bc64d22f837c86892b0b533f24563734ba0908f5badf251eac816f` | `522bc7ed0d7c77d9ee03214bc9a155cd5d3274ddfd86ab715aa0ab8576799839` | `6921126d7b7661fc7f3e318ce9a6fd3ff2e453e59c6bd03303cd5e8316893b50` | six DLLs = accepted 8.1.4-bb.3 |
| module.media 1.1.1 | `589837560a54d20443ad09f4d2d4350a8ed37907cafd35949ea2bb628e0ccd18` | `62d72ce3e2ceb62ad12048a89d562c81decb7136abe471d3d71b1070b613d603` | `3da78ea4d0b25781c249e17da4a8cb03fd9a2bca0fe835fb807753dfff3c5ff4` | `bb_media.dll` `70ae9d21727ee9885c6d40f1d3656391cb81b93e28d8a64e650024f3e5efb4e3` |
| module.asr 1.1.0 | `6459b72e6aa3d62d704e4f63a85821885382115bc96b131fd6f9931559a7020e` | `92e9cc244e16c39988c702596887aa421ef9de55cdeb76581e185c5a988f6c7d` | `a06bbf07dedc8f18f552d22edfd145a6b94d4f546e88efbee9d236129f5e21af` | `bb_asr.dll` `cf5a769887f1b7e5ac2117860ba5c8279c52836cbb4c0b03e421179a9cba7d8b` (issued artifact only) |
| bb.asr.fa.shenava-rizeh-v1.5 1.5.0 | `17bfef4a3307f8ee82a93100f76d5fb6fb9e471b4db7b4aa95ffd48d6fbcc1b9` | `094d35b88cf757d35906aab93d7e35fbc7d841770f69690af4cc465be74bbf62` | `193216658f347c4c446315454c89cdd7b09bf2f51000bd107df5f59b7b50624e` | weights not uploaded |
| bb.asr.fa.shenava-rizeh-v1.6 1.6.0 | `7d9cd9fe10b359d555b1420b1b8e289f1367d4bba2b9395b9d73a3471848205c` | `624d9a126479b07c83445d74f68be36e8eba5252796edd7ee326454bba59a2d3` | `410e79429c46456dd8a17b702e0580969e7509d930ab4433434bdaa40118d641` | — |
| bb.asr.fa.tinyasr-en-fa 2026.12.5 | `760bd60d1dc5732d9631040f9c147e31819758670a503d3952b8710702a9e10c` | `7a7fc9cf597e4552aba62b6d6122527d4a46246c347ed7837e7b5b5718fd0c4e` | `7100e39835a830de6e9466a6566d9c4167162915e8b1aa3d2a1892676b4f8343` | — |

Accepted historical identities are untouched and still refused as downgrades by the 1.5.0 pm (A00, T00): runtime
8.1.4-bb.3, module.media 1.0.2, module.asr 1.0.0 / 1.0.1.

## 4. Superseded — NOT FOR USE (historical QA evidence is kept, nothing deleted)

Recorded in `pins.json issued.superseded_not_for_use`. Never pin, install or publish these.
* Model manifests: v1.5 `45986541…` (GH01) and `4ae6b361…` (ASR run 48352372352); v1.6 `167c75f2…`, `699fdc7a…`; en-fa
  `9c0180c5…`, `03ff9cb2…`. QA #50/#56 acceptance of `4ae6b361…` stays valid for that head; product pins use §3.
* module.asr 1.1.0 `3b1d53ce…` (run 48582858417, artifact 16421539870).
* module.media 1.1.0: version retired (ten checkpoint identities incl. `77be30a3…`, artifact 16417892839 kept as the
  superseded checkpoint record).
* Artifacts `ph06-gh02-media-packages-win64` 16423592588, 16423516060, 16418479840, 16419172523, 16416858929, 16416872695,
  16415084414, 16414134887, 16415401433, 16414202267, 16414400645; `ph06-gh02-asr-package-win64` 16421539870.
* Every package artifact of R03 run 48599159398 (B-3 checkpoint, before the guards: module.media 1.1.1 manifest
  `192632b4…`, module.asr 1.1.0 manifest `86a1354a…`, model manifests `360e7332…`/`8132934b…`/`a7ef6b11…`) and of run
  48602652701 is NOT FOR USE as a package source; use run 48604879717 or the issuing artifacts.

## 5. Targeted regressions added (finite)

| Case | What | Result (run 48604879717) |
|---|---|---|
| C06 | Windows cancel during `media@1.open()`: an exclusive oplock holds the engine inside its FFmpeg file open; the process-wide stop (job cancel + `cancel_all`) lands while it is held; control without cancel | held in open; control BBF_OK; cancel **BBF_CANCELLED** ("open: cancelled"), drained, unload BBF_OK |
| T14 | model removal while leased | leased 1 → `BBF_E_BUSY`, version 1.6.0 kept; after unload leases 0 → removal BBF_OK; the same exact pin → `BBF_E_NOT_FOUND` (-3), no output, no substitute |
| T03c | stable model_pin across independent CI executions | registry pins reproduced in runs 48602652701 and 48604879717 |
| T15 | same-version conflicting bytes refused | module.media 1.1.1 and v1.5 1.5.0 → `BBF_E_CONFLICT`, issued kept; `check_issued` refuses |
| B-3 | reproducible fixture generation | 3 independent generations per run, pinned, identical |

## 6. Windows CI artifacts (run 48604879717) — deliverables separate from evidence

| Kind | Artifact | id | Digest |
|---|---|---|---|
| Deliverable | `ph06-gh02-media-packages-win64` (runtime + module.media packages, `ph_e2e.exe` `b79a7c25dfda6192ab4d0e1f5b19c4996f2f4d55e17a74062cedbb1856b5a244`, driver) | 16431669912 | `sha256:3e66e8ccab6ce41c87242c5501dd6b1bdd5cc5867ad27b91c9ab34fc5ca9aa2b` |
| Deliverable | `ph06-gh02-asr-package-win64` (module.asr 1.1.0 = issued bytes; no weights) | 16433029875 | `sha256:6f04c1a710bcfaffc43d3a4add2af70cfcafa0695c33455997c228a1f0ecb50d` |
| Evidence | `ph06-gh02-media-evidence-win64` | 16433538443 | `sha256:9298df8b5072043d2e5c47795e5b8001087c7bd1ca1407d3238f8bca8cc3dd2c` |
| Evidence | `ph06-gh02-asr-evidence-win64` | 16432414678 | `sha256:4c04a0c829f4a2294b1eb988355d30ecc9156e91854230d1319f73c49309c9aa` |
| Evidence | `ph06-gh02-linux-evidence` | 16433691237 | `sha256:6392f08c464b8d72ea95c44fc611198ede8561dc8fc0e0b6e5bd540a7e33a4df` |
| Evidence | `r03-asr-brepro-evidence-1` / `-2` | 16431039610 / 16433061392 | `sha256:a868e4b7…566e` / `sha256:ccfad6eb…6fc6` |
| Evidence | `r03-asr-brepro-compare` | 16434750195 | `sha256:142dcafc2592ebd88500284b863d18faabaca2a7b0607e61660f4e5587343334` |

Retention: 30 days (Linux evidence 90). The issuing module.asr artifact 16425675775 expires 2027-01-09; durable storage of
the issued deliverables remains a release-only gate (§8).

## 7. Administrative closure preparation (nothing closed or merged)

* PR #44 dependency `000e614a` (the adoption workflow reads `qa/phase06/media/tools/qa_fixtures.py` from it) is kept
  reachable by tag **`qa/ph06-media-qa03-000e614a`**.
* Stale records corrected: PR #53 description; `FILE_HANDOFF_MEDIA.md` (1.1.1, one table); `HANDOFF.md` R03 preface
  supersedes "three unchanged model packages", the `bb_asr.dll`/`asr-fixtures` CI lines and "bb_media.dll reproducible"
  as a package claim; `REISSUE.json` now lists NOTICE.txt as modified, not new.
* Finite consolidation record (to execute only after the identity re-check and the normal promotion of #53 by its owner):

| PR | Kind | Consolidation |
|---|---|---|
| #39 `56f7a924` (tested `63c67513`) | Media impl | Superseded by #53, which contains its full history plus the delta in FILE_HANDOFF_MEDIA. Close as superseded **after** #53 merges; keep the branch. |
| #46 `d623737e` (tested `4a96d3b9`) | ASR impl | Same: history in #53, delta in FILE_HANDOFF_ASR. Close after #53 merges; keep the branch. |
| #44 `000e614a` | Media QA | Report; acceptance stands for module.media 1.0.2. Tag created (above). Close as a report. |
| #50 `75ecc321` | ASR QA | Report; acceptance stands for module.asr 1.0.0. Tag `75ecc321` before closing. Close as a report. |
| #56 `9f304e3a` | Combined QA | Report; never merged. Close after the identity re-check closes. |
| #53 | Adoption carrier | Merge into `phase03/integration` only through the normal promotion gate, by its owner. |

## 8. Gates that stay open (not waived)

Release (Foundation #80: R-1 production signing and trust — everything here is test-signed; R-6; R-7 DLL-13; N-12
activation and catalogue entries), durable storage of issued deliverables beyond artifact retention, licensing (FFmpeg
LGPL written offer and source mirror; module.asr GPL-3.0-or-later boundary; FLEURS CC BY 4.0 attribution if fixtures are
ever uploaded — R03 uploads none), model rights (G11: weight redistribution not authorised), physical hardware (Media HW
decode, owner machines, owner corpus and performance), and owner sign-off of `/Brepro` for the next module.asr version.

Residual note: archive bytes depend on the CI Python's zlib deflate output; the issue guards turn any drift into a loud
failure, never into different bytes under an issued version.
