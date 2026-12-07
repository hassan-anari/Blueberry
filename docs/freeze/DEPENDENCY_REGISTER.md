# Dependency and source register

Selected families below are frozen; exact production lock is created during Phase 02 from reviewed pinned source. A source revision is not a distributable dependency BOM. Do not update upstream opportunistically. Record URL/tag/full commit/hash/build flags/license/transitive DLL closure for every shipped binary, font, model and asset; source and notices where required. No weights or private signing keys committed.

| Layer | Baseline / verified pin | Source of truth |
|---|---|---|
| Build | C99, CMake, MinGW-w64 UCRT Windows x64; CI toolchain pinned per spike | PR #4/#9 CMake, workflow, lockfiles |
| CUI | Foundation CUI 0b8113f; BB-CUI-001 RTL multiline, BB-CUI-002 image redraw | PR #4/#9; unify patch hashes before release |
| Fonts/icons | Vazirmatn 33.003, Inter 4.1 (400/500/600/700), lucide-static 1.69.0 / 91a1359b recorded | PR #4 design/packaging |
| Media | FFmpeg n8.1.4 minimal LGPL build, libass 0.17.4; zlib, FreeType, FriBidi, HarfBuzz, dav1d, nv-codec-headers, AMF, libvpl | [PR #4 deps.lock](https://github.com/hassan-anari/Blueberry/blob/0aa0039e59cdadd04ce89f8f8b50afe2a0cb2f7a/spikes/native_media/ffmpeg/deps.lock); shared six DLLs |
| DB/JSON/archive/signature | SQLite 3.54.1 WAL, cJSON 1.7.18, miniz 3.0.2, Monocypher 4.0.2 | PR #9 tested host; OpenSSL 4.1.0 interop dev evidence, not mandatory runtime |
| ASR runtime | tinyasr 70dc7786290e6481693242ab9f296b6e446576e1 | PR #7; Rust plugin C API; GPL-3.0-or-later |
| ASR model | Shenava v1.5 1ffa079afe0f093ce9074f1a5cebf8b7101d9813; v1.6 ba40e475ebb59484ef5ffbfdd7cb030848525e34 | PR #7 catalog; en-fa fallback; weight licenses/provenance open |
| Semantic | ShenavaSanj c1f2c771b50e3febf38c095d2c2093063128e195; Tract INT8 provisional | PR #8 source, model/ONNX evidence; ORT not evaluated |
| Director | Native C99 renderer, cgltf GLB import; R3D v0.11.0 86303391c92e32418181a8133848a15ba02f060d, raylib c1ab645ca298a2801097931d1079b10ff7eb9df8 | PR #6; optional GPU GL3.3+cube map array; actual interactive defect open |
| Director dev tools | Forma 20fd619, Jolteon b8679b9, BoneDry ce5cff7 | PR #6 pinned upstream evidence; not bundled by default |
| Director data | bb.materials.core@1.0.0, bb.assets.interior@1.0.0 | PR #6 manifests/hashes; 16 materials/12 models CC0 recorded |
| Templates | Native compositor + declarative package schema, central factory | PR #8; integrate with common package manager |
| Backend | FastAPI/Postgres/SQLAlchemy/Alembic/durable queue/S3/Nginx/TLS/Compose candidate | historical architecture; versions/provider not selected, confirm in Phase 02 |
| Meta | Instagram Login Graph API v25.0 feasibility pin | PR #2 dated official docs; revalidate version/permissions before implementation |
| AI/cloud | Adapter contract only | PR #3; no selected live provider |

Full pins for supporting/transitive dependencies not duplicated here unless verified from reports; review exact lockfiles and package manifests at the PR heads in EVIDENCE_AND_GATES.md. Remaining release requirements: complete SBOM, font/asset notices, GPL-compatible application license and obligations, commercial model rights (including upstream training data uncertainty), codec patent review, signing and revocation. No redistribution rights inferred from open-source intent. Avoid including dev-only alignment models, comparison engines, Mesa CI DLLs, QA executables or duplicate FFmpeg in end-user bundles.
