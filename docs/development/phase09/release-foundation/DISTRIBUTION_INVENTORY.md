# Core vs optional module inventory (PH09-REL-I01)

Machine-readable source of truth: [`packaging/release/distribution-inventory.v1.json`](../../../../packaging/release/distribution-inventory.v1.json),
enforced by `tools/release/bbrel.py check-core` in `phase09-release.yml` (the gate also runs a negative self-test that
must fail on injected `avcodec-61.dll`, `models/shenava-rizeh-v1.5.tzf`, `r3d.dll`, `silero_vad.onnx`).

## Core distribution (installed by blueberry-setup)

| File | Contents |
|---|---|
| `blueberry.exe` | native host, CUI shell (FA/EN; Vazirmatn, Inter, Hugeicons embedded), storage (SQLite), package registry + trust verifier, update client, Job Center, Agent/Discovery/Instagram clients (remote-gated). Static; system DLLs only (import gate). |
| `blueberry-launcher.exe` | Core versioned-activation launcher |
| `BUILD_CONFIG.txt` | build configuration + release version + build id |
| `licenses/*` | THIRD_PARTY_NOTICES.md + licence texts |
| `blueberry-setup.exe` (bundle root, copied to the install folder) | installer/uninstaller/recovery |

## Optional downloadable modules (never in the core bundle)

| Module / package | D01 group | In-repo source | Trigger |
|---|---|---|---|
| `module.media` 1.1.1 (minimal shared FFmpeg) | Media runtime | `engines/media` | user opens a media feature |
| `module.asr` 1.1.0 (tinyasr, GPL-3.0-or-later) + models `bb.asr.fa.shenava-rizeh-v1.5` (default), `bb.asr.fa.tinyasr-en-fa`, `bb.asr.fa.shenava-rizeh-v1.6` | Persian transcription | `engines/asr` | explicit install when transcribing |
| `bb.subtitle` 1.1.0 + `font.base`, `bb.tpl.core` | Subtitle renderer | `engines/subtitle` | user opens Studio |
| `bb.semantic.runtime.tract` + semantic model | Semantic enhancement (opt-in; Rules default) | `engines/semantic` | user opts in |
| Director CPU + `bb.materials.core`, `bb.assets.interior` | Director | `engines/director` | 3D scene editing |
| Director R3D GPU backend | Director GPU (optional) | `engines/director/gpu` | explicit opt-in |
| language/resource packs, extra templates/fonts | Language/resource packs | package catalogue | user installs |

Publication, signing and redistribution rights of every optional module remain open (G11); this inventory does not
change any module's status.
