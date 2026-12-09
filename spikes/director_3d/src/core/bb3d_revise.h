/* Simulated AI workflow (deterministic fixtures, NO live AI provider):
 *  1. approved script/shot list (fixture)  2. structured scene proposal (fixture, validated as untrusted input)
 *  3. creator constraint update (fixture)  4. deterministic rule-based revision that changes only what the
 *     constraint touches and keeps every unaffected entity byte-identical, with a change report. */
#ifndef BB3D_REVISE_H
#define BB3D_REVISE_H
#include "bb3d_scene.h"

#define BB3D_MAX_SCRIPT_SHOTS 24
typedef struct {
    char content_id[BB3D_ID_LEN], script_id[BB3D_ID_LEN], status[24];
    bb3d_text title;
    int n_shots; struct { char id[BB3D_ID_LEN]; bb3d_text description; float duration_s; } shots[BB3D_MAX_SCRIPT_SHOTS];
} bb3d_script;
int bb3d_script_load(bb3d_script *sc, const char *path, bb3d_errors *errs);
/* the scene must reference the approved script and implement exactly its shot ids */
int bb3d_script_check(const bb3d_script *sc, const bb3d_scene *s, bb3d_errors *errs);

typedef struct {
    char scene_id[BB3D_ID_LEN]; int base_revision;
    int n_light_types; bb3d_light_type light_types[BB3D_LIGHT_TYPE_COUNT]; int light_counts[BB3D_LIGHT_TYPE_COUNT];
    char camera_body[BB3D_ID_LEN]; float camera_focal_equiv_mm;
    bb3d_text reason;
} bb3d_constraint;
int bb3d_constraint_load(bb3d_constraint *c, const char *path, bb3d_errors *errs);

typedef struct {
    int removed, added, modified, unchanged;
    char log[24][160]; int n_log;
} bb3d_revision_report;
/* out = revision of in under constraint c. Returns 0 on success (and out validates). */
int bb3d_apply_constraint(const bb3d_scene *in, const bb3d_constraint *c, bb3d_scene *out, bb3d_revision_report *rep, bb3d_errors *errs);
/* Entity-level diff between two revisions, by id + content hash. */
void bb3d_scene_diff(const bb3d_scene *a, const bb3d_scene *b, bb3d_revision_report *rep);
#endif
