/* The ONE network seam of D (packages + updater). Owner: D-PACKAGES.
 * Production (contract v1.2.0, PH02-CR-002 D-01): A's shared transport only — bbf_net_get for small bounded documents
 * (catalogue, manifests, signatures, release list; every bound <= BBF_NET_GET_MAX) and bbf_net_download streamed to
 * disk with max_bytes = the EXACT size from the signed manifest (never the generic BBF_NET_ADAPTER_DOWNLOAD_MAX).
 * Authorization, URL policy on every hop, TLS/revocation, redirects, timeouts and cancellation are A's; D never calls
 * bbf_net_authorize (the UI does on the user's explicit action) and adds no HTTP stack.
 * Test-only: a loopback fixture transport may be injected per manager (bbf_pkg__set_transport) ONLY in the test-trust
 * library (BBF_PKG_TEST_TRUST); production builds contain no injection path. */
#include "pkg_internal.h"
#include "bbf/bbf_net.h"
#include "bbf/bbf_file.h"

static uint32_t download_timeout_ms(uint64_t bytes) {
    uint64_t ms = 60000u + bytes / 64u;            /* 60 s + 1 s per 64 KB (>= 64 KB/s floor) */
    return ms > BBF_NET_ADAPTER_TIMEOUT_MS ? BBF_NET_ADAPTER_TIMEOUT_MS : (uint32_t)ms;
}

int pkg_net_get_small(const bbf_transport *t, const char *url, size_t max_bytes, char **data, size_t *len, bbf_error *err) {
    int rc;
    bbf_net_request rq;
    if (data) *data = NULL;
    if (len) *len = 0;
    if (!url || !data || !len || !max_bytes) return bbf_err(err, BBF_E_ARG, "pkg", "bad arguments");
    if (max_bytes > BBF_NET_GET_MAX) return bbf_err(err, BBF_E_ARG, "pkg", "in-memory request bound above 16 MiB");
    if ((rc = bbf_net_url_policy(url, err)) != BBF_OK) return rc;
#ifdef BBF_PKG_TEST_TRUST
    if (t) return t->get_small(t->user, url, max_bytes, data, len, err);   /* loopback fixture (tests only) */
#else
    (void)t;
#endif
    BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1);
    rq.url = url;
    rq.max_bytes = max_bytes;
    return bbf_net_get(&rq, NULL, data, len, err);
}

int pkg_net_download(const bbf_transport *t, const char *url, const char *dst_part, int resume, volatile int *cancel,
                     uint64_t exact_bytes, bbf_error *err) {
    int rc;
    bbf_file *f = NULL;
    uint64_t have = 0;
    if (!url || !dst_part || !cancel || !exact_bytes) return bbf_err(err, BBF_E_ARG, "pkg", "bad arguments (signed size required)");
    if ((rc = bbf_net_url_policy(url, err)) != BBF_OK) return rc;
    if ((rc = pkg_path_local(dst_part, "download target", err)) != BBF_OK) return rc;
    if (bbf_path_is_link(dst_part) == 1) return bbf_err(err, BBF_E_FORBIDDEN, "pkg", "download target is a link");
#ifdef BBF_PKG_TEST_TRUST
    if (t) rc = t->download(t->user, url, dst_part, resume, cancel, NULL, NULL, err);
    else
#else
    (void)t;
#endif
    {
        bbf_net_request rq;
        BBF_STRUCT_INIT_HEADER(rq, bbf_net_request, 1);
        rq.url = url;
        rq.max_bytes = exact_bytes;                    /* exact signed size: a longer body is cut off (BBF_E_UNSAFE) */
        rq.total_timeout_ms = download_timeout_ms(exact_bytes);
        rq.cancel = cancel;
        rc = bbf_net_download(&rq, dst_part, resume, NULL, err);
    }
    if (rc != BBF_OK) return rc;
    /* size gate (also for the fixture path, which has no bound): never more than signed; short = resumable */
    if (bbf_file_open(dst_part, BBF_FILE_READ, 0, &f, NULL) != BBF_OK || bbf_file_size(f, &have) != BBF_OK) {
        bbf_file_close(f);
        return bbf_err(err, BBF_E_IO, "pkg", "cannot inspect downloaded file");
    }
    bbf_file_close(f);
    if (have > exact_bytes) { bbf_remove(dst_part); return bbf_err(err, BBF_E_UNSAFE, "pkg", "download larger than its signed size"); }
    if (have < exact_bytes) return bbf_err(err, BBF_E_INTERRUPTED, "pkg", "download shorter than its signed size (resumable)");
    return BBF_OK;
}
