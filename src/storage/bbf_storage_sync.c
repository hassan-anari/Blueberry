/* Public storage sync API (include/bbf/bbf_storage_sync.h, native contract 1.4.0, OD-1 + OD-4). Owner: C-STORAGE.
 * Each bbf_<x> is the 1:1 rename of the storage-private bb_<x> (src/storage/bb_storage_sync.h, normative behaviour) plus
 * the CR-C-P03-01 §1.2 adoption step: size-gated bbf_rev_ref / bbf_pull_stats (abi 1, size >= v1, fields written only
 * within size) and out-parameters cleared on every path. No behaviour is added or changed here. */
#include "bbf/bbf_storage_sync.h"
#include "bb_storage_sync.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define GATE(p, T) ((p) && ((p)->abi != BBF_STORAGE_SYNC_ABI || (p)->size < (uint32_t)sizeof(T)))
#define ARG(what) bbf_err(err, BBF_E_ARG, "storage", what ": abi must be 1 and size >= the v1 layout")
#define CLR37(x) do { if (x) (x)[0] = 0; } while (0)

static void ref_clear(bbf_rev_ref *o) {
    if (!o) return;
    o->rev = 0;
    memset(o->sha256, 0, sizeof o->sha256);
}
static void ref_out(bbf_rev_ref *o, const bb_rev_ref *r) {
    if (!o) return;
    o->rev = r->rev;
    snprintf(o->sha256, sizeof o->sha256, "%s", r->sha256);
}
static void stats_clear(bbf_pull_stats *o) {
    if (o) o->applied = o->unchanged = o->cached = o->quarantined = 0;
}
static void stats_out(bbf_pull_stats *o, const bb_pull_stats *p) {
    if (!o) return;
    o->applied = p->applied; o->unchanged = p->unchanged; o->cached = p->cached; o->quarantined = p->quarantined;
}

int bbf_entity_create(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const char *data_json, char out_id[37],
                      bbf_rev_ref *out, char out_op_id[37], bbf_error *err) {
    bb_rev_ref r;
    int rc;
    CLR37(out_id); CLR37(out_op_id);
    if (GATE(out, bbf_rev_ref)) return ARG("bbf_rev_ref");
    ref_clear(out);
    memset(&r, 0, sizeof r);
    rc = bb_entity_create(s, sc, kind, id, data_json, out_id, &r, out_op_id, err);
    if (rc == BBF_OK) ref_out(out, &r);
    else { CLR37(out_id); CLR37(out_op_id); }
    return rc;
}

int bbf_entity_update(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev, const char *base_sha256,
                      const char *data_json, bbf_rev_ref *out, char out_op_id[37], bbf_error *err) {
    bb_rev_ref r;
    int rc;
    CLR37(out_op_id);
    if (GATE(out, bbf_rev_ref)) return ARG("bbf_rev_ref");
    ref_clear(out);
    memset(&r, 0, sizeof r);
    rc = bb_entity_update(s, sc, kind, id, base_rev, base_sha256, data_json, &r, out_op_id, err);
    if (rc == BBF_OK) ref_out(out, &r);
    else CLR37(out_op_id);
    return rc;
}

int bbf_entity_delete(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev, const char *base_sha256,
                      char out_op_id[37], bbf_error *err) {
    int rc;
    CLR37(out_op_id);
    rc = bb_entity_delete(s, sc, kind, id, base_rev, base_sha256, out_op_id, err);
    if (rc) CLR37(out_op_id);
    return rc;
}

char *bbf_entity_get_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err) {
    return bb_entity_get_json(s, sc, kind, id, err);
}
char *bbf_entity_list_json(bbf_store *s, const bbf_scope *sc, const char *kind, int include_deleted, bbf_error *err) {
    return bb_entity_list_json(s, sc, kind, include_deleted, err);
}
char *bbf_entity_history_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err) {
    return bb_entity_history_json(s, sc, kind, id, err);
}

int bbf_autosave_save(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev, const char *base_sha256,
                      const char *data_json, bbf_error *err) {
    return bb_autosave_save(s, sc, kind, id, base_rev, base_sha256, data_json, err);
}
int bbf_autosave_commit(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_rev_ref *out, char out_op_id[37],
                        bbf_error *err) {
    bb_rev_ref r;
    int rc;
    CLR37(out_op_id);
    if (GATE(out, bbf_rev_ref)) return ARG("bbf_rev_ref");
    ref_clear(out);
    memset(&r, 0, sizeof r);
    rc = bb_autosave_commit(s, sc, kind, id, &r, out_op_id, err);
    if (rc == BBF_OK) ref_out(out, &r);
    else CLR37(out_op_id);
    return rc;
}
int bbf_autosave_discard(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err) {
    return bb_autosave_discard(s, sc, kind, id, err);
}
char *bbf_autosave_list_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) { return bb_autosave_list_json(s, sc, err); }

int bbf_workspace_rename(bbf_store *s, const bbf_scope *sc, int64_t base_rev, const char *name, bbf_rev_ref *out, char out_op_id[37],
                         bbf_error *err) {
    bb_rev_ref r;
    int rc;
    CLR37(out_op_id);
    if (GATE(out, bbf_rev_ref)) return ARG("bbf_rev_ref");
    ref_clear(out);
    memset(&r, 0, sizeof r);
    rc = bb_workspace_rename(s, sc, base_rev, name, &r, out_op_id, err);
    if (rc == BBF_OK) ref_out(out, &r);
    else CLR37(out_op_id);
    return rc;
}
int bbf_workspace_set_archived(bbf_store *s, int archived, bbf_error *err) { return bb_workspace_set_archived(s, archived, err); }
int bbf_brand_set_archived(bbf_store *s, const bbf_scope *sc, int archived, bbf_rev_ref *out, char out_op_id[37], bbf_error *err) {
    bb_rev_ref r;
    int rc;
    CLR37(out_op_id);
    if (GATE(out, bbf_rev_ref)) return ARG("bbf_rev_ref");
    ref_clear(out);
    memset(&r, 0, sizeof r);
    rc = bb_brand_set_archived(s, sc, archived, &r, out_op_id, err);
    if (rc == BBF_OK) ref_out(out, &r);
    else CLR37(out_op_id);
    return rc;
}
char *bbf_brand_list_json(bbf_store *s, bbf_error *err) { return bb_brand_list_json(s, err); }
int bbf_selection_set(const bbf_store_config *cfg, const char *workspace_id, const char *brand_id, bbf_error *err) {
    return bb_selection_set(cfg, workspace_id, brand_id, err);
}
int bbf_selection_restore(const bbf_store_config *cfg, char out_workspace_id[37], char out_brand_id[37], int *fell_back, bbf_error *err) {
    int rc;
    CLR37(out_workspace_id); CLR37(out_brand_id);
    if (fell_back) *fell_back = 0;
    rc = bb_selection_restore(cfg, out_workspace_id, out_brand_id, fell_back, err);
    if (rc) { CLR37(out_workspace_id); CLR37(out_brand_id); if (fell_back) *fell_back = 0; }
    return rc;
}

char *bbf_sync_state_json(bbf_store *s, bbf_error *err) { return bb_sync_state_json(s, err); }
int bbf_sync_link(bbf_store *s, const char *account_id, const char *tenant_id, const char *device_id, bbf_error *err) {
    return bb_sync_link(s, account_id, tenant_id, device_id, err);
}
int bbf_sync_pause(bbf_store *s, const char *reason, bbf_error *err) { return bb_sync_pause(s, reason, err); }
int bbf_sync_resume(bbf_store *s, const char *account_id, bbf_error *err) { return bb_sync_resume(s, account_id, err); }
int bbf_sync_account_check(bbf_store *s, const char *account_id, bbf_error *err) { return bb_sync_account_check(s, account_id, err); }
int bbf_sync_logout(bbf_store *s, bbf_error *err) { return bb_sync_logout(s, err); }

char *bbf_sync_push_begin(bbf_store *s, const bbf_scope *sc, int64_t now_ms, int max_ops, bbf_error *err) {
    return bb_sync_push_begin(s, sc, now_ms, max_ops, err);
}
int bbf_sync_push_result(bbf_store *s, const bbf_scope *sc, const char *op_id, const char *result_json, int64_t now_ms,
                         int64_t retry_at_ms, char out_state[16], bbf_error *err) {
    int rc;
    if (out_state) out_state[0] = 0;
    rc = bb_sync_push_result(s, sc, op_id, result_json, now_ms, retry_at_ms, out_state, err);
    if (rc && out_state) out_state[0] = 0;   /* F-INT-01: cleared on every failure path, COMMIT failure included */
    return rc;
}
int bbf_outbox_ack_exact(bbf_store *s, const bbf_scope *sc, const char *op_id, int64_t acked_rev, const char *acked_sha256,
                         int64_t server_seq, bbf_error *err) {
    return bb_outbox_ack_exact(s, sc, op_id, acked_rev, acked_sha256, server_seq, err);
}
char *bbf_sync_reconcile_request(bbf_store *s, const bbf_scope *sc, bbf_error *err) { return bb_sync_reconcile_request(s, sc, err); }
int bbf_sync_reconcile_result(bbf_store *s, const bbf_scope *sc, const char *op_id, const char *result_json, char out_state[16],
                              bbf_error *err) {
    int rc;
    if (out_state) out_state[0] = 0;
    rc = bb_sync_reconcile_result(s, sc, op_id, result_json, out_state, err);
    if (rc && out_state) out_state[0] = 0;   /* F-INT-01 */
    return rc;
}
char *bbf_conflict_list_json(bbf_store *s, const bbf_scope *sc, int include_resolved, bbf_error *err) {
    return bb_conflict_list_json(s, sc, include_resolved, err);
}
int bbf_conflict_resolve(bbf_store *s, const bbf_scope *sc, const char *conflict_id, const char *resolution, const char *data_json,
                         bbf_rev_ref *out, char out_op_id[37], bbf_error *err) {
    bb_rev_ref r;
    int rc;
    CLR37(out_op_id);
    if (GATE(out, bbf_rev_ref)) return ARG("bbf_rev_ref");
    ref_clear(out);
    memset(&r, 0, sizeof r);
    rc = bb_conflict_resolve(s, sc, conflict_id, resolution, data_json, &r, out_op_id, err);
    if (rc == BBF_OK) ref_out(out, &r);
    else CLR37(out_op_id);
    return rc;
}
int bbf_sync_cache_entity(bbf_store *s, const char *entity_json, bbf_error *err) { return bb_sync_cache_entity(s, entity_json, err); }
int bbf_outbox_unblock(bbf_store *s, const bbf_scope *sc, const char *op_id, bbf_error *err) { return bb_outbox_unblock(s, sc, op_id, err); }

int bbf_sync_apply_changes(bbf_store *s, const char *page_json, bbf_pull_stats *out, bbf_error *err) {
    bb_pull_stats p;
    int rc;
    if (GATE(out, bbf_pull_stats)) return ARG("bbf_pull_stats");
    stats_clear(out);
    memset(&p, 0, sizeof p);
    rc = bb_sync_apply_changes(s, page_json, &p, err);
    if (rc == BBF_OK) stats_out(out, &p);
    return rc;
}
int bbf_sync_snapshot_begin(bbf_store *s, bbf_error *err) { return bb_sync_snapshot_begin(s, err); }
int bbf_sync_apply_snapshot_page(bbf_store *s, const char *page_json, bbf_pull_stats *out, bbf_error *err) {
    bb_pull_stats p;
    int rc;
    if (GATE(out, bbf_pull_stats)) return ARG("bbf_pull_stats");
    stats_clear(out);
    memset(&p, 0, sizeof p);
    rc = bb_sync_apply_snapshot_page(s, page_json, &p, err);
    if (rc == BBF_OK) stats_out(out, &p);
    return rc;
}
int bbf_sync_snapshot_finish(bbf_store *s, int64_t watermark, const char *cursor, bbf_error *err) {
    return bb_sync_snapshot_finish(s, watermark, cursor, err);
}
int bbf_sync_quarantine_retry(bbf_store *s, int *applied, bbf_error *err) {
    int rc;
    if (applied) *applied = 0;
    rc = bb_sync_quarantine_retry(s, applied, err);
    if (rc && applied) *applied = 0;   /* F-INT-01: committed count only */
    return rc;
}
char *bbf_sync_quarantine_list_json(bbf_store *s, bbf_error *err) { return bb_sync_quarantine_list_json(s, err); }

int bbf_purge_tombstoned_payloads(bbf_store *s, int64_t cutoff_ms, int *purged, bbf_error *err) {
    int rc;
    if (purged) *purged = 0;
    rc = bb_purge_tombstoned_payloads(s, cutoff_ms, purged, err);
    if (rc && purged) *purged = 0;   /* F-INT-01: committed count only */
    return rc;
}

int bbf_approval_grant_ref(bbf_store *s, const bbf_scope *sc, const char *content_id, const bbf_rev_ref *ref, const char *approver,
                           char out_id[37], bbf_error *err) {
    CLR37(out_id);
    if (!ref) return bbf_err(err, BBF_E_ARG, "storage", "bbf_approval_grant_ref: ref is required");
    if (GATE(ref, bbf_rev_ref)) return ARG("bbf_rev_ref");
    if (memchr(ref->sha256, 0, sizeof ref->sha256) == NULL) return bbf_err(err, BBF_E_ARG, "storage", "bbf_rev_ref.sha256 is not terminated");
    return bb_approval_grant_ref(s, sc, content_id, ref->rev, ref->sha256, approver, out_id, err);
}
int bbf_approval_check_ref(bbf_store *s, const bbf_scope *sc, const char *approval_id, bbf_rev_ref *out_bound, bbf_error *err) {
    int64_t rev = 0;
    char sha[65] = "";
    int rc;
    if (GATE(out_bound, bbf_rev_ref)) return ARG("bbf_rev_ref");
    ref_clear(out_bound);
    rc = bb_approval_check_ref(s, sc, approval_id, &rev, sha, err);
    if (out_bound && rev > 0) { out_bound->rev = rev; snprintf(out_bound->sha256, sizeof out_bound->sha256, "%s", sha); }
    return rc;
}
