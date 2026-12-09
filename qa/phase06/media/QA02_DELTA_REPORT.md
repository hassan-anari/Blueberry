# PH06-G-QA02 — Independent delta acceptance of PH06-G02 (Media Engine remediation)

**FINAL-DELTA-VERDICT** (2026-12-09). Review branch `phase06/qa-media`, Draft PR #44 (not for merge). QA01 report
(`QA_REPORT.md`, cbf9703) and its evidence (`evidence/run-48251535522/`) are preserved unchanged.

## 1. Inputs

| Item | Value |
|---|---|
| Implementation | PR #39 `phase06/media`, remediated HEAD `967e37ec895d61c02ce003bf022ba0bc9eb816ce` (docs/evidence only after the tested revision) |
| Tested executable | `6ebd27563a33ffc22982e16e3e2cb33ba3c5ca59` |
| Author CI | run 48259113470 (success); artifact 16261628004 `G-MEDIA-harness-win64`, ZIP SHA-256 `681d9259ecb072fc88a5229ec54cde5d1f9f8dd3e742add390df8afffa89f951` (verified, run head_sha = 6ebd275) |
| Negative control | original build: run 48244650868, ZIP SHA-256 `3004f923…2be1` (QA01 target) |
| QA02 Windows runs | 48310893734, 48311800106, **48313047903** (final; QA source 398a944), each a matrix *remediated* / *original* on windows-2025 |
| Final evidence artifacts | `QA02-PH06-media-evidence-remediated` id 16291421948 sha256:16b677ed…a01ec; `…-original` id 16290529095 sha256:e86b4db0…e4f9; text copies in `evidence/qa02-run-*/` |
| Runners | AMD EPYC 9V45 and Intel Xeon 6973P-C (both seen); Hyper-V video; DXVA2 device created, decoder refuses → software |

Evidence classes: source review; Windows CI (VM, synthetic fixtures) on the exact author artifact; local Linux build of
6ebd275 / f4d6742 against Debian FFmpeg 7.1 (localisation only). No physical GPU, no owner corpus, no provider calls.

## 2. Source review of R1–R6 (diff f4d6742..6ebd275, engine files `bbm_reader.c`, `bbm_internal.h`)

* **R1** `DEC_GOT` (1000) replaces `1` as "frame decoded"; every caller (`audio_fill`, `video_next` incl. the accurate-seek
  loop, `read_video_impl`, the hw-fallback re-seek) returns any other non-zero value as a status before touching the
  frame. `strm_seek_now` failures in the fallback path now propagate `BBF_CANCELLED`. Correct.
* **R2** first packet after every seek records `seek_key_ts`; if the first decoded frame is already later than the target
  (RASL of a CRA, or index past the target) the reader seeks to `seek_key_ts − 1` and decodes again, bounded by 8 retries
  and strictly decreasing key position, never below `start_time`. Frames without pts get the previous frame's end instead
  of being accepted as ≤ target. Correct; termination is guaranteed.
* **R3** gaps above one stream tick (+2 samples) are handled: ≤ 10 s filled with exact silence after a resampler flush and
  re-init; > 10 s re-base `time` with a single discontinuity and a buffer never spans it (`a_break_at`). Correct for
  forward gaps. **Backward steps (overlaps) are not handled** — see N1.
* **R4** first software frame from a decoder holding a refused hw device re-opens it in software with ≤ 8 threads,
  key-frame seek to that frame's pts and `skip_before` continuation. `require` still fails. Correct.
* **R5** seek targets carried as the caller's rational; video `floor(t in stream tb)`, audio `floor(t·rate)` via
  `av_rescale_q_rnd(ROUND_DOWN)`; µs only positions the demuxer. Correct.
* **R6** `licenses/toolchain/` (GPL-3.0, GCC RLE 3.1, winpthreads MIT) in both packages, README with source URLs and
  hashes (verified against the shipped files); runtime DLLs byte-identical to 8.1.4-bb.2 (all six SHA-256 equal); version
  bumps runtime 8.1.4-bb.3 / module 1.0.1 consistent in manifest, descriptor, packages. `verify_artifacts.py` PASS.
* Public ABI and shared contracts: unchanged (no edits under `include/`, `contracts/`).

## 3. Validation-copy adaptations A1–A3

| | Assessment | Evidence |
|---|---|---|
| **A1** QA host `cmd_vcancel` printf argument order | **Correct: a QA-host defect (mine), not concealment.** `active_work()` and `host_unload()` were arguments of one printf; MSVC evaluated the unload first and called through a zeroed descriptor. Fixed in the QA source (explicit order; `ok` now also requires active_work 0 and unload OK). | Remediated build: QA01 host 0xC0000005 with **no output** in 4/4 cases, QA02 host `status 1, active_work 0, unload 0` in 4/4. **Negative control** (original build, QA02 host): swscale assert 0xC0000409 / `hang, active_work 2` — the product defect is still detected. |
| **A2** version 1.0.1 | Correct, cosmetic. QA02 reads the expectation from the build's manifest (`QA_EXPECT_VERSION`: 1.0.1 / 1.0.0). | Q01 PASS on both builds. |
| **A3** kvazaar `cpuid=0` fallback | **Correct, and adopted.** The SIMD variant fails on both Intel 6973P and AMD 9V45 runners (not Intel-only as stated by the author). The cpuid=0 variant produces exactly the intended stream: HEVC 160×120, CRA every 24 frames, 7 leading pictures after each of 4 non-first key frames, reordered; reference-decoder frame oracle 100/100 (index and pts). It is a *stronger* fixture than the one QA01 happened to get (one CRA, 320×240). | `fixture_oracle.json`; forced `luma_hevc_ra_nosimd.mp4`: remediated 0/200 wrong, original 74/200 wrong. |

Reporting correction to QA01: the Q10 note "sequential reading reports 5.000 s" was computed (17 − gap), not measured;
QA01's D3 FAIL rests on the measured end time (8.00 s vs 20.0 s). DA1 now measures sequential vs seek directly.

## 4. Windows results (final run 48313047903; runs 48310893734/48311800106 agree)

| Check | Remediated | Original (negative control) |
|---|---|---|
| Author selftest | 27/27 PASS | 22/22 PASS |
| QA01 suite Q01–Q22 | 21 PASS, Q22 NOT RUN (perf) | 18 PASS, FAIL Q10 Q12, OBS Q06 |
| Video cancel, 7 delays (0–530 ms) × read/seek × I420/BGRA | **28/28 ok**, max latency ≤ 2.5 ms, active_work 0 | 5 ok, 9 crash, 14 hang |
| DA1 gap 12 s, index ramp, native 48 k | PASS: 0 index≠time, 1 discontinuity at 768000, buffer never spans it, seeks into the gap land at 16.000 s | FAIL |
| DA2 gap 5 s fill | PASS (240000 silence) | PASS |
| DA3 3 ms jitter ×39 | PASS (5616 silence = removed, 0 drift) | FAIL (drift) |
| DA4 0.2 s overlap | **FAIL** (see N1) | FAIL (same) |
| DA5 16 kHz mono gap | PASS (jump to 256000, end 320000) | FAIL |
| DA6 rational audio seeks (1/3 s, 1001/30000, 7/44100, 1e-7 units) | PASS 8/8 | FAIL |
| DA7 shuffled + backward exact seeks, 200/stream, 7 streams | **0 wrong** everywhere; ≤ 3.3 ms per seek+read | 8–74 wrong per HEVC stream |
| Fuzz | 180/180 ok | 180/180 ok |
| Threaded fallback active | 503/503 video readers in the suite re-opened with 4 threads; all frame-identity tests pass through that path | — |

## 5. Performance and memory (R4)

* 1080p H.264 auto/off: remediated 1022/1107, 718/773, 1276/1352 fps across three runs (ratio 0.93–0.94); original
  367–468 auto vs 780–965 off. The author's 410 → 845 fps is reproduced in kind; absolute fps varies ±30 % by runner.
* Peak working set during 1080p decode: remediated auto 45.8–49.5 MiB, off 40.9–43.2 MiB; original auto 28.3–29.6 MiB
  (single thread), off 40.5–43.5 MiB. The author's 36 → 53.5 MiB is the same effect: frame threads hold more frames.
  The extra ≈ 5 MiB of auto over off is the DXVA2 device created and released before the re-open.
* Leak vs plateau, 200 decode passes per mode (private bytes after heap compaction): every threaded path — remediated
  auto, remediated off **and the original build's off** — rises ≈ 9–10 MiB over the first ~80 passes and then plateaus
  (slope over passes 100–199: +24, −21, +38 KiB/pass; noise). Original single-threaded auto rises ≈ 3 MiB and plateaus.
  **Verdict: bounded allocator/thread-pool growth, not a leak, and not introduced by G02** (same curve in the original
  build's threaded mode). Justified tradeoff for 2× throughput.
* Q21 (300 reopen cycles, slope < 2 KiB/cycle): PASS in 2 of 3 remediated runs; the failing run had a net *decrease*
  (24.97 → 23.91 MiB) and slope 3.0 KiB/cycle. Classified as criterion noise under threaded allocation (OBS), not a leak.
* Reload: pinned 30–38 KiB/cycle vs full ≈ 205 KiB/cycle vs runtime-only ≈ 177 KiB/cycle — unchanged. **The
  process-lifetime pinning of `runtime.ffmpeg-min` remains a mandatory host obligation.**

## 6. PCM adapter requirements vs frozen `asr@1`

`bbf_pcm_source_v1` (contracts/v1/native/bbf_interop_v1.h) is unchanged and already carries `start_us` and one continuous
16 kHz mono stream. The new obligations are host-side and **compatible**:
* `start_us` from the first buffer — correct (av_offset first pts 7648 µs·16 k ⇒ ≠ 0); the reference adapter does this.
* Forward discontinuity → lazily generated silence, ≤ one pull at a time — compatible with the 30 s pull bound and the
  "one pull ahead" rule; note: a multi-hour gap produces hours of silence for ASR (cost, not correctness).
* `total_frames` = (duration − start_us)·16000 — consistent with the silence-filled timeline.
* Cancellation returns `BBF_CANCELLED`, got 0, held buffer released — matches the contract.
* **Overlap removal is unreachable**: the engine never reports time moving backwards (N1), so the adapter's drop branch
  never fires and ASR word times drift by the overlap length.

## 7. Findings

| ID | Status | Note |
|---|---|---|
| D1 critical cancellation | **CLOSED** | source + 28/28 Windows + negative control |
| D2 major open-GOP seek | **CLOSED** | 0/200 shuffled on 3 independent HEVC open-GOP streams + Q12 |
| D3 major gap > 10 s | **CLOSED** | DA1/DA5/Q10; forward gaps of any size now exact |
| D4 medium single-thread fallback | **CLOSED** | ratio 0.93–0.98; memory justified |
| D5 low seek rounding | **CLOSED** | Q06, Q12, DA6 |
| D6 low licence inventory | **CLOSED (engineering)** | legal approval still open |
| **N1 medium (new)** overlapping audio timestamps | OPEN | After a 0.2 s overlap, sequential `time` is +9600 samples (0.2 s) ahead of media time for the rest of the file; seek(4 s) returns index 182400 labelled 192000. Pre-existing (identical on the original build), but contradicts the G02 statement "time is always the media time" and makes the adapter's overlap rule dead. Fix (finite): in `audio_fill`, when `fstart < expect − tol`, drop the overlapping output samples (or re-base with a backward discontinuity) and add DA4 as a regression test. |
| N2 low | OPEN | Q21 slope criterion is noisy under threaded decode; QA will widen it to a plateau test. |
| N3 info | — | A3 cause is "kvazaar SIMD fails on these runners", not Intel-specific. |

## 8. FINAL-DELTA-VERDICT

1. **Media component integration: GO** (engineering integration of PR #39 at 6ebd275/967e37e into the Phase 06 branch
   flow, subject to normal owner review; this QA does not merge).
2. **D1–D6: all CLOSED** (D6 for engineering inventory only).
3. **PCM contract readiness for ASR implementation: GO.** `asr@1` unchanged and compatible; ASR development can start on it.
4. **Actual Media→ASR integration: NO-GO until N1 is fixed** (engine overlap handling + DA4 regression), and the host
   adapter implements `start_us`, lazy silence for forward jumps, discontinuity diagnostics and cancellation as specified.
5. **Product activation and legal gates: NOT CLEARED.** Open: N-12 and interop CR (incl. per-reader cancel proposal),
   catalogue entries for runtime 8.1.4-bb.3 / module 1.0.1, production signing key, host job wiring with process-wide
   `cancel_all` caveat, process-lifetime runtime pinning, UI playback integration; legal approval of LGPL FFmpeg
   distribution (written offer/source mirror), GCC-RLE/winpthreads notices review, codec patents.

Physical GPU (DXVA2/D3D11 hardware decode) and owner-corpus acceptance: **NOT RUN** (CI VMs only, decoder refused).
