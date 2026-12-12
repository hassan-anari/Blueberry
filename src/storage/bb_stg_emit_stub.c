/* BB-SYNC-I01 stub configuration (no SQLite, BB_FETCH_DEPS=OFF): there is no store, so there is no capability evidence
 * and nothing is ever emitted. Every decision is "unknown" (fail closed); every write BBF_E_NOT_IMPLEMENTED. */
#include "bb_stg_emit.h"
#include "bbf/bbf_platform.h"
#include <string.h>

int bb_sync_capability_record(bbf_store *s, const char *origin, const char *domain_version, const char *account_id, const char *tenant_id,
                              bbf_error *err) {
    (void)s; (void)origin; (void)domain_version; (void)account_id; (void)tenant_id;
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "stub configuration");
}
int bb_sync_capability_invalidate(bbf_store *s, const char *reason, bbf_error *err) {
    (void)s; (void)reason; (void)err;
    return BBF_OK;
}
int bb_sync_capability_check(bbf_store *s, const char *since, const char *account_id, const char *tenant_id, char *why, char *version) {
    (void)s; (void)since; (void)account_id; (void)tenant_id;
    if (why) strcpy(why, "stub_configuration");
    if (version) version[0] = 0;
    return BB_EMIT_CAP_UNKNOWN;
}
char *bb_sync_capability_json(bbf_store *s, bbf_error *err) {
    (void)s;
    bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "stub configuration");
    return NULL;
}
char *bb_stg_emit_summary_json(bbf_store *s, bbf_error *err) {
    (void)s;
    bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "stub configuration");
    return NULL;
}
