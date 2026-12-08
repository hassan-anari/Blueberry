# Phase 02 — source transfer map (G0)

Selective transfer from frozen feasibility heads into production paths. **No feasibility tree is merged**, no refs are
modified. Every transferred file keeps a provenance header: source file, source commit, adaptation, license.

## Verified inputs (remote, 2026-12-08)

| Input | Ref | Verified SHA | Status |
|---|---|---|---|
| main (frozen baseline) | `refs/heads/main` | `dc5f72968cca36cfa4dddab76f097c0c2eb1bc1e` | matches brief; no newer commits on main |
| #2 Instagram | `refs/pull/2/head` | `b35a95e86509e695b91a89ab17c50f5cc1a654d7` | matches; not used in G0 |
| #3 AI/Discovery | `refs/pull/3/head` | `520adf1ca572467162771cf1572ddae4f2112378` | matches; not used in G0 |
| #4 Media/CUI | `refs/pull/4/head` | `0aa0039e59cdadd04ce89f8f8b50afe2a0cb2f7a` | matches; CUI patches + deps.lock referenced |
| #6 Director | `refs/pull/6/head` | `1f7250bf15921bf3b2b47cf7149470a1edf63173` | matches; not used (Phase 05) |
| #7 ASR | `refs/pull/7/head` | `03a02128c19406b810ed12cb3151c128bfa93f53` | matches; not used (Phase 06) |
| #8 Subtitle | `refs/pull/8/head` | `62cd866b592a4f49ebb7b83bdc9583dce03d8d0a` | matches; not used (Phase 06) |
| #9 Foundation | `refs/pull/9/head` | `e078bf748b17ebceca0beee26d27562adede5b88` | matches |
| #9 tested source | commit | `4901a42b67a12a98b3a374ea7790b4f0f55b6b84` | `spikes/unified_foundation` tree identical to head (`badf7138a6ffb526e3c2701d84be038ee7d05ae2`); later commits are evidence/docs only |

License note: the repository has **no top-level LICENSE** at `dc5f729`. Blueberry-authored PR #9 code is the owner's
own work; it is transferred under the owner's (pending) project license. Distribution license remains an open owner
decision (G11, `DECISION_LOG.md` PH02-DEC-007). Third-party licenses below are upstream licenses.

## PR #9 Foundation → production (source root `spikes/unified_foundation/` @ `e078bf7`)

| Source | Disposition | Production path | Adaptation |
|---|---|---|---|
| `include/bbf/bbf_core.h` status enum, `bbf_error`, memory/ownership rules, versions, ids, roots, l10n | **ADOPTED (G0, changed)** | `include/bbf/bbf_core.h` | status codes kept with identical values; appended TIMEOUT/DISK_FULL/NOT_IMPLEMENTED/UNAVAILABLE; added allocator interface and struct header; platform/jobs/crypto split into own headers |
| `include/bbf/bbf_core.h` platform section | **ADOPTED (G0, changed)** | `include/bbf/bbf_platform.h` | adds condition variable, disk space, fault-injection seam; impl ported in A1 |
| `include/bbf/bbf_core.h` jobs section | **ADOPTED (G0, changed)** | `include/bbf/bbf_jobs.h` | same semantics (NULL-safe, publication on done); adds event wait (no idle spin, R1) and TIMEOUT; impl ported in A1 |
| `include/bbf/bbf_module.h` | **ADOPTED (G0, unchanged ABI)** | `include/bbf/bbf_module.h` | `BBF_MODULE_ABI 1`, descriptor and host table byte-compatible; adds negotiation helper declarations |
| `include/bbf/bbf_registry.h` | **ADOPTED (G0, changed)** | `include/bbf/bbf_host.h` | A/B/C/D unload contract verbatim; module states + NOT_IMPLEMENTED; trust handshake hook with D; impl ported in A1 |
| `include/bbf/bbf_caps.h` media/asr/director/template tables | **DEFERRED** | — | old Director 1bb1044 / static ASS fixture; final tables come with Phase 05/06 engines. Replaced by capability discovery API `include/bbf/bbf_caps.h` |
| `include/bbf/bbf_pkg.h` | **ADOPTED (G0, contract only)** | `include/bbf/bbf_pkg.h` | query/install/remove/trust subset; D implements from `src/core/bbf_pkg.c` + `bbf_archive.c` in G1 |
| `include/bbf/bbf_project.h`, `bbf_sync.h` | **ADOPTED (G0, contract subset)** | `include/bbf/bbf_storage.h` | scope, transaction, revision, outbox subset; C implements from `bbf_project.c`/`bbf_sync.c` in G1 |
| `include/bbf/bbf_app.h` | **ADOPTED (G0, changed)** | `include/bbf/bbf_app.h` | composition root; settings moved to `bbf_settings.h` |
| `include/bbf/bbf_tz.h`, `src/core/bbf_tz.c` | DEFERRED | — | needed by C/B for calendar display; decide owner in G1 (proposed A `src/core/`) |
| `src/core/bbf_util.c` (status names, SemVer, hex, uuid) | **ADOPTED (G0, partial)** | `src/core/bbf_status.c`, `src/core/bbf_version.c` | status names + SemVer compare/satisfies ported; reformatted, behaviour kept |
| `src/core/bbf_platform.c` | PLANNED A1 | `src/platform/` | Win32 + POSIX seam; add condvar, disk space |
| `src/core/bbf_jobs.c` | PLANNED A1 | `src/core/bbf_jobs.c` | replace sleep polling with condition variable (R1) |
| `src/core/bbf_registry.c` | PLANNED A1 | `src/core/bbf_host.c` | thread-affinity assertion (R3), trust handshake |
| `src/core/bbf_l10n.c` | PLANNED B (G1) | `src/ui/` | UI string catalogs belong to B |
| `src/core/bbf_net.c` | PLANNED A1 | `src/platform/bbf_net.c` | loopback policy kept; WinHTTP transport added |
| `src/core/bbf_pkg.c`, `bbf_archive.c` | PLANNED D (G1) | `src/packages/` | — |
| `src/core/bbf_project.c`, `bbf_sync.c` | PLANNED C (G1) | `src/storage/` | — |
| `src/core/bbf_app.c` | PLANNED A1 | `src/app/` | — |
| `tests/bbf_echo_module.c` | **ADOPTED (G0, changed)** | `tests/fixtures/test_module/bb_test_module.c` | statically linked negotiation fixture in G0; DLL build + lifecycle cases in A1 |
| `tests/bbf_tests.c` T-series | PLANNED per owner | `tests/core`, `tests/storage`, `tests/packages` | split by owner; E reviews coverage |
| `src/modules/**`, `apps/**`, `tests/bbf_e2e.c`, `bbf_director_check.c`, `scripts/fetch_models.ps1`, `docs_runtime/**` | **NOT TRANSFERRED** | — | old Director/ASS fixture, models, Lab UI and QA tooling; no engines in Phase 02 core |
| `cmake/BBFDeps.cmake` pins | **ADOPTED (G0, lock only)** | `cmake/BBDepsLock.cmake` | identical URLs + SHA-256; fetch gated by `BB_FETCH_DEPS` (OFF at G0) |
| `.github/workflows/phase01r-e-unified-foundation.yml` | **ADOPTED (pattern)** | `.github/workflows/phase02-build.yml` | MSYS2 UCRT64 setup pattern, evidence layout; no engines, no models |

## PR #4 Media/CUI (@ `0aa0039`)

| Source | Disposition | Notes |
|---|---|---|
| `spikes/native_media/patches/cui/0001-textarea-rtl-shaping.patch` (BB-CUI-001) | PLANNED B (G1) | transferred with CUI pin `0b8113f89134d5fc6771d4e97c1be76959261a81`; hash unified before release |
| `spikes/native_media/patches/cui/0002-image-update-no-redraw-in-frame.patch` (BB-CUI-002) | PLANNED B (G1) | as above |
| `spikes/native_media/ffmpeg/deps.lock` | NOT TRANSFERRED (Phase 06) | media is an optional package, not core |
| `src/ui/bb_design.c` | REFERENCE for B | design tokens now come from `docs/design/DESIGN_TOKENS.json` (frozen) |

## Third-party pins (single lock; see `cmake/BBDepsLock.cmake`)

| Component | Version | Source SHA-256 | License | Phase 02 use |
|---|---|---|---|---|
| SQLite amalgamation | 3.54.1 (3540100) | `0a9c8e34352dad46006aa82836d5383bff9dc6bc9ce5a60553c05aa30e6ad1f9` | public domain | C storage |
| cJSON | 1.7.18 | `3aa806844a03442c00769b83e99970be70fbef03735ff898f4811dd03b9f5ee5` | MIT | shared JSON |
| miniz | 3.0.2 | `ada38db0b703a56d3dd6d57bf84a9c5d664921d870d8fea4db153979fb5332c5` | MIT | D archives |
| Monocypher | 4.0.2 | `38d07179738c0c90677dba3ceb7a7b8496bcfea758ba1a53e803fed30ae0879c` | BSD-2-Clause OR CC0-1.0 | signature verify |
| CUI | `0b8113f89134d5fc6771d4e97c1be76959261a81` + BB-CUI-001/002 | git commit | MIT (embeds Inter/Geist/Lucide) | B shell |
| Vazirmatn | 33.003 | `0a9afd41967e6f57096a56a181a23f81a2b999b62f1f2a4e4b26736580854fdb` | OFL-1.1 | UI font |
| Inter | 4.1 | `9883fdd4a49d4fb66bd8177ba6625ef9a64aa45899767dde3d36aa425756b11e` | OFL-1.1 | UI font |
| @hugeicons/core-free-icons (Stroke Rounded) | **4.4.0** (upstream `4fd1c2d5572f832eb908d401ca95a18013069abf`; 182 semantic ids + 16 mirrored = 198 glyphs) | tarball `c69dae55981a6316bcfe90037dc54dab008367d032344930d1f021a3c691c3d1`; font `f2593f18d41417f4283964104457eb7162332d050cd095f35a1d44541027ac20` | MIT | B icon font (PH02-DEC-021; UI PR #14 @ `28ddfd8`; pins in `assets/ui/icons/HUGEICONS.lock`) |
| lucide-static (superseded) | **0.468.0** (approved icon subset, 272 icons) | tarball `d87c47325f0b2ac3ad2d6f056889da32b8f1216eafe4ed6534bc02786effe8cc` | ISC (+MIT Feather-derived) | historical (PH02-DEC-005, superseded by PH02-DEC-021); removed from the lock after PR #14 integrates |
| cgltf, stb_image_write | PR #6 pins | — | MIT | **NOT in core** (Director, Phase 05) |
