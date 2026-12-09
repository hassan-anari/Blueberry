# Phase 02 Foundation Recommendations — Phase 01R-E

Recommendations only; Phase 02 is not started by this work. Each item names the evidence that motivates it.

## Keep (proven enough to build on)
1. Single C99 core + CUI shell + optional signed native packages (ADR-E01); module ABI v1 and capability tables with append-only minors.
2. The A/B/C/D lifecycle contract and NULL-safe, synchronised job API (ADR-E02; T25, E04, E07 10/10 cycles with constant threads/handles/DLL counts).
3. Shared minimal FFmpeg runtime for media and ASR (ADR-E03).
4. Canonical content item, brand isolation, WAL SQLite, transactional outbox, offline reopen (ADR-E08; T13–T23, E10).
5. Package manager as built (signed catalogue, classes of signing keys, transactional install, pins, safe ZIP, DLL search policy) — re-validated, not redesigned.

## Fix early in Phase 02 (bounded)
| # | Item | Reason |
|---|---|---|
| R1 | Condition variable in the job pool | idle polling (ADR-E04) |
| R2 | `bb3d_api` accessors instead of struct reads | Director upgrades currently need adapter rebuilds (ADR-E05) |
| R3 | Registry thread-affinity assertion (debug) | `host->require` from a job thread was possible until pass 3 |
| R4 | Production HTTPS transport + key custody/rotation/revocation | ADR-E06/E09 |
| R5 | Minimal UIA provider + IME composition drawing | accessibility and IME are OPEN (ADR-E07) |
| R6 | Log rotation, temp-dir cleanup, disk-space preflight for installs | STORAGE_ARCHITECTURE limits |
| R7 | Release signing (Authenticode) for EXE/DLLs | SmartScreen/AV (owner check O-8) |
| R8 | Characterise post-unload memory retention on Windows with a heap profiler before calling it allocator retention | PERFORMANCE_REPORT §4 |

## Do not do yet
Out-of-process module isolation, a custom TLS stack, a full accessibility framework, replacing CUI, the advanced Subtitle Intelligence renderer inside this foundation, a Director GPU backend, a production sync server.

## Owner decisions needed
Distribution licence (GPL engine packages are optional and separate), production signing authority, whether model files may be redistributed in offline bundles, minimum supported Windows version, acceptance corpus for Persian ASR (PR #7).
