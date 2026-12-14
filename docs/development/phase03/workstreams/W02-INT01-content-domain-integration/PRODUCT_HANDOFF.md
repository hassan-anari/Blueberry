# PH03-W02-INT01 — Content Domain product handoff (PLAN-01, PLAN-04, PLAN-03)

**Handoff only. None of the three surfaces is implemented in PH03-W02-INT01.** Every control below calls only functions
admitted by the coordinated native contract (NATIVE_ADMISSION.md); until that admission, no UI or Agent consumer may call
N-1..N-13. Linked (server-authoritative) approval stays **unavailable** until W-5 is admitted and implemented. No surface
may expose an unsupported action or bypass authority restrictions.

## Common rules for all three surfaces

- Authority-driven enabling from the P-02 view (`bbf_store_get_authority` / `permissions_json`): a control is enabled
  only if `actions` contains its action. `unknown` reasons each need a visible, translated explanation
  (`cnt.reason.<code>`, FA/EN): `awaiting_membership`, `stale` ("sign in to continue editing this shared workspace"),
  `signed_out`, `other_account`, `future_dated`, `clock_rollback`, `unlink_unconfirmed`, `no_authority`.
- Local-first: never-linked workspaces show every local control with no sign-in prompt and no expiry notice. A linked
  workspace past the 7-day ceiling is read-only for that workspace only; saved work and pending operations remain
  visible, are never discarded, and resume after sign-in/`/me`. No app-wide gate.
- Refusals are shown with their reason code and leave nothing written (B-10). Approved items are protected (B-12).
- Phase 02 non-entity writers (asset events, content refs, pins, settings) are not authority-gated (G-02/O-1): they must
  be gated or hidden before any linked workspace UI ships.
- Acceptance per slice: B-10, B-12, FA/EN × Dark/Light evidence, Windows CI on the exact head, physical owner test (G-OWNER).

## PLAN-01 — stage and approval controls

| Control | Call (admitted form) | Availability |
|---|---|---|
| Stage move menu | `bbf_content_stage_check_json` verdict per target, then `bbf_content_stage_set` with exact base (rev + sha256) | targets with `allowed: true`; others hidden or disabled with `reasons[]` |
| Approve | `bbf_content_approve(displayed ref)` | **unlinked workspaces only**; linked: disabled, label "approval unavailable" (`linked_approval_unavailable`) |
| Revoke approval | `bbf_approval_revoke` | action `approve`; demotes to `review` when it was the last effective approval |
| Approval state badge | `bbf_content_approval_state_json` | all; shows `stale`/`revoked`/`unbound`/`linked_approval_unavailable` truthfully; flag `stage_claims_approved_without_approval` for pre-I02 data |
| Script requirement | soft warning only (OD-CD-03) | hard requirement only after Director interfaces are admitted |
| Duplicate brief | `bbf_brief_duplicates_json` + "keep one" (delete one) | data-level only (G-04) |

Not exposed: any direct `/stage` write, server-only events, scheduled/published edits other than archive, linked approve.

## PLAN-04 — revision history, comparison, restore and undo

| Control | Call | Availability |
|---|---|---|
| History list | `bbf_entity_history_ex_json` | all; purged payloads shown as purged, never reconstructed |
| Exact revision view / compare | `bbf_entity_revision_get_json` + `bbf_entity_revision_state` (rev **and** sha256) | all, local history; server history only after W-1 (F-06) |
| Restore | `bbf_entity_head_check` on the displayed head, explicit confirmation, `bbf_entity_restore(source, base)` | **unlinked only** until W-2/W-4; refusal codes `stale_base`, `purged`, `tombstone`, `immutable_differs`, `no_change` shown; protected stage/immutable fields excluded; creates a new revision |
| Undo (manual / Agent) | `bbf_entity_undo(applied, expect_prev)` | **unlinked only** until W-3/W-4; refuses `target_changed_since_apply` (also undo of creates); Agent Undo additionally needs S-02 (F-05) |
| Provenance | `provenance` from N-1/N-3 | record actual restore provenance; never claim equality alone or ambiguous acknowledgement |

## PLAN-03 — manual Plan Builder and atomic plan application

| Control | Call | Availability |
|---|---|---|
| Horizon (week / 30 days / custom), blocked dates | local plan model; typed blocked dates (OD-PL-03) | all |
| Apply plan | one transaction per item via `bbf_content_create_staged(data, "planned")` (draft then valid planned transition, OD-CD-02 B) | requires action `write`; no direct `planned` create; all-or-nothing per plan application with a preview diff, no silent replacement |
| Plan approval | local-only exact plan approval reuse (OD-PL-02) | unlinked only; linked unavailable (OD-PL-04, W-5) |
| Agent proposals | same instantiation path as manual (aligned local/server) | after S-02 for undo of applied proposals |
| Time zones | system Windows ICU, validated fallback; no guessed UTC or ambiguous DST (OD-PL-01) | all |

Publication-specific authorization remains Phase 07; no fabricated publication status.

## Dependencies (finite)

1. Coordinated native admission of N-1..N-13 (NATIVE_ADMISSION.md) — blocks all three surfaces.
2. Release decision on schema 9 (F-07).
3. Linked workspaces: W-1, W-2/W-3, W-4, W-5 (F-03, F-06, G-01); Phase 02 writer gating (G-02).
4. Agent: S-02 (F-05).
5. Calendar (PLAN-02, #87) integrates against the same admitted functions; no duplicate stage/approval path.
