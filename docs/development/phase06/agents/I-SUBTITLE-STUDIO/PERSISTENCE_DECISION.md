# PH06-SS-I01 — Subtitle project persistence: contract finding and owner decision D-SS-01

Status: **OWNER DECISION REQUIRED** (isolated; nothing admitted, no migration, no contract file changed).
Coordination: Content Domain (PR #78 design, PR #81 R-01/R-02 implementation; the subsequent Content Domain I02
coordinated contract change). Raised by PH06-SS-I01-CONT on `phase06/subtitle-studio`.

## What the Studio stores today (engineering configuration only, `BB_ENG_SUBTITLE_STUDIO=ON`, default OFF)
Per project, on the admitted C-STORAGE entity API (`bbf_entity_create` / `bbf_entity_update`, domain.v1 `document`):

| Entity | `doc_kind` | `schema` | `body` |
|---|---|---|---|
| source transcript | `transcript` | `blueberry.transcript.v1` | the imported transcript, unchanged (an SRT import is converted to transcript.v1 first) |
| project | `subtitle_doc` | `blueberry.subtitle_compose_request.v1` | the full `SubtitleComposeInput` (operations.v1): edited transcript bound to the project content item, `transcript_sha256`, `media`, `style_ref` (exact template id + version + SHA-256 + params), `style`, `rules`, `semantic {provider: "rules", overrides}` |

Package pins: `bbf_pin_add_verified(holder "content", content_id, bb.tpl.core|font.base, installed version)`.

## Findings against the admitted contract
1. **`doc_kind "subtitle_doc"` is admitted** (domain.v1 `DocumentKind`; Content Domain design PRODUCT_WORKFLOW.md row 9
   names `document(transcript, subtitle_doc)` under the content item). PASS.
2. **The `schema` string is syntactically admitted** (pattern `^blueberry\.[a-z0-9_.]+\.v[0-9]+$`), and the body is a
   contract-defined object (operations.v1 `SubtitleComposeInput`, validated by the host's schema gate on every compose).
   But domain.v1 describes `schema` as the *interchange schema* of the body (e.g. `blueberry.transcript.v1`), and the
   only admitted subtitle interchange schema is `blueberry.subtitle.v1` (`SubtitleDocument`). Using an **operation
   request** schema as a stored document's interchange schema is **not stated anywhere in the admitted contract**.
   → This is a contract interpretation the Studio must not adopt silently. **UNRESOLVED → D-SS-01.**
3. **`blueberry.subtitle.v1` cannot carry the project.** `SubtitleDocument` has `additionalProperties: false`, holds the
   transcript only by reference (`transcript_id` + `sha256`) and has **no `semantic` member**: manual overrides
   (SS-03) and the Rules/off choice cannot be stored in it. Storing only the composed output would lose SS-03 on reopen.
4. **Revision / digest rules are respected.** Saves use the exact base `(rev, sha256)` of the open head
   (`bbf_entity_update`); a stale base is refused with `BBF_E_CONFLICT` and nothing is written (suite U085, U086);
   `/body` is `never_merged` and `/content_id`, `/doc_kind` are immutable (merge.v1) — the Studio never changes them.
   `transcript_sha256 == SHA-256(JCS(transcript))` is recomputed with the core canonicaliser before every save and
   compose (the host re-checks it; mismatch → `BBF_E_VERIFY`). No new migration, no new table, no authority bypass.
5. **Document / pin consistency** is by the storage protocol, not one transaction: `bbf_pin_add_verified` is refused
   inside an explicit transaction by design (bbf_storage_ext.h V1). Order: verified pins first, then the exact-base
   document write; a failed write releases the pins it just added (U080). Invariant kept: a stored head never names a
   template/font version that is not pinned for its content item. A crash between the two leaves an extra (releasable)
   pin, never an unpinned document. Pinned packages cannot be removed (U082).

## D-SS-01 — finite owner decision (choose one)
| Option | What it means | Studio change | Contract change |
|---|---|---|---|
| **A (recommended)** | Admit `blueberry.subtitle_compose_request.v1` as the body schema of `doc_kind "subtitle_doc"` (an operations.v1 input stored as the editable project). Recorded by Content Domain I02 in the coordinated contract change. | none | documentation/registry entry only; no new schema, no migration |
| B | Content Domain I02 defines a dedicated project schema (e.g. `blueberry.subtitle_project.v1` = compose input + Studio UI state) | map body on save/open (small, isolated in `bb_subtitle.c` `doc_data` / `open_body`) | new schema admission (contract owner) |
| C | Only admitted interchange schemas: `subtitle_doc` = `blueberry.subtitle.v1` (composed output), edits as new `transcript` revisions | larger; **SS-03 overrides and the provider choice are not persisted** (SS-03 reopen fails) | none |

Until the decision: the representation stays behind the engineering flag (default OFF), is labelled in the Studio and
in this record, and is not claimed as admitted. Data written by engineering builds is test data (scratch roots only).

## Evidence (suite `ss_studio_ui`, real C-STORAGE + real package manager)
U025 entities and schemas · U080 write failure → nothing written, pins released · U081 exact-base save with verified
pins · U082 pinned pack cannot be removed · U083 listed · U084 reopen restores the exact saved body (overrides, active
colour) · U085 stale base refused, nothing overwritten · U086 reopen takes the stored head · U114 save refused while
the pinned template is NOT_FOUND · U116/U117 VERIFY / NOT_FOUND on reopen, never a substitute.
