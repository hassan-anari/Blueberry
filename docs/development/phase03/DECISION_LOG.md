# Phase 03 — decision log

| ID | Date | Decision | Rationale |
|---|---|---|---|
| P03-D-01 | 2026-12-09 | Integration branch from exact `001b5419ecad1b202c7d56b09a9263e18f31ed44`; remote `main` verified unchanged before branching | AGENTS.md frozen baseline |
| P03-D-02 | 2026-12-09 | Coordination reuses Phase 02 structure; no new architecture spec | owner instruction |
| P03-D-03 | 2026-12-09 | `bbf_api` is adopted as an additive native contract revision (1.3.0 → 1.4.0) via PH03-CR-001; `bbf_net` package API/ABI unchanged | SPEC §8, BE-021, O-23 |
| P03-D-04 | 2026-12-09 | Phase 03 native CI is a successor workflow `phase03-build.yml`; `phase02-build.yml` and `contracts-v1.yml` kept unchanged | preserve accepted checks |
