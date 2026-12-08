/* Network backend seam (internal, not public ABI). Owner: A-CORE.
 * One backend per platform: WinHTTP on Windows (production); on other hosts a plain-socket backend that only speaks
 * http:// to loopback fixture servers (local cheap checks; bbf_net_backend_available() reports 0 there).
 * A backend performs exactly one hop: no redirects (core follows them), no authentication, no cookies. */
#ifndef BBF_NET_INTERNAL_H
#define BBF_NET_INTERNAL_H
#include "bbf/bbf_core.h"
#include "bbf/bbf_platform.h"

typedef struct bbf__net_hop {
    const char *url;
    int use_range;
    uint64_t range_from;
    const char *if_none_match, *accept;
    uint32_t connect_timeout_ms;
    double deadline;                  /* bbf_now() value after which the hop is aborted */
    volatile int *cancel;
    uint32_t auth_token;              /* grant the hop runs under; revoked -> abort with BBF_E_FORBIDDEN (F-27) */
} bbf__net_hop;

typedef struct bbf__net_head {
    int status;
    int64_t content_length;           /* -1 unknown */
    int64_t range_start;              /* Content-Range start, -1 absent */
    int64_t retry_after, rl_remaining, rl_reset;
    char location[2048], etag[128], last_modified[64], content_type[128];
} bbf__net_head;

typedef struct bbf__net_conn bbf__net_conn;
/* sends the request and reads the response head. BBF_CANCELLED / BBF_E_TIMEOUT / BBF_E_NETWORK / BBF_E_UNAVAILABLE */
int bbf__net_backend_open(const bbf__net_hop *hop, bbf__net_head *head, bbf__net_conn **out, bbf_error *err);
/* *got 0 with BBF_OK = end of body */
int bbf__net_backend_read(bbf__net_conn *c, void *buf, size_t cap, size_t *got, bbf_error *err);
void bbf__net_backend_close(bbf__net_conn *c);
int bbf__net_backend_production(void);   /* 1: production backend (WinHTTP) */
/* certificate / host-name checks the backend disables: always 0 (tests assert it) */
uint32_t bbf__net_tls_ignore_flags(void);

/* header value helpers shared by backends (portable) */
void bbf__net_head_init(bbf__net_head *h);
void bbf__net_head_field(bbf__net_head *h, const char *name, size_t nlen, const char *val, size_t vlen);
/* authorization grant (bbf_net.c): token of the current grant (0 = denied); 1 while tok is still in force */
uint32_t bbf__net_auth_token(void);
int bbf__net_auth_valid(uint32_t tok);
/* F-24: 1 when v is NULL or an acceptable header value (printable ASCII + HTAB, no surrounding space, 1..max bytes) */
int bbf__net_header_value_ok(const char *v, size_t max);
/* registered bbf_transport (bbf_platform.c) */
const bbf_transport *bbf__net_registered_transport(void);
#endif
