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

---

# PH06-G-QA03 — Targeted delta acceptance of PH06-G03 (N1 audio overlap correction)

QA03 is appended to this report. QA01 and QA02 findings and verdicts above are preserved unchanged. Scope is N1 and Media
PCM readiness for ASR only; there was no new full audit, engine selection, or performance investigation.

## Q3.1 Inputs and identities (independently verified)

| Item | Value |
|---|---|
| Final implementation HEAD | `56f7a92` (documentation only after `63c6751`: HANDOFF, TEST_EVIDENCE, MEDIA_ENGINE; verified by `git diff --stat`) |
| Tested executable | `63c67513b0228d5a85bdbc7ff26d5acf16feb55e` (author run 48328783730, `head_sha` verified, attempt 1, success) |
| Engine correction | `61e0c5a` is an ancestor of `63c6751`. Engine diff 6ebd275..63c6751 is limited to `bbm_reader.c` (+98/−4) and `bbm_internal.h` (version 1.0.2). The rest is harness M28, fixtures, workflow, gate, packaging version, and pkg_import |
| Negative control | `6ebd275` (author run 48259113470, inner ZIP `681d9259…f951`) |
| QA source (QA03 runs) | `689506b` (run 48337198658), `52cf1e9` (final run **48338778101**) |

**Artifact provenance (author run 48328783730).** All five artifacts were downloaded by QA. For each, the downloaded
size and SHA-256 equal the size and digest in the GitHub API (`evidence/qa03-author-run-48328783730/PROVENANCE.txt`).

| Artifact | id | Size (bytes) | SHA-256 (outer artifact ZIP = API digest) |
|---|---|---|---|
| G-MEDIA-harness-win64 | 16294959843 | 43,960,507 | `67360dad…b573` |
| G-MEDIA-packages-win64 | 16297403212 | 7,958,004 | `95a705bc…9900` |
| G-MEDIA-evidence | 16296739360 | 751,280 | `bb613c3d…49e3` |
| G-MEDIA-qa-reproduction | 16299120701 | 1,338,536 | `86e7988b…2527` |
| G-MEDIA-contract-validation | 16298042530 | 376 | `5a9f8a88…8f3e` (all probes `errors: []`) |

**Relationship between the two harness hashes.** The GitHub digest `67360dad…` is the hash of the outer ZIP that Actions
builds for the upload. Its only member is `G-MEDIA-harness-win64.zip`: 44,662,948 bytes, stored CRC `d7f6a35e`,
SHA-256 `f688c304…2816b`. That inner hash is the author's reported one. The same inner hash is recorded as `bundle_sha256` in
the author's QA reproduction and in my QA03 runs, which download the artifact by run id and re-hash it. The
evidence limitation reported by the implementation session is therefore resolved.

**Package and executable identity.**
- `verify_artifacts.py` (QA tool, unchanged) returns RESULT PASS:
  - `module.media` **1.0.2** depends on `runtime.ffmpeg-min =8.1.4-bb.3`.
  - The signatures verify with the test fixture key (engineering only).
  - The bundle files equal the package files.
- `bb_media.dll` SHA-256 is `e7438148…a9da`.
- All six runtime DLLs are **byte-identical** to the G02 bundle's (SHA-256 equal).
- The demuxer set is unchanged (mov, matroska, wav).
- **N4 (new, low, packaging):** the two `8.1.4-bb.3` runtime *packages* (G02 and G03) are not byte-identical.
  - `licenses/NOTICE.txt` embeds the building revision (6ebd275 vs 63c6751). The package zip sizes differ: 7,915,900 vs 7,915,901 bytes.
  - Two different artifacts therefore exist under one immutable version.
  - Before catalogue publication, publish exactly one bb.3 build, or remove the revision from NOTICE. The binaries are unaffected.

**Unmodified QA02 source in the author run.**
- The author's `qa` job pins `QA_SHA=0593e26c`, archives it with `git archive`, and records the blob ids.
- All seven blobs (qa_media.c, qa_plat.c/.h, fixture_oracle.py, qa_fixtures.py, run_qa.py, verify_artifacts.py) equal those of `0593e26` exactly.
- The MSVC command line is the QA02 one.
- The only environment input is `QA_EXPECT_VERSION=1.0.2`, which is the QA02 A2 mechanism.

## Q3.2 Source review of the correction (`bbm_reader.c`, 6ebd275..63c6751)

- **Detection.** The overlap branch triggers when `fstart < expect − tol`.
  - `fstart` is the frame's media time in output samples. `expect` is the next sample's media time, taken from the new `audio_expect()` (which is break-aware) plus the resampler delay.
  - `tol` is one stream tick plus 2 samples, the same as R3. Sub-tick jitter is therefore not treated as overlap (DA3 still exact).
- **Input-domain trim.**
  - The resampler is flushed (the queued tail belongs before `expect`) and re-created.
  - `skip = round(expect·in_rate/out_rate) − frame_start_in` input samples are not converted. Plane offsets are correct for planar and packed formats.
  - A frame entirely inside the delivered span has `in_n ≤ 0` and is dropped whole.
  - No label is rewritten. The remaining samples are produced at `expect`, and the identity checks below prove this is their true media time.
- **Provisional remainder (`a_prov`).** The tail of an overlapping frame is withheld from delivery until one of three things happens:
  - the next frame is contiguous or later (`gap ≥ −tol`), which confirms it;
  - the next frame also overlaps, in which case the later frame wins and up to `expect − fstart` tail samples are dropped, bounded so the drop never crosses a pending discontinuity;
  - end of stream, which keeps it.
  - `read_audio` caps `n` at `fifo − a_prov`. Delivered samples are never retracted.
  - This correctly resolves muxer-clamped runs (frames of repeated data carrying the last good timestamp) followed by the first correctly stamped frame.
  - Residual ambiguity, which is inherent: a clamped frame followed directly by a later frame (the true continuation missing) keeps its remainder. No timestamp-based rule can do better.
- **Seek, reset, EOF:**
  - `audio_reset` clears `a_prov`.
  - EOF clears it after draining the resampler.
  - `fifo_trim` (head) and `a_prov` (tail) are reconciled by clamping every fill.
- **Cancellation:** the paths are unchanged. The overlap branch returns early with errors only after releasing the frame.
- **Resampler behaviour:** each overlap restarts the converter, as R3 already does for gaps.
  - Consequence: a ≤ 4 ms transient at the restart point, with a worst difference of 4.1e-3 (≈ −30 dB relative to a −18 dBFS sine), and bit-identical output outside ±4 ms (DB3).
  - This is acceptable for ASR and documented in MEDIA_ENGINE §8.6. It is an observation, not a finding.
- **ABI and contracts:** unchanged (only `BBM_VERSION`). The author's `contract_validation.json` is clean.

## Q3.3 Independent QA03 checks (QA-authored, index-ramp oracle)

Every fixture is built from one continuous ramp or sine, with segments that keep their true timestamps. The concat
`duration` places each segment at its own start, and repeated timestamps are clamped by the muxer exactly as in DA4.
`asetnsamples p=0` ensures no zero padding enters the fixtures. A missing fixture is a FAIL, never a NOT_RUN.
- `overlap_ramp.mkv` (DA4): 0.2 s repeated, clamped.
- `ovpart_ramp.mkv`: 5 ms partial overlap, true timestamps.
- `ovmulti_ramp.mkv`: 0.2 s clamped, then 5 ms partial, then 0.5 s clamped.
- `ovodd_ramp.mkv`: 1200-sample frames, 96-sample partial overlap.
- `ovgap_ramp.mkv`: 0.1 s overlap, then a 12 s gap.
- Sine 44.1 kHz and 48 kHz variants, plus clean references.

| Check | What it verifies | g03 (63c6751) | g02 (6ebd275) control |
|---|---|---|---|
| DB1 | Sequential identity at pulls 1 (DA4 fixture), 7, 333, 4800, 480000: index == time, every ramp index exactly once and in order (nothing relabelled, nothing valid discarded), no silence, end time and last index exact; gap fixture: 1 discontinuity, 384,000 samples = 20 s − 12 s gap | **PASS**, all fixtures and pulls | FAIL (samples delivered beyond the clean ramp: overlap +9,600, ovpart +240, ovmulti +33,840, ovodd +96, ovgap +4,800; repeated indices) |
| DB2 | 76 seeks (19 targets × 4 overlap fixtures; ms, sample, 1/2, 1/3, 1/3000 units) at and around every overlap boundary: first sample == floor(t·48000) == time, next 7,200 samples contiguous | **PASS** 76/76 | FAIL (e.g. seek 144000 → index 134400) |
| DB3 | 16 kHz mono f32 of the overlap sines vs the clean sine, sample by sample | **PASS**: frames 160000/160000, start 0, no discontinuity, **max diff 0.0** outside ±4 ms of the restart points, ≤ 4.13e-3 inside | FAIL (163,200 / 160,080 / 171,280 frames) |
| DB4 | `cancel_all` during 1-frame pulls on `ovmulti` at 0/3/17/60/150 ms; then a new reader | **PASS** 5/5 `BBF_CANCELLED`, latency < 0.1 ms, active_work 0; next reader exact over 480,000 samples | Cancel PASS, identity after cancel FAIL (N1) |
| DB0 | Lifecycle | PASS (active_work 0, unload 0) | PASS |

Two QA fixture corrections came before the final run, and both are QA-side:
- **Zero padding.** Default `asetnsamples` padding inserted zeros into fixture segments. Fixed with `p=0`.
- **Unsupported container.** A NUT variant is outside the product's demuxer set (mov, matroska, wav), so it returned `BBF_E_UNSUPPORTED`. Replaced with MKV.
  - Locally (system FFmpeg) the NUT case had passed DB1.
  - A NUT-only end-of-stream observation (its demuxer under-reports duration) is not applicable to the shipped runtime and is not a finding.

## Q3.4 Windows results (QA03 run **48338778101**; run 48337198658 agrees except the NUT fixture)

| | g03 = 63c6751 (bundle `f688c304…`) | g02 = 6ebd275 negative control (bundle `681d9259…`) |
|---|---|---|
| Artifact verification (QA tool) | PASS, module 1.0.2 / runtime bb.3 | PASS, 1.0.1 / bb.3 |
| Author selftest (rerun by QA) | 28/28, M28 PASS | 27/27 (no M28) |
| QA suite Q01–Q22 | 21 PASS, Q22 NOT_RUN (by design), Q21 PASS (−934 B/cycle) | 21 PASS, Q22 NOT_RUN |
| Video cancellation | 28/28 ok | 28/28 ok |
| Fuzz | 180/180 | 180/180 |
| QA02 delta DA0–DA7 (unchanged) | **8/8 PASS**; DA4: 0 index≠time, seek(4 s) → 192000/192000 | **DA4 FAIL**: 9,600 drift, seek(4 s) → index 182400 |
| QA03 DB0–DB4 | **5/5 PASS** | DB1–DB3 FAIL, DB4 identity FAIL |

All of the following reproduce the author's evidence exactly:
- author run: suite 28/28 (M28 PASS), DA0–DA7 8/8, gate 12/12;
- author negative control: M28 FAIL with 506,064 vs 480,000 samples (26,064 drift);
- 13 exact seeks;
- 16 kHz output of 160,000 frames with worst difference 0.

The test-count gate is effective:
- the author workflow throws unless `tests.Count == 28 and pass == 28`;
- M28 treats a missing fixture as FAIL in CI;
- the absolute concat paths fix the earlier silent NOT_RUN;
- the QA gate fails on any non-PASS Q test except Q21/Q22, and on any non-PASS or missing DA check.

## Q3.5 Memory gate and N2

| Data set | Slope, passes 100–199 (KiB/pass) | Driver slope, last 2/3 |
|---|---|---|
| Author run 48328783730 | auto 16.5, off 8.3 | auto 10.1, off 37.2 |
| QA03 g03 (this run) | auto 15.1, off 44.1 | auto 53.3, off 41.9 |
| QA03 g02 (this run) | auto 24.8, off 28.9 | auto 24.4, off 26.6 |
| QA02 (earlier) | +24 / −21 / +38 | — |

- The per-pass scatter is ±7–9 MiB.
- The 73.8 KiB/pass (run 48324347495) used the driver's last-2/3 window (passes 66–199), which still contains the tail of the initial ~80-pass rise.
- Moving the criterion to passes 100–199 **aligns with the QA02 methodology** (QA02 §5 analysed that window) and does not loosen any lifecycle guarantee:
  - unload 0;
  - active_work 0;
  - Q19 and Q21 unchanged in the QA suite;
  - the reload criteria unchanged.
- The N1 change touches only the audio path, the memprobe is video-only, and g02 and g03 behave alike. No G03-attributable memory change.
- QA notes that the author's 64 KiB/pass threshold is loose: 6.4 MiB per 100 passes would pass. Recommendation (N2, unchanged severity): replace both slope criteria with a 400-pass plateau test comparing window means, e.g. mean(300–399) − mean(200–299) ≤ 2 MiB.
- Q21's N2 disposition (net ≤ 600 KiB when only the slope criterion fails) did not apply here: Q21 passed in both of my runs and in the author run.
- **N2 remains a measurement-noise observation.**

## Q3.6 PCM readiness

The MEDIA_ENGINE §8 guarantees 1–7 are each independently confirmed for module 1.0.2:
1. **Identity:** DA1, DA4, DB1.
2. **Monotonic timeline:** DB1 (0 backward moves), DA1.
3. **Gaps:** DA2, DA3, DA5.
4. **Overlaps:** DB1, DB2.
5. **Seeks:** DA6, DB2.
6. **16 kHz:** DB3, DA5.
7. **Cancellation:** DB4, DA0, Q19.

`asr@1` is unchanged. The host adapter obligations remain as in §6.6:
- `start_us` comes from the first buffer.
- Forward jumps > 10 s get lazily generated silence, or a discontinuity per policy.
- The defensive overlap drop stays.
- Discontinuity diagnostics.
- The `total_frames` hint.
- `BBF_CANCELLED` with `got = 0` and the held buffer released.
- Process-lifetime FFmpeg runtime pinning.
- The process-wide `cancel_all` constraint: the host must not share one module instance between jobs it cancels independently until the per-reader cancel CR lands.

## Q3.7 Findings after QA03

| ID | Severity | Status |
|---|---|---|
| N1 overlapping audio timestamps | medium | **CLOSED** (DA4, DB1–DB4 on Windows; negative control fails as expected) |
| N2 Q21/memprobe slope criteria are noisy | low (observation) | OPEN: replace with a plateau test |
| N3 (QA02) Q22 NOT_RUN by design | info | unchanged |
| N4 two different `8.1.4-bb.3` runtime packages (NOTICE revision) | low | **OPEN**, release/catalogue gate |

D1–D6 stay CLOSED (QA02).

## Q3.8 FINAL-DELTA-VERDICT (QA03)

1. **N1: CLOSED.**
2. **Media component integration at the exact final candidate** (tested executable `63c6751`, docs-only HEAD `56f7a92`, bundle `f688c304…`, module 1.0.2, runtime bb.3 binaries identical to G02): **GO**.
   - This is engineering integration, subject to owner review. QA does not merge.
3. **PCM output readiness for ASR integration: GO.** Guarantees 1–7 hold; the adapter obligations are listed in Q3.6.
4. **Actual end-to-end Media→ASR integration: NOT RUN / UNVERIFIED.** No production adapter or ASR engine was executed by QA. It requires the adapter implementation and an end-to-end run, with DA4/DB1 fixtures through ASR.
5. **Activation, hardware and legal gates: NOT CLEARED.**
   - Activation:
     - N-12 and the interop CR, including per-reader cancel;
     - catalogue entries for runtime bb.3 and module 1.0.2, publishing one bb.3 build (N4);
     - production signing key;
     - host job wiring;
     - process-lifetime runtime pinning;
     - UI playback.
   - Hardware: physical GPU/DXVA2 is **NOT RUN** (VM only).
   - Owner: the owner corpus and acceptance are **NOT RUN**.
   - Legal: LGPL FFmpeg distribution (written offer, source mirror), GCC RLE / winpthreads notice review, codec patents.

Evidence:
- `evidence/qa03-author-run-48328783730/` (provenance, verification, NOTICE diff, author gate);
- `evidence/qa03-run-48337198658/`;
- `evidence/qa03-run-48338778101/` (final; artifacts g03 id 16303500513, g02 id 16301653058).

QA changes in QA03:
- checks DB0–DB4 in `qa_media.c`;
- the `n1` step in `run_qa.py`;
- the overlap fixtures in `qa_fixtures.py`;
- the matrix g03/g02.

The engine, contracts, and ASR are untouched.
