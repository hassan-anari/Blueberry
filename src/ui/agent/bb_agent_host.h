/* Agent host binding (IR-L-01 / IR-L-02 resolution, PH04-AB-M1 R4). Composition-internal: NOT a public native ABI.
 *
 * The composition root (src/app, which owns the authorised bbf_api client of the signed-in account through bb_online)
 * publishes one bb_agent_host; the shell's Agent view reads it on the UI (main) thread. No bbf_ui_context member is
 * added and no header under include/bbf changes, so the public native ABI is untouched (owner rule: no public ABI
 * change without separate approval). One HTTP stack: the transport is bbf_api itself (submit / cancel / poll of the
 * composition's client), demultiplexed by request id inside the composition (bb_online_pump), with the event bodies
 * owned by the composition's agent queue and lent to the poller until its next poll (bbf_api's own borrowing rule).
 *
 * Offline-first: publishing a host opens no connection. The transport refuses every request while signed out
 * (BBF_E_OFFLINE with "not_signed_in"); network access stays the user's sign-in grant (N-11).
 * Thread: publish / get / pump on the main thread; the wakeup fn registered through set_wakeup may be called from any
 * thread (bbf_api worker) and must only post a wake to the UI loop. */
#ifndef BB_AGENT_HOST_H
#define BB_AGENT_HOST_H
#include "bb_agent.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct bb_agent_host {
    void *user;
    const bb_agent_transport *transport;        /* product transport over the composition's bbf_api client */
    /* identity of the signed-in session: account id and the originating DEVICE id (the id the server bound at sign-in);
     * returns 1 when signed in, 0 otherwise (outs cleared) */
    int (*identity)(void *user, char account_id[37], char device_id[37]);
    int (*account_state)(void *user);           /* bbf_account_state */
    /* main thread: drains the composition's clients (routes agent events by request id) and advances its work */
    int (*pump)(void *user);
    /* registers the UI wake (any thread may call fn); NULL fn removes it */
    int (*set_wakeup)(void *user, void (*fn)(void *u), void *u);
    /* PH04-AG-DRAFT-PERSIST: device-local directory for the Agent's protected recovery files (drafts, Not-sent /
     * Not-confirmed records, uncertain-create identities; bb_agent_recovery.h). NULL / "": memory only. */
    const char *recovery_dir;
} bb_agent_host;

/* composition root, main thread; NULL withdraws (before the client it wraps is freed) */
void bb_agent_host_publish(const bb_agent_host *h);
const bb_agent_host *bb_agent_host_get(void);
uint64_t bb_agent_host_generation(void);         /* bumped on every publish */

#ifdef __cplusplus
}
#endif
#endif
