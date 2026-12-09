/* GENERATED G0 SEED STUB for bbf/bbf_storage.h by tools/ci/gen_stubs.py (A-CORE bootstrap).
 * Every function reports BBF_E_NOT_IMPLEMENTED (never success). Ownership passes to the implementation owner
 * at G0 GO (docs/development/phase02/OWNERSHIP.md); replace this file with the real implementation. */
#include "bbf/bbf_storage.h"

int bbf_store_create_workspace(const bbf_store_config *cfg, const char *name, char out_workspace_id[37], bbf_error *err) {
    (void)cfg;
    (void)name;
    (void)out_workspace_id;
    (void)err;
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "bbf_store_create_workspace is not implemented in G0");
}

bbf_store * bbf_store_open(const bbf_store_config *cfg, const char *workspace_id, bbf_error *err) {
    (void)cfg;
    (void)workspace_id;
    (void)err;
    bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "bbf_store_open is not implemented in G0");
    return NULL;
}

void bbf_store_close(bbf_store *s) {
    (void)s;
}

int bbf_store_schema_version(bbf_store *s) {
    (void)s;
    if (!s) return BBF_E_ARG;
    return BBF_E_NOT_IMPLEMENTED;
}

const char * bbf_store_open_report(bbf_store *s) {
    (void)s;
    return "";
}

char * bbf_store_list_workspaces_json(const bbf_store_config *cfg, bbf_error *err) {
    (void)cfg;
    (void)err;
    bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "bbf_store_list_workspaces_json is not implemented in G0");
    return NULL;
}

int bbf_brand_create(bbf_store *s, const char *name, const char *locale, char out_brand_id[37], bbf_error *err) {
    (void)s;
    (void)name;
    (void)locale;
    (void)out_brand_id;
    (void)err;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "bbf_brand_create is not implemented in G0");
}

int bbf_scope_for(bbf_store *s, const char *brand_id, bbf_scope *out, bbf_error *err) {
    (void)s;
    (void)brand_id;
    (void)out;
    (void)err;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "bbf_scope_for is not implemented in G0");
}

int bbf_tx_begin(bbf_store *s, bbf_error *err) {
    (void)s;
    (void)err;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "bbf_tx_begin is not implemented in G0");
}

int bbf_tx_commit(bbf_store *s, bbf_error *err) {
    (void)s;
    (void)err;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "bbf_tx_commit is not implemented in G0");
}

int bbf_tx_rollback(bbf_store *s) {
    (void)s;
    if (!s) return BBF_E_ARG;
    return BBF_E_NOT_IMPLEMENTED;
}

int bbf_content_create(bbf_store *s, const bbf_scope *sc, const char *title, char out_id[37], int64_t *rev, bbf_error *err) {
    (void)s;
    (void)sc;
    (void)title;
    (void)out_id;
    (void)rev;
    (void)err;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "bbf_content_create is not implemented in G0");
}

char * bbf_content_get_json(bbf_store *s, const bbf_scope *sc, const char *content_id, bbf_error *err) {
    (void)s;
    (void)sc;
    (void)content_id;
    (void)err;
    bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "bbf_content_get_json is not implemented in G0");
    return NULL;
}

int bbf_content_update(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t base_rev, const char *patch_json, int64_t *new_rev, bbf_error *err) {
    (void)s;
    (void)sc;
    (void)content_id;
    (void)base_rev;
    (void)patch_json;
    (void)new_rev;
    (void)err;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "bbf_content_update is not implemented in G0");
}

int bbf_content_delete(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t base_rev, bbf_error *err) {
    (void)s;
    (void)sc;
    (void)content_id;
    (void)base_rev;
    (void)err;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "bbf_content_delete is not implemented in G0");
}

int bbf_outbox_enqueue(bbf_store *s, const bbf_scope *sc, const char *entity, const char *entity_id, int64_t entity_rev, const char *kind, const char *payload_json, char out_op_id[37], bbf_error *err) {
    (void)s;
    (void)sc;
    (void)entity;
    (void)entity_id;
    (void)entity_rev;
    (void)kind;
    (void)payload_json;
    (void)out_op_id;
    (void)err;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "bbf_outbox_enqueue is not implemented in G0");
}

int bbf_content_update_synced(bbf_store *s, const bbf_scope *sc, const char *content_id, int64_t base_rev, const char *patch_json, const char *op_kind, int64_t *new_rev, char out_op_id[37], bbf_error *err) {
    (void)s;
    (void)sc;
    (void)content_id;
    (void)base_rev;
    (void)patch_json;
    (void)op_kind;
    (void)new_rev;
    (void)out_op_id;
    (void)err;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "bbf_content_update_synced is not implemented in G0");
}

char * bbf_outbox_list_json(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    (void)s;
    (void)sc;
    (void)err;
    bbf_err(err, BBF_E_NOT_IMPLEMENTED, "storage", "bbf_outbox_list_json is not implemented in G0");
    return NULL;
}

#include "bbf/bbf_settings.h"

bbf_settings * bbf_settings_open(const char *user_root, bbf_error *err) {
    (void)user_root;
    (void)err;
    bbf_err(err, BBF_E_NOT_IMPLEMENTED, "settings", "bbf_settings_open is not implemented in G0");
    return NULL;
}

void bbf_settings_close(bbf_settings *s) {
    (void)s;
}

int bbf_settings_get_appearance(bbf_settings *s, bbf_appearance *out, int *fell_back, bbf_error *err) {
    (void)s;
    (void)out;
    (void)fell_back;
    (void)err;
    if (!s) return bbf_err(err, BBF_E_ARG, "settings", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "settings", "bbf_settings_get_appearance is not implemented in G0");
}

int bbf_settings_set_appearance(bbf_settings *s, const bbf_appearance *in, bbf_error *err) {
    (void)s;
    (void)in;
    (void)err;
    if (!s) return bbf_err(err, BBF_E_ARG, "settings", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "settings", "bbf_settings_set_appearance is not implemented in G0");
}

char * bbf_settings_get(bbf_settings *s, const char *key, const char *def) {
    (void)s;
    (void)key;
    (void)def;
    return NULL;
}

int bbf_settings_set(bbf_settings *s, const char *key, const char *value, bbf_error *err) {
    (void)s;
    (void)key;
    (void)value;
    (void)err;
    if (!s) return bbf_err(err, BBF_E_ARG, "settings", "NULL handle");
    return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "settings", "bbf_settings_set is not implemented in G0");
}

