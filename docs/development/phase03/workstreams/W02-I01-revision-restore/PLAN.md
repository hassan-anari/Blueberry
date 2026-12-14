# PH03-W02-I01 — Exact revision and safe restore (R-01/R-02) — implementation plan

Status: **implemented on the branch; see HANDOFF.md for verification status.**

## Frozen inputs

| Input | Identity |
|---|---|
| Foundation 1.5.0 baseline (branch `phase03/integration`) | `c2572623458c30697067e02d8f22e0acbda2e91a` |
| Design PR #78 (`phase03/content-domain-design`) | `5e724151dec5343f04133c0f41a89dfe7549b4b2` — REVISION_AND_UNDO, INTERFACE_REVIEW (R-01, R-02, S-02), OWNER_DECISIONS (OD-RU-01/02/03) |
| Binding Issue #79 (owner disposition 2026-12-10 + W01 tracking comment) | OD-RU-01/02/03 amendments (exact read by rev+sha and payload state; no equal-digest rebinding; local and server Undo refuse when the target moved since the applied result, including undo of creates; manual restore against exact current base, protected stage/immutable fields excluded, new revision, actual provenance recorded) |
| Content Workspace #73 (`phase03/content-workspace`), context only | executable `7a0fa41`, records `a5a3e35` (not modified) |

## Scope (finite)

1. Exact historical revision read keyed by `(kind, id, rev, sha256)` in the caller's scope (native storage).
2. Truthful revision status: `available` / `unavailable` (not on this device) / `purged` / `tombstone` / `mismatched`
   (stored payload no longer hashes to its recorded digest; never returned as data).
3. Manual restore: new revision of the same entity, base = explicitly supplied exact current head `{rev, sha256}`,
   stale base refused (`BBF_E_CONFLICT`, nothing written, no outbox op).
4. Protection: `merge.v1` immutable fields must be equal (else refused); stage-controlled fields
   (`content_item` `/stage`, `/legacy_status`) are kept from the current head; kinds whose lifecycle is not a
   document restore (`workspace`, `brand`, `approval`) are refused.
5. Provenance: an immutable provenance row bound to the new revision `(kind,id,rev,sha256)` with action
   (`restore`|`undo`), source ref, base ref, applied ref (undo), actor and the protected fields actually kept.
   New forward migration only (native `m0009`, server alembic `0007`); m0001–m0008 and alembic 0001–0006 untouched.
6. Compare-and-apply primitives for safe Undo: head compare, `undo` of an exactly identified applied change
   (`target_changed_since_apply` when head ≠ applied result; create undone by tombstone under the same rule;
   delete never undone).
7. Server: same rules on the baseline writers (`domain.apply_op` path) as domain functions with real-PostgreSQL
   tests; no wire/route change on the accepted 1.5.0/contracts v1 surface (proposed in INTERFACE_DELTA.md).

Out of scope: stage machine / approval / permission enforcement (D-01..D-03, P-01; next slice), Agent Undo
integration (requirements only: AGENT_CALLER_REQUIREMENTS.md), Calendar, Plan Builder, team enablement, publication,
merge, deployment, engine activation.

## Interface policy

Implementation lives behind storage-private `bb_` functions (`src/storage/bb_storage_sync.h`), exercised by the
storage test harness. Public `bbf_` symbols, the R-02 history member and any wire addition are an isolated,
separately committed proposal (INTERFACE_DELTA.md); no shared contract version is bumped and the 1.5.0 layout is not
edited in place.

## Checkpoints

cp0 plan + HANDOFF + Draft PR → cp1 native migration m0009 + revision read → cp2 restore/undo + tests →
cp3 server alembic 0007 + domain + tests → cp4 isolated interface delta + caller requirements → CI on exact SHA →
final HANDOFF.
