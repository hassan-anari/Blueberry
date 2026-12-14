/* Blueberry Director 3D — scene specification model (schema "blueberry.director3d.scene", version 1).
 * Canonical, provider-independent, engine-independent. See SCENE_SPECIFICATION.md.
 * Plain C data: this header is shared by the core module, the director_3d module boundary and the host. */
#ifndef BB3D_SCENE_H
#define BB3D_SCENE_H
#include <stdint.h>
#include <stddef.h>

#define BB3D_SCHEMA_NAME "blueberry.director3d.scene"
#define BB3D_SCHEMA_VERSION 1

/* resource limits for untrusted specs (validated, never trusted from input) */
#define BB3D_MAX_OBJECTS 528      /* PH05: director.v1 Scene.objects maxItems 500 (+ location headroom); lab 128 */
#define BB3D_MAX_ACTORS 8
#define BB3D_MAX_LIGHTS 12
#define BB3D_MAX_CAMERAS 200      /* PH05: one camera per director.v1 shot (maxItems 200); lab 8 */
#define BB3D_MAX_SHOTS 200        /* PH05: director.v1 Scene.shots maxItems 200; lab 24 */
#define BB3D_MAX_PATH 32
#define BB3D_MAX_ASSUMPTIONS 24
#define BB3D_MAX_IMPORTS 8
#define BB3D_MAX_SHOT_LIGHTS BB3D_MAX_LIGHTS
#define BB3D_ID_LEN 48
#define BB3D_TEXT_LEN 640
#define BB3D_POS_LIMIT 100.0f         /* |coordinate| <= 100 m */
#define BB3D_ROOM_LIMIT 60.0f         /* room extent <= 60 m */
#define BB3D_IMPORT_MAX_BYTES (16u << 20)
#define BB3D_IMPORT_MAX_TRIS 200000

typedef struct { char fa[BB3D_TEXT_LEN]; char en[BB3D_TEXT_LEN]; } bb3d_text;

typedef struct { float t; float pos[3]; } bb3d_waypoint;

typedef enum { BB3D_CERT_MEASURED, BB3D_CERT_ESTIMATED, BB3D_CERT_UNKNOWN } bb3d_certainty;

/* Location layer (schema "blueberry.director3d.location" v1, see MULTIMODAL_SCENE_GENERATION_CONTRACT.md):
 * every interpreted value carries where it came from and how sure the interpreter was. */
typedef enum { BB3D_PROV_OBSERVED, BB3D_PROV_INFERRED, BB3D_PROV_USER_PROVIDED, BB3D_PROV_UNKNOWN, BB3D_PROV_COUNT } bb3d_prov;
typedef struct { uint8_t prov; uint8_t set; float conf; } bb3d_pv;     /* set = value present in the layer */
#define BB3D_LOCATION_SCHEMA_NAME "blueberry.director3d.location"
#define BB3D_LOCATION_SCHEMA_VERSION 1
#define BB3D_MAX_PHOTOS 8
#define BB3D_MAX_WALKPATHS 4
#define BB3D_MAX_WALKPTS 16
#define BB3D_MAX_UNCERTAIN 16
#define BB3D_MAX_LOC_LIGHTS 6
#define BB3D_LOCATION_MAX_BYTES (256u << 10)

typedef struct {
    int indoor;                    /* 1 indoor room, 0 outdoor ground plane */
    float width, depth, height;    /* x extent, y extent, wall height (m) */
    bb3d_certainty certainty;
    int wall_north, wall_south, wall_east, wall_west;  /* which walls exist (indoor) */
    float floor_color[3], wall_color[3];
} bb3d_room;

typedef struct {
    char id[BB3D_ID_LEN];
    char asset[BB3D_ID_LEN];       /* library asset id, "import:<id>" or "pack:<model>@<x.y.z>" */
    float pos[3], rot[3], scale[3];/* rot = yaw, pitch, roll (deg) */
    float color[3]; int has_color;
    char label[BB3D_ID_LEN];
    int locked;
    /* location-layer objects only (origin = 1): provenance per field + free text, written back by bb3d_location_to_json */
    int origin;                    /* 0 shot plan, 1 location layer */
    bb3d_pv pv_pos, pv_yaw, pv_scale, pv_color;
    char material[64]; char note[200];
} bb3d_object;

typedef enum { BB3D_POSE_STANDING, BB3D_POSE_SITTING, BB3D_POSE_TALKING, BB3D_POSE_POINTING, BB3D_POSE_WALKING, BB3D_POSE_COUNT } bb3d_pose;

typedef struct {
    char id[BB3D_ID_LEN];
    char asset[BB3D_ID_LEN];       /* "mannequin" */
    float pos[3]; float yaw; float height;
    bb3d_pose pose;
    float color[3];
    int n_path; bb3d_waypoint path[BB3D_MAX_PATH]; /* blocking path, t in seconds from shot start */
} bb3d_actor;

typedef enum { BB3D_LIGHT_SOFTBOX, BB3D_LIGHT_RING, BB3D_LIGHT_SPOT, BB3D_LIGHT_POINT, BB3D_LIGHT_SUN, BB3D_LIGHT_PANEL, BB3D_LIGHT_TYPE_COUNT } bb3d_light_type;
typedef enum { BB3D_ROLE_KEY, BB3D_ROLE_FILL, BB3D_ROLE_BACK, BB3D_ROLE_PRACTICAL, BB3D_ROLE_AMBIENT, BB3D_ROLE_COUNT } bb3d_light_role;

typedef struct {
    char id[BB3D_ID_LEN];
    bb3d_light_type type; bb3d_light_role role;
    float pos[3], target[3];
    float intensity;               /* relative 0..10 (1 = nominal key); illustrative, not photometric */
    float color_temp_k;            /* 1800..12000 */
    float size[2];                 /* emitter size (m) */
    float cone_deg;                /* spot/softbox spread */
    int enabled;
    int show_fixture;              /* draw a stand + fixture model */
    int origin;                    /* 0 shot plan, 1 location layer (light sources observed in the photo) */
    char kind[16];                 /* location light sources: window | pendant | ceiling_spot | lamp | practical */
    bb3d_pv pv_pos, pv_intensity, pv_cct;
} bb3d_light;

typedef enum { BB3D_FRAMING_CUSTOM, BB3D_FRAMING_WIDE, BB3D_FRAMING_MEDIUM, BB3D_FRAMING_CLOSEUP, BB3D_FRAMING_COUNT } bb3d_framing;
typedef enum { BB3D_MOVE_STATIC, BB3D_MOVE_PUSH_IN, BB3D_MOVE_PULL_OUT, BB3D_MOVE_PAN, BB3D_MOVE_ORBIT, BB3D_MOVE_DOLLY, BB3D_MOVE_COUNT } bb3d_move_type;

typedef struct {
    char id[BB3D_ID_LEN];
    char body[BB3D_ID_LEN];        /* device asset drawn in overview: "phone_on_tripod", "camera_on_tripod", "" */
    float pos[3], target[3]; float roll;
    float fov_v_deg;               /* canonical: vertical field of view of the frame, degrees */
    int aspect_w, aspect_h;        /* 9:16 portrait, 16:9 landscape */
    int origin;                    /* 1: estimated viewpoint of the reference photo (location layer) */
    bb3d_pv pv_view;
} bb3d_camera;

typedef struct {
    bb3d_move_type type;
    float amount;                  /* push/pull: fraction of distance (0..0.9); pan/orbit: degrees; dolly: metres */
} bb3d_move;

typedef struct {
    char id[BB3D_ID_LEN];
    bb3d_text name;
    char camera[BB3D_ID_LEN];
    char subject[BB3D_ID_LEN];     /* actor or object id (framing target), may be empty */
    bb3d_framing framing;
    float duration_s;
    int n_lights; char lights[BB3D_MAX_SHOT_LIGHTS][BB3D_ID_LEN]; /* lights on for this shot; 0 = all enabled */
    bb3d_move move;
    bb3d_text note;
} bb3d_shot;

typedef struct { char id[BB3D_ID_LEN]; char field[96]; bb3d_certainty certainty; bb3d_text text; int origin; } bb3d_assumption;
typedef struct { char id[BB3D_ID_LEN]; char file[128]; char sha256[65]; } bb3d_import;

typedef struct { char id[BB3D_ID_LEN]; char file[128]; char sha256[65]; int width_px, height_px; char rights[200]; char view[200]; } bb3d_photo;
typedef struct { char id[BB3D_ID_LEN]; int n; float pts[BB3D_MAX_WALKPTS][2]; bb3d_pv pv; } bb3d_walkpath;
typedef struct { char id[BB3D_ID_LEN]; char area[64]; bb3d_text text; } bb3d_uncertain;
typedef struct {
    int present;
    char id[BB3D_ID_LEN]; int revision; bb3d_text title;
    char file[128], sha256[65];    /* reference written in the shot plan */
    char path[600];                /* resolved path it was loaded from (not serialised) */
    char gen_kind[32], gen_name[96], gen_prompt_ref[96]; char gen_note[300];
    int n_photos; bb3d_photo photos[BB3D_MAX_PHOTOS];
    char scale_method[32]; char scale_reference[300]; bb3d_pv scale_pv;
    bb3d_text summary, materials, lighting;
    bb3d_pv room_w, room_d, room_h, floor_c, wall_c; char floor_material[64], wall_material[64];
    int n_walk; bb3d_walkpath walk[BB3D_MAX_WALKPATHS];
    int n_uncertain; bb3d_uncertain uncertain[BB3D_MAX_UNCERTAIN];
} bb3d_location;

typedef struct bb3d_scene {
    char scene_id[BB3D_ID_LEN], content_id[BB3D_ID_LEN], script_ref[BB3D_ID_LEN];
    int revision, parent_revision;
    bb3d_text title;
    char provenance[BB3D_ID_LEN];  /* "builtin", "simulated-ai-fixture", "user-edit" ... */
    bb3d_room room;
    int n_objects; bb3d_object objects[BB3D_MAX_OBJECTS];
    int n_actors; bb3d_actor actors[BB3D_MAX_ACTORS];
    int n_lights; bb3d_light lights[BB3D_MAX_LIGHTS];
    int n_cameras; bb3d_camera cameras[BB3D_MAX_CAMERAS];
    int n_shots; bb3d_shot shots[BB3D_MAX_SHOTS];
    int n_assumptions; bb3d_assumption assumptions[BB3D_MAX_ASSUMPTIONS];
    int n_imports; bb3d_import imports[BB3D_MAX_IMPORTS];
    bb3d_location loc;             /* location layer the plan references (loc.present = 0: self-contained scene) */
} bb3d_scene;

/* --- errors --- */
#define BB3D_MAX_ERRORS 32
typedef struct { int n; char msg[BB3D_MAX_ERRORS][200]; } bb3d_errors;

const char *bb3d_pose_name(bb3d_pose p);
const char *bb3d_light_type_name(bb3d_light_type t);
const char *bb3d_light_role_name(bb3d_light_role r);
const char *bb3d_framing_name(bb3d_framing f);
const char *bb3d_move_name(bb3d_move_type m);

void bb3d_scene_init(bb3d_scene *s);
/* Parse + validate untrusted JSON. base_dir is used to resolve/verify imports (may be NULL = imports rejected).
 * Returns 0 if valid; otherwise errs lists every problem with its JSON path. */
int bb3d_scene_from_json(bb3d_scene *s, const char *json, size_t len, const char *base_dir, bb3d_errors *errs);
int bb3d_scene_load(bb3d_scene *s, const char *path, bb3d_errors *errs);
/* Location layer. A shot plan references one with "location": {"file", "sha256"}; the layer supplies the room, the
 * observed objects/light sources/photo viewpoint (origin = 1) and its uncertainties. Plans then add actors, cameras,
 * lights and shots. bb3d_location_import loads a bare location layer (e.g. from an external multimodal AI) and adds a
 * deterministic starter shot plan (presenter, phone on tripod, ring light, wide/medium/close-up). */
int bb3d_location_import(bb3d_scene *s, const char *location_path, bb3d_errors *errs);
/* Canonical location-layer JSON reflecting current (possibly edited) location entities. Caller frees. NULL if none. */
char *bb3d_location_to_json(const bb3d_scene *s);
/* Save plan + layer side by side: <dir>/<plan_name> references <dir>/<location_id>_r<rev>.location.json */
int bb3d_scene_save_layers(bb3d_scene *s, const char *plan_path);
/* Add the starter shot plan to a scene that has no cameras yet. */
int bb3d_plan_starter(bb3d_scene *s);
const char *bb3d_prov_name(bb3d_prov p);
/* Semantic validation of an in-memory scene (bounds, references, uniqueness). */
int bb3d_scene_validate(const bb3d_scene *s, bb3d_errors *errs);
/* Canonical deterministic JSON. Caller frees. */
char *bb3d_scene_to_json(const bb3d_scene *s);
int bb3d_scene_save(const bb3d_scene *s, const char *path);
/* FNV-1a 64 of canonical JSON — content identity of a scene revision. */
uint64_t bb3d_scene_hash(const bb3d_scene *s);
/* Per-entity content hashes (used for "regenerate only what changed"). */
uint64_t bb3d_object_hash(const bb3d_object *o);
uint64_t bb3d_actor_hash(const bb3d_actor *a);
uint64_t bb3d_light_hash(const bb3d_light *l);
uint64_t bb3d_camera_hash(const bb3d_camera *c);
uint64_t bb3d_shot_hash(const bb3d_shot *s);
uint64_t bb3d_fnv1a(const void *data, size_t n, uint64_t h);

int bb3d_find_object(const bb3d_scene *s, const char *id);
int bb3d_find_actor(const bb3d_scene *s, const char *id);
int bb3d_find_light(const bb3d_scene *s, const char *id);
int bb3d_find_camera(const bb3d_scene *s, const char *id);
int bb3d_find_shot(const bb3d_scene *s, const char *id);
int bb3d_shot_light_on(const bb3d_scene *s, const bb3d_shot *sh, int light_index);

/* Shot camera evaluation at time t (seconds) including camera move, framing preset already applied. */
typedef struct { float pos[3], target[3], roll, fov_v_deg, aspect; } bb3d_cam_state;
void bb3d_shot_camera(const bb3d_scene *s, const bb3d_shot *sh, float t, bb3d_cam_state *out);
/* Actor position at time t following its blocking path (or its static pos). */
void bb3d_actor_at(const bb3d_actor *a, float t, float out_pos[3], float *out_yaw);
/* Subject reference point (eye-line-ish chest point for actors, bbox center for objects). */
int bb3d_subject_point(const bb3d_scene *s, const char *id, float out[3]);
/* Apply a framing preset: moves the shot's camera along its current viewing direction
 * so the subject occupies the preset vertical extent. Returns 0 on success. */
int bb3d_apply_framing(bb3d_scene *s, int shot_index, bb3d_framing f);
/* 35 mm full-frame equivalent focal length under the documented convention:
 * the LONG edge of the frame maps to 36 mm. Planning aid only. */
float bb3d_focal_equiv_mm(const bb3d_camera *c);
float bb3d_fov_from_focal_equiv(float mm, int aspect_w, int aspect_h);
/* "pack:<model_id>@<x.y.z>" -> model id + exact version; 0 = well-formed */
int bb3d_pack_ref_parse(const char *s, char *model, size_t mcap, char *ver, size_t vcap);
#endif
