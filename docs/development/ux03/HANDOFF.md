# BB-UX03 — Finite shared UI corrections: HANDOFF

Branch `ux/ux03-shared-corrections` · Draft PR (title "BB-UX03: Finite shared UI corrections (Draft, do not merge)") into `phase03/integration`.
Owner scope: shared UI kit / shell only (`src/ui/bb_ui_kit.*`, `src/ui/bb_shell.c` sidebar, shared tests, CI self-test, docs under `docs/development/ux03/`
and the UX02 obligation register rows). No Director / Subtitle / Media / Publishing implementation file is edited. No contract, engine, route, storage or design-system change. No merge, no promotion.

## Frozen inputs
| Input | SHA / reference |
|---|---|
| **Baseline = current promoted `phase03/integration`** | `33631e176d03702f22b77a5499a60167804af8bd` (BB-PLAN-BRAND-INT01 records, PLANNING-AND-BRAND-INTEGRATED on gated candidate `47efe557`) |
| BB-UX02 integration (ancestor of baseline, verified `git merge-base --is-ancestor`) | `48edf0f5ab469bc21d915116a863760da8808c48`; PR #109 executable `bfe92ae3`, records `78a8c23f` |
| UX02 obligation register | `docs/development/ux02/PROMOTION_RECORD.md` (O-1…O-5, L-1…L-3) and `docs/development/ux02/SHARED_UI_HANDOFF.md` §2 + integration notes |
| Director finding (L-1, L-2) | PR #109 comment 7605763327 (from PH05-DS-QA03, #86 `fd131600`, QA record #111 `95dc234a`); #86 workaround `ds_notice` anchor and own uncropped 9:16 card |
| Media finding (I05-F1) | PR #117 comment 7621115917 (PH06-MA-I04-R01, executable `1158758e`): shell sidebar "Packages"/"Settings" outside the window when keyboard-focused at 1280×720 |
| Publishing finding | PR #120 comment 7620718787 (PH07-PUB-QA01 on `e8c2ec0a`): sidebar "Packages"/"Settings" take focus below the fold (y=711/753) without scrolling |

## Plan
1. Sidebar: reveal the keyboard-focused nav item inside the sidebar scroll viewport (keyboard focus only; pointer, collapsed rail and focused-editor rail unchanged).
2. `bb_capability_notice`: own id'd accessible node (CUI_A11Y_TEXT / group) carrying title + body; never annotate a preceding control. Inspect `bb_region_unavailable` (it delegates to the notice). Consumer anchors (`ds_notice`) stay; removal conditions in MIGRATION.md.
3. `bb_thumb_tile`: opt-in uncropped 9:16 (default 1.2:1 clamp unchanged byte-for-byte in layout).
4. Tests with negative controls (fail on baseline code, pass on fix); Windows UIA + keyboard evidence via existing phase03-build self-test, EN/FA × light/dark at 1280×720 (+1366×768, 1600×1000).
5. Docs: MIGRATION.md, REVIEW.md (evidence), register update.

## Checkpoints
| # | Remote SHA | Content | CI |
|---|---|---|---|
| 0 | (this commit) | plan + frozen inputs | [skip ci], unverified |

## Next action
Implement corrections 1–3 in the shared kit/shell.
