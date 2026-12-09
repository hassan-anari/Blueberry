# GH-MEDIA-ASR — Phase 06 Media→ASR native integration (PH06-GH01) — handoff

Status: **IN PROGRESS** (early checkpoint). Branch `phase06/media-asr-integration` from the accepted baseline
`001b5419ecad1b202c7d56b09a9263e18f31ed44`, Draft PR → `phase03/integration`. Not for merge. Product activation stays
disabled; no shared-contract, Media, ASR or QA branch change.

## Frozen inputs

| Input | Revision / artifact |
|---|---|
| Accepted baseline | `001b5419ecad1b202c7d56b09a9263e18f31ed44` (interop header `contracts/v1/native/bbf_interop_v1.h`, schemas) |
| Media PR #39 | HEAD `56f7a92417aab384ce1dbbc14028d068cf39539f`, tested executable `63c67513b0228d5a85bdbc7ff26d5acf16feb55e`, Windows run 48328783730 (`G-MEDIA-packages-win64` artifact 16297403212, digest `sha256:95a705bce381870de08b0a042e450a0077e4e8dd3460a6d13fbaeb06972f9900`) |
| Media QA PR #44 | HEAD `000e614a5cfdb188a3322bff369c37c99fe5738d`, run 48338778101 (N1 CLOSED, PCM readiness GO) |
| ASR PR #46 | HEAD `1d4fff89410223940a6343d283709f7de4ac95d7`, tested executable `5e617c89fdbe01d1513b459e30baa05d6e87235a`, run 48327097364 (`phase06-asr-win64-test-artifact` 16298196859, digest `sha256:398fda94d73e058b2e3408068f92d44cfd004af9917e6272195b6bbb0fb4021c`) — **independent ASR acceptance pending** |

## Plan

| Part | Content | State |
|---|---|---|
| GH1 | `integrations/media_asr/{include,src}/bb_media_pcm.*` reusable adapter media@1 → `bbf_pcm_source_v1` | adapter + 21 unit tests (fake producer, per-sample oracle) passing on Linux |
| GH2 | timeline continuity (start_us, ranges, gaps, >10 s jumps, overlap drop, rational time, EOS, cancel) | in adapter; Windows E2E pending |
| GH3 | native lifecycle host (both modules, runtime pinning, cancellation, cleanup, repeated cycles) | pending |
| GH4 | Windows E2E with pinned packages + models (WAV, MP4, offsets, ranges, pulls, DA4/DB1, gaps, missing/corrupt, cancel) | pending |
| GH5 | package provenance (module.media 1.0.2, runtime.ffmpeg-min 8.1.4-bb.3 from run 48328783730, module.asr 1.0.0) | pending |
| GH6 | E2E performance/memory | pending |
| GH7 | ADAPTER_INTERFACE.md, INTEGRATION_REQUIREMENTS.md | pending |

## Next action

Windows host + CI workflow `phase06-media-asr`.
