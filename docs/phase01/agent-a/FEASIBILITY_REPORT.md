# Phase 01A — Feasibility Report: native UI, local media, subtitles, local Persian ASR
Revision 0.1.0 | 2026-12-04 | Agent A | Branch `feasibility/phase01-a-native-media` | Base `main` @ `04964720fe5229d01b0efa18bfacb961a6421e05`

## 1. Verdict
**Proceed with the Phase 00 architecture (C99 + CUI + FFmpeg/libav + libass + whisper.cpp + SQLite) into Phase 02, subject to the
conditions in §7.** No result in Phase 01A justifies switching UI framework or media stack. Two items are **not proven** and must not be
presented as solved: Persian ASR quality on real creator speech (G09) and behaviour on physical reference hardware (GPU paths,
launch time, DPI on real monitors, IME). The evidence and every status are in GATE_REGISTER.md; numbers in BENCHMARK_REPORT.md.

| Gate | Verdict | One line |
|---|---|---|
| G07 | Conditional pass | Persian works in CUI with one isolated patch (+105 / −2 lines) for the multi-line editor; IME inline composition and screen reader are framework gaps |
| G08 | Pass (CI scope) | Full local pipeline proven on Windows CI; hardware acceleration NOT RUN (no GPU) |
| G09 | Open | Pipeline feasible; FLEURS read-speech numbers only; consented natural speech NOT RUN |
| G11 (media) | Conditional | Pinned and inventoried; own minimal LGPL FFmpeg build + patent advice required before distribution |
| G12 (local) | Pass (local scope) | Crash-safe store proven by forced kills; power loss NOT RUN |

## 2. What was built (`spikes/native_media/`, C99 unless noted)
| Component | Files | Purpose |
|---|---|---|
| Design tokens | `src/ui/bb_design.*` | Inter 4.1 / Vazirmatn 33.003 roles 400–700, per-script fallback, Lucide icon tokens, Persian strings |
| CUI patch | `patches/cui/0001-textarea-rtl-shaping.patch` | BB-CUI-001: shaping + bidi for `cui_textarea` |
| Media engine | `src/media/bb_media.*` | probe, decode (HW try → SW), exact seek, audio/waveform, render/export, proxy, preview pipeline, jobs (cancel/progress/disk quota), atomic writes, manifests |
| Subtitles | `src/subs/bb_subs.*` | word/cue model, reflow, SRT read/write, ASS writer, 4 animated styles, TSV |
| Store | `src/store/bb_store.*` | SQLite WAL store with append-only hashed revisions, integrity verification, backup |
| ASR | `src/asr/bb_text_norm.*`, `tools/bbasr.c`, `scripts/asr_eval.py` (Python, CI only) | whisper.cpp runner, Persian normalisation, WER/CER, benchmark harness |
| Tests / tools | `tools/bbmedia.c` (`selftest`), `tests/ui_text_probe.c` | automated evidence (RESULT/CHECK lines) |
| Lab app | `apps/bb_lab.c` | interactive CUI app: Text, Workspace (kanban/calendar/charts), Agent (docking/chat), Subtitles (video surface, timeline, styles, export, transcribe); `--shots`, `--bench` |
| Build / CI | `CMakeLists.txt`, `cmake/*.cmake`, `.github/workflows/phase01-a-native-media.yml` | pinned FetchContent, staging, Windows artifact + SHA-256, ASR job |

## 3. G07 — CUI and Persian
**Findings.**
1. CUI `0b8113f8` (2026-12-03, MIT) bundles its own OpenType subset shaper and Unicode bidi; static labels and single-line fields shape and order
   Persian correctly, including ZWNJ, guillemets, mixed Latin runs and digits (CI-Win CHECKs A-02…A-05).
2. The multi-line `cui_textarea` did **not** shape or reorder Persian at the pinned commit (CUI's own docs mark it unsupported). This is the
   single blocking finding for G07 without a fix.
3. **BB-CUI-001** fixes it inside CUI's model, without new dependencies: each wrapped line reuses the single-line caret-cell machinery
   (shaped clusters, bidi levels, grapheme stepping, selection spans, hit-testing, IME caret rectangle) with per-paragraph base direction.
   After the patch the six multi-line checks pass on CI-Win in both UI directions. The patch is isolated in `patches/cui/` and proposed for upstream.
4. Font policy implemented as tokens; no component names a font file. Fallback is per glyph, independent of UI language.
5. CUI renders our custom canvases (video surface, waveform, timeline, kanban, calendar, charts, docking, chat) at 100/150/200 % in both
   themes without crashes (32 screenshots).
6. Known gaps (framework level): IME composition is not drawn inline; no UI Automation / screen reader; keyboard reach partial;
   calendar and chart digits are Latin; no Solar Hijri calendar component; chat bubbles take container direction.
**Not proven:** visual quality at real DPI, IME behaviour, keyboard flow → WINDOWS_VALIDATION_GUIDE §3.

## 4. G08 — Local media
Proven on Windows CI with the pinned LGPL FFmpeg build: probing and typed rejection; software decode of portrait/landscape/rotated/VFR/4K/60 fps/VP9
at 6–67× real time at preview size; frame-exact seeking (0 misses) including HEVC open-GOP (Local-Linux); audio extraction, waveform and
A/V sync (0 ms); export through one shared filter-graph description for preview and export; proxy, bounded trim, cancel, disk-full, corrupt
input; originals never modified (SHA-256 before/after); encoder probe with fallback to the OS Media Foundation encoder.
Not proven: GPU decode/encode (no GPU on CI; the DXVA2 result was inconclusive and is not counted), HEVC on Windows CI, iPhone HDR/Dolby
Vision, owner footage, real full disks, RNNoise (MEDIA-008), volume (MEDIA-007), upload (MEDIA-017).

## 5. Subtitles (G07/G08, SUB features)
One compositor (libass via FFmpeg) renders preview and export from the same ASS + graph, so what the user sees is what is exported:
golden frames ≥ 41 dB PSNR for all 4 styles. Persian/mixed word order is tested automatically; `Encoding -1` is required (without it libass
reverses Persian word order — found during this phase). Styles: static, karaoke highlight, pop, rise; typography, outline, shadow, box,
position and Instagram safe-area guides; subtitle fonts are a separate catalogue with user import (owner rule 0c7d792a). Exports: SRT,
ASS, burned-in MP4. VTT, templates, translation, glossary, emphasis, batch styles are out of Phase 01A scope.

## 6. G09 — Local Persian ASR
whisper.cpp v1.9.6 runs from a separate `bbasr.exe` with SHA-256-verified models. The only natural Persian corpus used is Google FLEURS
fa_ir dev (CC-BY-4.0, read Wikipedia sentences, not redistributed); synthetic noise/denoise variants and a synthetic timing composite are reported
separately. Results: BENCHMARK_REPORT §4. **These numbers cannot close G09**: they do not represent creator speech, accents, code-switching
or names/numbers, and they are CPU-only on a CI VM. Closing G09 requires the owner corpus protocol (guide §5).

Measured on CI-Win (4 threads, CPU): large-v3-turbo-q8_0 WER 0.237 / CER 0.069 at RTF 1.41 (slower than real time) and 1.0 GB RAM;
small-q8_0 WER 0.561 at RTF 0.31; tiny/base WER > 0.8. Generic `afftdn` denoise before ASR made turbo worse. Implication: a usable Persian
draft needs the large-v3-turbo class, which on a mid-range CPU is a background job, not live; GPU (Vulkan) inference and faster
alignment are Phase 02 candidates to measure, not assumptions.

## 7. Conditions for Phase 02
1. Accept or reject BB-CUI-001 as a carried patch (ADR-A01) and offer it upstream.
2. Owner runs WINDOWS_VALIDATION_GUIDE §2–§4 on at least one physical PC (ideally profile A and B) and returns evidence.
3. Owner corpus for G09 (≥ 20 consented clips) before any accuracy claim or default-model decision (ADR-A07).
4. Replace the third-party FFmpeg binary with our own minimal LGPL-2.1 build (ADR-A04) and obtain counsel on H.264/AAC/HEVC (ADR-A05).
5. Decide the accessibility stance (ADR-A08).
6. Lucide upstream version embedded in CUI is not recorded — pin it or vendor Lucide ourselves.

## 8. Risks
| Risk | Likelihood | Impact | Mitigation |
|---|---|---|---|
| CUI shaper subset fails with a future Persian/Latin font | Medium | High | Golden text screenshots per font; fallback HarfBuzz adapter (ADR-A01 rejected-for-now) |
| Persian ASR WER too high on creator speech | High | High | larger model on capable PCs, script-assisted alignment (SUB-004), fast correction UI, opt-in audio-only cloud |
| GPU paths fail on real drivers | Medium | Medium | probe + CPU fallback already implemented; driver matrix in Phase 08 |
| Patent / licence exposure for codecs | Medium | High | OS encoders, minimal LGPL build, counsel |
| CUI fork drift | Medium | Medium | small patch queue, upstream PR, pin bump procedure |

## 9. Reproduce
Windows: Actions → *phase01-a-native-media* (or download the artifact and run `run_selftest.cmd`). Local build: `cmake -S spikes/native_media -B build -G Ninja -DBB_FFMPEG_DIR=<FFmpeg shared dev dir>` then `ninja -C build` (MinGW-w64 UCRT GCC; see the workflow for the exact steps).
