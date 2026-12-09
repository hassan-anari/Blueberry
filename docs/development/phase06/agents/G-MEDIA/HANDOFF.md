# G-MEDIA — Phase 06 native Media Engine (PH06-G01) — handoff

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
