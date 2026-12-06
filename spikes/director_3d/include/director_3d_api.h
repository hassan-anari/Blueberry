/* Blueberry Director 3D — module boundary.
 * The 3D Director is an optional, on-demand module (director_3d.dll / libdirector_3d.so). The host (Blueberry Core,
 * here the Director Lab) never links it: it loads the library when the user opens the 3D Director, resolves one
 * symbol (bb3d_get_api), and unloads it when the user closes it. All 3D code, procedural assets and renderer live
 * behind this table; the host only shares the plain-data scene model (bb3d_scene.h). */
#ifndef DIRECTOR_3D_API_H
#define DIRECTOR_3D_API_H
#include "../src/core/bb3d_scene.h"
#include "../src/core/bb3d_render.h"
#include "../src/core/bb3d_story.h"
#include "../src/core/bb3d_revise.h"
#include "../src/core/bb3d_assets.h"

#define BB3D_API_VERSION 2   /* 2: location layers, reference photos, quality render flag */

#if defined(_WIN32)
#define BB3D_EXPORT __declspec(dllexport)
#else
#define BB3D_EXPORT __attribute__((visibility("default")))
#endif

typedef struct bb3d_api {
    uint32_t api_version;
    const char *build_info;
    /* scene */
    bb3d_scene *(*scene_new)(void);
    void (*scene_free)(bb3d_scene *s);
    int (*scene_load)(bb3d_scene *s, const char *path, bb3d_errors *errs);
    int (*scene_save)(const bb3d_scene *s, const char *path);
    int (*scene_validate)(const bb3d_scene *s, bb3d_errors *errs);
    uint64_t (*scene_hash)(const bb3d_scene *s);
    int (*apply_framing)(bb3d_scene *s, int shot, bb3d_framing f);
    void (*shot_camera)(const bb3d_scene *s, const bb3d_shot *sh, float t, bb3d_cam_state *out);
    float (*focal_equiv_mm)(const bb3d_camera *c);
    float (*fov_from_focal_equiv)(float mm, int aw, int ah);
    /* world + rendering */
    bb3d_world *(*world_create)(void);
    void (*world_destroy)(bb3d_world *w);
    void (*world_set_base_dir)(bb3d_world *w, const char *dir);
    int (*world_sync)(bb3d_world *w, const bb3d_scene *s, int shot, float t, bb3d_world_stats *st);
    int (*entity_bounds)(const bb3d_world *w, uint32_t e, v3 *lo, v3 *hi);
    void (*render)(bb3d_world *w, const bb3d_scene *s, const bb3d_render_opts *o, bb3d_frame *f);
    int (*frame_alloc)(bb3d_frame *f, int w, int h);
    void (*frame_free)(bb3d_frame *f);
    void (*view_orbit)(bb3d_view *v, v3 target, float yaw, float pitch, float dist, float fov, float aspect);
    void (*view_top)(bb3d_view *v, v3 c, float extent, float aspect);
    void (*view_iso)(bb3d_view *v, v3 c, float extent, float aspect);
    void (*view_shot)(bb3d_view *v, const bb3d_cam_state *c);
    void (*unproject_ray)(const bb3d_view *v, int w, int h, float sx, float sy, v3 *o, v3 *d);
    int (*render_shot)(bb3d_world *w, const bb3d_scene *s, int shot, float t, int long_px, unsigned extra, bb3d_frame *out);
    void (*shot_facts)(bb3d_world *w, const bb3d_scene *s, int shot, float t, bb3d_shot_facts *f);
    /* export */
    int (*storyboard_export)(bb3d_world *w, const bb3d_scene *s, const char *dir, bb3d_story_result *r);
    int (*glb_export)(const char *path, const bb3d_scene *s, bb3d_world *w, int shot);
    int (*png_write)(const char *path, const bb3d_frame *f);
    /* simulated AI workflow */
    int (*script_load)(bb3d_script *sc, const char *path, bb3d_errors *e);
    int (*script_check)(const bb3d_script *sc, const bb3d_scene *s, bb3d_errors *e);
    int (*constraint_load)(bb3d_constraint *c, const char *path, bb3d_errors *e);
    int (*apply_constraint)(const bb3d_scene *in, const bb3d_constraint *c, bb3d_scene *out, bb3d_revision_report *rep, bb3d_errors *e);
    /* assets */
    int (*asset_count)(void);
    const bb3d_asset_info *(*asset_at)(int i);
    /* v2: photo-derived location layers */
    int (*location_import)(bb3d_scene *s, const char *location_path, bb3d_errors *e);
    int (*scene_save_layers)(bb3d_scene *s, const char *plan_path);
    int (*sha256_file)(const char *path, char hex_out[65]);
    const char *(*prov_name)(bb3d_prov p);
} bb3d_api;

typedef const bb3d_api *(*bb3d_get_api_fn)(void);
#define BB3D_GET_API_SYMBOL "bb3d_get_api"

/* Optional extension table (renderer refinement). Additive: the v2 table above is unchanged; a host resolves this second
 * symbol only if present, so older modules keep working and the Unified Foundation boundary check stays valid. */
#define BB3D_API_EXT_VERSION 1
struct bb3d_matlib;
typedef struct bb3d_api_ext {
    uint32_t ext_version;
    struct bb3d_matlib *(*materials_load)(const char *pack_dir, char *err, size_t errcap);    /* NULL = unusable pack */
    int (*materials_add_pack)(struct bb3d_matlib *lib, const char *pack_dir, char *err, size_t errcap);
    void (*materials_free)(struct bb3d_matlib *lib);
    void (*world_set_materials)(bb3d_world *w, const struct bb3d_matlib *lib);              /* NULL = flat colours */
    void (*render_overlays)(bb3d_world *w, const bb3d_scene *s, const bb3d_render_opts *o, bb3d_frame *f);
    void (*materials_summary)(const struct bb3d_matlib *lib, char *out, size_t cap);
} bb3d_api_ext;
typedef const bb3d_api_ext *(*bb3d_get_api_ext_fn)(void);
#define BB3D_GET_API_EXT_SYMBOL "bb3d_get_api_ext"
#endif
