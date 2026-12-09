# I-SUBTITLE — PH06-I02 remediation of the independent Subtitle QA findings (F1–F8)

Status: see HANDOFF.md. This table preserves the historical author remediation record. Subsequent independent QA #57 and owner disposition supersede its F7 and F8 conclusions: F7-R1/O1/O2 scheduled for Subtitle adoption, F8 interpretation accepted, E1 evidence corrected; see OWNER_DISPOSITION_IQA02.md and #68. PR #51 stays Draft. No merge, activation or deployment.

## Frozen inputs
| Item | Value |
|---|---|
| Branch / PR | `phase06/subtitle`, Draft PR #51 |
| Start HEAD | `02c191e5e6a503ffecd153a281ededa89c80cf36` (docs-only on top of executable source `9e4c1d3f8f017f699bd9bb7088b4d1c106c4dc5b`) |
| QA PR / branch | #57, `phase06/qa-subtitle` (QA-owned; not modified by this task) |
| QA final HEAD | `f8400acb0894fc3d9288297c5431486ad1f10192` (REVIEW.md, HANDOFF.md, evidence) |
| QA executable source | `883e36aa12895a2b03358e4ab054f1f69d9c1739` (harness copied from this exact revision) |
| QA run / artifacts | 48389180892; Windows evidence 16326578864; report 16329395910 |
| First remediation source (superseded) | `5919ce01b6a88fc068d529f45fe4fc5f8e5f2020` (engine package `bb.subtitle` **1.0.1**; `font.base` / `bb.tpl.core` stay 1.0.0, byte-identical) |
| **Tested executable source** | `6e6747caad0d2dc36b2becf9b9a58ee7e73bacf6` (`bb.subtitle` **1.0.2**: F1–F8 + F2-R1); author run 48404629407 / artifact 16336091584; validation run 48406171455 (869/869, PASS 2 127, FAIL 0, INFO 45) |

Read before changing anything: QA REVIEW.md, HANDOFF.md, evidence of run 48389180892 (`qa_report_nonpass.txt`,
`native.txt`, `pm_probe.txt`, the F1/F2/F3 request and output files), the six I-SUBTITLE documents.

## Finding dispositions
| ID | Sev. | Root cause (confirmed in source) | Remediation | Author regression | Disposition |
|---|---|---|---|---|---|
| F1 | Critical | `box_blur` radius `lroundf(blur·em/2)` unbounded, `W*H` in `int`, unchecked `calloc`, O(r) per pixel; Style blur/offset accepted up to 1e300 and converted to `float` (inf) then `int` | Documented engine limits (SUBTITLE_ENGINE §4.1) checked on the scaled Style values at scene creation and on every effect radius at draw time (template-driven too) → `BBF_E_UNSUPPORTED`; running-sum blur with identical integer results; checked `size_t`/`int64` sizes and every allocation; float clipping before int conversion in compositing; PNG encoder streams (no second frame). Also found and fixed: 255-byte word buffer and 8192-code-point cue buffer silently truncated long text | Q1a (B01–B08 + font 4/outline 64: refusals in < 1 ms, no file; 8192² font 512 outline 64 renders), Q1b (64 × 200-letter cue: all words, 200 glyphs each) | **Fixed** |
| F2 | Major | `font_family` printed raw into the ASS `Style:` line and the WebVTT CSS string | ASS: families with `,`, controls, leading `@`, leading/trailing whitespace refused (`BBF_E_UNSUPPORTED`), others verbatim (Persian preserved); VTT: CSS string with hex escapes (value exact for CSS); all formats: line-structure controls in cue text → space, whitespace-only line gets U+200B; SRT `-->` literal except in a timing-shaped line (F2-R1). Reviewed the other emitted metadata: template id/version (pattern-restricted), cue ids (pattern), numbers — safe | Q2a (QA's two injection families + `@` + Persian name; own SRT/VTT parsers, libass), Q2b (controls, U+2028, `-->`, blank word, markup) | **Fixed** |
| F2-R1 | (regression of the F2 fix) | Author extension of F2 wrote every SRT `-->` as `--`U+2060`>`; validation run 48400516176 failed `X_srt_mixed/srt_content` and `X_rt_import/roundtrip_text` (output `x_mixed.srt` cue 5: `--⁠>`; imported text differs). Not a harness defect: both PASS in QA run 48389180892; SRT has no escape and the arrow in a text line is not structural once blank lines cannot occur | SRT text literal; U+2060 only in a timing-shaped text line (`-->` + digit-separator-digit); author SRT parser now flags timing-shaped text lines instead of any `-->` | Q2b (injection still one cue), Q2c (literal kept, exact through `import_srt`; timing-shaped neutralised) | **Fixed** in `6e6747c` (`bb.subtitle` 1.0.2); validation 48406171455 PASS |
| F3 | Major | `bbs_find_template` → 0 (not installed) rendered without template | Not installed / removed / other version → `BBF_E_NOT_FOUND`; SHA mismatch stays `BBF_E_VERIFY`; explicit default style = built-in `bb.static-builtin@1.0.0` pin (separate path, exact SHA, no params, never a fallback); resolution unchanged otherwise (no trust bypass; IR-04 host resolver remains the coordinated requirement) | Q3a (P03/P04/P06 + built-in pin cases), Q3b, C02; CI: real `bbf_pkg_remove` / re-import of `bb.tpl.core` around `bbsub_harness pinprobe` (installed OK → removed `BBF_E_NOT_FOUND` → re-imported identical frame) | **Fixed** |
| F4 | Moderate | (a) `style_override` refused only by `export_ass`; (b) `Cue.words` `minItems 1` not enforced | (a) every export + render_preview; (b) shared validator (all operations) | Q4a | **Fixed** |
| F5 | Minor | last cue `start + min_cue_us` > 2^53−1 caught only by the self-check (`BBF_E_INTERNAL`) | explicit check → `BBF_E_UNSUPPORTED` with the cue and value; words/timings untouched | Q5a | **Fixed** |
| F6 | Minor | cancel/deadline polled only between stages; PNG encode a single `compress2` | bounded polling inside rasterisation (per glyph), blur and compositing (per row), PNG (per 64 rows), write (per MiB); partial bitmaps never cached; status/cleanup/atomic publication unchanged | Q6a (4096² heavy preview, cancel at 25/50/75 %, deadline 50 ms; contract target 250 ms from `bbf_interop_v1.h`, not a new threshold) | **Fixed** (latency in TEST_EVIDENCE) |
| F7 | Minor | top placement used the nominal line box; marks above the ascent reached 5–6 px above the safe top | `top_center`: cue moved down by the measured ink overshoot (glyph coverage + static outline/shadow/background extent); other anchors unchanged (golden frames unchanged) | Q7a (portrait + landscape, 3 anchors, harakat/hamza/tanwin text) | **Fixed** |
| F8 | Minor | Style null/value applied to base style only: word-pill `active_color` kept, state overlays kept stroke/shadow, pill-paired dark text stayed when the pill was removed | Uniform rule (COMPOSITOR §4 table): null clears base + every state overlay of that effect; background value replaces every background colour; background null also removes the pill-paired foreground. Clarified: Style `highlight` governs `states.highlight` (CueWord.highlight words); the active-word state is template animation | Q8a (animated-pill absent/value/null, word-pop highlight absent/value/null, outline null/value) | **Fixed** for the members QA measured; **interpretation open** for the delta review: with `highlight: null` `bb.outline` still paints the *active* word #FF4D6D (1 457 px in validation output `s_bb.outline_null.png`; QA's check measures green/magenta only). Author reading: active-word state = template animation, Style `highlight` = `states.highlight` (CueWord.highlight). See TEST_EVIDENCE §I02.4 |

## Golden frames
Unchanged (also at `6e6747c`, run 48404629407): V02 18/18 against `tests/golden/windows-x64.json` (Linux dev and Windows CI). The ink fit is applied to
`top_center` only; bottom/center keep their placement; the built-in pin renders the old fallback's frames.

## Package versions
`bb.subtitle` 1.0.2 (executable bytes changed twice: 1.0.1 at `5919ce0`, 1.0.2 at `6e6747c`; 1.0.1 is superseded, never activated). `font.base` 1.0.0 and `bb.tpl.core` 1.0.0 are unchanged; CI gates that
their archives and manifests are byte-identical to the PH06-I01 publication (`--data-source-sha 9e4c1d3…`).

## Contract / ABI
No change to `contracts/`, `include/`, `src/` (root), schemas or the module ABI. `bbsc.h` (internal compositor interface,
not a contract) gained `bbsc_scene_render_ex`, `bbsc_png_encode_ex`, `bbsc_builtin_template_json` and limit constants.
IR-01…IR-06 remain proposals; runtime trust, FriBidi licensing and production-signing gates unchanged.

Evidence: TEST_EVIDENCE.md (PH06-I02 sections). Harness adaptations: CORRECTIONS.md.

## Gates kept open
IR-01…IR-06 (proposals), host asset resolution (IR-04), FriBidi LGPL distribution, production signing (fixture test key
only), runtime trust, production activation. No change to `contracts/`, the QA branch `phase06/qa-subtitle` / PR #57,
or shared contracts; no force-push, no merge.
