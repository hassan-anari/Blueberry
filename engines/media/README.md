# engines/media — Blueberry Media Engine (`media@1`)

Optional native module `bb_media.dll` (module ABI 1, core API 1) implementing `bbf_media_v1` from
`contracts/v1/native/bbf_interop_v1.h` over the shared minimal LGPL FFmpeg runtime (`runtime.ffmpeg-min`).
Owner: G-MEDIA. Design, boundaries and integration obligations: `docs/development/phase06/agents/G-MEDIA/`.

| Path | Content |
|---|---|
| `src/` | module sources (descriptor/lifecycle, probe, reader, FFmpeg plumbing) |
| `ffmpeg/` | pinned minimal FFmpeg build (PR #4, byte-identical) |
| `harness/` | engineering host + regression suite + bench/soak/hwdiag (`bbmedia_harness.exe`) |
| `tests/` | fixture generator, contract validation, evidence summary, real package-manager import test |
| `packaging/` | package builder (test-signed), engine manifest, owner bundle scripts |
| `scripts/dll_closure.py` | DLL closure gate (PR #4) |

Build (MSYS2 UCRT64): `bash engines/media/ffmpeg/build_ffmpeg.sh ffmpeg-min` then
`cmake -S engines/media -B build-media -G Ninja -DCMAKE_BUILD_TYPE=Release -DBB_FFMPEG_DIR=$PWD/ffmpeg-min && cmake --build build-media`.
CI: `.github/workflows/phase06-media.yml`.
