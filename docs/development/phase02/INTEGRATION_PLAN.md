# Phase 02 — integration plan

A-owned. Governs how accepted workstreams land on `phase02/integration`. Main is never touched.

## Order

1. **G0** — A bootstrap (this commit series): skeleton, contract v1.0.0, ownership, CI. Stop. E reviews exact SHA.
2. **G1** — parallel: A `phase02/core`, B `phase02/native-ui`, C `phase02/storage`, D `phase02/packages`,
   E `phase02/qa`. Each role compiles and tests against the G0 headers with the seeded stubs of other roles.
3. **G2 (early)** — merge order Core → Storage settings adapter (minimal real) → UI shell. First Windows x64
   portable engineering artifact: Shell, Overview, SET-01, component showcase; incomplete routes truthful
   (unavailable / not implemented). A temporary fixture seam, if any, is labelled in UI, tests and artifact name
   and must be replaced before G3.
4. **Incremental** — remaining storage → packages/update → QA acceptance suites.
5. **G3** — combined artifact from the exact final integration SHA; E independent GO/NO-GO; A final report; stop.

## Merge gate (per candidate, G1)

Before every merge A records in `TASK_BOARD.md` → Merge record:
- PR URL, head SHA verified immediately before merge, base (integration) SHA, contract version used;
- owned-path check: the diff touches only the author's paths (plus requested CR files landed by A);
- provenance for transferred code; scoped build/tests on the exact head (Windows CI run link);
- **independent E verdict on that exact head** for critical contracts/security/negative paths;
- normal non-rewriting merge (`--no-ff`); record merged SHA and both parents; rerun affected integration tests on
  the combined tree.

A cannot override E findings, self-certify, or accept another owner's unfinished work. If E is unavailable the
candidate stays READY. Conflicts in another owner's paths go back to that owner.

## Build targets (contract v1.0.0)

| Target | Kind | Owner | Notes |
|---|---|---|---|
| `bbf_core` | static lib | A | status, allocator, versions, negotiation, stubs for jobs/host |
| `bbf_platform` | static lib | A | OS seam (G0: NOT_IMPLEMENTED stubs + monotonic time) |
| `bbf_app` | static lib | A | composition root |
| `blueberry` | executable | A | entrypoint; `--version`, `--status` (G0 console; CUI window arrives with B). F-06 |
| `bb_ui` | static lib | B | seeded stub |
| `bb_storage` | static lib | C | seeded stub |
| `bb_packages` | static lib | D | seeded stub |
| `bb_test_module` | static lib (DLL in A1) | A | test only, never staged |
| `test_*` | CTest executables | per owner | labels `contract`, `core`, `ui`, `storage`, `packages`, `acceptance`, `heavy` |

## Artifact naming

`blueberry-ph02-<gate>-win64-<short-sha>.zip` (engineering, unsigned, labelled `ENGINEERING BUILD — NOT A RELEASE`)
plus `SHA256SUMS.txt` and `evidence/` (toolchain, build log, CTest JUnit, size inventory). Artifacts are Actions
artifacts for review only; GitHub Releases are not created in Phase 02.

## Phase 02 closure record (2026-12-09)

- `phase02/integration` @ `3462da5`, then `phase02/final-candidate` (Draft PR #28), which adds the UI PR #14 merge `1ed9a74`, the A composition/REQ-9 commits up to the executable `b9f91f3`, the QA PR #29 merge (`phase02/qa @ a786cf8`), and the closure commit (tokens 0.3.1, N-6 wording, records).
- E G3: CR-004 GO, engineering candidate GO, full frozen acceptance NO-GO. Closure state per PH02-DEC-028.
- Heavy evidence (soak 300/300, lifecycle) is reused from run 48187909736 on `b9f91f3`. The closure changes only report text, design-token metadata and tests, so the production behaviour is unchanged. A standard matrix runs on the exact closure SHA (G3_HANDOFF "Closure evidence").
- Merging PR #28 into `phase02/integration`, and any later step toward `main` (PR #11), needs **explicit owner approval**. A merges neither.

