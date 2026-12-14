# OD-2 (S-2) — F-1 obsolete transition: exact coordinated delta (NOT applied)

Owner decision P03-D-15 (2026-12-09): the documented F-1 transition semantics are approved; the wire-policy amendment,
the forward migration and the storage implementation are applied together, and the existing interim behaviour is
preserved until that coordinated amendment is ready. This file is the exact delta. Nothing here is applied on
`phase03/integration-candidate`.

## Why it is not applied in PH03-INT01
- The wire-policy file `contracts/v1/policy/state-machines.v1.json` is F-owned and guarded by `server-ci`
  (`server/scripts/contract_delta.py`: contracts/v1 = baseline + pinned approved delta). Changing it is an F amendment
  with its own re-pin, `validate.py`/`refmodel.py` parity and QA, not an integration step.
- The storage switch needs a new workspace schema step (m0007) and the regression cases below — a C change beyond the
  accepted storage boundary (#34 `aa6727f`, QA #43).
- The interim already satisfies the safety rule the owner cares about (never obsolete without proof): it is enforced by
  DB triggers and is exercised end to end (E2E step 11: a cancelled in-flight op stays `unknown` until
  `/sync/reconcile`, `failed`/`blocked` counts unchanged).

## 1. Wire policy (F) — `contracts/v1/policy/state-machines.v1.json`, machine `outbox_op`, append two transitions
```json
{"from": "pending", "to": "failed", "on": "obsoleted_by_resolution", "since_phase": 3,
 "guard": "op proven never sent (no claim) or without effect (conflict/rejected/blocked result, or reconcile not_applied with revision_history evidence); identity and evidence kept"},
{"from": "blocked", "to": "failed", "on": "obsoleted_by_resolution", "since_phase": 3,
 "guard": "same as pending->failed"}
```
Optional in the same amendment: `terminal` gains `failed` "for revision-aware ops". Then: `contract_delta.py --write`
(owner-approved re-pin), `tools/contracts/refmodel.py` outbox machine + `validate.py` parity, QA.

## 2. Storage (C) — after (1) is accepted
- `bb_conflict_resolve`: the obsoleting statement changes from `state='blocked'` to `state='failed'` (reason
  `obsoleted_by_resolution`, `resolution='obsolete'` unchanged).
- Migration step m0007 (one `BEGIN IMMEDIATE` transaction, checksummed like m0001–m0006): drop
  `pending_operation_obsolete_proven` / `pending_operation_obsolete_final`; create their `failed` forms (same proof
  predicate: `effect IN ('unsent','no_effect')`); `UPDATE pending_operation SET state='failed' WHERE state='blocked' AND
  resolution='obsolete'` (reason kept); `BB_STG_SCHEMA_*` 7; rollback below 7 = verified pre-migration backup.
- Regression (`test_storage_m0006.c::test_rebase` → m0007 suite): uncertain later op → resolution refused; raw-SQL
  obsolete of an uncertain op → constraint; `blocked: earlier_op_unresolved` proves `no_effect`; identity unchanged;
  unblock refused; raw reopen refused; m0006→m0007 upgrade moves existing rows; interrupted step leaves schema 6.

## 3. Composition / backend
- Composition (`src/app/bbf_app_online.c`): no change (it counts `failed` and `blocked` from `bbf_sync_state_json`;
  `sync_json.pending_ops` excludes `failed`).
- Backend: no change (the server holds no client outbox; reconcile semantics are unchanged).

## Obligation
O-OD2: F amendment (1) → C m0007 + statement (2) → QA, as ONE coordinated change. Owner: F then C. Status: open.
