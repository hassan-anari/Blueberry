# PH06-J01 — Semantic component interface and amendment proposal

Status: **PROPOSAL ONLY** (updated PH06-J02: P1 interface version 2, P3 runtime row, new P4). Nothing here changes `contracts/v1`, `bbf_interop_v1.h`, any shared schema, `engines/subtitle`, Core or UI. No `semantic@1` public capability exists or is added. Owner approval is required before any part of P2/P3 is adopted.

## P1 — Implemented: component-private interface (`engines/semantic/include/bbsem.h`, `BBSEM_IFACE_VERSION 1`)

| Area | Implemented behaviour |
|---|---|
| Input | Immutable projection of a canonical `blueberry.transcript.v1` (`bbsem_input_from_transcript_json`) or of host words (`bbsem_input_from_words`). Word ids, text bytes, order, start/end µs and segment ids are copied, never rewritten, dropped, merged, re-timed or re-ordered. Validation follows the frozen transcript schema for the members it uses; unknown optional members are ignored (v1.0 reader rule). |
| Revision binding | `transcript_id` + host `transcript_sha256` (JCS digest, passed through, never fabricated) + component `projection_sha256` (J02: `bbsem-projection-v2`, SHA-256 over the tag and every field length-prefixed `<bytes>:<value>` — injective, QA F7; v1 used TAB/LF separators) + opaque `host_revision` + host `generation`. |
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
| Runtime (J02: ORT 1.32.0 CPU engineering bundle) | Engineering bundle directory + ZIP (`bbsem-runtime.json`, plugin, official `onnxruntime.dll`, app-local VC++ closure, licences), not signed, not installable, never loaded by product builds. Needs the shared executable trust boundary (P4) first. |
| Tract plugin | Engineering reference only (J02); no package. |

## Open owner decisions

- D1 Adopt `semantic@1` (P2) or keep the component private to the subtitle pipeline.
- D2 Runtime selection for the optional model provider (see RUNTIME_COMPARISON.md); Tract INT8 stays provisional.
- D3 Model redistribution licence/approval (G11) before any model package is published.
- D4 Executable-module trust boundary for the runtime plugin.

## PH06-J02 changes to P1 (component-private, `BBSEM_IFACE_VERSION 2`)

| Area | J02 behaviour |
|---|---|
| Input validation (F5, F6) | `bbsem_input_from_transcript_json` requires every member the frozen Transcript schema requires, validates `segments` (id pattern, timing, text ≤ 10 000, confidence, unique ids) and refuses a word whose `segment_id` names no segment (contracts/v1 semantic rule). Unknown members are still ignored (reader profile). A transcript containing U+0000 is refused with `E_SCHEMA` (the projection's NUL-terminated text cannot carry it; nothing is truncated). `bbsem_input_from_words` cannot receive U+0000 (C strings) and does not see segments: the host's canonical store is responsible there. |
| Projection digest (F7) | `bbsem-projection-v2`, length-prefixed; reported in the result as `binding.projection_digest`. |
| Recommendation provenance (F8) | Highlight availability and `highlight_source` are derived from the FINAL emphasis (after overrides): a zero-token word with an emphasis override gets an automatic highlight decision sourced `override`; a word without emphasis stays `highlight: null` / `unavailable`. Invariant tested (T23): each per-field value is unavailable iff its source is `unavailable`. |
| Provenance (R3/R5) | Model provenance gains `runtime_identity` {`runtime_id`, `manifest_sha256`, `plugin_sha256`, `library_sha256`, `dependency_closure`, `model_handoff`} and `runtime_trust` (always `unverified-engineering: …` until D4); top-level `activation` (`rules-default` or `engineering-only-not-activated`). Per-word keys unchanged (QA X9). |
| Product vs engineering library | `bbsem` (product variant) refuses every executable runtime plugin with `E_UNAVAILABLE` after the model identity check, and keeps Rules. Only `bbsem_eng` / test builds (`BBSEM_ENGINEERING_RUNTIME`) load plugins. |
| Plugin ABI | bbss ABI 3 (`include/bbss_abi.h`): `bbss_open3` receives the verified model bytes and the host-verified runtime module; no plugin-side discovery. ABI 1/2 remain for the Tract reference and the fake test plugin (path re-open after verify, recorded as `model_handoff`). |
| Decision policy (R4, proposal) | `bbsem_options.decision_quantum`, default 0 = unchanged policy. Not enabled anywhere; evaluated for owner review only (RUNTIME_COMPARISON.md §R4). |

## P4 — Integration requirements for the shared native runtime trust boundary (D4 / N-12) — PROPOSAL, not implemented

The semantic component does **not** implement a package or executable trust system and does not claim D4. What exists
in J02 is an engineering integrity/identity layer that a coordinated host contract can adopt or replace:

1. **Verified runtime identity.** A runtime unit = plugin + runtime library + dependency closure, identified by a
   manifest (`blueberry.internal.semantic_runtime.v1`: `runtime_id`, per-file name/bytes/SHA-256, load order, runtime
   role). The shared contract must sign/trust that identity through the N-12 executable-module trust chain (signer
   class "native"/"runtime", production keys, revocation) — today the manifest is unsigned and only proves integrity
   against itself, plus the compiled pin of the official `onnxruntime.dll` 1.32.0.
2. **Dependency closure.** Every non-system import must be satisfied inside the unit (J02: four Microsoft VC++ runtime
   DLLs app-local, Authenticode-verified at assembly, `ci/runtime_closure.py`). The host must load the closure by
   absolute path in manifest order and verify that each module resolved to the verified file (J02:
   `bbsem_dl_verify`, which refuses a same-named module loaded earlier from elsewhere). Alternative for production,
   owner/legal choice: an ORT build with the static MSVC runtime (removes the VC++ redistribution question), or a
   verified prerequisite check that refuses truthfully when the VC++ runtime is absent (never auto-install).
3. **Verify-then-use without reopen (F10).** Model data is hashed and handed over from the same bytes (ABI 3). The
   shared contract should extend this to executable files (map/hash/load from a handle the verifier owns, or OS code
   integrity policy) — DLL loading by path still leaves a window between hash and `LoadLibrary` that only an OS-level
   or signed-load mechanism closes.
4. **Lifecycle ownership.** Host owns load/unload of the closure (reverse-order release after `bbss_close`), cancellation
   (`bbss_interrupt`), concurrency limits and lease accounting (results pin the model until released); the plugin owns
   nothing it did not create. These already hold for J02 and must be preserved by the shared host.
5. **Truthful provenance.** Results must name the exact runtime identity that produced the scores and a trust state the
   host actually established (today: `unverified-engineering`). A product result must never show model provenance for
   an unverified executable (QA F4).
6. **Activation.** Only the coordinated host contract, after independent verification, may switch the product variant
   to load a runtime. Until then `semantic@1` stays absent, Rules stays default and runtime plugins stay engineering-only.
