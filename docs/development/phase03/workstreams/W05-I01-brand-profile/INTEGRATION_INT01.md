# PH03-W05-INT01 — Brand Profile final engineering integration

**Current delivery: READY-FOR-BRAND-FINAL-PROMOTION** (PH03-W05-INT02, below) on promoted baseline `d41a7017`,
exact executable `7d484e2ca02069e4ecca9963144a0a8d2ec46512`. The INT01 sections after it are kept as history
(INT01 delivered READY-FOR-BRAND-PROMOTION on `07efc78e` / `8ad153bf`).
No merge into `phase03/integration`, no contract admission, no activation. No new independent Brand QA cycle.

## PH03-W05-INT02 — final Shared UX adoption (2026-12-11)

### Identity
| Item | SHA |
|---|---|
| Promoted baseline | `d41a7017` (BB-UX02-INT01: Shared UX foundation #109 + Calendar W03-A on `48edf0f5`) |
| Previous candidate | `8ad153bf` (INT01), records `095f5ac9` |
| Baseline forward-merge | `f583710f` (merge of `d41a7017`) |
| Adoption | `8ba8d145` |
| Targeted CI trigger | `a394dfef` (phase03-w05-brand on `integration/brand-profile-int02-targeted`; + test_ui_present) |
| Release-build fix | `7d484e2c` (bounded UTF-8-safe append; Windows release gcc -O3 `-Wformat-truncation` refused `snprintf` into the 1680-byte goal line on `a394dfef`, run 48747789807; reproduced and cleared locally) |
| **Exact candidate (executable)** | **`7d484e2ca02069e4ecca9963144a0a8d2ec46512`**, draft PR #114 (`integration/brand-profile-int01`) |

### Baseline forward-merge
Three textual conflicts, resolved additively: `src/ui/CMakeLists.txt` (UX02 `bb_ui_kit.c` + Brand `bb_brand.c`,
`bb_shell_brand.c`), `assets/i18n/en.json` and `fa.json` append zones (UX02 keys, then `brand.*` / `ob.*`). en/fa 1120 keys
each, parity exact. Route inventory unchanged (15 ids + showcase; BRAND-02 / BRAND-04 / PLAN-03 NOT_IMPLEMENTED).

### Adoption (presentation only; `src/ui/bb_shell_brand.c`)
- Brand name via `bb_display_name(BB_NAME_BRAND)`: page header title, Profile tab, AUTH-04 "so far" panel (S-02: stored
  name, else "Untitled brand"; never the id).
- Goal due and product valid-until via `bb_fmt_datetime(..., BB_DT_DATE_ONLY)` in the user's calendar and digits (EN
  "11 December 2026", FA Jalali "۲۰ آذر ۱۴۰۵"); a calendar day, formatted at 12:00 UTC with offset 0 so no zone moves it;
  text that is not a valid date is shown as stored. **D-B2 resolved.**
- One price-validity badge "Valid until <localized date>" replaces the badge plus the raw ISO date. **D-B1 resolved.**
- Target, objection and prohibited lines: user text in an FSI..PDI isolate via `bb_fmt_user_name`, bytes kept (S-04; the
  Brand side of D-B3).
- Editors keep the stored ISO format; storage, schema, role policy, save path, identities and both layouts unchanged.
- Seams `bb_brand_date_text` / `bb_brand_labelled_text` (bb_shell_priv.h) for the probe.

### Probe W05R-B07 (`tests/ui/test_ui_brand_bounds.c`)
Real storage: another client's document (exact base) with dated, mixed-direction items; EN Gregorian and FA Jalali dates,
not-a-date passthrough, one badge text, FSI..PDI isolation byte-exact, display name (named / unnamed, never an id), dated
items render; a later Voice save is exactly one exact-base revision and goals / audience / products (dates, unknown
member `x_p`) stay byte-for-byte. Snapshots `W05R_BRAND-01_{overview-dates,offers-validity}_{en,fa}-dark_1600x1000`.

### #115 compatibility (BB-PRODUCT-ADMISSION02, head `0f2baeff`, exec `ae315eb9`)
Trial merge of #115 onto the candidate: clean, no conflicts (53 paths, none under `src/ui`, `tests/ui`, `assets/i18n`).
On the trial tree: test_ui_brand 214, test_ui_brand_bounds 346, test_ui_router 366, test_storage_authority_writer_private
pass. The candidate adds no storage / authority wrapper: per #115 HANDOFF §3 Brand needs no native change and may read
`bbf_store_get_authority` from the admitted header once admitted; nothing duplicated. HANDOFF step 3 (#110 rebase on B1)
reduces to a forward-merge of B1 if #115 is promoted first.

### Verification
Targeted CI on `7d484e2c` (phase03-w05-brand push run 48748867843, all success; contracts-v1 48748867952 and server-ci
48748867841 also ran on that push, success):
- Windows x64 release and debug-asserts, 9/9 suites each: brand 214, bounds 346, brand_window 29/29 (real Win32 window,
  W05-T captures, UIA), content 155, router 366, i18n 3777, present 170, storage_sync 151, storage_d1 63.
- Linux gcc ASan+UBSan 5/5 (brand 214, bounds 346, router 366, i18n 3777, present 170), no sanitizer report.

Local (GCC 14.2, Debug, asserts, `-fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all`, LSan,
TZ=Asia/Tehran, real SQLite): 16/16, no report — brand 214, bounds 346, router 366, i18n 3777, present 170, foundation 47,
header 373, shell 101, content 155, content_bounds 1278, calendar 268, calendar_lifetime 60, calendar_pref 208,
workspace 137, storage_sync 151, storage_d1 63.

Full combined gates (phase03-build, phase03-e2e, phase03-win-e2e, phase03-w03a-calendar, contracts-v1, server-ci,
qa-phase03-backend-validation on the PR) were **not** re-run on this intermediate head: they are reserved for the actual
promotion candidate (this head, or its forward-merge onto B1 if #115 is promoted first). This records commit is
`[skip ci]`.

### Artifacts (run 48748867843; separate, unsigned engineering)
- Runnable `blueberry-w05-win64-7d484e2ca020`, artifact 16503290649, digest `sha256:4286b651258552e04e5459644a94bedbde57866c591ec0960f2dfd5fd4b64dc5`.
- Evidence release 16502393714 (`sha256:cf02d7a5…f8d8`), debug-asserts 16501493805 (`sha256:9397cd56…e9e6`), linux-sanitizers 16501817741 (`sha256:21531377…6be`).

### Obligations
#112: D-B1, D-B2 closed by this adoption. QA-O1 → G-1, QA-O2 → P-1, QA-O3 (foundation), D-A1..D-A3 (onboarding design,
not reopened) remain open, non-blocking. D-B3 / D-B4 stay with #109 S-02 / S-04 (Brand side adopted here). P-1 and
G-1..G-7 remain subject to admission / owner decisions. No merge, promotion, admission or activation.

**READY-FOR-BRAND-FINAL-PROMOTION**

# INT01 record (history)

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
