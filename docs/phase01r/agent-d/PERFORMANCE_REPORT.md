# Performance report

Windows numbers: GitHub Actions `windows-2025` runner (shared VM, CPU not controlled), run 47663681173 on source 9cceb5d unless noted.
ARM64 numbers: previous agent's Linux aarch64 sandbox — kept separate. Owner hardware: NOT RUN.

## Sizes (Windows build)

| Item | Bytes |
|---|---|
| Portable Subtitle Lab extracted (`stage/SubtitleLab`, incl. fonts, 22 templates, example media) | 30,983,147 |
| Lab ZIP (artifact A inner zip, CI artifact download 13,795,565) | see `artifact_sha256.txt` |
| `bb_subtitle_lab.exe` (renderer + UI + libbbsi statically linked; FreeType/HarfBuzz/FriBidi included) | 3,401,371 |
| `bbsi.exe` (CLI, same library) | 2,827,349 |
| Minimal FFmpeg DLLs (avcodec 10,433,536 + avformat 906,240 + avutil 2,557,952 + swresample 176,640 + swscale 2,032,128) | 16,106,496 |
| Base fonts (Vazirmatn ×4, Inter, Noto Emoji) | 4,156,173 |
| Template packages: 22, min / median / max / total | 2,984 / 126,827 / 311,300 / 3,067,466 |
| ShenavaSanj tract plugin `bb_sem_shenavasanj.dll` | 18,402,816 |
| ShenavaSanj INT8 / FP32 ONNX | 163,044,341 / 649,245,700 |
| Semantic pack D (download) | 121,270,433 (CI artifact) |
| Segmentation models (not shipped) | MediaPipe 462,352; MODNet 25,888,640 |

avfilter (3.56 MB) was dropped from the package in this continuation: the Lab does not import it (DLL closure verified).

## Export throughput (Windows, 1080x1920, 9.4 s portrait clip, template bb.viral-bold, `bench/export_1080x1920.json`)

282 frames in 10.26 s wall = **0.92x real time**; caption render 1.56 s, H.264 encode 2.82 s (Media Foundation `h264_mf`), decode 0.02 s;
audio AAC stream copy; peak working set 206 MB. The remaining wall time is colour conversion/scaling and compositing at 1080x1920 on 2 vCPUs.
Media test exports at source size (540x960/960x540) ran 2.0–4.4x real time.

## Preview responsiveness

Preview frame = decode + composite at 360x640: Lab `--auto` plays and scrubs on worker-free UI thread; render at preview size is ~1/9 of the 1080x1920
cost (estimate, not measured: 5.5 ms/frame at 1080x1920 scaled by area ≈ 0.6 ms/frame). Interactive frame-rate on owner hardware: NOT RUN.

## Semantic inference

| Platform | Variant | thr | load | short (8 w) | long (220 w) | peak | after unload |
|---|---|---|---|---|---|---|---|
| ARM64 (prev. agent) | INT8 | 2 | 1305 ms | 40.98 ms | 1081 ms | 350 MB | 165 MB |
| Windows CI | INT8 | 1 / 2 / 4 | 1492 / 1477 / 1420 ms | 2513 / 1287 / 729 ms | 56953 / 29281 / 16860 ms | 346 MB | 3–9 MB |
| Windows CI | FP32 | 2 | 1021 ms | 31.3 ms | 940 ms | 1323 MB | 8.7 MB |
| Windows CI, earlier runner (47660968279) | INT8 / FP32 | 2 | — | mean 61.3 / 20.5 ms per eval text | — | — | — |
| Rules (any) | — | — | 0 | 0.02 ms | — | — | — |

Interpretation: INT8 on tract is CPU-feature sensitive on x64 (see SHENAVASANJ_NATIVE_EVALUATION.md). Unload frees model memory on Windows
(after-unload ≈ baseline + 3–9 MB), and the Lab's unload step shows WS 226 → 40 MB.

## Module shutdown

Lab shutdown cancels running jobs and joins worker threads before freeing documents/renderer (Lab `--auto` exits 0 after export cancel and model unload; no crash in
any Windows run). The tinyasr subprocess is terminated on cancel (Linux-verified; Windows real tinyasr NOT RUN).

## In-process vs isolated worker

Evidence: plugin load/unload returns memory; faults in the plugin are not observed; the only cost is latency on the UI's worker thread. **Keep in-process**
(dynamic plugin, worker thread). Reconsider an isolated process only if owner testing shows crashes or memory not returning on low-RAM machines.
