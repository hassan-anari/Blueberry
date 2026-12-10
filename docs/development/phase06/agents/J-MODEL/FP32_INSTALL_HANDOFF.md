# Optional FP32 Semantic model — installation handoff (PH06-J-MODEL03 D)

For: Subtitle Studio / product-host owners. **Requirements only.** This document does not change Subtitle Studio UI,
does not admit a public `semantic@1` capability, and does not activate the model. The model stays unavailable in the
shared product until the owner accepts the gates in `J-MODEL03_RESULTS.md` plus physical-device validation, human
Persian quality, redistribution (G11/D3), signing and production trust.

## 1. What the user installs (measured, run 48616018911)
| Package | Kind | Download (archive) | Installed | Identity (engineering, test trust) |
|---|---|---|---|---|
| `bb.semantic.shenavasanj-fp32` 1.0.0 | data (`semantic-model`, signing class model) | 600 570 165 B (**572.8 MiB**) | 650 474 106 B (**620.3 MiB**) | manifest `87616216…7414`, archive `b33d6ccd…af12` |
| `runtime.semantic-ort` 1.32.0 (static CRT) | runtime (native) | 8 554 616 B (**8.2 MiB**) + manifest/sig | 24 441 902 B (**23.3 MiB**) | payload archive `84a0486d…3d03`; `bb_onnxruntime_mt.dll` `5ce3f3fa…3794` |
| **Total** | | **609 124 781 B ≈ 581 MiB** | **674 916 008 B ≈ 644 MiB** | |
No VC++ runtime package is needed (static CRT). The ONNX weights do not compress (FP32): plan for ~581 MiB transfer.
Disk: require ≥ 1.3 GiB free before download (archive + extraction staging + installed copy), released after install.

## 2. Resource disclosure shown before installation (proposed copy; EN, FA translation by Studio)
> **Optional Persian semantic model (ShenavaSanj FP32)** — improves emphasis and highlight suggestions. Rules-based
> suggestions keep working without it.
> Download about **581 MB**, about **644 MB** on disk. While analysing it uses up to about **1.6 GB of memory**
> (about 0.7 GB while kept loaded). Loading takes several seconds. Works offline after installation. You can remove it
> at any time.

Numbers come from §1 and J-MODEL03 M1/M2 on CI hardware; Studio must not show a lower figure, and must update the text
if the physical-device acceptance measures higher.

## 3. Eligibility states
| State | Condition (host evaluates; `bbsem_system_memory_mib`) | UI behaviour |
|---|---|---|
| Not offered — unsupported | non-x64 or not Windows 10+ | model row shows "not available on this device"; Rules only |
| Not offered — insufficient RAM | total physical < **7 168 MiB** (E1) | same, with reason "needs 8 GB RAM" |
| Offered | otherwise | install action + §2 disclosure, explicit user confirmation |
| Installed, cannot load now | available physical < **2 048 MiB** at load (E2) → `BBSEM_E_NOMEM` | explicit message "not enough free memory now; Rules suggestions used"; never shown as model output |
| Installed, loaded | load OK | provenance shows model id + variant `fp32` |
| Gated (current shared product) | product build refuses the route (`E_UNAVAILABLE`) | model row hidden or "coming later"; **no install offer** until activation |
The application minimum (RD-A: 8 GB, four-core, iGPU) is unchanged; the model's own eligibility is stricter only by
the load-time memory check.

## 4. Behaviour requirements
- **User-controlled install and removal** through the package manager (import/verify/remove); removal frees all
  ~644 MiB; an in-use model is unloaded first (`bbsem_ctx_cancel_and_unload`, measured 29 ms) and removal is refused
  while a job holds it.
- **On-demand loading**: never at app start; load only when the user (or a job they started) asks for the model
  provider; unload when the Subtitle document closes or after idle (host policy), runtime `unload_policy: process`.
- **Offline**: after installation nothing needs the network (exact pins; no download on load).
- **Rules default; explicit selection**: provider default `RULES`. A user choice of the model maps to
  `BBSEM_PROVIDER_MODEL`, whose failure is an **error** surfaced to the user — never a silent Rules result labelled as
  model output (F1). `AUTO` is host-internal only and its `fallback_reason` must be shown.
- **Cancellation**: every model job is cancellable; cancellation returns within ~0.1 ms of the request on CI (C2).
- **Concurrency**: one loaded session per process; analyses share it (serialised); `max_concurrent` 2. Do not start a
  model load while another heavy job (ASR) is starting unless the E2 check passes at that moment.
- Exact pins: model package id + version + manifest SHA-256 + ONNX content pin; runtime by `runtime_id` lease only.

## 5. Not in scope here / owner items
Production signing and trust, redistribution of weights (G11) and of the static MSVC runtime (D3), the production
package pin (one built plugin artefact; MinGW rebuilds are not byte-reproducible), public capability admission, Studio
UI work (tracked by Subtitle Studio, SS-01..SS-09).
