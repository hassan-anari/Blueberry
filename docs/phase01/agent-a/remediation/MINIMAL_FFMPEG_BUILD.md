# Phase 01R-C — Minimal FFmpeg build (ADR-A04 implemented)
Revision 1.0 | 2026-12-06 | Agent A. Files: `spikes/native_media/ffmpeg/build_ffmpeg.sh`, `spikes/native_media/ffmpeg/deps.lock`.
CI: step "Build minimal FFmpeg from pinned sources", cached under `ffmpeg-min-ucrt64-<hashFiles(spikes/native_media/ffmpeg/**)>-v1`
(any change to the script or lock rebuilds; otherwise restored). The cache uses `actions/cache/restore` + `actions/cache/save`; the save
step runs right after a successful build with `if: always()`, so a later failing test gate no longer discards the ~10 min build
(observed in run 47571322613; verified in run 47573833065: build → save succeeded although a later gate failed).

## 1. Pinned sources (`deps.lock`; each cloned at the tag and the checked-out commit verified, build fails on mismatch)
| Component | Tag | Commit | Licence | Linked |
|---|---|---|---|---|
| FFmpeg | n8.1.4 | `b591b1fc0f69af869a2462963b96ef8aeeb456b6` | LGPL-2.1-or-later (no `--enable-version3`, no GPL, no non-free) | shared DLLs |
| zlib | v1.3.1 | `51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf` | Zlib | static in FFmpeg DLLs |
| FreeType | VER-2-14-3 | `0a0221a1347e2f1e07c395263540026e9a0aa7c7` | FTL (chosen of FTL/GPLv2) | static |
| FriBidi | v1.0.16 | `68162babff4f39c4e2dc164a5e825af93bda9983` | LGPL-2.1-or-later | static inside the LGPL avfilter DLL (replaceable as a whole) |
| HarfBuzz | 11.5.1 | `7497c4147469fd4102a7229222586ad5c743c5a1` | MIT | static |
| libass | 0.17.4 | `bbb3c7f1570a4a021e52683f3fbdf74fe492ae84` | ISC | static |
| dav1d | 1.5.3 | `b546257f770768b2c88258c533da38b91a06f737` | BSD-2-Clause | static |
| nv-codec-headers | n12.2.72.0 | `c69278340ab1d5559c7d7bf0edf615dc33ddbba7` | MIT (headers) | headers only; NVIDIA driver ≥ 550 at run time |
| AMF headers | v1.5.0 | `afed28d37aca1938da2eedc50599bb3535a987ec` | MIT (headers) | headers only |
| libvpl | v2.15.0 | `c45b5d786bf7cdabbe49ff1bab78693ad78feb78` | MIT | static dispatcher (one MinGW source fix, see script) |

Toolchain: MSYS2 UCRT64 on `windows-2025` (GCC/meson/nasm versions in the CI log "Toolchain versions"). External libraries are
built `--default-library=static`, release, with their optional features off (FreeType without zlib/bzip2/png/brotli/HarfBuzz;
HarfBuzz without glib/ICU/graphite/cairo/GDI/DirectWrite; libass without fontconfig/DirectWrite/CoreText/libunibreak).
`--disable-autodetect` guarantees nothing from the build machine leaks into the configuration.

## 2. Component list — derived from the code that uses it
| Need (where in the source) | FFmpeg components |
|---|---|
| open MP4/MOV/M4V, MKV/WebM, WAV (`avformat_open_input` in probe/decoder/preview/export/audio; lab file filter `mp4;mov;mkv;webm;m4v`) | demuxers `mov,matroska,wav`; protocol `file` only |
| write the export (`avformat_alloc_output_context2(..., "mp4", ...)`) | muxer `mp4` (pulls `mov`) |
| decode phone/web video: H.264, HEVC (incl. 10-bit), VP8, VP9, AV1 (fixtures + `t_decode`) | decoders `h264,hevc,vp8,vp9,libdav1d` (+ native `av1` selected by its hwaccels); parsers `h264,hevc,vp8,vp9,av1` |
| decode audio for waveform / ASR WAV / AAC re-encode: AAC, MP3, Opus, Vorbis, FLAC, PCM in MOV/MKV/WAV | decoders `aac,aac_latm,mp3float,opus,vorbis,flac,pcm_s16le/be,pcm_s24le/be,pcm_s32le,pcm_f32le,pcm_f64le`; parsers `aac,mpegaudio,opus,vorbis` |
| `graph_spec()` (preview == export): rotation, fit/crop, SAR, pixel format, libass | filters `transpose,hflip,vflip,scale,pad,crop,setsar,format,ass,null` (+ `buffer`/`buffersink`, always built); audio helpers `anull,aformat,aresample` |
| subtitle shaping/bidi for Persian (`ass` filter, `shaping=complex`) | `--enable-libass --enable-libharfbuzz --enable-libfribidi --enable-libfreetype` |
| export encoders (`enc_pref`) | `h264_nvenc,h264_amf,h264_qsv,h264_mf` + `--enable-ffnvcodec --enable-nvenc --enable-amf --enable-libvpl --enable-mediafoundation` |
| AAC audio in the export (`avcodec_find_encoder(AV_CODEC_ID_AAC)`) | encoder `aac` |
| golden-frame PNGs (`bb_write_png_rgba`, tests only but in the same library) | encoder `png` + zlib |
| hardware decode (`hw_attach`) | `--enable-d3d11va --enable-dxva2`; hwaccels `{h264,hevc,vp9,av1}_{d3d11va,d3d11va2,dxva2}` |
| demux/decoder helpers | bsfs `extract_extradata,aac_adtstoasc,h264_mp4toannexb,hevc_mp4toannexb,vp9_superframe_split,av1_frame_split` |
| threads | `--enable-w32threads` (no winpthread DLL) |
Removed vs Phase 01A (BtbN): all network protocols and TLS, avdevice, `ffmpeg.exe`/`ffprobe.exe`, every other demuxer/muxer/codec/filter,
libaom, rav1e, SVT-AV1, kvazaar, vvenc, libvpx, libwebp, libjxl, zimg, libplacebo, Vulkan, OpenCL, opencore-amr, lame, opus/vorbis libs
(native decoders kept), fontconfig, **source-built OpenH264** (ADR-A05: CPU fallback is the OS Media Foundation encoder).
Kept on purpose despite size: dav1d (AV1 software decode), libvpl (QSV, ~1 MB), HarfBuzz/FriBidi/FreeType (Persian subtitles).

## 3. Exact configure flags
The CI build writes them to `licenses/FFmpeg-CONFIGURE_FLAGS.txt` in the runtime (and `evidence/CONFIGURE_FLAGS.txt`); the
running library reports them via `--hwdiag` (`configuration`). From `build_ffmpeg.sh` (with `$PREFIX` = install prefix):
```
```
--prefix=$PREFIX
--enable-shared
--disable-static
--disable-autodetect
--disable-programs
--disable-doc
--disable-network
--disable-avdevice
--disable-debug
--disable-everything
--enable-w32threads
--enable-d3d11va
--enable-dxva2
--enable-mediafoundation
--enable-zlib
--enable-libass
--enable-libfreetype
--enable-libfribidi
--enable-libharfbuzz
--enable-libdav1d
--enable-ffnvcodec
--enable-nvenc
--enable-amf
--enable-libvpl
--enable-protocol=file
--enable-demuxer=mov,matroska,wav
--enable-muxer=mp4
--enable-decoder=h264,hevc,vp8,vp9,libdav1d
--enable-parser=h264,hevc,vp8,vp9,av1,aac,mpegaudio,opus,vorbis
--enable-decoder=aac,aac_latm,mp3float,opus,vorbis,flac,pcm_s16le,pcm_s16be,pcm_s24le,pcm_s24be,pcm_s32le,pcm_f32le,pcm_f64le
--enable-encoder=h264_nvenc,h264_amf,h264_qsv,h264_mf,aac,png
--enable-hwaccel=h264_d3d11va,h264_d3d11va2,h264_dxva2,hevc_d3d11va,hevc_d3d11va2,hevc_dxva2,vp9_d3d11va,vp9_d3d11va2,vp9_dxva2,av1_d3d11va,av1_d3d11va2,av1_dxva2
--enable-bsf=extract_extradata,aac_adtstoasc,h264_mp4toannexb,hevc_mp4toannexb,vp9_superframe_split,av1_frame_split
--enable-filter=format,scale,pad,crop,setsar,transpose,hflip,vflip,ass,null,anull,aformat,aresample
--pkg-config-flags=--static
--extra-cflags=-I$PREFIX/include
--extra-ldflags=-L$PREFIX/lib -static-libgcc -static
--extra-libs=-lstdc++
```

Pinned sources (name, tag, commit) as recorded by the build (`SOURCES.txt`):

```
zlib v1.3.1 51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf
freetype VER-2-14-3 0a0221a1347e2f1e07c395263540026e9a0aa7c7
fribidi v1.0.16 68162babff4f39c4e2dc164a5e825af93bda9983
harfbuzz 11.5.1 7497c4147469fd4102a7229222586ad5c743c5a1
libass 0.17.4 bbb3c7f1570a4a021e52683f3fbdf74fe492ae84
dav1d 1.5.3 b546257f770768b2c88258c533da38b91a06f737
nv-codec-headers n12.2.72.0 c69278340ab1d5559c7d7bf0edf615dc33ddbba7
amf v1.5.0 afed28d37aca1938da2eedc50599bb3535a987ec
libvpl v2.15.0 c45b5d786bf7cdabbe49ff1bab78693ad78feb78
ffmpeg n8.1.4 b591b1fc0f69af869a2462963b96ef8aeeb456b6
```
```

## 4. Reproduce
```
# Windows, MSYS2 UCRT64 shell
pacman -S --needed git make mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,nasm,meson,pkgconf,python}
git config --global core.autocrlf false
bash spikes/native_media/ffmpeg/build_ffmpeg.sh "$PWD/ffmpeg-min" /d/ffwork
cmake -S spikes/native_media -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBB_FFMPEG_DIR="$(cygpath -m $PWD/ffmpeg-min)"
cmake --build build
```
Linux cross-compile (validation only, used in the agent sandbox): `CROSS=x86_64-w64-mingw32 build_ffmpeg.sh PREFIX WORK` with
mingw-w64, meson, nasm, cmake.

## 5. Size and optimisation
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

Evaluated options:
* **Stripping**: `strip --strip-unneeded` on every shipped DLL (done); our executables link with `-s` (done).
* **Dead-code elimination**: `--disable-everything` + explicit list is the effective DCE for FFmpeg (registration tables only reference
  enabled components); our executables add `-ffunction-sections -fdata-sections -Wl,--gc-sections` (done). Section GC on the FFmpeg DLLs
  themselves gains little because exported API symbols keep their code alive.
* **`--enable-small`** (optimise for size): not used — it drops per-codec long names and compiles `-Os`, expected to cost decode
  speed (4K H.264/HEVC preview) for a modest DLL size gain (neither effect measured in this phase); the size target is met without it.
* **LTO**: not used (fragile with MinGW DLL export tables; marginal after component removal).
* **Static libstdc++ duplication**: libvpl (avutil) is C++ and pulls ~0.9 MB of libstdc++ locale/iostream code; shipping
  `libstdc++-6.dll` instead would be larger (2.5 MB) and adds a runtime DLL. Accepted.

## 6. Licence obligations (engineering view, not legal advice)
LGPL-2.1-or-later FFmpeg as replaceable DLLs + licence text + exact source revision and build script (`licenses/FFmpeg-SOURCES.txt`,
`licenses/FFmpeg-CONFIGURE_FLAGS.txt`, this repository). FriBidi (LGPL) is inside `avfilter-11.dll`, which is itself replaceable.
All other bundled libraries are permissive; their licence files are copied into `licenses/` by the build. Patent questions
(H.264/HEVC/AAC) unchanged — DEPENDENCY_LICENSE_INVENTORY §3, LEGAL REVIEW.
