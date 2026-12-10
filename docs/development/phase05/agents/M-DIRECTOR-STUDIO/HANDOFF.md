# PH05-DS-I01 — Director Studio product implementation — handoff

| Field | Value |
|---|---|
| Task | PH05-DS-I01: Director Studio in the real Blueberry desktop application (DS-01..DS-08 of `DIRECTOR_STUDIO_TRACKING.md`) |
| Baseline (frozen input) | `1b9270d0e1011bf7f86df5ca2b210d786cdddd20` (= `phase03/integration` = `integration/director-cpu-int01`, PR #84 merge) |
| Accepted inputs | PR #49 (Director CPU engine), PR #84 (CPU integration), PR #54 (final independent acceptance, run 48581801588), CONTRACT_DELTA §9 |
| Branch | `phase05/director-studio` → Draft PR into `phase03/integration` (draft; **no merge, no activation, no signing, no deployment**) |
| Accepted 0.6.0 artifact | archive `1dde7de8…0d9a`, manifest `060b8ea6…8d27`, DLL `0ba9d9e3…233f` — preserved, never re-emitted |
| Last verified remote SHA | recorded in the PR description / comments (a commit cannot embed its own SHA) |
| Status | IN PROGRESS |

## Plan (finite)

| Step | Content | DS |
|---|---|---|
| P1 | Branch, Draft PR, this handoff, plan | — |
| P2 | `director_view@1` admission **candidate** as a separately reviewable delta: `contracts/proposals/director_view_v1/` (header + operations + capability row); engineering-only CMake switch `BB_ENG_DIRECTOR_VIEW` (default **OFF**) that admits the capability in the package manager's approved table and the host only in the isolated engineering configuration; admitted 1.5.0 contract files unchanged | DS-01 (candidate) |
| P3 | bb.director **0.7.0** (new immutable identity): `query("director_view@1")` + manifest `provides[]` entry only when built with `DIR_ADVERTISE_VIEW=ON`; 0.6.0 build path untouched; Q3-02 `provenance.task` correction | DS-02 |
| P4 | Host Studio service (`src/ui/bb_director_studio_svc.*`): loads the canonical packaged DLL through the real host (`bbf_host_require`), session on a host job thread, frame hand-off + exactly-once release, pick against the frame's own view, BUSY / NOT_FOUND / VERIFY / UNAVAILABLE mapping | DS-03/04/05 |
| P5 | Studio screen (DIR-03) in the CUI shell: scene tree, viewport with orbit, picking, object move, shot camera edit + shot preview, asset/pack panel, states; EN/FA; light/dark; responsive | DS-04 |
| P6 | Manual save / reopen: revision-aware commit via the engine, exact-base check, package pins; persistence through the existing storage interface only (no new migrations); unadmitted Content Domain interfaces isolated behind a dependency gate | DS-06 |
| P7 | Lifecycle tests (S001–S022 through the real host, ASCII + mixed-Unicode roots, frame release, BUSY, repeated cycles, handle growth) | DS-03/05 |
| P8 | Windows CI workflow: build, tests, UI screenshots EN/FA light/dark, resize, save/reopen, refusals; separate engineering-kit and evidence artifacts | all |
| P9 | DS-07 gate record; DS-08 lighting assessment + owner decision draft | DS-07/08 |

## Checkpoints
| CP | Content | Remote SHA | CI |
|---|---|---|---|
| DS-1 | branch + plan + handoff | see PR | `[skip ci]` |

## Exact next action
P2/P3 (contract candidate + engine 0.7.0).
