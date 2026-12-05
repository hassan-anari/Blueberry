# Phase 01R-C — Modular runtime boundaries (foundation)
Revision 0.1.0 | 2026-12-06 | Agent A | Scope: `spikes/native_media` distribution only. Consistent with the owner direction in
PR #5 (`docs/phase00/MODULAR_RUNTIME_AND_LANGUAGE_PACKS.md` @ `f8d144a`): lightweight core, optional local-media,
ASR runtime/model packs, hardware components, fonts/templates, shared dependencies installed once. **No package manager is
implemented** (that contract is Phase 02 work); this is the folder/zip boundary the Lab ships today and the evidence that the core
runs when optional parts are absent.

## 1. Components shipped by CI
All components extract into the **same** `BlueberryLab\` folder. No file exists in more than one component (checked by
`scripts/package_inventory.py` over all three zips: duplicates are reported as *Redundant*).

| Component (zip) | Contents | Required? | Depends on |
|---|---|---|---|
| **Runtime** `BlueberryLab-runtime-phase01rc-win64.zip` | `bb_lab.exe`; the six FFmpeg DLLs `bb_lab.exe` imports (`avcodec-62`, `avformat-62`, `avfilter-11`, `avutil-60`, `swresample-6`, `swscale-9`); `fonts\` (Inter 4.1 + Vazirmatn 33.003, 4 weights each — UI); `subtitle_fonts\` (Regular + Bold of both families — Subtitle Studio defaults); `licenses\`; `README.txt`, `run_benchmark.cmd`, `hw_diagnostics.cmd` | yes (core + local media in one package for the Lab) | Windows 10/11 x64 system DLLs only (verified by `scripts/dll_closure.py` and the clean-environment CI step) |
| **ASR component** `BlueberryLab-asr-phase01rc-win64.zip` | `bbasr.exe` (whisper.cpp v1.9.6, statically linked, no DLLs), `models\download_models.ps1`, `MODELS.md`, whisper.cpp licence | optional | nothing from the runtime (separate process, reads a 16 kHz WAV the runtime writes) |
| ASR model packs | `ggml-*.bin` downloaded by `download_models.ps1` (SHA-256 verified, HF rev `5359861c`) | optional | ASR component |
| **QA overlay** `BlueberryLab-qa-phase01rc-win64.zip` | `bbmedia.exe`, `ui_text_probe.exe`, `fixtures\` (synthetic media generated in CI), `run_selftest.cmd`, `README-QA.txt` | never for users | runtime's FFmpeg DLLs (not duplicated) |

Hardware-specific components: **none are shipped**. NVENC, AMF, QSV and Media Foundation are reached through the GPU driver /
OS runtime that is already installed (`nvEncodeAPI64.dll`/`nvcuda.dll`, `amfrt64.dll`, the oneVPL runtime from the Intel driver,
`mfplat.dll`), loaded with `LoadLibrary` only when the encoder probe or a hardware decode asks for them. Inside FFmpeg the
cost is headers (nv-codec-headers, AMF) and the ~1 MB libvpl dispatcher in `avutil` (see MINIMAL_FFMPEG_BUILD §5). Splitting these
into separate downloadable DLLs would require a second FFmpeg build per vendor and is not justified at this size.

Fonts/templates: UI fonts are part of the core (UI cannot render without them). Additional subtitle fonts are user-imported
(copied into `subtitle_fonts\`) — the boundary for a future downloadable font/template pack is that folder; the Lab reads
whatever is in it at pipeline open.

## 2. What loads when
| Dependency | When it is loaded | Evidence |
|---|---|---|
| FFmpeg DLLs (6) | **at process start** (implicit imports of `bb_lab.exe`; MinGW has no delay-load) — only touched pages count toward the working set | `dll_closure.py` start-up closure; idle WS in BEFORE_AFTER_BENCHMARK |
| UI fonts (8 TTF) | at start (`bb_design_init`) | — |
| libass + subtitle fonts | when a preview pipeline or export opens (`ass` filter init), freed when it closes | lifecycle soak |
| D3D11 / DXVA2 (`d3d11.dll`, `dxva2.dll`) | only on hardware decode (opt-in `BB_HWDEC=auto`) or `--hwdiag` | hwdiag JSON |
| NVENC/CUDA, AMF, oneVPL runtime | first export (cached encoder selection, probe stops at the first working encoder) or `--hwdiag` (full probe) | `MEDIA-ENCODER-SELECT-CACHED` |
| Media Foundation (`mfplat.dll`, MFTs) | export when no GPU encoder opened earlier in the order (CPU fallback) | — |
| `bbasr.exe` + model | only when "Transcribe (local)" runs (separate process); absent → status message, no crash | clean-environment CI step |
| PDH (`pdh.dll`) | only in `--bench-media` (GPU counters) | — |

## 3. App behaviour with optional components absent
* No ASR component: the Subtitles page shows the Transcribe button as before; pressing it reports *"Local ASR is an optional component
  and is not installed"* (FA string too). Whisper weights are never required.
* No QA overlay: nothing references `bbmedia.exe`/fixtures at run time; `run_benchmark.cmd` skips the fixture part.
* No GPU / no vendor runtime: encoder selection ends at Media Foundation's software encoder; hardware decode (opt-in) falls back per
  stream with the reason recorded.
* CI evidence: step *"Test - clean environment"* extracts the runtime zip alone, strips `PATH` to `System32`, runs `--hwdiag` (decode,
  encode, export) and `--bench`, and records that `bbasr.exe`/`bbmedia.exe` are absent.

## 4. Rules carried into Phase 02 (proposal)
1. One copy of each shared library in the install; optional components declare the core version they need and never ship a DLL the core ships.
2. Components are additive folders/zips with a manifest (Phase 02 package-manager contract: id, version, sizes, hashes, signature, dependencies).
3. Hardware support stays inside the core FFmpeg build (headers + dynamic vendor runtimes); a separate "acceleration pack" is only justified
   if a vendor SDK must be redistributed.
4. Language packs (ASR models, normalisation data) follow the ASR component boundary above; UI locale stays in the core.
