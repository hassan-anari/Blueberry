# Phase 01R-C — Resource lifecycle report
Revision 0.1.0 | 2026-12-06 | Agent A. Code: `src/media/bb_media.c`, `apps/bb_lab.c`. Evidence classes: **CI-Win** (GitHub
`windows-2025` VM, software renderer, no GPU), **Local-Linux** (sandbox, system FFmpeg 7.1, development only), **Device** (owner PC: NOT RUN).

## 1. Audit — every owned resource, who frees it, on which paths
| Resource | Owner / created in | Freed in | open/close | switch video | playback | export | cancel | error paths | editor close / exit | Finding |
|---|---|---|---|---|---|---|---|---|---|---|
| `AVFormatContext` | `src_open`, `bb_decoder_open`, `bb_media_probe`, `decode_audio`, waveform | `src_close` / `bb_decoder_close` / local close | ✓ | ✓ (pipeline closed before reopen) | n/a | ✓ | ✓ | ✓ (every early return closes) | ✓ | OK |
| `AVCodecContext` (video/audio dec, encoders) | same + `bb_render_export` (`ve`, `ae`), `try_encoder` | `avcodec_free_context` | ✓ | ✓ | n/a | ✓ incl. new encoder-fallback path | ✓ | ✓ | ✓ | OK |
| `AVFrame` / `AVPacket` | preview (`held`, `ahead`, `out`, `pkt`), decoder (`frame`, `sw`, `pending`), export (`df`, `ff`, `af`, `pkt`, `opkt`, per-chunk audio frames), source download frame `xfer` | matching `*_free` | ✓ | ✓ | refs moved/unref'd per frame | ✓ | ✓ | ✓ | ✓ | OK; `xfer` added with hw decode, freed in `src_close` |
| Filter graphs | `graph_open` (lazy, from first frame; re-opened on format change) | `graph_close` (counted) | ✓ | ✓ | one graph per pipeline | ✓ | ✓ | ✓ (`graph_close` on every exit, also when never opened) | ✓ | OK |
| `SwsContext`, RGBA/rotate buffers | `bb_decoder` (`sws_getCachedContext`) | `bb_decoder_close` | ✓ | — | cached per size | — | — | ✓ | ✓ | OK (bounded: one context + two buffers per decoder) |
| `SwrContext`, `AVAudioFifo`, sample buffers | `decode_audio`, export audio path | local free / `fail_early` | ✓ | — | — | ✓ | ✓ | ✓ | — | OK |
| HW device refs (`AVBufferRef`) | `hw_attach` (decoder, preview, export) | `av_buffer_unref` in `src_close` / `bb_decoder_close`; decoder ctx ref freed with the context | — | ✓ | ✓ | ✓ | ✓ | ✓ (also on CPU-fallback re-open) | ✓ | OK |
| Encoder probe contexts | `try_encoder` | same function | — | — | — | **changed**: probed once per process (Phase 01A probed all 5 encoders, loading every vendor runtime, on *every* export) | — | ✓ | — | Fixed (cached) |
| GPU texture (`cui_texture`) | `update_video_texture` (create on size change) | `release_texture` → destroyed at the start of the next frame; `lab_destroy` | — | **Fixed**: Phase 01A never destroyed the texture on video switch or exit | no re-upload of unchanged frames | — | — | — | **Fixed** (exit) | Fixed |
| Preview pipeline (`bb_preview`) | `rebuild_style` | `bb_preview_close` on every style/source change, `close_video`, `lab_destroy` | ✓ | ✓ | — | — | — | ✓ | **Fixed**: exit now closes it after the export worker stopped | OK |
| Export worker thread + `bb_job` | `run_async(export_job)` | thread exits; `L->busy=0` | — | — | — | ✓ | ✓ (cancel flag, temp removed) | ✓ | **Fixed**: `lab_destroy` cancels and waits (≤ 30 s) before freeing state (Phase 01A could free `lab` under a running export) | Fixed |
| Temp files (`*.part.mp4`, `*.part` WAV) | export / audio extract | removed on cancel/error, atomic rename on success | — | — | — | ✓ | ✓ (MEDIA-CANCEL) | ✓ (MEDIA-DISK-FULL*) | — | OK |
| Live-object counters | `LIVE_INC/DEC` around previews, decoders, sources, graphs, exports | — | — | — | — | — | — | — | — | New: `bb_live_get()`; self-test asserts all 0 at the end (`MEDIA-LIFECYCLE-LIVE-OBJECTS`) |

## 2. Repeated-cycle soak
`bb_lab --soak N out.json video` drives the real window: import → wait 0.3 s → play 1 s → three seeks → export (the UI's export
worker, 1080×1920 + ASS) → close video → next frame → record working set, private bytes, handle count, GDI/USER objects, live engine
objects and whether a texture is still alive.

Source: CI-Win, GitHub `windows-2025` VM (software renderer, no GPU), run [47576232528](https://github.com/hassan-anari/Blueberry/actions/runs/47576232528), artifact `phase01rc-evidence-windows`; `bb_lab --soak 20 soak_ci.json h264_1080x1920_30.mp4`.

Baseline before cycle 1: WS 21.8 MB, private 9.5 MB, handles 186, GDI 14, USER 14.

| Cycle | WS MB | private MB | peak WS MB | handles | GDI | USER | live engine objects | texture alive | export |
|---:|---:|---:|---:|---:|---:|---:|---|---|---|
| 1 | 38.7 | 17.3 | 237.0 | 297 | 14 | 12 | 0 | False | ok |
| 2 | 39.1 | 17.5 | 237.6 | 297 | 14 | 12 | 0 | False | ok |
| 3 | 39.3 | 19.1 | 237.6 | 297 | 14 | 12 | 0 | False | ok |
| 4 | 39.2 | 19.0 | 237.6 | 297 | 14 | 12 | 0 | False | ok |
| 5 | 39.3 | 18.4 | 237.6 | 297 | 14 | 12 | 0 | False | ok |
| 6 | 39.5 | 20.2 | 237.6 | 297 | 14 | 12 | 0 | False | ok |
| 7 | 39.5 | 19.2 | 237.6 | 297 | 14 | 12 | 0 | False | ok |
| 8 | 39.4 | 18.9 | 237.7 | 297 | 14 | 12 | 0 | False | ok |
| 9 | 39.6 | 20.7 | 237.9 | 297 | 14 | 12 | 0 | False | ok |
| 10 | 39.7 | 20.2 | 237.9 | 297 | 14 | 12 | 0 | False | ok |
| 11 | 78.7 | 62.4 | 237.9 | 297 | 14 | 12 | 0 | False | ok |
| 12 | 39.8 | 19.2 | 242.5 | 297 | 14 | 12 | 0 | False | ok |
| 13 | 82.1 | 67.6 | 242.5 | 297 | 14 | 12 | 0 | False | ok |
| 14 | 86.6 | 69.2 | 243.5 | 297 | 14 | 12 | 0 | False | ok |
| 15 | 85.5 | 67.0 | 245.5 | 299 | 14 | 12 | 0 | False | ok |
| 16 | 39.9 | 23.6 | 245.5 | 299 | 14 | 12 | 0 | False | ok |
| 17 | 80.5 | 67.5 | 245.5 | 299 | 14 | 12 | 0 | False | ok |
| 18 | 84.5 | 69.0 | 245.5 | 299 | 14 | 12 | 0 | False | ok |
| 19 | 87.5 | 70.9 | 245.5 | 299 | 14 | 12 | 0 | False | ok |
| 20 | 81.6 | 66.0 | 245.5 | 301 | 14 | 12 | 0 | False | ok |

Summary: exports ok 20/20; live engine objects after every close = 0; texture alive after close in 0 cycles; handles min/max 297/301; WS median 39.8 MB (min 38.7, max 87.5); private median 20.4 MB (min 17.3, max 70.9); least-squares slope over all cycles: WS +2.899 MB/cycle, private +3.249 MB/cycle, handles +0.155/cycle.

## 3. Classification method
* **Leak**: live engine objects or textures non-zero after close, or handles/private bytes rising roughly linearly cycle over cycle after warm-up.
* **Allocator retention**: a step up in private bytes / working set during the first cycles (heap growth that the CRT keeps for reuse,
  libass/FreeType caches inside a pipeline that is freed but whose pages the heap keeps), then a plateau.
* **Bounded caches**: process-lifetime objects created once on first use (encoder selection, vendor runtime DLLs loaded by the first
  probe, D3D/MF runtime DLLs) — a one-off step, not per cycle.
The working set is **not** trimmed artificially (no `EmptyWorkingSet`/`SetProcessWorkingSetSize`); numbers are what Windows reports.

## 4. Not run
GPU-texture lifecycle on a real GPU renderer (CI uses CUI's software renderer — textures are CPU memory there); hardware-decode
device lifecycle with frames actually on the GPU; owner-machine soak. Owner command: `run_selftest.cmd` (QA overlay) runs the
20-cycle soak on the bundled fixture; WINDOWS_VALIDATION_GUIDE §5.
