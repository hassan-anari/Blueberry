/* Agent Capability Bridge — operational controller (owner: PH04-AB-M1 R5 on behalf of L-AGENT-UI / A-CORE; portable
 * C99, no UI toolkit). Connects the Agent model's `local_action` blocks to the bridge (bb_bridge.h) and the server's
 * approved endpoints, using ONLY what already exists:
 *   - transport: the Agent model's own transport (bb_agent_raw: the composition's bbf_api client in the product);
 *   - ledger: the open workspace's store (bb_br_store_workspace: workspace_setting rows, no new database);
 *   - effect: the application router (env->navigate), on the main thread; no job system for ui.navigate (OD-AB-05:
 *     navigation is a synchronous UI transition, not a job).
 *
 * Lifecycle of one action (EXECUTION_PROTOCOL §12, Amendment B):
 *   block seen -> parse + digest recomputation (complete identity) -> binding check (account, device, scope) ->
 *   ledger RECEIVED (B0) -> POST ack (Idempotency-Key "la.<id>.ack") -> gate now: refused / expired are recorded
 *   and reported at once; otherwise the card awaits the user's confirmation (policy: ui.navigate requires_confirmation
 *   "confirm") -> Confirm: gate again, PENDING, DISPATCHING, router navigation, SUCCEEDED / FAILED in the ledger ->
 *   POST outcome (Idempotency-Key "la.<id>.<attempt>.<state>") -> ledger reported=1 ONLY after the server accepted it.
 *   Cancel before dispatch: CANCELLED, reported. Expiry while waiting: TIMED_OUT, reported.
 *   A report whose delivery is uncertain (no HTTP answer) is followed by GET /agent/local-actions/{id} before any resend;
 *   a contradicting terminal record (409) is never overwritten: the card says so and reporting stops.
 *   Start-up / workspace open: DISPATCHING rows become effect_unknown (navigation is not durable, never replayed), and
 *   every unacknowledged / unreported row is acknowledged / reported again. Nothing is ever re-executed automatically.
 *
 * Thread: main (UI) thread only. The controller holds no I/O of its own beyond the env callbacks and the transport. */
#ifndef BB_BRIDGE_CTL_H
#define BB_BRIDGE_CTL_H
#include "bb_bridge.h"
#include "bb_agent.h"

#ifdef __cplusplus
extern "C" {
#endif

struct bbf_store;

typedef struct bb_brc_env {
    void *user;
    /* signed-in identity: account id and the ORIGINATING device id bound at sign-in; 1 signed in, 0 not */
    int (*identity)(void *user, char account_id[37], char device_id[37]);
    /* the open workspace's store and its (server) workspace / brand ids; NULL when none is open */
    struct bbf_store *(*store)(void *user, char workspace_id[37], char brand_id[37]);
    /* 1 when the route is AVAILABLE in this build (the router's own state) */
    int (*route_available)(void *user, const char *route_id);
    /* the effect: the application router's navigation (main thread); BBF_OK when the route is now current */
    int (*navigate)(void *user, const char *route_id, bbf_error *err);
    /* bbf capability state of a cap id (< 0 unknown); NULL: unknown */
    int (*cap_state)(void *user, const char *cap_id);
    /* the current surface (route id) the user is on; NULL / "" none */
    const char *(*surface)(void *user);
    /* wall clock in UTC ms (NULL: bbf_unix_ms); tests move it to exercise expiry */
    int64_t (*now_ms)(void *user);
    /* monotonic seconds for retry pacing (NULL: bbf_now) */
    double (*mono)(void *user);
} bb_brc_env;

typedef struct bb_brc bb_brc;

/* card state as the UI shows it, derived from the ledger row (or from the local refusal when the action could not be
 * recorded in this workspace) — never from a guess */
typedef enum bb_brc_ui {
    BB_BRC_NONE = 0,
    BB_BRC_AWAITING,           /* ledger RECEIVED, gate passes now: Confirm / Cancel */
    BB_BRC_REFUSED,            /* ledger REFUSED (reason) or not recorded (binding / digest) */
    BB_BRC_UNAVAILABLE,        /* refused because the route / op is not available in this build */
    BB_BRC_EXPIRED,            /* ledger TIMED_OUT */
    BB_BRC_EXECUTING,          /* ledger PENDING / DISPATCHING */
    BB_BRC_SUCCEEDED,
    BB_BRC_FAILED,
    BB_BRC_CANCELLED,
    BB_BRC_EFFECT_UNKNOWN,     /* ledger EFFECT_UNKNOWN: "may have opened"; never re-run */
    BB_BRC_WAITING             /* seen, not recordable now (signed out, no workspace open): nothing done yet */
} bb_brc_ui;

typedef struct bb_brc_card {
    bb_brc_ui ui;
    char action_id[37], route_id[16], reason[48], ledger_state[20], digest[65], expires_at[40];
    int recorded;              /* a ledger row exists in the open workspace */
    int ack_reported;          /* the server accepted the acknowledgement */
    int reported;              /* the server accepted the outcome (B5) */
    int reporting;             /* an ack / outcome / record read is in flight */
    int conflict;              /* the server holds a contradicting terminal record (kept as evidence there) */
} bb_brc_card;

bb_brc *bb_brc_new(const bb_brc_env *env);
/* Safe whatever is freed first (PH04-AB-M1-R01, QA-M1-F02): the controller's in-flight requests stay owned by the model
 * (responses drained and freed there, nothing cancelled on the server) but never call back into a freed controller;
 * the context provider bound by bb_brc_attach is cleared. Unreported ledger rows stay durable for the next controller. */
void bb_brc_free(bb_brc *c);
/* binds the controller to the model: owner registration (bb_agent_raw_owner) + the SendMessage.context provider
 * (bb_agent_set_context_fn(m, bb_brc_context_json, c)). Use this rather than setting the provider directly, so
 * bb_brc_free can clear it. Requests on another model observed before are ended as "outcome unknown". */
void bb_brc_attach(bb_brc *c, bb_agent *m);

/* drives everything (main thread, every frame, whatever route is shown): identity / workspace changes and recovery,
 * new local_action blocks of the model, acks, outcome reports, expiry. Returns 1 when a card changed. m may be NULL
 * (no blocks scanned; requests need m's transport). */
int bb_brc_tick(bb_brc *c, bb_agent *m);
/* one local_action block as the model holds it (bb_brc_tick scans the model's open branch with it; re-delivery of a
 * known action only renders its recorded state) */
int bb_brc_take_block(bb_brc *c, const bb_ag_block *b);
/* number of controller requests in flight or due (the UI keeps a slow wake while > 0) */
int bb_brc_pending(const bb_brc *c);
/* seconds until the next due retry (< 0 none) */
double bb_brc_next_wake(const bb_brc *c);

/* the SendMessage.context for the model (bb_agent_set_context_fn): surface + CapabilitySnapshot (engine gate closed)
 * + originating device. Remembers the advertised catalogue digest for the gate. BBF_E_STATE when signed out. */
int bb_brc_context_json(void *ctl, char *out, size_t cap);
/* the catalogue as advertised now (tests / context panel) */
const bb_br_catalogue *bb_brc_catalogue(bb_brc *c);

/* card of an action (BBF_OK) or BBF_E_NOT_FOUND */
int bb_brc_card_get(const bb_brc *c, const char *action_id, bb_brc_card *out);
/* user decisions (exact action shown on the card) */
int bb_brc_confirm(bb_brc *c, bb_agent *m, const char *action_id, bbf_error *err);
int bb_brc_cancel(bb_brc *c, bb_agent *m, const char *action_id, bbf_error *err);

/* counters for tests and evidence */
typedef struct bb_brc_stats {
    unsigned seen, recorded, duplicates, refused_local, acks_sent, acks_accepted, outcomes_sent, outcomes_accepted,
             record_reads, conflicts, recovered, uncertain, navigations;
} bb_brc_stats;
const bb_brc_stats *bb_brc_stats_get(const bb_brc *c);

#ifdef __cplusplus
}
#endif
#endif
