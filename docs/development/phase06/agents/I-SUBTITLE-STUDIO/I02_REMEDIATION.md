# PH06-SS-I02 — Subtitle Studio final product remediation (record)

Branch `phase06/subtitle-studio` (PR #93, Draft, do not merge), continued from `08eb3b8779d23063ad02490daf77a6ee2016b2ff`.
Engine, contracts and package bytes unchanged: `engines/**`, `contracts/**` and every `bb.subtitle` / `bb.tpl.core` /
`font.base` byte are untouched; the accepted `bb.subtitle` 1.1.0 identity is re-verified by every Windows run.

## Inputs (exact)
| Input | Identity |
|---|---|
| Candidate start | `08eb3b8779d23063ad02490daf77a6ee2016b2ff` |
| Promoted baseline | `phase03/integration` `d16969a004…` (merged in, no conflicts: cp0 `75aaa9c9`) |
| Shared UI foundation | PR #109 `ux/ux02-shared-foundation` `b668ae8d2caed5874ac3966f19f64f769928e094` (merged as its SHARED_UI_HANDOFF instructs; i18n additive key union: cp1 `3cd804a9`) |
| Independent functional QA | PH06-SS-QA01, run 48662501504 (`phase06/qa-subtitle-studio` `e828997d`, probe 37 cases = 28 run + 9 reopen, 0 fail, suite 141/0 checks; I03 correction: "35/0 + 16/0" was the author's reconstruction, the QA01 verbatim report says 37 cases — QA02 verdict A) |
| Design delta | `qa/ux01/SUBTITLE_DESIGN_DELTA.md` (PR #106 @ 54170913): ACCEPTED WITH CONDITIONS, M1–M5 |
| Media | PR #101 `54a7164d`, `TRANSCRIPT_PARTS_PROPOSAL.md`, #93 comments 7599516107 / 7600055308 |
| Durability | preservation artifact 16431312166 (Issue #89) |

**Note on QF-1…QF-6.** The QA01 verdict text with the QF identifiers is not in the repository (QA branch, run artifacts
and PR/issue comments were searched). The findings are mapped from the remediation order's own wording; each row says
which defect in `08eb3b87` it is. If the QA wording differs, the row's evidence still shows the behaviour.

## A / B — findings and dispositions
| # | Defect at `08eb3b87` | Fix (`src/ui/bb_subtitle.c` unless stated) | Regression |
|---|---|---|---|
| QF-1 | Import wrote content item → asset → source transcript → project as four independent commits: any later failure left an orphaned content item / asset / transcript | One storage transaction (`bbf_tx_begin/commit`) around all import writes; on failure rollback, then the Studio **reads back** that nothing exists (`import_rollback` 1 = verified, −1 = not verified, shown) | U022a–U022e (real failure at asset, source transcript, project head, project revision: entity/revision/asset/outbox counts unchanged) |
| QF-2 | Save was refused only for NOT_FOUND/VERIFY; with the pin state UNKNOWN (catalog not read / stale) it saved an unverified template identity | `pin_verify_now()`: before every save the pinned template is read **now** through a verified lease of the installed pack; exact id + version + SHA-256 or no save (`template_missing` / `template_changed` reason) | U114, U116b |
| QF-3 | `bb_ss_test_fail_next()` (pre-storage hook) compiled into every engineering `blueberry.exe` | Hook and `g_fail_next` removed. The suite injects **real** storage failures through its own SQLite connection (triggers raise inside the store's own INSERT/UPDATE in its transaction) | U022a–e, U080/U080b |
| QF-6 | No Content Domain stage policy in the Studio: saves to approved content demoted it silently; published/scheduled refusals surfaced as a raw code | Stage read on open, about twice a second and after each save; published / scheduled / deleted → Save disabled with the localized reason; approved → warning before, "moved back to review" after; every storage refusal reason (`published_content_protected`, `publication_active`, `permission_unknown`, `forbidden`, `linked_approval_unavailable`, conflict, too large, storage) localized EN/FA | U087, U088, U080b |
| QF-4 | Word editor Apply = `set_text` + `set_timing` → two undo steps; a refused timing still applied the text | `bb_ss_apply_word()`: text + timing validated together, all or nothing, ONE undo step; Enter in the text field is the same Apply | U035–U039b |
| QF-5 | Style controls sent size + fill + outline + anchor together: changing one reset the outline to a fixed 4 px black and the fill to the select's stale index; Active Word replaced all template params; no-op changes recorded undo steps | Per-property setters (`bb_ss_set_font_size/fill/outline/anchor`), outline off→on restores the same object, Active Word changes only its parameter, no-op guards on every setter (template, overrides, style); one phantom edit after import (slider snapping a template-derived size) fixed | U024b, U072–U078 |

Preserved: exact-base saves (U081, U085/U086), verified pins and pin release read back (U080/U081/U082), authority —
the Studio never bypasses storage; authority/stage refusals are storage's own (W02-I02 `bb_stg_policy`).

## C — design delta M1–M5
| # | Disposition |
|---|---|
| M1 | Inspector picker: 2 columns, the **engine's own** sample frame per template (`render_preview` of a fixed Persian sample, cached by template id + version + SHA-256 + engine version in the workspace; no re-render on a second catalog read), full name wrapping, never cut; SUB-03 uses BB-UX02 `bb_template_tile`. Two templates need capability `effect.behind_subject` the accepted renderer 0.2.0 lacks: shown "Needs a newer renderer", truthfully (U029, U029b) |
| M2 | Build/version chips, `ID w…`, sha256 lines, `bb.*` ids, `Style: bb.outline`, `r5`, schema names: removed from product chrome; display names and "Version N"; ids/hashes/versions in collapsed BB-UX02 `bb_details_*`. One "Engineering build" chip remains (engineering configuration only, as the delta allows) |
| M3 | Export paths in text through `bb_fmt_path` (LRI…PDI, bytes unchanged); the destination field laid out LTR in both locales. Remaining (shared): the editable text-field paragraph direction rule stays with PR #67 (dependency) |
| M4 | `bb_layout_editor_rail`: the Studio editor draws the sidebar as a rail below 1600 px (saved user setting untouched; gated hook in `bb_shell.c`); preview column ≥ 300 px. At 1280×720 the 9:16 frame is height-bound (timeline ≥ 150 px by spec) |
| M5 | Cause: the Studio's **style mapping**, not the engine: new projects carried a fixed opaque white fill + 4 px black outline that the engine draws OVER the template ("resolved Style wins"), so Outline Typography's active word became a solid blob. New projects now start from the template's own look (template fill, size, weight; outline / shadow / background ABSENT = the template's); template changes move only members still at the previous template's default (U078). **No new template package identity is needed**; none is proposed |

Also: L3 (duplicate "No emphasis" chip), L5 (Word section collapsible). Not changed: L1 ruler steps, L2 (the SRT/L1
notice stays in the Editor: SS-09 requires the disclosure there), L4, L6.

## D — Media interoperability
See [STORAGE_DECISION_D_SS_02.md](STORAGE_DECISION_D_SS_02.md): `bb_ss_import_transcript(content_id, doc_id)`,
same content item, ids/times/provenance kept, nothing registered (U150–U155); long transcripts as range parts with a
verified manifest (U160–U165); one shared representation with Media; D-SS-01 / D-SS-02 pending formal admission, no
migration, no schema file.

## E — artifact durability (Issue #89, reused)
`phase06-subtitle-studio.yml` kit job: downloads **only** the preservation artifact 16431312166 (run 48600409408, head
`c257f3d4`, outer digest `cd1ee04618079d36ed25449bae5f52791b0e49cec093cd10c8894984b84be5c8`, expires 2027-03-10),
verifies the exact inner original artifacts (`phase06-subtitle-windows-x64-1.artifact-16424446582.zip` =
`d92e35132517f2d31dd26b2baf16fdc92912eb5e7550705433d9ea99815622f2`, QA03 evidence 16427347964 =
`a9ab9272df1fb1e5e5ee4632f060ec0e418dfaeac59b10d078f0f9e6da72feb6`, and the bundle's own SHA256SUMS), then every package,
manifest, signature and `bb_subtitle.dll` identity as before. The original 16424446582 (expires 2027-01-09) is no longer
downloaded by this branch. Issue #89's remaining items (archive / FriBidi route before 2027-03-10, or the 90-day
re-preserve by 2027-02-24) are unchanged and tracked there.

## F — verification
Linux headless (arm64 local): `ss_studio_ui` 188/0; ASan + UBSan + LSan run (one real leak found and fixed: the save
path re-printed the document over the planned one). CI: see HANDOFF (Windows functional + Win32 visual, Linux
sanitizers job, shared gates) on the final candidate.

Gated and unchanged: render@1 (burn-in, "preview equals export"), optional FP32 semantic model (not enabled, shown
unavailable), Media operations (video/audio/playback/import video shown "needs the Media engine"), production signing,
N-12 activation.
