# Phase 01R-C — Preview rendering report
Revision 0.1.0 | 2026-12-06 | Agent A. Code: `apps/bb_lab.c` (`update_video_texture`, `page_subtitles`), `src/media/bb_media.c`
(`bb_preview_*`), CUI patch `patches/cui/0002-image-update-no-redraw-in-frame.patch` (BB-CUI-002).

## 1. Root cause of the Phase 01A behaviour (owner observation: significant GPU 3D use while paused)
Two defects combined into a redraw loop on the Subtitles page whenever a video was loaded:
1. `page_subtitles` called `cui_image_update()` on **every frame**, even when `bb_preview_frame_at()` returned the cached image of
   the same frame (the pipeline already avoided re-decoding/re-filtering; only the upload was unconditional).
2. CUI's `cui_image_update()` ends with `cui_request_redraw()`. Called while a frame is being built, that schedules **another** frame,
   which uploads again, which schedules another … → the window redrew at the display refresh rate forever, re-uploading a
   540×960 RGBA texture (2 MB) each time, even paused. On a GPU renderer this is the observed 3D-engine load; on the CI software
   renderer it is CPU load.
During playback the same loop drew at the display rate (e.g. 60–144 Hz) although the video changes 30 times per second.

## 2. Fix (kept simple)
* **Frame identity**: the preview pipeline issues a `serial` for every new output image (new pts, or a re-render after re-open; serials
  are unique across pipelines) and exposes `shown_pts_us` / `next_pts_us` / decode, render and seek counters (`bb_preview_get_stats`).
* **Invalidation key** in the lab: `(pipeline generation, serial, width, height)`; the generation bumps whenever the pipeline is
  re-opened, which is exactly when the **video source** or the **style revision** changes (both re-open it); the serial changes with the
  displayed frame / pts; dimensions re-create the texture. If the key is unchanged: no upload, no redraw request.
* **BB-CUI-002**: `cui_image_update()` requests a redraw only when called *outside* a frame; an update inside a frame is drawn by that frame.
* **Media-clock scheduling**: while playing, the position is the wall clock anchored at the media position (as before); the next redraw
  is a wake-up at the next frame's pts (`next_pts_us`), not every display refresh.
* **Minimized window**: no decode / filter / upload; the clock keeps running with a 0.25 s wake-up for end-of-media; on restore the
  correct frame for the current position is shown. **Inactive tab**: the Subtitles page is not built, so nothing is decoded or uploaded.
* **Style edits** are coalesced to at most one pipeline re-open per 100 ms (slider drags previously re-opened the pipeline — file,
  decoder, libass and fonts — on every frame of the drag); the final value is always applied.
* Textures released mid-frame (video switch / close) are destroyed at the start of the next frame (never while the current draw list
  references them); the texture is now destroyed on exit.
* `BB_PREVIEW_LEGACY=1` restores the Phase 01A upload behaviour (texture re-upload every frame) for A/B measurement in the same binary.
  (BB-CUI-002 stays active in both modes.)

Correctness checks kept/added: seeking (`SUB-PREVIEW-PIPELINE`, sequential + jumps, identical to the one-shot graph), new
`SUB-PREVIEW-IDENTITY` (51 requests inside one frame interval → same serial, 0 extra decodes, 0 extra renders; the next frame →
new serial, +1 render, look-ahead pts > shown pts), `SUB-PREVIEW-REOPEN-NEW-ID` (a re-opened pipeline never reuses an id, so a style
change can never be mistaken for "unchanged"), golden frames preview-vs-export (`SUB-GOLDEN:*`) for all four animation presets.

## 3. Measurements
Source: CI-Win, GitHub `windows-2025` VM (software renderer, no GPU), run [47576232528](https://github.com/hassan-anari/Blueberry/actions/runs/47576232528), artifact `phase01rc-evidence-windows`; `bb_lab --bench-media 8 out.json h264_1080x1920_30.mp4` (8 s per phase), same binary, same fixture.

| Mode | Phase | UI frames/s (whole phase) | steady window s | steady frames/s | texture uploads/s | uploads | decoded | rendered | CPU % (1 core) | WS end MB | private max MB | GPU 3D % |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| new (identity-keyed upload) | idle_no_video | 1.75 | 0.00 | 0.00 | 0.00 | 0 | 0 | 0 | 3.91 | 32.3 | 19.2 | n/a (no GPU counters) |
| new (identity-keyed upload) | loaded_paused | 8.25 | 0.00 | 0.00 | 0.12 | 1 | 2 | 1 | 1.95 | 59.7 | 44.3 | n/a (no GPU counters) |
| new (identity-keyed upload) | playing | 30.10 | 6.49 | 30.05 | 29.86 | 239 | 238 | 239 | 59.53 | 67.0 | 51.2 | n/a (no GPU counters) |
| new (identity-keyed upload) | playing_minimized | 5.62 | 6.43 | 4.04 | 0.00 | 0 | 0 | 0 | 0.39 | 67.0 | 51.1 | n/a (no GPU counters) |
| new (identity-keyed upload) | playing_other_tab | 9.62 | 0.00 | 0.00 | 0.00 | 0 | 0 | 0 | 1.17 | 67.3 | 51.6 | n/a (no GPU counters) |
| new (identity-keyed upload) | paused_after_play | 4.75 | 0.00 | 0.00 | 0.00 | 0 | 0 | 0 | 1.17 | 67.3 | 51.6 | n/a (no GPU counters) |
| new (identity-keyed upload) | export | 51.05 | 2.06 | 60.29 | 0.00 | 0 | 0 | 0 | 221.78 | 75.9 | 293.4 | n/a (no GPU counters) |
| new (identity-keyed upload) | after_export | 1.62 | 0.00 | 0.00 | 0.00 | 0 | 0 | 0 | 0.20 | 75.9 | 57.9 | n/a (no GPU counters) |
| legacy (`BB_PREVIEW_LEGACY=1`, Phase 01A upload) | idle_no_video | 1.75 | 0.00 | 0.00 | 0.00 | 0 | 0 | 0 | 3.52 | 32.1 | 19.3 | n/a (no GPU counters) |
| legacy (`BB_PREVIEW_LEGACY=1`, Phase 01A upload) | loaded_paused | 8.24 | 0.00 | 0.00 | 8.24 | 66 | 2 | 1 | 9.56 | 59.7 | 44.3 | n/a (no GPU counters) |
| legacy (`BB_PREVIEW_LEGACY=1`, Phase 01A upload) | playing | 30.10 | 6.49 | 30.05 | 30.10 | 241 | 238 | 239 | 59.13 | 67.1 | 51.1 | n/a (no GPU counters) |
| legacy (`BB_PREVIEW_LEGACY=1`, Phase 01A upload) | playing_minimized | 5.62 | 6.45 | 4.03 | 0.00 | 0 | 0 | 0 | 0.00 | 67.1 | 51.0 | n/a (no GPU counters) |
| legacy (`BB_PREVIEW_LEGACY=1`, Phase 01A upload) | playing_other_tab | 9.62 | 0.00 | 0.00 | 0.00 | 0 | 0 | 0 | 1.56 | 67.4 | 51.5 | n/a (no GPU counters) |
| legacy (`BB_PREVIEW_LEGACY=1`, Phase 01A upload) | paused_after_play | 4.75 | 0.00 | 0.00 | 4.75 | 38 | 0 | 0 | 4.49 | 67.4 | 51.5 | n/a (no GPU counters) |
| legacy (`BB_PREVIEW_LEGACY=1`, Phase 01A upload) | export | 53.09 | 1.77 | 62.60 | 53.09 | 174 | 0 | 0 | 298.42 | 74.5 | 293.9 | n/a (no GPU counters) |
| legacy (`BB_PREVIEW_LEGACY=1`, Phase 01A upload) | after_export | 1.62 | 0.00 | 0.00 | 1.62 | 13 | 0 | 0 | 1.17 | 74.5 | 54.1 | n/a (no GPU counters) |

Same lab with the **Phase 01A FFmpeg DLLs** (`labA_refffmpeg_newpreview.json`, isolates the FFmpeg change): idle_no_video 0.00 uploads/s, CPU 3.9 %, WS 37.7 MB; loaded_paused 0.12 uploads/s, CPU 1.2 %, WS 68.4 MB; playing 29.85 uploads/s, CPU 59.5 %, WS 76.2 MB; playing_minimized 0.00 uploads/s, CPU 0.2 %, WS 76.2 MB; playing_other_tab 0.00 uploads/s, CPU 1.6 %, WS 76.5 MB; paused_after_play 0.00 uploads/s, CPU 0.0 %, WS 76.5 MB; export 0.00 uploads/s, CPU 257.3 %, WS 84.8 MB; after_export 0.00 uploads/s, CPU 0.0 %, WS 84.8 MB

Same lab with the **Phase 01A FFmpeg DLLs** (`labA_refffmpeg_legacypreview.json`, isolates the FFmpeg change): idle_no_video 0.00 uploads/s, CPU 4.5 %, WS 37.6 MB; loaded_paused 8.24 uploads/s, CPU 15.0 %, WS 68.3 MB; playing 30.10 uploads/s, CPU 55.6 %, WS 75.9 MB; playing_minimized 0.00 uploads/s, CPU 0.0 %, WS 75.9 MB; playing_other_tab 0.00 uploads/s, CPU 1.2 %, WS 76.3 MB; paused_after_play 4.74 uploads/s, CPU 2.9 %, WS 76.3 MB; export 53.11 uploads/s, CPU 282.9 %, WS 84.9 MB; after_export 1.62 uploads/s, CPU 0.0 %, WS 84.8 MB

How to read *steady*: the bench measures from 1.5 s after the phase starts (page switch / load settle) until the next frame that ends the phase. A steady window of 0.00 s means **no frame at all was drawn after the settle time** - the window slept until the bench's own phase timer woke it at 8 s; all frames counted for that phase happened while the page/video was loading.

**Paused with a video loaded:** 1 upload(s) in 8 s (the first frame) vs 66 with the Phase 01A behaviour; CPU 1.95 % vs 9.56 % of one core (software renderer: the redundant upload is CPU work here; on a GPU renderer it is the 3D-engine load the owner observed). Idle without video: 3.91 % (includes window creation in the first seconds).
**Playing:** uploads/s ≈ video fps (29.86/s for a 30 fps clip; UI frames/s 30.10) — one upload per new frame, none for repeated frames. Minimized: 0 uploads, 0 decodes. Other tab: 0 uploads.

## 4. Not run
GPU utilisation on a real GPU (CI exposes no GPU engine counters; the bench records `gpu3d_*` = null there) — owner run:
`run_benchmark.cmd clip.mp4` (WINDOWS_VALIDATION_GUIDE §3) records `gpu3d_avg_percent` per phase for new vs legacy upload.
Interactive scrubbing feel and subtitle animation smoothness on a physical display: owner check U13–U15.
