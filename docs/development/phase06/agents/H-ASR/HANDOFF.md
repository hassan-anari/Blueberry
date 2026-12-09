# H-ASR — Phase 06 native Persian ASR Engine (PH06-H01) — handoff

Status: **IN PROGRESS — PH06-H01-CONT recovery checkpoint. H1–H5 source exists but is UNVERIFIED on Windows; H6 not started.** Resumed from remote checkpoint `b688dd76d606c5539f765d029d3cb333126e691c` (PR #46). The previous text of this file described only the H0 plan and was stale. Branch `phase06/asr` from accepted
baseline `001b5419ecad1b202c7d56b09a9263e18f31ed44`; Draft PR → `phase03/integration`. Nothing is enabled in the
product. No merge, deployment, shared-contract change, live provider call, paid resource or published model weight.

## Frozen inputs

| Input | Revision |
|---|---|
| Accepted baseline (branch point) | `001b5419ecad1b202c7d56b09a9263e18f31ed44` |
| Architecture freeze | `docs/freeze/ARCHITECTURE_FREEZE.md` F05, `DEPENDENCY_REGISTER.md`, `EVIDENCE_AND_GATES.md` G09 @ baseline |
| Interop contract | `contracts/v1/native/bbf_interop_v1.h` (`bbf_asr_v1`, `bbf_pcm_source_v1`), `contracts/v1/schemas/native/{engine,operations,transcript}.v1.json`, `fixtures/native/{manifest-asr,op-asr-*,transcript-*}.json` @ baseline — used unmodified |
| Module ABI | `include/bbf/bbf_module.h` @ baseline (module ABI 1) |
| PR #7 Persian ASR feasibility | `03a02128c19406b810ed12cb3151c128bfa93f53` (selective reuse only) |
| PR #9 unified foundation | `e078bf748b17ebceca0beee26d27562adede5b88` |
| Media Engine PR #39 / Media QA PR #44 | `phase06/media` / `phase06/qa-media` documentation (PCM acceptance, D3) |
| tinyasr runtime | `70dc7786290e6481693242ab9f296b6e446576e1` (GPL-3.0-or-later) |
| Default model | Shenava Rizeh v1.5 `1ffa079afe0f093ce9074f1a5cebf8b7101d9813` |
| Fallback model | accepted tinyasr en-fa pack (identity/hashes resolved from the PR #7 catalogue) |
| Optional model | Shenava v1.6 `ba40e475ebb59484ef5ffbfdd7cb030848525e34` |

## Recovered implementation state (PH06-H01-CONT, 2026-12-09)

Commits on `phase06/asr` above the baseline:

| Commit | Content |
|---|---|
| `b5e7806` | H0 plan checkpoint, frozen inputs (this file) |
| `24c75b5` | `engines/asr/src/`: `abi.rs` (ABI mirrors + x64 size asserts), `request.rs` (engine_request / asr_transcribe_request / list_models validation), `catalog.rs` (model-pack discovery, descriptor parse, size + SHA-256 verification, semver selection), `engine.rs` (tinyasr load, VAD-cut bounded windows, decode worker, host pull), `transcript.rs` (blueberry.transcript.v1 builder), `lib.rs` (module entry, asr@1 table, describe/run(list_models)/transcribe/free_mem, cancel_all, active_work, destroy) |
| `b688dd7` | `engines/asr/harness/` C test host (real accepted headers) with synthetic WAV/silence/loop PCM sources, pull modes (full/random/tiny), selftest (42 cases A/B/C/D…), `bench` and `one` modes; `packaging/` (make_packages.py, Ed25519 test signing, engine_manifest.json, models.lock.json, NOTICE); `scripts/fetch_tinyasr.sh` |

Independent re-check at recovery (Linux x86_64 sandbox, rustc 1.85.0, zig cc 0.14 as C compiler — NOT Windows evidence):

* `scripts/fetch_tinyasr.sh` fetches tinyasr `70dc778` and verifies the commit.
* `cargo build --release` of `bb_asr` succeeds (only an upstream tinyasr dead-code warning); `cargo test --release`: 6/6 unit tests pass (`abi::x64_sizes_match_contract`, catalog, request, transcript).
* The harness compiles against `include/bbf/bbf_module.h` + `contracts/v1/native/bbf_interop_v1.h` without warnings at -O2.
* The 42-case selftest has **never been executed** with real model packs; no results exist.

Gaps found:

* Referenced but missing: `engines/asr/tests/check_outputs.py` (contract validation of saved outputs), the model `fetch` path is inside `make_packages.py` (the `fetch_models.py` name in `models.lock.json` is stale).
* No CI workflow for `engines/asr` (all three commits are `[skip ci]`); no Windows x64 build or run of any kind.
* `ASR_ENGINE.md`, `TEST_EVIDENCE.md`, `DEPENDENCY_LICENSE_INVENTORY.md` do not exist yet.
* No accuracy / WER / CER / RTF / memory / cancellation / lifecycle measurements; no comparison with PR #7.

## Requirement status (recovered — code existing ≠ accepted)

| Req | Scope | State |
|---|---|---|
| H1 | ABI, describe, list_models, request/result handling, model discovery, errors | IMPLEMENTED, compiles + unit tests (Linux); **UNVERIFIED** end-to-end, never run on Windows |
| H2 | Bounded host 16 kHz mono f32 pull, partial reads, EOS, cancel, error propagation, offsets | IMPLEMENTED (engine.rs, harness sources); **UNVERIFIED** |
| H3 | transcript.v1, Persian/mixed text, numbers, segmentation, word timing | PARTIAL: builder exists; no Persian/mixed/number fixture checks or output validator; **UNVERIFIED** |
| H4 | Model switching, repeated inference, lifecycle accounting, unload, corrupt models | IMPLEMENTED in code + selftest cases; **UNVERIFIED** |
| H5 | Separate engine/model packages, test signing, manifests, hashes, sizes, licences | PARTIAL: make_packages.py exists, never run; package-manager behaviour untested; licence inventory missing |
| H6 | Windows x64 inference + measurements vs PR #7 | MISSING |

## Plan (milestones)

| ID | Milestone | State |
|---|---|---|
| H0 | Branch, Draft PR, plan checkpoint | DONE (`b5e7806`) |
| H1–H4 | see table above | code present, verification in progress |
| H5 | Optional packaging, inventory, licences | partial |
| H6 | Windows x64 inference, accuracy/RTF/memory/cancel measurements | TODO |

## Next action

1. Run the 42-case selftest with the real pinned model packs (local Linux smoke, then Windows x64 CI) and fix defects.
2. Add `tests/check_outputs.py`, a `phase06-asr` Windows workflow (build, package, selftest, bench vs PR #7 configs).
3. Write ASR_ENGINE.md, TEST_EVIDENCE.md, DEPENDENCY_LICENSE_INVENTORY.md.
