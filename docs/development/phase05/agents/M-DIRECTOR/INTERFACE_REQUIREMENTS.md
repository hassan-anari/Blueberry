# M-DIRECTOR — interface requirements and proposed contract amendments

> **PH05-M-ADOPT01 (native contract 1.5.0 adopted):** the CR-002 dispositions are applied in ADOPTION_M_ADOPT01.md §4 —
> IR-05, IR-06, IR-08 closed engine-side through the 1.5.0 asset services; IR-07 implemented to the exact deferred
> CONTRACT_DELTA §9 declarations but not advertised (OD-12 (a)); IR-10 **DEF — engine prerequisite implemented; host approval integration
> outstanding** (revision-checked commit in the non-admitted `director_view@1` only; proposal / consent / approval-digest
> binding is TB-014 host work — corrected by PH05-M-INT01 per QA03 Q3-03, previously worded "CPU obligation closed"); IR-02/03/04/09 deferred; IR-11/F8 superseded by the CR-002 runtime lease (GPU task 4.5).
> The table below is the PH05-M02 record and is kept unchanged as history.

Nothing here is implemented as a shared-contract change (status updated for PH05-M02, tested SHA 757e2da). `bbf_interop_v1.h`, `bbf_module.h` and every schema under
`contracts/v1/` are unchanged by PH05-M01 and PH05-M02. Each item is a proposal for the owner / contract owner (A-CORE) to accept,
reject or reshape in a coordinated revision (native contract 1.4.0 / Interop CR-002).

| ID | Proposal | Why it is needed | Engine behaviour today |
|---|---|---|---|
| IR-01 | Clarify `director.v1` conventions: object `pos` = asset floor-contact centre; `rot` order (engine: Rz·Rx·Ry, degrees about X,Y,Z); `fov_deg` = vertical FOV of the output frame; room centred on the origin, floor z = 0 | Two producers could place the same scene differently | Engine applies these interpretations (DIRECTOR_ENGINE.md M2) |
| IR-02 | Lights in `director.v1` (minor, additive): id, type, role, pos, target, intensity (illustrative), colour temperature, enabled; per-shot light set | BB-3D-008 light placement; interactive light edits cannot be persisted | Deterministic default rig; edits are session-only and reset on reload (tested) |
| IR-03 | `render_preview` backend hint (`cpu`/`gpu_preferred`) + result field naming the backend used; manifest feature `gpu` only then | GPU use through the ABI; honest reporting of the renderer | `director@1` always renders on CPU; GPU only via the host-side session API |
| IR-04 | Location layer + uncertainty in `director.v1`: per-field provenance (`observed/inferred/user_provided/unknown`) and confidence, inferred dimensions, walk paths, camera paths / moves, actor pose | BB-3D-003/012, TB-014 explicit uncertainty | Only `room.certainty` exists; PR #6 location schema intentionally not reintroduced as a competing format |
| IR-05 | Host-provided asset-pack roots (or `require`-based pack lookup) for engines; the host selects the ACTIVE, trust-gate-verified pack version | Engine should not infer the package-manager directory layout or decide which installed version is active | **Required for product integration (QA §10). Still open.** PH05-M02 F3 interim: the engine also indexes the `bbf_pkg` store `<store>/<id>/<ver>/payload` (store from `package_dir` or `host->path(BBF_ROOT_PACKAGES)`) where a committed `manifest.json` + `manifest.sig` names that id@version, and uses a pack only for an exact pin (version + SHA-256 of `pack.json`); it does not verify signatures or know the active version. Development layouts `<package_dir>/../..` and `<package_dir>/packs` unchanged |
| IR-06 | Define `asset_packages[].sha256` = SHA-256 of the pack's signed manifest (or `pack.json`) | Exact-revision pins need one identity | Engine uses SHA-256 of installed `pack.json` |
| IR-07 | Interactive capability (e.g. `director_view@1`, struct table): open/close scene session, render viewport/preview into host buffers, pick, edit, commit revision, async frame with cancel | Director Studio UI binding (pick/orbit/edit at interactive rates; `run()` JSON+PNG round trips are too slow for a viewport) | Implemented as engine-internal `dir_session_*` (static library), harness-tested; not exported |
| IR-08 | Optional `warnings[]` in `PreviewOutput` (missing assets, unusable pins) | Placeholders are reported only in the free-text `message` | `message` = "N missing assets drawn as placeholders" |
| IR-09 | Shot-list `description` language/locale and an optional structured `facts` object | Description is a deterministic English diagnostic | English diagnostic text |
| IR-10 | Scene-proposal envelope for agent output (proposal id, base revision, consent reference, approval digest) | TB-014 approval/consent binding; `provenance: ai_proposal_approved` alone cannot prove approval | Engine validates scenes only; approval is the host's job |
| IR-11 | Runtime-library semantics for package kind `runtime` + one host service returning the trust-gate-verified path of a declared runtime dependency (F8; options and acceptance in F8_RUNTIME_COMPATIBILITY_PROPOSAL.md) | `bb.director.gpu.r3d` is a verified native package without `bbf_module_entry`; the Core module host cannot and must not load it as a module | No product route. Engineering-only test resolver in CI. No dummy module entry. Optional GPU stays disabled (F4 NO-GO) |

## Host obligations (no engine change can satisfy these)
- N-12 native activation: no `bb.director` package may be enabled before the single package-manager owner/serialiser
  routes every trust-gate call (`bbf_interop_v1.h` N-12 note). The engine is not referenced by any product build.
- Interop CR-002 / native contract 1.4.0: adopt or reject IR-01..IR-11 in one coordinated revision; until then the
  engine stays on `director@1` 1.0.0 exactly.
- Paths: the host validates every local path (`bbf_path_check_local`) before passing it; the engine never receives
  paths in JSON and never opens anything but the given output path and installed pack files.
- Threads/jobs: `run()` must be called on host jobs (long operation); `create/destroy/query` on the main thread.
- Persistence: scene, location and shot-list documents (`kind shot_list`), revisions, RevisionRef links, approvals and
  asset-package pins are stored by the host (F03); the engine is stateless between calls.
- Director Studio UI: viewport hosting, input, the GPU switch control and the visible fallback message are UI work
  (Phase 05 product task), bound to IR-07.
- Agent proposals: consent for photos, proposal approval and digest-bound application (TB-014, F12).

## PH05-M02 notes (engine behaviour inside the frozen contract, no contract change)
- F11: `create()` now refuses a host table it cannot read (`abi != BBF_MODULE_ABI` or `size` shorter than through `path`)
  with `BBF_E_INCOMPATIBLE`; a NULL host is accepted (no host services). Host-table negotiation beyond this stays with the
  contract owner.
- F5: `active_work()` and `resources.open_handles` count outstanding result buffers module-wide (interop Lifecycle text).
- F6/F7: nil UUIDs refused; `deadline_ms` enforced inside rendering. All within the frozen `director@1` 1.0.0 terms.
- GPU (IR-03/IR-07/IR-11) remains engineering-only; the frozen GPU memory criterion is NO-GO (REMEDIATION_M02.md §F4).
