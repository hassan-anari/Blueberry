# H-ASR — dependency and licence inventory (PH06-H01)

Scope: everything compiled into, packaged with, or used to test the optional `asr@1` engine (`engines/asr/`). Nothing
here is part of the Core distribution. Engine activation in the product stays disabled (N-12 / CR-002).

## 1. Shipped in the optional engine package `module.asr` 1.0.1 (class native; accepted 1.0.0 had the same dependency set)

`bb_asr.dll` is one Rust `cdylib` (x86_64-pc-windows-msvc, static CRT, exports only `bbf_module_entry`). Its full
statically linked closure (`cargo tree -e normal`, `Cargo.lock` committed, built with `--locked`):

| Component | Version / revision | Licence | Role | Obligation |
|---|---|---|---|---|
| bb_asr (this module) | 1.0.1 | GPL-3.0-or-later (forced by tinyasr) | asr@1 module | full corresponding source: this repository at the build SHA |
| tinyasr | `70dc7786290e6481693242ab9f296b6e446576e1` (lib 9), used **unmodified**, sparse source fetch verified by commit | GPL-3.0-or-later | inference runtime (Zipformer2 RNN-T, Silero VAD, fbank) | GPL-3.0 §4–6: licence text + source offer with every binary; no further restrictions |
| serde_json | =1.0.145 | MIT OR Apache-2.0 | JSON | notice |
| serde_core | 1.0.230 | MIT OR Apache-2.0 | (serde_json dep) | notice |
| itoa / ryu | 1.0.19 / 1.0.23 | MIT OR Apache-2.0 / Apache-2.0 OR BSL-1.0 | number formatting | notice |
| memchr | 2.8.4 | Unlicense OR MIT | (serde_json) | notice |
| flate2 (rust_backend) | =1.1.5 | MIT OR Apache-2.0 | gzip of the en-fa pack files | notice |
| miniz_oxide | 0.8.9 | MIT OR Zlib OR Apache-2.0 | (flate2) | notice |
| adler2 / crc32fast / simd-adler32 | 2.0.1 / 1.5.6 / 0.3.10 | 0BSD OR MIT OR Apache-2.0 / MIT OR Apache-2.0 / MIT | checksums | notice |
| sha2, digest, block-buffer, crypto-common, cpufeatures, generic-array, typenum, cfg-if, libc | 0.10.9, 0.10.7, 0.10.4, 0.1.7, 0.2.17, 0.14.7, 1.20.1, 1.0.5, 0.2.191 | MIT OR Apache-2.0 (generic-array: MIT) | SHA-256 of model files | notice |
| version_check | 0.9.5 | MIT/Apache-2.0 | build-time only (generic-array build script) | none in the binary |
| Rust std (MSVC target, static CRT) | rustc 1.100.1 | MIT OR Apache-2.0 | runtime | notice |

`serde`, `serde_derive`, `syn`, `proc-macro2`, `quote`, `unicode-ident` appear in `Cargo.lock` but are not compiled
(no enabled feature pulls them; absent from `cargo tree -e normal`).

All permissive licences above are GPL-3.0-compatible. **Combined work licence: GPL-3.0-or-later.** The package carries
`NOTICE-module.txt` (packaging/) and must carry the GPL-3.0 text and the permissive notices before any distribution
outside CI; the CI test artifact is a private, short-lived review artifact, not a distribution.

GPL consequence for the product (to be decided by the owner, not by H-ASR): the engine is a separately packaged
optional module loaded through the module ABI; Core stays non-GPL as long as Core does not include or statically link
it. Whether dynamic loading of a GPL module by a non-GPL host is acceptable is a legal decision recorded as open
(G11 / PR #7 L-01); this phase only keeps the boundary clean (separate package, separate signing class, no Core
symbols linked into the module and no module code linked into Core).

## 2. Model packages (class model, data only, separate from the engine and from Core)

Identities and hashes from `engines/asr/packaging/models.lock.json` (resolved from the accepted PR #7 catalogue
`spikes/persian_asr/packs/catalog.json` @ `03a02128`); every file is verified by size and SHA-256 at fetch, again by
the package manager (signed inventory) and again by the engine before load.

| Package | Role | Upstream revision | Weights licence (declared) | Training data | Status |
|---|---|---|---|---|---|
| bb.asr.fa.shenava-rizeh-v1.5 1.5.0 | default | HF Reza2kn/Shenava-Rizeh-v1.5 @ `1ffa079a` | GPL-3.0-or-later per model card (earlier card revisions CC-BY-NC-4.0) | ~149 h teacher-labelled Persian (audiobooks, Tarjoman, NasleMana); rights **unverified** | test use only; redistribution NOT authorised |
| bb.asr.fa.tinyasr-en-fa 2026.12.5 | fallback | dkaraush/tinyasr @ `70dc778` (`models/`) | GPL-3.0-or-later (upstream repository) | YODAS v3 (CC BY 3.0) primarily | test use only; redistribution NOT authorised |
| bb.asr.fa.shenava-rizeh-v1.6 1.6.0 | optional | HF Reza2kn/Shenava-Rizeh-v1.6 @ `ba40e475` | GPL-3.0-or-later per model card | as v1.5 + Ganjoor recitations; rights **unverified** | test use only; redistribution NOT authorised |
| silero_vad.onnx (inside each pack) | VAD | same revisions as the pack | MIT (Silero VAD upstream) | — | test use only |

Obligations / restrictions:

* Weights are **never committed**, never included in the Core distribution, never uploaded as CI artifacts (the
  workflow fails if a `.tzf`/`.onnx` file reaches the test artifact) and never published. CI fetches them from the
  pinned upstream URLs for the run only (cache scoped to the run's repository).
* If weights are ever distributed: GPL-3.0 text + source/"preferred form" question for weights, model-card attribution,
  CC BY 3.0 attribution for YODAS-derived weights, and resolution of the CC-BY-NC history of the Shenava card. Open
  item for G11 owner approval (PR #7 L-01). No model is auto-downloaded at startup; installation is an explicit user
  action through the package manager (F11).

## 3. Test-only (never shipped)

| Item | Licence | Use |
|---|---|---|
| `engines/asr/harness` (C test host) | project | selftest / bench / one |
| `engines/asr/tests/check_outputs.py`, `pkgprobe/` | project | contract validation; real package-manager probe (links the repository's `bb_packages_testtrust`, test keys only) |
| jsonschema 4.25.1, referencing 0.36.2 | MIT | contract validation in CI |
| PR #7 `prepare.py`, `bb_norm.py`, `score.py` (copied unmodified) | project | fixtures and scoring |
| `bench/rawtinyasr` (direct tinyasr call, GPL-3.0-or-later via tinyasr) | GPL-3.0-or-later | same-runner speed baseline, CI only |
| FLEURS fa_ir (google/fleurs @ `70bb2e84`) | CC BY 4.0 | rights-cleared test speech (selftest clip, fleurs_core, fleurs_long) |
| Common Voice fa test (aliyzd95/common_voice_26_0_fa @ `842a5820`) | CC0-1.0 | rights-cleared test speech (cv_test400) |
| numpy 2.3.5, pyarrow 22.0.0, FFmpeg (Ubuntu apt) | BSD-3 / Apache-2.0 / LGPL-GPL (distro build) | fixture preparation on Linux CI only |
| `packaging/ed25519_ref.py` + test keys `test-h-asr-native`, `test-h-asr-model` | project; keys derived from public seeds | test signing; refused by every production build (F-04) |
| MSYS2 UCRT64 toolchain (`tools/ci/msys2-ucrt64.lock`), Rust 1.100.1 | various | build only |

Fixtures and per-utterance outputs are not committed; references and scores are kept as CI evidence only.
