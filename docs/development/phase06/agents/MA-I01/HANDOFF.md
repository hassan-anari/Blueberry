# PH06-MA-I01 — Media workflow and Job Center product implementation (HANDOFF)

Status: **READY-FOR-MEDIA-WORKFLOW-I01-ACCEPTANCE (engineering scope), with the finite remaining dependencies listed
below.** Draft PR #101, not for merge. Engineering TEST trust only; no signing, activation, licensing, redistribution,
deployment or shared-baseline merge. Issue #96 (DUR-5) untouched.

## PH06-MA-I02-CONT — MA-06 completion and open contract decisions (CONT-B)

### MA-06 Media → Subtitle Studio (real producer → consumer, combined throw-away build)
Prior analysis of PR #93 head `75aaa9c9` (unchanged in its later head `3cd804a9`, which only adopts the UX02 shared UI
foundation): `bb_ss_import_file` always created a NEW content item and wrote the source transcript again as a NEW
`document` (duplicate), and `mirror_load` silently stopped at `BB_SS_MAX_WORDS` = 2000 words. The exact dependent patch
is `tools/ci/ma06/pr93_ma06_import.patch` (described in `tools/ci/ma06/README.md`); it is applied ONLY in the throw-away
CI merge (`tools/ci/ma06_merge.py`, PR #93 head pinned to `75aaa9c92804a660db9da1e2f26697f517aff3b4`; applicability to
the branch's current head recorded) and is never pushed to #93. With it:
* a transcript naming a live content item is imported into that item (content identity kept); an identical stored
  transcript document is reused (no duplicate); the same file imported again reopens the existing project (nothing
  created, overrides kept); a different body under the same `transcript_id` → `BBF_E_CONFLICT`, nothing created;
* word ids, segment ids, absolute times, confidence (null kept) and `source` provenance are copied unchanged;
* an oversize transcript (> 2000 words or a project document > 262 144 bytes) and a transcript stored as range parts
  are refused explicitly (`BBF_E_UNSUPPORTED`, reason names D-SS-01) BEFORE anything is created; a stored project over
  the limit is refused on open instead of opened truncated.

`ma_ss_handoff` checks (strict, no informational PASS any more): H03 import bound to the existing content item;
H04a–c word/time/provenance equality; **H04d** content identity — Studio project, project transcript and Media record
share one `content_id`, content items unchanged, the Studio's source transcript document IS the Media document, exactly
one document holds the `transcript_id`, documents +1 (the project only); H05 the earlier project untouched; **H05b**
overrides on the imported project saved, close + reopen with every word and the overrides, re-import → same project,
documents and content items unchanged; **H06** the 60-minute transcript (range parts, set `complete`) is refused
explicitly by the Studio with documents, content items and projects unchanged (long-transcript Studio editing stays
gated).

### Range parts (still a PROPOSAL, not admitted) — validated in CONT-B
Durable part-set identity (set id + ordered part list + set digest written to the job record BEFORE any part document is
created), reconcile after a restart (complete → verified and recovered; incomplete → reported), explicit cleanup of an
incomplete set (deletes exactly the listed parts with their recorded digest; a foreign body under a listed id is never
touched), set-level digest check on every load, grouping by `transcript_id` for consumers. Evidence: `ma_core_test` M10,
`ma_func` F09b (part set complete, set digest verified after reopen). Details: `TRANSCRIPT_PARTS_PROPOSAL.md`.
No storage convention admitted, no entity limit raised, no migration added.

### Open contract decisions (documented here; Media decides neither)
| Decision | Owner | Precise proposed change | Until decided |
|---|---|---|---|
| CD-1 Content Domain: long transcripts as range parts, and where the part list lives | Content Domain I02 (PR #103 / Issue #79) | `domain.v1` documentation: a `transcript` document whose body exceeds `entity.snapshot_max_bytes` MAY be stored as N range-part documents (same `content_id` + `transcript_id`, each a valid `blueberry.transcript.v1` body over a contiguous `source.range_us`, split at segment boundaries, ids unique across parts). Part list: Media recommends a new optional `document` data member `part_of: {set_id, index, count, set_sha256}` (domain.v1 schema change, Content Domain's own process); alternatives (a) the producer's job record as today, (c) a `transcript_set` listing on the content revision | parts written only behind `BB_ENG_MEDIA_WORKFLOW`; no consumer is asked to read them |
| CD-2 Studio D-SS-01: the `subtitle_doc` project embeds the whole transcript (one document, 256 KiB cap → ≈ 2 000 words in practice; `BB_SS_MAX_WORDS` 2000) | owner / PR #93 with Content Domain | keep D-SS-01 option A for the project body, but replace the embedded `transcript` by a reference `transcript_ref: {transcript_id, document_ids[], sha256}` resolved on open (the edited words stored as word-level edits/overrides keyed by word id), or edit per range part (one project per part, ordered by `range_us`); either keeps word ids and absolute times and removes the cap without raising any limit | long-transcript Studio editing GATED: the Studio refuses with a reason, nothing created (H06) |

Capabilities that stay gated: Studio editing of transcripts > 2000 words / > 256 KiB project documents; any consumer of
range parts other than Media's own reassembly; audio playback and glossary additions (pending owner approval); every
production capability (no signing, activation, publication or deployment).

## Candidate
| | |
|---|---|
| Tested executable source | `613e14da9e5c10c8e43d43040d1f883d23acb5c6` (branch `ph06-ma-i01-media-workflow`, base `ac7f57bf`) |
| CI | [phase06-ma-i01 run 48637690362](https://github.com/hassan-anari/Blueberry/actions/runs/48637690362), attempt 1: Windows job 149478431349 SUCCESS, Linux job 149478431776 SUCCESS |
| Shared gates on the same SHA | phase03-build 48637705656, phase03-win-e2e 48637705588, phase03-e2e 48637705360, contracts-v1 48637705429, qa-phase03-backend-validation 48637705457, server-ci 48637705608: all SUCCESS |
| Later commits | docs only (this file) |

### Artifacts (deliverable and evidence separate)
| Artifact | Id | Digest |
|---|---|---|
| `ph06-ma-i01-blueberry-engineering-win64` (portable engineering build, `BUILD_CONFIG.txt` engineering_media_workflow=1; no packages, no weights) | 16451483178 | `sha256:45edaa73c365d80197e0e98add3421c83d2c321e408b4d44cfa8481b57c67566` |
| `ph06-ma-i01-evidence-win64` (ma_core_test, ma_func.json, 28 product-window PNGs + manifest + UIA walks, handoff transcript + schema check, check_issued, ctest) | 16451952793 | `sha256:3af0da5f09fbc0903daf3b5c6d521b1fbd3b2fe8d85d6b915f16e5662842bd44` |
| `ph06-ma-i01-linux-evidence` (ON and OFF builds, ctest) | 16451262327 | `sha256:3977318ca377d019533eb51febdd04c049fdfe27928ac7317586fef103595f19` |

## Frozen inputs
Baseline `ac7f57bf`; PRs #53, #95 (identities), #56 (QA); Issue #100; `MEDIA_ASR_PRODUCT_TRACKING.md`; layouts MEDIA-01/02,
OV-03, OV-06, OV-10; PR #93 head `6eca3a50`. Package bytes: issued artifacts 16423014801 (runtime.ffmpeg-min 8.1.4-bb.4 +
module.media 1.1.1) and 16425675775 (module.asr 1.1.0) of run 48585386164, never rebuilt; model packages rebuilt by
`make_packages.py` from the pinned weights and checked by `check_issued.py`: **6 packages, 0 refused**. Weights never uploaded
(upload guard step).

| Package | Version | Manifest SHA-256 |
|---|---|---|
| runtime.ffmpeg-min | 8.1.4-bb.4 | `9d9eb3eef6bc64d22f837c86892b0b533f24563734ba0908f5badf251eac816f` |
| module.media | 1.1.1 | `589837560a54d20443ad09f4d2d4350a8ed37907cafd35949ea2bb628e0ccd18` |
| module.asr | 1.1.0 | `6459b72e6aa3d62d704e4f63a85821885382115bc96b131fd6f9931559a7020e` |
| bb.asr.fa.shenava-rizeh-v1.5 | 1.5.0 | `17bfef4a3307f8ee82a93100f76d5fb6fb9e471b4db7b4aa95ffd48d6fbcc1b9` |
| bb.asr.fa.shenava-rizeh-v1.6 | 1.6.0 | `7d9cd9fe10b359d555b1420b1b8e289f1367d4bba2b9395b9d73a3471848205c` |
| bb.asr.fa.tinyasr-en-fa | 2026.12.5 | `760bd60d1dc5732d9631040f9c147e31819758670a503d3952b8710702a9e10c` |

## What was built
Isolated engineering configuration `BB_ENG_MEDIA_WORKFLOW` (default OFF; the Linux job proves the OFF build compiles no
Media workflow code and passes its full suite, 140/140).

| File | Content |
|---|---|
| `src/ui/bb_media.h`, `bb_media_core.c` | exact-pin dependency gate, model rows + exact-version plan sizes, job records + restart recovery + explicit retry (workspace settings), media library records, transcript identity check, NEW-document transcript store + verified content pins, producer-side handoff export, MA-07 refusal mapping |
| `src/ui/bb_media_run.c` | the accepted Media→PCM→ASR host sequence: media@1 probe job; transcription host job (owner module.media) with `bb_mt_reader` + `bb_mpcm` + `bbf_host_engine_call(asr@1, exact model_pin)`; per-job cancel = job flag + host-gated per-reader media@1 cancel (never cancel_all); record mirroring; idle engine release (model/media leases); engineering TEST keys inserted per pm handle (engineering configuration only) |
| `src/ui/bb_shell_media.c` | MEDIA-01/02 page, OV-06 import consent, OV-10 transcription setup, media jobs panel, provenance, Subtitle handoff action, MA-07 cards, BB_MA_SELFTEST shot list |
| shared, guarded by `#ifdef BB_ENG_MEDIA_WORKFLOW` | `bb_router.c` (MEDIA-01/02 available), `bb_shell.c` (dispatch, quiesce, self-test hook), `bb_shell_priv.h`, `bb_shell_jobs.c` (localised media job title/stage in OV-03), `tests/ui/test_ui_router.c` (+2 routes) |
| build/CI | `cmake/BBEngMediaWorkflow.cmake`, `tests/media_workflow/*`, `.github/workflows/phase06-ma-i01.yml`, root `CMakeLists.txt` option, `assets/i18n/en.json` / `fa.json` (+112 keys each) |

No CUI source or patch changed (no coordination change needed for #67/#86); textual overlap with #93 in `bb_router.c`,
`bb_shell.c`, `bb_shell_priv.h`, `CMakeLists.txt`, `assets/i18n/*` (independent guarded blocks; resolve on integration).

## Test results (run 48637690362, Windows x64, real package manager + issued bytes + host jobs + engines + persisted records)
`ma_core_test` 156/156 · `ma_func` **25/25** · handoff transcript validates against `transcript.v1.json` · ctest 139/139
(production-trust suites run in the default configuration: Linux OFF 140/140) · product window self-test 28/28 screenshots,
UIA walks 5/5.

| Case | Evidence (ma_func.json) |
|---|---|
| F01a/b | before install all MISSING; after import of the issued bytes 0 not OK, deep `bbf_pkg_verify` OK, manifest digests exactly the pins |
| F02a–d | import refused before install (UNAVAILABLE, nothing registered); WAV with Persian/Latin/Persian-digit name READY (108.84 s, pcm_s16le); `video_only.mp4` UNSUPPORTED; transcription of it refused before any job |
| F03a–d | `sp_off.mkv` (+12.345 s): SUCCEEDED, 146 words, first word at 16 745 000 µs (absolute), 146 `confidence: null` kept (engine provides none); record pins model id/version/manifest sha; transcript digest = asset digest; verified content pins for runtime/media/asr/model; provenance JSON |
| F04a–d | per-job cancel at open / decode / transcribe → CANCELLED (not failed), no transcript; after idle release model leases 0, module.asr/media leases 0, asr unloaded (runtime process-pinned by the host, 5) |
| F05a–c | child killed mid-transcription → after restart INTERRUPTED (1 recovered, nothing resubmitted); explicit retry SUCCEEDED attempt 2 with retry_of; history 8 records (3 succeeded, 4 cancelled, 1 interrupted) |
| F06a–c | model removal while leased BUSY; after release OK; same exact pin NOT_FOUND (no substitute) |
| F07a–c | other manifest digest VERIFY; uninstalled model NOT_FOUND; source changed after import VERIFY |
| F08a/b | exported handoff identical to the stored body; re-transcription → new document, first one byte-identical |

## MA status
| ID | Status | Note |
|---|---|---|
| MA-01 | DONE (engineering) | F01, F02; dependency panel in the product (verified / missing / unverified / incompatible / inactive / unknown) |
| MA-02 | DONE (engineering) | F03, F02d; explicit language + exact installed model; invalid input refused before a job |
| MA-03 | DONE (engineering) | F04, F05, F06; Job Center: media jobs panel + OV-03 rows with real consumed-PCM fraction; persisted history |
| MA-04 | DONE, one dependency | F07, F06; download size comes from `bbf_pkg_plan` of the exact version and is shown as **unknown** when no catalogue is configured (CI has none) — dependency D2 |
| MA-05 | DONE (engineering) | F03; provenance visible in the product (MA-PROV screenshots) |
| MA-06 | PARTIAL (producer side DONE) | F08 + schema validation; Studio import (`bb_ss_import_file`) compiled only with `BB_ENG_SUBTITLE_STUDIO`, not exercised: PR #93 is owner-stopped and unverified — dependency D1 |
| MA-07 | DONE (functional), visual partial | distinct EN/FA title/body/action/icon per state (ma_core_test M08); interrupted/cancelled/unsupported/missing-deps rendered in screenshots; BUSY/NOT_FOUND/VERIFY cards shown in the product when triggered but not captured |
| MA-08 | PARTIAL | 28 real Windows windows (EN/FA × Light/Dark × 1600×1000 + 1280×720), mixed-direction filename, Persian digits in durations/progress, live progress + OV-03, UIA 5/5 (every focusable control named). Not done: measured contrast, scripted keyboard traversal, FA owner review |

## Finite remaining dependencies
- **D1 (MA-06, PR #93)**: build the combined configuration (`BB_ENG_SUBTITLE_STUDIO=ON` + `BB_ENG_MEDIA_WORKFLOW=ON`) once #93 is
  resumed and passes its suite; then one test: handoff → `bb_ss_import_file` → word ids/times/provenance equal, existing project
  overrides unchanged (the producer never updates a transcript document, so overrides cannot be overwritten from this side).
- **D2 (MA-04)**: a signed catalogue entry for the model packages so the download size is a real number; blocked by G11
  (redistribution) and #80 R-1 — the UI says "unknown" until then.
- **D3 (MA-08)**: owner review of the 112 FA strings; contrast measurement and keyboard traversal of the Media page; physical IME,
  Narrator and per-monitor DPI stay physical owner tests (not claimed).
- **D4 (Content Domain I02)**: job/asset records use admitted workspace settings (`media.job.<id>`, `media.jobs`,
  `media.asset.<id>`, `media.assets`); finite proposal: if I02 adopts a local job/asset entity, these records map 1:1 (fields in
  `bb_ma_job_to_json` / `bb_ma_asset_put`). No migration or shared job-state contract was introduced.
- **D5**: a transcript body larger than `entity.snapshot_max_bytes` (256 KiB, roughly > 25 min of speech) is refused by storage
  and the job is FAILED with that status; chunked transcripts need a Content Domain decision.

## Known limitations (not hidden)
- The asset hash is computed by `bbf_asset_register` on the UI thread (blocks the frame for large files).
- A cancel requested from the generic OV-03 row reaches the decoder through the next `bb_ma_poll` (per-reader cancel), the
  job flag immediately.
- The process-wide runtime lease (5) is held by the host by design (runtime never unloaded).

## Reproduce
`cmake -S . -B build -G Ninja -DBB_FETCH_DEPS=ON -DBB_BUILD_TESTS=ON -DBB_ENG_MEDIA_WORKFLOW=ON && cmake --build build --target ma_func`
then the steps of `.github/workflows/phase06-ma-i01.yml` (issued artifacts, make_packages, fixtures, `ma_func run`, then
`LOCALAPPDATA=<root parent> BB_UI_SELFTEST=1 BB_MA_SELFTEST=1 blueberry.exe`).

## Checkpoints
`4c161911` plan · `c36e94f7` model · `1b5304fd` runtime + ma_func + CI · `ed1ce4ab` · `97ebe63b` UI · `beb86a47` self-test ·
`b76864c4` · `a9b1d896` · `f691f5e0` (first green) · **`613e14da` candidate** · then this docs commit.

## Next action
Owner: focused acceptance of `613e14da` for MA-01..MA-05/MA-07 (engineering scope) and disposition of D1–D5.
