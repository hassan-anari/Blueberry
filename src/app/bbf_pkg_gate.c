/* Host trust gate bound to a package manager (PH02-CR-002 D-05). Owner: A-CORE (interface in bbf_pkg.h).
 * Pure adapter over D's public bbf_pkg_native_entry / bbf_pkg_active: no trust decision is made here, so the
 * package manager's signed-inventory re-verification stays the only gate and every failure aborts the load. */
#include "bbf/bbf_pkg.h"
#include <string.h>

static int gate_verify(void *user, const char *package_id, char *dll_path, size_t cap, bbf_error *err) {
    if (!user || !package_id || !dll_path || !cap) return bbf_err(err, BBF_E_ARG, "trust", "invalid trust-gate call");
    dll_path[0] = 0;
    return bbf_pkg_native_entry((bbf_pkgmgr *)user, package_id, dll_path, cap, err);
}

static int gate_state(void *user, const char *package_id, char *version, size_t vcap) {
    char dir[1024], v[64];
    if (version && vcap) version[0] = 0;
    if (!user || !package_id) return BBF_CAP_NOT_INSTALLED;
    if (bbf_pkg_active((bbf_pkgmgr *)user, package_id, v, sizeof v, dir, sizeof dir) != 1) return BBF_CAP_NOT_INSTALLED;
    if (version && vcap) bbf_strlcpy(version, v, vcap);
    return BBF_CAP_INSTALLED;
}

int bbf_pkg_trust_gate(bbf_pkgmgr *pm, bbf_trust_gate *gate, bbf_error *err) {
    if (gate) memset(gate, 0, sizeof *gate);
    if (!pm || !gate) return bbf_err(err, BBF_E_ARG, "trust", "NULL package manager or gate (fail-closed)");
    gate->abi = 1;
    gate->size = (uint32_t)sizeof *gate;
    gate->user = pm;
    gate->verify_native_entry = gate_verify;
    gate->package_state = gate_state;
    bbf_err_clear(err);
    return BBF_OK;
}
