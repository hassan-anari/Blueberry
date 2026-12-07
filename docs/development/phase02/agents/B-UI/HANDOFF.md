# B-UI handoff — native UI, design system, application shell (Phase 02)

| Item | Value |
|---|---|
| Role | B-UI (`phase02/native-ui`) |
| Base | `phase02/integration@0b499421cc89db648535dce2583aa41826ffb998` (G0 accepted; `378ec7b` on integration is docs-only) |
| Contract | v1.0.0 (`include/bbf/`, contract SHA `b6e0efc1be17e76dab25fe748ec29d8b5767caf5`) — consumed, not edited |
| Draft PR | to `phase02/integration` (link in PR comments) |
| Last verified remote SHA | recorded in the latest `[PH02][B-UI][CHECKPOINT]` PR comment |

## Owned paths (OWNERSHIP.md)
`src/ui/**`, `assets/ui/**`, `assets/i18n/**`, `tests/ui/**`, `docs/development/phase02/agents/B-UI/**`.
Nothing outside these paths is changed by this branch.

## Plan (implementation order)
1. B1 portable core (no third-party code, builds with `BB_FETCH_DEPS=OFF`): build-time token generator from
   `docs/design/DESIGN_TOKENS.json`, one semantic theme resolver (derived roles, contrast/colour validation,
   preview/apply/cancel/reset, System→Dark fallback), product identity, FA/EN catalogs, calendar/digits/bidi helpers,
   route registry generated from `docs/design/navigation/NAVIGATION_ROUTING.json` (46 screens + 11 overlays).
2. B1/PF-04: CUI pin `0b8113f` + vendored BB-CUI-001/002 patches with strict apply (`git apply --check`, no
   `--ignore-whitespace`), only when `BB_FETCH_DEPS=ON`.
3. B2 native shell on CUI: sidebar, header, breadcrumbs, tabs, job center / agent dock / search shells, HOME-01,
   SET-01, component showcase; honest placeholders for every other route.
4. B3 headless interaction tests + software-renderer snapshots (1600x1000, 1280x800, dark/light, en/fa, sidebar
   standard/collapsed). Physical Windows IME/Narrator/DPI checks are owner checks (NOT RUN until done).
5. B4 wiring to C settings, A jobs/caps and D package APIs as they become available; never fabricated success.

## Status
See the sections below; updated at every checkpoint.
