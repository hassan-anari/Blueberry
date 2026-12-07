# Core-only distribution, optional packages and in-app updates

Owner direction, 2026-12-07. Normative supplement to Architecture Freeze F02/F11 and BB-CORE-015/017/018/019. Implementation NOT STARTED; no live release created. Reuse shared Foundation package trust and job manager; do not build a second package system or add a heavyweight updater runtime.

## D01 — Lightweight installation

The initial Windows x64 download is a **Core-only** artifact. Ship only the native host, CUI shell, FA/EN UI fonts/icons, required lightweight storage/network/security/update support, basic workspace and package registry, and minimal UI placeholders. Do not bundle FFmpeg, ASR engines/models, semantic model, subtitle compositor, full template catalog, 3D CPU/GPU engines, large asset/material libraries, optional language packs, hardware extras, dev tools, benchmark weights, QA or competing engines in the initial installer. Lightweight feature navigation/clients and manual workflows remain usable without optional native engines. Shared dependencies are installed once where required, not duplicated in every package. No WebView or bundled scripting runtime for updates.

| Package group | Installation trigger / boundary |
|---|---|
| Media runtime | User opens a media feature requiring decode/waveform/export; shared minimal FFmpeg installed once |
| Persian transcription | Explicit install when transcribing; tinyasr runtime and v1.5 model; media dependency only when needed |
| Subtitle renderer | Explicit install when opening Studio; reuse media; minimal included styles within Studio package; extra templates/fonts independently optional |
| Semantic enhancement | User opts into ShenavaSanj; Rules default; model separate |
| Director | User chooses 3D scene editing; CPU renderer and required minimal geometry/material base; additional assets and R3D GPU separate |
| Language/resource packs | User installs only needed capability/version; no additional operational languages required in V1 |
| AI/Discovery/Instagram clients | Lightweight shell/client integration, remote service eligibility gates; no mandatory local cloud model |
| V2/future | Disabled, no executable or assets shipped for those features |

These are logical boundaries, not one DLL per button. Resolve a minimal transitive dependency closure; avoid fragmentation. Maintain the earlier proposed engineering budget core ZIP <=5 MB / installed <=20 MB, idle UI WS <=50 MB, near-zero idle CPU as goals, not guaranteed final sizes. Foundation feasibility core ~3.34 MB ZIP /14.4 MB installed is reference evidence only; signing/updater/production features add size. Measure actual download/installed bytes, resident modules and RAM separately.

## D02 — User-triggered install and lifecycle

A user opening a missing capability sees a clear, visual Install action, description, required/optional resources, actual incremental compressed and disk size (deduplicated dependencies), availability and retry/offline import. Download only after explicit user action/confirmation; no background prefetch of optional modules or models, no first-launch bulk download. Already cached valid content reused. Show progress, cancel/pause where supported, verification, failure and retry in same shared Job Center. No silent install. Verify trusted signed manifest, SHA-256, dependency/API/OS/arch compatibility and safe paths; stage then activate atomically. Keep installed resources usable offline. Lazy load on use; release memory/handles when idle or closed safely; downloaded does not mean loaded. Uninstall with affected-project/dependency warning; keep pinned versions or require explicit migration, never remove referenced data automatically.

Package manifest includes ID/version/kind/capability/locale/platform/arch/min-max supported core ABI, exact or compatible dependencies, sizes, hashes, source, signing class, license, release provenance. Independent SemVer for core, native modules, data packs, API/ABI and schema; not forced into one global version. Preserve exact model/template/material/scene pins and support compatible older references. No arbitrary executable code from data-only packs. Use one registry and shared dependency closure.

## D03 — GitHub Releases is the release/update source

Core application updates must be downloadable and installable **inside Blueberry**, without the user visiting GitHub or manually replacing files. GitHub Releases, not ephemeral Actions artifacts or raw branch contents, is the canonical publication source for the core and first-party released module catalogs/assets. CI produces release assets from approved pinned source, records provenance, hashes and signatures; publication requires separate owner release approval. No release publication in ordinary PR CI.

The current repository hassan-anari/Blueberry is public (GitHub metadata verified 2026-12-07). Public release discovery can use GitHub REST API without an embedded secret; if distribution repository/visibility changes, use an owner-approved public release repository or authorized distribution service. Never embed a personal access token or publisher signing key in the desktop app. Do not expose restricted assets, user files, or model weights without redistribution rights. Large or separately licensed data may be referenced by signed catalog to approved content sources; GitHub Releases remains the authoritative catalog/version channel. No alternate mirror selected; support offline import and clear network errors rather than assuming permanent reachability.

Reference API: https://docs.github.com/en/rest/releases/releases and https://docs.github.com/en/rest/releases/assets . Proposed implementation: stable channel by default, select compatible published release (ignore draft/prerelease unless explicit future opt-in), compare SemVer against installed version, use asset URL from metadata, authenticated-by-signature manifest rather than relying solely on release tag or transport. Check asynchronously, cache metadata/ETag, respect rate limits, bounded retries/backoff and no mandatory startup network check. Check once per reasonable interval (proposed daily) and manual Check for updates. No silent forced restart or forced optional download. Use existing small HTTPS stack. Proposed default: automatic version check, user-controlled Download & Install; update can stage in background after approval and apply at safe restart. Exact cadence/channel policy subject to implementation review.

Example release layout (naming proposal, not existing assets):
- v1.2.0: Blueberry-core-win64.zip or signed installer, signed release-manifest.json + signature, checksums, notes.
- Signed package-catalog.json + signature: independent native/data package versions and URLs, sizes, exact dependency and ABI contracts.
- Versioned module assets, e.g. bb.media@1.2.0-win64.zip; unchanged assets reused, no full suite re-download.
 
## D04 — Update transaction and recovery

1. Query/cache release metadata asynchronously. Compare signed version/build/channel/OS/arch; select correct compatible artifact, not lexicographic tag order or source-code ZIP. Show installed/available version, notes, size and compatibility impact.
2. On user approval download to staging; resume/retry where safe; preflight free space; verify signature against embedded trusted public keys, hash, file size, source/manifest and package path constraints. Reject tampered/incompatible/replayed or unexpected downgrade releases; signed last-known-good local rollback is a separate recovery operation.
3. Before activation, save projects and durable jobs; finish or explicitly cancel active native jobs; resolve installed module compatibility. Never overwrite loaded DLL/EXE or restart while user work/exports are active. Stage verified updater/helper or installer, exit cleanly and activate versioned files transactionally.
4. Launch new core and run health check; preserve previous known-good version until healthy. Back up DB before incompatible migration, and ensure rollback includes compatible data or safe recovery (not only swapping executable). On failed install/start, restore previous usable core and data, show precise recovery status. Persist outcome and avoid retry loops.
5. Core and modules can update independently. ABI mismatch remains disabled with clear install/update action, no blind force-update of all packs. Older pinned content retained. User can postpone, and offline installed features continue without checking. Retired/revoked security releases handled by explicit signed policy without deleting projects.

Trust: TLS plus signed release/catalog manifest and payload hashes, separate native and data signing classes, key rotation/revocation/replay policy, Authenticode release signing plan. CI test keys never trusted by production. GitHub release metadata/checksum alone is not sufficient publisher authenticity. No credentials in artifacts. 
   
## D05 — UI coverage and acceptance
Existing route IDs: SET-02 (available/installed packages), OV-05 (contextual install), OV-03 (jobs), SET-05 (About/version/check/update/restart/recovery), WEB-01 (first install), SYS-01 (core/version/ABI contract). Existing 267-feature inventory remains intact; refine BB-CORE-015/017/018/019 and BB-SUB-007/TPL-004 acceptance through this supplement. No extra desktop page required.

Phase 02 must implement and test the core/package/update contracts using controlled release fixtures and signed test payloads: clean core starts offline; optional packages absent until user requests; dependency reuse; failed/cancelled download no partial activation; package pin/rollback; unsupported arch/ABI; bad signature/hash/path/replay; GitHub unreachable/rate limit; no credentials; update detection and safe restart; active-job deferral; failed health check and migration rollback; old data intact; actual installed artifact size and idle RAM. Phase 09 must validate real published GitHub release upgrade on clean supported Windows, actual signing authority, interrupted network/disk failures and recovery, without silently claiming successful live release based on mock CI. Publishing and release gates G11/G13 stay open. Final updater/helper choice, signing keys, rollout/channel rules, installer format and exact release asset names remain decisions for implementation. No new standalone feasibility loop.
