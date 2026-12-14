# PH03-W04-I01 — PLAN-03 Plan Builder: finite handoff (NOT IMPLEMENTED here)

PLAN-03 is out of scope for W04-I01. This is the finite handoff for the task that implements it, on top of the same
engineering-candidate Content Domain API (N-1..N-13, `ADMISSION_PROPOSAL.md`) and the PLAN-01/PLAN-04 surfaces of this branch.

## 1. What PLAN-03 owns
- Horizon (week / 30 days / custom) and typed blocked dates (OD-PL-03); local plan model, no second content database.
- Preview diff of the plan against the board (new items, unchanged, conflicts), then one explicit **Apply plan**.
- Local exact plan approval reuse (OD-PL-02), unlinked workspaces only; linked plan approval unavailable until W-5
  (OD-PL-04). Time zones: system Windows ICU with validated fallback, never a guessed UTC or ambiguous DST (OD-PL-01).

## 2. All-or-nothing plan-application boundary (normative for the implementer)
1. **Unit of application** = one plan application (the set of items the user confirmed in the preview), not one item.
2. **Preconditions, checked before any write, on the exact state the preview showed**: store authority lists `write`
   (`bbf_store_get_authority`); every target content id that already exists is at the exact head the preview read
   (`bbf_entity_head_check`, rev AND sha256); the plan approval (when used) is still exact. Any failure → nothing is
   written; the preview is re-read and shows why (`stale_base`, `forbidden`, `permission_unknown`, ...).
3. **Writes**: each new item through `bbf_content_create_staged(data, "planned")` (draft + valid `planned` transition in
   one transaction, OD-CD-02 B). No direct `planned` create, no `/stage` write, no other writer.
4. **Atomicity across items**: the native candidate gives per-item atomicity only. The PLAN-03 task must either
   (a) propose an additive batch form (e.g. `bbf_content_create_staged_batch`, one storage transaction for the whole
   application, all-or-nothing, same authority and policy checks) as part of the coordinated admission, **or**
   (b) apply sequentially and, on the first refusal, compensate every item it created in this application with
   `bbf_entity_undo(applied, expect_prev = NULL)` (refuses `target_changed_since_apply` if anything touched it), and
   report the application as *partially rolled back* with the exact ids that could not be undone. (a) is recommended;
   (b) must never be presented as atomic. This choice is a native-contract decision for the owner (not taken here).
5. **No silent replacement**: an existing item is never overwritten by a plan; changes to existing items are separate
   user actions on PLAN-01/PLAN-04 (stage moves through `bbf_content_stage_set` with exact base).
6. **Outcome**: success lists created ids (each opens PLAN-04 by exact id); refusal leaves the board unchanged.
7. **Agent proposals** use the same instantiation path; undo of applied Agent proposals requires S-02 (F-05).

## 3. Reused from this branch
- UI services: `src/ui/bb_content_policy.{h,c}` (authority view, refusal codes, stage verdicts, undo/restore wrappers).
- Board refresh/stale-base recovery pattern: `content_reload` / `board_refused` in `src/ui/bb_shell_content.c`.
- i18n refusal texts `cnt.why.*`, authority texts `cnt.auth.*` (FA/EN).

## 4. Acceptance for the PLAN-03 task (finite)
Preview → apply → board shows exactly the confirmed items in `planned`; a stale or forbidden precondition writes
nothing; injected failure on item k of n leaves 0 created items under (a), or n−k compensated + an exact report under
(b); FA/EN × Dark/Light Windows screenshots; Windows CI on the exact head; G-OWNER physical test.
