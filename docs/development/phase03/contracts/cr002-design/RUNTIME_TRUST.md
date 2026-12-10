# D2 — Shared executable runtime trust and lifecycle

Status: PROPOSAL (design only). One host-owned mechanism for every native byte that is mapped into the Blueberry process:
engine modules (existing), their package-local libraries, shared runtime libraries (FFmpeg, ONNX Runtime + VC++ runtime,
Director GPU backend) and provider plugins. Reuses the package manager as the **only** trust authority (N-12) and the
host as the **only** loader. Declarations: [CONTRACT_DELTA.md](CONTRACT_DELTA.md) §5–§7.

## 0. Trust scope (Amendment C, owner 2026-12-10)
This mechanism establishes **package identity, verified loading, dependency integrity and lifecycle ownership**. It is
**not a sandbox for arbitrary untrusted native code**: once mapped, a verified library runs with the full rights of the
Blueberry process (memory, files, network APIs, threads); a malicious *signed* package is out of scope and is governed by
signing policy (DEC-009) and review. Consequences: (1) every executable package or runtime whose bytes or manifest
identity change receives a **new immutable package version** (the package manager never accepts changed bytes under an
existing id@version; RT-5); (2) the shared VC++ runtime package (OD-4) is approved as an architectural direction, **not**
as redistribution clearance; (3) the mapping audit detects unexpected images at load time only, it does not confine what
mapped code does later.

## 1. Requirements and where they come from

| ID | Requirement | Source |
|---|---|---|
| RT-1 | Every mapped native byte is verified by the single pm owner immediately before mapping, against a signed inventory under the current trust store | N-12; Director F8 req. 1; QA #54 cond. 1 |
| RT-2 | Verification and mapping are one act: the verified file cannot be written, renamed, deleted or replaced until it is mapped and for as long as it is mapped | A03 R1 (entry); QA-N12-1; Semantic F10 |
| RT-3 | A runtime library is never a module, never gets a descriptor, is never mapped by module discovery; an attempt to `load` it fails closed | Director F8 req. 2; Media §6.3; GH §7.3 |
| RT-4 | The consumer never learns a store path and never maps code itself | Director F8 req. 3 (strengthened: "a verified filesystem path alone is insufficient") |
| RT-5 | Exact identity: runtime id, version, manifest SHA-256 and the consumer's exact dependency binding | pkg_engine.c "bound"; QA #54 cond. 3 |
| RT-6 | Dependency closure is complete and unambiguous: every non-system import resolves to a verified closure file; VC++ runtime is never assumed installed; no System32 name is shadowed unless the owner approves a named exception | Semantic F15; Director QA cond. 2 (Mesa) |
| RT-7 | No process-wide search-path mutation (`AddDllDirectory`, `SetDllDirectory`, PATH, CWD); no `LOAD_WITH_ALTERED_SEARCH_PATH` | Media §6.2 replaced; Director C-07 replaced |
| RT-8 | No remove / upgrade / rollback / install-over of a runtime while it is mapped; pinned-for-process runtimes change only at restart | QA #54 cond. 4; Media §6.9; GH §8 |
| RT-9 | Teardown order: consumer quiesces (joins its threads, releases runtime objects) → module `destroy` → host unmaps module → host releases runtime leases (unmaps runtime unless process-pinned) → pm lease released | Director F8 req. 6; Media §6.5 |
| RT-10 | One mechanism for Media, Director GPU, Semantic ORT and future runtimes; no engine-specific trust authority | task D2 |

## 2. Package model

### 2.1 Kinds and classes (unchanged vocabulary)
- `native_module` / `media-component` / `director-engine` / `asr-runtime` (existing kinds, class NATIVE): **engine module
  packages** — `entry` = the module DLL exporting only `bbf_module_entry`; signed `engine.manifest.json` (CR-D2).
- `runtime` (class NATIVE): **runtime library package** — defined by this design. Never a module.
- `hw-accel` (class NATIVE): treated exactly as `runtime` (no separate rules).

### 2.2 Runtime library package (`kind: runtime`)
Package manifest schema 1 is kept. For kind `runtime`, `entry` MUST name `runtime.manifest.json` (a non-binary file in the
signed inventory). Effect: an older host or package manager that still treats `entry` as a module binary fails closed
(`LoadLibrary` of a JSON file fails; a 1.5 pm refuses `native_entry*` on kind `runtime` with `BBF_E_INCOMPATIBLE`).
`module_abi` stays present (schema 1) and must equal 1.

Signed runtime manifest (`blueberry.runtime_manifest.v1`, payload root, listed in the signed inventory, re-hashed at every
lease):

```json
{
  "schema": "blueberry.runtime_manifest.v1",
  "runtime_id": "runtime.ffmpeg-min",            // == package id
  "version": "8.1.4-bb.4",                       // identical to the package version
  "platform": "windows-x64",
  "libraries": [                                 // load order; every file in the signed inventory, binary-named
    { "path": "bin/avutil-60.dll",     "role": "library" },
    { "path": "bin/swresample-6.dll",  "role": "library" },
    { "path": "bin/swscale-9.dll",     "role": "library" },
    { "path": "bin/avcodec-62.dll",    "role": "library" },
    { "path": "bin/avformat-62.dll",   "role": "library" }
  ],
  "interface": null,                             // or {"library": "bbss_ort.dll", "symbol": "bbss_get_provider", "abi": "bbss@3"}
  "system_imports": ["kernel32.dll", "bcrypt.dll", "user32.dll"],  // the ONLY non-closure imports allowed (System32)
  "unload_policy": "process",                    // "lease" | "process"
  "shadows_system": [],                          // System32 base names this closure replaces; must be empty unless owner-approved (OD-7)
  "provenance": { "upstream": "...", "authenticode": { "onnxruntime.dll": "Valid/Microsoft" } }   // recorded, not trust
}
```

Rules (checked by the package manager at **install** and again at every **lease**, never cached):
1. `runtime_id`/`version`/`platform` identical to the signed package manifest; every `libraries[].path` is in the
   inventory, unique by **case-folded base name**, and every binary file of the inventory is listed (no unlisted code in
   a runtime package; `bbf_extract_zip_safe` refuses executables in non-native classes already).
2. **Closure check** (pm, PE import parsing at install; the same rule as Semantic J02 `runtime_closure.py`, made
   normative): every import and delay-import of every listed library is either (a) a listed library of this package,
   (b) a listed library of a runtime package this package depends on with an **exact bound version**, (c) an API set
   (`api-ms-win-*`, `ext-ms-win-*`), or (d) a name in `system_imports` that is **not** a Visual C++ runtime name
   (`vcruntime*`, `msvcp*`, `concrt*`, `vccorlib*`, `ucrtbase*d`) — those are never "system". Anything else →
   `BBF_E_DEPENDENCY` at install, nothing installed.
3. No listed base name may equal a System32 DLL name unless it is in `shadows_system` **and** the owner has approved that
   exception for that package id (OD-7). Default: refused (`BBF_E_UNSAFE`). This forbids the Mesa-beside-backend layout
   for product packages.
4. `interface` (optional): the one library and exported symbol the consumer may obtain through
   `runtime_symbol()`; `abi` is a consumer-private interface id (e.g. `bbss@3`, `bb3d_gpu@2`). A runtime without
   `interface` exposes symbols of any listed library by name (FFmpeg-style link-time consumers need none: their imports
   bind to the preloaded images).

### 2.3 How consumers declare runtimes (no new trust input)
- **Load-time runtime** (the module's imports need it; Media → FFmpeg): a package-manifest **dependency** on the runtime
  package with an exact constraint (`=8.1.4-bb.4`); pm records it as "bound" at install (existing N-12 rule). The host
  acquires it **before** mapping the module.
- **On-demand runtime** (an optional companion the engine opens later; Director GPU backend, Semantic ORT provider):
  engine manifest `optional_packages[] {package_id, purpose: "runtime"}` (existing vocabulary) **plus** the exact version
  binding rule below. The engine asks for it through `services->runtime_acquire` (CONTRACT_DELTA §6); the host refuses
  any id the calling module's signed engine manifest does not list.
- Direction (Director F8 req. 4 kept): the companion runtime package may itself depend on the exact consumer version
  (`bb.director.gpu.r3d 0.5.2 → bb.director =0.5.2`); pm verifies both directions at lease time ("bound pair"). A missing,
  refused or mismatched optional runtime is reported to the engine as `BBF_E_UNAVAILABLE` / `BBF_E_VERIFY` /
  `BBF_E_DEPENDENCY`, and the engine falls back truthfully (Director: CPU; Semantic: Rules with `fallback_reason`).

## 3. Verified loading — the one sequence

All steps run in the host; steps marked **pm** run inside the package manager under the N-12 owner/serialiser, reached
only through the size-gated `bbf_trust_gate` members of CONTRACT_DELTA §7.

```
lease_runtime(consumer_pkg, runtime_id):
 1 pm  resolve: runtime_id must be a bound dependency (load-time) or a listed optional runtime (on-demand) of the
       consumer's ACTIVE verified version; exact bound version installed, state "installed", not INDETERMINATE, not
       fenced; signature re-verified under the CURRENT trust store (class native permitted, unrevoked, in window)
 2 pm  read runtime.manifest.json THROUGH a held handle; hash == inventory; parse + rules §2.2 (1,3,4)
 3 pm  for each library in load order: open with deny-write/deny-delete sharing (Windows FILE_SHARE_READ only; Linux
       O_RDONLY + identity), hash THROUGH THE HANDLE, compare size + SHA-256 with the signed inventory; any mismatch:
       version marked broken (DEFINITIVELY INVALID), every handle closed, BBF_E_VERIFY
 4 pm  recursive: runtime dependencies of this runtime (exact bound) are leased first (depth ≤ 4, cycle → BBF_E_DEPENDENCY)
 5 pm  register the lease {lease_id, runtime_id, version, manifest_sha256, consumer, files[] (handle, identity, sha256)};
       the id is now "in use" for remove/rollback/install/import (RT-8)
 6 host base-name registry (process-wide, host mutex): for each library base name already mapped from ANOTHER identity
       (different package/version/sha) → release lease, BBF_E_CONFLICT ("ambiguous dependency resolution"); same identity
       → reuse the mapping (refcount)
 7 host map each library in load order from the held handle's canonical final path (bbf_file_load_path), with
       LoadLibraryExW(path, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32) — closure imports bind to the images already mapped by
       base name, everything else can only come from System32
 8 host mapping audit: snapshot of process modules before/after step 7; every newly mapped image must be either a file
       of this lease (volume + file id equal to the held handle) or a System32 / API-set image; otherwise unmap what this
       step mapped, release, BBF_E_VERIFY ("unexpected image mapped")
 9 host return an opaque bbf_runtime_lease to the consumer (never a path)
```

Engine modules use the **same** primitives (§3 steps 3, 7, 8) for their own package-local libraries, with two changes
to the accepted A03 behaviour (both additive and stricter):
- the activation lease of a module package keeps **every** binary handle open for the whole load generation (today:
  released at the descriptor check), so a package-local dependency cannot be renamed/replaced while mapped or before a
  delayed load;
- `bbf_dl_open` for modules uses `LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32` (drops
  `DEFAULT_DIRS`: application directory and `AddDllDirectory` entries) and is followed by the mapping audit. Load-time
  runtimes are leased and mapped (§3 steps 1–8) **before** the module DLL, so its imports (`avformat-62.dll`, …) bind to
  verified images and the module directory contains only its own verified files.

Linux (CI only; product is Windows-first): `dlopen(RTLD_NOW|RTLD_LOCAL)` of `/proc/self/fd/N` per library in load order,
`DT_NEEDED` closure checked at install, `LD_LIBRARY_PATH` ignored by the host (documented limitation: glibc resolves
`DT_NEEDED` by soname against already-loaded objects first, which the preload order relies on).

## 4. Ownership, accounts and the lifecycle state machine (Amendment A, owner 2026-12-10)

### 4.1 Five separate accounts (per module load generation unless stated)
| # | Account | Counted by | Blocks unload check? | Released by |
|---|---|---|---|---|
| 1 | active calls and jobs | host (`calls` = host-dispatched calls in flight) + job pool (`bbf_jobs_active`) | **yes** | call return / job end |
| 2 | outstanding result buffers | the module (`active_work()`, frozen contract) | **yes** | consumer releases / `free_mem` |
| 3 | instance-owned asset and runtime references (leases obtained through `services` by the instance) | host (`inst_assets`, `inst_runtimes`) | **no** — they are legitimately released by `destroy()`; counting them would make destroy unreachable (circular shutdown) | the instance (`asset_release`/`runtime_release`), at the latest inside `destroy()`; leftovers after `destroy()` are force-released by the host and logged as a contract violation |
| 4 | module-load-generation leases (activation lease of the module package incl. all its binaries; load-time runtime leases) | host | no (they exist exactly as long as the mapping) | host, after `FreeLibrary` + unmap check |
| 5 | process-pinned runtime mappings (`unload_policy: "process"`) | host base-name registry | no | never during the process; their pm lease is released only by `bbf_host_free` |

### 4.2 State machine (main thread; `bbf_host.c`)
```
READY/BUSY --unload requested--> QUIESCING   new calls/jobs/require refused (BBF_E_STATE); cancel flags + cancel_all
QUIESCING  --accounts 1 and 2 reach 0--> DRAINED
QUIESCING  --timeout--> BUSY (stays loaded, pointers valid; existing BBF_E_TIMEOUT rule)
DRAINED    --> DESTROYING: destroy() (instance releases account 3)
DESTROYING --> force-release leftover account-3 references (logged), then FreeLibrary(module) + unmap check
           --> release account 4 (activation lease; load-time runtime leases: refcount -1; images whose refcount reaches 0
               and whose policy is "lease" are queued for unmapping)
           --> REAP: unmap queued runtime images in reverse load order (main thread), then release their pm leases
           --> INSTALLED (or FAILED when the unload was a quarantine unload)
```
- **Worker-thread release never unmaps.** `runtime_release`/`asset_release` from any thread only decrement counts and
  close handles; a runtime image whose count reaches 0 is put on the reaper queue. The reaper runs on the main thread in
  `bbf_host_refresh`, `bbf_host_unload*`, `bbf_host_load` and `bbf_host_free`.
- **Quarantine.** An invalid result (CONTRACT_DELTA §3) marks the module QUARANTINED at once: `bbf_host_engine_call`,
  `bbf_host_submit` and `bbf_host_require` refuse it (`BBF_E_STATE`) from that moment. The unload happens only through the
  normal idle path (`bbf_host_refresh` → `unload_if_idle`): never while accounts 1 or 2 are non-zero; account 3 is released
  by destroy as above. The module then ends FAILED (retry allowed after an explicit load).
- `bbf_host_free` drains every module through the same machine, then releases process-pinned pm leases (images stay
  mapped until process exit).

## 5. Comparison: runtime-kind proposal vs actual Media package design

| Aspect | Director F8 option A (P) | Media package design (I, PH06-G0x) | Recommended (this design) |
|---|---|---|---|
| Package kind | `runtime`, never module-loaded | `runtime.ffmpeg-min`, kind runtime, but `entry` = `bin/avutil-60.dll` (schema 1 forces an entry) | kind `runtime`; `entry` = `runtime.manifest.json` |
| How the consumer gets it | host service `runtime_path()` returns the verified **path**; engine `LoadLibraryExW(…, LOAD_WITH_ALTERED_SEARCH_PATH)` | host `AddDllDirectory(<runtime>\bin)` + `SetDefaultDllDirectories`; module imports resolve through the process search path | host leases + maps the closure from held handles; on-demand consumers get an opaque lease + `runtime_symbol()`; load-time consumers bind by name to preloaded images |
| Replacement between verify and map | open (path handed over) | open (directory search, nothing held) | closed (held handles for lease lifetime + mapping audit) |
| Dependency ambiguity | open (`opengl32.dll` beside backend wins over System32) | open (any DLL in an added directory, process-wide, for every later load) | closed (System32-only search, base-name registry, no shadowing by default) |
| In use / removal | "loaded query must cover runtimes" (QA) — not designed | process pinning, updates at restart (documented, not enforced by pm) | lease → loaded query → `BBF_E_BUSY`; `process` policy enforced |
| Trust authority | pm (`bbf_pkg_native_entry`) | pm signature at install only; nothing at load | pm at every lease (RT-1) |
| Verdict | direction right, mechanism insufficient (path) | packaging split right, loading mechanism unacceptable for product | **one consistent solution: runtime library packages leased and mapped only by the host** |

Required package changes (owner/D, after adoption; no change here): re-issue `runtime.ffmpeg-min` as a new immutable
version with `runtime.manifest.json` and resolve QA-N4 (exactly one `8.1.4-bb.x` build published); `module.media` →
new version depending `=` that version; `bb.director.gpu.r3d` re-issued as kind runtime with
`interface {library: bb3d_gpu_r3d.dll, symbol: bb3d_gpu_get_backend, abi: bb3d_gpu@2}` and **without** Mesa (OD-7);
Semantic ORT bundle becomes a runtime package (§6).

## 6. Engine-specific application

| Consumer | Runtime | Mode | Policy | Notes |
|---|---|---|---|---|
| Media (`bb.media`) | `runtime.ffmpeg-min` (avutil, swresample, swscale, avcodec, avformat; avfilter/encoders for render later) | load-time dependency | `process` | replaces Media §6.2; §6.9 pinning kept; `render@1` will lease the same runtime identity (shared mapping via the registry) |
| ASR (`bb.asr`) | none (tinyasr linked statically) | — | — | models are assets (ASSET_RESOLUTION.md) |
| Director (`bb.director`) | `bb.director.gpu.r3d` (`bb3d_gpu@2`) | on-demand optional companion | `lease` | still **disabled**: F4 GPU memory NO-GO and TB-012 physical GPU not waived; the mechanism is accepted with a test runtime only. Mesa/llvmpipe is an engineering-only CI device, never a product package unless OD-7 approves it |
| Subtitle (`bb.subtitle`) + private Semantic | `runtime.semantic-ort` = `bbss_ort.dll` (interface `bbss@3`) + `onnxruntime.dll` 1.32.0 + VC++ `vcruntime140.dll`, `vcruntime140_1.dll`, `msvcp140.dll`, `msvcp140_1.dll` | on-demand optional companion | `lease` (ORT retention ~70 MiB block is stable, QA #58 §5) | **blocked** pending model quality, trust and legal acceptance (OD-5, OD-6); Rules path needs no runtime. The J02 `bbsem-runtime.json` load order and closure rules become the signed `runtime.manifest.json`; its Authenticode results become `provenance` (not trust); the engineering gate `BBSEM_ENGINEERING_RUNTIME` stays the only way to load an unsigned bundle and is compiled out of product builds |
| VC++ runtime | inside each runtime closure that needs it (app-local copies) **or** a shared `runtime.vcredist-x64` runtime package depended on with an exact version | load-time of the runtime | `process` | two runtimes shipping different VC++ builds would collide on base names → §3 step 6 refuses the second. Recommendation OD-4: one shared `runtime.vcredist-x64` package, exact-bound by every runtime that needs it |

## 7. What is explicitly forbidden after adoption (normative)

1. `LoadLibrary*`/`dlopen` by an engine or private component of anything except through `services->runtime_*`
   (static check in each engine's CI: import table of the module DLL must not reference `LoadLibrary*`, `LdrLoadDll`,
   `AddDllDirectory`, `SetDllDirectory*`, `SetDefaultDllDirectories`; exceptions require an OD).
2. Any host or engine use of `AddDllDirectory`, `SetDllDirectory`, PATH, CWD or `LOAD_WITH_ALTERED_SEARCH_PATH`.
3. A runtime handed to a consumer as a path; a runtime mapped by module discovery; a dummy `bbf_module_entry`.
4. Engine-side trust decisions (own manifests, Authenticode checks, signature checks) treated as authorisation.
5. Mapping any file not covered by a live pm lease.

## 8. Failure semantics

| Case | Status | State after |
|---|---|---|
| runtime not installed | `BBF_E_UNAVAILABLE` (Amendment B: a runtime is unavailable) | nothing leased |
| runtime not a declared load-time dependency or optional companion of the consumer | `BBF_E_FORBIDDEN` | nothing leased |
| exact bound version missing or different | `BBF_E_DEPENDENCY` | nothing leased |
| INDETERMINATE (trust not ready) | `BBF_E_STATE` | untouched, not broken |
| signature/inventory/manifest mismatch | `BBF_E_VERIFY` (version marked broken) | nothing mapped |
| closure/shadowing violation found at lease | `BBF_E_UNSAFE` | nothing mapped |
| base-name conflict | `BBF_E_CONFLICT` | nothing mapped by this lease |
| unexpected image mapped (audit) | `BBF_E_VERIFY` | lease's own mappings undone; if an image cannot be unmapped (a library pinned itself), the host marks the process "tainted", refuses further runtime leases and asks for restart |
| pm owner busy | `BBF_E_BUSY` (main thread never waits; job threads wait ≤ min(deadline, 2 s)) | nothing leased |
