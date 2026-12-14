/* Director material system: pack loader, bindings, box UVs, detail-texture sampling. See bb3d_material.h. */
#include "bb3d_material.h"
#include "bb3d_json.h"
#include "bb3d_sys.h"
#include "bb3d_scene.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <ctype.h>
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STB_IMAGE_STATIC              /* private copy: an optional GPU backend (raylib) links its own stb_image */
#define STB_IMAGE_IMPLEMENTATION
#define STBI_MAX_DIMENSIONS BB3D_TEX_MAX_PX
#include "stb_image.h"

static int load_json(const char *path, bj_doc *d, char *err, size_t ec) {
    size_t n; char *t = bb3d_read_file(path, &n, 1u << 20); bj_limits L;
    if (!t) { snprintf(err, ec, "cannot read %s", path); return -1; }
    bj_default_limits(&L); memset(d, 0, sizeof *d);
    if (bj_parse(d, t, n, &L)) { snprintf(err, ec, "%s: %s", path, d->error); free(t); bj_free(d); return -1; }
    free(t); return 0;
}
static const char *jstr(const bj_doc *d, const bj_node *o, const char *k) { const bj_node *n = bj_get(d, o, k); return n && n->type == BJ_STR ? n->str : NULL; }
static double jnum(const bj_doc *d, const bj_node *o, const char *k, double def) { const bj_node *n = bj_get(d, o, k); return n && n->type == BJ_NUM ? n->num : def; }

int bb3d_matlib_find(const bb3d_matlib *lib, const char *id) {
    int i; if (!lib || !id) return 0;
    for (i = 0; i < lib->n; i++) if (!strcmp(lib->m[i].id, id)) return i + 1;
    return 0;
}
const bb3d_material *bb3d_matlib_get(const bb3d_matlib *lib, int idx1) { return lib && idx1 > 0 && idx1 <= lib->n ? &lib->m[idx1 - 1] : NULL; }

/* pack.json lists every file with its SHA-256; returns 1 when `rel` is listed and matches */
static int file_ok(const bj_doc *pk, const char *dir, const char *rel) {
    const bj_node *files = bj_get(pk, bj_root(pk), "files"), *f; int i; char full[800], hex[65];
    if (!files || files->type != BJ_ARR || !bb3d_safe_relpath(rel)) return 0;
    for (i = 0; (f = bj_child(pk, files, i)) != NULL; i++) {
        const char *p = jstr(pk, f, "path"), *h = jstr(pk, f, "sha256");
        if (p && h && !strcmp(p, rel)) { bb3d_join(full, sizeof full, dir, rel); return bb3d_sha256_file(full, hex) == 0 && !strcmp(hex, h); }
    }
    return 0;
}
static float lin_lut[256]; static int lin_ready;
static int load_detail(bb3d_matlib *lib, const char *full, bb3d_tex *t) {
    size_t n; unsigned char *data = (unsigned char *)bb3d_read_file(full, &n, 4u << 20), *px; int w, h, c, i;
    if (!data) return -1;
    px = stbi_load_from_memory(data, (int)n, &w, &h, &c, 3); free(data);
    if (!px) return -1;
    if (!lin_ready) { for (i = 0; i < 256; i++) { float x = i / 255.0f; lin_lut[i] = x <= 0.04045f ? x / 12.92f : powf((x + 0.055f) / 1.055f, 2.4f); } lin_ready = 1; }
    t->mul = (uint8_t *)malloc((size_t)w * h * 3);
    if (!t->mul) { stbi_image_free(px); return -1; }
    for (i = 0; i < w * h * 3; i++) { float m = lin_lut[px[i]] / 0.80f * 128.0f; t->mul[i] = (uint8_t)(m > 255 ? 255 : m + 0.5f); }
    t->w = w; t->h = h; lib->texture_bytes += (size_t)w * h * 3;
    stbi_image_free(px); return 0;
}

static void lower(char *s) { for (; *s; s++) *s = (char)tolower((unsigned char)*s); }
static void load_rules(const bj_doc *d, const bj_node *arr, const bb3d_matlib *lib, bb3d_room_rule *r, int *nr) {
    const bj_node *e; int i, k;
    *nr = 0; if (!arr || arr->type != BJ_ARR) return;
    for (i = 0; (e = bj_child(d, arr, i)) != NULL && *nr < 8; i++) {
        const bj_node *kws = bj_get(d, e, "keywords"), *kw; bb3d_room_rule *q = &r[*nr];
        memset(q, 0, sizeof *q); q->mat = bb3d_matlib_find(lib, jstr(d, e, "material"));
        for (k = 0; kws && (kw = bj_child(d, kws, k)) != NULL && q->nkw < 6; k++) if (kw->type == BJ_STR) { snprintf(q->kw[q->nkw], sizeof q->kw[0], "%s", kw->str); lower(q->kw[q->nkw]); q->nkw++; }
        if (q->mat) (*nr)++;
    }
}

int bb3d_matlib_add_pack(bb3d_matlib *lib, const char *dir, char *err, size_t ec) {
    bj_doc pk, md, bd; char path[800]; const bj_node *r, *arr, *e; int i;
    if (err && ec) err[0] = 0;
    if (load_json((bb3d_join(path, sizeof path, dir, "pack.json"), path), &pk, err, ec)) return -1;
    r = bj_root(&pk);
    if (!jstr(&pk, r, "schema") || strcmp(jstr(&pk, r, "schema"), "blueberry.director.asset-pack/1")) { snprintf(err, ec, "pack.json: unsupported schema"); bj_free(&pk); return -1; }
    {   /* identity, immutability and dependencies: one version per pack id; every "id@version" dependency already loaded */
        const char *pid = jstr(&pk, r, "id"), *pv = jstr(&pk, r, "version"); const bj_node *deps = bj_get(&pk, r, "dependencies"), *dn; char me[96]; int k;
        if (!pid || !pv || !pid[0] || !pv[0] || strlen(pid) > 63 || strlen(pv) > 15 || strchr(pid, '/') || strchr(pid, '\\') || strstr(pid, "..")) { snprintf(err, ec, "pack.json: missing or invalid id/version"); bj_free(&pk); return -1; }
        snprintf(me, sizeof me, "%s@%s", pid, pv);
        for (k = 0; k < lib->npacks; k++) {
            size_t L = strlen(pid);
            if (!strcmp(lib->packs[k], me)) { snprintf(err, ec, "%s already loaded", me); bj_free(&pk); return -1; }
            if (!strncmp(lib->packs[k], pid, L) && lib->packs[k][L] == '@') { snprintf(err, ec, "version conflict: %s requested, %s already active", me, lib->packs[k]); bj_free(&pk); return -1; }
        }
        for (k = 0; deps && deps->type == BJ_ARR && (dn = bj_child(&pk, deps, k)) != NULL; k++) {
            int q, ok = 0;
            if (dn->type != BJ_STR) continue;
            for (q = 0; q < lib->npacks; q++) if (!strcmp(lib->packs[q], dn->str)) ok = 1;
            if (!ok) { snprintf(err, ec, "%s needs %s (install/activate it first, exact version)", me, dn->str); bj_free(&pk); return -1; }
        }
        if (lib->npacks >= BB3D_MAX_PACKS) { snprintf(err, ec, "too many packs (max %d)", BB3D_MAX_PACKS); bj_free(&pk); return -1; }
        snprintf(lib->packs[lib->npacks], sizeof lib->packs[0], "%s", me); lib->npacks++;
    }
    if (!lib->dir[0]) {
        snprintf(lib->dir, sizeof lib->dir, "%s", dir);
        snprintf(lib->id, sizeof lib->id, "%s", jstr(&pk, r, "id") ? jstr(&pk, r, "id") : "?");
        snprintf(lib->version, sizeof lib->version, "%s", jstr(&pk, r, "version") ? jstr(&pk, r, "version") : "?");
    }
    if (jstr(&pk, r, "materials")) {
        if (!file_ok(&pk, dir, jstr(&pk, r, "materials")) || load_json((bb3d_join(path, sizeof path, dir, jstr(&pk, r, "materials")), path), &md, err, ec)) {
            if (!err[0]) snprintf(err, ec, "materials.json missing or hash mismatch"); lib->hash_mismatches++; lib->npacks--; bj_free(&pk); return -1;
        }
        arr = bj_get(&md, bj_root(&md), "materials");
        for (i = 0; arr && (e = bj_child(&md, arr, i)) != NULL && lib->n < BB3D_MAX_MATERIALS; i++) {
            bb3d_material *m = &lib->m[lib->n]; const char *id = jstr(&md, e, "id"), *tp = jstr(&md, e, "base_color_texture"), *mode = jstr(&md, e, "texture_mode");
            const bj_node *tile = bj_get(&md, e, "tile_m"), *em = bj_get(&md, e, "emissive");
            if (!id || bb3d_matlib_find(lib, id)) continue;          /* first pack wins: immutable ids */
            memset(m, 0, sizeof *m); snprintf(m->id, sizeof m->id, "%s", id); m->version = (int)jnum(&md, e, "version", 1); m->tex = -1;
            m->albedo = mode && !strcmp(mode, "albedo");
            m->tile[0] = m->tile[1] = 1;
            if (tile && tile->count == 2) { m->tile[0] = (float)bj_child(&md, tile, 0)->num; m->tile[1] = (float)bj_child(&md, tile, 1)->num; }
            if (m->tile[0] < 0.01f) m->tile[0] = 0.01f; if (m->tile[1] < 0.01f) m->tile[1] = 0.01f;
            m->roughness = (float)jnum(&md, e, "roughness", 0.8); m->metallic = (float)jnum(&md, e, "metallic", 0); m->opacity = (float)jnum(&md, e, "opacity", 1);
            m->emissive = em && em->count == 3 && bj_child(&md, em, 0)->num > 0 ? 1.0f : 0.0f;
            m->normal_scale = (float)jnum(&md, e, "normal_scale", 1);
            if (jstr(&md, e, "orm_texture") && file_ok(&pk, dir, jstr(&md, e, "orm_texture"))) bb3d_join(m->orm_path, sizeof m->orm_path, dir, jstr(&md, e, "orm_texture"));
            if (jstr(&md, e, "normal_texture") && file_ok(&pk, dir, jstr(&md, e, "normal_texture"))) bb3d_join(m->nrm_path, sizeof m->nrm_path, dir, jstr(&md, e, "normal_texture"));
            if (tp) {
                if (file_ok(&pk, dir, tp) && lib->ntex < BB3D_MAX_MATERIALS && load_detail(lib, (bb3d_join(path, sizeof path, dir, tp), path), &lib->tex[lib->ntex]) == 0) {
                    m->tex = lib->ntex++; bb3d_join(m->tex_path, sizeof m->tex_path, dir, tp);
                } else lib->missing_textures++;   /* optional texture: the material degrades to its flat colour */
            }
            lib->n++;
        }
        bj_free(&md);
    }
    if (jstr(&pk, r, "bindings") && file_ok(&pk, dir, jstr(&pk, r, "bindings")) &&
        load_json((bb3d_join(path, sizeof path, dir, jstr(&pk, r, "bindings")), path), &bd, err, ec) == 0) {
        const bj_node *room = bj_get(&bd, bj_root(&bd), "room"), *as = bj_get(&bd, bj_root(&bd), "assets"), *mo = bj_get(&bd, bj_root(&bd), "models"), *a;
        if (room && !lib->nfloor) {
            load_rules(&bd, bj_get(&bd, room, "floor"), lib, lib->floor, &lib->nfloor);
            load_rules(&bd, bj_get(&bd, room, "wall"), lib, lib->wall, &lib->nwall);
            lib->floor_default = bb3d_matlib_find(lib, jstr(&bd, room, "floor_default"));
            lib->wall_default = bb3d_matlib_find(lib, jstr(&bd, room, "wall_default"));
        }
        for (a = as && as->first >= 0 ? bj_at(&bd, as->first) : NULL; a && lib->nb < BB3D_MAX_BINDINGS; a = a->next >= 0 ? bj_at(&bd, a->next) : NULL) {
            bb3d_binding *b = &lib->b[lib->nb]; const bj_node *acc = bj_get(&bd, a, "accents"), *x;
            memset(b, 0, sizeof *b); snprintf(b->asset, sizeof b->asset, "%s", a->key ? a->key : "");
            b->primary = bb3d_matlib_find(lib, jstr(&bd, a, "primary")); b->other = bb3d_matlib_find(lib, jstr(&bd, a, "other"));
            for (x = acc && acc->first >= 0 ? bj_at(&bd, acc->first) : NULL; x && b->nacc < 8; x = x->next >= 0 ? bj_at(&bd, x->next) : NULL)
                if (x->type == BJ_STR && x->key) { b->acc_rgb[b->nacc] = (uint32_t)strtoul(x->key, NULL, 16); b->acc_mat[b->nacc] = bb3d_matlib_find(lib, x->str); b->nacc++; }
            lib->nb++;
        }
        for (a = mo && mo->first >= 0 ? bj_at(&bd, mo->first) : NULL; a && lib->nmodels < BB3D_MAX_MODELS; a = a->next >= 0 ? bj_at(&bd, a->next) : NULL) {
            const char *f = jstr(&bd, a, "file"); bb3d_model_override *m = &lib->models[lib->nmodels];
            if (!a->key || !f) continue;
            if (!file_ok(&pk, dir, f)) { lib->hash_mismatches++; continue; }   /* missing/corrupt model: the procedural asset stays */
            memset(m, 0, sizeof *m); snprintf(m->asset, sizeof m->asset, "%s", a->key); bb3d_join(m->file, sizeof m->file, dir, f);
            snprintf(m->id, sizeof m->id, "%s", jstr(&bd, a, "id") ? jstr(&bd, a, "id") : a->key);
            lib->nmodels++;
        }
        bj_free(&bd);
    } else if (err) err[0] = 0;
    {   /* asset catalog: kind "assets" packs list their models (id, version, file) in the provenance file */
        const char *kind = jstr(&pk, r, "kind"), *prov = jstr(&pk, r, "provenance"); bj_doc ad; const bj_node *list, *e2; int k;
        if (kind && !strcmp(kind, "assets") && prov && file_ok(&pk, dir, prov) && load_json((bb3d_join(path, sizeof path, dir, prov), path), &ad, err, ec) == 0) {
            list = bj_get(&ad, bj_root(&ad), "assets");
            for (k = 0; list && (e2 = bj_child(&ad, list, k)) != NULL && lib->ncatalog < BB3D_MAX_MODELS; k++) {
                const char *id = jstr(&ad, e2, "id"), *ver = jstr(&ad, e2, "version"), *f = jstr(&ad, e2, "file");
                if (!id || !ver || !f || strlen(id) > 40 || strlen(ver) > 15) continue;
                if (!file_ok(&pk, dir, f)) { lib->hash_mismatches++; continue; }
                snprintf(lib->catalog[lib->ncatalog].id, sizeof lib->catalog[0].id, "%s", id);
                snprintf(lib->catalog[lib->ncatalog].version, sizeof lib->catalog[0].version, "%s", ver);
                snprintf(lib->catalog[lib->ncatalog].pack, sizeof lib->catalog[0].pack, "%s", lib->packs[lib->npacks - 1]);
                bb3d_join(lib->catalog[lib->ncatalog].file, sizeof lib->catalog[0].file, dir, f);
                lib->ncatalog++;
            }
            bj_free(&ad);
        }
        if (err) err[0] = 0;
    }
    bj_free(&pk);
    return 0;
}
const char *bb3d_matlib_resolve_ref(const bb3d_matlib *lib, const char *ref, char *why, size_t wc) {
    char model[64], ver[32]; int i, other = -1;
    if (why && wc) why[0] = 0;
    if (bb3d_pack_ref_parse(ref, model, sizeof model, ver, sizeof ver)) { if (why) snprintf(why, wc, "malformed reference"); return NULL; }
    if (!lib) { if (why) snprintf(why, wc, "no packs installed"); return NULL; }
    for (i = 0; i < lib->ncatalog; i++) if (!strcmp(lib->catalog[i].id, model)) { if (!strcmp(lib->catalog[i].version, ver)) return lib->catalog[i].file; other = i; }
    if (why) { if (other >= 0) snprintf(why, wc, "%s@%s not installed (installed: %s)", model, ver, lib->catalog[other].version); else snprintf(why, wc, "model %s not in any installed pack", model); }
    return NULL;
}
bb3d_matlib *bb3d_matlib_load(const char *dir, char *err, size_t ec) {
    bb3d_matlib *lib = (bb3d_matlib *)calloc(1, sizeof *lib);
    if (!lib) return NULL;
    if (bb3d_matlib_add_pack(lib, dir, err, ec)) { bb3d_matlib_free(lib); return NULL; }
    return lib;
}
const char *bb3d_matlib_model_for(const bb3d_matlib *lib, const char *asset) {
    int i; if (!lib || !asset) return NULL;
    for (i = 0; i < lib->nmodels; i++) if (!strcmp(lib->models[i].asset, asset)) return lib->models[i].file;
    return NULL;
}
void bb3d_matlib_free(bb3d_matlib *lib) { int i; if (!lib) return; for (i = 0; i < lib->ntex; i++) free(lib->tex[i].mul); free(lib); }

static int ensure_tmat(bb3d_mesh *m) {
    if (m->nt <= 0) return -1;
    if (!m->tmat) m->tmat = (uint16_t *)calloc((size_t)m->cap_t > (size_t)m->nt ? (size_t)m->cap_t : (size_t)m->nt, sizeof(uint16_t));
    return m->tmat ? 0 : -1;
}
/* colour c proportional to primary p (the builders darken/lighten the primary colour for parts) */
static int proportional(const uint8_t c[3], const uint8_t p[3]) {
    float s = 0, n = 0; int k;
    for (k = 0; k < 3; k++) { if (p[k] < 8) { if (c[k] > 24) return 0; continue; } s += (float)c[k] / p[k]; n++; }
    if (n == 0) return c[0] < 24 && c[1] < 24 && c[2] < 24;
    s /= n;
    for (k = 0; k < 3; k++) if (p[k] >= 8 && fabsf((float)c[k] - s * p[k]) > 6.0f + 0.04f * c[k]) return 0;
    return s > 0.45f && s < 1.6f;
}
void bb3d_matlib_bind_asset(const bb3d_matlib *lib, const char *asset, const float primary[3], bb3d_mesh *m) {
    const bb3d_binding *b = NULL; uint8_t p[3]; int i, t, k;
    if (!lib || !asset || ensure_tmat(m)) return;
    for (i = 0; i < lib->nb; i++) if (!strcmp(lib->b[i].asset, asset)) { b = &lib->b[i]; break; }
    if (!b) return;
    for (k = 0; k < 3; k++) p[k] = (uint8_t)(bb3d_clampf(primary ? primary[k] : 0.5f, 0, 1) * 255.0f + 0.5f);
    for (t = 0; t < m->nt; t++) {
        const uint8_t *c = m->col + t * 3; uint32_t rgb = ((uint32_t)c[0] << 16) | ((uint32_t)c[1] << 8) | c[2]; int mat = 0;
        for (k = 0; k < b->nacc; k++) if (b->acc_rgb[k] == rgb) { mat = b->acc_mat[k]; break; }
        if (!mat && k == b->nacc) mat = proportional(c, p) ? b->primary : b->other;
        m->tmat[t] = (uint16_t)mat;
    }
}
static int pick_rule(const bb3d_room_rule *r, int n, const char *words, int def) {
    char w[128]; int i, k;
    snprintf(w, sizeof w, "%s", words ? words : ""); lower(w);
    if (w[0]) for (i = 0; i < n; i++) for (k = 0; k < r[i].nkw; k++) if (strstr(w, r[i].kw[k])) return r[i].mat;
    return def;
}
static void bind_color(bb3d_mesh *m, const float col[3], int mat) {
    uint8_t p[3]; int t, k;
    if (!mat || ensure_tmat(m)) return;
    for (k = 0; k < 3; k++) p[k] = (uint8_t)(bb3d_clampf(col[k], 0, 1) * 255.0f + 0.5f);
    for (t = 0; t < m->nt; t++) { const uint8_t *c = m->col + t * 3; if (abs(c[0] - p[0]) <= 2 && abs(c[1] - p[1]) <= 2 && abs(c[2] - p[2]) <= 2) m->tmat[t] = (uint16_t)mat; }
}
void bb3d_matlib_bind_room(const bb3d_matlib *lib, const char *fw, const char *ww, const float fc[3], const float wc[3], bb3d_mesh *floor, bb3d_mesh *walls) {
    if (!lib) return;
    if (floor) bind_color(floor, fc, pick_rule(lib->floor, lib->nfloor, fw, lib->floor_default));
    if (walls) bind_color(walls, wc, pick_rule(lib->wall, lib->nwall, ww, lib->wall_default));
}

void bb3d_tri_box_uv(const bb3d_mesh *m, int t, v3 s, const float tile[2], float uv[6]) {
    v3 p[3], n; int k, ax; float ax_[3];
    for (k = 0; k < 3; k++) { v3 q = m->v[m->idx[t * 3 + k]]; p[k] = v3make(q.x * s.x, q.y * s.y, q.z * s.z); }
    n = v3cross(v3sub(p[1], p[0]), v3sub(p[2], p[0])); ax_[0] = fabsf(n.x); ax_[1] = fabsf(n.y); ax_[2] = fabsf(n.z);
    ax = ax_[2] >= ax_[0] && ax_[2] >= ax_[1] ? 2 : (ax_[0] >= ax_[1] ? 0 : 1);
    for (k = 0; k < 3; k++) {
        float u, v;
        if (ax == 2) { u = p[k].x; v = p[k].y; } else if (ax == 0) { u = p[k].y; v = p[k].z; } else { u = p[k].x; v = p[k].z; }
        uv[k * 2] = u / tile[0]; uv[k * 2 + 1] = v / tile[1];
    }
}
void bb3d_tex_sample(const bb3d_tex *t, float u, float v, float out[3]) {
    float vv = 1.0f - v, x = (u - floorf(u)) * t->w - 0.5f, y = (vv - floorf(vv)) * t->h - 0.5f, fx, fy;   /* v up, image rows top-down */ int x0, y0, x1, y1, k;
    x0 = (int)floorf(x); y0 = (int)floorf(y); fx = x - x0; fy = y - y0;
    x0 = ((x0 % t->w) + t->w) % t->w; y0 = ((y0 % t->h) + t->h) % t->h; x1 = (x0 + 1) % t->w; y1 = (y0 + 1) % t->h;
    for (k = 0; k < 3; k++) {
        float a = t->mul[((size_t)y0 * t->w + x0) * 3 + k], b = t->mul[((size_t)y0 * t->w + x1) * 3 + k];
        float c = t->mul[((size_t)y1 * t->w + x0) * 3 + k], d = t->mul[((size_t)y1 * t->w + x1) * 3 + k];
        out[k] = ((a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy) * (1.0f / 128.0f);
    }
}

/* packs/INSTALLED format: one pack directory per line relative to `root` ('#' comments, blank lines ignored); the first
 * usable line is the material base, later lines are merged in order (dependencies must come first). */
bb3d_matlib *bb3d_matlib_load_installed(const char *installed_file, const char *root, char *msg, size_t mc) {
    FILE *f = bb3d_fopen(installed_file, "r"); char line[512], full[900], err[256]; bb3d_matlib *lib = NULL; int bad = 0;
    if (msg && mc) msg[0] = 0;
    if (!f) { if (msg) snprintf(msg, mc, "no packs file %s: flat colours", installed_file); return NULL; }
    while (fgets(line, sizeof line, f)) {
        size_t n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r' || line[n - 1] == ' ')) line[--n] = 0;
        if (!n || line[0] == '#') continue;
        if (!bb3d_safe_relpath(line)) { bad++; if (msg) snprintf(msg, mc, "unsafe pack path %.80s skipped", line); continue; }
        bb3d_join(full, sizeof full, root, line); err[0] = 0;
        if (!lib) { lib = bb3d_matlib_load(full, err, sizeof err); if (!lib) { bad++; if (msg) snprintf(msg, mc, "pack %.80s unusable: %.120s", line, err); } }
        else if (bb3d_matlib_add_pack(lib, full, err, sizeof err)) { bad++; if (msg) snprintf(msg, mc, "pack %.80s skipped: %.120s", line, err); }
    }
    fclose(f);
    (void)bad;
    return lib;
}
