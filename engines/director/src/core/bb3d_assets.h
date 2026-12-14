/* Procedural low-poly clay asset library (original Blueberry work, MIT-compatible, no external files).
 * Local frame: Z up, origin at floor contact centre, "forward" = +Y. Units: metres. */
#ifndef BB3D_ASSETS_H
#define BB3D_ASSETS_H
#include "bb3d_mesh.h"
#include "bb3d_scene.h"

typedef enum { BB3D_CAT_PEOPLE, BB3D_CAT_DEVICE, BB3D_CAT_SUPPORT, BB3D_CAT_LIGHT, BB3D_CAT_AUDIO, BB3D_CAT_FURNITURE, BB3D_CAT_SET, BB3D_CAT_ENVIRONMENT, BB3D_CAT_PROP } bb3d_category;

typedef struct {
    const char *id;
    bb3d_category category;
    const char *name_en;
    const char *name_fa;
    float nominal_size[3];   /* approx bounding size (m) for docs and sanity checks */
} bb3d_asset_info;

int bb3d_asset_count(void);
const bb3d_asset_info *bb3d_asset_at(int i);
const bb3d_asset_info *bb3d_asset_find(const char *id);
const char *bb3d_category_name(bb3d_category c);

/* Build asset geometry in local space. color may be NULL (asset default). Returns 0 or -1 if unknown. */
int bb3d_asset_build(const char *id, bb3d_mesh *out, const float *color);
/* Posed mannequin; height in metres, phase 0..1 for walking cycle. */
void bb3d_mannequin_build(bb3d_mesh *out, bb3d_pose pose, float height, float phase, const float *clothing);
/* Light fixture head pointing +Y (built at the light position) and its floor stand of given height. */
void bb3d_light_fixture_build(bb3d_mesh *out, const bb3d_light *l, int lit);
void bb3d_stand_build(bb3d_mesh *out, float height);
/* Tripod legs + centre column + pan head, head plate at `height`. */
void bb3d_tripod_build(bb3d_mesh *out, float height);
/* Camera body (phone or camera) pointing +Y at origin. */
void bb3d_camera_body_build(bb3d_mesh *out, const char *body);
#endif
