/* GENERATED G0 SEED STUB for bbf/bbf_pkg.h by tools/ci/gen_stubs.py (A-CORE bootstrap).
 * Every function reports BBF_E_NOT_IMPLEMENTED (never success). Ownership passes to the implementation owner
 * at G0 GO (docs/development/phase02/OWNERSHIP.md); replace this file with the real implementation. */
#include "bbf/bbf_pkg.h"

bbf_pkgmgr * bbf_pkg_open(const bbf_pkg_config *cfg, bbf_error *err) {
    (void)cfg;
    (void)err;
    bbf_err(err, BBF_E_NOT_IMPLEMENTED, "pkg", "bbf_pkg_open is not implemented in G0");
    return NULL;
}

void bbf_pkg_close(bbf_pkgmgr *pm) {
    (void)pm;
}

const char * bbf_pkg_recovery_report(bbf_pkgmgr *pm) {
    (void)pm;
    return "";
}

int bbf_pkg_trust_add(bbf_pkgmgr *pm, const char *key_id, const char *pub_hex, const char *allow, bbf_error *err) {
    (void)pm;
    (void)key_id;
    (void)pub_hex;
    (void)allow;
    (void)err;
    if (!pm) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "pkg", "bbf_pkg_trust_add is not implemented in G0");
}

int bbf_pkg_trust_count(bbf_pkgmgr *pm) {
    (void)pm;
    if (!pm) return BBF_E_ARG;
    return BBF_E_NOT_IMPLEMENTED;
}

int bbf_pkg_catalog_fetch(bbf_pkgmgr *pm, const char *url, bbf_error *err) {
    (void)pm;
    (void)url;
    (void)err;
    if (!pm) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "pkg", "bbf_pkg_catalog_fetch is not implemented in G0");
}

int bbf_pkg_catalog_load_cached(bbf_pkgmgr *pm, bbf_error *err) {
    (void)pm;
    (void)err;
    if (!pm) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "pkg", "bbf_pkg_catalog_load_cached is not implemented in G0");
}

char * bbf_pkg_catalog_json(bbf_pkgmgr *pm, bbf_error *err) {
    (void)pm;
    (void)err;
    bbf_err(err, BBF_E_NOT_IMPLEMENTED, "pkg", "bbf_pkg_catalog_json is not implemented in G0");
    return NULL;
}

int bbf_pkg_plan(bbf_pkgmgr *pm, const char *id, const char *constraint, char **plan_json, bbf_error *err) {
    (void)pm;
    (void)id;
    (void)constraint;
    (void)plan_json;
    (void)err;
    if (!pm) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "pkg", "bbf_pkg_plan is not implemented in G0");
}

int bbf_pkg_install(bbf_pkgmgr *pm, const char *id, const char *constraint, const bbf_progress *pr, bbf_error *err) {
    (void)pm;
    (void)id;
    (void)constraint;
    (void)pr;
    (void)err;
    if (!pm) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "pkg", "bbf_pkg_install is not implemented in G0");
}

int bbf_pkg_import(bbf_pkgmgr *pm, const char *dir, const char *id, const char *version, const bbf_progress *pr, bbf_error *err) {
    (void)pm;
    (void)dir;
    (void)id;
    (void)version;
    (void)pr;
    (void)err;
    if (!pm) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "pkg", "bbf_pkg_import is not implemented in G0");
}

int bbf_pkg_remove(bbf_pkgmgr *pm, const char *id, const char *version, int force, char *impact, size_t icap, bbf_error *err) {
    (void)pm;
    (void)id;
    (void)version;
    (void)force;
    (void)impact;
    (void)icap;
    (void)err;
    if (!pm) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "pkg", "bbf_pkg_remove is not implemented in G0");
}

int bbf_pkg_rollback(bbf_pkgmgr *pm, const char *id, bbf_error *err) {
    (void)pm;
    (void)id;
    (void)err;
    if (!pm) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "pkg", "bbf_pkg_rollback is not implemented in G0");
}

int bbf_pkg_verify(bbf_pkgmgr *pm, const char *id, bbf_error *err) {
    (void)pm;
    (void)id;
    (void)err;
    if (!pm) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "pkg", "bbf_pkg_verify is not implemented in G0");
}

int bbf_pkg_active(bbf_pkgmgr *pm, const char *id, char *version, size_t vcap, char *dir, size_t dcap) {
    (void)pm;
    (void)id;
    (void)version;
    (void)vcap;
    (void)dir;
    (void)dcap;
    return 0;   /* predicate: fail-closed "no" until implemented */
}

char * bbf_pkg_list_json(bbf_pkgmgr *pm, bbf_error *err) {
    (void)pm;
    (void)err;
    bbf_err(err, BBF_E_NOT_IMPLEMENTED, "pkg", "bbf_pkg_list_json is not implemented in G0");
    return NULL;
}

int bbf_pkg_provider(bbf_pkgmgr *pm, const char *cap_id, char *package_id, size_t cap) {
    (void)pm;
    (void)cap_id;
    (void)package_id;
    (void)cap;
    if (!pm) return BBF_E_ARG;
    return BBF_E_NOT_IMPLEMENTED;
}

int bbf_pkg_pin(bbf_pkgmgr *pm, const char *project_id, const char *id, const char *version, bbf_error *err) {
    (void)pm;
    (void)project_id;
    (void)id;
    (void)version;
    (void)err;
    if (!pm) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "pkg", "bbf_pkg_pin is not implemented in G0");
}

void bbf_pkg_set_loaded_query(bbf_pkgmgr *pm, int (*is_loaded)(void *user, const char *id), void *user) {
    (void)pm;
    (void)is_loaded;
    (void)user;
}

int bbf_pkg_native_entry(bbf_pkgmgr *pm, const char *id, char *dll_path, size_t cap, bbf_error *err) {
    (void)pm;
    (void)id;
    (void)dll_path;
    (void)cap;
    (void)err;
    if (!pm) return bbf_err(err, BBF_E_ARG, "pkg", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "pkg", "bbf_pkg_native_entry is not implemented in G0");
}

int bbf_extract_zip_safe(const char *zip_path, const char *dst, const bbf_extract_limits *lim, int allow_exec, bbf_error *err) {
    (void)zip_path;
    (void)dst;
    (void)lim;
    (void)allow_exec;
    (void)err;
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "pkg", "bbf_extract_zip_safe is not implemented in G0");
}

int bbf_path_component_safe(const char *rel) {
    (void)rel;
    return 0;   /* predicate: fail-closed "no" until implemented */
}

