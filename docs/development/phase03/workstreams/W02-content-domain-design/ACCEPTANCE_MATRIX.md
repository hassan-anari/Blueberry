# PH03-W02-D — Acceptance matrix

Two parts: (A) this design task's own deliverables, (B) acceptance criteria the later implementation must meet.
Status values: PASS (present and source-referenced), PENDING-OWNER (needs decision), NOT RUN (implementation later).

## A. Design task (this PR)

| # | Task requirement | Where | Status |
|---|---|---|---|
| A1 | Binding inputs read (AGENTS, freeze, layouts/specs, schemas, merge, roles, state machines, storage/approval/sync, W01 matrix + binding, Agent bridge M1, P03 decisions incl. P03-D-26, #60, #71) | PRODUCT_WORKFLOW source table; INTERFACE_REVIEW §1; EVIDENCE manifest (separate artifact) | PASS |
| A2 | Journey Discovery → … → adaptive plan with screen, action/state, identity, revisions, permission, Agent, offline, engine, next action | PRODUCT_WORKFLOW §2 | PASS |
| A3 | Three scenarios (manual item, Agent 30-day plan, revision + re-plan) with one identity | PRODUCT_WORKFLOW §3–5 | PASS |
| A4 | REQ-W01-01 transition mechanism (prereqs, exact revision, reasons, offline/sync, Agent, no masquerading, reuse, no 2nd engine) | CONTENT_DOMAIN §1–3 | PASS (PENDING-OWNER OD-CD-01/07/08) |
| A5 | REQ-W01-02/03 model; V1 vs later; no custom states | CONTENT_DOMAIN §4 | PASS (OD-CD-05/06/09) |
| A6 | REQ-W01-04 exact revision read; purge; compare; restore; Agent undo; stale; approved preservation; reconcile with server revert | REVISION_AND_UNDO | PASS (OD-RU-01..03) |
| A7 | REQ-W01-05 Contributor reconciliation; local/linked/shared/unknown/offline/switching; operation-level enforcement | PERMISSIONS_AND_OFFLINE | PASS (OD-PO-01..05) |
| A8 | PLAN-02/03 prerequisites, finite slices, current-contract subset, PLAN-05/engine dependencies | PLANNING_IMPLEMENTATION_PLAN | PASS |
| A9 | Agent integration: navigation to exact identity+revision, guidance, OV-04, undo, proposal application, manual twins; M1 untouched | INTERFACE_REVIEW §3 | PASS |
| A10 | Exact deltas proposed, none adopted | INTERFACE_REVIEW §2 | PASS |
| A11 | No production code, contract, layout or design-system change | diff of this PR = docs only under `W02-content-domain-design/` | PASS |
| A12 | Deliverable and evidence separately downloadable | docs ZIP and evidence file delivered separately (HANDOFF) | PASS |

## B. Implementation acceptance (later tasks; NOT RUN)

| ID | Criterion | Test form |
|---|---|---|
| B-01 | Every edge in `content_stage` allowed for its client event; every non-edge refused `not_an_edge`; C and Python evaluators agree on the shared vector file | unit + parity fixture |
| B-02 | `bbf_entity_update`/`bbf_content_update` changing `/stage` refused; other fields still writable | storage |
| B-03 | `stage_set` with stale base → `stale_revision`, nothing written, no outbox op | storage |
| B-04 | `bbf_content_approve`: approval bound to the revision carrying `approved`; `check_ref` OK; any later edit → stage `review` in the same revision and approval stale | storage |
| B-05 | Server rejects pushed/proposed stage changes that are not client edges; server-only events never accepted from clients | server |
| B-06 | Revert proposal never changes `/stage`; refused when target changed since apply (if OD-RU-02 A) | server |
| B-07 | `bbf_entity_revision_get_json`: present/purged/tombstone; wrong sha → NOT_FOUND; other brand → FORBIDDEN; data verbatim incl. unknown members | storage |
| B-08 | Restore = new revision, base = head, stale refused, `/stage` excluded, approval rows untouched | storage + UI |
| B-09 | Authority: linked store without authority is read-only; each write API refuses missing action before writing; switching account/workspace resets authority before the UI reads | storage + app |
| B-10 | PLAN-01 transitions show refusal reasons from `stage_check`; no write when refused | UI real storage |
| B-11 | PLAN-02 Jalali/Gregorian round trip incl. leap years; all-day entries; timed entries unavailable until PRE-01 | UI |
| B-12 | PLAN-03 accept subset atomic (all or nothing), prior plan revision preserved, approved items protected | UI real storage |
| B-13 | `ui.navigate` to PLAN-04 with RevisionRef: head / non-head / not-found / other scope outcomes as INTERFACE_REVIEW §3.1 | bridge test (M1 harness) |
| B-14 | One canonical content id across board, detail, calendar, plan, documents (no duplicate rows per module) | E2E |
| B-15 | Windows CI green on exact head; FA/EN × Dark/Light evidence; physical owner test separately | CI |
