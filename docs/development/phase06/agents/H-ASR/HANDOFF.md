# H-ASR — Phase 06 native Persian ASR Engine (PH06-H01) — handoff

Status: **READY-FOR-INDEPENDENT-REVIEW.** Branch `phase06/asr`, Draft PR #46 (not merged, not to be merged by H-ASR).
Authoritative Windows x64 evidence: CI run
[48327097364](https://github.com/hassan-anari/Blueberry/actions/runs/48327097364) at
`5e617c89fdbe01d1513b459e30baa05d6e87235a` (all green); commits after it are documentation only. Nothing is enabled in
the product. No merge, deployment, shared-contract change, live provider call, paid resource or published model weight.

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

## Open items for the reviewer / owners (not blockers H-ASR can clear)

1. **GPL boundary** (owner/legal, G11): `bb_asr.dll` is GPL-3.0-or-later because of tinyasr; it is a separate optional
   package loaded through the module ABI. Whether Core may load it is a decision, not an engineering result.
2. **Model weights** (G11, PR #7 L-01): Shenava training-data rights unverified, earlier CC-BY-NC card history; no
   redistribution authorised. CI fetches weights per run and never uploads them.
3. **Absolute RTF ≈ 1.6× PR #7** on current `windows-2025` runners; the same-runner direct-tinyasr baseline shows the
   module adds ≤ 5 %, so this is runner-side. RTF is reported, not gated.
4. **Media→ASR integration** not claimed: the host must copy the adapter's `start_us` / `total_frames` into the
   request (A20) and route job cancellation to `progress->cancel` (ASR_ENGINE.md §6). Media D3 delta acceptance pending.
5. `confidence` is always null (tinyasr has none); Latin-word recall is low (model limit, as in PR #7).

## How to reproduce

Push to `phase06/asr` touching `engines/asr/**` or dispatch `phase06-asr`. The Windows job builds, packages, runs
selftest → check_outputs → package-manager probe → offline run → benchmarks → baseline → scoring/comparisons and uploads
`phase06-asr-win64-evidence` and `phase06-asr-win64-test-artifact` (30 days). Fixtures are prepared on Ubuntu from
pinned, checksum-verified FLEURS / Common Voice sources.

## Next action

Independent review of PR #46 at the head above. H-ASR stops here (READY-FOR-INDEPENDENT-REVIEW).
