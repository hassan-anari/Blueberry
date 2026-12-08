/* Stub configuration of the shared package registry (include/bbf/bbf_pkgreg.h, PH02-DEC-011, contract v1.2.0;
 * v1.3.0 PH02-CR-003 membership functions included).
 * Owner: C-STORAGE. Compiled only when no SQLite target exists (BB_FETCH_DEPS=OFF). Fail closed: every function returns
 * BBF_E_NOT_IMPLEMENTED (handles and owned strings: NULL + err), out-parameters are cleared, and bbf_pkgreg_fenced
 * returns BBF_E_NOT_IMPLEMENTED, which callers treat as fenced. Nothing is ever reported as success. */
#include "bbf/bbf_pkgreg.h"
#include <string.h>

#define NI(fn) bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", fn " is not available in the stub configuration")

bbf_pkgreg *bbf_pkgreg_open(const char *packages_root, bbf_pkgreg_info *info, bbf_error *err) {
    (void)packages_root;
    if (info) { memset(info, 0, sizeof *info); info->abi = 1; info->size = (uint32_t)sizeof *info; }
    NI("bbf_pkgreg_open");
    return NULL;
}
void bbf_pkgreg_close(bbf_pkgreg *r) { (void)r; }
char *bbf_pkgreg_get(bbf_pkgreg *r, int64_t *rev, bbf_error *err) {
    (void)r;
    if (rev) *rev = 0;
    NI("bbf_pkgreg_get");
    return NULL;
}
int bbf_pkgreg_commit(bbf_pkgreg *r, const bbf_pkgreg_commit_req *q, int64_t *new_rev, bbf_error *err) {
    (void)r; (void)q;
    if (new_rev) *new_rev = 0;
    return NI("bbf_pkgreg_commit");
}
char *bbf_pkgreg_journal_json(bbf_pkgreg *r, bbf_error *err) { (void)r; NI("bbf_pkgreg_journal_json"); return NULL; }
char *bbf_pkgreg_fences_json(bbf_pkgreg *r, bbf_error *err) { (void)r; NI("bbf_pkgreg_fences_json"); return NULL; }
int bbf_pkgreg_fenced(bbf_pkgreg *r, const char *package_id, const char *version) {
    (void)r; (void)package_id; (void)version;
    return BBF_E_NOT_IMPLEMENTED;   /* < 0: callers treat it as fenced */
}
int bbf_pkgreg_backup(bbf_pkgreg *r, const char *dest_path, bbf_error *err) { (void)r; (void)dest_path; return NI("bbf_pkgreg_backup"); }
int bbf_pkgreg_restore(const char *packages_root, const char *backup_path, bbf_error *err) {
    (void)packages_root; (void)backup_path;
    return NI("bbf_pkgreg_restore");
}
int bbf_pkgreg_bind_storage(const char *packages_root, bbf_error *err) { (void)packages_root; return NI("bbf_pkgreg_bind_storage"); }
/* v1.3.0 (PH02-CR-003 §7 C4): membership is never established without the real storage (callers: "not installed") */
int bbf_pkgreg_commit_ex(bbf_pkgreg *r, const bbf_pkgreg_commit_req *q, const bbf_pkgreg_installed_change *m, int64_t *new_rev, bbf_error *err) {
    (void)r; (void)q; (void)m;
    if (new_rev) *new_rev = 0;
    return NI("bbf_pkgreg_commit_ex");
}
int bbf_pkgreg_installed(bbf_pkgreg *r, const char *package_id, const char *version) {
    (void)r; (void)package_id; (void)version;
    return BBF_E_NOT_IMPLEMENTED;   /* < 0: callers treat it as not installed */
}
char *bbf_pkgreg_membership_json(bbf_pkgreg *r, bbf_error *err) { (void)r; NI("bbf_pkgreg_membership_json"); return NULL; }
