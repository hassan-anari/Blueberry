/* PROPOSED public form (include/bbf/bbf_storage_revision.h, PH03-W02-I01; not native contract 1.5.0) of the
 * storage-private revision API (src/storage/bb_stg_revision.c). Adds only the size gates and out-parameter clearing of
 * the 1.5.0 conventions; no behaviour is added or changed here. Owner: C-STORAGE. */
#include "bbf/bbf_storage_revision.h"
#include "bb_storage_sync.h"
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

int bbf_entity_revision_state(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const bbf_rev_ref *ref,
                              char out_state[16], bbf_error *err) {
    if (out_state) out_state[0] = 0;
    if (NEED(ref)) return ARG("bbf_entity_revision_state");
    return bb_entity_revision_state(s, sc, kind, id, ref->rev, ref->sha256, out_state, err);
}

char *bbf_entity_revision_get_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const bbf_rev_ref *ref,
                                   bbf_error *err) {
    if (NEED(ref)) { ARG("bbf_entity_revision_get_json"); return NULL; }
    return bb_entity_revision_get_json(s, sc, kind, id, ref->rev, ref->sha256, err);
}

char *bbf_entity_history_ex_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err) {
    return bb_entity_history_ex_json(s, sc, kind, id, err);
}

int bbf_entity_head_check(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const bbf_rev_ref *expect,
                          bbf_rev_ref *out_head, bbf_error *err) {
    bb_rev_ref h;
    int rc;
    if (BAD(out_head)) return ARG("bbf_entity_head_check");
    ref_clear(out_head);
    if (NEED(expect)) return ARG("bbf_entity_head_check");
    memset(&h, 0, sizeof h);
    rc = bb_entity_head_check(s, sc, kind, id, expect->rev, expect->sha256, &h, err);
    if (h.rev) ref_out(out_head, &h);
    return rc;
}

int bbf_entity_restore(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const bbf_rev_ref *source,
                       const bbf_rev_ref *base, const char *actor, bbf_rev_ref *out, char out_op_id[37], bbf_error *err) {
    bb_rev_ref r;
    int rc;
    if (out_op_id) out_op_id[0] = 0;
    if (BAD(out)) return ARG("bbf_entity_restore");
    ref_clear(out);
    if (NEED(source) || NEED(base)) return ARG("bbf_entity_restore");
    memset(&r, 0, sizeof r);
    rc = bb_entity_restore(s, sc, kind, id, source->rev, source->sha256, base->rev, base->sha256, actor, &r, out_op_id, err);
    if (rc == BBF_OK) ref_out(out, &r);
    else if (out_op_id) out_op_id[0] = 0;
    return rc;
}

int bbf_entity_undo(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const bbf_rev_ref *applied,
                    const bbf_rev_ref *expect_prev, const char *actor, bbf_rev_ref *out, char out_op_id[37], bbf_error *err) {
    bb_rev_ref r;
    int rc;
    if (out_op_id) out_op_id[0] = 0;
    if (BAD(out)) return ARG("bbf_entity_undo");
    ref_clear(out);
    if (NEED(applied) || BAD(expect_prev)) return ARG("bbf_entity_undo");
    memset(&r, 0, sizeof r);
    rc = bb_entity_undo(s, sc, kind, id, applied->rev, applied->sha256, expect_prev ? expect_prev->rev : 0,
                        expect_prev ? expect_prev->sha256 : NULL, actor, &r, out_op_id, err);
    if (rc == BBF_OK) ref_out(out, &r);
    else if (out_op_id) out_op_id[0] = 0;
    return rc;
}
