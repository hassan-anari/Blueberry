# Phase 01R-C — Package size audit
Revision 1.0 | 2026-12-06 | Agent A | Evidence: CI-Win run [47578125119](https://github.com/hassan-anari/Blueberry/actions/runs/47578125119) (head `1cf1377`), artifact `phase01rc-evidence-windows`
→ `evidence/ab/inventory_*.json|md`, produced by `spikes/native_media/scripts/package_inventory.py` from the **actual uploaded ZIPs**
(Phase 01A ZIP downloaded from run 47351065297, artifact `BlueberryLab-phase01a-win64`).

## 1. Result
| Package | ZIP (download) | Extracted | Target | Verdict |
|---|---:|---:|---|---|
| Phase 01A `BlueberryLab-phase01a-win64.zip` (everything in one folder) | 70.1 MB | 173.2 MB | — | baseline |
| **Phase 01R-C user runtime** `BlueberryLab-runtime-phase01rc-win64.zip` | **9.15 MB** | **22.81 MB** | ≤ ~25 MB compressed, ≤ ~60 MB extracted (no weights) | **met** |
| QA / dev overlay `BlueberryLab-qa-phase01rc-win64.zip` (bbmedia, ui_text_probe, self-test script, synthetic fixtures) | 37.54 MB | — | not shipped to users | — |
| Optional ASR component `BlueberryLab-asr-phase01rc-win64.zip` (bbasr.exe, model script; **no weights**) | 1.29 MB | — | optional download | — |
| All three components | 47.98 MB | 69.21 MB | — | — |

Reduction of the user download: 70.1 MB → 9.15 MB (−87 %);
extracted 173.2 MB → 22.81 MB (−87 %).
Limiting component of the runtime now: `avcodec-62.dll` (H.264/HEVC/VP8/VP9 decoders, AAC/PNG encoders, NVENC/AMF/QSV/MF wrappers,
libvpl dispatcher; dav1d is linked into it), then `avfilter-11.dll` (libass + HarfBuzz + FreeType + FriBidi statically inside).

## 2. Where the Phase 01A bytes went (findings)
1. **Third-party "full" LGPL FFmpeg** (BtbN `win64-lgpl-shared-8.1`): `avcodec` 93.9 MB and `avfilter` 32.1 MB extracted because they
   carry every decoder/encoder/filter plus libaom, rav1e, SVT-AV1, vvenc, kvazaar, libvpx, libjxl, libwebp, OpenH264, libplacebo, Vulkan,
   OpenCL, zimg, … none of which the app calls. Replaced by a pinned minimal build (MINIMAL_FFMPEG_BUILD.md); per-library sizes in §4.
2. **`BBStage.cmake` copied everything in `ffmpeg/bin`** (`file(GLOB ${FFMPEG}/bin/*.dll)`) plus `ffmpeg.exe` and `ffprobe.exe`:
   `avdevice-62.dll` (4.9 MB, imported by nothing we ship except ffmpeg/ffprobe), `ffmpeg.exe`, `ffprobe.exe` (fixture/A-B tools only) landed in
   the user folder. Now BBStage copies exactly the six libraries in `target_link_libraries(bb_ffmpeg …)` and fails loudly (warning) if one
   is missing; no executable from FFmpeg is staged; `dll_closure.py` gates the result in CI.
3. **Test and optional components in the user folder**: `bbmedia.exe`, `ui_text_probe.exe`, `run_selftest.cmd` (test-only), `bbasr.exe`,
   `libwinpthread-1.dll`, model script (optional ASR). Split into the QA and ASR overlays (MODULAR_RUNTIME_BOUNDARIES.md); `bbasr.exe` is
   now fully static (no `libwinpthread-1.dll`).
4. **Fonts duplicated**: `subtitle_fonts/` was a full copy of `fonts/` (8 files, 2.2 MB). Now only the Regular + Bold of each family
   (what libass needs for the subtitle styles: family + bold flag) — 4 files, 1.08 MB, still byte-identical to the UI copies and classified
   *Redundant* by the inventory. Kept on purpose: the subtitle font library is a separate user-extensible folder (owner typography rule;
   "Import font" copies into it). Removing the duplicate (point libass at `fonts/` + `subtitle_fonts/`) would save ~0.5 MB compressed;
   left for the product phase.
5. Notices grew (13 → 23 files) because the minimal build records its own licences, configure flags and pinned sources.

## 3. Classification
Required = imported at start-up by `bb_lab.exe` (transitively) or loaded by it (fonts) · Optional = optional component (ASR) ·
Shared = would be needed by more than one component — **none**: the overlays extract into the same folder and no file exists in two
components · Test-only = QA/dev tools, scripts and fixtures · Redundant = byte-identical duplicate of another packaged file ·
Unused = packaged but reachable from nothing — **none left** (Phase 01A: `avdevice-62.dll`, reachable only from the test tools, is listed
as Test-only by the inventory) · Notice = licences/readmes.

### 3.1 Phase 01A (before) — category totals
| Category | Files | Extracted B | Compressed B |
|---|---:|---:|---:|
| Required | 16 | 165,889,162 | 67,566,063 |
| Test-only | 6 | 7,926,485 | 3,285,985 |
| Optional | 4 | 5,612,799 | 1,621,149 |
| Notice | 13 | 40,677 | 17,823 |
| Redundant | 8 | 2,160,476 | 1,035,309 |

### 3.2 Phase 01R-C runtime (after) — category totals
| Category | Files | Extracted B | Compressed B |
|---|---:|---:|---:|
| Required | 17 | 22,747,438 | 9,049,545 |
| Notice | 23 | 97,830 | 39,275 |
| Redundant | 4 | 1,077,856 | 499,682 |

## 4. FFmpeg per library (before → after)
Source: CI-Win, GitHub `windows-2025` VM (software renderer, no GPU), run [47578125119](https://github.com/hassan-anari/Blueberry/actions/runs/47578125119), artifact `phase01rc-evidence-windows` (`package_inventory.py`).

| File | Phase 01A (BtbN n8.1.4 LGPL full) extracted | compressed | Phase 01R-C minimal extracted | compressed | change |
|---|---:|---:|---:|---:|---:|
| `avcodec-62.dll` | 93,879,808 | 37,945,771 | 10,433,536 | 3,685,285 | -89 % |
| `avfilter-11.dll` | 32,129,536 | 12,973,904 | 3,560,960 | 1,773,855 | -89 % |
| `avformat-62.dll` | 19,947,520 | 8,876,773 | 906,240 | 429,540 | -95 % |
| `swscale-9.dll` | 12,972,032 | 4,733,660 | 2,032,128 | 647,781 | -84 % |
| `avdevice-62.dll` | 4,950,016 | 1,821,939 | — | — | removed |
| `avutil-60.dll` | 3,026,432 | 1,129,426 | 2,557,952 | 926,342 | -15 % |
| `swresample-6.dll` | 749,568 | 332,110 | 176,640 | 63,559 | -76 % |
| `ffmpeg.exe` | 554,496 | 261,686 | — | — | removed |
| `ffprobe.exe` | 268,800 | 116,330 | — | — | removed |
| `libwinpthread-1.dll` | 73,308 | 31,382 | — | — | removed |
| **total (FFmpeg DLLs + tools + winpthread)** | **168,551,516** | **68,222,981** | **19,667,456** | **7,526,362** | **-88 %** |

## 5. File-by-file inventories
### 5.1 Before — Phase 01A artifact (run 47351065297)

ZIP(s): `BlueberryLab-phase01a-win64.zip` 73,535,759 B; extracted 181,629,599 B; sum of compressed entries 73,526,329 B

| Category | Files | Extracted B | Compressed B |
|---|---:|---:|---:|
| Required | 16 | 165,889,162 | 67,566,063 |
| Test-only | 6 | 7,926,485 | 3,285,985 |
| Optional | 4 | 5,612,799 | 1,621,149 |
| Notice | 13 | 40,677 | 17,823 |
| Redundant | 8 | 2,160,476 | 1,035,309 |

| File | Extracted B | Compressed B | Category | Direct imports (PE; UCRT api-ms-win-* omitted) | Reached from |
|---|---:|---:|---|---|---|
| `avcodec-62.dll` | 93,879,808 | 37,945,771 | Required | ADVAPI32.dll, avutil-60.dll, bcrypt.dll, bcryptprimitives.dll, d2d1.dll, DNSAPI.dll, DWrite.dll, GDI32.dll, IPHLPAPI.DLL, kernel32.dll, KERNEL32.dll, MSIMG32.dll, ntdll.dll, ole32.dll, RPCRT4.dll, SHELL32.dll, SHLWAPI.dll, swresample-6.dll, USER32.dll, USERENV.dll, USP10.dll, ws2_32.dll, WS2_32.dll | bb_lab.exe, bbmedia.exe, ffmpeg.exe, ffprobe.exe |
| `avfilter-11.dll` | 32,129,536 | 12,973,904 | Required | ADVAPI32.dll, avcodec-62.dll, avformat-62.dll, avutil-60.dll, bcrypt.dll, CFGMGR32.dll, GDI32.dll, IPHLPAPI.DLL, KERNEL32.dll, ole32.dll, RPCRT4.dll, SHLWAPI.dll, swresample-6.dll, swscale-9.dll, USER32.dll, USP10.dll, WS2_32.dll | bb_lab.exe, bbmedia.exe, ffmpeg.exe, ffprobe.exe |
| `avformat-62.dll` | 19,947,520 | 8,876,773 | Required | ADVAPI32.dll, avcodec-62.dll, avutil-60.dll, bcrypt.dll, CRYPT32.dll, GDI32.dll, IPHLPAPI.DLL, kernel32.dll, KERNEL32.dll, ncrypt.dll, ntdll.dll, RPCRT4.dll, Secur32.dll, SHELL32.dll, USER32.dll, USP10.dll, WS2_32.dll | bb_lab.exe, bbmedia.exe, ffmpeg.exe, ffprobe.exe |
| `swscale-9.dll` | 12,972,032 | 4,733,660 | Required | avutil-60.dll, KERNEL32.dll | bb_lab.exe, bbmedia.exe, ffmpeg.exe, ffprobe.exe |
| `bbasr.exe` | 5,536,972 | 1,588,285 | Optional | ADVAPI32.dll, KERNEL32.dll, libwinpthread-1.dll |  |
| `avdevice-62.dll` | 4,950,016 | 1,821,939 | Test-only | avcodec-62.dll, avfilter-11.dll, avformat-62.dll, AVICAP32.dll, AVRT.dll, avutil-60.dll, GDI32.dll, KERNEL32.dll, ole32.dll, OLEAUT32.dll, SHELL32.dll, SHLWAPI.dll, USER32.dll, WINMM.dll | ffmpeg.exe, ffprobe.exe |
| `avutil-60.dll` | 3,026,432 | 1,129,426 | Required | ADVAPI32.dll, bcrypt.dll, CFGMGR32.dll, KERNEL32.dll, ole32.dll, USER32.dll | bb_lab.exe, bbmedia.exe, ffmpeg.exe, ffprobe.exe |
| `bbmedia.exe` | 1,655,514 | 797,315 | Test-only | avcodec-62.dll, avfilter-11.dll, avformat-62.dll, avutil-60.dll, KERNEL32.dll, swresample-6.dll, swscale-9.dll |  |
| `bb_lab.exe` | 1,021,996 | 538,342 | Required | ADVAPI32.dll, avcodec-62.dll, avfilter-11.dll, avformat-62.dll, avutil-60.dll, comdlg32.dll, dwmapi.dll, GDI32.dll, IMM32.dll, KERNEL32.dll, ole32.dll, OPENGL32.dll, SHELL32.dll, swresample-6.dll, swscale-9.dll, USER32.dll |  |
| `swresample-6.dll` | 749,568 | 332,110 | Required | avutil-60.dll, KERNEL32.dll | bb_lab.exe, bbmedia.exe, ffmpeg.exe, ffprobe.exe |
| `ffmpeg.exe` | 554,496 | 261,686 | Test-only | avcodec-62.dll, avdevice-62.dll, avfilter-11.dll, avformat-62.dll, avutil-60.dll, KERNEL32.dll, SHELL32.dll, swresample-6.dll, swscale-9.dll |  |
| `ui_text_probe.exe` | 496,608 | 288,245 | Test-only | KERNEL32.dll |  |
| `fonts/Inter-Bold.ttf` | 420,428 | 193,611 | Required |  |  |
| `subtitle_fonts/Inter-Bold.ttf` | 420,428 | 193,611 | Redundant (dup of `fonts/Inter-Bold.ttf`) |  |  |
| `fonts/Inter-SemiBold.ttf` | 419,744 | 193,055 | Required |  |  |
| `subtitle_fonts/Inter-SemiBold.ttf` | 419,744 | 193,055 | Redundant (dup of `fonts/Inter-SemiBold.ttf`) |  |  |
| `fonts/Inter-Medium.ttf` | 417,300 | 192,146 | Required |  |  |
| `subtitle_fonts/Inter-Medium.ttf` | 417,300 | 192,146 | Redundant (dup of `fonts/Inter-Medium.ttf`) |  |  |
| `fonts/Inter-Regular.ttf` | 411,640 | 188,726 | Required |  |  |
| `subtitle_fonts/Inter-Regular.ttf` | 411,640 | 188,726 | Redundant (dup of `fonts/Inter-Regular.ttf`) |  |  |
| `ffprobe.exe` | 268,800 | 116,330 | Test-only | avcodec-62.dll, avdevice-62.dll, avfilter-11.dll, avformat-62.dll, avutil-60.dll, KERNEL32.dll, SHELL32.dll, swresample-6.dll, swscale-9.dll |  |
| `fonts/Vazirmatn-Bold.ttf` | 123,036 | 67,124 | Required |  |  |
| `subtitle_fonts/Vazirmatn-Bold.ttf` | 123,036 | 67,124 | Redundant (dup of `fonts/Vazirmatn-Bold.ttf`) |  |  |
| `fonts/Vazirmatn-SemiBold.ttf` | 122,920 | 67,133 | Required |  |  |
| `subtitle_fonts/Vazirmatn-SemiBold.ttf` | 122,920 | 67,133 | Redundant (dup of `fonts/Vazirmatn-SemiBold.ttf`) |  |  |
| `fonts/Vazirmatn-Regular.ttf` | 122,752 | 66,530 | Required |  |  |
| `subtitle_fonts/Vazirmatn-Regular.ttf` | 122,752 | 66,530 | Redundant (dup of `fonts/Vazirmatn-Regular.ttf`) |  |  |
| `fonts/Vazirmatn-Medium.ttf` | 122,656 | 66,984 | Required |  |  |
| `subtitle_fonts/Vazirmatn-Medium.ttf` | 122,656 | 66,984 | Redundant (dup of `fonts/Vazirmatn-Medium.ttf`) |  |  |
| `libwinpthread-1.dll` | 73,308 | 31,382 | Optional | KERNEL32.dll | bbasr.exe |
| `licenses/LICENSE-FFmpeg-LGPL.txt` | 7,651 | 2,554 | Notice |  |  |
| `SHA256SUMS.txt` | 4,839 | 2,033 | Notice |  |  |
| `licenses/LICENSE-Vazirmatn-OFL.txt` | 4,391 | 1,925 | Notice |  |  |
| `licenses/CUI-LICENSE-Geist.txt` | 4,384 | 1,911 | Notice |  |  |
| `licenses/LICENSE-Inter-OFL.txt` | 4,380 | 1,916 | Notice |  |  |
| `licenses/CUI-LICENSE-Inter.txt` | 4,366 | 1,910 | Notice |  |  |
| `licenses/CUI-LICENSE-Lucide.txt` | 3,208 | 1,459 | Notice |  |  |
| `README.txt` | 2,087 | 1,166 | Notice |  |  |
| `licenses/LICENSE-Unicode.txt` | 1,995 | 1,036 | Notice |  |  |
| `run_benchmark.cmd` | 1,794 | 768 | Required |  |  |
| `MODELS.md` | 1,353 | 788 | Optional |  |  |
| `models/download_models.ps1` | 1,166 | 694 | Optional |  |  |
| `licenses/CUI-THIRD_PARTY.md` | 1,159 | 577 | Notice |  |  |
| `licenses/LICENSE-whisper.cpp-MIT.txt` | 1,078 | 637 | Notice |  |  |
| `licenses/LICENSE-CUI-MIT.txt` | 1,072 | 632 | Notice |  |  |
| `run_selftest.cmd` | 1,051 | 470 | Test-only |  |  |
| `licenses/SQLite-PUBLIC-DOMAIN.txt` | 67 | 67 | Notice |  |  |


### 5.2 After — Phase 01R-C runtime (user download)

ZIP(s): `BlueberryLab-runtime-phase01rc-win64.zip` 9,597,424 B; extracted 23,923,124 B; sum of compressed entries 9,588,502 B

| Category | Files | Extracted B | Compressed B |
|---|---:|---:|---:|
| Required | 17 | 22,747,438 | 9,049,545 |
| Notice | 23 | 97,830 | 39,275 |
| Redundant | 4 | 1,077,856 | 499,682 |

| File | Extracted B | Compressed B | Category | Direct imports (PE; UCRT api-ms-win-* omitted) | Reached from |
|---|---:|---:|---|---|---|
| `avcodec-62.dll` | 10,433,536 | 3,685,285 | Required | ADVAPI32.dll, avutil-60.dll, KERNEL32.dll, ole32.dll, swresample-6.dll | bb_lab.exe |
| `avfilter-11.dll` | 3,560,960 | 1,773,855 | Required | avutil-60.dll, KERNEL32.dll, swresample-6.dll, swscale-9.dll | bb_lab.exe |
| `avutil-60.dll` | 2,557,952 | 926,342 | Required | ADVAPI32.dll, bcrypt.dll, KERNEL32.dll, ole32.dll, USER32.dll | bb_lab.exe |
| `swscale-9.dll` | 2,032,128 | 647,781 | Required | avutil-60.dll, KERNEL32.dll | bb_lab.exe |
| `bb_lab.exe` | 916,480 | 518,800 | Required | ADVAPI32.dll, avcodec-62.dll, avfilter-11.dll, avformat-62.dll, avutil-60.dll, comdlg32.dll, dwmapi.dll, GDI32.dll, IMM32.dll, KERNEL32.dll, ole32.dll, OPENGL32.dll, SHELL32.dll, swresample-6.dll, swscale-9.dll, USER32.dll |  |
| `avformat-62.dll` | 906,240 | 429,540 | Required | avcodec-62.dll, avutil-60.dll, KERNEL32.dll | bb_lab.exe |
| `fonts/Inter-Bold.ttf` | 420,428 | 187,206 | Required |  |  |
| `subtitle_fonts/Inter-Bold.ttf` | 420,428 | 187,206 | Redundant (dup of `fonts/Inter-Bold.ttf`) |  |  |
| `fonts/Inter-SemiBold.ttf` | 419,744 | 186,864 | Required |  |  |
| `fonts/Inter-Medium.ttf` | 417,300 | 186,066 | Required |  |  |
| `fonts/Inter-Regular.ttf` | 411,640 | 182,515 | Required |  |  |
| `subtitle_fonts/Inter-Regular.ttf` | 411,640 | 182,515 | Redundant (dup of `fonts/Inter-Regular.ttf`) |  |  |
| `swresample-6.dll` | 176,640 | 63,559 | Required | avutil-60.dll, KERNEL32.dll | bb_lab.exe |
| `fonts/Vazirmatn-Bold.ttf` | 123,036 | 65,361 | Required |  |  |
| `subtitle_fonts/Vazirmatn-Bold.ttf` | 123,036 | 65,361 | Redundant (dup of `fonts/Vazirmatn-Bold.ttf`) |  |  |
| `fonts/Vazirmatn-SemiBold.ttf` | 122,920 | 65,208 | Required |  |  |
| `fonts/Vazirmatn-Regular.ttf` | 122,752 | 64,600 | Required |  |  |
| `subtitle_fonts/Vazirmatn-Regular.ttf` | 122,752 | 64,600 | Redundant (dup of `fonts/Vazirmatn-Regular.ttf`) |  |  |
| `fonts/Vazirmatn-Medium.ttf` | 122,656 | 65,199 | Required |  |  |
| `licenses/LICENSE-FFmpeg-LGPL-2.1.txt` | 26,517 | 8,919 | Notice |  |  |
| `licenses/LICENSE-fribidi.txt` | 26,440 | 8,936 | Notice |  |  |
| `SHA256SUMS-runtime.txt` | 4,628 | 1,969 | Notice |  |  |
| `licenses/LICENSE-Vazirmatn-OFL.txt` | 4,391 | 1,914 | Notice |  |  |
| `licenses/CUI-LICENSE-Geist.txt` | 4,384 | 1,899 | Notice |  |  |
| `licenses/LICENSE-Inter-OFL.txt` | 4,380 | 1,907 | Notice |  |  |
| `licenses/CUI-LICENSE-Inter.txt` | 4,366 | 1,901 | Notice |  |  |
| `licenses/CUI-LICENSE-Lucide.txt` | 3,208 | 1,448 | Notice |  |  |
| `run_benchmark.cmd` | 2,431 | 1,009 | Required |  |  |
| `licenses/LICENSE-freetype.txt` | 2,149 | 1,027 | Notice |  |  |
| `README.txt` | 2,007 | 1,101 | Notice |  |  |
| `licenses/LICENSE-Unicode.txt` | 1,995 | 1,032 | Notice |  |  |
| `licenses/LICENSE-harfbuzz.txt` | 1,971 | 1,029 | Notice |  |  |
| `licenses/LICENSE-amf.txt` | 1,747 | 975 | Notice |  |  |
| `licenses/LICENSE-nv-codec-headers.txt` | 1,318 | 736 | Notice |  |  |
| `licenses/LICENSE-dav1d.txt` | 1,317 | 703 | Notice |  |  |
| `licenses/FFmpeg-CONFIGURE_FLAGS.txt` | 1,315 | 539 | Notice |  |  |
| `licenses/CUI-THIRD_PARTY.md` | 1,159 | 573 | Notice |  |  |
| `licenses/LICENSE-libvpl.txt` | 1,074 | 618 | Notice |  |  |
| `licenses/LICENSE-CUI-MIT.txt` | 1,072 | 621 | Notice |  |  |
| `licenses/LICENSE-zlib.txt` | 1,002 | 523 | Notice |  |  |
| `licenses/LICENSE-libass.txt` | 755 | 469 | Notice |  |  |
| `hw_diagnostics.cmd` | 595 | 355 | Required |  |  |
| `licenses/FFmpeg-SOURCES.txt` | 568 | 369 | Notice |  |  |
| `licenses/SQLite-PUBLIC-DOMAIN.txt` | 67 | 67 | Notice |  |  |


### 5.3 After — runtime + QA + ASR (all components)

ZIP(s): `BlueberryLab-runtime-phase01rc-win64.zip` 9,597,424 B, `BlueberryLab-qa-phase01rc-win64.zip` 39,363,075 B, `BlueberryLab-asr-phase01rc-win64.zip` 1,350,221 B; extracted 72,577,112 B; sum of compressed entries 50,296,450 B

| Category | Files | Extracted B | Compressed B |
|---|---:|---:|---:|
| Required | 17 | 22,747,438 | 9,049,545 |
| Notice | 26 | 101,465 | 41,214 |
| Redundant | 4 | 1,077,856 | 499,682 |
| Test-only | 19 | 41,688,258 | 39,358,092 |
| Optional | 3 | 6,962,095 | 1,347,917 |

| File | Extracted B | Compressed B | Category | Direct imports (PE; UCRT api-ms-win-* omitted) | Reached from |
|---|---:|---:|---|---|---|
| `fixtures/h264_2160x3840_30.mp4` | 12,369,961 | 12,163,779 | Test-only |  |  |
| `avcodec-62.dll` | 10,433,536 | 3,685,285 | Required | ADVAPI32.dll, avutil-60.dll, KERNEL32.dll, ole32.dll, swresample-6.dll | bb_lab.exe, bbmedia.exe |
| `bbasr.exe` | 6,959,616 | 1,346,462 | Optional | ADVAPI32.dll, KERNEL32.dll |  |
| `fixtures/h264_1080x1920_30.mp4` | 5,966,824 | 5,808,830 | Test-only |  |  |
| `fixtures/h264_1920x1080_30.mp4` | 4,482,229 | 4,432,856 | Test-only |  |  |
| `fixtures/h264_1920x1080_rot90.mp4` | 4,482,229 | 4,432,859 | Test-only |  |  |
| `fixtures/h264_mov_60.mov` | 3,966,462 | 3,917,489 | Test-only |  |  |
| `avfilter-11.dll` | 3,560,960 | 1,773,855 | Required | avutil-60.dll, KERNEL32.dll, swresample-6.dll, swscale-9.dll | bb_lab.exe, bbmedia.exe |
| `avutil-60.dll` | 2,557,952 | 926,342 | Required | ADVAPI32.dll, bcrypt.dll, KERNEL32.dll, ole32.dll, USER32.dll | bb_lab.exe, bbmedia.exe |
| `fixtures/corrupt_truncated.mp4` | 2,386,729 | 2,328,320 | Test-only |  |  |
| `swscale-9.dll` | 2,032,128 | 647,781 | Required | avutil-60.dll, KERNEL32.dll | bb_lab.exe, bbmedia.exe |
| `bbmedia.exe` | 1,520,640 | 776,799 | Test-only | avcodec-62.dll, avfilter-11.dll, avformat-62.dll, avutil-60.dll, KERNEL32.dll, swresample-6.dll, swscale-9.dll |  |
| `fixtures/h264_pcm.mov` | 1,375,785 | 976,188 | Test-only |  |  |
| `fixtures/av1_720x1280.mkv` | 1,274,154 | 1,244,250 | Test-only |  |  |
| `fixtures/h264_mp3.mkv` | 1,055,340 | 1,003,056 | Test-only |  |  |
| `bb_lab.exe` | 916,480 | 518,800 | Required | ADVAPI32.dll, avcodec-62.dll, avfilter-11.dll, avformat-62.dll, avutil-60.dll, comdlg32.dll, dwmapi.dll, GDI32.dll, IMM32.dll, KERNEL32.dll, ole32.dll, OPENGL32.dll, SHELL32.dll, swresample-6.dll, swscale-9.dll, USER32.dll |  |
| `avformat-62.dll` | 906,240 | 429,540 | Required | avcodec-62.dll, avutil-60.dll, KERNEL32.dll | bb_lab.exe, bbmedia.exe |
| `fixtures/vp9_720x1280.webm` | 859,370 | 846,717 | Test-only |  |  |
| `fixtures/h264_vfr.mkv` | 641,085 | 633,523 | Test-only |  |  |
| `fixtures/vp8_640x360.webm` | 517,658 | 507,614 | Test-only |  |  |
| `ui_text_probe.exe` | 439,808 | 271,979 | Test-only | KERNEL32.dll |  |
| `fonts/Inter-Bold.ttf` | 420,428 | 187,206 | Required |  |  |
| `subtitle_fonts/Inter-Bold.ttf` | 420,428 | 187,206 | Redundant (dup of `fonts/Inter-Bold.ttf`) |  |  |
| `fonts/Inter-SemiBold.ttf` | 419,744 | 186,864 | Required |  |  |
| `fonts/Inter-Medium.ttf` | 417,300 | 186,066 | Required |  |  |
| `fonts/Inter-Regular.ttf` | 411,640 | 182,515 | Required |  |  |
| `subtitle_fonts/Inter-Regular.ttf` | 411,640 | 182,515 | Redundant (dup of `fonts/Inter-Regular.ttf`) |  |  |
| `fixtures/tone_48k.wav` | 288,078 | 1,757 | Test-only |  |  |
| `swresample-6.dll` | 176,640 | 63,559 | Required | avutil-60.dll, KERNEL32.dll | bb_lab.exe, bbmedia.exe |
| `fonts/Vazirmatn-Bold.ttf` | 123,036 | 65,361 | Required |  |  |
| `subtitle_fonts/Vazirmatn-Bold.ttf` | 123,036 | 65,361 | Redundant (dup of `fonts/Vazirmatn-Bold.ttf`) |  |  |
| `fonts/Vazirmatn-SemiBold.ttf` | 122,920 | 65,208 | Required |  |  |
| `fonts/Vazirmatn-Regular.ttf` | 122,752 | 64,600 | Required |  |  |
| `subtitle_fonts/Vazirmatn-Regular.ttf` | 122,752 | 64,600 | Redundant (dup of `fonts/Vazirmatn-Regular.ttf`) |  |  |
| `fonts/Vazirmatn-Medium.ttf` | 122,656 | 65,199 | Required |  |  |
| `fixtures/av_sync_flash.mp4` | 60,026 | 11,093 | Test-only |  |  |
| `licenses/LICENSE-FFmpeg-LGPL-2.1.txt` | 26,517 | 8,919 | Notice |  |  |
| `licenses/LICENSE-fribidi.txt` | 26,440 | 8,936 | Notice |  |  |
| `SHA256SUMS-runtime.txt` | 4,628 | 1,969 | Notice |  |  |
| `licenses/LICENSE-Vazirmatn-OFL.txt` | 4,391 | 1,914 | Notice |  |  |
| `licenses/CUI-LICENSE-Geist.txt` | 4,384 | 1,899 | Notice |  |  |
| `licenses/LICENSE-Inter-OFL.txt` | 4,380 | 1,907 | Notice |  |  |
| `licenses/CUI-LICENSE-Inter.txt` | 4,366 | 1,901 | Notice |  |  |
| `licenses/CUI-LICENSE-Lucide.txt` | 3,208 | 1,448 | Notice |  |  |
| `run_benchmark.cmd` | 2,431 | 1,009 | Required |  |  |
| `licenses/LICENSE-freetype.txt` | 2,149 | 1,027 | Notice |  |  |
| `SHA256SUMS-qa.txt` | 2,059 | 989 | Notice |  |  |
| `README.txt` | 2,007 | 1,101 | Notice |  |  |
| `licenses/LICENSE-Unicode.txt` | 1,995 | 1,032 | Notice |  |  |
| `licenses/LICENSE-harfbuzz.txt` | 1,971 | 1,029 | Notice |  |  |
| `licenses/LICENSE-amf.txt` | 1,747 | 975 | Notice |  |  |
| `MODELS.md` | 1,333 | 771 | Optional |  |  |
| `run_selftest.cmd` | 1,328 | 631 | Test-only |  |  |
| `licenses/LICENSE-nv-codec-headers.txt` | 1,318 | 736 | Notice |  |  |
| `licenses/LICENSE-dav1d.txt` | 1,317 | 703 | Notice |  |  |
| `licenses/FFmpeg-CONFIGURE_FLAGS.txt` | 1,315 | 539 | Notice |  |  |
| `licenses/CUI-THIRD_PARTY.md` | 1,159 | 573 | Notice |  |  |
| `models/download_models.ps1` | 1,146 | 684 | Optional |  |  |
| `licenses/LICENSE-whisper.cpp-MIT.txt` | 1,078 | 625 | Notice |  |  |
| `licenses/LICENSE-libvpl.txt` | 1,074 | 618 | Notice |  |  |
| `licenses/LICENSE-CUI-MIT.txt` | 1,072 | 621 | Notice |  |  |
| `licenses/LICENSE-zlib.txt` | 1,002 | 523 | Notice |  |  |
| `licenses/LICENSE-libass.txt` | 755 | 469 | Notice |  |  |
| `hw_diagnostics.cmd` | 595 | 355 | Required |  |  |
| `licenses/FFmpeg-SOURCES.txt` | 568 | 369 | Notice |  |  |
| `README-QA.txt` | 527 | 327 | Test-only |  |  |
| `SHA256SUMS-asr.txt` | 498 | 325 | Notice |  |  |
| `licenses/SQLite-PUBLIC-DOMAIN.txt` | 67 | 67 | Notice |  |  |
| `fixtures/not_media.mp4` | 25 | 25 | Test-only |  |  |


## 6. DLL closure (CI gate)
`spikes/native_media/scripts/dll_closure.py` walks the PE imports of every executable/DLL in each component folder: every import must be a
packaged DLL or a Windows system DLL / UCRT API set; MinGW/MSVC runtime DLLs are rejected. Result in run 47578125119:
```
== build/stage/runtime/BlueberryLab
  avcodec-62.dll: package=['avutil-60.dll', 'swresample-6.dll'] system=['ADVAPI32.dll', 'KERNEL32.dll', 'ole32.dll'] ucrt_apisets=12
  avfilter-11.dll: package=['avutil-60.dll', 'swresample-6.dll', 'swscale-9.dll'] system=['KERNEL32.dll'] ucrt_apisets=11
  avformat-62.dll: package=['avcodec-62.dll', 'avutil-60.dll'] system=['KERNEL32.dll'] ucrt_apisets=11
  avutil-60.dll: package=[] system=['ADVAPI32.dll', 'KERNEL32.dll', 'USER32.dll', 'bcrypt.dll', 'ole32.dll'] ucrt_apisets=12
  bb_lab.exe: package=['avcodec-62.dll', 'avfilter-11.dll', 'avformat-62.dll', 'avutil-60.dll', 'swresample-6.dll', 'swscale-9.dll'] system=['ADVAPI32.dll', 'GDI32.dll', 'IMM32.dll', 'KERNEL32.dll', 'OPENGL32.dll', 'SHELL32.dll', 'USER32.dll', 'comdlg32.dll', 'dwmapi.dll', 'ole32.dll'] ucrt_apisets=11
  swresample-6.dll: package=['avutil-60.dll'] system=['KERNEL32.dll'] ucrt_apisets=5
  swscale-9.dll: package=['avutil-60.dll'] system=['KERNEL32.dll'] ucrt_apisets=9
  start-up package DLLs of bb_lab.exe: ['avcodec-62.dll', 'avfilter-11.dll', 'avformat-62.dll', 'avutil-60.dll', 'swresample-6.dll', 'swscale-9.dll'] (19,667,456 bytes)
== build/stage/qa/BlueberryLab
  bbmedia.exe: package=['avcodec-62.dll', 'avfilter-11.dll', 'avformat-62.dll', 'avutil-60.dll', 'swresample-6.dll', 'swscale-9.dll'] system=['KERNEL32.dll'] ucrt_apisets=12
  ui_text_probe.exe: package=[] system=['KERNEL32.dll'] ucrt_apisets=11
  start-up package DLLs of bbmedia.exe: ['avcodec-62.dll', 'avfilter-11.dll', 'avformat-62.dll', 'avutil-60.dll', 'swresample-6.dll', 'swscale-9.dll'] (19,667,456 bytes)
  start-up package DLLs of ui_text_probe.exe: [] (0 bytes)
== build/stage/asr/BlueberryLab
  bbasr.exe: package=[] system=['ADVAPI32.dll', 'KERNEL32.dll'] ucrt_apisets=12
  start-up package DLLs of bbasr.exe: [] (0 bytes)
RESULT PASS
```
Clean-environment start (runtime ZIP extracted to `C:\cleanrt`, PATH = System32 only, MSYS/MinGW variables removed): see
WINDOWS_VALIDATION_GUIDE.md and `evidence/clean/` — `hwdiag exit=0; bench exit=0; bbasr present: False; bbmedia present: False`.
