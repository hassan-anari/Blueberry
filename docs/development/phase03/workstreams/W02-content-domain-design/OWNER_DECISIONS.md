# PH03-W02-D — Owner decisions requested

None of these is decided. Each has a recommendation; "Blocks" names what cannot start without it.

| ID | Question | Options | Recommendation | Blocks |
|---|---|---|---|---|
| OD-CD-01 | Adopt one shared stage evaluator enforced at native write, server `apply_op` and a read-only check (D-01, S-01) | A: as proposed · B: UI-only check (rejected: masquerading remains) · C: server-only (rejected: offline) | **A** | PLAN-01 B14/B16, PLAN-04 D11 |
| OD-CD-02 | Allow `planned` as an initial stage for plan instantiation (D-07; changes the state-machines digest confirmed in P03-D-27) | A: add `planned` to `initial` · B: create `draft` then `stage_set` to `planned` in the same transaction (two revisions) | **B** for V1 (no contract change); A later if revision noise matters | PLAN-03 accept |
| OD-CD-03 | `scripting → pre_production` prerequisite | A: hard `script_present` · B: soft warning until Director (Phase 05) · C: approved script (needs document approvals) | **B** now, **C** with Phase 05 | gate table |
| OD-CD-04 | Child writes (brief/document/asset) of an `approved` item | A: demote item to `review` in the same transaction · B: warning only · C: A for documents/assets, B for brief | **C** | approval semantics, Phase 06/07 |
| OD-CD-05 | Optional stages beyond `planned`/`post_production` (e.g. skip `pre_production`) | A: not in V1 · B: add edge `scripting→filming` (contract change) | **A** | BB-WORK-003 scope |
| OD-CD-06 | `brand_profile.extensions` merge behaviour | A: keep (concurrent edits conflict) · B: add `/extensions` to `independent_fields` | **A** | D-05 |
| OD-CD-07 | Adopt D-02 BEHAVIOUR change (direct `/stage` writes refused) incl. listed test adaptations | A: yes, with the coordinated native minor · B: deprecate only (warn) | **A** | F-CD-02 closure |
| OD-CD-08 | Adopt D-03 `bbf_content_approve` (approval binds the revision that carries `stage=approved`) | A: yes · B: derive `approved` from approval state (contradicts stored `stage`) | **A** | F-CD-01, OV-04 |
| OD-CD-09 | Checklist as `document{doc_kind:"checklist"}` (D-04) | A: document kind · B: new entity kind (larger: sync, merge, server tables) | **A** | BB-WORK-006, PLAN-05 |
| OD-RU-01 | Re-binding an approval when a restore reproduces an approved digest | A: no, re-approve · B: allow equal-digest rebinding | **A** | REQ-W01-04 restore |
| OD-RU-02 | Server revert when the target changed after apply | A: refuse `target_changed_since_apply` · B: field-level inverse of the proposal's changed fields · C: keep full restore (status quo) | **A** for V1, B later | F-RU-01; agent-backend owner |
| OD-RU-03 | Adopt R-01 (+R-02) | yes / no | **yes** | PLAN-04 D9, undo, PLAN-03 compare |
| OD-PO-01 | "Contributor" = UI label of `editor`; no new role | A: as proposed · B: add `contributor` role (contract change) | **A** | REQ-W01-05 wording |
| OD-PO-02 | Linked store with no authority set | A: fail closed (read-only) · B: owner (status quo) | **A** | P-01 |
| OD-PO-03 | Offline `approve`/`publish` in team workspaces need a live-confirmed role | yes / no | **yes** (inactive until BB-ACC-004) | team enablement |
| OD-PO-04 | Unlink returns the store to local-owner authority only after confirmed server `unlinked` + user confirmation | yes / no | **yes** | P-01 |
| OD-PO-05 | Adopt P-01 + P-02 | yes / no | **yes** | PLAN-04 D18 |
| OD-PL-01 | Zone resolution dependency on Windows | A: Windows ICU (`icu.dll`, 1903+, no shipped data) · B: CLDR windowsZones table + Win32 conversion · C: bundled tzdb | **A** with B fallback | timed publication entries |
| OD-PL-02 | Plan approval | A: extend RevisionRef approvals to kind `plan` · B: accept-subset commit only, `approved` via server proposal | **A** | BB-PLAN-012 |
| OD-PL-03 | Blocked dates | A: `CalendarEntryData.kind += "blocked"` (D-08) · B: later | **A** | PLAN-02 "Blocked day" |
| OD-PL-04 | Server-visible approvals for Phase 07 | A: sync `approval` entity via outbox · B: server re-approval at publish | decide in Phase 07 design; **record now** | Publishing |
| OD-PL-05 | Slice order | A: S1–S3 interfaces → PLAN-01/04 completion → PLAN-02 → PLAN-03 · B: PLAN-02 first on current contracts | **A** | sequencing |
| OD-AG-01 | `ui.navigate` reason for non-head revision | A: add `revision_not_head` in a later Agent contract minor · B: no code; server compares surface refs | **A** later; B until then | PLAN-04 navigation binding |

Not requested (out of scope, kept as is): new UI layouts, design-system changes, team management (BRAND-04),
assignment (BB-ACC-006), M1/M1b changes, engine activation, merge.
