/* Native Agent chat model (owner: L-AGENT-UI, Phase 04 PH04-L01). Portable C99, no UI toolkit, no I/O of its own.
 *
 * What this is: the client side of the accepted Agent contract (contracts/v1 1.0.0: agent.v1.json, events.v1.json,
 * SPEC §5.3/§5.4/§6/§7) as the native shell consumes it:
 *   - typed model: conversations, messages, the eight block kinds, runs, proposals, artifacts, capabilities, Problems;
 *   - the run stream procedure: GET run snapshot -> GET branch messages -> subscribe run:<id> with Last-Event-ID =
 *     run.last_event_seq -> apply frames; UTF-8 byte offsets checked before every delta; gaps, malformed frames,
 *     invalid offsets, block hash mismatches and stream.reset recover through a NEW snapshot (never by reusing a
 *     cursor the reset advanced past); duplicate frames dropped; an `unknown` run is never retried automatically;
 *   - RFC 8785 (JCS) canonical JSON and the proposal digest SHA-256(JCS({scope, tool, ops, expires_at})), so the
 *     approval the user gives is bound to exactly the content shown;
 *   - attachment consent bound to the exact local file SHA-256 (SPEC §7), and download verification (size + SHA-256)
 *     before a result is presented.
 *
 * Transport: requests are bbf_api_request values (include/bbf/bbf_api.h, PH03-CR-001) submitted through a
 * bb_agent_transport. The product binding IS bbf_api (one HTTP stack, the accepted network grant model): no second
 * transport exists here. Until the Phase 03 desktop composition hands the UI an authorised client (INTERFACE
 * REQUIREMENTS IR-L-01), no transport is bound and the Agent surfaces show an honest "not connected" state. Tests and
 * the owner-review preview bind a LABELLED fixture transport (tests/ui/agent/) that speaks the same HTTP/SSE contract.
 *
 * Threading: UI (main) thread only. Memory: bounded (BB_AG_* limits); every string copied into the model. */
#ifndef BB_AGENT_H
#define BB_AGENT_H
#include "bbf/bbf_core.h"
#include "bbf/bbf_api.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BB_AG_ID 37
#define BB_AG_SHA 65
#define BB_AG_MAX_CONVS 200
#define BB_AG_MAX_MSGS 400            /* messages kept for the open branch (oldest dropped first; history re-paged) */
#define BB_AG_MAX_BLOCKS 200          /* agent.v1.json Message.blocks maxItems */
#define BB_AG_MD_MAX 131072           /* agent.v1.json markdown payload maxLength (bytes bound) */
#define BB_AG_TEXT_MAX 32768          /* SendMessage.text maxLength */
#define BB_AG_MAX_ATTACH 20
#define BB_AG_MAX_OPS 50

/* ---------------------------------------------------------------- UTF-8 */
/* 1 when s[0..n) is well-formed UTF-8 (no overlong forms, no surrogates, <= U+10FFFF) */
int bb_ag_utf8_valid(const char *s, size_t n);
/* 1 when byte offset off of s (length n) is on a code point boundary (0 and n are boundaries) */
int bb_ag_utf8_boundary(const char *s, size_t n, size_t off);

/* ---------------------------------------------------------------- JCS (RFC 8785) and digests */
/* canonical JSON of the UTF-8 JSON text in[0..n). Returns a malloc'd NUL-terminated string (caller frees) or NULL
 * (invalid JSON, a number JCS cannot represent exactly, out of memory). *out_len optional. */
char *bb_ag_jcs(const char *in, size_t n, size_t *out_len);
/* SHA-256 hex of JCS(in). 0 on success. */
int bb_ag_jcs_sha256(const char *in, size_t n, char out[BB_AG_SHA]);
/* Agent action / proposal number domain (PH04-AB-M1-R01 R3, QA-M1-F04): JSON integers are admitted only within the
 * IEEE-754 safe range |v| <= 2^53-1 (9007199254740991), the range where RFC 8785 (double) and the server's canonical
 * form (exact integer) agree. A value outside it is refused, never canonicalised: returns -2. Numbers with a fraction or
 * exponent keep RFC 8785 semantics on both sides. -1: invalid JSON / not canonicalisable. 0 ok. */
int bb_ag_jcs_sha256_agent(const char *in, size_t n, char out[BB_AG_SHA]);
/* 1 when the raw JSON number token is an integer literal outside the safe range */
int bb_ag_num_unsafe_int(const char *raw, size_t n);
/* proposal digest: SHA-256 of JCS({scope, tool, ops, expires_at}) taken from a Proposal JSON object, in the Agent number
 * domain above (-2: an unsafe integer; the proposal cannot be approved). 0 ok. */
int bb_ag_proposal_digest(const char *proposal_json, size_t n, char out[BB_AG_SHA]);

/* ---------------------------------------------------------------- typed model */
typedef enum bb_ag_kind {
    BB_AGK_MARKDOWN = 0, BB_AGK_IMAGE_REF, BB_AGK_FILE_REF, BB_AGK_CITATION, BB_AGK_TOOL_STATUS, BB_AGK_ARTIFACT_REF,
    BB_AGK_PROPOSAL_REF, BB_AGK_ERROR,
    BB_AGK_LOCAL_ACTION,       /* Agent 1.1.0 candidate (C2): a request for the desktop bridge (PH04-AB-M1) */
    BB_AGK_UNKNOWN, BB_AGK_COUNT
} bb_ag_kind;
typedef enum bb_ag_bstate { BB_AGB_PENDING = 0, BB_AGB_STREAMING, BB_AGB_COMPLETE, BB_AGB_PARTIAL, BB_AGB_ERROR } bb_ag_bstate;
typedef enum bb_ag_role { BB_AGR_USER = 0, BB_AGR_ASSISTANT, BB_AGR_NOTICE, BB_AGR_UNKNOWN } bb_ag_role;
typedef enum bb_ag_mstatus {
    BB_AGM_PENDING = 0, BB_AGM_STREAMING, BB_AGM_COMPLETED, BB_AGM_PARTIAL, BB_AGM_FAILED, BB_AGM_CANCELLED, BB_AGM_UNKNOWN
} bb_ag_mstatus;
typedef enum bb_ag_rstate {
    BB_AGRUN_NONE = 0, BB_AGRUN_QUEUED, BB_AGRUN_RUNNING, BB_AGRUN_WAITING_APPROVAL, BB_AGRUN_CANCEL_REQUESTED,
    BB_AGRUN_COMPLETED, BB_AGRUN_FAILED, BB_AGRUN_CANCELLED, BB_AGRUN_UNKNOWN, BB_AGRUN_UNRECOGNISED
} bb_ag_rstate;
typedef enum bb_ag_pstate {
    BB_AGP_PENDING = 0, BB_AGP_APPROVED, BB_AGP_REJECTED, BB_AGP_EXPIRED, BB_AGP_APPLIED, BB_AGP_STALE, BB_AGP_FAILED,
    BB_AGP_UNRECOGNISED
} bb_ag_pstate;

typedef struct bb_ag_problem {
    char code[48], title[160], detail[400], trace_id[40];
    int status, retryable;
    int64_t retry_after_s;     /* -1 absent */
} bb_ag_problem;

typedef struct bb_ag_ref { char kind[24], id[BB_AG_ID], sha256[BB_AG_SHA]; int64_t rev; } bb_ag_ref;

typedef struct bb_ag_block {
    char id[BB_AG_ID];
    int ordinal;
    bb_ag_kind kind;
    char kind_name[32];        /* as received (an unknown kind keeps its name) */
    bb_ag_bstate state;
    int64_t revision;
    int required;
    int schema_ok;             /* payload matched the kind's schema subset this reader needs */
    char *fallback;            /* fallback_text (owned, may be "") */
    /* markdown */
    char *text;                /* owned; text_len bytes (UTF-8, NUL-terminated) */
    size_t text_len, text_cap;
    char direction[8];         /* "ltr" "rtl" "auto" or "" */
    char sha256[BB_AG_SHA];    /* block.completed hash when known */
    /* refs (image_ref, file_ref, artifact_ref) */
    bb_ag_ref ref;
    char alt[300], mime[96], display_name[260], fstatus[16], artifact_kind[32], summary[300];
    int width, height;
    int64_t size;
    char file_sha256[BB_AG_SHA];
    /* citation */
    char source_id[BB_AG_ID], title[300], url[2050], excerpt[600], retrieved_at[40], provenance[32];
    /* tool_status */
    char tool_call_id[BB_AG_ID], tool[72], tool_name_en[160], tool_name_fa[160], tool_status[16];
    /* proposal_ref */
    char proposal_id[BB_AG_ID], digest[BB_AG_SHA];
    bb_ag_pstate pstate;
    /* error */
    bb_ag_problem problem;
    /* local_action (C2): the LocalActionRequest exactly as received (owned; the bridge re-parses it and recomputes its
     * digest before anything else: bb_br_request_parse), and its display name */
    char *la_request;
    size_t la_request_len;
    char la_name_en[160], la_name_fa[160], la_action_id[BB_AG_ID], la_op[72];
} bb_ag_block;

typedef struct bb_ag_message {
    char id[BB_AG_ID], conversation_id[BB_AG_ID], branch_id[BB_AG_ID], parent_id[BB_AG_ID], client_id[BB_AG_ID],
         run_id[BB_AG_ID], created_at[40];
    bb_ag_role role;
    bb_ag_mstatus status;
    int64_t revision;
    bb_ag_block *blocks;
    int nblocks, cap_blocks;
    int nattach;
    char attach[BB_AG_MAX_ATTACH][BB_AG_ID];
    int local_pending;         /* 1: sent from this device, not yet acknowledged by the server; 2 (C-01/C-04): not sent,
                                * its text retained (did not fit back into its draft); 3 (C-05): a send or edit whose
                                * outcome is not confirmed (the scope changed while it was in flight). 2 and 3 are shown
                                * only in their origin scope + conversation (or new chat) until copied, dismissed or
                                * reconciled (bb_agent_unsent_*). */
} bb_ag_message;

typedef struct bb_ag_conv {
    char id[BB_AG_ID], workspace_id[BB_AG_ID], brand_id[BB_AG_ID], title[300], active_branch[BB_AG_ID],
         updated_at[40], content_id[BB_AG_ID];
    int64_t revision;
    int archived, deleted;
} bb_ag_conv;

typedef struct bb_ag_run {
    char id[BB_AG_ID], conversation_id[BB_AG_ID], branch_id[BB_AG_ID], input_id[BB_AG_ID], output_id[BB_AG_ID],
         attempt_of[BB_AG_ID], updated_at[40];
    bb_ag_rstate state;
    int partial;
    int64_t last_event_seq;
    int has_error;
    bb_ag_problem error;
    int usage_known;           /* usage present and measured */
    int64_t in_tokens, out_tokens;   /* -1 unknown */
} bb_ag_run;

typedef struct bb_ag_op { char op[12], target_kind[24], target_id[BB_AG_ID], base_sha[BB_AG_SHA], sha256[BB_AG_SHA]; int64_t base_rev; char *data_json; } bb_ag_op;
typedef struct bb_ag_proposal {
    char id[BB_AG_ID], run_id[BB_AG_ID], tool[72], summary[300], digest[BB_AG_SHA], local_digest[BB_AG_SHA],
         expires_at[40], decided_at[40], workspace_id[BB_AG_ID], brand_id[BB_AG_ID];
    bb_ag_pstate state;
    int digest_ok;             /* local JCS digest == server digest */
    int nops;
    bb_ag_op ops[BB_AG_MAX_OPS];
} bb_ag_proposal;

typedef struct bb_ag_caps {
    int known;
    char state[20];            /* enabled | disabled | not_implemented | blocked */
    int nmodes; char modes[3][16];
    unsigned block_kinds;      /* bit per bb_ag_kind */
    int nmimes; char mimes[32][96];
    int nquota;
    struct { char name[32], resets_at[40]; int64_t limit, used, reserved; } quota[8];
} bb_ag_caps;

/* parse helpers (0 ok, < 0 not the expected shape). The model copies everything it keeps. */
int bb_ag_parse_problem(const char *json, size_t n, bb_ag_problem *out);
int bb_ag_parse_run(const char *json, size_t n, bb_ag_run *out);
int bb_ag_parse_conv(const char *json, size_t n, bb_ag_conv *out);
int bb_ag_parse_message(const char *json, size_t n, bb_ag_message *out);   /* out zeroed first; free with _message_free */
int bb_ag_parse_block(const char *json, size_t n, bb_ag_block *out);       /* out zeroed first; free with _block_free */
int bb_ag_parse_proposal(const char *json, size_t n, bb_ag_proposal *out); /* computes local_digest / digest_ok */
int bb_ag_parse_caps(const char *json, size_t n, bb_ag_caps *out);
void bb_ag_proposal_free(bb_ag_proposal *p);
void bb_ag_block_free(bb_ag_block *b);
void bb_ag_message_free(bb_ag_message *m);
int bb_ag_block_copy(bb_ag_block *dst, const bb_ag_block *src);   /* deep copy; dst must be free/zeroed */
const char *bb_ag_kind_name(bb_ag_kind k);
bb_ag_kind bb_ag_kind_of(const char *name);
const char *bb_ag_rstate_name(bb_ag_rstate s);
int bb_ag_rstate_terminal(bb_ag_rstate s);       /* completed, failed, cancelled, unknown */
/* the block as the renderer must treat it: 0 render natively; 1 fallback text (unknown/invalid optional); 2 unavailable
 * (unknown/invalid REQUIRED block: never silently dropped) */
int bb_ag_block_disposition(const bb_ag_block *b);
/* markdown text append (bounded by BB_AG_MD_MAX); 0 ok */
int bb_ag_block_append(bb_ag_block *b, const char *s, size_t n);

/* ---------------------------------------------------------------- transport (bbf_api shape) */
typedef struct bb_agent_transport {
    void *ctx;
    const char *fixture;       /* non-NULL: LABELLED test/preview fixture (the UI shows a badge); NULL: product */
    int (*submit)(void *ctx, const bbf_api_request *rq, uint64_t *out_id, bbf_error *err);
    int (*cancel)(void *ctx, uint64_t id);
    int (*poll)(void *ctx, bbf_api_event *out, int cap);
} bb_agent_transport;

/* ---------------------------------------------------------------- run stream (SPEC §5.3 run streams, §5.4) */
typedef enum bb_ag_stream_phase {
    BB_AGS_IDLE = 0,           /* no run attached */
    BB_AGS_SNAPSHOT_RUN,       /* GET /agent/runs/{id} in flight */
    BB_AGS_SNAPSHOT_MSGS,      /* GET branch messages in flight (output message content at >= run.last_event_seq) */
    BB_AGS_WAIT,               /* backoff before (re)subscribing or re-snapshotting */
    BB_AGS_SUBSCRIBING,        /* events request submitted, not opened yet */
    BB_AGS_LIVE,               /* stream open, frames applied */
    BB_AGS_TERMINAL,           /* the run reached a terminal state (snapshot authoritative); no stream */
    BB_AGS_DEGRADED            /* recovery exhausted or must_understand: snapshot polling, user action restarts */
} bb_ag_stream_phase;

typedef struct bb_ag_stream_stats {
    unsigned applied, duplicates_dropped, overlap_skipped, gaps, malformed, resets, offset_mismatch, hash_mismatch,
             snapshots, subscribes, replays, snapshot_required, unknown_ignored;
} bb_ag_stream_stats;

/* ---------------------------------------------------------------- session (one per signed-in scope) */
typedef enum bb_ag_avail {
    BB_AGA_NOT_CONNECTED = 0,  /* no transport bound (product until IR-L-01) */
    BB_AGA_NO_SCOPE,           /* no online workspace + brand open */
    BB_AGA_LOADING,            /* capabilities in flight */
    BB_AGA_READY,              /* capabilities enabled */
    BB_AGA_DISABLED,           /* capabilities state disabled */
    BB_AGA_NOT_IMPLEMENTED,    /* capabilities state not_implemented */
    BB_AGA_BLOCKED,            /* capabilities state blocked / kill switch */
    BB_AGA_OFFLINE,            /* transport failure (no network grant, unreachable) */
    BB_AGA_ERROR               /* a Problem we cannot classify further */
} bb_ag_avail;

/* the outcome the UI shows for the latest request/run in this conversation (OV-07 family) */
typedef enum bb_ag_notice {
    BB_AGN_NONE = 0, BB_AGN_CAPABILITY_UNAVAILABLE, BB_AGN_BLOCKED, BB_AGN_QUOTA_EXCEEDED, BB_AGN_RATE_LIMITED,
    BB_AGN_UNKNOWN_OUTCOME, BB_AGN_OFFLINE, BB_AGN_ACTIVE_RUN, BB_AGN_CONFLICT, BB_AGN_PROVIDER_ERROR, BB_AGN_FAILED,
    BB_AGN_NOT_FOUND, BB_AGN_CONSENT_REQUIRED, BB_AGN_INVALID,
    BB_AGN_RECOVERY_UNAVAILABLE   /* PH04-AG-DRAFT-PERSIST-I02: not sent because it could not be made durable first */
} bb_ag_notice;

/* R03: a draft belongs to its account (bb_agent_set_account; "" = no signed-in account), workspace, brand and
 * conversation ("" = new chat). It is visible, writable and sendable only under that same identity. */
typedef struct bb_ag_draft { char conv_id[BB_AG_ID], ws[BB_AG_ID], brand[BB_AG_ID], acc[BB_AG_ID]; char text[BB_AG_TEXT_MAX + 1]; } bb_ag_draft;

#define BB_AG_DRAFTS 16
#define BB_AG_PENDING_RQ 32

typedef struct bb_agent bb_agent;

typedef struct bb_ag_send_opts {
    const char *parent_id;     /* NULL: append to the active branch head */
    const char *mode;          /* "auto" (default) | "answer_only" | "plan" — only modes the capabilities list */
    int nattach;
    const char (*attach)[BB_AG_ID];   /* READY object ids of purpose 'attachment' in this scope (after consent) */
} bb_ag_send_opts;

bb_agent *bb_agent_new(void);
void bb_agent_free(bb_agent *a);
/* binds (or unbinds with NULL) the transport; drops in-flight requests of the old one */
void bb_agent_set_transport(bb_agent *a, const bb_agent_transport *t);
const bb_agent_transport *bb_agent_transport_get(const bb_agent *a);
/* sets the active scope (workspace + brand server ids; "" = none). A different scope drops the conversation list,
 * the selection and every stream (scope isolation); drafts are kept per (scope, conversation) and never shown in
 * another scope. */
void bb_agent_set_scope(bb_agent *a, const char *workspace_id, const char *brand_id);
/* drive: drain transport events and advance timers; now = monotonic seconds. Returns 1 when the model changed. */
int bb_agent_tick(bb_agent *a, double now);
/* number of requests in flight (the UI keeps polling while > 0) */
int bb_agent_inflight(const bb_agent *a);
/* seconds until the next timed action (backoff, Retry-After expiry, degraded poll), or < 0 none */
double bb_agent_next_wake(const bb_agent *a, double now);

/* state */
bb_ag_avail bb_agent_avail(const bb_agent *a);
const bb_ag_caps *bb_agent_caps(const bb_agent *a);
int bb_agent_conv_count(const bb_agent *a);
const bb_ag_conv *bb_agent_conv(const bb_agent *a, int i);
int bb_agent_conv_loading(const bb_agent *a);
int bb_agent_selected(const bb_agent *a);                 /* index in the list, -1 none (new chat) */
const char *bb_agent_selected_id(const bb_agent *a);      /* "" none */
int bb_agent_msg_count(const bb_agent *a);
const bb_ag_message *bb_agent_msg(const bb_agent *a, int i);
int bb_agent_msgs_loading(const bb_agent *a);
const bb_ag_run *bb_agent_run(const bb_agent *a);         /* the run of the open branch (state NONE when none) */
bb_ag_stream_phase bb_agent_stream_phase(const bb_agent *a);
const bb_ag_stream_stats *bb_agent_stream_stats(const bb_agent *a);
bb_ag_notice bb_agent_notice(const bb_agent *a, const bb_ag_problem **p);
double bb_agent_retry_at(const bb_agent *a);              /* monotonic time Retry-After expires (0 none) */
int bb_agent_busy(const bb_agent *a);                     /* a send/edit/regenerate is in flight or a run is active */
const char *bb_agent_search(const bb_agent *a);
int bb_agent_show_archived(const bb_agent *a);
/* siblings of the branch point of message i (edit/regenerate created them): count and the index of the shown one */
int bb_agent_versions(const bb_agent *a, int i, int *shown);
/* PH04-L02 (QA-L-01): branch id of version k (0-based, as bb_agent_versions counts them: the branches this device
 * learned for the open conversation, IR-L-04), NULL when out of range. Switching uses bb_agent_switch_branch (the
 * contract's PATCH active_branch_id); no server-side branch history is implied. */
const char *bb_agent_version_branch(const bb_agent *a, int k);

/* actions (each returns BBF_OK when submitted, BBF_E_STATE when not allowed now, BBF_E_UNSUPPORTED when the
 * contract or the capabilities do not offer it) */
int bb_agent_refresh(bb_agent *a);                                   /* capabilities + conversation list */
int bb_agent_set_search(bb_agent *a, const char *q);                 /* listConversations q */
int bb_agent_set_show_archived(bb_agent *a, int archived);
int bb_agent_select(bb_agent *a, const char *conv_id);               /* NULL / "": new chat */
int bb_agent_new_chat(bb_agent *a);
int bb_agent_send(bb_agent *a, const char *text, const bb_ag_send_opts *o);   /* creates the conversation first when new */
int bb_agent_edit(bb_agent *a, const char *message_id, const char *text);      /* new branch; history kept */
int bb_agent_regenerate(bb_agent *a, const char *assistant_message_id);       /* new assistant sibling */
int bb_agent_retry(bb_agent *a);              /* only for a failed/cancelled run, never for `unknown` (CP-K7) */
int bb_agent_cancel(bb_agent *a);             /* durable cancel request (stopping != stopped) */
int bb_agent_rename(bb_agent *a, const char *conv_id, const char *title);
int bb_agent_archive(bb_agent *a, const char *conv_id, int archived);
int bb_agent_delete(bb_agent *a, const char *conv_id);   /* after OV-09 confirmation; tombstone, cancels active runs */
int bb_agent_switch_branch(bb_agent *a, const char *branch_id);
int bb_agent_reconnect(bb_agent *a);          /* user action: leave DEGRADED / OFFLINE and run the procedure again */
/* runs that must not be retried automatically: 1 for `unknown` (and after an outcome_unknown send) */
int bb_agent_retry_allowed(const bb_agent *a);

/* drafts (per scope + conversation; "" conversation = the new-chat draft of the scope) */
char *bb_agent_draft(bb_agent *a);            /* writable buffer of the visible draft (BB_AG_TEXT_MAX + 1) */
/* PH04-AB-INT01-R02 C-04/C-05: retained unsent text. A refused send whose text does not fit back into its draft (2),
 * and a send or edit still in flight when the scope or sign-in changed (3), are kept by the model with their origin:
 * account, workspace, brand and conversation ("" = the new chat they were sent from). They are shown only there,
 * survive transcript reloads, navigation and scope switches, and leave only when the user copies or dismisses them
 * (resolve) or, for 3, when the server's messages show the same client id (reconciled). In memory for the process
 * lifetime only: never written to disk, never re-sent by the model. */
/* The signed-in account ("" none). R03: a change first settles the old account's work in flight under that account,
 * drops its requests (their late answers are ignored), parks its scope-less draft, and then shows only the new
 * account's drafts, retained records and create identities. Returning to an account restores its in-memory drafts. */
void bb_agent_set_account(bb_agent *a, const char *account_id);
/* R03: text the shell held for the current view (a message waiting for consent, an unsaved edit) goes back to the
 * current view's draft ahead of what is there, or is retained as not sent when both do not fit. Never truncated. */
void bb_agent_draft_restore(bb_agent *a, const char *text);
int bb_agent_unsent_count(const bb_agent *a);                     /* every retained record, in every scope */
int bb_agent_unsent_resolve(bb_agent *a, const char *client_id);  /* copied or dismissed: forgets it (BBF_E_ARG if unknown) */

/* proposals (OV-04) */
int bb_agent_proposal_open(bb_agent *a, const char *proposal_id, const char *expected_digest);
const bb_ag_proposal *bb_agent_proposal(const bb_agent *a);   /* NULL while loading or none */
int bb_agent_proposal_loading(const bb_agent *a);
/* decision quoting the exact digest of the proposal as shown; refused when the local digest does not match */
int bb_agent_proposal_decide(bb_agent *a, int approve);
const bb_ag_problem *bb_agent_proposal_problem(const bb_agent *a);  /* last decision Problem or NULL */
void bb_agent_proposal_close(bb_agent *a);

/* artifacts / downloads (createArtifactDownloadIntent -> storage DOWNLOAD -> verify -> publish) */
typedef enum bb_ag_dl_state {
    BB_AGD_NONE = 0, BB_AGD_INTENT, BB_AGD_TRANSFER, BB_AGD_VERIFYING, BB_AGD_DONE, BB_AGD_FAILED, BB_AGD_MISMATCH,
    BB_AGD_CANCELLED, BB_AGD_EXPIRED
} bb_ag_dl_state;
typedef struct bb_ag_download {
    bb_ag_dl_state state;
    char artifact_id[BB_AG_ID], name[260], staging[1024], dest[1024], expect_sha[BB_AG_SHA], got_sha[BB_AG_SHA];
    int64_t revision;
    uint64_t expect_size, got_size, done, total;
    bb_ag_problem problem;
} bb_ag_download;
/* staging_dir: a local private directory; dest: the user's chosen file (asked before replace by the UI). expected_*
 * come from the block (file_ref) or the Artifact.file metadata the UI showed. */
int bb_agent_download(bb_agent *a, const char *artifact_id, int64_t revision, const char *display_name,
                      uint64_t expected_size, const char *expected_sha256, const char *staging_dir, const char *dest);
const bb_ag_download *bb_agent_download_state(const bb_agent *a);
int bb_agent_download_cancel(bb_agent *a);   /* running: cancelled (staging removed); finished: forgotten (NONE) */
/* verifies size + SHA-256 of a staged file and publishes it atomically to dest (never opened or executed). Also used
 * on its own by tests. Returns BBF_OK, BBF_E_VERIFY (mismatch: staged file removed, dest untouched) or an I/O error. */
int bb_ag_verify_publish(const char *staged, const char *dest, uint64_t expected_size, const char *expected_sha256,
                         char got_sha[BB_AG_SHA], uint64_t *got_size, bbf_error *err);

/* ---------------------------------------------------------------- attachments and consent (OV-06, SPEC §7) */
typedef enum bb_ag_att_class { BB_AGA_SENDABLE = 0, BB_AGA_REFERENCE_ONLY, BB_AGA_UNSUPPORTED, BB_AGA_UNREADABLE } bb_ag_att_class;
typedef struct bb_ag_attachment {
    char path[1024], name[260], mime[96], sha256[BB_AG_SHA];
    uint64_t size;
    bb_ag_att_class cls;
    int consented;             /* consent given for exactly this sha256 */
    char consent_sha[BB_AG_SHA];
    char object_id[BB_AG_ID];  /* after upload */
    int state;                 /* 0 local, 1 intent, 2 uploading, 3 verifying, 4 ready, 5 failed, 6 rejected */
} bb_ag_attachment;
/* classifies a local file (stat + SHA-256 + MIME by extension against the capabilities). PDF, audio and video are
 * reference-only in Phase 04: never uploaded. */
int bb_ag_attachment_probe(const char *path, const bb_ag_caps *caps, bb_ag_attachment *out, bbf_error *err);
int bb_agent_attach_count(const bb_agent *a);
const bb_ag_attachment *bb_agent_attach(const bb_agent *a, int i);
int bb_agent_attach_add(bb_agent *a, const char *path, bbf_error *err);   /* adds to the composer (not consented) */
int bb_agent_attach_remove(bb_agent *a, int i);
/* records the user's explicit OV-06 consent for every listed sendable attachment (bound to each current SHA-256) */
int bb_agent_attach_consent(bb_agent *a);
/* 1 when every sendable attachment has consent for its current content (a changed file needs new consent) */
int bb_agent_attach_ready(const bb_agent *a);

/* ---------------------------------------------------------------- run vs job (QA-K-O11) */
/* The Agent run outcome shown in the conversation comes from the run snapshot only. A Job Center row may say
 * `cancelled` while the run is `completed` (a cancel landing between run completion and the job's success commit).
 * Returns a short code for the label the Job Center uses for an agent.run job given both states:
 *   "run_completed_job_cancelled" when they disagree that way, otherwise the run state name. */
const char *bb_ag_run_job_label(bb_ag_rstate run, const char *job_state);

/* ---------------------------------------------------------------- owner hooks (PH04-AB-M1 R5) */
/* SendMessage.context provider: fn writes the context JSON object (surface, CapabilitySnapshot, device) and returns
 * BBF_OK, or anything else to send no context. Called on the main thread when a message is sent. */
void bb_agent_set_context_fn(bb_agent *a, int (*fn)(void *user, char *out, size_t cap), void *user);
/* A request of another main-thread client (the bridge controller's ack / outcome / record reads) over the SAME
 * transport: the model drains the transport, so ids it does not know would be dropped. The callback runs from
 * bb_agent_tick with the response lent for the call; with rs == NULL when the request was dropped because the transport
 * went away (sign-out, account switch, shutdown): its outcome is unknown to the client. Survives scope changes. */
typedef void (*bb_agent_raw_cb)(void *user, uint64_t tag, const bbf_api_response *rs);
int bb_agent_raw(bb_agent *a, int method, const char *path, const char *body, const char *idempotency_key,
                 bb_agent_raw_cb cb, void *user, uint64_t tag);

/* Owner lifetime of raw requests (PH04-AB-M1-R01, QA-M1-F02). Safe in either teardown order:
 *  - bb_agent_raw_owner: registers `user` (the client passed as bb_agent_raw's user). When the model is freed, every raw
 *    request of `user` ends first (callback with rs == NULL) and then gone(user, a) is called once, so the client drops
 *    its pointer to the model. At most BB_AG_RAW_OWNERS owners; registering again only updates `gone`.
 *  - bb_agent_raw_release: the client stops observing everything it gave the model: its raw requests lose their callback
 *    (they are NOT cancelled at the transport or the server: stopping local observation is not cancelling a remote
 *    effect; the model keeps each request and drains and frees its response as before), the context provider is
 *    cleared when its user is `user`, and the owner registration is removed. notify = 1 delivers rs == NULL to each
 *    request's callback now (outcome unknown: a transport / model switch); notify = 0 delivers nothing (the client is
 *    being destroyed and must never be called again). Returns the number of requests released. Main thread only;
 *    after it returns no callback of this model references `user`. */
#define BB_AG_RAW_OWNERS 4
typedef void (*bb_agent_owner_gone_fn)(void *user, bb_agent *a);
void bb_agent_raw_owner(bb_agent *a, void *user, bb_agent_owner_gone_fn gone);
int bb_agent_raw_release(bb_agent *a, void *user, int notify);

/* ---------------------------------------------------------------- PH04-AG-DRAFT-PERSIST (durable local recovery) */
/* One account's recoverable state (drafts, scope-less draft, Not-sent / Not-confirmed records with their exact origin,
 * uncertain-create identities, and the current account's work in flight as it would settle now) as JSON
 * blueberry.agent.recovery.v1. No credential, token or secret is part of it. The model does no I/O: the owner stores it
 * device-locally (bb_agent_recovery.h). Returns a malloc'd string (caller frees) or NULL (out of memory). */
char *bb_agent_recovery_export(bb_agent *a, const char *account_id, size_t *out_len);
typedef struct bb_ag_recovery_stats { int drafts, records, create_keys, kept, rejected; } bb_ag_recovery_stats;
/* Restores into the CURRENT account only: BBF_E_FORBIDDEN when account_id is not the current account or the state names
 * another account; BBF_E_FORMAT when it is not a v1 state (nothing restored). An invalid entry is skipped (rejected);
 * an identity this process already holds keeps its in-memory value (kept). Drafts obey the BB_AG_DRAFTS policy. Nothing
 * is sent: records are shown only in their origin and reconciled by client id; a create identity is reused only by the
 * user's next send in that workspace + brand. */
int bb_agent_recovery_import(bb_agent *a, const char *account_id, const char *json, size_t n, bb_ag_recovery_stats *st);
/* durability hook: fn(user, urgent) after durable state changed; urgent = 1 before a send, edit or conversation create is
 * submitted (write-ahead) and when a retained record changes: the owner writes synchronously and returns BBF_OK only
 * when the state is now on the device. I02 B-2: a write-ahead that returns anything else stops that submission: nothing
 * is POSTed, the send's text goes back to its draft (the edit's stays in the editor), the call returns
 * BBF_E_UNAVAILABLE and the notice is BB_AGN_RECOVERY_UNAVAILABLE. Drafts typed into the buffer of bb_agent_draft()
 * change without a call: the owner compares exports (bb_agent_recovery_gen helps). */
void bb_agent_set_durable_fn(bb_agent *a, int (*fn)(void *user, int urgent), void *user);
unsigned bb_agent_recovery_gen(const bb_agent *a);
const char *bb_agent_account(const bb_agent *a);   /* the current account ("" none) */

/* test hooks (never called by the product) */
void bb_agent_test_inject_frame(bb_agent *a, const bbf_api_event *ev);

#ifdef __cplusplus
}
#endif
#endif
