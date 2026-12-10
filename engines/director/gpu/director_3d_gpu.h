/* Blueberry Director 3D — optional GPU renderer backend boundary (Phase 01R-B renderer refinement).
 * A GPU backend is a separate, optional library (bb3d_gpu_r3d.dll / libbb3d_gpu_r3d.so) that the host loads only when the
 * 3D Director opens with "GPU" selected, and unloads when it closes. It exports one symbol, bb3d_gpu_get_backend.
 * The canonical scene (bb3d_scene) and the CPU world (bb3d_world: cached geometry, instances, material bindings) stay
 * the source of truth; the backend only mirrors them into GPU resources and returns an RGBA frame the host blits like
 * the CPU renderer's frame. Picking/ids stay with the CPU renderer (on demand); overlays are drawn by the shared core
 * overlay pass on top of the GPU frame. Any failure -> the host keeps using the CPU renderer. */
#ifndef DIRECTOR_3D_GPU_H
#define DIRECTOR_3D_GPU_H
#include "../src/core/bb3d_scene.h"
#include "../src/core/bb3d_render.h"

#define BB3D_GPU_API_VERSION 2   /* 2: two persistent targets (viewport + 9:16 preview), recreation counters */

typedef struct {
    char vendor[64], renderer[128], version[96];
    int gl_major, gl_minor, cube_map_array, software;   /* software = 1 for llvmpipe / GDI Generic / WARP-like paths */
} bb3d_gpu_caps;

typedef struct {
    double sync_ms, render_ms, readback_ms, overlay_ms, total_ms;
    int draws, tris, meshes_live, materials_live, textures_live, target_w, target_h, target_recreated;
    size_t vram_est_bytes;            /* estimate from uploaded vertex/texture sizes (not a driver query) */
    /* v2: target_slot 0 = interactive viewport, 1 = shot preview; cumulative counters since create() */
    int target_slot, target_recreations[2], internal_resizes, internal_w, internal_h;
} bb3d_gpu_stats;

typedef struct bb3d_gpu bb3d_gpu;

typedef struct bb3d_gpu_backend {
    uint32_t api_version;
    const char *name;                 /* "r3d-0.11.0+raylib-c1ab645" */
    /* safe capability probe: creates and destroys a throw-away context with the platform API (WGL on Windows) before
     * the graphics library is initialised, so an unsupported driver can never crash the host. 0 = usable. */
    int (*precheck)(bb3d_gpu_caps *caps, char *err, size_t errcap);
    bb3d_gpu *(*create)(int w, int h, char *err, size_t errcap);     /* hidden context + persistent render target */
    /* overview / viewport render: same bb3d_render_opts as the CPU renderer. presentation = 1 adds the diorama's
     * presentation daylight + ambient (overview only); 0 = only the scene's own enabled lights (camera previews). */
    int (*render)(bb3d_gpu *g, bb3d_world *w, const bb3d_scene *s, const bb3d_render_opts *o, int presentation, bb3d_frame *out, bb3d_gpu_stats *st);
    int (*render_shot)(bb3d_gpu *g, bb3d_world *w, const bb3d_scene *s, int shot, float t, int long_px, unsigned extra_flags, bb3d_frame *out, bb3d_gpu_stats *st);
    void (*trim)(bb3d_gpu *g);                                        /* drop cached meshes/textures (scene switch) */
    int (*live_objects)(const bb3d_gpu *g);                           /* meshes + materials + textures + targets alive */
    void (*destroy)(bb3d_gpu *g);                                     /* releases every GPU object and the context */
} bb3d_gpu_backend;

typedef const bb3d_gpu_backend *(*bb3d_gpu_get_backend_fn)(void);
#define BB3D_GPU_GET_BACKEND_SYMBOL "bb3d_gpu_get_backend"
#endif
