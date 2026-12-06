# Storage Architecture — Phase 01R-E

## 1. Data roots (`bbf_paths_init`)

Base directory: `%LOCALAPPDATA%\Blueberry` (Windows), `$XDG_DATA_HOME/blueberry` (Linux); **portable mode** when `portable.flag` sits next to the executable → `<exe>\BlueberryData`; tests and CLI pass an explicit root.

| Root | Contents | Lifetime |
|---|---|---|
| `user/` | `settings.json` (atomic write), `workspaces/<id>/workspace.bbdb` (+ WAL), per-content folders (`scenes/`, managed `media/`, exports) | user-owned, never deleted by the app |
| `packages/` | `packages.db` (state, pins, catalogue serial), `<id>/<version>/` installed trees, `.staging/`, `.downloads/` (resumable `.part`), `catalog-cache/` | managed by the package manager |
| `shared/` | resources shared by several packages/modules (reserved) | managed |
| `cache/` | derived data (waveforms, thumbnails, proxies) — regenerable, keyed by asset fingerprint + generator version | may be wiped |
| `temp/` | scratch (extracted audio for ASR etc.) | removable; not cleaned automatically in the prototype |
| `logs/` | `blueberry.log` | appended; rotation not implemented (Phase 02) |
| `backups/` | pre-migration and user backups of workspace databases | user-visible |

The application directory is read-only at runtime (fonts, licences, `trust/` in development builds). Optional engines live under `packages/`, never next to the executable.

## 2. SQLite

- SQLite 3.54.1 amalgamation, one static copy linked into the host (`SQLITE_THREADSAFE=1`, `SQLITE_DEFAULT_WAL_SYNCHRONOUS=2`, load-extension omitted, `SQLITE_DQS=0`).
- Workspace DB: `journal_mode=WAL`, `synchronous=FULL`, `foreign_keys=ON`; `wal_checkpoint(TRUNCATE)` on close.
- Writes are explicit transactions (`BEGIN IMMEDIATE` or savepoints). A local change that must be synchronised commits **with** its outbox record (T22).
- Backups use the online backup API (`sqlite3_backup_step(-1)`), which copies a consistent snapshot including committed WAL frames; restore validates `PRAGMA integrity_check` and the schema before replacing and keeps the replaced file (T17: online backup while writing, validated restore, corrupted backup rejected).

## 3. Files outside SQLite

| Data | Rule |
|---|---|
| source video/audio (external) | referenced by absolute path + fingerprint; never copied, moved or deleted |
| managed media | copied through `import_journal` (state `copying`, `.part` → rename); a `copying` entry found at next open is rolled back (its `.part` removed) |
| Director scenes | JSON in the content folder, written `.part` → rename (atomic replace); referenced by relative path + scene hash |
| exports | `export_artifact` row `state=rendering` → file `.part` → rename → `state=complete` with SHA-256 and bytes; a `rendering` row found at next open is marked `failed` ("interrupted (recovered at open)"); user files untouched |
| derived cache | `<fingerprint>-<generator>-v<n>.<ext>.part` → rename; missing/invalid entries are regenerated |

## 4. Recovery at open
1. SQLite WAL recovery (automatic). 2. Package manager: incomplete installs in `.staging` are rolled back; a committed-but-not-moved install is completed; nothing incomplete is ever active (T09). 3. Workspace: `copying` import-journal entries rolled back, `rendering` exports marked failed, derived-cache `.part` files never become entries (commit is a rename), autosave drafts offered (T15). The open report (`bbf_ws_open_report`) states what was done.

## 5. Limits
Controlled process termination (`BBF_CRASH_AT` → `TerminateProcess`/`_exit`) is tested; physical power loss and disk-full are **not**. SQLite `synchronous=FULL` + `FlushFileBuffers` are the documented basis but unverified on hardware.

Final evidence: T13–T17, T22 PASS and E10 offline reopen PASS on Windows CI run 47669960365 (source 4901a42).
