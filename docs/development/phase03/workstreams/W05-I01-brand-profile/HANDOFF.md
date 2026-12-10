# PH03-W05-I01 — Brand Profile and Strategy (BRAND-01, AUTH-04 entry) — HANDOFF

Branch `phase03/brand-profile-w05`, Draft PR (do not merge). Base: promoted `phase03/integration`
`d16969a004430fc753ccf3b46e1718fb75f12ea0`. Inputs: BRAND-01 / AUTH-04 layouts, prototype `02-access-brand.mjs`,
SCREEN_SPECIFICATIONS.md (BRAND-01, AUTH-04), DESIGN_TOKENS.json, BB-UX01 PR #106 (S-01..S-14 shared findings; BRAND-01
and AUTH-04 were "not implemented" there).

Boundaries: no contract admission (BBF_CONTRACT_VERSION and every admitted signature unchanged), no provider/engine
activation, no merge, signing or deployment. Website-assisted profile, live Agent proposals, team operations
(BRAND-04) and Resources (BRAND-02) stay truthfully unavailable.

## Inspection result (contracts and storage, before implementation)
- `brand` entity (domain.v1 BrandData: name, locale, archived_at) — admitted; brand rename is NOT admitted (OD-7), so the
  brand name is shown read-only.
- `brand_profile` entity (domain.v1 BrandProfileData, singleton id == brand_id) — admitted in native contract 1.4.0/1.5.0
  through `bbf_entity_create/update/get/history_json` with exact base (rev + sha256). Sections summary, audience, goals,
  voice, visual_kit, pillars (closed shape id/name/weight 0..100), products, equipment, constraints, extensions exist;
  the member shapes inside the open sections are "owned by Phase 03 brand features".
- No new entity kind, schema or public native function is needed. The member shapes this workstream writes inside the
  admitted open sections are recorded as a finite proposal (ADMISSION_PROPOSAL.md), not adopted as contract.

## Plan (finite) — all steps done
| Step | Scope | State |
|---|---|---|
| A | Plan + inspection record, Draft PR #110 | done (checkpoint 1 `b9170a9e`) |
| B | `bb_brand` model (src/ui/bb_brand.{h,c}): parse / validate / build BrandProfileData sections, unknown members kept, exact-base save, history, pillar usage | done (checkpoint 2 `b69b3049`) |
| C | BRAND-01 page (src/ui/bb_shell_brand.c): Overview (3 / 2 / 1 columns at >= 1440 / >= 1240 / < 1240 px) + 8 section tabs, section editing, pillar allocation warning, stale / forbidden refusals, history | done (checkpoint 2) |
| D | AUTH-04 manual onboarding (11 steps; website assist and equipment truthfully unavailable), entry from BRAND-01 empty state, finish -> BRAND-01 | done (checkpoint 2) |
| E | `test_ui_brand` (W05-T01..T13), `test_ui_brand_window` (real Win32 window) | done (checkpoint 3 `ffb11f37`) |
| F | `.github/workflows/phase03-w05-brand.yml` (reuses the W01 job), records, ADMISSION_PROPOSAL.md | done |

## Exact source and CI (executable head `ffb11f3723666141877411aac1caf1581cb9482f`)
| Workflow | Run | Result |
|---|---|---|
| phase03-w05-brand (push, exact head) | https://github.com/hassan-anari/Blueberry/actions/runs/48661720686 | release PASS, debug-asserts PASS (7/7 suites each) |
| phase03-build (PR merge ref) | https://github.com/hassan-anari/Blueberry/actions/runs/48661730444 | release, debug-asserts, stubs PASS |
| phase03-win-e2e, phase03-e2e, server-ci, contracts-v1, qa-phase03-backend-validation | PR #110 checks | PASS |

Artifacts (separate; never combined):
- Runnable engineering build: `blueberry-w05-win64-ffb11f372366` (artifact 16463846899, zip sha256
  `8f9d6bfa567dbfa6fabb0233e83edfeb4d9e4e72405d6e327b597b70ae8dd15b`; blueberry.exe sha256
  `3b8814d697c454a238f1f5679bac14d8bb30023a36bf1583898750d5f8c96f5e`). Unsigned engineering build, not a release.
- Evidence (release): `blueberry-w05-evidence-release-1` (artifact 16463891889, zip sha256
  `09f5800740f95ba4097278c88190f17f8b1599b7fec4ea30b7c978571e52b591`): 12 real Win32 window captures
  (`ui-window-w05/`, BRAND-01 overview EN/FA x Light/Dark at 1600x1000 and 1280x720; AUTH-04 business step in 4 looks),
  2 UIA walks (104 elements, 44 named focusable, PASS), 20 headless W05 captures (`ui/W05_*`), ctest log + junit,
  SHA256SUMS (115 files).
- Evidence (debug-asserts): `blueberry-w05-evidence-debug-asserts-1` (artifact 16463481969, zip sha256
  `641696cf8438f7746293d3b99d9e53a920e291fe0239f521bfef1ed59ce8d93a`).

## Results
- `test_ui_brand` 214/214 PASS (Windows release + debug-asserts; Linux headless). Covers: real creation (first save
  through the page controls creates brand_profile id == brand_id r1), every section saved, untouched members
  (equipment[], unknown extension) kept, goal reorder, pillar warning at 90 % / 110 % (saved with warning) and balanced at
  100 %, plan share from content_item.pillar_id, 13 invalid values refused before storage with the head unchanged, stale
  base refused (second handle), draft kept, discard + reload, re-edit succeeds, A1 / A2 / workspace B isolation (page
  and storage: FORBIDDEN cross-brand, ARG profile id != brand), restart (new store handle + new shell, identical
  rev / sha / data), AUTH-04 steps (save & continue, skip writes nothing, website / equipment unavailable, finish ->
  BRAND-01), unauthorized writes (linked awaiting membership, viewer, reviewer refused, head unchanged, page read-only;
  editor allowed per roles.v1).
- `test_ui_brand_window` 29/29 PASS, 12/12 screenshots, UIA 2/2.
- Regression: test_ui_content, test_ui_router (available routes 13 -> 15), test_ui_i18n, test_storage_sync,
  test_storage_d1 PASS on Windows; Linux: 10 UI suites PASS.

## Known limitations / dispositions (see ADMISSION_PROPOSAL.md G-1..G-7)
- Member shapes inside the open sections are an engineering proposal (P-1), not admitted contract.
- Read-only for Contributor (spec) vs roles.v1 editor `write`: owner decision G-2. Proactive read-only needs N-12 (G-3).
- Mixed-script concatenated lines (e.g. "Product · 4.8M toman") and the sidebar workspace ids follow the shared
  BB-UX01 S-02/S-04 foundation (PR #109), not changed here. Dates and user paragraphs use explicit direction.
- Not a G-OWNER physical test. No contract admission, merge, signing or deployment.

## Delivery
READY-FOR-BRAND-PROFILE-ACCEPTANCE (executable head `ffb11f37`; later commits are docs only).

## Local commands
```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_FETCH_DEPS=ON -DBB_ASSERTS=ON
cmake --build build && ctest --test-dir build -R "^(test_ui_brand|test_ui_router|test_ui_content)$"
```
