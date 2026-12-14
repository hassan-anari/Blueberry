Blueberry Media Engine (media@1) - engineering test bundle (G-MEDIA, PH06-G01)
================================================================================
UNSIGNED ENGINEERING ARTIFACT. Not a product build, not activated in Blueberry, not for redistribution.

Layout (same shape the package manager installs):
  runtime.ffmpeg-min\bin\   shared minimal FFmpeg n8.1.4 runtime (6 LGPL DLLs) + licenses\
  module.media\             bb_media.dll (module ABI 1, capability media@1) + engine_manifest.json
  harness\                  bbmedia_harness.exe (test host: loads the module like the product host)
  fixtures\                 synthetic test media (generated from FFmpeg lavfi sources; no third-party media)

Run (double-click; no install, no admin, no network):
  run_selftest.cmd          22 regression tests -> evidence\results.json
  run_bench.cmd             performance/memory -> evidence\bench.json, evidence\soak.json
  hw_diagnostics.cmd [FILE] hardware decode check on THIS PC (try your own phone/camera MP4 too)

Your own files (stay local, nothing is uploaded):
  harness\bbmedia_harness.exe probe "D:\clips\my video.mp4"
  harness\bbmedia_harness.exe pcm "D:\clips\my video.mp4" out16k.f32      (16 kHz mono float32, the ASR input)
  harness\bbmedia_harness.exe seek "D:\clips\my video.mp4" 12.5 bgra8_premul
  harness\bbmedia_harness.exe --hwdec off frames "D:\clips\my video.mp4" i420 100

Please send back the evidence\ folder. Hardware decode counts as PASS only with "hardware_frames": true on a
physical GPU; otherwise report NOT RUN / FAIL with the "decoder" line.
