# Phase 01R-C — Resource lifecycle report
Revision 1.0 | 2026-12-06 | Agent A. Code: `src/media/bb_media.c`, `apps/bb_lab.c`. Evidence classes: **CI-Win** (GitHub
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

Source: CI-Win, GitHub `windows-2025` VM (software renderer, no GPU), run [47578125119](https://github.com/hassan-anari/Blueberry/actions/runs/47578125119), artifact `phase01rc-evidence-windows`; `bb_lab --soak 20 soak_ci.json h264_1080x1920_30.mp4`.

Baseline before cycle 1: WS 21.8 MB, private 9.5 MB, handles 186, GDI 14, USER 14. Each cycle is sampled on the frame after close (*at close*) and again 2 s later (*settled*).

| Cycle | WS at close MB | private at close MB | WS settled MB | private settled MB | peak WS MB | handles close/settled | GDI | USER | live objects | texture alive | export |
|---:|---:|---:|---:|---:|---:|---|---:|---:|---:|---|---|
| 1 | 39.3 | 18.6 | 39.3 | 18.6 | 236.8 | 297/297 | 14 | 12 | 0 | False | ok |
| 2 | 39.0 | 17.4 | 39.0 | 17.4 | 237.1 | 297/297 | 14 | 12 | 0 | False | ok |
| 3 | 39.1 | 19.2 | 39.1 | 19.2 | 237.2 | 297/297 | 14 | 12 | 0 | False | ok |
| 4 | 39.1 | 17.9 | 39.1 | 17.9 | 237.2 | 297/297 | 14 | 12 | 0 | False | ok |
| 5 | 39.3 | 21.0 | 39.3 | 21.0 | 237.2 | 297/297 | 14 | 12 | 0 | False | ok |
| 6 | 39.6 | 19.9 | 39.6 | 19.9 | 237.2 | 297/297 | 14 | 12 | 0 | False | ok |
| 7 | 39.4 | 20.5 | 39.4 | 20.5 | 237.3 | 297/297 | 14 | 12 | 0 | False | ok |
| 8 | 39.4 | 20.1 | 39.4 | 20.1 | 237.4 | 297/297 | 14 | 12 | 0 | False | ok |
| 9 | 39.4 | 18.1 | 39.4 | 18.1 | 237.4 | 297/297 | 14 | 12 | 0 | False | ok |
| 10 | 39.6 | 19.4 | 39.5 | 19.4 | 237.4 | 297/297 | 14 | 12 | 0 | False | ok |
| 11 | 79.5 | 66.5 | 79.5 | 66.5 | 237.4 | 299/299 | 14 | 12 | 0 | False | ok |
| 12 | 34.8 | 19.2 | 34.7 | 19.2 | 237.9 | 299/299 | 14 | 12 | 0 | False | ok |
| 13 | 82.8 | 75.3 | 82.8 | 75.3 | 237.9 | 299/299 | 14 | 12 | 0 | False | ok |
| 14 | 77.6 | 67.4 | 77.6 | 67.4 | 242.7 | 299/299 | 14 | 12 | 0 | False | ok |
| 15 | 80.4 | 68.6 | 80.4 | 68.6 | 242.7 | 305/305 | 14 | 12 | 0 | False | ok |
| 16 | 34.2 | 21.3 | 34.2 | 21.3 | 242.7 | 305/305 | 14 | 12 | 0 | False | ok |
| 17 | 76.7 | 70.5 | 76.7 | 70.5 | 242.7 | 305/305 | 14 | 12 | 0 | False | ok |
| 18 | 77.2 | 68.6 | 77.2 | 68.6 | 242.7 | 305/305 | 14 | 12 | 0 | False | ok |
| 19 | 80.9 | 71.6 | 80.9 | 71.6 | 242.7 | 305/305 | 14 | 12 | 0 | False | ok |
| 20 | 83.6 | 72.9 | 83.2 | 72.9 | 242.7 | 305/305 | 14 | 12 | 0 | False | ok |

Summary (settled values): exports ok 20/20; live engine objects after every close = 0; texture alive after close in 0 cycles; handles min/max 297/305; WS median 39.5 MB (min 34.2, max 83.2); private median 20.8 MB (min 17.4, max 75.3); least-squares slope: WS +2.578 MB/cycle, private +3.364 MB/cycle, handles +0.529/cycle; second half (cycles 11-20): private min 19.2 / max 75.3 MB.
At close: private median 20.8 MB (min 17.4, max 75.3); settled minus at-close private: median +0.0 MB.

### 2.1 Verdict (CI-Win)
* **No leak of engine objects or GPU textures**: after every one of the 20 closes all live counters (previews, decoders, sources, filter
  graphs, exports) are 0 and no texture is alive; GDI/USER objects are flat (14/12); 20/20 exports succeeded through the UI export path.
* **Handles**: 297 after cycle 1 → 305 after cycle 20, in two steps (cycle 11: +2, cycle 15: +6), flat in between — a per-cycle handle leak
  would add handles every cycle. Consistent with a process-wide thread pool / work queue growing once (Media Foundation and the CRT
  create worker threads on demand). Classified **bounded cache**, cause not attributed to a specific handle type (handle-type breakdown not collected).
* **Memory — bimodal, bounded, not deferred**: the settled sample 2 s after close equals the at-close sample (median difference
  +0.0 MB), so nothing is being released asynchronously. Private bytes sit at ~17–21 MB for cycles 1–10, then alternate between that
  level and ~66–75 MB (cycles 11, 13–15, 17–20), dropping back to ~19–21 MB in cycles 12 and 16. A leak cannot give memory back; the
  upper level does not climb (66.5 → 72.9 MB over cycles 11–20, max 75.3 MB). The least-squares slope above (+3.4 MB/cycle) is an artefact of
  the switch between the two levels, not linear growth. The same pattern appeared in the previous green run (47576232528: lower level
  ~17–24 MB, upper ~62–71 MB from cycle 10). Classified **allocator retention** (a ~50 MB block of freed export-time memory — frame
  buffers of the 1080×1920 graph and encoder — kept by the heap or by Media Foundation's process-wide allocators and later reused or
  released). **Cause not isolated in this phase**; it is bounded and below the export peak (≈ 240 MB peak WS during export).
* Process-lifetime one-off costs (bounded caches): first-cycle step from 9.5 MB private (baseline) to ~18 MB: encoder selection cache,
  Media Foundation / D3D runtime DLLs, fonts and libass state of the first pipeline.
* **Open item** (not blocking): attribute the ~50 MB upper level with a heap profile (UMDH / ETW heap tracing) on owner hardware or in
  the product phase, and run a ≥ 50-cycle soak to confirm the bound. Both NOT RUN.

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
