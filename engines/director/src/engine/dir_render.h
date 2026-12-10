/* Canonical scene -> PR #6 CPU renderer bridge and the interactive session used by the native harness (PH05 M3).
 * The session is engine-internal (static library API for the interaction harness and a future Director Studio host
 * binding). It is NOT part of the frozen director@1 ABI; see INTERFACE_REQUIREMENTS.md for the proposed amendment.
 * Rendering is strictly on demand: no thread, timer or idle loop exists anywhere in the engine. */
#ifndef DIR_RENDER_H
#define DIR_RENDER_H
#include "dir_catalog.h"
#include "../core/bb3d_render.h"

/* Default lighting rig: director.v1 (1.0.0) carries no lights, so every scene is lit by this deterministic rig derived
 * from the room (key softbox front-left, fill panel front-right, back light, low ambient). Session edits to it are
 * in-memory only (not serialisable until the contract carries lights). */
#define DIR_RIG_LIGHTS 3

typedef struct {
    bb3d_scene *bs;            /* derived renderer scene (heap: large fixed arrays) */
    bb3d_world *world;
    struct bb3d_matlib *lib;   /* scene-scoped material/asset packs, NULL = flat colours */
    char lib_msg[256];
} dir_render_ctx;

/* Builds the renderer scene from a VALID canonical scene and its catalogue resolution. 0 = ok. */
int dir_render_build(dir_render_ctx *rc, const dir_scene *s, const dir_resolution *r);
void dir_render_free(dir_render_ctx *rc);
/* Renders shot `shot_index` (canonical index) at exactly w x h through its camera (vertical fov = fov_deg,
 * aspect = w/h). quality = 2x2 supersampled export path. Cancel flags may be NULL. 0 ok, 1 cancelled, <0 error. */
int dir_render_shot(dir_render_ctx *rc, const dir_scene *s, int shot_index, int w, int h, int quality,
                    volatile int *cancel_a, volatile int *cancel_b, bb3d_frame *out);
/* PH05-M02 F7: as dir_render_shot, plus an absolute deadline on the bb3d_now_ms() clock (0 = none) polled inside the
 * rasteriser with the cancel flags. Returns 2 when the deadline stopped the render (partial frame: discard it). */
int dir_render_shot_deadline(dir_render_ctx *rc, const dir_scene *s, int shot_index, int w, int h, int quality,
                             volatile int *cancel_a, volatile int *cancel_b, double deadline_abs_ms, bb3d_frame *out);
/* Encodes RGBA to PNG in memory (stb_image_write, pinned). Caller frees *png. 0 = ok. */
int dir_png_encode(const bb3d_frame *f, unsigned char **png, size_t *len);

/* ------------------------------------------------------------------ interactive session (harness / future host) */
typedef struct dir_session dir_session;
typedef enum { DIR_BACKEND_CPU = 0, DIR_BACKEND_GPU = 1 } dir_backend;

dir_session *dir_session_open(const dir_catalog *cat, const char *scene_json, size_t len, dir_issues *issues);
/* PH05-M-ADOPT01: product-host session. Pins resolved through the generation's asset services (dir_assets.h); the
 * session owns its leases until close. OD-9: *status = BBF_E_NOT_FOUND / BBF_E_VERIFY for an unusable pin, or the
 * service status; BBF_E_FORMAT for an invalid scene (issues filled). Call on a host job / worker thread. */
struct dir_asset_src;
dir_session *dir_session_open_src(const struct dir_asset_src *src, const char *scene_json, size_t len, dir_issues *issues,
                                  int *status, char *msg, size_t mc);
int dir_session_lease_count(const dir_session *ss);
int dir_session_read_status(const dir_session *ss);   /* BBF_E_VERIFY once a verified read failed (frame must be dropped) */
void dir_session_close(dir_session *ss);
const dir_scene *dir_session_scene(const dir_session *ss);
const dir_resolution *dir_session_resolution(const dir_session *ss);
/* orbit viewport camera (overview); renders only when called */
void dir_session_set_orbit(dir_session *ss, float yaw_deg, float pitch_deg, float dist_m);
int dir_session_render_viewport(dir_session *ss, int w, int h, bb3d_frame *out, double *ms);
/* shot preview at w x h (vertical preview = e.g. 1080x1920) */
int dir_session_render_preview(dir_session *ss, const char *shot_id, int w, int h, int quality, bb3d_frame *out, double *ms);
/* picking on the last viewport frame: canonical object index, or -1 (nothing / room / light) */
int dir_session_pick(dir_session *ss, int x, int y);
int dir_session_object_screen_center(dir_session *ss, int obj, int w, int h, int *x, int *y);   /* in the current orbit view */
/* edits (validated: ranges as the contract; return -1 and change nothing when out of range) */
int dir_session_move_object(dir_session *ss, int obj, const double pos[3], const double rot[3]);
int dir_session_set_shot_camera(dir_session *ss, const char *shot_id, const double pos[3], const double target[3], double fov_deg);
int dir_session_light_get(const dir_session *ss, int i, float pos[3], float *intensity, float *color_temp_k, int *enabled);
int dir_session_light_set(dir_session *ss, int i, const float pos[3], float intensity, float color_temp_k, int enabled);
/* new canonical revision: revision+1, parent = previous revision, provenance "user"; returns owned JSON */
char *dir_session_commit(dir_session *ss);
/* counters for idle / lifecycle checks */
typedef struct { int renders, syncs, rebuilds; double last_ms; size_t frame_bytes; } dir_session_stats;
void dir_session_get_stats(const dir_session *ss, dir_session_stats *st);
/* renderer-internal access for the GPU backend harness */
dir_render_ctx *dir_session_render_ctx(dir_session *ss);
void dir_session_orbit_view(dir_session *ss, int w, int h, bb3d_render_opts *o);
#endif
