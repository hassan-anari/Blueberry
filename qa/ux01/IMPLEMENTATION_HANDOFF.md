# Implementation handoff — prioritized (BB-UX01)

Short list for implementation agents. Each line names one owner and one acceptance check. Proposals (UX-Pxx) are
excluded until the owner approves them.

## Priority 1 — shared, start now (Foundation / B-UI)
1. **P1 Surface hygiene (S-01, S-02):** remove build/engine/hash/status-code/route strings from product pages; add
   `bbf_status → localized message` table; display-name resolver for workspace, brand, scope, asset, template, object.
   *Check:* UIA text walk on every implemented route finds no `BBF_`, hex hash ≥ 8 chars, UUID, `@1`, route template.
2. **P2 Formatting and bidi (S-03, S-04):** `bb_fmt` (local time + zone, relative time, grouping, locale digits for
   UI-generated numbers only); bidi isolation for paths, file names, IDs; first-strong direction for user paragraphs.
   *Check:* fixtures — `D:\…\پوشه خروجی\exports`, `مصاحبه interview (1).wav`, FA/EN agent reply in EN locale — render correctly in EN and FA.

## Priority 2 — restore approved structure (feature agents, after P1/P2 rebase)
3. **Shell (P3):** back arrow only with history; search field ≥ 1280 px; editor breadcrumb from content UUID; nav label = page title.
4. **Components (P4, S-11):** media/thumbnail tile, template preview tile, board card, calendar chip, timeline track,
   inspector section, capability notice → CUI + LIB-01.
5. **Responsive (P5):** editors collapse sidebar to rail ≤ 1599 px; calendar month → week below 120×96 cells; board
   columns 240–320 px flex; inspector as side sheet ≤ 1365 px (never stacked below).
6. **Screen restorations (DESIGN-BLOCKERs):**
   - HOME-01: December plan + Recently published frames with unavailable notice; empty state "Open or create workspace". (Foundation)
   - PLAN-04: production stage stepper; enable Open in Director/Subtitles once PR #86/#93 land. (Content Workspace)
   - PLAN-01: visual cards, drag + keyboard move between stages. (Content Workspace)
   - AGENT-01: permissions / approval-scope region and referenced-context list. (Agent, PR #67)
   - DIR-03: 9:16 portrait shot preview; shot strip; distinct orbit icons; undo/redo. (Director, PR #86)
   - SUB-02/03/04: bottom timeline; rendered template tiles; path bidi; SRT banner moved to Export. (Subtitle, PR #93)
   - MEDIA-01/02: search/filter/sort/selection; asset preview with waveform and Used-in. (Media, PR #101)
   - AUTH-01: approved split layout. (Foundation)
   - SET-05: human-readable diagnostics, release notes/history. (Foundation)

## Priority 3 — owner decisions requested
UX-P01 local-first welcome · UX-P02 line-first transcript · UX-P03 live-apply + undo · UX-P04 asset drawer ·
UX-P05 board density · UX-P06 calendar-system setting · UX-P07 unbuilt-module navigation · UX-P08 diagnostics overlay ·
UX-P09 continue-where-you-left-off.

## Evidence to add to existing suites
Real-window captures for SUB-01, SUB-03, OV-01 (docked, connected), OV-02, OV-05, OV-06, OV-09, HOME-01 populated,
SET-05 populated; FA long-string fixture; Narrator smoke pass per surface.
