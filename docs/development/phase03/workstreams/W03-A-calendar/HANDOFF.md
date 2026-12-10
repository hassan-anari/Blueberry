# PH03-W03-A — PLAN-02 Calendar product slice — HANDOFF

Status: **READY-FOR-CALENDAR-W03A-ACCEPTANCE.** Branch `phase03/calendar-w03a`, Draft PR #87 to `phase03/integration`.
Do not merge. A Draft PR is a checkpoint, not acceptance. G-OWNER (physical owner GUI test) stays open.

## Candidate identity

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
