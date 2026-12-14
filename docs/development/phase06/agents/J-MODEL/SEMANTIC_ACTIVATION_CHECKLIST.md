# Semantic FP32 — remaining product activation checklist (Personal V1, optional)

> **BB-PRODUCT-INT06 correction (2026-12-13) — what is actually delivered.** The original table below (PH06-SEM-INT07,
> "activation NOT started") is kept for history; this block supersedes its "Missing" column where they differ.
>
> | Area | Delivered in engineering (TEST trust, engineering Studio build) | Evidence | Still open |
> |---|---|---|---|
> | 1.1 runtime acquisition/import | owner acquisition `tools/release/acquire_semantic_optional.py` (restricted drafts, exact pins) + Studio Optional card install over the package manager | act01 `issued` I02–I03; unified U10 | production successor (2.2) |
> | 1.2 local model | `build_local_model_package.py` (pinned upstream, unchanged `reference.py`, content pins, refuses git trees); installed from the same folder | act01 refusals; U10 with fixture model | real-weight build is owner-run; L2 two-device reproduction deferred |
> | engine | **`bb.subtitle` 1.2.0-eng.1 issued** (draft 480009153; existing `subtitle@1` + `semantic_model`), installed by the Optional card by exact manifest pin, removed first (1.1.0 re-activated) | act01 `issued` I03/I09; U10 | production `bb.subtitle` 1.2.0 (E3) |
> | 1.3 disclosure / disk | sizes from the three manifests, free-space preflight, one Job Center install job, cancel + recovery | act01 host H-cases, `issued` I02 | — |
> | 1.4 removal | user removal from the card; truthful BUSY outcomes for the process-lifetime runtime | act01 R20–R33, `issued` I09 | A8 physical |
> | 4.1/4.3 opt-in, states | persisted opt-in independent of install and session; 7 truthful states | act01 unit U01–U23, `issued` I04 | — |
> | 5 zero eager init | no load, lease, probe or job at launch/restore | act01 O02/O03/O14, `issued` I04 | physical A-items |
> | 6/7 first use, admission, Job Center | RA02 reservation on the main thread → ONE admitted Job Center job → signed-feature gate → engine → host services → runtime | act01 optiona O04–O07, `issued` I05–I07 | A10 physical |
> | 8 release | retention 0, release on the main thread, D3 listener, reconciliation, cancel | optiona O06–O11 | — |
> | no silent Rules | an explicit FP32 request never yields a Rules result | optiona O05, `issued` I06/I10 | — |
> | 2.2/2.3/3 production trust, activation, `semantic@1` | **not delivered by design**: owner decision PR #31 comment 7662244779 defers production signing/trust to final release; E3/E4 separate | — | E1/E2/E3/E4/E5, D-SIGN |
>
> Cloud CI never had weights: the issued engine's real FP32 path ends in a truthful "model not installed" refusal
> (`issued` I06), and the real runtime rejects the fake model (optiona O05 ort). **No FP32 inference acceptance is
> claimed.** Physical A1–A10 and Persian B1 remain owner-run; QA4 stays FAIL; M4 stays calculated.

Status: **HANDOFF ONLY — activation NOT started, NOT authorized.** Prepared by PH06-SEM-INT07 on 2026-12-12.
Semantic FP32 is an owner-approved **optional** Personal V1 capability (#69 comment 7593865922). Binding inputs:
#105 owner startup requirement (comment 7655376728) and the owner-approved product architecture "Lightweight Core and
On-demand Engine Lifecycle" (PR #31 comment 7655409679). Nothing here changes engineering identities, trust, gates or
budgets; each row says what already exists (reuse) and what is still missing. No new numeric SLA is introduced.

Engineering baseline handed over: runtime `runtime.semantic-ort` **1.32.0-bb.2** (draft 479658993; manifest
`83129ba3…630d`, TEST trust; DLLs `2b90e559…` / `67beeb1e…`), path-route runtime id
`ort-1.32.0-cpu-win-x64-staticcrt-brepro-bb.1-engineering`, FP32 content pin `189cd1a5…f3e6c2`; D4 pins in
`engines/semantic/src/bbsem_pins.h` (engineering builds only). Product builds refuse every runtime plugin today
(`BBSEM_E_UNAVAILABLE`); Rules is the default and only active product provider.

## 1. Optional package acquisition and local model installation
| # | Item | Reuse | Missing |
|---|---|---|---|
| 1.1 | Runtime package import through the real package manager | `runtime.semantic-ort` 1.32.0-bb.2 imports with the existing TEST policy (INT07, `sem_svc_probe pin` P05–P08); `release_store.py recover`; `bbf_pkg_import/verify/remove` | a production-trust successor identity (row 2.2) and the installer/acquisition UI path |
| 1.2 | Model package (`bb.semantic.shenavasanj-fp32`) | `make_packages.py model` (deterministic; I1 rebuild-identical), descriptor + content pin, services route exact model pin (S03–S05) | a model package built **locally on the user's machine** from the pinned upstream acquisition (weights never in GitHub; G11/#105 C1 open) and its install flow; production re-issue (#105 D4) |
| 1.3 | Disk and size disclosure | `FP32_INSTALL_HANDOFF.md` §1 (609 MB download / 675 MB installed, labelled MiB variants; ≥ 1.3 GiB free) | UI copy wiring and the free-space check at install |
| 1.4 | Removal | package-manager remove; `bbsem_ctx_cancel_and_unload` before removal; removal refused while loaded (A8) | UI path + A8 physical check |
| 1.5 | No automatic download | nothing downloads on launch or load today (exact pins, no fetch in the component) | keep acquisition user-initiated only |

## 2. Personal-use trust boundary
| # | Item | Reuse | Missing |
|---|---|---|---|
| 2.1 | Engineering trust (today) | TEST key `test-j-semantic-runtime`, accepted only by test-trust package managers; production verifier refuses `test-*` keys (F-04) | — (never shipped) |
| 2.2 | Personal-use product trust | Foundation trust store + `bbf_pkg_trust_gate`; D-SIGN owner decision | owner decision on a personal-use signing key and ceremony (#105 E1/E2); a new signed manifest identity of the same two DLLs; re-pin of `BBSEM_PIN_ORT_STATIC_PACKAGE_*` |
| 2.3 | Activation gate in the product build | `#ifndef BBSEM_ENGINEERING_RUNTIME` refusal in `bbsem_model.c` (product returns `E_UNAVAILABLE`) | the owner-authorized switch that admits the D4-pinned runtime in product builds (E4) |

## 3. `semantic@1` capability admission
| # | Item | Reuse | Missing |
|---|---|---|---|
| 3.1 | Capability contract | private component interface `bbsem.h`; host services route (`bbsem_ctx_load_model_services`) | owner E3 decision; public `semantic@1` table and admission in the capability registry |
| 3.2 | Consumers | Subtitle Studio (#93) and Media Workflow (#101) already consume the Rules results | consumer wiring of the model provider selection without duplicating UI |

## 4. Explicit user opt-in and resource disclosure
| # | Item | Reuse | Missing |
|---|---|---|---|
| 4.1 | Opt-in | provider default `RULES`; `BBSEM_PROVIDER_MODEL` failures are errors (F1); `AUTO` host-internal with `fallback_reason` | the opt-in control and persisted preference (preference ≠ installation ≠ loaded session) |
| 4.2 | Disclosure | `FP32_INSTALL_HANDOFF.md` §2 copy: 609 MB / 675 MB, up to about 1.6 GB while analysing (measured on CI, M1 1 564.0 MiB), about 0.7 GB kept loaded; offline claim excluded until A9; M4 1 752.0 MiB is **calculated** and never shown as measured | Studio UI and FA translation |
| 4.3 | Module states | — | Not Installed / Installed–Inactive / Loading / Ready / Processing / Insufficient Resources / Error (PR #31) |

## 5. Zero eager model initialization at startup (#105 comment 7655376728)
| # | Item | Reuse | Missing |
|---|---|---|---|
| 5.1 | Nothing loads at launch | the component loads only inside `bbsem_ctx_load_model*`; no static initializer; the services route acquires the runtime lease only at load | proof at product level: equivalent launches with/without the package, with persisted FP32 preference and restored workspace — no runtime/plugin load, no model payload read/map/hash, no session, no lease, no warmup before an actual Semantic request |
| 5.2 | Lightweight metadata only | `bbf_pkg_active` / list JSON (metadata) | host must restrict startup to these calls |

## 6. Asynchronous first-use loading
| # | Item | Reuse | Missing |
|---|---|---|---|
| 6.1 | Off the UI thread | T18 (load and analysis never on the UI thread); cancellable load (C1, `loadc`) | Job Center job wrapping the first-use load with truthful Loading/refusal/cancel states |
| 6.2 | Identity/trust/admission before load | exact model pin, D4 runtime pin, trust gate, admission before any byte or lease (E1/E2) | — |
| 6.3 | First-use latency | CI first-use load ~7.6 s (not startup) | report separately from startup; physical A3 cold load |

## 7. Shared Resource Admission and Job Center
| # | Item | Reuse | Missing |
|---|---|---|---|
| 7.1 | Admission | component-level admission (product requires explicit `min_available_mib` 2048 / `min_total_mib` 7168; `E_ARG` without it; `E_NOMEM` refusal) | routing through the **shared** Resource Admission of the integrated product (PR #31). **Corrected by BB-PRODUCT-INT05:** no shared Resource Admission exists in the combined product either; bounded scope RA-1..RA-5 in `docs/development/product/bb-product-int05/RESOURCE_ADMISSION_HANDOFF.md`; no parallel resource manager |
| 7.2 | Jobs | `bbf_jobs` + OV-03 Job Center (BB-CORE-011), per-row cancel; component concurrency limit 2 (T16), cancel within 1 s (C2) | Semantic load/analysis as Job Center jobs with progress, cancel and refusal |

## 8. Bounded session retention and safe release
| # | Item | Reuse | Missing |
|---|---|---|---|
| 8.1 | Release | `bbsem_ctx_unload_if_idle`, `bbsem_ctx_cancel_and_unload` (C3), lease released on unload/destroy (S11/S13); bounded retention R2 (20 cycles) | host policy: release on disable, shutdown, memory pressure and idle per PR #31 (no universal timeout decided) |
| 8.2 | Runtime DLL lifetime | runtime `unload_policy: process` — model session released, runtime DLL retained for process lifetime | surface the distinction in diagnostics |

## 9. Remaining acceptance gates (unchanged, owner-run)
- Physical 8 GB RD-A/RD-B: #105 A1–A10 (including A3 cold load, A5 **measured** concurrent peak replacing calculated M4, A7 install peak, A8 uninstall, A9 offline with network disabled, A10 every product call site passes admission).
- Persian human-quality review: #105 B1 / #58.
- Licensing C1–C3 (deferred, not approved); production model package (#105 D4); D5/D6; E1–E5.
- Historical QA4 remains **FAIL**; M4 remains **calculated**. Fake-model fixtures in CI prove routing, identity and refusal only, **never FP32 inference acceptance**.

Not started here: no activation code, no UI, no signing, no trust change, no release.
