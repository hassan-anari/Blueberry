# H-ASR — Phase 06 native Persian ASR Engine (PH06-H01, PH06-H02) — handoff

Status: **READY-FOR-TARGETED-DELTA-REVIEW (PH06-H02).** Branch `phase06/asr`, Draft PR #46 (not merged, not to be
merged by H-ASR). PH06-H01 received GO within the tested scope from independent QA PH06-H-QA01 (PR #50, report
`75ecc321`, QA run 48339667990; no Critical/High/Medium). PH06-H02 remediates QA findings F1, F2 and F6 only.

| PH06-H02 identity | Value |
|---|---|
| **Final tested executable (source)** | `4a96d3b9a2e96faf3b5793d439344c38e92daa4b` — commits after it are documentation only |
| Module / engine package | `bb.asr` / `module.asr` **1.0.1** (new executable → new immutable version; accepted 1.0.0 not reused) |
| `bb_asr.dll` | 1 833 472 B, SHA-256 `45b72519dfb6d502dcf66ec93d510a28164d989dfb0a67e9354ddce51007d0c9` |
| `module.asr-1.0.1.zip` | 827 075 B (installed 1 870 729 B), SHA-256 `56482023a3b76c6283858ea7ae9f188a394c5c124ccdce0681a7493258327a1d`; manifest `7a584521…9b5a` |
| Model packages | unchanged (v1.5 1.5.0, en-fa 2026.12.5, v1.6 1.6.0; archives byte-identical to the accepted run) |
| Author Windows x64 run | [48352372352](https://github.com/hassan-anari/Blueberry/actions/runs/48352372352) — all green; test artifact 16311140382 `sha256:220bf18c…06a1`, evidence 16307484990 `sha256:a33638f6…d8` |
| QA validation copy run | [48356571852](https://github.com/hassan-anari/Blueberry/actions/runs/48356571852) at `5e7d199` (`phase06/asr-h02-qa-validation`, QA sources byte-identical to `75ecc32`, recorded version/target adaptations) — 3/3 jobs green |

| Finding | Disposition | Evidence (TEST_EVIDENCE.md §0) |
|---|---|---|
| F1 time bounds | **RESOLVED** — checked exact arithmetic; delivered audio decides; `BBF_E_ARG` + error result instead of an out-of-range time; no clamping; near-limit offsets exact; hint stays a hint | unit 2; selftest P15–P19; check_outputs T09; **QA Q111 PASS, C01 111 results / 0 violations**; Q108–Q110 exact |
| F2 verified bytes | **RESOLVED** — one open per file, the hashed buffer is the parsed buffer, exact signed size, descriptor re-parsed from verified bytes; pins, trust, path and compatibility checks unchanged | unit 5 (simulated replacement); real-model equal-size v1.6→v1.5 regression on Windows; A11–A19; QA qa_pkg 14/14, qa_pm 7/7, prodtrust 6/6 |
| F6 forced-cut coverage | **COVERED** — pause-free FLEURS fixture reaches 4 forced cuts at product 120 s windows (16 at 30 s); identity, schema, order, bounds, no span/duplicate, timing ≤ 300 ms, cancellation + cleanup; omissions near forced cuts comparable to the non-cut baseline → no material seam defect; cutting code unchanged (a context-overlap variant was tried and rejected) | forcedcut F01–F09 9/9; check_forced_cut 9 PASS + 1 INFO |
| F3, F4, F5, F7 | observations / host obligations, no change (ASR_ENGINE.md §6) | QA C06b, Q195, Q174, Q190 unchanged |

Test counts (Windows): cargo unit 13 passed + 1 real-model (ignored by default) passed; selftest **49/49**;
check_outputs **14/14**; forcedcut **9/9** + analysis **9/0/1 INFO**; package-manager probe K01–K14; offline rc 0;
PR #7 comparison 9/9 rows PASS with per-utterance text identical (520/520 per model, fleurs_long 6/8 as 1.0.0); QA copy:
suite **104 PASS / 0 FAIL / 2 INFO**, qa_check **12/0/2 INFO**, qa_pkg 14/14, qa_pm 7/7, prodtrust 6/6, memlong and
switch exit 0, interleaved A/B module/direct 0.995–1.024.

PH06-H01 (accepted baseline): CI run [48327097364](https://github.com/hassan-anari/Blueberry/actions/runs/48327097364)
at `5e617c89fdbe01d1513b459e30baa05d6e87235a`, `bb.asr` 1.0.0. Nothing is enabled in the product. No merge,
deployment, shared-contract change, QA-branch change, live provider call, paid resource, production-trust change or
published model weight.

Documents: [ASR_ENGINE.md](ASR_ENGINE.md) (design, contract behaviour, Media boundary) ·
[TEST_EVIDENCE.md](TEST_EVIDENCE.md) (all measurements, artifact hashes) ·
[DEPENDENCY_LICENSE_INVENTORY.md](DEPENDENCY_LICENSE_INVENTORY.md) (GPL runtime, model-weight obligations).

## Frozen inputs (unchanged)

| Input | Revision |
|---|---|
| Accepted baseline (branch point) | `001b5419ecad1b202c7d56b09a9263e18f31ed44` |
| Interop contract / module ABI | `contracts/v1/native/bbf_interop_v1.h` (`bbf_asr_v1`, `bbf_pcm_source_v1`), schemas `engine`/`operations`/`transcript` v1, `include/bbf/bbf_module.h` — used unmodified |
| PR #7 Persian ASR feasibility | `03a02128c19406b810ed12cb3151c128bfa93f53` (catalogue, bench tooling, results — reused unmodified) |
| tinyasr runtime | `70dc7786290e6481693242ab9f296b6e446576e1` (GPL-3.0-or-later), unmodified |
| Models | default Shenava Rizeh v1.5 `1ffa079a`; fallback tinyasr en-fa (tinyasr `70dc778`); optional Shenava v1.6 `ba40e475` — SHA-256 in `engines/asr/packaging/models.lock.json` |
| Media PR #39 (review only) | executable `6ebd27563a33ffc22982e16e3e2cb33ba3c5ca59` — not modified |

## Recovery (PH06-H01-CONT, 2026-12-09)

Resumed from `b688dd76` (PR #46). The previous handoff described only the H0 plan. Recovered state at that checkpoint:
H1–H4 code and the 42-case harness existed but had never been executed; packaging never run; no output validator, no
CI, no Windows build, no docs. Recovery status was pushed first as `7bea6f8` before new development.

## Requirement status

| Req | Scope | State | Evidence |
|---|---|---|---|
| H1 | ABI, describe, list_models, request/result handling, model discovery, errors | **VERIFIED (Windows)** | A01–A21, V00–V03, T08 |
| H2 | bounded 16 kHz mono f32 host pull, partial reads, EOS, cancel, error propagation, offsets | **VERIFIED (Windows)** | P01–P14, H01/H02, T03/T04/T05 |
| H3 | transcript.v1, Persian Unicode / mixed text / numbers, segmentation, word timing | **VERIFIED (Windows)** | T01/T02/T04/T07; per-utterance text identical to PR #7 |
| H4 | model switching, repeated inference, lifecycle accounting, safe unload, corrupt/incomplete models | **VERIFIED (Windows)** | L01–L07, T06, A12–A18 |
| H5 | separate engine/model packages, test signing, manifests, hashes, sizes, PM behaviour, licences | **VERIFIED (Windows)**, licence decisions open (below) | K01–K14, SIZES/SHA256SUMS, inventory |
| H6 | Windows x64 inference, WER/CER/RTF/memory/cancel/lifecycle vs PR #7, test artifact | **VERIFIED** | 9/9 comparison rows PASS (ΔWER ≤ 0.0018), test artifact `phase06-asr-win64-test-artifact` |

Work done this phase (all on `phase06/asr`): `tests/check_outputs.py` (contract + invariants); selftest P13/P14
(total_frames hint, from the Media §6.6 review) and robustness fixes (H01/H02 30-min cancel sources, L05 worker exit);
`bench/` (PR #7 tooling unmodified + adapters, same-runner direct-tinyasr baseline, PR #7 numeric and per-utterance
comparisons); `tests/pkgprobe` (real package manager, test-trust, injected without editing the root CMake);
`.github/workflows/phase06-asr.yml`; Rust toolchain 1.100.1 (1.85 cannot compile tinyasr's x86 AVX-512 kernels;
`rust-version` 1.89); `MSYS_NO_PATHCONV` for the tinyasr sparse fetch; the four H-ASR documents.

## PH06-H02 change set (narrow)

`engines/asr/src/{engine,catalog,transcript,lib}.rs` (F1 checks, F2 verified read, cut diagnostics, 1.0.1),
`Cargo.toml`/`Cargo.lock`, `packaging/{engine_manifest.json,make_packages.py}` (1.0.1), `harness/` (P15–P19,
`forcedcut`, version), `tests/check_outputs.py` (T09), `tests/forced_cut/` (fixture + analysis),
`tests/pkgprobe` (version), `.github/workflows/phase06-asr.yml` (F2 real-model step, 49-case gate, forced-cut step),
the H-ASR documents. ABI, `asr@1` table, schemas, defaults/fallback/optional models, window/VAD rule, decoding
configuration, cancellation and active-work accounting are unchanged.

## Open items for the reviewer / owners (not blockers H-ASR can clear)

1. **GPL boundary** (owner/legal, G11): `bb_asr.dll` is GPL-3.0-or-later because of tinyasr; it is a separate optional
   package loaded through the module ABI. Whether Core may load it is a decision, not an engineering result.
2. **Model weights** (G11, PR #7 L-01): Shenava training-data rights unverified, earlier CC-BY-NC card history; no
   redistribution authorised. CI fetches weights per run and never uploads them.
3. **Absolute RTF ≈ 1.6× PR #7** on current `windows-2025` runners; the same-runner direct-tinyasr baseline shows the
   module adds ≤ 5 %, so this is runner-side. RTF is reported, not gated.
4. **Media→ASR integration** not claimed: Media N1 is CLOSED (Media QA head `000e614a5cfdb188a3322bff369c37c99fe5738d`);
   the adapter is a separate step and should integrate `bb.asr` 1.0.1. Remaining host obligations (ASR_ENGINE.md §6):
   copy the adapter's `start_us` / `total_frames` exactly after its first buffer; route job cancellation to
   `progress->cancel`; decode ≤ 1 pull ahead; destroy only at `active_work() == 0`; one instance per process;
   serialise package-manager use (N-12); surface load errors for packs `list_models` reports (F3); lazy silence for
   forward gaps; expect `BBF_E_ARG` for streams ending past 2^53−1 µs; host end-to-end test.
5. `confidence` is always null (tinyasr has none); Latin-word recall is low (model limit, as in PR #7).
6. Separate gates unchanged: N-12, CR-002, physical hardware, owner corpus G09, model redistribution, GPL
   compatibility, production signing.

## How to reproduce

Push to `phase06/asr` touching `engines/asr/**` or dispatch `phase06-asr`. The Windows job builds, packages, runs
F2 real-model test → selftest → check_outputs → forced-cut coverage → package-manager probe → offline run → benchmarks → baseline → scoring/comparisons and uploads
`phase06-asr-win64-evidence` and `phase06-asr-win64-test-artifact` (30 days). Fixtures are prepared on Ubuntu from
pinned, checksum-verified FLEURS / Common Voice sources.

## Next action

Targeted delta review of PR #46 for F1/F2/F6 at executable `4a96d3b9`. H-ASR stops here
(READY-FOR-TARGETED-DELTA-REVIEW).
