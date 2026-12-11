/* Stub configuration of the ENGINEERING CANDIDATE include/bbf/bbf_content_policy.h (PH03-W04-I01, N-7..N-13). Compiled
 * only without a SQLite target (BB_FETCH_DEPS=OFF): every function is BBF_E_NOT_IMPLEMENTED, owned results NULL,
 * out-parameters cleared (NATIVE_ADMISSION.md §4 stub parity). */
#include "bbf/bbf_content_policy.h"
#include <string.h>

#define NI(fn) bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", fn " is not available in the stub configuration")
static void rclr(bbf_rev_ref *o) { if (o && o->abi == 1 && o->size >= sizeof *o) { o->rev = 0; memset(o->sha256, 0, sizeof o->sha256); } }

char *bbf_content_stage_check_json(bbf_store *s, const bbf_scope *sc, const char *content_id, const bbf_rev_ref *base,
                                   const char *to_stage, bbf_error *err) {
    (void)s; (void)sc; (void)content_id; (void)base; (void)to_stage; NI("bbf_content_stage_check_json"); return NULL;
}
int bbf_content_stage_set(bbf_store *s, const bbf_scope *sc, const char *content_id, const bbf_rev_ref *base,
                          const char *to_stage, bbf_rev_ref *out, char out_op_id[37], bbf_error *err) {
    (void)s; (void)sc; (void)content_id; (void)base; (void)to_stage; rclr(out); if (out_op_id) out_op_id[0] = 0;
    return NI("bbf_content_stage_set");
}
int bbf_content_approve(bbf_store *s, const bbf_scope *sc, const char *content_id, const bbf_rev_ref *displayed,
                        const char *approver, bbf_rev_ref *out, char out_approval_id[37], char out_op_id[37], bbf_error *err) {
    (void)s; (void)sc; (void)content_id; (void)displayed; (void)approver; rclr(out);
    if (out_approval_id) out_approval_id[0] = 0;
    if (out_op_id) out_op_id[0] = 0;
    return NI("bbf_content_approve");
}
int bbf_content_create_staged(bbf_store *s, const bbf_scope *sc, const char *data_json, const char *to_stage, char out_id[37],
                              bbf_rev_ref *out, bbf_error *err) {
    (void)s; (void)sc; (void)data_json; (void)to_stage; rclr(out); if (out_id) out_id[0] = 0;
    return NI("bbf_content_create_staged");
}
char *bbf_content_approval_state_json(bbf_store *s, const bbf_scope *sc, const char *content_id, bbf_error *err) {
    (void)s; (void)sc; (void)content_id; NI("bbf_content_approval_state_json"); return NULL;
}
int bbf_store_set_authority(bbf_store *s, const char *role, int live, const char *account_id, int64_t as_of_ms, bbf_error *err) {
    (void)s; (void)role; (void)live; (void)account_id; (void)as_of_ms; return NI("bbf_store_set_authority");
}
char *bbf_store_get_authority(bbf_store *s, bbf_error *err) { (void)s; NI("bbf_store_get_authority"); return NULL; }
int bbf_store_authority_reclaim_local(bbf_store *s, const char *account_id, const char *device_id, int user_consent, bbf_error *err) {
    (void)s; (void)account_id; (void)device_id; (void)user_consent; return NI("bbf_store_authority_reclaim_local");
}
char *bbf_brief_duplicates_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    (void)s; (void)sc; NI("bbf_brief_duplicates_json"); return NULL;
}
