/* Stub configuration of the storage extension (include/bbf/bbf_storage_ext.h, contract v1.1.0, CR-001 §3). Owner:
 * C-STORAGE. Compiled only when no SQLite target exists (BB_FETCH_DEPS=OFF): every function reports
 * BBF_E_NOT_IMPLEMENTED (owned pointers: NULL + err; borrowed strings: ""), never success. Out-parameters are
 * cleared so a caller never reads stale data. The real implementation is the rest of src/storage. */
#include "bbf/bbf_storage_ext.h"
#include <string.h>

#define NI(fn) bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", fn " is not available in the stub configuration")

int bbf_store_set_busy_timeout(bbf_store *s, int ms) {
    (void)s;
    (void)ms;
    return s ? BBF_E_NOT_IMPLEMENTED : BBF_E_ARG;
}

int bbf_store_set_cancel(bbf_store *s, volatile int *flag) {
    (void)s;
    (void)flag;
    return s ? BBF_E_NOT_IMPLEMENTED : BBF_E_ARG;
}

const char *bbf_store_id(bbf_store *s) {
    (void)s;
    return "";
}

const char *bbf_store_db_path(bbf_store *s) {
    (void)s;
    return "";
}

int bbf_store_integrity(bbf_store *s, char *out, size_t cap) {
    (void)s;
    (void)out;
    (void)cap;
    if (out && cap) out[0] = 0;
    return s ? BBF_E_NOT_IMPLEMENTED : BBF_E_ARG;
}

int bbf_store_tx_depth(bbf_store *s) {
    (void)s;
    return s ? BBF_E_NOT_IMPLEMENTED : BBF_E_ARG;
}

char *bbf_content_list_json(bbf_store *s, const bbf_scope *sc, int include_deleted, bbf_error *err) {
    (void)s;
    (void)sc;
    (void)include_deleted;
    (void)err;
    NI("bbf_content_list_json");
    return NULL;
}

char *bbf_content_revisions_json(bbf_store *s, const bbf_scope *sc, const char *content_id, bbf_error *err) {
    (void)s;
    (void)sc;
    (void)content_id;
    (void)err;
    NI("bbf_content_revisions_json");
    return NULL;
}

int bbf_approval_grant(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t content_rev, const char *approver, char out_id[37], bbf_error *err) {
    (void)s;
    (void)sc;
    (void)content_id;
    (void)content_rev;
    (void)approver;
    (void)out_id;
    (void)err;
    if (out_id) out_id[0] = 0;
    return NI("bbf_approval_grant");
}

int bbf_approval_revoke(bbf_store *s, const bbf_scope *sc, const char *approval_id, bbf_error *err) {
    (void)s;
    (void)sc;
    (void)approval_id;
    (void)err;
    return NI("bbf_approval_revoke");
}

int bbf_approval_check(bbf_store *s, const bbf_scope *sc, const char *approval_id, bbf_error *err) {
    (void)s;
    (void)sc;
    (void)approval_id;
    (void)err;
    return NI("bbf_approval_check");
}

int bbf_content_ref_add(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t content_rev, const char *ref_kind, const char *ref_id, int64_t ref_rev, char out_id[37], bbf_error *err) {
    (void)s;
    (void)sc;
    (void)content_id;
    (void)content_rev;
    (void)ref_kind;
    (void)ref_id;
    (void)ref_rev;
    (void)out_id;
    (void)err;
    if (out_id) out_id[0] = 0;
    return NI("bbf_content_ref_add");
}

int bbf_outbox_claim(bbf_store *s, const bbf_scope *sc, int64_t now_ms, bbf_outbox_op *out, bbf_error *err) {
    (void)s;
    (void)sc;
    (void)now_ms;
    (void)out;
    (void)err;
    (void)out;
    return NI("bbf_outbox_claim");
}

int bbf_outbox_ack(bbf_store *s, const bbf_scope *sc, const char *op_id, int64_t acked_rev, const char *remote_ref, bbf_error *err) {
    (void)s;
    (void)sc;
    (void)op_id;
    (void)acked_rev;
    (void)remote_ref;
    (void)err;
    return NI("bbf_outbox_ack");
}

int bbf_outbox_fail(bbf_store *s, const bbf_scope *sc, const char *op_id, int outcome , const char *reason, int64_t retry_at_ms, bbf_error *err) {
    (void)s;
    (void)sc;
    (void)op_id;
    (void)outcome;
    (void)reason;
    (void)retry_at_ms;
    (void)err;
    return NI("bbf_outbox_fail");
}

int bbf_outbox_conflict(bbf_store *s, const bbf_scope *sc, const char *op_id, int64_t remote_rev, const char *detail, char out_conflict_id[37], bbf_error *err) {
    (void)s;
    (void)sc;
    (void)op_id;
    (void)remote_rev;
    (void)detail;
    (void)out_conflict_id;
    (void)err;
    if (out_conflict_id) out_conflict_id[0] = 0;
    return NI("bbf_outbox_conflict");
}

int bbf_outbox_reconcile(bbf_store *s, const bbf_scope *sc, const char *op_id, int remote_applied, const char *remote_ref, bbf_error *err) {
    (void)s;
    (void)sc;
    (void)op_id;
    (void)remote_applied;
    (void)remote_ref;
    (void)err;
    return NI("bbf_outbox_reconcile");
}

char *bbf_outbox_get_json(bbf_store *s, const bbf_scope *sc, const char *op_id, bbf_error *err) {
    (void)s;
    (void)sc;
    (void)op_id;
    (void)err;
    NI("bbf_outbox_get_json");
    return NULL;
}

int bbf_asset_register(bbf_store *s, const bbf_scope *sc, const char *content_id , const char *kind, const char *path, char out_id[37], bbf_error *err) {
    (void)s;
    (void)sc;
    (void)content_id;
    (void)kind;
    (void)path;
    (void)out_id;
    (void)err;
    if (out_id) out_id[0] = 0;
    return NI("bbf_asset_register");
}

int bbf_asset_check(bbf_store *s, const bbf_scope *sc, const char *asset_id, int deep, char out_status[16], bbf_error *err) {
    (void)s;
    (void)sc;
    (void)asset_id;
    (void)deep;
    (void)out_status;
    (void)err;
    if (out_status) out_status[0] = 0;
    return NI("bbf_asset_check");
}

int bbf_asset_relink(bbf_store *s, const bbf_scope *sc, const char *asset_id, const char *new_path, int accept_changed, bbf_error *err) {
    (void)s;
    (void)sc;
    (void)asset_id;
    (void)new_path;
    (void)accept_changed;
    (void)err;
    return NI("bbf_asset_relink");
}

char *bbf_asset_get_json(bbf_store *s, const bbf_scope *sc, const char *asset_id, bbf_error *err) {
    (void)s;
    (void)sc;
    (void)asset_id;
    (void)err;
    NI("bbf_asset_get_json");
    return NULL;
}

int bbf_pin_add(bbf_store *s, const bbf_scope *sc, const char *holder_kind, const char *holder_id, const char *package_id, const char *version , char out_pin_id[37], bbf_error *err) {
    (void)s;
    (void)sc;
    (void)holder_kind;
    (void)holder_id;
    (void)package_id;
    (void)version;
    (void)out_pin_id;
    (void)err;
    if (out_pin_id) out_pin_id[0] = 0;
    return NI("bbf_pin_add");
}

/* v1.3.0 (PH02-CR-003 §7 C4): never pins without the real storage; out_pin_id cleared, nothing written */
int bbf_pin_add_verified(bbf_store *s, const bbf_scope *sc, const char *holder_kind, const char *holder_id, const char *package_id, const char *version, char out_pin_id[37], bbf_error *err) {
    (void)s;
    (void)sc;
    (void)holder_kind;
    (void)holder_id;
    (void)package_id;
    (void)version;
    if (out_pin_id) out_pin_id[0] = 0;
    return NI("bbf_pin_add_verified");
}

int bbf_pin_release(bbf_store *s, const bbf_scope *sc, const char *pin_id, bbf_error *err) {
    (void)s;
    (void)sc;
    (void)pin_id;
    (void)err;
    return NI("bbf_pin_release");
}

char *bbf_pin_list_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    (void)s;
    (void)sc;
    (void)err;
    NI("bbf_pin_list_json");
    return NULL;
}

int bbf_store_package_referenced(const bbf_store_config *cfg, const char *package_id, const char *version, int *count, bbf_error *err) {
    (void)cfg;
    (void)package_id;
    (void)version;
    (void)count;
    (void)err;
    if (count) *count = 0;
    return NI("bbf_store_package_referenced");
}

char *bbf_ws_setting_get(bbf_store *s, const char *key, const char *def) {
    (void)s;
    (void)key;
    (void)def;
    return NULL;
}

int bbf_ws_setting_set(bbf_store *s, const char *key, const char *value, bbf_error *err) {
    (void)s;
    (void)key;
    (void)value;
    (void)err;
    return NI("bbf_ws_setting_set");
}

int bbf_store_backup(bbf_store *s, const char *dest_path , bbf_error *err) {
    (void)s;
    (void)dest_path;
    (void)err;
    return NI("bbf_store_backup");
}

int bbf_store_restore(const bbf_store_config *cfg, const char *workspace_id, const char *backup_path, bbf_error *err) {
    (void)cfg;
    (void)workspace_id;
    (void)backup_path;
    (void)err;
    return NI("bbf_store_restore");
}

char *bbf_store_rollback_plan_json(const bbf_store_config *cfg, const char *workspace_id, int target_version, bbf_error *err) {
    (void)cfg;
    (void)workspace_id;
    (void)target_version;
    (void)err;
    NI("bbf_store_rollback_plan_json");
    return NULL;
}

int bbf_store_downgrade(const bbf_store_config *cfg, const char *workspace_id, int target_version, bbf_error *err) {
    (void)cfg;
    (void)workspace_id;
    (void)target_version;
    (void)err;
    return NI("bbf_store_downgrade");
}
