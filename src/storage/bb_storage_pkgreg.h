/* C-STORAGE package-registry persistence for D-PACKAGES (REQ D-03, PR #16): storage-private PROPOSAL.
 *
 * Status: NOT a contract. include/bbf/ is A-owned; this interface is requested for publication through A as CR-C-05
 * (PH02-CR; DEC-011 decides the final file layout with D). Until A publishes it, D must not include this header and
 * keeps its interim JSON seam (pkg_registry.c); the interface exists so the storage side is implemented and tested now.
 *
 * Boundary (PH02-DEC-011): only storage opens SQLite. D's registry becomes one storage-owned database
 * <packages_root>/packages.db (WAL, versioned migrations, integrity-first open), separate from the per-workspace
 * databases because the registry is app scope. D keeps owning the registry's MEANING (package/version states, active,
 * previous, floor, catalog serial, journal semantics); storage persists it atomically and never interprets it.
 *
 * Model (maps 1:1 to D's seam pkg_reg_load/pkg_reg_save + pkg_journal_*):
 *   - one registry document: a JSON object, versioned by an integer rev (optimistic concurrency);
 *   - journal entries: JSON objects keyed by a transaction id (D's "begin/staged/moving/committed/removing" entries);
 *   - bb_pkgreg_commit writes the document AND retires a journal entry in ONE SQLite transaction, which removes the
 *     "registry saved, journal not yet retired" window D's file seam has to recover from.
 * Legacy import: on the first open of a new packages.db, an existing <packages_root>/registry.json that is a valid JSON
 * object becomes the document (rev 1). A non-empty journal.json means D's file-based recovery has not finished: the
 * open is refused with BBF_E_STATE and nothing is imported (fail-safe). Imported files are left untouched.
 * Conventions: bbf_contract.h (UTF-8, int bbf_status, owned char* via bbf_free, thread: owner of the handle). */
#ifndef BB_STORAGE_PKGREG_H
#define BB_STORAGE_PKGREG_H
#include "bbf/bbf_core.h"
BBF_EXTERN_C_BEGIN

typedef struct bb_pkgreg bb_pkgreg;

bb_pkgreg *bb_pkgreg_open(const char *packages_root, bbf_error *err);
void bb_pkgreg_close(bb_pkgreg *r);
int bb_pkgreg_schema_version(bb_pkgreg *r);
const char *bb_pkgreg_open_report(bb_pkgreg *r);   /* borrowed: migrations, legacy import */

/* owned document text; *rev = 0 and "{}" when nothing was saved yet */
char *bb_pkgreg_get_json(bb_pkgreg *r, int64_t *rev, bbf_error *err);
/* replace the document when the stored rev equals expected_rev (BBF_E_CONFLICT otherwise, nothing changes);
 * doc must be a JSON object (BBF_E_FORMAT) of at most 16 MiB */
int bb_pkgreg_put_json(bb_pkgreg *r, const char *doc, int64_t expected_rev, int64_t *new_rev, bbf_error *err);
/* journal: insert or replace the entry for txid ([A-Za-z0-9._-], 1..64); entry must be a JSON object */
int bb_pkgreg_journal_put(bb_pkgreg *r, const char *txid, const char *entry_json, bbf_error *err);
int bb_pkgreg_journal_retire(bb_pkgreg *r, const char *txid, bbf_error *err);   /* BBF_E_NOT_FOUND if absent */
/* [ {"txid","entry":{...},"updated_ms"}, ... ] in first-put order; "[]" when empty */
char *bb_pkgreg_journal_list_json(bb_pkgreg *r, bbf_error *err);
/* document put (as bb_pkgreg_put_json) + optional journal retire (retire_txid may be NULL) in one transaction */
int bb_pkgreg_commit(bb_pkgreg *r, const char *doc, int64_t expected_rev, const char *retire_txid, int64_t *new_rev,
                     bbf_error *err);

BBF_EXTERN_C_END
#endif
