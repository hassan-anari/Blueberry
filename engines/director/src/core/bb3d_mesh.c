#include "bb3d_mesh.h"
#include <stdlib.h>
#include <string.h>

void bb3d_mesh_init(bb3d_mesh *m) { memset(m, 0, sizeof *m); }
void bb3d_mesh_free(bb3d_mesh *m) { free(m->v); free(m->n); free(m->idx); free(m->col); free(m->emis); free(m->tmat); free(m->uv); memset(m, 0, sizeof *m); }
void bb3d_mesh_clear(bb3d_mesh *m) { m->nv = 0; m->nt = 0; m->failed = 0; free(m->tmat); m->tmat = NULL; free(m->uv); m->uv = NULL; }
size_t bb3d_mesh_bytes(const bb3d_mesh *m) { return (size_t)m->cap_v * sizeof(v3) * (m->n ? 2 : 1) + (size_t)m->cap_t * (12 + 3 + 1) + (m->tmat ? (size_t)m->nt * 2 : 0) + (m->uv ? (size_t)m->nv * 8 : 0); }

int bb3d_mesh_add_vertex(bb3d_mesh *m, v3 p) {
    if (m->failed) return 0;
    if (m->nv == m->cap_v) {
        int nc = m->cap_v ? m->cap_v * 2 : 64; v3 *nv = (v3 *)realloc(m->v, (size_t)nc * sizeof(v3));
        if (!nv) { m->failed = 1; return 0; }
        m->v = nv;
        if (m->n) { v3 *nn = (v3 *)realloc(m->n, (size_t)nc * sizeof(v3)); if (!nn) { m->failed = 1; return 0; } m->n = nn; }
        m->cap_v = nc;
    }
    m->v[m->nv] = p;
    if (m->n) m->n[m->nv] = v3make(0, 0, 1);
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

/* ------------------------------------------------------------------ smoothing (crease-angle vertex normals) */
typedef struct { int32_t q[3]; int v; } weld_key;
static int cmp_weld(const void *a, const void *b) {
    const weld_key *x = (const weld_key *)a, *y = (const weld_key *)b; int i;
    for (i = 0; i < 3; i++) if (x->q[i] != y->q[i]) return x->q[i] < y->q[i] ? -1 : 1;
    return x->v < y->v ? -1 : x->v > y->v;
}
typedef struct { int v; int32_t q[3]; int corner; } split_key;
static int cmp_split(const void *a, const void *b) {
    const split_key *x = (const split_key *)a, *y = (const split_key *)b; int i;
    if (x->v != y->v) return x->v < y->v ? -1 : 1;
    for (i = 0; i < 3; i++) if (x->q[i] != y->q[i]) return x->q[i] < y->q[i] ? -1 : 1;
    return x->corner < y->corner ? -1 : x->corner > y->corner;
}
static int32_t qf(float f, float s) { return (int32_t)floorf(f * s + 0.5f); }
int bb3d_mesh_smooth(bb3d_mesh *m, float crease_deg) {
    int nv = m->nv, nt = m->nt, i, k, rc = -1, nnew = 0;
    weld_key *wk = NULL; int *weld = NULL, *off = NULL, *adj = NULL, *fill = NULL; v3 *fn = NULL, *fu = NULL, *cn = NULL; split_key *sk = NULL;
    v3 *nvp = NULL, *nnp = NULL; uint32_t *nidx = NULL; int nweld = 0; float cosc = cosf(BB3D_DEG2RAD(crease_deg));
    if (m->failed) return -1;
    if (nt == 0 || nv == 0) { free(m->n); m->n = NULL; return 0; }
    wk = (weld_key *)malloc(sizeof *wk * (size_t)nv); weld = (int *)malloc(sizeof(int) * (size_t)nv);
    fn = (v3 *)malloc(sizeof(v3) * (size_t)nt); fu = (v3 *)malloc(sizeof(v3) * (size_t)nt); cn = (v3 *)malloc(sizeof(v3) * (size_t)nt * 3);
    sk = (split_key *)malloc(sizeof *sk * (size_t)nt * 3);
    if (!wk || !weld || !fn || !fu || !cn || !sk) goto done;
    /* 1. weld coincident positions (0.05 mm grid) */
    for (i = 0; i < nv; i++) { wk[i].q[0] = qf(m->v[i].x, 20000.0f); wk[i].q[1] = qf(m->v[i].y, 20000.0f); wk[i].q[2] = qf(m->v[i].z, 20000.0f); wk[i].v = i; }
    qsort(wk, (size_t)nv, sizeof *wk, cmp_weld);
    for (i = 0; i < nv; i++) { if (i == 0 || memcmp(wk[i].q, wk[i - 1].q, sizeof wk[i].q)) nweld++; weld[wk[i].v] = nweld - 1; }
    /* 2. face normals: raw cross product (area weighted) and unit */
    for (i = 0; i < nt; i++) {
        v3 a = m->v[m->idx[i * 3]], b = m->v[m->idx[i * 3 + 1]], c = m->v[m->idx[i * 3 + 2]];
        fn[i] = v3cross(v3sub(b, a), v3sub(c, a));
        fu[i] = v3len(fn[i]) > 1e-14f ? v3norm(fn[i]) : v3make(0, 0, 0);
    }
    /* 3. faces around each welded position */
    off = (int *)calloc((size_t)nweld + 1, sizeof(int)); fill = (int *)calloc((size_t)nweld, sizeof(int)); adj = (int *)malloc(sizeof(int) * (size_t)nt * 3);
    if (!off || !fill || !adj) goto done;
    for (i = 0; i < nt * 3; i++) off[weld[m->idx[i]] + 1]++;
    for (i = 0; i < nweld; i++) off[i + 1] += off[i];
    for (i = 0; i < nt * 3; i++) { int wd = weld[m->idx[i]]; adj[off[wd] + fill[wd]++] = i / 3; }
    /* 4. corner normals: sum of neighbouring faces within the crease angle of this face */
    for (i = 0; i < nt; i++) for (k = 0; k < 3; k++) {
        int wd = weld[m->idx[i * 3 + k]], j; v3 sum = v3make(0, 0, 0), prev = v3make(9, 9, 9);
        if (fu[i].x == 0 && fu[i].y == 0 && fu[i].z == 0) { cn[i * 3 + k] = v3make(0, 0, 1); continue; }
        for (j = off[wd]; j < off[wd + 1]; j++) {
            int f = adj[j];
            if (f == i || v3dot(fu[f], fu[i]) >= cosc) {
                /* a face listed twice at one position (degenerate) is counted once */
                if (j > off[wd] && adj[j - 1] == f) continue;
                sum = v3add(sum, fn[f]);
            }
        }
        (void)prev;
        cn[i * 3 + k] = v3len(sum) > 1e-14f ? v3norm(sum) : fu[i];
    }
    /* 5. split vertices that need different normals; share the rest */
    for (i = 0; i < nt * 3; i++) { sk[i].v = (int)m->idx[i]; sk[i].q[0] = qf(cn[i].x, 512.0f); sk[i].q[1] = qf(cn[i].y, 512.0f); sk[i].q[2] = qf(cn[i].z, 512.0f); sk[i].corner = i; }
    qsort(sk, (size_t)nt * 3, sizeof *sk, cmp_split);
    nvp = (v3 *)malloc(sizeof(v3) * (size_t)nt * 3); nnp = (v3 *)malloc(sizeof(v3) * (size_t)nt * 3); nidx = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)nt * 3);
    if (!nvp || !nnp || !nidx) goto done;
    for (i = 0; i < nt * 3; i++) {
        if (i == 0 || sk[i].v != sk[i - 1].v || memcmp(sk[i].q, sk[i - 1].q, sizeof sk[i].q)) { nvp[nnew] = m->v[sk[i].v]; nnp[nnew] = cn[sk[i].corner]; nnew++; }
        nidx[sk[i].corner] = (uint32_t)(nnew - 1);
    }
    /* vertex order follows the sort (deterministic); shrink */
    free(m->v); free(m->n); free(m->idx);
    m->v = nvp; m->n = nnp; m->cap_v = nt * 3; m->nv = nnew; m->idx = nidx; m->cap_t = nt;
    nvp = nnp = NULL; nidx = NULL;
    rc = 0;
done:
    free(wk); free(weld); free(fn); free(fu); free(cn); free(sk); free(off); free(fill); free(adj); free(nvp); free(nnp); free(nidx);
    if (rc) m->failed = 1;
    return rc;
}

/* ------------------------------------------------------------------ additional builders */
void bb3d_grid_quad(bb3d_mesh *m, m4 xf, v3 a, v3 b, v3 c, v3 d, int nu, int nvv, const float rgb[3], int emissive) {
    int i, j, base = m->nv;
    if (nu < 1) nu = 1; if (nvv < 1) nvv = 1;
    for (j = 0; j <= nvv; j++) for (i = 0; i <= nu; i++) {
        float u = (float)i / (float)nu, v = (float)j / (float)nvv;
        v3 p0 = v3lerp(a, b, u), p1 = v3lerp(d, c, u);
        bb3d_mesh_add_vertex(m, m4point(xf, v3lerp(p0, p1, v)));
    }
    for (j = 0; j < nvv; j++) for (i = 0; i < nu; i++) {
        int i0 = base + j * (nu + 1) + i, i1 = i0 + 1, i3 = i0 + nu + 1, i2 = i3 + 1;
        bb3d_mesh_add_tri(m, i0, i1, i2, rgb, emissive);
        bb3d_mesh_add_tri(m, i0, i2, i3, rgb, emissive);
    }
}
void bb3d_rbox(bb3d_mesh *m, m4 xf, v3 c, v3 s, float r, int k, const float rgb[3]) {
    /* rows: 2(k+1) (top hemisphere k+1 rows incl. pole, bottom k+1); columns: 4(k+1) (each quadrant k+1 incl. both ends) */
    int rows, cols, i, j, base = m->nv; v3 h;
    float mr = fminf(s.x, fminf(s.y, s.z)) * 0.5f;
    if (r > mr * 0.95f) r = mr * 0.95f;
    if (r <= 1e-4f || k < 1) { bb3d_box(m, xf, c, s, rgb); return; }
    h = v3make(s.x * 0.5f - r, s.y * 0.5f - r, s.z * 0.5f - r);
    rows = 2 * (k + 1); cols = 4 * (k + 1);
    for (i = 0; i < rows; i++) {
        int top = i <= k; float th = top ? (BB3D_PI * 0.5f) * (float)i / (float)k : BB3D_PI * 0.5f + (BB3D_PI * 0.5f) * (float)(i - k - 1) / (float)k;
        float st = sinf(th), ct = cosf(th), oz = top ? h.z : -h.z;
        for (j = 0; j < cols; j++) {
            int q = j / (k + 1), u = j % (k + 1); float ph = (float)q * BB3D_PI * 0.5f + (BB3D_PI * 0.5f) * (float)u / (float)k;
            float ox = (q == 0 || q == 3) ? h.x : -h.x, oy = (q == 0 || q == 1) ? h.y : -h.y;
            v3 p = v3make(c.x + ox + r * st * cosf(ph), c.y + oy + r * st * sinf(ph), c.z + oz + r * ct);
            bb3d_mesh_add_vertex(m, m4point(xf, p));
        }
    }
    for (i = 0; i + 1 < rows; i++) for (j = 0; j < cols; j++) {
        int jn = (j + 1) % cols, a0 = base + i * cols + j, a1 = base + i * cols + jn, b0 = base + (i + 1) * cols + j, b1 = base + (i + 1) * cols + jn;
        bb3d_mesh_add_tri(m, a0, b0, b1, rgb, 0);
        bb3d_mesh_add_tri(m, a0, b1, a1, rgb, 0);
    }
    /* flat caps between the four quadrant corners (row 0 = top pole ring, last row = bottom pole ring) */
    {
        int t0 = base, t1 = base + (k + 1), t2 = base + 2 * (k + 1), t3 = base + 3 * (k + 1), lb = base + (rows - 1) * cols;
        bb3d_mesh_add_tri(m, t0, t1, t2, rgb, 0); bb3d_mesh_add_tri(m, t0, t2, t3, rgb, 0);
        bb3d_mesh_add_tri(m, lb, lb + 2 * (k + 1), lb + (k + 1), rgb, 0); bb3d_mesh_add_tri(m, lb, lb + 3 * (k + 1), lb + 2 * (k + 1), rgb, 0);
    }
}
void bb3d_ellipsoid(bb3d_mesh *m, m4 xf, v3 c, v3 rad, int rings, int segs, const float rgb[3]) {
    m4 S = m4mul(xf, m4mul(m4translate(c), m4scale(rad)));
    bb3d_sphere(m, S, v3make(0, 0, 0), 1.0f, rings, segs, rgb);
}
static m4 basis_z(v3 a, v3 b, float *len) {
    v3 d = v3sub(b, a), z, x, y; m4 B = m4identity(); float l = v3len(d);
    *len = l; if (l < 1e-6f) return B;
    z = v3scale(d, 1.0f / l);
    x = fabsf(z.z) < 0.9f ? v3norm(v3cross(v3make(0, 0, 1), z)) : v3norm(v3cross(v3make(1, 0, 0), z));
    y = v3cross(z, x);
    B.m[0] = x.x; B.m[1] = x.y; B.m[2] = x.z; B.m[4] = y.x; B.m[5] = y.y; B.m[6] = y.z; B.m[8] = z.x; B.m[9] = z.y; B.m[10] = z.z;
    B.m[12] = a.x; B.m[13] = a.y; B.m[14] = a.z;
    return B;
}
void bb3d_capsule(bb3d_mesh *m, m4 xf, v3 a, v3 b, float r0, float r1, int segs, const float rgb[3]) {
    float len, prof[2 * 12]; int n = 0, i, hs = 3; m4 B = basis_z(a, b, &len);
    if (len < 1e-6f) { bb3d_sphere(m, xf, a, r0, 6, segs, rgb); return; }
    /* profile from the bottom pole up the cylinder to the top pole */
    for (i = 0; i <= hs; i++) { float t = (BB3D_PI * 0.5f) * (float)i / (float)hs; prof[n * 2] = r0 * sinf(t); prof[n * 2 + 1] = -r0 * cosf(t); n++; }
    for (i = 0; i <= hs; i++) { float t = (BB3D_PI * 0.5f) * (float)i / (float)hs; prof[n * 2] = r1 * cosf(t); prof[n * 2 + 1] = len + r1 * sinf(t); n++; }
    bb3d_lathe(m, m4mul(xf, B), prof, n, segs, rgb, 0);
}
void bb3d_lathe(bb3d_mesh *m, m4 xf, const float *rz, int n, int segs, const float rgb[3], int emissive) {
    int i, j, base = m->nv;
    if (n < 2 || segs < 3) return;
    for (i = 0; i < n; i++) for (j = 0; j < segs; j++) {
        float a = 2 * BB3D_PI * (float)j / (float)segs, r = rz[i * 2];
        bb3d_mesh_add_vertex(m, m4point(xf, v3make(r * cosf(a), r * sinf(a), rz[i * 2 + 1])));
    }
    for (i = 0; i + 1 < n; i++) for (j = 0; j < segs; j++) {
        int jn = (j + 1) % segs, a0 = base + i * segs + j, a1 = base + i * segs + jn, b0 = base + (i + 1) * segs + j, b1 = base + (i + 1) * segs + jn;
        int ri = rz[i * 2] > 1e-6f, rn = rz[(i + 1) * 2] > 1e-6f;
        if (ri) bb3d_mesh_add_tri(m, a0, a1, b1, rgb, emissive);
        if (rn) bb3d_mesh_add_tri(m, a0, b1, b0, rgb, emissive);
    }
    /* close open ends with a fan */
    if (rz[0] > 1e-6f) { int c0 = bb3d_mesh_add_vertex(m, m4point(xf, v3make(0, 0, rz[1]))); for (j = 0; j < segs; j++) bb3d_mesh_add_tri(m, c0, base + (j + 1) % segs, base + j, rgb, emissive); }
    if (rz[(n - 1) * 2] > 1e-6f) { int c1 = bb3d_mesh_add_vertex(m, m4point(xf, v3make(0, 0, rz[(n - 1) * 2 + 1]))), lb = base + (n - 1) * segs; for (j = 0; j < segs; j++) bb3d_mesh_add_tri(m, c1, lb + j, lb + (j + 1) % segs, rgb, emissive); }
}
void bb3d_loft(bb3d_mesh *m, m4 xf, const float (*rg)[4], int n, int segs, const float rgb[3]) {
    int i, j, base = m->nv, c0, c1;
    if (n < 2 || segs < 3) return;
    for (i = 0; i < n; i++) for (j = 0; j < segs; j++) {
        float a = 2 * BB3D_PI * (float)j / (float)segs;
        bb3d_mesh_add_vertex(m, m4point(xf, v3make(rg[i][1] * cosf(a), rg[i][3] + rg[i][2] * sinf(a), rg[i][0])));
    }
    for (i = 0; i + 1 < n; i++) for (j = 0; j < segs; j++) {
        int jn = (j + 1) % segs, a0 = base + i * segs + j, a1 = base + i * segs + jn, b0 = base + (i + 1) * segs + j, b1 = base + (i + 1) * segs + jn;
        bb3d_mesh_add_tri(m, a0, a1, b1, rgb, 0); bb3d_mesh_add_tri(m, a0, b1, b0, rgb, 0);
    }
    c0 = bb3d_mesh_add_vertex(m, m4point(xf, v3make(0, rg[0][3], rg[0][0])));
    c1 = bb3d_mesh_add_vertex(m, m4point(xf, v3make(0, rg[n - 1][3], rg[n - 1][0])));
    for (j = 0; j < segs; j++) {
        bb3d_mesh_add_tri(m, c0, base + (j + 1) % segs, base + j, rgb, 0);
        bb3d_mesh_add_tri(m, c1, base + (n - 1) * segs + j, base + (n - 1) * segs + (j + 1) % segs, rgb, 0);
    }
}
