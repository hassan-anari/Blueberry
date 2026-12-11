/* ENGINEERING CANDIDATE public form (include/bbf/bbf_content_policy.h, PH03-W04-I01; not native contract 1.5.0) of the
 * storage-private Content Domain policy API (src/storage/bb_stg_policy.c, N-7..N-13). Adds only the size/abi gates and
 * out-parameter clearing of the 1.5.0 conventions; no behaviour, authority or policy is added or changed here. */
#include "bbf/bbf_content_policy.h"
#include "bb_stg_policy.h"
#include <stdio.h>
#include <string.h>

#define BAD(p) ((p) && ((p)->abi != BBF_STORAGE_SYNC_ABI || (p)->size < (uint32_t)sizeof(bbf_rev_ref)))
#define NEED(p) (!(p) || BAD(p))
#define ARG(what) bbf_err(err, BBF_E_ARG, "storage", what ": bbf_rev_ref abi must be 1 and size >= the v1 layout")

static void ref_clear(bbf_rev_ref *o) {
    if (o) { o->rev = 0; memset(o->sha256, 0, sizeof o->sha256); }
}
static void ref_out(bbf_rev_ref *o, const bb_rev_ref *r) {
    if (o) { o->rev = r->rev; snprintf(o->sha256, sizeof o->sha256, "%s", r->sha256); }
}

char *bbf_content_stage_check_json(bbf_store *s, const bbf_scope *sc, const char *content_id, const bbf_rev_ref *base,
                                   const char *to_stage, bbf_error *err) {
    if (NEED(base)) { ARG("bbf_content_stage_check_json"); return NULL; }
    return bb_content_stage_check_json(s, sc, content_id, base->rev, base->sha256, to_stage, err);
}

int bbf_content_stage_set(bbf_store *s, const bbf_scope *sc, const char *content_id, const bbf_rev_ref *base,
                          const char *to_stage, bbf_rev_ref *out, char out_op_id[37], bbf_error *err) {
    bb_rev_ref r;
    int rc;
    if (out_op_id) out_op_id[0] = 0;
    if (BAD(out)) return ARG("bbf_content_stage_set");
    ref_clear(out);
    if (NEED(base)) return ARG("bbf_content_stage_set");
    memset(&r, 0, sizeof r);
    rc = bb_content_stage_set(s, sc, content_id, base->rev, base->sha256, to_stage, &r, out_op_id, err);
    if (rc == BBF_OK) ref_out(out, &r);
    else if (out_op_id) out_op_id[0] = 0;
    return rc;
}

int bbf_content_approve(bbf_store *s, const bbf_scope *sc, const char *content_id, const bbf_rev_ref *displayed,
                        const char *approver, bbf_rev_ref *out, char out_approval_id[37], char out_op_id[37], bbf_error *err) {
    bb_rev_ref r;
    int rc;
    if (out_op_id) out_op_id[0] = 0;
    if (out_approval_id) out_approval_id[0] = 0;
    if (BAD(out)) return ARG("bbf_content_approve");
    ref_clear(out);
    if (NEED(displayed)) return ARG("bbf_content_approve");
    memset(&r, 0, sizeof r);
    rc = bb_content_approve(s, sc, content_id, displayed->rev, displayed->sha256, approver, &r, out_approval_id, out_op_id, err);
    if (rc == BBF_OK) ref_out(out, &r);
    else {
        if (out_op_id) out_op_id[0] = 0;
        if (out_approval_id) out_approval_id[0] = 0;
    }
    return rc;
}

int bbf_content_create_staged(bbf_store *s, const bbf_scope *sc, const char *data_json, const char *to_stage, char out_id[37],
                              bbf_rev_ref *out, bbf_error *err) {
    bb_rev_ref r;
    int rc;
    if (out_id) out_id[0] = 0;
    if (BAD(out)) return ARG("bbf_content_create_staged");
    ref_clear(out);
    memset(&r, 0, sizeof r);
    rc = bb_content_create_staged(s, sc, data_json, to_stage, out_id, &r, err);
    if (rc == BBF_OK) ref_out(out, &r);
    else if (out_id) out_id[0] = 0;
    return rc;
}

char *bbf_content_approval_state_json(bbf_store *s, const bbf_scope *sc, const char *content_id, bbf_error *err) {
    return bb_content_approval_state_json(s, sc, content_id, err);
}

int bbf_store_set_authority(bbf_store *s, const char *role, int live, const char *account_id, int64_t as_of_ms, bbf_error *err) {
    return bb_store_set_authority(s, role, live, account_id, as_of_ms, err);
}

char *bbf_store_get_authority(bbf_store *s, bbf_error *err) { return bb_store_authority_json(s, err); }

int bbf_store_authority_reclaim_local(bbf_store *s, const char *account_id, const char *device_id, int user_consent, bbf_error *err) {
    return bb_store_authority_reclaim_local(s, account_id, device_id, user_consent, err);
}

char *bbf_brief_duplicates_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) { return bb_brief_duplicates_json(s, sc, err); }
