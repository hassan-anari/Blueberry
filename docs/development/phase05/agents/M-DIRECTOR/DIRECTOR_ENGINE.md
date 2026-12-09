# M-DIRECTOR — Native Director engine (PH05-M01)

Optional native engine `bb.director` implementing the frozen `director@1` capability (`contracts/v1/native/bbf_interop_v1.h`,
`bbf_engine_v1`) with the frozen F09/F10 architecture: C99, CPU renderer by default, shared material system, GLB/glTF,
optional R3D/raylib GPU backend with safe CPU fallback, version-pinned optional asset packs, local-first. Not enabled in
the product; no activation, no live provider, no startup download. Status per milestone: TEST_EVIDENCE.md.

## Layout (owned paths)
| Path | Content |
|---|---|
| `engines/director/src/core/` | PR #6 final reviewed CPU renderer, mesh/asset library, materials, GLB (cgltf), strict JSON (transfer map: `engines/director/SOURCE_TRANSFER.md`) |
| `engines/director/src/engine/dir_scene.*` | canonical `blueberry.director_scene.v1` parse / validate / deterministic serialise |
| `engines/director/src/engine/dir_catalog.*` | versioned asset catalogue (index, pins, dependency closure, placeholders) |
| `engines/director/src/engine/dir_render.*` | canonical scene → renderer bridge, PNG encode, interactive session (harness API) |
| `engines/director/src/engine/dir_gpu.*` | optional GPU backend host: isolated GPU thread, bounded waits, fallback |
| `engines/director/src/engine/dir_engine.c` | the module: `bbf_module_entry` → `director@1` (`describe`, `run`, `free_mem`) |
| `engines/director/gpu/` | backend boundary v2 header, R3D backend source + no-Assimp patch, incompatible test double |
| `engines/director/packs/` | `bb.materials.core@1.0.0`, `bb.assets.interior@1.0.0` (CC0, byte-identical to PR #6) |
| `engines/director/tests/` | `dir_tests`, `dir_interact`, `dir_gpu_harness`, `dir_pkg_smoke`, fake GPU backend |
| `tools/director/` | packaging (schema-1 manifests, TEST Ed25519 signatures), package rule check, contract output validator |
| `.github/workflows/phase05-director.yml` | Windows x64 CPU job, GPU job, contract-validation job |

## M1 — `director@1` through `bbf_engine_v1`
- DLL exports exactly one symbol, `bbf_module_entry(host_abi)` (CI checks the PE export table). Descriptor: id
  `bb.director`, version `0.5.0`, core API 1..1, provides `director@1`, requires nothing. `query("director@1")` returns
  `{abi = BBF_INTEROP_ABI, size = sizeof(bbf_engine_v1)}` (≥ `BBF_ENGINE_V1_MIN_SIZE` = 32 on x64); any other id → NULL.
- `describe()` returns a `blueberry.engine_manifest.v1` equal to the descriptor, `table_min_size` 32, operations
  `validate_scene`, `render_preview`, `export_shot_list`, features `preview, shot_list, cancel, progress`,
  `threading {max_concurrent_jobs: 2, uses_gpu: false}`. `gpu` is deliberately NOT declared: no `director@1` operation
  selects or uses the GPU backend (proposal IR-03).
- `run()` validates the envelope strictly (additionalProperties false, consts, `deadline_ms` 1..86400000|null) and
  each operation input. Error mapping:

| Condition | Status | Result JSON |
|---|---|---|
| NULL module/request/out, negative path count | `BBF_E_ARG` | none |
| unparsable JSON, invalid UTF-8, nesting/size bounds, no canonical `request_id` | `BBF_E_FORMAT` | none (request_id unknown) |
| envelope or operation input invalid; scene invalid for preview / shot list | `BBF_E_FORMAT` | yes, `output: null`, first issue in `message` |
| capability ≠ `director@1`, unknown operation | `BBF_E_UNSUPPORTED` | yes |
| `render_preview` without exactly one host-validated path | `BBF_E_ARG` | yes |
| shot id not in scene | `BBF_E_NOT_FOUND` | yes |
| `bbf_progress.cancel` / `cancel_all()` | `BBF_CANCELLED` | yes; nothing under the final output name |
| `deadline_ms` exceeded | `BBF_E_TIMEOUT` | yes |
| write / verify failure | `BBF_E_IO` | yes |
| allocation failure | `BBF_E_INTERNAL` | yes when possible |

- `validate_scene` never fails on a bad scene: it returns `BBF_OK` with `valid:false` and every issue
  (`{pointer, code, message}`, JSON pointers relative to the scene document, ≤ 1000). Note: by the frozen request schema
  a non-canonical scene already makes the *request* invalid (fixture `op-director-validate-scene-request-invalid`);
  the engine still reports it as issues because it treats input as untrusted and the host may not pre-validate.
- Memory: every returned buffer is allocated by the module and released only through `free_mem`. Results are
  self-contained; nothing is retained after `run()` returns (`resources().bytes_reserved` = 0).
- Lifecycle: no module thread is ever created by `director@1`; `active_work()` = calls in flight (atomic);
  `cancel_all()` sets a flag polled by in-flight calls and cleared when the last call returns (not sticky).
  `create(host, package_dir)` indexes optional asset packs (reads `pack.json` + inventory only).
- Cancellation latency: polled between stages, between raster strips and every 8 instances inside the rasteriser
  (`bb3d_world_set_cancel_flags`, a PH05 addition to the transferred renderer).

## M2 — canonical scene (`blueberry.director_scene.v1`, frozen 1.0.0)
The engine accepts and emits only the canonical schema. The native validator re-implements the schema exactly
(types, required, `additionalProperties:false`, patterns, ranges incl. exclusive bounds, consts, enums, `maxItems`,
UTF-8 `maxLength` in code points) and adds:
- contract semantic rule: object and shot ids unique in one id space (`duplicate_id`);
- the nil UUID is never an entity id (`nil_uuid`); canonical lowercase UUIDs only;
- `parent_revision` must be `revision - 1` when present (`revision_chain`, common.v1 Revision rule);
- `script_ref` requires a scene `script` and must reference that exact document revision (`script_ref_without_script`,
  `script_ref_mismatch`);
- degenerate geometry: camera target == position (`degenerate_camera`), scale component ∉ (0, 100] (`invalid_scale`);
- one pin per package (`duplicate_package`); with the catalogue: `unknown_asset`, `package_hash_mismatch`.
- Asset references are catalogue ids only (pattern) — absolute paths, traversal and URLs are rejected.

Conventions (frozen consts): metres, Z up, right-handed, +Y forward. Engine interpretations of what the schema leaves
open, proposed for clarification (IR-01): object `pos` = the asset's floor-contact centre; `rot` = degrees about X, Y,
Z composed R = Rz·Rx·Ry (PR #6 yaw/pitch/roll); `fov_deg` = vertical field of view of the output frame; the room is
centred on the origin with its floor at z = 0.

Deterministic serialisation: schema member order, compact, shortest round-trip number formatting (exactly
re-parsable, `-0` → `0`), UTF-8 preserved; optional members are emitted only when present in the input
(`color`, `script_ref`, `duration_us`), so parse → write → parse → write is byte-identical (tested).

Actors, lights and location metadata: `director.v1` 1.0.0 has no actor, light or location-layer types. Actors are
scene objects whose asset is a person asset (`mannequin`); lighting is the engine's deterministic default rig
(key/fill/back, derived from the room); room `certainty` (`measured|estimated|unknown`) is the only location
uncertainty the contract carries. Lights, per-field provenance/confidence, location layers and camera paths are
proposed as contract amendments (IR-02, IR-04) — not implemented as private formats.

## M3 — CPU renderer and interactive behaviour
The PR #6 final CPU rasteriser (same code for viewport, 9:16 preview and exports) is used unchanged except: cooperative
cancel flags, and raised production limits (below). `render_preview` renders the shot camera at exactly `width × height`
(aspect = w/h, vertical FOV = `fov_deg`) with the quality path (2×2 supersampling, wide PCF), PNG-encodes in memory
(stb_image_write), writes to `<path>.part`, renames, re-hashes the final file and reports its SHA-256/size.

Interactive session (`dir_render.h`, engine-internal, harness-tested): orbit viewport, picking from the id buffer,
object move/rotate (incremental: cached geometry reused), shot camera edit, default-rig light edit, landscape and
vertical previews, commit to a new canonical revision (revision + 1, parent = previous, provenance `user`), reload with
preserved parameters. Rendering happens only on request; there is no timer, thread or idle loop.

## M4 — optional GPU backend (TB-012)
The R3D v0.11.0 / raylib c1ab645 backend from PR #6 (boundary `director_3d_gpu.h` v2, two persistent targets) is built
as a separate DLL and is never linked into the engine. `dir_gpu` hosts it without assuming the historical root cause:
- all backend calls run on one dedicated GPU thread that owns the GL context, its own geometry cache and its own
  material library; each frame carries a private copy of the renderer scene — the host never shares mutable state;
- every host wait is bounded (default 2000 ms). On timeout the backend is declared HUNG, abandoned (the thread is
  detached and frees everything it owns if it ever returns), the host continues on CPU, and the backend is not used
  again in that process;
- precheck runs a throw-away context first; missing file, missing symbol, API mismatch, precheck refusal, context
  failure and render failure all end on the CPU renderer;
- `close()` while a frame is in flight on another host thread waits for it (bounded), then destroys every GPU object
  and joins the thread; the GPU thread blocks on a condition variable between commands (no idle polling).
This bounds the user-visible effect of a stall; it does not prove that the owner-hardware freeze is gone. TB-012 stays
OPEN until owner hardware runs the real UI switch (TEST_EVIDENCE.md).

## M5 — asset and material system
- Catalogue roots: `<packages_root>` (the engine package's `../..`, i.e. the package-manager layout
  `<root>/<id>/<version>/`) and `<package_dir>/packs` (development). Index: pack identity, kind, exact-version
  dependencies, asset ids from the pack's inventory; open-addressing hash index by asset id (500-object scene resolves in
  well under 1 ms).
- Pin identity: `sha256` = SHA-256 of the installed `pack.json`, which pins every file's size and SHA-256 (re-verified
  on load by the shared material library; a failing file is excluded). Proposal IR-06 asks the contract to define it.
- Resolution: usable pinned asset pack (exact version + identity hash) → built-in procedural asset → placeholder
  (marked magenta block at the object's place; `render_preview` message reports the count). Another installed version
  or a different hash never substitutes for a pin. Dependency closure is exact and loaded dependencies-first.
- Scene-scoped loading: only pinned packs (and their dependencies) are loaded for a request, and released after it.
- Production limits (PR #6 lab caps lifted): scene objects 528 (contract 500), shots/cameras 200, materials 256, model
  overrides/catalogue models 1024 per library, packs per library 32. The 2048 px texture decode bound is a decoder
  safety limit, not a catalogue limit. Packs stay lightweight: 16 materials (1.10 MB) + 12 GLBs (2.62 MB), CC0.

## M6 — manual and AI-generated scene ingestion
**Scene validation is not proposal approval.** Every scene is untrusted regardless of `provenance`;
`ai_proposal_approved` is only a provenance value the engine cannot verify. The engine validates, reports every issue
with a JSON pointer and a code, renders missing assets as placeholders, carries `room.certainty` unchanged and never
upgrades an estimate. It performs no photo analysis, no network access and no provider call. A rendered preview is a
visual approximation for planning, not a calibrated reconstruction. `validate_scene` output carries only
`schema`/`valid`/`issues` — never an approval, consent or digest claim.

Engine-side handling of untrusted scene data (all within the frozen `director.v1`; no new public fields):
- strict structure: unknown members, missing required members, wrong types, other schema versions, duplicate JSON keys,
  nesting deeper than 32, strings over 16 KiB, requests over the byte limit, invalid UTF-8 and embedded NUL are refused;
- non-finite numbers: JSON has no NaN/Infinity tokens and overflowing literals (`1e999`) are refused by the parser —
  never clamped or coerced. A request that is not valid JSON returns `BBF_E_FORMAT` with a message and no result
  envelope (no request id can be echoed);
- identifiers: contract patterns (`^[a-z][a-z0-9_]{0,47}$`, canonical lowercase non-nil UUIDs) — uppercase,
  leading digits, over-length, spaces and homoglyphs are rejected; duplicate object/shot ids and duplicate package pins
  are reported;
- asset references are catalogue ids only (never paths, file names or URLs); a pack asset is never used without its
  pin; a pinned version that is not installed, or installed with a different identity, is never substituted;
- **engine semantic checks** (diagnostic codes, not contract fields): `out_of_bounds` — object/camera coordinates
  outside ±1000 m and rotations outside ±3600° (the contract leaves them unbounded; values beyond would overflow the
  renderer's math); `invalid_scale` — scale outside (0, 100]; `degenerate_camera`; `version_not_exact` — an asset pin
  version must be one exact SemVer 2.0.0 version (no range, `v` prefix, wildcard or leading zero), because a pin names
  one immutable package revision;
- rejection never mutates: the engine retains no scene between calls; a refused `render_preview` never creates or
  replaces the output file; a previously accepted scene re-validates, re-exports and re-renders byte-identically after a
  rejected next-revision proposal;
- determinism: a valid manually supplied, proposal-derived scene yields the same shot list and the same preview bytes
  regardless of member order and whitespace.

Host integration requirements that stay outside the engine (not implementable under the frozen contract):
proposal identity, base revision binding, user consent reference and approval digest (IR-10); per-field location
provenance/confidence and inferred dimensions (IR-04); photo consent (TB-014); persistence of accepted revisions.

## M7 — shot list and preview export
`export_shot_list`: shots ordered by (`order`, `id`) — deterministic for equal orders — with camera exactly as in the
scene and a deterministic English diagnostic description (position, height, distance to target, vertical FOV,
duration, script anchor). `scene_id` + `revision` preserved for RevisionRef integration. `render_preview`: exact
dimensions for landscape and vertical framing (16..8192 per axis), deterministic bytes for identical input.

## M8 — packaging and package identity
- One authoritative package per id@version. The Windows CPU job is the only producer of `bb.director@<version>` and the
  asset packs. The GPU job downloads those artifacts, verifies them against `SHA256SUMS.txt`, and publishes only
  `bb.director.gpu.r3d@<version>`, whose manifest depends on `bb.director@<version>`; `package.py` refuses to build
  the GPU package without `--canonical` and refuses `--engine-dll/--packs` together with it. `packages.json` of the GPU
  dist records the canonical `bb.director` manifest and archive SHA-256 it was built against (`requires`; tooling
  metadata, not a manifest field).
- `check_packages.py` treats several dists as one catalogue: one manifest per id@version (a competing package fails),
  an installed id@version is never overwritten with different content, every dependency must resolve to an exact
  strict version present, and `--expect-identity` asserts the installed packages equal the canonical ones. Entries are
  written only after every entry hash is verified.
- Packaging metadata is deterministic (sorted entries, fixed timestamps, fixed test key): the same built DLL produces
  byte-identical zip, manifest, signature and `packages.json`. Byte-reproducible compiler output is NOT claimed.
- Signatures are TEST only (`test-director-ci`); production signing and trust are out of scope. Core `bbf_pkg` import
  is NOT RUN (needs the N-12 / D-PACKAGES test trust host).

## Performance and measurement policy
Measured values are reported, never used to relax criteria; the 30 FPS interactive target is reported per run
(TEST_EVIDENCE.md). CI machines and CI software OpenGL are baselines, not owner-hardware acceptance.
