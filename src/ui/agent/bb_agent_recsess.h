/* Agent recovery session (owner: L-AGENT-UI, PH04-AG-DRAFT-PERSIST-I02). Composition-internal (not a public ABI): the
 * one place that connects the Agent model (bb_agent.h) to the device-local store (bb_agent_recovery.h). The shell and
 * the recovery tests use this same code, so what the tests prove is what the product does.
 *
 * Rules:
 *   - Single writer (B-1): an account's state is read only after this session owns the account (bb_agrec_acquire) and
 *     ownership is kept until bb_agrs_free / bb_agrs_abandon (or process death). The first acquisition restores the file
 *     into the model (bb_agent_recovery_import); that is the only read, so a removal made by this session can never be
 *     brought back by reading again, and no other session can write the account meanwhile. If the account is owned
 *     elsewhere, nothing is read: the model keeps working in memory and recovery is reported unavailable (BUSY).
 *   - Write-ahead (B-2): the model's durability hook returns BBF_OK only when the account's state is written; otherwise
 *     the model does not submit (bb_agent.h). Recovery unavailable has a reason the UI shows persistently.
 *   - Recovery becomes available again only through bb_agrs_retry (the user's Retry, or the owner on user activity);
 *     an account first acquired after it was used in memory restores the file additively: the file never held what
 *     this session created in memory, and this session never held what the file kept, so nothing is resurrected.
 * Thread: the owner's (UI main) thread. */
#ifndef BB_AGENT_RECSESS_H
#define BB_AGENT_RECSESS_H
#include "bb_agent.h"
#include "bb_agent_recovery.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum bb_agrs_reason {
    BB_AGRS_OK = 0,            /* owned and written: sends, edits and creates proceed */
    BB_AGRS_NO_ACCOUNT,        /* no signed-in account: nothing to keep (no submission is possible either) */
    BB_AGRS_BUSY,              /* another window / process owns this account's recovery */
    BB_AGRS_UNWRITABLE,        /* the recovery directory or its lock cannot be created or written */
    BB_AGRS_NO_PROTECTION,     /* no protected local storage (no DPAPI on this host) */
    BB_AGRS_NEWER,             /* stored by a newer build: left untouched, never overwritten */
    BB_AGRS_WRITE_FAILED,      /* the last atomic write failed */
    BB_AGRS_CHANGED            /* the file changed outside the ownership protocol: not overwritten */
} bb_agrs_reason;

typedef struct bb_agrs bb_agrs;

/* installs the model's durability hook and activates the model's current account. protector NULL: the platform's. */
bb_agrs *bb_agrs_new(bb_agent *m, const char *dir, const bb_agrec_protector *protector);
/* normal shutdown: the current account's final state (and any account whose write failed) is written, the hook is
 * removed and every owned account is released */
void bb_agrs_free(bb_agrs *s);
/* tests: stand-in for a crash: nothing more is written, ownership is released as the OS would */
void bb_agrs_abandon(bb_agrs *s);
/* the model's account changed (after bb_agent_set_account): old's final state is written (kept for retry when that
 * fails), then the current account is activated */
void bb_agrs_account_changed(bb_agrs *s, const char *old_account);
/* writes the current account's state when it changed (typed drafts), and retries accounts whose write failed */
int bb_agrs_check(bb_agrs *s);
/* writes the current account's state now; BBF_OK only when it is on the device */
int bb_agrs_save_now(bb_agrs *s);
/* tries again to make recovery available for the current account (reopen, acquire, read once, write) */
int bb_agrs_retry(bb_agrs *s);
bb_agrs_reason bb_agrs_reason_now(const bb_agrs *s);   /* for the current account */
int bb_agrs_available(const bb_agrs *s);
/* diagnostics and tests: the last activation's store status, import result and counts; the store */
bb_agrec_status bb_agrs_last_status(const bb_agrs *s);
int bb_agrs_last_import_rc(const bb_agrs *s);
const bb_ag_recovery_stats *bb_agrs_last_stats(const bb_agrs *s);
bb_agrec *bb_agrs_store(bb_agrs *s);

#ifdef __cplusplus
}
#endif
#endif
