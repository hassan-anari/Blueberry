# PH06-MS-INT02 — combined Media + Subtitle product integration record

Status: **combined product candidate verified on its exact head; NOT yet READY-FOR-MEDIA-SUBTITLE-PROMOTION.**
Two items remain open. The coordinated Native 1.6.0 + Director baseline is not promoted yet, so it is not
forward-integrated. The shared contract-pin gates (server-ci, qa-phase03-backend-validation) wait on the coordinated pin
reconciliation (QA02-C1 / Native integration). Media adds no pins and waives no gate.

## 1. Identities

| Part | Identity |
|---|---|
| Media | executable `8e8537b847a9af59fc246dfec188a8482dca0207`, records `9e1b4e0ed77b35a99aee5886ca8fedccfa789bee` |
| Subtitle (consumer) | PR #93 I04 executable `c711c85f8411a8ba29bded39f216017c6fab715d`, records `1a2712c5`; accepted PH06-MS-QA-FINAL (PR #93 comment 7621898702) |
| Baseline | promoted phase03/integration `33631e176d03702f22b77a5499a60167804af8bd` (Planning + Brand) |
| Agent lifetime correction | `6432b12a`, kept unchanged: `bb_shell_agent.c`, `tests/ui/agent/{CMakeLists.txt,bb_agent_fixture.c,test_agent_lifetime.c}` byte-identical to `33631e17` |
| Contract | admitted PR #115 `e76354bf`, one canonical set (byte-identical on Media and Subtitle sides; the merge changed no contract file) |
| Packages | unchanged: runtime.ffmpeg-min 8.1.4-bb.4, module.media 1.1.1, module.asr 1.1.0, model bb.asr.fa.shenava-rizeh-v1.5 1.5.0, bb.subtitle 1.1.0 kit |

Branch `ph06-ms-int02-media-subtitle`; Draft PR #125 (do not merge) -> phase03/integration.

| Commit | What |
|---|---|
| `dc384dd2` | merge Subtitle `c711c85f` into Media `9e1b4e0e`. i18n key union 1229 + 1235 -> 1507 with no differing values. `bb_router.c`, `bb_shell.c` and `bb_shell_priv.h` keep the Media and Subtitle engineering blocks side by side. |
| `513c643f` | forward-integrate `33631e17`. i18n three-way union -> 1774. Header actions use the baseline's single availability block, with the MEDIA-0x actions inside it. `test_ui_router` uses the integrated list (17) plus each engineering configuration's own routes. |
| `6d9b9072` | CI and test: MA-06 runs on the committed tree when `c711c85f` is an ancestor, with no throw-away merge. The Subtitle Studio gates trigger on this branch. H06f also requires the consumer's R14 refusal (MS-F2). |
| `0b5ca339` | records: MS-F1. `tools/ci/ma06/CONSUMER_FINDINGS.md` and `README.md` name the accepted consumer. CF-1..CF-3 are closed, and the `44c3b108` text is marked history. |

## 2. Gates on head `0b5ca339`

| Run | Workflow | Result |
|---|---|---|
| 48804604063 | phase06-ma-i01 (dedicated Media; 4 jobs) | **success** |
| 48804604122 | phase06-subtitle-studio (dedicated Subtitle; kit, Linux sanitizers, Windows) | **success** |
| 48804642212 | contracts-v1 | **success** |
| 48804642287 | phase03-build | **success** |
| 48804642206 | phase03-e2e | **success** |
| 48804642560 | phase03-win-e2e | **success** |
| 48804642406 | server-ci | **failure**: the test job's `contract_delta.py` reports "unapproved contract change" for `contracts/v1/fixtures/transcript/{cases,jcs,projects,store}.json` and `schemas/native/subtitle_project.v1.json`. Those are the admitted #115 files, absent from that gate's pinned delta. Compose passes. |
| 48804642387 | qa-phase03-backend-validation | **failure**, same cause: `test_delta_is_exactly_the_pinned_files` lists exactly those 5 files as extra. 68 passed, 1 failed. |

The two failures are the pending coordinated pin reconciliation (issue #79 item 4 / QA02-C1, Native integration). They
are not waived and not edited here.

MA-06 D1 (Windows, `ev/ma06`): `media_head=0b5ca339 studio_pinned=c711c85f`, "combined product tree: c711c85f is an
ancestor of 0b5ca339; no throw-away merge". `ma_ss_handoff` 32 passed, 0 failed:
- Source reuse and overrides:
  - H04e: the Studio source document **is** the Media document, and documents grow by +1 (the project only).
  - H05b: a repeated handoff reopens the first project with its 3 overrides; projects, documents and content items are unchanged.
- **H06c positive interoperability** (4872 words, 3 parts):
  - The consumer verifies 4872 words and 3 parts, idempotently on a repeat.
  - The consumer's compose `cf58811d…6b50b6046` equals Media's, and Media reassembles all 4872 words.
  - 0 copied transcript documents; the producer parts are byte-identical; nothing is written.
  - Long-transcript editing stays gated (`ss.reason.long_gated`).
- H06a/H06b: the long handoff and the long file import are gated, and nothing is written.
- **H06d** (NEGATIVE control): Media refuses with R13a `incomplete_set`; the consumer refuses with `incomplete_set` / `source_incomplete`; nothing is written.
- **H06e** (NEGATIVE control): Media refuses with R14 `unreferenced_part`; the consumer refuses with `unreferenced_part`; nothing is written.
- **H06f** (NEGATIVE control): duplicated source part. Media refuses with R14 and composes nothing. The consumer refuses with `unreferenced_part` / `source_incomplete` (MS-F2). Nothing is written.

Other Windows Media results:
- ma_core 249/0, ma_conformance 574/0 (cases 63/63, store 63/63, checkpoint ok), ma_tx 85/0.
- ctest 170/170; test_ui_router passes.
- 83 screenshots; contrast 0 below the minimum, lowest 4.55, no exemptions; keyboard PASS.

Subtitle results:
- Windows: ss_studio_ui 258/0, ss_tref_conformance 116/0.
- The Linux sanitizer job succeeded.

**MS-C1 closed.** The final integration candidate contains the PR #117 Q2-B1 delta (`1158758e`, through Media
`8e8537b8`). The same MA-06 step, with `STUDIO_HEAD c711c85f`, reproduced H00a–H06f as PASS with consumer_findings=0 on
the committed combined tree.

The evidence of runs 48786462527 and 48792608930 named the retired `44c3b108` consumer in `CONSUMER_FINDINGS.md`. That
reference is corrected in `0b5ca339` (MS-F1). The run results themselves are unchanged.

MS-F3 (informational) stays as recorded: the consumer's rule id is not compared because `bb_ss_verify_ref` exposes none.

Observation MS-O1 (no gate): a local Linux build with **both** engineering flags fails `test_ui_router.c:151–152`. Subtitle
makes SUB-04 available, so the Phase 02 "SUB-04 never restored" expectation does not hold there. That build configuration
belongs to no CI gate; Subtitle's CI builds only its own targets. Each gate's configuration passes. It is left to the
Subtitle owner, and Media does not edit Subtitle's expectation.

## 3. H-ASR timing-quality obligation: CLOSED

The authoritative disposition is PH06-ASR-Q01 (issue #100 comment 7624010763): **ASR-TIMING-QUALITY-RESOLVED**.
- There is no engine defect, and no one-second duration clamp or limit.
- The 22 words "at exactly 1.000 s" are one recurring word of the looped test fixture, the year ۱۹۶۷ in FLEURS clip
  `15984043101101160472`, repeated 33 times in the 60-minute fixture.
- Its 1.000 s is the decoder's emission span: 25 frames × 40 ms. 11 of the 33 issued copies are 0.960 s.
- module.asr 1.1.0 and every accepted package identity stay unchanged. Nothing is rebuilt or re-versioned, and the contract is untouched.

**Recorded limitation (40 ms, emission-derived timing):**
- Word times are derived from the decoder's emissions on tinyasr's 40 ms frame grid. Every duration is a multiple of 40 ms.
- start = first emission − 0.32 s lag; end = last letter or digit emission + 1 frame − lag.
- About half of all words (2427/4872 in the issued Windows output) have every letter on one emission frame. They show the 40 ms floor, a quantisation floor that carries no acoustic duration information.
- A word's duration is therefore not a measured acoustic duration.

Media preserves the engine's times and `engine.word_timing` exactly (P2). It does not relabel, improve or invent
timestamps. Timing-quality metadata can come only through the admitted contract. No further ASR timing investigation is
part of this integration.

## 4. Still open before READY-FOR-MEDIA-SUBTITLE-PROMOTION

1. Forward-integrate the actual promoted Native 1.6.0 + Director baseline once its coordinated promotion lands, then re-run the dedicated Media and Subtitle gates and all applicable shared CI on that exact head.
2. Get server-ci and qa-phase03-backend-validation green through the coordinated #115 pin reconciliation (QA02-C1). Media makes no pin edit.
3. Long-transcript Studio editing stays gated unless explicitly authorized.

No baseline advance, no merge, no engine rebuild, no package change, no activation, signing or release.

## Checkpoint 2026-12-11T21:40+03:30 — MS-O1 closed, Native 1.6.0 + Director forward-integrated, final gates (NOT READY)

### MS-O1 (closed)
- Diagnosis: outdated fixture, not a router defect. `bb_router_restore` restores only an AVAILABLE screen (REQ-5 review,
  B-UI HANDOFF). `test_ui_router.c` assumed SUB-04 is NOT_IMPLEMENTED, which is false in the Subtitle Studio configuration.
- Fix (test only, `6d2383c9`): the SUB-04 expectation follows its state in the configuration under test (restored as saved
  with BB_ENG_SUBTITLE_STUDIO, Overview otherwise); new control: SET-03 (NOT_IMPLEMENTED in every configuration) is never
  restored. Router code and accepted navigation behaviour unchanged.
- phase06-ma-i01 now builds and tests Subtitle-only and Media+Subtitle in addition to Media-only and default.
  Run 48819025173: ctest Media 163/0, default 164/0, Subtitle-only 160/0, both 164/0. Subtitle-studio 48819025184 success.

### Forward integration of the promoted baseline
- phase03/integration `3c5b00eab3b6940042c1a04f34f2ec0f534a8bbb` (PH05-DS-INT03 NATIVE-1.6.0-AND-DIRECTOR-INTEGRATED,
  PROMOTION_INT03.md). Merge `538d4db2`. Conflicts (7): CMakeLists, bb_router.c, bb_shell.c, bb_shell_packages.c,
  bb_shell_priv.h, i18n en/fa; all resolved by keeping the Media, Subtitle and Director engineering blocks side by side.
  i18n three-way union 1774 + 1394 -> 1944 keys, no value conflicts.
- contracts/, schemas/, server/, tools/contracts/, docs/development/phase03/contracts/ and the Agent lifetime files
  (6432b12a) are byte-identical to 3c5b00ea: QA02-C1 consumed as promoted; no pin edited by this work.
- `3933bb15` (trigger only): phase03-w05-brand also runs head-exact on this branch (same as DS-INT03 0cb21e06).

### Gates on the exact candidate 3933bb15a8cd378a8d525f4225d896cf5e957d7d
| Gate | Run | Result |
|---|---|---|
| phase06-ma-i01 (MA-06 D1 on committed tree, 4 configurations) | 48832423579 | success: ma_ss_handoff 32/0 (H06c-f, H04e, H05b); ctest 168/169/165/169; ma_conformance 577/574; ma_core 249/0; 83 screenshots; keyboard PASS |
| phase06-subtitle-studio | 48832753661 | **FAILURE** Linux sanitizers: ss_studio_ui 261/3 (U185b, U186, U187); Windows + kit success |
| server-ci | 48832441481 | success (was failing before QA02-C1) |
| qa-phase03-backend-validation | 48832441384 | success (was failing before QA02-C1) |
| contracts-v1 / phase03-build / phase03-e2e / phase03-win-e2e | 48832441404 / 48832441518 / 48832441514 / 48832441465 | success |
| phase05-director-studio | 48832447510 | success |
| phase03-cr002-linux | 48832456948 | success |
| phase04-agent-ui | 48832464129 | **NO VERDICT**: hosted runner lost communication during Build (infrastructure) |
| phase04-win-agent-e2e / qa-phase04-agent-backend / phase04-m1-r01 | 48832470495 / 48832476962 / 48832483207 | success |
| phase03-w03a-calendar / phase03-w01-content / phase03-w05-brand | 48832488969 / 48832494085 / 48832423498 | success |

### Open blockers (not waived)
- SS-INT-1 (Subtitle-owned): ss_studio_ui U185b save returned BBF_E_NOT_FOUND `ss.reason.template_missing`; U186/U187
  follow from the unsaved edit. The same suite passed 264/0 on 538d4db2 (identical source; 3933bb15 changes only a
  workflow trigger), 6d2383c9 and 0b5ca339. `pin_verify_now` maps every template-pack lease failure from `catalog_job`
  to NOT_FOUND, so a transient lease failure under sanitizers is reported as a missing template. Intermittent; needs the
  Subtitle owner's disposition. Not patched here.
- phase04-agent-ui: no verdict (runner lost). Needs an authorized re-run of the failed job on 3933bb15.
- Status: **NOT READY-FOR-MEDIA-SUBTITLE-PROMOTION**. H-ASR, MS-C1 and presentation acceptance remain closed.

## PH06-MS-INT03 final closure (2026-12-12)

**Verdict: READY-FOR-MEDIA-SUBTITLE-PROMOTION** on executable `d91312a23166fcd79ba3d39e8914ba4cd02b4c6b` (branch
`ph06-ms-int02-media-subtitle`, Draft PR #125, base `phase03/integration` `3c5b00eab3b6940042c1a04f34f2ec0f534a8bbb`).

### Commits over the INT02 candidate 3933bb15 (records 6ba1c599)
| Commit | Content |
|---|---|
| `f4cfc9c9` | SS-INT-1 discriminating regression U185c (test only) |
| `19164bb4` | SS-INT-1 fix (`src/ui/bb_subtitle.c`) + i18n `ss.reason.packages_busy` (en, fa) |
| `d91312a2` | #127 `65a7bc2b` self-test crash fix adopted verbatim (`src/ui/bb_shell.c` st_shot hunk, identical diff) |

No contract, schema, pin, package identity, engine, or Media/Director/Agent source changed.

### SS-INT-1 disposition: PRODUCT DEFECT, CORRECTED (not infrastructure)
- Path: `bb_ss_save` -> `pin_verify_now` -> `catalog_job` -> `bbf_pkg_lease_asset` -> `pkg_owner_enter_bounded`. On the main
  thread `enter_mode` waits 0 ms (N-12 rule: the main thread never waits) and returns `BBF_E_BUSY` when another thread owns
  the package manager. `pin_verify_now` mapped every non-VERIFY failure to `BBF_E_NOT_FOUND`, so `bb_ss_save` refused with
  `ss.reason.template_missing` and set the pin state to NOT_FOUND although the template was installed and unchanged.
- Trigger in U185b: `bb_ss_select(4)` queues a preview; the save ran 4 frames later without settling, so on a slow
  (sanitizer, queued) runner the preview still held the package manager. Same source passed when the preview had finished
  (538d4db2 run 48826616821); failed on 3933bb15 (48832753661) and on #127 d7ffd5a6 (48839103712).
- Lease lifetime checked: `bbf_pkg_lease_release` / `lease_inventory_json` / `lease_file` take no owner; catalog_job releases
  its lease on every path. No leak or use-after-free (ASan/LSan clean).
- Fix: `BBF_E_BUSY` is propagated; save refuses with `BBF_E_BUSY`, reason `ss.reason.packages_busy`, nothing written, pin
  state and edits kept; the package manager's own message is recorded in place of a stale one. U185b now settles before saving.
- Discriminating control U185c: a second thread owns the package manager (package-private owner calls, test fixture only)
  during the save. Before the fix (probe branch `ph06-ms-int03-ssint1-probe` = f4cfc9c9, run 48948291569): FAIL on Linux
  sanitizers and Windows, `BBF_E_NOT_FOUND ss.reason.template_missing pin 1->2`. After the fix (d91312a2, run 48948421689):
  PASS `BBF_E_BUSY ss.reason.packages_busy pin 1->1 dirty 1 footprint 1`; Linux sanitizers exit 0 pass 221 fail 0, asan/ubsan/lsan 0;
  Windows 222/0; U185b, U186, U187, U187b PASS.

### Agent UI
- 48832464129 (3933bb15) re-run attempt 2: success (runner loss was infrastructure; verdict now recorded).
- 48948436654 on final d91312a2: success.

### Gates on the final executable d91312a2 (17/17 success)
| Gate | Run |
|---|---|
| phase06-ma-i01 (MA-06 D1 on committed tree: ma_ss_handoff 32/0, H06c POSITIVE; ctest 168/169/165/169 for Media, default, Subtitle, Media+Subtitle; 83 screenshots) | 48948421665 |
| phase06-subtitle-studio (kit, Linux sanitizers, Windows) | 48948421689 |
| phase03-w05-brand | 48948421711 |
| phase03-build | 48948426740 |
| phase03-e2e | 48948426732 |
| phase03-win-e2e | 48948426856 |
| contracts-v1 | 48948426742 |
| server-ci | 48948426865 |
| qa-phase03-backend-validation | 48948426844 |
| phase05-director-studio | 48948432152 |
| phase03-cr002-linux | 48948434356 |
| phase04-agent-ui | 48948436654 |
| phase04-win-agent-e2e | 48948438886 |
| qa-phase04-agent-backend-validation | 48948441132 |
| phase04-m1-r01 | 48948443401 |
| phase03-w03a-calendar | 48948445826 |
| phase03-w01-content | 48948448071 |

### Preserved
MS-C1, MS-O1 (4-configuration router test), H-ASR (ASR-TIMING-QUALITY-RESOLVED, 40 ms emission limitation), MA-06 D1.
Pins and packages unchanged: runtime.ffmpeg-min 8.1.4-bb.4, module.media 1.1.1, module.asr 1.1.0, model 1.5.0, bb.subtitle
1.1.0 kit, bb.director 0.8.2 / packs 1.0.1, Native 1.6.0. Still gated: long-transcript editing, production activation.
No baseline advance, merge, signing, or release. #127's navigation feature not imported.
