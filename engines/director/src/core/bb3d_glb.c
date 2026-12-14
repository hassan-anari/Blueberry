#include "bb3d_glb.h"
#include "bb3d_material.h"
#include "bb3d_render.h"
#include "bb3d_sys.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#define CGLTF_IMPLEMENTATION
#include "cgltf.h"

/* ------------------------------------------------------------------ growable buffers */
/* normal handling (final validation fix): authored NORMAL is imported, smoothed vertex normals are exported */
static int g_import_authored_normals = 1, g_export_vertex_normals = 1;
typedef struct { char *p; size_t n, cap; int fail; } gbuf;
static void gput(gbuf *b, const void *d, size_t n) {
    if (b->fail) return;
    if (b->n + n + 1 > b->cap) { size_t nc = b->cap ? b->cap * 2 : 65536; char *np; while (nc < b->n + n + 1) nc *= 2; np = (char *)realloc(b->p, nc); if (!np) { b->fail = 1; return; } b->p = np; b->cap = nc; }
    memcpy(b->p + b->n, d, n); b->n += n; b->p[b->n] = 0;
}
static void gprintf(gbuf *b, const char *fmt, ...) { char t[1024]; va_list ap; int n; va_start(ap, fmt); n = vsnprintf(t, sizeof t, fmt, ap); va_end(ap); if (n > 0) gput(b, t, (size_t)(n < (int)sizeof t ? n : (int)sizeof t - 1)); }
static void gjstr(gbuf *b, const char *s) { gput(b, "\"", 1); for (; *s; s++) { if (*s == '"' || *s == '\\') gput(b, "\\", 1); if ((unsigned char)*s >= 0x20) gput(b, s, 1); } gput(b, "\"", 1); }
static void galign4(gbuf *b, char pad) { while (b->n % 4) gput(b, &pad, 1); }

static int m4inv_affine(m4 a, m4 *o) {
    /* inverse of rotation+translation (view matrices) */
    m4 r = m4identity(); int i, j;
    for (i = 0; i < 3; i++) for (j = 0; j < 3; j++) r.m[i * 4 + j] = a.m[j * 4 + i];
    for (i = 0; i < 3; i++) r.m[12 + i] = -(r.m[0 * 4 + i] * a.m[12] + r.m[1 * 4 + i] * a.m[13] + r.m[2 * 4 + i] * a.m[14]);
    *o = r; return 0;
}
static void gmatrix(gbuf *b, m4 m) { int i; gprintf(b, "\"matrix\":["); for (i = 0; i < 16; i++) gprintf(b, "%s%.7g", i ? "," : "", (double)m.m[i]); gprintf(b, "]"); }

/* the body (and tripod) of the camera the shot is filmed through is not part of what that camera sees */
static int skip_instance(const bb3d_scene *s, const bb3d_shot *sh, uint32_t e) {
    return sh && BB3D_ENTITY_KIND(e) == BB3D_KIND_CAMERA && BB3D_ENTITY_INDEX(e) < s->n_cameras && !strcmp(s->cameras[BB3D_ENTITY_INDEX(e)].id, sh->camera);
}
int bb3d_glb_export(const char *path, const bb3d_scene *s, bb3d_world *w, int shot) {
    gbuf js = {0}, bin = {0}, acc = {0}, views = {0}, meshes = {0}, nodes = {0}; int n_inst = bb3d_world_instance_count(w), i, j, k;
    int *mesh_map = NULL, n_mesh_ids = 0, n_meshes = 0, n_acc = 0, n_views = 0, n_nodes = 0, rc = -1, n_mats = 0; static uint32_t mats[512];
    char hex[17]; const bb3d_shot *sh = shot >= 0 && shot < s->n_shots ? &s->shots[shot] : NULL;
    for (i = 0; i < n_inst; i++) { int mid; bb3d_world_instance(w, i, NULL, &mid, NULL, NULL); if (mid + 1 > n_mesh_ids) n_mesh_ids = mid + 1; }
    mesh_map = (int *)malloc(sizeof(int) * (size_t)(n_mesh_ids + 1));
    if (!mesh_map) return -1;
    for (i = 0; i < n_mesh_ids; i++) mesh_map[i] = -1;
    /* meshes: one glTF mesh per cached geometry, flat normals, linear vertex colours, emissive split */
    for (i = 0; i < n_inst; i++) {
        const bb3d_mesh *m; int mid, first = 1; uint32_t ent;
        bb3d_world_instance(w, i, &m, &mid, NULL, &ent);
        if (skip_instance(s, sh, ent)) continue;
        if (mesh_map[mid] >= 0 || m->nt == 0) continue;
        mesh_map[mid] = n_meshes++;
        gprintf(&meshes, "%s{\"name\":\"mesh_%d\",\"primitives\":[", n_meshes > 1 ? "," : "", mid);
        /* one primitive per (colour, emissive) group, each with its own material: viewers that ignore COLOR_0 still see colours */
        for (j = 0; j < m->nt; j++) {
            uint32_t key = (uint32_t)m->col[j * 3] << 16 | (uint32_t)m->col[j * 3 + 1] << 8 | m->col[j * 3 + 2] | (uint32_t)m->emis[j] << 24;
            int g, seen = 0, mat = -1, cnt = 0; size_t off; float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
            for (g = 0; g < j; g++) if (((uint32_t)m->col[g * 3] << 16 | (uint32_t)m->col[g * 3 + 1] << 8 | m->col[g * 3 + 2] | (uint32_t)m->emis[g] << 24) == key) { seen = 1; break; }
            if (seen) continue;
            for (g = 0; g < n_mats; g++) if (mats[g] == key) mat = g;
            if (mat < 0 && n_mats < 512) { mats[n_mats] = key; mat = n_mats++; }
            if (mat < 0) mat = 0;
            for (g = j; g < m->nt; g++) if (((uint32_t)m->col[g * 3] << 16 | (uint32_t)m->col[g * 3 + 1] << 8 | m->col[g * 3 + 2] | (uint32_t)m->emis[g] << 24) == key) cnt++;
            galign4(&bin, 0); off = bin.n;
            for (g = j; g < m->nt; g++) if (((uint32_t)m->col[g * 3] << 16 | (uint32_t)m->col[g * 3 + 1] << 8 | m->col[g * 3 + 2] | (uint32_t)m->emis[g] << 24) == key) for (k = 0; k < 3; k++) {
                v3 p = m->v[m->idx[g * 3 + k]]; float f3[3]; f3[0] = p.x; f3[1] = p.y; f3[2] = p.z; gput(&bin, f3, 12);
                if (p.x < lo[0]) lo[0] = p.x; if (p.y < lo[1]) lo[1] = p.y; if (p.z < lo[2]) lo[2] = p.z;
                if (p.x > hi[0]) hi[0] = p.x; if (p.y > hi[1]) hi[1] = p.y; if (p.z > hi[2]) hi[2] = p.z;
            }
            gprintf(&views, "%s{\"buffer\":0,\"byteOffset\":%lu,\"byteLength\":%lu,\"target\":34962}", n_views ? "," : "", (unsigned long)off, (unsigned long)(cnt * 36));
            gprintf(&acc, "%s{\"bufferView\":%d,\"componentType\":5126,\"count\":%d,\"type\":\"VEC3\",\"min\":[%.9g,%.9g,%.9g],\"max\":[%.9g,%.9g,%.9g]}",
                    n_acc ? "," : "", n_views, cnt * 3, (double)lo[0], (double)lo[1], (double)lo[2], (double)hi[0], (double)hi[1], (double)hi[2]);
            n_views++; n_acc++;
            off = bin.n;
            for (g = j; g < m->nt; g++) if (((uint32_t)m->col[g * 3] << 16 | (uint32_t)m->col[g * 3 + 1] << 8 | m->col[g * 3 + 2] | (uint32_t)m->emis[g] << 24) == key) {
                v3 a = m->v[m->idx[g * 3]], b2 = m->v[m->idx[g * 3 + 1]], c = m->v[m->idx[g * 3 + 2]], nn = v3cross(v3sub(b2, a), v3sub(c, a)); float f3[3];
                nn = v3len(nn) > 1e-12f ? v3norm(nn) : v3make(0, 0, 1); f3[0] = nn.x; f3[1] = nn.y; f3[2] = nn.z;
                /* final validation: export the smoothed per-vertex normals the viewport shades with (was: flat face normals
                 * only, so every curved surface arrived faceted in Jolteon/Forma/any glTF viewer) */
                if (m->n && g_export_vertex_normals) for (k = 0; k < 3; k++) { v3 vn = m->n[m->idx[g * 3 + k]]; float f[3]; vn = v3len(vn) > 1e-12f ? v3norm(vn) : nn; f[0] = vn.x; f[1] = vn.y; f[2] = vn.z; gput(&bin, f, 12); }
                else for (k = 0; k < 3; k++) gput(&bin, f3, 12);
            }
            gprintf(&views, ",{\"buffer\":0,\"byteOffset\":%lu,\"byteLength\":%lu,\"target\":34962}", (unsigned long)off, (unsigned long)(cnt * 36));
            gprintf(&acc, ",{\"bufferView\":%d,\"componentType\":5126,\"count\":%d,\"type\":\"VEC3\"}", n_views, cnt * 3);
            n_views++; n_acc++;
            gprintf(&meshes, "%s{\"attributes\":{\"POSITION\":%d,\"NORMAL\":%d},\"material\":%d}", first ? "" : ",", n_acc - 2, n_acc - 1, mat);
            first = 0;
        }
        gprintf(&meshes, "]}");
    }
    /* nodes: instances, then cameras, then lights; all children of a Y-up root */
    for (i = 0; i < n_inst; i++) {
        const bb3d_mesh *m; int mid; m4 xf; uint32_t e; const char *kind; int idx; const char *nm = "";
        bb3d_world_instance(w, i, &m, &mid, &xf, &e);
        if (mesh_map[mid] < 0 || skip_instance(s, sh, e)) continue;
        idx = BB3D_ENTITY_INDEX(e);
        switch (BB3D_ENTITY_KIND(e)) {
        case BB3D_KIND_OBJECT: kind = "object"; nm = s->objects[idx].id; break;
        case BB3D_KIND_ACTOR: kind = "actor"; nm = s->actors[idx].id; break;
        case BB3D_KIND_LIGHT: kind = "light_fixture"; nm = s->lights[idx].id; break;
        case BB3D_KIND_CAMERA: kind = "camera_body"; nm = s->cameras[idx].id; break;
        default: kind = "room"; nm = idx ? "walls" : "floor"; break;
        }
        gprintf(&nodes, "%s{\"name\":", n_nodes ? "," : ""); gjstr(&nodes, nm);
        gprintf(&nodes, ",\"mesh\":%d,", mesh_map[mid]); gmatrix(&nodes, xf);
        gprintf(&nodes, ",\"extras\":{\"bb_kind\":\"%s\"}}", kind);
        n_nodes++;
    }
    for (i = 0; i < s->n_cameras; i++) {
        bb3d_cam_state cs; m4 cw; bb3d_view v;
        memcpy(cs.pos, s->cameras[i].pos, sizeof cs.pos); memcpy(cs.target, s->cameras[i].target, sizeof cs.target);
        cs.roll = s->cameras[i].roll; cs.fov_v_deg = s->cameras[i].fov_v_deg; cs.aspect = (float)s->cameras[i].aspect_w / (float)s->cameras[i].aspect_h;
        if (sh && !strcmp(sh->camera, s->cameras[i].id)) bb3d_shot_camera(s, sh, 0, &cs);
        bb3d_view_shot(&v, &cs); m4inv_affine(v.view, &cw);
        gprintf(&nodes, ",{\"name\":"); gjstr(&nodes, s->cameras[i].id); gprintf(&nodes, ",\"camera\":%d,", i); gmatrix(&nodes, cw); gprintf(&nodes, "}");
        n_nodes++;
    }
    {
        int nl = 0;
        for (i = 0; i < s->n_lights; i++) {
            const bb3d_light *l = &s->lights[i]; bb3d_view v; m4 lw; bb3d_cam_state cs;
            if (!bb3d_shot_light_on(s, sh, i)) continue;
            memcpy(cs.pos, l->pos, sizeof cs.pos); memcpy(cs.target, l->target, sizeof cs.target); cs.roll = 0; cs.fov_v_deg = 60; cs.aspect = 1;
            if (l->type == BB3D_LIGHT_POINT) { cs.target[0] += 0.001f; cs.target[2] -= 1; }
            bb3d_view_shot(&v, &cs); m4inv_affine(v.view, &lw);
            gprintf(&nodes, ",{\"name\":"); gjstr(&nodes, l->id); gprintf(&nodes, ",\"extensions\":{\"KHR_lights_punctual\":{\"light\":%d}},", nl); gmatrix(&nodes, lw); gprintf(&nodes, "}");
            n_nodes++; nl++;
        }
    }
    /* JSON */
    snprintf(hex, sizeof hex, "%016llx", (unsigned long long)bb3d_scene_hash(s));
    gprintf(&js, "{\"asset\":{\"version\":\"2.0\",\"generator\":\"Blueberry Director 3D spike (phase01r-b)\",\"extras\":{\"scene_id\":"); gjstr(&js, s->scene_id);
    gprintf(&js, ",\"revision\":%d,\"scene_hash\":\"%s\",\"shot\":", s->revision, hex); gjstr(&js, sh ? sh->id : "");
    gprintf(&js, ",\"lights_note\":\"intensities are illustrative planning values, not photometric\"}},");
    gprintf(&js, "\"extensionsUsed\":[\"KHR_lights_punctual\"],\"scene\":0,\"scenes\":[{\"nodes\":[%d]}],", n_nodes);
    gprintf(&js, "\"nodes\":["); if (nodes.p) gput(&js, nodes.p, nodes.n);
    gprintf(&js, "%s{\"name\":\"zup_to_yup_root\",\"rotation\":[-0.70710678,0,0,0.70710678],\"children\":[", n_nodes ? "," : "");
    for (i = 0; i < n_nodes; i++) gprintf(&js, "%s%d", i ? "," : "", i);
    gprintf(&js, "]}],\"meshes\":["); if (meshes.p) gput(&js, meshes.p, meshes.n); gprintf(&js, "],");
    gprintf(&js, "\"materials\":[");
    if (!n_mats) { mats[0] = 0xb0b0b0; n_mats = 1; }
    for (i = 0; i < n_mats; i++) {
        double c[3]; int q; for (q = 0; q < 3; q++) c[q] = pow(((mats[i] >> (16 - 8 * q)) & 0xff) / 255.0, 2.2);   /* sRGB -> linear */
        if (mats[i] >> 24) gprintf(&js, "%s{\"name\":\"emitter_%d\",\"emissiveFactor\":[1,0.97,0.9],\"pbrMetallicRoughness\":{\"baseColorFactor\":[%.5f,%.5f,%.5f,1],\"metallicFactor\":0,\"roughnessFactor\":1}}", i ? "," : "", i, c[0], c[1], c[2]);
        else gprintf(&js, "%s{\"name\":\"mat_%06x\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[%.5f,%.5f,%.5f,1],\"metallicFactor\":0,\"roughnessFactor\":0.8}}", i ? "," : "", (unsigned)(mats[i] & 0xffffff), c[0], c[1], c[2]);
    }
    gprintf(&js, "],");
    gprintf(&js, "\"cameras\":[");
    for (i = 0; i < s->n_cameras; i++) gprintf(&js, "%s{\"name\":\"%s\",\"type\":\"perspective\",\"perspective\":{\"yfov\":%.7g,\"aspectRatio\":%.7g,\"znear\":0.05,\"zfar\":300}}",
                                                i ? "," : "", s->cameras[i].id, (double)BB3D_DEG2RAD(s->cameras[i].fov_v_deg), (double)s->cameras[i].aspect_w / s->cameras[i].aspect_h);
    gprintf(&js, "],\"extensions\":{\"KHR_lights_punctual\":{\"lights\":[");
    {
        int nl = 0;
        for (i = 0; i < s->n_lights; i++) {
            const bb3d_light *l = &s->lights[i]; const char *ty;
            if (!bb3d_shot_light_on(s, sh, i)) continue;
            ty = l->type == BB3D_LIGHT_SUN ? "directional" : l->type == BB3D_LIGHT_POINT ? "point" : "spot";
            gprintf(&js, "%s{\"name\":\"%s\",\"type\":\"%s\",\"intensity\":%.6g,\"color\":[1,1,1]", nl ? "," : "", l->id, ty, (double)(l->type == BB3D_LIGHT_SUN ? l->intensity * 3 : l->intensity * 40));
            if (!strcmp(ty, "spot")) gprintf(&js, ",\"spot\":{\"innerConeAngle\":%.6g,\"outerConeAngle\":%.6g}", (double)BB3D_DEG2RAD(l->cone_deg * 0.25f), (double)BB3D_DEG2RAD(bb3d_clampf(l->cone_deg * 0.5f, 3, 89)));
            gprintf(&js, "}"); nl++;
        }
    }
    gprintf(&js, "]}},\"accessors\":["); if (acc.p) gput(&js, acc.p, acc.n);
    gprintf(&js, "],\"bufferViews\":["); if (views.p) gput(&js, views.p, views.n);
    gprintf(&js, "],\"buffers\":[{\"byteLength\":%lu}]}", (unsigned long)bin.n);
    galign4(&js, ' '); galign4(&bin, 0);
    if (!js.fail && !bin.fail && !acc.fail && !views.fail && !meshes.fail && !nodes.fail) {
        gbuf out = {0}; uint32_t h[3], ch[2];
        h[0] = 0x46546C67; h[1] = 2; h[2] = (uint32_t)(12 + 8 + js.n + 8 + bin.n);
        gput(&out, h, 12);
        ch[0] = (uint32_t)js.n; ch[1] = 0x4E4F534A; gput(&out, ch, 8); gput(&out, js.p, js.n);
        ch[0] = (uint32_t)bin.n; ch[1] = 0x004E4942; gput(&out, ch, 8); gput(&out, bin.p, bin.n);
        if (!out.fail) rc = bb3d_write_file(path, out.p, out.n);
        free(out.p);
    }
    free(js.p); free(bin.p); free(acc.p); free(views.p); free(meshes.p); free(nodes.p); free(mesh_map);
    return rc;
}

/* ------------------------------------------------------------------ import / inspect (cgltf) */
/* PH05-M02 F1: cgltf's default reader uses fopen (ANSI code page on Windows); read through the UTF-8 wrapper instead.
 * The size bound is the same import limit load_gltf checks; release frees with free() (memory options are default). */
static cgltf_result glb_file_read(const struct cgltf_memory_options *mo, const struct cgltf_file_options *fo, const char *path, cgltf_size *size, void **data) {
    size_t n = 0; char *b;
    (void)mo; (void)fo;
    if (!(b = bb3d_read_file(path, &n, BB3D_IMPORT_MAX_BYTES))) return cgltf_result_file_not_found;
    *size = (cgltf_size)n; *data = b;
    return cgltf_result_success;
}
static void glb_file_release(const struct cgltf_memory_options *mo, const struct cgltf_file_options *fo, void *data, cgltf_size size) { (void)mo; (void)fo; (void)size; free(data); }
static int load_gltf(const char *path, cgltf_data **out, char *err, int errcap) {
    cgltf_options opt; cgltf_result r; long long sz = bb3d_file_size(path);
    if (sz < 0) { snprintf(err, (size_t)errcap, "cannot open %s", path); return -1; }
    if (sz > (long long)BB3D_IMPORT_MAX_BYTES) { snprintf(err, (size_t)errcap, "file is %lld bytes, limit %u", sz, BB3D_IMPORT_MAX_BYTES); return -1; }
    memset(&opt, 0, sizeof opt);
    opt.file.read = glb_file_read; opt.file.release = glb_file_release;
    r = cgltf_parse_file(&opt, path, out);
    if (r != cgltf_result_success) { snprintf(err, (size_t)errcap, "glTF parse failed (cgltf result %d)", (int)r); return -1; }
    /* only embedded (GLB BIN chunk) buffers are accepted: no external URIs, no data: URIs, no path escapes */
    { cgltf_size b; for (b = 0; b < (*out)->buffers_count; b++) if ((*out)->buffers[b].uri) { snprintf(err, (size_t)errcap, "external buffer URIs are not accepted"); cgltf_free(*out); *out = NULL; return -1; } }
    r = cgltf_load_buffers(&opt, *out, path);
    if (r != cgltf_result_success) { snprintf(err, (size_t)errcap, "glTF buffers failed (cgltf result %d)", (int)r); cgltf_free(*out); *out = NULL; return -1; }
    r = cgltf_validate(*out);
    if (r != cgltf_result_success) { snprintf(err, (size_t)errcap, "glTF validation failed (cgltf result %d)", (int)r); cgltf_free(*out); *out = NULL; return -1; }
    return 0;
}
static int count_tris(const cgltf_primitive *p) {
    if (p->type != cgltf_primitive_type_triangles) return 0;
    if (p->indices) return (int)(p->indices->count / 3);
    { cgltf_size a; for (a = 0; a < p->attributes_count; a++) if (p->attributes[a].type == cgltf_attribute_type_position) return (int)(p->attributes[a].data->count / 3); }
    return 0;
}
int bb3d_glb_import(const char *path, bb3d_mesh *out, int max_tris, char *err, int errcap) { return bb3d_glb_import_ex(path, out, max_tris, NULL, err, errcap); }
int bb3d_glb_import_ex(const char *path, bb3d_mesh *out, int max_tris, const struct bb3d_matlib *lib, char *err, int errcap) {
    cgltf_data *d = NULL; int want_uv = lib != NULL, cap_uv = 0; float *uvs = NULL; uint16_t *tm = NULL; int cap_tm = 0; cgltf_size ni, pi; int total = 0, missing_normals = out->nv > 0 && !out->n;
    if (load_gltf(path, &d, err, errcap)) return -1;
    for (ni = 0; ni < d->nodes_count; ni++) if (d->nodes[ni].mesh) for (pi = 0; pi < d->nodes[ni].mesh->primitives_count; pi++) total += count_tris(&d->nodes[ni].mesh->primitives[pi]);
    if (total > max_tris) { snprintf(err, (size_t)errcap, "%d triangles exceeds the limit of %d", total, max_tris); cgltf_free(d); return -1; }
    for (ni = 0; ni < d->nodes_count; ni++) {
        const cgltf_node *nd = &d->nodes[ni]; float wm[16], C[9]; m4 M;
        if (!nd->mesh) continue;
        cgltf_node_transform_world(nd, wm); memcpy(M.m, wm, sizeof wm);
        {   /* cofactor matrix of the upper 3x3 (column-major a[col*4+row]); C laid out column-major too */
            const float *A = M.m;
            #define AE(r, c) A[(c) * 4 + (r)]
            C[0] = AE(1,1) * AE(2,2) - AE(1,2) * AE(2,1); C[1] = AE(1,2) * AE(2,0) - AE(1,0) * AE(2,2); C[2] = AE(1,0) * AE(2,1) - AE(1,1) * AE(2,0);
            C[3] = AE(0,2) * AE(2,1) - AE(0,1) * AE(2,2); C[4] = AE(0,0) * AE(2,2) - AE(0,2) * AE(2,0); C[5] = AE(0,1) * AE(2,0) - AE(0,0) * AE(2,1);
            C[6] = AE(0,1) * AE(1,2) - AE(0,2) * AE(1,1); C[7] = AE(0,2) * AE(1,0) - AE(0,0) * AE(1,2); C[8] = AE(0,0) * AE(1,1) - AE(0,1) * AE(1,0);
            { float t, det = AE(0,0) * C[0] + AE(0,1) * C[1] + AE(0,2) * C[2]; int q;
              /* the block above filled C row-major (C[r*3+c] = cofactor(r,c)); transpose to the column-major layout used below */
              t = C[1]; C[1] = C[3]; C[3] = t; t = C[2]; C[2] = C[6]; C[6] = t; t = C[5]; C[5] = C[7]; C[7] = t;
              if (det < 0) for (q = 0; q < 9; q++) C[q] = -C[q]; }   /* mirrored node: keep normals pointing out */
            #undef AE
        }
        for (pi = 0; pi < nd->mesh->primitives_count; pi++) {
            const cgltf_primitive *p = &nd->mesh->primitives[pi]; const cgltf_accessor *pos = NULL, *nrm = NULL, *tc = NULL; cgltf_size a, t, nt; int base = out->nv; float rgb[3] = {0.7f, 0.7f, 0.7f}; int pmat = 0;
            if (p->type != cgltf_primitive_type_triangles) continue;
            for (a = 0; a < p->attributes_count; a++) if (p->attributes[a].type == cgltf_attribute_type_position) pos = p->attributes[a].data;
            for (a = 0; a < p->attributes_count; a++) if (p->attributes[a].type == cgltf_attribute_type_normal && p->attributes[a].data->count >= (pos ? pos->count : 0)) nrm = p->attributes[a].data;
            if (!pos) continue;
            if (!nrm || !g_import_authored_normals) missing_normals = 1;
            if (p->material && p->material->has_pbr_metallic_roughness) {
                int c; for (c = 0; c < 3; c++) rgb[c] = sqrtf(bb3d_clampf(p->material->pbr_metallic_roughness.base_color_factor[c], 0, 1)); /* linear -> ~sRGB */
            }
            if (want_uv) {   /* curated asset: glTF material name = pack material id (texture_mode "albedo"); TEXCOORD_0 kept */
                for (a = 0; a < p->attributes_count; a++) if (p->attributes[a].type == cgltf_attribute_type_texcoord && p->attributes[a].index == 0) tc = p->attributes[a].data;
                if (p->material && p->material->name) pmat = bb3d_matlib_find(lib, p->material->name);
                if (pmat && bb3d_matlib_get(lib, pmat)->albedo) { const float *bf = p->material->pbr_metallic_roughness.base_color_factor; int c;
                    for (c = 0; c < 3; c++) rgb[c] = 0.9063f * sqrtf(bb3d_clampf(bf[c], 0, 1)); }   /* sRGB 0.906 = linear 0.80 (x base colour factor) */
            }
            for (a = 0; a < pos->count; a++) {
                float v[3] = {0, 0, 0}; v3 q;
                cgltf_accessor_read_float(pos, a, v, 3);
                q = m4point(M, v3make(v[0], v[1], v[2]));
                bb3d_mesh_add_vertex(out, v3make(q.x, -q.z, q.y));    /* glTF Y-up -> Blueberry Z-up */
                if (want_uv && !out->failed) {
                    float uv[2] = {0, 0};
                    if (out->nv > cap_uv) { int nc = out->cap_v > out->nv ? out->cap_v : out->nv * 2; float *nu = (float *)realloc(uvs, sizeof(float) * 2 * (size_t)nc); if (!nu) { out->failed = 1; continue; } memset(nu + cap_uv * 2, 0, sizeof(float) * 2 * (size_t)(nc - cap_uv)); uvs = nu; cap_uv = nc; }
                    if (tc) cgltf_accessor_read_float(tc, a, uv, 2);
                    uvs[(out->nv - 1) * 2] = uv[0]; uvs[(out->nv - 1) * 2 + 1] = 1.0f - uv[1];   /* glTF v down -> texture v up (CPU/GPU flip back) */
                }
                if (!missing_normals && !out->failed) {
                    float nv[3] = {0, 0, 1}; v3 nn;
                    if (!out->n) { out->n = (v3 *)calloc((size_t)out->cap_v, sizeof(v3)); if (!out->n) { out->failed = 1; continue; } }
                    cgltf_accessor_read_float(nrm, a, nv, 3);
                    /* normal matrix = cofactor of the node's 3x3 (inverse-transpose up to scale): correct under non-uniform scale */
                    nn = v3make(C[0] * nv[0] + C[3] * nv[1] + C[6] * nv[2], C[1] * nv[0] + C[4] * nv[1] + C[7] * nv[2], C[2] * nv[0] + C[5] * nv[1] + C[8] * nv[2]);
                    nn = v3len(nn) > 1e-12f ? v3norm(nn) : v3make(0, 1, 0);
                    out->n[out->nv - 1] = v3make(nn.x, -nn.z, nn.y);
                }
            }
            nt = p->indices ? p->indices->count / 3 : pos->count / 3;
            for (t = 0; t < nt; t++) {
                cgltf_size i0 = t * 3, i1 = t * 3 + 1, i2 = t * 3 + 2;
                if (p->indices) { i0 = cgltf_accessor_read_index(p->indices, i0); i1 = cgltf_accessor_read_index(p->indices, i1); i2 = cgltf_accessor_read_index(p->indices, i2); }
                if (i0 >= pos->count || i1 >= pos->count || i2 >= pos->count) continue;
                bb3d_mesh_add_tri(out, base + (int)i0, base + (int)i1, base + (int)i2, rgb, 0);
                if (want_uv && !out->failed) {
                    if (out->nt > cap_tm) { int nc = out->nt * 2 + 64; uint16_t *nm = (uint16_t *)realloc(tm, sizeof(uint16_t) * (size_t)nc); if (!nm) { out->failed = 1; continue; } tm = nm; cap_tm = nc; }
                    tm[out->nt - 1] = (uint16_t)(tc ? pmat : 0);
                }
            }
        }
    }
    cgltf_free(d);
    if (out->failed) { free(uvs); free(tm); snprintf(err, (size_t)errcap, "out of memory"); return -1; }
    if (want_uv) { free(out->uv); out->uv = uvs; free(out->tmat); out->tmat = tm; }
    /* any primitive without NORMAL (or authored normals switched off): drop them, the world crease-smooths the mesh */
    if (missing_normals && out->n) { free(out->n); out->n = NULL; }
    return 0;
}
void bb3d_glb_set_normal_modes(int import_authored, int export_vertex) { g_import_authored_normals = import_authored; g_export_vertex_normals = export_vertex; }
/* mean angle (deg) between each corner's vertex normal and its face normal: 0 = flat-shaded data, larger = smooth */
static double normal_face_dev(const bb3d_mesh *m) {
    double sum = 0; long cnt = 0; int t, k;
    if (!m->n) return 0;
    for (t = 0; t < m->nt; t++) {
        v3 a = m->v[m->idx[t * 3]], b = m->v[m->idx[t * 3 + 1]], c = m->v[m->idx[t * 3 + 2]], f = v3cross(v3sub(b, a), v3sub(c, a));
        if (v3len(f) < 1e-12f) continue;
        f = v3norm(f);
        for (k = 0; k < 3; k++) { v3 n = m->n[m->idx[t * 3 + k]]; float d; if (v3len(n) < 1e-12f) continue; d = v3dot(v3norm(n), f); if (d > 1) d = 1; if (d < -1) d = -1; sum += acos(d) * 57.29577951; cnt++; }
    }
    return cnt ? sum / cnt : 0;
}
int bb3d_glb_inspect(const char *path, bb3d_glb_info *info, char *err, int errcap) {
    cgltf_data *d = NULL; cgltf_size i, p; bb3d_mesh m;
    memset(info, 0, sizeof *info);
    if (load_gltf(path, &d, err, errcap)) return -1;
    info->nodes = (int)d->nodes_count; info->meshes = (int)d->meshes_count; info->cameras = (int)d->cameras_count; info->lights = (int)d->lights_count;
    info->skins = (int)d->skins_count; info->animations = (int)d->animations_count; info->materials = (int)d->materials_count;
    for (i = 0; i < d->meshes_count; i++) for (p = 0; p < d->meshes[i].primitives_count; p++) {
        cgltf_size a; info->primitives++; info->triangles += count_tris(&d->meshes[i].primitives[p]);
        for (a = 0; a < d->meshes[i].primitives[p].attributes_count; a++) if (d->meshes[i].primitives[p].attributes[a].type == cgltf_attribute_type_normal) { info->primitives_with_normals++; break; }
    }
    cgltf_free(d);
    bb3d_mesh_init(&m);
    if (!bb3d_glb_import(path, &m, BB3D_IMPORT_MAX_TRIS, err, errcap)) {
        v3 lo, hi; bb3d_mesh_bounds(&m, &lo, &hi); info->instanced_triangles = m.nt;
        info->has_normals = m.n != NULL; info->normal_face_dev_deg = (float)normal_face_dev(&m);
        info->lo[0] = lo.x; info->lo[1] = lo.y; info->lo[2] = lo.z; info->hi[0] = hi.x; info->hi[1] = hi.y; info->hi[2] = hi.z;
    }
    bb3d_mesh_free(&m);
    return 0;
}
