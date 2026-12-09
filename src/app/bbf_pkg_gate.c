/* Host trust gate bound to a package manager (PH02-CR-002 D-05). Owner: A-CORE (interface in bbf_pkg.h).
 * Pure adapter over D's public bbf_pkg_native_entry / bbf_pkg_active: no trust decision is made here, so the
 * package manager's signed-inventory re-verification stays the only gate and every failure aborts the load.
 * v1.4 (PH03 CR-D2/CR-D3): also verifies the loaded descriptor and every capability table against the signed package
 * binding, and reports a busy package manager as BBF_CAP_BUSY. */
#include "bbf/bbf_pkg.h"
#include <string.h>

/* The v1.2 member. A v1.4 host calls verify_native_entry_ex instead; a host (or a copied v1-size gate) that calls this
 * one cannot verify descriptors or tables, so it never receives a signed engine package (CR-D2: no legacy bypass). */
static int gate_verify(void *user, const char *package_id, char *dll_path, size_t cap, bbf_error *err) {
    uint32_t f = 0;
    int r;
    if (!user || !package_id || !dll_path || !cap) return bbf_err(err, BBF_E_ARG, "trust", "invalid trust-gate call");
    dll_path[0] = 0;
    r = bbf_pkg_native_entry_ex((bbf_pkgmgr *)user, package_id, dll_path, cap, &f, err);
    if (r == BBF_OK && (f & BBF_PKG_ENTRY_ENGINE)) {
        dll_path[0] = 0;
        return bbf_err(err, BBF_E_INCOMPATIBLE, "trust", "%s is a signed engine package: it loads only through a host that verifies the module descriptor and capability tables (trust gate v1.4, CR-D2)", package_id);
    }
    return r;
}

static int gate_verify_ex(void *user, const char *package_id, char *dll_path, size_t cap, uint32_t *flags, bbf_error *err) {
    uint32_t f = 0;
    int r;
    if (flags) *flags = 0;
    if (!user || !package_id || !dll_path || !cap || !flags) return bbf_err(err, BBF_E_ARG, "trust", "invalid trust-gate call");
    dll_path[0] = 0;
    r = bbf_pkg_native_entry_ex((bbf_pkgmgr *)user, package_id, dll_path, cap, &f, err);
    if (r == BBF_OK) *flags = (f & BBF_PKG_ENTRY_ENGINE) ? BBF_TRUST_ENTRY_ENGINE : 0;
    return r;
}

static int gate_desc(void *user, const char *package_id, const bbf_module_desc *desc, bbf_error *err) {
    if (!user || !package_id || !desc) return bbf_err(err, BBF_E_ARG, "trust", "invalid trust-gate call");
    return bbf_pkg_check_module_desc((bbf_pkgmgr *)user, package_id, desc, err);
}

static int gate_table(void *user, const char *package_id, const char *cap_id, const void *table, bbf_error *err) {
    if (!user || !package_id || !cap_id || !table) return bbf_err(err, BBF_E_ARG, "trust", "invalid trust-gate call");
    return bbf_pkg_check_cap_table((bbf_pkgmgr *)user, package_id, cap_id, table, err);
}

static int gate_state(void *user, const char *package_id, char *version, size_t vcap) {
    char dir[1024], v[64];
    int a;
    if (version && vcap) version[0] = 0;
    if (!user || !package_id) return BBF_CAP_NOT_INSTALLED;
    a = bbf_pkg_active_ex((bbf_pkgmgr *)user, package_id, v, sizeof v, dir, sizeof dir, NULL);
    if (a == BBF_E_BUSY) return BBF_CAP_BUSY;              /* CR-D3: busy is not "not installed" */
    if (a != 1) return BBF_CAP_NOT_INSTALLED;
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
    gate->verify_native_entry_ex = gate_verify_ex;   /* v1.4 (CR-D2): engine packages need the two checks below */
    gate->verify_descriptor = gate_desc;
    gate->verify_table = gate_table;
    bbf_err_clear(err);
    return BBF_OK;
}
