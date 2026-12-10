/* Blueberry network access — production transport with explicit authorization (PH02-CR-002 D-01, contract v1.2.0).
 *
 * Interface + implementation owner: A-CORE (src/platform/bbf_net.c generic policy layer; src/platform/bbf_net_winhttp.c
 * Windows backend on WinHTTP, the system HTTP stack: system TLS 1.2+ with certificate and host-name validation,
 * system proxy; no bundled TLS library). Consumers: D (catalogue, package and update downloads), future providers.
 * Conventions: bbf_contract.h. URL policy and local-path policy: bbf_platform.h (bbf_net_url_policy, bbf_path_is_local).
 *
 * Authorization (no silent network access):
 *   - the process starts DENIED. Every request is refused with BBF_E_FORBIDDEN until bbf_net_authorize(1, reason) is
 *     called by the composition root/UI in response to an explicit user or owner action. Nothing in core calls it on
 *     its own; startup performs no network access. bbf_net_authorize(0, ...) revokes it for later requests.
 *   - while authorized, the production transport adapter (bbf_net_transport()) is registered as the bbf_transport, so
 *     bbf_net_url_policy accepts https:// only then; revoking removes it again (a fixture transport a test registered
 *     with bbf_net_set_transport is left alone).
 *   - integrity never depends on TLS: payloads are verified against signed manifests by their consumer (D).
 *
 * Request policy (applied by core before and after the backend):
 *   - every URL, including each redirect target, passes bbf_net_url_policy (https:// only; http:// only to loopback
 *     fixture hosts; no credentials, no UNC/file/other schemes);
 *   - redirects are followed by core, never by the backend: 301/302/303/307/308 only, at most max_redirects (default 5,
 *     hard cap 10); absolute or root-relative Location only; an https:// -> http:// downgrade is refused; exceeding
 *     the limit or a malformed/forbidden Location -> BBF_E_FORBIDDEN; the final URL is reported;
 *   - responses are bounded: max_bytes is required (> 0); a Content-Length above it is refused before the body is read
 *     and a body that grows past it is cut off -> BBF_E_UNSAFE, nothing returned / nothing kept beyond the bound;
 *   - timeouts: connect_timeout_ms (default 15 s) and total_timeout_ms (default 60 s for get, 0 = default; downloads
 *     may pass a larger value) -> BBF_E_TIMEOUT;
 *   - cancellation: *cancel != 0 aborts the transfer from another thread within ~100 ms -> BBF_CANCELLED (downloads
 *     keep the partial file: resumable);
 *   - status mapping: 2xx -> BBF_OK; 304 with if_none_match -> BBF_OK + not_modified = 1 (no body); 403/429 with
 *     rate-limit exhaustion or Retry-After -> BBF_E_BUSY; other 4xx/5xx -> BBF_E_NETWORK (http_status set);
 *     TLS / certificate failures and connection errors -> BBF_E_NETWORK; no transport/backend on this platform ->
 *     BBF_E_UNAVAILABLE.
 * Thread: any (requests are independent; authorization is process-wide: held while any grant is held, PH03-CR-001).
 */
#ifndef BBF_NET_H
#define BBF_NET_H
#include "bbf_core.h"
#include "bbf_platform.h"
BBF_EXTERN_C_BEGIN

#define BBF_NET_MAX_REDIRECTS_CAP 10
#define BBF_NET_HEADER_VALUE_MAX 256                      /* Accept / If-None-Match (r2, F-24) */
#define BBF_NET_GET_MAX (16u * 1024u * 1024u)             /* in-memory body ceiling of bbf_net_get (r2, F-31) */
#define BBF_NET_ADAPTER_DOWNLOAD_MAX ((uint64_t)2 * 1024 * 1024 * 1024)   /* bbf_transport v1 download ceiling (F-31) */
#define BBF_NET_ADAPTER_TIMEOUT_MS (2u * 60u * 60u * 1000u)              /* bbf_transport v1 download total timeout */

typedef struct bbf_net_request {
    uint32_t abi, size;             /* abi = 1 */
    const char *url;
    uint64_t max_bytes;             /* required bound on the body (get) / the whole file (download) */
    uint32_t connect_timeout_ms;    /* 0: 15000 */
    uint32_t total_timeout_ms;      /* 0: 60000 */
    int max_redirects;              /* < 0: none followed; 0: default 5; capped at BBF_NET_MAX_REDIRECTS_CAP */
    const char *if_none_match;      /* optional ETag for a conditional request */
    const char *accept;             /* optional Accept header value */
    volatile int *cancel;           /* optional */
    void (*progress)(void *user, uint64_t done, uint64_t total);   /* optional; total 0 when unknown; any thread */
    void *progress_user;
} bbf_net_request;

typedef struct bbf_net_response {
    uint32_t abi, size;             /* abi = 1 (filled by the caller; the callee writes only fields within size) */
    int http_status;                /* final status, 0 when no response was received */
    int not_modified;               /* 1: 304 for if_none_match */
    int redirects;                  /* redirects followed */
    int64_t content_length;         /* -1 when not sent */
    uint64_t bytes;                 /* body bytes received in this call */
    int64_t retry_after_s;          /* -1 when absent */
    int64_t ratelimit_remaining;    /* X-RateLimit-Remaining, -1 when absent */
    int64_t ratelimit_reset_unix;   /* X-RateLimit-Reset (UTC seconds), -1 when absent */
    char final_url[2048];
    char etag[128];
    char last_modified[64];
    char content_type[128];
} bbf_net_response;

/* explicit authorization (see above). reason: short text for the log ("user: check for updates").
 * PH03-CR-001 (N-11, additive): bbf_net_authorize(1) acquires ONE implicit legacy grant (a second call while it is held
 * is a no-op) and bbf_net_authorize(0) releases only that grant; the network stays authorised while any other grant is
 * held. New callers use bbf_net_grant_acquire/release. */
BBF_API int bbf_net_authorize(int allowed, const char *reason);
/* ---- PH03-CR-001 network grants (N-11; contracts/v1/native/bbf_api_client_v1.h). Thread: any.
 * The network is authorised while at least one grant is held. A grant id is never reused. acquire: BBF_E_ARG (NULL
 * out), BBF_E_BUSY (more than 256 grants held). release: BBF_E_ARG for an unknown, already released or revoked id (never
 * double-counted). Releasing the last grant, or bbf_net_revoke_all, aborts every in-flight request with
 * BBF_E_FORBIDDEN (F-27); a request run under a specific grant (bbf_api) also aborts when that grant ends.
 * N-7: shutdown calls bbf_net_revoke_all BEFORE joining any worker pool. */
BBF_API int bbf_net_grant_acquire(const char *reason, uint64_t *out_grant);
BBF_API int bbf_net_grant_release(uint64_t grant);
BBF_API int bbf_net_revoke_all(const char *reason);
BBF_API int bbf_net_authorized(void);                         /* 1 / 0 */
/* 1 when this build has a production backend (WinHTTP on Windows), else 0. Never a network call. */
BBF_API int bbf_net_backend_available(void);

/* small bounded GET into memory: *data owned (bbf_free), NUL-terminated, *len bytes. rs optional. */
BBF_API int bbf_net_get(const bbf_net_request *rq, bbf_net_response *rs, char **data, size_t *len, bbf_error *err);
/* streamed download into dst_part (bbf_file: local path, final component never a link, bounded by max_bytes).
 * resume = 1: continue an existing partial file with a Range request (a server that ignores Range restarts it from
 * zero). The caller verifies the result (hash/size from a signed manifest) and renames it. */
BBF_API int bbf_net_download(const bbf_net_request *rq, const char *dst_part, int resume, bbf_net_response *rs,
                             bbf_error *err);
/* bbf_transport (abi 1) adapter over bbf_net_get/bbf_net_download for consumers of the v1.0.0 transport seam:
 * same authorization, URL policy, bounds, redirect policy and TLS. Static object; never NULL. */
BBF_API const bbf_transport *bbf_net_transport(void);

BBF_EXTERN_C_END
#endif
