# PH06-J-QA01 — Independent QA review of PR #52 (J-SEMANTIC, Persian subtitle semantic intelligence)

Status: **FINAL-QA-VERDICT recorded (§8).** Criteria below were declared at checkpoint 1 (`3b73742`) before the first QA run and were not changed.
Candidate: tested executable `1829bfacc33fffc56edf6b7554a3b63274d94fb2`, final HEAD `d9f8dad97e91cd686bf1f62eb528efbb522d9213`,
author run 48366354570. QA branch `phase06/qa-semantic`, Draft QA PR #58 → `phase06/semantic`.

Evidence classes: **QA-WIN** = QA workflow on a Windows runner against the reviewed artifact binaries (exact executable) or
the MSVC-built QA host over the unchanged component source; **QA-LINUX** = QA workflow Linux job; **LOCAL** = QA sandbox
(Linux aarch64, zig cc), exploratory only and never acceptance; **AUTHOR** = the author's run/evidence; **NOT RUN**.

## Inputs read
F07 (`docs/freeze/ARCHITECTURE_FREEZE.md`: Rules default; optional ShenavaSanj plugin; Tract INT8 provisional; compare ORT
only in implementation; confidence, semantics, manual override and timing separate). TB-016 (`docs/freeze/TECHNICAL_BACKLOG.md`:
same ONNX/corpus/threads vs ORT INT8; output parity, cold/warm, footprint/WS/unload; choose only material benefit; Rules
remains default). PR #8 feasibility evidence as carried in `engines/semantic/eval/pr8_win_*.jsonl`, `fp32_reference.jsonl`
and `model/PIN.txt`. J-SEMANTIC: HANDOFF.md, SEMANTIC_ENGINE.md, INTERFACE_PROPOSAL.md, RUNTIME_COMPARISON.md,
TEST_EVIDENCE.md, DEPENDENCY_LICENSE_INVENTORY.md.

## Method
- **Exact executable.** `bbsem.exe`, `bb_sem_shenavasanj.dll`, `bbss_fake.dll`, `bbsem_tests.exe`, `sem_pkg_probe.exe` from
  artifact 16318469007 and `bbss_ort.dll` from 16318157991 are downloaded, checked against the API digest, the run id/head
  SHA and the hashes published in TEST_EVIDENCE.md, and executed unmodified. Nothing is rebuilt from the author's workflow.
- **Second compiler.** A QA host (`host/qa_sem_host.c`, written from `include/bbsem.h` and the documents, not from
  `bbsem_tests.c`) is compiled with MSVC over the unchanged `engines/semantic/src` of `1829bfac` for API-level checks the
  CLI cannot reach and for decision-level INT8 outputs.
- **Independent references.** The pinned ONNX conversion is reproduced in the QA run (frozen hashes must match). Tokenizer
  ids come from the pinned upstream `tokenizer.json` (HF `tokenizers`); FP32 word scores come from an independent Python
  implementation of the documented window plan and first-sub-word alignment (`tools/qa_fp32_ref.py`), including
  multi-window texts never covered by a non-native reference before.
- **Independent cases.** 170 QA-authored cases (`tools/qa_tok_cases.py`): Persian/Arabic normalisation, ZWNJ/ZWJ and other
  format/space characters, mixed Persian/Latin (incl. Latin Extended, Cyrillic, Greek, CJK), numerals, punctuation, unknown
  tokens/emoji/over-long words, zero-token words and 22 multi-window boundary cases.

## Pre-declared acceptance criteria (fixed at checkpoint 1, BEFORE any QA run; not changed after results)

### QA1 — component correctness
Every check in `qa1_suite.json` (A projection, B binding, C latest-wins, D determinism, E fallback/provenance, F overrides,
G malformed input, H ASR confidence, L lifecycle) and `qa1_cli.json` (X1–X9 on the reviewed `bbsem.exe`) must PASS.
Contract fixtures: every `contracts/v1/fixtures/native/transcript-*.json` marked invalid in `index.json` must be refused.
A word text containing U+0000 must be refused or preserved byte-exact. Projection digests must be injective over
schema-valid projections.

### QA2 — tokenizer, alignment and semantic review
- Tokenizer: native ids and word map identical to the pinned upstream tokenizer for every QA case in categories *norm, zw,
  num, punct, zero, win* (Persian-first scope). Categories *mix* and *unk* are measured and classified, not gating for
  Persian-only use, but every mismatch is a finding for mixed Persian/Latin content.
- FP32 alignment: reviewed `bbsem.exe` FP32 word scores vs the independent windowed reference ≤ 1e-4 for every word of
  every case whose tokenisation is identical, with 0 null-alignment and 0 word-list mismatches (all 322 cases, ORT; QA
  cases, Tract).
- Semantic recommendation quality: reviewed qualitatively on QA cases and with the machine-assisted metrics; no human
  acceptance is claimed from machine-generated references.

### QA3 — INT8 parity (decision level). Product acceptance of INT8 requires ALL of:
- **QA3-C1 same-machine determinism:** two runs of each runtime (same threads) bit-identical scores and identical
  decisions; thread count 1 vs 4 recorded (gating only if a decision changes).
- **QA3-C2 INT8 vs FP32 (same machine, each runtime):** highlight decision agreement ≥ 99.0 % of words; strict top-1 word
  identical in ≥ 97 % of cases; mean per-case Spearman ≥ 0.98; null-alignment mismatches = 0.
- **QA3-C3 Tract INT8 vs ORT INT8 (same machine):** highlight agreement ≥ 99.0 %; strict top-1 identical in ≥ 97 %;
  null-alignment mismatches = 0.
- **QA3-C4 cross-machine (QA runner vs author runner 48366354570, and vs PR #8 Windows):** informational; reported as
  max |d|, strict top-1 changes and 0.62-threshold crossings, and judged against the C2 envelope.
- The existing 0.05 score tolerance is assessed against these decision-level numbers; it is not changed by QA.

### QA4 — runtime selection
"Material advantage" confirmed when, on the QA runner, ORT INT8 warm p50 is ≥ 10× faster than Tract INT8 at 4 threads for
both the 8-word and 220-word inputs, peak working set is not higher by more than 10 %, and QA3-C3 holds.

### QA5 — lifecycle and memory
Lifecycle: `bbsem lifecycle` passes for both runtimes on the QA runner; QA host L1–L10 pass. Bounded memory experiment:
100 load/analyse/unload cycles per runtime with the reviewed `bbsem.exe`; second half = cycles 51–100; slope = least-
squares private-bytes slope over the second half. **STABLE RETENTION** if slope < 32 KiB/cycle AND P(100) − P(50) < 1 MiB;
**CONTINUING ACCUMULATION** if slope ≥ 32 KiB/cycle AND P(100) − P(50) ≥ 1 MiB; otherwise INCONCLUSIVE. One run only.

### QA6 — package and trust boundary
Real package manager P01–P09 pass; production `bb_packages` refuses the test key (BBF_E_FORBIDDEN) and the test-signed
package (BBF_E_UNTRUSTED); tampered model files (flipped byte, truncation, missing vocab, altered identity, wrong variant)
refused with the documented class while AUTO falls back to Rules; reviewed binaries have system-only dependencies and no
network imports; Rules/Tract/ORT run offline from a clean folder. Runtime-plugin loading is assessed against "verified
package identity": an unverified DLL that the reviewed host loads and labels as the ShenavaSanj provider is a trust-
boundary finding for activation (not for engineering use).


## QA runs
| Run | QA head | Windows CPU | Role |
|---|---|---|---|
| [48387783551](https://github.com/hassan-anari/Blueberry/actions/runs/48387783551) | `a99217a` | AMD EPYC 9V74 (4 logical) | RUN1, evidence `evidence/run-48387783551/` |
| [48392117399](https://github.com/hassan-anari/Blueberry/actions/runs/48392117399) | `2e7af77` | AMD EPYC 9V45 (4 logical) | RUN2 confirmation (adds numpy for the machine-assisted metrics; no criterion changed), evidence `evidence/run-48392117399/` |

Both runs: job conclusion "failure" is caused only by the final evidence-hashing step (QA workflow defect, F14); every QA step ran
and the evidence artifact uploaded (qa-sem-evidence-win64: 16329915465, 16330507103). Author run for comparison: EPYC 7763.

## §0 Provenance — PASS
Run 48366354570: push, success, attempt 1, head `1829bfac`, workflow `phase06-semantic.yml`. All four artifacts: API digest =
local zip SHA-256 = the brief's ids/digests, `workflow_run.id` 48366354570, head `1829bfac`, not expired. Inner zips equal
TEST_EVIDENCE.md (engineering `e16df009…`, evidence `2b99f2a6…`); `bbsem.exe` `1963cf60…`, `bb_sem_shenavasanj.dll` `c2f6530d…`,
`bbsem_tests.exe` `f8d5c653…`, `bbss_fake.dll` `0176bd78…`, `sem_pkg_probe.exe` `d97b7e2a…` equal the published hashes. No model
weights in any reviewed artifact. Git: `1829bfac..d9f8dad` touches only `docs/development/phase06/agents/J-SEMANTIC/`; the QA branch
touches only QA paths; `engines/semantic`, the author workflow and `contracts/` are identical to `1829bfac`. QA-LINUX reproduced the
frozen FP32 `189cd1a5…f6c2` and INT8 `ae0fce4f…4168` ONNX hashes from the pinned upstream snapshot in both runs.

## §1 QA1 — component correctness
QA host suite (MSVC, fake provider): **38 PASS / 3 FAIL** (both runs). Reviewed `bbsem.exe` CLI: **17 PASS / 2 FAIL**. Reviewed
`bbsem_tests.exe` re-run on QA runners: 19/19. Production-pin QA build refuses the fixture model (E_INCOMPATIBLE).
- PASS: immutable projection (caller buffers mutated after creation; ZWNJ/emoji bytes; timestamps near 2^53; result keeps its input
  alive), stable ids 1:1 in Rules/AUTO/MODEL, revision binding (transcript id, host digest pass-through/null, host revision,
  projection digest, generation), latest-wins (older generation, digest mismatch, 12-thread race: exactly 1 accepted / 11 E_STALE),
  Rules determinism (201 analyses, 3 processes byte-identical; unchanged with a model loaded, no lease), provider fallback and
  provenance (MODEL→E_UNAVAILABLE/E_INFERENCE without partial result; AUTO→rules with reason; 8 load-failure classes), overrides
  (survive re-analysis and provider changes, orphan counted, 7 invalid forms rejected), malformed input (19 word encodings,
  11 documents, 200 000-deep nesting, NULL arguments), ASR confidence (output byte-identical for 0.123457 / 0.987654 / null;
  never echoed; flag present; projection excludes it), no visual fields.
- FAIL → findings F5 (contract-invalid `transcript-unknown-segment.json` accepted), F6 (U+0000 truncation), F7 (projection
  digest collision), F8 (highlight with source "unavailable").

## §2 QA2 — semantic and tokenizer correctness
- **Tokenizer (reviewed `bbsem.exe tokenize` vs pinned upstream tokenizer, 170 QA cases): 149/170 identical.** Per category: norm
  23/25, zw 17/22, num 12/12, punct 29/30, zero 8/10, win 22/22, mix 19/28, unk 19/21. Gating categories fail (F1). One unk
  mismatch (`ab\u0000cd`) is a CLI/JSON artefact of F6, not tokenizer logic.
- **Alignment (reviewed `bbsem.exe` FP32 vs independent windowed reference): PASS.** ORT FP32, 300 cases / 4 369 words with
  identical tokenisation incl. 22 QA multi-window boundary cases + J4: max |Δ| 5e-6, 0 null mismatches, 0 word-list changes,
  0 strict top-1 changes. Tract FP32 on QA cases: 149 cases / 2 817 words, max 5e-6. The independent window planner agreed
  with the native planner on 3 000 random plans (LOCAL). On the 21 mismatched-tokenisation cases scores differ by up to 0.845,
  with 2 null mismatches and 3 top-1 changes.
- **Semantic recommendations (machine-assisted, not human):** P@K vs AI-authored references Rules 0.601, Tract INT8 0.753,
  ORT INT8 0.746, PyTorch FP32 0.741 (QA runner). Qualitative review of QA cases: prices/percent/numerals, product names and
  negation-bearing predicates are emphasised as expected; Arabic-letter variants change scores (كتاب 0.94 vs کتاب 0.87, same as
  upstream); unknown tokens can dominate (😀 scored 0.97 and highlighted) — F11. **No human acceptance is claimed.**

## §3 QA3 — INT8 parity decision (decision level; RUN1 and RUN2 bit-identical)
| Pair (same machine unless noted) | max \|Δ\| | strict top-1 changes | top-1 beyond 0.05 rule | Spearman mean | highlight agreement | cases with a decision change |
|---|---|---|---|---|---|---|
| Tract INT8 run a vs b; 4 vs 1 thread | 0 | 0 | 0 | 1.0 | 100 % | 0 |
| ORT INT8 run a vs b; 4 vs 1 thread | 0 | 0 | 0 | 1.0 | 100 % | 0 |
| FP32 → Tract INT8 (321 cases) | 0.0716 | 11 (3.4 %) | 0 | 0.9908 | **99.23 %** | 16 |
| FP32 → ORT INT8 | 0.0716 | 14 (4.4 %) | 0 | 0.9937 | **98.63 %** | 25 |
| Tract INT8 → ORT INT8 | 0.0268 | 12 (3.7 %) | 0 | 0.9914 | **98.40 %** | 30 |
| Author EPYC 7763 → QA (Tract, 115) | 0.0303 | 0 | 0 | 0.9964 | (8 threshold crossings) | — |
| Author EPYC 7763 → QA (ORT, 115) | 0.0307 | 5 | 0 | 0.9957 | (8 threshold crossings) | — |
| PR #8 Windows Tract → QA (115) | 0.0303 | 0 | 0 | 0.9964 | (8 threshold crossings) | — |
| QA EPYC 9V74 → QA EPYC 9V45 (all variants) | 0 | 0 | 0 | 1.0 | 100 % | 0 |

- QA3-C1 determinism: **PASS**. QA3-C2: Tract **FAIL** (top-1 96.6 % < 97 %); ORT **FAIL** (highlight 98.63 % < 99 %, top-1
  95.6 %). QA3-C3: **FAIL** (98.40 %, 96.3 %). Null alignment 0 everywhere.
- Character of the failures: every highlight flip pairs a word turned on with one turned off in the same case, and each swapped pair
  is within 0.02 in the reference (16/16, 30/30, 35/35 swaps); only 1–2 highlight-count changes come from 0.62-threshold
  crossings. Every strict top-1 change is a near-tie (reference gap ≤ 0.006). INT8 noise re-orders near-equal candidates; it
  does not invert clear decisions.
- **Reclassification judgement:** making the cross-machine *exact-score* (0.0005) comparison informational is **justified**: INT8
  outputs are bit-identical between QA's EPYC 9V74 and 9V45 runners and differ from the author's EPYC 7763 by ≤ 0.031 — ISA-
  dependent kernels, not a pipeline fault. But the gates that remain do **not** establish INT8 product acceptance: the 0.05
  per-word tolerance admits shifts larger than the near-tie gaps that decide highlights, and `ci/compare_scores.py` counts a top-
  word change only when the reference gap exceeds the tolerance, so "0 top-word changes" in TEST_EVIDENCE.md hides 11–14 strict
  changes on this corpus (F2). FP32 identity proves the pipeline, not INT8 decision stability. QA does not loosen its criteria; a
  tie-aware criterion (e.g. decisions compared only where the FP32 gap exceeds a margin) is an owner decision.

## §4 QA4 — runtime selection (reviewed `bbsem.exe bench`, 4 threads, 5 warm runs)
| Runner | Tract 8 w p50 | ORT 8 w p50 | ratio | Tract 220 w p50 | ORT 220 w p50 | ratio | peak WS Tract / ORT | load Tract / ORT |
|---|---|---|---|---|---|---|---|---|
| Author EPYC 7763 | 729 ms | 9.1 ms | 80× | 16 893 ms | 235 ms | 72× | 327 / 269 MiB | 2 142 / 1 211 ms |
| QA EPYC 9V74 | 60.1 ms | 6.06 ms | 9.9× | 1 721 ms | 128 ms | 13.5× | 327 / 269 MiB | 1 749 / 1 004 ms |
| QA EPYC 9V45 | 45.7 ms | 4.92 ms | 9.3× | 1 290 ms | 78.8 ms | 16.4× | 327 / 269 MiB | 1 479 / 855 ms |

ORT is consistently faster, lighter (−18 % peak WS) and loads faster, but **Tract latency is ~10× CPU-dependent** (F9): the TB-016
72–80× figure is specific to the EPYC 7763. The pre-declared ≥ 10× criterion holds for 220 words and is narrowly missed for the
8-word caption on both QA runners (9.9×, 9.3×); QA3-C3 output comparability fails at decision level (near-tie swaps). Footprint:
Tract 18.4 MB; ORT 20.6 MB, Microsoft-signed `onnxruntime.dll` but it depends on `msvcp140.dll`, `msvcp140_1.dll`,
`vcruntime140.dll`, `vcruntime140_1.dll` (VC++ runtime, not a system DLL) — F15. Offline clean run passed because the runner has the
VC++ runtime installed.

## §5 QA5 — lifecycle and memory
Lifecycle: reviewed `bbsem lifecycle` PASS for Tract and ORT on both runners (cancel latency 0.2–0.9 ms, 2 of 4 admitted,
unload refused with active work and owned results, OK after release). QA host L1–L10 PASS (cancel at 5/40/120/400 ms after
admission, worst 15.8 ms on Windows (fake provider, Sleep-granular); limit 3 of 10 with an independent monitor; slot-owned results hold the lease; cancel_and_unload OK /
E_TIMEOUT with an owned result; UI-thread refusal; 300-analysis cancel stress with counters back to zero).

100-cycle experiment (reviewed `bbsem cycles`, criteria from checkpoint 1):
| Runtime | Run | P(1) | P(50) | P(100) | 2nd-half slope | P(100)−P(50) | Classification |
|---|---|---|---|---|---|---|---|
| Tract | RUN1 | 4.7 MiB | 84.7 | 100.5 | 400 KiB/cycle | 15.7 MiB | **CONTINUING ACCUMULATION** |
| Tract | RUN2 | 4.6 | 82.9 | 97.6 | 514 KiB/cycle | 14.7 MiB | **CONTINUING ACCUMULATION** |
| ORT | RUN1 | 3.6 | 72.5 | 72.8 | −69 KiB/cycle | 0.3 MiB | **STABLE RETENTION** |
| ORT | RUN2 | 3.4 | 75.7 | 75.1 | 288 KiB/cycle | −0.5 MiB | INCONCLUSIVE (formula) |

Observation (not a criterion): private bytes are bimodal — a ~55–70 MiB block is sometimes retained after unload. Excluding it,
Tract's lower series still rises linearly (4.7 → 43.7 MiB over 100 cycles, ≈ 0.4 MiB/cycle, both runners) while ORT's stays flat
(≈ 6–8 MiB). Unload behaviour was correct every cycle. Conclusion: Tract load/unload accumulates (F3); ORT shows retention, not
growth. A heap trace is the next diagnostic; QA did not repeat the experiment further.

## §6 QA6 — package and trust boundary
- Exact pins and data package: **PASS.** Reviewed `sem_pkg_probe.exe` with the real package manager (test-trust build) P01–P09
  PASS on both runners (untrusted refused, test key accepted, offline import, verify, idempotent, tampered archive/manifest
  refused, removal). Production `bb_packages` (QA `qa_sem_prodtrust`): test key insertion BBF_E_FORBIDDEN, import BBF_E_UNTRUSTED,
  nothing active (6/6). Reviewed `bbsem.exe` on PM-installed copies: flipped byte, truncation, wrong-variant file → E_CORRUPT (15);
  vocab missing → E_MISSING (13); altered revision → E_INCOMPATIBLE (14); AUTO falls back to Rules in every case. After PM removal
  AUTO = rules.
- Static: reviewed `bbsem.exe`, Tract and ORT plugins import only system DLLs and no network API; none is Authenticode-signed.
  `sem_pkg_probe.exe` imports `winhttp.dll`/`bcrypt.dll` (package-manager library, test tool — informational; QA's static step
  counts it as its only flagged binary). Offline (outbound firewall block, PATH = Windows only): Rules, Tract and ORT PASS.
- **Runtime-plugin trust boundary: FAIL for activation (F4).** The reviewed `bbsem.exe` loaded a QA impostor DLL with the pinned
  model; the impostor's code ran in the host process at load, and the result was labelled provider `shenavasanj`, revision
  `c1f2c77…`, ONNX `ae0fce4f…`, importance 0.99 — only the self-reported runtime string differed. Model data is verified; the
  executable that produces the scores is not. Consistent with D4 being open; it must be closed before any activation.
- No model weights were committed, uploaded or published by QA (cache entry only; evidence upload refuses weights).

## §7 Findings
| # | Severity | Finding | Evidence |
|---|---|---|---|
| F1 | Medium | Native tokenizer diverges from the upstream tokenizer on 21/170 QA cases: Arabic signs U+0610–061A, U+08F0 not stripped; U+202F/U+2009/U+2060/U+2061/U+2028/U+06DD not treated as space/control; U+30FB not split; VS16/U+0610-only words get [UNK] instead of no token; Latin Extended (Škoda, Erdoğan, İstanbul, Łódź, Æ), Cyrillic/Greek uppercase not lowercased; CJK not split. Up to 0.845 score change, 3 top-1 changes. Model path only. | qa2_tok_diff.json, qa2_fp32_*.json |
| F2 | Medium | INT8 decisions vs FP32 and across runtimes miss QA's declared criteria (highlight 98.4–99.2 %, strict top-1 95.6–96.6 %); all are near-tie swaps. Author's "0 top-word changes" uses a tolerance-gated metric. | qa3_int8.json |
| F3 | Medium | Tract plugin load/unload: continuing private-memory accumulation ≈ 0.4–0.5 MiB/cycle over 100 cycles on two runners. | qa5_cycles.json |
| F4 | High (activation blocker; engineering OK) | Unverified runtime plugin is loaded and executed; its scores carry full ShenavaSanj provenance. | qa6_impostor.txt |
| F5 | Low | Contract-invalid `transcript-unknown-segment.json` accepted (word segment not checked against `segments`, which drive boundaries). | qa1_cli.json X3 |
| F6 | Low | U+0000 inside word text silently truncates the projected text; digest covers the truncated text. | qa1_suite A6, qa1_cli X7 |
| F7 | Low | Projection digest not injective: schema-valid word text with LF/TAB collides with a different projection. | qa1_suite A5 |
| F8 | Low | Emphasis override on a zero-token word yields automatic highlight 1 with highlight_source "unavailable". | qa1_suite F3 |
| F9 | Info | Tract INT8 latency varies ~10× by CPU (16.9 s vs 1.3–1.7 s for 220 words); TB-016 ratio is hardware-specific. | qa4/*.json |
| F10 | Info | Model files are hashed, then reopened by path for the runtime (verify-then-reopen window). | source review |
| F11 | Info | Unknown tokens (emoji → [UNK]) can receive top scores and highlights; Arabic-letter variants shift scores. | qa3 decide outputs |
| F12 | Info | `bbsem cycles`/`bench` do not check per-call status (cycles always exits 0); CLI word split is U+0020 only while the header says text.split(). | source review |
| F13 | Info | Per-word `confidence` (uncalibrated recommendation margin) shares its name with ASR confidence; mitigated by the explicit flag; ASR value never carried (verified). | qa1 H1/H2, X2 |
| F14 | Info (QA) | QA workflow's final evidence-hashing step exits 1; every QA step ran and evidence uploaded. | run logs |
| F15 | Medium (ORT adoption) | `onnxruntime.dll` requires the VC++ runtime (msvcp140/vcruntime140); dependency closure for a clean user machine is not satisfied by the plugin alone. | qa6_static.txt |

## §8 FINAL-QA-VERDICT
1. **Rules provider — GO.** Deterministic, offline, no model/runtime, independent of ASR confidence and timing for scores; remains the default.
2. **Transcript and semantic recommendation correctness — CONDITIONAL GO.** Projection, ids/timestamps, revision/generation binding, latest-wins, fallback, overrides and error handling pass; fix F5–F8 (Low) before integration. Semantic quality is machine-assisted only.
3. **Tokenizer and word alignment — Alignment GO; Tokenizer NO-GO for the claimed upstream parity (F1).** Window plan and first-sub-word alignment match an independent implementation to 5e-6 incl. multi-window; tokenizer parity holds for plain Persian + ASCII only.
4. **INT8 parity criteria — reclassification JUSTIFIED for cross-machine exact scores; INT8 product acceptance NOT MET.** Same-machine determinism PASS; decision-level criteria fail on near-tie swaps (F2). The 0.05 tolerance and tolerance-gated top-word check are insufficient as acceptance gates; FP32 identity is not INT8 acceptance.
5. **Tract suitability — NOT RECOMMENDED as the product runtime.** CPU-dependent latency (17 s per 220 words on EPYC 7763) and load/unload accumulation (F3); acceptable as an engineering reference.
6. **ORT suitability — RECOMMENDED for the optional ShenavaSanj path, scoped:** ONNX Runtime 1.32.0 CPU EP, INT8, Windows x64, Rules default. Materially faster (9–16× on QA CPUs, 72–80× on EPYC 7763), lower peak WS, stable memory, equal lifecycle. Limitations: QA4's 10× criterion narrowly missed for 8-word captions; INT8 decision parity as in item 4; prebuilt third-party DLL needs the executable trust contract (D4); VC++ runtime dependency (F15); owner-hardware measurement NOT RUN. Implementation not switched.
7. **Lifecycle and memory — Lifecycle GO; memory: Tract continuing accumulation (NO-GO for long sessions), ORT stable retention (bimodal ~70 MiB block).**
8. **Model package and runtime trust boundary — Model data package GO (exact pins, real PM, production refuses test trust, tamper refused, offline); runtime trust boundary NO-GO for activation (F4, D4 open).**
9. **Component integration readiness — Rules-only integration: CONDITIONAL GO after F5–F8. Model-enabled integration: NOT READY** (F1–F4, F15, D2/D4 open).
10. **Human semantic quality, physical hardware and legal acceptance — NOT RUN / NOT CLEARED.** No human labels, no owner-machine run, model redistribution (G11) and runtime trust (D4) open.

Rules stays default. `semantic@1`, final runtime adoption, the shared runtime trust contract and production activation remain separate owner decisions. QA made no implementation, contract, signing, provider, weight-upload, force-push or merge action.
