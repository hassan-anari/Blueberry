/* ENGINEERING CANDIDATE public form (include/bbf/bbf_content_batch.h, PH03-W06-I01 N-14..N-16; not native contract 1.5.0)
 * of the storage-private atomic plan application and exact local plan approval (bb_stg_batch.c). Adds only the size/abi
 * gates and out-parameter clearing of the 1.5.0 conventions; no behaviour, authority or policy is added here. */
#include "bbf/bbf_content_batch.h"
#include "bb_stg_batch.h"
#include <stdio.h>
#include <string.h>

/* PH03-W06-I03: the public bounds equal the private ones (compile-time) */
typedef char bbf_batch_bounds_agree[(BBF_BATCH_EXPECT_MAX == BB_BATCH_EXPECT_MAX && BBF_BOARD_MAX == BB_BATCH_BOARD_MAX &&
                                     BBF_CONTENT_BATCH_MAX == BB_BATCH_MAX) ? 1 : -1];

#define GATE(p, T) ((p) && ((p)->abi != 1 || (p)->size < (uint32_t)sizeof(T)))

static void res_clear(bbf_content_batch_result *o) {
    if (!o) return;
    o->created = 0;
    o->failed_index = -1;
    o->plan_id[0] = 0;
    BBF_STRUCT_INIT_HEADER(o->plan_ref, bbf_rev_ref, 1);
}

int bbf_content_create_staged_batch(bbf_store *s, const bbf_scope *sc, const bbf_content_batch *b, char (*out_ids)[37],
                                    bbf_content_batch_result *out, bbf_error *err) {
    bb_batch_in in;
    bb_batch_out o;
    bb_batch_expect *x = NULL;
    size_t i;
    int rc;
    if (GATE(out, bbf_content_batch_result)) return bbf_err(err, BBF_E_ARG, "storage", "bbf_content_batch_result: abi must be 1 and size >= the v1 layout");
    res_clear(out);
    if (b && out_ids && b->n <= BBF_CONTENT_BATCH_MAX) for (i = 0; i < b->n; i++) out_ids[i][0] = 0;
    if (!b || GATE(b, bbf_content_batch)) return bbf_err(err, BBF_E_ARG, "storage", "bbf_content_batch: abi must be 1 and size >= the v1 layout");
    if (b->plan_base && GATE(b->plan_base, bbf_rev_ref)) return bbf_err(err, BBF_E_ARG, "storage", "plan_base: bbf_rev_ref abi must be 1 and size >= the v1 layout");
    if (b->plan_id && b->plan_id[0] && !b->plan_base) return bbf_err(err, BBF_E_ARG, "storage", "batch_invalid: plan_id needs plan_base");
    if (b->nexpect && !b->expect) return bbf_err(err, BBF_E_ARG, "storage", "batch_invalid: expected heads");
    if (b->nexpect > BB_BATCH_EXPECT_MAX)   /* never truncated */
        return bbf_err(err, BBF_E_STATE, "storage", "board_too_large: %lu expected heads; a plan application is limited to %d board records",
                       (unsigned long)b->nexpect, BB_BATCH_BOARD_MAX);
    memset(&in, 0, sizeof in);
    if (b->nexpect) {
        x = (bb_batch_expect *)bbf_alloc(b->nexpect * sizeof *x);
        if (!x) return bbf_err(err, BBF_E_INTERNAL, "storage", "batch expectations");
        for (i = 0; i < b->nexpect; i++) { x[i].kind = b->expect[i].kind; x[i].id = b->expect[i].id; x[i].rev = b->expect[i].rev; x[i].sha256 = b->expect[i].sha256; }
    }
    in.n = b->n; in.data_json = b->data_json; in.slot_dates = b->slot_dates; in.to_stage = b->to_stage;
    in.nexpect = b->nexpect; in.expect = x;
    in.plan_id = b->plan_id;
    in.plan_base_rev = b->plan_base ? b->plan_base->rev : 0;
    in.plan_base_sha256 = b->plan_base ? b->plan_base->sha256 : NULL;
    in.plan_data_json = b->plan_data_json;
    in.plan_approval_id = b->plan_approval_id;
    in.board_digest = b->board_digest;
    rc = bb_content_create_staged_batch(s, sc, &in, out_ids, &o, err);
    bbf_free(x);
    if (out) {
        out->failed_index = o.failed_index;
        if (rc == BBF_OK) {
            out->created = o.created;
            snprintf(out->plan_id, sizeof out->plan_id, "%s", o.plan_id);
            out->plan_ref.rev = o.plan_ref.rev;
            snprintf(out->plan_ref.sha256, sizeof out->plan_ref.sha256, "%s", o.plan_ref.sha256);
        }
    }
    return rc;
}

int bbf_plan_approve(bbf_store *s, const bbf_scope *sc, const char *plan_id, const bbf_rev_ref *displayed, const char *approver,
                     char out_approval_id[37], bbf_error *err) {
    if (out_approval_id) out_approval_id[0] = 0;
    if (!displayed || GATE(displayed, bbf_rev_ref)) return bbf_err(err, BBF_E_ARG, "storage", "bbf_plan_approve: bbf_rev_ref abi must be 1 and size >= the v1 layout");
    return bb_plan_approve(s, sc, plan_id, displayed->rev, displayed->sha256, approver, out_approval_id, err);
}

char *bbf_plan_approval_state_json(bbf_store *s, const bbf_scope *sc, const char *plan_id, bbf_error *err) {
    return bb_plan_approval_state_json(s, sc, plan_id, err);
}

char *bbf_board_snapshot_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) { return bb_board_snapshot_json(s, sc, err); }
int bbf_board_digest(bbf_store *s, const bbf_scope *sc, char out[65], int64_t *heads, bbf_error *err) {
    return bb_board_digest(s, sc, out, heads, err);
}
