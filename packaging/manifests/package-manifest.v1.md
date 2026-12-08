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
