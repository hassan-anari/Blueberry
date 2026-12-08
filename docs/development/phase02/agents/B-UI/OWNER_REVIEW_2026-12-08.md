# Owner UI acceptance and final polish checkpoint — 2026-12-08

## Scope and evidence

- Workstream: B-UI; existing Draft PR #14, `phase02/native-ui`.
- Owner-tested executable revision: `28ddfd87bd0bb0c3fbc731760c428af93311564a`.
- Prior handoff checkpoint: `da782f690d0890e8f0e4e19ce898cfefdad5c2f7` (documentation only).
- Windows push run [48109073516](https://github.com/hassan-anari/Blueberry/actions/runs/48109073516), PR run [48109092868](https://github.com/hassan-anari/Blueberry/actions/runs/48109092868): all three configurations succeeded; 49 CTest entries in real configurations, four pre-existing skips, not passes. Win32 screenshots 16/16 and UIA walks 7/7 as recorded in HANDOFF.md.
- [Unsigned engineering artifact](https://github.com/hassan-anari/Blueberry/actions/runs/48109073516/artifacts/16189133219).
- EXE SHA-256: `8913a9be0374126be84433dbbccff7a2d2adc6233a883e4730755527793f495b`.
- Owner's second physical Windows review: overall appearance and the revised UI accepted; owner reports the remaining previously reported problems are correct in this revision, and requests the refinements below. The supplied screenshot is of the Persian dark Overview. No additional resource measurements, detailed per-test checklist or physical test logs were supplied. This is an owner feedback record, not a substitute for independent QA.

## Accepted / closed owner feedback

| Item | Disposition |
|---|---|
| Overall layout and visual direction | Owner accepted for the current Foundation scope, subject to the remaining polish and real-service integration. |
| R1 / M-ICON-01: Hugeicons Stroke Rounded | Owner accepted the revised appearance. Migration implemented, automated coverage verified; supersedes Lucide in executable UI per DEC-021. Full DPI/route inventory acceptance is not independently established by this feedback. |
| R2 / M-PERF-01: excessive idle rendering | Implementation corrected and frame-count CI regression passed; owner reports the revised version is OK. Close the original qualitative complaint. The controlled five-minute CPU/GPU/RAM benchmark on the owner's physical GPU remains NOT RUN / no measurement supplied. CI used software rendering. |
| R3 / M-RTL-01: directional icons | Owner reports corrected; automated EN/FA resolver and rendered-direction regressions passed. Formal exhaustive manual matrix not supplied. |
| R4 / M-JOB-02: Jobs/Notifications popover | Owner reports corrected; automated interaction regression 113/113 as documented. Formal manual subcase matrix not supplied. |

No new issue was reported with the original four corrections. Do not reopen them without a concrete regression. Do not infer completion of untested accessibility, IME, DPI, cloud, security or other manual gates. Independent BB-CUI-SEC-01 and final integrated acceptance remain outstanding.

## Approved follow-up requests — OPEN, final UI polish pass

The owner approves the existing design and asks for the following targeted improvements, not a redesign. Implement together with the final UI service adoption, after Storage and Packages have delivered their candidates. IDs and acceptance detail below are proposed engineering tracking labels/criteria for the owner's stated requests; implementation is not yet done.

### UI-POLISH-01 — Overview card alignment
- Screenshot observation: in FA/dark, the top of the “منتظر شما” (Waiting for you) card is above the main “فضای کار خود را راه‌اندازی کنید” (Set up your workspace) card under Continue work.
- Align the upper card boundaries of the two Overview columns, accounting for the section heading; use the existing spacing/grid tokens.
- Verify EN/FA, Dark/Light, minimum and standard window sizes, empty and populated fixture states. Preserve existing section structure and alignment when RTL is switched.

### UI-POLISH-02 — restrained native transitions
- Add smooth opening/closing transitions to the AI side panel, page changes, and appropriate overlays/expandable panels.
- Proposed implementation guidance: short, subtle fade/slide (approximately 140–220 ms, tune to feel); no unnecessary delay to interaction, no heavy graphics dependency.
- Respect Reduce Motion and accessibility settings; preserve focus, hit-testing, RTL direction, dismissal, IME and UIA semantics.
- Event-driven rendering must remain intact: schedule frames only while a transition is active; return to idle when it settles; no permanent animation or redraw loop. Test interrupted/reversed transitions and minimized windows.

### UI-POLISH-03 — reusable Skeleton and Thinking states
- Provide reusable skeletons for cards, lists/rows and charts, and a visually coherent progress state for future async content and AI surfaces.
- Owner prefers “Thinking...” instead of generic “Loading” copy; localize appropriately in FA and preserve clear accessible status.
- Use skeletons/Thinking only during a genuine pending operation (or explicitly labelled design/test preview). For not-implemented, unavailable, offline, empty or failed services, show truthful distinct states; never imply an unavailable backend is actively working or display invented real data.
- Support completion, error, cancellation and timeout without indefinite animation. Respect Reduce Motion and idle rendering.
- Fixtures for populated Overview may be used in tests/preview only, not seeded into a user's real workspace.

## Remaining integration and acceptance

- Accepted Core contract v1.2.0 is at integration `2baa1ed8a1442c7c09d9f95ecce8c192dbd9e091`; CR-002 r2 accepted separately. Do not confuse the standalone UI artifact with the integrated build.
- Adopt REQ-6 job cancellation by ID (terminal STATE) and REQ-7 structured path refusal reasons; wire real settings persistence, Storage/Packages capabilities and the planned SET-02/SET-05/OV-05 surfaces as available within Phase 02.
- Synchronize active Hugeicons references, dependency pins, notices, design tokens/specifications and QA inventory through the appropriate owners. Keep frozen historical screenshot evidence unchanged. DEC-021 supersedes the earlier icon decision.
- Verify new polish and integration in the final UI candidate, then independent QA and G3 combined acceptance.
- Existing manual test requirements in TESTING.md remain applicable. The owner's qualitative feedback is captured here; it does not mark unreported detailed checks PASS.
- TD-F32/F-33 remains an open release gate; engineering builds must run non-elevated. No release, no Phase 03, no P0 waiver.

## Owner coordination decision

UI is on hold at this accepted visual checkpoint. Do not start another UI task now. Storage (C) and Packages (D) continue their existing assignments. Await their reports before issuing the consolidated final UI polish/adoption task. No new merge authorization is implied by this record.
