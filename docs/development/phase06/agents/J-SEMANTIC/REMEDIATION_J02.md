# PH06-J02 — Remediation of the independent QA findings (PR #52, J-SEMANTIC)

Status: **IN PROGRESS** (checkpoint log in HANDOFF.md). Target state: READY-FOR-TARGETED-DELTA-REVIEW. Draft PR #52 stays Draft.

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

## Finding dispositions
To be completed at the end of J02 (see table below when status changes).
