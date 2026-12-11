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
