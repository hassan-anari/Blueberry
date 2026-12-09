/* Local-first synchronisation boundary: transactional outbox, idempotency keys, operation states, reconciliation.
 * See OFFLINE_SYNC_CONTRACT.md. The remote side in this prototype is a deterministic fixture server (its own SQLite
 * file) reached through a transport with injectable faults; no production sync server, no live provider. */
#ifndef BBF_SYNC_H
#define BBF_SYNC_H
#include "bbf_project.h"
#ifdef __cplusplus
extern "C" {
#endif

/* operation states (pending_operation.state) */
#define BBF_OP_PENDING        "pending"         /* never sent, or proven not applied: safe to send */
#define BBF_OP_IN_FLIGHT      "in_flight"       /* request sent, no answer yet (becomes unknown after a crash) */
#define BBF_OP_SUCCEEDED      "succeeded"
#define BBF_OP_RETRY          "retry_wait"      /* transient failure BEFORE any effect (connect refused, 503 w/o effect) */
#define BBF_OP_FAILED         "failed"          /* permanent rejection (400/403/422): needs the user */
#define BBF_OP_UNKNOWN        "unknown"         /* effect may have happened: reconcile, never blind retry */
#define BBF_OP_CONFLICT       "conflict"        /* remote revision diverged: explicit resolution required */
#define BBF_OP_BLOCKED        "blocked"         /* approval stale/missing, or offline-only capability */

/* Low-level enqueue. Called on its own it is its own (autocommit) statement; when the caller already holds a
 * transaction (bbf_ws_tx_begin) it joins it. Local mutations that must be synchronised use the atomic helpers below,
 * which commit the local change and its outbox record in ONE SQLite transaction (all or nothing, crash-safe). */
int bbf_outbox_enqueue(bbf_ws *ws, const bbf_scope *sc, const char *entity, const char *entity_id, int64_t entity_rev,
                       const char *kind, const char *approval_id, const char *payload_json, char out_op[37], bbf_error *err);
char *bbf_outbox_list_json(bbf_ws *ws, const bbf_scope *sc);

/* Atomic local change + outbox record (transactional outbox). The content update (optimistic concurrency on
 * base_rev) and the pending_operation row for the resulting revision are written inside one BEGIN IMMEDIATE ...
 * COMMIT. Any failure (stale revision, duplicate idempotency key, I/O) rolls back both. A process killed before
 * COMMIT leaves neither; after COMMIT, both. Crash points: "sync.atomic.after_change", "sync.atomic.after_enqueue". */
int bbf_content_update_synced(bbf_ws *ws, const bbf_scope *sc, const char *content_id, int64_t base_rev, const char *title,
                              const char *status, const char *op_kind, const char *payload_json, int64_t *new_rev,
                              char out_op[37], bbf_error *err);
int bbf_content_delete_synced(bbf_ws *ws, const bbf_scope *sc, const char *content_id, int64_t base_rev, char out_op[37], bbf_error *err);

/* ---------------------------------------------------------------- fixture server + transport */
typedef struct bbf_fixture_server bbf_fixture_server;
bbf_fixture_server *bbf_fixture_open(const char *db_path, bbf_error *err);
void bbf_fixture_close(bbf_fixture_server *s);
/* fault for the NEXT delivery only */
typedef enum bbf_fault {
    BBF_FAULT_NONE = 0,
    BBF_FAULT_DROP_REQUEST,         /* connection fails before the server sees it: no effect */
    BBF_FAULT_DROP_RESPONSE,        /* server applies the effect, response lost: client sees a timeout */
    BBF_FAULT_DUPLICATE,            /* the request is delivered twice (network retry / proxy) */
    BBF_FAULT_SERVER_503            /* server refuses before applying */
} bbf_fault;
void bbf_fixture_set_fault(bbf_fixture_server *s, bbf_fault f);
/* remote state access for tests */
int bbf_fixture_effect_count(bbf_fixture_server *s, const char *idempotency_key);
int bbf_fixture_effects_total(bbf_fixture_server *s);
int64_t bbf_fixture_remote_rev(bbf_fixture_server *s, const char *entity_id);
/* simulate another device changing the entity on the server */
int bbf_fixture_remote_edit(bbf_fixture_server *s, const char *brand_id, const char *entity_id, int64_t new_rev, const char *title);

/* process the outbox once: sends every pending/retry op, classifies results. Never sends unknown/conflict/blocked
 * ops. offline=1: nothing is sent and cloud-dependent kinds stay pending (status reported). Returns ops attempted. */
typedef struct bbf_sync_stats { int sent, succeeded, retry, failed, unknown, conflict, blocked, deduplicated, offline_skipped; } bbf_sync_stats;
int bbf_sync_run(bbf_ws *ws, const bbf_scope *sc, bbf_fixture_server *srv, int offline, bbf_sync_stats *st, bbf_error *err);
/* reconcile unknown ops by asking the server for the idempotency key: applied -> succeeded, absent -> pending */
int bbf_sync_reconcile(bbf_ws *ws, const bbf_scope *sc, bbf_fixture_server *srv, int *resolved, bbf_error *err);

#ifdef __cplusplus
}
#endif
#endif
