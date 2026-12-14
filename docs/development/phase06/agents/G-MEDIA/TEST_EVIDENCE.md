# G-MEDIA — test and benchmark evidence

## PH06-G03 N1 remediation — overlapping audio timestamps (current)

Tested executable source: **`63c67513b0228d5a85bdbc7ff26d5acf16feb55e`** (engine source unchanged since `61e0c5a`;
later commits are documentation only). Windows CI: [run 48328783730](https://github.com/hassan-anari/Blueberry/actions/runs/48328783730)
— all three jobs SUCCESS:
[Windows build/packages/clean-runtime tests + M28 negative control](https://github.com/hassan-anari/Blueberry/actions/runs/48328783730/job/148391132837),
[independent QA02 suite + gate + DA4 negative control](https://github.com/hassan-anari/Blueberry/actions/runs/48328783730/job/148393719411),
[contract validation](https://github.com/hassan-anari/Blueberry/actions/runs/48328783730/job/148393719567).
Existing `contracts-v1`: SUCCESS (runs 48328784088, 48328805095). Runner `windows-2025` VM; MSYS2 UCRT64 GCC 16.2.0;
QA host MSVC (C11). FFmpeg cache **hit** (key unchanged, no rebuild); the six runtime DLLs are byte-identical to the
6ebd275 bundle (checked in CI against the downloaded artifact).

Evidence classes: **Windows CI** (VM, synthetic fixtures) — the acceptance basis here · **local dev** (Linux, reported
by the previous session: DA0–DA7 PASS, 28/28, 6ebd275 M28 drift 26064 — preliminary only, now confirmed on Windows) ·
**physical owner / GPU** (NOT RUN).

### G03.1 Gate summary (run 48328783730)

| Check | Corrected build (`63c6751`, module 1.0.2) | Previous build (`6ebd275`, run 48259113470, module 1.0.1) |
|---|---|---|
| Author suite (clean bundle, PATH = System32) | **28 PASS / 0 FAIL / 0 NOT RUN** (workflow now requires exactly 28/28) | — |
| M28 overlap regression | **PASS** — 480000 samples, index == time at pulls 4800 / 997 / 480000, 0 silence, 0 discontinuities; 13 exact seeks (12 sample targets + 10/3 s); 16 kHz: 160000 frames, 0 discontinuities, equal to the clean-ramp reference (worst diff 0.0 outside ±4 ms of the overlap points); cancel + active_work 0; overlap diagnostics logged | **FAIL (negative control)** — 362064 index≠time, end 506064 (+26064 samples), first mismatch time 144000 → index 134400; 7 wrong seeks (e.g. seek 192000 → index 182400) |
| QA02 delta DA0–DA7 (QA source `0593e26c`, unmodified) | **8/8 PASS** | DA4 **FAIL** (negative control): 489600 samples, 345600 index≠time, drift 9600; seek(4 s) → index 182400. DA0–DA3, DA5–DA7 PASS |
| DA4 corrected | 480000 samples, 0 index≠time, drift 0, 0 discontinuities; index 144000/192000/240000 at time 144000/192000/240000; **seek(4 s) → time 192000, index 192000** | — |
| DA1 / DA2 / DA3 / DA5 forward gaps | 12 s gap: 1 discontinuity at 768000, end 960000 = media; 5 s gap: 240000 silence; jitter: 5616 silence, 0 drift; 16 kHz mono gap: jump to 256000, end 320000 | — |
| DA6 rational audio seeks / DA7 shuffled exact seeks | 8/8 exact; 0/200 wrong on every HEVC/H.264 stream (≤ 8.2 ms per seek+read) | — |
| QA02 suite Q01–Q22 | Q01–Q21 PASS (Q01 with `QA_EXPECT_VERSION=1.0.2`), Q22 NOT_RUN by design | — |
| QA cancellation (separate processes, 7 delays × read/seek × I420/BGRA) | **28/28 ok** | — |
| N2 / Q21 (300 reopen cycles) | PASS outright (20.67 → 25.82 MiB, slope 1089 B/cycle < 2048) — N2 disposition not needed | — |
| Memory plateau (QA02 memprobe, 200 × 1080p) | auto slope(100–199) 16.5 KiB/pass, off 8.3 KiB/pass, unload 0 | — |
| Fuzz / reload retention | gate PASS (0 crash / 0 timeout; runtime-pinned slope < ½ full reload) | — |
| Package-manager acceptance (`g_media_pkg_import`, real test-trust build) | PASS with `runtime.ffmpeg-min 8.1.4-bb.3` + `module.media 1.0.2` | — |
| DLL closure | PASS (module imports runtime + system DLLs only; no avfilter; no MinGW/MSVC runtime DLLs) | — |
| Contract validation of real outputs | PASS | — |
| Runtime identity | six DLLs byte-identical to the previously accepted bundle; runtime version 8.1.4-bb.3 | — |

The QA gate (`engines/media/tests/qa_gate.py`) reported 12/12 criteria PASS: R1–R5 (G02), N1 DA0–DA7, N2 Q21
disposition, no regression Q01–Q20, memory plateau, fuzz, reload isolation, DA4 negative control.

### G03.2 CI changes and the failures found on the way (runs in order)

| Run | Head | Result | Cause → fix |
|---|---|---|---|
| 48320519368 | `e32455c` | cancelled | superseded (annotation-limit fix of the gate) |
| 48320731894, 48321536693, 48321991621 | `61589fc`, `35c0b8e`, `410d716` | Windows build FAIL | GCC 16 `-Werror=misleading-indentation` in the new M28 reference loops (Linux build did not flag it); diagnostics surfaced as annotations → loops split in `5fa9a56` (no behaviour change) |
| 48322474448 | `5fa9a56` | FAIL at M28 negative control | **real gap**: `audio_overlap_ramp.mkv` was never generated on Windows (relative entries in the ffconcat list are resolved against the list's own directory), and M28 returned NOT_RUN so the suite still reported success (27/0/1). Fixed in `00656d4`/`34438a3`: absolute concat paths; a missing M28 fixture is a FAIL in CI; the workflow requires 28/28 PASS |
| 48323451503 | `34438a3` | FAIL at M28 negative-control step | 28/28 PASS and M28 FAIL on 6ebd275 as intended, but the step inherited the previous module's non-zero selftest exit → explicit `exit 0` after the M28 check (`74657de`) |
| 48324347495 | `74657de` | Windows ✅, QA gate FAIL on one criterion | author-added memprobe criterion: auto-mode driver slope over the last two thirds 73.8 KiB/pass (video-only decode; N1 is audio-only). Criterion moved to the QA02 plateau window (passes 100–199, QA02_DELTA_REPORT.md §5) and the private-bytes series is now reported (`63c6751`). Every other criterion, including N1 and both negative controls, passed in this run |
| **48328783730** | **`63c6751`** | **all SUCCESS** | acceptance run |

Workflow (`.github/workflows/phase06-media.yml`): QA source pinned to `0593e26c` (QA02 FINAL-DELTA-VERDICT head);
no validation-copy adaptations any more (QA02 carries A1, version-from-manifest and A3; `qa_adapt.py` kept as G02
history only); `QA_EXPECT_VERSION=1.0.2`; previous build downloaded from run 48259113470 and SHA-256-verified
(`681d9259…f951`) in both jobs; runtime identity check; build diagnostics as annotations on failure. Nothing in the
QA branch, its sources or its expected results was changed.

N2 disposition (Q21): PASS, or FAIL **only** on the slope criterion with 0 open/read failures, `active_work` 0 and a net
private-bytes change over 300 cycles ≤ 600 KiB (the same 2 KiB/cycle budget end to end) → OBS-N2. Not needed in the
acceptance run (Q21 passed outright). Memory and lifecycle guarantees of G02 are unchanged; the memprobe plateau
criterion is an addition.

### G03.3 Artifacts (run 48328783730, 30 days)

| Artifact | ID | Size | Digest (artifact ZIP, SHA-256) | Content |
|---|---|---|---|---|
| [G-MEDIA-harness-win64](https://github.com/hassan-anari/Blueberry/actions/runs/48328783730/artifacts/16294959843) | 16294959843 | 43,960,507 B | `67360dadb9ba50c44993f62cb4e86b51b5f737062b907aeb7a61cb971520b573` | owner test bundle (contains the ZIP below) |
| [G-MEDIA-packages-win64](https://github.com/hassan-anari/Blueberry/actions/runs/48328783730/artifacts/16297403212) | 16297403212 | 7,958,004 B | `95a705bce381870de08b0a042e450a0077e4e8dd3460a6d13fbaeb06972f9900` | test-signed packages, SIZES, SHA256SUMS |
| [G-MEDIA-evidence](https://github.com/hassan-anari/Blueberry/actions/runs/48328783730/artifacts/16296739360) | 16296739360 | 751,280 B | `bb613c3dff6ac5514c3059107ee2cb86e33a8e1ff6db589cb1607901f10549e3` | selftest, M28 negative control, runtime identity, bench/soak, closure, pkg import |
| [G-MEDIA-qa-reproduction](https://github.com/hassan-anari/Blueberry/actions/runs/48328783730/artifacts/16299120701) | 16299120701 | 1,338,536 B | `86e7988b7fbb7b79445caf231424c69948174b25fb4c079beb2f54e1b12c2527` | QA02 run, gate, DA4 negative control |
| [G-MEDIA-contract-validation](https://github.com/hassan-anari/Blueberry/actions/runs/48328783730/artifacts/16298042530) | 16298042530 | 376 B | `5a9f8a8836413325a193696c1349d55c032ebecfc2a9c01030304f8b8fbb8f3e` | contract validation report |

Bundle ZIP `G-MEDIA-harness-win64.zip`: 44,662,948 B, SHA-256 `f688c30491e4028201b94e022d1b98c51dcd4e853adacd5fef52575b00a2816b`;
bundle installed 62,178,795 B.

| Package file | SHA-256 |
|---|---|
| `runtime.ffmpeg-min-8.1.4-bb.3.zip` (7,915,901 B; installed 19,777,807 B; 23 files) | `0dd81119bffc828a67d2ce695e1b5c9bb8ba08bd7347b5dbdf8c1b5477bc8eb1` |
| `runtime.ffmpeg-min-8.1.4-bb.3.manifest.json` | `50bfd312c838aa065e5a92f89cded890ec8ed537bdee50097918339fb328c910` |
| `runtime.ffmpeg-min-8.1.4-bb.3.manifest.json.sig` | `56f5eaca3879724b04108b9139c969853d138f7df9c15541262168b200671dec` |
| `module.media-1.0.2.zip` (48,109 B; installed 131,178 B; 5 files; `bb_media.dll` 91,791 B) | `c73d354a9f5c7a0de8318ad3108de34b53ce49f754c06ae5803c224b268be8fb` |
| `module.media-1.0.2.manifest.json` | `b0ca5d28a33ead63efd5c4cb690c64a555e0043bed8b05c46c750a6ae7d7d8d7` |
| `module.media-1.0.2.manifest.json.sig` | `e25f1345ba5af3be17d4cc7334d1a9cdff7299cca08440f26dfe42da5b068061` |

Runtime DLL sizes (unchanged): avcodec-62 10,433,536 · avformat-62 906,240 · avfilter-11 3,560,960 · avutil-60
2,557,952 · swresample-6 176,640 · swscale-9 2,032,128 bytes. The runtime package archive is re-created per run (7,915,901 B
now vs 7,915,900 B in G02), so its hash differs; its six DLLs are byte-identical to G02 (CI check). Signatures use the fixture
key `test-g-media-native` (test-only, refused by production builds).

Not run: physical GPU decode, owner physical Windows test, legal review (separate gates).

---

## PH06-G02 remediation (previous)

Tested executable source: **`6ebd27563a33ffc22982e16e3e2cb33ba3c5ca59`** (later commits are documentation only).
Windows CI: [run 48259113470](https://github.com/hassan-anari/Blueberry/actions/runs/48259113470) — all three jobs SUCCESS:
[Windows build/packages/clean-runtime tests](https://github.com/hassan-anari/Blueberry/actions/runs/48259113470/job/148148169926),
[independent QA suite + remediation gate](https://github.com/hassan-anari/Blueberry/actions/runs/48259113470/job/148150354313),
[contract validation](https://github.com/hassan-anari/Blueberry/actions/runs/48259113470/job/148150354361).
Runner `windows-2025` VM (Hyper-V video adapter), MSYS2 UCRT64 GCC 16.2.0; QA host MSVC (C11). Pinned FFmpeg cache
reused: the six runtime DLLs are byte-identical to PH06-G01 (`ffmpeg-dll-sha256.txt` diff empty; no FFmpeg rebuild).
Evidence classes: **Windows CI** (VM, synthetic fixtures) · **local dev** (Linux aarch64 + Debian FFmpeg 7.1, used only
to develop/localise) · **physical owner test** (NOT RUN).

### G02.1 QA findings → result

| Finding | Remediation | Acceptance check (QA_REPORT.md §7) | Result |
|---|---|---|---|
| D1 video cancel crash/hang | R1: `DEC_GOT` ≠ `BBF_CANCELLED`, all callers audited | QA `cancel_read`/`cancel_seek` (separate processes) **16/16 ok**, max latency 1.5 ms, `active_work` 0, unload OK; author M23 16/16 + 4 concurrent readers | **PASS** |
| D2 HEVC RA / open-GOP seek | R2: re-seek to the previous key frame for leading pictures; derived timestamps | QA Q12: `luma_hevc_ra.mp4` (kvazaar RA, CRA + RASL) **100/100**, `luma_hevc_opengop_x265.mp4` 100/100, `luma_hevc.mp4` 100/100, `luma_bframes_x264.mp4` 100/100; author M24 1407 seeks exact | **PASS** |
| D3 > 10 s gap timeline | R3: time jump to media time, sub-20 ms gaps filled, adapter fills lazily | QA Q10 `gap_12s.mkv` time end 20.00 s, seek(17 s) = 17.000 s; `gap_15ms` 48000 frames (was 47760: compression removed); author M25 | **PASS** |
| D4 single-threaded fallback | R4: threaded software re-open when hw format refused | QA perf `auto`/`off`: 1080p **0.94** (1102.5 / 1174.6 fps), 360p **0.98** (6619.6 / 6777.0) — was 0.46 / 0.53; author M27 | **PASS** |
| D5 seek rounding | R5: rational targets | QA Q06 PASS (11/11 sample-unit seeks), Q12 1 µs-before and 3 MHz exact (no OBS); author M26 | **PASS** |
| D6 licence inventory | R6: libstdc++/libgcc (GPL-3.0 + GCC RLE 3.1), winpthreads notices | texts in `runtime.ffmpeg-min/licenses/toolchain/` and `module.media/licenses/toolchain/`; inventory §1a | **DONE** (not a legal approval) |

Remediation gate `engines/media/tests/qa_gate.py` over the QA outputs: **PASS** (8/8 criteria). The same gate applied to
QA's original evidence (run 48251535522, reviewed build) reports FAIL on R1–R5 — it discriminates.

### G02.2 Independent QA suite (PR #44 @ `cbf9703f`, MSVC host) against this build — 21 PASS, 0 FAIL, 0 OBS, 1 NOT_RUN

| ID | Test | Result | Detail (truncated) |
|---|---|---|---|
| Q01 | module ABI, negotiation, media@1 table, instance rules | PASS | desc size 96 (min 96), media table min 64; media@1 size 64 |
| Q02 | probe metadata vs generator parameters | PASS |  |
| Q03 | no external path disclosure (JSON, err, log) | PASS | 3 module log lines scanned |
| Q04 | status mapping, argument validation, NULL handles | PASS |  |
| Q05 | exact audio sample continuity (index ramp) | PASS | 480000 frames in 5 reads, exact |
| Q06 | audio seek exactness (sample/ms rationals, bounds) | PASS |  |
| Q07 | output format change keeps exact continuity | PASS |  |
| Q08 | resampling and downmix quality (16 kHz mono f32) | PASS | 440 Hz 44.1k->16k mono: amp 0.5000 lag -0.000 smp residual 0.00000; antiphase peak 0.00e+00; full scale peak 0.9948 amp 0.9900; 7 kHz amp 0.2390; 9.5 kHz alias at 6.5 kHz 0.00000 (94.4 dB below 0.25) |
| Q09 | independent asr@1 pull source over 600 s | PASS | 9600000 frames, 20 pulls, 293 ms, max engine bytes held 0, private +3.7 MiB |
| Q10 | timestamp gaps and audio start offset | PASS | gap_15ms.mkv: 48000 frames, 0 discontinuities; gap_300ms.mkv: 48000 frames, 0 discontinuities; gap_12s.mkv: 128000 frames delivered, time-field end 20.00 s, media end 20.0 s, 1 discontinuities; gap_12 |
| Q11 | CFR frame identity and exact timing (H.264, MKV, HEVC) | PASS | luma_cfr25.mp4: 100 frames in order, exact times, duration[1]=512; luma_cfr25.mkv: 100 frames in order, exact times, duration[1]=40; luma_hevc.mp4: 100 frames in order, exact times, duration[1]=512; l |
| Q12 | video seek boundaries (frame-exact, mid-frame, EOS, fine time base) | PASS | luma_hevc_ra.mp4: 100/100 exact-frame seeks correct; luma_bframes_x264.mp4: 100/100 exact-frame seeks correct; luma_hevc_opengop_x265.mp4: 100/100 exact-frame seeks correct; luma_hevc.mp4: 100/100 exa |
| Q13 | VFR timing and seeks (explicit timestamps) | PASS | vfr_luma.mp4: 50 frames, identities and times exact; vfr_luma.mkv: 50 frames, identities and times exact |
| Q14 | pixel formats, colour matrix/range, odd sizes | PASS | P010 word for Y=180: 0xb400; colour_bars_360.mp4 640x360 matrix=unknown range=unknown -> 601, max RGB dev 3; P010 word for Y=180: 0xb400; colour_bars_720.mp4 1280x720 matrix=unknown range=unknown -> 7 |
| Q15 | rotation 90/180/270 applied and reported | PASS |  |
| Q16 | audio-only and video-only sources | PASS |  |
| Q17 | truncated/corrupt inputs end cleanly and bounded | PASS | trunc_5.mp4: probe -4 open -4 video 0 frames(end 0) audio 0(end 0); trunc_mid.mp4: probe 0 open 0 video 45 frames(end -3) audio 0(end -24); trunc_95.mp4: probe 0 open 0 video 94 frames(end -3) audio 0 |
| Q18 | producer-owned buffers, retain/release, accounting, unload refusal | PASS | bytes_reserved 209389 for >= 153600 payload bytes; 60x1080p BGRA retained after close: +475 MiB, after release -3.9 MiB |
| Q19 | cancellation latency (audio read, probe) and recovery | PASS | audio cancel latency 0.0 ms after 6448 reads (video cancellation: separate processes cancel_read/cancel_seek); probe cancel latency 1.8 ms; full probe of big_600s.wav 311 ms (fingerprint of ~115 MB) |
| Q20 | concurrent readers on 8 threads | PASS | 8 threads x 24 iterations (probe/open/read/seek/close, mixed formats) in 601 ms |
| Q21 | repeated reopen in one load (bounded memory) | PASS | 300 open/read/close cycles: private 25.03 -> 23.22 MiB, slope -24189 B/cycle (50..299) |
| Q22 | hardware decode modes | NOT_RUN | covered by the separate perf runs (process env BBF_MEDIA_HWDEC differs per process); see perf_*.json |

Q22 is NOT_RUN by QA design (hardware modes are measured by the separate perf processes). Other QA steps: cancel 16/16
ok; perf as above (`require` → `BBF_E_UNSUPPORTED` on the VM, as designed); reload retention full 216.5 KiB/cycle,
runtime pinned 38.6 KiB/cycle (7,080 → 8,684 KiB, allocator oscillation), bare runtime only 177.6 KiB/cycle; fuzz 180
mutants (6 seeds) 0 crash / 0 timeout, max 0.05 s; QA `verify_artifacts.py` PASS on the new packages and bundle.

**Validation-copy adaptations** (QA branch untouched; `engines/media/tests/qa_adapt.py`, diff in the artifact
`qa_adaptations.diff`):
* **A1** `cmd_vcancel` result line: `h.d->active_work(h.m)` and `host_unload(&h)` were arguments of one `printf`; MSVC
  evaluates right to left, so the unload (which zeroes the host struct) ran first and `active_work` dereferenced NULL
  → 0xC0000005 inside the QA host once a cancellation completes cleanly. Evidence in the same run
  (`qa_host_a1_comparison.txt`): the original QA host exits -1073741819 with no output on `cancel_read`/`cancel_seek`,
  the adapted copy prints `"result":"ok","status":1,"active_work_after":0,"unload":0`. Only the evaluation order
  changed; printed fields and the ok/bad rule are unchanged.
* **A2** Q01 expected descriptor version `1.0.0` → `1.0.1` (the remediated module; package content changed).
* **A3** QA fixture generator: kvazaar `cpuid=0` fallback variants appended after the unchanged original variants (the
  BtbN kvazaar AVX2 path crashes on Intel runners; QA's own run used an AMD runner). In run 48259113470
  `luma_hevc_ra.mp4` was produced by the first fallback = QA's first-choice parameters `qp=8,gop=8,period=24,open-gop=1`
  without SIMD. Expectations unchanged.

### G02.3 Author regression suite (clean bundle, PATH = System32 only) — 27 PASS, 0 FAIL, 0 NOT RUN

### Regression suite: 27 PASS, 0 FAIL, 0 NOT RUN (minimal build expected: True)

| ID | Test | Result | ms | Detail |
|---|---|---|---|---|
| M01 | module load, negotiation, media@1 table (>=64 bytes) | PASS | 0 | load 3.3 ms create 0.1 ms |
| M02 | probe every fixture (MediaInfo JSON, no paths) | PASS | 316 | 20 files probed (schema/semantic validation: validate_outputs.py) |
| M03 | probe properties: CFR/VFR, rotation, missing streams, layouts | PASS | 20 |  |
| M04 | invalid input, corrupt, unsupported, forbidden paths | PASS | 1 | open(unsupported_mpeg4.mp4)=-20 no supported audio/video stream; open(unsupported.mp3)=-20 container mp3 is not supported by this media engine build; open(unsupported.ogg)=-20 container ogg is not supported by this media |
| M05 | 16 kHz mono f32 PCM for asr@1 (pull source, continuity) | PASS | 178 | peak 0.624 rms 0.250; 96256 frames, 1 pulls, 163 ms |
| M06 | sample formats x rates x channel layouts | PASS | 182 | 216 format/rate/layout cases |
| M07 | output format change keeps time continuous | PASS | 15 |  |
| M08 | timestamp gap filled with silence (PCM continuity) | PASS | 1 | 48000 frames for 3.0 s with a 0.5 s timestamp gap |
| M09 | video decode H.264/HEVC/AV1/VP9 frame counts | PASS | 171 | cfr_h264_aac.mp4=179; video_only_h264.mp4=75; hevc_aac.mp4=48; av1_10bit.mkv=24; vp9_opus.webm=60; vfr_h264.mkv=82;  |
| M10 | pixel formats bgra/rgba/nv12/i420/p010 | PASS | 69 | 12 cases |
| M11 | accurate seek (video frame at t, audio sample at t, bounds) | PASS | 74 |  |
| M12 | rotation 90/180/270 applied == clockwise pixels | PASS | 65 |  |
| M13 | variable frame rate timing | PASS | 46 | vfr_h264.mp4 82 frames, 33333..100000 us; vfr_h264.mkv 82 frames, 33000..100000 us;  |
| M14 | missing audio / missing video streams | PASS | 15 |  |
| M15 | truncated and corrupt files end cleanly | PASS | 94 | truncated.mp4: 98 frames, 51883 samples, ended with -3; corrupt_mid.mp4: 150 frames, 96256 samples, ended with -3;  |
| M16 | retained buffers outlive the reader; unload refused | PASS | 21 |  |
| M17 | cancellation <= 250 ms (cancel_all, PCM source) | PASS | 59 | long_audio_aac.m4a: cancelled after 988800 frames, latency 0.0 ms |
| M18 | concurrent readers on 4 threads | PASS | 25 |  |
| M19 | UTF-8 (Persian) file name | PASS | 3 |  |
| M20 | software fallback and hwdec modes | PASS | 67 | auto: software (fallback reason logged) |
| M21 | long-running bounded memory (600 s audio, 3600 frames) | PASS | 1117 | audio 600 s: 394 ms (1523.7x realtime), peak WS +11 MiB; video 3600 frames 723 ms, WS delta -5 MiB |
| M22 | repeated module load/unload (30 cycles) | PASS | 601 | 30 cycles: load+create avg 1.62 ms, teardown avg 0.69 ms, private bytes +11684 KiB |
| M23 | video cancellation: reads, accurate seeks, concurrent readers (D1) | PASS | 4465 | 16/16 single-reader cancellations (read+seek, I420+BGRA, 4 delays) + 4 concurrent readers: BBF_CANCELLED, worst latency 7.3 ms, active_work 0, unload ok |
| M24 | frame-exact seek on reordered/open-GOP HEVC and B-frames (D2) | PASS | 7103 | hevc_opengop.mp4: 100 frames x 3 targets exact; hevc_aac.mp4: 48 frames x 3 targets exact; cfr_h264_aac.mp4: 179 frames x 3 targets exact; vfr_h264.mp4: 82 frames x 3 targets exact; fine_tb_h264.mp4: 60 frames x 3 target |
| M25 | > 10 s audio gap: time == media time, PCM adapter fills (D3) | PASS | 27 | time end 20.000 s, 1 jump; adapter 320000 frames incl. 192000 silence, start_us 0 |
| M26 | rational seek: sample units, 3 MHz time base (D5) | PASS | 279 | fine_tb_h264.mp4: 60 frames x 3 targets exact; 9 sample-unit audio seeks exact |
| M27 | software fallback keeps decoder threads (D4) | PASS | 1319 | cfr_1080p_h264.mp4: auto 962 fps, off 986 fps (best of 2); device present, format refused: threaded software re-open logged |


New in G02: M23 (D1), M24 (D2), M25 (D3 + adapter obligations), M26 (D5), M27 (D4). M24 now fails when the HEVC
fixtures are missing in CI (no silent skip). Package-manager acceptance (`g_media_pkg_import`, real test-trust build):
**PASS** 14/14 with `runtime.ffmpeg-min 8.1.4-bb.3` + `module.media 1.0.1`. DLL closure: **PASS** (module imports only
avcodec/avformat/avutil/swresample/swscale + KERNEL32/UCRT; no avfilter; no MinGW/MSVC runtime DLLs). Contract
validation of real outputs (probe JSONs, engine manifest, package manifests/signatures/inventories): **PASS**.
Existing `contracts-v1` checks: PASS on every pushed head.

### Benchmarks (CI VM, clean extracted bundle)

| Metric | Value |
|---|---|
| startup.load_ms | 3.45 |
| startup.create_ms | 0.01 |
| startup.private_mib_before | 1.2 |
| startup.private_mib_loaded | 4.4 |
| probe_1080p_ms | 20.0 |
| decode_1080p_nv12.total_ms | 355.2 |
| decode_1080p_nv12.fps | 844.5 |
| decode_1080p_nv12.cpu_ms | 1203 |
| decode_1080p_nv12.peak_ws_mib | 46.0 |
| decode_1080p_bgra.total_ms | 660.2 |
| decode_1080p_bgra.fps | 454.4 |
| decode_1080p_bgra.cpu_ms | 1250 |
| decode_1080p_bgra.peak_ws_mib | 52.7 |
| decode_1080p_i420_zero_copy.total_ms | 271.2 |
| decode_1080p_i420_zero_copy.fps | 1106.4 |
| decode_1080p_i420_zero_copy.cpu_ms | 969 |
| decode_1080p_i420_zero_copy.peak_ws_mib | 52.7 |
| pcm16k_600s.frames | 9600000 |
| pcm16k_600s.ms | 408.1 |
| pcm16k_600s.x_realtime | 1470.3 |
| pcm16k_600s.cpu_ms | 406 |
| pcm16k_600s.pulls | 20 |
| seek_1080p_gop60.avg_ms | 55.6 |
| seek_1080p_gop60.worst_ms | 74.9 |
| teardown.unload_ms | 0.87 |
| teardown.private_mib_after_work | 8.1 |
| teardown.private_mib_after_unload | 5.2 |
| teardown.private_mib_after_heap_trim | 5.1 |
| teardown.peak_ws_mib | 53.5 |

Reading: startup ≈ 3.5 ms, unload < 1 ms. 1080p software decode is now **845 fps NV12 / 1106 fps I420 / 454 fps
BGRA** on the CI VM (G01: 410 / 588 / 269) because the `auto` path no longer runs single-threaded after DXVA2 refuses
the stream (R4); CPU time rises accordingly (frame threads) and peak working set is 53.5 MiB (G01 36 MiB; frame-thread
buffers, still bounded). 600 s → 16 kHz PCM in 0.41 s (≈1470×). Accurate seek in GOP-60 1080p ≈ 56 ms average.
CI VM numbers, not reference hardware.

### G02.4 Memory and lifecycle (Windows CI, private bytes after heap trim)

| Variant | Cycles | Start → median 10–19 → median last 10 (MiB) | Floor (min last 20) |
|---|---|---|---|
| module kept loaded, hwdec off | 60 | 4.96 → 5.96 → 13.59 | 5.71 (flat floor; 6↔13 MiB allocator oscillation) |
| module kept loaded, hwdec auto | 60 | 6.96 → 7.85 → 12.05 | 7.93 |
| module reloaded, runtime pinned, auto | 200 | 6.93 → 8.67 → 16.50 | 8.61 (≈ +1.7 MiB over 200 cycles) |
| module reloaded, runtime pinned, off | 60 | 4.96 → 5.65 → 14.20 | 5.70 |
| module **and runtime** reloaded, auto | 200 | 4.04 → 8.24 → **47.79** | 40.08 (≈ 225 KiB per runtime reload) |
| module and runtime reloaded, off | 60 | 2.03 → 6.75 → 20.14 | 11.12 |

Unchanged conclusion (independently confirmed by QA's bare-runtime measurement, 177.6 KiB/cycle with no module): the
growth comes from unloading/reloading the FFmpeg DLL set itself; with the runtime pinned the floor is flat (allocator
retention). Process-lifetime runtime pinning stays a host obligation (MEDIA_ENGINE.md §6.9). Lifecycle checks
(M16, M18, M22, M23; QA Q18–Q21): outstanding buffers outlive the reader, unload refused while buffers are held,
`active_work` 0 after every cancellation, repeated load/unload and reopen bounded.

### G02.5 Hardware acceleration

### Hardware decode diagnostics

| Mode | Status | Frames | fps | Hardware frames | Decoder |
|---|---|---|---|---|---|
| auto | 0 | 300 | 856.7 | False | reader closed: video frames hw=0 sw=300 device=dxva2 fallback=decoder did not offer dxva2_vld for this stream (profile/format unsupported by the driver): software fallback (software decoder re-opened with 4 threads) |
| off | 0 | 300 | 939.2 | False | reader closed: video frames hw=0 sw=300 device=none fallback=hardware decode disabled (BBF_MEDIA_HWDEC=off) |
| require | -20 | 0 | 0.0 | False | reader closed: video frames hw=0 sw=1 device=dxva2 fallback=decoder did not offer dxva2_vld for this stream (profile/format unsupported by the driver): software fallback |


* Software fallback + diagnostics: **PASS** (Windows CI). The refusing device stays named in the log, with the threaded
  re-open. `off` never creates a device; `require` refuses software frames with `BBF_E_UNSUPPORTED`.
* **Physical GPU hardware decode: NOT RUN.** The CI VM's DXVA2 device on the Hyper-V adapter is not GPU acceptance.

### G02.6 Artifacts (run 48259113470, retention 30 days)

| Artifact | ID | Actions digest |
|---|---|---|
| [G-MEDIA-harness-win64](https://github.com/hassan-anari/Blueberry/actions/runs/48259113470/artifacts/16261628004) (bundle ZIP 42,259,012 B, file SHA-256 `681d9259ecb072fc88a5229ec54cde5d1f9f8dd3e742add390df8afffa89f951`) | 16261628004 | `sha256:8092cccd001bdc6b4dd52ac659ad35adcd0cfe21875cc3d08810cca8dce8ffdf` |
| [G-MEDIA-packages-win64](https://github.com/hassan-anari/Blueberry/actions/runs/48259113470/artifacts/16261598291) | 16261598291 | `sha256:dcc5a40c022184fa985193b4a1ca7bf23d669574661b7c493ff58d6073ddad8f` |
| [G-MEDIA-evidence](https://github.com/hassan-anari/Blueberry/actions/runs/48259113470/artifacts/16262276865) | 16262276865 | `sha256:fc486342d6573a7586bc53339b6442cc8d284acf6fa7aecfe7f5f46fc94335ed` |
| [G-MEDIA-qa-reproduction](https://github.com/hassan-anari/Blueberry/actions/runs/48259113470/artifacts/16263265006) | 16263265006 | `sha256:d9f841be3411dd7cba2080d671611ea38023068796e3b4119a3ab9066f35e7e0` |
| [G-MEDIA-contract-validation](https://github.com/hassan-anari/Blueberry/actions/runs/48259113470/artifacts/16261944789) | 16261944789 | `sha256:077296536f65a5b40c275c8d6f84fbdb5314c54396c9c8077e4f2d5c9fb3dd40` |

### Package sizes

| Package | Compressed (ZIP) | Installed | Files |
|---|---|---|---|
| runtime.ffmpeg-min 8.1.4-bb.3 | 7,915,900 | 19,777,807 | 23 |
| module.media 1.0.1 | 47,198 | 128,946 | 5 |

Runtime DLLs: avcodec-62.dll 10,433,536, avformat-62.dll 906,240, avfilter-11.dll 3,560,960, avutil-60.dll 2,557,952, swresample-6.dll 176,640, swscale-9.dll 2,032,128; module DLL 89,559 bytes; bundle installed 58,216,411 bytes.


Package files (`SHA256SUMS.txt`):

```
8462a14fba90f5078ebed35da49513c593bc2b54533a46a3416c65bddd536211  packages/module.media/module.media-1.0.1.manifest.json
f60439795649ebf707f2f733374a914d946ffe6d512c94e23384a18b27527c5c  packages/module.media/module.media-1.0.1.manifest.json.sig
66b2c9ad0156a8970a6b1fce3a4508ca22bd86eec85b0cdaab2a35ec0f097d7d  packages/module.media/module.media-1.0.1.zip
5900814c86238b75b389c26ed4ff3063b8de1cc9003cc0e86998234d6532af3e  packages/runtime.ffmpeg-min/runtime.ffmpeg-min-8.1.4-bb.3.manifest.json
49e46fa9bed8ea8b8f840d8fb105aeb86dc61a75e20b7905cf177d70f5111bec  packages/runtime.ffmpeg-min/runtime.ffmpeg-min-8.1.4-bb.3.manifest.json.sig
25d3566089936e6db1fd6fdc3ca9625c247add18b1728f74d2bb1072b0dc1887  packages/runtime.ffmpeg-min/runtime.ffmpeg-min-8.1.4-bb.3.zip
```

Intermediate G02 runs (fixes found by CI, kept for traceability): 48255105318 / 48255605453 (GCC
`-Wformat-truncation` on the new diagnostic), 48255996144 (engine green; QA gate exposed QA-host defect A1 and Q01
version A2), 48257302833 (kvazaar crash → M24 missing HEVC fixtures, now a failure), 48257986680 (all green but QA's
`luma_hevc_ra.mp4` not generated on an Intel runner → gate tightened + A3).

---

## PH06-G01 (historical: first implementation, superseded by G02)

Source under test: `f4d6742ecd6568c3934d9601f289717af4a22325` (final executable source revision; later commits are
documentation only). Windows CI: [run 48244650868](https://github.com/hassan-anari/Blueberry/actions/runs/48244650868)
— [Windows job](https://github.com/hassan-anari/Blueberry/actions/runs/48244650868/job/148100003001) SUCCESS,
[contract job](https://github.com/hassan-anari/Blueberry/actions/runs/48244650868/job/148101860883) SUCCESS.
Runner: GitHub `windows-2025` VM, MSYS2 UCRT64 GCC 16.2.0, CMake 4.5.1. Tests run from a **clean extraction** of the
owner bundle ZIP with `PATH = System32;Windows` (no MSYS2, no compiler, no Python).

Evidence classes: **Windows CI** (real x64 execution on a VM, synthetic fixtures) · **local dev** (Linux aarch64, Debian
FFmpeg 7.1 shared libs, same sources, pre-CI only) · **physical owner test** (not yet run).

### G01 1. Gates in the Windows job

| Gate | Result |
|---|---|
| Pinned minimal FFmpeg n8.1.4 build from source (PR #4 script, cache key = script + deps.lock hash; first build ~9 min, then cache hit) | PASS |
| Licence gate: no `--enable-gpl/nonfree/version3` | PASS |
| `bb_media.dll` + harness, C99 `-Werror` (module also `-Wshadow -Wstrict-prototypes -Wmissing-prototypes`) | PASS |
| DLL closure (`dll_closure.py`): module imports only avcodec/avformat/avutil/swresample/swscale + KERNEL32/UCRT; no MinGW/MSVC runtime DLLs; no avfilter | PASS |
| Real D-PACKAGES import (`g_media_pkg_import`, test-trust build of the repository's package manager) | PASS (14 checks) |
| Regression suite (22 tests) from the clean bundle, minimal-build expectations on | **22 PASS, 0 FAIL, 0 NOT RUN** |
| Contract validation of real outputs (hash-pinned `tools/contracts` toolchain): 20 probe JSONs vs MediaInfo + semantic rules, engine manifest vs EngineManifest (+ table_min_size 64, media@1 vocabulary), both package manifests + Ed25519 signatures + archive inventories | PASS |
| Existing contract checks (`contracts-v1.yml`) on every pushed head | PASS |

`g_media_pkg_import` (real package manager): no trust → `BBF_E_UNTRUSTED`; module before runtime → `BBF_E_DEPENDENCY`;
runtime then module import OK; both active; `media@1` provider = `module.media`; `bbf_pkg_verify` OK; verified
`bbf_pkg_native_entry`; the **installed** module loads with the **installed** runtime directory on the DLL search path
and probes a file; removing the runtime while the module depends on it → refused.

#### Regression suite: 22 PASS, 0 FAIL, 0 NOT RUN (minimal build expected: True)

| ID | Test | Result | ms | Detail |
|---|---|---|---|---|
| M01 | module load, negotiation, media@1 table (>=64 bytes) | PASS | 0 | load 3.3 ms create 0.1 ms |
| M02 | probe every fixture (MediaInfo JSON, no paths) | PASS | 189 | 20 files probed (schema/semantic validation: validate_outputs.py) |
| M03 | probe properties: CFR/VFR, rotation, missing streams, layouts | PASS | 29 |  |
| M04 | invalid input, corrupt, unsupported, forbidden paths | PASS | 2 | open(unsupported_mpeg4.mp4)=-20 no supported audio/video stream; open(unsupported.mp3)=-20 container mp3 is not supported by this media engine build; open(unsupported.ogg)=-20 container ogg is not supported by this media |
| M05 | 16 kHz mono f32 PCM for asr@1 (pull source, continuity) | PASS | 391 | peak 0.624 rms 0.250; 96256 frames, 1 pulls, 373 ms |
| M06 | sample formats x rates x channel layouts | PASS | 177 | 216 format/rate/layout cases |
| M07 | output format change keeps time continuous | PASS | 17 |  |
| M08 | timestamp gap filled with silence (PCM continuity) | PASS | 1 | 48000 frames for 3.0 s with a 0.5 s timestamp gap |
| M09 | video decode H.264/HEVC/AV1/VP9 frame counts | PASS | 207 | cfr_h264_aac.mp4=179; video_only_h264.mp4=75; hevc_aac.mp4=48; av1_10bit.mkv=24; vp9_opus.webm=60; vfr_h264.mkv=82;  |
| M10 | pixel formats bgra/rgba/nv12/i420/p010 | PASS | 77 | 12 cases |
| M11 | accurate seek (video frame at t, audio sample at t, bounds) | PASS | 85 |  |
| M12 | rotation 90/180/270 applied == clockwise pixels | PASS | 59 |  |
| M13 | variable frame rate timing | PASS | 57 | vfr_h264.mp4 82 frames, 33333..100000 us; vfr_h264.mkv 82 frames, 33000..100000 us;  |
| M14 | missing audio / missing video streams | PASS | 13 |  |
| M15 | truncated and corrupt files end cleanly | PASS | 134 | truncated.mp4: 98 frames, 51883 samples, ended with -3; corrupt_mid.mp4: 150 frames, 96256 samples, ended with -3;  |
| M16 | retained buffers outlive the reader; unload refused | PASS | 20 |  |
| M17 | cancellation <= 250 ms (cancel_all, PCM source) | PASS | 54 | long_audio_aac.m4a: cancelled after 811200 frames, latency 0.0 ms |
| M18 | concurrent readers on 4 threads | PASS | 28 |  |
| M19 | UTF-8 (Persian) file name | PASS | 3 |  |
| M20 | software fallback and hwdec modes | PASS | 104 | auto: software (fallback reason logged) |
| M21 | long-running bounded memory (600 s audio, 3600 frames) | PASS | 1965 | audio 600 s: 395 ms (1520.2x realtime), peak WS +11 MiB; video 3600 frames 1570 ms, WS delta -2 MiB |
| M22 | repeated module load/unload (30 cycles) | PASS | 611 | 30 cycles: load+create avg 1.96 ms, teardown avg 0.78 ms, private bytes +10000 KiB |

Coverage map (task §8): audio-only M03/M05/M14; video-only M03/M14; MP4/MOV/M4A, MKV, WebM, WAV M02/M09; H.264,
HEVC (kvazaar), AV1 10-bit (dav1d → P010), VP9 + Opus M09/M10; VFR M03/M13; rotation 90/180/270 M03/M12; missing
audio M14; corrupt/truncated/garbage/empty M04/M15; unsupported codec (MPEG-4 Part 2) and containers (MP3, Ogg) M04;
seek boundaries M11; PCM resampling/continuity M05–M08; retained buffers M16; repeated load/unload M22 + soak;
long-running bounded memory M21; cancellation M17; software fallback M20 + hwdiag; clean extracted runtime: the whole
suite; UTF-8 (Persian) path M19; concurrency M18.

#### Benchmarks (CI VM, clean extracted bundle)

| Metric | Value |
|---|---|
| startup.load_ms | 4.26 |
| startup.create_ms | 0.02 |
| startup.private_mib_before | 1.1 |
| startup.private_mib_loaded | 4.5 |
| probe_1080p_ms | 21.5 |
| decode_1080p_nv12.frames | 300 |
| decode_1080p_nv12.open_ms | 25.1 |
| decode_1080p_nv12.total_ms | 731.2 |
| decode_1080p_nv12.fps | 410.3 |
| decode_1080p_nv12.cpu_ms | 719 |
| decode_1080p_nv12.peak_ws_mib | 29.1 |
| decode_1080p_bgra.frames | 300 |
| decode_1080p_bgra.open_ms | 15.8 |
| decode_1080p_bgra.total_ms | 1114.1 |
| decode_1080p_bgra.fps | 269.3 |
| decode_1080p_bgra.cpu_ms | 1125 |
| decode_1080p_bgra.peak_ws_mib | 35.7 |
| decode_1080p_i420_zero_copy.frames | 300 |
| decode_1080p_i420_zero_copy.open_ms | 16.9 |
| decode_1080p_i420_zero_copy.total_ms | 510.6 |
| decode_1080p_i420_zero_copy.fps | 587.5 |
| decode_1080p_i420_zero_copy.cpu_ms | 484 |
| decode_1080p_i420_zero_copy.peak_ws_mib | 35.7 |
| pcm16k_600s.frames | 9600000 |
| pcm16k_600s.ms | 413.4 |
| pcm16k_600s.x_realtime | 1451.2 |
| pcm16k_600s.cpu_ms | 406 |
| pcm16k_600s.pulls | 20 |
| seek_1080p_gop60.avg_ms | 99.4 |
| seek_1080p_gop60.worst_ms | 116.3 |
| teardown.unload_ms | 0.79 |
| teardown.private_mib_after_work | 7.2 |
| teardown.private_mib_after_unload | 4.3 |
| teardown.private_mib_after_heap_trim | 4.2 |
| teardown.peak_ws_mib | 36.1 |

Reading: startup (LoadLibrary + create) ≈ 4 ms; 1080p30 H.264 software decode 410 fps NV12, 588 fps I420 (zero-copy),
269 fps BGRA (colour conversion); 600 s of audio → 16 kHz mono f32 in 0.41 s (≈1450× real time, 20 pulls of ≤ 30 s);
random seek in a GOP-60 1080p file ≈ 100 ms average (decode-forward from the key frame); peak working set 36 MiB;
unload < 1 ms. CI VM numbers, not reference hardware.

### G01 2. Memory: retention vs leaks (PR #4 post-operation retention, TB-019)

Private bytes after each cycle (heap trimmed with `_heapmin` + `HeapCompact`), Windows CI, `bench/soak*.json`:

| Variant | Cycles | Start → median 10–19 → median last 10 (MiB) | Floor (min of last 20) | Verdict |
|---|---|---|---|---|
| module kept loaded, hwdec off | 60 | 4.9 → 5.8 → 13.2 | 5.9 | oscillates 6↔13 MiB; floor flat: allocator retention |
| module kept loaded, hwdec auto | 60 | 6.8 → 7.1 → 7.8 | 7.3 | flat (+16 KiB/cycle median, spikes to 13 MiB) |
| module reloaded, runtime DLLs pinned, auto | 200 | 6.8 → 7.1 → 14.0 | 8.1 | floor +1 MiB over 190 cycles (~5 KiB/cycle): allocator |
| module reloaded, runtime pinned, off | 60 | 4.9 → 5.9 → 14.1 | 5.8 | flat floor |
| module **and runtime** reloaded, auto | 200 | 3.9 → 7.9 → **42.0** | — | **monotonic ≈ 190 KiB per runtime load/unload** |
| module and runtime reloaded, off | 60 | 2.0 → 6.4 → 20.7 | — | monotonic ≈ 360 KiB per cycle |

Conclusions:
* **No leak in the media module.** Its own accounting returns to zero after every cycle (`active_work() == 0`, no open
  handles, 0 bytes held — asserted per test and per soak cycle), and with the FFmpeg DLLs kept mapped the private-bytes
  floor stays flat over 200 load/decode/unload cycles of the module. The 6↔13 MiB oscillation is the process heap
  keeping and returning a large block (allocator retention), not growth.
* **The reproducible growth is per load/unload of the FFmpeg runtime DLL set** (≈ 0.2–0.36 MiB each time all six
  FFmpeg DLLs are unmapped and mapped again, Windows only; 0 KiB/cycle on Linux). This matches the PR #4 "post-operation
  retention" observation and is outside the module's code (allocations made by FFmpeg/CRT DLL initialisation that are
  not returned on `FreeLibrary`). Not chased further inside FFmpeg (no broad optimisation without a material
  regression).
* **Mitigation (host obligation, MEDIA_ENGINE.md §6):** once `runtime.ffmpeg-min` has been loaded, keep its DLLs
  mapped for the process lifetime (pin) and unload only `bb_media.dll` when idle; the cost of the pin is ~20 MB of
  mapped image (shared, mostly clean pages), and it removes the per-cycle growth entirely in the measurements above.

### G01 3. Hardware acceleration

| Item | Result |
|---|---|
| Software decode and fallback paths (auto → software with reason, off, require → `BBF_E_UNSUPPORTED`) | PASS (Windows CI) |
| D3D11VA/DXVA2 device creation on the CI VM | DXVA2 device created on the VM's basic display adapter; decoder refused `dxva2_vld` → per-stream software fallback (diagnosed) |
| **Physical GPU hardware decode** | **NOT RUN** — no physical GPU in CI; a VM, device enumeration or a software adapter is not evidence. Owner: `hw_diagnostics.cmd` on NVIDIA/AMD/Intel (PASS only with `"hardware_frames": true`). |

#### Package sizes

| Package | Compressed (ZIP) | Installed | Files |
|---|---|---|---|
| runtime.ffmpeg-min 8.1.4-bb.2 | 7,899,221 | 19,734,368 | 19 |
| module.media 1.0.0 | 31,649 | 87,917 | 3 |

Runtime DLLs: avcodec-62.dll 10,433,536, avformat-62.dll 906,240, avfilter-11.dll 3,560,960, avutil-60.dll 2,557,952, swresample-6.dll 176,640, swscale-9.dll 2,032,128; module DLL 87,115 bytes; bundle installed 56,979,773 bytes.


Owner bundle ZIP `G-MEDIA-harness-win64.zip`: 41,444,532 bytes (includes ~25 MB of synthetic fixtures),
SHA-256 `3004f9238d6862cb132be1bd0e1642e54c9253cdcd533e9462048ed9b98a2be1`.

### G01 4. Artifacts (run 48244650868, retention 30 days)

| Artifact | Content | Actions digest |
|---|---|---|
| [G-MEDIA-harness-win64](https://github.com/hassan-anari/Blueberry/actions/runs/48244650868/artifacts/16255592902) | unsigned engineering bundle ZIP (runtime + module + harness + fixtures + scripts) | `sha256:083cadcc0be7efc10e11f2a3f5b835099a8fa6e79c0296ed788d36cedb2b1268` |
| [G-MEDIA-packages-win64](https://github.com/hassan-anari/Blueberry/actions/runs/48244650868/artifacts/16255382973) | `runtime.ffmpeg-min` 8.1.4-bb.2 + `module.media` 1.0.0 (manifest, .sig, zip), test-trust.json, SIZES, SHA256SUMS | `sha256:413bafc84c43edbb05b048177c507de5acfb1617409d36f78da308901f44e23d` |
| [G-MEDIA-evidence](https://github.com/hassan-anari/Blueberry/actions/runs/48244650868/artifacts/16256047412) | toolchain, FFmpeg flags/sources/DLL hashes, closure, pkg import, selftest results + probe JSONs + module log, bench, soak variants, hwdiag | `sha256:d10ad39b564b3f2163b5177080d4e0bbdc907316b33b122e4c0a8d103b7315c0` |
| [G-MEDIA-contract-validation](https://github.com/hassan-anari/Blueberry/actions/runs/48244650868/artifacts/16256920155) | contract_validation.json | `sha256:a4559cfa0359d444c0ae7ab96954969ae6019c6820cdf33d6629ad767a03412f` |

Package file SHA-256 (from `SHA256SUMS.txt`):

```
658ac1b79f59759b6bb3b4a6ffa0533dd1b164528ee1b2e82f421e910b70d057  packages/module.media/module.media-1.0.0.manifest.json
6d8fd28be8f4005f20a82157833753d76b5e2b2ca1d98e05ba714ee5cfe520c2  packages/module.media/module.media-1.0.0.manifest.json.sig
17aee175f4b4601535f35261f41cd999a86069d6f3e2556c1dbbfafd1d84a14d  packages/module.media/module.media-1.0.0.zip
7ea957094cccb85ea66d620ea843268610e3912519cae38f685e08841677c6e0  packages/runtime.ffmpeg-min/runtime.ffmpeg-min-8.1.4-bb.2.manifest.json
00003a7ed1a17b10b76bd8ddb2a60e5e66377956286380da0c597845675f693a  packages/runtime.ffmpeg-min/runtime.ffmpeg-min-8.1.4-bb.2.manifest.json.sig
7620d37cb65917f53467292458a9d9703fdc33f9fa71d20819263c6ee02e44fc  packages/runtime.ffmpeg-min/runtime.ffmpeg-min-8.1.4-bb.2.zip
```
