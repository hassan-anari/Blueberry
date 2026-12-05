/* Triangle mesh with per-triangle colour (flat-shaded low-poly) and builders for procedural assets. */
#ifndef BB3D_MESH_H
#define BB3D_MESH_H
#include "bb3d_math.h"
#include <stdint.h>
#include <stddef.h>

typedef struct {
    v3 *v; int nv, cap_v;
    uint32_t *idx; int nt, cap_t;       /* 3 indices per triangle */
    uint8_t *col;                       /* 3 bytes (sRGB) per triangle */
    uint8_t *emis;                      /* 1 byte per triangle: 1 = emissive (light surfaces) */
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

/* builders (all in local space, transformed by xf, colour rgb in 0..1 sRGB) */
void bb3d_box(bb3d_mesh *m, m4 xf, v3 center, v3 size, const float rgb[3]);
void bb3d_cyl(bb3d_mesh *m, m4 xf, v3 base, float r0, float r1, float h, int segs, const float rgb[3]); /* along +Z */
void bb3d_cyl_between(bb3d_mesh *m, m4 xf, v3 a, v3 b, float r, int segs, const float rgb[3]);
void bb3d_sphere(bb3d_mesh *m, m4 xf, v3 c, float r, int rings, int segs, const float rgb[3]);
void bb3d_torus(bb3d_mesh *m, m4 xf, v3 c, float R, float r, int segs, int sides, v3 axis_dir, const float rgb[3], int emissive);
void bb3d_quad(bb3d_mesh *m, m4 xf, v3 a, v3 b, v3 c, v3 d, const float rgb[3], int emissive); /* two-sided */
#endif
