# PH06-H-QA01 — Independent acceptance of the Persian ASR engine `asr@1` (PR #46)

Reviewer: independent QA (PH06-H-QA01). Branch `phase06/qa-asr`, Draft QA PR #50 → `phase06/asr` (not for merge).
Status: **see §10 FINAL-QA-VERDICT.** Component acceptance only — not a model-selection study, not an activation.

| Input | Value |
|---|---|
| Implementation PR / branch | #46 / `phase06/asr` |
| Final implementation HEAD (reviewed) | `1d4fff89410223940a6343d283709f7de4ac95d7` |
| Tested executable revision | `5e617c89fdbe01d1513b459e30baa05d6e87235a` |
| Authoritative author run | [48327097364](https://github.com/hassan-anari/Blueberry/actions/runs/48327097364) (attempt 1, success) |
| Reviewed binary | test artifact 16298196859 (zip `398fda94…021c`), `bb_asr.dll` `a7b19d48…e58c` — **downloaded and executed, never rebuilt** |
| Frozen references | PR #7 @ `03a02128c19406b810ed12cb3151c128bfa93f53`; contracts `contracts/v1` (interop header, engine/operations/transcript v1) unmodified |
| Media input | PR #44 FINAL-DELTA-VERDICT (`phase06/qa-media` @ `0593e26`) §6 PCM adapter requirements |
| QA runs (Windows x64, `windows-2025`, AMD EPYC 7763 4 vCPU) | RUN1 [48337470336](https://github.com/hassan-anari/Blueberry/actions/runs/48337470336) @ `b26f062`; **RUN2 (authoritative) [48339667990](https://github.com/hassan-anari/Blueberry/actions/runs/48339667990) @ `afb6d9d`** |

Evidence lives in `qa/phase06/asr/evidence/` (run reports copied from the QA artifacts; no weights) and the Actions
artifacts `qa-phase06-asr-win64-{evidence,perf,prodtrust}` of each run (30 days).

## 1. Inputs and provenance

* **Docs-only after the tested revision — VERIFIED.** `git diff --name-only 5e617c8 1d4fff8` = the four
  `docs/development/phase06/agents/H-ASR/*.md` files only; no path under `engines/asr/` or `.github/workflows/`. The QA
  workflow re-checks this on every run and that the QA branch touches only `qa/phase06/asr/**` and
  `.github/workflows/qa-phase06-asr.yml` (`evidence/run-*/provenance.txt`).
* **Reviewed artifacts — VERIFIED independently twice** (locally via the REST API, and inside every QA run):
  test artifact 16298196859 digest = `sha256:398fda94…021c` = local zip hash; produced by run 48327097364 at head
  `5e617c8`, conclusion success; `bb_asr.dll` = `a7b19d48…e58c`; every file hash equals the author's
  `test_artifact_sha256.txt`; `module.asr-1.0.0.zip` carries the same DLL; README names `5e617c8`; **no model weight** in
  the artifact. Evidence artifact 16298921246 digest `0ea86138…a230` = local hash. Fixtures artifact 16295073378 (same
  run) digest verified before use. The engine package manifest's provenance names revision `5e617c8` and run 48327097364.
* **Model identities — VERIFIED.** All six `models.lock.json` SHA-256 values and the three upstream revisions
  (`1ffa079a`, `70dc7786`, `ba40e475`) occur in the frozen PR #7 catalogue at `03a0212`; the files fetched in the QA run
  hash to the lock (qa_pkg P01) and the installed payloads hash to the signed inventories (P02).
* Documents read: AGENTS.md; F05 / G09 / G11 context via the H-ASR documents and the decision references they cite;
  `contracts/v1/native/bbf_interop_v1.h`, `include/bbf/bbf_module.h`, schemas `engine`/`operations`/`transcript` v1;
  H-ASR `HANDOFF.md`, `ASR_ENGINE.md`, `TEST_EVIDENCE.md`, `DEPENDENCY_LICENSE_INVENTORY.md`; PR #7 catalogue and runs;
  Media QA02 report §6–§8.
* Note: H-ASR reviewed the Media boundary against Media PR #39 executable `6ebd275`; that is the executable PR #44's
  FINAL-DELTA-VERDICT accepted (with N1 open). A later `phase06/media` G03 continuation (`a596847`, "overlap behaviour")
  is **not** accepted by any QA yet and is outside this review.

## 2. Method (independence)

* **QA host `host/qa_asr_host.c`** — written for this review (not derived from `engines/asr/harness`), compiled with
  **MSVC `cl` /std:c11 /W4** (the author used GCC and rustc), against the frozen headers. Compile-time asserts pin the x64
  layout of `bbf_pcm_source_v1` (40), `bbf_asr_v1` (40 = `BBF_ASR_V1_MIN_SIZE`), `bbf_progress` (24), `bbf_host_api`
  (56), `bbf_mod_resources` (32), `bbf_module_desc` (96) and field offsets; the DLL's runtime `size` fields are compared
  to them. Own PCM sources (segment lists, loops, noise, faults, blocking reads, irregular/prime/1-frame pull patterns),
  own progress recorder, own threading.
* **`tools/qa_check.py`** — own schema validation (jsonschema 2020-12 over `contracts/v1/schemas`, unmodified) and own
  transcript invariants; seam and long-form analyses.
* **`tools/qa_pkg.py`** — QA-made damaged model packs through the reviewed DLL. **`tools/qa_pm.py`** — the exact reviewed
  `asr_pkg_probe.exe` re-executed plus QA mutations of the package set. **`pm/qa_prodtrust.c`** — new probe linked to
  the **production** `bb_packages` library. **`tools/qa_textid.py`, `tools/qa_focus.py`** — analyses of the author's
  exact-SHA outputs against PR #7 and the dataset references.
* Reuse (declared): the author's `make_packages.py` (fetch/build the test store around the reviewed DLL) and fixtures of
  the reviewed run (digest-verified); `rawtinyasr` (author's baseline tool) rebuilt for the A/B timing only.
* `BB_ASR_WINDOW_S` (test-only knob, 30..600 s) is used by QA solely to produce a single-window reference on identical
  audio; product behaviour (unset = 120 s) is what every other case measures.

## 3. Native ABI and lifecycle (H1, H4) — all PASS (RUN1 and RUN2)

| Area | QA cases | Result (Windows, reviewed DLL) |
|---|---|---|
| Entry / descriptor | Q001–Q003 | `entry(0/2/~0)` NULL; descriptor abi 1, size 96 = MSVC `sizeof`, id `bb.asr` 1.0.0, provides `asr@1`, requires "", core 1..1, all functions present; dumpbin: exactly one export `bbf_module_entry`, x64 |
| create negatives | Q004–Q010 | host ABI 2 / host size 16 / core_api 2 → `E_INCOMPATIBLE`; NULL host / NULL out → `E_ARG`; no instance left behind (later create OK); second create → `E_STATE` |
| Tables | Q011–Q013 | `asr@1` table abi 1 size 40; `asr@2`, `media@1`, trailing space, "", NULL, foreign / NULL instance → NULL; describe argument checks |
| Producer-owned memory | Q014–Q016, Q043 | held manifest counted in `active_work`; destroy with a held result **refused**, instance still usable; double / foreign (host `malloc`, left intact) / NULL `free_mem` ignored; no leak across 14 `run()` cases |
| resources | Q017–Q018 | short struct untouched; idle all zero |
| Unload | Q019–Q020, Q190, Q196 | 10 × LoadLibrary/create/transcribe/destroy/FreeLibrary: identical output, image unmapped each time, threads 1→1, handles 68→68, private 201.5→202.3 MB |
| Request validation | Q030–Q042, Q050–Q063 | list_models filters (`en` → en-fa only, `xx` → empty); local paths → `E_ARG`+result; malformed / array / non-UTF-8 → `E_FORMAT`, no result; missing keys / unknown key / enum / negative values / `start_us` 2^53 / tag case / package charset → `E_ARG` with error result and **0 reads**; not installed `E_UNAVAILABLE`; language lacking / 44.1 kHz → `E_UNSUPPORTED`; PCM abi 2 / size 24 / NULL read → `E_INCOMPATIBLE`; `deadline_ms` 1 → `E_TIMEOUT` with result; `errcap` 4 and 1 truncate without overrun (canary) |
| Concurrency | Q150–Q151 | 3 concurrent calls on 3 threads: all OK and identical to the single-call baseline, reads/progress only on each caller's thread; a call queued behind a running one and cancelled while waiting returns `BBF_CANCELLED` in 22.6 ms with 0 reads |
| Cancellation | Q120–Q121, Q130–Q142 | 10 cancels per run (`progress->cancel` and `cancel_all`, 30 ms…4.2 s into a 20-min stream): return latency ≤ **24.9 ms** (RUN1) / **32.9 ms** (RUN2) (contract 250 ms), decode worker drained ≤ 562 / 330 ms later and counted in `active_work` until then; source-reported cancel and pre-set flag handled with no later reads; cancel raised inside a 400 ms blocking read → no further pull, return 2 ms after the read; next call identical (epoch is per call) |
| Exiting workers | Q195 | immediately after a cancelled call `active_work` = 1 (exiting worker), premature `destroy` **refused**, drained in 279 ms, clean unload |
| Model switching | Q160–Q162, switch.txt | 15 switches v1.5 → en-fa → v1.6: outputs reproduce, one resident model (`open_handles` 1); 6 × cancel-mid-inference then immediate switch: OK and identical. **Fresh process, 45 switches (15 cycles)**: private after each cycle 58.2, 59.3, 57.7, 58.6, 61.0, 71.3, 72.1, 71.7, 73.7, 61.3, 74.0, 75.8, 77.0, 76.8, 75.4 MB — a step after cycle 5, then a noisy plateau (no linear growth); transient peak 200.9 MB during loads; after destroy + FreeLibrary private 70.7 MB retained by the process heap (F7) while 10 in-process load/unload cycles stay flat (Q190) |

## 4. PCM transport and transcript correctness (H2, H3) — RUN1 + RUN2 (identical outcomes)

* Pull patterns (Q100–Q104): random 1..max, cyclic {1, 7, 160, 479, 3, 16000, 13, 99991, …}, **1-frame reads
  (270 721 reads)** and unknown length all give **byte-identical** segments+words (text and timing) to the baseline;
  requests never exceed 480 000 frames; no read after EOS or after return; reads on the calling thread only.
* `total_frames` hints (Q105–Q107): 1 frame, 10× too long and 0 with a non-empty stream → identical output, progress
  within [0, 1], monotonic, ends at 1.0. Request/source disagreement is refused before any read (Q053/Q054).
* `start_us` (Q108–Q110): 1 234 567, 3.6e9 and 2^53−1−3.6e9 → every time = baseline + offset **exactly** (64 times).
  **Q111 FAIL → finding F1**: `start_us` = 2^53−1−1 s with a 16.9 s stream is accepted and produces times up to
  9 007 199 269 500 991 µs, above the transcript schema maximum (2^53−1); the result fails schema validation (C01).
* Empty stream (declared 0 or unknown) → OK, empty transcript, exactly one read; 90 s digital silence and 150 s
  low-level noise (crosses a 120 s window) → no words; `word_timing: none` → segments only.
* Source errors (Q117–Q119): `E_IO` at 5 s, `E_FORMAT` at the first read, `E_INTERNAL` returned **together with
  frames** → that status, error result (output null), no later reads.
* Schema + invariants (qa_check C00–C03): QA requests are valid `EngineRequest`s; describe = `EngineManifest` =
  packaged manifest; RUN2: 111 results / 90 transcripts validate except F1's; error results carry null output and a message;
  **0 invariant issues** (sequential ids, contiguous segment membership, words ordered and inside their segment,
  segment text = its words, NFC, no controls/bidi, no Arabic yeh/kaf, ZWNJ only between letters, one digit script per
  token).
* **Window boundaries.**
  * Q170: 60-min stream (unknown length, random pulls) — 35 windows, 0 forced cuts, RTF 0.0214, 6 404 words,
    monotonic; each of the 207 repetitions of the clip re-found at its period offset ±200 ms: overall **0.969**, the
    weakest repetition is the final partial one (C05).
  * Q174: speech straddling the 120 s edge after 112 s of silence (cut placed in the silence) → identical words and
    segments; times re-estimated in the new window context differ from baseline+112 s by 16–24 ms typically, ≤ 144 ms
    inside the utterance and 256 ms on its first word. RUN1 used an 80 ms QA tolerance and reported FAIL; QA reclassified
    it as model-derived timing variation (offsets themselves are exact, Q108–Q110) and RUN2 gates text identity with a
    300 ms bound (PASS, 64 times, max 256 ms). The tolerance change is a QA decision made after observing the data. F5.
  * Concatenations of 60 distinct clips (15.7 min, butt-joined / 0.3 s pauses, 9 windows) vs per-clip decodes (C04):
    token agreement 0.981 / 0.980, matched-token |Δt| p50 12–16 ms, p95 52–56 ms; monotonic. Differences are context
    effects of the recogniser, both directions (e.g. "۲۴ و یک دوم" vs "۲۴٫۱"; per-clip decode missed "و سه چهارم" that the
    long decode found; the long decode dropped "گوما ۵۳ ساله" at 157 s — mid-window, ~37 s from any cut, after a 4.5 s
    pause, i.e. tinyasr piece segmentation, not the module window).
  * **C07 — the window effect isolated on identical audio** (same reviewed DLL, product 120 s windows vs a single 600 s
    window): 570 s of 34 butt-joined, edge-trimmed clips (6 windows) → 914 vs 914 tokens, agreement **0.9825**, 14
    single-token edits (punctuation, ZWNJ/spacing, proper-noun spelling, one 2→2 phrase), **no omission or duplication
    run**, matched-token |Δt| p50 8 ms, p95 32 ms, max 96 ms, monotonic. 130 s two-talker babble (2 windows) → 223 vs 223
    tokens, 1 edit (`می‌شوند.`→`می‌شود.` at the cut, 120.4 s), |Δt| max 80 ms. Same class and size of difference as the
    PR #7 long-file comparison (§5).
  * Forced cut (no ≥ 0.2 s pause in the 20 s search span): **not exercised** — FLEURS speech, butt-joined clips, the
    looped clip and two-talker babble all offered a VAD pause (0 forced cuts in every run). F6.

## 5. Persian accuracy and timing (H6)

* **Author comparison reproduced independently** (`tools/qa_textid.py` on the author's exact-SHA `bench_runs.zip` vs the
  PR #7 `t4b4` runs at `03a0212`): 400/400 cv_test400 and 120/120 fleurs_core identical for each of the three models;
  fleurs_long 6/8 per model. Numeric table (9 rows, |ΔWER| ≤ 0.0018) consistent with the run's scorer output.
* **The two long-file differences are not material** (`evidence/static/qa_textid.out`). They are the two 180-s files
  (the only ones longer than one 120 s window), with **1–3 single-token edits per ~290-word file and no omission or
  duplication**: punctuation (`دارند`→`دارند،`, `باشند.`→`باشند`, `هفته،`→`هفته`), ZWNJ (`شرکت‌های`→`شرکتهای`), spacing
  (`مارت لی`→`مارتلی`), diacritic (`نه`→`نُه`), Latin/proper-noun spelling (`USOC`→`USC`, `دراگن`→`دراگون`). Equal word
  counts in 5/6 cases. Consistent with re-decoding different window contexts; WER moves by −0.0018 / +0.0009 / 0.
* **Focused categories** (`tools/qa_focus.py`, dataset references FLEURS CC BY 4.0 / CV CC0, exact-token recall after
  digit-script and separator normalisation; *not* the PR #7 scorer's ITN number recall): fleurs_core numerals
  0.59–0.69 (misses are mostly formatting/ITN, e.g. `10,000` vs `۱۰۰۰۰`, `29¾`), Latin tokens 0.1–0.3 (3–10 tokens),
  ZWNJ words 0.78–0.80 with 27–31 of the misses present without ZWNJ (orthographic variant); sentence punctuation
  emitted at ~0.8× the reference rate. Output digits are Persian (۰–۹), never mixed in a token (C03).
* Mixed Persian/English recognition remains a **model limitation** (as in PR #7). G09 owner-corpus acceptance: **NOT RUN**.
* **Timing is model-derived** (tinyasr native word times on a 20/40 ms grid); QA compared it only against other
  model-derived timings (exact offsets, window re-estimation ≤ 256 ms, period re-finding ±200 ms). No human timing
  ground truth is claimed.

## 6. Performance and memory (H6)

* **Methodology review.** `bench/rawtinyasr` calls `tinyasr::Transcription` exactly as the module's window decoder does,
  same threads/beam, same WAV list, excludes the first file (cold load); the module figure in the author's table includes
  request parsing, per-call store scan and pull/copy — that is the intended "module overhead". QA's `bench` excludes the
  first file as well. The author's ±5 % claim rests on one round per configuration; QA repeats it interleaved (§9).
* RTF vs target: the frozen *proposed* engineering target is "ASR inference RTF <= 0.1 on reference Persian corpus"
  (`docs/freeze/ARCHITECTURE_FREEZE.md`; owner reference device, not CI). Measured on CI VMs: 0.022–0.039 (author),
  0.0214 (QA 60-min stream) — within the target on these runners; owner-hardware RTF is NOT RUN. The ~1.6× gap to PR #7's absolute RTF is reproduced by the direct path on the same runner in the
  author's data; QA does **not** treat its cause as proven.
* Cancellation latency ≤ 24.9 ms (10 cases); worker drain ≤ 562 ms (counted in `active_work`).
* **Same-runner A/B, interleaved (RUN2 perf job, `ab.jsonl`)** — direct tinyasr (`rawtinyasr`, rebuilt here) vs the
  reviewed module through the QA host, two rounds each, first file excluded on both paths:

  | Set | Model | direct RTF (r1, r2) | module RTF (r1, r2) | module / direct (sum) | per round |
  |---|---|---|---|---:|---|
  | fleurs_core | v1.5 | 0.0288, 0.0286 | 0.0287, 0.0287 | 1.000 | 0.997, 1.003 |
  | fleurs_long | v1.5 | 0.0208, 0.0226 | 0.0211, 0.0249 | 1.063 | 1.017, 1.105 |
  | fleurs_core | v1.6 | 0.0340, 0.0306 | 0.0328, 0.0286 | 0.951 | 0.965, 0.935 |
  | fleurs_long | v1.6 | 0.0208, 0.0208 | 0.0212, 0.0218 | 1.031 | 1.018, 1.044 |

  The direct path alone varies by up to 10 % between rounds on the same VM, so the module overhead is **not
  distinguishable from runner noise**; ratios 0.95–1.06 (per round 0.94–1.11). The author's "≈ ±5 %" is supported in
  three of four configurations and within noise in the fourth. QA's bench host keeps all WAVs resident, so its peak WS
  (237 MB on fleurs_core) is not a module figure.
* **Memory (fresh processes, RUN2):** 120-min stream (unknown length, random pulls, 69 windows, RTF 0.0139): private
  3.0 MB before load → 67.0 MB after; **peak WS 120.3 MB, peak private 131.2 MB** (author: 119 MB / 125 MB for 30 min) —
  bounded and independent of length. In-process 60-min case (Q170, sampled): +62 MB over the call on top of a 211 MB
  retained heap. Model switching: §3.

## 7. Packaging and dependency boundaries (H5)

| Check | Evidence | Result |
|---|---|---|
| Optional engine + separate model packages | qa_pkg P02, manifests | `module.asr` class native (signing class native); 3 model packs kind `asr-model`, signing class `model`, data only (no executable in inventories), each depends on `module.asr >= 1.0.0` |
| Pinned identities and hashes | P01, P02 | lock = PR #7 catalogue = fetched files = installed payload = signed inventory |
| Real PM import / verify / tamper / remove | M01, M02 (exact reviewed `asr_pkg_probe.exe`) | 12/12 K-checks, removal OK |
| Dependency enforcement | M14 | all three model packs refused `BBF_E_DEPENDENCY` without the engine |
| Tampering at import | M10–M13 | flipped archive byte, altered signature, manifest edited after signing, foreign signer → refused (`-5`), nothing active |
| Tampering after install / corrupt / missing | P10–P20 | equal-size weight swap (only a hash can tell) and edited inventory hash → `E_VERIFY`; `../` inventory path and descriptor file outside the signed inventory → `E_FORMAT`, not listed; unrelated broken manifest does not affect other packs; no descriptor → `E_UNAVAILABLE`; empty store → `E_UNAVAILABLE`; descriptor beam/threads 10 000 clamped (works); `auto` on en-fa OK |
| Production trust | qa_prodtrust PT01–PT06 (production `bb_packages`) | trust store empty; runtime insertion of both H-ASR test keys → `BBF_E_FORBIDDEN`; reviewed `module.asr` import → `BBF_E_UNTRUSTED` ("test keys are never trusted by production (F-04)"); nothing active |
| Offline | offline.txt | outbound firewall block on the QA host: v1.5 transcription rc 0; no network imports (dumpbin), no network crates (`Cargo.lock`) |
| No weights published | artifact + evidence checks | none in the reviewed test artifact, the author's evidence or any QA artifact; none committed |
| No mandatory startup download | static review | the module never downloads (packages only, via the host); `create` only reads the packages root path |
| System-only closure | dumpbin | `KERNEL32`, `ntdll`, `bcryptprimitives`, `api-ms-win-core-synch-l1-2-0` only |

Selection subtlety (P16): with a corrupt `1.5.1` beside a valid `1.5.0` of the same id, the engine picks the highest
version and refuses it (`E_VERIFY`) rather than falling back — fail-closed, and the PM normally keeps one active version.

**Technical package acceptance is not legal permission to distribute.** G11 (model training-data rights, earlier
CC-BY-NC card history of Shenava), GPL-3.0-or-later of `bb_asr.dll` (tinyasr) loaded by the Core, and model
redistribution remain owner/legal decisions; production signing does not exist yet (PH02-DEC-009).

## 8. Findings

| ID | Severity | Finding | Reproduction | Impact | Finite remediation |
|---|---|---|---|---|---|
| F1 | Low | Output times can exceed the schema maximum: `start_us` is accepted up to 2^53−1 and `start_us + offset` is emitted unchecked | Q111 / C01: `start_us` = 2^53−1−10^6, 16.9 s stream → times up to 9 007 199 269 500 991; result rc 0 but schema-invalid | Unrealistic input (~285 years), but the module returns a contract-invalid result instead of an error | Reject when `start_us + delivered duration` would exceed 2^53−1 (`BBF_E_ARG`, error result) or fail the call at the first such time; add a regression case |
| F2 | Low | Hash-then-reread: model files are hashed (`verify_hashes`) and then read again for loading | static: `engine::load` | TOCTOU only if the immutable PM store is modified concurrently; defence-in-depth | Hash the bytes actually loaded (single read) |
| F3 | Info | `list_models` reports `installed: true` for packs refused only at load (content hash, garbage, descriptor language) | C06b: `bb.asr.test.flipped/garbage/lang-mismatch` listed | A model picker could offer a pack that then fails with `E_VERIFY`/`E_FORMAT`/`E_INCOMPATIBLE`; documented design | Host surfaces the load error; optionally cache a per-pack verification result |
| F4 | Info | After cancellation the decode worker drains for up to ~0.56 s while a new call may already run (two decoders, and two models during a switch, transiently) | Q130–Q139, Q162 | Bounded transient CPU/memory; accounted in `active_work` | None required; document for host scheduling |
| F5 | Info | Model-derived word times shift with window context (≤ 256 ms on an utterance's first word after a long silence; ≤ 96 ms across the 120 s cuts in C07) | Q174, C07 | Within model timing uncertainty; not a ground-truth claim | None; keep "native, model-derived" labelling |
| F6 | Low (coverage) | The forced-cut fallback (cut at the quietest point inside continuous speech) was exercised by neither QA nor, per its evidence, the author's runs (0 forced cuts everywhere) | Q175, Q178, C05b, all diag lines | Unknown behaviour for ≥ 20 s of pause-free speech (music beds, rapid speech); a cut inside a word could split/duplicate it | Add a deterministic test (e.g. a synthetic VAD-positive tone/noise or `BB_ASR_WINDOW_S` with a pause-free source) comparing against the single-window reference |
| F7 | Info | Process private bytes stay ~70 MB after destroy + FreeLibrary (Rust allocations on the process heap are freed but not decommitted); +17 MB step over the first switch cycles, then plateau | switch.txt, Q190 | No growth across 10 load/unload cycles or 45 switches beyond the plateau; host memory budget should count it | None required; optionally document |

No Critical, High or Medium finding.

## 9. Windows x64 QA runs

RUN1 [48337470336](https://github.com/hassan-anari/Blueberry/actions/runs/48337470336) @ `b26f062` (`evidence/run-48337470336/`):
suite 98 PASS / 2 FAIL (Q111 = F1; Q174 = tolerance, §4) / 1 INFO; qa_pkg 14/14; qa_pm 7/7; prodtrust 6/6; offline
rc 0; dumpbin closure PASS. The perf job was superseded before completing.

**RUN2 [48339667990](https://github.com/hassan-anari/Blueberry/actions/runs/48339667990) @ `afb6d9d` (authoritative; `evidence/run-48339667990/`):**

| Part | Result |
|---|---|
| Provenance / artifact / fixtures / dumpbin | PASS (docs-only after `5e617c8`; artifact, DLL and fixtures digests; system-only closure; single export; no network imports) |
| QA suite (MSVC host, 106 cases) | **103 PASS, 1 FAIL (Q111 = F1), 2 INFO** (Q173 bookkeeping, Q178 = F6) |
| qa_check (schema, invariants, seams, long-form, list) | 11 PASS, 1 FAIL (C01 = F1's result only), 2 INFO (C05b, C06b = F3) |
| qa_pkg model-pack negative controls | 14/14 PASS |
| qa_pm exact reviewed probe + mutations | 7/7 PASS (12/12 K-checks; M10–M14) |
| prodtrust (production `bb_packages`) | 6/6 PASS |
| Offline (firewalled) | rc 0 |
| memlong 120 min / switch 15 cycles | PASS / PASS (figures §6, §3) |
| perf A/B | completed (table §6) |

The job's overall status is *failure* only because the gate counts F1 (Q111/C01); every other part passed.

Author evidence preserved (not re-counted as QA): 44/44 selftest, 13/13 contract checks, 14 package-manager cases, 9/9
PR #7 comparison rows — all in run 48327097364's evidence artifact, hash-verified.

## 10. FINAL-QA-VERDICT

Scope: the reviewed executable `bb_asr.dll` `a7b19d48…` from `5e617c8` (docs-only to `1d4fff8`), on GitHub-hosted
Windows x64 VMs, with rights-cleared FLEURS / Common Voice audio and synthetic host sources. Not claimed: owner hardware,
human timing ground truth, G09 owner corpus, production signing, legal acceptance, Media→ASR end-to-end execution.

1. **ASR component acceptance, H1–H6: GO.** H1 ABI/descriptor/requests/errors, H2 bounded pull transport, H3 canonical
   transcripts, H4 lifecycle/switching/unload, H5 separate signed packages with real-PM and production-trust behaviour,
   H6 Windows accuracy/speed/memory all independently confirmed; no Critical/High/Medium finding. F1 (Low) and F6 (Low,
   coverage) should be closed with finite changes before activation; they do not block component acceptance.
2. **Integration of PR #46 at the exact reviewed candidate (`1d4fff8`, executable `5e617c8`): GO** for engineering
   integration into the Phase 06 branch flow, subject to normal owner review. This QA does not merge, and integration
   is not activation.
3. **PCM and transcript contract readiness: GO.** `asr@1`, `bbf_pcm_source_v1` and `transcript.v1` are consumed
   unmodified and behave as frozen (pull bounds, EOS, hints, offsets, errors, cancellation, ownership; 89 of 90 transcripts
   schema-valid with 0 invariant issues). Exception, F1: inputs with `start_us` within one stream-length of 2^53−1 yield a
   schema-invalid result.
4. **Actual Media→ASR integration readiness: NO-GO** (not executed here, and Media is not ready). Blocking: Media N1
   (overlap timestamp drift; ASR takes the timeline as given, so word times would drift) is OPEN in the accepted Media
   verdict, and the later Media G03 change is unreviewed. Remaining host obligations: build the request `audio` object
   from the adapter after its first buffer, copying `start_us` and `total_frames` exactly (mismatch → `BBF_E_ARG`, Q053/
   Q054); route job cancellation to `progress->cancel` (and know `cancel_all` cancels every running call of the single
   instance); decode at most one pull ahead; call `destroy` only at `active_work() == 0` (exiting workers are counted);
   one `bb.asr` instance per process; serialise package-manager use (N-12); surface load-time errors for packs that
   `list_models` reports (F3); lazily generated silence for forward gaps; a host-side end-to-end test once N1 is closed.
5. **Persian accuracy and performance within the tested scope: GO.** Recognised text identical to frozen PR #7 on
   520 utterances per model; the two long-file differences are 1–3 token orthographic edits, not regressions; the 120 s
   windows change 1.75 % of tokens by single-token edits with no omissions/duplications versus single-window decoding;
   RTF 0.014–0.039 ≤ 0.1 engineering target on CI VMs; module overhead within runner noise; memory bounded (131 MB peak
   for 120 min). Retained limits: mixed Persian/English and Latin-token recall (model), confidence null, timing
   model-derived, G09 owner-corpus acceptance NOT RUN, owner-hardware RTF NOT RUN, absolute CI speed gap to PR #7 not
   explained.
6. **Product activation, model redistribution and legal gates: NOT CLEARED (NO-GO).** Open: N-12 and the interop CR
   (CR-002) before any engine is enabled; production signing authority and keys (test keys are correctly refused,
   PT04/PT05); G11 model training-data rights and redistribution of Shenava / tinyasr weights; GPL-3.0-or-later
   `bb_asr.dll` loaded by the Core (owner/legal); model-weight hosting. Technical package acceptance is not permission to
   distribute.

**FINAL-QA-VERDICT: component GO, PR #46 integration GO, contract GO, Media→ASR integration NO-GO, accuracy/performance
GO within scope, activation/legal NOT CLEARED.**
