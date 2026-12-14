/* PH03-INT01 INT3: the composition's online services (owner: A-CORE, internal, not installed). One bbf_api client for
 * account/session, the storage sync engine of the OPEN workspace, the scope event stream with its recovery driver,
 * and the verified account-export download. The UI reaches it only through bbf_ui_account_ops (OD-8); the composition
 * functions below without a UI operation are listed in CONTRACT_1_4_ADOPTION.md (OD-10 request).
 *
 * Rules (SPEC §4, §5, §8; REQ-B-A-03):
 *  - offline by default: nothing here touches the network until an explicit user action (sign_in, register, recover,
 *    link, sync_now, export). Startup never signs in. Every client holds its own network grant from
 *    bbf_net_grant_acquire; sign-out and account switch release it (bbf_api_free), aborting every request;
 *  - single-threaded: every function runs on the main thread; bb_online_pump drains bbf_api events and advances the
 *    state machines (the UI calls it through account_ops.state / sync_json; tests call it directly);
 *  - storage is the source of truth: ops are claimed durably (in_flight) before the request, a lost response is
 *    `unknown` and is only ever resolved by /sync/reconcile (bbf_api_reconcile_decide semantics in storage), never
 *    resent and never classified obsolete without evidence; ACKs are exact (rev AND sha256) in storage;
 *  - account separation: a workspace linked to another account is never synced (bbf_sync_account_check);
 *  - Job Center: each sync round and each export is a bbf_jobs job whose state is the engine's real state; cancelling
 *    it cancels the request; an op whose request may have reached the server stays `unknown` (reconciled next round). */
#ifndef BBF_APP_ONLINE_H
#define BBF_APP_ONLINE_H
#include "bbf/bbf_core.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_settings.h"
#include "bbf/bbf_storage.h"

typedef struct bb_online bb_online;

typedef struct bb_online_host {
    void *app;
    bbf_settings *settings;
    bbf_jobs *jobs;
    const char *exports_dir;      /* <data>/exports (verified downloads land here) */
    const char *staging_dir;      /* <data>/temp (.part files) */
    /* the OPEN workspace (NULL: none) and its brand scope */
    bbf_store *(*workspace)(void *app, bbf_scope *scope);
    /* closes the open workspace (UI quiesced first); BBF_E_BUSY when the UI did not quiesce */
    int (*close_workspace)(void *app, bbf_error *err);
} bb_online_host;

bb_online *bb_online_new(const bb_online_host *h);

/* PH04-AB-M1 R4 (IR-L-01/02, composition-internal): the Agent transport over the main client. Request-id routing:
 * bb_online_pump hands events of Agent-submitted requests to the Agent queue (deep copies, owned there and lent to
 * the Agent's poll until its next poll); refused with BBF_E_OFFLINE "not_signed_in" while signed out. */
struct bb_agent_transport;
const struct bb_agent_transport *bb_online_agent_transport(bb_online *o);
int bb_online_device(bb_online *o, char account_id[37], char device_id[37]);   /* 1 signed in */
/* the UI wake for every client (any thread calls fn; it must only post) */
int bb_online_set_wakeup(bb_online *o, void (*fn)(void *u), void *u);
int bb_online_agent_pending(bb_online *o);
/* internal (PH03-INT03 lifetime regression): builds the /workspaces/{id}/link body from an entity list JSON. Takes
 * ownership of ents (scrubbed and freed on every path, after the last use of the parse's raw spans); *body owned. */
int bb_online__link_body(char *ents, const char *tenant_id, char **body, bbf_error *err);
void bb_online_free(bb_online *o);          /* cancels everything, releases every grant */
/* drains the transport and advances every machine; returns the number of events handled */
int bb_online_pump(bb_online *o);
/* pumps until idle (no request outstanding) or timeout; tests and headless callers. 1 when idle */
int bb_online_wait_idle(bb_online *o, int timeout_ms);

/* ---- account (bbf_ui_account_ops) */
int bb_online_state(bb_online *o);           /* bbf_account_state */
char *bb_online_current_json(bb_online *o, bbf_error *err);
int bb_online_sign_in(bb_online *o, const char *email, const char *password, bbf_error *err);
int bb_online_register(bb_online *o, const char *email, const char *password, const char *invite, bbf_error *err);
int bb_online_sign_out(bb_online *o, int keep_local_data, bbf_error *err);
int bb_online_recover(bb_online *o, const char *email, bbf_error *err);
char *bb_online_sync_json(bb_online *o, bbf_error *err);
const char *bb_online_last_error(bb_online *o);    /* problem code / reason of the last failure, "" none */
int bb_online_account(bb_online *o, char account_id[37], char tenant_id[37]);   /* 1 signed in */

/* ---- workspace (composition; explicit user actions) */
/* the workspace is about to close/switch: stops its stream and cancels its sync round (ops stay durable) */
void bb_online_workspace_closing(bb_online *o);
/* BB-SYNC-I01: after a workspace was opened or switched to: when signed in, its capability evidence is re-read now */
void bb_online_workspace_opened(bb_online *o);
/* links the OPEN local workspace to the signed-in account (PUT /workspaces/{id}/link, then bbf_sync_link). Async. */
int bb_online_link(bb_online *o, bbf_error *err);
/* one sync round of the OPEN linked workspace: push every scope, reconcile unknown ops, pull (snapshot on 409
 * snapshot_required), fetch server heads of new conflicts. Async; progress in sync_json and the Job Center. */
int bb_online_sync_now(bb_online *o, bbf_error *err);
/* scope event stream of the open workspace (SSE + bbf_api_recovery): sync.changed -> pull; snapshot recovery on a
 * gap / stream.reset / 409; DEGRADED after the attempts. */
int bb_online_stream_start(bb_online *o, bbf_error *err);
void bb_online_stream_stop(bb_online *o);
/* {"mode","last_seq","resets","snapshots","applied","reason"} */
char *bb_online_stream_json(bb_online *o, bbf_error *err);

/* ---- PH03-INT02 R2 / OD-10 (proposal): verification and one truthful status document for the UI
 * {"server":{"origin","source":"setting"|"build"|"none","configured"},"account":{"state","last_error","request","verify",
 *  "network"},"workspace":{"open","linked","other_account","linking","sync":<sync_json>|null},"live":<stream_json>,
 *  "export":<export_json>} */
int bb_online_verify_email(bb_online *o, const char *token, bbf_error *err);
char *bb_online_status_json(bb_online *o, bbf_error *err);

/* ---- account export (R-7) */
int bb_online_export_start(bb_online *o, bbf_error *err);
/* {"state":"idle"|"requested"|"running"|"downloading"|"verified"|"failed"|"cancelled","job_id","path","sha256","size",
 *  "error"} */
char *bb_online_export_json(bb_online *o, bbf_error *err);
/* composition accessors (src/app/bbf_app.c) */
struct bbf_app;
struct bbf_ui_context;
bb_online *bbf_app__online(struct bbf_app *a);
const struct bbf_ui_context *bbf_app__context(struct bbf_app *a);
bbf_jobs *bbf_app__jobs(struct bbf_app *a);
bbf_settings *bbf_app__settings(struct bbf_app *a);
/* PRV-R01: the startup host the GUI run publishes (tests bind it to a headless shell; installed on first call) */
struct bb_startup_host;
const struct bb_startup_host *bbf_app__startup_host(struct bbf_app *a);
#endif
