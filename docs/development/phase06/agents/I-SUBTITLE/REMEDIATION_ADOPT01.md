# PH06-IJ-ADOPT01 — Subtitle + private Semantic Rules adoption onto Native 1.5.0

| Item | Value |
|---|---|
| Foundation | `c2572623458c30697067e02d8f22e0acbda2e91a` (phase03/integration, native contract 1.5.0, CR-002 accepted; not reopened) |
| Subtitle input | PR #51 head `74a829ef…` / tested exec `6e6747c` (`bb.subtitle` 1.0.2), QA #57 CONDITIONAL GO (component) |
| Semantic input | PR #52 head `a308d232` / tested exec `48c12484`, QA #58 Rules GO; **Rules-only subset** adopted |
| Candidate | branch `phase06/subtitle` (PR #51); exact candidate SHA and CI identities: §8 |
| Engine package | **`bb.subtitle` 1.1.0** (new immutable version: executable bytes changed). `font.base` 1.0.0 and `bb.tpl.core` 1.0.0 **byte-identical** to PH06-I01 (CI immutability gate) |

## 1. What changed (exact integration overlap)

| Area | Files | Shared? |
|---|---|---|
| Foundation merge | `c2572623` merged `--no-ff` into the PR #51 tree; no conflict, no edit of foundation sources | — |
| Interop header | `engines/subtitle/src/bbs_internal.h`, `harness/bbsub_host.h` include `include/bbf/bbf_interop.h` (1.5.0: frozen v1 prefix + interop minor 1) instead of `contracts/v1/native/bbf_interop_v1.h` | reads shared header, no change to it |
| Asset services (IR-04) | new `src/bbs_assets.c`; `bbs_preview.c`, `bbs_module.c` (size-gated `host->services`/`module_ctx`), compositor `bbsc.h`/`bbsc_scene.c`/`bbsc_render.c`/`bbsc_legacy.h` (in-memory verified fonts) | subtitle-private |
| Manifest | `engine_manifest.json` + `describe()`: version 1.1.0, feature `semantic_rules`, `consumes: [font, template-pack, subtitle-template]`; payload file named `engine.manifest.json` (1.5.0 package manager, N-12) | subtitle-private; vocabulary from frozen `engine.v1.json` |
| Private Rules semantic | new `src/bbs_semantic.c`, `bbs_compose.c` (optional `input.semantic`), CMake target `bbs_semantic_rules` compiling `engines/semantic/src/*` with `BBSEM_RULES_ONLY` + `bbsem_model_none.c` | `engines/semantic/` copied from `a308d232` (component sources unchanged except below) |
| Semantic component | `tools/bbsem_cli.c` (N2 `json_str`, `json-probe`), `src/bbsem_plat.c` (`#ifndef BBSEM_RULES_ONLY` guards: no dlopen/LoadLibrary, no psapi in the Rules-only variant; default build unchanged), new `src/bbsem_model_none.c` | **model branch overlap**: these three files; no threshold, weight, model or provider change; `providers/` not adopted |
| Compositor fixes | `bbsc_render.c` (F7-R1, O3, D1 coincidence rule, O1 message), `bbsc_scene.c` (O1) | subtitle-private |
| Packaging / tests | `packaging/make_packages.py`, `tests/pkg_import/*` (native_entry_ex, product-host target), new `tests/product_host/*`, `harness/bbsub_tests.c` (Q1c, Q7b, SEM1–SEM4) | test-only |
| Golden | `tests/golden/windows-x64.json`: 5 of 18 entries changed by O3 (evidence `ADOPT01_EVIDENCE/golden_o3/`) | — |
| CI | `.github/workflows/phase06-subtitle.yml`, `phase06-subtitle-qa-validation.yml`; QA copy `engines/subtitle/qa_validation/*` (adaptations V8–V11) | QA branches `phase06/qa-subtitle`, `phase06/qa-semantic` **not modified** |
| Not touched | `contracts/` (frozen; N1 output not adopted), `include/`, `src/` (foundation), model branch, qa/ branches | — |

## 2. Issue #68 dispositions

| ID | Disposition | Evidence |
|---|---|---|
| IR-04 verified asset service + exact pins | **Closed.** With 1.5.0 services the module never reads a store path: template = content pin (`asset_acquire` standalone package `PIN_EXACT` `template.json`, else active `bb.tpl.core` with content path `templates/<id>/<ver>/template.json` + `template_sha256`); fonts = active `font.base` verified views given to FreeType from memory (verified bytes, no reopen). Leases live for one call. Without services: engineering layout kept only for hosts that pass a packages root; a 1.5.0 host without services → `BBF_E_UNAVAILABLE` | product host P01–P13; `PRODUCT_VS_LAYOUT` identical frame |
| NOT_FOUND / VERIFY | **Preserved** (OD-13 not approved): pinned template absent/other version/pack removed → `BBF_E_NOT_FOUND`, no substitute; other bytes / tampered install → `BBF_E_VERIFY`; font package absent → `BBF_E_UNAVAILABLE` (I02 status); removal during a call → `BBF_E_BUSY` | P06, P07, P09, P11, P12, P10 |
| F7-R1 | **Fixed.** Shadow extent composes outline + blur + offset in the top-edge estimate | Q7b (original FAIL kept: `ADOPT01_EVIDENCE/linux_selftest_Q7b_F7R1_original_FAIL.txt`) |
| O3 (new, found in this pass) | **Fixed.** Bottom/center edges fit on the **measured** drawn bitmaps (fill, cached stroke, cached blurred shadow at its offset, background); top edge unchanged; a cue inside the safe area is never moved. 13/18 golden frames byte-identical; 5 move up 1–6 rows because their ink crossed the document safe area (per-frame reasons + before/after PNGs) | Q7b all anchors; `golden_o3/README.md`; interim top-only assertion withdrawn (`linux_selftest_Q7b_O3_bottom_overshoot.txt`) |
| O1 | **Fixed.** Limits checked at the mathematical value: scale in double from integer sizes, relative tolerance 1e-9; exact 256 px accepted, 256.001 refused; the same rule for the shadow offset limit (16 384 px: dx/dy 3840 at 8192² accepted, 3840.01 refused — QA residual control `D1_worst_accepted_8192`, found by the QA-final run against `c7ac979`); messages print the refused value (never "256 px … limit 256 px") | Q1c (QA case blur 120 @ 8192² accepted; offset rows) |
| O2 | **Fixed (code aligned with the documented status).** `subtitle.v1` `Shadow` has no maximum for `dx`/`dy`/`blur`, so every finite value is schema-valid; the I02 model range (±1e300) returned `BBF_E_ARG` beyond it. Now any schema-valid value the engine cannot render is `BBF_E_UNSUPPORTED` (1e300, 1e301, 1e308, −1e308), never ARG; ARG stays for schema violations (negative blur, wrong type). An interim documentation-only resolution in this pass was withdrawn after QA's residual control `D1_blur_inf_like_1e308` (QA final 1 001-case run 48582537495) showed the split contradicts the contract | Q1c; QA D1 control |
| E1 | **Closed.** QA-copy gate accepts a checker FAIL only when it is an owner-dispositioned residual listed with its reference in `qa_validation/DISPOSITIONS.json` (currently only L1 `D2R1_rt_literal`/`roundtrip_exact`). Root cause: copied QA PM target pointed at the QA branch path (V8). Windows QA job now gates on every required step; check job fails on missing/empty PM evidence (BLOCKING NOT_RUN), any PM FAIL, or any unexecuted case. Main workflow already gated outcomes; new steps (product host, semantic, negative control) are in its gate. Historical run 48406171455 annotated, not rewritten | workflows; TEST_EVIDENCE §I02.2 annotation |
| L1 | **Documented** (§4) | — |
| D1 / F8 | **Implemented as accepted.** Active Word (template `states.active`) and Semantic Emphasis (`CueWord.highlight` → `states.highlight` bound to `Style.highlight`) are independent; deterministic coincidence rule §3. No frozen schema or immutable template changed. UI requirement (separate Active Word / Emphasis controls, FA/EN "accent" label) is a Studio item, not engine | SEM4 (original FAIL kept: `linux_selftest_SEM4_original_FAIL.txt`; the interim weakened assertion is withdrawn: `..._weakened_assertion_PASS_superseded.txt`) |

## 3. D1 coincidence rule (deterministic)

For a word that is both the active word and semantically emphasised, the style overlays are applied as
`emphasis → active` (question/price overlays keep their place after the timing state). Every property the active state
sets is therefore exactly what a non-emphasised active word shows (**the active word stays visually distinguishable**:
the frame is byte-identical to the same frame without emphasis), emphasis properties the active state does not set still
apply, and the word shows its emphasis styling whenever it is not active. Emphasis on another word never changes the
active word; changing `Style.highlight` changes only emphasised words (**independently controllable**). Upcoming/past
words are unchanged (timing state, then emphasis). Why the first SEM4 failed: the I02 compositor applied the emphasis
overlay after the active state, so the emphasis fill replaced the active fill on that word (active stroke only) — an
accidental order, not the accepted D1 behaviour. No golden document carries `highlight`, so no golden frame changed.

## 4. SRT interpretation and import limitations (L1)

- **Export (`export_srt`)**: word text is written literally; SRT has no escape mechanism. Text such as `<b>…</b>`,
  `<i>`, `<font …>` or `{\an8}` is therefore interpreted as formatting by most SRT players and displays differently from
  the document. Line-structure controls become spaces, a whitespace-only line gets U+200B, and `-->` stays literal except
  in a timing-shaped text line (F2-R1). Emphasis, highlight colour, template animation, outline/shadow/background are
  **not** represented in SRT (ASS/VTT carry what they can; VTT escapes `& < >`).
- **Import (`import_srt`)**: `<i> <b> <u> <font …>` tags (and closing forms) and `{\…}` override blocks are stripped,
  lines are trimmed and limited to 500 code points; all other text (including `<` not forming one of those tags) is kept.
  SRT carries no per-word timing, emphasis, highlight, styling or position, so none is recovered (imported words carry
  emphasis 0 / highlight false). Encoding (`utf-8` | `auto`): a UTF-8 BOM is skipped; with `auto`, a UTF-16 LE/BE BOM
  selects UTF-16, otherwise valid UTF-8 is read as UTF-8 and anything else as Windows-1256; byte sequences that cannot be
  decoded are replaced and the affected lines are reported, never silently dropped.
- A round trip SRT → document → SRT is exact for plain text; text containing literal markup is not preserved through
  import (the tags are removed). Editor/export help must disclose this (owner disposition IQA02 L1).

## 5. Issue #69 dispositions

| ID | Disposition |
|---|---|
| Rules-only default, private | **Adopted.** `bb.subtitle` declares `semantic_rules` only; the component is linked in its Rules-only variant (no model, no plugin, no runtime, no dynamic loading; `bbsem_model_none.c`). Provider `model` → host refuses before the engine (`BBF_E_UNSUPPORTED`: feature `semantic_model` not declared; P08) and the engine itself returns `BBF_E_UNAVAILABLE` (SEM3). `auto` → Rules with the reason in the result message. **No public `semantic@1`.** |
| Projection digest v2 | **Preserved.** `bbsem-projection-v2` computed by the component; compose reports it; equal to the component's own digest of the same transcript JSON (SEM1) |
| Manual overrides | **Preserved.** Overrides are applied after the provider and never overwritten; per-field validation (emphasis 0..1, highlight boolean, break_after boolean/0–2, duplicates refused); orphan overrides reported; `break_after` override closes the cue; provider `off` applies overrides only (SEM2) |
| N1 | **Closed** — generated `transcript-fa.json.out.json` not in the adoption tree; `contracts/` unchanged |
| N2 | **Closed** — JSON escaping fixed; Windows `json-probe` regression (backslashes, quote, tab) |
| N3 | **Closed** — J-SEMANTIC TEST_EVIDENCE rows annotated (149/170; QA4 ≥ 10× both inputs at 4 threads, ≤ 110 %, QA3-C3), CORRECTIONS.md entry |
| Optional model | Out of scope and untouched (no threshold/weight/branch change) |

## 6. Mapping onto the frozen document (no schema change)

`CueWord.emphasis` = final emphasis (0 when unavailable); `CueWord.highlight` = final highlight; Rules break
recommendations do not change grouping (only user `break_after` overrides do), so a request without overrides groups
exactly like the semantic-absent document. Without `input.semantic` the output is the unchanged I01/I02 document
(P03b, SEM1). Provenance (provider, rules version `bbsem-rules-1.0.0`, component iface 2, projection digest v2,
override counts) is in the result message, since the frozen document has no member for it.

## 7. Remaining gates (unchanged, not part of this work)

CR-002/N-12 final combined acceptance; IR-01–IR-06 product items; FriBidi LGPL licensing; production signing and the
production trust store; runtime trust (D4/N-12); render@1; product activation; GPU; optional Semantic model activation
(F2/F4/memory). Studio: separate Active Word / Emphasis controls and the FA/EN accent label (D1 UI); SRT help text (L1).

## 8. Identities and evidence

See TEST_EVIDENCE_ADOPT01.md (filled from the CI runs: candidate SHA, run ids, artifact ids/digests, DLL and package
hashes, selftest/product-host/QA-copy/negative-control results).
