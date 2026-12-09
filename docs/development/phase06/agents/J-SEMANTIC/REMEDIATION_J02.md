# PH06-J02 — Remediation of the independent QA findings (PR #52, J-SEMANTIC)

Status: **READY-FOR-TARGETED-DELTA-REVIEW** — tested executable `48c124848abda6294d32488b5167b6a32c6bb071` (author run 48404589903), author validation run 48408147967. Draft PR #52 stays Draft; nothing merged, activated, signed or redistributed.

## Frozen inputs
| Input | Value |
|---|---|
| Branch / PR | `phase06/semantic`, Draft PR #52 (base `phase03/integration`) |
| Implementation HEAD at start | `d9f8dad97e91cd686bf1f62eb528efbb522d9213` (verified remote HEAD, preserved) |
| Previous tested executable | `1829bfacc33fffc56edf6b7554a3b63274d94fb2`, author run 48366354570 |
| Independent QA | PR #58, final QA HEAD `0bdc47f2865ba711a5fb88341fd66dc79faba551`, QA runs 48387783551 and 48392117399 |
| QA criteria | `qa/phase06/semantic/REVIEW.md` "Pre-declared acceptance criteria" (fixed at QA checkpoint `3b73742`); **not changed by J02** |
| Model | ShenavaSanj-v1.0 @ `c1f2c771b50e3febf38c095d2c2093063128e195`; FP32 `189cd1a5…f6c2`, INT8 `ae0fce4f…4168`, vocab `8d960672…3a3c`, upstream `tokenizer.json` `7ee3c3a8…39c1` — unchanged |
| Upstream tokenizer reference | HF `tokenizers` 0.23.3 (the version in QA's `refs/pip_freeze.txt`), normalizer `BertNormalizer(clean_text, handle_chinese_chars, strip_accents=None→lowercase, lowercase)`, `BertPreTokenizer`, `WordPiece(max_input_chars_per_word=100, ##)` |
| Runtime candidate | ONNX Runtime 1.32.0 CPU EP, INT8, Windows x64 (official zip SHA-256 `aaa1d04f…d127`) |

## Product direction (owner, J02 brief)
Rules stays default · ORT 1.32.0 CPU INT8 Windows x64 = selected candidate for further optional-model **engineering** · Tract = engineering reference only · Semantic private to the Subtitle pipeline · no `semantic@1` · no model-enabled activation · no model redistribution, no production signing · shared executable-runtime trust = coordinated contract decision (D4).

## Plan (requirement → work item)
| Req | Findings | Work |
|---|---|---|
| R1 tokenizer | F1 (+F6 CLI artefact) | Replace the hand-written normaliser subset with a complete per-code-point table generated from the pinned upstream normaliser/pre-tokeniser (`tokenizers` 0.23.3) by an exhaustive probe of every Unicode scalar value; WordPiece word-length rule fixed to count only the pre-token; dynamic buffers (no silent truncation). Table generator + verifier committed; CI re-verifies the table against the library. Validate 170 QA cases + 115 + 36 fixtures. |
| R2 projection | F5 F6 F7 F8 (F13 kept explicit) | Strict segment validation + word→segment reference; U+0000 refused explicitly; projection digest v2 (length-prefixed, injective); zero-token / unavailable highlight provenance; override preservation tests. |
| R3 ORT runtime | F15, F10 (ORT path) | ORT plugin promoted to engineering runtime candidate; explicit manifest-driven runtime directory (no env/PATH discovery); verified app-local dependency closure (pinned SHA-256 + Microsoft Authenticode for the VC++ runtime DLLs, loaded by absolute path, post-load module-path verification); model bytes verified and handed to the runtime from memory (closes verify-then-reopen for ORT). |
| R4 INT8 | F2 | Decision-level evaluation of ORT INT8 vs independent FP32 after the tokenizer fix with QA's unchanged `qa_int8.py`; finite tie-aware decision-policy proposal for owner review, reported separately and not used to claim acceptance. |
| R5 trust | F4, F10 | Engineering-only gate (`BBSEM_ENGINEERING_RUNTIME`); production builds refuse executable runtime plugins (D4 open); provenance carries runtime identity (plugin/runtime hashes) and `runtime_trust: "unverified-engineering"`; integration requirements for the shared N-12 trust boundary (proposal only). |
| R6 lifecycle | F3 (retired), F12 | Tract remediation retired from product scope; CLI bench/cycles per-call status checks and truthful exit codes; ORT memory/cancel/ownership/concurrency/unload re-validated with QA's original classification. |
| Validation | F14 | Exact copy of the QA harness in `engines/semantic/author-validation/qa01/` with documented adaptations (CORRECTIONS.md), F14 fixed in the copy only. |

## Finding dispositions (QA REVIEW.md F1–F15)

| Finding | Disposition | Evidence |
|---|---|---|
| F1 tokenizer (High) | **FIXED** — normaliser/pre-tokeniser replaced by a table generated from an exhaustive probe of the pinned upstream tokenizer (no hand subset), CI re-generates and compares it; WordPiece 100-char rule counts the pre-token only; no fixed buffers | 170/170 QA cases (AV + author), 115/115, 36/36, 20 000/20 000 fuzz; upstream model/tokenizer untouched |
| F2 INT8 decision gates (High for activation) | **OPEN — gates still FAIL**, reported unchanged (98.63 % / 95.6 %); policy proposals for owner review (quantum evaluated and rejected; tie band estimated 99.62 % highlight, cannot fix score top-1) | RUNTIME_COMPARISON.md §R4 |
| F3 Tract memory accumulation | **RETIRED** with Tract from product scope (engineering reference only, not remediated); still accumulates | AV QA5 tract |
| F4 unverified runtime plugin (activation blocker) | **OPEN (blocker, D4)** — mitigated: product library refuses every runtime plugin; engineering provenance truthful (runtime identity, `unverified-engineering`, `engineering-only-not-activated`); bundle verification refuses substituted files. Not closed: engineering builds still execute an undeclared plugin | product_gate.txt, C12, runtime_bundle_negative.txt |
| F5 segment references | **FIXED** — required members + segments + references validated | T20, AV X3/QA1 |
| F6 U+0000 truncation | **FIXED** — refused explicitly (E_SCHEMA), never truncated | T21, AV A6/X7 |
| F7 digest collision | **FIXED** — `bbsem-projection-v2`, length-prefixed | T22, AV A5 |
| F8 zero-token highlight provenance | **FIXED** — availability/source derived from final emphasis | T23, AV F3 |
| F9 Tract CPU-dependent speed | **RETIRED** with Tract (recorded) | RUNTIME_COMPARISON.md |
| F10 verify-then-reopen | **FIXED for the ORT candidate** (ABI 3 verified bytes in memory; vocab parsed from verified bytes for all providers); remains for ABI 1/2 (Tract reference, fake) and for executable files (needs D4/OS mechanism); cost: +155 MiB peak WS | T24, model_handoff provenance, INTERFACE_PROPOSAL P4.3 |
| F11 (QA informational items) | unchanged / recorded | — |
| F12 bench/cycle accounting | **FIXED** — every call checked, per-cycle status in output, non-zero exit on failure, no word cap; QA5 classification unchanged (`ci/cycles_classify.py`) | cycles JSON `ok`/`failed_cycles` |
| F13 per-word `confidence` name | **KEPT** (QA X9 freezes the key set); documented as recommendation margin, not ASR; result carries `semantic_scores_are_not_asr_confidence` | X2/X9 PASS |
| F14 QA evidence hashing | **FIXED in the author copy only** (C11); QA branch untouched | CORRECTIONS.md |
| F15 VC++ closure | **FIXED for engineering** — app-local Authenticode/SHA-256-verified VC++ 14.44 closure in the runtime bundle, closure checker 0 unresolved, runs in a container with no VC++ runtime; redistribution needs owner/legal approval (options A/B/C) | runtime_closure.json, container_clean_vcrt.txt |

## Separate verdicts
| Scope | Verdict |
|---|---|
| Rules-only integration | **READY for delta review** — default provider, parity 115/115, deterministic, offline/clean, AUTO fallback everywhere |
| Optional model correctness (tokenizer, alignment, projection, provenance) | **PASS** on all J02 evidence (tokenizer exact; FP32 identity 5e-6; F5–F8 fixed) |
| ORT engineering readiness | **CONDITIONAL** — functional, deterministic, closure verified, lifecycle PASS; **INT8 decision gates FAIL** (F2), 100-cycle memory **INCONCLUSIVE**, peak WS above Tract (in-memory handoff) |
| Runtime trust | **NOT ESTABLISHED** — F4/D4 open; integration requirements in INTERFACE_PROPOSAL.md P4; no independent trust system built, N-12 not bypassed |
| Production activation | **NOT READY / NOT REQUESTED** — no `semantic@1`, no activation, no signing, no model/runtime redistribution |

## Outstanding gates (owner / coordinated)
D4/N-12 executable runtime trust adoption + independent verification · F2 INT8 decision policy or INT8 artefact decision (owner) · VC++ redistribution strategy A/B/C + G11 licence (owner/legal) · peak-memory trade-off of the in-memory handoff (owner option: mapped/locked handoff) · ORT retention classification inconclusive (heap diagnosis not run) · human semantic acceptance · physical owner-machine benchmark · independent targeted delta review of this revision.
