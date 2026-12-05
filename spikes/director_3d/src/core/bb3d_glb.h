/* glTF 2.0 binary (GLB) export of a built scene and bounded import of external GLB meshes (via cgltf). */
#ifndef BB3D_GLB_H
#define BB3D_GLB_H
#include "bb3d_mesh.h"
#include "bb3d_scene.h"
struct bb3d_world;

/* Export: nodes per entity (shared meshes), cameras (KHR-standard perspective cameras), lights
 * (KHR_lights_punctual, illustrative intensities), Z-up scene under a Y-up root as glTF requires. */
int bb3d_glb_export(const char *path, const bb3d_scene *s, struct bb3d_world *w, int shot);
/* Import every triangle primitive of a GLB into one mesh (Y-up -> Z-up), refusing more than max_tris. */
int bb3d_glb_import(const char *path, bb3d_mesh *out, int max_tris, char *err, int errcap);
/* Inspect a GLB: counts for interoperability reports. */
typedef struct { int nodes, meshes, primitives, triangles, instanced_triangles, cameras, lights, skins, animations, materials; float lo[3], hi[3]; } bb3d_glb_info;
int bb3d_glb_inspect(const char *path, bb3d_glb_info *info, char *err, int errcap);
#endif
