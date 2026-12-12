# [PH03][B] B-UI — UI polish backlog (non-blocking)

Source: independent UI QA PH03-E05, `qa/phase03/native-ui/PH03_NATIVE_UI_REVIEW.md` (PR #47, b8ab77b), §3 and §5.
None of these is a defect of PR #33; each is a separate, later polish item. Status: OPEN unless noted.

| ID | Item | Origin | Suggested change | Status |
|---|---|---|---|---|
| O-1 | Duplicate accessible names for different controls on one page: "Account" (AUTH-03 header button + page button), "Job center" (HOME-01), "Notifications" (LIB-01) | PR #33 / Phase 02 | Distinguishing names (e.g. "Account menu" / "Account settings"); do before the hardware Narrator pass | OPEN |
| O-2 | FA sidebar workspace status ellipsised at 1280x720 ("هیچ فضای کاری ب..."); full text in the accessible name | PR #33 | Two-line status or tooltip on the truncated label; no layout change without owner approval | OPEN |
| O-3 | SET-05 FA shows raw `BBF_OK` and version strings | Phase 02 (pre-existing) | Localised status labels | OPEN |
| O-4 | SET-01 "Reduce motion" switch 36x20 and LIB-01 segmented options 20 px high: below 24 px target | Phase 02 (pre-existing) | Raise hit areas to >= 24 px | OPEN |
| O-5 | `sync_json` has no explicit "offline" or "snapshot/stream-reset recovering" state; these fall to `sync.error` | Integration requirement | Add states when the sync service is bound (see INTERFACE_REQUIREMENTS / handoff integration obligations) | OPEN (integration) |
| N-1 | `bb_shell_packages.c` diagnostics row still reads legacy `bbf_net_authorized()` (display only; actions use per-action grants) | PR #33 | Show grant holder count from N-11 when Core exposes it | OPEN |
| QA-PH03-UI-01 | Failed confirmed switch discarded drafts | PR #33 | Fixed in PH03-B02 (772d0d3) with regression GRD-03b-equivalent in test_ui_workspace §4b | CLOSED (pending delta review) |
