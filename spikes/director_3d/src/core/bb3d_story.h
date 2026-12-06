/* Storyboard and camera-view export. Every image is rendered by bb3d_render from the same scene data
 * and the same shot camera evaluation the interactive preview uses. */
#ifndef BB3D_STORY_H
#define BB3D_STORY_H
#include "bb3d_render.h"

int bb3d_png_write(const char *path, const bb3d_frame *f);
uint64_t bb3d_frame_hash(const bb3d_frame *f);       /* FNV-1a of RGBA pixels: determinism checks */

/* Render one shot at time t through its camera into a frame of the shot's aspect (long edge = long_px). */
int bb3d_render_shot(bb3d_world *w, const bb3d_scene *s, int shot, float t, int long_px, unsigned extra_flags, bb3d_frame *out);
/* Overview render helper (top / iso / orbit) */
int bb3d_render_plan(bb3d_world *w, const bb3d_scene *s, int shot, int px, bb3d_frame *out);

typedef struct { int frames_written; uint64_t sheet_hash; char sheet_path[600]; char manifest_path[600]; } bb3d_story_result;
/* Writes <dir>/<scene>_r<rev>_<shot>_{start,end}.png, <dir>/<scene>_r<rev>_storyboard.png and _storyboard.json */
int bb3d_storyboard_export(bb3d_world *w, const bb3d_scene *s, const char *dir, bb3d_story_result *res);
/* Storyboard frames use the quality preview (BB3D_DRAW_QUALITY) unless turned off (tests / fast exports). */
void bb3d_storyboard_set_quality(int on);
int bb3d_storyboard_quality(void);
/* Shot facts for labels and UI (distance to subject, camera height, focal equivalent, framing check) */
typedef struct { float distance_m, height_m, focal_equiv_mm, subject_fill; int subject_visible; } bb3d_shot_facts;
void bb3d_shot_facts_get(bb3d_world *w, const bb3d_scene *s, int shot, float t, bb3d_shot_facts *f);
#endif
