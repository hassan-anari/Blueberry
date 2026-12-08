/* The ONE network seam of D (packages + updater). Owner: D-PACKAGES.
 * Today: the transport is injected per manager through the private bbf_pkg__set_transport (tests: loopback fixture);
 * production has none, so every call reports BBF_E_UNAVAILABLE truthfully (D-01 deferred to PH02-CR-002).
 * CR-002 preparation: when A publishes the transport calls (registered WinHTTP transport, status/headers), only the
 * bodies below change to call them; no D code path talks to a transport directly and D defines no competing
 * production network API. A's URL policy (F-02/F-09/F-14) is applied here to every URL before any transfer. */
#include "pkg_internal.h"

int pkg_net_get_small(const bbf_transport *t, const char *url, size_t max_bytes, char **data, size_t *len, bbf_error *err) {
    int rc;
    if (data) *data = NULL;
    if (len) *len = 0;
    if (!url || !data || !len) return bbf_err(err, BBF_E_ARG, "pkg", "bad arguments");
    if ((rc = bbf_net_url_policy(url, err)) != BBF_OK) return rc;
    if (!t) return bbf_err(err, BBF_E_UNAVAILABLE, "pkg", "no network transport for packages/updates (PH02-CR-002 pending)");
    return t->get_small(t->user, url, max_bytes, data, len, err);
}

int pkg_net_download(const bbf_transport *t, const char *url, const char *dst_part, int resume, volatile int *cancel, bbf_error *err) {
    int rc;
    if (!url || !dst_part || !cancel) return bbf_err(err, BBF_E_ARG, "pkg", "bad arguments");
    if ((rc = bbf_net_url_policy(url, err)) != BBF_OK) return rc;
    if ((rc = pkg_path_local(dst_part, "download target", err)) != BBF_OK) return rc;
    if (!t) return bbf_err(err, BBF_E_UNAVAILABLE, "pkg", "no network transport for packages/updates (PH02-CR-002 pending)");
    return t->download(t->user, url, dst_part, resume, cancel, NULL, NULL, err);
}
