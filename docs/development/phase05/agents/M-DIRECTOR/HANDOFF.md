# M-DIRECTOR — PH05-M01 Native 3D Director Engine — handoff

| Field | Value |
|---|---|
| Task | PH05-M01 (M1–M9) |
| Baseline | `001b5419ecad1b202c7d56b09a9263e18f31ed44` (main, PR #22) |
| Branch | `phase05/director` → Draft PR into `phase03/integration` |
| Feasibility source | PR #6 head `1f7250bf15921bf3b2b47cf7149470a1edf63173`, tested exe `e765cad3ac41fe55da199e8140605508a00fee52`, run 47685970156 |
| Historical reference | PR #9 (older Director 1bb1044 — not the final feasibility revision) |
| Last verified remote SHA | recorded in PR comments (a commit cannot embed its own SHA) |
| Status | CP-00 plan checkpoint — no implementation yet (UNVERIFIED) |

## Frozen inputs read
AGENTS.md; docs/freeze/{ARCHITECTURE_FREEZE (F09/F10), TECHNICAL_BACKLOG (TB-012..014), DEPENDENCY_REGISTER, EVIDENCE_AND_GATES};
contracts/v1/native/bbf_interop_v1.h; schemas/native/{director,engine,operations,render}.v1.json; fixtures/native/*director*.

## Plan (milestones → checkpoints)
1. CP-01 source transfer map from PR #6 (`spikes/director_3d/src/core`, `gpu/r3d`, pack tools) into `engines/director/` — selective, no blanket merge.
2. M1/M2/M7 contract layer: `bbf_engine_v1` table (`director@1`), describe/run, request/result envelope, scene validator, shot list, render_preview PNG; cancellation; producer-owned memory.
3. M3 CPU renderer adaptation + interaction harness (pick, transform, camera/light edit, redraw, reload, vertical).
4. M5 asset catalogue (indexed, hash-pinned, scene-scoped, placeholders).
5. M4 optional R3D/raylib GPU backend DLL + switching/fallback harness (TB-012).
6. M6 untrusted proposal ingestion tests; M8 packaging; M9 Windows x64 CI workflow + evidence.

## Scope guards
No changes to shared ABI headers/schemas, no engine activation, no live providers, no startup downloads, no force-push/merge.

## Next action
Create `engines/director/` skeleton and transfer map (CP-01).
