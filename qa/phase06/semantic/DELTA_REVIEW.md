# PH06-J-QA02 — Independent targeted delta acceptance of PH06-J02 (PR #52)

Status: **FINAL-TARGETED-DELTA-VERDICT recorded (§7).** Delta criteria were declared at checkpoint 1 (`3f2348a`) before
any delta run and were not changed. The original PH06-J-QA01 review (`REVIEW.md`), its pre-declared criteria, evidence
(`evidence/run-48387783551/`, `evidence/run-48392117399/`) and verdict are preserved unchanged (verified by the delta
workflow: `PASS original QA01 REVIEW.md and evidence unchanged`). This is a finite targeted delta review, not a new audit.

Evidence classes: **QA-WIN** = QA delta workflow, Windows runner, exact reviewed binaries (or MSVC QA hosts over the
unchanged tested source); **QA-LINUX** = QA delta workflow, Linux job; **LOCAL** = QA sandbox recompute/pre-check
(linux-aarch64), never acceptance; **AUTHOR / AV** = author CI / author validation (exact QA01 harness copy, author-run).

## Frozen identities (all verified)
| Item | Value | Verification |
|---|---|---|
| QA branch / PR | `phase06/qa-semantic`, Draft PR #58; start `0bdc47f2865ba711a5fb88341fd66dc79faba551` | ancestor of QA head (QA-LINUX) |
| PR #52 final HEAD | `a308d23280da34f19832b5e59d6e05ee5436e742` | = remote branch head at the delta run |
| Tested executable source | `48c124848abda6294d32488b5167b6a32c6bb071` | ancestor of final head; `48c12484..a308d23` touches only J-SEMANTIC docs, `engines/semantic/author-validation/**`, `phase06-semantic-validation.yml`; component/CLI/plugins/tests/packaging/ci/author workflow/contracts identical |
| Author CI | 48404589903 `phase06-semantic`, workflow_dispatch, attempt 1, SUCCESS, head `48c12484` | API |
| Pre-final author CI | 48401796758, push, SUCCESS, head `8bfdeaa58c2bbc36b2c1b0bfad03f2ff1af2ce55` | API |
| Author validation | 48408147967 `phase06-semantic-validation`, push, SUCCESS, head `41b6adfde1574cebd5a021c1f3e52c8d05720676` | API |
| Engineering artifact 16334468619 | `sha256:f7919cded3828642376cfd2611e40c815a5052d643de6b7703aa3c132b299c37`; inner `01ff7d4cd22d58fc06c971914f7702b31a4185ae5a1c5ad55cff060e104840c1` | API digest = downloaded ZIP; `workflow_run` 48404589903 / `48c12484` |
| Runtime bundle 16335792215 | `sha256:9cd7c3d52b2d70e10034c6631aed9aa116e7792804de1efa0b3a1c96f2868869`; engineering ZIP `ffce6fc515b17c251bdcfda4f907c27a5353cd85a761776a62ca22f839e7cdd7`; manifest `db34e6535da41b157fb5984e594761bd410fac7c5dd7e7aff8fed834dc48d3e9` (`source_sha` = tested source) | every bundle file = manifest size+SHA-256, no undeclared file |
| Evidence artifact 16335167901 | `sha256:8ad79e8af84601238b7de15e2fe2538fb78efa2f3f0207d34dacb21a1279a25a`; inner `7e9e65e5f4468e405b35457be9806961a824abba71c0a11050e5e5270e3a47b8` | same |
| Reference artifact 16335031626 | `sha256:20d07f0f68238daccfe528462f7b6ce71984fa929ddbe6963ef4bd75e4ee23dc` | same |
| AV evidence 16336623652 / refs 16337875013 | `sha256:1af8968267b83a606f18a42afc1c061ceb43d301cdb89c6ebcf18dbefda35dc2` / `sha256:675903cfe89ce3ff1ca706d4c4d681c316c5ea5e5046c34c61cdb8a82d9c4059` | API digest = download (LOCAL + QA-WIN) |
| Reviewed binaries | `bbsem.exe` `314e3069495770846bc0b15544cd7cdbebe38e7d5a54c59ff8d5f937b465f2d6`; `bbsem_gate_probe.exe` `2ea20e9677f4dc59d9045b46769f3df7f3e3ee54bf4a35d3d6bf7e4bea87782a`; `bbsem_tests.exe` `0db34308dbac486f30a55ae9e5fb5376d1e4462156a3e3fb3e7b04df96af12bb`; `bbss_ort.dll` `357c46bbe7c5fe46e9e17546731fd72d6538b67126910b7b676c05e1bc3a8d56`; `bbss_fake.dll` `ba640d5caea7c5978a8c05d1b62a85b60b858fa5cef2fbb32900be8e1515e0c5`; `bb_sem_shenavasanj.dll` `2f98cb1fb6edc783d8e45129c3f388057d5381a248ed181f6e4a8fec33ba88c0`; `sem_pkg_probe.exe` `c9f52db30fe9d05a79604feaf5a3666efe69d34dc3554406442b00a0a10a1109` | = TEST_EVIDENCE.md and artifact SHA256SUMS |
| ORT bundle closure | `onnxruntime.dll` `348c3d29d6995eee37e3451825eaddb7ea7400be3afda6ca2286b12bc775f042` (= official 1.32.0 zip `aaa1d04f…d127`); `vcruntime140.dll` `d5e4d9a3…9066`; `vcruntime140_1.dll` `1f2d41c4…093f`; `msvcp140.dll` `0f885b50…0aa9`; `msvcp140_1.dll` `bfad5aef…6c3d` | QA-WIN |
| Model | ShenavaSanj-v1.0 @ `c1f2c77…`; QA01's own reproduced conversion (cache `qa-sem-onnx-48392117399-1`): FP32 `189cd1a5…f6c2`, INT8 `ae0fce4f…4168`, vocab `8d960672…3a3c` | hash-verified on both QA jobs; no weights in any artifact |
| J01 comparison binary | run 48366354570, artifact 16318469007 `sha256:d07350a7…f0224`, `bbsem.exe` `1963cf60…fb0e` | QA-WIN |

The reviewed Windows binaries were **not rebuilt**. QA-built executables are QA hosts/plugins only.

## QA delta run
| Run | QA head | Jobs | Windows CPU | Evidence |
|---|---|---|---|---|
| [48418243871](https://github.com/hassan-anari/Blueberry/actions/runs/48418243871) | `0f3df0084c48cc09e8e1668cd344c0d80a5805f2` (tools/criteria pushed at `54cb4e8` / `3f2348a` before the run) | refs 148712098132, windows 148712661207 — SUCCESS | AMD EPYC 7763 (4 logical), Windows Server 2025 | `delta/evidence/run-48418243871/`; artifacts qa-sem-delta-evidence-win64 16339929749 `sha256:a9ad564ce769605abf61c934709c4eb82dd347d80698092019f712ed3d0bc1cc`, qa-sem-delta-refs 16341592689 `sha256:611399878fb4764c6f0b088c1410c75552e9c5b9c7ea1edc736674c71003cc28` |

One run only. No benchmark was repeated.

## §1 Q1 — Evidence and validation integrity
- **Provenance: PASS** (table above; `artifact_verification.txt`, `provenance_git.txt`).
- **Tested executable = reported source: PASS.** The final head adds no executable change; the bundle manifest names the
  tested source; `48c12484` component code equals `0e81008` (only the author-validation copy, docs and one contract-path
  file differ — see N1).
- **Author validation adaptations C1–C12: accepted; no original threshold weakened.** QA's tools used for every gate
  (`qa_int8.py`, `qa_cycles.py`, `qa_cmp.py`, `qa_tok_*`, `qa_cli_checks.py`, `qa_fp32_ref.py`, impostor, prodtrust,
  workflow) are byte-identical to the QA head (QA re-hashed them). C3 changes only synthetic transcript headers (diff
  reviewed); the two QA01 G2 negative documents C3 did not complete (direction `up`, `words` object) are still refused
  for the tested defect once complete (LOCAL `c3_residual_g2_check.txt`). C4 (ABI 4), C5/C6/C7/C9/C10 (new candidate
  shape), C8 (closure DLLs informational, Blueberry-binary rule unchanged), C11 (F14) and C12 (additions reported
  separately, never used to pass) are justified. All applicable QA01 cases are accounted for (QA1 41 suite + 19 CLI,
  QA2 170 + 321, QA3 incl. Tract C3, QA4, QA5 both runtimes, QA6 complete).
- **Documentation inaccuracies (N3):** the AV table quotes QA01 tokenizer as 145/170 (QA01: 149/170) and the QA4
  criterion as "ORT ≥ 5× faster, peak WS ≤ 110 %" (pre-declared: ≥ 10× for both inputs at 4 threads, peak WS ≤ 110 %,
  and QA3-C3). The reported J02 outcome is unaffected, but the misquote must not be reused as a threshold.
- **Infrastructure success ≠ model-quality acceptance.** 48404589903, 48401796758 and 48408147967 are SUCCESS because the
  pipelines completed and the author's budget gates (0.05 max |Δ|, tolerance-gated top word) passed; QA3-C2 fails inside
  those successful runs. A green run is not INT8 acceptance.
- LOCAL recompute from AV raw outputs with QA's tools reproduces 98.6271 % / 14 strict top-1 changes / 61 flips and the
  QA5 classifications exactly (`delta/evidence/local/`).

## §2 Q2 — Corrected findings
| Finding | Delta result | Evidence |
|---|---|---|
| **F1 tokenizer parity** | **CLOSED.** Reviewed `bbsem.exe tokenize` = pinned upstream (`tokenizers` 0.23.3, `tokenizer.json` `7ee3c3a8…`) on 170/170 QA01 cases (all 8 categories; QA01 upstream reference reproduced byte-identically), **21/21 original failures** (Arabic signs U+0610–061A/U+08F0, U+202F/2009/2060/2061/2028/06DD, U+30FB, VS16, Latin Extended/Cyrillic/Greek case, CJK, `ab\u0000cd`), **3 109/3 109 new delta cases** (all Arabic marks/letters/presentation forms, every Zs/Zl/Zp/Cc/Cf and Mn/Mc/Me BMP code point, case/accents, CJK/Kana/Hangul/Thai, emoji sequences, all Nd digits, all BMP P*/S*, 100/200-character limits, 2 000 random) and **every Unicode scalar value U+0001–U+10FFFF except surrogates and U+0020 (1 112 062 code points, alone and between Persian/Latin letters; 17 376/17 376)**. FP32 alignment on the original 21 + 497 delta cases: reviewed `bbsem.exe` ORT FP32 vs QA's independent windowed FP32 max \|Δ\| 5e-6, 0 null/top-1/word-list changes. | QA-WIN `f1_tokenizer.txt`, `f1_tok_diff_*.json`, `f1_fp32.txt` |
| **F5 segments** | **CLOSED.** All 4 contract transcript fixtures refused iff index-invalid (unknown segment → exit 12); unknown/duplicate/ill-formed/missing segments and each of 9 required header members refused; valid two-segment transcript keeps ids, segment ids, timing. | `delta_suite.txt` DF5-1…8, `f5_f6_cli.txt` |
| **F6 U+0000** | **CLOSED.** `\u0000` at word start/middle/end and in segment text refused E_SCHEMA (CLI exit 12, explicit message), never truncated; escaped backslash + literal `u0000` accepted byte-exact; backslash followed by a real `\u0000` refused; raw NUL refused; U+0001 preserved byte-exact. Refusal is document-wide (also in an ignored member; N6). | DF6-1…7, CLI F6 rows |
| **F7 digest** | **CLOSED.** Original QA01 A5 pair now distinct; 6 843 QA projections (exhaustive 1-/2-word texts over {a, :, 1, LF, TAB}, forged length prefixes, every field varied, 2 000 random Unicode) — component digest via `from_words` AND via transcript JSON = QA's own `bbsem-projection-v2` encoder on every projection, 0 collisions (6 824 distinct projections → 6 824 digests). Digests differ from J01 v1 by design (N5). | `f7_digest.txt/json`, DF7-1/2 |
| **F8 provenance** | **CLOSED.** QA01 F3 case now highlight sourced `override`; no-override, highlight-only and below-threshold variants consistent; invariant sweep over 170 cases × Rules/MODEL(fake)/AUTO × 3 override sets (1 530 results): 0 violations (value unavailable ⇔ source `unavailable`; automatic highlight follows final emphasis). | DF8-0…5 |
| **F12 accounting** | **CLOSED.** ORT bundle: `bench` exit 0, `cycles` 6/6 ok exit 0. QA failing plugin: `bench` exit 16; `cycles` always-failing 4/4 failed exit 1; every-second-failure 3/6 failed, per-cycle status recorded, exit 1. New Low N2: `bench` JSON leaves the plugin path unescaped (invalid JSON for Windows backslash paths). | `f12_accounting.txt`, `f12/` |
| **F14 evidence hashing** | **CLOSED** in the QA delta workflow: SHA256SUMS written outside `ev/`, 58/58 entries re-verified, step exit 0. The same code is applied to the QA01 workflow's evidence step (not re-run; QA01 evidence preserved). | `f14_sha256sums_verification.txt` |
| **F15 VC++ closure (engineering)** | **CLOSED for engineering use.** QA closure check: every import of every bundle DLL resolves to the bundle, API sets or non-VC System32 DLLs (0 unresolved, 0 delay-load); in-process module paths: all 6 runtime modules from the verified bundle, 0 elsewhere; bundle without `msvcp140.dll` → exit 13 E_MISSING although System32 has one (no fallback); System32 `vcruntime140.dll` 14.52 substituted → exit 15 E_CORRUPT; AUTO → rules. Authenticode Valid (Microsoft) for the 5 Microsoft DLLs, `bbss_ort.dll` NotSigned — recorded only, **not** an authorisation. Container/physical clean machine: author evidence only. Redistribution unapproved. | `f15_closure.txt/json` |
| **F10 model handoff** | **CLOSED for the ORT ABI 3 path.** Process Monitor 4.13 trace: the ORT process read the INT8 ONNX exactly once (163 044 341 B = 1.0×) in the host's verifying open, after 3 size-only opens, with 0 file mappings and no later open; provenance `verified-bytes-in-memory`. Positive control (Tract ABI 2): same verifying read plus a later open and 2 file mappings by the runtime (`path-reopen-after-verify`). Executable files are still loaded by path (D4 scope). | `f10_handoff.txt/json` |

## §3 Q3 — Rules-only acceptance (separate)
- Reviewed `bbsem.exe` alone in `C:\rulesonly` (no ORT, Tract, plugin or model; PATH = Windows only; outbound blocked):
  `rules`, `auto` and the default provider all run as `rules` (`activation: rules-default`, `model: null`, AUTO fallback
  "model not loaded"); 3 processes byte-identical. Static imports: system DLLs only, no network import.
- **J01 → J02 Rules regression: 320 cases / 4 442 words, 0 differences** in every recommendation field (importance,
  confidence, emphasis, highlight, break, flags, all sources, uncertain, approved) between the reviewed J01 and J02
  `bbsem.exe` (case `qa-unk-016` excluded: J02 refuses U+0000 by design).
- Overrides (emphasis+highlight+approval, highlight+break, orphan) preserved and sourced `override` under Rules and AUTO;
  transcript identity preserved (ids 1:1 in order, timing, segment ids, transcript id, host digest pass-through,
  projection digest v2 bound in the result); 50 analyses deterministic. Rules is the default path.
- Semantic stays component-private in the Subtitle V1 scope; no `semantic@1` capability exists or was added.

## §4 Q4 — Optional model quality (F2), criteria unchanged
| ORT INT8 vs FP32 (same machine, QA01 `qa_int8.py`, 321 cases) | Highlight agreement (gate ≥ 99.0 %) | Strict top-1 (gate ≥ 97 %) | Max \|Δ\| | Threshold crossings | Cases changed |
|---|---|---|---|---|---|
| AV runner, EPYC 9V74 (author-run, recomputed LOCAL) | 98.63 % (61/4 443) **FAIL** | 307/321 = 95.6 % **FAIL** | 0.0716 | 10 | 25 |
| **QA delta runner, EPYC 7763 (QA-WIN)** | **99.21 % (35 flips)** pass | **304/321 = 94.7 % FAIL** | 0.0770 | 13 | 16 |
| QA01 RUN1/RUN2 (EPYC 9V74/9V45) | 98.63 % FAIL | 95.6 % FAIL | 0.0716 | — | 25 |
Same-machine determinism PASS (a/b and 4 vs 1 thread bit-identical); null alignment 0; FP32 reference reproduced across
machines within 2e-7. INT8 vs INT8 across CPUs: max 0.041, 15 top-1 changes.
- **Verdict: QA3-C2 NOT MET.** Strict top-1 fails on every CPU measured; highlight agreement is CPU-dependent (passes on
  EPYC 7763, fails on 9V74/9V45), so no CPU-independent pass is demonstrated (N4).
- **Practical impact:** all highlight changes are near-tie swaps inside a phrase (QA run 17/17 pairs, FP32 emphasis gap
  max 0.019, median 0.0045; AV 30/30, max 0.013) plus 1 threshold crossing per run; strict top-1 changes have FP32 gaps
  ≤ 0.0125 (median 0.003). No clear decision is inverted, but a different word is highlighted in 16–25 of 321 captions
  (5–8 %), which is user-visible; whether those swaps are acceptable is a human Persian-quality judgement (not run).
- **Policies:** `decision_quantum` re-measured from AV outputs (98.67 % at 0.02, 98.63 % at 0.05) — ineffective, correctly
  rejected; it also changes 72–128 FP32 decisions. The tie band (author simulator reproduced LOCAL: 99.62 % at d = 0.02,
  128 of 4 443 FP32 decisions changed; simulator reproduces current decisions for 612/642 outputs) is a **new decision
  policy**, cannot change strict top-1, and is **not adopted** by QA. FP32 reference decisions were not changed.
- **Recommendation (later, bounded, owner-approved):** one comparison on ≥ 2 CPU families (EPYC 7763 + 9V74/9V45),
  same 321 cases, unchanged QA3-C2, one run per candidate: (a) ORT FP32 as the optional variant (record latency, peak
  memory, package size); (b) ≤ 2 alternative quantisations — per-channel weight INT8 and selective INT8 keeping the
  final encoder layers/head in FP32 (or QDQ static with a frozen calibration set) — each a new frozen model identity.
  Accept a candidate only if it passes on every CPU; otherwise keep FP32 or Rules-only. No training, no threshold change.

## §5 Q5 — Runtime and memory dispositions
- **Product trust gate: PASS.** The MSVC-built product variant (no `BBSEM_ENGINEERING_RUNTIME`) refuses the QA impostor,
  the fake plugin, the real verified ORT bundle and a QA failing plugin with E_UNAVAILABLE; plugin code never executed
  (marker absent), no plugin/runtime/VC module in the process, MODEL fails truthfully, AUTO = rules (8/8). Reviewed
  `bbsem_gate_probe.exe` (product variant) refuses impostor and ORT bundle (exit 0, marker absent).
- **F4 remains open for engineering builds:** the reviewed engineering `bbsem.exe` still loads and executes an undeclared
  DLL (marker present) — now labelled truthfully (`runtime_id: undeclared`, `unverified-engineering…`,
  `engineering-only-not-activated`); the impostor renamed into the verified bundle is refused (exit 15, not executed).
  Shared runtime trust stays **blocked pending CR-002 / D4 / N-12**. Authenticode and successful engineering loading are
  not product package authorisation.
- **ORT** remains the preferred optional engineering runtime; **Tract** is engineering reference only (continuing
  accumulation, CPU-dependent latency — unchanged, not remediated).
- **Memory: INCONCLUSIVE (QA5 formula), no growth demonstrated.** J02 ORT 100-cycle runs: author final STABLE RETENTION
  (slope −335 KiB/cycle, −6.5 MiB), pre-final INCONCLUSIVE (+43 KiB/cycle, +0.62 MiB), AV INCONCLUSIVE (+46 KiB/cycle,
  −1.6 MiB); all 100/100 cycles ok; retained ≈ 72–76 MiB (the bimodal block QA01 observed); no run reaches CONTINUING
  ACCUMULATION. Not rerun (a repeat cannot change the formula outcome; heap-level diagnosis is the next step).
- **Peak working set 424 MiB: confirmed** on EPYC 7763 (424.4 MiB peak WS / 412.4 MiB peak private; loaded private
  190 MiB; 3.4 MiB after unload). Cause: the in-memory verified handoff holds the 163 MB model buffer during session
  creation (+155 MiB vs J01 269 MiB) — a transient load-time peak, the price of F10. QA4's footprint condition
  (≤ 110 % of Tract) now fails (≈ 130 %, AV); QA4 speed condition holds on the AV runner (10.5× / 13.5×). Owner option:
  mapped/locked handoff. 4-thread ORT latency on EPYC 7763: 8 w 10.2 ms, 220 w 241 ms, load 1.21 s.

## §6 New delta observations
| # | Severity | Observation |
|---|---|---|
| N1 | Low | Generated output `contracts/v1/fixtures/native/transcript-fa.json.out.json` was committed in `4a94e25` (inside the tested source) in the shared contract fixture folder; not in `index.json`, contracts-v1 still passes, but it contradicts "no contract change" and TEST_EVIDENCE's statement that `4a94e25` touched only the validation workflow/docs. Author should remove it (QA does not edit implementation/contract paths). |
| N2 | Low | `bbsem bench` writes the plugin path into JSON without escaping → invalid JSON for Windows backslash paths (cycles is correct). Engineering CLI only. |
| N3 | Info | TEST_EVIDENCE.md AV table misquotes QA01 (tokenizer 145/170; QA4 "≥ 5× / ≤ 110 %"). Correct to 149/170 and the pre-declared QA4 criterion. |
| N4 | Info | INT8 decision metrics are CPU-ISA dependent (highlight 99.21 % on EPYC 7763 vs 98.63 % on 9V74); a single-runner pass is not a demonstration. |
| N5 | Info | Projection digest v2 changes every `projection_sha256` vs J01; results carry `projection_digest: bbsem-projection-v2`; v1 and v2 digests must never be compared. |
| N6 | Info | U+0000 refusal is document-wide (also inside an ignored unknown member) — conservative, consistent with F6. |
| N7 | Info | ORT peak WS 269 → 424 MiB is the F10 trade-off; QA4 footprint condition no longer met. |

## §7 FINAL-TARGETED-DELTA-VERDICT
1. **Rules-only component — GO** for Subtitle V1 integration as the default path: functional with no ORT, Tract, plugin
   or model package; deterministic; offline; identical Rules decisions to J01 on 4 442 words; overrides and transcript
   identity preserved; F5–F8 closed. Hosts must use projection digest v2 (N5). N1 is to be removed by the author
   (hygiene, no behavioural effect). This GO does **not** imply acceptance of the optional model.
2. **Tokenizer and transcript correctness — GO.** F1 closed (upstream parity incl. the original Arabic/Persian and
   Unicode failures and every Unicode scalar value); F5, F6, F7, F8 closed.
3. **Optional model correctness — GO (engineering scope).** Tokenizer parity, FP32 windowed alignment (5e-6 incl. the
   original failure cases), truthful provenance, verified in-memory handoff (F10), F12 accounting. Correctness only.
4. **INT8 quality acceptance — NOT MET (NO-GO).** QA3-C2 unchanged: strict top-1 94.7–95.6 % < 97 % on every CPU;
   highlight 98.63 % (9V74/9V45) / 99.21 % (7763) — CPU-dependent. Near-tie swaps, user-visible in 5–8 % of captions;
   human Persian review required. No policy, threshold or reference change adopted.
5. **ORT engineering runtime — CONDITIONAL GO (engineering only).** Preferred optional engineering runtime: verified
   bundle integrity, engineering VC++ closure (F15), F10 closed, deterministic, lifecycle PASS (AV). Conditions: peak WS
   424 MiB (QA4 footprint not met), memory INCONCLUSIVE, INT8 quality NOT MET, redistribution not approved. Tract:
   engineering reference only.
6. **Runtime trust — NOT ESTABLISHED (BLOCKED).** Product library refusal verified (no plugin code executed); engineering
   builds still execute undeclared plugins (F4); shared runtime trust blocked pending CR-002 / D4 / N-12 acceptance.
7. **Product activation readiness — NOT READY (NO-GO).** No `semantic@1`, no activation, no signing, no model/runtime
   redistribution.

Open obligations (not cleared by this review): human Persian semantic quality; physical owner-machine performance;
production signing; model (G11) and VC++/ORT redistribution approval; CR-002 / D4 / N-12 executable runtime trust;
INT8 decision quality (F2) or an alternative model artefact decision; ORT retention heap diagnosis; N1–N3 corrections by
the author. QA made no implementation, contract, threshold, model-upload, activation, signing, force-push or merge action.
