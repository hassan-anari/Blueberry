# BB-SYNC-QA01 — retained probes (QA branch only)

Subject: PR #119 executable `d57530f8a539dfb3b06c33396330055c790cf7e0` (records `9f5b3231`). This branch is
`d57530f8` plus QA files only. No `src/` change is committed here; nothing here is to be merged.

| File | What |
|---|---|
| `tests/storage/qa_sync_qa01_probe.c` (+1 line in `tests/storage/CMakeLists.txt`) | QB-1..QB-5 concurrency / fail-closed probes, QC-1 Publishing INT02 shape, QC-2 extension validation (compiled only with the C-1 patch) |
| `probe_d57530f8.log` | 48/0 on the unmodified checkpoint (5 consecutive runs 48/0) |
| `negative_controls.py`, `negctl_NC1..NC4.log` | Four source mutations of `src/storage`, each applied alone, rebuilt, probe run: all detected |
| `C1_hold_cond_extension.patch` | Proposed minimal storage-private extension for the Publishing unresolved-ownership hold (finding QA01-C1) |
| `probe_extension_with_publishing_rows.log`, `negctl_NCX1.log` | QC-2 with the patch and the Publishing rows registered (74/0); with seed 1b removed (detected) |

Run: `cmake --build build --target qa_sync_qa01_probe && build/tests/storage/qa_sync_qa01_probe`.

Negative controls (`python3 qa/bb-sync-qa01/negative_controls.py NCx`, then rebuild):

| NC | Mutation | Detected by |
|---|---|---|
| NC1 | capability check trusts the handle's session; durable invalidation / supersession / binding ignored | QB-2a (70 claimed after the downgrade), QB-2b (71 after the invalidation) |
| NC2 | held-set failure swallowed and the not-held predicate dropped at both claim sites | QB-1, QB-2a/b, QB-3, QB-4 (19 checks) |
| NC3 | ownership-marker classification not materialised at claim | QB-3 (31 marked docs claimed after the marker commit) |
| NC4 | no hold propagation (same-entity order, structural dependants) | QB-1 (5 dependants claimed), QB-4 |
| NC-X1 | (patch) seed for held-pending entities removed | QC-2.0 (unresolved entity sent) |

Environment: Linux aarch64 sandbox, conda gcc 16.2, real SQLite (`BB_FETCH_DEPS=ON`), Debug + asserts + fault injection.
