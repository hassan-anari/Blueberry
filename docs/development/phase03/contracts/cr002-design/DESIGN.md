# PH03-CR002-D01 — coordinated native engine interop, executable runtime trust and verified asset resolution

Status: **OWNER-APPROVED (OD-1…OD-12 with Amendments A–C; OD-13 not approved) — implementation PH03-CR002-I01 in progress** on `phase03/cr002-implementation` (design record: PR #62 `53c92ec`). Owner: A-CORE (interface), with D-PACKAGES
(trust authority, N-12) and the engine owners G-MEDIA, H-ASR, GH-MEDIA-ASR, I-SUBTITLE, J-SEMANTIC, M-DIRECTOR as consumers.

This document set **extends and reconciles** [`PH03-CR-002.md`](../PH03-CR-002.md) ("native engine interop — PREPARED, NOT
ENABLED"). It does **not** change that file or its status: CR-002 stays *DRAFT / PREPARATION ONLY* until the owner accepts
or reshapes this design. Nothing here is implemented; no header, schema, package, trust store, catalogue, signing key,
workflow or engine source is changed by this branch.

| Document | Content |
|---|---|
| DESIGN.md (this) | scope, evidence base, accepted architecture that is preserved, decisions at a glance, threat model |
| [CONTRACT_DELTA.md](CONTRACT_DELTA.md) | D1 — exact proposed declarations, layouts, negotiation and compatibility reasoning |
| [RUNTIME_TRUST.md](RUNTIME_TRUST.md) | D2 — one host-owned trust/lifecycle mechanism for executable runtimes and their dependency closure |
| [ASSET_RESOLUTION.md](ASSET_RESOLUTION.md) | D3 — one active, verified asset-selection interface (packs, fonts, templates, models) |
| [INTERFACE_RECONCILIATION.md](INTERFACE_RECONCILIATION.md) | D4 — ownership boundaries and the classification of every open interface requirement |
| [IMPLEMENTATION_PLAN.md](IMPLEMENTATION_PLAN.md) | D5 — dependency-ordered rollout |
| [ACCEPTANCE_MATRIX.md](ACCEPTANCE_MATRIX.md) | D5 — independent acceptance cases |
| [OWNER_DECISIONS.md](OWNER_DECISIONS.md) | decisions the owner must take (with a recommendation each) |
| [HANDOFF.md](HANDOFF.md) | checkpoints, inputs, exact next action |

## 1. Frozen inputs and evidence base

Starting point: `d9d12f0e58016af39d41163994aaa6e20c5571d1` (`phase03/integration-candidate`, contract **1.4.0** adopted by
INT01 commit `33d235a`; module ABI 1, core API 1, `bbf_trust_gate.abi` 1 unchanged).

Evidence is classified as **A = accepted** (independent QA verdict GO on the exact executable), **I = current
implementation** (on a branch, not, or not yet, accepted) and **P = proposal** (text only). Remediation branches whose
heads post-date their QA are **I**, never **A**.

| Area | PR (head read) | Independent QA (head read) | Class used here |
|---|---|---|---|
| Storage | #34 `aa6727f` | #41 Δ5 storage compatibility GO | A (in base) |
| Packages N-12/N-13 | #35 `02a57d4` | #41 `12b4062` FINAL-DELTA: N-12 component **GO** on `3e276f2`; N-13 GO (conditional) | A (in base) |
| Core / transport | #36 `a8984d8` | QA #37 GO (CR-001) | A (in base) |
| Native activation host (CR-D1/D2/D3, A03 R1/R2) | #38 `0b2b314` | #41 GO (conditional) | A (in base) |
| Combined integration | #55 `d9d12f0` | #61 `650bc2e`: combined foundation **GO**; production activation **NO-GO**; "CR-002 remains a separate gate" | A (base) |
| Media `media@1` | #39 `56f7a92` (exec `63c6751`, module 1.0.2, runtime `8.1.4-bb.3`) | #44 `000e614` QA03: component **GO**, PCM readiness **GO**, activation/legal **NOT CLEARED** | A (engine) + P (§4 per-reader cancel, §6.2/6.3/6.9 runtime handling) |
| ASR `asr@1` | #46 `d623737` (`bb.asr` 1.0.1) | #56 `285adb8` Gate A **GO** (H02 scope) | A (engine) + I (store-layout model lookup) |
| Media→ASR adapter | #53 `a377b96` (`bb_media_pcm`, efc9c0a) | #56 Gate B **GO** | A (adapter) + P (INTEGRATION_REQUIREMENTS §1–§8) |
| Director `director@1` | #49 `54901bd` (M02, tested `757e2da`) | #54 `68b214d` FINAL-TARGETED-DELTA: CPU component **GO**, GPU memory **NO-GO**, Studio readiness CONDITIONAL GO, IR-05 / N-12 / F8 not cleared | A (CPU engine) + I (F3 store scan, interim) + P (IR-01…IR-11, F8 options) |
| Subtitle `subtitle@1` + compositor | #51 head `6b7654e` | #57 `f8400ac`: **NOT ACCEPTED** (F1 Critical, F2/F3 Major) on PH06-I01 | I only. PH06-I02 remediation (`5919ce0`, `bb.subtitle` 1.0.1) is **unaccepted**; IR-01…IR-06 are P |
| Semantic (private) | #52 head `4a94e25` | #58 `0bdc47f` on J01 `1829bfac`: Rules-only CONDITIONAL GO after F5–F8; model-enabled **NOT READY**; runtime trust **NO-GO** (F4); ORT RECOMMENDED (scoped) | I only. PH06-J02 remediation (ORT engineering bundle, `bbsem-runtime.json`, ABI-3 plugin, engineering gate) is **unaccepted**; P1–P3, D1–D4 are P |

Facts this design rests on (read in the base tree):

- `contracts/v1/native/bbf_interop_v1.h` (frozen, F-owned): capability ids, `bbf_media_v1` (x64 64 B), `bbf_engine_v1`
  (32 B), `bbf_asr_v1` (40 B), `bbf_pcm_source_v1`, `BBF_*_OPS`, SPEC §9.
- `include/bbf/bbf_module.h`: module ABI 1; `bbf_host_api {abi,size,core_api,log,require,path,locale,network_available}`
  (x64 56 B); host callbacks carry **no user pointer** ("one host per process").
- `src/core/bbf_host.c` (A03 R1): the entry DLL is hashed **through a held handle** (Windows `FILE_SHARE_READ` only) and
  loaded from that open file's canonical path; the mapped image's identity is re-checked. Descriptor and every table are
  verified against the signed binding (CR-D2). The held handle is closed at READY.
- `src/packages/pkg_ops.c` `native_entry_impl`: every other binary of the **same** package is hashed through held handles
  in an activation lease (≤ 16 files) that is **released at the descriptor check**; leases make remove / rollback /
  install / import of that id `BBF_E_BUSY` while the host reports the module loaded.
- `src/platform/bbf_proc.c`: `LoadLibraryExW(path, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)`.
  `DEFAULT_DIRS` includes the application directory and every `AddDllDirectory` directory of the process.
- `src/packages/pkg_engine.c`: approved capability table (five ids), signed `engine.manifest.json`, exact dependency
  version binding ("bound"), `optional_packages[].purpose ∈ {model, runtime, assets, templates, language_pack}`.
- `bbf_pkg_class_of`: kind `runtime` → class NATIVE; `asr-model|semantic-model|…` → MODEL; `asset-pack|3d-asset` →
  ASSET; `subtitle-template|font|template-pack` → DATA.

## 2. Accepted architecture that is preserved (non-negotiable inputs)

1. Module ABI 1, one export `bbf_module_entry`, `"<name>@<major>"` tables with `{abi,size}`, append-only growth,
   producer-owned memory released by the producing module (`free_mem`), `active_work()` gates unload.
2. The five public capabilities and their tables are unchanged in layout and minimum size; Semantic stays
   component-private inside the Subtitle pipeline (**no `semantic@1`**).
3. ASR consumes host PCM only (`bbf_pcm_source_v1`); no decoder in ASR; Media→ASR adapter is host library code.
4. One trust authority: the package manager (D-PACKAGES) under the N-12 single owner/serialiser, reached by the host
   only through `bbf_trust_gate` (`bbf_pkg_trust_gate`). Production trust store empty (PH02-DEC-009); no runtime
   trust-root insertion.
5. Core-only distribution; every optional engine, runtime, model, template, font and asset pack is a package installed
   only by explicit user action (D02); installed ≠ loaded; no startup prefetch.
6. CR-D2 host verification sequence (entry → descriptor → tables → re-check active version before READY) and A03 R1/R2
   (verify-through-held-handle, activation leases) are the base the new mechanisms extend.

## 3. Decisions at a glance (recommendations; each is an owner decision in OWNER_DECISIONS.md)

| # | Topic | Recommendation |
|---|---|---|
| R-1 | Contract carrier | Adopt `include/bbf/bbf_interop.h` = `bbf_interop_v1.h` byte-for-byte **plus** an additive "interop minor 1" section; release as native contract **1.5.0**; module ABI, core API, table ABIs and every `*_MIN_SIZE` unchanged |
| R-2 | Per-reader Media cancel | Append `cancel(reader)` to `bbf_media_v1` (`BBF_MEDIA_V1_1_SIZE` = 72 on x64), negotiated by `size` |
| R-3 | Host services | Append `module_ctx` + `services` to `bbf_host_api` (size-gated, per-module copy); one `bbf_host_services_v1` table carries asset and runtime leases. No `path(BBF_ROOT_PACKAGES)` for engines after adoption |
| R-4 | Runtime trust | Kind `runtime` = **runtime library package** with a signed `runtime.manifest.json`; never a module. The **host** maps it from held, verified files under a lease (no path is ever handed to an engine); dependency closure loaded by absolute held path in declared order with System32-only search; a process-wide base-name registry refuses ambiguity; `AddDllDirectory`/`SetDllDirectory`/PATH are forbidden |
| R-5 | Runtime-kind proposal vs Media design | Neither as written. Director F8 option A's `runtime_path()` (a path) and Media §6.2's `AddDllDirectory` are both replaced by R-4; Media's runtime-package split and process pinning (§6.9) are kept as the `unload_policy: "process"` lease |
| R-6 | Asset resolution | One `asset_acquire / asset_file_open / asset_list / lease_release` service; host + package manager select the version (exact pin, else active), verify, hold the files, and return verified bytes/handles; engines never scan the store |
| R-7 | Identity | Package identity = `{package_id, version, manifest_sha256}`; content pins (`StyleRef.template_sha256`, Director `asset_packages[].sha256`) are checked by the host against the **signed inventory** of that exact version — no schema change needed |
| R-8 | Lease ↔ lifecycle | Every runtime and asset lease reports the package "in use" through the existing `bbf_pkg_set_loaded_query` hook; remove / rollback / upgrade / install-over refuse `BBF_E_BUSY` while leased |
| R-9 | JSON growth | New request/result members only behind new signed-manifest `features` tokens the host checks before sending (engines refuse unknown keys) |
| R-10 | Rollout | Contract + host + package-manager mechanisms first with test engines; engine adoption one by one; production activation stays NO-GO (signing, legal, Director GPU F4/TB-012, Semantic model gate) |

## 4. Threat model the design closes

| Threat | Today | Closed by |
|---|---|---|
| T1 unverified executable mapped (impostor plugin; Semantic F4) | engine-side `LoadLibrary` of plugins/backends is unrestricted | R-4: engines never map code; the only loader is the host, from pm-leased files |
| T2 replacement between verification and mapping (QA-N12-1 class; Director QA cond. 1; Semantic F10) | entry: closed (A03 R1); package-local deps: held only until descriptor check; dependency packages: not held at all | leases hold every closure file deny-write/deny-delete for the lease lifetime; load by the held file's canonical path; post-load mapping audit |
| T3 ambiguous dependency resolution (Mesa `opengl32.dll` beside backend; `DEFAULT_DIRS`; `AddDllDirectory`) | process search path is shared and mutable | System32-only search for anything outside the closure; closure preloaded by absolute path; base-name registry; shadowing a System32 name refused |
| T4 removal / upgrade / rollback while in use | modules covered (lease + loaded query); runtimes and assets not covered | R-8 |
| T5 directory presence / manifest filename taken as trust (Director Q05-IR1, Subtitle IR-04, ASR store lookup) | engines index `store/<id>/<ver>/payload` themselves | R-6: engines receive only host-verified leases; `path(BBF_ROOT_PACKAGES)` withdrawn for engines |
| T6 pinned asset silently substituted (Subtitle F3) | engine-dependent | ASSET_RESOLUTION §5 truthful statuses; no fallback for an explicit pin |
| T7 engine-specific trust authorities (Semantic `bbsem-runtime.json` + Authenticode check, Director test resolver) | engineering only | one authority: package signature + signed runtime manifest; Authenticode of third-party binaries is recorded provenance, not trust |

## 5. Out of scope (explicit)

No implementation, public-header, schema or fixture edit; no package build, signing, catalogue or activation; no
provider calls; no production key; no redistribution clearance (FFmpeg/LGPL notices, ORT/VC++ redistribution, ASR GPL,
FriBidi LGPL, model weights G11 stay owner/legal gates); no GPU enablement; no Director Studio UI or `render@1`
implementation; no merge.
