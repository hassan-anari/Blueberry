# Distribution notice materials (DRAFT, PH09-PKG-I01/I02)

Texts gathered to close notice gaps **without changing any accepted package bytes**: they ship, after owner approval,
beside the packages (installer `licenses/` folder or the archive), never inside an existing package. No redistribution
right is claimed by their presence. Each text was fetched on 2026-12-12 from the exact pinned upstream revision.

## module.asr 1.1.0: statically linked Rust crates (closes evidence gap E-1)
`module.asr-1.1.0/crates/` holds the licence files of every crate compiled into `bb_asr.dll` (normal dependency graph of
`engines/asr/Cargo.lock` @ 3ed2ee57, per H-ASR §1; build-only and proc-macro crates excluded). Each `.crate` came from
static.crates.io, and its SHA-256 matched the `Cargo.lock` checksum (19/19). `rust-std-1.100.1/` holds the Rust
standard library texts (`LICENSE-MIT`, `LICENSE-APACHE`, `COPYRIGHT`) from rust-lang/rust tag 1.100.1.
tinyasr (GPL-3.0-or-later) and the GPL text already ship in the package.

| Crate | Version | Licence (Cargo.toml) | .crate SHA-256 | Files |
|---|---|---|---|---|
| adler2 | 2.0.1 | 0BSD OR MIT OR Apache-2.0 | `320119579fcad9c2…` (= Cargo.lock) | LICENSE-0BSD, LICENSE-APACHE, LICENSE-MIT |
| block-buffer | 0.10.4 | MIT OR Apache-2.0 | `3078c7629b62d3f0…` (= Cargo.lock) | LICENSE-APACHE, LICENSE-MIT |
| cfg-if | 1.0.5 | MIT OR Apache-2.0 | `4e7648175b45a9a4…` (= Cargo.lock) | LICENSE-APACHE, LICENSE-MIT |
| cpufeatures | 0.2.17 | MIT OR Apache-2.0 | `59ed5838eebb26a2…` (= Cargo.lock) | LICENSE-APACHE, LICENSE-MIT |
| crc32fast | 1.5.6 | MIT OR Apache-2.0 | `fd9ae8fcb3ea71b0…` (= Cargo.lock) | LICENSE-APACHE, LICENSE-MIT |
| crypto-common | 0.1.7 | MIT OR Apache-2.0 | `78c8292055d1c1df…` (= Cargo.lock) | LICENSE-APACHE, LICENSE-MIT |
| digest | 0.10.7 | MIT OR Apache-2.0 | `9ed9a281f7bc9b75…` (= Cargo.lock) | LICENSE-APACHE, LICENSE-MIT |
| flate2 | 1.1.5 | MIT OR Apache-2.0 | `bfe33edd8e85a12a…` (= Cargo.lock) | LICENSE-APACHE, LICENSE-MIT |
| generic-array | 0.14.7 | MIT | `85649ca51fd72272…` (= Cargo.lock) | LICENSE |
| itoa | 1.0.19 | MIT OR Apache-2.0 | `3bd1574e617a9a6c…` (= Cargo.lock) | LICENSE-APACHE, LICENSE-MIT |
| libc | 0.2.191 | MIT OR Apache-2.0 | `65cd87c9a6d60536…` (= Cargo.lock) | LICENSE-APACHE, LICENSE-MIT |
| memchr | 2.8.4 | Unlicense OR MIT | `4566d79b1fa17cb1…` (= Cargo.lock) | COPYING, LICENSE-MIT, UNLICENSE |
| miniz_oxide | 0.8.9 | MIT OR Zlib OR Apache-2.0 | `1fa76a2c86f704bd…` (= Cargo.lock) | LICENSE, LICENSE-APACHE.md, LICENSE-MIT.md, LICENSE-ZLIB.md |
| ryu | 1.0.23 | Apache-2.0 OR BSL-1.0 | `9774ba4a74de5f7b…` (= Cargo.lock) | LICENSE-APACHE, LICENSE-BOOST |
| serde_core | 1.0.230 | MIT OR Apache-2.0 | `10d1b8f4d9b0d838…` (= Cargo.lock) | LICENSE-APACHE, LICENSE-MIT |
| serde_json | 1.0.145 | MIT OR Apache-2.0 | `402a6f66d8c70911…` (= Cargo.lock) | LICENSE-APACHE, LICENSE-MIT |
| sha2 | 0.10.9 | MIT OR Apache-2.0 | `a7507d819769d01a…` (= Cargo.lock) | LICENSE-APACHE, LICENSE-MIT |
| simd-adler32 | 0.3.10 | MIT | `3a219298ac11a56e…` (= Cargo.lock) | LICENSE.md |
| typenum | 1.20.1 | MIT OR Apache-2.0 | `b6f5e870be6c3b37…` (= Cargo.lock) | LICENSE, LICENSE-APACHE, LICENSE-MIT |

## Other captured texts
| File | SHA-256 |
|---|---|
| `CORRESPONDING_SOURCE.md` | `bbfabad71c7fa2e5…` |
| `NOTICE-SUPPLEMENT-DRAFT.txt` | `a01c74655aeeaa06…` |
| `WRITTEN-OFFER-GPL3-module.asr-DRAFT.txt` | `cdf94831bafb7470…` |
| `WRITTEN-OFFER-LGPL-runtime.ffmpeg-min-DRAFT.txt` | `aeeffe402a821754…` |
| `bb.director.gpu.r3d-0.7.0/r3d-external-tinycthread-header-licence.txt` | `9a23a2c597133126…` |
| `bb.director.gpu.r3d-0.7.0/r3d-external-uthash-LICENSE` | `3fbbead84dff6db0…` |
| `bb.director.gpu.r3d-0.7.0/raylib-external-glfw-LICENSE.md` | `149704059b5d0bf5…` |
| `models/ShenavaSanj-v1.0-c1f2c771-LICENSE` | `cfc7749b96f63bd3…` |
| `module.asr-1.1.0/CRATES.json` | `363533b64667cd00…` |
| `onnxruntime-1.32.0-fab30a46/LICENSE` | `2f07c72751aed997…` |
| `onnxruntime-1.32.0-fab30a46/ThirdPartyNotices.txt` | `d8696258afcf9df7…` |
| `rust-std-1.100.1/COPYRIGHT` | `172020dbfd5b53a2…` |
| `rust-std-1.100.1/LICENSE-APACHE` | `62c7a1e35f564068…` |
| `rust-std-1.100.1/LICENSE-MIT` | `b71bd43a069ca064…` |

- `onnxruntime-1.32.0-fab30a46/`: ORT `LICENSE` + `ThirdPartyNotices.txt` at the exact source commit of the lost static build. For any **new** runtime payload (E-2; SEMANTIC_FP32_REBUILD_PLAN.md E.5). It does not change the lost identities.
- `bb.director.gpu.r3d-0.7.0/`: GLFW (raylib `src/external/glfw`, zlib), uthash (BSD) and tinycthread (zlib) texts from R3D v0.11.0 `86303391` / raylib `c1ab645c`. This is a **candidate** set for E-4: raylib's audio module is OFF (`SUPPORT_MODULE_RAUDIO OFF`), so miniaudio/dr_*/stb_vorbis/jar_*/qoa are excluded, but which of the remaining header-only externals are compiled in (cgltf MIT, par_shapes MIT, tinyobj MIT, vox_loader MIT, qoi MIT, m3d MIT/PD, sdefl/sinfl MIT/Unlicense, stb_* MIT/PD, rprand/rl_gputex zlib) is not confirmed. E-4 stays PARTIAL.
- `models/ShenavaSanj-v1.0-c1f2c771-LICENSE`: Apache-2.0 text at the pinned model revision (text only, no weights). Training-data rights stay open (#105 C1).
- `NOTICE-SUPPLEMENT-DRAFT.txt`, `WRITTEN-OFFER-*-DRAFT.txt`, `CORRESPONDING_SOURCE.md`: from PH09-PKG-I01. Placeholders are owner decisions.
