# PH06-J01 — Semantic component interface and amendment proposal

Status: **PROPOSAL ONLY.** Nothing here changes `contracts/v1`, `bbf_interop_v1.h`, any shared schema, `engines/subtitle`, Core or UI. No `semantic@1` public capability exists or is added. Owner approval is required before any part of P2/P3 is adopted.

## P1 — Implemented: component-private interface (`engines/semantic/include/bbsem.h`, `BBSEM_IFACE_VERSION 1`)

| Area | Implemented behaviour |
|---|---|
| Input | Immutable projection of a canonical `blueberry.transcript.v1` (`bbsem_input_from_transcript_json`) or of host words (`bbsem_input_from_words`). Word ids, text bytes, order, start/end µs and segment ids are copied, never rewritten, dropped, merged, re-timed or re-ordered. Validation follows the frozen transcript schema for the members it uses; unknown optional members are ignored (v1.0 reader rule). |
| Revision binding | `transcript_id` + host `transcript_sha256` (JCS digest, passed through, never fabricated) + component `projection_sha256` (SHA-256 over `"bbsem-projection-v1\n"` and the projected fields) + opaque `host_revision` + host `generation`. |
| Output | `blueberry.internal.semantic_result.v1` (component-private JSON, not a contracts/v1 schema): per stable word id `importance`, `confidence`, `emphasis`, `highlight`, `break_after`, linguistic `flags`, per-field source (`rules` / `model` / `override` / `unavailable`), `uncertain`, `approved`; provenance (provider, rules version, model repo/revision/ONNX + vocab SHA-256, variant, runtime string, tokenizer, threads, fallback reason). `semantic_scores_are_not_asr_confidence: true`. |
| No visual fields | Results carry no colour, font, style, layout, animation, cue geometry or timing changes. Mapping to `CueWord.emphasis` / `CueWord.highlight` is the subtitle composer's decision, outside this component. |
| Providers | `RULES` (default, frozen F07), `MODEL` (ShenavaSanj, fails truthfully when unavailable), `AUTO` (model when loaded and healthy, else Rules with `fallback_reason`). |
| Overrides | Host-owned `bbsem_override[]` (emphasis / highlight / break, `approved` locks fields). Survive re-analysis; orphans (unknown word ids) are kept and counted; invalid values rejected. No component persistence (F03). |
| Lifecycle | `bbsem_ctx` thread-safe; blocking `bbsem_ctx_load_model` / `bbsem_analyze` are job bodies that refuse the UI thread when the host supplies `is_ui_thread`. Concurrency limit (default 2, excess `E_BUSY`); cancellation tokens (before load, before/during analysis via plugin interrupt); unload refused while analyses run or model results are leased; `cancel_and_unload(timeout)` stays loaded on timeout. |
| Stale results | `bbsem_slot` latest-wins: `begin()` issues a generation; `accept()` refuses older generations or a mismatched projection digest with `E_STALE`. |
| Errors | `bbsem_status` 0–14; the CLI exits `10 + code` (e.g. 14 = `E_INCOMPATIBLE` when production pins reject a non-pinned model). |
| Provider plugin ABI | Component-private `bbss` ABI 2 (PR #8 ABI 1 + `bbss_interrupt` / `bbss_clear_interrupt`). Tokenisation stays in the C host so every runtime receives identical ids. |

## P2 — Proposed (not implemented): public `semantic@1` capability

If the owner later wants semantic recommendations reachable through the native engine contract, a separate amendment would be needed:

1. A new capability id `semantic@1` in a future contracts revision (not v1.0), declared optional; hosts without it keep composing subtitles without semantic input.
2. Request = transcript reference (`transcript_id`, `transcript_sha256`), host revision, provider preference, overrides; Response = the P1 result document promoted to a versioned public schema with the same no-visual-fields rule.
3. Error mapping of `bbsem_status` onto the frozen native error categories.
4. Contract tests and fixtures in `contracts/` owned by the contracts agent, not J-SEMANTIC.

None of this is implemented in PR #52.

## P3 — Proposed: packaging classes

| Package | Status in this PR |
|---|---|
| Model data package (`semantic-model`, data only: INT8 ONNX, vocab, `bbsem-model.json`, PROVENANCE, upstream LICENSE) | Built in CI only, signed with the public TEST key `test-j-semantic-model` (refused by production builds), installed and removed through the real D-PACKAGES package manager probe. **Never uploaded** (weight redistribution not authorised, G11). |
| Runtime (Tract provider plugin DLL) | Engineering ZIP + manifest **proposal**, not signed, not installable. The plugin is not a `bbf` module and no public capability exists, so a native runtime package would be a false activation claim. Needs an approved executable-module trust boundary first. |
| ORT comparison plugin | TB-016 artifact only; never packaged. |

## Open owner decisions

- D1 Adopt `semantic@1` (P2) or keep the component private to the subtitle pipeline.
- D2 Runtime selection for the optional model provider (see RUNTIME_COMPARISON.md); Tract INT8 stays provisional.
- D3 Model redistribution licence/approval (G11) before any model package is published.
- D4 Executable-module trust boundary for the runtime plugin.
