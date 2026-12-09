/* D-PACKAGES update manager: private additions to the public contract include/bbf/bbf_update.h (v1.2.0).
 * Owner: D-PACKAGES. Only src/update, src/packages and tests/packages include this. */
#ifndef BBF_UPDATE_INTERNAL_H
#define BBF_UPDATE_INTERNAL_H
#include "pkg_internal.h"
#include "bbf/bbf_update.h"

const pkg_trust *pkg_mgr_trust(bbf_pkgmgr *pm);
/* retention: removes recorded version directories other than current, previous (known-good), pending/staged and the
 * running one, and only those the in-use hook reports unused; without the hook nothing is removed (fail-closed).
 * Runs automatically after a confirmed update when the hook exists. */
int bbf_update__gc(bbf_update *u, int *removed, bbf_error *err);
#ifdef BBF_PKG_TEST_TRUST
int bbf_update__set_transport(bbf_update *u, const bbf_transport *t);   /* test-trust library only: loopback fixture */
#endif
#endif
