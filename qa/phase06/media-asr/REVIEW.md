# PH06-GH-QA01 — Independent review: ASR H02 targeted acceptance (Gate A) + combined Media→ASR acceptance (Gate B)

QA-owned. Draft PR #56 → `phase06/media-asr-integration` (not for merge). No implementation, shared-contract, model-weight,
activation, force-push or merge action was taken. PR #53's implementation branch is untouched.

## 1. Exact inputs

| Input | Value |
|---|---|
| ASR under review | PR #46 HEAD `d623737eef417a78dd4a0317c7c050beef0161eb` (docs only over) executable `4a96d3b9a2e96faf3b5793d439344c38e92daa4b`, module.asr **1.0.1** |
| ASR author run / test artifact | 48352372352 / 16311140382 `sha256:220bf18cc88240faf6b2204a9339f3198df4d3682bcf9e62f4531b0696b506a1` |
| `bb_asr.dll` 1.0.1 | `45b72519dfb6d502dcf66ec93d510a28164d989dfb0a67e9354ddce51007d0c9` (package copy byte-identical) |
| `module.asr-1.0.1.zip` | `56482023a3b76c6283858ea7ae9f188a394c5c124ccdce0681a7493258327a1d` (QA rebuild from the reviewed DLL reproduces it) |
| Negative control | accepted ASR 1.0.0, artifact 16298196859 `398fda94…4021c`, `bb_asr.dll` `a7b19d48…e58c` (source `5e617c89`) |
| ASR fixtures | 16309605737 `4dd61b29…d1c2`; forced-cut fixture `fc_continuous.wav` `261be095…6251` (identical to the author run) |
| Original ASR QA sources | PR #50 `75ecc321ff8f9311a3eb0f59f37cc0cc47eeb184` (only the version literal 1.0.0→1.0.1 adapted, diff recorded) |
| Media / runtime | module.media 1.0.2 + runtime.ffmpeg-min 8.1.4-bb.3, Media run 48328783730 (PR #39 exec `63c6751`), Media QA `000e614a` |
| Integration harness | PR #53 executable `efc9c0a75287c8e2e709e2301c72c6a90ed1e26f` (HEAD `a377b96`, docs only), unmodified; QA pins `qa/phase06/media-asr/combined/pins_asr101.json` differ from PR #53's only in the module.asr entry |
| Model packs | rebuilt with the unmodified ASR `make_packages.py` from pinned upstream revisions; 3/3 archives identical to the accepted archives; never uploaded |

## 2. CI executions (all preserved)

| Run | QA head | Gate A | Gate B | Gate A artifact |
|---|---|---|---|---|
| 48363796235 | `97c5d68` | failure (F1 harness defect, fixed in `b97ae5c`; Q190, Q195, Q196 FAIL) | — | 16314537587 `sha256:9b82580c…ac1` |
| 48365955765 | `b97ae5c` | failure (F2 step path, fixed in `2977b17`); suite 104/0 | — | 16315337660 `sha256:a8e44dcc…7c3` |
| 48367436635 | `2977b17` | failure (suite exit 1: Q190 only) — **Gate A evidence of record** | skipped | 16317390678 `sha256:8ee6e53f…62f7` |
| 48369778246 | `2f42e1a` | **success** (suite 104/0, Q190 3×20 comparison) | failure (B-NL3 check defect, §5) | 16316542879 `sha256:3e5eaa84…5b15`; Gate B 16318741158 `sha256:57d74cae…7784` |
| see §6 | final head | | | |

## 3. Gate A results

| Item | Evidence (run 48367436635, confirmed by 48369778246) | Disposition |
|---|---|---|
| **F1** time bounds | 20 PASS / 0 FAIL / 1 INFO both runs: exact-limit stream accepted with exact offsets, 1 µs past → `BBF_E_ARG` error result (output null, schema-valid), pulling stops at the crossing read, start 2^53 refused before any pull, instance reusable | **RESOLVED — PASS** |
| **F2** verified bytes | 60 loads racing an equal-size VALID replacement (v1.6) swapped every 1–3 ms: 15 signed / 45 `BBF_E_VERIFY` / **0 replacement** (rerun: 14 / 46 / 0); stable replacement → `BBF_E_VERIFY` before any pull. Negative control ASR 1.0.0: **2** replacement transcripts (rerun: 1) — the race is real and 1.0.1 closes it | **RESOLVED — PASS** |
| **F6** forced cuts | 10 PASS / 1 INFO both runs: 4 forced cuts on the production 120 s window path (16 at 30 s), schema, order, bounds, no span/duplicate, offsets exact (+1 h, near-limit, after cancel), timing max 160 ms ≤ 300 ms, cancel latency 1.2 ms + drain; omissions near forced cuts 1/4 vs 5/79 elsewhere (INFO) | **COVERED — PASS** |
| Preserved behaviour | qa_check 12/0 (2 INFO); qa_pkg 14/0; original QA suite 103/1/2 INFO (record) and 104/0/2 INFO (rerun) | PASS except Q190 (below) |
| **Q190** memory cycles | see §4 | **Pre-existing bounded heap retention (original QA F7); not an H02 regression; non-blocking; threshold unchanged** |
| **Q195** drain after cancel | see §4 | **Non-reproduced single observation; non-blocking residual observation** |

### Gate A verdict: **GO** for module.asr 1.0.1 within the PH06-H02 engineering scope (F1, F2, F6).

## 4. A1 — remaining Gate A uncertainty

### Q190 (original suite: 10 × LoadLibrary/create/transcribe/destroy/FreeLibrary, PASS needs Δprivate(cycle 10 − cycle 1) < 8 MB)

All four suite executions on the 1.0.1 DLL:

| Run | QA head | Q190 | Q195 | Q172 (16 min) | Suite |
|---|---|---|---|---|---|
| 48363796235 | `97c5d68` | FAIL 144.1→200.2 MB (Δ 56.1), cycle 345 ms | FAIL drain -1 ms (>10 s) | 8345 ms | 101 PASS, 3 FAIL, 2 INFO |
| 48365955765 | `b97ae5c` | PASS 199.6→202.1 MB (Δ 2.5), cycle 793 ms | PASS drain 249 ms | 22239 ms | 104 PASS, 0 FAIL, 2 INFO |
| 48367436635 | `2977b17` | FAIL 145.0→201.7 MB (Δ 56.7), cycle 785 ms | PASS drain 256 ms | 22202 ms | 103 PASS, 1 FAIL, 2 INFO |
| 48369778246 | `2f42e1a` | PASS 197.9→199.6 MB (Δ 1.7), cycle 698 ms | PASS drain 88 ms | 18162 ms | 104 PASS, 0 FAIL, 2 INFO |

Threads 2→2, handles 68→68 and image unmapped after every cycle in all four executions. **The end value is 199.6–202.1 MB
in every execution**; the two failures are the two executions whose *first* sample landed ~55 MB lower.

Comparison (run 48369778246, step A4c): the same Q190 scenario, 20 cycles per **fresh process**, 3 processes per version,
identical host, clip, store and runner, alternating 1.0.1 / 1.0.0 processes (raw: `evidence/run48369778246_mc_asr10{1,0}.txt`,
analysis: `evidence/q190_analysis.{py,json}`):

| | low state (MB) | high state (MB) | cycles in high state | returns to low state | image still mapped |
|---|---|---|---|---|---|
| ASR 1.0.1 | 7.9–13.9 | 55.3–68.7 | 12/60 (cycles 15–19 only) | yes (p1, p2 at cycle 19) | 0/60 |
| ASR 1.0.0 | 7.9–13.2 | 56.4–64.6 | 9/60 (cycles 14–19 only) | yes (p1 16–17, p2 15–16) | 0/60 |

Findings:
1. **Not a new H02 regression.** Both versions show the same two states, the same ~50 MB step, the same onset (after ~14
   cycles) and the same ceiling; 12/60 vs 9/60 is not a meaningful difference. The H02 code delta does not add a
   per-load allocation class: 1.0.0 already read each model file into a `Vec` (`read_model_file`); 1.0.1 reads it once
   into a buffer of the signed size while hashing (`catalog::read_one`).
2. **Pre-existing allocator retention**, the original QA finding **F7** (PR #50 REVIEW: "~70 MB stay committed after
   destroy + FreeLibrary, Rust allocations on the process heap freed but not decommitted"; documented host obligation in
   ASR_ENGINE.md §6 "budget ~70 MB").
3. **Bounded, not accumulating.** Max 68.7 MB in 120 fresh-process cycles; the high state is a single retained block that
   is released again (drops back to 8–10 MB within the same process); no second step; suite end values constant at ~200 MB.
4. **The intermittent FAIL is a measurement-window effect of a two-sample check on a bimodal quantity**: Q190 compares
   cycle 1 with cycle 10 only, so it fails whenever cycle 1 is sampled in the low state and cycle 10 in the high state.
   No harness interference was found (QA host frees every result, threads/handles constant, module unmapped).
5. The 8 MB threshold is **not** changed and the two FAIL results stay on record as FAIL; they are dispositioned as known
   F7 behaviour, not as an H02 defect. Recommendation (non-blocking, for a future QA revision, not applied here): sample
   Q190 over a window (e.g. max of the last N cycles vs max of the first N) so it measures growth, not state.

No further experiment was needed: the comparable fresh-process data answers every listed hypothesis, and allocator
internals were deliberately not investigated.

### Q195 (cancel at 2.5 s, premature destroy must be refused, worker must drain within 10 s)

* One failure: run 48363796235 (drain did not complete within 10 s; Q196 failed as its consequence). That runner was
  ~2.7× faster than every other execution (Q172 8.3 s vs 18–22 s; Q190 cycle 345 ms vs 700–790 ms), i.e. a different
  hardware class, so cancel at 2.5 s hit a different decode phase.
* Not reproduced: 3 further suite executions; 12 + 12 repeats on 1.0.1 and 12 + 12 on 1.0.0 (runs 48367436635 and
  48369778246); every repeat: rc `BBF_CANCELLED`, no result, premature destroy refused, drain 3–899 ms.
* H02 did not change the decode/cancel path exercised here (its cancel addition is in model loading).
* **Disposition:** non-reproduced single observation, root cause unknown, possibly hardware-timing dependent. Not an
  implementation blocker. Residual risk recorded: hosts must keep the documented obligation (destroy only at
  `active_work() == 0`, bounded wait with cancel_all), and the observation should be watched in later lifecycle runs.

## 5. Gate B — combined Media → adapter → ASR 1.0.1

Run 48369778246 (Gate B job, artifact 16318741158 `sha256:57d74cae…7784`):

* Provenance: `integrations/**` and `phase06-media-asr.yml` identical to `efc9c0a`; pin delta = module.asr entry only;
  Media/runtime pins, model-archive pins and test keys identical; inputs PASS; model archives 3/3 identical.
* Adapter unit tests (Windows): 21/0.
* **GH01 end-to-end suite (unmodified `run_e2e.py`): 30 PASS / 0 FAIL** — timeline (E01–E10, E12 overlaps, gaps 3/15/300 s,
  sub-ranges, nonzero starts), malformed input (E13–E16), cancellation isolation (E17–E19, E21 job A cancelled, job B
  identical), error propagation (E20 `BBF_E_IO` error result), lifecycle (E22 5 cycles, modules unmapped), other pinned
  models (E23a/b), performance P01/P02 (20 min: RTF 0.0164 PCM-MKV, overhead ratio 1.004 vs ASR alone, ≤ one 30 s
  buffer held, peak WS 122.7 / 138.7 MB).
* Focused checks: B-REF PASS, **B-NL1 PASS** (audio ending 2 s before 2^53−1 µs accepted end to end, every time = reference +
  start_us exactly), **B-NL2 PASS** (crossing mid-stream → ASR `BBF_E_ARG` error result, no transcript, stopped at the
  crossing pull, idle), **B-ID PASS** (78/78 transcripts identical in words and times to the accepted ASR 1.0.0 run
  48349148746), **B-NL3 FAIL** (see below).
* Offline job (host firewalled outbound): rc 0, 147 words.
* Fixture identity vs 48349148746: 80/82 identical; `luma_hevc_ra.mp4` (Media QA video-only kvazaar fixture, CPU/SIMD
  dependent encode; not used by any Gate B case) and `qa_fixtures.json` (lists its hash) differ — no effect on Gate B.

**B-NL3 analysis (QA check defect, not a product defect).** Media starting above 2^53−1 µs: Media and the adapter opened,
ASR refused the request with `BBF_E_ARG` "input.audio.start_us must be 0..2^53-1", output null, **0 engine reads, 0 frames
delivered**, media and ASR `active_work` 0, both unloaded cleanly and unmapped. The check failed only on
`adapter.buffers_live == 1`, which gh_e2e (efc9c0a, line 315) snapshots *before* `bb_mpcm_close`; the adapter pre-reads
the first media buffer at open to derive `start_us`, so a refusal before the first engine read must show 1 there. Release
is proven by media@1 `active_work() == 0` after the job (it counts retained buffers per `bbf_interop_v1.h`). QA corrected
the predicate (`idle_closed`, QA-owned file only); the failed evidence is preserved here and in artifact 16318741158.

## 6. Final run on the corrected QA head

_Filled in after the run completes._

## 7. Verdicts

_Filled in after the run completes._
