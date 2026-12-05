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
{{PREVIEW_RESULTS}}

## 4. Not run
GPU utilisation on a real GPU (CI exposes no GPU engine counters; the bench records `gpu3d_*` = null there) — owner run:
`run_benchmark.cmd clip.mp4` (WINDOWS_VALIDATION_GUIDE §3) records `gpu3d_avg_percent` per phase for new vs legacy upload.
Interactive scrubbing feel and subtitle animation smoothness on a physical display: owner check U13–U15.
