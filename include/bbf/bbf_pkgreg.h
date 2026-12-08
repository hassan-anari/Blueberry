/* Blueberry shared package registry persistence (PH02-DEC-011 final layout, C CR-C-05 item 3, D REQ D-03;
 * contract v1.2.0, PH02-CR-002 r2; v1.3.0 additions PH02-CR-003: installed-version membership).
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
 * Conventions: bbf_contract.h (UTF-8, int bbf_status, owned char* via bbf_free).
 *
 * ---- v1.3.0 (PH02-CR-003, resolves CR-C-06): installed-version membership --------------------------------------
 * Why: a fence proves "being removed" only while it exists, and storage never interprets the document, so v1.2.0 could
 * not tell "never fenced" from "removed and retired" (CR-C-06: a pin of a version removed before bbf_pin_add started
 * succeeded). A caller-supplied revision (proposal C, bbf_pin_add_observed) was rejected: a revision proves what the
 * caller saw, not what is installed now, and an arbitrary or stale value could be supplied. Chosen (proposal D):
 * packages.db keeps an AUTHORITATIVE set of installed (package_id, version) pairs, beside (not inside) the document.
 *   - Ownership: D decides membership (it is the only writer, through bbf_pkgreg_commit_ex in the SAME transaction as
 *     the document change that installs or removes the version); storage stores and enforces it and never derives it
 *     from the document, so storage stays independent of D's document semantics.
 *   - Invariants enforced by storage at commit time (BBF_E_STATE, nothing changed, when violated): a member is never
 *     fenced (fence_set of a member, or membership add of a fenced pair, in the resulting state); identities satisfy
 *     the fence rules (package_id [a-z0-9._-] 1..128, bbf_version_package_valid).
 *   - Validity: the set is VALID or INVALID. It is INVALID in a new packages.db, after a legacy import, after the
 *     schema migration that introduces it, after bbf_pkgreg_restore and after a reset, until D commits mark_valid. D
 *     commits mark_valid only when EVERY installed version has a definitive verification outcome (VERIFIED -> member,
 *     DEFINITIVELY INVALID -> not a member; bbf_pkg.h "Verification outcomes", r2 CR3-02): at adoption, after the
 *     legacy migration, after the schema migration and after a restore (D11-7). An INDETERMINATE outcome (trust not
 *     ready) keeps the whole set INVALID and is retried; it never removes or adds a member. While INVALID,
 *     bbf_pkgreg_installed returns BBF_E_STATE and bbf_pin_add_verified refuses every pin.
 *   - Schema (r2, CR3-01, normative): membership is introduced by a packages.db SCHEMA INCREMENT (storage's next schema
 *     version / user_version, a registered migration). Any storage build that does not implement membership must refuse
 *     to open a packages.db whose schema is newer than the newest it knows: BBF_E_INCOMPATIBLE, nothing read, written or
 *     migrated (C's existing rule, now binding for every build). So a build older than v1.3.0 can never commit to a
 *     membership-carrying registry without maintaining membership. The migration that adds membership runs only after a
 *     verified pre-migration backup of packages.db exists (kept beside it, named with its source schema), and leaves the
 *     set INVALID. Downgrade/rollback rule: a build whose storage predates membership never shares the newer registry.
 *     Before such a build may use packages.db, the compatible pre-update registry is restored (that pre-migration
 *     backup, or D's pre-update backup: bbf_pkg_registry_restore semantics, packages.db first). A rollback initiated by
 *     a v1.3.0+ build (bbf_update_health_failed, bbf_update_recover_last_known_good, a persisted restore plan) performs
 *     that restore itself before the older build is started. A rollback the newer build cannot take part in (launcher
 *     selection after a crashed trial, manual downgrade) leaves the newer-schema file in place: the older build's open
 *     fails INCOMPATIBLE and it runs with the registry quarantined (no package-backed capability, no pins); the restore
 *     stays recorded and is completed by bbf_update_resume_restore of the next v1.3.0+ start. Whenever a v1.3.0+ build
 *     next opens a restored older-schema registry it migrates it again with the set INVALID and re-verifies, so changes
 *     the older build made (removals included) are never hidden behind stale membership (S19).
 *   - History: every membership change and every fence set/clear appends an event with its commit rev to storage's
 *     append-only event history (C already keeps the fence history and incarnation); the pin epoch covers both.
 *   - D's protocol changes (additive to the removal protocol above):
 *       install / import / reinstall: the commit that makes the version installed also adds it (never earlier, never
 *         while fenced: D11-5);
 *       R1:  the fence_set commit also REMOVES the membership (one transaction);
 *       R2e: the revert commit clears the fence AND re-adds the membership (one transaction) when the version was a
 *            member before R1 (D records that in the journal entry's undo data);
 *       R3/R4 unchanged (membership stays absent); rollback-to / broken / failed verification: remove the membership in
 *         the commit that makes the version not installed;
 *       recovery at open: "removing:fenced" -> R2e (re-add); "removing:committed" -> finish R4 (stays absent).
 *   - Stub configuration: bbf_pkgreg_commit_ex, bbf_pkgreg_installed, bbf_pkgreg_membership_json return
 *     BBF_E_NOT_IMPLEMENTED (NULL + err for the JSON); callers treat that as "not installed". */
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

/* composition root, once at startup: tells storage where packages.db lives so bbf_pin_add can honour fences.
 * v1.3.0 clarification: process-wide; the path is COPIED by storage (the caller's buffer may be freed); a second call
 * with the same path is BBF_OK (idempotent), with a different path BBF_E_STATE (nothing changed); there is no unbind.
 * Must precede every bbf_pin_add / bbf_pin_add_verified; it opens nothing and takes no lock.
 * r2 (CR3-04, normative): in a run whose registry is QUARANTINED (bbf_update_resume_restore failed, or packages.db could
 * not be opened as compatible) the composition root does not call it, so storage refuses every package pin
 * (BBF_E_UNAVAILABLE), and no holder may take a package pin by any route in that run (bbf_pin_add or
 * bbf_pin_add_verified, whatever holder_kind). */
BBF_API int bbf_pkgreg_bind_storage(const char *packages_root, bbf_error *err);

/* ---------------------------------------------------------------- v1.3.0 installed-version membership */
typedef struct bbf_pkgreg_installed_change {
    uint32_t abi, size;             /* abi = 1 */
    int reset;                      /* 1: clear the whole set and mark it INVALID (applied first) */
    const char *remove_id, *remove_version;   /* remove one member; BBF_E_NOT_FOUND (nothing changed) when absent */
    const char *add_id, *add_version;         /* add one member; BBF_E_CONFLICT when present; BBF_E_STATE if fenced */
    int mark_valid;                 /* 1: mark the set VALID (applied last) */
} bbf_pkgreg_installed_change;
/* bbf_pkgreg_commit plus an optional membership change, all in ONE transaction (all-or-nothing, durable at return,
 * CAS on expected_rev, *new_rev = expected_rev + 1). m == NULL is exactly bbf_pkgreg_commit. Application order inside
 * the transaction: CAS, document, journal put, journal retire, fence clear, membership reset, remove, add, fence set,
 * mark_valid; then the invariant check (no fenced member). Errors as bbf_pkgreg_commit, plus BBF_E_INCOMPATIBLE for a
 * bad m->abi/size and the membership errors above. Thread: owner of r. */
BBF_API int bbf_pkgreg_commit_ex(bbf_pkgreg *r, const bbf_pkgreg_commit_req *q, const bbf_pkgreg_installed_change *m,
                                 int64_t *new_rev, bbf_error *err);
/* fresh read (new read transaction, never a cached snapshot): 1 when the set is VALID, (package_id, version) is a member
 * and not fenced; 0 when the set is VALID and it is not a member (or fenced); negative status when it cannot be
 * established: BBF_E_STATE (set INVALID), BBF_E_BUSY, BBF_E_DB, BBF_E_ARG ... Callers treat < 0 as NOT installed. */
BBF_API int bbf_pkgreg_installed(bbf_pkgreg *r, const char *package_id, const char *version);
/* {"valid":true|false,"rev":N,"installed":[{"package_id","version","since_rev"}, ...] ordered by package_id, version}.
 * Owned. For D's reconciliation and diagnostics. */
BBF_API char *bbf_pkgreg_membership_json(bbf_pkgreg *r, bbf_error *err);

BBF_EXTERN_C_END
#endif
