/* Blueberry desktop API client — PROPOSED additive interface for the Phase 03 CR (contract blueberry.api 1.0.0).
 *
 * Status: contract fixture only. Not part of include/bbf (the accepted Phase 02 ABI, contract 1.3.0, is unchanged) and
 * not implemented. Phase 03 moves these declarations into include/bbf/bbf_api.h through a scoped CR with independent
 * review (O-23) and implements them on the existing WinHTTP backend (src/platform/bbf_net_winhttp.c). Compiles against
 * the real Phase 02 headers in CI (tools/contracts/native_abi_test.c).
 *
 * Design (SPEC.md §8):
 *   - ONE HTTP stack: bbf_api is a second logical client over the same WinHTTP session code as bbf_net (package
 *     downloads keep bbf_net_get/bbf_net_download and their catalogue policy untouched). No second TLS/HTTP library.
 *   - Separate policies: the API origin (exact https scheme+host+port) is the only origin that ever receives the bearer
 *     token; storage origins (advertised by GET /capabilities) receive signed URLs only and never credentials; package
 *     hosts stay on bbf_net. API responses are never redirected (3xx = BBF_E_FORBIDDEN, problem "invalid_request").
 *   - Asynchronous: submit never blocks on the network; completions, SSE events and progress are queued and drained on
 *     the UI thread with bbf_api_poll after the wakeup callback. No callback ever runs UI code on a worker thread.
 *   - Bounded: per-request max_bytes, bounded SSE line/event/queue (limits.v1.json); a full queue applies backpressure
 *     (the SSE reader stops reading the socket; a request submit returns BBF_E_BUSY), never unbounded memory.
 *   - Tokens: access token in memory only; refresh token in Windows Credential Manager (CRED_TYPE_GENERIC, target
 *     "Blueberry/api/<origin>/<account_id>", CRED_PERSIST_LOCAL_MACHINE, never ENTERPRISE/roaming; per-user DPAPI
 *     protection). Refresh is single-flight: concurrent 401 token_expired responses wait for one refresh, then
 *     replay only requests that are idempotent (GET/HEAD/PUT/DELETE with If-Match, or carrying an Idempotency-Key).
 *   - Network permission: every request requires an active network grant (see bbf_net_grant_* below, resolving N-11);
 *     shutdown revokes grants before joining workers (N-7).
 * Thread: bbf_api is "any" for submit/cancel, "main" for poll and free. Conventions: bbf_contract.h.
 */
#ifndef BBF_API_CLIENT_V1_H
#define BBF_API_CLIENT_V1_H
#include "bbf/bbf_core.h"
BBF_EXTERN_C_BEGIN

#define BBF_API_CLIENT_ABI 1
#define BBF_API_CONTRACT_VERSION "1.0.0"     /* contracts/v1/openapi/blueberry-api.v1.yaml info.version */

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
    const char *api_origin;               /* "https://host[:port]" exact; http:// only to loopback fixtures in tests */
    const char *api_base_path;            /* "/api/v1" */
    const char *const *storage_origins;   /* exact origins from GET /capabilities; may be empty */
    int32_t storage_origin_count;
    const char *device_id;                /* canonical UUID (settings key "api.device_id") */
    const char *user_agent;               /* "Blueberry/<version> (Windows; x64)" */
    uint32_t json_max_bytes;              /* limits http.json_body_max_bytes */
    uint32_t sse_line_max_bytes, sse_event_max_bytes, sse_queue_max_events;
    uint32_t sse_inactivity_timeout_ms;   /* separate from request total timeout */
    uint32_t connect_timeout_ms, request_timeout_ms;
    int32_t max_in_flight;                /* submit returns BBF_E_BUSY beyond it */
} bbf_api_config;

typedef struct bbf_api_request {
    uint32_t abi, size;
    int32_t method, mode, auth;           /* bbf_api_method / bbf_api_mode / bbf_api_auth */
    const char *path;                     /* below api_base_path, e.g. "/entities/content_item/<uuid>" (JSON/SSE) */
    const char *query;                    /* already-encoded query without '?', optional */
    const char *transfer_url;             /* UPLOAD/DOWNLOAD only: signed URL whose origin must be a storage origin */
    const char *const *transfer_headers;  /* "Name: value" pairs from TransferTarget.headers (bounded, validated) */
    int32_t transfer_header_count;
    const char *idempotency_key;          /* required for POST/PUT/PATCH/DELETE except AUTH_* public calls */
    const char *if_match, *if_none_match, *last_event_id;
    const char *body;                     /* JSON body (UTF-8), copied at submit */
    size_t body_len;
    const char *local_path;               /* UPLOAD: source file (bbf_path_check_local, opened no-follow, identity pinned);
                                             DOWNLOAD: destination .part path in a staging directory */
    const char *expected_sha256;          /* UPLOAD/DOWNLOAD: 64 lowercase hex; mismatch -> BBF_E_VERIFY, nothing kept */
    uint64_t expected_size;
    uint64_t max_bytes;                   /* required response/transfer bound */
    uint32_t timeout_ms;                  /* total for JSON/UPLOAD/DOWNLOAD; 0 = config default; ignored for SSE */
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
} bbf_api_response;

typedef enum bbf_api_event_kind {
    BBF_API_EV_DONE = 1,                  /* request finished (success, error, cancel); response valid */
    BBF_API_EV_PROGRESS = 2,              /* transfer progress */
    BBF_API_EV_SSE = 3,                   /* one complete, validated SSE frame (id/seq, event, data) */
    BBF_API_EV_SSE_GAP = 4,               /* duplicate dropped silently; a gap/malformed frame stops the stream and emits this */
    BBF_API_EV_AUTH_CHANGED = 5           /* signed in, refreshed, signed out or session revoked */
} bbf_api_event_kind;

typedef struct bbf_api_event {
    uint32_t abi, size;
    uint64_t request_id;
    int32_t kind;                         /* bbf_api_event_kind */
    int64_t seq;                          /* SSE id (gap-free per stream) */
    char type[40];                        /* SSE event type (events.v1.json EventType) */
    const char *data;                     /* SSE data JSON, borrowed until next poll */
    size_t data_len;
    uint64_t done, total;                 /* PROGRESS */
    bbf_api_response response;            /* DONE */
} bbf_api_event;

typedef struct bbf_api bbf_api;

BBF_API int bbf_api_new(const bbf_api_config *cfg, bbf_api **out, bbf_error *err);
/* cancels every request, revokes this client's network grant, then joins its workers; main thread */
BBF_API void bbf_api_free(bbf_api *api);
/* thread any; returns immediately. BBF_E_FORBIDDEN: no network grant, origin/scheme/credential policy;
 * BBF_E_BUSY: max_in_flight reached (backpressure); BBF_E_ARG: missing bound/idempotency key. */
BBF_API int bbf_api_submit(bbf_api *api, const bbf_api_request *rq, uint64_t *out_request_id, bbf_error *err);
/* thread any; never blocks; a DONE event with BBF_CANCELLED follows. Cancelling an SSE stream is not cancelling a run. */
BBF_API int bbf_api_cancel(bbf_api *api, uint64_t request_id);
/* main thread; drains up to cap queued events; pointers inside stay valid until the next poll */
BBF_API int bbf_api_poll(bbf_api *api, bbf_api_event *out, int cap);
/* fn runs on a worker thread and must only post a message to the UI loop (e.g. PostMessageW) */
BBF_API int bbf_api_set_wakeup(bbf_api *api, void (*fn)(void *user), void *user);
/* 1 signed in (account id copied), 0 not; never touches the network */
BBF_API int bbf_api_account(bbf_api *api, char out_account_id[37]);
/* local sign-out without network: erase tokens, cancel authorised requests and streams; linked workspace data stays */
BBF_API int bbf_api_forget_session(bbf_api *api);

/* ---- network grants (proposed additive change to bbf_net.h; resolves N-11 and orders N-7) ----
 * Reference-counted grants replace the process-wide flag for new callers: the network is authorised while at least one
 * grant is held. bbf_net_authorize(1/0) stays for compatibility and maps to one implicit legacy grant. Shutdown calls
 * bbf_net_revoke_all() BEFORE joining any worker pool. */
BBF_API int bbf_net_grant_acquire(const char *reason, uint64_t *out_grant);
BBF_API int bbf_net_grant_release(uint64_t grant);
BBF_API int bbf_net_revoke_all(const char *reason);

BBF_EXTERN_C_END
#endif
