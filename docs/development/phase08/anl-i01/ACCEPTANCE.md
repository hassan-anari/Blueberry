# PH08-ANL-I01 — acceptance matrix (self-verification)

Suite: `tests/ui/test_ui_analytics.c` (headless native shell on the REAL C storage, no provider, no network) and
`tests/ui/test_ui_analytics_window.c` (Windows only: the shipped shell on a hidden native Win32 window, screenshots + UIA).
Every metric value is a SYNTHETIC, labelled fixture (typed by the test or written through the model's own builder with
the provenance reference "SYNTHETIC … (not Instagram data)"). Final CI results: see HANDOFF.md.

| Case | Required coverage | What is exercised | Evidence |
|---|---|---|---|
| ANL-T01 | unavailable / isolation entry | no workspace; malformed id; unknown id; another brand's id refused by scope (nothing of it drawn); ANL-02 tab without id offers a content picker; nothing written | `ANL-T01 done`, `ANL_ANL-01_no-workspace_*` |
| ANL-T02 | deterministic calculations, zero denominators, missing metrics | integer ppm with round-half-up (1/3, 2/3, 0.5 ppm), percent/ratio text, input limit without overflow; engagement = (likes+comments+shares+saves)/reach with exact parts; save/share/views-per-reach/follow rates; missing numerator, missing denominator, zero denominator (incl. 0/0) each UNAVAILABLE with the named part, never 0; medians odd/even/empty; count parsing: empty = not provided, "0" = value, grouping, Persian and Arabic-Indic digits, negative / decimal / "12k" / > 10^12 refused | `ANL-T02 done` |
| ANL-T03 | date boundaries | calendar validity (2028-02-29 ok, 2026-02-29 / 2100-02-29 / 2026-11-31 / 2026-13-01 refused), year and leap-day day arithmetic, period start > end, observation before period end (same day allowed), observation in the future, publication after observation; range selection inclusive at both ends (period starting exactly on `from` and ending exactly on `to` included), periods crossing a boundary excluded and counted (never cut), earlier snapshot inside a narrower range represents the content, year-boundary range | `ANL-T03 done` (model + ANL-T10 ranges) |
| ANL-T04 | exact content identity | ANL-02 opens `analytics/content/<uuid>`; identity value = id · r<rev> · digest; a new record stores `content {id, rev, sha256}` of the exact head; after the content changes the record states "Recorded against content revision 1" while the content shows r2; the summary counts identity drift and a finding names both revisions; the record is never re-bound | `ANL-T04 done`, `ANL_ANL-02_saved_*` |
| ANL-T05 | manual entry, verification, provenance, persistence | values typed through the real CUI input path (incl. Persian digits); save refused until the user confirms (accessibility toggle = Space path); an invalid count refused before storage and named; one `document` revision (doc_kind `note`, schema `blueberry.performance_record.v1`); null for not provided, 0 for an observed zero; provenance `manual_entry`, `verified_by_user: true`, `provider_fetched: false`; a new store handle + fresh view (restart) shows the record byte-identical | `ANL-T05 done` |
| ANL-T06 | missing-data states | calculations show "—" with "Not available: Likes not provided"; KPIs "—" with "Not provided in any of N records"; totals state "n of N records report it"; reach missing for one record -> pooled engagement over 4 of 5, data-quality line; retention / outcomes shown as gated empty states | `ANL-T06 done` |
| ANL-T07 | revision conflicts | a revision creates rev 2 with history 2; a second writer updates the same record (rev 3); the user's save on the old base is refused by storage (CONFLICT), the edit is kept, the head is byte-identical, the stale banner offers Reload, which shows the other writer's values | `ANL-T07 done`, `ANL_ANL-02_conflict_*` |
| ANL-T08 | workspace isolation + authority | another brand's records never counted or drawn (also absent from the findings JSON); a scope switch drops the view; a LINKED workspace is read only in the UI (reason shown, New observation disabled) and the model's save is refused FORBIDDEN with nothing written | `ANL-T08 done`, `ANL_ANL-02_linked-readonly_*` |
| ANL-T09 | restart recovery | an unsaved revision is autosaved in storage after a quiet period; store closed and reopened, view reset: the recovery is offered (never applied silently), restored, saved as rev 4, autosave superseded; an autosave whose base moved on is offered as stale and can only be discarded | `ANL-T09 done`, `ANL_ANL-02_recovery_*` |
| ANL-T10 | summaries, comparisons, structured findings, gated provider | latest record per content within the range; totals / medians / pooled engagement with explicit parts; cohort = same format + publication date + post age within ±3 d (ratio 2.43x, n = 3, median 40000); no publication date -> no comparison; small sample rule (n < 3 -> no ratio); findings above_cohort / no_published / rate_unavailable / identity_drift / no_record with caveat; ANL-03 "Copy findings" JSON (`blueberry.analytics_findings.v1`) parsed: record identity, cohort median, ratio, caveat; byte-identical on a second copy (deterministic); live Insights / AI review / plan proposal rows BLOCKED | `ANL-T10 done`, `ANL_ANL-01_populated_*`, `ANL_ANL-03_findings_*` |
| ANL-T11 | EN/FA, light/dark, responsive | ANL-01/02/03 at 1600x1000 EN/FA x dark/light and 1280x720 EN dark + FA light (headless); Windows: 19 window captures incl. 1366x768 with UIA walks | `ANL-T11 done`, `ANL_*.png`, `ui-window-anl/*` |

## Regression adjustments (reviewed delta)
- `tests/ui/test_ui_router.c`: ANL-01/02/03 added to the AVAILABLE list (18 routes).
- PH04-AB-INT02 IP-3 refusal fixtures used ANL-03 as "a route that is not implemented" and asked a later integration to
  pick another one when ANL-03 lands. They now use AUTO-01 (Automation, a later phase), unchanged in behaviour:
  `tests/ui/agent/test_bridge.c`, `tests/ui/agent/test_ui_local_action.c`, `tests/ui/agent/agent_preview_main.c`,
  `tests/e2e/test_e2e_agent_ui.c`, `tests/e2e/test_e2e_backend.c`. `test_bridge_ctl.c` keeps ANL-03 (its own stub route
  set, not the product router).

## Boundaries held
- No provider call, no Insights retrieval, no account connection, no AI summary, no plan change; those surfaces are
  BLOCKED rows with their gate (DD-011, TOOL_MATRIX #49–#51 not admitted).
- Missing is never 0; observational wording on every comparison and finding; no causal claims.
- No second database: records are `document` entities of the existing store; no `contracts/v1/**` change (ANL-CR-01/02
  are proposals); records written only in never-linked local workspaces.
