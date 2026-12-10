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
    int r;
    if (!user || !package_id || !dll_path || !cap) return bbf_err(err, BBF_E_ARG, "trust", "invalid trust-gate call");
    dll_path[0] = 0;
    r = bbf_pkg_native_entry((bbf_pkgmgr *)user, package_id, dll_path, cap, err);   /* R3: refuses every engine package */
    if (r == BBF_E_INCOMPATIBLE)
        return bbf_err(err, BBF_E_INCOMPATIBLE, "trust", "%s is a signed engine package: it loads only through a host that verifies the module descriptor and capability tables (trust gate v1.4, CR-D2)", package_id);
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

/* ---- native contract 1.5.0 (PH03-CR-002 I01): leases. Pure adapters: every decision is the package manager's. */
static int gate_lease_runtime(void *user, const char *consumer_id, const char *runtime_id, uint32_t flags, void **lease,
                              char **manifest_json, bbf_error *err) {
    bbf_pkg_lease *l = NULL;
    int r;
    if (lease) *lease = NULL;
    if (!user || !lease) return bbf_err(err, BBF_E_ARG, "trust", "invalid trust-gate call");
    r = bbf_pkg_lease_runtime((bbf_pkgmgr *)user, consumer_id, runtime_id,
                              flags == BBF_TRUST_LEASE_LOADTIME ? BBF_PKG_LEASE_LOADTIME : flags == BBF_TRUST_LEASE_ONDEMAND ? BBF_PKG_LEASE_ONDEMAND : 0,
                              &l, manifest_json, err);
    *lease = l;
    return r;
}
static int gate_lease_asset(void *user, const char *consumer_id, const char *package_id, const char *version,
                            const char *manifest_sha256, void **lease, char **info_json, bbf_error *err) {
    bbf_pkg_lease *l = NULL;
    int r;
    if (lease) *lease = NULL;
    if (!user || !lease) return bbf_err(err, BBF_E_ARG, "trust", "invalid trust-gate call");
    r = bbf_pkg_lease_asset((bbf_pkgmgr *)user, consumer_id, package_id, version, manifest_sha256, &l, info_json, err);
    *lease = l;
    return r;
}
static int gate_lease_file(void *user, void *lease, const char *rel_path, struct bbf_file **held, char sha256[65], uint64_t *bytes, bbf_error *err) {
    if (!user) return bbf_err(err, BBF_E_ARG, "trust", "invalid trust-gate call");
    return bbf_pkg_lease_file((bbf_pkgmgr *)user, (bbf_pkg_lease *)lease, rel_path, held, sha256, bytes, err);
}
static int gate_lease_inventory(void *user, void *lease, char **json, bbf_error *err) {
    if (json) *json = NULL;
    if (!user || !json) return bbf_err(err, BBF_E_ARG, "trust", "invalid trust-gate call");
    *json = bbf_pkg_lease_inventory_json((bbf_pkgmgr *)user, (bbf_pkg_lease *)lease, err);
    return *json ? BBF_OK : (err && err->code ? err->code : BBF_E_STATE);
}
static int gate_list_assets(void *user, const char *consumer_id, const char *kind_filter, char **json, bbf_error *err) {
    if (json) *json = NULL;
    if (!user || !json) return bbf_err(err, BBF_E_ARG, "trust", "invalid trust-gate call");
    *json = bbf_pkg_lease_list_json((bbf_pkgmgr *)user, consumer_id, kind_filter, err);
    return *json ? BBF_OK : (err && err->code ? err->code : BBF_E_STATE);
}
static int gate_binding(void *user, const char *package_id, char **json, bbf_error *err) {
    if (json) *json = NULL;
    if (!user || !json || !package_id) return bbf_err(err, BBF_E_ARG, "trust", "invalid trust-gate call");
    *json = bbf_pkg_native_binding_json((bbf_pkgmgr *)user, package_id, err);
    return *json ? BBF_OK : (err && err->code ? err->code : BBF_E_STATE);
}
static void gate_lease_release(void *user, void *lease) { bbf_pkg_lease_release((bbf_pkgmgr *)user, (bbf_pkg_lease *)lease); }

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
    gate->lease_runtime = gate_lease_runtime;     /* v1.5 (CR-002 I01) */
    gate->lease_asset = gate_lease_asset;
    gate->lease_file = gate_lease_file;
    gate->lease_inventory = gate_lease_inventory;
    gate->list_assets = gate_list_assets;
    gate->binding_json = gate_binding;
    gate->lease_release = gate_lease_release;
    bbf_err_clear(err);
    return BBF_OK;
}
