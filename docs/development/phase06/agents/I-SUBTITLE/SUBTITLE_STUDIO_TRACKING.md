# I-SUBTITLE — Subtitle Studio tracking record (finite)

Created by PH06-IJ-INT01 from the QA03 Subtitle Studio handoff (`qa/phase06/subtitle/ADOPTION_REVIEW.md` §8, PR #57),
Issue #68 (D1/F8, L1) and OWNER_DISPOSITION_IQA02.md. This list is **closed-ended**: Subtitle Studio is done when every
item below is DONE, or explicitly re-scoped by the owner with a recorded decision. Adding an item requires an owner
decision recorded here. Nothing in this record is started by PH06-IJ-INT01: no Studio work, no model provider, no
activation.

Baseline facts: `bb.subtitle` **1.1.0** (zip `ac5dd636…10c9`, manifest `d30b4706…317b`, DLL `05a79857…c3afc3`)
provides `subtitle@1` only. Semantic analysis is private Rules (digest v2). The model provider is refused (host
`BBF_E_UNSUPPORTED`, engine `BBF_E_UNAVAILABLE`). Templates come from `bb.tpl.core` 1.0.0, fonts from `font.base` 1.0.0.

## Acceptance matrix (required for every SS item)
Every item is accepted only with evidence in **all four configurations**: EN / LTR Light, EN / LTR Dark, FA / RTL Light,
FA / RTL Dark. That means real-window screenshots plus the item's functional check per configuration, mirrored layout
and correct bidi in FA/RTL, and contrast and state colours checked in both themes. A configuration that is not run makes
the item NOT DONE.

| ID | Item | Owner | Exit criterion | Status |
|---|---|---|---|---|
| SS-01 | Transcript editing | TBD | Text edits keep word ids; edits re-run Rules analysis through the private path; undo/redo; edited document validates against transcript.v1; product host compose reflects the edit | OPEN |
| SS-02 | Word timing | TBD | Per-word start/end editing with monotonic, non-overlapping bounds inside the cue; invalid timing refused with a message; seek/preview at the edited times matches compose output | OPEN |
| SS-03 | Override preservation | TBD | Manual emphasis / highlight / break overrides are shown as overrides, win over Rules and survive re-analysis (SEM1/SEM2, P03 behaviour on the product path); orphaned overrides (word removed) are reported, non-blocking | OPEN |
| SS-04 | Active Word control (independent) | TBD | Control bound to the template's `states.active`, independent of SS-05; toggling it never changes emphasis; coincidence rule visible in preview (active style while spoken, emphasis after) | OPEN |
| SS-05 | Emphasis control (independent) | TBD | Control bound to `Style.highlight`: absent = template, null = off, value = colour; independent of SS-04; terminology agreed, including the FA accent label (Issue #68 D1) | OPEN |
| SS-06 | Template / style selection | TBD | Lists installed `bb.tpl.core` by exact version + content pin; missing → "not installed" (NOT_FOUND), altered → verification error (VERIFY); never substitutes another template | OPEN |
| SS-07 | Preview | TBD | `render_preview` via the host; BUSY, UNAVAILABLE and VERIFY are shown distinctly; preview frame equals the export render for the same time | OPEN |
| SS-08 | Export (and import) | TBD | SRT / ASS / VTT export through the host; SRT import; output validates against contract v1; errors surfaced truthfully | OPEN |
| SS-09 | L1 help text in Editor **and** Export | TBD | Shown in both places, EN and FA: "SRT keeps plain text only. Styling tags such as <b> are removed when an SRT file is imported, so formatting does not survive an SRT round trip. Use ASS to keep styling." (FA translation reviewed by a Persian speaker) | OPEN |

Not in this record (separate gates, unchanged): Semantic model provider (not in the V1 UI; PH06-J-MODEL02 / Issue #69),
render@1, FriBidi licensing, production signing, N-12 activation, product acceptance.
