# Package manifest — schema 1

Owner: D-PACKAGES. Parser: `src/packages/pkg_manifest.c` (authoritative). Signed detached as
`<id>-<version>.manifest.json.sig` (see `trust-policy.md`). Unknown or duplicate keys are rejected.

| Key | Req. | Rule |
|---|---|---|
| `schema` | yes | `1` |
| `id` | yes | `[a-z0-9][a-z0-9._-]*`, < 128 chars, no `..`, no trailing `.` |
| `version` | yes | canonical SemVer 2.0.0 (no `v`, no leading zeros, all three parts) — F-08 |
| `kind` | yes | PR #9 vocabulary → class (`bbf_pkg_class_of`); unknown kind → `BBF_E_UNTRUSTED` (PH02-DEC-014) |
| `signing_class` | yes | must equal the class name of `kind` (`data`/`model`/`asset`/`native`/`placeholder`) |
| `license` | yes | SPDX id or licence reference |
| `source`, `provenance` | yes | release provenance (string/object, object) |
| `platforms` | yes | 1..8 tags (`windows-x64`, …); `any` allowed for non-native classes only |
| `core_api` | yes | `{"min":N,"max":M}`, 1 ≤ N ≤ M; installs only when the running core API is inside |
| `module_abi` | native | equals `BBF_MODULE_ABI` (1); forbidden for other classes |
| `entry` | native | relative path of the DLL; must be in `files`; forbidden for other classes |
| `capabilities` | no | `"name@major"` list (≤ 32) |
| `locales` | no | `fa`, `en`, `any` |
| `dependencies` | no | ≤ 32 `{"id","version"}`; constraint grammar of `bbf_version_satisfies` with strict versions; no self, no duplicates |
| `archive` | payload | `{"url","sha256","bytes","unpacked_bytes"}`; relative url resolved against the catalogue/import folder |
| `files` | payload | 1..4096 `{"path","sha256","bytes"}`; safe relative `/` paths; case-insensitive unique; no file/dir clash; sizes sum to `unpacked_bytes`; data-only classes may not list executable names |
| `title`, `description` | no | UI text |

Placeholder packages carry no `archive`/`files`. Installation requires: signature by a key allowed for the class,
compatibility, archive SHA-256 + size, extraction count and bytes exactly equal to the inventory, every file hash.

## Native packages — engine manifest (Phase 03, N-12)

A native-class package must carry `engine.manifest.json` at the payload root, listed in `files` (so it is covered by
the manifest signature). It follows `contracts/v1/schemas/native/engine.v1.json` `EngineManifest` exactly (unknown keys
rejected) and is validated at install (before the version enters the store) and again at every activation
(`src/packages/pkg_engine.c`):

| Rule | Status on violation |
|---|---|
| present, listed, hash equal to the inventory | `BBF_E_UNTRUSTED` (missing) / `BBF_E_VERIFY` (changed; version marked broken) |
| `schema` `blueberry.engine_manifest.v1`; all keys of the schema present, no others | `BBF_E_FORMAT` |
| `module_id` == package `id`; `version` identical to package `version` | `BBF_E_UNTRUSTED` |
| `module_abi` == `BBF_MODULE_ABI` == package `module_abi`; `core_api` equal to the package's range | `BBF_E_INCOMPATIBLE` |
| `provides[].id` an approved capability (`media@1 asr@1 subtitle@1 render@1 director@1`); `table_abi` 1; `table_min_size` equal to the target minimum (x64: 64 / 40 / 32) | `BBF_E_UNTRUSTED` / `BBF_E_INCOMPATIBLE` |
| `features` from the capability vocabulary; `operations` a non-empty subset of the contract's operations (empty for `media@1`) | `BBF_E_UNTRUSTED` |
| package `capabilities` == set of `provides[].id` | `BBF_E_UNTRUSTED` |
| `requires[]` approved, not self-provided; at activation provided by an active, verified declared dependency | `BBF_E_UNTRUSTED` / `BBF_E_DEPENDENCY` |
| every dependency active, installed, verified, satisfying its constraint and identical to the version recorded at install (`"bound"`, immutable binding) | `BBF_E_DEPENDENCY` (version stays installed) |

The test-trust library additionally accepts the A-owned test module's capabilities (`echo@1`, `bb.test.work@1`); the
production library does not (`test_pkg_production`, `test_pkg_f04_artifacts`).

