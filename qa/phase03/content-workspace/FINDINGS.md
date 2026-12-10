# PH03-W-QA01 — Findings (PR #73, executable source `506236a`)

Severity: **High** = silent data loss / integrity or a truthfulness failure on the supported path; **Medium** = wrong
or misleading state on a supported path with a workaround, or a hard limit reached by realistic use; **Low** = cosmetic,
labelling or evidence wording. Every functional finding is reproduced by `qa_w01_content` on the REAL C storage
(probe id in brackets); none is inferred from UI hiding alone. "Smallest safe correction" never adds a role system,
server change, contract change or new capability.

## Functional

### F-01 High — Long Persian brief fields are silently truncated, or the brief becomes unsavable [Q03b, Q03c, Q03d]
`bb_brief.text[]` and the edit draft are `BB_BRIEF_TEXT_MAX` = 2004 **bytes** (`bb_content.h`), while `ShortText` is
2000 **characters** and Persian letters are 2 bytes (ZWNJ 3). `bb_brief_find` copies each stored member with
`bbf_strlcpy` into that buffer, `begin_edit` copies the truncated value into the draft, and `bb_brief_build` deletes and
re-writes **all five** members from the draft. Editing only *Audience* therefore rewrites an unedited *Hook*:
- 1000-char FA hook with ZWNJ (2142 B): save `BBF_OK`, hook stored as **935 chars** → silent loss of an unedited field.
- 1900-char FA hook (4071 B): save `BBF_OK`, hook stored as **935 chars**.
- 1500 two-byte chars (3000 B): the cut lands inside a code point → save **`BBF_E_FORMAT`**, page shows
  "Not saved (BBF_E_FORMAT)"; the brief can no longer be edited from the page at all.
The display (`kv`) shows the truncated text as if it were the stored value. Latin text under 2003 bytes is unaffected
(Q03a PASS), which is why T07 did not see it.
**Smallest safe correction (B-UI only):** size brief buffers for 2000 code points of UTF-8 (≥ 8001 bytes, or heap
copies), and in `bb_brief_build` rewrite only members whose draft differs from the head value it was loaded from
(keep untouched members verbatim from `data_json`); refuse to start an edit if any loaded member did not fit.

### F-02 High — Persian content titles are silently truncated at creation and on display [Q09, Q09b, Q09c]
`quick[504]` / `new_title[504]` / `bb_cnt_row.title[504]` are bytes; the domain limit is 500 characters.
- Quick add of a valid 300-char FA title with ZWNJ (642 B): `BBF_OK`, **stored title is 235 chars** — the user's
  input is cut before storage with no message.
- Quick add of 300 two-byte chars (600 B): **`BBF_E_FORMAT`** (cut inside a code point).
- A valid 400-char FA title written elsewhere (857 B) is shown as 235 chars on the board/detail.
**Correction:** buffers ≥ 2001 bytes (500 code points × 4) for input and display; validate in code points only.

### F-03 Medium/High — Duplicate first brief created by a concurrent writer [Q04]
`save_brief` refuses a second brief only when its *own* stale `v->brief.present` is set, but the detail model is never
re-read while editing. If another handle/window/device creates the item's brief after the page began a **new** brief,
the page's save creates a second live brief (`live_briefs=2`, `BBF_OK`). The page then shows "more than one live brief"
and locks editing permanently (Q05) — there is no admitted way in this slice to resolve it. Storage has no uniqueness
on `brief.content_id`, so the guard must be in the write path.
**Correction (B-UI only):** immediately before `bbf_entity_create("brief")`, re-read the brief list and refuse with the
existing stale-refusal path when a live brief for the content id now exists (same draft-retention behaviour as D7).
Duplicates arriving later by sync remain a REQ-W01 interface question (see R-2).

### F-04 Medium — Board silently caps at 256 items and hides the newest [Q06]
`BB_CNT_MAX` = 256 and `bb_cnt_rows` stops at the cap; the list is ordered oldest first (`ORDER BY created_ms`). With
300 items the board model holds 256, the count line says **"256 items"** (not 300), and the newest items (including a
just-quick-added idea) are not on the board and cannot be found with the filter. No message says the list is partial.
**Correction:** allocate rows from the list size (or page) — at minimum report "showing 256 of N" and keep the newest.

### F-05 Medium — Revision history keeps the oldest 64 and drops the current head [Q07]
`BB_HIST_MAX` = 64; history is ascending (`ORDER BY rev`), so after 64 revisions the page keeps r1..r64: the **current
revision row and its "Current" badge disappear** (70 revisions: newest kept = 64, head present = 0). `hist_list` then
presents r64 as the newest. **Correction:** keep the last 64 (newest), and state "older revisions not shown".

### F-06 Medium — Pending-sync indicators are not truthful after the outcome changes [Q08a, Q08b; author evidence]
1. **Refused ops are invisible.** After the (storage-level) server result `rejected / forbidden` for the page's brief
   edit, storage moves the op to `failed`; `local.pending_ops` excludes `failed`, and `bb_content_sync_state` counts
   only pending/in_flight/retry_wait/unknown/conflict. The page shows **"Synced up to revision r1"** (success tone) on
   the item, no badge on the brief, and nothing on the board mentions a refusal; the refused local revision b2 stays
   as the head with no indication it will never reach the server.
2. **Stale save message.** `save_msg` ("Saved as revision rN · waiting to sync") persists on the page after the op is
   ACKed or refused. The author's own `W01_PLAN-04_synced_en-dark_1600x1000.png` shows "Synced up to revision r2" and
   "Saved as revision r5 · waiting to sync" at the same time; all EN/FA × dark/light PLAN-04 captures carry it too.
**Correction (B-UI only, no role system):** count `failed` (and show its stored reason, e.g. "Refused by server:
forbidden") in the item/brief badge and the workspace line; clear `save_msg` on every re-read, or derive the line from
`pending_ops` instead of the save result.

### F-07 Low — Raw status names shown to users
"Not saved (BBF_E_FORMAT)", "(BBF_E_CONFLICT)" etc. are appended to user messages (`status_text`). Acceptable for an
engineering build; needs plain-language text before owner GUI acceptance.

### F-08 Low — Revision label inconsistency
The brief is labelled `b5` everywhere but the save confirmation says "Saved as revision r5" (`r` is the item's prefix).

## Verified as correct (no finding)

Q01a identity (uppercase, nil, truncated UUID → "not a content identity"); Q01b scope read (other brand → wrong scope,
other workspace → not found, nothing leaked); Q01c scope write (storage `BBF_E_FORBIDDEN` cross-brand, refused
cross-workspace, heads unchanged); Q01d revision (right rev + wrong sha, wrong rev + right sha → `BBF_E_CONFLICT`);
Q02 requested-revision mismatch stated, head shown; Q03a short-field preservation; Q05 multiple live briefs → warning,
Edit disabled; Q10 brief deleted during edit → `BBF_E_STATE`, draft kept. Author T01–T13 reproduced locally
(154/0) and on Windows by the QA workflow (see HANDOFF.md).

## Authorization (REQ-W01-05)

See REVIEW.md §4. Summary: **no admitted V1 product path gives a non-writer the ability to edit**: V1 creates only
`owner` memberships (`server/migrations/versions/0002_identity.py`), `team_roles` is `disabled` in `/meta`, local
workspaces have no account. The server is the enforcement point: `domain.apply_op` → `authz.check(actor,"write"|…)`
per op, viewer push → `rejected forbidden` (contract fixture `sync/08-cross-tenant-and-role.json`, executed by
`server/tests/test_contract_sync_fixtures.py`; `server-ci` 48509995678 success). The client has **no** role check
(the UI cannot know a role: REQ-W01-05 open), so in a future shared workspace a viewer could edit offline and the
refusal would surface only at sync — where today it is invisible (**F-06.1**). Classification:
- **A-1 (current V1): no defect** — single-owner tenants; storage scope checks hold (Q01c).
- **A-2 (future/shared): blocking precondition, not a V1 defect** — before `team_roles` is enabled, REQ-W01-05 (effective
  role in `bbf_ui_context`) must be admitted and the content write path must refuse locally for non-writers; hiding the
  Edit button would not be enough because `bb_content_create` / `bb_brief_save` are reachable from quick add, New
  content, Ctrl+S and the Agent binding.
- **A-3 (now): F-06.1** is the smallest safe correction that is in scope today.

## Evidence / process

- **E-1 (Low, evidence class):** Win32 self-test PLAN-01/PLAN-04 screens show only "No workspace is open" (PROVENANCE P-1).
  The HANDOFF phrase "Windows self-test shots for PLAN-01/PLAN-04" is accurate but does not cover populated UI.
- **E-2 (Low):** historical product artifact mixes runnable ZIP and evidence (PROVENANCE P-3); not repackaged.


## R01 disposition (PH03-W-QA02, QA run 48555482167 on 7a0fa41) — original entries above are unchanged

| ID | Disposition |
|---|---|
| F-01 | CLOSED — Q03b/c/d PASS; X01–X03, X05 PASS |
| F-02 | CLOSED — Q09/b/c PASS; X04 PASS |
| F-03 | CLOSED for the component (UI re-read, refusal, draft kept: Q04, X06). Cross-device atomic uniqueness NOT solved; Issue #79 |
| F-04 | CLOSED — Q06, X07 |
| F-05 | CLOSED — Q07, X08 |
| F-06 | CLOSED at storage level — Q08a/b, X09 (live server: G-LIVE) |
| F-07 | CLOSED — X02/X03/X06/X10 |
| F-08 | CLOSED — X08/X10/X11 |

New Low notes: N-1 UTC instead of local timestamps; N-2 FA alignment of LTR dates in history rows; N-3 "Add brief" offered on a server-refused item (REQ-W01-05). See DELTA_REVIEW.md.
