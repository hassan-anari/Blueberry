/* director_3d shared library: exports bb3d_get_api (stable v2 table) and the optional, additive bb3d_get_api_ext. */
#include "../../include/director_3d_api.h"
#include "../core/bb3d_glb.h"
#include "../core/bb3d_sys.h"
#include "../core/bb3d_material.h"
#include <stdio.h>
#include <stdlib.h>

static bb3d_scene *scene_new(void) { bb3d_scene *s = (bb3d_scene *)malloc(sizeof *s); if (s) bb3d_scene_init(s); return s; }
static void scene_free(bb3d_scene *s) { free(s); }

#ifndef BB3D_BUILD_INFO
#define BB3D_BUILD_INFO "director_3d dev build"
#endif

static const bb3d_api API = {
    BB3D_API_VERSION, BB3D_BUILD_INFO,
    scene_new, scene_free, bb3d_scene_load, bb3d_scene_save, bb3d_scene_validate, bb3d_scene_hash, bb3d_apply_framing, bb3d_shot_camera,
    bb3d_focal_equiv_mm, bb3d_fov_from_focal_equiv,
    bb3d_world_create, bb3d_world_destroy, bb3d_world_set_base_dir, bb3d_world_sync, bb3d_world_entity_bounds, bb3d_render,
    bb3d_frame_alloc, bb3d_frame_free, bb3d_view_orbit, bb3d_view_top, bb3d_view_iso, bb3d_view_shot, bb3d_unproject_ray,
    bb3d_render_shot, bb3d_shot_facts_get,
    bb3d_storyboard_export, bb3d_glb_export, bb3d_png_write,
    bb3d_script_load, bb3d_script_check, bb3d_constraint_load, bb3d_apply_constraint,
    bb3d_asset_count, bb3d_asset_at,
    bb3d_location_import, bb3d_scene_save_layers, bb3d_sha256_file, bb3d_prov_name
};

BB3D_EXPORT const bb3d_api *bb3d_get_api(void) { return &API; }

static void mat_summary(const bb3d_matlib *l, char *out, size_t cap) {
    if (!l) { snprintf(out, cap, "materials: off"); return; }
    snprintf(out, cap, "packs %d: %s%s%s | %d materials, %d textures (%.1f MB decoded), %d models, %d missing, %d integrity failures",
             l->npacks, l->packs[0], l->npacks > 1 ? ", " : "", l->npacks > 1 ? l->packs[1] : "", l->n, l->ntex, l->texture_bytes / 1048576.0, l->nmodels, l->missing_textures, l->hash_mismatches);
}
static const bb3d_api_ext API_EXT = {
    BB3D_API_EXT_VERSION, bb3d_matlib_load, bb3d_matlib_add_pack, bb3d_matlib_free, bb3d_world_set_materials, bb3d_render_overlays, mat_summary
};
BB3D_EXPORT const bb3d_api_ext *bb3d_get_api_ext(void) { return &API_EXT; }
