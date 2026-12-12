# PH06-SS-I03 — Final Subtitle functional and persistence closure (author record)

Continues PR #93 from executable `82f1c41e` / records head `4f71889d`, against FINAL-SUBTITLE-STUDIO-DELTA-VERDICT
(comment 7606800501), QA02 run 48689708452, Media PR #101 CF-1..CF-3, PR #115 shared transcript contract candidate
(head `0f2baeff`, NOT ADMITTED) and the promoted Shared UX foundation `d41a7017`. QF-1..QF-6 are accepted and were not
re-implemented. Engineering configuration (`BB_ENG_SUBTITLE_STUDIO=ON`, TEST trust) only; nothing admitted or promoted.

## A — QD-1 template selection (closed)

Root cause: the I02 inspector tile drew its sample frame with `cui_canvas_ex`, which CUI ALWAYS marks interactive
(`CUI_IF_DRAG`). The pointer hit-test (`cui__compute_hot`, topmost interactive node) resolved a click inside the frame
to the canvas, so the card never saw it; its accessible node (annotated with id 0 = last widget = the canvas) pointed
QA02's click exactly there. Fix: the frame is a plain box + image (no interactive node); the card is the tile's only
interactive node and its accessible node is annotated with the card's own id. SUB-03 (`bb_template_tile`, BB-UX02) was
not broken by itself: QA02 Q051 failed as a consequence of Q050 (the pin never left `bb.outline`, so the outline tile's
pane showed "In use" and no "Use").

Executed by real CUI input on the shipped page (never `bb_ss_set_template`):
U200 negative control (the I02 tile shape loses the frame-centre click, the I03 shape receives it — the guard detects
the defect), U201 inspector pointer click, U202 click on the sample frame itself, U203 keyboard (Tab from the word
editor to the tile, Enter), U204 SUB-03 tile click opens its own detail, U205 SUB-03 Use; each checks the displayed
tile's exact id + version + SHA-256 pin and a rendered preview. Windows: all PASS (U203 in 16 Tabs).

## B — transcript_ref persistence (IB-1, IB-2, IB-3 closed on the consumer side)

`src/ui/bb_ss_tref.c` implements TRANSCRIPT_REF.md section 3 (R0..R12 in normative order, status AND reason), section 4
(reassembly) and section 5 (edits), digests on the stored text with the core JCS canonicaliser. The project document is
`blueberry.subtitle_project.v1` with `transcript_ref` + `edits` + `overrides` (the 12 schema members, nothing else);
compose maps it to the unchanged `subtitle@1` request.

| Requirement | Behaviour | Evidence |
|---|---|---|
| Reuse the Media document, no copy (IB-1) | handoff writes ONE document (the project); `transcript_ref.parts[0]` is the Media document with its exact revision digest | U150–U153, U156 |
| Original content + source identity kept | same content item; word ids, absolute times, source, engine, transcript_id kept; Media document byte-identical | U150–U153, U157 |
| Re-import opens the existing project (IB-2) | the project of (content_id, transcript_id) referencing the same documents is reopened; nothing written; also for a repeated file import | U158, U167 |
| Edits and overrides separate from the source | word-level `edits` (text, timing, deleted) and overrides live in the project; the transcript document is never written by a save | U157, U084 |
| Verify every part and digest before opening | R0..R12 on open; a tampered stored row is refused (`revision_tampered`), the reason shown, nothing opened; restored bytes open again | U159b–U159d, shared fixtures C.* |
| Never open a range part as a project (IB-3) | a handoff of one range part (other documents of the same transcript with disjoint ranges) is refused `long_gated`; a long file import is refused `long_gated` | U160–U162 |
| Ambiguous / incomplete / tampered refused, nothing written | competing body under the same transcript_id: `source_ambiguous`; reference with a gap: `range_gap`; storage fault on the project write: rolled back and read back | U159, U165, U166 |
| File imports atomic | content + registration + ONE transcript document + project in one transaction (QF-1 path, U022a–e unchanged) | U022a–e |
| Previous engineering records read-only | D-SS-01 A (`subtitle_compose_request.v1`) and D-SS-02 parts projects are recognised by shape, listed "Read-only", open for viewing, Save refused (`legacy_record`), never rewritten, migrated or deleted | U168, U169, U169b |
| Long-transcript editing NOT enabled | a reference of more than one part is verified (completeness, word count, compose digest) and then refused `long_gated` with nothing written; the D-SS-02 parts writer is removed | U163, U164 |

Shared conformance (`ss_tref_conformance`, PR #115 fixtures vendored verbatim, git blob identity checked against PR #115
in CI): every jcs.json vector, every store.json computed digest, all 25 cases.json outcomes (status AND reason), all 7
projects.json verdicts and all 5 edit_cases — 58 items, 58 PASS on Linux x64 under ASan + UBSan and on Windows x64.

## C — integration and presentation (IB-4, IB-5 closed)

* Forward-integrated onto the promoted `phase03/integration` `d41a7017` (Shared UX foundation PR #109 + Calendar W03-A):
  conflicts in `src/ui/bb_shell.c` and the i18n catalogs resolved by keeping both sides.
* Competing implementations removed: the Studio's own rail rule (`bb_ss_editor_rail`) and title bar (`bb_ss_topbar`
  part 0). The rail is the foundation's (`sidebar_collapsed_now`, focused editor SUB-02); the page context is the
  foundation's crumbs (`bb_shell_context`: Projects > project); the Studio keeps only its header actions
  (`bb_ss_header_actions`, beside Content / Calendar). Portrait previews and the accessibility annotations are unchanged.
* FA digits (QF-7): " · " beside Persian digits read as zero; in FA it becomes the Persian comma ("۲۱ واژه، ۲ زیرنویس").
* Destination caption (C-3): its own LTR paragraph. Start field (C-4): Start and End stack in a narrow inspector.
* Stale tile error (QA02 observation): a sample frame the renderer cannot draw no longer writes the project's `err`.
* C-1 executed: scheduled (U170), published (U171), deleted (U172 — this found a real I02 defect: the tombstone check read
  a `deleted` member that the storage envelope does not have; it is `deleted_at`), viewer role = forbidden (U173),
  unconfirmed role = permission_unknown (U174), linked approved content (U175: the edit demotes to review and the client
  writes no approval; `linked_approval_unavailable` is the storage answer to a client approval, which the Studio never
  makes, so it is not reachable from a Studio save). U173–U175 link the workspace and run in the headless suite only (the
  link is permanent and would alter the Win32 captures).
* C-2 executed: EN-Light and FA-Dark tile pointer + word keyboard apply (U206/U206b, U207/U207b).

## Case-count conventions (corrected, no inflation)

`ss_studio_ui` prints one `CASE` line per STEP. A "checks" figure (e.g. I02 "193/0") counts every assertion including
fixture CHECKs and is NOT a case count. I02 records: 193 checks, 178 CASE lines, 121 unique case ids (QA02). QA01 ran
37 probe cases (28 run + 9 reopen), 0 fail — the I02 text "35/0 + 16/0" was a reconstruction and is corrected in
I02_REMEDIATION.md. I03 figures below are CASE lines and unique ids, separately; `U10x` repeats are rendering variants.

## D — verification

Candidate `5981aa85`, run 48754236215: Windows `ss_tref_conformance` 58/0, `ss_studio_ui` 204 CASE lines (147 unique ids) 0 FAIL, 235 checks; Linux ASan+UBSan+LSan 203 CASE lines 0 FAIL, 0/0/0 reports, fixture identity verified; storage fault injection U022a–e, U080, U166; shared gates green. Details in HANDOFF.md (I03 status). MA-06 D1: MA06_D1_PLAN.md (prepared; blocked on the producer's
forward integration onto `d41a7017`).

Preserved, not claimed: render@1 (burn-in, preview = export), FP32 semantic model (not enabled), physical DPI tests,
package recovery from preservation artifact 16431312166 (Issue #89), signing, renderer capability `effect.behind_subject`
(2 templates "Needs a newer renderer"). No engine change, no contract proposal, no limit change, no package rebuild.
