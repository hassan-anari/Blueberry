# MA-06 consumer findings for PR #93 (Subtitle Studio)

## Current status (PH06-MS-INT02, MS-F1 of PH06-MS-QA-FINAL): no open consumer findings

| Side | Identity |
|---|---|
| Consumer | PR #93 I04 final executable `c711c85f8411a8ba29bded39f216017c6fab715d`, records `1a2712c5` (run 48778222638) |
| Contract | PR #115 `e76354bf` (admitted, #79 comment 7618496309) |
| Acceptance | PH06-MS-QA-FINAL, PR #93 comment 7621898702: ACCEPTED, binding condition MS-C1 |

| Id | Finding against the retired consumer `44c3b108` | At `c711c85f` | Check (now shared, fails the job) |
|---|---|---|---|
| CF-1 | handoff wrote a second copy of the Media transcript document | closed: the Media document is the project's source; documents +1 (the project only) | H04e |
| CF-2 | every handoff created another project | closed: a repeated handoff reopens the first project with its overrides, nothing created | H05b, H05c |
| CF-3 | long transcripts not gated | closed: long handoff, long file import and multi-part `bb_ss_import_ref` refused `ss.reason.long_gated`, nothing written; the multi-part reference is verified complete first | H06a, H06b, H06c |

`consumer_findings=0` in runs 48786462527 and 48792608930. Everything below this line describes the retired `44c3b108`
consumer and is kept only as history.

---

## Historical: PH06-MA-I02-FINAL (consumer `44c3b108`, retired)

Media (PR #101) no longer maintains a consumer patch. The earlier `pr93_ma06_import.patch` (applied only in the
throw-away CI merge with PR #93 `75aaa9c9`) is **retired**. PR #93 now has its own Media handoff entry,
`bb_ss_import_transcript(content_id, transcript_doc_id)` (cp2 `7d321358`, tests U150–U155 in cp3 `44c3b108`), and the
combined test exercises exactly that, unpatched, on the explicitly pinned candidates:

| Side | Pin |
|---|---|
| Producer (Media, PR #101) | the commit of the `phase06-ma-i01` run that produced the evidence (`ev/ma06/heads.txt`) |
| Consumer (Studio, PR #93) | `44c3b108e8abc9f7cda06f2a90dcbdf499a6acc2` (`STUDIO_HEAD` in `phase06-ma-i01.yml`) |
| Studio packages | accepted `bb.subtitle` 1.1.0 / `bb.tpl.core` 1.0.0 / `font.base` 1.0.0 of artifact 16424446582, recovered from preservation artifact 16431312166 (Issue #89) |

The checks are classed in `ma_ss_handoff` (`ev/ma06/ma_ss.json`): **shared** checks fail the job; **consumer** checks
record PASS or FINDING and are handed to the PR #93 owner here. Whether and how they land on `phase06/subtitle-studio`
is that owner's decision; Media does not push to #93.

Expected outcome at `44c3b108`, from reading its code (the CI run is the authority; `ev/ma06/ma_ss.json`):

| Id | Requirement (consumer) | `44c3b108` behaviour (code) | Check |
|---|---|---|---|
| — | open on the SAME content item, nothing re-registered, word ids / times / provenance kept, existing project untouched, overrides survive save + reopen | implemented (`import_complete`, `J.kind == 3`; U150–U155) | H03, H04a–d, H04f, H05, H05a (shared, must PASS) |
| CF-1 | **transcript reuse**: the stored Media transcript document is the project's source document; no second copy | `create_docs` always writes the source transcript again as a NEW `document` (byte-identical body, same `transcript_id`) | H04e |
| CF-2 | **idempotent re-import**: handing the same transcript off again reopens the existing project for that `transcript_id` on that content item; nothing created, overrides kept | every handoff creates another project (and another transcript copy) | H05b (H05c, shared: the first project and the Media document stay byte-identical) |
| CF-3 | **long transcripts stay gated** until the shared representation is admitted (CD-1, CD-2 / D-SS-01): explicit refusal with a reason BEFORE anything is created; never a project of a prefix | (a) `bb_ss_import_transcript` accepts any `doc_kind "transcript"` document, so the first range part of a Media long transcript would open as a project of that part only; (b) a long file import is stored as Studio range parts (D-SS-02, proposed, not admitted), i.e. long-transcript editing is open on the branch | H06a, H06b (H06c, shared: the Media parts set stays complete and verified) |

Suggested resolution (the owner's choice; no limit raised, no schema, entity kind or migration added):
* CF-1/CF-2: before creating anything, look up a stored project of this content item whose transcript has the same
  `transcript_id`; reopen it if found (CF-2). Otherwise reference the existing Media document instead of copying it —
  this is exactly what the CD-2 transcript-reference approach provides (`docs/development/phase06/agents/MA-I01/TRANSCRIPT_REFERENCE_CD2.md`);
  until CD-2 is decided, the handoff may keep D-SS-01's embedded copy but must not write a second transcript document.
  A different body under the same `transcript_id` → `BBF_E_CONFLICT`, nothing created.
* CF-3: refuse a transcript document whose body is a range part (`source.range_us` present and narrower than the
  transcript, or more than one stored document holds the `transcript_id`) and any transcript whose project would exceed
  the D-SS-01 cap, with a localized reason, before the validation compose; keep the D-SS-02 range-parts project
  representation behind a build flag until CD-1/CD-2 are admitted. Do not split one user project into several projects.
