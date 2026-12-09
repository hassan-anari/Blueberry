# G-MEDIA — test and benchmark evidence (PH06-G01)

Source under test: `f4d6742ecd6568c3934d9601f289717af4a22325` (final executable source revision; later commits are
documentation only). Windows CI: [run 48244650868](https://github.com/hassan-anari/Blueberry/actions/runs/48244650868)
— [Windows job](https://github.com/hassan-anari/Blueberry/actions/runs/48244650868/job/148100003001) SUCCESS,
[contract job](https://github.com/hassan-anari/Blueberry/actions/runs/48244650868/job/148101860883) SUCCESS.
Runner: GitHub `windows-2025` VM, MSYS2 UCRT64 GCC 16.2.0, CMake 4.5.1. Tests run from a **clean extraction** of the
owner bundle ZIP with `PATH = System32;Windows` (no MSYS2, no compiler, no Python).

Evidence classes: **Windows CI** (real x64 execution on a VM, synthetic fixtures) · **local dev** (Linux aarch64, Debian
FFmpeg 7.1 shared libs, same sources, pre-CI only) · **physical owner test** (not yet run).

## 1. Gates in the Windows job

| Gate | Result |
|---|---|
| Pinned minimal FFmpeg n8.1.4 build from source (PR #4 script, cache key = script + deps.lock hash; first build ~9 min, then cache hit) | PASS |
| Licence gate: no `--enable-gpl/nonfree/version3` | PASS |
| `bb_media.dll` + harness, C99 `-Werror` (module also `-Wshadow -Wstrict-prototypes -Wmissing-prototypes`) | PASS |
| DLL closure (`dll_closure.py`): module imports only avcodec/avformat/avutil/swresample/swscale + KERNEL32/UCRT; no MinGW/MSVC runtime DLLs; no avfilter | PASS |
| Real D-PACKAGES import (`g_media_pkg_import`, test-trust build of the repository's package manager) | PASS (14 checks) |
| Regression suite (22 tests) from the clean bundle, minimal-build expectations on | **22 PASS, 0 FAIL, 0 NOT RUN** |
| Contract validation of real outputs (hash-pinned `tools/contracts` toolchain): 20 probe JSONs vs MediaInfo + semantic rules, engine manifest vs EngineManifest (+ table_min_size 64, media@1 vocabulary), both package manifests + Ed25519 signatures + archive inventories | PASS |
| Existing contract checks (`contracts-v1.yml`) on every pushed head | PASS |

`g_media_pkg_import` (real package manager): no trust → `BBF_E_UNTRUSTED`; module before runtime → `BBF_E_DEPENDENCY`;
runtime then module import OK; both active; `media@1` provider = `module.media`; `bbf_pkg_verify` OK; verified
`bbf_pkg_native_entry`; the **installed** module loads with the **installed** runtime directory on the DLL search path
and probes a file; removing the runtime while the module depends on it → refused.

### Regression suite: 22 PASS, 0 FAIL, 0 NOT RUN (minimal build expected: True)

| ID | Test | Result | ms | Detail |
|---|---|---|---|---|
| M01 | module load, negotiation, media@1 table (>=64 bytes) | PASS | 0 | load 3.3 ms create 0.1 ms |
| M02 | probe every fixture (MediaInfo JSON, no paths) | PASS | 189 | 20 files probed (schema/semantic validation: validate_outputs.py) |
| M03 | probe properties: CFR/VFR, rotation, missing streams, layouts | PASS | 29 |  |
| M04 | invalid input, corrupt, unsupported, forbidden paths | PASS | 2 | open(unsupported_mpeg4.mp4)=-20 no supported audio/video stream; open(unsupported.mp3)=-20 container mp3 is not supported by this media engine build; open(unsupported.ogg)=-20 container ogg is not supported by this media |
| M05 | 16 kHz mono f32 PCM for asr@1 (pull source, continuity) | PASS | 391 | peak 0.624 rms 0.250; 96256 frames, 1 pulls, 373 ms |
| M06 | sample formats x rates x channel layouts | PASS | 177 | 216 format/rate/layout cases |
| M07 | output format change keeps time continuous | PASS | 17 |  |
| M08 | timestamp gap filled with silence (PCM continuity) | PASS | 1 | 48000 frames for 3.0 s with a 0.5 s timestamp gap |
| M09 | video decode H.264/HEVC/AV1/VP9 frame counts | PASS | 207 | cfr_h264_aac.mp4=179; video_only_h264.mp4=75; hevc_aac.mp4=48; av1_10bit.mkv=24; vp9_opus.webm=60; vfr_h264.mkv=82;  |
| M10 | pixel formats bgra/rgba/nv12/i420/p010 | PASS | 77 | 12 cases |
| M11 | accurate seek (video frame at t, audio sample at t, bounds) | PASS | 85 |  |
| M12 | rotation 90/180/270 applied == clockwise pixels | PASS | 59 |  |
| M13 | variable frame rate timing | PASS | 57 | vfr_h264.mp4 82 frames, 33333..100000 us; vfr_h264.mkv 82 frames, 33000..100000 us;  |
| M14 | missing audio / missing video streams | PASS | 13 |  |
| M15 | truncated and corrupt files end cleanly | PASS | 134 | truncated.mp4: 98 frames, 51883 samples, ended with -3; corrupt_mid.mp4: 150 frames, 96256 samples, ended with -3;  |
| M16 | retained buffers outlive the reader; unload refused | PASS | 20 |  |
| M17 | cancellation <= 250 ms (cancel_all, PCM source) | PASS | 54 | long_audio_aac.m4a: cancelled after 811200 frames, latency 0.0 ms |
| M18 | concurrent readers on 4 threads | PASS | 28 |  |
| M19 | UTF-8 (Persian) file name | PASS | 3 |  |
| M20 | software fallback and hwdec modes | PASS | 104 | auto: software (fallback reason logged) |
| M21 | long-running bounded memory (600 s audio, 3600 frames) | PASS | 1965 | audio 600 s: 395 ms (1520.2x realtime), peak WS +11 MiB; video 3600 frames 1570 ms, WS delta -2 MiB |
| M22 | repeated module load/unload (30 cycles) | PASS | 611 | 30 cycles: load+create avg 1.96 ms, teardown avg 0.78 ms, private bytes +10000 KiB |

Coverage map (task §8): audio-only M03/M05/M14; video-only M03/M14; MP4/MOV/M4A, MKV, WebM, WAV M02/M09; H.264,
HEVC (kvazaar), AV1 10-bit (dav1d → P010), VP9 + Opus M09/M10; VFR M03/M13; rotation 90/180/270 M03/M12; missing
audio M14; corrupt/truncated/garbage/empty M04/M15; unsupported codec (MPEG-4 Part 2) and containers (MP3, Ogg) M04;
seek boundaries M11; PCM resampling/continuity M05–M08; retained buffers M16; repeated load/unload M22 + soak;
long-running bounded memory M21; cancellation M17; software fallback M20 + hwdiag; clean extracted runtime: the whole
suite; UTF-8 (Persian) path M19; concurrency M18.

### Benchmarks (CI VM, clean extracted bundle)

| Metric | Value |
|---|---|
| startup.load_ms | 4.26 |
| startup.create_ms | 0.02 |
| startup.private_mib_before | 1.1 |
| startup.private_mib_loaded | 4.5 |
| probe_1080p_ms | 21.5 |
| decode_1080p_nv12.frames | 300 |
| decode_1080p_nv12.open_ms | 25.1 |
| decode_1080p_nv12.total_ms | 731.2 |
| decode_1080p_nv12.fps | 410.3 |
| decode_1080p_nv12.cpu_ms | 719 |
| decode_1080p_nv12.peak_ws_mib | 29.1 |
| decode_1080p_bgra.frames | 300 |
| decode_1080p_bgra.open_ms | 15.8 |
| decode_1080p_bgra.total_ms | 1114.1 |
| decode_1080p_bgra.fps | 269.3 |
| decode_1080p_bgra.cpu_ms | 1125 |
| decode_1080p_bgra.peak_ws_mib | 35.7 |
| decode_1080p_i420_zero_copy.frames | 300 |
| decode_1080p_i420_zero_copy.open_ms | 16.9 |
| decode_1080p_i420_zero_copy.total_ms | 510.6 |
| decode_1080p_i420_zero_copy.fps | 587.5 |
| decode_1080p_i420_zero_copy.cpu_ms | 484 |
| decode_1080p_i420_zero_copy.peak_ws_mib | 35.7 |
| pcm16k_600s.frames | 9600000 |
| pcm16k_600s.ms | 413.4 |
| pcm16k_600s.x_realtime | 1451.2 |
| pcm16k_600s.cpu_ms | 406 |
| pcm16k_600s.pulls | 20 |
| seek_1080p_gop60.avg_ms | 99.4 |
| seek_1080p_gop60.worst_ms | 116.3 |
| teardown.unload_ms | 0.79 |
| teardown.private_mib_after_work | 7.2 |
| teardown.private_mib_after_unload | 4.3 |
| teardown.private_mib_after_heap_trim | 4.2 |
| teardown.peak_ws_mib | 36.1 |

Reading: startup (LoadLibrary + create) ≈ 4 ms; 1080p30 H.264 software decode 410 fps NV12, 588 fps I420 (zero-copy),
269 fps BGRA (colour conversion); 600 s of audio → 16 kHz mono f32 in 0.41 s (≈1450× real time, 20 pulls of ≤ 30 s);
random seek in a GOP-60 1080p file ≈ 100 ms average (decode-forward from the key frame); peak working set 36 MiB;
unload < 1 ms. CI VM numbers, not reference hardware.

## 2. Memory: retention vs leaks (PR #4 post-operation retention, TB-019)

Private bytes after each cycle (heap trimmed with `_heapmin` + `HeapCompact`), Windows CI, `bench/soak*.json`:

| Variant | Cycles | Start → median 10–19 → median last 10 (MiB) | Floor (min of last 20) | Verdict |
|---|---|---|---|---|
| module kept loaded, hwdec off | 60 | 4.9 → 5.8 → 13.2 | 5.9 | oscillates 6↔13 MiB; floor flat: allocator retention |
| module kept loaded, hwdec auto | 60 | 6.8 → 7.1 → 7.8 | 7.3 | flat (+16 KiB/cycle median, spikes to 13 MiB) |
| module reloaded, runtime DLLs pinned, auto | 200 | 6.8 → 7.1 → 14.0 | 8.1 | floor +1 MiB over 190 cycles (~5 KiB/cycle): allocator |
| module reloaded, runtime pinned, off | 60 | 4.9 → 5.9 → 14.1 | 5.8 | flat floor |
| module **and runtime** reloaded, auto | 200 | 3.9 → 7.9 → **42.0** | — | **monotonic ≈ 190 KiB per runtime load/unload** |
| module and runtime reloaded, off | 60 | 2.0 → 6.4 → 20.7 | — | monotonic ≈ 360 KiB per cycle |

Conclusions:
* **No leak in the media module.** Its own accounting returns to zero after every cycle (`active_work() == 0`, no open
  handles, 0 bytes held — asserted per test and per soak cycle), and with the FFmpeg DLLs kept mapped the private-bytes
  floor stays flat over 200 load/decode/unload cycles of the module. The 6↔13 MiB oscillation is the process heap
  keeping and returning a large block (allocator retention), not growth.
* **The reproducible growth is per load/unload of the FFmpeg runtime DLL set** (≈ 0.2–0.36 MiB each time all six
  FFmpeg DLLs are unmapped and mapped again, Windows only; 0 KiB/cycle on Linux). This matches the PR #4 "post-operation
  retention" observation and is outside the module's code (allocations made by FFmpeg/CRT DLL initialisation that are
  not returned on `FreeLibrary`). Not chased further inside FFmpeg (no broad optimisation without a material
  regression).
* **Mitigation (host obligation, MEDIA_ENGINE.md §6):** once `runtime.ffmpeg-min` has been loaded, keep its DLLs
  mapped for the process lifetime (pin) and unload only `bb_media.dll` when idle; the cost of the pin is ~20 MB of
  mapped image (shared, mostly clean pages), and it removes the per-cycle growth entirely in the measurements above.

## 3. Hardware acceleration

| Item | Result |
|---|---|
| Software decode and fallback paths (auto → software with reason, off, require → `BBF_E_UNSUPPORTED`) | PASS (Windows CI) |
| D3D11VA/DXVA2 device creation on the CI VM | DXVA2 device created on the VM's basic display adapter; decoder refused `dxva2_vld` → per-stream software fallback (diagnosed) |
| **Physical GPU hardware decode** | **NOT RUN** — no physical GPU in CI; a VM, device enumeration or a software adapter is not evidence. Owner: `hw_diagnostics.cmd` on NVIDIA/AMD/Intel (PASS only with `"hardware_frames": true`). |

### Package sizes

| Package | Compressed (ZIP) | Installed | Files |
|---|---|---|---|
| runtime.ffmpeg-min 8.1.4-bb.2 | 7,899,221 | 19,734,368 | 19 |
| module.media 1.0.0 | 31,649 | 87,917 | 3 |

Runtime DLLs: avcodec-62.dll 10,433,536, avformat-62.dll 906,240, avfilter-11.dll 3,560,960, avutil-60.dll 2,557,952, swresample-6.dll 176,640, swscale-9.dll 2,032,128; module DLL 87,115 bytes; bundle installed 56,979,773 bytes.


Owner bundle ZIP `G-MEDIA-harness-win64.zip`: 41,444,532 bytes (includes ~25 MB of synthetic fixtures),
SHA-256 `3004f9238d6862cb132be1bd0e1642e54c9253cdcd533e9462048ed9b98a2be1`.

## 4. Artifacts (run 48244650868, retention 30 days)

| Artifact | Content | Actions digest |
|---|---|---|
| [G-MEDIA-harness-win64](https://github.com/hassan-anari/Blueberry/actions/runs/48244650868/artifacts/16255592902) | unsigned engineering bundle ZIP (runtime + module + harness + fixtures + scripts) | `sha256:083cadcc0be7efc10e11f2a3f5b835099a8fa6e79c0296ed788d36cedb2b1268` |
| [G-MEDIA-packages-win64](https://github.com/hassan-anari/Blueberry/actions/runs/48244650868/artifacts/16255382973) | `runtime.ffmpeg-min` 8.1.4-bb.2 + `module.media` 1.0.0 (manifest, .sig, zip), test-trust.json, SIZES, SHA256SUMS | `sha256:413bafc84c43edbb05b048177c507de5acfb1617409d36f78da308901f44e23d` |
| [G-MEDIA-evidence](https://github.com/hassan-anari/Blueberry/actions/runs/48244650868/artifacts/16256047412) | toolchain, FFmpeg flags/sources/DLL hashes, closure, pkg import, selftest results + probe JSONs + module log, bench, soak variants, hwdiag | `sha256:d10ad39b564b3f2163b5177080d4e0bbdc907316b33b122e4c0a8d103b7315c0` |
| [G-MEDIA-contract-validation](https://github.com/hassan-anari/Blueberry/actions/runs/48244650868/artifacts/16256920155) | contract_validation.json | `sha256:a4559cfa0359d444c0ae7ab96954969ae6019c6820cdf33d6629ad767a03412f` |

Package file SHA-256 (from `SHA256SUMS.txt`):

```
658ac1b79f59759b6bb3b4a6ffa0533dd1b164528ee1b2e82f421e910b70d057  packages/module.media/module.media-1.0.0.manifest.json
6d8fd28be8f4005f20a82157833753d76b5e2b2ca1d98e05ba714ee5cfe520c2  packages/module.media/module.media-1.0.0.manifest.json.sig
17aee175f4b4601535f35261f41cd999a86069d6f3e2556c1dbbfafd1d84a14d  packages/module.media/module.media-1.0.0.zip
7ea957094cccb85ea66d620ea843268610e3912519cae38f685e08841677c6e0  packages/runtime.ffmpeg-min/runtime.ffmpeg-min-8.1.4-bb.2.manifest.json
00003a7ed1a17b10b76bd8ddb2a60e5e66377956286380da0c597845675f693a  packages/runtime.ffmpeg-min/runtime.ffmpeg-min-8.1.4-bb.2.manifest.json.sig
7620d37cb65917f53467292458a9d9703fdc33f9fa71d20819263c6ee02e44fc  packages/runtime.ffmpeg-min/runtime.ffmpeg-min-8.1.4-bb.2.zip
```
