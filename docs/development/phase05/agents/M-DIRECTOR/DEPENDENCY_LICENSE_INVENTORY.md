# M-DIRECTOR — dependency and licence inventory

Exact identities come from the accepted PR #6 lock (`spikes/director_3d/cmake/D3Deps.cmake`, workflow env @ 1f7250bf)
and are re-pinned in `engines/director/cmake/DirectorDeps.cmake` / `.github/workflows/phase05-director.yml`. No upstream
was updated. Release licence compatibility, SBOM and legal approval remain owner gates (G11, TB-008, TB-023).

## Runtime closure per package
| Package (install boundary) | Ships | Compiled-in / bundled third party | Licence obligations |
|---|---|---|---|
| `bb.director` 0.5.0 (native, `director-engine`) | `bb_director.dll`, notices | cgltf 85cd62382dfea638278962690cf515023f33ed00 (MIT), stb_image + stb_image_write 6b5799bae8a1fe3792691ef4b72ae26434c3e799 (MIT / public domain), static libgcc + winpthreads (MinGW-w64 UCRT64, `tools/ci/msys2-ucrt64.lock`) | MIT notices (THIRD_PARTY_NOTICES.txt); GCC runtime exception; winpthreads notice |
| `bb.director.gpu.r3d` 0.5.0 (native, `runtime`, optional) | `bb3d_gpu_r3d.dll`, R3D + raylib licences | R3D v0.11.0 `86303391c92e32418181a8133848a15ba02f060d` (zlib), raylib `c1ab645ca298a2801097931d1079b10ff7eb9df8` (zlib, incl. rglfw/GLFW zlib), local patch `r3d_v0.11.0_no_assimp.patch` (Assimp disabled) | zlib: keep notices, mark altered source (patch recorded) |
| `bb.materials.core` 1.0.0 (asset) | 16 materials, detail/ORM/normal JPEGs (1.10 MB) | CC0-1.0 textures, per-file source in `PROVENANCE.json` | none (CC0); provenance retained |
| `bb.assets.interior` 1.0.0 (asset, depends `bb.materials.core@1.0.0`) | 12 GLB models + albedo JPEGs (2.62 MB) | CC0-1.0 Poly Haven models, per-asset source URLs, authors and source-file MD5s in `ASSETS.json` | none (CC0); provenance retained |

System DLLs only (CI-checked with `ldd`): KERNEL32, msvcrt/UCRT api-sets, USER32/GDI32/OPENGL32 (GPU backend only).
No FFmpeg, no CUI, no fonts and no network library in the engine. Core size impact: zero (engine not in Core).

## Build-time / CI-only (never shipped)
| Item | Identity | Use |
|---|---|---|
| Mesa llvmpipe (mesa-dist-win 26.3.1 mingw) | SHA-256 `c7d8c39f43a248a06debb5523d39facb58d0e029e0334ed49bfd23273e4809cf` | functional GPU-backend run in CI only |
| MSYS2 UCRT64 toolchain | `tools/ci/msys2-ucrt64.lock` (every package SHA-256) | build |
| Contract toolchain (jsonschema 4.23.0 …) | `tools/contracts/requirements.txt` (hash-pinned) | output validation |
| Test Ed25519 (pure Python, `tools/director/ed25519_test.py`) | RFC 8032 vector checked in CI | TEST signatures only (`test-director-ci`) |

## Not in the default runtime (F10)
Forma 20fd619 (GPL-3.0-or-later; optional dev-time geometry tooling, not transferred), Jolteon b8679b9 and BoneDry
ce5cff7 (not transferred), Assimp (disabled), any competing renderer. Owner photographs and location reference images
from PR #6 are not transferred.
