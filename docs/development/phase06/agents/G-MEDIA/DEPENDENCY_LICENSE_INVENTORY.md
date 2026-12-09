# G-MEDIA — dependency and licence inventory (Media Engine + shared FFmpeg runtime)

Engineering inventory, not legal advice. Release obligations stay open in `docs/freeze/DEPENDENCY_REGISTER.md`
(SBOM, written offer / source mirror, codec patent review, signing). Nothing here changes the project's unresolved
commercial licensing posture.

## 1. Shipped in `runtime.ffmpeg-min` 8.1.4-bb.2 (six DLLs, built from pinned sources)

Exact pins = `engines/media/ffmpeg/deps.lock` (byte-identical to PR #4 `0aa0039`); every clone is verified against the
commit before building. All third-party libraries are linked **statically into the FFmpeg DLLs** (no extra DLLs).

| Component | Tag | Commit | Licence | Role |
|---|---|---|---|---|
| FFmpeg | n8.1.4 | `b591b1fc0f69af869a2462963b96ef8aeeb456b6` | LGPL-2.1-or-later (no `--enable-gpl/version3/nonfree`, CI-gated) | libavformat/avcodec/avutil/swresample/swscale/avfilter |
| zlib | v1.3.1 | `51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf` | Zlib | compressed MOV headers, PNG |
| FreeType | VER-2-14-3 | `0a0221a1347e2f1e07c395263540026e9a0aa7c7` | FTL | libass (render/subtitle) |
| FriBidi | v1.0.16 | `68162babff4f39c4e2dc164a5e825af93bda9983` | LGPL-2.1-or-later | libass bidi |
| HarfBuzz | 11.5.1 | `7497c4147469fd4102a7229222586ad5c743c5a1` | MIT | libass shaping |
| libass | 0.17.4 | `bbb3c7f1570a4a021e52683f3fbdf74fe492ae84` | ISC | `ass` filter (render/subtitle) |
| dav1d | 1.5.3 | `b546257f770768b2c88258c533da38b91a06f737` | BSD-2-Clause | AV1 decode |
| nv-codec-headers | n12.2.72.0 | `c69278340ab1d5559c7d7bf0edf615dc33ddbba7` | MIT | NVENC interface (headers only) |
| AMF headers | v1.5.0 | `afed28d37aca1938da2eedc50599bb3535a987ec` | MIT | AMD encoder interface (headers only) |
| libvpl | v2.15.0 | `c45b5d786bf7cdabbe49ff1bab78693ad78feb78` | MIT | Intel QSV dispatcher (static) |
| MinGW-w64 / GCC runtime | MSYS2 UCRT64 (version in `evidence/toolchain.txt`) | — | GCC RLE / ZPL / MIT-style | statically linked (`-static-libgcc`) |

Enabled FFmpeg components (unchanged from PR #4): demuxers mov, matroska, wav; muxer mp4; decoders h264, hevc, vp8,
vp9, libdav1d, aac, aac_latm, mp3float, opus, vorbis, flac, pcm_{s16le,s16be,s24le,s24be,s32le,f32le,f64le};
encoders h264_nvenc, h264_amf, h264_qsv, h264_mf, aac, png; D3D11VA/DXVA2 hwaccels; filters format, scale, pad, crop,
setsar, transpose, hflip, vflip, ass, null, anull, aformat, aresample; protocol file only; network, devices, programs,
docs disabled. Exact flags: `licenses/CONFIGURE_FLAGS.txt` in the package (also CI evidence).

The media module uses avformat, avcodec, avutil, swresample and swscale. `avfilter` and the encoders stay in the shared
runtime for `render@1`/`subtitle@1` (one FFmpeg per process, no duplicate inside ASR/Subtitle/Render/Director).

## 2. Shipped in `module.media` 1.0.0

| File | Origin | Licence |
|---|---|---|
| `bb_media.dll` | `engines/media/src` (this repository) | project licence (pending owner decision) |
| `engine_manifest.json` | `engines/media/packaging/engine_manifest.json` | — |
| `licenses/NOTICE.txt` | generated | — |

Dynamic dependency only: `runtime.ffmpeg-min` (`=8.1.4-bb.2`). LGPL obligations for the FFmpeg DLLs are met by keeping
them separate and replaceable (separate package), shipping licence texts and pinning the corresponding source.

## 3. Test-only (never shipped in the module or runtime packages)

| Item | Pin | Use |
|---|---|---|
| BtbN FFmpeg `ffmpeg-n8.1.4-win64-lgpl-shared-8.1.zip` | SHA-256 `9b5b520180e6b356a4b8d56ec350fb48d6bb648caaedc5a156dfdbba8a0b5f1f` | generates synthetic fixtures (`tests/gen_fixtures.py`) in CI |
| Synthetic fixtures | generated from lavfi `testsrc2`, `sine`, `aevalsrc` | included in the unsigned engineering bundle only; no third-party or owner media |
| Contract tooling | `tools/contracts/requirements.txt` (hash-pinned) | schema validation in CI |
| Ed25519 reference (`packaging/ed25519_ref.py`) | RFC 8032 §6, self-tested on vector 1 | fixture-key test signing only |
| Root build deps for `g_media_pkg_import` | `cmake/BBDepsLock.cmake` (cJSON, miniz, Monocypher, …) | real D-PACKAGES import test (test-trust library) |

## 4. Signing

Packages are signed with fixture key `test-g-media-native`, derived at build time from a **public** seed
(`packaging/make_packages.py`), allowed only for class `native` in test-trust builds. Production builds refuse any
`test-*` key (F-04); the production trust store remains empty (PH02-DEC-009). No production key or trust root was
created or used.

## 5. Codec/patent notes (unchanged from PR #4, LEGAL REVIEW)

H.264/HEVC software decode in FFmpeg carries patent-pool exposure; the engine prefers D3D11VA/DXVA2 decode where the
GPU provides it. AAC decode likewise. VP8/VP9/AV1/Opus are royalty-free. Owner/counsel decision before release.
