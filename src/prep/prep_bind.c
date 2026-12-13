/* PRV-R09-D02 A — composition-bound data root (see src/prep/api/bb_prep.h). Owner: PRV-R09. Composition-internal.
 * The composition root publishes the roots it bound; the preparation panel reads them. Nothing here resolves a default. */
#include "prep_internal.h"
#include "bbf/bbf_platform.h"
#include <string.h>

static struct {
    int bound;
    char cache[1024], packages[1024];
} g_bind;

void bb_prep_publish_roots(const char *const *root_paths) {
    memset(&g_bind, 0, sizeof g_bind);
    if (!root_paths || !root_paths[BBF_ROOT_CACHE] || !root_paths[BBF_ROOT_PACKAGES] || !root_paths[BBF_ROOT_CACHE][0] ||
        !root_paths[BBF_ROOT_PACKAGES][0])
        return;
    if (bbf_strlcpy(g_bind.cache, root_paths[BBF_ROOT_CACHE], sizeof g_bind.cache) >= sizeof g_bind.cache ||
        bbf_strlcpy(g_bind.packages, root_paths[BBF_ROOT_PACKAGES], sizeof g_bind.packages) >= sizeof g_bind.packages) {
        memset(&g_bind, 0, sizeof g_bind);
        return;
    }
    g_bind.bound = 1;
}

int bb_prep_bound_work_root(char *out, size_t cap, bbf_error *err) {
    if (!out || !cap) return bbf_err(err, BBF_E_ARG, "prep", "no buffer");
    out[0] = 0;
    if (!g_bind.bound)
        return bbf_err(err, BBF_E_UNAVAILABLE, "prep", "no data root is bound in this run (model preparation is unavailable)");
    if (bbf_path_join(out, cap, g_bind.cache, "prep") != BBF_OK) return bbf_err(err, BBF_E_ARG, "prep", "data root path too long");
    return BBF_OK;
}

int bb_prep_bound_packages_root(char *out, size_t cap, bbf_error *err) {
    if (!out || !cap) return bbf_err(err, BBF_E_ARG, "prep", "no buffer");
    out[0] = 0;
    if (!g_bind.bound) return bbf_err(err, BBF_E_UNAVAILABLE, "prep", "no data root is bound in this run");
    if (bbf_strlcpy(out, g_bind.packages, cap) >= cap) return bbf_err(err, BBF_E_ARG, "prep", "buffer too small");
    return BBF_OK;
}
