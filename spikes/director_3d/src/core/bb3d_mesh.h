/* Triangle mesh with per-triangle colour and optional per-vertex normals, plus builders for procedural assets.
 * Phase 01R-B final validation: meshes are smoothed once when built (bb3d_mesh_smooth: area-weighted vertex normals,
 * hard edges kept above a crease angle) and rendered with interpolated (Gouraud) shading. */
#ifndef BB3D_MESH_H
#define BB3D_MESH_H
#include "bb3d_math.h"
#include <stdint.h>
#include <stddef.h>

typedef struct {
    v3 *v; int nv, cap_v;
    v3 *n;                              /* per-vertex normals (NULL until bb3d_mesh_smooth / an importer sets them) */
    uint32_t *idx; int nt, cap_t;       /* 3 indices per triangle */
    uint8_t *col;                       /* 3 bytes (sRGB) per triangle */
    uint8_t *emis;                      /* 1 byte per triangle: 1 = emissive (light surfaces) */
    uint16_t *tmat;                     /* optional, per triangle: material index + 1 in the loaded material pack (0 = flat colour) */
    float *uv;                          /* optional, per vertex (2 floats): authored UVs (curated GLB assets); NULL = box projection */
    int failed;
} bb3d_mesh;

void bb3d_mesh_init(bb3d_mesh *m);
void bb3d_mesh_free(bb3d_mesh *m);
void bb3d_mesh_clear(bb3d_mesh *m);
int bb3d_mesh_add_vertex(bb3d_mesh *m, v3 p);
void bb3d_mesh_add_tri(bb3d_mesh *m, int a, int b, int c, const float rgb[3], int emissive);
void bb3d_mesh_append(bb3d_mesh *dst, const bb3d_mesh *src, m4 xf);
void bb3d_mesh_bounds(const bb3d_mesh *m, v3 *lo, v3 *hi);
size_t bb3d_mesh_bytes(const bb3d_mesh *m);
/* Compute per-vertex normals: faces meeting at a shared position are averaged (area-weighted) when the angle between
 * them is below crease_deg, otherwise the edge stays hard (vertices are split). Deterministic. Returns 0 or -1 (OOM). */
int bb3d_mesh_smooth(bb3d_mesh *m, float crease_deg);
#define BB3D_CREASE_DEFAULT 50.0f

/* builders (all in local space, transformed by xf, colour rgb in 0..1 sRGB) */
void bb3d_box(bb3d_mesh *m, m4 xf, v3 center, v3 size, const float rgb[3]);
void bb3d_cyl(bb3d_mesh *m, m4 xf, v3 base, float r0, float r1, float h, int segs, const float rgb[3]); /* along +Z */
void bb3d_cyl_between(bb3d_mesh *m, m4 xf, v3 a, v3 b, float r, int segs, const float rgb[3]);
void bb3d_sphere(bb3d_mesh *m, m4 xf, v3 c, float r, int rings, int segs, const float rgb[3]);
void bb3d_torus(bb3d_mesh *m, m4 xf, v3 c, float R, float r, int segs, int sides, v3 axis_dir, const float rgb[3], int emissive);
void bb3d_quad(bb3d_mesh *m, m4 xf, v3 a, v3 b, v3 c, v3 d, const float rgb[3], int emissive); /* two-sided */
/* rounded box (Minkowski sum of a box and a sphere of radius r, k segments per 90 degree edge arc) */
void bb3d_rbox(bb3d_mesh *m, m4 xf, v3 center, v3 size, float r, int k, const float rgb[3]);
/* ellipsoid */
void bb3d_ellipsoid(bb3d_mesh *m, m4 xf, v3 c, v3 radii, int rings, int segs, const float rgb[3]);
/* capsule between two points (cylinder + hemispherical ends), tapered from r0 to r1 */
void bb3d_capsule(bb3d_mesh *m, m4 xf, v3 a, v3 b, float r0, float r1, int segs, const float rgb[3]);
/* lathe: profile (radius, z) pairs revolved around +Z; closes at r = 0 */
void bb3d_lathe(bb3d_mesh *m, m4 xf, const float *rz, int n, int segs, const float rgb[3], int emissive);
/* loft of axis-aligned ellipses: rings[i] = {z, rx, ry, cy} (cy = y offset of the ring centre); closed ends */
void bb3d_loft(bb3d_mesh *m, m4 xf, const float (*rings)[4], int n, int segs, const float rgb[3]);
/* grid-tessellated quad a->b->c->d split nu x nv (for per-vertex lighting of large surfaces) */
void bb3d_grid_quad(bb3d_mesh *m, m4 xf, v3 a, v3 b, v3 c, v3 d, int nu, int nv, const float rgb[3], int emissive);
#endif
