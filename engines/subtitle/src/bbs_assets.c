/* subtitle@1 asset resolution through the host's verified asset services (PH06-IJ-ADOPT01; native contract 1.5.0,
 * PH03-CR-002 IR-04 / ASSET_RESOLUTION §4-§5, owner Amendment B, OD-13 not approved).
 *
 * With services (every 1.5.0 product host): the module never sees a store path. It asks the host for
 *   templates  StyleRef {template_id, template_version, template_sha256} is a CONTENT pin:
 *              1. standalone template package `template_id` at exactly `template_version` (BBF_ASSET_PIN_EXACT), content
 *                 path "template.json" pinned to template_sha256;
 *              2. otherwise the ACTIVE `bb.tpl.core` pack, content path "templates/<id>/<version>/template.json" pinned to
 *                 template_sha256 (the package manager checks the signed inventory entry; NOT_FOUND when the path is
 *                 not in it, VERIFY when it lists other bytes).
 *              A pinned template is never substituted: not installed -> BBF_E_NOT_FOUND, other bytes -> BBF_E_VERIFY.
 *   fonts      the ACTIVE `font.base` package (fonts are not pinned by the frozen v1 schema), every fonts/<name>.ttf or .otf of
 *              its signed inventory opened as a verified read-only view and handed to FreeType from memory (verified
 *              bytes, no verify-then-reopen window). The compiled BBS_FONT_PACKAGE_VERSION is not used on this path.
 * The leases live for one operation (one scene) and are released after the scene is freed; nothing is cached across
 * calls, so package-manager removal/rollback between calls is always observed (and refused with BUSY only while a
 * call runs).
 * Without services: the engineering layout path of bbs_resources.c (pre-1.5 hosts passing BBF_ROOT_PACKAGES). */
#include "bbs_internal.h"
#include "bbs_sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BBS_TEMPLATE_MAX_BYTES (256 * 1024)

void bbs_assets_init(bbs_assets *a, bbf_module_inst *m) { memset(a, 0, sizeof *a); a->m = m; a->services = m && m->svc != NULL; }

static const char *st_name(int st) {
    switch (st) {
    case BBF_E_NOT_FOUND: return "BBF_E_NOT_FOUND"; case BBF_E_VERIFY: return "BBF_E_VERIFY"; case BBF_E_FORBIDDEN: return "BBF_E_FORBIDDEN";
    case BBF_E_STATE: return "BBF_E_STATE"; case BBF_E_BUSY: return "BBF_E_BUSY"; case BBF_E_UNAVAILABLE: return "BBF_E_UNAVAILABLE";
    default: return "status";
    }
}
/* the host's own status is kept for the statuses Amendment B defines; anything else is an internal host failure */
static int map_host(int st) {
    switch (st) {
    case BBF_OK: case BBF_E_NOT_FOUND: case BBF_E_VERIFY: case BBF_E_FORBIDDEN: case BBF_E_STATE: case BBF_E_BUSY: case BBF_E_UNAVAILABLE:
    case BBF_E_TIMEOUT: case BBF_CANCELLED: return st;
    default: return BBF_E_INTERNAL;
    }
}

static int open_view(bbs_assets *a, struct bbf_asset_lease *l, const char *path, bbf_asset_view *v, struct bbf_asset_file **f, bbf_error *e) {
    memset(v, 0, sizeof *v); v->abi = 1; v->size = (uint32_t)sizeof *v;
    *f = NULL;
    if (a->nfiles >= BBS_MAX_FONT_FILES + 1) return BBF_E_INTERNAL;
    int st = a->m->svc->asset_file_open(l, path, f, v, e);
    if (st == BBF_OK && *f) a->files[a->nfiles++] = *f;
    return st;
}

/* exact template bytes from one lease; BBF_OK, BBF_E_VERIFY, BBF_E_FORMAT, ... */
static int read_template(bbs_assets *a, struct bbf_asset_lease *l, const char *path, const char *sha, char **json, char *err, size_t cap) {
    bbf_asset_view v; struct bbf_asset_file *f = NULL; bbf_error e; memset(&e, 0, sizeof e);
    int st = open_view(a, l, path, &v, &f, &e);
    if (st != BBF_OK) { bbs_err(err, cap, "template file %s: %s (%s)", path, e.message[0] ? e.message : "asset_file_open failed", st_name(st)); return map_host(st); }
    if (v.bytes > BBS_TEMPLATE_MAX_BYTES || !v.data) { bbs_err(err, cap, "template file %s is %llu bytes (limit %d)", path, (unsigned long long)v.bytes, BBS_TEMPLATE_MAX_BYTES); return BBF_E_FORMAT; }
    char *s = (char *)malloc((size_t)v.bytes + 1);
    if (!s) { bbs_err(err, cap, "out of memory"); return BBF_E_INTERNAL; }
    memcpy(s, v.data, (size_t)v.bytes); s[v.bytes] = 0;
    char hex[65]; bb_sha256_hex(s, (size_t)v.bytes, hex);
    /* defence in depth: the host already matched the content pin and the inventory digest */
    if (strcmp(hex, sha) || strcmp(v.sha256, sha)) { free(s); bbs_err(err, cap, "template file %s has SHA-256 %s, style_ref.template_sha256 is %s", path, hex, sha); return BBF_E_VERIFY; }
    if (strlen(s) != (size_t)v.bytes) { free(s); bbs_err(err, cap, "template file %s contains NUL bytes", path); return BBF_E_FORMAT; }
    *json = s;
    return BBF_OK;
}

static int acquire(bbs_assets *a, const char *id, const char *version, const char *content_path, const char *content_sha, uint32_t flags,
                   struct bbf_asset_lease **out, bbf_asset_info *info, bbf_error *e) {
    bbf_asset_ref ref; memset(&ref, 0, sizeof ref);
    ref.abi = 1; ref.size = (uint32_t)sizeof ref; ref.package_id = id; ref.version = version; ref.manifest_sha256 = NULL;
    ref.content_path = content_path; ref.content_sha256 = content_sha; ref.flags = flags;
    memset(info, 0, sizeof *info); info->abi = 1; info->size = (uint32_t)sizeof *info;
    memset(e, 0, sizeof *e);
    *out = NULL;
    return a->m->svc->asset_acquire(a->m->module_ctx, &ref, out, info, e);
}

int bbs_assets_template(bbs_assets *a, const char *id, const char *version, const char *sha, char **json, char *err, size_t cap) {
    *json = NULL;
    if (!a->services) {
        if (!a->m->packages_root[0]) { bbs_err(err, cap, "template %s@%s: the host offers no asset service", id, version); return BBF_E_UNAVAILABLE; }
        int found = bbs_find_template(a->m, id, version, sha, json, a->tpl_dir, sizeof a->tpl_dir, err, cap);
        if (found < 0) return BBF_E_VERIFY;
        if (!found) { bbs_err(err, cap, "template %s@%s pinned by style_ref is not installed", id, version); return BBF_E_NOT_FOUND; }
        snprintf(a->tpl_identity, sizeof a->tpl_identity, "engineering layout %s", a->tpl_dir);
        return BBF_OK;
    }
    bbf_asset_info info; bbf_error e; struct bbf_asset_lease *l = NULL;
    /* 1. standalone template package, exact version, content pin template.json */
    int st = acquire(a, id, version, "template.json", sha, BBF_ASSET_PIN_EXACT, &l, &info, &e);
    int st1 = st; char m1[300]; snprintf(m1, sizeof m1, "%s", e.message);
    if (st == BBF_OK) {
        a->tpl_lease = l;
        snprintf(a->tpl_identity, sizeof a->tpl_identity, "%s@%s (manifest %.12s) template.json", info.package_id ? info.package_id : id, info.version ? info.version : version, info.manifest_sha256 ? info.manifest_sha256 : "");
        return read_template(a, l, "template.json", sha, json, err, cap);
    }
    if (st != BBF_E_NOT_FOUND && st != BBF_E_FORBIDDEN) {
        bbs_err(err, cap, "template %s@%s: %s (%s)", id, version, m1[0] ? m1 : "asset_acquire failed", st_name(st)); return map_host(st); }
    /* 2. the active template pack, content pin templates/<id>/<version>/template.json */
    char path[600];
    snprintf(path, sizeof path, "templates/%s/%s/template.json", id, version);
    st = acquire(a, BBS_TEMPLATE_PACK, NULL, path, sha, BBF_ASSET_ACTIVE, &l, &info, &e);
    if (st == BBF_OK) {
        a->tpl_lease = l;
        snprintf(a->tpl_identity, sizeof a->tpl_identity, "%s@%s (manifest %.12s) %s", info.package_id ? info.package_id : BBS_TEMPLATE_PACK, info.version ? info.version : "?", info.manifest_sha256 ? info.manifest_sha256 : "", path);
        return read_template(a, l, path, sha, json, err, cap);
    }
    if (st == BBF_E_NOT_FOUND) {
        if (st1 == BBF_E_FORBIDDEN) { bbs_err(err, cap, "template %s@%s: package %s is not consumable by bb.subtitle (%s)", id, version, id, m1); return BBF_E_FORBIDDEN; }
        bbs_err(err, cap, "template %s@%s pinned by style_ref is not installed (no package %s@%s, not in the active %s: %s)", id, version, id, version, BBS_TEMPLATE_PACK, e.message);
        return BBF_E_NOT_FOUND;
    }
    bbs_err(err, cap, "template %s@%s in %s: %s (%s)", id, version, BBS_TEMPLATE_PACK, e.message[0] ? e.message : "asset_acquire failed", st_name(st));
    return map_host(st);
}

static int has_font_ext(const char *p) { size_t n = strlen(p); return n > 4 && (!strcmp(p + n - 4, ".ttf") || !strcmp(p + n - 4, ".otf")); }

int bbs_assets_fonts(bbs_assets *a, char *err, size_t cap) {
    if (!a->services) {
        a->ndirs = bbs_font_dirs(a->m, a->dirs, 4);
        if (!a->ndirs) { bbs_err(err, cap, "font package %s@%s is not installed", BBS_FONT_PACKAGE, BBS_FONT_PACKAGE_VERSION); return BBF_E_UNAVAILABLE; }
        snprintf(a->font_identity, sizeof a->font_identity, "engineering layout %s", a->dirs[0]);
        return BBF_OK;
    }
    bbf_asset_info info; bbf_error e; struct bbf_asset_lease *l = NULL;
    int st = acquire(a, BBS_FONT_PACKAGE, NULL, NULL, NULL, BBF_ASSET_ACTIVE, &l, &info, &e);
    if (st == BBF_E_NOT_FOUND) { bbs_err(err, cap, "font package %s is not installed (%s)", BBS_FONT_PACKAGE, e.message); return BBF_E_UNAVAILABLE; }
    if (st != BBF_OK) { bbs_err(err, cap, "font package %s: %s (%s)", BBS_FONT_PACKAGE, e.message[0] ? e.message : "asset_acquire failed", st_name(st)); return map_host(st); }
    a->font_lease = l;
    snprintf(a->font_identity, sizeof a->font_identity, "%s@%s (manifest %.12s)", info.package_id ? info.package_id : BBS_FONT_PACKAGE, info.version ? info.version : "?", info.manifest_sha256 ? info.manifest_sha256 : "");
    char *inv = NULL;
    memset(&e, 0, sizeof e);
    st = a->m->svc->asset_inventory_json(l, &inv, &e);
    if (st != BBF_OK || !inv) { bbs_err(err, cap, "font package inventory: %s (%s)", e.message, st_name(st)); return map_host(st ? st : BBF_E_INTERNAL); }
    cJSON *j = cJSON_Parse(inv);
    if (a->m->svc->host_free) a->m->svc->host_free(a->m->module_ctx, inv);
    if (!j) { bbs_err(err, cap, "font package inventory is not JSON"); return BBF_E_INTERNAL; }
    const cJSON *x; int rc = BBF_OK;
    cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(j, "files")) {
        const cJSON *p = cJSON_GetObjectItemCaseSensitive(x, "path");
        if (!cJSON_IsString(p) || strncmp(p->valuestring, "fonts/", 6) || strchr(p->valuestring + 6, '/') || !has_font_ext(p->valuestring)) continue;
        if (a->nfonts >= BBS_MAX_FONT_FILES) break;
        bbf_asset_view v; struct bbf_asset_file *f = NULL; memset(&e, 0, sizeof e);
        st = open_view(a, l, p->valuestring, &v, &f, &e);
        if (st != BBF_OK) { bbs_err(err, cap, "font %s: %s (%s)", p->valuestring, e.message, st_name(st)); rc = map_host(st); break; }
        int k = a->nfonts;
        snprintf(a->font_names[k], sizeof a->font_names[k], "%s", p->valuestring + 6);
        const unsigned char *data = v.data;
        if (!data) {   /* larger than a view: verified streaming read into module memory */
            if (v.bytes > (uint64_t)64 * 1024 * 1024) continue;
            unsigned char *b = (unsigned char *)malloc((size_t)v.bytes ? (size_t)v.bytes : 1);
            size_t got = 0, off = 0;
            if (!b) { rc = BBF_E_INTERNAL; bbs_err(err, cap, "out of memory"); break; }
            while (off < v.bytes) { memset(&e, 0, sizeof e); st = a->m->svc->asset_file_read(f, off, b + off, (size_t)(v.bytes - off), &got, &e); if (st != BBF_OK || !got) break; off += got; }
            if (off != v.bytes) { free(b); bbs_err(err, cap, "font %s: short read", p->valuestring); rc = map_host(st != BBF_OK ? st : BBF_E_INTERNAL); break; }
            a->font_copies[k] = b; data = b;
        }
        a->fonts[k].file = a->font_names[k]; a->fonts[k].data = data; a->fonts[k].len = (size_t)v.bytes;
        a->nfonts++;
    }
    cJSON_Delete(j);
    if (rc == BBF_OK && !a->nfonts) { bbs_err(err, cap, "font package %s holds no fonts/<name>.ttf", a->font_identity); rc = BBF_E_UNAVAILABLE; }
    return rc;
}

void bbs_assets_release(bbs_assets *a) {
    if (!a) return;
    for (int i = 0; i < BBS_MAX_FONT_FILES; i++) { free(a->font_copies[i]); a->font_copies[i] = NULL; }
    if (a->services && a->m && a->m->svc) {
        for (int i = a->nfiles - 1; i >= 0; i--) if (a->files[i]) a->m->svc->asset_file_close(a->files[i]);
        if (a->tpl_lease) a->m->svc->asset_release(a->tpl_lease);
        if (a->font_lease) a->m->svc->asset_release(a->font_lease);
    }
    a->nfiles = 0; a->nfonts = 0; a->tpl_lease = a->font_lease = NULL;
}
