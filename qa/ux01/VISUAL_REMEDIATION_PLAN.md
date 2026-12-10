# Visual remediation plan

Seven packages, each owned once, each fixing a root cause across every surface. Feature agents consume the shared
result in their own branches; this review modifies no implementation branch.

| Pkg | Name | Root causes | Owner (proposed) | Surfaces | Priority |
|---|---|---|---|---|---|
| P1 | Product-surface hygiene | S-01, S-02 | Foundation / B-UI (shell + `bb_services`), each feature agent removes its own badges | all | 1 |
| P2 | Formatting, digits and bidi | S-03, S-04, S-14 | Foundation / B-UI (CUI text + `bb_fmt`) | all text | 1 |
| P3 | Shell and navigation | S-06 | Foundation / B-UI | shell, editors | 2 |
| P4 | Visual content + shared CUI components | S-05, S-11 | Foundation / B-UI builds components; feature agents adopt | PLAN-01/02, MEDIA, SUB, AUTH-03 | 2 |
| P5 | Responsive layout | S-07, S-09 | Foundation / B-UI breakpoints; feature agents apply | editors, calendar, board, media, form pages | 2 |
| P6 | Editor interaction patterns | S-10, S-13 | Director (PR #86), Subtitle (PR #93), Content/Calendar | DIR-03, SUB-02, PLAN-01/02 | 3 (P03 needs owner approval) |
| P7 | Capability and unavailable-state language | S-08 | Foundation (component) + copy owner | HOME-01, AGENT-01, SUB-04, all unavailable routes | 2 |

## Sequencing

1. **Wave 1 (shared, low risk, no owner decision):** P1 + P2 in the foundation; one PR on top of `phase03/integration`.
   Feature branches rebase and delete their local badges/codes. Exit: UIA text walk shows no `BBF_`, hash, `@1`, UUID,
   `UTC` strings on product pages; bidi fixtures (path, filename with digits/brackets, FA/EN reply) pass in EN and FA.
2. **Wave 2 (restore approved structure):** P3, P4 components, P5 breakpoints, P7 notice. Then screen restorations:
   HOME-01 regions (unavailable state), PLAN-04 stepper, PLAN-01 visual cards + flexible columns, MEDIA-01 toolbar
   (search/filter/sort), MEDIA-02 preview, SUB-03 preview grid, SUB-02 timeline, DIR-03 portrait preview + shot strip,
   AGENT-01 permissions region, AUTH-01 split layout.
3. **Wave 3 (owner-approved proposals only):** UX-P01…P09 as approved.

## Per-package acceptance checks (visual)

- Real Windows captures at 1600×1000 and 1280×720 (+125/150 % scale for editors and calendar) in EN/FA × Dark/Light,
  populated fixtures, captured by the existing window suites (`ui-window-*`, `*-WIN_*`).
- Side-by-side with the approved layout using the same viewport (see [evidence/](evidence/)); annotate remaining deviations.
- No new pixel-matching requirement: acceptance is region presence, hierarchy, readable content, honest states.
- Narrator smoke pass per surface (P6/S-13) before product acceptance.

## Evidence gaps to close (no new tooling, add cases to existing suites)

| Surface | Missing evidence |
|---|---|
| SUB-01, SUB-03 | real-window captures (currently headless only) |
| OV-01 | docked agent in an editor context, real window, PR #67 connected |
| OV-02 | global search and workspace switch, any real-window capture |
| OV-05 | real-window capture |
| OV-06 | media import / consent dialog capture (PR #101) |
| OV-09 | destructive confirmation (archive, delete scene) capture |
| HOME-01 | populated fixture in a real window (currently headless) |
| SET-05 | populated "update available" in a real window (currently headless) |
