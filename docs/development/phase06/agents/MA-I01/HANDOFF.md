# PH06-MA-I01 — Media workflow and Job Center product implementation (HANDOFF)

Status: **IN PROGRESS — not ready for acceptance.** Draft PR, not for merge. Engineering test trust only; no signing,
activation, licensing, redistribution, deployment or shared-baseline merge.

## Frozen inputs
| Input | Identity |
|---|---|
| Promoted baseline | `ac7f57bfc85978a27d2343b7bb54ac5f97ef0c0c` (`phase03/integration`) |
| Media/ASR integration | PR #53 (GH01/GH02/GH-R03), PR #95 (GH-INT01) — both closed; identities in `integrations/media_asr/tests/pins.json` → `issued` |
| QA | PR #56 (GH-QA01, GO) |
| Tracking | Issue #100 MA-01..MA-08; `docs/development/phase06/agents/GH-MEDIA-ASR/MEDIA_ASR_PRODUCT_TRACKING.md` |
| Layouts | `docs/design/layouts/MEDIA-01-Media-Library.png`, `MEDIA-02-Asset-Detail-Preview.png` (+ variants), `shared/OV-03-Job-Center-Notifications.png`, `shared/OV-06-Media-Import-Relink-Consent.png`, `shared/OV-10-Transcription-Setup-Model-Selection.png` |
| Subtitle Studio | PR #93 head `6eca3a50c153614da7fb1ec09f8629a63c1269bc` (Draft; owner-stopped handover, unverified) |
| Not touched | Issue #96 (DUR-5 recovery workflow), Media/ASR engines, shared contracts and migrations |

### Exact package pins (product pins are `(package_id, version, manifest_sha256)`)
| Package | Version | Manifest SHA-256 |
|---|---|---|
| runtime.ffmpeg-min | 8.1.4-bb.4 | `9d9eb3eef6bc64d22f837c86892b0b533f24563734ba0908f5badf251eac816f` |
| module.media | 1.1.1 | `589837560a54d20443ad09f4d2d4350a8ed37907cafd35949ea2bb628e0ccd18` |
| module.asr | 1.1.0 | `6459b72e6aa3d62d704e4f63a85821885382115bc96b131fd6f9931559a7020e` |
| bb.asr.fa.shenava-rizeh-v1.5 | 1.5.0 | `17bfef4a3307f8ee82a93100f76d5fb6fb9e471b4db7b4aa95ffd48d6fbcc1b9` |
| bb.asr.fa.shenava-rizeh-v1.6 | 1.6.0 | `7d9cd9fe10b359d555b1420b1b8e289f1367d4bba2b9395b9d73a3471848205c` |
| bb.asr.fa.tinyasr-en-fa | 2026.12.5 | `760bd60d1dc5732d9631040f9c147e31819758670a503d3952b8710702a9e10c` |

Model weights are never committed or uploaded; models are installed by the real package manager from the CI-regenerated
packages (`make_packages.py`), exactly as in the accepted adoption workflow.

## Design (finite)

Isolated engineering configuration **`BB_ENG_MEDIA_WORKFLOW`** (default OFF, same pattern as PR #93's
`BB_ENG_SUBTITLE_STUDIO`): with it OFF the shared baseline is byte-for-byte unchanged in behaviour. With it ON:
`bb_packages` uses TEST trust (engineering build, labelled in `BUILD_CONFIG.txt` and on the page), and the Media pages,
transcription setup and the media-job part of the Job Center are compiled into `bb_ui`.

| Piece | File | Uses only |
|---|---|---|
| Dependency gate (MA-01/04) | `src/ui/bb_media.c` | `bbf_pkg_list_json` (`state`, `manifest_sha256`), `bbf_pkg_verify`, `bbf_pkg_plan` (download size), host `bbf_host_info_by_id` |
| Import (MA-01) | `src/ui/bb_media.c` | `bbf_content_create`, `bbf_asset_register` / `bbf_asset_check` (path + SHA-256, file never moved), media@1 `probe` through `bbf_host_require` |
| Transcription job (MA-02/04) | `src/ui/bb_media_job.c` | `bbf_host_submit` (owner `module.media`), `bb_mt_reader` (per-reader cancel), `bb_mpcm` adapter, `bbf_host_engine_call` asr@1 `transcribe` with exact `model_pin` |
| Job records + recovery (MA-03) | `src/ui/bb_media_store.c` | admitted workspace settings (`bbf_ws_setting_get/set`): one record per job + an index key; no migration, no new job-state contract |
| Transcript + provenance (MA-05) | `src/ui/bb_media_store.c` | domain.v1 `document` entity, `doc_kind "transcript"`, schema `blueberry.transcript.v1` (body = the engine's validated transcript, absolute µs times, `confidence: null` preserved); provenance in the job record; `bbf_pin_add_verified` pins (holder `content`) for every package the transcript used |
| Subtitle handoff (MA-06) | `src/ui/bb_media_store.c` | the transcript document is exactly what PR #93's `bb_ss_import_file` / `doc_kind "transcript"` consumes; re-transcription always creates a NEW transcript document (never updates one), so a Subtitle project's copy and its overrides are never overwritten |
| Views (MA-07/08) | `src/ui/bb_shell_media.c` | existing CUI shell + design tokens; refusal states keyed per status |

### Job record (workspace setting `media.job.<job_uuid>`; index `media.jobs`)
`{"v":1,"job_id","attempt","retry_of"|null,"asset_id","asset_sha256","content_id","language","model":{"package_id","version","manifest_sha256"},"pins":{runtime,media,asr: {"package_id","version","manifest_sha256"}},"state":"queued|running|cancel_requested|succeeded|failed|cancelled|interrupted","stage":"open|decode|transcribe"|null,"result":"BBF_*"|null,"transcript_doc_id"|null,"created_ms","started_ms","finished_ms"}`

* Written durably BEFORE the host job is submitted (state `queued`), on every state change, and at the end.
* At startup (and on workspace open) every record still `queued`/`running`/`cancel_requested` is rewritten to
  `interrupted` — never resubmitted. Retry is an explicit user action that creates a NEW job record (`retry_of`).
* Leases: the job holds module/model leases only through the host job (account 1); after completion, cancellation or
  failure the lease counts are checked in tests (`bbf_pkg_lease_count`) — no orphans.
* Per-job cancel: `bbf_jobs_cancel_id` + `bb_mt_reader_cancel` (job flag + host-gated media@1 per-reader cancel).
  `cancel_all` is never called for an ordinary job.
* Progress: only what the engines report through `bbf_progress` / adapter frame counts against the probed duration;
  otherwise indeterminate (no fabricated values).

Finite proposal (to coordinate with Content Domain I02): a typed local job table is NOT introduced here; the workspace
setting record is the admitted mechanism. If I02 adopts a job entity, the record above maps 1:1 onto it.

## Checkpoints
| # | Remote SHA | Content |
|---|---|---|
| 1 | (this commit; see PR) | branch, plan, handoff [skip ci] |

## Status MA-01..MA-08
All OPEN at checkpoint 1.

## Next action
Implement `bb_media.c` / `bb_media_store.c` (dependency gate, import, job records, recovery) with Linux unit tests over
the real storage, then the job runner and the Windows CI workflow.
