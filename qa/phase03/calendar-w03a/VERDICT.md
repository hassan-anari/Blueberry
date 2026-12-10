# PH03-W03-QA01 — FINAL-CALENDAR-W03A-VERDICT

QA-only record. No implementation change, no ABI or wire admission, no merge, no activation, no deployment.

## 1. Verdict

**NOT ACCEPTED — engineering product verdict: NO-GO for Calendar promotion until one targeted CAL-06 correction lands.**

CAL-01..CAL-05 and CAL-07..CAL-09 are ACCEPTED in the declared W03-A scope. CAL-06 is NOT ACCEPTED: the owner's
calendar-type inversion is reproduced in the rendered UI (section 3). Rendering of each calendar system is correct;
the defect is that the user's explicit calendar choice is silently replaced whenever the interface language changes,
so the page shows the other calendar than the one the user selected, and the shown calendar disagrees with the
persisted `ui.calendar` value until the next restart.

## 2. Exact inputs and identities

| Item | Identity |
|---|---|
| PR | #87 `phase03/calendar-w03a` -> `phase03/integration` (Draft) |
| Executable candidate (exact head) | `33b694696177c151add1e8c2a3b784849a2897ce` |
| Records head | `4846d63be51669e1ed4eda01c0a9e39190e94be9` (docs only, `[skip ci]`, no CI on this SHA) |
| Calendar run (push, exact head `33b6946`) | 48614283052 — success (release + debug-asserts) |
| Shared Windows build (pull_request, **merge ref**) | 48614300833 — success; checkout `d2dd26f` = "Merge 33b6946 into 8fbe9f6" |
| Artifact `blueberry-w03a-evidence-release-1` (id 16439766106) | `sha256:cb6c3dee6a32ac902fe81bcd7f8bd70454d5a77bf62b4e7c8c5f568db4cf5316` (downloaded; local ZIP sha256 matches) |
| Artifact `blueberry-w03a-win64-33b694696177` (id 16437538477) | `sha256:a7d58d7c2ba10127fd626da7a96f88c320392be538c62aad9a4453687d1301da` |
| Artifact `blueberry-w03a-evidence-debug-asserts-1` (id 16437009213) | `sha256:3fd9cc7f49bb69ef04a6ec41a0c0baeee318895036bf9ec6ea2196d9db0b8a68` |
| Merge-ref artifact `blueberry-ph03-win64-d2dd26f95180` (id 16437819329) | `sha256:13a98750cdf3e980fd036eb6642dbfabae2d7e658384010de187f319236e919a` |
| Merge-ref evidence release / debug-asserts / stubs | `sha256:b07eec0d…4f83` / `sha256:061c851f…564d` / `sha256:9314e76c…9a68` |
| Promoted baseline at QA time | `phase03/integration` = `ac7f57bfc859` (Media/ASR promotion landed during this task) |
| Design / binding | PR #78 `5e724151`, Issue #79, `docs/design/layouts/PLAN-02-Calendar.png` |

Exact-head vs merge-ref distinction: run 48614283052 tested `33b6946` itself; run 48614300833 tested merge ref
`d2dd26f` (`33b6946` + `8fbe9f6`, the Subtitle-integration head). The HANDOFF states base `1b9270d` "unchanged since
branch"; that is the branch point, not what the PR build merged. No CI has run on `33b6946` merged with `ac7f57bf`.

## 3. CAL-06 reproduction (mandatory requirement)

Method: QA probe `tests/qa_cal06_probe.c` (QA-only) on the headless native shell built from `33b6946` (Linux, zig cc
0.17.1, `-DBB_FETCH_DEPS=ON`), REAL SQLite store and REAL settings file (`bbf_settings_open`), switching the calendar by
**pointer clicks on the drawn segment**, then reading the accessibility tree (what is drawn) and writing PNGs.
`test_ui_calendar` itself also passes locally on this build (82 s).

### 3.1 What is correct (rendered)

| Check | Result |
|---|---|
| Click Gregorian / Jalali, EN+FA x Light+Dark, Month / Week / List, selected day 10 Dec 2026 | 24/24 PASS: primary label `10 December 2026` / `19 Azar 1405` (`۱۰ دسامبر ۲۰۲۶` / `۱۹ آذر ۱۴۰۵` in FA), segment value = clicked label, selection kept, 3 entries kept |
| EN + Jalali and FA + Gregorian (non-default pairs) render correctly | PASS (`en-dark_click-jalali_month.png`, `fa-light_click-gregorian_month.png`) |
| Reference dates rendered in both systems | 10 Dec 2026 = 19 Azar 1405; 21 Mar 2026 = 1 Farvardin 1405; 20 Mar 2026 = 29 Esfand 1404 — PASS EN and FA |
| Navigation, Jalali mode, from 29 Esfand 1404 | Next -> 2026-03-21 (1 Farvardin 1405); Previous -> 2026-02-20 (1 Esfand 1404); Previous -> 2026-01-21 (1 Bahman 1404); Today -> 2026-12-10 — PASS |
| Navigation, Gregorian mode, from 20 Mar 2026 | Next -> 2026-04-01; Previous -> 03-01; Previous -> 02-01; Today -> 12-10 — PASS |
| Move across 30 Azar / 1 Dey in Jalali mode, back in Gregorian mode | stored `start_date/end_date` 2026-12-22..24 then 2026-12-21..23: Gregorian storage never shifted — PASS |
| Switching system keeps selected date and events; stored dates unchanged | PASS |
| Restart persistence of a clicked choice (real settings file) | EN chose Jalali -> restart shows Jalali; FA chose Gregorian -> restart shows Gregorian — PASS |
| Leap years / month and year boundaries (CAL-T01: every day 1990..2060 round trip, leap Esfand 1399/1403/1408) | PASS (CI + local) |

### 3.2 Reproduced defect — CAL-06-B1 (blocker)

`bb_ui_state_set_locale` (`src/ui/bb_ui_state.c` ~L175-178) treats a calendar choice that equals the *old* language's
default as "no choice" and overwrites it with the *new* language's default. It does not save `ui.calendar`.

| User action (pointer clicks) | Page shows after language switch | After switching back | Persisted `ui.calendar` |
|---|---|---|---|
| EN, select **Jalali** -> FA -> EN | Jalali | **Gregorian** | jalali |
| EN, select **Gregorian** -> FA | **Jalali** | Gregorian | gregorian |
| FA, select **Gregorian** -> EN | Gregorian | **Jalali** | gregorian |
| FA, select **Jalali** -> EN | **Gregorian** | Jalali | jalali |

All 4 FAIL the requirement "calendar preference is independent of UI language and text direction". The user selected
one system and the page displays the other — the observed inversion — and the next restart silently flips it back to
the persisted choice. Evidence: `evidence/independence_en-chose-jalali_after-fa-and-back.png` (Gregorian shown after
the user selected Jalali), `evidence/probe_run.log`.

Contributing UX defect CAL-06-F2 (same correction): the two controls for the same setting use opposite segment
order. Settings > Calendar is `Jalali | Gregorian` (`bb_shell_settings.c` L204-217, index 0 = Jalali); the Calendar
page toolbar is `Gregorian | Jalali` (`bb_shell_calendar.c` L896-908, index 0 = Gregorian). The same visual position
means opposite systems on the two screens, in both LTR and RTL.

Why CI did not catch it: `test_ui_calendar` sets `st.calendar_jalali = fa` directly after every `set_look`, never
clicks the calendar segment, never renders EN+Jalali or FA+Gregorian, and never changes language after a choice.

Required targeted correction before promotion (W03-A owner; touches the shared `bb_ui_state.c` minimally):
1. Language change never alters an explicit `ui.calendar` choice (track "explicitly chosen" or read the persisted key;
   only an unset preference may follow the language default).
2. One segment order for the calendar choice on Settings and on the Calendar toolbar.
3. Regression test that clicks the drawn segment in all four looks, changes language afterwards, restarts with the real
   settings file, and asserts the rendered label (reference dates above).

## 4. CAL-01..CAL-09 acceptance matrix

| ID | Feature | Verdict | Basis |
|---|---|---|---|
| CAL-01 | Month / Week / List over brand-scoped `calendar_entry` + `content_item` | ACCEPTED | Win32 + headless PNGs; probe 3 views x 2 systems x 4 looks consistent dates and entries |
| CAL-02 | Previous / Today / Next, day selection, today marker, RTL mirroring | ACCEPTED | probe nav (both systems); Win32 FA PNGs: rows Sat->Fri right-to-left, prev/next and ±1-day icons mirrored |
| CAL-03 | All-day filming / editing / approval create, date range ≤ 31 d, optional content, one dependency | ACCEPTED | T04 (CI + local); probe created 1-, 2- (year boundary 20-21 Mar) and 3-day (Azar/Dey) entries |
| CAL-04 | Move / delete bound to exact base rev + sha256; stale refused, nothing retried | ACCEPTED | T06/T08/T09; code: `bb_cal_update/delete` require base rev+sha; stale-refused PNG |
| CAL-05 | `depends_on` warnings both directions, unresolved/uncheckable, explicit "Move anyway" | ACCEPTED | T07/T10/T11; dependency-warning PNG |
| CAL-06 | Jalali / Gregorian primary calendar | **NOT ACCEPTED** | CAL-06-B1 (+F2), section 3 |
| CAL-07 | Open content -> PLAN-04 at exact id, head (`bb_content_request(id, 0)`), no revision claim | ACCEPTED | T11; code L418 |
| CAL-08 | Loading / unavailable / error / empty / pending sync / refused-conflict / read-only | ACCEPTED | T02/T03/T14; linked-readonly-pending PNGs EN + FA |
| CAL-09 | Scope key (generation, workspace, brand); persistence after reopen | ACCEPTED | T05/T12 |

Cross-cutting, accepted: writes only `calendar_entry` (no `content_item` write path in `bb_calendar.c`; T06 asserts
the content head unchanged); approval entry states it approves nothing (rendered); authority fail-closed
(`bb_cal_authority`: only `link_state == "local"` writes; linked / paused / unknown -> `BBF_E_FORBIDDEN`, T14).
Truthfully unavailable and not regressions: timed publication (PRE-01; stored timed entries read-only with stored
zone), publication status (PRE-07), occasions (PRE-06), blocked days and crew (PRE-08), cadence / rebalance (PLAN-03).

## 5. Visual acceptance

Inspected: 8 Win32 window PNGs (EN/FA x Light/Dark x 1600x1000 / 1280x720) + 24 headless PNGs from the exact-head
artifact, plus 15 independent probe PNGs in `evidence/`.

| Check | Result |
|---|---|
| Persian digits, Jalali and Persian Gregorian month names | PASS |
| Mixed-direction titles (FA title in EN, EN title in FA) | PASS |
| Navigation mirroring | PASS |
| Keyboard focus (Tab reaches view controls, Today, each day, entries) | PASS (T13, CI); not re-walked by QA |
| Overflow at 1600x1000 | PASS |
| Overflow at 1280x720 | PASS-with-note F-3: month cells ellipsize the secondary date (`۱۰ دس…`) and chip titles to `QA…`; never cut half-way; full date in the day panel and accessible name |
| Representative measured contrast (rendered pixels, WCAG ratio) | EN-light: secondary date 5.13, period line 5.38, out-of-period date 5.05, chip title 13.0, Today badge 5.23, note 5.49. EN-dark: secondary 5.42, period 8.80, chip 13.83, Today badge 7.31, today marker 9.71. FA-light secondary 5.05; FA-dark secondary 5.35. Disabled "Occasions" label 2.73 (light) / 4.07 (dark): below 4.5 but a disabled control (WCAG 1.4.3 exempt); recorded, not a blocker |
| Minor F-4 | the last action message keeps the language it was created in (`Entry created.` shown in FA after a language switch) |

Explicitly UNVERIFIED (unavailable to QA): physical IME entry of Persian titles, Narrator / screen-reader speech, real
per-monitor DPI at 125 % / 150 %, physical Windows window interaction (QA probe ran on the headless native shell;
Win32 behaviour is from the exact-head CI PNGs/UIA walks).

## 6. Integration

Trial merge of `4846d63` into promoted baseline `ac7f57bf`: **clean** (local `084ce4cc`). `1b9270d..ac7f57bf` touches
only `engines/{media,semantic,subtitle}/CMakeLists.txt` among shared paths; no overlap with W03-A.

| Workstream (head) | Shared-file overlap with W03-A | Trial merge on top of W03-A+baseline |
|---|---|---|
| Director Studio #86 `884e3541ca` | i18n en/fa, `bb_router.c`, `bb_shell.c` | 1 textual conflict, `bb_shell.c` (adjacent include + adjacent route-dispatch line; keep both). i18n merged: 912 keys, no duplicates, EN/FA parity. Router: DIR-03 under `#ifdef BB_ENG_DIRECTOR_STUDIO`, default count 14 unaffected |
| Subtitle Studio #93 `6eca3a50c1` | i18n en/fa, `bb_router.c`, `bb_shell.c` | same pattern: 1 adjacent conflict in `bb_shell.c`; i18n 974 keys, no duplicates, parity; SUB-01/02/04 under `#ifdef BB_ENG_SUBTITLE_STUDIO` |
| Media workflow #101 `4c16191132` | none | clean; i18n 801 keys, no duplicates |
| Agent #67 `9997bde0e2` / #48 `1ff36a1519` | `src/ui/CMakeLists.txt`, `bb_router.c`, `bb_shell.c`, `tests/ui/CMakeLists.txt`, `test_ui_router.c` | conflicts exist **without** W03-A too (based on `integration-candidate`; `bb_shell_priv.h` conflict is not W03-A's). W03-A adds: router available count 13 -> 14 and the PLAN-02 assertion in `test_ui_router.c`, which Agent must rebase over |

Known flake W01 `test_ui_content_bounds` B05 remains linked to Issue #90 (open); not exercised or broadened here.

## 7. Blockers (genuine only)

1. **CAL-06-B1** language change overrides the explicit calendar choice; display and persisted value diverge
   (includes F2 opposite segment order). Blocks Calendar promotion.

Non-blocking: F-3 (1280x720 ellipsis), F-4 (message language), disabled-label contrast note, HANDOFF base statement
(`1b9270d`) vs actual merge-ref base `8fbe9f6`.

## 8. Finite integration closure plan

1. W03-A owner: CAL-06 correction (section 3.2 items 1-3) as one checkpoint on `phase03/calendar-w03a`; rebase/merge
   onto `ac7f57bf` first.
2. CI on the new exact head: `phase03-w03a-calendar` (push) and `phase03-build` (PR merge ref, now against `ac7f57bf`);
   record both SHAs separately, plus artifact digests.
3. QA targeted recheck of CAL-06 only: rerun `qa_cal06_probe` against the new head (expect 0 fails) + inspect the new
   Win32 PNGs for EN+Jalali and FA+Gregorian. No re-audit of CAL-01..05/07..09 unless shared files change beyond
   `bb_ui_state.c`, `bb_shell_settings.c`, `bb_shell_calendar.c`, calendar tests.
4. Owner merges in this order to keep conflicts one-line: W03-A, then Director #86 / Subtitle #93 resolve the adjacent
   `bb_shell.c` lines (keep both); Agent #67/#48 rebase onto integration and update `test_ui_router.c` count.
5. G-OWNER physical checks (IME, Narrator, DPI) remain open and owner-run.

## 9. Remaining Calendar dependencies and PLAN-03 handoff

1. I02 authority (#81 / OD-PO-*): linked-workspace writes stay unavailable until effective permission and server
   reauthorisation; then enable through `bb_cal_authority`.
2. PRE-01 zone resolution (OD-PL-01): timed publication create/move.
3. PRE-08 typed `blocked` kind (OD-PL-03) and BRAND-02 crew data.
4. PRE-06 occasions pack; PRE-07 / Phase 07 publication status.
5. Drag-and-drop move (stage-changing drags need PRE-02).
6. PLAN-03 Plan Builder (W03-B) handoff: consume `calendar_entry` through `bb_calendar.h` (exact-base update/delete,
   `depends_on`, authority gate) — do not add a second write path or stage policy; provide the cadence check and the
   Agent rebalance proposal that PLAN-02 currently shows as unavailable; reuse the corrected single `ui.calendar`
   preference (after CAL-06-B1) for every date label; router PLAN-03 is still NOT_IMPLEMENTED and its availability
   changes the `test_ui_router` count again.

FINAL-CALENDAR-W03A-VERDICT: **NOT ACCEPTED (CAL-06). CAL-01..05, CAL-07..09 ACCEPTED. Targeted correction required before promotion.**
