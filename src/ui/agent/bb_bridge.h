/* Agent Capability Bridge, desktop side (owner: PH04-AB-M1 on behalf of L-AGENT-UI / A-CORE; portable C99, no UI
 * toolkit). Architecture: docs/development/phase04/agent-bridge/ (EXECUTION_PROTOCOL §2-§12, PRODUCT_GUIDANCE).
 *
 *  - capability catalogue: the live state of every operation the desktop could execute for the Agent, from the router
 *    (route availability), bbf_caps states and policy (engine activation gate: CLOSED until the shared CR-002/N-12
 *    interop and trust mechanisms are accepted, so no engine op is ever reported ready). Emits the Agent 1.1.0
 *    candidate CapabilitySnapshot (digest = SHA-256 of JCS({catalogue_version, policy_version, ops})).
 *  - local actions: parse a `local_action` request, recompute its digest from the complete identity, gate it against
 *    the local context (account, device, scope, catalogue digest, policy, expiry, op, route availability), keep the
 *    durable ledger in the EXISTING workspace store (workspace_setting rows through a small storage vtable; no new
 *    database, no migration), reconcile interrupted actions on start (never re-execute), and build the ack/outcome
 *    bodies. Exactly-once *effect* is not claimed: dispatch is at-most-once per ledger row and uncertain effects
 *    stay effect_unknown until reconciliation proves otherwise (Amendment B).
 *  - guidance: deterministic EN/FA help index search (Persian normalisation), explanations of unavailable states.
 *
 * Thread: the caller's (UI main thread in the product). No I/O except through the vtables and the help file reader. */
#ifndef BB_BRIDGE_H
#define BB_BRIDGE_H
#include "bbf/bbf_core.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BB_BR_POLICY_VERSION "m1.1"
#define BB_BR_CATALOGUE_VERSION "core-1.0.0"
#define BB_BR_MAX_OPS 16

/* ---------------------------------------------------------------- capability catalogue */
typedef struct bb_br_op_decl {
    const char *op;            /* "ui.navigate" */
    int op_version;
    const char *cap_id;        /* required bbf capability ("" none: core op) */
    int engine;                /* 1: needs the engine activation gate (CR-002/N-12) */
} bb_br_op_decl;

typedef struct bb_br_catalogue_in {
    void *user;
    int navigation_ready;                                   /* router present and bound */
    int (*cap_state)(void *user, const char *cap_id);       /* bbf_cap_state, < 0 unknown (NULL: unknown) */
    int engine_gate_open;                                   /* 0 in M1: CR-002/N-12 not accepted */
} bb_br_catalogue_in;

typedef struct bb_br_op_state { char op[72]; int op_version; char state[20]; char reason[48]; } bb_br_op_state;
typedef struct bb_br_catalogue {
    int nops;
    bb_br_op_state ops[BB_BR_MAX_OPS];
    char digest[65];
} bb_br_catalogue;

int bb_br_op_decl_count(void);
const bb_br_op_decl *bb_br_op_decl_get(int i);
/* computes states + digest; BBF_OK */
int bb_br_catalogue_build(const bb_br_catalogue_in *in, bb_br_catalogue *out);
/* the CapabilitySnapshot JSON (Agent 1.1.0 candidate) into out; BBF_OK or BBF_E_RANGE */
int bb_br_catalogue_json(const bb_br_catalogue *c, char *out, size_t cap);
const bb_br_op_state *bb_br_catalogue_find(const bb_br_catalogue *c, const char *op);

/* SendMessage.context JSON (content/planning null + surface + capabilities + device) */
int bb_br_send_context_json(const char *route_id, const bb_br_catalogue *c, const char *device_id, char *out, size_t cap);

/* ---------------------------------------------------------------- local actions */
typedef struct bb_br_request {
    char action_id[37], run_id[37], conversation_id[37], workspace_id[37], brand_id[37], account_id[37], device_id[37];
    char op[72];
    int op_version;
    char confirmation[16], expires_at[40], catalogue_digest[65], policy_version[64], digest[65];
    int64_t expires_unix_ms;
    /* ui.navigate args */
    char route_id[16], param_id[37], param_panel[40], focus_anchor[64];
    int64_t param_rev;
    char *json;                /* the request JSON as received (owned) */
} bb_br_request;

/* parses the LocalActionRequest JSON and recomputes the digest from its complete identity; BBF_E_FORMAT (malformed),
 * BBF_E_VERIFY (digest mismatch: tampered or a different canonicalisation). */
int bb_br_request_parse(const char *json, size_t n, bb_br_request *out, bbf_error *err);
void bb_br_request_free(bb_br_request *r);

typedef struct bb_br_local_ctx {
    char account_id[37], device_id[37], workspace_id[37], brand_id[37];
    const bb_br_catalogue *catalogue;   /* the catalogue whose digest the desktop advertised (may differ from now) */
    const char *advertised_digest;      /* digest sent with the input message; "" unknown -> refused catalogue_unverified;
                                         * NULL: not checked (fixtures / unit tests only; the controller always passes it) */
    int64_t now_unix_ms;
    void *user;
    /* 1 AVAILABLE in this build; 2 AVAILABLE but its route needs a parameter (bb_router_route_needs_param), which M1
     * navigation cannot pass (PH04-AB-INT02 IP-4); 0 not available */
    int (*route_available)(void *user, const char *route_id);
} bb_br_local_ctx;

/* gate: "" when allowed, else a refusal reason code (account_mismatch, device_mismatch, scope_changed, expired,
 * policy_changed, catalogue_changed, op_unknown, op_not_ready, route_not_available, invalid_args) */
const char *bb_br_gate(const bb_br_request *r, const bb_br_local_ctx *c);

/* durable ledger (workspace store). Keys: "agent.la/<action_id>" (record JSON), "agent.la.index" (ids). */
typedef enum bb_br_lstate {
    BB_BRL_NONE = 0, BB_BRL_RECEIVED, BB_BRL_PENDING, BB_BRL_DISPATCHING, BB_BRL_SUCCEEDED, BB_BRL_FAILED,
    BB_BRL_CANCELLED, BB_BRL_REFUSED, BB_BRL_TIMED_OUT, BB_BRL_EFFECT_UNKNOWN
} bb_br_lstate;
typedef struct bb_br_store {
    void *user;
    char *(*get)(void *user, const char *key);                 /* owned (free with free), NULL when unset */
    int (*set)(void *user, const char *key, const char *value);  /* BBF_OK */
    int (*begin)(void *user);
    int (*commit)(void *user);
    int (*rollback)(void *user);
} bb_br_store;
typedef struct bb_br_record {
    char action_id[37], account_id[37], digest[65], op[72], error[48], route_id[16];
    char workspace_id[37], brand_id[37], device_id[37];
    bb_br_lstate state;
    int attempt, ack_reported, reported;   /* reported: terminal outcome accepted by the server */
    int64_t updated_ms;
    int64_t base_rev;                      /* revision the effect was bound to (0: none) */
    int64_t committed_rev;                 /* revision written by the effect in the ledger's own transaction (0: none) */
} bb_br_record;

const char *bb_br_lstate_name(bb_br_lstate s);
int bb_br_lstate_terminal(bb_br_lstate s);
/* The durable ledger lives in the workspace store's workspace_setting table (key "agent.la/<action_id>", PRIMARY KEY
 * => one row per action; synchronous WAL commit). Every ledger mutation runs inside one store transaction (nested as a
 * savepoint when the caller already holds one), so an effect's revision commit and its ledger transition are one
 * atomic unit (Amendment B: B3+B4). Review: docs/development/phase04/agent-bridge/M1_IMPLEMENTATION.md §R1. */
/* bounded index (QA-M1-F08): only a terminal AND reported row leaves it when full; unresolved rows are never evicted, a
 * full ledger refuses new actions (ledger_full). EXECUTION_PROTOCOL §12.7. */
#define BB_BR_LEDGER_MAX 64
/* B0: records a received request once. Returns BBF_OK with *existing = 1 when the action is already known (re-delivery:
 * render its state, never re-gate or re-dispatch). */
int bb_br_ledger_receive(const bb_br_store *s, const bb_br_request *r, int *existing, bbf_error *err);
/* PH04-AB-INT01 (QA-M1-D01): fail closed on an unreadable row. A row that exists but cannot be read (corrupt JSON, unknown
 * state) is never treated as absent (receive refuses with BBF_E_FORMAT and writes nothing) nor as evictable from the
 * bounded index; only BBF_E_NOT_FOUND means absent. */
/* A re-delivery carrying another account's identity for an id this ledger holds is refused as BBF_E_NOT_FOUND (no
 * disclosure); a full ledger whose rows are all unreported or non-terminal refuses new actions with BBF_E_BUSY (a
 * pending or uncertain record is never evicted). */
int bb_br_ledger_get(const bb_br_store *s, const char *action_id, bb_br_record *out);
/* state transition; refuses to leave a terminal state (BBF_E_STATE) */
int bb_br_ledger_set(const bb_br_store *s, const char *action_id, bb_br_lstate st, const char *error, bbf_error *err);
int bb_br_ledger_mark(const bb_br_store *s, const char *action_id, int ack_reported, int reported);
/* ids in the index (most recent last); returns count */
int bb_br_ledger_ids(const bb_br_store *s, char ids[][37], int cap);
/* start-up reconciliation: every DISPATCHING record is decided by probe (1 committed, 0 not committed, -1 unknown);
 * NULL probe: unknown. Never re-executes. Returns the number of records changed. */
int bb_br_ledger_reconcile(const bb_br_store *s, int (*probe)(void *user, const bb_br_record *r), void *user);

/* ---------------------------------------------------------------- user decisions and execution (B0..B5)
 * Boundaries (crash points "bridge.B0".."bridge.B5" for interruption tests). EXECUTION_PROTOCOL §12.2 numbers them
 * differently (its B1 = ledger `dispatching`); the mapping is EXECUTION_PROTOCOL §12.7 (QA-M1-F10):
 *   B0 request durably received (ledger RECEIVED)          -> re-delivery renders it; never re-gated
 *   B1 temporary output written (effect->prepare)           -> discarded on recovery (nothing committed)
 *   B2 final output verified (effect->finalize)             -> discarded on recovery (nothing committed)
 *   B3 revision commit (effect->commit, inside the ledger transaction)
 *   B4 ledger terminal state committed in the SAME transaction as B3 (atomic revision/effect accounting)
 *   B5 outcome reported and accepted by the server (ledger reported=1)
 * Recovery never re-executes: a DISPATCHING row is decided by the probe (committed / not committed / unknown). */
typedef struct bb_br_effect {
    void *user;
    int (*prepare)(void *user, const bb_br_request *r, volatile int *cancel, bbf_error *err);  /* B1 (NULL: none) */
    int (*finalize)(void *user, const bb_br_request *r, bbf_error *err);                       /* B2 (NULL: none) */
    /* B3: the effect itself, called inside the ledger's open store transaction; *new_rev = committed revision (0 none) */
    int (*commit)(void *user, const bb_br_request *r, int64_t *new_rev, bbf_error *err);
    void (*discard)(void *user, const bb_br_request *r);                                       /* uncommitted output */
} bb_br_effect;
/* user confirmation: RECEIVED -> PENDING after the gate passes now (else REFUSED with the gate's reason) */
int bb_br_confirm(const bb_br_store *s, const bb_br_request *r, const bb_br_local_ctx *c, bbf_error *err);
/* user/server cancellation before B3: RECEIVED/PENDING -> CANCELLED; a DISPATCHING action is only signalled through
 * its cancel flag (the executor decides before B3); terminal: BBF_E_STATE */
int bb_br_cancel(const bb_br_store *s, const char *action_id, bbf_error *err);
/* runs a PENDING action through B1..B4 (the gate is re-checked first: expiry or a context change refuses it). Result
 * state in *final. Never runs an action twice: anything but PENDING is BBF_E_STATE. cancel may be NULL. */
int bb_br_execute(const bb_br_store *s, const bb_br_request *r, const bb_br_local_ctx *c, const bb_br_effect *fx,
                  volatile int *cancel, bb_br_lstate *final, bbf_error *err);
/* outcome body for a terminal or effect_unknown record (B5 input); BBF_E_STATE when there is nothing to report */
int bb_br_record_outcome_body(const bb_br_record *rec, char *out, size_t cap);

/* adapter: the ledger store over an open workspace store handle (bbf_ws_setting_*, bbf_tx_*). The handle must outlive
 * the adapter and belongs to the calling thread (storage rule). */
struct bbf_store;
void bb_br_store_workspace(bb_br_store *out, struct bbf_store *ws);

/* request bodies (Agent 1.1.0 candidate): LocalActionAck / LocalActionOutcome */
int bb_br_ack_body(const bb_br_request *r, char *out, size_t cap);
/* state: "succeeded" "failed" "cancelled" "timed_out" "refused" "effect_unknown"; summary_json "{...}" (already
 * restricted to the op's allowed keys by the caller) */
int bb_br_outcome_body(const char *digest, const char *device_id, int attempt, const char *state,
                       const char *summary_json, const char *error_code, char *out, size_t cap);

/* ---------------------------------------------------------------- guidance */
typedef struct bb_guide bb_guide;
typedef struct bb_guide_hit { char help_id[64]; char kind[16]; int score; } bb_guide_hit;
/* loads the versioned help index (assets/help/core.v1.json); NULL + err on failure */
bb_guide *bb_guide_load_file(const char *path, bbf_error *err);
bb_guide *bb_guide_load_mem(const char *json, size_t n, bbf_error *err);
/* the index embedded in the product at build time (src/ui/tools/bb_help_embed.py); NULL + err on failure */
bb_guide *bb_guide_load_embedded(bbf_error *err);
void bb_guide_free(bb_guide *g);
const char *bb_guide_version(const bb_guide *g);
int bb_guide_count(const bb_guide *g);
/* deterministic ranked search over both locales (Persian normalisation); returns hits written */
int bb_guide_search(const bb_guide *g, const char *query, bb_guide_hit *out, int cap);
/* field of a record in a locale ("en"/"fa"): "title", "summary", "body"; "" when absent */
const char *bb_guide_text(const bb_guide *g, const char *help_id, const char *field, const char *locale);
/* the record describing a route ("screen" kind), "" none */
const char *bb_guide_screen(const bb_guide *g, const char *route_id);
/* troubleshoot record id for a reason code (route state / capability state / refusal), "" none */
const char *bb_guide_reason(const bb_guide *g, const char *reason_code);
/* route ids referenced by a record (count; ids copied) */
int bb_guide_routes(const bb_guide *g, const char *help_id, char out[][16], int cap);

/* Persian/Latin normalisation used by search (exposed for tests): out is NUL-terminated */
void bb_guide_normalize(const char *in, char *out, size_t cap);

#ifdef __cplusplus
}
#endif
#endif
