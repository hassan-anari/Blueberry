# I-SUBTITLE — PH06-I02 remediation of the independent Subtitle QA findings (F1–F8)

Status: **IN PROGRESS** (plan checkpoint). PR #51 stays Draft. No merge, activation or deployment.

## Frozen inputs
| Item | Value |
|---|---|
| Branch / PR | `phase06/subtitle`, Draft PR #51 |
| Start HEAD | `02c191e5e6a503ffecd153a281ededa89c80cf36` (docs-only on top of executable source `9e4c1d3f8f017f699bd9bb7088b4d1c106c4dc5b`) |
| QA PR / branch | #57, `phase06/qa-subtitle` (QA-owned; not modified by this task) |
| QA final HEAD | `f8400acb0894fc3d9288297c5431486ad1f10192` (REVIEW.md, HANDOFF.md, evidence) |
| QA executable source | `883e36aa12895a2b03358e4ab054f1f69d9c1739` (harness copied from this exact revision) |
| QA run / artifacts | 48389180892; Windows evidence 16326578864; report 16329395910 |

## Plan
| Finding | Severity | Remediation |
|---|---|---|
| F1 | Critical | Documented engine limits for every rendering parameter that drives memory/time (shadow blur, shadow offset, outline width × scale, glow radii from templates); checked size arithmetic and allocation failures in the compositor; out-of-limit values refused with `BBF_E_UNSUPPORTED` (truthful, never clamped silently) |
| F2 | Major | Format-specific serialisation for ASS and WebVTT: font family and every user-controlled string validated/escaped per format; refuse values a format cannot carry safely (`BBF_E_UNSUPPORTED`); independent parsers in the regression tests |
| F3 | Major | Pinned template not installed / removed / wrong version → `BBF_E_NOT_FOUND`; SHA mismatch stays `BBF_E_VERIFY`; no fallback to default style |
| F4 | Moderate | `Cue.words` `minItems 1` enforced in the shared document validator; non-null `style_override` refused by every export and render |
| F5 | Minor | Checked µs arithmetic in compose; predictable range overflow → `BBF_E_UNSUPPORTED` |
| F6 | Minor | Bounded cancel/deadline polling inside the expensive rendering loops (glyph rasterisation, blur passes, compositing rows) |
| F7 | Minor | Top-center placement from the actual ink bounds of the first line |
| F8 | Minor | Absent/null/value precedence applied uniformly to template-provided outline, shadow, background (pill) and highlight; coherent foreground when a background is disabled |

Details, dispositions and evidence are filled in as the work lands (sections below).
