#include "bb3d_mesh.h"
#include <stdlib.h>
#include <string.h>

void bb3d_mesh_init(bb3d_mesh *m) { memset(m, 0, sizeof *m); }
void bb3d_mesh_free(bb3d_mesh *m) { free(m->v); free(m->idx); free(m->col); free(m->emis); memset(m, 0, sizeof *m); }
void bb3d_mesh_clear(bb3d_mesh *m) { m->nv = 0; m->nt = 0; m->failed = 0; }
size_t bb3d_mesh_bytes(const bb3d_mesh *m) { return (size_t)m->cap_v * sizeof(v3) + (size_t)m->cap_t * (12 + 3 + 1); }

int bb3d_mesh_add_vertex(bb3d_mesh *m, v3 p) {
    if (m->failed) return 0;
    if (m->nv == m->cap_v) {
        int nc = m->cap_v ? m->cap_v * 2 : 64; v3 *nv = (v3 *)realloc(m->v, (size_t)nc * sizeof(v3));
        if (!nv) { m->failed = 1; return 0; }
        m->v = nv; m->cap_v = nc;
    }
    m->v[m->nv] = p;
    return m->nv++;
}
void bb3d_mesh_add_tri(bb3d_mesh *m, int a, int b, int c, const float rgb[3], int emissive) {
    if (m->failed) return;
    if (m->nt == m->cap_t) {
        int nc = m->cap_t ? m->cap_t * 2 : 64;
        uint32_t *ni = (uint32_t *)realloc(m->idx, (size_t)nc * 3 * sizeof(uint32_t));
        uint8_t *ncol, *ne;
        if (!ni) { m->failed = 1; return; }
        m->idx = ni;
        ncol = (uint8_t *)realloc(m->col, (size_t)nc * 3);
        if (!ncol) { m->failed = 1; return; }
        m->col = ncol;
        ne = (uint8_t *)realloc(m->emis, (size_t)nc);
        if (!ne) { m->failed = 1; return; }
        m->emis = ne; m->cap_t = nc;
    }
    m->idx[m->nt * 3] = (uint32_t)a; m->idx[m->nt * 3 + 1] = (uint32_t)b; m->idx[m->nt * 3 + 2] = (uint32_t)c;
    m->col[m->nt * 3] = (uint8_t)(bb3d_clampf(rgb[0], 0, 1) * 255.0f + 0.5f);
    m->col[m->nt * 3 + 1] = (uint8_t)(bb3d_clampf(rgb[1], 0, 1) * 255.0f + 0.5f);
    m->col[m->nt * 3 + 2] = (uint8_t)(bb3d_clampf(rgb[2], 0, 1) * 255.0f + 0.5f);
    m->emis[m->nt] = (uint8_t)(emissive ? 1 : 0);
    m->nt++;
}
void bb3d_mesh_append(bb3d_mesh *dst, const bb3d_mesh *src, m4 xf) {
    int base = dst->nv, i;
    for (i = 0; i < src->nv; i++) bb3d_mesh_add_vertex(dst, m4point(xf, src->v[i]));
    for (i = 0; i < src->nt; i++) {
        float rgb[3]; rgb[0] = src->col[i * 3] / 255.0f; rgb[1] = src->col[i * 3 + 1] / 255.0f; rgb[2] = src->col[i * 3 + 2] / 255.0f;
        bb3d_mesh_add_tri(dst, base + (int)src->idx[i * 3], base + (int)src->idx[i * 3 + 1], base + (int)src->idx[i * 3 + 2], rgb, src->emis[i]);
    }
}
void bb3d_mesh_bounds(const bb3d_mesh *m, v3 *lo, v3 *hi) {
    int i;
    if (!m->nv) { *lo = v3make(0, 0, 0); *hi = v3make(0, 0, 0); return; }
    *lo = *hi = m->v[0];
    for (i = 1; i < m->nv; i++) {
        v3 p = m->v[i];
        if (p.x < lo->x) lo->x = p.x; if (p.y < lo->y) lo->y = p.y; if (p.z < lo->z) lo->z = p.z;
        if (p.x > hi->x) hi->x = p.x; if (p.y > hi->y) hi->y = p.y; if (p.z > hi->z) hi->z = p.z;
    }
}
void bb3d_quad(bb3d_mesh *m, m4 xf, v3 a, v3 b, v3 c, v3 d, const float rgb[3], int emissive) {
    int i0 = bb3d_mesh_add_vertex(m, m4point(xf, a)), i1 = bb3d_mesh_add_vertex(m, m4point(xf, b));
    int i2 = bb3d_mesh_add_vertex(m, m4point(xf, c)), i3 = bb3d_mesh_add_vertex(m, m4point(xf, d));
    bb3d_mesh_add_tri(m, i0, i1, i2, rgb, emissive);
    bb3d_mesh_add_tri(m, i0, i2, i3, rgb, emissive);
}
void bb3d_box(bb3d_mesh *m, m4 xf, v3 c, v3 s, const float rgb[3]) {
    v3 h = v3scale(s, 0.5f), p[8]; int i, base;
    static const int f[6][4] = { {0,3,2,1}, {4,5,6,7}, {0,1,5,4}, {2,3,7,6}, {1,2,6,5}, {3,0,4,7} };
    for (i = 0; i < 8; i++) p[i] = v3make(c.x + ((i & 1) ^ ((i >> 1) & 1) ? h.x : -h.x), c.y + ((i & 2) ? h.y : -h.y), c.z + ((i & 4) ? h.z : -h.z));
    base = m->nv;
    for (i = 0; i < 8; i++) bb3d_mesh_add_vertex(m, m4point(xf, p[i]));
    for (i = 0; i < 6; i++) {
        bb3d_mesh_add_tri(m, base + f[i][0], base + f[i][1], base + f[i][2], rgb, 0);
        bb3d_mesh_add_tri(m, base + f[i][0], base + f[i][2], base + f[i][3], rgb, 0);
    }
}
void bb3d_cyl(bb3d_mesh *m, m4 xf, v3 base, float r0, float r1, float h, int segs, const float rgb[3]) {
    int i, b = m->nv, cb, ct;
    if (segs < 3) segs = 3;
    for (i = 0; i < segs; i++) {
        float a = 2 * BB3D_PI * (float)i / (float)segs, ca = cosf(a), sa = sinf(a);
        bb3d_mesh_add_vertex(m, m4point(xf, v3make(base.x + r0 * ca, base.y + r0 * sa, base.z)));
        bb3d_mesh_add_vertex(m, m4point(xf, v3make(base.x + r1 * ca, base.y + r1 * sa, base.z + h)));
    }
    cb = bb3d_mesh_add_vertex(m, m4point(xf, base));
    ct = bb3d_mesh_add_vertex(m, m4point(xf, v3make(base.x, base.y, base.z + h)));
    for (i = 0; i < segs; i++) {
        int j = (i + 1) % segs, a0 = b + 2 * i, a1 = b + 2 * i + 1, b0 = b + 2 * j, b1 = b + 2 * j + 1;
        bb3d_mesh_add_tri(m, a0, b0, b1, rgb, 0);
        bb3d_mesh_add_tri(m, a0, b1, a1, rgb, 0);
        if (r0 > 0) bb3d_mesh_add_tri(m, cb, b0, a0, rgb, 0);
        if (r1 > 0) bb3d_mesh_add_tri(m, ct, a1, b1, rgb, 0);
    }
}
void bb3d_cyl_between(bb3d_mesh *m, m4 xf, v3 a, v3 b, float r, int segs, const float rgb[3]) {
    v3 d = v3sub(b, a); float len = v3len(d); v3 z, x, y; m4 basis = m4identity();
    if (len < 1e-6f) return;
    z = v3scale(d, 1.0f / len);
    x = fabsf(z.z) < 0.9f ? v3norm(v3cross(v3make(0, 0, 1), z)) : v3norm(v3cross(v3make(1, 0, 0), z));
    y = v3cross(z, x);
    basis.m[0] = x.x; basis.m[1] = x.y; basis.m[2] = x.z;
    basis.m[4] = y.x; basis.m[5] = y.y; basis.m[6] = y.z;
    basis.m[8] = z.x; basis.m[9] = z.y; basis.m[10] = z.z;
    basis.m[12] = a.x; basis.m[13] = a.y; basis.m[14] = a.z;
    bb3d_cyl(m, m4mul(xf, basis), v3make(0, 0, 0), r, r, len, segs, rgb);
}
void bb3d_sphere(bb3d_mesh *m, m4 xf, v3 c, float r, int rings, int segs, const float rgb[3]) {
    int i, j, b = m->nv;
    if (rings < 2) rings = 2; if (segs < 3) segs = 3;
    for (i = 0; i <= rings; i++) {
        float th = BB3D_PI * (float)i / (float)rings, st = sinf(th), ct = cosf(th);
        for (j = 0; j < segs; j++) {
            float ph = 2 * BB3D_PI * (float)j / (float)segs;
            bb3d_mesh_add_vertex(m, m4point(xf, v3make(c.x + r * st * cosf(ph), c.y + r * st * sinf(ph), c.z + r * ct)));
        }
    }
    for (i = 0; i < rings; i++) for (j = 0; j < segs; j++) {
        int jn = (j + 1) % segs, a0 = b + i * segs + j, a1 = b + i * segs + jn, b0 = b + (i + 1) * segs + j, b1 = b + (i + 1) * segs + jn;
        if (i > 0) bb3d_mesh_add_tri(m, a0, b0, a1, rgb, 0);
        if (i < rings - 1) bb3d_mesh_add_tri(m, a1, b0, b1, rgb, 0);
    }
}
void bb3d_torus(bb3d_mesh *m, m4 xf, v3 c, float R, float r, int segs, int sides, v3 axis_dir, const float rgb[3], int emissive) {
    v3 z = v3norm(axis_dir), x = fabsf(z.z) < 0.9f ? v3norm(v3cross(v3make(0, 0, 1), z)) : v3norm(v3cross(v3make(1, 0, 0), z)), y = v3cross(z, x);
    int i, j, b = m->nv;
    for (i = 0; i < segs; i++) {
        float a = 2 * BB3D_PI * (float)i / (float)segs; v3 dir = v3add(v3scale(x, cosf(a)), v3scale(y, sinf(a)));
        for (j = 0; j < sides; j++) {
            float t = 2 * BB3D_PI * (float)j / (float)sides;
            v3 p = v3add(c, v3add(v3scale(dir, R + r * cosf(t)), v3scale(z, r * sinf(t))));
            bb3d_mesh_add_vertex(m, m4point(xf, p));
        }
    }
    for (i = 0; i < segs; i++) for (j = 0; j < sides; j++) {
        int in = (i + 1) % segs, jn = (j + 1) % sides;
        int a0 = b + i * sides + j, a1 = b + in * sides + j, b0 = b + i * sides + jn, b1 = b + in * sides + jn;
        bb3d_mesh_add_tri(m, a0, a1, b1, rgb, emissive);
        bb3d_mesh_add_tri(m, a0, b1, b0, rgb, emissive);
    }
}
