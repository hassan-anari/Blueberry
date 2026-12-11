/* Stub configuration of the PROPOSED include/bbf/bbf_storage_research.h (PH04-DISC-I01). Compiled only without a SQLite
 * target (BB_FETCH_DEPS=OFF): every function is BBF_E_NOT_IMPLEMENTED, owned results NULL, out-parameters cleared. */
#include "bbf/bbf_storage_research.h"
#include <string.h>

#define NI(fn) bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", fn " is not available in the stub configuration")
static void rclr(bbf_rev_ref *o) { if (o && o->abi == 1 && o->size >= sizeof *o) { o->rev = 0; memset(o->sha256, 0, sizeof o->sha256); } }

int bbf_research_create(bbf_store *s, const bbf_scope *sc, const char *kind, const char *data_json, char out_id[37], bbf_rev_ref *out,
                        bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)data_json; if (out_id) out_id[0] = 0; rclr(out); return NI("bbf_research_create");
}
int bbf_research_update(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev, const char *base_sha256,
                        const char *data_json, bbf_rev_ref *out, bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; (void)base_rev; (void)base_sha256; (void)data_json; rclr(out); return NI("bbf_research_update");
}
int bbf_research_delete(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev, const char *base_sha256,
                        bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; (void)base_rev; (void)base_sha256; return NI("bbf_research_delete");
}
char *bbf_research_get_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; NI("bbf_research_get_json"); return NULL;
}
char *bbf_research_list_json(bbf_store *s, const bbf_scope *sc, const char *kind, int include_deleted, bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)include_deleted; NI("bbf_research_list_json"); return NULL;
}
char *bbf_research_history_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err) {
    (void)s; (void)sc; (void)kind; (void)id; NI("bbf_research_history_json"); return NULL;
}
int bbf_research_source_key(const char *url, char out[BBF_RESEARCH_KEY_MAX], bbf_error *err) {
    (void)url; if (out) out[0] = 0; return NI("bbf_research_source_key");
}
