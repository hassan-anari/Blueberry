# PH03-W03-A — PLAN-02 Calendar product slice — HANDOFF

Status: **IN PROGRESS (checkpoint 2: implementation + tests; Windows CI pending).** Branch `phase03/calendar-w03a`, Draft PR #87 to `phase03/integration`.
Do not merge. Not an acceptance claim.

## Frozen inputs

| Input | Identity |
|---|---|
| Promoted baseline | `1b9270d0e1011bf7f86df5ca2b210d786cdddd20` (= `phase03/integration` head at branch time) |
| Design PR #78 | `5e724151dec5343f04133c0f41a89dfe7549b4b2` (`PLANNING_IMPLEMENTATION_PLAN.md` §3 W03-A) |
| Binding issue | #79 (OD-PL-05, OD-PL-01, OD-PO-03, OD-AG-01, OD-CD-*) |
| Layout | `docs/design/layouts/PLAN-02-Calendar.png` (+ `variants/{en-light,fa-light,fa-dark}`) |
| Storage contract | native 1.4.0 `bbf_storage_sync.h` (`bbf_entity_create/update/delete/list/get_json`, `bbf_sync_state_json`, `bbf_outbox_list_json`) — no new ABI / wire contract |

## Implementation plan (feature IDs)

| ID | Feature | Rule |
|---|---|---|
| CAL-01 | Month / Week / List over brand-scoped `calendar_entry` + `content_item` | real storage only |
| CAL-02 | Prev / Today / Next, day selection, current-day marker; RTL mirrors direction | |
| CAL-03 | Create all-day filming / editing / approval entries (`all_day:true`, Gregorian `start_date`/`end_date`) | schema-valid data built and checked in UI |
| CAL-04 | Move (shift / move to selected day) and delete, bound to exact base rev + sha256 | stale base = refusal, nothing retried |
| CAL-05 | `depends_on` warnings (both directions) with explicit "Move anyway" | unresolved refs = truthful unavailable |
| CAL-06 | Jalali / Gregorian primary toggle (existing `ui.calendar` setting, `bb_to_jalali`/`bb_from_jalali`) | leap-year tests |
| CAL-07 | Open linked content via PLAN-04 router on exact content id (head; no revision claim) | |
| CAL-08 | Loading, empty, pending-sync, refused/conflict, unavailable, error states | |
| CAL-09 | Scope isolation (generation, workspace, brand) and persistence after reopen | |

Authority (OD-PO-03, OD-PL-04): mutations enabled only on an **unlinked local** workspace (`link_state == "local"`);
linked / unknown authority = read-only with reason until the coordinated I02 authority (PR #81) is integrated. No calendar
action writes `content_item` (no stage transition, no approval grant). Timed publication creation is UNAVAILABLE
(PRE-01); stored timed entries are shown display-only with their stored local time and zone, never re-resolved.
Publication status, occasions, blocked dates, crew availability and cadence are UNAVAILABLE with reasons.

## Checkpoints

| # | Remote SHA | Content |
|---|---|---|
| 0 | `7a9c8a2844ad21d068c36ced5bf4a94ede273dfe` | plan only |
| 1 | `1a2d4d4a818511bbb96a4795639ca1e0efa18aae` | model + view + route + catalog (compiles headless Linux, unverified) |
| 2 | (this push) | test_ui_calendar (231 checks, headless Linux PASS, unofficial), test_ui_calendar_window (Win32 only), W03-A workflow |

## Files (W03-A owned)

- `src/ui/bb_calendar.{h,c}` model (parse, build, dependency check, authority gate, storage calls)
- `src/ui/bb_shell_calendar.{h,c}` PLAN-02 view + test hooks
- `tests/ui/test_ui_calendar.c` (CAL-T01..T14, real storage, headless) and `tests/ui/test_ui_calendar_window.c` (Win32)
- `.github/workflows/phase03-w03a-calendar.yml`

Shared edits (coordinate with Director Studio #86 / Agent): `src/ui/bb_router.c` (+PLAN-02 available),
`src/ui/bb_shell.c` (include, header subtitle hook, header action hook, content dispatch: one line each),
`src/ui/CMakeLists.txt` (+2 sources), `tests/ui/CMakeLists.txt`, `tests/ui/test_ui_router.c` (14 available, PLAN-02 AVAILABLE,
PLAN-03 still NOT_IMPLEMENTED), `assets/i18n/{en,fa}.json` (+84 `cal2.*` keys inserted after `cal.jm.11`, file tails untouched).

## Local commands (unofficial; Linux headless, zig cc)

`cmake -S . -B build -G Ninja -DBB_FETCH_DEPS=ON -DBB_WERROR=OFF && cmake --build build && ctest --test-dir build -R test_ui_calendar`

## Next action

Read the exact-head Windows CI (phase03-w03a-calendar + phase03-build on PR #87); fix any MSYS2 gcc -Werror findings;
record run URLs, artifact names and hashes here.
