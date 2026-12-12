/* Stub configuration of the PROPOSED include/bbf/bbf_storage_research.h (PH04-DISC-I01 / PH04-DISC-I02). Compiled only
 * without a SQLite target (BB_FETCH_DEPS=OFF): every function that needs a store is BBF_E_NOT_IMPLEMENTED (never
 * success), owned results NULL, out-parameters cleared. A bbf_rev_ref failing the abi / size gate is BBF_E_ARG first and
 * is not written, exactly as in the real build. bbf_research_source_key is NOT stubbed: the pure key function
 * (bb_stg_research_key.c) is compiled in this configuration too and answers identically (admission point DA-5). */
#include "bbf/bbf_storage_research.h"
#include <string.h>

#define NI(fn) bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", fn " is not available in the stub configuration")
#define REF_GATE(p) ((p) && ((p)->abi != BBF_STORAGE_SYNC_ABI || (p)->size < (uint32_t)sizeof(bbf_rev_ref)))
#define GATE_MSG "bbf_rev_ref: abi must be 1 and size >= the v1 layout"
static void rclr(bbf_rev_ref *o) { if (o) { o->rev = 0; memset(o->sha256, 0, sizeof o->sha256); } }

int bbf_research_create(bbf_store *s, const bbf_scope *sc, const char *kind, const char *data_json, char out_id[37], bbf_rev_ref *out,
                        bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)data_json;
    if (out_id) out_id[0] = 0;
    if (REF_GATE(out)) return bbf_err(err, BBF_E_ARG, "storage", GATE_MSG);
    rclr(out);
    return NI("bbf_research_create");
}
int bbf_research_update(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev, const char *base_sha256,
                        const char *data_json, bbf_rev_ref *out, bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; (void)base_rev; (void)base_sha256; (void)data_json;
    if (REF_GATE(out)) return bbf_err(err, BBF_E_ARG, "storage", GATE_MSG);
    rclr(out);
    return NI("bbf_research_update");
}
int bbf_research_delete(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev, const char *base_sha256,
                        bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; (void)base_rev; (void)base_sha256; return NI("bbf_research_delete");
}
char *bbf_research_get_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; NI("bbf_research_get_json"); return NULL;
}
char *bbf_research_list_json(bbf_store *s, const bbf_scope *sc, const char *kind, int include_deleted, const char *cursor, int max_items,
                             bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)include_deleted; (void)cursor; (void)max_items; NI("bbf_research_list_json"); return NULL;
}
char *bbf_research_history_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const char *cursor, int max_items,
                                bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; (void)cursor; (void)max_items; NI("bbf_research_history_json"); return NULL;
}
