/* Crash-safe local project store (Phase 01A, local part of G12; CORE-007/010, WORK-007/008).
 *
 * SQLite (public domain, pinned amalgamation) in WAL mode with synchronous=FULL:
 * a revision is either fully committed or absent after a process kill. Revisions
 * are append-only (never updated in place) and carry a SHA-256 of their body so a
 * torn or tampered row is detectable. Source media are referenced by path +
 * fingerprint and are never opened for writing by this module.
 */
#ifndef BB_STORE_H
#define BB_STORE_H
#include <stdint.h>
#include <stddef.h>

typedef struct bb_store bb_store;

enum { BB_STORE_OK = 0, BB_STORE_ERR = -1, BB_STORE_CORRUPT = -2, BB_STORE_NOTFOUND = -3 };

/* Opens or creates. A database failing PRAGMA integrity_check is NOT modified:
 * returns BB_STORE_CORRUPT and leaves the file for recovery from backup. */
int bb_store_open(const char *path, bb_store **out, char *err, size_t errcap);
void bb_store_close(bb_store *s);

int bb_store_add_asset(bb_store *s, const char *asset_id, const char *path, int64_t size, const char *sha256, const char *probe_json);
/* Append a revision of `kind` ("transcript", "subtitle", "style") for an asset and
 * move the head to it, in one transaction. Returns the new revision id (>0). */
int64_t bb_store_commit(bb_store *s, const char *asset_id, const char *kind, const char *body);
/* Latest committed revision body (malloc'd, caller frees) and id. */
int bb_store_head(bb_store *s, const char *asset_id, const char *kind, int64_t *rev, char **body);
/* Verifies every revision hash and the heads; returns number of bad rows (0 = healthy). */
int bb_store_verify(bb_store *s, int64_t *revisions);
/* Online backup to another file (consistent snapshot). */
int bb_store_backup(bb_store *s, const char *dst);

#endif
