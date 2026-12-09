# D3 — Verified asset resolution

Status: PROPOSAL. One active, verified asset-selection interface for every non-code package an engine consumes:
Director material and interior packs, Subtitle fonts and templates, ASR model data, Semantic model data and future
optional asset packs. Declarations: [CONTRACT_DELTA.md](CONTRACT_DELTA.md) §6 (`asset_*` services), §7 (gate), §8.1
(`consumes`).

## 1. Current state (evidence)

| Engine | How it finds data today | Gap | Class |
|---|---|---|---|
| Director (M02 F3) | indexes `<store>/<id>/<ver>/payload` (store from `package_dir` or `path(BBF_ROOT_PACKAGES)`) where a committed `manifest.json` + `manifest.sig` exist; uses a pack only for an exact pin (version + SHA-256 of `pack.json`), re-hashes files against `pack.json` | signature never checked (QA #54 Q05-IR1: junk `manifest.sig` accepted); active/retained/rolled-back state unknown (Q05-IR2); IR-05 open | I (interim) |
| Subtitle (I01/I02) | resolves `store/<id>/<ver>/payload/` itself; fonts `font.base@1.0.0` compiled in (`BBS_FONT_PACKAGE_VERSION`); template used only when SHA-256(template.json) == `StyleRef.template_sha256`; I01 silently fell back to the default style for a missing pinned template (QA #57 **F3 Major**); I02 returns `BBF_E_NOT_FOUND` (unaccepted) | IR-04 open; store layout coupling; compiled font version | I |
| ASR (H01/H02) | finds model packs through `path(BBF_ROOT_PACKAGES)`; `list_models` = cheap checks; `transcribe` verifies each file's size + SHA-256 against the signed inventory while reading (QA #56 F2 GO: 0/240 replacement loads) | signature/active state not checked; request pins only `model_package_id` (no version) | A (bytes) + gap |
| Semantic (J01/J02) | model files hashed then reopened by path (QA #58 F10); J02 hands ORT verified bytes from memory (unaccepted) | engine-local trust; no package-manager resolution | I |

## 2. Principles (normative)

1. **The host and package manager decide**: which version is used (exact pin, else the active version), whether it is
   trusted (signature under the current trust store, class permitted, not INDETERMINATE/broken/fenced), whether it may be
   removed, rolled back or activated. Engines decide nothing about trust.
2. **Directory presence and file names are never proof of trust.** Engines receive no store path (`path(BBF_ROOT_PACKAGES)`
   is withdrawn for signed engine modules; `package_dir` is the module's own payload and may not be walked upward).
3. **Verified bytes, not verified paths**: every file an engine reads comes from a host-held, deny-write handle hashed
   through that handle against the signed inventory (`asset_file_open` view or `asset_file_read`). This closes the
   verify-then-reopen window (Semantic F10) for every engine uniformly.
4. **Explicit pins fail truthfully**: an explicitly pinned package, version, identity or content hash that is missing or
   different is an error, never a substitution, a default or a placeholder.
5. **Data stays data**: only classes DATA, MODEL, ASSET are leasable as assets; a NATIVE or PLACEHOLDER package is refused
   (`BBF_E_FORBIDDEN`); executables inside data packages are already refused at extraction (`allow_exec = 0`).
6. **Scoped visibility**: a module may lease only packages whose kind is in its signed engine manifest's `consumes`
   (CONTRACT_DELTA §8.1) or that it lists in `optional_packages` (exact ids).

## 3. Resolution algorithm (pm, under the N-12 owner)

```
lease_asset(consumer_id, package_id, version?, manifest_sha256?, flags):
 1 consumer_id must be a loaded, verified engine module package (the host passes it; engines cannot spoof it because
   module_ctx is host-owned and bound to the load generation)
 2 kind(package_id) ∈ consumer.consumes  OR  package_id ∈ consumer.optional_packages         else BBF_E_FORBIDDEN
 3 class ∈ {DATA, MODEL, ASSET}                                                                   else BBF_E_FORBIDDEN
 4 select the version:
     BBF_ASSET_PIN_EXACT: exactly `version` (bbf_version_identical); it must be installed — the active one OR a retained
                          version kept by pins/rollback — and not fenced                           else BBF_E_UNAVAILABLE
     BBF_ASSET_ACTIVE:    the active version                                                       else BBF_E_UNAVAILABLE
 5 state: INDETERMINATE → BBF_E_STATE (untouched); broken → BBF_E_VERIFY; fenced/being removed → BBF_E_UNAVAILABLE
 6 signature re-verified under the CURRENT trust store (three outcomes, CR3-02):
     VERIFIED → continue; DEFINITIVELY INVALID → mark broken, BBF_E_VERIFY; INDETERMINATE → BBF_E_STATE
 7 manifest_sha256 given → SHA-256 of the signed manifest bytes must equal it                     else BBF_E_VERIFY
 8 register the lease; the id@version is "in use" (loaded query) until released
lease_file(lease, rel_path):
 9 rel_path safe and listed in the signed inventory                                               else BBF_E_NOT_FOUND
10 open deny-write/deny-delete, hash THROUGH the handle, size + SHA-256 == inventory               else BBF_E_VERIFY (version broken)
11 return the held handle; the host maps a read-only view or serves reads from it
```

Content pins (`content_path` + `content_sha256` in `bbf_asset_ref`) are checked at step 7b: the inventory entry for
`content_path` must list exactly `content_sha256` (an inventory listing a different hash for that path →
`BBF_E_VERIFY`; path not in the inventory → `BBF_E_NOT_FOUND`), and the file itself is verified at step 10 when opened.

## 4. Identity model and reconciliation of the existing pins

| Level | Definition | Where used |
|---|---|---|
| Package identity | `{package_id, version, manifest_sha256}`; `manifest_sha256` = SHA-256 of the signed `manifest.json` bytes (what the signature covers) | `PackagePin` (CONTRACT_DELTA §8.3), lease info, provenance, project pins |
| Content identity | `{package_id, version, path, sha256}` where `sha256` is the signed inventory hash of that file | existing schema pins below |

Existing schema pins are kept **unchanged** and reinterpreted as content pins (no schema change):

| Pin (frozen schema) | Content path | Host check |
|---|---|---|
| Subtitle `StyleRef {template_id, template_version, template_sha256}` | the template's `template.json` inside the template package (standalone template package: `template.json`; pack `bb.tpl.core`: `templates/<template_id>/<template_version>/template.json`) | the template package is leased with `BBF_ASSET_PIN_EXACT`; the inventory entry must equal `template_sha256`; the template's own `template_version` must be in the file |
| Director `asset_packages[] {package_id, version, sha256}` | `pack.json` (IR-06: define `sha256` = SHA-256 of the pack's `pack.json` as listed in the signed inventory — the current engine meaning, keeps every fixture valid) | leased with `BBF_ASSET_PIN_EXACT`; inventory `pack.json` hash == `sha256` |
| ASR `model_package_id` (+ optional `model_pin`, feature `pinned_model`) | — (package-level) | without `model_pin`: active version, recorded in provenance; with `model_pin`: exact |
| Subtitle fonts (`Style.font_family` + weight) | font file in a `font` package | today compiled `font.base@1.0.0`; proposal: the subtitle engine leases `font.base` **active** (fonts are not pinned by the v1 schema); IR-06 (PostScript name + SHA-256 identity) deferred |
| Semantic model (`semantic.model_pin`) | package-level | exact pin required for `provider: model`; `auto` without pin uses active version and records it |

**Director IR-05 and Subtitle IR-04 reconciled**: both asked for "the active, verified version's payload directory".
The reconciled answer is stronger and uniform: not a directory, but a lease on the selected version with verified file
access. Both engines drop their store scans (Director F3 interim, Subtitle `bbs_resources.c` layout logic) and the
compiled font version.

## 5. Truthful failure (normative status table)

| Situation | Explicit pin (`BBF_ASSET_PIN_EXACT`, content pin, `model_pin`) | Unpinned use (`BBF_ASSET_ACTIVE`, optional decoration) |
|---|---|---|
| package not installed / removed / fenced | `BBF_E_UNAVAILABLE`; the operation fails with that status and an error result naming `package_id@version` | engine may proceed **only** where the operation's contract already allows an absent optional asset, and must report it (`warnings[]` with feature `preview_warnings`, else `message`) |
| installed at another version only | `BBF_E_UNAVAILABLE` (never another version) | active version used, recorded |
| identity / content hash differs | `BBF_E_VERIFY` | — |
| file missing from a verified package / hash mismatch on read | `BBF_E_VERIFY` (version marked broken by pm) | same |
| trust not ready (INDETERMINATE) | `BBF_E_STATE` | `BBF_E_STATE` |
| not consumable by this module | `BBF_E_FORBIDDEN` | `BBF_E_FORBIDDEN` |
| pm busy | `BBF_E_BUSY` (retryable; host may retry the job) | same |

Engine-specific consequences: Director draws placeholders **only** for objects whose pack is unpinned; a scene that pins
`asset_packages[]` with a missing/mismatched pack fails `render_preview`/`validate_scene` with the status above (change
from today's "N missing assets drawn as placeholders" for pinned packs — owner decision OD-9). Subtitle: a pinned
template that is unavailable → `BBF_E_UNAVAILABLE` (I02 uses `BBF_E_NOT_FOUND`; the contract chooses
`BBF_E_UNAVAILABLE`, consistent with ASR "pack not installed → `BBF_E_UNAVAILABLE`"). The built-in
`bb.static-builtin@1.0.0` style (I02) is a module-internal resource, not a package, and is used only when the document
pins it.

## 6. Activation, removal, rollback, identity decisions (host + pm only)

| Decision | Owner | Mechanism |
|---|---|---|
| Install / import a new version | pm (explicit user action) | unchanged; a leased id@version cannot be installed over (`BBF_E_BUSY`) |
| Which version is active | pm | unchanged; `BBF_ASSET_ACTIVE` follows it at **lease** time; a live lease keeps its version for its lifetime |
| Remove | pm | refused while leased (loaded query) or pinned by a project (existing pins) |
| Rollback | pm | refused while the active version is leased; a pinned-exact consumer is unaffected by a later rollback (it keeps naming its exact version) |
| Project pins | C-STORAGE pins + pm reconcile (D-10) | engines never pin; the host converts a document's pins into `bbf_asset_ref` and records pins through `bbf_pkg_pin` when a document is saved |
| Restore / interrupted recovery | pm (N-13, D-10) | leases are in-memory only and never persisted; after a crash no lease survives; INDETERMINATE versions are not leasable until verified |

## 7. Engine adoption summary

| Engine | Uses | Removes |
|---|---|---|
| Director | `asset_acquire` per pinned pack (exact + content pin `pack.json`); `asset_list(kind "asset-pack")` for the pack browser; `asset_file_open` views for GLB/texture bytes | F3 store scan, dev-layout fallbacks in product builds |
| Subtitle | template package lease (exact + content pin); `font.base` lease (active); views for fonts (FreeType memory faces) and template JSON | `bbs_resources.c` store layout, `BBS_FONT_PACKAGE_VERSION` |
| ASR | `asset_list(kind "asr-model")` for `list_models` (only verified, active versions; `installed: true`); `asset_acquire` + `asset_file_read` streaming for `transcribe` | `path(BBF_ROOT_PACKAGES)` scan; own signature-less inventory reads (inventory hash checks become the host's) |
| Semantic (inside Subtitle) | `asset_acquire` exact `model_pin`; `asset_file_open` views handed to the provider from memory (J02 pattern) | own model resolution and verify-then-reopen |
| Future packs | declare `consumes`; nothing else | — |
