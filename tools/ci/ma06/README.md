# MA-06 dependent patch for PR #93 (Subtitle Studio) — prepared by PH06-MA-I02-CONT, NOT pushed to #93

`pr93_ma06_import.patch` is applied **only** inside the throw-away combined tree that the `phase06-ma-i01` Windows job
builds (`tools/ci/ma06_merge.py`: merge of PR #101 with the pinned PR #93 head `75aaa9c92804a660db9da1e2f26697f517aff3b4`,
then this patch, nothing committed). It is offered to the PR #93 owner as the exact change MA-06 depends on; whether and
how it lands on `phase06/subtitle-studio` is that owner's decision. The job also records whether the patch still applies
to the branch's current head (`ev/ma06/patch_on_current_head.txt`; `3cd804a9` only adds the UX02 shared UI foundation
and does not touch `bb_subtitle.c` / `bb_subtitle.h`).

Files: `src/ui/bb_subtitle.c`, `src/ui/bb_subtitle.h` (PR #93 code). Findings it addresses (PR #93 at `75aaa9c9`):

| Finding | Before | With the patch |
|---|---|---|
| content identity | every import called `bb_content_create`: a Media transcript landed on a NEW content item, the project rebinding `transcript.content_id` to it | a transcript whose `content_id` names a LIVE content item in the open scope is imported into that item; `new_body` binds the project to the same id, so `transcript.content_id`, project `content_id` and the Media record agree |
| duplicate transcript | the source transcript was always written again as a new `document` | an identical stored transcript document (same `content_id`, `transcript_id`, body) is reused as the project's source document; the handoff file is then not registered again; a DIFFERENT stored body under the same `transcript_id` → `BBF_E_CONFLICT`, nothing created |
| re-import | a second project each time | the existing project for that `transcript_id` on that content item is reopened as stored (overrides kept), nothing created (`import_reused = 2`) |
| silent truncation | `mirror_load` stopped at `BB_SS_MAX_WORDS` (2000) and the editor showed a prefix | refused explicitly with `BBF_E_UNSUPPORTED` and a reason **before** the validation compose and before anything is created: more than 2000 words, or a project document over 262 144 bytes (the D-SS-01 project embeds the whole transcript); SRT imports are gated the same way before the content item is created; `bb_ss_open` refuses a stored project over the limit instead of opening it truncated |
| range parts | not recognised | a transcript stored as several documents (range-parts proposal) → `BBF_E_UNSUPPORTED`, nothing created: long-transcript Studio editing stays gated until D-SS-01 and the Content Domain parts decision |

Word ids, segment ids, absolute times, confidence (null kept) and `source` provenance are untouched (the body is
copied as is). No limit is raised, no schema, entity kind or migration is added.

Evidence: `ma_ss_handoff` H03, H04a–d, H05, H05b, H06 in `ev/ma06/ma_ss.json` of the `phase06-ma-i01` run.
