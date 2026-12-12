# PH05-M-ADOPT01 — Director CPU product-host adoption (native contract 1.5.0)

> PH05-M-INT01: independent QA03 verdict ACCEPT WITH CONDITIONS (PR #54); integration candidate and closure conditions
> (Q3-01 package binding, IR-10 DEF, Studio wording) in [INTEGRATION_M_INT01.md](INTEGRATION_M_INT01.md).

Status: **READY-FOR-DIRECTOR-CPU-ADOPTION-ACCEPTANCE** (CPU only) at tested executable SHA `9ee3102bff6e389f37aa240519d51ba1d9009756`, Windows run [48560765718](https://github.com/hassan-anari/Blueberry/actions/runs/48560765718) 3/3 jobs success. Optional GPU: unchanged and **disabled**. Owner: M-DIRECTOR. Branch `phase05/director` (Draft PR #49, forward history), base of the
adoption: promoted foundation `c2572623458c30697067e02d8f22e0acbda2e91a` (`phase03/integration`, native contract 1.5.0,
PH03-CR-002 interop, N-12 package-manager owner). Scope: the CPU engine only. No full Director re-audit, no production
activation, no shared-baseline merge, no production signing, no deployment, no GPU activation.

## 1. Inputs (read, not modified)
| Input | Identity |
|---|---|
| Promoted foundation | `c2572623458c30697067e02d8f22e0acbda2e91a` (merged forward into `phase05/director` by `5eeebb642e6238c8a84f648c446b406e0a7474b4`; clean, additive) |
| Director PR #49 head | `54901bdd2dae4954507ad2091da4299629e9fe1f` |
| Accepted executable | `757e2da0a37efa19cf375346f1fcf5704809a813` (run 48372999699; bb.director 0.5.2) |
| Independent QA #54 | `68b214d7ff97b23548d7ac80d9b5e495d1e0fd5e` (CPU component GO; GPU memory NO-GO; IR-05 / N-12 / F8 not cleared) |
| CR-002 adoption plan | `docs/development/phase03/contracts/cr002-design/` (IMPLEMENTATION_PLAN 4.4 / 4.5, ASSET_RESOLUTION, CONTRACT_DELTA §8–§12, OWNER_DECISIONS OD-9/OD-10/OD-12) |
| Asset packs | bb.materials.core 1.0.1 (`8f97d808…4e4f`), bb.assets.interior 1.0.1 (`37ef1d9c…f12c`), unchanged, re-produced byte-identically and checked in CI |

## 2. Checkpoints (remote SHA = local SHA, Git Data API, verified after each push)
| CP | Content | SHA | CI |
|---|---|---|---|
| A0 | forward merge of the foundation | `5eeebb642e6238c8a84f648c446b406e0a7474b4` | `[skip ci]` |
| A1 | bb.director 0.6.0: host asset services, F3 scan removed, OD-9, IR-08 warnings, director_view@1 (not advertised) | `430ffccd294855277e39de547019abeb1082c0dd` | `[skip ci]` |
| A2 | product-host suite `dir_host`, signed engine manifest, adoption workflow | `3a30ac845d4ff112a875b6d17c75b6a0c0fa6ab2` | [48558976976](https://github.com/hassan-anari/Blueberry/actions/runs/48558976976) 3/3 success |
| A3 | dir_host report/hash files through the UTF-8 file API (absent under the Unicode root in A2); compare step requires both reports | `9ee3102bff6e389f37aa240519d51ba1d9009756` | **[48560765718](https://github.com/hassan-anari/Blueberry/actions/runs/48560765718) 3/3 success — tested SHA** |
| A4 | this record, HANDOFF, evidence text copies | see PR #49 | `[skip ci]` (docs only) |

## 3. What changed in the engine (bb.director 0.6.0)
1. **Host modes, fixed at `create()`** (`dir_engine.h`): a native contract 1.5.0 host table (`size >= BBF_HOST_API_V1_1_SIZE`)
   with usable `services` → `DIR_HOST_SERVICES`; a 1.5.0 table without services (old trust gate) →
   `DIR_HOST_NO_SERVICES` (pinned packs `BBF_E_UNAVAILABLE`); a NULL or pre-1.5 table → `DIR_HOST_LEGACY`, kept only for
   the accepted engineering harnesses (development pack roots). The 1.5 package manager refuses a manifest with
   `consumes` on older package managers, so the legacy mode is not reachable through any product install.
2. **Verified asset selection** (`dir_assets.{h,c}`, IR-05/IR-06, ASSET_RESOLUTION §3–§5): for every scene pin
   `asset_acquire(BBF_ASSET_PIN_EXACT, version, content_path "pack.json", content_sha256 = pin.sha256)`; exact
   dependencies named by a leased `pack.json` leased the same way; leased packs mounted at `bbf-lease:<n>`
   (`bb3d_sys.c`) so **every byte the renderer reads** (pack.json, materials, bindings, textures, GLB) is an
   `asset_file_open` view of a host-held, inventory-verified file — no store path, no directory walk, no
   `path(BBF_ROOT_PACKAGES)`. A digest failure during any read fails the request `BBF_E_VERIFY` (never a silent
   flat-colour fallback).
3. **F3 interim store scan removed** (`dir_catalog_add_store`, `store_from_package_dir`): CR-002 R-6 / T5, OD-10.
4. **OD-9 truthful pins**: pinned pack (or its dependency) not installed → `BBF_E_NOT_FOUND`; identity / content /
   digest mismatch → `BBF_E_VERIFY`; service statuses (`STATE`, `BUSY`, `FORBIDDEN`, `UNAVAILABLE`) returned as is.
   Placeholders only for unpinned content. `validate_scene` keeps reporting `package_hash_mismatch` issues.
5. **IR-08** `warnings[]` (`placeholder_drawn`, `/objects/<i>/asset`) behind the signed feature `preview_warnings`, sent
   only toward a 1.5 host (legacy hosts keep the frozen 1.0.0 result shape: the accepted golden outputs are unchanged).
6. **1.5 host result rules**: no result JSON for `BBF_CANCELLED` / `BBF_E_TIMEOUT` (the host quarantines such a result);
   `dir_status_name` names every `bbf_status` (the host requires result status == returned code).
7. **Manifest** (= `describe()`, signed as `engine.manifest.json` by `tools/director/package.py --engine-manifest`, produced
   by `dir_describe`): version 0.6.0, `features` + `preview_warnings`, `consumes: ["asset-pack"]`, optional packages
   unchanged (`bb.director.gpu.r3d` purpose `runtime` names the boundary; it is never acquired).
8. **Lifecycle**: leases are request-scoped (`run()`) or session-scoped (Studio) and released, mounts removed, before the
   owner returns / closes; open Studio sessions and undelivered frames count in `active_work()`; `destroy()` closes any
   session left open (logged as the caller's contract violation). Generation-scoped: the instance captures
   `module_ctx`/`services` of its own load generation and never uses them after `destroy()`.

## 4. Interface dispositions (applicable to the CPU adoption)
| ID | Disposition (CR-002) | Status after M-ADOPT01 | Evidence |
|---|---|---|---|
| IR-01 scene conventions | AMD text | adopted as documented (DIRECTOR_ENGINE.md M2); no engine change | dir_tests |
| IR-02 lights | DEF | unchanged: session-only, not persisted (`set_light` edit, commit does not carry lights) | S-series |
| IR-03 backend hint | DEF (GPU disabled) | unchanged; `director@1` renders on CPU only | — |
| IR-04 location layer | DEF | unchanged | — |
| **IR-05** active verified pack roots | **AMD → CLOSED (engine side)** | asset services only; F3 scan removed | H011–H019, H025, S002, S016–S021 |
| **IR-06** pin identity | **AMD → CLOSED** | `sha256` = SHA-256 of `pack.json` as listed in the signed inventory, enforced by the host content pin | H015, S019 |
| **IR-07** interactive capability | DEF, declarations fixed (CONTRACT_DELTA §9), OD-12 (a) | **implemented to the exact §9 declarations** (`dir_view.{h,c}`), **not advertised** until the owner adopts §9 (pm has no approved `director_view@1`) | S001–S022, X002 |
| **IR-08** `warnings[]` | AMD (feature `preview_warnings`) | **CLOSED**: emitted toward 1.5 hosts, host-validated | H020 |
| IR-09 shot-list locale | DEF | unchanged | — |
| **IR-10** proposal envelope / consent | DEF (Phase 04 / TB-014) | **DEF — engine prerequisite implemented; host approval integration outstanding** (corrected by PH05-M-INT01 per QA03 Q3-03; previously worded "CPU obligation closed"): `commit()` takes a base revision ref (scene_id + revision; stale base → `BBF_E_CONFLICT`), always writes revision+1, parent, provenance `user`; the engine never claims an approval. This exists only in the non-admitted `director_view@1` path and its evidence is the Studio adapter path (§8). Proposal id / consent reference / approval digest binding is open host / Phase 04 work (TB-014) | S014, S015 (adapter path, §8) |
| IR-11 / F8 runtime route | AMD mechanism (RUNTIME_TRUST) | **not in this task** (GPU disabled); boundary in §6 | — |
| N-12 | foundation GO (#61) | engine loads only through the real host + trust gate in dir_host | H007, H008 |

## 5. Validation
All numbers below are from run **48560765718** at the tested SHA `9ee3102` (Windows Server 2025, MSYS2 UCRT64, locked
toolchain `tools/ci/msys2-ucrt64.lock` sha256 `bf0b0b5e…ff5f2`, gcc 16.2.0). Text copies + SHA256SUMS:
`evidence/adopt01/run-48560765718/` (artifact zips listed with their GitHub digests in `artifacts.txt`).

### 5.1 Code and package identities
| Item | Identity |
|---|---|
| Tested executable SHA | `9ee3102bff6e389f37aa240519d51ba1d9009756` (engine sources identical to A1 `430ffcc` + A2 dir_assets/dir_view changes; A3 changes only `tests/host/dir_host.c` and the workflow) |
| bb.director 0.6.0 archive | `1dde7de82d338cf3ed073a1b1af94b2f2047c06702a234027a5005b58ce30d9a` (342 545 B, installed 751 503 B, 4 files) |
| bb.director 0.6.0 signed manifest | `060b8ea62ff79d522fc4c897c2bfaa7cec27213390c540a4d43a4d4126e08d27` (+ `.sig` `11b1bafe…cea`, key `test-director-ci`, TEST ONLY) |
| `bb_director.dll` | `0ba9d9e37cbb1965fca8cd5348e78f8b68da76254ed473286df3483ae5b5233f` (exports exactly `bbf_module_entry`; closure system DLLs only) |
| `engine.manifest.json` (= `describe()`) | `05a1d232e3f9be856f715c411a367f9289a7de96ac456893001d0154f45c67b9` |
| bb.materials.core 1.0.1 | archive `8f97d808b2f63b9c68c9900f95ec55cd9fa855cc238b8889badfa7a9a5543e4f`, manifest `796add12…0fa`; `pack.json` (scene pin) `7ff54f91…100c` — **unchanged canonical identity** (sha256 -c OK) |
| bb.assets.interior 1.0.1 | archive `37ef1d9c0dfdf04ff25a0de96f523f3b9dba14e864dc00550f2cc40a7473f12c`, manifest `10c10a91…40a`; `pack.json` `1728aa42…4159` — **unchanged** |
| Engineering kit | artifact `director-adopt-engineering-kit-win64` (zip `c8f32707…2101`): `dir_host.exe` `68bfdb70d8b5b1fc56ade0e21b04e8dbb1fec36789a47520ee5be9313760167f`, canonical packages, packs, `run_dir_host.cmd [ROOT]`, SHA256SUMS |
| Packages artifact | `director-adopt-packages` (zip `8175e181…1e7d`) |

### 5.2 Results (Windows x64, run 48560765718)
| Suite | Result |
|---|---|
| Accepted engine suite `dir_tests` (DLL loaded) | **194/0** (3 `adopt.*` cases replace the removed F3 store-scan cases; F1 U001–U003 Unicode renders byte-identical to the reference) |
| Accepted interaction harness `dir_interact` | **25/0** |
| GPU fallback test doubles (missing / incompatible / precheck / create / render fail / ok / hang) | 5+5+5+5+6+11+8 PASS, 0 FAIL (CPU fallback; GPU not activated) |
| Packaging rules `test_packaging` | **20/0**; canonical pack identity `sha256 -c` 6/6 OK |
| Contract validation of every engine output (operations 1.1.0) | **98/0** |
| **Product host `dir_host` — ASCII root** `C:/bb adopt ascii` | **52/0** (H001–H028, S001–S022, X001–X002) |
| **Product host `dir_host` — Persian / mixed-Unicode root** `C:/bb adopt پوشه‌ها ü ✓` (store, engine, outputs `…/خروجی`) | **52/0** |
| ASCII vs Unicode installation renders | **7/7 byte-identical** (`compare.txt`) |
| Cross-path identity | host render = legacy development-layout render = Studio shot render: `fdb66729d0911ad3b88f24a1e1ff7c5cdd76f72636a8d92d9dc87e3302756941` |
| Image checks (`png_stats`) | host renders: 0 placeholder pixels; unpinned-asset render: placeholder visible (2048 px) |

Actual Windows render output through the integrated host (artifact `director-adopt-evidence-host`, `ascii/` and
`unicode/`): `host_wide.png` (640×360, pinned packs, curated GLB sofa/chair, textured materials), `host_vertical_9x16.png`
(1080×1920), `host_unpinned_placeholder.png`, `studio_orbit.png` / `studio_orbit_after_edit.png` (960×540 Studio
viewport before/after an edit), `studio_shot_wide.png`, `studio_vertical_9x16.png`, `legacy_dev_wide.png`.

### 5.3 What the product-host cases prove
- **Loading / admission:** the 1.5 package manager admits bb.director 0.6.0 with its signed engine manifest (`consumes`,
  `preview_warnings`); packs install only in dependency order; the real host loads the store DLL through the v1.5 trust
  gate (H001–H008).
- **Scene / render interaction through `bbf_host_engine_call`** (host-side schema validation, signed-operation dispatch,
  result echo/status validation): validate, shot list, 640×360 and 1080×1920 renders (H009–H014).
- **Pinned assets / refusal:** OD-9 `BBF_E_VERIFY` / `BBF_E_NOT_FOUND` with no output file and no quarantine; validation
  issue for a mismatched pin; unpinned unknown asset → placeholder + host-validated `warnings[]`; tampered installed
  `pack.json` → `BBF_E_VERIFY` and the version stays refused (broken); v1.4 gate → no services (H015–H022, H025–H027).
- **Lifecycle / cleanup:** leases exist only during the call (remove `BBF_E_BUSY` inside it), cancel → `BBF_CANCELLED`
  without a result, deadline → `BBF_E_TIMEOUT`, 10 unload/reload/render cycles, idle unload, nothing leased at exit
  (H012–H013, H021–H024, H028).
- **Studio path (IR-07):** S001–S022 (see §7) on the same real package manager's verified leases.


## 6. GPU handoff — exact CPU/GPU boundary for the GPU remediation task (GPU stays disabled)
The GPU is required in V1 and optional to install; nothing here activates it and the frozen F4 criterion
(GPU_MEMORY_ACCEPTANCE_M02.md, valid NO-GO on run 48372999699) is untouched and not re-run.

| Layer | Interface (unchanged by this task) | What the GPU task must change |
|---|---|---|
| Backend ABI | `engines/director/gpu/director_3d_gpu.h`, `BB3D_GPU_API_VERSION 2`, symbol `bb3d_gpu_get_backend` → `bb3d_gpu_backend {precheck, create, render, render_shot, trim, live_objects, destroy}` over `bb3d_world` / `bb3d_scene` / `bb3d_frame` | Re-issue as interface `bb3d_gpu@2` named in a `runtime.manifest.json` (`interface.symbol = bb3d_gpu_get_backend`) — IMPLEMENTATION_PLAN 4.5 |
| Engine GPU host | `src/engine/dir_gpu.h`: `dir_gpu_open(dll_path, pack_dirs, n, w, h, timeout_ms)`, one GPU thread, bounded stall → CPU fallback, `dir_gpu_close` | Replace `dll_path` + `bb3d_dl_open` (`LoadLibraryExW(LOAD_WITH_ALTERED_SEARCH_PATH)`) by `services->runtime_acquire(module_ctx, "bb.director.gpu.r3d", ...)` + `runtime_symbol(lease, "bb3d_gpu_r3d.dll", "bb3d_gpu_get_backend")`; release with `runtime_release` after `dir_gpu_close`. **pack_dirs already are verified lease mounts** (`bbf-lease:<n>`), so GPU texture reads go through the same verified bytes (mounts must outlive the GPU session: they are owned by the Studio session) |
| Package | `bb.director.gpu.r3d` 0.5.2: kind `runtime`, `entry: bb3d_gpu_r3d.dll` | **Not importable on the 1.5 package manager** (a `runtime` entry must be `runtime.manifest.json`); new immutable version with runtime manifest, `unload_policy`, `system_imports`; dependency on the exact bb.director version; **no Mesa in the product package** (OD-7 (a): System32-shadowing `opengl32.dll` forbidden; Mesa stays a CI device) |
| F8 | proposal option A (`runtime_path`) superseded by CR-002 R-4/R-5 | host-mapped runtime lease, never a path to the engine; acceptance per CONTRACT_DELTA §11 (`UNAVAILABLE` / `FORBIDDEN` / `VERIFY` / `UNSAFE` / `CONFLICT`) |
| Capability | `director@1` stays CPU-only (IR-03 DEF); Studio GPU use only through the session (`dir_view` → future `render` backend selection) | IR-03 backend hint/result when the owner adopts it |
| Gates that stay | **F4** frozen memory criterion (valid NO-GO, not weakened), **TB-012** physical-hardware acceptance (owner HW), N-12 production activation, production signing | — |

## 7. Director Studio handoff (bounded)
The Studio binds `bbf_director_view_v1` (CONTRACT_DELTA §9, `dir_view.h`): `open` on a host job (leases the scene's pinned
packs; OD-9 statuses), `render` orbit / shot frames as producer-owned BGRA8 premultiplied `bbf_video_frame` (release once),
`pick` on the last orbit frame, `edit` (move_object, set_shot_camera, session-only set_light), `commit` with a base
revision ref (host persists the new revision, F03), `close`. Open items for the Studio task: owner adoption of
`director_view@1` (pm approved capability + manifest declaration + `query()` return — one line each), UI viewport
hosting / input / explicit install prompts (B-UI), persistence of scenes and pins (C-STORAGE, `bbf_pkg_pin`), proposal /
consent binding (IR-10, TB-014), lights in the contract (IR-02), GPU backend selection after the GPU gates.
Finite tracking record with exit criteria (PH05-M-INT01): [DIRECTOR_STUDIO_TRACKING.md](DIRECTOR_STUDIO_TRACKING.md).

## 8. Known limitations (recorded, not hidden)
- **Studio evidence is not product-path evidence** (corrected by PH05-M-INT01 per QA03 Q3-04): `director_view@1` is not
  reachable through the product host until the owner adopts §9. S001–S022 ran on an adapter (`dir_host.c` `AD_SVC`) over
  the real package manager's `bbf_pkg_lease_*` with a **statically compiled engine** (`dir_host_engine`, built from the
  engine sources inside dir_host by `dir_host_targets.cmake`) — **not the canonical DLL and not the real host services**.
  X002 (Studio shot render = host DLL render, `fdb66729…6941`) partially mitigates. Studio behaviour (open / render / pick /
  edit / commit / close, session leases, frames) is **unverified on the product path**; tracked in DIRECTOR_STUDIO_TRACKING.md.
- H027 (v1.4-size gate) is refused by the host before the engine ("no verified binding"); the engine's own
  no-services path is covered by `adopt.v15_host_without_services_pinned_unavailable` in dir_tests.
- The QA validation copy (`tests/qa-validation/phase05/director`, QA #54 harness) targets the 0.5.2 artifacts and the
  F3 store layout; it is kept as history and was not re-run (no full re-audit in scope).
- Byte-reproducible compiler output is not claimed; image identity is compared within one run (ASCII vs Unicode
  installs, host vs legacy vs Studio paths).
