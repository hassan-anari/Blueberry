/* Stub configuration of include/bbf/bbf_storage_sync.h (native contract 1.4.0, OD-1/OD-4; CR-C-P03-01 §1.5). Owner:
 * C-STORAGE. Compiled only without a SQLite target (BB_FETCH_DEPS=OFF): every function is BBF_E_NOT_IMPLEMENTED, owned
 * results are NULL with err set (module "storage", message naming the function), out-parameters are cleared, nothing is
 * allocated, never success. */
#include "bbf/bbf_storage_sync.h"
#include <string.h>

#define NI(fn) bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", fn " is not available in the stub configuration")
#define C37(x) do { if (x) (x)[0] = 0; } while (0)
static void rclr(bbf_rev_ref *o) { if (o && o->abi == 1 && o->size >= sizeof *o) { o->rev = 0; memset(o->sha256, 0, sizeof o->sha256); } }
static void pclr(bbf_pull_stats *o) { if (o && o->abi == 1 && o->size >= sizeof *o) o->applied = o->unchanged = o->cached = o->quarantined = 0; }

int bbf_entity_create(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const char *data_json, char out_id[37],
                      bbf_rev_ref *out, char out_op_id[37], bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; (void)data_json; C37(out_id); C37(out_op_id); rclr(out); return NI("bbf_entity_create");
}
int bbf_entity_update(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev, const char *base_sha256,
                      const char *data_json, bbf_rev_ref *out, char out_op_id[37], bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; (void)base_rev; (void)base_sha256; (void)data_json; C37(out_op_id); rclr(out);
    return NI("bbf_entity_update");
}
int bbf_entity_delete(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev, const char *base_sha256,
                      char out_op_id[37], bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; (void)base_rev; (void)base_sha256; C37(out_op_id); return NI("bbf_entity_delete");
}
char *bbf_entity_get_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; NI("bbf_entity_get_json"); return NULL;
}
char *bbf_entity_list_json(bbf_store *s, const bbf_scope *sc, const char *kind, int include_deleted, bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)include_deleted; NI("bbf_entity_list_json"); return NULL;
}
char *bbf_entity_history_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; NI("bbf_entity_history_json"); return NULL;
}
int bbf_autosave_save(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev, const char *base_sha256,
                      const char *data_json, bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; (void)base_rev; (void)base_sha256; (void)data_json; return NI("bbf_autosave_save");
}
int bbf_autosave_commit(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_rev_ref *out, char out_op_id[37],
                        bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; C37(out_op_id); rclr(out); return NI("bbf_autosave_commit");
}
int bbf_autosave_discard(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; return NI("bbf_autosave_discard");
}
char *bbf_autosave_list_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) { (void)s; (void)sc; NI("bbf_autosave_list_json"); return NULL; }
int bbf_workspace_rename(bbf_store *s, const bbf_scope *sc, int64_t base_rev, const char *name, bbf_rev_ref *out, char out_op_id[37],
                         bbf_error *err) {
    (void)s; (void)sc; (void)base_rev; (void)name; C37(out_op_id); rclr(out); return NI("bbf_workspace_rename");
}
int bbf_workspace_set_archived(bbf_store *s, int archived, bbf_error *err) { (void)s; (void)archived; return NI("bbf_workspace_set_archived"); }
int bbf_brand_set_archived(bbf_store *s, const bbf_scope *sc, int archived, bbf_rev_ref *out, char out_op_id[37], bbf_error *err) {
    (void)s; (void)sc; (void)archived; C37(out_op_id); rclr(out); return NI("bbf_brand_set_archived");
}
char *bbf_brand_list_json(bbf_store *s, bbf_error *err) { (void)s; NI("bbf_brand_list_json"); return NULL; }
int bbf_selection_set(const bbf_store_config *cfg, const char *workspace_id, const char *brand_id, bbf_error *err) {
    (void)cfg; (void)workspace_id; (void)brand_id; return NI("bbf_selection_set");
}
int bbf_selection_restore(const bbf_store_config *cfg, char out_workspace_id[37], char out_brand_id[37], int *fell_back, bbf_error *err) {
    (void)cfg; C37(out_workspace_id); C37(out_brand_id); if (fell_back) *fell_back = 0; return NI("bbf_selection_restore");
}
char *bbf_sync_state_json(bbf_store *s, bbf_error *err) { (void)s; NI("bbf_sync_state_json"); return NULL; }
int bbf_sync_link(bbf_store *s, const char *account_id, const char *tenant_id, const char *device_id, bbf_error *err) {
    (void)s; (void)account_id; (void)tenant_id; (void)device_id; return NI("bbf_sync_link");
}
int bbf_sync_pause(bbf_store *s, const char *reason, bbf_error *err) { (void)s; (void)reason; return NI("bbf_sync_pause"); }
int bbf_sync_resume(bbf_store *s, const char *account_id, bbf_error *err) { (void)s; (void)account_id; return NI("bbf_sync_resume"); }
int bbf_sync_account_check(bbf_store *s, const char *account_id, bbf_error *err) { (void)s; (void)account_id; return NI("bbf_sync_account_check"); }
int bbf_sync_logout(bbf_store *s, bbf_error *err) { (void)s; return NI("bbf_sync_logout"); }
char *bbf_sync_push_begin(bbf_store *s, const bbf_scope *sc, int64_t now_ms, int max_ops, bbf_error *err) {
    (void)s; (void)sc; (void)now_ms; (void)max_ops; NI("bbf_sync_push_begin"); return NULL;
}
int bbf_sync_push_result(bbf_store *s, const bbf_scope *sc, const char *op_id, const char *result_json, int64_t now_ms,
                         int64_t retry_at_ms, char out_state[16], bbf_error *err) {
    (void)s; (void)sc; (void)op_id; (void)result_json; (void)now_ms; (void)retry_at_ms; if (out_state) out_state[0] = 0;
    return NI("bbf_sync_push_result");
}
int bbf_outbox_ack_exact(bbf_store *s, const bbf_scope *sc, const char *op_id, int64_t acked_rev, const char *acked_sha256,
                         int64_t server_seq, bbf_error *err) {
    (void)s; (void)sc; (void)op_id; (void)acked_rev; (void)acked_sha256; (void)server_seq; return NI("bbf_outbox_ack_exact");
}
char *bbf_sync_reconcile_request(bbf_store *s, const bbf_scope *sc, bbf_error *err) { (void)s; (void)sc; NI("bbf_sync_reconcile_request"); return NULL; }
int bbf_sync_reconcile_result(bbf_store *s, const bbf_scope *sc, const char *op_id, const char *result_json, char out_state[16],
                              bbf_error *err) {
    (void)s; (void)sc; (void)op_id; (void)result_json; if (out_state) out_state[0] = 0; return NI("bbf_sync_reconcile_result");
}
char *bbf_conflict_list_json(bbf_store *s, const bbf_scope *sc, int include_resolved, bbf_error *err) {
    (void)s; (void)sc; (void)include_resolved; NI("bbf_conflict_list_json"); return NULL;
}
int bbf_conflict_resolve(bbf_store *s, const bbf_scope *sc, const char *conflict_id, const char *resolution, const char *data_json,
                         bbf_rev_ref *out, char out_op_id[37], bbf_error *err) {
    (void)s; (void)sc; (void)conflict_id; (void)resolution; (void)data_json; C37(out_op_id); rclr(out); return NI("bbf_conflict_resolve");
}
int bbf_sync_cache_entity(bbf_store *s, const char *entity_json, bbf_error *err) { (void)s; (void)entity_json; return NI("bbf_sync_cache_entity"); }
int bbf_outbox_unblock(bbf_store *s, const bbf_scope *sc, const char *op_id, bbf_error *err) { (void)s; (void)sc; (void)op_id; return NI("bbf_outbox_unblock"); }
int bbf_sync_apply_changes(bbf_store *s, const char *page_json, bbf_pull_stats *out, bbf_error *err) {
    (void)s; (void)page_json; pclr(out); return NI("bbf_sync_apply_changes");
}
int bbf_sync_snapshot_begin(bbf_store *s, bbf_error *err) { (void)s; return NI("bbf_sync_snapshot_begin"); }
int bbf_sync_apply_snapshot_page(bbf_store *s, const char *page_json, bbf_pull_stats *out, bbf_error *err) {
    (void)s; (void)page_json; pclr(out); return NI("bbf_sync_apply_snapshot_page");
}
int bbf_sync_snapshot_finish(bbf_store *s, int64_t watermark, const char *cursor, bbf_error *err) {
    (void)s; (void)watermark; (void)cursor; return NI("bbf_sync_snapshot_finish");
}
int bbf_sync_quarantine_retry(bbf_store *s, int *applied, bbf_error *err) { (void)s; if (applied) *applied = 0; return NI("bbf_sync_quarantine_retry"); }
char *bbf_sync_quarantine_list_json(bbf_store *s, bbf_error *err) { (void)s; NI("bbf_sync_quarantine_list_json"); return NULL; }
int bbf_purge_tombstoned_payloads(bbf_store *s, int64_t cutoff_ms, int *purged, bbf_error *err) {
    (void)s; (void)cutoff_ms; if (purged) *purged = 0; return NI("bbf_purge_tombstoned_payloads");
}
int bbf_approval_grant_ref(bbf_store *s, const bbf_scope *sc, const char *content_id, const bbf_rev_ref *ref, const char *approver,
                           char out_id[37], bbf_error *err) {
    (void)s; (void)sc; (void)content_id; (void)ref; (void)approver; C37(out_id); return NI("bbf_approval_grant_ref");
}
int bbf_approval_check_ref(bbf_store *s, const bbf_scope *sc, const char *approval_id, bbf_rev_ref *out_bound, bbf_error *err) {
    (void)s; (void)sc; (void)approval_id; rclr(out_bound); return NI("bbf_approval_check_ref");
}

/* PH03-W02-I02 storage-private authority entry used by the composition root (src/app/bbf_app_online.c) */
int bb_store_set_authority(bbf_store *s, const char *role, int live, const char *account_id, int64_t as_of_ms, bbf_error *err);
int bb_store_set_authority(bbf_store *s, const char *role, int live, const char *account_id, int64_t as_of_ms, bbf_error *err) {
    (void)s; (void)role; (void)live; (void)account_id; (void)as_of_ms; return NI("bb_store_set_authority");
}
