# PH09-PKG-I01 — B. Distribution and licensing obligations by package

Engineering inventory, **not legal advice and not a release approval**. It consolidates the verified inventories
(M-DIRECTOR, G-MEDIA, H-ASR, I-SUBTITLE, J-SEMANTIC) with what the preserved package bytes actually contain
(inspected 2026-12-12: file lists, notice texts, PE import tables). Each row separates **technical evidence** (what the
bytes and pins show) from **open legal/owner decisions**. Where evidence is incomplete, no redistribution right is claimed.

Global gates that apply to every row: first-party licence (PH02-DEC-007, open), production signing / trust roots (#80
R-1, PH02-DEC-009), G11 rights (PARTIAL), G13 hosting (BLOCKED), complete SBOM (DEPENDENCY_REGISTER).

## B.1 Per-package obligations

### `bb.director` 0.8.2 (native)
- Technical evidence: `bb_director.dll` imports only `KERNEL32` + UCRT api-sets. Static third party: cgltf `85cd6238…` (MIT), stb_image/stb_image_write `6b5799ba…` (MIT alternative used), MinGW libgcc (GCC Runtime Library Exception) and winpthreads (string scan of the DLL shows winpthreads symbols). Package ships `licenses/THIRD_PARTY_NOTICES.txt` (cgltf MIT text, stb) and `licenses/DEPENDENCY_LICENSE_INVENTORY.md`.
- Obligations: MIT notices (present). winpthreads MIT-style notice must be reproduced — **text not in the package** (named only). GCC exception: no notice obligation.
- Gap / decision: (1) the signed manifest declares `"license": "MIT"` for first-party Blueberry code although the project licence is undecided (PH02-DEC-007) — owner must confirm or a new version must carry the decided licence; (2) winpthreads text to be supplied at distribution level (draft supplement prepared, `packaging/distribution/notices/NOTICE-SUPPLEMENT-DRAFT.txt`) or in a future version.

### `bb.director.gpu.r3d` 0.7.0 (native, optional)
- Technical evidence: `bb3d_gpu_r3d.dll` imports GDI32/OPENGL32/SHELL32/USER32/WINMM/KERNEL32 + UCRT api-sets. Static: R3D v0.11.0 `86303391…` (zlib) with local patch `engines/director/gpu/r3d/patches/r3d_v0.11.0_no_assimp.patch`, raylib `c1ab645c…` (zlib, incl. rglfw/GLFW zlib); winpthreads symbols present (string scan). Package ships `R3D-LICENSE.txt`, `raylib-LICENSE.txt`, and the Director `THIRD_PARTY_NOTICES.txt`.
- Obligations: zlib — keep notices (present); altered source must be marked (patch recorded; applies to source redistribution). winpthreads notice — **missing** (as above).
- Missing evidence: raylib vendors further libraries under `src/external` (the set compiled into this configuration is not inventoried). No claim is made for them until the compiled set is listed.

### `bb.materials.core` 1.0.1, `bb.assets.interior` 1.0.1 (assets)
- Evidence: CC0-1.0 Poly Haven textures/models; per-file provenance in `PROVENANCE.json` / `ASSETS.json` inside the packages.
- Obligations: none (CC0). Distribution waits only on package signing.

### `runtime.ffmpeg-min` 8.1.4-bb.4 (native, LGPL)
- Evidence: six FFmpeg DLLs built from FFmpeg n8.1.4 `b591b1fc…` with no `--enable-gpl/version3/nonfree` (CI-gated, `licenses/CONFIGURE_FLAGS.txt`); statically inside: zlib (Zlib), FreeType (FTL), **FriBidi (LGPL-2.1-or-later)**, HarfBuzz (MIT), libass (ISC), dav1d (BSD-2), libvpl (MIT), nv-codec-headers and AMF headers (MIT); libstdc++/libgcc (GCC exception) and winpthreads. Package ships all licence texts incl. `licenses/toolchain/` and `NOTICE.txt` / `SOURCES.txt`.
- Obligations (LGPL-2.1 §6): DLLs separate and replaceable (yes: separate package, `module.media` links dynamically); licence text (present); **complete corresponding source of the library as distributed** — FFmpeg plus every statically included library at the pinned commits **and** the build script/flags (`engines/media/ffmpeg/build_ffmpeg.sh` @ `63c67513`, `reissue_media.py` @ `cc34052a`), delivered either with the binary or by a written offer valid ≥ 3 years. Today only upstream pins are referenced; no source archive or written offer exists. Drafts prepared: `notices/WRITTEN-OFFER-LGPL-runtime.ffmpeg-min-DRAFT.txt`, `notices/CORRESPONDING_SOURCE.md`.
- Decisions: written offer vs. shipping source (and who hosts it, DUR-3 #98); codec patent review (H.264/HEVC/AAC decode; H.264 hardware encode interfaces) — counsel.

### `module.media` 1.1.1 (native)
- Evidence: `bb_media.dll` (first-party) imports the FFmpeg DLLs dynamically and UCRT; `-static-libgcc`. Ships GPL-3.0 + GCC exception texts and `NOTICE.txt`.
- Obligations: none beyond the GCC exception texts (present). Licence: `LicenseRef-Blueberry-pending` → owner.

### `module.asr` 1.1.0 (native, GPL-3.0-or-later)
- Evidence: `bb_asr.dll` is a Rust `cdylib` built with **MSVC linker 14.52 and static CRT**: its import table contains only `KERNEL32`, `ntdll`, `bcryptprimitives`, `api-ms-win-core-synch` — no UCRT/vcruntime DLL, i.e. the MSVC CRT (libcmt/libvcruntime/libucrt) is statically linked. Statically links tinyasr `70dc7786…` (GPL-3.0-or-later, unmodified) and the permissive crates in H-ASR §1. Ships `LICENSE-GPL-3.0.txt` and `NOTICE.txt`.
- Obligations (GPL-3.0 §4–6): licence text (present); **Corresponding Source** = Blueberry `engines/asr` at `3ed2ee57` + `Cargo.lock` + tinyasr `70dc7786` + the source of every statically linked crate at its locked version + build scripts; delivered with the binary or by written offer (§6(b)). No source archive or offer exists today (draft offer + vendoring procedure prepared). Permissive crate notices: `NOTICE.txt` names the crates but **the MIT/Apache-2.0 texts with copyright lines are not in the package** — missing evidence (needs a generated per-crate licence bundle).
- Legal decisions (not technical): (1) the GPL boundary — a non-GPL Core loading a GPL module through the module ABI (G11 / PR #7 L-01); (2) **static MSVC CRT inside a GPL-3.0 binary** — whether the MSVC runtime qualifies under the GPL-3.0 System Library exception and the Visual Studio redistribution terms — this is the same question as #105 C2 and was not previously recorded for `module.asr`; (3) project licence compatibility (GPL-compatible application licence, DEPENDENCY_REGISTER).

### ASR model packages (`bb.asr.fa.*`, weights)
- Evidence: weights fetched from pinned upstream revisions only; never committed/uploaded. Declared: GPL-3.0-or-later per model card (Shenava; earlier card revisions CC-BY-NC-4.0), tinyasr en-fa GPL-3.0-or-later (repo) trained primarily on YODAS v3 (CC BY 3.0); `silero_vad.onnx` MIT.
- **No redistribution right is claimed.** Open: training-data rights (Telegram audiobooks, Tarjoman, NasleMana, Ganjoor) unverified; CC-BY-NC history; "preferred form for modification" for GPL weights; YODAS CC BY attribution. Owner/counsel (G11, PR #7 L-01).

### `bb.subtitle` 1.1.0 (native, includes Rules)
- Evidence: `bb_subtitle.dll` imports KERNEL32 + UCRT only; statically links FreeType (FTL), HarfBuzz (MIT), **GNU FriBidi 1.0.16 (LGPL-2.1-or-later)**, zlib, cJSON (MIT), libgcc/libstdc++/winpthreads (per I-SUBTITLE §1; a string scan of the DLL is inconclusive for winpthreads — confirm by link map, E-3). Ships FTL, HarfBuzz, FriBidi LGPL, zlib, libass, cJSON texts + `THIRD_PARTY_NOTICES.txt` + `SOURCES.txt`; the notice itself states production redistribution is not approved.
- Obligations: LGPL-2.1 §6 for statically linked FriBidi — recipients must be able to relink → not met by this build (RS-5 options A/B/C). winpthreads text not included.
- Decision: RS-5 (owner). Note: the accepted 1.1.0 bytes can never satisfy option A or C; any compliant route is a **new version**. Option B (relinkable objects) would have to be produced from the exact 1.1.0 build, which cannot be reproduced (RS-2) — so for 1.1.0 bytes only an archive (RS-1) is possible, not compliant redistribution.

### `font.base` 1.0.0 (data)
- Evidence: Vazirmatn 33.003, Inter 4.1, Noto Emoji (variable); OFL texts shipped per family.
- Obligations: OFL-1.1 — keep copyright + licence with the fonts (present); no sale of the fonts by themselves; Reserved Font Names only for unmodified fonts (fonts are unmodified per `deps/FONTS.lock`). No open technical gap; package distribution waits on signing.

### `bb.tpl.core` 1.0.0 (data)
- First-party declarative templates; `LicenseRef-Blueberry-pending` → owner.

### Semantic FP32 components (conditional, #105) — **all binary identities unavailable (A.3)**
- ONNX Runtime 1.32.0 (MIT) built from source `fab30a46…` with deps.txt `55d7f2e1…`: obligation = MIT notice **plus ORT's ThirdPartyNotices** for every library compiled into the static build (protobuf, abseil, onnx, flatbuffers, Eigen, etc. per deps.txt). The payload archive `84a0486d…` carried only `bin/` DLLs — **no notices** (#105 C3). The official-ORT TB-016 bundle tooling (`make_runtime_bundle.py`) does copy `LICENSE` + `ThirdPartyNotices.txt`; the static route has no equivalent yet.
- Static MSVC runtime inside `bb_onnxruntime_mt.dll`: redistribution terms undecided (#105 C2).
- Plugin `bbss_ort.dll`: first-party, MinGW runtime (GCC exception + winpthreads notice).
- Model weights ShenavaSanj-v1.0 @ `c1f2c771`: upstream LICENSE Apache-2.0 (pinned, SHA-256 verified in CI); training-data rights unverified; redistribution **not authorized** (#105 C1, G11). Tokenizer/vocab notices (#105 C3) — upstream attribution text not yet captured.

## B.2 Prepared materials (DRAFT, owner/counsel review required; nothing is published)
- `packaging/distribution/notices/CORRESPONDING_SOURCE.md` — exact corresponding-source manifest (repositories, tags, full commits, build scripts and the deterministic archive commands) for `runtime.ffmpeg-min` 8.1.4-bb.4 (incl. FriBidi) and `module.asr` 1.1.0 (incl. tinyasr + crate vendoring), and the FriBidi source for `bb.subtitle`.
- `packaging/distribution/notices/WRITTEN-OFFER-LGPL-runtime.ffmpeg-min-DRAFT.txt` — LGPL-2.1 §6(c) written-offer text.
- `packaging/distribution/notices/WRITTEN-OFFER-GPL3-module.asr-DRAFT.txt` — GPL-3.0 §6(b) written-offer text.
- `packaging/distribution/notices/NOTICE-SUPPLEMENT-DRAFT.txt` — distribution-level supplement covering the notice gaps found in immutable packages (winpthreads for Director/GPU/Subtitle), with the verbatim winpthreads text already vendored in `engines/media/packaging/licenses/` (SHA-256 `63263614…a1b177`).
- Placeholders (`<OWNER LEGAL ENTITY>`, `<POSTAL ADDRESS>`, `<SOURCE LOCATION>`) are deliberately unfilled: they are owner decisions.

Not prepared (evidence incomplete): per-crate MIT/Apache notice bundle for `module.asr`; ORT ThirdPartyNotices for the static build; raylib `src/external` notices; ASR/ShenavaSanj model-card attribution text.
