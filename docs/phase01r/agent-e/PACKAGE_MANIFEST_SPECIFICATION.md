# Common Package Manifest Specification — `blueberry.package/1`

Status: feasibility specification implemented by `src/core/bbf_pkg.c` / `bbf_archive.c` and produced by `scripts/make_fixtures.py`. One format for every optional resource; no second package format exists in the unified host.

## 1. Files of a package

| File | Purpose |
|---|---|
| `<id>-<version>.manifest.json` | the manifest below (UTF-8 JSON, keys sorted) |
| `<id>-<version>.manifest.json.sig` | `{"key_id":…, "alg":"ed25519", "sig":<128 hex>}` over the exact manifest bytes |
| `<id>-<version>.zip` **or** remote files | payload; its SHA-256 is inside the signed manifest |
| `catalog.json` + `.sig` | signed catalogue: `schema blueberry.catalog/1`, monotonically increasing `serial`, entries with `manifest` path + `manifest_sha256` |

Trust chain: trusted key → catalogue signature → manifest SHA-256 (catalogue) **and** manifest signature → payload SHA-256 → per-file SHA-256 inventory. Integrity never depends on the transport (see PACKAGE_LIFECYCLE_REPORT §network).

## 2. Manifest fields

| Field | Required | Meaning |
|---|---|---|
| `schema` | yes | `blueberry.package/1` |
| `id` | yes | reverse-dotted, `[a-z0-9.-]`, e.g. `module.media`, `asr.fa.shenava-rizeh-v1.5`, `template.fa.bold-pop` |
| `version` | yes | SemVer 2.0 (see §4) |
| `kind` | yes | `native_module`, `runtime`, `asr-runtime`, `media-component`, `director-engine`, `acceleration` → class **native**; `asr-model`, `semantic-model` → **model**; `3d-asset` → **asset**; `subtitle-template`, `font`, `emoji` → **data**; `placeholder` → **placeholder** |
| `class` | yes | derived from `kind`; the verifier recomputes it and refuses a mismatch |
| `title` | yes | `{ "en", "fa" }` |
| `platforms` | yes | `windows-x64`, `linux-x64`, `linux-arm64` or `any` (data/model/asset only; native must name its platform) |
| `locales` | yes | supported UI/content locales |
| `provides` / `requires` | yes | capability ids with major version (`media@1`, `runtime.ffmpeg@8`, `asr.model.fa@1`, `subtitle.static@1`) |
| `core_api` | yes | `{min,max}` compatible `BBF_CORE_API_VERSION` |
| `dependencies` | yes | `[{id, version-constraint}]` |
| `sizes` | yes | `download_bytes`, `installed_bytes` |
| `source` | yes | provenance: origin (repo/URL + exact revision), license |
| `files` | yes | installed inventory `[{path, sha256, bytes}]`; nothing else may exist after extraction |
| `payload` | yes | `{type:"zip", url, sha256, bytes}` / `{type:"files", files:[{path,url,sha256,bytes}]}` (large model files, resumable individually) / `{type:"none"}` (placeholder) |
| `entry` | native only | `{ "native": "bbf_media.dll" }`; the only file the host may `LoadLibrary`; must be in `files` |
| `native_search_dirs` | native only | ids of runtime packages whose directory is added to the DLL search (e.g. `runtime.ffmpeg-min`) |
| `update` | yes | `{from, data_compatible, side_by_side}` |
| `removal` | yes | `{impact}` text shown before removal |
| `signature` | yes | `{alg:"ed25519", key_id, file}` |
| `asr_pack` | ASR models | PR #7 pack descriptor carried verbatim (engine, engine_abi, engine_config…) |

## 3. Privilege classes

| Class | Executable content | Who may sign (dev trust store) |
|---|---|---|
| native | allowed only as files listed in `files`; only `entry` is loaded | root key (`native`) |
| model, asset, data | **refused** at extraction: extension list (.exe .dll .so .dylib .sys .bat .cmd .ps1 .vbs .js .py .sh .msi .lnk .scr .hta .jar …) and magic numbers (PE `MZ`, ELF, Mach-O) | root or content key |
| placeholder | no payload at all | root |

Subtitle templates are class **data**: declarative JSON + fonts; they can never introduce code, and a template that declares `entry` is rejected (`test.entry-in-data` fixture).

## 4. Version policy (one comparator everywhere)

SemVer 2.0 precedence (pre-release < release, numeric identifiers numerically, build metadata ignored). Constraints: exact `1.2.3`, `^`, `~`, `>=`, `<`, `*`, space-separated AND. The same comparator is used for dependencies, catalogue selection, update detection and project pins (T01: 12 comparisons + 11 constraints). Rollback policy: a catalogue whose `serial` is lower than the last accepted one is refused (replay protection, T10); installing an older package version is only possible explicitly (`rollback` or an exact pin), never by catalogue drift.

## 5. Signature scheme

Ed25519 (RFC 8032, pure, no pre-hash) over the exact file bytes, Monocypher 4.0.2 `crypto_ed25519_sign/check` (the RFC 8032-compatible API in `optional/monocypher-ed25519.c`, **not** Monocypher's default EdDSA-with-BLAKE2b). Verified: RFC 8032 test vectors (T02); interoperability with OpenSSL 3.5 in both directions plus tamper rejection (`scripts/ed25519_interop.sh`, Linux evidence `evidence/ed25519_interop_linux_arm64.json`, Windows CI step `t_interop`). Private seeds are generated per run into the fixtures folder, never committed, never in artifacts (only `dev-trust.json` with public keys ships in the Integration Lab).

## 6. Mapping of existing formats

### PR #7 ASR catalogue (`packs/catalog.json`, 03a0212)
| PR #7 field | Common manifest |
|---|---|
| `package_id`, `version` | `id`, `version` (PR #7 versions like `1.5-1ffa079` are normalised to SemVer `1.5.0` with the revision in `source.origin`) |
| `kind: asr-model` | `kind: asr-model` (class model) |
| `files[{name,url,sha256,bytes}]` | `payload.type = files` + `files` inventory |
| `runtime_dependencies: ["engine:tinyasr abi 1"]` | `dependencies: [{engine.tinyasr, *}]` + `asr_pack.engine_abi: 1` |
| `engine_config`, `capabilities`, `license`, `source` | `asr_pack` (verbatim), `source` |
| `compat.os`, `compat.min_core_api` | `platforms`, `core_api.min` |
The 81 MB generic FFmpeg pack (`media.ffmpeg-lgpl-win64`) is **not** used: non-WAV audio goes through `media@1` (shared minimal FFmpeg).

### PR #8 templates (`blueberry.template/1`, d679e10) — compatibility inspection only
| PR #8 template.json | Common package |
|---|---|
| whole `template.json` | payload file, unchanged (data class) |
| `id` (`bb.karaoke`), `version` | package `id` `template.<id>`, same version |
| `renderer {min,max}` (renderer SemVer range) | `requires: ["subtitle.renderer@0"]` + constraint `>=min <=max` evaluated by the template module's `renderer_available` |
| `requires` (feature list: `anim.karaoke`, `text.bidi` …) | kept inside the payload; checked by the renderer, not by the package manager |
| bundled `fonts[{file, source:"bundled"}]` | font files in the payload (TTF is data, allowed) or a `font.*` dependency when shared |
| `provenance` | `source` |
Gap recorded: the Phase 01R-E fixtures use an earlier draft schema name `blueberry.subtitle-template/1` with `renderer.requires`; Phase 02 should adopt PR #8's `blueberry.template/1` as the payload schema. The caption document name `blueberry.caption/1` is shared by both; the unified store keeps PR #8's document verbatim in `caption_rev.doc_json` (the e2e writes a minimal subset: `schema` + `words[start_us,end_us,text]`).

## 7. Hostile fixtures (all rejected, never active — T05, 21 cases)
bad signature, untrusted key, content key signing native code, tampered manifest after signing, tampered payload, identity mismatch, wrong OS, newer core API, missing dependency, dependency cycle, newer-version requirement, executable in data, entry in data package, extra undeclared file, zip traversal `../`, absolute path, drive path `C:`, UNC, symlink entry, reserved names (`CON`, `NUL.txt`), case-folding duplicates, NTFS alternate data stream (`a.txt:evil`), decompression bomb (ratio > 200 above 1 MiB, totals 4 GiB / file 2 GiB / 20,000 files), PE magic disguised as `.png`.

Final evidence: T03–T10, T19 and the extracted Integration Lab test PASS on Windows CI run 47669960365 (source 4901a42); see PACKAGE_LIFECYCLE_REPORT.md.
