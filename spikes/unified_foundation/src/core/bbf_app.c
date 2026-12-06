#include "bbf/bbf_app.h"
#ifdef _WIN32
#include <windows.h>
#endif
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* modules the shell knows about; whether each is installed is decided by the package manager */
static const struct { const char *id, *pkg; } KNOWN[] = {
    { "media", "module.media" }, { "asr", "module.asr" }, { "director3d", "module.director3d" }, { "echo", "module.echo" },
    { "subtitle-intelligence", "placeholder.subtitle-intelligence" }, { "template-marketplace", "placeholder.template-marketplace" },
    { "asr-en", "placeholder.asr-en" }, { "visual-model", "placeholder.visual-model" }, { "ai-provider", "placeholder.ai-provider" },
    { "instagram", "placeholder.instagram" }, { "video-editor", "placeholder.video-editor" }, { "social-next", "placeholder.social-next" },
    { NULL, NULL } };

int bbf_app_init(bbf_app *a, const char *root, bbf_error *err) {
    double t0 = bbf_now(); char logp[1200]; int i; bbf_error e2;
    memset(a, 0, sizeof *a);
#ifdef _WIN32
    /* process-wide safe DLL search for implicit and delay loads too: application dir, System32 and directories
     * added with AddDllDirectory (installed runtime packages). Never PATH or the current/project directory. */
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
#endif
    if (bbf_paths_init(&a->paths, root, err)) return err->code;
    bbf_path_join(logp, sizeof logp, bbf_root(&a->paths, BBF_ROOT_LOGS), "blueberry.log");
    bbf_log_open(logp);
    bbf_log(BBF_LOG_INFO, "app", "start %s pid %d root %s%s", BBF_CORE_VERSION, bbf_getpid(), a->paths.root[0], a->paths.portable ? " (portable)" : "");
    bbf_path_join(a->settings_path, sizeof a->settings_path, bbf_root(&a->paths, BBF_ROOT_USER), "settings.json");
    a->pm = bbf_pkg_open(bbf_root(&a->paths, BBF_ROOT_PACKAGES), err);
    if (!a->pm) return err->code;
    bbf_strlcpy(a->startup_report, bbf_pkg_recovery_report(a->pm), sizeof a->startup_report);
    /* the cached, signed catalogue is enough to browse offline; refreshing it is an explicit user action */
    if (bbf_pkg_catalog_load_cached(a->pm, &e2)) bbf_log(BBF_LOG_INFO, "app", "no cached catalogue (%s)", e2.message);
    a->jobs = bbf_jobs_new(2);
    a->reg = bbf_registry_new(a->pm, a->jobs, &a->paths);
    bbf_templates_bind(a->pm);
    bbf_registry_declare(a->reg, "templates", NULL, &BBF_TEMPLATES_DESC);
    for (i = 0; KNOWN[i].id; i++) bbf_registry_declare(a->reg, KNOWN[i].id, KNOWN[i].pkg, NULL);
    {   char *loc = bbf_setting_get(a, "locale", "fa"); bbf_l10n_set(!strcmp(loc, "en") ? BBF_LOCALE_EN : BBF_LOCALE_FA); free(loc); }
    a->startup_ms = (bbf_now() - t0) * 1000.0;
    bbf_log(BBF_LOG_INFO, "app", "core ready in %.1f ms (no network access at startup)", a->startup_ms);
    return BBF_OK;
}
void bbf_app_shutdown(bbf_app *a) {
    if (a->reg) bbf_registry_free(a->reg);
    if (a->jobs) bbf_jobs_free(a->jobs);
    if (a->ws) bbf_ws_close(a->ws);
    if (a->pm) bbf_pkg_close(a->pm);
    bbf_log(BBF_LOG_INFO, "app", "shutdown");
    bbf_log_close();
    memset(a, 0, sizeof *a);
}
char *bbf_setting_get(bbf_app *a, const char *key, const char *def) {
    char *t = bbf_read_file(a->settings_path, NULL); cJSON *j = t ? cJSON_Parse(t) : NULL; const cJSON *v = j ? cJSON_GetObjectItemCaseSensitive(j, key) : NULL;
    char *r = bbf_strdup(cJSON_IsString(v) ? v->valuestring : def);
    cJSON_Delete(j); free(t);
    return r;
}
int bbf_setting_set(bbf_app *a, const char *key, const char *value) {
    char *t = bbf_read_file(a->settings_path, NULL); cJSON *j = t ? cJSON_Parse(t) : NULL; char *s; int rc;
    if (!j) j = cJSON_CreateObject();
    cJSON_DeleteItemFromObjectCaseSensitive(j, key);
    cJSON_AddStringToObject(j, key, value);
    s = cJSON_Print(j);
    rc = bbf_write_file_atomic(a->settings_path, s, strlen(s));
    free(s); free(t); cJSON_Delete(j);
    return rc;
}
int bbf_app_open_default_workspace(bbf_app *a, bbf_error *err) {
    char *wsid = bbf_setting_get(a, "workspace", ""); char id[37], b1[37], b2[37]; bbf_error e2;
    if (wsid[0]) {
        a->ws = bbf_ws_open(bbf_root(&a->paths, BBF_ROOT_USER), wsid, bbf_root(&a->paths, BBF_ROOT_BACKUPS), bbf_root(&a->paths, BBF_ROOT_CACHE), &e2);
        if (!a->ws) bbf_log(BBF_LOG_WARN, "app", "saved workspace cannot be opened: %s", e2.message);
    }
    free(wsid);
    if (!a->ws) {
        if (bbf_ws_create(bbf_root(&a->paths, BBF_ROOT_USER), "کارگاه نمونه / Sample workspace", 0, id, err)) return err->code;
        a->ws = bbf_ws_open(bbf_root(&a->paths, BBF_ROOT_USER), id, bbf_root(&a->paths, BBF_ROOT_BACKUPS), bbf_root(&a->paths, BBF_ROOT_CACHE), err);
        if (!a->ws) return err->code;
        bbf_brand_create(a->ws, "کافه نارنج", "fa", b1, err);
        bbf_brand_create(a->ws, "Studio Lima", "en", b2, err);
        bbf_setting_set(a, "workspace", id);
        bbf_setting_set(a, "brand", b1);
    }
    {
        char *br = bbf_setting_get(a, "brand", "");
        if (!br[0] || bbf_scope_for(a->ws, br, &a->scope, err)) {
            char *bl = bbf_brand_list_json(a->ws); cJSON *j = cJSON_Parse(bl);
            const cJSON *f = cJSON_GetArrayItem(j, 0);
            if (f) bbf_scope_for(a->ws, cJSON_GetObjectItemCaseSensitive(f, "id")->valuestring, &a->scope, err);
            cJSON_Delete(j); free(bl);
        }
        free(br);
    }
    return BBF_OK;
}
