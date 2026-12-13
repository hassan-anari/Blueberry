# PRV-R06 — Content operations, revision integrity and workflow (HANDOFF)

Issue #136 findings PRV-012 / 013 / 014 / 015 / 017. Owner scope decision: issue comment 7674142840 (corrective wave
only). PM allocation: comment 7674195261 (R06). Frozen base: `phase03/integration` 90a37f5862730ea2a3fff028adbe0015b795c1c4.
Branch `remediation/prv-r06-content`, Draft PR #145 to `phase03/integration`. Not promoted; integration is assigned
separately. Remote SHAs, CI runs and artifacts are listed in the PR description and the final handoff comment (a commit
cannot carry its own SHA).

## Scope and ownership

Changed paths (R06 owns the Content Workspace model and pages only):

| Path | Change |
|---|---|
| `src/ui/bb_content_policy.{h,c}` | `bb_content_rename`, `bb_content_dependents`, `bb_content_deps_blocking`, `bb_content_delete` over the admitted 1.4.0/1.5.0 `bbf_entity_get_json / bbf_entity_update / bbf_entity_delete / bbf_entity_list_json` |
| `src/ui/bb_content.{h,c}` | `bb_hist_row` carries the parent (rev + sha256) and the stage before/after a stage change |
| `src/ui/bb_shell_content.c` | PLAN-04 Rename / Archive / Restore from archive / Delete, Next step panel, stage-change labels in Activity, deleted-item state; PLAN-01 columns wrap instead of scrolling off screen |
| `src/ui/bb_shell_priv.h` | test hooks only |
| `assets/i18n/{en,fa}.json` | new `cnt.*` strings (EN + FA) |
| `tests/ui/test_ui_content_r06.c`, `tests/ui/CMakeLists.txt` | R06 acceptance (headless shell on the real SQLite store) |
| `.github/workflows/phase03-w01-content.yml` | runs `test_ui_content_r06` on Windows x64 with the W01/W04 suites; push trigger on this branch |

No storage, contract, header (`include/bbf`), CUI patch, shared kit (`bb_ui_kit.c`), Calendar, Overview, Plan or
Publishing source changed. No new contract or operation.

## Finding dispositions

### PRV-013 revision count after Planned -> Scripting — NOT REPRODUCED as duplication; confirmed existing behaviour + clarity fix
* Reproduced through the page (quick add, card menu Planned, card menu Scripting with a double click, 30 idle frames,
  route re-entry board -> detail -> board -> detail, two brief saves) on the unmodified base (`-DBB_R06_REPRO=ON` builds
  T1 only) and on the candidate: exactly one revision per intended transition (r1 create draft, r2 `/stage` planned,
  r3 `/stage` scripting); brief saves are brief revisions b1/b2 and never content revisions; the second click, frame loop
  and route re-entry write nothing; a replay of the stale base is refused by storage (`BBF_E_CONFLICT stale_revision`).
  Exact heads, sha256 prefixes, op ids (local workspace: no outbox op, op_id null), changed fields and per-revision stage
  are written to `R06_evidence.txt` in the UI evidence.
* Why the owner saw r1 created + r2..r5 updated close together: every stage move is its own revision by policy (N-8:
  one revision per transition, exact base), and the Activity list labelled every one only "updated · this device ·
  stage". A walk draft -> scripting -> pre-production -> filming -> editing produces exactly r1..r5 (R06 T2 evidence
  shows the same shape for review). No duplicate write path exists: `bb_content_stage_set` requires the exact head
  (rev AND sha256) and `from == to` is `not_an_edge`.
* Fix (no history removed, no guard weakened): Activity now names each stage change from the exact revisions and their
  exact parents ("Stage: Planned -> Scripting", "Stage: Draft" for a create).

### PRV-012 content title edit — FIXED
* PLAN-04 Rename opens an inline title editor bound to the exact head shown; Save title writes ONE `content_item`
  revision with only `/title` replaced (stage, format, tags, pillar and unknown members kept) through
  `bbf_entity_update`; same id, no duplicate entity; brief, plan, calendar, document, asset and approval links keep the
  same content id. Validation as at creation (1..500 code points, strict UTF-8): empty / too long refused, nothing
  written. Unchanged title: no write. Stale base (second handle renamed meanwhile): refused, typed text kept, the edit
  rebinds to the head now shown. Approved content asks first ("Save and return to Review"); storage demotes to review in
  the same single revision (OD-CD-04). Scheduled/published: disabled (storage refuses anyway). Board and detail show the
  new title; restart (store reopened) keeps it.
* Projections: board, detail, Composer list and Calendar read the live `content_item` title. A `calendar_entry` that
  stores its OWN optional title keeps that title by design (R07 / PRV-018 owns Calendar semantics).

### PRV-014 approved-content handoff — FIXED (truthful next step); external scheduling DEFERRED (not admitted)
* Review and Approved items show a Next step panel. Review: approve this exact version; prepare the post first because
  a post-draft save after approval returns the item to Review (existing OD-CD-04 policy). Approved: Open in Composer
  (SOC-03 `publish/<exact content id>` with the revision shown, existing `bb_publish_request`), Open Calendar (route
  carries `?cnt=<id>`), and the statement that scheduling / publishing to an account is not part of this version, so the
  item stays Approved and is never marked Scheduled or Published.
* The stage menu of approved content lists Scheduled and Published disabled with the reason ("done by the publishing
  service, not here", `event_not_client`) instead of showing no move at all.
* Nothing is written by the handoff (verified head unchanged, stage still approved).
* Gap (reported, not implemented): no admitted local publication-slot / scheduling operation exists; Calendar create
  kinds are filming / editing / approval only. Plan-to-calendar continuity is R07 (PRV-018).

### PRV-015 Archived column clipped — REPRODUCED and FIXED (functional access)
* Reproduced headless: with Archived on, 7 columns need 1 752 px at the 240 px minimum; at 1280x720 … 1920x1080 the
  board scrolled sideways and the Archived card menu sat at x = 1975 (EN) / x < 0 (FA), outside the window. The CUI
  horizontal scroll bar is paint-only (no hit zone, no drag) and appears only after a sideways scroll, a plain wheel
  scrolls the page, and keyboard focus does not scroll sideways: unreachable without Shift+wheel or a touchpad.
* Fix: when the visible columns do not fit, they continue on the next row (same 240..320 px rule, stage order, LTR and
  RTL) inside the page's vertical scroll. Verified EN/FA at 1280x720, 1366x768, 1600x1000: every Archived card menu is
  inside the window width. Restore from archive (card menu Draft) verified. Cosmetic board geometry remains deferred to
  the later UI alignment; data and stages unchanged.

### PRV-017 delete content — FIXED via the admitted lifecycle, with a reported gap
* Archive (reversible stage move) and Delete (permanent) are separate actions on PLAN-04. Delete opens a confirmation
  that states it is permanent, keeps the revision history, keeps the brief, never touches files on disk, and offers
  Archive instead. Confirm writes ONE tombstone revision through `bbf_entity_delete` on the exact head (storage checks
  the `delete` authority; scheduled/published protected; stale head refused).
* No cascade: any live post draft / Director / Subtitle / Analytics document, media asset, calendar entry or plan item
  that points at the item blocks the delete with the counts, and Archive is offered instead. A deleted item disappears
  from the board (also after restart) and its page says it was deleted instead of "could not be read".
* PRV-R06-D01 (atomic check + tombstone) — FIXED with the admitted storage transaction. `bb_content_delete` now runs the
  exact-head check, the dependent reads and `bbf_entity_delete` inside ONE `bbf_tx_begin`/`bbf_tx_commit`
  (`bbf_storage.h`, Phase 02 contract: BEGIN IMMEDIATE, nested calls are SAVEPOINTs). The workspace write lock is held
  from before the check until the commit, so a writer on another handle/process either committed first (seen:
  `has_dependents`, nothing written) or waits and writes after the tombstone; any failure rolls the whole transaction
  back. Lock wait expired -> `BBF_E_BUSY`, refused with "another change was in progress; nothing was changed". Stub build
  (no SQLite) fails closed (`NOT_IMPLEMENTED`). No new operation, contract, cascade, resurrection or file deletion.
  Evidence: `test_ui_content_r06` R06-T6 (second store handle inserting a document inside the window -> BUSY after the
  bounded wait, exactly one tombstone, zero dependents; dependent committed after the dialog opened -> refused, dialog
  re-opens blocked with counts, no Delete button; stale head -> CONFLICT, nothing written; lock held by another writer ->
  BUSY, nothing written; restart keeps all of it).
* Gaps (existing policy, not implemented): (1) a delete cannot be undone — storage refuses resurrection by design
  (OD-RU); (2) no admitted cascade/purge for the item's brief, which stays as an orphaned live record (not shown, kept as
  data).
* Deferred contract decision (storage, C-STORAGE owner; recorded, not changed by R06): after the tombstone commits,
  storage still ACCEPTS a new child (e.g. `document`) whose `content_id` names the deleted `content_item` (R06-T6 records
  `BBF_OK`). The delete itself is atomic; refusing child writes that point at a tombstoned parent would need a storage
  policy/contract change ("refuse child create/update when the referenced content_item is deleted").

## Evidence (local, Linux headless, real SQLite store)
* Build: Debug, `BB_WERROR=ON BB_ASSERTS=ON BB_UI_NATIVE=ON`, GCC 14.2: clean.
* `test_ui_content_r06`: PASS 174/0 after PRV-R06-D01 (130/0 before). Regression on the same tree: `test_ui_content`, `test_ui_content_bounds`,
  `test_ui_plan_w04`, `test_ui_plan_w06`, `test_ui_publish`, `test_ui_calendar`, `test_ui_i18n`, `test_ui_a11y`,
  `test_ui_product_nav` and the storage suites PASS (see PR comment for the run list and the reruns of
  load-timeouts).
* Windows CI: `phase03-w01-content` (Windows x64 release + debug-asserts) on the exact candidate SHA — see PR.
* Physical owner UI test on the installed Windows build: NOT RUN (owner-only). Headless and Windows CI runs drive the
  real CUI input path and accessibility tree; they are not the owner GUI gate.

## Next action
Integrator: merge forward into the R01–R09 integration candidate with the affected gates; owner retest on the
integrated engineering installer: rename (incl. approved), Planned -> Scripting activity labels, approved Next step and
Composer, Archived column at the owner's resolution/DPI, delete blocked by a post draft, delete of a plain draft,
restart.
