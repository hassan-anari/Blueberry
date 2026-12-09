# PH06-J-QA02 — Independent targeted delta acceptance of PH06-J02 (PR #52)

Status: **CHECKPOINT 1 — plan and pre-declared delta criteria (before any delta QA run).** Verdicts are added at
FINAL-TARGETED-DELTA-VERDICT. The original PH06-J-QA01 review (`REVIEW.md`), its criteria, evidence
(`evidence/run-48387783551/`, `evidence/run-48392117399/`) and verdict are preserved unchanged.

## Frozen inputs
| Item | Value |
|---|---|
| QA branch / PR | `phase06/qa-semantic`, Draft PR #58; QA starting HEAD `0bdc47f2865ba711a5fb88341fd66dc79faba551` |
| Implementation PR | #52, final HEAD `a308d23280da34f19832b5e59d6e05ee5436e742` |
| Tested executable source | `48c124848abda6294d32488b5167b6a32c6bb071` |
| Author CI (candidate) | 48404589903 SUCCESS (workflow_dispatch, attempt 1, head `48c12484`) |
| Pre-final author CI | 48401796758 SUCCESS (push, head `8bfdeaa5`) |
| Author validation copy | 48408147967 SUCCESS (push, head `41b6adfd`) — author validation, not independent QA |
| Artifacts | engineering 16334468619, runtime bundle 16335792215, evidence 16335167901, reference 16335031626 |

## Scope (finite delta, not a new comprehensive audit)
Q1 evidence/validation integrity · Q2 corrected findings F1 F5 F6 F7 F8 F10 F12 F14 F15 · Q3 Rules-only acceptance ·
Q4 optional model quality (F2) · Q5 runtime/memory dispositions · Q6 separate final verdicts.

## Pre-declared delta criteria (fixed at this checkpoint, before any delta run; original QA criteria unchanged)
- **D-P provenance:** run metadata (id, head SHA, conclusion, workflow path) and the four artifacts' API digest = downloaded
  ZIP SHA-256, `workflow_run` = 48404589903 / `48c12484`; inner ZIPs and every binary = TEST_EVIDENCE.md and the artifact
  SHA256SUMS; runtime bundle files = `bbsem-runtime.json` entries; no model weights. `48c12484..a308d23` must not touch
  executable source (component, CLI, plugins, author build workflow).
- **D-F1 tokenizer:** reviewed `bbsem.exe tokenize` identical (ids and word map) to the pinned upstream tokenizer
  (`tokenizers` 0.23.3, `tokenizer.json` @ `c1f2c77`) on **all 170 original QA cases (incl. the 21 original failures)
  and every new QA-authored delta case** (Arabic/Persian marks and letters, Unicode spaces/controls/format characters,
  Latin/Greek/Cyrillic case and accents, CJK/Kana/Hangul/Thai, emoji sequences, digits, punctuation, word-length limits,
  deterministic random code points). Any mismatch = F1 not closed. FP32 alignment on the original failure cases and a
  delta subset: reviewed `bbsem.exe` ORT FP32 vs QA's independent windowed FP32 ≤ 1e-4, 0 null/top-1/word-list changes.
- **D-F5:** every `contracts/v1/fixtures/native/transcript-*.json` refused iff `index.json` marks it invalid; unknown /
  duplicate / missing segments refused; valid multi-segment transcripts accepted with ids and segments preserved.
- **D-F6:** `\u0000` anywhere in a transcript refused (E_SCHEMA), never truncated; an escaped backslash followed by the
  literal text `u0000` accepted and preserved byte-exact.
- **D-F7:** the component digest equals an independent QA implementation of the documented `bbsem-projection-v2`
  encoding on every QA projection, and no two different projections share a digest (original collision pair,
  adversarial length/separator pairs, exhaustive small-alphabet set).
- **D-F8:** for every word of every result (Rules, MODEL fake, AUTO; with and without overrides): a value is
  unavailable iff its source is `unavailable`; automatic highlight availability/source follows the final emphasis.
- **D-F10:** with the ORT ABI 3 bundle the INT8 ONNX file is read by the host exactly once and not reopened for the
  runtime (Process Monitor file trace; the Tract ABI 2 reference is the positive control). Not run → source review only.
- **D-F12:** `bench`/`cycles` exit non-zero and account failed calls when a QA plugin fails inference; exit 0 with
  0 failed cycles on the ORT bundle.
- **D-F14:** the delta workflow's evidence step hashes every evidence file and exits 0.
- **D-F15:** every non-system import of every bundle DLL resolves inside the bundle (QA closure check); in-process
  module paths of the VC++ DLLs and `onnxruntime.dll` are the bundle files; removing a closure file → E_MISSING, a
  substituted System32 copy → E_CORRUPT (no silent fallback). Authenticode is recorded, never treated as authorisation.
- **D-Q3 Rules-only:** reviewed `bbsem.exe` from a folder holding only `bbsem.exe`, PATH = Windows only, no ORT/Tract/
  model: analyse OK, provider `rules`, deterministic over 3 processes; Rules word decisions identical to the J01
  reviewed `bbsem.exe` on all evaluation cases; overrides and transcript identity (ids, binding) preserved.
- **D-Q4 INT8:** QA3-C2 thresholds unchanged (highlight ≥ 99.0 %, strict top-1 ≥ 97 %); re-measured on the QA runner
  with QA's unchanged `qa_int8.py`. No new decision policy, threshold or FP32 reference change.
- **D-Q5 trust:** the product library variant refuses the QA impostor, the fake plugin and the real ORT bundle with
  E_UNAVAILABLE, AUTO = rules, and the plugin's code is never executed (marker absent, module not loaded).
- **Memory:** existing 100-cycle evidence classified with QA5's unchanged formula; no repeated 100-cycle rerun.

## Plan
1. Read original QA REVIEW/HANDOFF and author J02 documents; verify artifacts and git deltas locally (done before CP1).
2. Recompute QA3/QA5 from the author-validation raw outputs with QA's unchanged tools (LOCAL, informational).
3. One focused QA Windows run (`.github/workflows/qa-phase06-semantic-delta.yml`) on the exact reviewed binaries.
4. DELTA_REVIEW.md verdicts, HANDOFF.md, PR #58 update. Stop at FINAL-TARGETED-DELTA-VERDICT.
