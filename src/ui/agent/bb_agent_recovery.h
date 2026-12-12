/* Device-local Agent recovery store (owner: L-AGENT-UI, PH04-AG-DRAFT-PERSIST). Composition-internal: NOT a public native
 * ABI (no header under include/bbf changes) and NOT a synchronisation mechanism: nothing here is uploaded, enqueued in the
 * sync outbox (bbf_outbox_*), replayed or sent. It keeps, per account, the bytes of bb_agent_recovery_export so the
 * Agent can show the user's drafts and Not-sent / Not-confirmed records again after a restart or a process death.
 *
 * Storage (canonical local mechanisms only): one file per account, <dir>/<h>.agrec, h = first 32 hex of
 * SHA-256(account id) (the account id is not in the file name or the envelope in clear). Written with
 * bbf_write_file_atomic (temp + flush + rename). No SQLite table, no migration.
 *
 * Single writer (PH04-AG-DRAFT-PERSIST-I02, B-1): an account's file is read and written only by the store that OWNS the
 * account: bb_agrec_acquire takes <dir>/<h>.lock exclusively (bbf_file_lock_acquire, never waits) and keeps it until
 * bb_agrec_close or the end of the process (the OS releases it on process death). Every other store (another process,
 * another window) gets BBF_E_BUSY for load, save, set-aside and purge: it never reads that account's state into a
 * session that could write it, so there is nothing to merge and a removal (a dismissed record, a draft cleared by a
 * send) can never be undone by a second writer. Owned accounts are never forgotten (no revision cache, no eviction).
 *
 * Envelope (UTF-8 JSON): {"format":"blueberry.agent.recovery.v1","rev":N,"account":"<sha256 hex of the account id>",
 *   "protection":"<protector name>","payload_sha256":"<sha256 hex of the plaintext>","payload":"<base64 protected bytes>"}
 * Protection: Windows: DPAPI (CryptProtectData, current user, CRYPTPROTECT_UI_FORBIDDEN) with the account bound in the
 * optional entropy, so another Windows user, or a file moved to another account's name, cannot be opened. Other hosts:
 * no protector exists, the store refuses to open (memory-only, as the session credential store does there) unless a
 * test installs the LABELLED test protector, which provides no confidentiality and is never used by the product.
 *
 * Integrity and truthfulness:
 *   - a file whose envelope, account binding, protection or payload digest does not verify is set aside (renamed to
 *     <h>.agrec.set-aside-<ms>, never deleted) and the account starts with nothing restored (status CORRUPT / FOREIGN);
 *   - a newer format is left untouched and the account becomes read-only for this build (status NEWER): never
 *     overwritten by an older build;
 *   - a save is refused until the owner has read the file (BBF_E_STATE), and refused with BBF_E_CONFLICT when the file
 *     is no longer the revision the owner last read or wrote (something outside the ownership protocol changed it):
 *     never merged, never clobbered; the owner reports recovery unavailable.
 * Thread: the owner's (UI main) thread. */
#ifndef BB_AGENT_RECOVERY_H
#define BB_AGENT_RECOVERY_H
#include "bbf/bbf_core.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BB_AGREC_FORMAT "blueberry.agent.recovery.v1"
#define BB_AGREC_MAX_PAYLOAD ((size_t)8 << 20)

typedef struct bb_agrec_protector {
    const char *name;          /* recorded in the envelope ("dpapi", "test-only-not-protected") */
    void *user;
    /* *out malloc'd (free) */
    int (*protect)(void *user, const char *account_id, const unsigned char *in, size_t n, unsigned char **out, size_t *out_n);
    int (*unprotect)(void *user, const char *account_id, const unsigned char *in, size_t n, unsigned char **out, size_t *out_n);
} bb_agrec_protector;

typedef enum bb_agrec_status {
    BB_AGREC_NONE = 0,         /* nothing stored for the account */
    BB_AGREC_LOADED,           /* verified and returned */
    BB_AGREC_CORRUPT,          /* set aside: unreadable, digest or protection failed */
    BB_AGREC_FOREIGN,          /* set aside: bound to another account */
    BB_AGREC_NEWER             /* newer format: left untouched; saves refused for this account */
} bb_agrec_status;

typedef struct bb_agrec bb_agrec;

/* the platform protector (Windows DPAPI), or NULL where none exists */
const bb_agrec_protector *bb_agrec_platform_protector(void);
/* 1 where the platform has protected storage by design (Windows: DPAPI, even when it fails to load at run time, which
 * is then "recovery unavailable"); 0 where it has none (recovery is not offered there: I02 D-7) */
int bb_agrec_platform_supported(void);
/* LABELLED test protector: reversible, account-bound, NO confidentiality. Tests only. */
const bb_agrec_protector *bb_agrec_test_protector(void);

/* opens (creating) dir. protector NULL: the platform protector; none -> BBF_E_UNSUPPORTED (nothing is written). */
bb_agrec *bb_agrec_open(const char *dir, const bb_agrec_protector *protector, bbf_error *err);
void bb_agrec_close(bb_agrec *s);   /* releases every owned account */
/* takes ownership of the account (idempotent while owned): BBF_OK; BBF_E_BUSY (another store / process owns it); I/O or
 * permission errors (the lock file cannot be created: the directory is not writable). */
int bb_agrec_acquire(bb_agrec *s, const char *account_id);
int bb_agrec_owns(const bb_agrec *s, const char *account_id);
/* owner only (BBF_E_BUSY otherwise). BBF_OK with *json (malloc'd, NUL-terminated) and status LOADED; BBF_E_NOT_FOUND
 * (NONE); BBF_E_VERIFY (CORRUPT or FOREIGN: the file was set aside); BBF_E_INCOMPATIBLE (NEWER: saves refused). */
int bb_agrec_load(bb_agrec *s, const char *account_id, char **json, size_t *len, bb_agrec_status *status);
/* owner only. BBF_OK; BBF_E_BUSY (not the owner); BBF_E_STATE (not read yet); BBF_E_CONFLICT (changed outside the
 * ownership protocol: refused); BBF_E_INCOMPATIBLE (NEWER file: never overwritten); BBF_E_ARG (too large); I/O errors. */
int bb_agrec_save(bb_agrec *s, const char *account_id, const char *json, size_t len);
/* owner only: sets the account's file aside (renamed beside itself, never deleted): used when its verified payload is still not a
 * state the model accepts (bb_agent_recovery_import refused it). The account then starts with nothing restored. */
int bb_agrec_set_aside(bb_agrec *s, const char *account_id);
/* owner only: removes the account's file (account removal). Set-aside copies are kept. BBF_OK also when there was none. */
int bb_agrec_purge(bb_agrec *s, const char *account_id);
/* the file path of an account (tests and diagnostics) */
int bb_agrec_path(const bb_agrec *s, const char *account_id, char *out, size_t cap);
int64_t bb_agrec_rev(const bb_agrec *s, const char *account_id);   /* owner's last revision read or written; -1 unknown, -2 newer */

#ifdef __cplusplus
}
#endif
#endif
