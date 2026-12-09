/* Director 3D CPU renderer: one rasteriser shared by the interactive viewport, the 9:16 shot preview
 * and the exported storyboard frames, so what the user sees is what is exported (same code, same data).
 * Smooth-shaded (crease-angle normals, Gouraud) low-poly clay, z-buffer, AO approximation, soft PCF shadow, illustrative multi-light shading, one shadow map for the key light,
 * picking id buffer, 3D overlay lines (grid, axes, frusta, paths, light directions). No GPU required. */
#ifndef BB3D_RENDER_H
#define BB3D_RENDER_H
#include "bb3d_scene.h"
#include "bb3d_mesh.h"

typedef struct { int w, h; uint8_t *rgba; float *depth; uint32_t *ids; } bb3d_frame;
int bb3d_frame_alloc(bb3d_frame *f, int w, int h);
void bb3d_frame_free(bb3d_frame *f);

/* entity ids written to the id buffer: (kind << 16) | index, 0 = nothing */
enum { BB3D_KIND_NONE = 0, BB3D_KIND_OBJECT = 1, BB3D_KIND_ACTOR = 2, BB3D_KIND_LIGHT = 3, BB3D_KIND_CAMERA = 4, BB3D_KIND_ROOM = 5 };
#define BB3D_ENTITY(kind, index) (((uint32_t)(kind) << 16) | (uint32_t)(index))
#define BB3D_ENTITY_KIND(e) ((int)((e) >> 16))
#define BB3D_ENTITY_INDEX(e) ((int)((e) & 0xFFFF))

typedef struct { m4 view, proj; v3 eye; int ortho; } bb3d_view;
void bb3d_view_orbit(bb3d_view *v, v3 target, float yaw_deg, float pitch_deg, float dist, float fov_v, float aspect);
void bb3d_view_top(bb3d_view *v, v3 center, float extent, float aspect);
void bb3d_view_iso(bb3d_view *v, v3 center, float extent, float aspect);
void bb3d_view_shot(bb3d_view *v, const bb3d_cam_state *c);

enum {
    BB3D_DRAW_GRID = 1 << 0, BB3D_DRAW_AXES = 1 << 1, BB3D_DRAW_FRUSTA = 1 << 2, BB3D_DRAW_CAM_PATHS = 1 << 3,
    BB3D_DRAW_ACTOR_PATHS = 1 << 4, BB3D_DRAW_LIGHT_DIRS = 1 << 5, BB3D_DRAW_FIXTURES = 1 << 6, BB3D_DRAW_CAMERAS = 1 << 7,
    BB3D_DRAW_SHADOWS = 1 << 8, BB3D_DRAW_SELECTION = 1 << 9, BB3D_DRAW_SAFE_GUIDES = 1 << 10,
    BB3D_DRAW_QUALITY = 1 << 11,  /* quality preview: 2x2 supersampling, wider PCF, 1024 shadow map (exports, storyboards, on-demand) */
    BB3D_DRAW_OVERVIEW = BB3D_DRAW_GRID | BB3D_DRAW_AXES | BB3D_DRAW_FRUSTA | BB3D_DRAW_CAM_PATHS | BB3D_DRAW_ACTOR_PATHS |
                         BB3D_DRAW_LIGHT_DIRS | BB3D_DRAW_FIXTURES | BB3D_DRAW_CAMERAS | BB3D_DRAW_SHADOWS | BB3D_DRAW_SELECTION,
    BB3D_DRAW_SHOT = BB3D_DRAW_FIXTURES | BB3D_DRAW_SHADOWS  /* cameras are per-shot setups: other setups' bodies are not in frame */
};

typedef struct {
    bb3d_view view;
    unsigned flags;
    int shot;               /* active shot (lights on/off, frustum highlight), -1 = all enabled lights */
    float time_s;           /* time within the active shot (camera moves, blocking) */
    uint32_t selected;      /* entity id to outline */
    int exclude_camera;     /* camera index whose body is hidden (the one we look through), -1 none */
} bb3d_render_opts;

typedef struct {
    int meshes_generated, meshes_reused, meshes_evicted, instances, triangles;
    size_t cache_bytes;
} bb3d_world_stats;

typedef struct bb3d_world bb3d_world;
bb3d_world *bb3d_world_create(void);
void bb3d_world_destroy(bb3d_world *w);
void bb3d_world_set_base_dir(bb3d_world *w, const char *dir);    /* for "import:" assets */
/* optional material pack (borrowed; NULL = flat colours, the pre-refinement look). Changing it drops cached geometry. */
struct bb3d_matlib;
void bb3d_world_set_materials(bb3d_world *w, const struct bb3d_matlib *lib);
const struct bb3d_matlib *bb3d_world_materials(const bb3d_world *w);
/* Build/refresh instances for the scene at time t. Geometry is cached by content key; moving or rotating
 * an entity re-uses its mesh, only new/changed geometry is generated. Unused cache entries are freed. */
int bb3d_world_sync(bb3d_world *w, const bb3d_scene *s, int shot, float t, bb3d_world_stats *stats);
void bb3d_world_release(bb3d_world *w);
/* cooperative cancellation for long exports: cancel now (n = 0) or after n more frames (tests); -1 clears */
void bb3d_world_set_cancel_after(bb3d_world *w, int n);
int bb3d_world_tick_cancel(bb3d_world *w);     /* returns 1 when the export must stop */
/* PH05: cooperative cancellation inside bb3d_render (checked between strips and every 8 instances) */
void bb3d_world_set_cancel_flags(bb3d_world *w, volatile int *a, volatile int *b);
int bb3d_world_render_cancelled(const bb3d_world *w);
/* PH05-M02 F7: absolute deadline (bb3d_now_ms() clock) polled at the same points as the cancel flags; 0 clears. A render
 * stopped by it reports cancelled AND timed_out (partial frame, caller discards it). */
void bb3d_world_set_deadline(bb3d_world *w, double deadline_ms);
int bb3d_world_render_timed_out(const bb3d_world *w);
#define BB3D_CANCELLED (-2)                         /* free all cached geometry */
void bb3d_render(bb3d_world *w, const bb3d_scene *s, const bb3d_render_opts *o, bb3d_frame *f);
void bb3d_render_overlays(bb3d_world *w, const bb3d_scene *s, const bb3d_render_opts *o, bb3d_frame *f);  /* overlays only (used by GPU backends) */
/* world-space bounds of one entity (for selection boxes and framing) */
int bb3d_world_entity_bounds(const bb3d_world *w, uint32_t entity, v3 *lo, v3 *hi);
/* read-only iteration over built instances (GLB export, engine adapters) */
int bb3d_world_instance_count(const bb3d_world *w);
int bb3d_world_instance(const bb3d_world *w, int i, const bb3d_mesh **mesh, int *mesh_id, m4 *xf, uint32_t *entity);
/* cut-away visibility shared by all renderer backends: 1 when a wall-mounted object sits on a wall the view is outside of */
int bb3d_entity_wall_hidden(const bb3d_scene *s, const bb3d_view *v, uint32_t entity);
/* projection helpers */
int bb3d_project(const bb3d_view *v, int w, int h, v3 p, float *sx, float *sy);
void bb3d_unproject_ray(const bb3d_view *v, int w, int h, float sx, float sy, v3 *origin, v3 *dir);
/* screen-space bounding box of an entity in a view (for framing checks), -1 if not visible */
int bb3d_entity_screen_box(const bb3d_world *w, const bb3d_view *v, int fw, int fh, uint32_t entity, float box[4]);

/* 2D helpers for annotations on exported frames */
void bb3d_draw_text(bb3d_frame *f, int x, int y, const char *ascii, const uint8_t rgba[4], int scale);
void bb3d_fill_rect(bb3d_frame *f, int x, int y, int w, int h, const uint8_t rgba[4]);
void bb3d_draw_line2d(bb3d_frame *f, float x0, float y0, float x1, float y1, const uint8_t rgba[4]);
void bb3d_blit(bb3d_frame *dst, const bb3d_frame *src, int x, int y);
#endif
