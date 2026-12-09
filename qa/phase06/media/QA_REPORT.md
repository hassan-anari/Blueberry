# PH06-G-QA01 — Independent acceptance of the native Media Engine (PR #39) — FINAL-QA-VERDICT

| Item | Value |
|---|---|
| Review target | PR #39 `phase06/media` (PH06-G01, `media@1`) |
| Candidate HEAD | `9519eadbea7d707c067d1c87a6e18b859580b5c3` (docs-only after the tested revision; verified with `git diff --stat`) |
| Tested executable revision | `f4d6742ecd6568c3934d9601f289717af4a22325` |
| Accepted baseline | `001b5419ecad1b202c7d56b09a9263e18f31ed44` |
| Engine binaries under test | author CI run [48244650868](https://github.com/hassan-anari/Blueberry/actions/runs/48244650868), **unmodified**: owner bundle SHA-256 `3004f9238d6862cb132be1bd0e1642e54c9253cdcd533e9462048ed9b98a2be1`, packages artifact digest `sha256:413bafc8…e23d` |
| QA execution | Windows x64, run [48251535522](https://github.com/hassan-anari/Blueberry/actions/runs/48251535522) ([job](https://github.com/hassan-anari/Blueberry/actions/runs/48251535522/job/148122859536)), QA source `73d3d86f4e607b9dd9f654e1bca129f3c5fd2d69`, runner `windows-2025` VM (AMD EPYC 7763, 4 vCPU, Hyper-V video, Windows NT 10.0.26100), artifact `QA-PH06-media-evidence` (id 16257993948, `sha256:f35173045ca73766793373bce89dd74d14ff5d00e36f61a6be7f5bc2f7aa279f`); copies of the text evidence: `evidence/run-48251535522/` |
| QA host | independent C host (`src/qa_media.c`, `src/qa_plat.c`) compiled with **MSVC 19.52** (the engine is MinGW-w64 GCC): also proves the ABI across toolchains. Loads `bb_media.dll` by absolute path with the runtime `bin` added by `AddDllDirectory` (MEDIA_ENGINE.md §6.2), child processes with `PATH = System32;Windows` |
| Fixtures | `tools/qa_fixtures.py` (Python PCM + the author's SHA-256-pinned test-only BtbN FFmpeg CLI), two committed synthetic fixtures (`fixtures/luma_bframes_x264.mp4` SHA-256 `a9c2079b…9d2f`, `fixtures/luma_hevc_opengop_x265.mp4` `639b9bae…01ca`, generated with Debian FFmpeg 7.1 libx264/libx265; the LGPL generator has no reordering H.264 encoder). Expected values are generator parameters (sample-index ramps, luma-coded frame indices, explicit timestamps), not engine outputs |
| Reviewed implementation | untouched (no engine, host, contract, trust-root or shared-schema change; QA material only under `qa/phase06/media/` plus the QA workflow `.github/workflows/qa-phase06-media.yml`) |

Evidence classes used below: **WIN** = Windows x64 execution of the author's build (run 48251535522); **ART** = artifact /
static verification; **LOCAL** = Linux aarch64 + Debian FFmpeg 7.1 (defect localisation only, `LOCAL_DEV_EVIDENCE.md`).

---

## 1. Final verdict

| # | Question | Verdict |
|---|---|---|
| 1 | Component integration of PR #39 | **NO-GO** — blocking defect D1: cancelling a video read/seek crashes the process (8/8) or hangs the reader forever (8/8) on Windows. Integration becomes GO after the finite remediation list (§7, R1–R3 mandatory) is fixed and re-verified with this QA suite; everything else needed for integration is in place. |
| 2 | Using its PCM contract as the ASR development foundation | **GO (conditional)** — the `asr@1` transport (`bbf_pcm_source_v1` over `read_audio(16000 Hz, 1 ch, f32)`) is sound and measured independently: bit-exact continuity, correct resampling/downmix, bounded memory, audio cancellation ≤ 1 ms. ASR engine development may start against the accepted PCM contract and synthetic PCM, without activating the Media Engine in the product. Conditions: D3 fixed before ASR integration testing on real media; the host adapter must take `start_us` from the first buffer and detect `time` discontinuities (§6). |
| 3 | Host and product activation | Remains **blocked**: N-12 and the native interop CR not accepted; host obligations §6 open (runtime DLL search + process-lifetime pinning, runtime-package schema rule, production-signed catalogue, cancellation wiring incl. per-reader cancel, PCM adapter, metadata persistence, UI playback). |
| 4 | Physical hardware / owner acceptance | **NOT RUN**. Only the CI VM was used: DXVA2 device created on the Hyper-V adapter, decoder refused `dxva2_vld`, software fallback diagnosed. This is not GPU acceptance. Owner tests on NVIDIA/AMD/Intel and the owner media corpus (phone HEVC/HDR, 4K) remain open. |
| 5 | Material defects | D1 (critical), D2, D3 (major), D4 (medium), D5, D6 (low) — §5; finite remediation list §7. |

The author's evidence is reproduced (author selftest 22/22 PASS again from the clean bundle in the QA run; CI run,
artifacts, hashes, sizes and DLL closure verified) — the defects below lie **outside** what the author's suite exercises
(video cancellation, reordered/open-GOP seeking, > 10 s gaps, hardware-attach threading).

---

## 2. Native contract compliance (WIN unless noted)

| Check | Result | Evidence |
|---|---|---|
| Single export `bbf_module_entry`; refuses host ABI 0/2 | PASS | Q01; `dumpbin /exports` (one export, RVA 0x1B00) |
| Descriptor: abi 1, size 96 ≥ `BBF_MODULE_DESC_MIN_SIZE` 96, id `bb.media` (= `engine_manifest.json` `module_id`), version 1.0.0, core API 1..1, provides `media@1`, requires "" | PASS | Q01 |
| `create`: host ABI 2 / core API 2 → `BBF_E_INCOMPATIBLE`; out NULL → `BBF_E_ARG`; second instance → `BBF_E_STATE`; re-create after destroy in one load | PASS | Q01 |
| `media@1` table: abi 1, size 64 = `BBF_MEDIA_V1_MIN_SIZE` (x64), all 7 entries non-NULL; `media@2`, `asr@1`, `media`, "", NULL → NULL | PASS | Q01 |
| Engine manifest (table_min_size 64, `media@1`), package manifests, Ed25519 signatures against the contract tooling | PASS (author contract job; QA re-verified manifests, inventories and sizes) | ART, `verify_artifacts.py` |
| `probe` output vs generator parameters (dims, rotation 90/180/270 + display size, CFR/VFR flag, `frame_rate:null` iff VFR, rate/channels/layout, duration ±60 ms, audio start offset 0.5 s) | PASS (10 fixtures) | Q02 |
| Frame timing: CFR exact (pts·tb = n/25 for all 100 frames, MP4/MKV/HEVC-RA/x264-B/x265), VFR explicit timestamps exact (MP4 tb 1/1000, MKV) | PASS | Q11, Q13 |
| Stream discovery: audio-only / video-only, `BBF_E_UNAVAILABLE` for the missing type | PASS | Q16 |
| Error mapping: missing → NOT_FOUND; directory → IO/FORMAT; garbage, empty, text → FORMAT; MP3/Ogg/MPEG-4 Part 2 → UNSUPPORTED; `http:`, `concat:`, `file:`, `pipe:`, UNC (`\\`, `//`), `\\?\`, `\\.\` → FORBIDDEN; empty / control char → ARG; `out` NULL set to NULL on failure; NULL handles never crash; `err` NULL/0 safe; `want` abi/size → ARG, rate/channels/sample format out of range → UNSUPPORTED; pixel format 0/7 → UNSUPPORTED; seek den ≤ 0 → ARG; `max_frames` > 480000 clamped | PASS | Q04 |
| No external path disclosure: files under `…\QA_MARK_7731\سند محرمانه\` — probe JSON, `err` text of probe/open (valid, corrupt, missing), module log lines | PASS | Q03 |
| Cancellation contract (`cancel_all`, ≤ 250 ms, `BBF_CANCELLED`) | **FAIL for video** (D1); PASS for audio reads (0.0 ms) and probe fingerprint (3.4 ms) | Q19, cancel step |

## 3. Media behaviour (WIN)

| Area | Result | Measured |
|---|---|---|
| Audio sample continuity | PASS | 48 kHz s16 index ramp: 480000/480000 samples exact over odd pull sizes (997, 4801, 1, 48000, 480000, 13); `time.pts` = index for every buffer; EOS repeats; restart after EOS |
| Format change mid-stream | PASS | s16 → s32 → s16p continues at the exact next sample, values exact |
| Resampling / downmix (ASR) | PASS | 44.1 kHz stereo 440 Hz → 16 kHz mono: 160000 frames, amplitude 0.5000, phase lag 0.000 samples, residual < 1e-5; antiphase stereo → 0 (true average); 0.99 full scale → peak 0.9948, amplitude 0.9900 (no clip/attenuation); 7 kHz passband 0.239/0.25; 9.5 kHz alias rejection 94 dB; 5.1 AAC → mono bounded |
| 16 kHz mono f32 suitability (independent pull source) | PASS | 600 s AAC: 9,600,000 frames in 20 pulls of ≤ 30 s, 0 discontinuities, first pts 0, 409 ms (≈ 1470× real time), engine bytes held between pulls 0, private +3.8 MiB |
| Timestamp gaps | 15 ms (≤ 20 ms tolerance) not filled, timeline shortened by 15 ms (by design); 300 ms filled with exact silence; **12 s gap: FAIL (D3)** — `time` ends at 8.00 s for 20.0 s of media, 0 discontinuities; after `seek(17 s)` time = 17.000 s while sequential reading labels the same media time 5.000 s |
| Audio start offset | PASS | first buffer pts 7648 at 16 kHz (0.478 s: 0.5 s offset less AAC priming); the reference adapter's `start_us = 0` is wrong for such files (host obligation) |
| Audio seek exactness | OBS (D5) | ms-unit seeks exact; **9/11 sample-unit seeks `{n, 1/48000}` deliver sample n−1** (rational → µs floor before the trim); seek to end → EOS; negative → start |
| Video seek | **FAIL (D2)** for reordered/open-GOP HEVC; PASS for H.264 (closed GOP, with and without B-frames: x264 B-frames 100/100) | kvazaar random-access HEVC: 13/100 exact-frame seeks wrong (57–63 → 64 = leading pictures of the CRA at 64; 93→94 … 98→99); x265 open GOP: 4/100 (22–24 → 25; 98 → 99). Mid-frame, EOS, beyond-end, negative, seek-after-EOS, sequential continuation: PASS. OBS (D5): a target 1 µs before a frame selects that frame (rounded to the nearest tick); 6/9 exact-pts seeks in a 3 MHz time base select the previous frame |
| Pixel formats / colour | PASS | BGRA, RGBA (alpha 255), NV12 (= I420 planes), I420, P010 (10-bit value = 8-bit source, low 6 bits 0); RGB within ±3 of BT.601 (<720 lines) and ±2 of BT.709 (≥720 lines) for untagged sources, per the documented rule; odd 321×181 VP9 in all six formats |
| Rotation | PASS | 90/180/270 applied: dimensions swapped, marker block moves clockwise (TL→TR/BR/BL) in BGRA; NV12/I420/P010 dims; not applied: stored orientation + `rotation` reported; odd 321×181 rotated 90 → 181×321 in all formats |
| Corrupt / truncated | PASS | 11 curated files (truncated 5/50/95 %, moov-at-end truncated, zeroed block, garbled `moov`, truncated MKV/WebM/WAV, header-only WAV, random bytes): statuses only OK/FORMAT/UNSUPPORTED/IO, reads end NOT_FOUND/FORMAT/UNAVAILABLE, each < 10 s |
| Fuzz (separate processes) | PASS | 150 deterministic mutants (bit flips, truncation, block overwrite, header flips, extreme size fields) of 5 seeds: 0 crashes, 0 timeouts, max 0.06 s |
| Bounded resources | PASS | 60 retained 1080p BGRA frames after `close`: +476 MiB, all returned on release (−3.7 MiB); 300 open/read/close cycles in one load: slope −1 KiB/cycle; 8 threads × 24 mixed iterations: 0 failures, `active_work` 0 |
| Codec/format scope | unchanged (MP4/MOV/M4A, Matroska/WebM, WAV; H.264, HEVC, VP8/VP9, AV1; AAC, Opus, Vorbis, FLAC, MP3-in-MP4, PCM) — not expanded |

## 4. Ownership and lifecycle (WIN)

| Check | Result |
|---|---|
| Producer-owned buffers outlive the reader (pixel/sample hashes unchanged after `close`) | PASS (Q18) |
| `active_work`: reader 1, +1 per live audio buffer / video frame, in-flight calls counted (probe and reads during cancellation tests) | PASS |
| `resources()`: `open_handles` exact, `bytes_reserved` ≥ payload bytes and back to 0, `worker_threads` 0 | PASS |
| `retain`/`release` on struct copies, last release on another thread; second release of the same audio struct = no-op | PASS |
| Host refuses unload while buffers are outstanding (`BBF_E_BUSY` by the product rule); `destroy()` called with active work keeps the instance (`create` → `BBF_E_STATE`, reader still usable) | PASS |
| Concurrency (8 threads, probe/open/read/seek/close, mixed formats, both rotations) | PASS |
| Cancellation + cleanup for **audio** and **probe**; old reader stays cancelled, new reader works | PASS |
| Cancellation + cleanup for **video** | **FAIL (D1)**: sequential reads → process abort (`Assertion desc failed … swscale_internal.h:773`, exit 0xC0000409) or access violation (0xC0000005) in 8/8 runs (I420 and BGRA, delays 40–530 ms); accurate seeks → worker never returns, `active_work` stuck at 2, module can never be unloaded, in 8/8 runs |

**FFmpeg runtime reload retention (independent measurement, 120 cycles each, private bytes after heap compaction):**

| Variant | First → last (KiB) | Behaviour |
|---|---|---|
| module **and** runtime loaded/used/unloaded each cycle | 3,964 → 30,112 | linear, LSQ slope **203.6 KiB/cycle** (author: ≈ 190) |
| runtime pinned, module reloaded and used | 6,884 → 7,468 | oscillates 7.3 ↔ 11.6 MiB; floor 7,176 → 7,324 KiB (≈ 1.5 KiB/cycle): allocator retention, flat |
| **bare runtime only**: `LoadLibrary`/`FreeLibrary` of the six FFmpeg DLLs, no module, no FFmpeg call | 1,464 → 22,624 | perfectly linear ≈ **184 KiB/cycle** |

Disposition: the growth is caused by loading/unloading the runtime DLL set itself (it reproduces without the media module
ever being loaded; consistent with statically linked libstdc++/winpthreads/CRT initialisation in avcodec/avutil, see D6), not
by the module (its own accounting returns to zero and the pinned-runtime variant is flat). It is **adequately isolated**,
and **process-lifetime runtime pinning is a sufficient host obligation**, provided it covers every engine that shares
`runtime.ffmpeg-min` (render/subtitle later) and package updates of the runtime take effect only after a host restart.

## 5. Material defects

| ID | Severity | Defect | Evidence | Root cause / note |
|---|---|---|---|---|
| **D1** | **Critical (blocking)** | `cancel_all()` during video decoding crashes the host process or hangs the reader thread permanently | WIN cancel step: 8/8 crash (sequential reads), 8/8 hang (accurate seeks, `active_work` stays 2); LOCAL: same | `strm_decode()` returns `1` for "frame decoded", but `BBF_CANCELLED == 1`. Callers treat a cancellation as a decoded frame: `read_video_impl` → `convert_frame()` on an empty `AVFrame` (format −1) → swscale assertion/AV; `video_next()` accurate-seek loop keeps the empty frame as a candidate (`pts == AV_NOPTS_VALUE`) and calls `strm_decode()` again forever. The audio path survives only because its frame sanity check counts the empty frame as a decode error until the 64-error limit. Not covered by M17 (audio only). |
| **D2** | Major | Accurate seek is not frame-exact on reordered / open-GOP HEVC | WIN Q12: kvazaar RA 13/100, x265 open GOP 4/100 wrong; H.264 (incl. B-frames) 100/100 | (a) Seeking to a frame that is a RASL leading picture of a CRA lands on the CRA; the leading pictures are discarded and the engine then delivers "the first frame" (the CRA) instead of seeking to the previous key frame. (b) Near the end of reordered streams the next frame is returned (93→94 … 98→99); suspected: frames with `AV_NOPTS_VALUE` best-effort timestamps after a seek are accepted as "≤ target" (`video_next`), needs author confirmation. Real-world exposure: open-GOP HEVC/H.264 from encoders/cameras. |
| **D3** | Major (ASR alignment) | After an audio timestamp gap > 10 s, `bbf_audio_buffer.time` no longer equals media time | WIN Q10: 20 s file with a 12 s gap → time ends at 8.00 s, 0 discontinuities; seek-based time 17.000 s vs sequential 5.000 s for the same media position | Gaps > `BBM_GAP_FILL_MAX_US` are neither filled nor re-based (`a_pos` keeps counting delivered samples). Violates "presentation time of the first sample". Fix: re-base `a_pos` to the frame time (a visible jump) or fill. |
| **D4** | Medium (performance) | When a hardware device exists but the decoder refuses the stream, software decoding runs single-threaded | WIN perf: 1080p H.264 `auto` 430 fps vs `off` 939 fps; 360p 2,746 vs 5,212 fps (author hwdiag: 436 vs 871) | `strm_open_decoder()` sets `thread_count = 1` whenever `hw_attach()` created a device; `get_hw_format()` later falls back to software. The published benchmark (410 fps) was measured on this degraded path. Affects every machine whose GPU lacks the profile (10-bit/4:2:2 H.264, HEVC on older GPUs, VMs). |
| **D5** | Low | Seek target rounding | WIN Q06/Q12: 9/11 sample-unit audio seeks one sample early; 1 µs-before targets select the next frame; 6/9 exact-pts seeks in a 3 MHz time base pick the previous frame | `bbm_seek` converts the rational to integer µs (floor), video target then rounded to nearest tick. Keep the rational: compare in the stream time base / output sample rate directly. |
| **D6** | Low (inventory) | Statically linked GCC runtime pieces are not inventoried | ART: `avcodec-62.dll`/`avutil-60.dll` contain libstdc++ and winpthreads symbols (`--extra-libs=-lstdc++`, `-static`); inventory lists only "`-static-libgcc`"; runtime package ships no winpthreads/libstdc++ notice | Technical inventory gap only; add libstdc++ (GPL-3.0 + GCC Runtime Library Exception) and mingw-w64 winpthreads (MIT/BSD-style, notice required) to DEPENDENCY_LICENSE_INVENTORY.md and `licenses/`. |

Observations (no defect against the accepted contract; integration notes): `av_log_set_level(AV_LOG_FATAL)` at `create()` is
process-wide for the shared runtime; `BBF_MEDIA_HWDEC` is honoured from the process environment in the shipped module
(`require` disables software decoding); release functions run module code after their final counter decrement, so a host must
never `FreeLibrary` on another thread the instant `active_work()` reaches 0 (unload on the main thread after an idle check);
gaps ≤ 20 ms are absorbed (each shortens the timeline, could accumulate on jittery sources) and overlaps are not rewritten;
`cancel_all()` cancels every reader in the process (no per-reader cancel in `bbf_media_v1`); probe cost is O(file size)
(full SHA-256: 428 ms for 115 MB). P010 low bits: Windows build writes zero low bits (correct).

## 6. Packaging, dependency and integration dispositions

**Packaging (ART + WIN): PASS.** Pinned minimal LGPL configuration (no `--enable-gpl/nonfree/version3`,
`--disable-autodetect/network/everything`, protocol `file` only); `runtime.ffmpeg-min` 8.1.4-bb.2 and `module.media` 1.0.0
are separate packages, module depends on `=8.1.4-bb.2`; every ZIP member matches its manifest (hash, bytes), no extra
members, Σ member bytes = `unpacked_bytes` (19,734,368 / 87,917), ZIP bytes = `archive.bytes` (7,899,221 / 31,649), SIZES.json
consistent, bundle files byte-identical to the packages; DLL closure (MSVC `dumpbin` and `pefile`, independent of
`dll_closure.py`): module imports only avcodec/avformat/avutil/swresample/swscale + KERNEL32 + UCRT api-sets, no avfilter, no
MinGW/MSVC runtime DLLs, no delay imports; runtime imports only each other + ADVAPI32/KERNEL32/USER32/bcrypt/ole32 + UCRT;
ASLR/HEVA/NX; unsigned binaries; clean extraction runs with `PATH = System32;Windows` (author selftest 22/22 and the QA suite).
Test-only signing boundary: fixture key `test-g-media-native` from a public seed, accepted only after explicit test-trust
enrolment (author `g_media_pkg_import`: untrusted → `BBF_E_UNTRUSTED`, module before runtime → `BBF_E_DEPENDENCY`, runtime
removal refused while depended on); production trust store untouched. **Licence**: technical inventory verified (pins =
SOURCES.txt = inventory, licence texts present) except D6; **commercial/legal release approval (written offer/source mirror,
codec patents, project licence) remains unresolved and is not part of this acceptance.**

**Hardware acceleration (WIN): fallback and diagnostics PASS** (`auto` → software with reason logged, `off`, `require` →
`BBF_E_UNSUPPORTED`); physical GPU decoding **NOT RUN**; CI-VM DXVA2 device creation is not GPU acceptance. Benchmark
methodology: single CI VM, synthetic testsrc2 content, best-of-N; adequate for regression tracking, not reference
hardware. No material regression versus PR #4 found other than D4.

**MEDIA_ENGINE.md §6 dispositions**

| Obligation | Disposition |
|---|---|
| N-12 + native interop CR | **Open, blocking for activation.** Nothing in this review accepts them. |
| Shared runtime DLL loading + process-lifetime pinning | **Accepted as a host obligation** (independently confirmed: bare runtime reload leaks ≈ 184 KiB/cycle; pinned is flat). Add: pin before the first engine loads, keep `AddDllDirectory` for the process lifetime once pinned, apply runtime package updates only at restart. |
| Runtime package schema (`entry`/`module_abi` on `kind: runtime`) | **Open (D-PACKAGES CR required)**; the workaround is acceptable for engineering packages only. Host must never `LoadLibrary`/`bbf_pkg_native_entry` a `kind: runtime` package. |
| Package catalogue + production signing | **Open (release)**; no production key exists or was used. |
| Cancellation wiring | **Blocked by D1.** After R1: host jobs route cancellation to `cancel_all()`; because it is process-wide, the host must re-open readers of unrelated jobs, or the interop CR appends a per-reader cancel to `bbf_media_v1` (recommended). |
| Host PCM source for ASR | **Accepted design**, with corrections to the reference adapter: `start_us` from the first buffer's `time` (not 0), `total_frames` from duration, and a defined policy for `time` discontinuities (after R3 they become visible jumps). |
| Media metadata persistence | **Accepted** (`asset.media_info` = probe JSON, fingerprint = file SHA-256; no paths in it, verified). |
| UI playback integration | **Open (UI/host)**: clock, A/V sync, waveform from PCM, localised errors from status codes. Requires D2 fixed for frame-accurate scrubbing on HEVC. |

**Independent ASR development:** may proceed now using `bbf_pcm_source_v1` and synthetic 16 kHz mono f32 PCM (or a host
stub), without loading or activating the Media Engine in the product.

## 7. Finite remediation list (author, then QA re-run of this suite on the new executable revision)

| # | Mandatory for | Change | Acceptance check |
|---|---|---|---|
| R1 | integration GO | Separate the "frame decoded" return of `strm_decode()` from `BBF_CANCELLED` (e.g. return a dedicated positive code or map cancellation to a negative internal code) and audit every caller (`video_next`, `read_video_impl`, `audio_fill`, hw fallback path) | QA `cancel_read`/`cancel_seek` 16/16 `ok` (status `BBF_CANCELLED`, ≤ 250 ms, `active_work` 0, unload OK); add a video-cancellation regression test to the author suite |
| R2 | integration GO | Accurate seek on reordered/open-GOP streams: when the first decoded frame after a seek is later than the target, seek to an earlier key frame and retry; never accept a frame without a timestamp as "≤ target" without deriving its time | QA Q12: 100/100 exact-frame seeks on `luma_hevc_ra.mp4` and `luma_hevc_opengop_x265.mp4` |
| R3 | ASR integration on real media | Gaps > 10 s: re-base the output timeline to the frame time (or fill); document the policy | QA Q10 `gap_12s.mkv`: time-field end = 20.0 s ± 0.1 s, sequential and seek times agree |
| R4 | recommended before integration | Keep decoder threading when the hardware format is refused (set `thread_count` only once hardware is actually used, or reopen software decoders with threads) | QA perf: `auto` within 10 % of `off` on the CI VM |
| R5 | recommended | Seek with the rational time (no µs round trip; floor for "displayed at t") | QA Q06 11/11, Q12 1-µs-before and 3 MHz cases exact |
| R6 | before release | Inventory/notices for statically linked libstdc++ and winpthreads | DEPENDENCY_LICENSE_INVENTORY.md + runtime `licenses/` updated |

Reproduction: `qa-phase06-media.yml` (downloads the build under test, verifies it, builds the QA host with MSVC, generates
fixtures, runs `tools/run_qa.py`). For a new executable revision, change `AUTHOR_RUN`/`BUNDLE_SHA256` to the new author run.
