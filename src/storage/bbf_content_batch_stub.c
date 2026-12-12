/* Stub configuration of the ENGINEERING CANDIDATE include/bbf/bbf_content_batch.h (PH03-W06-I01, N-14..N-16). Compiled
 * only without a SQLite target (BB_FETCH_DEPS=OFF): every function is BBF_E_NOT_IMPLEMENTED, owned results NULL,
 * out-parameters cleared (stub parity, as bbf_content_policy_stub.c). */
#include "bbf/bbf_content_batch.h"
#include <string.h>

#define NI(fn) bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", fn " is not available in the stub configuration")

int bbf_content_create_staged_batch(bbf_store *s, const bbf_scope *sc, const bbf_content_batch *b, char (*out_ids)[37],
                                    bbf_content_batch_result *out, bbf_error *err) {
    size_t i;
    (void)s; (void)sc;
    if (out && out->abi == 1 && out->size >= sizeof *out) {
        out->created = 0; out->failed_index = -1; out->plan_id[0] = 0;
        BBF_STRUCT_INIT_HEADER(out->plan_ref, bbf_rev_ref, 1);
    }
    if (b && out_ids && b->n <= BBF_CONTENT_BATCH_MAX) for (i = 0; i < b->n; i++) out_ids[i][0] = 0;
    return NI("bbf_content_create_staged_batch");
}
int bbf_plan_approve(bbf_store *s, const bbf_scope *sc, const char *plan_id, const bbf_rev_ref *displayed, const char *approver,
                     char out_approval_id[37], bbf_error *err) {
    (void)s; (void)sc; (void)plan_id; (void)displayed; (void)approver;
    if (out_approval_id) out_approval_id[0] = 0;
    return NI("bbf_plan_approve");
}
char *bbf_plan_approval_state_json(bbf_store *s, const bbf_scope *sc, const char *plan_id, bbf_error *err) {
    (void)s; (void)sc; (void)plan_id; NI("bbf_plan_approval_state_json"); return NULL;
}
char *bbf_board_snapshot_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    (void)s; (void)sc; NI("bbf_board_snapshot_json"); return NULL;
}
int bbf_board_digest(bbf_store *s, const bbf_scope *sc, char out[65], int64_t *heads, bbf_error *err) {
    (void)s; (void)sc;
    if (out) out[0] = 0;
    if (heads) *heads = 0;
    return NI("bbf_board_digest");
}
