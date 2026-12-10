/* Director material system (Phase 01R-B renderer refinement).
 * A declarative material pack (pack.json + materials.json + bindings.json + small textures) is loaded on demand and is
 * entirely optional: with no pack every renderer behaves exactly as before (flat per-triangle colours).
 *
 * Texture modes:
 *   detail : sRGB texture whose linear mean is 0.80; albedo = observed scene colour x (texel / 0.80). The location's
 *            measured colour stays the truth, the texture adds grain / weave / tile joints.
 *   none   : scalar material (roughness, metallic, opacity, emission) - GPU backends use it, the CPU renderer shows the
 *            flat colour.
 * Binding: a mesh triangle gets a material from the pack's bindings (room floor/wall by the location's material words,
 * objects by asset kind: the asset's primary colour, listed accent colours, an optional catch-all).
 * UVs: meshes without UVs get deterministic box-projected UVs in object space (scaled by the instance scale, divided by
 * the material's physical tile size), so the texture keeps its real-world scale and does not swim when an object moves. */
#ifndef BB3D_MATERIAL_H
#define BB3D_MATERIAL_H
#include "bb3d_mesh.h"
#include <stdint.h>
#include <stddef.h>

#define BB3D_MAX_MATERIALS 256   /* PH05: lab cap 64 lifted (catalogue is indexed; packs are scene-scoped) */
#define BB3D_MAX_BINDINGS 384
#define BB3D_TEX_MAX_PX 2048     /* PH05: decoder bound (safety), not a catalogue limit; lab used 1024 */
#define BB3D_MAX_MODELS 1024
#define BB3D_MAX_PACKS 32

typedef struct { uint8_t *mul; int w, h; } bb3d_tex;         /* RGB multipliers, 128 = x1.0 (range 0..2) */
typedef struct {
    char id[48]; int version;
    int tex;                       /* index into lib->tex, -1 none */
    float tile[2];                 /* metres per texture repeat */
    float roughness, metallic, opacity, emissive;
    char tex_path[600], orm_path[600], nrm_path[600]; float normal_scale;   /* full paths (pack dir joined); "" = none */
    int albedo;                    /* texture_mode "albedo": texture is the colour (curated assets), triangles carry linear 0.80 grey */
} bb3d_material;
typedef struct { char kw[6][24]; int nkw; int mat; } bb3d_room_rule;
typedef struct { char asset[48]; int primary, other; int nacc; uint32_t acc_rgb[8]; int acc_mat[8]; } bb3d_binding;
typedef struct { char asset[48]; char file[600]; char id[64]; } bb3d_model_override;   /* curated GLB replacing a procedural asset kind */

typedef struct bb3d_matlib {
    char dir[512], id[64], version[32];
    bb3d_material m[BB3D_MAX_MATERIALS]; int n;
    bb3d_tex tex[BB3D_MAX_MATERIALS]; int ntex;
    bb3d_room_rule floor[8], wall[8]; int nfloor, nwall, floor_default, wall_default;
    bb3d_binding b[BB3D_MAX_BINDINGS]; int nb;
    bb3d_model_override models[BB3D_MAX_MODELS]; int nmodels;
    char packs[BB3D_MAX_PACKS][96]; int npacks;     /* "id@version" of every pack merged into this library */
    int missing_textures, hash_mismatches; size_t texture_bytes;
    /* asset catalog (packs of kind "assets", from their provenance list): versioned models scenes may reference as
     * "pack:<id>@<version>"; only hash-verified files are listed */
    struct { char id[48], version[16], pack[96], file[600]; } catalog[BB3D_MAX_MODELS]; int ncatalog;
} bb3d_matlib;

/* Load a material pack directory. Integrity: every file listed in pack.json is SHA-256 checked; a missing or
 * mismatching texture only disables that texture (the material falls back to its flat colour) and is counted.
 * Returns NULL (err filled) only when the pack descriptor itself is unusable. */
bb3d_matlib *bb3d_matlib_load(const char *pack_dir, char *err, size_t errcap);
/* merge another pack (e.g. a curated asset pack) into the library; later packs add materials, bindings, model overrides */
int bb3d_matlib_add_pack(bb3d_matlib *lib, const char *pack_dir, char *err, size_t errcap);
const char *bb3d_matlib_model_for(const bb3d_matlib *lib, const char *asset);   /* full GLB path or NULL */
/* resolve "pack:<model>@<x.y.z>" against the installed packs: exact version only; NULL (+reason) when not installed */
const char *bb3d_matlib_resolve_ref(const bb3d_matlib *lib, const char *ref, char *why, size_t whycap);
void bb3d_matlib_free(bb3d_matlib *lib);
/* load the packs listed in an INSTALLED file (paths relative to root); NULL = none usable; msg = last problem */
bb3d_matlib *bb3d_matlib_load_installed(const char *installed_file, const char *root, char *msg, size_t msgcap);
int bb3d_matlib_find(const bb3d_matlib *lib, const char *id);          /* material index + 1, 0 = not found */
const bb3d_material *bb3d_matlib_get(const bb3d_matlib *lib, int idx1);
/* fill m->tmat (allocates) for an object mesh built with primary colour `primary` (sRGB 0..1, may be NULL) */
void bb3d_matlib_bind_asset(const bb3d_matlib *lib, const char *asset, const float primary[3], bb3d_mesh *m);
/* room surfaces: triangles whose colour is the room colour get the floor / wall material chosen from the words */
void bb3d_matlib_bind_room(const bb3d_matlib *lib, const char *floor_words, const char *wall_words, const float floor_col[3],
                           const float wall_col[3], bb3d_mesh *floor, bb3d_mesh *walls);
/* box-projected UVs of triangle t (object space, per-axis instance scale applied), 6 floats out */
void bb3d_tri_box_uv(const bb3d_mesh *m, int t, v3 scale, const float tile[2], float uv[6]);
/* bilinear, wrapped sample of a detail texture: out = multipliers (1.0 = unchanged) */
void bb3d_tex_sample(const bb3d_tex *t, float u, float v, float out[3]);
#endif
