# Shared Dependency Inventory — Phase 01R-E

Rule applied: one copy of each shared library per process; heavy engines are optional packages; nothing is duplicated between modules. All versions are pinned (CMake `cmake/BBFDeps.cmake` with SHA-256, frozen PR sources in `inputs.lock`).

## Core host (static, always present)
| Component | Version / pin | License | Used by |
|---|---|---|---|
| CUI | yappologistic/CUI @ 0b8113f + Blueberry patches BB-CUI-001/002 (from PR #4) | MIT (embeds Inter, Geist, Lucide) | Lab UI |
| SQLite | 3.54.1 amalgamation (SHA-256 pinned) | public domain | workspace, packages.db, fixture sync server |
| cJSON | 1.7.18 | MIT | manifests, catalogue, module JSON (host copy; ASR module carries its own static copy because PR #7 runtime needs it inside the DLL) |
| miniz | 3.0.2 | MIT | package archives, PNG evidence |
| Monocypher | 4.0.2 (`crypto_ed25519` RFC 8032 + SHA-512) | BSD-2 / CC0 | signature verification, dev signing tool |
| SHA-256 | PR #7 `bb_sha256.c` | project | package inventories |
| Vazirmatn | v33.003 | OFL-1.1 | Persian UI text (also `font.vazirmatn` package for subtitles) |
| Inter | 4.1 | OFL-1.1 | Latin UI text |
| cgltf / stb_image_write | pinned commits | MIT | Director engine build (PR #6) |

## Optional packages
| Package | Contents | Shared with |
|---|---|---|
| `runtime.ffmpeg-min` 8.1.4-bb1 | 6 DLLs (avformat, avcodec, avfilter, avutil, swresample, swscale) from PR #4 `build_ffmpeg.sh` (FFmpeg n8.1.4, libass, harfbuzz, fribidi, freetype, dav1d; hardware H.264 encoders nvenc/amf/qsv/mf; LGPL-2.1+) | media module directly; ASR module through `media@1` |
| `module.media` | `bbf_media.dll` (PR #4 `bb_media.c` adapter) | — |
| `engine.tinyasr` 0.1.0-70dc778 | `bb_engine_tinyasr.dll` (Rust 1.100.1, MSVC static CRT, PR #7 plugin; GPL-3.0+) | — |
| `module.asr` | `bbf_asr.dll` (PR #7 runtime compiled unchanged + adapter) | — |
| `asr.fa.shenava-rizeh-v1.5` 1.5.0 | `shenava-rizeh-v1.5.tzf` (34,619,127 B) + `silero_vad.onnx` (2,204,103 B), HF revision 1ffa079 | — |
| `module.director3d` | `bbf_director.dll` + `director_3d.dll` (PR #6 @ 1bb1044, unchanged) | — |
| `font.vazirmatn`, `template.fa.bold-pop`, `asset.director.demo-props` | data | templates, media export |

## Removed duplication (measured decision)
PR #7 converted non-WAV input with `ffmpeg.exe` from an 81 MB generic FFmpeg pack. In the unified host, ASR decodes video audio in-process through `media@1` (the same minimal FFmpeg DLLs). E04 asserts that `media.ffmpeg-lgpl-win64` is not installed and that MP4 transcription succeeds. Sizes per package are recorded by `scripts/size_inventory.py` in the integration evidence (`size_inventory.json`).

## Toolchains (build only, never shipped)
MSYS2 UCRT64 GCC + CMake + Ninja (host, modules, FFmpeg); Rust 1.100.1 (tinyasr); Python 3 (fixtures, checks); reference FFmpeg n8.1.4 BtbN LGPL build (test inputs only, SHA-256 pinned).
