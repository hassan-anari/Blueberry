/* Blueberry shared package registry persistence (PH02-DEC-011 final layout, C CR-C-05 item 3, D REQ D-03;
 * contract v1.2.0, PH02-CR-002 r2).
 *
 * Interface owner: A-CORE (this header). Implementation owner: C-STORAGE (src/storage/; derived from the reviewed
 * storage-private proposal src/storage/bb_storage_pkgreg.h @ 599fdae). Semantic owner: D-PACKAGES (src/packages/,
 * which today persists the same data through pkg_registry.c as registry.json + journal.json).
 *
 * Layout and ownership (DEC-011, decided):
 *   - ONE SQLite dependency (bbf_sqlite3) and ONE storage service. Only storage opens SQLite.
 *   - Workspace databases stay workspace-scoped (bbf_storage.h). Package pins live there (bbf_pin_add, ...).
 *   - <packages_root>/packages.db is the application-scoped package registry database, created, migrated, backed up
 *     and restored exclusively by storage. D never opens SQLite and never introduces another database.
 *   - D owns the MEANING of the registry document (package/version states, active/previous, downgrade floor, catalogue
 *     serial, journal entry semantics) and requests storage migrations of packages.db by CR; storage owns execution and
 *     persistence and never interprets the document beyond "is a JSON object".
 *
 * Model:
 *   - document: one JSON object (<= 16 MiB) with an integer revision `rev` (0 before the first commit). Every write
 *     is compare-and-swap on rev (BBF_E_CONFLICT, nothing changed, when the stored rev differs).
 *   - journal: write-ahead entries keyed by a transaction id ([A-Za-z0-9._-], 1..64), each a JSON object owned by D
 *     (begin / staged / moving / committed / removing ...). Listed in first-put order.
 *   - fences: (package_id, version) pairs being removed, each tied to a journal txid. While fenced, storage refuses to
 *     create a pin for that version (see the removal protocol).
 *   - bbf_pkgreg_commit applies, in ONE SQLite transaction (atomic, durable at return): CAS check, optional document
 *     replacement, optional journal upsert, optional journal retire, optional fence set / clear. This removes the
 *     "registry saved, journal not yet retired" window of the file-based seam.
 *
 * Legacy import (idempotent): on the first open of a packages.db that has never imported, an existing
 * <packages_root>/registry.json that is a JSON object becomes the document at rev 1 in the same transaction that records
 * the import (source path + SHA-256). Subsequent opens never import again, whatever the files contain. A non-empty
 * legacy journal.json means D's file-based recovery has not finished: the open fails with BBF_E_STATE and imports
 * nothing (D runs its legacy recovery first). Legacy files are never modified or deleted by storage.
 *
 * Package removal protocol (no cross-database atomicity is assumed). Workspace pins and packages.db are separate
 * databases; safety comes from durable ordering on both sides:
 *   remover (D):  R1 commit {fence_set(id, ver, txid), journal_put(txid, "removing:fenced"), doc: version inactive}
 *                 R2 bbf_store_package_referenced(all workspaces) -> error: R2e revert (clear fence, restore state,
 *                    retire) and fail closed (nothing deleted); count > 0: revert and BBF_E_BUSY
 *                 R3 commit {doc without the version, journal_put(txid, "removing:committed")}   (fence kept)
 *                 R4 delete the version's files, then commit {journal_retire(txid), fence_clear(id, ver)}
 *   pinner (storage, inside bbf_pin_add): P1 commit the pin in the workspace database, P2 read the fence in
 *                 packages.db; fenced, or the fence state cannot be read -> P3 release the pin again and fail
 *                 (BBF_E_STATE / BBF_E_UNAVAILABLE). A pin committed before R2 is counted by R2; a pin committed after
 *                 R2 sees the fence set by R1. A crash between P1 and P3 leaves a pin to a version that may be gone,
 *                 which is harmless (the package shows as not installed; nothing is collected) and is reported by
 *                 bbf_pin_list_json as usual.
 *   recovery (D at open): "removing:fenced" -> revert (R2e); "removing:committed" -> finish R4.
 *   Storage learns where packages.db is from bbf_pkgreg_bind_storage (composition root, once at startup); until bound,
 *   bbf_pin_add refuses with BBF_E_UNAVAILABLE (fail closed).
 *
 * Concurrency: a handle is used by one thread at a time ("owner"). Several handles (and processes) may be open; writes
 * are serialised by SQLite (WAL); a write that cannot get the database within 2 s returns BBF_E_BUSY (never an unbounded
 * wait). CAS protects every read-modify-write. Restore needs exclusive access: it takes the storage OS lock on
 * packages.db without waiting and returns BBF_E_BUSY while any handle is open.
 * Backup / restore: bbf_pkgreg_backup writes a verified copy (SQLite online backup + integrity check) to a new path;
 * bbf_pkgreg_restore replaces packages.db with a verified backup (BBF_E_VERIFY for a damaged or foreign file,
 * BBF_E_INCOMPATIBLE for a newer schema) and keeps the replaced database as a backup. An updater rollback that restores
 * packages.db and workspace databases performs them as separate, individually atomic and idempotent steps recorded in
 * D's update state, packages.db first; a crash in between is resumed by repeating the remaining steps.
 * Stub behaviour (any build without C's real storage): every function returns BBF_E_NOT_IMPLEMENTED (handles: NULL +
 * err), and bbf_pkgreg_fenced returns BBF_E_NOT_IMPLEMENTED, which callers treat as fenced (fail closed).
 * Conventions: bbf_contract.h (UTF-8, int bbf_status, owned char* via bbf_free). */
#ifndef BBF_PKGREG_H
#define BBF_PKGREG_H
#include "bbf_core.h"
BBF_EXTERN_C_BEGIN

#define BBF_PKGREG_DOC_MAX (16u * 1024u * 1024u)

typedef struct bbf_pkgreg bbf_pkgreg;

typedef struct bbf_pkgreg_info {
    uint32_t abi, size;             /* abi = 1; filled by bbf_pkgreg_open when given */
    int schema_version;             /* packages.db schema (storage migrations) */
    int legacy_imported;            /* 1 when THIS open imported registry.json */
    int journal_entries;            /* open journal entries (D must recover them) */
    int fences;                     /* active removal fences */
    int64_t rev;                    /* current document revision */
    char report[512];               /* migrations, import, recovery notes */
} bbf_pkgreg_info;

/* opens (creating and migrating) <packages_root>/packages.db; legacy import as described above. info may be NULL. */
BBF_API bbf_pkgreg *bbf_pkgreg_open(const char *packages_root, bbf_pkgreg_info *info, bbf_error *err);
BBF_API void bbf_pkgreg_close(bbf_pkgreg *r);

/* owned document text; *rev = 0 and "{}" before the first commit */
BBF_API char *bbf_pkgreg_get(bbf_pkgreg *r, int64_t *rev, bbf_error *err);

typedef struct bbf_pkgreg_commit_req {
    uint32_t abi, size;             /* abi = 1 */
    int64_t expected_rev;           /* CAS on the current rev (required even when doc is NULL) */
    const char *doc;                /* NULL: keep the document (rev still increments) */
    const char *journal_put_txid;   /* with journal_put_entry: insert or replace that entry */
    const char *journal_put_entry;
    const char *journal_retire_txid;    /* BBF_E_NOT_FOUND (nothing changed) when absent */
    const char *fence_set_id, *fence_set_version, *fence_txid;   /* version: bbf_version_package_valid */
    const char *fence_clear_id, *fence_clear_version;
} bbf_pkgreg_commit_req;
/* all-or-nothing; *new_rev = expected_rev + 1 on BBF_OK. BBF_E_CONFLICT (rev), BBF_E_FORMAT (not a JSON object, too
 * large), BBF_E_ARG (ids/versions), BBF_E_NOT_FOUND (retire/clear of a missing entry), BBF_E_BUSY, BBF_E_DISK_FULL. */
BBF_API int bbf_pkgreg_commit(bbf_pkgreg *r, const bbf_pkgreg_commit_req *q, int64_t *new_rev, bbf_error *err);

/* [ {"txid","entry":{...},"updated_ms"}, ... ] in first-put order; "[]" when empty. Owned. */
BBF_API char *bbf_pkgreg_journal_json(bbf_pkgreg *r, bbf_error *err);
/* [ {"package_id","version","txid","created_ms"}, ... ]. Owned. */
BBF_API char *bbf_pkgreg_fences_json(bbf_pkgreg *r, bbf_error *err);
/* 1 fenced, 0 not fenced, negative status when it cannot be established (callers treat < 0 as fenced) */
BBF_API int bbf_pkgreg_fenced(bbf_pkgreg *r, const char *package_id, const char *version);

BBF_API int bbf_pkgreg_backup(bbf_pkgreg *r, const char *dest_path /* must not exist */, bbf_error *err);
BBF_API int bbf_pkgreg_restore(const char *packages_root, const char *backup_path, bbf_error *err);

/* composition root, once at startup: tells storage where packages.db lives so bbf_pin_add can honour fences */
BBF_API int bbf_pkgreg_bind_storage(const char *packages_root, bbf_error *err);

BBF_EXTERN_C_END
#endif
