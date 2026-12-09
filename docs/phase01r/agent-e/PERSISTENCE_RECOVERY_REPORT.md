# Persistence and Recovery Report — Phase 01R-E

Storage layout: STORAGE_ARCHITECTURE.md. Data model: PROJECT_DATA_MODEL.md. Sync: OFFLINE_SYNC_CONTRACT.md.

## 1. Evidence
| Test | Scenario | Class |
|---|---|---|
| T13 | schema v1 workspace migrates to v2 with a pre-migration backup; shared content identity; save/restore across restart; stale base revision rejected | synthetic |
| T14 | brand isolation via API scope checks and SQLite triggers | synthetic |
| T15 | process terminated during save, autosave, migration, media import, derived-cache generation and export (`project.save.mid`, `project.autosave.after`, `project.migrate.mid`, `project.import.copied`, `project.derived.before_commit`, `project.export.mid`); reopen recovers (rollback / mark failed / offer draft) | controlled termination |
| T16 | missing media detection and relink by fingerprint; external media never copied or deleted | synthetic |
| T17 | online backup during writes, validated restore, corrupted backup rejected | synthetic |
| T18 | outbox: interrupted, repeated, duplicated, unknown outcome, divergent, stale approval, cross-brand, restart, offline (9 cases) | fixture server |
| T22 | atomic outbox: `bbf_content_update_synced` / `bbf_content_delete_synced` commit local change + outbox row together; stale revision → neither; enqueue failure → rollback; termination at `sync.atomic.after_change` / `after_enqueue` → neither after reopen | controlled termination |
| T23 | UTC canonical timestamps unchanged by display zone; drag-reschedule keeps wall time across DST | synthetic |
| T21 | 10,000 content items: insert, paging, search | synthetic |
| E10 (real, new process) | after phase 1 persisted transcription, caption rev 1 with template pin, scene link, export: offline reopen restores all of them; edited Director scene reopens; external clip still resolves; phase-1 marker proves the same project | real engines |

## 2. E10 history (pass 3 finding)
The E10 failure in run 47659556266 was a consequence of E04 crashing (process exit 139): phase 1 never saved the transcription, caption, export or scene, so phase 2 reopened an incomplete project. It was not an independent SQLite defect. Pass 3 added a phase-1 completion marker (`e2e_phase1 = "complete fail=0 content=<id>"`) that E10 requires, and an explicit check for the completed export reference. A local Linux run with real tinyasr inference (pass 3) showed transcription, caption, template pin, scene link and external media reopening offline; its export check failed only because the Debian FFmpeg used locally has no H.264 encoder (Linux-only environment gap). Windows result: GATE_REGISTER.md.

## 3. Guarantees and limits
- SQLite WAL + `synchronous=FULL`; atomic file replacement by `.part` + rename; derived data regenerable.
- Proven: controlled process termination at named points (TerminateProcess on Windows, `_exit` on Linux).
- **NOT RUN**: physical power loss, disk full, antivirus/indexer locking, network shares, FAT32/exFAT removable media, clock changes during sync.
