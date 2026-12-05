# Phase 01A — Dependency and License Inventory (agent A)
Revision 0.1.0 | 2026-12-04 | Scope: everything built, fetched or bundled by `spikes/native_media/` and the
`BlueberryLab-phase01a-win64.zip` feasibility artifact. Gate: native/media part of **G11**; features
BB-CORE-002, BB-TPL-001, BB-TPL-002, BB-MEDIA-013/014/016, BB-SUB-001/007.

This is an engineering inventory, **not legal advice**. Items marked *LEGAL REVIEW* need counsel before a
commercial release (Phase 09). Nothing proprietary and no competitor template/font/asset is bundled.

## 1. Pinned inputs and provenance

| Component | Version / revision | Source (exact) | Integrity | License | How used |
|---|---|---|---|---|---|
| CUI | master `0b8113f89134d5fc6771d4e97c1be76959261a81` (2026-12-03, 86 commits after v1.5.0) | https://github.com/yappologistic/CUI | git commit SHA | MIT | static link; `CUI_TEXT_SHAPING=ON`; patched by `patches/cui/0001-textarea-rtl-shaping.patch` (BB-CUI-001, ours, MIT-compatible) |
| CUI embedded fonts | Inter (subset, Regular/Medium), Geist Medium, Geist Mono (subset) | inside CUI | `Inter-Regular.ttf` 5fa37a56…dc1c, `Inter-Medium.ttf` ed100545…5439, `Geist-Medium.ttf` c88c5dc2…2401, `GeistMono-Regular.ttf` 191f182d…db67 | SIL OFL 1.1 | compiled into the binary by CUI; Blueberry overrides body/medium/display roles; Geist Mono only for code/log views |
| Lucide icons | subset `Lucide-CUI.ttf` as embedded by CUI at the commit above; **Lucide release number not recorded by CUI** (gap, see §5) | inside CUI | `Lucide-CUI.ttf` 950ce3a05d8681c1fe1ae595fa00fb01a27d27f8eb4e604906f295773b538660 | ISC (part Feather, MIT) | all app icons via `bb_icon()` tokens |
| Unicode data | 17.0.0 | inside CUI (`cui_bidi_data.h`, `cui_joining.h`) | — | Unicode License v3 | CUI bidi + joining |
| stb_truetype / stb_image / stb_image_write / stb_rect_pack | as vendored by CUI | inside CUI | — | Public domain / MIT | CUI font raster, PNG out |
| **Vazirmatn** (UI Persian + subtitle) | v33.003 | https://github.com/rastikerdar/vazirmatn/releases/download/v33.003/vazirmatn-v33.003.zip | zip SHA-256 `0a9afd41967e6f57096a56a181a23f81a2b999b62f1f2a4e4b26736580854fdb`; Regular `b69fd4c6…3a56`, Medium `b986623e…ad4a`, SemiBold `3f239d83…8bc5`, Bold `f635fdbe…e723` | SIL OFL 1.1 | bundled `fonts/` (UI) and `subtitle_fonts/` (Subtitle Studio) |
| **Inter** (UI Latin + subtitle) | v4.1 | https://github.com/rsms/inter/releases/download/v4.1/Inter-4.1.zip | zip SHA-256 `9883fdd4a49d4fb66bd8177ba6625ef9a64aa45899767dde3d36aa425756b11e`; Regular `40d692fc…0c82`, Medium `97ad806f…a872`, SemiBold `78a843fa…cde3`, Bold `28831609…947f` | SIL OFL 1.1 | bundled `fonts/` and `subtitle_fonts/` |
| FFmpeg (libav*) | n8.1.4, BtbN FFmpeg-Builds `autobuild-2026-12-03-12-48`, `win64-lgpl-shared-8.1` | https://github.com/BtbN/FFmpeg-Builds/releases/download/autobuild-2026-12-03-12-48/ffmpeg-n8.1.4-win64-lgpl-shared-8.1.zip | SHA-256 `9b5b520180e6b356a4b8d56ec350fb48d6bb648caaedc5a156dfdbba8a0b5f1f` (matches the release's `checksums.sha256`) | **LGPL v3** (built with `--enable-version3`) + component licenses below | dynamic DLLs `avcodec-62`, `avformat-62`, `avfilter-11`, `avutil-60`, `swresample-6`, `swscale-9`; `ffmpeg.exe`/`ffprobe.exe` only to generate synthetic test fixtures |
| FFmpeg (Linux arm64 dev mirror used for local pre-CI validation) | same autobuild, `linuxarm64-lgpl-shared-8.1` | same release | SHA-256 `b25ec79baee61dda40032ef6b1663356a70a237e683990feef44fba5a2ac5d61` | same | not shipped |
| libass, HarfBuzz, FriBidi, FreeType, fontconfig | as statically included in the FFmpeg build above (libass reports commit `21b5a54f…`, HarfBuzz-ng 15.1.0, FriBidi 1.0.18) | inside avfilter DLL | covered by FFmpeg zip hash | ISC (libass), MIT (HarfBuzz), LGPL-2.1+ (FriBidi), FTL/GPLv2 dual (FreeType, used under FTL), MIT-style (fontconfig) | subtitle compositor (`ass` filter) for preview **and** export |
| whisper.cpp + ggml | v1.9.6 `96ec4d9823e9d0211944172da35f9f29134af990` | https://github.com/ggml-org/whisper.cpp | git commit SHA | MIT | static link into `bbasr.exe` only (C++ isolated behind `whisper.h` C API) |
| Whisper model weights | ggml conversions, HF revision `5359861c739e955e79d9a303bcbc70fb988958b1` | https://huggingface.co/ggerganov/whisper.cpp | per-file SHA-256 in `package/MODELS.md` and `scripts/asr_eval.py` | MIT (OpenAI Whisper) | **not bundled**; optional download script verifies hashes |
| SQLite | 3.54.1 amalgamation | https://sqlite.org/2026/sqlite-amalgamation-3540100.zip | SHA-256 `0a9c8e34352dad46006aa82836d5383bff9dc6bc9ce5a60553c05aa30e6ad1f9`; official SHA3-256 `92281c86e2957f9b9305890f9ac04204caa7b677cc868dc326d942689df28e30` (verified against sqlite.org) | Public domain | static, project store |
| MinGW-w64 UCRT runtime / GCC libs | MSYS2 UCRT64 toolchain on the CI runner (version printed in build log) | msys2 | — | GCC Runtime Library Exception / ZPL / MIT-style | statically linked (`-static-libgcc -static-libstdc++`, static winpthread) |
| ASR evaluation corpus | Google FLEURS `fa_ir` dev split, dataset revision `70bb2e84b976b7e960aa89f1c648e09c59f894dd` | https://huggingface.co/datasets/google/fleurs | `dev.tsv` `cac693cd…8b12`, `dev.tar.gz` `05e562f1…a7348ef` | CC-BY-4.0 | CI only; **not redistributed** in the artifact |

Audio processing: noise reduction in the spike uses FFmpeg's `afftdn` (+`highpass`) filters (LGPL, inside the
FFmpeg build). RNNoise was **not** evaluated (no model file with clear provenance pinned in this phase) — NOT RUN.

## 2. FFmpeg build flags and obligations

Build configuration (from `ffmpeg -buildconf` of the pinned build, abbreviated): `--enable-version3 --enable-shared
--disable-static --disable-debug`, external libs include `libass, libharfbuzz, libfreetype, libfribidi, fontconfig,
libopenh264, libkvazaar, libvpx, libaom, librav1e, libsvtav1, libdav1d, libvvenc, libopus, libvorbis, libmp3lame,
libopencore-amr(nb/wb), libwebp, libjxl, libzimg, libplacebo, vulkan, opencl, amf, ffnvcodec/cuda-llvm`,
**`--disable-libx264 --disable-libx265 --disable-libxvid`** (GPL components disabled), `--disable-libfdk-aac`
(non-free disabled), `--disable-libvpl` (so Intel QSV encode/decode is **not** in this build).

Obligations when distributing (prototype as shipped):
- LGPL v3 (because of `--enable-version3`): ship the license text (done: `licenses/LICENSE-FFmpeg-LGPL.txt`),
  keep FFmpeg as separately replaceable DLLs (done: dynamic linking, no static libav*), provide or offer the
  corresponding source (n8.1.4 + BtbN build scripts at the pinned tag) — *for Phase 09 this must be a written offer or a
  source mirror we control*; do not prohibit reverse engineering for debugging the LGPL part in the EULA (LEGAL REVIEW).
  LGPLv3 also adds installation-information duties for "User Products" (consumer devices) — not applicable to a PC app,
  but confirm (LEGAL REVIEW).
- No GPL code is linked: x264/x265/xvid/frei0r/rubberband/vidstab are disabled. `bbmedia`/`bb_lab` therefore stay
  under our own license choice.
- **Recommendation (ADR-A04):** Phase 02 produces our own minimal FFmpeg build (pinned source, reproducible script) with
  `--disable-everything` + only required demuxers/decoders/filters/encoders, `--enable-mediafoundation`,
  `--enable-amf --enable-nvenc --enable-libvpl`, libass/harfbuzz/fribidi/freetype, **without `--enable-version3`**
  (LGPL-2.1+ only), without network protocols and without unneeded external codecs. Smaller attack surface and
  a cleaner notice file.

## 3. Codec patent / licensing risks (LEGAL REVIEW)

| Area | Risk | Prototype status | Proposed handling |
|---|---|---|---|
| H.264 decode | patent pool (Via LA AVC) | FFmpeg software decoder in DLL | Prefer OS/GPU decoders (D3D11VA/DXVA2) where present; counsel to assess software decode exposure for a paid app |
| H.264 encode | patent pool; OpenH264 is BSD but Cisco's royalty coverage applies **only to Cisco's own prebuilt binary**, not to an openh264 built from source (as in BtbN's static build) | CI VM uses `libopenh264` (only encoder that worked there) | Production: Media Foundation `h264_mf` (OS-licensed) and GPU encoders (NVENC/AMF/QSV) first; if a software fallback is needed, download Cisco's binary at runtime per Cisco's terms rather than shipping a source build |
| HEVC decode/encode | multiple pools | decode via FFmpeg; HEVC encode not used | Decode HEVC only through OS/GPU where possible; HEVC *export* out of V1 scope (Instagram accepts H.264) |
| AAC encode | Via LA AAC | FFmpeg native `aac` encoder | Counsel; alternative is Media Foundation AAC encoder |
| VP9/AV1/Opus | royalty-free (AOMedia/Google grants) | decode only | none |

## 4. Fonts, icons, templates and assets

- Only SIL OFL 1.1 fonts (Vazirmatn, Inter; CUI-embedded Inter/Geist subsets) and the ISC Lucide icon subset are bundled.
  OFL permits bundling with software; the fonts are not sold separately and keep their names (unmodified files).
  BB-TPL-002 requires recording this per asset: done here; the app's `licenses/` folder carries the OFL texts.
- UI typography (owner rule 2026-12-04): Inter for Latin, Vazirmatn for Persian, per-glyph fallback (`bb_design.c`),
  weights 400/500/600/700, no system or remote fonts. Subtitle Studio uses a **separate** `subtitle_fonts/` folder
  (starts with the same OFL families) and accepts user-imported font files; imported fonts are the user's responsibility
  and are never redistributed by Blueberry (Phase 06 must record their license metadata per BB-TPL-005).
- Subtitle animation presets (`static`, `highlight`, `pop`, `rise`) are original parameter sets written for this spike;
  no competitor (Captiono or other) template, font or asset was copied or used.
- Test media: all video/audio fixtures are generated synthetically at test time (`ffmpeg -f lavfi testsrc2/sine/...`);
  no third-party media is committed or shipped.

## 5. Gaps (tracked in GATE_REGISTER)

1. *(Resolved in 01R-C, §6.2: Lucide 1.69.0.)* Lucide version inside CUI is not recorded upstream; ask CUI upstream to record it in `THIRD_PARTY.md`, or Blueberry
   ships its own pinned Lucide subset (build script exists: `tools/build_fonts.py --lucide`).
2. FFmpeg corresponding-source delivery mechanism for releases (mirror + written offer) — Phase 09.
3. OpenH264 patent coverage — see §3; LEGAL REVIEW. *(01R-C: OpenH264 no longer shipped, §6.1.)*
4. Model redistribution: Whisper weights are MIT and could be bundled; kept as a verified optional download for size.
   If a fine-tuned Persian model is adopted later, its training data license must be audited separately (G09/G11).
5. A machine-generated SBOM (SPDX/CycloneDX) is not produced in this spike; proposed for the Phase 02 pipeline.


## 6. Phase 01R-C update (2026-12-06)
Supersedes the FFmpeg rows of §1–§2 for the 01R-C artifacts (Phase 01A text above kept for the record). Evidence: CI-Win run
[47578125119](https://github.com/hassan-anari/Blueberry/actions/runs/47578125119), head `1cf1377`.

### 6.1 FFmpeg — now built from pinned sources (MINIMAL_FFMPEG_BUILD.md)
| Component | Version / commit | License | How linked in the runtime |
|---|---|---|---|
| FFmpeg | n8.1.4 `b591b1fc0f69af869a2462963b96ef8aeeb456b6` | **LGPL-2.1-or-later** (no `--enable-version3`, no `--enable-gpl`, no `--enable-nonfree`) | 6 replaceable DLLs: avcodec-62, avformat-62, avfilter-11, avutil-60, swresample-6, swscale-9 |
| zlib | v1.3.1 `51b7f2ab…` | Zlib | static in the FFmpeg DLLs |
| FreeType | VER-2-14-3 `0a0221a1…` | FTL (of FTL/GPLv2 dual) | static in avfilter |
| FriBidi | v1.0.16 `68162bab…` | LGPL-2.1-or-later | static inside the LGPL avfilter DLL (replaceable as a whole) |
| HarfBuzz | 11.5.1 `7497c414…` | MIT | static in avfilter |
| libass | 0.17.4 `bbb3c7f1…` | ISC | static in avfilter; **no fontconfig, no system font provider** — only bundled/imported fonts |
| dav1d | 1.5.3 `b546257f…` | BSD-2-Clause | static in avcodec |
| nv-codec-headers | n12.2.72.0 `c6927834…` | MIT (headers) | headers only; NVIDIA driver at run time |
| AMF headers | v1.5.0 `afed28d3…` | MIT (headers) | headers only; AMD driver at run time |
| libvpl (oneVPL dispatcher) | v2.15.0 `c45b5d78…` | MIT | static in avcodec/avutil (QSV); Intel runtime from the driver |
| MinGW-w64 / GCC runtime | MSYS2 UCRT64 GCC 16.2 | GCC Runtime Library Exception / MIT-style | static (`-static-libgcc -static`); no `libwinpthread-1.dll`, `libstdc++-6.dll`, `libgcc_s_seh-1.dll` shipped (DLL-closure gate) |

**Removed** from what users receive: every library listed in §2 that the code does not use (libaom, rav1e, SVT-AV1, kvazaar, vvenc, libvpx,
libwebp, libjxl, zimg, libplacebo, Vulkan, OpenCL, opencore-amr, lame, libopus/libvorbis, fontconfig, network/TLS), `avdevice-62.dll`,
`ffmpeg.exe`, `ffprobe.exe`, and **OpenH264** (ADR-A05 revised: the CPU fallback encoder is the Windows Media Foundation H.264 software MFT,
part of the OS — no Cisco binary/licence handling needed). The BtbN full build (§1, SHA-256 `9b5b5201…`) is still downloaded **in CI
only**, to generate synthetic fixtures and as the "before" FFmpeg of the A/B benchmark; it is not in any 01R-C artifact.

Distribution obligations (engineering view): LGPL text, exact source revisions and build script ship with the runtime
(`licenses/LICENSE-FFmpeg*.txt`, `licenses/FFmpeg-SOURCES.txt`, `licenses/FFmpeg-CONFIGURE_FLAGS.txt`) and in this repository; DLLs are
replaceable. H.264/HEVC/AAC patent position unchanged — *LEGAL REVIEW* (§3).

### 6.2 Lucide provenance (closes the §5 gap)
CUI's embedded `Lucide-CUI.ttf` (SHA-256 `950ce3a0…8660`) was compared with the `lucide-static` npm releases: its `head.created`
timestamp (3876703728 = 2026-11-05 06:08:48 UTC) equals that of `lucide-static@1.69.0` `font/lucide.ttf` (SHA-256 `ea3f67d1…`), and all
168 glyph outlines in the subset are identical to 1.69.0 (1.68.0 has identical outlines but a different `created` stamp). Conclusion:
**Lucide 1.69.0**, upstream lucide commit `91a1359b`. License ISC (with the Feather-derived icons under MIT), notice
`licenses/CUI-LICENSE-Lucide.txt`.

### 6.3 CUI patches carried (both ours, MIT, applied at configure time to the pinned CUI commit)
* `patches/cui/0001-textarea-rtl-shaping.patch` — **BB-CUI-001**: shaped, bidi-ordered Persian/mixed multi-line text area (upstream
  CUI documents multi-line RTL as unsupported).
* `patches/cui/0002-image-update-no-redraw-in-frame.patch` — **BB-CUI-002**: `cui_image_update()` no longer requests another frame when
  called while a frame is being built (root cause of the Phase 01A paused redraw loop).
Maintenance strategy (UPDATED_ADR_PROPOSALS.md "CUI patch maintenance strategy"): patches stay isolated (one function each), are
re-applied and re-verified by pinned tests (`ui_text_probe` TA-*/SL-*, `bb_lab --bench-media` steady-state counts) on every CUI pin
bump, and are offered upstream; a patch is deleted once the pinned commit contains an equivalent change.

### 6.4 Unchanged
whisper.cpp v1.9.6 `96ec4d98…` (static, ASR component only; now fully static incl. libstdc++/winpthread, `GGML_OPENMP=OFF`), Whisper
weights (not bundled), SQLite 3.54.1, Vazirmatn v33.003, Inter v4.1, FLEURS (CI only).
