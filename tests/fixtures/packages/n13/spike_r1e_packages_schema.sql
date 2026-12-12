-- N-13 historical fixture (exact prior schema artifact, no user data).
-- Source: spikes/unified_foundation/src/core/bbf_pkg.c, function schema(), commit 841f03f (branch
-- feasibility/phase01r-e-unified-foundation; same text in PR #9 head e078bf7). The prototype opened
-- <LOCALAPPDATA>\Blueberry\packages\packages.db - the same path the Phase 02+ registry uses.
-- The statement text below is the concatenated C string literal, byte for byte (one line).
PRAGMA journal_mode=WAL; PRAGMA synchronous=FULL; PRAGMA foreign_keys=ON;CREATE TABLE IF NOT EXISTS meta(k TEXT PRIMARY KEY, v TEXT);CREATE TABLE IF NOT EXISTS installed(id TEXT, version TEXT, class TEXT, kind TEXT, state TEXT, dir TEXT,  manifest TEXT, source TEXT, installed_at INTEGER, bytes INTEGER, PRIMARY KEY(id, version));CREATE TABLE IF NOT EXISTS active(id TEXT PRIMARY KEY, version TEXT NOT NULL, previous TEXT, pending TEXT);CREATE TABLE IF NOT EXISTS pins(project_id TEXT, id TEXT, version TEXT, PRIMARY KEY(project_id, id));CREATE TABLE IF NOT EXISTS txlog(txid TEXT PRIMARY KEY, op TEXT, id TEXT, version TEXT, state TEXT, staging TEXT, ts INTEGER, detail TEXT);INSERT OR IGNORE INTO meta VALUES('schema','1');
