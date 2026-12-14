# Optional FP32 Semantic model — installation handoff (PH06-J-MODEL03 D)

For: Subtitle Studio / product-host owners. **Requirements only.** This document does not change Subtitle Studio UI,
does not admit a public `semantic@1` capability, and does not activate the model. The model stays unavailable in the
shared product until the owner accepts the gates in `J-MODEL03_RESULTS.md` plus physical-device validation, human
Persian quality, redistribution (G11/D3), signing and production trust.

## 1. What the user installs — re-issued PH06-SEM-INT06 against the D4-pinned identities (run 48957649165)
Re-issued after owner decision D4 = PIN (`D4_PIN_DECISION.md`), QA verdict 7650731735 minor observation 1. The
historical 1.32.0 identities (`5ce3f3fa…3794`, `e9cb84df…b3ca`, payload `84a0486d…3d03`, model manifest `87616216…7414`)
are unrecoverable and are **not** what a user would install; they stay in `J-MODEL03_RESULTS.md` as history.
| Package | Kind | Download (archive) | Installed | Identity (engineering, **TEST trust**) |
|---|---|---|---|---|
| `bb.semantic.shenavasanj-fp32` 1.0.0-bb.1 | data (`semantic-model`, signing class model) | 600 570 165 B (**600.6 MB** = 572.8 MiB) | 650 474 106 B (**650.5 MB** = 620.3 MiB) | manifest `afc80cf5…4763` (TEST key, never uploaded), archive `b33d6ccd…af12`; content pin `189cd1a5…f3e6c2` |
| `runtime.semantic-ort` **1.32.0-bb.2** (static CRT, /Brepro; PH06-SEM-INT07 corrected identity, supersedes 1.32.0-bb.1) | runtime (native) | 8 587 578 B (**8.6 MB** = 8.2 MiB) + manifest/sig | 24 768 339 B (**24.8 MB** = 23.6 MiB) | manifest `83129ba3…630d` (TEST key `test-j-semantic-runtime`), archive `9efc7578…5a73`, draft 479658993; `bb_onnxruntime_mt.dll` `67beeb1e…1b11e`, `bbss_ort.dll` `2b90e559…1b00` — **D4-pinned** in `bbsem_pins.h` |
| **Total** | | **609 157 743 B = 609.2 MB (581.0 MiB)** | **675 242 445 B = 675.2 MB (644.0 MiB)** | |
**Package manager (PH06-SEM-INT07):** 1.32.0-bb.2 imports through the real package manager (TEST trust; run 49001668349);
the superseded 1.32.0-bb.1 (`da8b6079…`, inner `runtime_id` ≠ package id, F-1) is refused and must never be offered. A production-signed runtime manifest and a production model package are **new** identities (#105 E1/E2, D4 production
re-issue); until they exist nothing here is installable in a product build. No VC++ runtime package is needed (static
CRT). The ONNX weights do not compress (FP32): plan for a 609 MB (581 MiB) transfer. Units (PH06-J-MODEL-INT01
correction, QA03 finding 3): **MB = 10^6 bytes, MiB = 2^20 bytes**. User-facing text shows either the decimal figures
609 MB / 675 MB or the binary figures explicitly labelled 581 MiB / 644 MiB, never "581 MB" / "644 MB" and never a lower
figure. Disk: require ≥ 1.3 GiB free before download (archive + extraction staging + installed copy), released after
install.

## 2. Resource disclosure shown before installation (proposed copy; EN, FA translation by Studio)
> **Optional Persian semantic model (ShenavaSanj FP32)** — improves emphasis and highlight suggestions. Rules-based
> suggestions keep working without it.
> Download about **609 MB**, about **675 MB** on disk. While analysing it uses up to about **1.6 GB of memory**
> (about 0.7 GB while kept loaded). Loading takes several seconds. You can remove it at any time.

The memory figures are **measured on CI hardware** for the pinned identities (run 48957649165): M1 1 564.0 MiB = 1.64 GB,
M2 660.2 MiB = 0.69 GB — not physical-device figures (#105 A1–A10 open). "Works offline after installation" stays out of
the copy: offline was established **in CI scope only** (outbound blocked for the measuring processes); the
network-disabled physical check A9 is open. Studio must not show a lower figure and must update the text if the
physical-device acceptance measures higher. M4 (**1 752.0 MiB**, previously 1 749.1 for the historical identity) is a
**calculated** budget figure (M3 1 574.0 + 50 MiB UI target + 128 MiB ASR allowance), **not a measurement**, and must
not be shown as measured memory.

## 3. Eligibility states
| State | Condition (host evaluates; `bbsem_system_memory_mib`) | UI behaviour |
|---|---|---|
| Not offered — unsupported | non-x64 or not Windows 10+ | model row shows "not available on this device"; Rules only |
| Not offered — insufficient RAM | total physical < **7 168 MiB** (E1) | same, with reason "needs 8 GB RAM" |
| Offered | otherwise | install action + §2 disclosure, explicit user confirmation |
| Installed, cannot load now | available physical < **2 048 MiB** at load (E2) → `BBSEM_E_NOMEM` | explicit message "not enough free memory now; Rules suggestions used"; never shown as model output |
| Caller omitted admission | product caller passes no / zero `min_available_mib` or `min_total_mib` → `BBSEM_E_ARG` "explicit resource admission required" (PH06-J-MODEL-INT01) | programming error in the caller; the product must always pass 2 048 / 7 168 (or stricter) |
| Installed, loaded | load OK | provenance shows model id + variant `fp32` |
| Gated (current shared product) | product build refuses the route (`E_UNAVAILABLE`) | model row hidden or "coming later"; **no install offer** until activation |
The application minimum (RD-A: 8 GB, four-core, iGPU) is unchanged; the model's own eligibility is stricter only by
the load-time memory check.

## 4. Behaviour requirements
- **User-controlled install and removal** through the package manager (import/verify/remove); removal frees all
  675 MB (644 MiB) as installed; an in-use model is unloaded first (`bbsem_ctx_cancel_and_unload`, measured 29 ms) and removal is refused
  while a job holds it.
- **On-demand loading**: never at app start; load only when the user (or a job they started) asks for the model
  provider; unload when the Subtitle document closes or after idle (host policy), runtime `unload_policy: process`.
- **Offline**: after installation nothing should need the network (exact pins; no download on load) — design intent;
  **offline operation is an outstanding gate** (not measured).
- **Rules default; explicit selection**: provider default `RULES`. A user choice of the model maps to
  `BBSEM_PROVIDER_MODEL`, whose failure is an **error** surfaced to the user — never a silent Rules result labelled as
  model output (F1). `AUTO` is host-internal only and its `fallback_reason` must be shown.
- **Cancellation**: every model job is cancellable; cancellation returns within ~0.1 ms of the request on CI (C2).
- **Concurrency**: one loaded session per process; analyses share it (serialised); `max_concurrent` 2. Do not start a
  model load while another heavy job (ASR) is starting unless the E2 check passes at that moment.
- Exact pins: model package id + version + manifest SHA-256 + ONNX content pin; runtime by `runtime_id` lease only.

## 4a. Resource admission (PH06-J-MODEL-INT01, QA03 finding 2)
Every product caller of the services route passes explicit admission values (`struct_size = sizeof`,
`min_available_mib` > 0, `min_total_mib` > 0; product values 2 048 / 7 168). The product library variant refuses a
missing, zero or negative value with `BBSEM_E_ARG` before the host services, the activation gate or any byte is read
(`bbsem_admission_required()` = 1 in every product variant). There is no zero/default bypass in product paths; the
measurement semantics (0 = no check) exist only in engineering/test builds that are never shipped.

## 4b. Exact identities to bind (QA03 findings 6 and 7)
See `INTEGRATION_J_MODEL_INT01.md` §4. The product binds only exact accepted artefacts; a rebuild with different bytes
gets a new version and a new identity and is never published under an existing package id + version.

## 5. Not in scope here / owner items
Production signing and trust, redistribution of weights (G11) and of the static MSVC runtime (D3), the production
package pin (one built plugin artefact; MinGW rebuilds are not byte-reproducible), public capability admission, Studio
UI work (tracked by Subtitle Studio, SS-01..SS-09).
