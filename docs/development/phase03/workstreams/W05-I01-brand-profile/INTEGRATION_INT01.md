# PH03-W05-INT01 — Brand Profile final engineering integration

**Delivery: READY-FOR-BRAND-PROMOTION** (on the current promoted baseline `07efc78e`; see "Shared UX" below).
No merge into `phase03/integration`, no contract admission, no activation. No new independent Brand QA cycle.

## Identity
| Item | SHA |
|---|---|
| Promoted baseline | `07efc78e` (Calendar W03-A + R01) |
| PR #110 executable (accepted) | `61452a976f38c74e8bf5a97ef37f7721e49bf8b5` |
| PR #110 records | `43b5a0de707960e2339a00f23ac95e97a3e7e3b8` |
| QA-O4 hardening (on `phase03/brand-profile-w05`) | `2e0fe263` |
| Integration merge | `eb43b6af` |
| **Exact candidate (executable)** | **`8ad153bf821ab6d861f5085baedd94558826dd9b`** on `integration/brand-profile-int01`, draft PR #114 |
| Records | this file, docs only `[skip ci]` on top of the candidate |

## A — QA-O4 (closed)
`bb_brand_build` now parses the stored base with the same classifier as `bb_brand_parse` and refuses (BBF_E_ARG, issue
`section`, item -1, field `stored`) whenever a masked section is unfit for any reason: IDENTITY (BB_BR_BAD_IDENTITY),
NUMBER (BB_BR_BAD_NUMBER) or VALUE (BB_TEXT_INVALID). The existing item-level identity refusal is kept and still runs first.
No schema, role policy or UI change (the only caller, `save_section`, already refused unfit sections through `begin_edit`).

Probe W05R-B06 in `test_ui_brand_bounds` (direct model):
- 10 stored cases refused, nothing produced: weight 1e300 / 50.5, budget 1e30, hours -1e300 (NUMBER); goals `"x"`, voice `[1]`, budget `[]`, summary `7`, colors `7` (VALUE); id-less goal (IDENTITY).
- A mask with one unfit and one valid section, and the all-sections mask, are refused whole.
- Rebuilding unrelated valid sections (profile; offers; audience + visual) succeeds; every unfit member, `x_top`, `extensions.other`, product `x_p`, persona `x_a` and every other top-level member stay byte-for-byte; the result still parses with the same sections unfit (nothing silently repaired).
- Pre-fix restore (refusal disabled) fails 14 checks, so the probe catches the regression.

## B — Integration
Five textual conflicts, all union resolutions, as predicted by the QA02 trial merge:
- `src/ui/bb_router.c` available list: PLAN-02 + BRAND-01 + AUTH-04.
- `src/ui/bb_shell.c` header actions (content, calendar, brand) and view dispatch (PLAN-02, BRAND-01, AUTH-04).
- `src/ui/CMakeLists.txt` (calendar + brand sources) and `tests/ui/CMakeLists.txt` (calendar + brand window tests).
- `tests/ui/test_ui_router.c`: the availability count is derived from the integrated feature inventory (15 ids + the internal showcase = 16), each id checked AVAILABLE; BRAND-02 / BRAND-04 / PLAN-03 stay NOT_IMPLEMENTED.
i18n merged cleanly (en/fa 996 keys each, parity). CI trigger-only commit `8ad153bf` adds the candidate branch to the push triggers of phase03-build, phase03-e2e, phase03-win-e2e, phase03-w03a-calendar and phase03-w05-brand.
BRAND-01 and AUTH-04 layouts unchanged. No new onboarding or Brand features.

### Shared UX (PR #109)
BB-UX02 is accepted (FINAL-SHARED-UX-FOUNDATION-VERDICT, `bfe92ae3` / records `78a8c23f`) but **not promoted**:
`phase03/integration` is still `07efc78e`, so `bb_present.h` is not in the baseline and nothing was adopted here.
Obligation carried (not a new feature): if UX02 is promoted before this candidate, re-base the candidate onto that
baseline (expected additive conflicts: en/fa.json append zones, src/ui CMake source list), adopt
`bb_display_name(BB_NAME_BRAND)` for the brand name (header, overview, onboarding summary), `bb_fmt_datetime(BB_DT_DATE_ONLY)`
for goal due and product valid-until dates, and `bb_fmt_user_name` isolation for mixed-direction lines (target, objection,
prohibited) without layout change, then re-run the CI below on that exact head. Promotions stay sequential.

## C — Verification on the exact candidate `8ad153bf`
CI, all success (23/23 check-runs):
- phase03-w05-brand push 48686595736: Windows release + debug-asserts 8/8 suites (brand 214, bounds 327, brand_window 29/29 with 12/12 real Win32 captures and UIA 2/2, content, router, i18n, storage_sync 151, storage_d1 63); Linux ASan+UBSan 4/4 (router 366, i18n 3529, brand 214, bounds 327), no report.
- phase03-w03a-calendar push 48686595618: Calendar ASan+UBSan (calendar 268, lifetime 60, pref 208), Windows release + debug-asserts (calendar window + pref window).
- phase03-build push 48686595699 / PR 48686604565: release, debug-asserts, stubs.
- phase03-win-e2e 48686595626 / 48686604680, phase03-e2e 48686595780 / 48686604470, contracts-v1 48686595831 / 48686604507, server-ci 48686595837 / 48686604478, qa-phase03-backend-validation 48686604564.

Local (GCC 14, Debug, asserts, `-fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all`, LSan on, TZ=Asia/Tehran, real SQLite): 14/14, no sanitizer report — brand 214, brand_bounds 327, router 366, i18n 3529, calendar 268, calendar_lifetime 60, calendar_pref 208, content 155, content_bounds 1278, header 373, shell 101, workspace 137, storage_sync 151, storage_d1 63.

Authority (unauthorized / viewer / reviewer refused), exact-base saves and stale-base CONFLICT, local-first (no server) and unknown-member preservation are covered by the unchanged test_ui_brand and W05R-B04/B05/B06 and passed above. Previous independent acceptance (QA01, QA02) is reused, not repeated.

## Artifacts (separate)
- Runnable: `blueberry-w05-win64-8ad153bf821a` artifact 16476261274, zip sha256 `e6f000926366f9e25aba7b682d5c42e21a05ae82fc2c5349fca24c4877ae0ea8`, blueberry.exe sha256 `5115dfdbfb964ec4d161f6f6dd29229629eaeddd5ca50c80a941532c4b494055`. Unsigned engineering build.
- Evidence release 16475712269 (`cc53f327…6b32`), debug-asserts 16475351394 (`3146fca0…e3d4`), linux-sanitizers 16475067884 (`f30a435f…a35e`); calendar ASan 16474784133.

## D — Obligations kept
Issue #112: QA-O4 closed; QA-O1 → G-1, QA-O2 → P-1, QA-O3 (foundation), D-A1..D-A3, D-B1, D-B2 remain open and non-blocking.
P-1 and G-1..G-7 remain subject to ADMISSION_PROPOSAL.md admission and owner decisions; nothing admitted or changed.
