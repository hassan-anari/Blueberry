# H-ASR — test evidence (PH06-H01, PH06-H02 delta)

## 0. PH06-H02 targeted remediation (F1, F2, F6) — authoritative for module `bb.asr` 1.0.1

| Item | Value |
|---|---|
| Final tested executable (source) | `4a96d3b9a2e96faf3b5793d439344c38e92daa4b` (branch `phase06/asr`; later commits documentation only) |
| Author Windows x64 run | [48352372352](https://github.com/hassan-anari/Blueberry/actions/runs/48352372352), workflow `phase06-asr`, attempt 1, **all steps green** (fixtures + windows-x64 jobs) |
| QA validation copy run | [48356571852](https://github.com/hassan-anari/Blueberry/actions/runs/48356571852) at `5e7d199` (branch `phase06/asr-h02-qa-validation`), **3/3 jobs green** (QA suite, prodtrust, perf A/B) |
| Superseded validation attempts | 48356038093 (`fd12b8a`, invalid workflow header — no job ran), 48356280093 (`9b82a55`, QA sources missing from the branch — adaptation step refused it). Setup errors of the copy, not candidate results. |
| Accepted baseline (unchanged evidence where marked) | H01 run 48327097364 @ `5e617c8` (`bb.asr` 1.0.0), QA PH06-H-QA01 RUN2 48339667990 |

### 0.1 Artifacts and identity (run 48352372352)

| Artifact | Id | Digest |
|---|---|---|
| `phase06-asr-win64-test-artifact` | 16311140382 | `sha256:220bf18cc88240faf6b2204a9339f3198df4d3682bcf9e62f4531b0696b506a1` |
| `phase06-asr-win64-evidence` | 16307484990 | `sha256:a33638f67725c108232cc1ecd19d48ee785ddd8cfcae1e6d2871f2184b3fb3d8` |
| `asr-fixtures` (2-day retention) | 16309605737 | `sha256:4dd61b29f7aaa461f0f3664336a12db811a93be6ef1b6696ccf19c0db7f3d1c2` |
| QA copy `qa-phase06-asr-win64-evidence` / `-perf` / `-prodtrust` (run 48356571852) | 16312111612 / 16310667885 / 16310384631 | `09e6008d…98e7` / `f53391be…147e` / `5f9ca8a2…0921` |

| File (test artifact) | Bytes | SHA-256 |
|---|---:|---|
| bb_asr.dll | 1 833 472 | `45b72519dfb6d502dcf66ec93d510a28164d989dfb0a67e9354ddce51007d0c9` |
| module.asr/module.asr-1.0.1.zip | 827 075 | `56482023a3b76c6283858ea7ae9f188a394c5c124ccdce0681a7493258327a1d` |
| module.asr/module.asr-1.0.1.manifest.json | 1 618 | `7a584521609b5a4777f57e8acf8ee4499dc1dcf9e833f156e7b3241832b27ac5` |
| module.asr/module.asr-1.0.1.manifest.json.sig | 189 | `9c703c9ce5edabd1fb43133329b50d18d6aa4852b28ccabdf9c9346867df29e4` |
| bbasr_harness.exe | 91 863 | `06a66cc5f4ba0015ca8db9e72408d061f6ae8a76c7baa29b4ac338c510aad914` |
| asr_pkg_probe.exe | 2 185 216 | `8956272b8a5c0b88a2d63772653e16564d997b1914f94c16561c07a9cee0c3ca` |
| SHA256SUMS.txt / SIZES.json | 1 698 / 1 891 | `f8e7c37d…2e96` / `cc85d087…e570` |

Version identity: descriptor, `describe` manifest, Cargo package and engine package are **1.0.1**; the accepted 1.0.0
identity (`module.asr-1.0.0.zip` `0849cb04…b550`, DLL `a7b19d48…e58c`) is not reused. `module.asr` 1.0.1: archive
827 075 B, installed 1 870 729 B (1.0.0: 817 808 / 1 847 689). Model packages unchanged: archive SHA-256 identical to the
accepted run — v1.5 1.5.0 `19321665…624e` (32 005 037 B / installed 36 824 784), en-fa 2026.12.5 `7100e398…8343`
(32 026 058 / 32 049 814), v1.6 1.6.0 `410e7942…d641` (31 988 140 / 36 824 736); still depend on `module.asr >= 1.0.0`.
The QA copy rebuilt `module.asr-1.0.1.zip` from the DLL byte-identically (`56482023…`, reproducibility true). No model
weight in any artifact (workflow + QA checks).

### 0.2 F1 — time bounds (RESOLVED)

* Unit tests `engine::tests::stream_end_bounds`, `word_time_checked` (exact limit, one µs past it, Q111-like values,
  overflowing frame counts up to `u64::MAX`, non-finite / out-of-range recogniser times).
* Selftest (now **49/49 PASS**): P15 Q111 reproduction (start 2^53−1−1 s, 15.78 s clip) → `BBF_E_ARG`, error result,
  1 read; P16 same with unknown length → `BBF_E_ARG`; P17 valid near-limit (stream ends 1 s before the maximum, hint
  10× too long) → OK; P18 hint would overflow, delivered stream fits → OK; P19 30-min source crossing the limit
  mid-stream → `BBF_E_ARG` after 32 160 frames (limit at 32 000), 7 ms, drained.
* `check_outputs.py` **14/14 PASS** (T09 new): 36 results schema-valid; maximum emitted time 9 007 199 250 720 991
  ≤ 2^53−1; P17/P18 = P01 + offset exactly; P15/P16/P19 are `BBF_E_ARG` error results with null output.
* **Independent Q111/C01 on the unchanged QA copy: PASS** — Q111 rc −1 (`BBF_E_ARG`), no output time; C01 **111
  results (89 transcripts), 0 violations**; Q108–Q110 offsets exact (start_us 1 234 567, 1 h, 2^53−1 − 3.6e9 µs; 64 times each); forced-cut fixture FC04 adds
  near-limit offsets on 594 s of audio. No contract-invalid transcript in any author or QA output.

### 0.3 F2 — verified model bytes (RESOLVED)

* `catalog::read_verified`: one open per inventory file, hashed while read into the buffer that is parsed; exact signed
  size (shorter/longer at read time → `BBF_E_VERIFY`); descriptor re-parsed from its verified bytes.
* Deterministic unit tests (`cargo test`: **13 passed, 1 ignored**): every file opened exactly once and returned bytes =
  verified bytes; content replaced after the first open (same size) is never returned; equal-size replacement and a file
  that grows or shrinks after the size check → `BBF_E_VERIFY` (never truncated or padded); descriptor parsed from its
  verified bytes, an edited descriptor → `BBF_E_VERIFY`; cancel during verification → `BBF_CANCELLED`.
* Real-model regression on Windows after the pinned fetch (`cargo test -- --ignored`, `cargo_test_f2_real_models.txt`,
  **1 passed**): Shenava v1.5 (`e0425468…d78a`) and v1.6 (`df181fd7…5fc1`) are both 34 619 127 B and both parse;
  control: v1.6 loads under its own inventory; (a) v1.6 bytes served where v1.5 is signed → `BBF_E_VERIFY`, nothing
  parsed; (b) v1.6 served on any re-open after the hash (the pre-H02 window) → verified v1.5 loaded after 1 open.
* Unchanged behaviour: selftest A11–A19 (missing, other engine, future ABI, flipped, truncated, missing VAD, garbage,
  language mismatch) same codes, 0 reads; QA copy qa_pkg **14/14** (P10 equal-size v1.5→v1.6 weight swap `E_VERIFY`,
  P11 edited inventory hash, P12 `../` path, P13 descriptor file outside the inventory …), qa_pm **7/7** (exact new
  `asr_pkg_probe.exe`, K01–K14 incl. K12 tamper, M10–M14 incl. dependency enforcement), prodtrust **6/6** (test keys
  refused `BBF_E_FORBIDDEN`, `module.asr` 1.0.1 import `BBF_E_UNTRUSTED`, nothing active). Model load on Windows:
  verify+read and parse per pack in the same range as 1.0.0 (L01: cold 504 ms, warm 326 ms for 15.78 s).

### 0.4 F6 — forced-cut coverage (COVERED; no material seam defect, no code change to cutting)

Fixture `tests/forced_cut/make_fixture.py`: the first 90 `fleurs_core` recordings (FLEURS fa_ir test, CC BY 4.0) with
every interior 10 ms frame below −10 dB of the clip's p95 frame energy removed, 5 ms crossfades, butt-joined —
593.9 s of real but degraded Persian speech with almost no VAD pause. Deterministic from the pinned fixture WAVs
(stdlib integer arithmetic); CI fixture SHA-256 `261be095afc667e39e5b9cfb8d9bcdca431a721c267060929cfc2a7a5f706251`
(a local aarch64 run on locally re-encoded WAVs gave another hash — input bytes differ, not the algorithm). Not a
recognition-quality claim: WER vs the FLEURS text is ~0.62–0.66 for every decode, single window included.

`bbasr_harness forcedcut` **F01–F09 9/9 PASS** and `check_forced_cut.py` **9 PASS, 0 FAIL, 1 INFO**:

| Check | Result (run 48352372352) |
|---|---|
| F01/FC01 branch executed | product 120 s windows: 6 windows, cuts `1795840F 3567616F 5339392F 7169536F 9001984P` → **4 forced**; 30 s windows (test knob): **16 forced** of 29 cuts; reference `BB_ASR_WINDOW_S=600`: 1 window |
| FC02 contract | 6 results schema-valid, 0 transcript-invariant / Persian-text issues |
| F04/F05/F08, FC03 identity | 160-frame pulls + unknown length + start_us 1 h, random pulls + start_us 2^53−1−(duration+1 s), and the call after two cancellations: same cuts, identical text/segments, every time = product + offset exactly |
| FC04 bounds + monotonic | all times in [start_us, start_us + 593.915 s], starts non-decreasing, ends ≥ starts |
| FC05 seams | 0 words spanning a cut, 0 tokens duplicated across a cut (all 5 product + 29 30-s cuts) |
| FC05b omissions not systematic | product forced cuts: run ≥ 2 missing reference tokens within ±1 s at **1/4** cuts (4 tokens); pause cut 0/1; same measure at 76 points ≥ 3 s from any cut: 4/76 (27 tokens). 30 s windows: forced 4/16, pause 0/13, away from cuts 6/59 |
| FC06 timing at seams | matched tokens within ±2 s of a cut ≤ 300 ms from the reference (the QA model-derived bound, Q174/C07; not widened): product max 160 ms, 30 s max 224 ms; all matched p50 16 / p95 40 ms |
| FC07 (INFO) | WER w600 0.660, w120 0.619, w30 0.619 vs FLEURS text — degraded audio, informational |
| F06/F07 cancellation + cleanup | cancel 5 s after the first forced-cut window was dispatched and in the last window: `BBF_CANCELLED`, no result, no later reads, worker drained 105 / 75 ms, `active_work` 0; F09 clean unload |

Disposition: the fallback cuts between words at the quietest point; no duplication or split words. Words near a forced
cut can differ from the single-window decode the way any two window contexts differ on this audio (comparable rate
away from cuts). Investigation retained (local aarch64, non-authoritative, 782 s variant of the fixture): giving the
windows on both sides of a forced cut 4 s of overlapping context (words assigned by start time) did **not** reduce
omissions (product windows: forced cuts with a run ≥ 2 went from 1/6 to 2/6; 30 s windows: agreement with the
reference 0.770 → 0.760) and introduced a boundary-straddling word, so it was not adopted; the cause is recogniser context / tinyasr piece segmentation on pause-free audio, which
also drops regions in the single-window reference. QA's own fixtures still show 0 forced cuts (Q175, Q178 INFO), as
expected for natural speech.

### 0.5 Preserved behaviour (R4) — author run + QA copy

* Selftest 49/49 (A01 descriptor 1.0.1, ABI/table sizes, requests, model errors, pull patterns, hints, cancellation
  H01 12.2 ms / H02 10.7 ms, P12 30 min RTF 0.0109 peak WS 119.6 MB / private 125.3 MB, switching L02, repeats L03
  Δ +1.6 MB, concurrency L04, held result L05, unload L06 image unmapped, 5 cold cycles L07 threads 1→1 handles 64→64).
* Package manager K01–K14 (active 1.0.1, three model packs, verify, tamper, remove → `BBF_E_UNAVAILABLE`); offline
  (firewalled) inference rc 0; imports system DLLs only, single export `bbf_module_entry` (objdump and QA dumpbin).
* **Accuracy unchanged**: per-utterance text identical to PR #7 — 400/400 cv_test400 and 120/120 fleurs_core per model,
  fleurs_long 6/8 per model (same as 1.0.0); all 9 WER/CER rows identical to the H01 table in §5 (gate PASS). Accepted
  accuracy evidence therefore stands; no new broad benchmark beyond the workflow's standing rows.
* Speed: QA-copy interleaved A/B module/direct 0.995, 1.024, 1.021, 1.011 (per round 0.98–1.03). The author run's single
  fleurs_core v1.6 round showed 1.228 (module 0.0228 vs direct 0.0186) with identical text — one-round runner variance,
  not reproduced in the interleaved A/B.
* QA copy suite **104 PASS, 0 FAIL, 2 INFO** (Q173 bookkeeping, Q178 = 0 forced cuts in babble); qa_check **12 PASS,
  0 FAIL, 2 INFO** (C05b, C06b = F3); Q140 worst cancel 30.2 ms / drain 506 ms; Q150/Q151 concurrency; Q161/Q162 15
  switches + cancel-then-switch identical; Q190 10 load/unload cycles flat (threads 2→2, handles 68→68, private
  198.8→198.6 MB); Q195 exiting worker counted, premature destroy refused; memlong 120 min RTF 0.0240, peak WS
  121.3 MB / private 134.3 MB, 60-min Q170 peak private 267.9 MB (sampled, in-suite process); 15-switch peak private
  203.0 MB; all exits 0 and the QA gates passed.

### 0.6 QA validation copy — recorded adaptations

Branch `phase06/asr-h02-qa-validation` (from `4a96d3b`): `qa/phase06/asr/{host,tools,pm}` byte-identical to QA
`75ecc321ff8f9311a3eb0f59f37cc0cc47eeb184` (checked by `git diff --exit-code` in every job; the QA branch itself is not
modified). Adaptations, all in the copied workflow and its evidence (`ev/h02_adaptation.diff`): (1) target = run
48352372352 / SHA `4a96d3b` / test artifact 16311140382 / fixtures 16309605737 and their digests; (2) trigger branch;
(3) engine package 1.0.0 → 1.0.1 — workflow paths and three version literals patched at build time: `qa_asr_host.c`
Q003 expected descriptor version, `qa_pm.py` package file names, `qa_prodtrust.c` PT05 import version. No test logic,
tolerance or gate changed. This is an author-run validation copy, not a QA verdict.

---

# PH06-H01 evidence (accepted baseline, `bb.asr` 1.0.0)

**Authoritative evidence: Windows x64 CI run
[48327097364](https://github.com/hassan-anari/Blueberry/actions/runs/48327097364), workflow `phase06-asr`, source
`5e617c89fdbe01d1513b459e30baa05d6e87235a`, attempt 1, all steps green.** Later commits on the branch change
documentation only (no path under `engines/asr/` or the workflow), so the evidence applies to the reviewed head.

| Artifact (Actions, 30 days, private) | Content | Digest |
|---|---|---|
| `phase06-asr-win64-evidence` (id 16298921246) | every log/report quoted below, selftest outputs, scored runs, per-utterance results, manifests + signatures | sha256:0ea86138d8437162ca59de3377f33e6eba198ade8b24b216fe4c610db97aa230 |
| `phase06-asr-win64-test-artifact` (id 16298196859) | **verified Windows test artifact**: test-signed `module.asr` 1.0.0 package (zip + manifest + sig), `bb_asr.dll`, `bbasr_harness.exe`, `asr_pkg_probe.exe`, SIZES, SHA256SUMS, test-trust, models.lock; **no model weights** (workflow fails if any `.tzf`/`.onnx` is present) | sha256:398fda94d73e058b2e3408068f92d44cfd004af9917e6272195b6bbb0fb4021c |

Test artifact file hashes (from `test_artifact_sha256.txt`):

| File | Bytes | SHA-256 |
|---|---:|---|
| bb_asr.dll | 1 810 432 | `a7b19d482d7a942f59b596c3b6cba42cb9623ead82dd16088dfdbdb2da06e58c` |
| module.asr/module.asr-1.0.0.zip | 817 808 | `0849cb04da3efdd52a45290183c40f700ea5a80569617e3f431e126467a8b550` |
| module.asr/module.asr-1.0.0.manifest.json | 1 618 | `d16e1522665c386fb0f5d62d6815c550296ad4add28bff1717af8396817af287` |
| module.asr/module.asr-1.0.0.manifest.json.sig | 189 | `b6d64847badfc7ffba26db28f9a07affbaddb0cd65690f58d1d428bd8e1c6ca1` |
| bbasr_harness.exe | 83 390 | `5e4e93e1ee29210c27d8e615cc077790b1f31aa45409a38f84305d4c5a3aa5be` |
| asr_pkg_probe.exe | 2 185 216 | `1fb0e2434308a7f3e0b573b2d44345d9e94e44c9e69d79bb7bae99a3e862aba4` |

## 1. Environment

* Runner `windows-2025`: Windows Server 2025 Datacenter 10.0.26100, AMD EPYC 7763, 2 cores / 4 logical, 16 GB. (PR #7 measured on AMD EPYC 9V74, 2 cores / 4 logical — see §6 on speed comparability.)
* rustc / cargo 1.100.1 (same toolchain as PR #7), target x86_64-pc-windows-msvc, `+crt-static`, `--locked`;
  MinGW-w64 UCRT GCC 16.2.0 from `tools/ci/msys2-ucrt64.lock` (C host, probe, Core libraries); cmake 4.5.1.
* tinyasr fetched at `70dc7786290e6481693242ab9f296b6e446576e1` (commit verified). Model files fetched from the pinned
  upstream revisions and verified against `models.lock.json` (sizes + SHA-256).
* Fixtures (rights-cleared, PR #7 `prepare.py` unmodified, pinned + checksum-verified): FLEURS fa_ir test (CC BY 4.0)
  → `fleurs_core` 120 clips / 32 min, `fleurs_long` 8 files / 11.3 min; Common Voice fa test (CC0) → `cv_test400`
  400 clips. Selftest clip: first `fleurs_core` recording (15.78 s).

## 2. Build checks

* `cargo test --release --locked`: 6/6 unit tests (incl. `abi::x64_sizes_match_contract`).
* `bb_asr.dll` imports only `KERNEL32`, `ntdll`, `bcryptprimitives`, `api-ms-win-core-synch-l1-2-0` (no MinGW, MSYS,
  VC runtime DLL); exactly one export `bbf_module_entry`. Harness imports system UCRT API sets only.
* Harness: C11, `-Wall -Wextra`: 1 warning (GCC `-Wformat-truncation` on a 1200-byte output path buffer; harness only,
  paths in CI are short).

## 3. H1–H4: selftest 44/44 + contract validation 13/13

`bbasr_harness selftest --long-min 30 --cycles 5` → **44 PASS, 0 FAIL** (42 original cases + P13/P14 added this
phase for the Media total_frames-hint obligation). Then `tests/check_outputs.py` → **13 PASS, 0 FAIL** over all 31
saved engine results.

| Area | Cases | Key Windows measurements |
|---|---|---|
| Module ABI, descriptor, create/query, describe, free_mem | A01–A05 | descriptor 96 B = C sizeof; table 40 B = `BBF_ASR_V1_MIN_SIZE`; second create `BBF_E_STATE` |
| Request/result handling | A06–A10, V01–V03 | invalid → `BBF_E_ARG` + error result; malformed → `BBF_E_FORMAT`, no result; 31/31 results schema-valid (validator checked against accepted valid/invalid fixtures) |
| Model discovery / corrupt or incomplete models | A11–A19, T08 | not installed `BBF_E_UNAVAILABLE`; other engine / pack ABI 2 / descriptor language `BBF_E_INCOMPATIBLE`; flipped byte + truncated `BBF_E_VERIFY`; missing VAD `BBF_E_UNAVAILABLE`; hash-consistent garbage `BBF_E_FORMAT` (no crash); unknown language `BBF_E_UNSUPPORTED`; all before any PCM read |
| Bounded PCM, partial reads, EOS, errors | A20, A21, P01–P03, P05–P07, P09–P11, P13, P14, T03, T05 | ≤ 480 000 frames per pull; 1..max random and 160-frame reads give identical text **and** timing; IO error propagated, no later reads; silence → no words; 0-frame stream → empty transcript; total_frames hint ±2 s → identical output |
| Timing | P04, T04, T07 | start_us 5 s shifts every word by exactly +5 000 000 µs; 30-min stream: all times in range, monotonic, 1358/1498 (0.907) words of each 16.78 s repetition re-found at their period offset ±120 ms |
| Transcript / Persian text | T01, T02 | ids unique, words ⊂ segments, monotonic, word order; NFC, no control/bidi chars, no Arabic yeh/kaf, one digit script per token; ZWNJ in 17/19 transcripts |
| Cancellation | P07, P08, H01, H02 | read-cancel → `BBF_CANCELLED` no result; between pulls 23 ms; **in-inference cancel latency 35.9 ms**, decode-worker drain 136 ms; **cancel_all latency 16.5 ms** (limit 250 ms) |
| Long-form memory | P12 | 30 min in 30.1 s (RTF 0.0167); working set 60.0 → 65.4 MB, **peak WS 119.1 MB, peak private 125.3 MB** — independent of length |
| Lifecycle | L01–L07, T06 | cold 749 ms / warm 519 ms for 15.78 s; model switching v1.5 → en-fa → v1.6 → v1.5 (one resident model, identity follows request, v1.5 output reproduced exactly); 10 repeats: private Δ −2.5 MB; concurrent calls serialised; held result blocks destroy; unload → image unmapped; 5 cold load/transcribe/unload cycles: threads 1 → 1, handles 64 → 64, private 11.2 → 11.9 → 11.1 MB |

Model load on Windows: SHA-256 verify 27–32 ms, tinyasr load 198–356 ms per pack.

## 4. H5: real package manager (unmodified `src/packages`, test-trust build, storage-bound registry)

`asr_pkg_probe` (links `bb_packages_testtrust`, injected via `CMAKE_PROJECT_INCLUDE`; root CMake untouched):

| Check | Result |
|---|---|
| K01 open + bind storage | PASS (`windows-x64`) |
| K02 engine package before its signer is trusted | `BBF_E_UNTRUSTED` (production trust store empty, fail-closed) |
| K03 test keys added (test-trust build only) | 2 |
| K04–K05 import `module.asr` 1.0.0 (class native), native entry | active; `…\store\module.asr\1.0.0\payload\bb_asr.dll` |
| K06–K08 import the three model packages (class model) | active at 1.5.0 / 2026.12.5 / 1.6.0 |
| K09 `bbf_pkg_verify` of all four | all verified |
| K10 re-import same version | `BBF_OK` (idempotent) |
| K11 registry lists engine + 3 models | PASS |
| K12 tampered model archive (engine installed first) | `BBF_E_VERIFY`, nothing activated |
| engine loaded from the PM store, each model | rc 0 for v1.5 / en-fa / v1.6 |
| K13 remove v1.6 through the package manager | `BBF_OK` |
| K14 engine on removed pack | `BBF_E_UNAVAILABLE` ("not installed") |

Dependency enforcement observed: a model package cannot be installed without `module.asr ≥ 1.0.0`
(`BBF_E_DEPENDENCY`, run 48316027344). Package sizes (`SIZES.json`): module 817 808 B archive / 1 847 689 B installed;
v1.5 32 005 037 / 36 824 784; en-fa 32 026 058 / 32 049 814; v1.6 31 988 140 / 36 824 736.

Offline: with an outbound Windows Firewall block on the host process, v1.5 transcription rc 0 (775 ms for 15.78 s).

## 5. H6: accuracy vs frozen PR #7 evidence (same packs, 4 threads, beam 4, same fixtures, same scorer)

Gate: 0 failed files, same file count, |ΔWER| ≤ 0.01 → **PASS on all 9 rows**.

| Set | Model | Files | WER | PR #7 WER | ΔWER | CER | PR #7 CER | WER raw | number recall |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| fleurs_core | Shenava v1.5 (default) | 120 | 0.0725 | 0.0725 | 0.0000 | 0.0258 | 0.0258 | 0.1521 | 0.883 |
| fleurs_core | tinyasr en-fa (fallback) | 120 | 0.0799 | 0.0799 | 0.0000 | 0.0263 | 0.0263 | 0.1587 | 0.883 |
| fleurs_core | Shenava v1.6 (optional) | 120 | 0.0702 | 0.0702 | 0.0000 | 0.0286 | 0.0286 | 0.1594 | 0.870 |
| cv_test400 | Shenava v1.5 | 400 | 0.2086 | 0.2086 | 0.0000 | 0.0335 | 0.0335 | 0.2761 | 0.909 |
| cv_test400 | tinyasr en-fa | 400 | 0.2125 | 0.2125 | 0.0000 | 0.0340 | 0.0340 | 0.2888 | 0.886 |
| cv_test400 | Shenava v1.6 | 400 | 0.2104 | 0.2104 | 0.0000 | 0.0322 | 0.0322 | 0.2740 | 0.932 |
| fleurs_long | Shenava v1.5 | 8 | 0.0937 | 0.0954 | −0.0018 | 0.0472 | 0.0472 | 0.1592 | 0.871 |
| fleurs_long | tinyasr en-fa | 8 | 0.0972 | 0.0972 | 0.0000 | 0.0460 | 0.0460 | 0.1639 | 0.871 |
| fleurs_long | Shenava v1.6 | 8 | 0.0849 | 0.0841 | +0.0009 | 0.0467 | 0.0467 | 0.1639 | 0.871 |

**Per-utterance recognised text is identical to the frozen PR #7 runs** (`bench/compare_pr7_text.py` against
`docs/phase01r/agent-a/results/runs/*__t4b4.jsonl.gz` @ `03a0212`, `pr7_text_identity.txt`): 400/400 cv_test400 and
120/120 fleurs_core for each of the three models; fleurs_long 6/8 per model — the two differing files are the long
ones the module decodes in bounded 120 s windows cut at VAD pauses (PR #7 decoded each file whole).
Latin-word recall stays low (0.0–0.3 on 3–10 reference words) as in PR #7 — an engine/model limit.

## 6. H6: speed and memory

| Set | Model | Module RTF | Direct tinyasr RTF, same runner | Module / direct | PR #7 RTF | First result s | Peak WS MB (PR #7) | Peak private MB |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| fleurs_core | v1.5 | 0.0302 | 0.0293 | 1.033 | 0.0184 | 0.74 | 116 (110) | 122 |
| fleurs_core | en-fa | 0.0307 | — | — | 0.0186 | 0.91 | 116 (110) | 134 |
| fleurs_core | v1.6 | 0.0292 | 0.0290 | 1.009 | 0.0182 | 0.72 | 115 (110) | 120 |
| cv_test400 | v1.5 | 0.0350 | — | — | 0.0213 | 0.43 | 97 (95) | 103 |
| cv_test400 | en-fa | 0.0393 | — | — | 0.0215 | 0.65 | 103 (104) | 133 |
| cv_test400 | v1.6 | 0.0349 | — | — | 0.0219 | 0.42 | 102 (94) | 106 |
| fleurs_long | v1.5 | 0.0218 | 0.0223 | 0.977 | 0.0137 | 1.27 | 134 (125) | 143 |
| fleurs_long | en-fa | 0.0257 | — | — | 0.0138 | 1.38 | 133 (124) | 143 |
| fleurs_long | v1.6 | 0.0220 | 0.0211 | 1.044 | 0.0136 | 1.22 | 131 (123) | 141 |

* **Module overhead is within ±5 % (0.98–1.04×)** of a direct tinyasr call (the PR #7 plugin path, `bench/rawtinyasr`) on the same
  runner and WAVs. Real-time factor is 0.022–0.039, i.e. 25–45× faster than real time on 4 vCPU.
* Absolute RTF is ~1.6× the PR #7 figures. The same-runner baseline shows the direct tinyasr path is equally slower on
  these runners, so this is the runner, not the module; it appeared on EPYC 7763, Xeon 8370C (run 48322829223) and
  EPYC 9V74 (run 48318875776: fleurs_core v1.5 0.0304) runners alike. Root cause of the CI-VM gap vs PR #7's
  run is not established; RTF is reported, not gated.
* Memory: peak working set +5–9 MB over PR #7 (pull buffer + one window ahead), bounded on 30 min (§3, P12).

## 7. Earlier runs on this branch (diagnostic, superseded)

| Run | SHA | Outcome |
|---|---|---|
| 48313034743 | 8948b69 | tinyasr sparse fetch broken by Git-bash path conversion → `MSYS_NO_PATHCONV` |
| 48313846987 | b6da913 | rustc 1.85 cannot build tinyasr x86 AVX-512 kernels (E0658) → 1.100.1 |
| 48314956649 | 751a847 | export-count check counted the table header → fixed |
| 48316027344 | 66813ca | selftest 44/44, check_outputs 13/13; probe K12 got `BBF_E_DEPENDENCY` (test setup) → engine installed first |
| 48317410261 | fa14a19 | H02 3-min source finished before cancel_all on a fast runner → 30-min cancel sources; L05 waits for exiting worker |
| 48318875776 | 8c1950f | all green (EPYC 9V74); accuracy identical to this run |
| 48322829223 | 34837e5 | all green (Xeon 8370C) incl. same-runner baseline; module/direct 0.91–1.03 |

Linux aarch64 sandbox smoke (non-authoritative): 44/44 selftest and 13/13 check_outputs with the same packs; the
repository's own Core package tests do not run on that platform, so all H5 evidence is Windows-only.

## 8. Not claimed (H01 and H02)

* Integrated Media→ASR acceptance (isolated pull-source validation only; Media N1 now closed at Media QA head
  `000e614a`, the adapter is a separate step).
* N-12, CR-002, physical/owner hardware, owner corpus G09, model redistribution, GPL compatibility and production
  signing remain separate gates.
* Product activation (disabled), production signing, publication of any model weight.
