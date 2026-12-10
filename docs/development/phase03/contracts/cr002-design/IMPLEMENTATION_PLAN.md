# D5 — Dependency-ordered implementation plan

Status: PROPOSAL. Nothing here starts before the owner accepts this design (READY-FOR-OWNER-CONTRACT-REVIEW). Each step is
its own branch + Draft PR, own CI, independent QA (E or the engine's QA agent), owner merge approval. Distribution stays
**Core-only**; every engine, runtime, model and asset package stays an explicit optional download; production trust stays
empty until DEC-009 is decided; nothing is activated by these steps.

> **I01 final targeted corrections (2026-12-10, READY-FOR-INDEPENDENT-INTEROP-REVIEW, candidate `097c4b9`):** R1
> quarantine authority, R2 G-4 DLL-13 diagnostic classification with strict L/W controls, R3 evidence wording, R4 final
> CI with separate deliverable/evidence artifacts (HANDOFF.md, TEST_EVIDENCE §G). 1.5.0 not applied (OD-10).
>
> **I01 final (2026-12-10, READY-FOR-INDEPENDENT-INTEROP-REVIEW, see HANDOFF.md):** the outstanding mechanism
> matrix (CAN-02/06, VAL-06, TMP-03/06/10, LC-03/05(100)/06/07, REC-01/02/03/05) is implemented and tested with
> test-only engines/runtimes; host handle registry and call-scoped records; tested executable `ee172bc`, all CI green
> (L DLL-13 classified, not a pass). Contract version still 1.4.0 (1.5.0 transition prepared for the combined head).
> Previous status lines kept below.
>
> **I01 status (2026-12-10, continuation — explicit partial handoff, see HANDOFF.md):** operation-specific echo
> validation, TMP-09 and an N-12 close fix added; remaining NOT RUN cases and the 1.5.0 transition listed in HANDOFF.md.
> Earlier checkpoint stop: §1 and §2 implemented on `phase03/cr002-implementation` (Draft PR #64),
> verified on Linux locally only; Windows/sanitizer CI pending; contract version not yet bumped to 1.5.0. Details:
> HANDOFF.md (I01 section), TEST_EVIDENCE.md, CONTRACT_DELTA §12. §3–§5 not started.

## 0. Preconditions (gates, not work)
- G0.1 Owner acceptance of this design and the OWNER_DECISIONS (at least OD-1…OD-4, OD-8, OD-9).
- G0.2 N-12 independent re-acceptance on the final combined head (#41 condition 7) — required before step 2 merges.

## 1. Contract fixtures (F-owned) — no executable change
| # | Work | Owner | Depends | Exit |
|---|---|---|---|---|
| 1.1 | `contracts/v1/native/bbf_interop_v1_1.h` (minor-1 section), `schemas/native/runtime.v1.json`, engine manifest `consumes` + `optional_packages[].version`, feature vocabulary, `PackagePin`, feature-gated optional members (CONTRACT_DELTA §8); fixtures valid + invalid for each | F | G0.1 | `validate.py` green; every existing fixture unchanged and valid |
| 1.2 | `native_abi_test.c` asserts every computed offset/size of CONTRACT_DELTA (§4–§7) **executed on Windows x64 and Linux x64** | F + A | 1.1 | sizes 72 / 72 / 96 / 88 (or corrected values recorded) |

## 2. Core + package manager mechanisms (A + D), test engines only
| # | Work | Owner | Depends |
|---|---|---|---|
| 2.1 | pm: runtime manifest parse + install-time closure/shadowing checks (PE import parser, delay imports), `entry` rule for kind runtime, refusal of `native_entry*` for runtimes | D | 1.1 |
| 2.2 | pm: `bbf_pkg_lease_runtime/asset/file/release`, loaded-query integration, activation lease keeps all handles, manifest-bounded lease size | D | 2.1 |
| 2.3 | gate: `bbf_trust_gate` v1.5 members wired in `bbf_pkg_gate.c` (A) | A | 2.2 |
| 2.4 | host: per-module `bbf_host_api` copy + `services`; asset services (views via read-only mapping of held handles, streaming reads); `path(BBF_ROOT_PACKAGES)` → NULL for signed engine modules | A | 2.3 |
| 2.5 | host: runtime loader (preload order, held canonical paths, `LOAD_LIBRARY_SEARCH_SYSTEM32`), base-name registry, mapping audit (EnumProcessModules delta / `/proc/self/maps` on Linux), process-pinned runtimes, teardown order; `bbf_dl_open` flags change | A | 2.3 |
| 2.6 | host: request/result validation against `contracts/v1` schemas, echo checks, operation dispatch by signed manifest, deadline arming, three-strikes unload | A | 1.1 |
| 2.7 | test fixtures (test trust only): `test.runtime.a` (2 DLLs + VC++-like dependency stub), `test.runtime.shadow` (System32 name), `test.runtime.conflict` (same base name, other hash), `test.assets.{template,pack,model}`, test module exercising every service | A + D | 2.4, 2.5 |
| 2.8 | contract 1.5.0 bump (one coordinated commit) | A + F + E | 2.1–2.7 accepted |

Checkpoint discipline: push before each Windows CI run; `[skip ci]` only for docs/unverified checkpoints.

## 3. Independent acceptance of the mechanisms (E)
ACCEPTANCE_MATRIX sections ABI, VAL, RT, AS, LC, REC on Windows x64 (release + debug-asserts) and Linux (ASan/UBSan),
plus the existing N-12/N-13 suites and phase03-build/contracts-v1 on the combined head. **No engine activation.**

## 4. Engine adoption (each independently; order by dependency and readiness)
| # | Engine | Work | Depends | Gate after |
|---|---|---|---|---|
| 4.1 | Media | `bbf_media_v1.cancel` (module 1.1.0), manifest `table_min_size` 72 + `reader_cancel`; re-issue `runtime.ffmpeg-min` as a new version with `runtime.manifest.json` (`unload_policy: process`), resolve QA-N4; module depends `=` that version; remove `AddDllDirectory` from the engineering host; Media→ASR adapter host calls `cancel` | 3 | Media QA delta (cancel, runtime lease, fixtures) |
| 4.2 | ASR | asset services for `list_models`/`transcribe`, `consumes: ["asr-model"]`, feature `pinned_model` (module 1.1.0); model packages unchanged | 3 | ASR QA delta + Gate B re-run (Media 4.1 + adapter + ASR) |
| 4.3 | Subtitle (+ private Semantic Rules) | first: independent re-review of I02 (`5919ce0`) — QA #57 F1–F8 must be ACCEPTED; then asset services (templates, fonts), truthful pinned-template failure (`BBF_E_UNAVAILABLE`), `consumes`, Rules semantic inside compose behind `semantic_rules` | 3 + I02 accepted | Subtitle QA; Semantic Rules-only QA (F5–F8 closed) |
| 4.4 | Director (CPU) | asset services (drop F3 scan), pinned-pack failure per OD-9, IR-06 text, IR-08 warnings, `consumes` | 3 | Director QA delta |
| 4.5 | Director GPU runtime route (mechanism only) | re-issue `bb.director.gpu.r3d` as kind runtime with interface `bb3d_gpu@2`, **no Mesa** (unless OD-7); engine uses `runtime_acquire`; remove `LOAD_WITH_ALTERED_SEARCH_PATH` | 4.4 | QA of the route with test trust; **GPU stays disabled** (F4 NO-GO, TB-012 open) |
| 4.6 | Semantic model path (mechanism only) | `runtime.semantic-ort` runtime package (plugin + ORT 1.32.0 + VC++ per OD-4) via `runtime_acquire`; model via exact `model_pin`; engineering gate compiled out of product builds | 4.3 + OD-5 | QA of trust/closure/lifecycle; **activation stays blocked** (model quality F1/F2, human quality, legal G11/D3, owner HW) |
| 4.7 | Render | `render@1` engine (separate feature task): shared `bbsc`, shared FFmpeg runtime lease, same pins | 4.1, 4.3 | DEF — own phase |

## 5. Enablement (separate owner gates, not part of this plan's deliverables)
Production signing/trust (DEC-009) · catalogue entries · legal/redistribution (FFmpeg LGPL, ASR GPL, FriBidi LGPL, ORT MIT +
VC++ redistributable terms, model weights G11) · physical hardware tests (Media HW decode, Director TB-012) · Director GPU
memory F4 · Semantic model quality/trust/legal · UI wiring (Studios, install prompts) · owner-profile acceptance. Each
engine becomes user-installable only after its own gate list is GO and the owner approves enablement.

## 6. Rollback of the rollout itself
Every step is additive and size-gated: reverting the host to a 1.4-size gate or `bbf_host_api` without services leaves
modules loadable with no services (features `BBF_E_UNAVAILABLE`); pm keeps refusing packages it cannot validate; no data
migration is introduced (leases are in-memory; manifests are package content). Package re-issues are new immutable
versions; old versions stay in the store until explicitly removed.
