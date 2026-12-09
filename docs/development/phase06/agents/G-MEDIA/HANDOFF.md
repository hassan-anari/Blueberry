# G-MEDIA — Phase 06 native Media Engine (PH06-G01) — handoff

Status: **IN PROGRESS (G1–G4 source complete; first Windows CI run pending)**. Draft PR target `phase03/integration`; branch `phase06/media` created from the accepted
baseline `001b5419ecad1b202c7d56b09a9263e18f31ed44` (= `main` at task start). Nothing here enables an engine in the
product: activation stays blocked until N-12 and the native interop CR are independently accepted.

## Frozen inputs (exact)

| Input | Revision |
|---|---|
| Accepted baseline | `001b5419ecad1b202c7d56b09a9263e18f31ed44` |
| Interop contract | `contracts/v1/native/bbf_interop_v1.h`, `contracts/v1/schemas/native/{media,engine}.v1.json`, `contracts/v1/fixtures/native/manifest-media.json` @ baseline (used directly, not modified) |
| Module ABI | `include/bbf/bbf_module.h` (module ABI 1, core API 1) @ baseline |
| Package manifest / trust | `packaging/manifests/{package-manifest.v1.md,trust-policy.md}`, `src/packages/pkg_manifest.c`, `pkg_trust.c` @ baseline |
| PR #4 native media | final `0aa0039e59cdadd04ce89f8f8b50afe2a0cb2f7a`, tested source `1cf1377b26c560bb9d8f1dff828fc21e6903e769` |
| PR #9 unified foundation | final `e078bf748b17ebceca0beee26d27562adede5b88`, tested source `4901a42b67a12a98b3a374ea7790b4f0f55b6b84` |

Reused from PR #4 (copied by exact revision, not merged): `ffmpeg/build_ffmpeg.sh`, `ffmpeg/deps.lock` (FFmpeg n8.1.4
`b591b1fc…` minimal LGPL-2.1+ build and pinned dependency closure), `scripts/dll_closure.py`, the probe/rotation/VFR
analysis and D3D11VA/DXVA2 hardware-decode attach with per-stream software fallback (re-implemented inside the
`media@1` reader). Reused from PR #9: module/runtime package split (`runtime.ffmpeg-min` + media module, DLL search via
the runtime package directory, entry re-hash before load), live-object accounting for `active_work`.

## Plan / milestones

- G1 — module foundation, dependency build (cached), engine + package manifests. source done; Windows CI pending
- G2 — probe, reader, seek, audio and video decoding. source done; 22/22 local (Linux aarch64, FFmpeg 7.1 dev libs)
- G3 — resampling, buffer ownership, lifecycle, cancellation, errors. source done; local PASS
- G4 — runtime/module packages, dependency closure, ASR PCM acceptance. scripts done; Windows CI pending
- G5 — Windows harness, regression tests, benchmarks, final handoff. pending CI

## Checkpoints

| Checkpoint | Remote SHA | Notes |
|---|---|---|
| branch created | `001b5419ecad1b202c7d56b09a9263e18f31ed44` | baseline |

## Next action

First run of `.github/workflows/phase06-media.yml` (FFmpeg cache miss: full pinned build ~20–40 min). Fix Windows-only
issues, then record CI links, artifact hashes, sizes and benchmark results here.
