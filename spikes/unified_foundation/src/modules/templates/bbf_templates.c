/* Built-in subtitle template module (fixture level). Template packages are data-only; this module reads them,
 * negotiates renderer capabilities and writes a static ASS preview with the PR #4 subtitle writer (bb_subs.c,
 * unchanged). It is NOT the advanced subtitle renderer. */
#include "bbf/bbf_module.h"
#include "bbf/bbf_caps.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_registry.h"
#include "subs/bb_subs.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct bbf_module_inst { const bbf_host_api *host; };
static bbf_pkgmgr *g_pm;
void bbf_templates_bind(bbf_pkgmgr *pm) { g_pm = pm; }

static const char *js(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : ""; }
static double jn(const cJSON *o, const char *k, double d) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(v) ? v->valuedouble : d; }

static char *read_template(const char *dir) {
    char p[1200]; bbf_path_join(p, sizeof p, dir, "template.json");
    return bbf_read_file(p, NULL);
}
static char *list_json(bbf_module_inst *m) {
    char *all = bbf_pkg_list_json(g_pm); cJSON *a = cJSON_Parse(all), *out = cJSON_CreateArray(), *e; char *s;
    (void)m;
    cJSON_ArrayForEach(e, a) {
        char dir[1200]; char *t; cJSON *tj, *o;
        if (strcmp(js(e, "kind"), "subtitle-template") || strcmp(js(e, "state"), "installed")) continue;
        if (!bbf_pkg_installed_version(g_pm, js(e, "id"), js(e, "version"), dir, sizeof dir)) continue;
        t = read_template(dir); tj = t ? cJSON_Parse(t) : NULL; free(t);
        o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "id", js(e, "id")); cJSON_AddStringToObject(o, "version", js(e, "version"));
        cJSON_AddBoolToObject(o, "active", cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(e, "active")));
        cJSON_AddNumberToObject(o, "pins", jn(e, "pins", 0));
        if (tj) {
            cJSON_AddStringToObject(o, "title_en", js(cJSON_GetObjectItemCaseSensitive(tj, "title"), "en"));
            cJSON_AddStringToObject(o, "title_fa", js(cJSON_GetObjectItemCaseSensitive(tj, "title"), "fa"));
            cJSON_AddStringToObject(o, "renderer", js(cJSON_GetObjectItemCaseSensitive(tj, "renderer"), "requires"));
            cJSON_AddItemToObject(o, "preview", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(tj, "preview"), 1));
            cJSON_Delete(tj);
        }
        cJSON_AddItemToArray(out, o);
    }
    s = cJSON_PrintUnformatted(out); cJSON_Delete(out); cJSON_Delete(a); free(all);
    return s;
}
static int resolve(bbf_module_inst *m, const char *id, const char *version, char **json_out, char *dir, size_t dcap, char *err, size_t el) {
    char d[1200], v[64]; char *t;
    (void)m;
    if (version && *version) {
        if (!bbf_pkg_installed_version(g_pm, id, version, d, sizeof d)) {
            char av[64] = "";
            bbf_pkg_active(g_pm, id, av, sizeof av, NULL, 0);
            snprintf(err, el, "template %s@%s is not installed%s%s", id, version, av[0] ? "; installed version: " : "", av);
            return -3;
        }
    } else if (!bbf_pkg_active(g_pm, id, v, sizeof v, d, sizeof d)) { snprintf(err, el, "template %s is not installed", id); return -3; }
    t = read_template(d);
    if (!t) { snprintf(err, el, "template.json missing in %s", d); return -4; }
    *json_out = t;
    if (dir) bbf_strlcpy(dir, d, dcap);
    return 0;
}
static uint32_t col(const cJSON *o, const char *k, uint32_t d) {
    const char *s = js(o, k); unsigned v; if (*s == '#' && sscanf(s + 1, "%x", &v) == 1) return (uint32_t)(strlen(s) == 7 ? v : v); return d;
}
static int write_ass(bbf_module_inst *m, const char *tpl, const char *doc, int cw, int ch, const char *ass, char *err, size_t el) {
    cJSON *t = cJSON_Parse(tpl), *d = cJSON_Parse(doc), *st, *w; bb_subs *s; bb_sub_style sty; int rc;
    (void)m;
    if (!t || !d) { cJSON_Delete(t); cJSON_Delete(d); snprintf(err, el, "invalid template or caption JSON"); return -4; }
    st = cJSON_GetObjectItemCaseSensitive(t, "static_style");
    s = (bb_subs *)calloc(1, sizeof *s);
    s->canvas_w = cw; s->canvas_h = ch;
    cJSON_ArrayForEach(w, cJSON_GetObjectItemCaseSensitive(d, "words")) {
        if (s->word_count >= BB_SUB_MAX_WORDS) break;
        bbf_strlcpy(s->words[s->word_count].text, js(w, "text"), sizeof s->words[0].text);
        s->words[s->word_count].start_us = (int64_t)jn(w, "start_us", 0); s->words[s->word_count].end_us = (int64_t)jn(w, "end_us", 0);
        s->words[s->word_count].confidence = -1;
        s->word_count++;
    }
    bb_subs_sanitize(s);
    bb_subs_reflow(s, (int)jn(st, "max_words", 4), (int)jn(st, "max_ms", 2500), 600);
    memset(&sty, 0, sizeof sty);
    bbf_strlcpy(sty.name, "Fixture", sizeof sty.name);
    bbf_strlcpy(sty.font, *js(st, "font") ? js(st, "font") : "Vazirmatn", sizeof sty.font);
    sty.size = (float)jn(st, "size", 64); sty.primary = col(st, "primary", 0x00FFFFFF); sty.highlight = col(st, "highlight", 0x0000D7FF);
    sty.outline_color = col(st, "outline_color", 0x00000000); sty.outline = (float)jn(st, "outline", 3); sty.shadow = (float)jn(st, "shadow", 0);
    sty.bold = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(st, "bold")); sty.alignment = (int)jn(st, "alignment", 2);
    sty.margin_v = (int)jn(st, "margin_v", 160); sty.margin_h = (int)jn(st, "margin_h", 60);
    sty.anim = !strcmp(js(st, "anim"), "highlight") ? BB_ANIM_HIGHLIGHT : BB_ANIM_STATIC;
    rc = bb_subs_write_ass(s, &sty, ass);
    if (rc) snprintf(err, el, "ASS write failed");
    free(s); cJSON_Delete(t); cJSON_Delete(d);
    return rc ? -2 : 0;
}
static int renderer_available(bbf_module_inst *m, const char *tpl, char *why, size_t wc) {
    cJSON *t = cJSON_Parse(tpl); const char *req; char id[128]; int ok = 0;
    (void)m;
    req = t ? js(cJSON_GetObjectItemCaseSensitive(t, "renderer"), "requires") : "";
    if (!*req || !strcmp(req, "subtitle.static@1")) { ok = 1; snprintf(why, wc, "static fixture preview (built-in)"); }
    else if (bbf_pkg_provider(g_pm, req, id, sizeof id)) { ok = 1; snprintf(why, wc, "provided by %s", id); }
    else snprintf(why, wc, "needs renderer capability %s (not installed; advanced renderer is a separate module)", req);
    cJSON_Delete(t);
    return ok;
}
static void free_mem(void *p) { free(p); }
static const bbf_template_v1 TPL = { 1, sizeof(bbf_template_v1), list_json, resolve, write_ass, renderer_available, free_mem };

static int create(const bbf_host_api *host, const char *dir, bbf_module_inst **out, char *err, size_t el) {
    (void)dir; if (!g_pm) { snprintf(err, el, "package manager not bound"); return -11; }
    *out = (bbf_module_inst *)calloc(1, sizeof **out); (*out)->host = host; return 0;
}
static void destroy(bbf_module_inst *m) { free(m); }
static const void *query(bbf_module_inst *m, const char *cap) { (void)m; return !strcmp(cap, BBF_CAP_TEMPLATE) ? &TPL : NULL; }
static int active_work(bbf_module_inst *m) { (void)m; return 0; }
static void cancel_all(bbf_module_inst *m) { (void)m; }
static void resources(bbf_module_inst *m, bbf_mod_resources *r) { (void)m; (void)r; }
const bbf_module_desc BBF_TEMPLATES_DESC = { BBF_MODULE_ABI, sizeof(bbf_module_desc), "templates", "0.1.0", 1, 1,
    BBF_CAP_TEMPLATE, "", create, destroy, query, active_work, cancel_all, resources };
