# D4 — Integration ownership and interface reconciliation

Status: PROPOSAL. Boundaries between Core, Package Manager, native engines, Studio modules and private components, and
the classification of every open interface requirement found in the reviewed PRs and QA records.

Classification legend: **COV** already covered by the accepted contract (1.4.0) · **AMD** required additive contract
amendment (this CR, CONTRACT_DELTA) · **PRV** private implementation responsibility (no contract) · **DEF** deferred
feature · **GATE** separate acceptance or legal gate.

## 1. Ownership boundaries

| Party | Owns | Never does |
|---|---|---|
| **Core host (A-CORE)** `src/core`, composition `src/app` | module registry, lazy load/unload, the only native loader (modules **and** runtimes), base-name registry, mapping audit, `bbf_host_api` + `services` per module load, lease lifetimes, host-side request/result validation, job center (one job per engine call), cancel/deadline arming, Media→ASR adapter instance per job, revision echo checks, `active_work`-gated teardown | trust decisions; choosing package versions; reading store layout for engines |
| **Package manager (D-PACKAGES)** `src/packages` | the trust authority: signatures, trust store, inventories, engine/runtime manifests, closure + shadowing checks, version selection (pin/active), activation/asset/runtime leases (handles), "in use" refusal of remove/rollback/install, N-12 single owner, N-13 recovery | mapping code; calling engines |
| **Storage (C-STORAGE)** | asset records (`media_info`, fingerprint), transcripts, subtitle/scene documents and revisions, semantic overrides (host-owned), project package pins, approvals | executing anything |
| **Native engines** (Media, ASR, Subtitle, Render, Director) | their capability tables; decoding/inference/composition/rendering; strict request validation; producer-owned buffers; truthful statuses; using `services` for every asset/runtime | `LoadLibrary`, store scans, trust checks treated as authorisation, UI/network calls, persistence |
| **Private components** (Semantic inside Subtitle; shared compositor `bbsc` linked by Subtitle and future Render; Director `dir_session`/`dir_gpu`) | internal interfaces (`bbsem.h`, `bbsc.h`, `bbss` plugin ABI) — free to change with their owner's QA | exposing a public capability; loading code except through the owning module's `services->runtime_*` |
| **Studio modules (B-UI + product tasks)** Subtitle Studio, Director Studio | views, input, editors, progress/cancel UI, localisation, explicit install prompts, BUSY/UNAVAILABLE presentation | engine calls on the UI thread; trust or version choices |

## 2. Data and control flows

| Flow | Boundary rule |
|---|---|
| **Media → ASR PCM adapter** | host library `bb_media_pcm` (accepted, #53/#56 Gate B GO) owned by the Core job center; one job = `media.open → bb_mpcm_open → asr.transcribe → bb_mpcm_close → media.close` on one job thread; request `audio.{start_us,total_frames}` copied from the adapter; job cancel = flag (+ `media.cancel(reader)` when offered, AMD §4); `cancel_all` only for shutdown |
| **Transcript identity** | `transcript_id` host-issued (C-STORAGE); `source.{asset_id, asset_sha256}` = asset record + probe fingerprint; stored canonical, never re-timed; `transcript_sha256` = SHA-256(JCS(transcript)) computed by the host when composing; model identity recorded (AMD `pinned_model`) |
| **Semantic projection** | private to Subtitle: `bbsem` projects the transcript (word ids, text, times) and binds `transcript_id` + `transcript_sha256` + `projection_sha256`; overrides are host-owned (C-STORAGE) and passed in `compose.semantic.overrides` (AMD, feature-gated); results never carry visual fields; the composer maps to `CueWord.emphasis/highlight` |
| **Shared subtitle compositor** | `bbsc` static library (PRV) linked into `bb.subtitle` and the future `render@1`; same scene + same `t_us` ⇒ identical frame; fonts/templates come from asset leases (views), never paths |
| **Render handoff** | `render@1 export` consumes `RenderRequest` + the `SubtitleDocument` (pins inside) + source/output `local_paths`; it leases the **same** FFmpeg runtime identity as Media (base-name registry shares the mapping) and the same template/font pins → preview = export (BB-MEDIA-004, F06) |
| **Director view/session** | `director@1 run()` for validate/preview/shot-list (COV); interactive Studio needs `director_view@1` (DEF, declarations fixed in CONTRACT_DELTA §9); scenes, revisions, approvals persisted by the host; GPU only through an on-demand runtime lease, disabled |

## 3. Requirement classification

### 3.1 Core / packages / activation
| Item | Source | Class | Disposition |
|---|---|---|---|
| N-12 single pm owner for every gate call | CR-002, #41 | COV (component GO) + **GATE** | final combined-head re-acceptance (#41 cond. 7) still required; new gate members (§7) run under the same owner |
| N-13 recovery | #41 | COV / GATE | owner-profile acceptance pending (#61) |
| Verify-through-held-handle for package-local binaries for the whole load | QA-N12-1 class, RT-2 | AMD (behavioural, CONTRACT_DELTA §7) | lease keeps all handles until FreeLibrary |
| `DEFAULT_DIRS` in `bbf_dl_open` | RT-7 | AMD (behavioural) | `DLL_LOAD_DIR | SYSTEM32` + mapping audit |
| `bbf_interop.h` adoption | CR-002 | AMD | 1.5.0, after N-12 combined-head acceptance |
| Contract version bump procedure | CONTRACT_1_4_ADOPTION | COV | reuse |

### 3.2 Media (#39, #44)
| Item | Class | Disposition |
|---|---|---|
| §4 per-reader cancel | **AMD** | `bbf_media_v1.cancel`, size 72 |
| §6.1 N-12 + interop CR before enablement | GATE | — |
| §6.2 `AddDllDirectory` for runtime | **replaced** (AMD) | runtime lease + preload (RUNTIME_TRUST §3) |
| §6.3 runtime is not a module; optional entry | **AMD** | kind `runtime`, `entry` = `runtime.manifest.json` |
| §6.4 catalogue entries, production key | GATE | release / DEC-009 |
| §6.5 host jobs, idle-only unload on main thread | COV + PRV | job center |
| §6.6 PCM adapter obligations | COV (adapter accepted) | — |
| §6.7 asset metadata in storage | PRV (C) | — |
| §6.8 UI playback/waveform | DEF (Studio) | — |
| §6.9 runtime pinning | **AMD** | `unload_policy: "process"` |
| §6.10 physical hardware decode acceptance | GATE | owner hardware |
| QA-N4 two `8.1.4-bb.3` builds | GATE (release) | publish exactly one; re-issue as new version with runtime manifest |
| FFmpeg LGPL notices / redistribution | GATE (legal) | — |

### 3.3 ASR (#46, #56) and Media→ASR (#53)
| Item | Class | Disposition |
|---|---|---|
| Model pack lookup via `path(BBF_ROOT_PACKAGES)` | **AMD** | asset services; path withdrawn |
| Exact model version in request/provenance | **AMD** | feature `pinned_model` |
| One instance per process; serialise jobs | COV + PRV | job center queues |
| Destroy only at `active_work()==0`; ~0.6 s drain | COV | — |
| F3 load-time pack errors surfaced | PRV (host/UI) | — |
| F5 word times "native, model-derived" labelling | PRV (UI) | — |
| F7 ~70 MB retained after destroy | PRV (budget) / GATE (memory acceptance on owner HW) | — |
| `confidence` always null | DEF (engine) | low-confidence UI disabled |
| GH §3.2 per-reader cancel | **AMD** (Media §4) | — |
| GH §4 transcript persistence + adapter diagnostics | PRV (C) | — |
| GH §7 dependency resolution (media + runtime + asr + model) | COV via exact deps + AMD `consumes` | — |
| GH §8 runtime pinning / `SetDefaultDllDirectories` | **replaced** (AMD) | RUNTIME_TRUST |
| ASR GPL-3.0 combined licence; model training-data rights | GATE (legal) | — |

### 3.4 Director (#49, #54)
| Item | Class | Disposition |
|---|---|---|
| IR-01 scene conventions | AMD (text only, SPEC §9 / schema descriptions; no layout change) | adopt as documented by the engine |
| IR-02 lights | DEF | — |
| IR-03 backend hint/result | DEF (GPU disabled) | — |
| IR-04 location layer + uncertainty | DEF | — |
| IR-05 active verified pack roots | **AMD** | asset services (ASSET_RESOLUTION) |
| IR-06 `asset_packages[].sha256` definition | **AMD** (text) | SHA-256 of signed-inventory `pack.json` |
| IR-07 interactive capability | DEF (declarations fixed, CONTRACT_DELTA §9) | Director Studio task + QA |
| IR-08 `warnings[]` in PreviewOutput | **AMD** (feature `preview_warnings`) | — |
| IR-09 shot-list locale/facts | DEF | — |
| IR-10 proposal envelope / consent | DEF (Phase 04/TB-014 agent work) | — |
| IR-11 / F8 runtime route | **AMD** (RUNTIME_TRUST, on-demand runtime) — mechanism only | GPU activation stays GATE (F4 NO-GO, TB-012) |
| F11 host table negotiation | COV + AMD (`BBF_TABLE_HAS`) | — |
| Mesa/llvmpipe as packaged driver | GATE (OD-7) | default forbidden |
| Pinned-pack placeholder behaviour | AMD (ASSET_RESOLUTION §5) + OD-9 | — |

### 3.5 Subtitle (#51, #57; I02 unaccepted)
| Item | Class | Disposition |
|---|---|---|
| QA #57 F1–F8 | GATE (re-review of I02 executable `5919ce0` by independent QA) | not accepted evidence until then |
| IR-01 semantic annotations | **AMD** (private semantic inside compose; feature `semantic_rules`/`semantic_model`) | no `semantic@1` |
| IR-02 absent vs null Style members | AMD (text) | adopt as implemented (COMPOSITOR §4), after F8 re-review |
| IR-03 asset identity equality | AMD (text) + COV | equality rule stays in compose; `range_us` sub-clip DEF |
| IR-04 package-root resolution | **AMD** | asset services |
| IR-05 `style_override` key set | DEF (v2) | engines keep refusing non-null overrides uniformly (F4 fix) |
| IR-06 font identity | DEF | active `font.base` lease meanwhile |
| Shared compositor interface `bbsc.h` | PRV | — |
| FriBidi LGPL, release licence | GATE (legal) | — |

### 3.6 Semantic (#52, #58; J02 unaccepted)
| Item | Class | Disposition |
|---|---|---|
| P1 component-private interface | PRV | stays private |
| P2 public `semantic@1` | **rejected** (task constraint, OD-5 confirms) | — |
| P3 model data package | COV (MODEL class) + AMD (`consumes`, exact pin) | — |
| P3 runtime package | **AMD** (runtime library package `runtime.semantic-ort`) | blocked by gates below |
| D1 adopt `semantic@1` | resolved: no | — |
| D2 runtime selection (ORT vs Tract) | GATE (owner; QA recommends ORT scoped) | OD-5 |
| D3 model redistribution (G11) | GATE (legal) | — |
| D4 executable trust boundary | **AMD** (RUNTIME_TRUST) | — |
| F4 impostor plugin loaded | **AMD** closes it (host-only loading) | acceptance via ACCEPTANCE_MATRIX RT cases |
| F10 verify-then-reopen | **AMD** closes it (asset views) | — |
| F15 VC++ closure | **AMD** (closure rule + OD-4) | — |
| F1–F3, F5–F8, F11–F13 | PRV (engine remediation J02) | independent re-review |
| F2 INT8 decision parity; human quality | GATE (model quality) | Semantic model activation blocked |

### 3.7 Combined integration (#55, #61)
| Item | Class |
|---|---|
| CR-002 is a separate gate for any engine activation | GATE (this design feeds it) |
| Production signing/trust DEC-009; G-WIN-E2E; owner-profile; OD-10/O-OD2/F-INT-02 | GATE (Phase 03 completeness / production), unaffected by this CR |

## 4. Residual unresolved items (owner-visible)

1. Whether VC++ runtime is app-local per runtime or one shared runtime package (OD-4).
2. Whether any System32-shadowing runtime (Mesa `opengl32.dll`) may ever be packaged (OD-7).
3. Pinned Director packs: hard failure vs placeholder (OD-9).
4. Runtime update at restart vs staged apply (OD-8).
5. Host-side JSON Schema validation implementation strategy (generated C validators vs hand-written) — PRV for A-CORE;
   must reuse `contracts/v1` schemas as the single source and be differential-tested against `validate.py`.
