# G-MEDIA — Phase 06 native Media Engine — handoff

Status: **PH06-G03 IN PROGRESS** (N1 overlap remediation implemented at `61e0c5a`; Windows acceptance pending).
Previous status READY-FOR-DELTA-REVIEW (PH06-G02) is preserved below.

## PH06-G03 (N1 overlapping audio timestamps) — recovered checkpoint

| Item | Value |
|---|---|
| Task | PH06-G03-CONT (continuation; engine work not restarted, G02 not repeated) |
| Engine checkpoint | `61e0c5a754d83277260d62165e9094fb5c56cbf6` (N1 fix + M28, module.media 1.0.2) |
| Previously accepted executable | `6ebd27563a33ffc22982e16e3e2cb33ba3c5ca59` (run 48259113470, bundle `681d9259…f951`) |
| Independent QA source | PR #44 `phase06/qa-media` HEAD `0593e26c93f5f835133565791435f3deaead420f` (QA02 FINAL-DELTA-VERDICT) |
| FFmpeg runtime | unchanged: `runtime.ffmpeg-min 8.1.4-bb.3`, `engines/media/ffmpeg/**` untouched (cache key unchanged) |

Changes in `61e0c5a` (engine files `bbm_reader.c`, `bbm_internal.h`; harness `bbm_tests.c`; fixtures `gen_fixtures.py`;
version bumps in CMake, engine manifest, `make_packages.py`, pkg-import test):
* Overlap removal in the **input domain before resampling**: decoded samples whose media time is earlier than the next
  expected sample are skipped before they reach the resampler.
* A provisional (not yet delivered) remainder is superseded by a later frame claiming the same media time; samples
  already delivered to the caller are never relabelled.
* M28 regression: index-ramp oracle (`audio_overlap_ramp.mkv`, 4 overlaps: 0.2 / 0.193 partial / 0.05 / 0.1 s),
  pull sizes 4800 / 997 / 480000, 12 exact sample seeks + a 10/3 s rational seek, 16 kHz mono vs the clean ramp
  (`audio_ramp_ref.wav`), cancellation and `active_work` on the overlap path, overlap diagnostics logged.

Preliminary results reported by the previous session (local Linux, **not Windows acceptance**): QA02 DA0–DA7 PASS;
DA4 480000 samples, 0 index/time mismatches, seek(4 s) → index 192000; author suite 28/28 PASS; resampled output
exactly 160000 frames, equal to the clean reference; negative control `6ebd275` fails M28 (26064-sample drift).

Open in G03-CONT: workflow (QA source `0593e26c`, QA02 delta gate, `6ebd275` negative control, N2/Q21 disposition),
Windows CI acceptance, 1.0.2 packages and fresh harness artifact, evidence/docs, PR #39 description.

---

Status: **READY-FOR-DELTA-REVIEW** (PH06-G02 remediation of the independent QA findings D1–D6).
Draft PR [#39](https://github.com/hassan-anari/Blueberry/pull/39) `phase06/media` → `phase03/integration`.
Tested executable source **`6ebd27563a33ffc22982e16e3e2cb33ba3c5ca59`**, Windows CI
[run 48259113470](https://github.com/hassan-anari/Blueberry/actions/runs/48259113470) (Windows, independent QA, contract
jobs all SUCCESS). Commits after it are documentation only (`[skip ci]`). Activation stays disabled (N-12 + interop CR);
no merge, deployment, production key, trust change, host or ASR change, shared-contract change.

Documents: [TEST_EVIDENCE.md](TEST_EVIDENCE.md) (G02 results first, G01 history after) · [MEDIA_ENGINE.md](MEDIA_ENGINE.md)
(behaviour incl. R1–R5, per-reader cancel proposal, integration obligations §6) ·
[DEPENDENCY_LICENSE_INVENTORY.md](DEPENDENCY_LICENSE_INVENTORY.md) (R6, §1a).

## PH06-G02 inputs (exact)

| Input | Revision |
|---|---|
| Implementation before G02 | `9519eadbea7d707c067d1c87a6e18b859580b5c3` (tested `f4d6742`) |
| Independent QA (PR #44) | final head `cbf9703f82e0b10b19ab9f774f3f8d6605f08331`, report `qa/phase06/media/QA_REPORT.md`, Windows evidence run [48251535522](https://github.com/hassan-anari/Blueberry/actions/runs/48251535522) |
| Shared contracts / headers | unchanged (`bbf_interop_v1.h`, `bbf_module.h`, schemas, fixtures) |
| FFmpeg runtime | same pins and cached build: six DLLs byte-identical to G01 |

## PH06-G02 result

| Item | Result (Windows CI run 48259113470) |
|---|---|
| R1 cancellation (D1) | PASS — QA cancel 16/16 ok (≤ 1.5 ms, active_work 0, unload OK); M23 16/16 + concurrent |
| R2 frame-exact seek (D2) | PASS — QA Q12 100/100 on kvazaar RA, x265 open GOP, HEVC LD, x264 B-frames; M24 1407 seeks |
| R3 audio timeline (D3) | PASS — QA Q10 (gap_12s time end 20.00 s; 15 ms gap now filled); M25 incl. adapter |
| R4 threaded fallback (D4) | PASS — auto/off 0.94 (1080p) and 0.98 (360p), was 0.46/0.53; M27 |
| R5 rational seek (D5) | PASS — QA Q06 11/11, Q12 1 µs / 3 MHz exact; M26 |
| R6 licence inventory (D6) | DONE — toolchain notices packaged; inventory §1a (no legal approval claimed) |
| Author regression suite | **27 PASS / 0 FAIL / 0 NOT RUN** (22 original + 5 new) |
| Independent QA suite (PR #44, validation copy with documented adaptations A1–A3) | **21 PASS / 0 FAIL / 0 OBS / 1 NOT RUN (Q22 by design)**; cancel 16/16; fuzz 180/180; verify_artifacts PASS; gate 8/8 |
| Package-manager acceptance | PASS (`g_media_pkg_import`, 14 checks, bb.3 + 1.0.1) |
| Contract validation; existing contracts-v1 | PASS; PASS |
| Dependency closure | PASS (runtime and module) |
| Memory / lifecycle | PASS — no module leak; runtime reload retention unchanged and isolated (pinning obligation) |
| Physical GPU decode | **NOT RUN** (CI VM only) |
| Owner physical Windows test | NOT RUN |

Fresh artifacts (run 48259113470): owner bundle
[G-MEDIA-harness-win64](https://github.com/hassan-anari/Blueberry/actions/runs/48259113470/artifacts/16261628004)
(artifact 16261628004, ZIP 42,259,012 B, SHA-256 `681d9259ecb072fc88a5229ec54cde5d1f9f8dd3e742add390df8afffa89f951`) ·
[packages](https://github.com/hassan-anari/Blueberry/actions/runs/48259113470/artifacts/16261598291) (16261598291) ·
[evidence](https://github.com/hassan-anari/Blueberry/actions/runs/48259113470/artifacts/16262276865) (16262276865) ·
[QA reproduction](https://github.com/hassan-anari/Blueberry/actions/runs/48259113470/artifacts/16263265006) (16263265006) ·
[contract validation](https://github.com/hassan-anari/Blueberry/actions/runs/48259113470/artifacts/16261944789) (16261944789).
Digests and package file hashes: TEST_EVIDENCE.md §G02.6.

Package sizes: `runtime.ffmpeg-min 8.1.4-bb.3` ZIP 7,915,900 B, installed 19,777,807 B (23 files; DLLs identical to
bb.2, + `licenses/toolchain/`); `module.media 1.0.1` ZIP 47,198 B, installed 128,946 B (5 files; `bb_media.dll`
89,559 B); bundle installed 58,216,411 B.

## PH06-G02 changes

* Engine (`engines/media/src`): `DEC_GOT` decode result (R1); leading-picture re-seek + derived timestamps (R2);
  gap handling with resolution-based tolerance, silence ≤ 10 s, time jump > 10 s, no buffer across a jump (R3);
  threaded software re-open after a refused hardware format, diagnostics keep the device (R4); rational seek targets
  for video and audio and for format changes (R5). Module version 1.0.1.
* Harness: reference PCM adapter (`bbm_pcm_source_init2`: `start_us` from the first buffer, lazy silence for forward
  jumps, overlap drop, `total_frames` hint); tests M23–M27; soak unchanged.
* Fixtures: `audio_gap12.mkv`, `ramp48k_f32.wav`, `fine_tb_h264.mp4`, `hevc_opengop.mp4`; kvazaar variants with
  `cpuid=0` first (AVX2 crash on Intel runners).
* Packaging (R6): vendored toolchain licence texts (`engines/media/packaging/licenses/`, provenance + SHA-256);
  `runtime.ffmpeg-min 8.1.4-bb.3`, `module.media 1.0.1` (dependency `=8.1.4-bb.3`).
* CI: job `qa` runs the PR #44 QA suite (sources fetched read-only at `cbf9703f`, MSVC host, QA fixtures, QA driver)
  against this run's clean bundle, then `engines/media/tests/qa_gate.py`. Validation-copy adaptations A1 (QA-host
  printf evaluation-order NULL dereference under MSVC; original host still run for evidence), A2 (module version),
  A3 (kvazaar `cpuid=0` fallbacks) — `engines/media/tests/qa_adapt.py`; justification in TEST_EVIDENCE.md §G02.2.
  The QA branch and its evidence are untouched.

## PH06-G02 checkpoints (remote SHAs verified after each push)

| SHA | Content |
|---|---|
| `da3b735` | R1–R5 engine fixes |
| `3853d9b` | M23–M27, PCM adapter obligations, fixtures |
| `bd3fd74` | R6 licences, version bumps, QA CI job + gate |
| `bd2bd0b` | MEDIA_ENGINE / inventory docs |
| `224ff87`, `3f56035`, `8eb4c53` | GCC `-Wformat-truncation` fixes, diagnostics |
| `bcf25fb`, `c601c7f`, `6ebd275` | HEVC fixture robustness, QA adaptations A1–A3, stricter R2 gate — **tested executable** |

## Remaining integration and owner obligations

MEDIA_ENGINE.md §6, updated: N-12 + native interop CR (blocking activation); per-reader cancel proposal for the CR
(§4); host DLL search + process-lifetime runtime pinning covering every engine sharing the runtime, runtime updates at
restart; schema-1 rule for `kind: runtime`; catalogue entries `runtime.ffmpeg-min 8.1.4-bb.3` / `module.media 1.0.1`
signed by the future production key; host job cancellation wiring (process-wide `cancel_all`, re-open unrelated
readers, unload on the main thread after an idle check); host PCM adapter rules (`start_us`, discontinuities,
`total_frames`); asset `media_info` storage; UI playback; legal release review (LGPL source offer, codec patents,
project licence). Owner: physical GPU tests (`hw_diagnostics.cmd` on NVIDIA/AMD/Intel) and own media corpus (phone
HEVC/HDR, 4K) with the fresh bundle.

## Next action

Delta review of PR #39 (G02 commits `da3b735..6ebd275` + docs). QA may re-run its unmodified workflow by setting
`AUTHOR_RUN=48259113470` and `BUNDLE_SHA256=681d9259ecb072fc88a5229ec54cde5d1f9f8dd3e742add390df8afffa89f951`; its
`cmd_vcancel` needs the A1 evaluation-order fix on MSVC to report the cancellation cases.

---

# PH06-G01 handoff (historical)


Status: **READY-FOR-REVIEW.** Draft PR [#39](https://github.com/hassan-anari/Blueberry/pull/39) `phase06/media` →
`phase03/integration`. Final executable source revision **`f4d6742ecd6568c3934d9601f289717af4a22325`**, Windows CI
[run 48244650868](https://github.com/hassan-anari/Blueberry/actions/runs/48244650868) (Windows job + contract job
SUCCESS). Commits after it are documentation only (`[skip ci]`). Nothing is enabled in the product: activation stays
blocked until N-12 and the native interop CR are accepted. No merge, deployment, production key or trust root.

Documents: [MEDIA_ENGINE.md](MEDIA_ENGINE.md) (design, status mapping, ownership, requirement boundaries, **integration
obligations §6**, limitations) · [TEST_EVIDENCE.md](TEST_EVIDENCE.md) (gates, 22-test results, benchmarks, memory
analysis, hardware status, artifacts and hashes) · [DEPENDENCY_LICENSE_INVENTORY.md](DEPENDENCY_LICENSE_INVENTORY.md).

## Frozen inputs (exact)

| Input | Revision |
|---|---|
| Accepted baseline (branch point) | `001b5419ecad1b202c7d56b09a9263e18f31ed44` |
| Interop contract | `contracts/v1/native/bbf_interop_v1.h`, `contracts/v1/schemas/native/{media,engine,operations}.v1.json`, `fixtures/native/manifest-media.json` @ baseline — used directly, unmodified |
| Module ABI | `include/bbf/bbf_module.h` @ baseline (module ABI 1, core API 1) |
| Package manifest / trust | `packaging/manifests/*.md`, `src/packages/*` @ baseline (used unmodified; the real implementation is exercised by `g_media_pkg_import`) |
| PR #4 | final `0aa0039e59cdadd04ce89f8f8b50afe2a0cb2f7a`, tested `1cf1377b26c560bb9d8f1dff828fc21e6903e769`: `ffmpeg/build_ffmpeg.sh`, `ffmpeg/deps.lock`, `scripts/dll_closure.py` copied byte-identical; probe rotation/VFR rule and D3D11VA/DXVA2 attach + per-stream fallback re-implemented in the reader |
| PR #9 | final `e078bf748b17ebceca0beee26d27562adede5b88`, tested `4901a42b67a12a98b3a374ea7790b4f0f55b6b84`: runtime/module package split, runtime directory on the DLL search path, verified-entry load, live-object accounting for `active_work` |

## Deliverables

| Deliverable | Where |
|---|---|
| Native Media Engine (`media@1`, all seven table entries) | `engines/media/src`, `bb_media.dll` 87,115 bytes |
| Shared minimal FFmpeg runtime package | `runtime.ffmpeg-min` 8.1.4-bb.2: ZIP 7,899,221 B, installed 19,734,368 B (6 DLLs + licences) |
| Independently installable module package | `module.media` 1.0.0 (depends `=8.1.4-bb.2`): ZIP 31,649 B, installed 87,917 B |
| Signed engine/package manifests | schema-1 package manifests + Ed25519 detached signatures (fixture key `test-g-media-native`), `engine_manifest.json` validated against EngineManifest |
| Windows x64 testing artifact | `G-MEDIA-harness-win64` (unsigned bundle ZIP 41,444,532 B, SHA-256 `3004f9238d6862cb132be1bd0e1642e54c9253cdcd533e9462048ed9b98a2be1`) |
| Tests / benchmarks | 22/22 PASS on Windows from a clean extraction; bench, 6 soak variants, hwdiag (TEST_EVIDENCE.md) |
| Dependency / licence inventory | DEPENDENCY_LICENSE_INVENTORY.md |

Artifacts (run 48244650868): [harness bundle](https://github.com/hassan-anari/Blueberry/actions/runs/48244650868/artifacts/16255592902) ·
[packages](https://github.com/hassan-anari/Blueberry/actions/runs/48244650868/artifacts/16255382973) ·
[evidence](https://github.com/hassan-anari/Blueberry/actions/runs/48244650868/artifacts/16256047412) ·
[contract validation](https://github.com/hassan-anari/Blueberry/actions/runs/48244650868/artifacts/16256920155).

## Result summary

| Area | Result |
|---|---|
| G1 module foundation, cached pinned FFmpeg build, manifests | PASS (Windows CI) |
| G2 probe / reader / seek / audio / video | PASS (M01–M15) |
| G3 resampling, ownership, lifecycle, cancellation, errors | PASS (M05–M08, M15–M18, M20, M22) |
| G4 packages, DLL closure, real package-manager import, ASR PCM | PASS (closure gate, `g_media_pkg_import` 14/14, M05/M08/M17/M21) |
| G5 harness, regression, benchmarks | PASS on CI VM |
| Contract validation of real outputs; existing contract checks | PASS |
| Memory | no module leak; Windows per-reload growth isolated to FFmpeg DLL unload/reload (~0.2–0.36 MiB), mitigated by pinning the runtime (host obligation) |
| Physical GPU hardware decode | **NOT RUN** (CI VM: DXVA2 device present, decoder refused → software fallback, diagnosed) |
| Owner physical Windows test | NOT RUN (pending owner) |

## Exact commands

```
# CI (MSYS2 UCRT64), see .github/workflows/phase06-media.yml
JOBS=4 bash engines/media/ffmpeg/build_ffmpeg.sh "$PWD/ffmpeg-min" /d/ffwork            # cache key: hashFiles(engines/media/ffmpeg/**)
cmake -S engines/media -B build-media -G Ninja -DCMAKE_BUILD_TYPE=Release -DBB_FFMPEG_DIR=<ffmpeg-min> -DBBM_SOURCE_SHA=<sha>
cmake --build build-media -j4
python engines/media/tests/gen_fixtures.py <BtbN ffmpeg.exe, SHA-256 pinned> fixtures
python engines/media/packaging/make_packages.py --ffmpeg-prefix ffmpeg-min --module build-media/bb_media.dll \
       --harness build-media/bbmedia_harness.exe --fixtures fixtures --out dist --source-sha <sha>
python engines/media/scripts/dll_closure.py <bundle>/runtime.ffmpeg-min/bin <bundle>/module.media <bundle>/harness
cmake -S . -B build-pkg -G Ninja -DBB_FETCH_DEPS=ON -DBB_BUILD_TESTS=ON -DCMAKE_PROJECT_INCLUDE=$PWD/engines/media/tests/pkg_import/inject.cmake
cmake --build build-pkg --target g_media_pkg_import && build-pkg/g_media_pkg_import.exe dist <test pubkey> fixtures/cfr_h264_aac.mp4
# clean bundle (pwsh, PATH = System32 only, BBM_EXPECT_MINIMAL=1)
harness\bbmedia_harness.exe selftest fixtures evidence ; ... bench ; ... soak fixtures 60 ; ... hwdiag fixtures\cfr_1080p_h264.mp4
# contract job (ubuntu, hash-pinned tools/contracts/requirements.txt)
python engines/media/tests/validate_outputs.py evidence/selftest dist
```

## Checkpoints (remote SHAs, verified after each push)

| SHA | Content |
|---|---|
| `30466c6` | scaffold, PR #4 build inputs, handoff |
| `367ce26` | module (probe/reader/seek/decode), harness, regression suite, fixtures |
| `47e8123`, `11618fa` | CMake, swscale flags, audio pre-roll seek; cancellation hardening |
| `64852c9` | packaging, engine manifest, contract validation, pkg-import test, workflow (first FFmpeg build cached) |
| `f2993fe`, `6df8eee`, `ec45f1f`, `357a68d` | Windows CI fixes (harness warnings, CMake injection once, HEVC fixture) |
| `37324e8`, `f4d6742` | soak variants for retention analysis — **final executable source**, CI run 48244650868 |

## Remaining work (not in this task's scope)

Product integration obligations are listed exactly in MEDIA_ENGINE.md §6: N-12 + interop CR; host DLL search for
runtime packages and runtime pinning; schema-1 rule for `kind: runtime` packages (entry/module_abi); catalogue entries
signed by the future production key; host-job wiring of `cancel_all`; host `bbf_pcm_source_v1` for ASR; asset
`media_info` storage; UI playback clock/waveform/error text; owner physical GPU tests (NVIDIA/AMD/Intel) and owner
media corpus (phone HEVC/HDR, 4K).

## Next action

Owner review of PR #39; owner runs the `G-MEDIA-harness-win64` bundle (`run_selftest.cmd`, `run_bench.cmd`,
`hw_diagnostics.cmd`, plus own MP4/MOV files) on physical Windows machines and returns `evidence\`.
