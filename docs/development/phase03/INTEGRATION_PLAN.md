# Phase 03 — integration plan

1. **Bootstrap** (A): `phase03/integration` = baseline + coordination docs + Phase 03 CI. Umbrella Draft PR to `main`.
2. **Additive contracts first** (A): PH03-CR-001 `bbf_api.h` + grant API published early on `phase03/core`, so C/B/F
   can build against it before the transport is complete.
3. **Workstream PRs** target `phase03/integration`; A merges only reviewed, non-rewriting merges after owner approval
   and independent QA (E). No implementation PR is merged without both.
4. **Order**: A grants/N-7/N-11 → A `bbf_api` transport → C storage sync (m0005, outbox transitions) → A/C
   reconciliation wiring → B workspace UI → D N-12 → interop CR (not enabled until N-12 is accepted).
5. **Gates**: every merge to integration requires the `phase03-build` Windows matrix (release, debug-asserts, stubs) on
   the exact head plus `contracts-v1`; Phase 02 regressions, offline startup and existing local data preserved.
6. **Main**: only via the umbrella PR, with explicit owner approval. No release, signing, deployment or provider call.
