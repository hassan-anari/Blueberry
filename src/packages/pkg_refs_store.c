/* Storage-extension reference provider (bbf_storage_ext.h, contract v1.1.0, D-03). Owner: D-PACKAGES.
 * Compiled only when C's storage sources define bbf_store_package_referenced (BBF_PKG_HAVE_STORAGE_EXT, detected in
 * src/packages/CMakeLists.txt). The CR-001 header forbids calling the extension before C adopts it, so on the current
 * integration baseline this file is compiled out and NOT exercised; it exists so adoption is a build switch, not a
 * rewrite. Exact identity (F-13/F-18.4): versions passed here are already bbf_version_package_valid. */
#include "pkg_internal.h"
#if defined(BBF_PKG_HAVE_STORAGE_EXT) && BBF_PKG_HAVE_STORAGE_EXT
#include "bbf/bbf_storage_ext.h"

static int store_referenced(void *user, const char *package_id, const char *version, int *count, bbf_error *err) {
    return bbf_store_package_referenced((const bbf_store_config *)user, package_id, version, count, err);
}

int bbf_pkg__use_store_refs(bbf_pkgmgr *pm, const struct bbf_store_config *cfg) {
    pkg_refs r;
    if (!pm || !cfg) return BBF_E_ARG;
    r.user = (void *)cfg;
    r.referenced = store_referenced;
    return bbf_pkg__set_refs(pm, &r);
}
void bbf_pkg__bound_refs(bbf_pkgmgr *pm, pkg_refs *out) {
    out->user = (void *)&pm->scfg;
    out->referenced = store_referenced;
}
#else
typedef int pkg_refs_store_compiled_out;   /* ISO C forbids an empty translation unit */
#endif
