# Phase 01A — Gate Register (agent A: native / media / subtitles / local ASR)
Revision 0.1.0 | 2026-12-04 | Base `main` @ `04964720fe5229d01b0efa18bfacb961a6421e05`

Status vocabulary: **PASS** (measured, meets criterion) · **FAIL** (measured, does not meet) · **BLOCKED** (cannot be run
without something outside agent A's control) · **NOT RUN** (not executed; reason given). Each row names where the evidence was
produced: **CI-Win** = GitHub Actions `windows-2025` VM, run `47351065297` (head `5bee12f`; later commits change docs only) for build/tests/artifact and run `47332005488` (head `7c79d49`) for the ASR job, no usable GPU;
**Local-Linux** = agent sandbox, Linux aarch64, 2 cores, used only for development and secondary evidence;
**Device** = owner physical Windows PC (none yet). No row is a physical reference-device result.

## Gate summary
| Gate | Phase 01A verdict | Why |
|---|---|---|
| **G07** CUI and Persian | **CONDITIONAL PASS** for proceeding with CUI | Persian display, shaping, bidi, ZWNJ, fallback, selection, copy/paste and multi-line editing pass on CI-Win **with one isolated CUI patch (BB-CUI-001)**; without it multi-line Persian editing FAILS. Inline IME composition, screen reader and interactive DPI checks are NOT RUN / known gaps → owner checks U1–U11 |
| **G08** Media | **PASS on CI scope**, hardware paths NOT RUN | 56 PASS / 0 FAIL / 14 NOT RUN on CI-Win (run 47351065297; the 8 extra NOT RUN are hardware-decode rows, see B-04): probe, decode, exact seek, VFR, rotation, 4K, A/V sync, audio, proxy, trim, cancel, disk-full, corrupt input, export via OS encoder, preview-vs-export golden frames. GPU decode/encode NOT RUN (no GPU); HEVC NOT RUN on CI-Win (no LGPL HEVC encoder for synthetic fixture) but PASS on Local-Linux |
| **G09** Persian ASR | **OPEN** — feasible pipeline, quality NOT proven | whisper.cpp runs locally end-to-end; FLEURS fa_ir (read speech) CPU matrix on CI-Win in BENCHMARK_REPORT §4. Consented natural creator speech, dialects, code-switching, correction time: NOT RUN (needs owner corpus) |
| **G11** (native/media part) | **CONDITIONAL** | Inventory complete with pins/checksums; Phase 01 binary uses a third-party LGPLv3 FFmpeg build with unneeded libs → own minimal LGPL-2.1 build proposed (ADR-A04); H.264/AAC patent position needs counsel |
| **G12** (local persistence/crash part) | **PASS (local scope)** | SQLite WAL store: 12 forced kills mid-commit, 0 acknowledged commits lost; corrupt DB refused and left byte-identical. Power-loss, sync, outbox, uploads out of agent A scope / NOT RUN |

## Detailed register
| ID | Gate | Feature IDs | Check | Evidence | Status |
|---|---|---|---|---|---|
| A-01 | G07 | CORE-002 | CUI pinned at `0b8113f89134d5fc6771d4e97c1be76959261a81`, C99 targets build with MinGW-w64 UCRT GCC 16.2 | CI-Win build log | PASS |
| A-02 | G07 | CORE-003/005 | Bundled fonts load (Inter 4.1 ×4, Vazirmatn 33.003 ×4), no system/remote fonts | `ui_text_probe` FONT-LOAD 8/8 | PASS (CI-Win) |
| A-03 | G07 | CORE-003 | Per-script fallback: Persian in English UI renders (non-zero advance) | FALLBACK-FA-IN-EN-UI | PASS (CI-Win) |
| A-04 | G07 | CORE-004 | ZWNJ preserved and changes joining (width 62.86 vs 56.98) | ZWNJ-MEASURE | PASS (CI-Win) |
| A-05 | G07 | CORE-004 | Single-line field, LTR and RTL UI: type Persian, Home/End, select-all, copy, backspace, ZWNJ | SL-* ×12 | PASS (CI-Win) |
| A-06 | G07 | CORE-004 | Multi-line text area at upstream pin: Persian shaping + bidi | probe screenshots before the patch (Local-Linux, 2026-12-04) | **FAIL upstream** (unshaped, logical order; CUI docs list it unsupported) |
| A-07 | G07 | CORE-004 | Multi-line text area with BB-CUI-001: typing/Enter integrity, Up/Home/selection of a ZWNJ word (6 graphemes), paste, LTR and RTL UI | TA-* ×6 | PASS (CI-Win) |
| A-08 | G07 | CORE-003/013 | Lab renders EN/FA × light/dark × 100/150/200 % (32 screenshots, software renderer) | `--shots` = 32 files; visual review on Local-Linux copies | PASS (render, no crash); visual quality at DPI on a real monitor NOT RUN → guide U1/U9 |
| A-09 | G07 | CORE-004 | Inline IME composition (CJK/other IMEs) | CUI limitation documented upstream | NOT RUN (Device U7); expected gap |
| A-10 | G07 | CORE-013 | Screen reader / UI Automation | CUI has no accessibility tree | **BLOCKED** by framework (ADR-A08) |
| A-11 | G07 | CORE-013 | Keyboard reachability / focus ring | partial in CUI | NOT RUN (Device U8) |
| A-12 | G07 | CORE-005 | Custom video surface, interactive timeline (cues, words, waveform, playhead), docking, kanban, calendar, charts in CUI | `bb_lab` pages render on CI-Win; interaction NOT RUN | PASS (render) / NOT RUN (interaction, Device U10–U15) |
| A-13 | G07/G11 | CORE-002 | Idle cost of lab window, CI-Win software renderer: 15 s idle CPU 0.83 % of one core, working set 33.0 MB, first frame 0.066 s after window creation | `ui_bench_ci.json` | Recorded (CI VM; **not** the < 100 MB / < 2 s reference-device acceptance, NOT RUN on Device) |
| B-01 | G08 | MEDIA-001 | Probe 8 synthetic fixtures (H.264 portrait/landscape/rot90/VFR/4K/60 fps MOV, VP9/Opus, A/V sync) | MEDIA-PROBE ×8 | PASS (CI-Win) |
| B-02 | G08 | MEDIA-001 | Reject truncated, non-media, missing file with typed error | MEDIA-REJECT ×3 | PASS (CI-Win) |
| B-03 | G08 | MEDIA-002/003 | Software decode + scale to 540×960, monotonic timestamps, correct orientation | MEDIA-DECODE-sw ×8 (4K portrait 182.9 fps, 1080×1920 697 fps) | PASS (CI-Win) |
| B-04 | G08 | MEDIA-002/013 | Hardware decode (D3D11VA/DXVA2/CUDA) | CI-Win run 47332005488 reported `hw=dxva2` PASS, but the log shows `dxva2_vld` hwaccel init errors → frames likely software. Hardened test in run 47351065297: DXVA2 device opens but hw_frames=0 on all 8 fixtures (every frame software) | **NOT RUN** on CI-Win (no GPU); Device NOT RUN |
| B-05 | G08 | MEDIA-003 | Exact seek + frame step: 25 random seeks, 0 misses, 0 ms worst error | MEDIA-SEEK ×3 | PASS (CI-Win) |
| B-06 | G08 | MEDIA-003 | HEVC open-GOP seek (CRA/RASL) | Local-Linux after back-off fix | PASS (Local-Linux); NOT RUN on CI-Win (no HEVC fixture encoder in LGPL build) |
| B-07 | G08 | MEDIA-006 | Audio extract to 16 kHz WAV, waveform buckets | MEDIA-AUDIO-EXTRACT, MEDIA-WAVEFORM | PASS (CI-Win) |
| B-08 | G08 | MEDIA-002/006 | A/V sync: 5 beeps, 6 flashes, worst 0 ms (tol. 25 / 34 ms) | MEDIA-AV-SYNC | PASS (CI-Win) |
| B-09 | G08 | MEDIA-004/005 | Proxy 540×960 @1.2 Mbps, 237.9 fps, manifest links source SHA-256 | MEDIA-PROXY | PASS (CI-Win) |
| B-10 | G08 | MEDIA-011 | Bounded trim 2.0–5.0 s → 3.029 s, 90 frames | MEDIA-TRIM | PASS (CI-Win) |
| B-11 | G08 | MEDIA-012 | Cancel at 31 % → no output, no temp | MEDIA-CANCEL | PASS (CI-Win) |
| B-12 | G08 | MEDIA-012 | Disk full mid-write (video and audio) → typed error, partial removed; preflight free-space check | MEDIA-DISK-FULL*, PREFLIGHT | PASS (CI-Win, simulated quota — real full volume NOT RUN) |
| B-13 | G08 | MEDIA-012/016 | Corrupt input export fails cleanly; source SHA-256 unchanged after export (non-destructive) | EXPORT-CORRUPT-INPUT, ORIGINAL-UNCHANGED ×2 | PASS (CI-Win) |
| B-14 | G08 | MEDIA-009/014 | Export rotation, VFR, 4K, VP9 sources to 1080×1920 / 2160×3840 MP4, duration within 16 ms | MEDIA-EXPORT ×4 (4K 48.8 fps, 1080p 142–177 fps, `h264_mf`) | PASS (CI-Win) |
| B-15 | G08 | MEDIA-013 | Encoder probe + fallback: NVENC/AMF/QSV fail to open → `h264_mf` (Media Foundation) selected | MEDIA-HWCAPS | PASS (fallback); HW encode **NOT RUN** (no GPU) |
| B-16 | G08 | MEDIA-007/008 | Volume, RNNoise noise reduction | not in BtbN LGPL build (`arnndn` model not bundled) | NOT RUN |
| B-17 | G08 | MEDIA-017 | Resumable upload | out of agent A scope | NOT RUN (Phase 01 other agent) |
| B-18 | G08 | MEDIA-* | Owner phone footage (iPhone HEVC/HDR, Android) | none provided | NOT RUN (Device U12) |
| C-01 | G08 | SUB-021 | SRT round trip, 4 cues, UTF-8 + ms timing | SUB-SRT-ROUNDTRIP | PASS (CI-Win) |
| C-02 | G07/G08 | SUB-011/012/014/016 | Persian/mixed/numbers/English word order in burned subtitles (libass, Encoding −1) | SUB-BIDI-ORDER ×5 | PASS (CI-Win) |
| C-03 | G08 | SUB-011/012/023 | 4 styles (static, karaoke highlight, pop, rise) burned into 8 s 1080×1920 MP4, ~170 fps | SUB-BURN-EXPORT ×4 | PASS (CI-Win) |
| C-04 | G08 | SUB-012/023 | Golden frames preview vs export, worst PSNR 41.96–43.76 dB full / 41.04–42.90 dB subtitle band (tol. 30/28) | SUB-GOLDEN ×4 | PASS (CI-Win) |
| C-05 | G08 | MEDIA-004 | Persistent preview pipeline identical to one-shot graph (PSNR 99), 437.7 fps at 540×960 with subtitles | SUB-PREVIEW-PIPELINE | PASS (CI-Win) |
| C-06 | G08 | SUB-022 | ASS export (styles + animation tags) | written by `bb_subs`; consumed by golden test | PASS (CI-Win); VTT NOT RUN (not implemented) |
| C-07 | G08 | SUB-008/009/010 | Editable FA/EN cue text, word timeline, reflow | `bb_lab` Subtitles page | PASS (render); interaction NOT RUN (Device U13–U14) |
| C-08 | — | SUB-013/017/018/019/020/024/025/026 | Out of Phase 01A prototype scope | — | NOT RUN |
| D-01 | G09 | SUB-001/007 | whisper.cpp v1.9.6 linked (C API), pinned models with SHA-256, separate process | `bbasr.exe` built on CI-Win | PASS (feasibility) |
| D-02 | G09 | SUB-001/005 | Persian WER/CER/RTF/RAM, FLEURS fa_ir dev (read speech), 10 model/quantisation configs, CPU 4 threads | BENCHMARK_REPORT §4.1: best large-v3-turbo-q8_0 WER 0.237 / CER 0.069, RTF 1.41, 1,045 MB; small-q8_0 WER 0.561, RTF 0.31 | MEASURED (CI-Win, read speech); no pass threshold applies; Device NOT RUN |
| D-03 | G09 | SUB-001 | Noise robustness, synthetic noise + afftdn denoise (synthetic, separated from natural) | BENCHMARK_REPORT §4.2: turbo noisy WER 0.237; afftdn denoise worsened it to 0.295–0.333 | MEASURED (synthetic); natural noise NOT RUN |
| D-04 | G09 | SUB-003 | Word-timestamp accuracy (synthetic composite, VAD reference) | BENCHMARK_REPORT §4.3: token onset median 230 ms (turbo) / 680 ms (small); DTW rows identical to token | token MEASURED; DTW NOT RUN (inconclusive) |
| D-05 | G09 | SUB-001/002/003 | Consented natural creator speech: dialects, code-switch, names/numbers, correction time | owner protocol (guide §5) | **NOT RUN** — blocks closing G09 |
| D-06 | G09 | SUB-001 | GPU inference (Vulkan/CUDA) | not built | NOT RUN |
| E-01 | G12 | CORE-007/010 | SQLite WAL, FULL sync: 12 forced TerminateProcess mid-commit, 21 869 revisions, 0 acknowledged commits lost | STORE-CRASH-RECOVERY | PASS (CI-Win) |
| E-02 | G12 | CORE-010 | Corrupt database refused (integrity + revision hash), file left byte-identical | STORE-CORRUPT-REFUSED | PASS (CI-Win) |
| E-03 | G12 | CORE-010 | Power loss / OS crash | needs hardware | NOT RUN |
| F-01 | G11 | — | Dependency/licence inventory with pins and checksums | DEPENDENCY_LICENSE_INVENTORY.md | PASS (document) |
| F-02 | G11 | MEDIA-013/014 | H.264 / AAC / HEVC patent obligations for distribution | needs counsel | **BLOCKED** (legal) |
| G-01 | — | CORE-001 | Unsigned Windows x64 artifact with SHA-256 | `BlueberryLab-phase01a-win64.zip` sha256 `38c93f32fad4980727376a4e31d561b0d74bb5fe69f9b845bb17f083d47e1013` (run 47351065297, artifact id 15850199725) | PASS |


## Phase 01R-C addendum (2026-12-06) — native media foundation refinement
Evidence: **CI-Win** run [47578125119](https://github.com/hassan-anari/Blueberry/actions/runs/47578125119), head `1cf1377`, artifacts
`BlueberryLab-runtime-phase01rc-win64`, `BlueberryLab-qa-phase01rc-win64`, `BlueberryLab-asr-phase01rc-win64`, `phase01rc-evidence-windows`.
Phase 01A rows above are unchanged except the evidence correction below. Details: `remediation/*.md`.

**Evidence correction (Phase 01A rows).** The UI/media numbers in BENCHMARK_REPORT §2–3 and the ASR results (D-02…D-04) came from run
`47332005488`, which built head **`7c79d49`**, not `5bee12f`. The ASR code (`tools/bbasr.c`, `src/asr/`, `scripts/asr_eval.py`, whisper.cpp
pin `96ec4d98`) is identical between `7c79d49`, `5bee12f` and the 01R-C head; ASR was **not re-run** in 01R-C.

| ID | Gate | Check | Evidence | Status |
|---|---|---|---|---|
| R-01 | G11 | Minimal LGPL-2.1 FFmpeg n8.1.4 built from pinned sources (10 components, commits verified), cached; configure flags + sources shipped in `licenses/` | MINIMAL_FFMPEG_BUILD.md, `evidence/CONFIGURE_FLAGS.txt`, `SOURCES.txt` | PASS (CI-Win) |
| R-02 | G11 | User runtime ZIP ≤ ~25 MB, extracted ≤ ~60 MB (no ASR weights) | 9.15 MB / 22.81 MB (Phase 01A 70.1 / 173.2 MB) — PACKAGE_SIZE_AUDIT.md | PASS (CI-Win) |
| R-03 | G11 | Runtime / QA / ASR split; no file in two components; BBStage copies only the six linked FFmpeg DLLs, no ffmpeg/ffprobe/avdevice | MODULAR_RUNTIME_BOUNDARIES.md, inventories | PASS |
| R-04 | G11 | DLL closure: every import packaged or a Windows system DLL / UCRT API set; no MinGW runtime DLLs (incl. `bbasr.exe`, now fully static) | `evidence/dll_closure.txt` RESULT PASS | PASS (CI-Win) |
| R-05 | G11 | Clean environment: runtime ZIP extracted, PATH = System32 only, MSYS/MinGW vars removed → `--hwdiag` and `--bench` run | `evidence/clean/` (hwdiag exit 0, bench exit 0) | PASS (CI-Win); clean Windows install on owner PC NOT RUN |
| R-06 | G08 | Preview: no re-upload of unchanged frames; paused = 1 upload then no frames; minimized/other tab = 0 uploads; playing ≈ 1 upload per video frame | PREVIEW_RENDERING_REPORT.md §3, `SUB-PREVIEW-IDENTITY`, `SUB-PREVIEW-REOPEN-NEW-ID` | PASS (CI-Win, software renderer); GPU 3D % NOT RUN |
| R-07 | G07 | BB-CUI-002 (no redraw request from `cui_image_update` inside a frame) + BB-CUI-001 still apply on the pinned CUI; UI probe, 32 screenshots | `ui_text_probe` failures=0, shots=32 | PASS (CI-Win) |
| R-08 | G08 | Hardware decode diagnostics report delivered hw/sw frames, not device init; encoder probe cached once per process | HARDWARE_ACCELERATION_REPORT.md, `MEDIA-ENCODER-SELECT-CACHED` | PASS (diagnostics); physical GPU decode/encode **NOT RUN** |
| R-09 | G08 | CPU fallback export after OpenH264 removal (ADR-A05): Media Foundation software MFT encodes every CI export; quality vs Phase 01A export 99 dB at 5/6 timestamps (one 44.6 dB: subtitle raster) | BEFORE_AFTER_BENCHMARK.md §3 | PASS (CI-Win) |
| R-10 | G08 | Preview-vs-export golden frames, 4 presets, minimal FFmpeg | `SUB-GOLDEN:*` (worst ≥ 41 dB, tol. 30/28) | PASS (CI-Win) |
| R-11 | G08/G12 | Resource lifecycle: ≥ 20 import→play→seek→export→close cycles; live engine objects 0, no texture alive, handles flat, memory bounded | RESOURCE_LIFECYCLE_REPORT.md | PASS (no leak: 20/20 exports, 0 live objects, no texture alive); **OPEN observation**: bounded bimodal ~50 MB private-bytes retention from cycle ~10, cause not attributed |
| R-12 | G08 | Media self-test with minimal FFmpeg | `bbmedia selftest`: 86 PASS / 0 FAIL / 20 NOT RUN (NOT RUN = hardware decode/encode rows, HEVC fixture missing) | PASS (CI-Win) |
| R-13 | G11 | Before/after on the same VM: sizes, startup, idle/loaded/playback/export/post-export RAM, uploads, CPU, decode/export throughput, export quality | BEFORE_AFTER_BENCHMARK.md | MEASURED (CI-Win) |
| R-14 | — | Owner hardware: GPU utilisation paused/playing, NVENC/AMF/QSV, D3D11VA frames, startup/RAM on the owner PC, DPI/IME | WINDOWS_VALIDATION_GUIDE.md (remediation) | **NOT RUN** |
| R-15 | G11 | Lucide provenance: CUI `Lucide-CUI.ttf` = lucide-static **1.69.0** (`head.created` identical, 168/168 glyph outlines identical; upstream commit `91a1359b`) | DEPENDENCY_LICENSE_INVENTORY §1 (01R-C update) | PASS (closes the §5 gap) |
| R-16 | G08 | HEVC decode/export on CI | no LGPL HEVC encoder for the fixture on the CI VM | NOT RUN (unchanged from 01A) |
