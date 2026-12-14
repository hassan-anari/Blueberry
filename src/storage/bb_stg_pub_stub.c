/* Stub configuration (no SQLite) of the PRIVATE publication helpers (bb_storage_pub.h, PH07-PUB-INT01): every call
 * BBF_E_NOT_IMPLEMENTED, outputs cleared. */
#include "bb_storage_pub.h"
#include <stddef.h>

int bb_stg_pub_attach(bbf_store *s, const bbf_scope *sc, const char *content_id, const char *kind, const char *path,
                      const char *display_name, const char *mime, char out_id[37], int *out_existing, bbf_error *err) {
    (void)s; (void)sc; (void)content_id; (void)kind; (void)path; (void)display_name; (void)mime;
    if (out_id) out_id[0] = 0;
    if (out_existing) *out_existing = 0;
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "bb_stg_pub_attach: storage is not built (stub configuration)");
}
int bb_stg_pub_owned(bbf_store *s, const char *asset_id) { (void)s; (void)asset_id; return 0; }
int bb_stg_pub_recovery_scan(bbf_store *s, const bbf_scope *sc, int max_rows, int *out_examined, bbf_error *err) {
    (void)s; (void)sc; (void)max_rows;
    if (out_examined) *out_examined = 0;
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "bb_stg_pub_recovery_scan: storage is not built (stub configuration)");
}
char *bb_stg_pub_recovery_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    (void)s; (void)sc;
    bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "bb_stg_pub_recovery_json: storage is not built (stub configuration)");
    return NULL;
}
int bb_stg_pub_resolve_asset(bbf_store *s, const bbf_scope *sc, const char *asset_id, int choice, bbf_error *err) {
    (void)s; (void)sc; (void)asset_id; (void)choice;
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "bb_stg_pub_resolve_asset: storage is not built (stub configuration)");
}
char *bb_stg_pub_unresolved_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    (void)s; (void)sc;
    bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "bb_stg_pub_unresolved_json: storage is not built (stub configuration)");
    return NULL;
}
void bb_stg_pub_test_fail_at(const char *point) { (void)point; }
void bb_stg_pub_test_after_hash(void (*fn)(const char *, void *), void *user) { (void)fn; (void)user; }
