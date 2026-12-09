/* Blueberry desktop API client — PH03-CR-001 (additive native contract revision; wire contract blueberry.api 1.0.0).
 *
 * Adopted from contracts/v1/native/bbf_api_client_v1.h (Phase 02.5, BE-021, O-23) with the additive changes listed in
 * docs/development/phase03/contracts/PH03-CR-001.md: the network-grant declarations live in bbf_net.h; appended members
 * (bbf_api_request.sse_stream, bbf_api_response.event_seq/sync_seq/problem_detail), one new event kind
 * (BBF_API_EV_SSE_OPEN), bbf_api_set_grant, the SSE stream tracker, the scope-recovery driver and the reconciliation
 * boundary. Nothing in the accepted Phase 02 ABI changes; bbf_net package APIs keep their behaviour.
 *
 * Design (SPEC.md §8):
 *   - ONE HTTP stack: bbf_api runs on the same single-hop backend as bbf_net (WinHTTP on Windows; on other hosts a
 *     loopback-only fixture backend). No second TLS/HTTP library, no provider SDK.
 *   - Separate policies: the API origin (exact scheme+host+port) is the only origin that ever receives the bearer
 *     token; storage origins receive signed URLs and their TransferTarget headers only, never credentials; package hosts
 *     stay on bbf_net. API responses are never redirected (3xx = BBF_E_FORBIDDEN, problem "invalid_request"); storage
 *     transfers are not redirected either.
 *   - Asynchronous: submit never blocks on the network; completions, SSE events and progress are queued and drained on
 *     the UI thread with bbf_api_poll after the wakeup callback. No callback ever runs UI code on a worker thread.
 *   - Bounded: per-request max_bytes, bounded SSE line/event/queue; a full queue applies backpressure (the SSE reader
 *     stops reading the socket; a request submit returns BBF_E_BUSY), never unbounded memory.
 *   - Tokens: access token in memory only; refresh token in Windows Credential Manager (CRED_TYPE_GENERIC, target
 *     "Blueberry/api/<origin>/<account_id>", CRED_PERSIST_LOCAL_MACHINE; per-user DPAPI) and in memory only on other
 *     hosts. Refresh is single-flight: concurrent 401 token_expired/unauthenticated responses wait for one refresh, then
 *     replay only idempotent requests (GET/HEAD, PUT/DELETE with If-Match, or carrying an Idempotency-Key); others
 *     complete with BBF_E_FORBIDDEN and problem "token_expired" (never re-sent).
 *   - Network permission: every request needs the client's grant (bbf_api_set_grant, from bbf_net_grant_acquire after an
 *     explicit user action). Releasing it, or bbf_net_revoke_all, aborts every request of the client (N-11); shutdown
 *     revokes before any join (N-7).
 * Thread: bbf_api is "any" for submit/cancel/set_grant, "main" for new, poll, free, account and forget_session.
 * Conventions: bbf_contract.h.
 */
#ifndef BBF_API_H
#define BBF_API_H
#include "bbf/bbf_core.h"
#include "bbf/bbf_net.h"
BBF_EXTERN_C_BEGIN

#define BBF_API_CLIENT_ABI 1
#define BBF_API_CONTRACT_VERSION "1.0.0"     /* contracts/v1/openapi/blueberry-api.v1.yaml info.version */
#define BBF_API_CR_REVISION "PH03-CR-001"

typedef enum bbf_api_method { BBF_API_GET = 1, BBF_API_POST = 2, BBF_API_PUT = 3, BBF_API_PATCH = 4, BBF_API_DELETE = 5, BBF_API_HEAD = 6 } bbf_api_method;
typedef enum bbf_api_mode {
    BBF_API_MODE_JSON = 1,        /* bounded JSON request/response in memory */
    BBF_API_MODE_SSE = 2,         /* incremental text/event-stream; events queued per frame */
    BBF_API_MODE_UPLOAD = 3,      /* PUT a local file to a storage origin (signed URL, no credentials) */
    BBF_API_MODE_DOWNLOAD = 4     /* GET from a storage origin into a .part file, hash-verified, no credentials */
} bbf_api_mode;
typedef enum bbf_api_auth {
    BBF_API_AUTH_NONE = 0,        /* public endpoint (login, register, recovery, capabilities) */
    BBF_API_AUTH_BEARER = 1,      /* attach the access token; API origin only */
    BBF_API_AUTH_LOGIN = 2,       /* public; on 200 the client stores the TokenPair and returns the body with tokens removed */
    BBF_API_AUTH_LOGOUT = 3       /* bearer; on any completion tokens are erased locally and authorised streams cancelled */
} bbf_api_auth;

typedef struct bbf_api_config {
    uint32_t abi, size;                   /* abi = BBF_API_CLIENT_ABI */
    const char *api_origin;               /* "https://host[:port]" exact; http:// only to loopback fixtures */
    const char *api_base_path;            /* "/api/v1" */
    const char *const *storage_origins;   /* exact origins from GET /capabilities; may be empty */
    int32_t storage_origin_count;         /* <= 8 */
    const char *device_id;                /* canonical UUID (settings key "api.device_id") */
    const char *user_agent;               /* "Blueberry/<version> (Windows; x64)"; informative (WinHTTP sends its own) */
    uint32_t json_max_bytes;              /* limits http.json_body_max_bytes (0: 1 MiB, ceiling 4 MiB) */
    uint32_t sse_line_max_bytes, sse_event_max_bytes, sse_queue_max_events;   /* 0: 64 KiB, 64 KiB, 1024 */
    uint32_t sse_inactivity_timeout_ms;   /* separate from request total timeout (0: 45 s) */
    uint32_t connect_timeout_ms, request_timeout_ms;   /* 0: 15 s, 30 s */
    int32_t max_in_flight;                /* submit returns BBF_E_BUSY beyond it (0: 8, max 64) */
} bbf_api_config;

typedef struct bbf_api_request {
    uint32_t abi, size;
    int32_t method, mode, auth;           /* bbf_api_method / bbf_api_mode / bbf_api_auth */
    const char *path;                     /* below api_base_path, e.g. "/entities/content_item/<uuid>" (JSON/SSE) */
    const char *query;                    /* already-encoded query without '?', optional */
    const char *transfer_url;             /* UPLOAD/DOWNLOAD only: signed URL whose origin must be a storage origin */
    const char *const *transfer_headers;  /* "Name: value" pairs from TransferTarget.headers (bounded, validated) */
    int32_t transfer_header_count;        /* <= 16; Authorization/Cookie/Host/Content-Length are refused */
    const char *idempotency_key;          /* required for POST/PUT/PATCH/DELETE except AUTH_LOGIN/AUTH_NONE public calls */
    const char *if_match, *if_none_match, *last_event_id;
    const char *body;                     /* JSON body (UTF-8), copied at submit */
    size_t body_len;
    const char *local_path;               /* UPLOAD: source file (bbf_path_check_local, opened no-follow, identity pinned);
                                             DOWNLOAD: destination .part path in a staging directory */
    const char *expected_sha256;          /* UPLOAD/DOWNLOAD: 64 lowercase hex; mismatch -> BBF_E_VERIFY, nothing kept */
    uint64_t expected_size;
    uint64_t max_bytes;                   /* required response/transfer bound */
    uint32_t timeout_ms;                  /* total for JSON/UPLOAD/DOWNLOAD; 0 = config default; ignored for SSE */
    /* ---- PH03-CR-001 appended */
    const char *sse_stream;               /* SSE: expected Envelope.stream ("scope:<ws>[:<brand>]" or "run:<id>"); required */
} bbf_api_request;

typedef struct bbf_api_response {
    uint32_t abi, size;
    int32_t status;                       /* bbf_status mapped from policy/errors.v1.json "native" */
    int32_t http_status;                  /* 0 when no response */
    char problem_code[48];                /* Problem.code or "" */
    int32_t retryable;                    /* Problem.retryable */
    int64_t retry_after_s;                /* -1 when absent */
    char etag[64];                        /* "\"rev-<n>\"" or "" */
    char trace_id[33];
    int32_t outcome_unknown;              /* 1: the request may have reached the server (timeout after send, connection
                                             reset after body): caller reconciles, never blindly resubmits */
    const char *body;                     /* borrowed until the next bbf_api_poll; NUL-terminated */
    size_t body_len;
    uint64_t transferred;
    char sha256[65];                      /* UPLOAD/DOWNLOAD: computed hash of the bytes sent/received */
    /* ---- PH03-CR-001 appended */
    int64_t event_seq;                    /* Blueberry-Event-Seq (SSE watermark), -1 absent */
    int64_t sync_seq;                     /* Blueberry-Sync-Seq, -1 absent (never an event seq) */
    char stop_reason[24];                 /* SSE end: "closed" "gap" "malformed" "reset" "unsupported" "invalid_utf8"
                                             "oversized" "inactivity" "cancelled" "revoked" "signed_out" or "" */
} bbf_api_response;

typedef enum bbf_api_event_kind {
    BBF_API_EV_DONE = 1,                  /* request finished (success, error, cancel); response valid */
    BBF_API_EV_PROGRESS = 2,              /* transfer progress */
    BBF_API_EV_SSE = 3,                   /* one complete, validated SSE frame of a KNOWN type (id/seq, event, data) */
    BBF_API_EV_SSE_GAP = 4,               /* duplicate dropped silently; a gap/malformed/unsupported frame stops the
                                             stream and emits this (type = reason, seq = last applied); DONE follows */
    BBF_API_EV_AUTH_CHANGED = 5,          /* signed in, refreshed, signed out or session revoked */
    BBF_API_EV_SSE_OPEN = 6               /* PH03-CR-001: stream accepted (200); seq = Blueberry-Event-Seq watermark W
                                             (or the Last-Event-ID resumed from), response.http_status set */
} bbf_api_event_kind;

typedef struct bbf_api_event {
    uint32_t abi, size;
    uint64_t request_id;
    int32_t kind;                         /* bbf_api_event_kind */
    int64_t seq;                          /* SSE id (gap-free per stream) */
    char type[40];                        /* SSE event type (events.v1.json EventType) / gap reason */
    const char *data;                     /* SSE data JSON (the whole Envelope), borrowed until next poll */
    size_t data_len;
    uint64_t done, total;                 /* PROGRESS */
    bbf_api_response response;            /* DONE (and SSE_OPEN: http_status, event_seq, sync_seq) */
} bbf_api_event;

typedef struct bbf_api bbf_api;

BBF_API int bbf_api_new(const bbf_api_config *cfg, bbf_api **out, bbf_error *err);
/* cancels every request, releases this client's network grant, then joins its workers; main thread */
BBF_API void bbf_api_free(bbf_api *api);
/* PH03-CR-001: hands the client a grant from bbf_net_grant_acquire (explicit user action). The client owns it from
 * here: it is released by bbf_api_free or by the next set_grant (0 = release, and abort every request). thread any */
BBF_API int bbf_api_set_grant(bbf_api *api, uint64_t grant);
/* thread any; returns immediately. BBF_E_FORBIDDEN: no network grant, origin/scheme/credential policy;
 * BBF_E_BUSY: max_in_flight reached (backpressure); BBF_E_ARG: missing bound/idempotency key/stream. */
BBF_API int bbf_api_submit(bbf_api *api, const bbf_api_request *rq, uint64_t *out_request_id, bbf_error *err);
/* thread any; never blocks; a DONE event with BBF_CANCELLED follows. Cancelling an SSE stream is not cancelling a run. */
BBF_API int bbf_api_cancel(bbf_api *api, uint64_t request_id);
/* main thread; drains up to cap queued events; pointers inside stay valid until the next poll. Returns the count. */
BBF_API int bbf_api_poll(bbf_api *api, bbf_api_event *out, int cap);
/* fn runs on a worker thread and must only post a message to the UI loop (e.g. PostMessageW) */
BBF_API int bbf_api_set_wakeup(bbf_api *api, void (*fn)(void *user), void *user);
/* 1 signed in (account id copied), 0 not; never touches the network */
BBF_API int bbf_api_account(bbf_api *api, char out_account_id[37]);
/* local sign-out without network: erase tokens, cancel authorised requests and streams; linked workspace data stays */
BBF_API int bbf_api_forget_session(bbf_api *api);

/* ---- PH03-CR-001: SSE stream tracker (SPEC §5.3-5.5; pure, no I/O, thread: owner). The transport runs one per SSE
 * request; it is public so the recovery driver, storage and tests apply exactly the same rules.
 * Frames are fed whole (after the byte-level parser); the result says what to do with the frame. */
typedef enum bbf_api_frame_result {
    BBF_API_FRAME_APPLY = 1,              /* known type, seq = last+1: apply; last advanced */
    BBF_API_FRAME_DUPLICATE = 2,          /* seq <= last: dropped silently */
    BBF_API_FRAME_IGNORED = 3,            /* unknown type, structurally valid, must_understand false: last advanced */
    BBF_API_FRAME_RESET = 4,              /* stream.reset: apply it, last advanced, then recover WITHOUT Last-Event-ID */
    BBF_API_FRAME_GAP = 5,                /* seq > last+1: stop, recover */
    BBF_API_FRAME_MALFORMED = 6,          /* invalid JSON/envelope, id != seq, event != type, other stream: stop, recover */
    BBF_API_FRAME_UNSUPPORTED = 7         /* unknown type with must_understand: last advanced, nothing applied, degrade */
} bbf_api_frame_result;
typedef struct bbf_api_frame_info { int64_t seq; char type[40]; int must_understand; } bbf_api_frame_info;
/* id: the SSE "id" field as received (NULL when absent); event: the "event" field ("message" when absent).
 * stream: expected stream identity; *last: in/out. info optional. */
BBF_API int bbf_api_sse_frame(const char *stream, int64_t *last, const char *id, const char *event, const char *data,
                              size_t data_len, bbf_api_frame_info *info);
/* 1 when type is an EventType of events.v1.json 1.0.0 */
BBF_API int bbf_api_event_type_known(const char *type);

/* ---- PH03-CR-001: scope-stream recovery driver (SPEC §5.3; refmodel.RecoveringScopeClient). Pure state machine,
 * thread: owner (the UI thread that polls bbf_api). The caller performs the actions it returns. */
typedef enum bbf_api_recovery_action {
    BBF_API_RECOVER_NONE = 0,
    BBF_API_RECOVER_SUBSCRIBE_FRESH = 1,  /* subscribe WITHOUT Last-Event-ID (after backoff_ms), expect SSE_OPEN W */
    BBF_API_RECOVER_SUBSCRIBE_REPLAY = 2, /* subscribe with Last-Event-ID = last */
    BBF_API_RECOVER_SNAPSHOT = 3,         /* pull /sync/changes until has_more=false (or entities after snapshot_required)
                                             and GET /jobs for the scope, then call snapshot_done */
    BBF_API_RECOVER_APPLY = 4,            /* apply this frame now (idempotent against the snapshot) */
    BBF_API_RECOVER_BUFFERED = 5,         /* held until snapshot_done */
    BBF_API_RECOVER_DEGRADED = 6          /* stop streaming; snapshot polling until a user action or new session */
} bbf_api_recovery_action;
typedef enum bbf_api_recovery_state {
    BBF_API_RMODE_DISCONNECTED = 0, BBF_API_RMODE_RECOVERING = 1, BBF_API_RMODE_LIVE = 2, BBF_API_RMODE_DEGRADED = 3
} bbf_api_recovery_state;
typedef struct bbf_api_recovery bbf_api_recovery;
typedef struct bbf_api_recovery_config {
    uint32_t abi, size;                   /* abi 1 */
    const char *stream;                   /* "scope:<ws>[:<brand>]" */
    int32_t buffer_max_events;            /* sse.recovery_buffer_max_events (0: 1024) */
    int32_t attempts_max;                 /* sse.recovery_attempts_max (0: 5) */
    uint32_t reconnect_initial_ms, reconnect_max_ms;   /* 0: 1000, 60000 */
} bbf_api_recovery_config;
BBF_API int bbf_api_recovery_new(const bbf_api_recovery_config *cfg, bbf_api_recovery **out);
BBF_API void bbf_api_recovery_free(bbf_api_recovery *r);
/* next connect: SUBSCRIBE_REPLAY when a position is known and the stream is merely disconnected, else a fresh
 * recovery (SUBSCRIBE_FRESH, counted against attempts_max) or DEGRADED. *backoff_ms: wait before subscribing. */
BBF_API int bbf_api_recovery_connect(bbf_api_recovery *r, uint32_t *backoff_ms);
/* SSE_OPEN for a fresh subscription: watermark W. Returns SNAPSHOT. For a replay subscription returns NONE (live). */
BBF_API int bbf_api_recovery_opened(bbf_api_recovery *r, int64_t watermark);
/* one SSE frame (event data = Envelope). APPLY, BUFFERED, NONE (duplicate/ignored), SUBSCRIBE_FRESH (gap, malformed,
 * reset or buffer overflow: close the stream and resubscribe after *backoff_ms) or DEGRADED (must_understand or
 * attempts exhausted). */
BBF_API int bbf_api_recovery_frame(bbf_api_recovery *r, const char *id, const char *event, const char *data, size_t len,
                                   uint32_t *backoff_ms);
/* the snapshot reflects every event <= W: last = W. Then call next_buffered until it returns NONE; each returned
 * APPLY frame (borrowed until the next call) is applied in order; a frame that fails (gap...) returns SUBSCRIBE_FRESH. */
BBF_API int bbf_api_recovery_snapshot_done(bbf_api_recovery *r);
BBF_API int bbf_api_recovery_next_buffered(bbf_api_recovery *r, const char **data, size_t *len, uint32_t *backoff_ms);
/* transport ended: 409 snapshot_required -> fresh recovery; other disconnect -> replay from last */
BBF_API int bbf_api_recovery_closed(bbf_api_recovery *r, int snapshot_required, uint32_t *backoff_ms);
BBF_API int bbf_api_recovery_mode(const bbf_api_recovery *r);
BBF_API int64_t bbf_api_recovery_last(const bbf_api_recovery *r);   /* -1 before the first snapshot */
/* explicit user action / new session: leaves DEGRADED, attempts reset */
BBF_API int bbf_api_recovery_restart(bbf_api_recovery *r);

/* ---- PH03-CR-001: revision-aware reconciliation boundary (SPEC §4.6, sync.v1.json ReconcileResult). Pure: decides the
 * outbox transition for one `unknown` op from the server's answer. Storage (C) performs the transition. */
typedef struct bbf_api_reconcile_query {
    uint32_t abi, size;                   /* abi 1 */
    const char *idempotency_key, *op_id, *entity, *entity_id;
    int64_t entity_rev;
    int32_t is_delete;                    /* op == "delete" */
    const char *sha256;                   /* NULL exactly for a delete */
} bbf_api_reconcile_query;
typedef enum bbf_api_reconcile_outcome {
    BBF_API_RECONCILE_SUCCEEDED = 1,      /* unknown -> succeeded with the exact ACK (acked_rev/acked_sha256 verified) */
    BBF_API_RECONCILE_PENDING = 2,        /* not_applied: unknown -> pending, same idempotency key */
    BBF_API_RECONCILE_STAY_UNKNOWN = 3,   /* in_progress: ask again later */
    BBF_API_RECONCILE_CONFLICT = 4,       /* superseded / indeterminate / unprocessable: unknown -> conflict, never resent */
    BBF_API_RECONCILE_CONFLICT_SAME_EFFECT = 5   /* superseded with same_effect: conflict the client may auto-resolve */
} bbf_api_reconcile_outcome;
typedef struct bbf_api_reconcile_decision {
    uint32_t abi, size;
    int32_t outcome;                      /* bbf_api_reconcile_outcome */
    int64_t acked_rev;                    /* SUCCEEDED */
    char acked_sha256[65];                /* SUCCEEDED, "" for a delete */
    int64_t head_rev;                     /* server_head.rev or -1 */
    char head_sha256[65];
    int32_t head_deleted;
    char reason[48];                      /* state as read ("applied", "superseded", ... or "unprocessable") */
} bbf_api_reconcile_decision;
/* result_json: ONE ReconcileResult object. Never guesses: anything it cannot verify exactly is CONFLICT. */
BBF_API int bbf_api_reconcile_decide(const bbf_api_reconcile_query *q, const char *result_json, size_t len,
                                     bbf_api_reconcile_decision *out);

BBF_EXTERN_C_END
#endif
