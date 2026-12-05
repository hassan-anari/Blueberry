# Language / model pack contract — Phase 01R-A proof of concept

Status: **proof of concept** (spike code in `spikes/persian_asr/src/bb_pack.c`, catalog `spikes/persian_asr/packs/catalog.json`,
generator `packs/make_catalog.py`). Not the production package manager. Aligns with the shared package architecture of
PR #5 @ f8d144a (`MODULAR_RUNTIME_AND_LANGUAGE_PACKS.md`): base application without weights, independently installable
engine-runtime packs, model/language packs and media packs.

## 1. Package kinds
| Kind | Prefix | Example | Contains |
|---|---|---|---|
| ASR model / language pack | `asr.<lang>.` | `asr.fa.shenava-rizeh-v1.5-tzf` | model weights + engine config for one engine |
| Engine-runtime pack | `engine.` | `engine.vosk-runtime-win64` | third-party native runtime the plugin `dlopen`s (libvosk) |
| Media pack | `media.` | `media.ffmpeg-lgpl-win64` | isolated FFmpeg worker executable (video → 16 kHz PCM) |

Engine *plugins* (`engines/bb_engine_<id>.dll`, a few hundred KB to ~25 MB) ship with the application; heavy third-party runtimes and all
weights are packs. Adding a language = publishing a catalog entry for an existing engine; no application rebuild.

## 2. Catalog entry / installed manifest (`bbpack.json`) fields
| Field | Meaning | Example |
|---|---|---|
| `package_id` | stable id, `[a-z0-9._-]` | `asr.fa.tinyasr-en-fa` |
| `version` | pack version incl. upstream revision | `2026.12.05-70dc778` |
| `language` | BCP-47 list (`engine_config.language`) | `fa` |
| `engine` | compatible engine plugin id | `tinyasr`, `tract-ctc`, `vosk`, `whisper.cpp` |
| `engine_abi` / `runtime_dependencies` | plugin ABI and other packs required | `engine:tinyasr abi 1`, `package:engine.vosk-runtime-win64 (Windows)` |
| `model_format`, `precision` | e.g. `TZF3`, `ONNX`, `ggml`; `int4`, `int8`, `q5_0` | |
| `files[]` | `name`, `url` (pinned upstream revision), `sha256`, `bytes`, optional `extract` | |
| `download_bytes`, `installed_bytes` | sizes before / after extraction | |
| `license`, `redistribution`, `source{repo,revision,training_data}` | provenance; recorded, not interpreted by code | |
| `kind` | `asr-model`, `engine-runtime`, `media` | |
| `compat` | platform / engine compatibility metadata (e.g. Windows-only runtime) | |
| `capabilities` | `full_file`, `streaming`, `segment_ts`, `word_ts` (`none`/`native`/`ctc_aggregated`/`token`), `confidence`, `punctuation`, `numbers` | |
| `engine_config` | opaque JSON handed to the engine plugin's `load` | file names, featurizer, chunking |

Unsupported capabilities are explicit (`false` / `none`), never omitted. The host also asks the loaded plugin for its own
capabilities (`bb_asr_caps`) and the lab shows the intersection.

## 3. Lifecycle (implemented and tested)
| Operation | CLI | Behaviour | Evidence |
|---|---|---|---|
| install | `bbasr packs install ID` | download each file to `packs/.downloads`, SHA-256 + size check, extract to `packs/.staging/ID`, write `bbpack.json`, atomic rename to `packs/ID` | synthetic `pack.*` tests; CI step "real pack download/verify/remove/offline import" (tinyasr en-fa from upstream) |
| verify | `packs verify ID` | re-hash every installed file against the manifest; reports modified/missing | `pack.verify_intact`, `pack.verify_detects_tamper` |
| import (offline) | `packs import ID FOLDER` | same checks against files the user already has; no network | CI pack lifecycle step |
| switch | lab model dropdown / `--pkg` | different package id → different model; engine plugin loaded lazily | lab, bench |
| unload | `bb_asr_model_unload` | frees model; unloads plugin library when last model of that engine is gone | synthetic `runtime.*` tests |
| remove | `packs remove ID` | deletes `packs/ID`; CI asserts no files left | CI |
| reject | | checksum mismatch, unknown id (tested); unsafe manifest file names are refused by `safe_name()` (code, not separately tested) | `pack.reject_checksum_mismatch`, `pack.reject_unknown_package` |
| offline inference | | CI blocks outbound traffic of `bbasr.exe` with a Windows firewall rule and transcribes | CI bench jobs "Offline inference check" |

## 4. One runtime, interchangeable model packs (validated)
The **tinyasr plugin loads original tinyasr en-fa, Shenava Rizeh v1.5 and v1.6 unchanged** (TZF / TZF3 containers, same
Zipformer2 transducer graph). Shenava's engine patch (vs tinyasr bcf0eb10) is not needed for inference at tinyasr 70dc778.
So the tinyasr family needs one runtime and three model packs. The tract-ctc plugin likewise runs Rizeh INT4/INT8/FP32 and
Pizeh INT4 from one plugin. A different architecture (Kaldi, Whisper) is a separate engine plugin — the cost of a
fallback engine is one more plugin DLL, not a different application.

## 5. Not implemented (production package manager, out of scope)
Signed catalogs, delta updates, mirrors, resumable downloads, per-user vs machine installs, dependency solver beyond one
level, UI for licence acceptance. Recorded in GATE_REGISTER.md.
