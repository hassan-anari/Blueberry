# PRV-INT01 — Consolidated PRV finding disposition register (Issue #136)

Integrated candidate: branch `integration/prv-int01-final` (Draft PR #147), frozen base `90a37f58`. "Engineering
accepted" means the workstream's own gate plus the integrated gates in `HANDOFF.md` §5; **no finding is closed by CI
alone** — each product finding stays open for the owner's physical retest on the 0.3.0 engineering installer
(`OWNER_PROCEDURE.md`). Nothing below is a release or production acceptance.

| ID | Workstream (frozen head) | Disposition in the integrated build | Remaining condition |
|---|---|---|---|
| PRV-001 | R01 #137 `6777a583` | Fixed: startup recovery gate before workspace entry; diagnosis classes (fresh/current/older-supported/stale binding/incomplete/unknown/corrupt/foreign prototype/newer/interrupted, busy, update restore); non-destructive set-aside with consent; retry/exit | Owner physical retest |
| PRV-002 | R02 #138 `876f09d6`, R03 #142 `1cfcfa0d`, R09 #140 `b24e4847` + INT01 wiring | Engineering accepted: one catalogue + download path (R03), one native folder import (R02; pinned ids through R03's service), lifecycle UI, Models prepared on this device (R09) with notification, quiescence, R03 links for blocked requirements, ASR picker / Subtitle Optional → Models | Owner physical retest; real-weight preparation/inference on RD-A/RD-B owner-run; public acquisition of held identities blocked by B-1/B-2/B-3 |
| PRV-003 | R03 #142 | Fixed for the engineering tooling (declared PyYAML, clean-venv preflight); not part of the normal user workflow any more | — |
| PRV-004 | R02 #138 | Fixed: *Add packages from a folder* in every state incl. empty registry; native folder/file pickers | Owner physical retest |
| PRV-005 | R03 #142 | Engineering accepted: essential media provisioned in-app from the owner's verified files and offered at first use; public essential download HELD (B-1/B-2(i)) | Public closure needs B-1/B-2 owner/legal decisions |
| PRV-006 | R04 #143 + INT01 (caps on registry revision) | Fixed: SUB-01 Import video = existing Media import; Media import/probe/preview independent of ASR; truthful registry-read capability rows that follow the registry revision in the same session | Owner physical retest |
| PRV-007A | — | Deferred (no supported Price Emphasis renderer); unchanged | Owner prioritisation |
| PRV-007B | — | Deferred (subject mask + compositing); unchanged | Owner prioritisation |
| PRV-008 | R02 #138 + INT01 | Fixed: `bb_pkg_notify_changed` / `bb_pkg_registry_revision` from every mutation attempt (central ops, R03 jobs via `bb_ops_refresh_list`, R09 preparation, Director/Subtitle kits, Semantic Optional); consumers re-read on revision change only | Owner physical retest |
| PRV-009 | R05 #139 `2015c406` | Fixed: Save / Discard / Stay on leaving a changed Brand section | Owner physical retest |
| PRV-010 | R05 #139 | Fixed: calendar-aware Brand date input (Jalali/Gregorian, Persian/Latin digits, leap Esfand), canonical Gregorian storage | Owner physical retest |
| PRV-011 | R01 #137 | Fixed: mandatory initial workspace + named Brand; last valid workspace/Brand restored, otherwise chosen | Owner physical retest |
| PRV-012 | R06 #145 `91d06cb1` | Fixed: content title rename | Owner physical retest |
| PRV-013 | R06 #145 | Not reproduced as duplication; Activity labels stage changes (meaningful history) | Owner physical retest |
| PRV-014 | R06 #145 | Fixed: truthful next step + approved-content Composer handoff; external scheduling not admitted (deferred) | Owner physical retest |
| PRV-015 | R06 #145 | Fixed: board columns wrap; Archive reachable EN/FA | Owner physical retest |
| PRV-016 | R07 #141 `84c49394` | Fixed: live Overview projections of the open Brand; online metrics stated not connected, never 0 | Owner physical retest |
| PRV-017 | R06 #145 | **Deferred, NOT fixed**: permanent deletion fails closed (`BB_CONTENT_DELETE_ADMITTED` 0, CI-checked); Archive operational | Owner-approved native + server + sync live-parent guard |
| PRV-018 | R07 #141 | Fixed: applied plan slots projected in Calendar read-only, no duplicate records | Owner physical retest |
| PRV-019 | R08 #144 `09ad8042` | Existing Director functionality wired; object insertion/removal deferred | Feature wave |
| PRV-020 | R08 #144 | Material editing deferred | Feature wave |
| PRV-021 | R08 #144 | Resource release + lazy session lifecycle; metric for the original observation still owner-pending | Owner measurement |
| PRV-022 | R04 #143 | Root cause source-confirmed and fixed (quoted paths, distinct refusal reasons, Browse); SRT/JSON import independent of Media/ASR | Owner physical repro/retest |
| PRV-023 | — | Deferred (product education) | Later API/provider wave |
| PRV-024 | — | Deferred (operational AI Agent; existing Agent path unchanged) | Later API/provider wave |
| F (common CI) | INT01 | Fixed: generic fixture interpreter selection for `test_prep_fixture` (no exclusion, no pin change) | — |

Unchanged and still open: physical **A1–A10** and Persian **B1** (#105, #58) pending; historical **QA4 FAIL**; public
distribution holds **B-1/B-2/B-3**; production Trust & Signing deferred; V2 *AI Production Studio* (#146) documentation
only (BB-FUT-013–022 NOT_IMPLEMENTED).
