# PH03-W-QA01 — Independent review of the Content Workspace slice (PR #73)

Reviewed: documentation head `3a6f727549b68f83761636c81ce604496cc95084`, executable source
`506236ad3c688b99bdb15957bc9ee3dcf4fd320a` (docs-only delta between them, verified). Scope: the **supported vertical
slice** of PLAN-01 Content Board and PLAN-04 Content Detail as stated in the author's IMPLEMENTATION_MATRIX. This review
does **not** claim completeness of the Content Workspace. Nothing in the reviewed implementation was modified.

Binding inputs read: `docs/design/specifications/SCREEN_SPECIFICATIONS.md` (PLAN-01, PLAN-04),
`docs/design/layouts/PLAN-01-Content-Board.png`, `PLAN-04-Content-Detail.png`, `docs/design/DESIGN_TOKENS.json`,
`NAVIGATION_ROUTING.md`, the six W01 workstream records, `contracts/v1/policy/roles.v1.json`, the sync fixtures, server
`authz.py` / `domain.py`, and the reviewed sources `src/ui/bb_content.{h,c}`, `src/ui/bb_shell_content.c`,
`tests/ui/test_ui_content.c`.

Method: (1) provenance re-derived from API + artifact bytes (PROVENANCE.md); (2) the author's test re-run locally
(Linux headless, zig cc 0.17.1: 154/0) and on Windows by the QA workflow; (3) a QA-owned probe
(`tests/qa_w01_content.c`, 19 probes) against the REAL storage, compiled against the reviewed source unchanged;
(4) code reading of every write path; (5) visual comparison of the Windows-runner captures with the approved layouts.

## 1. Provenance — VERIFIED

All three artifact digests, the inner ZIP and exe hashes, the exe's embedded source revision, 25/25 screenshot hashes,
128/128 (release, debug), 154/0, 35/35 and 13/13 match the author's claims, and were reproduced independently on Windows by QA run 48521553639 (both configs), where `qa_w01_content` reproduced every finding below. Two evidence-class notes (PROVENANCE P-1:
the real-window PLAN screens show only "No workspace is open"; P-3: the historical product artifact mixes executable and
evidence). Failed runs 48506771795 and 48509109724 are preserved.

## 2. Functional acceptance (supported slice)

| Area | Result | Evidence |
|---|---|---|
| Workspace / brand isolation | PASS | author T04/T06; QA Q01b, Q01c (storage refuses cross-brand `BBF_E_FORBIDDEN`, cross-workspace refused) |
| Exact canonical identity | PASS | T05; Q01a (uppercase, nil, truncated UUID refused), Q02 (requested-rev mismatch stated, head shown) |
| Board listing / filtering / creation / navigation | PASS with **F-04** (256 cap), **F-02** (FA titles) | T02/T03/T12; Q06, Q09 |
| Brief creation and revision-aware update | PASS for the binding; **F-03** duplicate first brief | T07; Q01d, Q04 |
| Preservation of unedited fields | **FAIL** for long FA text (**F-01**); PASS for short/Latin | Q03a–d |
| Stale-save refusal + draft retention | PASS (update path, tombstone) | T08; Q10 |
| Multiple live briefs | PASS as specified (warning + lock); no resolution path | Q05 |
| Close / reopen persistence | PASS | T09 |
| Revision history | PASS ≤ 64 revisions; **F-05** above | T07; Q07 |
| Pending-sync indicators | **FAIL** truthfulness after outcome change (**F-06**) | T10 + author capture; Q08 |
| Truthful unavailable actions | PASS — Director, Subtitle Studio, Publish, Share for review, Change stage, Video Editor V2, Compare/restore, Register external edit, Export bundle, Stage settings, Pillar·Assignee·Due all disabled with a reason; no simulated behaviour | T11; code (`disabled_action`) |

Concurrent edits: update path correct (storage `BBF_E_CONFLICT`, no auto-retry); create path not (F-03).
Long Persian strings: F-01, F-02. Large lists: F-04. History limits: F-05.

## 3. Integration limits (not relabeled)

- T10's "Synced up to revision" is a **storage-level** ACK driven by the test (`push_begin` + exact `push_result`); no
  server, no transport. It is **not** live backend sync acceptance; the author labels it so and this review keeps it.
- Q08 likewise drives a storage-level `rejected/forbidden` result; it proves the UI's reading of a refusal, not a
  server round trip.
- Later gates preserved: **G-LIVE** Windows ↔ backend sync E2E for content_item/brief (create, update, stale, refused);
  **G-OWNER** physical owner GUI acceptance on Windows with a populated workspace (the CI real-window self-test only
  covers the no-workspace state, P-1).
- REQ-W01-01…05 are reviewed as **interface obligations** only (R-1…R-5 below), not as approved designs.
- Agent: `AGENT_BINDING.md` + `agent_anchors.json` are data only; no Agent controller, tool registry or bridge file is
  changed (verified: the diff touches no `src/agent*`, `server/`, `contracts/` file). The future binding must reuse the
  page's write path, so F-01/F-03 would also affect Agent edits; it must not be admitted before they are fixed.

R-1 (REQ-W01-01 stage gate) and R-2 (REQ-W01-02 stage config) — obligations stated clearly; R-2 additionally: duplicate
briefs that arrive by sync need a defined resolution (merge/choose) before multi-device use, since the UI only locks.
R-3 (REQ-W01-03) — clear. R-4 (REQ-W01-04 past-revision payload) — needed for compare/restore and Agent undo; clear.
R-5 (REQ-W01-05) — see §4.

## 4. Authorization — REQ-W01-05

**Actual boundary today.** The UI has no notion of role: `bb_content_svc()` is available whenever a workspace and brand
are open, and every write (`bb_content_create`, `bb_brief_save`) goes straight to storage. Storage enforces **scope**
(tenant/workspace/brand) but not role. The server enforces role per op (`domain.apply_op` → `authz.check`, action
`write`/`delete`/`manage_brand`), refusing a viewer push with `rejected/forbidden` (fixture `sync/08`, executed by
`server/tests/test_contract_sync_fixtures.py`).

**V1 personal tenants.** Only `owner` memberships are ever created (`0002_identity.py`), `team_roles` is `disabled`
(`/meta`), local-only workspaces have no account. → No admitted V1 product path lets a user without write authority
create or edit content. **No V1 authorization defect.**

**Future / shared workspaces.** A viewer/reviewer member would be able to quick-add, create and edit briefs offline;
nothing local refuses, and the server refusal at sync becomes a `failed` op that the UI does not show (F-06.1). Hiding a
button would not enforce anything: creation is reachable from quick add (Enter), New content, Ctrl+S, and the future
Agent binding. **Precondition (blocking for enabling team roles, not for V1):** REQ-W01-05 must deliver the effective
role in `bbf_ui_context`, and the shared write path (`bb_content_create`, `bb_brief_save`) must refuse locally with a
stated reason; server refusal must remain authoritative.

**Smallest safe correction now:** F-06.1 (surface `failed` ops with their reason in item/brief badges and the workspace
line). No role system, no server change.

## 5. Design and accessibility

Compared: approved `PLAN-01-Content-Board.png` / `PLAN-04-Content-Detail.png` (1600×1000) with the Windows-runner
captures EN/FA × dark/light at 1600×1000 and EN/FA dark at 1280×720 (debug-asserts artifact) and the QA captures.

**Data-backed absences (justified, documented):** card thumbnails, durations, assignee avatars, progress bars, due
dates, pillar dots; PLAN-04 hero thumbnail and the Brief→Insights step row; Script/Subtitle/Scene revision rows;
checklist items; files list; publication panel; per-column "+" and "…"; the blocked-transition toast. All are shown as
unavailable or omitted, never simulated.

**Unjustified or unrecorded visual deviations (Low unless stated):**
- D-1 PLAN-04 page title is the generic "Content detail"; the design's header is the breadcrumb "Content / <title>"
  with the content id chip. The title appears only in the hero card.
- D-2 The planning tab bar (Board · Calendar · Plan · Batch filming) is shown on PLAN-04 with **Board selected**; the
  design has no tab bar on the detail page. The selected state is misleading on a detail route.
- D-3 Cards and the detail header expose engineering identity (8-char id · rN; full UUID · rN · sha prefix). B2/D3
  justify identity, but the design shows a human id chip (`CNT-0142`) and no digests; this is visual noise for the owner
  flow. Keep in the accessible value; consider de-emphasis — no redesign requested.
- D-4 Stage filter is a dropdown; the matrix (B11) says stage chips; design shows none (it filters by Pillar/Assignee/
  Due). Record only.
- D-5 Header actions moved: "New content" and "Stage settings" sit in the filter toolbar instead of the page header;
  the design's page subtitle ("December 2026 plan · 21 items · 3 need attention") is replaced by the status line.
- D-6 A permanent info banner ("Moving content between stages is not available…") occupies a full row on every board
  view. Truthful, but heavier than the design's per-action reason; acceptable for this slice.

**EN/FA, dark/light, RTL:** FA mirrors correctly (sidebar right, columns flow right-to-left, Ideas rightmost, back
arrow mirrored, identity lines kept LTR); Persian titles shape and wrap correctly; light theme consistent with the shell.
Mixed-direction brief values (Latin in FA UI) render LTR within RTL rows as expected.

**Responsive:** 1280×720 board keeps 210–226 px columns and scrolls horizontally (later columns clipped at the edge;
no visible scroll affordance in the capture — Low, D-7); 1280×720 detail stacks the activity column as specified.
Larger: 1600×1000 verified; no capture above 1600 exists (not verified).

**Accessibility:** every control in the PLAN-01/PLAN-04 UIA walks is named; cards are buttons named "Open <title>" with
the UUID as value; disabled actions expose their reason as value; textareas labelled; Tab reaches the filter and cards
(T13). Not verified: visible focus ring on cards (no focused capture), screen-reader reading order in FA. Shell-wide,
pre-existing (not W01): the header "Help" button is not keyboard-focusable in any UIA walk.

**Flow "create idea → open → edit brief → save → board → sync":** understandable for Latin text: quick add appears in
Ideas, the card opens the detail, Edit/Save revision/Cancel are clear, Ctrl+S works, the board shows "waiting to sync".
It breaks for the owner's primary language and for real outcomes: long Persian briefs lose text or cannot be saved
(F-01), and after the sync outcome the page keeps "waiting to sync" or shows "Synced" over a refused edit (F-06).

**Future connections** (Planning calendar/plan/batch, Agent, Director, Media, Publishing): present only as disabled
actions/tabs with reasons, or as data-only Agent anchors. Nothing simulated. ✔

## 6. Verdicts (separate)

| Dimension | Verdict |
|---|---|
| Supported component behaviour | **CONDITIONAL — NOT ACCEPTED as is.** Identity, scope, revision binding, stale refusal, persistence and truthful unavailable actions are verified; F-01 and F-02 (silent Persian data loss / unsavable briefs) and F-03 must be fixed; F-04, F-05, F-06 should be fixed in the same pass. |
| Design and accessibility | **ACCEPTED WITH NOTES** for an engineering slice: RTL, themes and responsive behaviour hold; deviations D-1…D-7 are Low and need owner decision, not redesign. Focus visibility and FA screen-reader order not verified. |
| Authorization | **V1: ACCEPTED** (single-owner tenants, server-enforced roles, storage-enforced scope). **Shared/team workspaces: NOT READY** — REQ-W01-05 is a blocking precondition before `team_roles` is enabled; F-06.1 is the in-scope correction now. |
| Live integration | **NOT RUN / NOT ACCEPTED.** Only storage-level ACK/refusal exist. G-LIVE and G-OWNER remain open gates. |
| Product completeness | **NOT COMPLETE (by design).** PLAN-01/PLAN-04 supported slice only; transitions, stage settings, pillar/assignee/due, checklist/dependencies/series, compare/restore, files, export, approval, Director/Subtitles/Publish remain unavailable pending REQ-W01-01…05 and later phases. |
