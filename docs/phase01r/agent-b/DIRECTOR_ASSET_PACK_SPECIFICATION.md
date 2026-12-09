# Director Asset Pack Specification and Integration Contract (Phase 01R-B)

Status: implemented for evaluation (`bb3d_material.c`), validated by `materials-test` and the post-build
installation test (`tools/pack_install_test.sh`, CI step "post-build asset pack installation").
**Not a package manager.** The production package lifecycle (download, signing, store, updates, garbage collection) belongs
to Unified Foundation; this document is the contract a Director pack must satisfy so that lifecycle can manage it.

## 1. Layout and identity

```
<Lab or host>/packs/<pack id>/<version>/pack.json      (+ files listed in pack.json)
<Lab or host>/packs/INSTALLED                          one pack directory per line, relative; '#' comments
```
* `id`: `[a-z0-9._-]`, no `/`, `\`, `..`; `version`: semantic `x.y.z`. A version directory is immutable: a change = a new version.
* `pack.json` (schema `blueberry.director.asset-pack/1`): `id`, `version`, `kind` (`materials` | `assets`), `title {en,fa}`,
  `license`, `provenance`, `requires.director_api` (`>=2`), `requires.renderer_caps`, `materials`, `bindings`,
  `dependencies` (`["id@x.y.z", …]`, exact versions), `files` (`path`, `bytes`, `sha256` of every file).

## 2. Activation rules (enforced)

| Rule | Behaviour | Test |
|---|---|---|
| integrity | each listed file SHA-256 verified at load; unlisted / mismatching files are not used | `mat_invalid_pack_rejected`, `mat_missing_texture_fallback` |
| dependencies | every `dependencies` entry must already be active (listed earlier in INSTALLED), exact version | `mat_version_resolution`, `dependency_order_refused` |
| one version per id | a second version of an active id is refused ("version conflict"); duplicates refused | `mat_version_resolution` |
| immutable material ids | first pack defining an id wins | — |
| limits | ≤ 4 packs, ≤ 64 materials, ≤ 64 catalog models, textures ≤ 1024 px, model ≤ `BB3D_IMPORT_MAX_TRIS` | `mat_malformed_inputs` |
| refresh | packs are read when the Director module opens (Lab: close/open the 3D Director); a host may reload at any time | pack install test |

## 3. Versioned references from scenes

`"asset": "pack:<model id>@<x.y.z>"` (fits the existing 48-byte asset id; the Director v2 `bb3d_scene` layout and API table
are unchanged — validation was extended additively). Resolution requires an active pack whose catalog (`ASSETS.json` of a
`kind: assets` pack) lists that model id **at exactly that version** with a verified file. Otherwise the object renders as a
visible magenta 0.5 m placeholder, and `d3dtool pack-refs <scene>` reports the reason with exit code 3. Saving a scene writes the
reference unchanged (`save_reopen_versions`). Placement: model at authored metric size, footprint centred on the object
origin, base on z = 0.

Procedural overrides (`bindings.json` → `models`) replace a procedural asset kind with a curated model fitted to the procedural
asset's footprint; used only where the substitution is faithful (the potted plant).

## 4. Post-build installation (measured in CI, Windows)

Sequence of `pack_install_test.sh`: build → SHA-256 of `d3dtool.exe`, `d3dgpu.exe`, `director_lab.exe`, `director_3d.dll` →
baseline (core pack only: 12/12 gallery references unresolved, render with placeholders) → copy `bb.assets.interior/1.0.0` +
one INSTALLED line → 12/12 resolved, render → save + reopen keeps the exact references → remove the pack line → graceful
(exit 3 + reasons, render still exit 0) → dependency listed after its dependant is refused → hashes identical.

## 5. Integration contract for Unified Foundation

* Foundation owns: fetching, signature verification, storage location, the INSTALLED list (or an equivalent API call
  `materials_load` / `materials_add_pack` of `bb3d_api_ext`), update policy and removal.
* Director guarantees: never writes into pack folders; verifies hashes itself; tolerates any pack being absent; reports
  unresolved references per object; keeps the exact version string in project files.
* Gaps left explicitly open (not built here): signatures, pack-level licence acceptance UI, multi-version side-by-side
  activation, download/update, garbage collection of unused versions.
