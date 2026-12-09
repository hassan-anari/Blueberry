# C-STORAGE handoff — Phase 03 storage, domain persistence and desktop sync foundation (PH03-C01)

| | |
|---|---|
| Role | C-STORAGE (working directly for the owner; cross-agent coordination handled by the owner) |
| Branch / PR | `phase03/storage` → `phase03/integration` (Draft PR) |
| Baseline | `main@001b5419ecad1b202c7d56b09a9263e18f31ed44`; started from the accepted bootstrap `phase03/integration@823c40a62c5a132a29c6cbaee1296cb4587d6d27` (descendant of the baseline: CP-01 docs + `phase03-build.yml`) |
| Frozen inputs | `contracts/v1/**` (blueberry.* 1.0.0, QA GO `80a892a`), native contract 1.3.0 (`include/bbf/**`, unchanged by C), Phase 02 storage v1.3.0 candidate `707ef64` as merged in main |
| Status | **IN PROGRESS** — CP-01 plan checkpoint |

## Owned paths
`src/storage/**`, `tests/storage/**`, `docs/development/phase03/agents/C-STORAGE/**`. No edits to `include/bbf/**`, root
build, workflows, `contracts/**`, UI or backend.

## Plan (scope of PH03-C01)
1. **m0005** (workspace schema 5, atomic single step, verified pre-migration backup, checksum-registered, fail-closed for
   newer schemas): content `stage` + `legacy_status` (no silent drop), revisioned entity store (`entity_head`,
   `entity_revision` with RFC 8785 SHA-256), sync metadata, remote-revision cache, quarantine, outbox reconcile fields,
   autosave drafts, selection/lifecycle support. Backfill of every existing workspace/brand/content row and its
   revision history inside the same transaction.
2. **Outbox Phase 03 transitions**: `blocked→pending`, `conflict→failed` (resolved by new revision), claim predicate
   (a resolved conflict stops blocking), exact ACK of rev **and** digest, revision-aware reconcile mapping
   (`applied / superseded / not_applied / in_progress / indeterminate`, unknown token → indeterminate).
3. **Domain persistence**: workspace/brand lifecycle, brand switching, persistent selected identity with safe
   restoration, scope isolation, content revisions and autosave, tombstones/no-resurrection, merge policy
   (`policy/merge.v1.json`), remote change application, cursor durability, snapshot recovery, logout/account
   separation, local purge foundations.
4. **Tests** on real SQLite with the existing crash/fault infrastructure, plus executable mappings of
   `contracts/v1/fixtures/sync/*` and the JCS digests of every fixture entity.
5. Public API proposal for review (`CR-C-P03-01.md`); implementation stays storage-private until accepted.

## Checkpoints
| CP | Remote SHA | Content | CI |
|---|---|---|---|
| CP-01 | (see PR) | this plan | docs only `[skip ci]` |
