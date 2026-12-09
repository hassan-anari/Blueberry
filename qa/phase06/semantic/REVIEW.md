# PH06-J-QA01 — Independent QA review of PR #52 (J-SEMANTIC, Persian subtitle semantic intelligence)

Status: **IN PROGRESS — acceptance criteria declared (checkpoint 1); no verdict yet.**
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

## Results
Sections §0–§8 are written after the QA runs. See HANDOFF.md for run links.
