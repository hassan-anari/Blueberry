# PH03-W03-A — PLAN-02 Calendar product slice — HANDOFF

Status: **READY-FOR-CALENDAR-CAL06-DELTA-ACCEPTANCE** (task PH03-W03-A-R01, targeted CAL-06 correction after QA #102).
Branch `phase03/calendar-w03a`, Draft PR #87 to `phase03/integration`. Do not merge; no production activation.
G-OWNER (physical owner GUI test) stays open. The original W03-A record follows the R01 section unchanged.

## R01 — CAL-06-B1 + CAL-06-F2 correction (delta only)

### Identity

| Item | Value |
|---|---|
| **Executable candidate (exact head CI ran on)** | `4c7b225e0f0b0d902b19dae959815dee667aaa37` |
| Previous executable / records | `33b694696177c151add1e8c2a3b784849a2897ce` / `4846d63be51669e1ed4eda01c0a9e39190e94be9` |
| QA input | PR #102 `929638c722f510028d9fb8849fa251b0cb4a3252` (NOT ACCEPTED CAL-06; CAL-01..05/07..09 ACCEPTED) |
| Promoted baseline | `ac7f57bfc85978a27d2343b7bb54ac5f97ef0c0c`, merged forward into the branch (`caa262d8`, clean, no W03-A overlap) |
| Combined-baseline merge ref (PR build) | `5cb10edb78aeadf9d7f345ffd84af3f9b59d10e8` = "Merge 4c7b225 into ac7f57bf" |
| Forward commits | `caa262d8` baseline merge · `26aecc8b` fix · `db06a6f9` regressions · `4c7b225e` gcc format-truncation fix in the new tests; this HANDOFF is docs-only `[skip ci]` |
| Native ABI / wire | unchanged (no `include/` header touched). Product delta = `src/ui/bb_ui_state.{c,h}`, `bb_shell_settings.c`, `bb_shell_calendar.c` |

### What changed

* **B1** `bb_ui_state.calendar_explicit`: set when a valid `ui.calendar` is read from the settings file or when the
  user chooses a system (`bb_ui_state_set_calendar`, the single call both controls make; it persists `ui.calendar`).
  `bb_ui_state_set_locale` changes the calendar only while no explicit choice exists (initial language default:
  EN Gregorian, FA Jalali) and never writes `ui.calendar`. An invalid stored value stays "not a choice" (default,
  not rewritten), as before.
* **F2** one semantic segment order `BB_CALSEG_GREGORIAN = 0, BB_CALSEG_JALALI = 1` with shared label keys
  (`bb_calseg_label_key`) on Settings > Calendar and the Calendar toolbar; the segmented control mirrors it in RTL
  (FA: Jalali left, Gregorian right on both screens). Settings' control now also carries the `set.calendar` a11y node.
* Date handling untouched: selection is an absolute day number, entries store Gregorian `start_date`/`end_date`.

### Regression results

| Check | Where | Result |
|---|---|---|
| QA `qa_cal06_probe` (unchanged QA source from #102, real storage + real settings file, pointer clicks) | local Linux headless, zig cc 0.17.1 | **after: 30/30 PASS, `probe fails=0`** (24 click/look/view + 4 independence + 2 restart); same probe on the old UI code: `probe fails=4` (the 4 independence rows) |
| `test_ui_calendar_pref` (new) R01 unset default + no write, R02 one order LTR/RTL on both controls, R03 4 looks x 2 systems x 2 controls x Month/Week/List by clicks (48 renders), R04 4 language/calendar combinations x 6 repeated language switches x 3 views, R05 restart for all 4 combinations after a language change; stored Gregorian dates and selected day asserted throughout | local Linux; Windows CI release + debug-asserts | **208 passed, 0 failed** (local); PASS in both CI configs. On the old UI code the same test fails 75 checks (R02 settings order, R03, R04, R05) |
| `test_ui_calendar_pref_window` (new) real Win32 window, populated PLAN-02, 8 separate processes over one real settings file: before (unset) -> Jalali chosen (Month/Week/List) -> restart + Gregorian chosen (Month/Week/List) -> restart; 4 looks each, language changed between every shot | Windows CI | PASS; 32 PNGs + 8 UIA walks. UIA text of the real window: before EN `10 December 2026` / FA `۱۹ آذر ۱۴۰۵`; Jalali: EN `19 Azar 1405`, FA `۱۹ آذر ۱۴۰۵`; Gregorian: EN `10 December 2026`, FA `۱۰ دسامبر ۲۰۲۶`; restart: Gregorian kept in EN and FA; other system's label absent in every walk |
| All ui suites (exact head) | W03-A workflow | 32/32 release, 32/32 debug-asserts (incl. `test_ui_calendar`, `test_ui_calendar_window`, W01 suites, router, i18n) |
| All suites (combined-baseline merge ref `5cb10ed`) | phase03-build | stubs, release **147/147**, debug-asserts **147/147** |

Note: ctest keeps only the first 1 KiB of a passing test's output, so the CI junit shows the first R02/phase lines;
the full per-case lines are in `cal06-r01/local-linux/*.log` and the CI evidence carries the PNGs + UIA TSVs.

### CI (exact head `4c7b225`, combined merge ref `5cb10ed`)

| Workflow | Run | Result |
|---|---|---|
| phase03-w03a-calendar (push, exact head) | https://github.com/hassan-anari/Blueberry/actions/runs/48636545515 | release + debug-asserts PASS |
| phase03-build (pull_request, merge ref `5cb10ed` = head + `ac7f57bf`) | https://github.com/hassan-anari/Blueberry/actions/runs/48636558121 | stubs, release, debug-asserts PASS |
| phase03-win-e2e / phase03-e2e / contracts-v1 / server-ci / qa-phase03-backend-validation | runs 48636558080 / 48636558151 / 48636558256 + 48636545558 / 48636558407 / 48636558084 | PASS |

Superseded own runs cancelled: 48635999848 / 48636020991 (head `db06a6f`, gcc `-Werror=format-truncation` in the new test).

### Artifacts (separate; digests as GitHub reports them)

| Kind | Artifact | Digest |
|---|---|---|
| Runnable (exact head) | `blueberry-w03a-win64-4c7b225e0f0b` (id 16452566507) | `sha256:a27983030e5629d6c180a925b3cb611b64dd0409eeed1b2c70f912847a1f8e4e`; `blueberry.exe` `286f3e20384cc10e9f7582629ce6d2a99c0ac3565e7b6f7605b1ad13270927de` |
| Evidence (exact head, release) | `blueberry-w03a-evidence-release-1` (id 16452536506) | `sha256:fbcf0ab8a3017940c38f9fbaec2080b04d8a0ed1de6650c263e538ab00afa53c` (`ui-window-w03a/cal06/<phase>/`, `ui/W03A_CAL06_*.png`, `cal06_summary.txt`) |
| Evidence (exact head, debug-asserts) | `blueberry-w03a-evidence-debug-asserts-1` (id 16452696704) | `sha256:dc4d2ccd0a644c43c3c799ca03773c1d6915281d083662f3a1d9a7f0b6183e3e` |
| Runnable (combined merge ref) | `blueberry-ph03-win64-5cb10edb78ae` (id 16451863039) | `sha256:4f1356994ba90f63324736fbe035c6d792e8e3b1a727e5eb65623f49f1b5d32c` |
| Evidence (combined merge ref) | release / debug-asserts / stubs (ids 16452840573 / 16451238307 / 16449564896) | `sha256:a3d3037b…b208b` / `sha256:a918791d…d82a` / `sha256:7c6f758f…16d5f` |
| Local Linux logs | `cal06-r01/local-linux/` (probe before/after, regression before/after, ui ctest summary, PNG hashes) | in this commit |

### Scope kept

CAL-01..05 and CAL-07..09 not reopened (no change to their code paths); W01 flake (#90) not touched; no Calendar
feature added. Non-blocking QA findings F-3 (1280x720 ellipsis) and F-4 (message language) remain as recorded by QA.

### Next action

Focused CAL-06 delta acceptance on `4c7b225`: rerun `qa_cal06_probe` (expect `probe fails=0`), inspect
`ui-window-w03a/cal06/*` (EN + Jalali, FA + Gregorian, restart). Then owner merge decision per QA #102 section 8.

---

## W03-A original record (candidate `33b6946`)

### Candidate identity

| Item | Value |
|---|---|
| Executable candidate (exact head CI ran on) | `33b694696177c151add1e8c2a3b784849a2897ce` |
| Base | `1b9270d0e1011bf7f86df5ca2b210d786cdddd20` (`phase03/integration` head, unchanged since branch) |
| Later commits | docs-only (this HANDOFF), `[skip ci]` |
| Native ABI / wire | unchanged (contract 1.5.0 build, storage sync 1.4.0 calls only; no header in `include/` touched) |

## Frozen inputs

Baseline `1b9270d`; design PR #78 `5e724151` (`PLANNING_IMPLEMENTATION_PLAN.md` §3 W03-A); binding Issue #79
(OD-PL-05, OD-PL-01, OD-PL-03, OD-PL-04, OD-PO-03, OD-AG-01, OD-CD-*); layout `docs/design/layouts/PLAN-02-Calendar.png`
(+ `variants/`); W01 Content Workspace (`bb_content.h`, `bb_content_request`).

## Completed feature IDs

| ID | Feature | Evidence (CAL-T = `tests/ui/test_ui_calendar.c`) |
|---|---|---|
| CAL-01 | Month / Week / List over brand-scoped `calendar_entry` + `content_item` (names from content) | T04, T13 |
| CAL-02 | Previous / Today / Next, day selection, current-day marker; RTL mirrors rows and direction | T13, screenshots |
| CAL-03 | Create all-day filming / editing / approval (`all_day:true`, Gregorian `start_date`/`end_date`, ≤ 31 days, optional content, title, one dependency) | T04 |
| CAL-04 | Move (±1 day, move to selected day) and delete (confirmed), bound to exact base rev + sha256; stale = refusal, re-read, nothing retried | T06, T08, T09 |
| CAL-05 | `depends_on` warnings both directions + unresolved / uncheckable references; explicit "Move anyway" | T07, T10, T11 |
| CAL-06 | Jalali / Gregorian primary via the existing `ui.calendar` setting and `bb_to_jalali` / `bb_from_jalali` | T01, T13 |
| CAL-07 | Open content → PLAN-04 on exact content id at head (`bb_content_request(id, 0)`: no revision claim); out-of-scope content unavailable | T11 |
| CAL-08 | Loading, unavailable, error (retry), empty, pending sync, refused / conflict badges, read-only states | T02, T03, T14 |
| CAL-09 | Scope key (generation, workspace, brand) drops everything on switch; persistence after reopen | T05, T12 |

Authority (OD-PO-03 / OD-PL-04): writes only when `bbf_sync_state_json.link_state == "local"` (unlinked local owner),
re-checked in the model before every write (`bb_cal_create/update/delete` → `BBF_E_FORBIDDEN`). Linked or unknown =
read only with the reason. No calendar action writes `content_item` (T06 asserts the content head is unchanged); an
"approval" entry is a date and states that it approves nothing. No competing stage policy, authority model or migration.

Unavailable with reasons (never fabricated): timed publication scheduling (PRE-01; stored timed entries are shown with
their stored local time + zone, read only, never re-resolved — T10), publication status (PRE-07), occasions (PRE-06),
blocked days and crew availability (PRE-08), cadence check and Agent rebalance (PLAN-03 / Agent).

## CI evidence (exact head `33b6946`)

| Workflow | Run | Result |
|---|---|---|
| phase03-w03a-calendar (push) | https://github.com/hassan-anari/Blueberry/actions/runs/48614283052 | release + debug-asserts PASS; 30/30 ui suites each; Win32 window 8 PNG + 2 UIA walks; headless 24 PNG; self-test 35/35 screenshots, 13/13 UIA |
| phase03-build (PR, A-CORE authoritative; merge ref) | https://github.com/hassan-anari/Blueberry/actions/runs/48614300833 | stubs, release, debug-asserts PASS; 145/145 tests (debug-asserts) |
| phase03-win-e2e, phase03-e2e, contracts-v1, server-ci, qa-phase03-backend-validation | same head | PASS |

Artifacts (separate ZIPs; digests as GitHub reports them):

| Artifact | Digest |
|---|---|
| `blueberry-w03a-win64-33b694696177` (runnable engineering build: exe + licences + SHA256SUMS) | `sha256:a7d58d7c2ba10127fd626da7a96f88c320392be538c62aad9a4453687d1301da` |
| `blueberry.exe` inside it | `0bf8d61fb2c6f40153a42efb74f638dfa2ba91c1973fadbc6f8726cf4f5c472b` |
| `blueberry-w03a-evidence-release-1` | `sha256:cb6c3dee6a32ac902fe81bcd7f8bd70454d5a77bf62b4e7c8c5f568db4cf5316` |
| `blueberry-w03a-evidence-debug-asserts-1` | `sha256:3fd9cc7f49bb69ef04a6ec41a0c0baeee318895036bf9ec6ea2196d9db0b8a68` |

Known flake (not W03-A): `test_ui_content_bounds` B05 failed once in phase03-build run 48611257853 (debug-asserts, head
`16331c1`): `newest_item` takes the last list row, and two quick-adds in the same millisecond can list in either order. It
passed in every other run, including the exact head. W01-owned test, left unchanged (no test weakened).

## UI matrix

| Check | EN LTR Light | EN LTR Dark | FA RTL Light | FA RTL Dark |
|---|---|---|---|---|
| Win32 window 1600×1000 / 1280×720 (populated, real storage) | PASS | PASS (+UIA) | PASS | PASS (+UIA 1280) |
| Headless 1600×1000 / 1280×720 | PASS | PASS | PASS | PASS |
| Headless 125 % / 150 % at 1280×720 | PASS | — | — | PASS |
| Date labels both calendars, Persian digits, Jalali months | n/a | n/a | PASS | PASS |
| Directional nav (prev/next, ±1 day icons mirror) | PASS | PASS | PASS | PASS |
| Mixed-direction titles (FA in EN, EN in FA) | PASS | PASS | PASS | PASS |
| Keyboard: Tab reaches view controls, Today, each day, each entry | PASS (T13) | | | |
| Clipping: chips fit or "+N more" (never cut half-way) | PASS | PASS | PASS | PASS |

Not verified (owner / physical): real monitors at 125 % / 150 % DPI on Windows (CI windows run at the runner's 100 %;
125 / 150 % are headless renders), screen-reader speech (UIA tree walked in-process only), measured contrast ratios
(design-system tokens used unchanged; no new colours), IME entry of Persian titles in the create field on a physical
keyboard. At 1280×720 and 150 % the month cells show "+N more" instead of chips (Week / List show them).

## Files

W03-A owned: `src/ui/bb_calendar.{h,c}`, `src/ui/bb_shell_calendar.{h,c}`, `tests/ui/test_ui_calendar.c`,
`tests/ui/test_ui_calendar_window.c`, `.github/workflows/phase03-w03a-calendar.yml`, this folder.

Shared, minimal (coordinate with Director Studio #86 / Agent): `src/ui/bb_router.c` (+`PLAN-02` available),
`src/ui/bb_shell.c` (1 include, header subtitle hook, header action hook, content dispatch: one line each, next to the
W01 lines; Director's `#ifdef` lines are elsewhere), `src/ui/CMakeLists.txt` (+2 sources), `tests/ui/CMakeLists.txt`
(+2 tests), `tests/ui/test_ui_router.c` (14 available; PLAN-03 still NOT_IMPLEMENTED), `assets/i18n/{en,fa}.json`
(+84 `cal2.*` keys inserted after `cal.jm.11`; file tails untouched, so #86's appended keys do not collide).

## Finite remaining dependencies

1. I02 authority (#81 / OD-PO-*): linked-workspace writes stay unavailable until effective permission and server
   reauthorisation of queued writes are integrated; then enable via `bb_cal_authority`.
2. PRE-01 (OD-PL-01) zone resolution: timed publication create / move.
3. PRE-08 typed `blocked` kind (OD-PL-03) and crew data (BRAND-02): blocked days, crew conflicts.
4. PRE-06 occasions data pack; PRE-07 / Phase 07 publication status.
5. PLAN-03 Plan Builder (W03-B): cadence check; Agent proposal for rebalance.
6. Drag-and-drop move (keyboard / button moves are implemented); stage-changing drags need PRE-02 and are not offered.
7. G-OWNER physical checks listed above.

## Checkpoints

| # | Remote SHA | Content |
|---|---|---|
| 0 | `7a9c8a2844ad21d068c36ced5bf4a94ede273dfe` | plan |
| 1 | `1a2d4d4a818511bbb96a4795639ca1e0efa18aae` | model + view + route + catalog |
| 2 | `d00acfd69a45f9b3200adc13721756b72a3cbd24` | tests, window evidence, workflow (CI: gcc format-truncation FAIL) |
| 3 | `16331c145800d41778b9830d8b038454b249160c` | gcc fix (W03-A CI PASS; phase03-build B05 flake once) |
| 4 | `33b694696177c151add1e8c2a3b784849a2897ce` | stale message once — **candidate, all CI PASS** |

## Commands

Windows CI: push to `phase03/calendar-w03a` (or dispatch `phase03-w03a-calendar`). Local (unofficial, Linux headless):
`cmake -S . -B build -G Ninja -DBB_FETCH_DEPS=ON -DBB_WERROR=OFF && cmake --build build && ctest --test-dir build -R test_ui_calendar`

## Next action

Owner / QA acceptance review of PR #87 at `33b6946`. No merge, deployment or production activation.
