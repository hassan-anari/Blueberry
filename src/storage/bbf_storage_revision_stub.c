/* Stub configuration of the PROPOSED include/bbf/bbf_storage_revision.h (PH03-W02-I01). Compiled only without a SQLite
 * target (BB_FETCH_DEPS=OFF): every function is BBF_E_NOT_IMPLEMENTED, owned results NULL, out-parameters cleared. */
#include "bbf/bbf_storage_revision.h"
#include <string.h>

#define NI(fn) bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", fn " is not available in the stub configuration")
static void rclr(bbf_rev_ref *o) { if (o && o->abi == 1 && o->size >= sizeof *o) { o->rev = 0; memset(o->sha256, 0, sizeof o->sha256); } }

int bbf_entity_revision_state(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const bbf_rev_ref *ref,
                              char out_state[16], bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; (void)ref; if (out_state) out_state[0] = 0; return NI("bbf_entity_revision_state");
}
char *bbf_entity_revision_get_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const bbf_rev_ref *ref,
                                   bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; (void)ref; NI("bbf_entity_revision_get_json"); return NULL;
}
char *bbf_entity_history_ex_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; NI("bbf_entity_history_ex_json"); return NULL;
}
int bbf_entity_head_check(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const bbf_rev_ref *expect,
                          bbf_rev_ref *out_head, bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; (void)expect; rclr(out_head); return NI("bbf_entity_head_check");
}
int bbf_entity_restore(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const bbf_rev_ref *source,
                       const bbf_rev_ref *base, const char *actor, bbf_rev_ref *out, char out_op_id[37], bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; (void)source; (void)base; (void)actor; rclr(out); if (out_op_id) out_op_id[0] = 0;
    return NI("bbf_entity_restore");
}
int bbf_entity_undo(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const bbf_rev_ref *applied,
                    const bbf_rev_ref *expect_prev, const char *actor, bbf_rev_ref *out, char out_op_id[37], bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; (void)applied; (void)expect_prev; (void)actor; rclr(out); if (out_op_id) out_op_id[0] = 0;
    return NI("bbf_entity_undo");
}
