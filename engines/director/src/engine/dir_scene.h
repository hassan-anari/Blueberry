/* Canonical Director scene model: blueberry.director_scene.v1 (contracts/v1/schemas/native/director.v1.json, frozen 1.0.0).
 * This is the ONLY scene format the engine accepts or emits. Parsing treats every input as untrusted: the full schema is
 * re-checked natively (types, required members, additionalProperties:false, patterns, bounds, consts, enums, maxItems)
 * and the contract's semantic rules are added (ids unique across objects + shots, contractlib.py "Scene"), plus the
 * engine's consistency rules (revision chain, script references, degenerate geometry, duplicate package pins).
 * Every problem is reported as {pointer, code, message} (DirectorValidateSceneOutput issues; codes are diagnostics).
 * Serialisation is deterministic: schema member order, shortest round-trip numbers, no insignificant whitespace. */
#ifndef DIR_SCENE_H
#define DIR_SCENE_H
#include <stddef.h>
#include <stdint.h>
#include "dir_buf.h"

#define DIR_ID_MAX 48            /* ^[a-z][a-z0-9_]{0,47}$ */
#define DIR_ASSET_MAX 64         /* ^[a-z][a-z0-9_]{0,63}$ */
#define DIR_MAX_OBJECTS 500
#define DIR_MAX_SHOTS 200
#define DIR_MAX_PACKAGES 32
#define DIR_MAX_ISSUES 1000      /* DirectorValidateSceneOutput.issues maxItems */
#define DIR_TEXT_MAX 2000        /* LocalizedText maxLength (characters) */

typedef struct { char pointer[513]; char code[49]; char message[513]; } dir_issue;
typedef struct { int n; int truncated; dir_issue *v; } dir_issues;   /* v has DIR_MAX_ISSUES slots */

int dir_issues_init(dir_issues *is);
void dir_issues_free(dir_issues *is);
void dir_issue_add(dir_issues *is, const char *pointer, const char *code, const char *fmt, ...);

typedef struct {
    char id[DIR_ID_MAX + 1];
    char asset[DIR_ASSET_MAX + 1];
    double pos[3], rot[3], scale[3];   /* metres; rot = [about X, about Y, about Z] degrees, composed R = Rz*Rx*Ry (PR #6 yaw/pitch/roll) */
    int color_present;                 /* member present (value may be null) */
    int has_color; double color[3];    /* linear-free sRGB 0..1 tint, or null = asset default */
} dir_object;

typedef struct {
    char id[DIR_ID_MAX + 1];
    int order;
    double cam_pos[3], cam_target[3], fov_deg;   /* fov_deg = VERTICAL field of view of the output frame */
    int script_ref_present, has_script_ref;
    char sr_document_id[37]; int64_t sr_rev; char sr_anchor[257];
    int duration_present, has_duration; int64_t duration_us;
} dir_shot;

typedef struct { char package_id[129]; char version[257]; char sha256[65]; } dir_pkgref;

typedef struct {
    char scene_id[37], content_id[37];
    int64_t revision;
    int has_parent; int64_t parent_revision;
    int has_script; char script_kind[32]; char script_id[37]; int64_t script_rev; int script_has_sha; char script_sha256[65];
    char provenance[32];               /* user | ai_proposal_approved | imported | fixture */
    int has_title_fa, has_title_en; char *title_fa, *title_en;   /* owned UTF-8 */
    char room_type[8]; double room_w, room_d, room_h; char room_certainty[12];
    int n_objects; dir_object *objects;
    int n_shots; dir_shot *shots;
    int n_packages; dir_pkgref packages[DIR_MAX_PACKAGES];
} dir_scene;

struct bj_doc; struct bj_node;
void dir_scene_init(dir_scene *s);
void dir_scene_free(dir_scene *s);
/* Parse + validate a Scene JSON node (pointer = JSON pointer prefix of that node, e.g. "/input/scene").
 * Returns number of issues added (0 = valid). The scene is filled as far as possible even when invalid. */
int dir_scene_from_node(dir_scene *s, const struct bj_doc *d, const struct bj_node *n, const char *pointer, dir_issues *is);
/* Parse + validate standalone scene JSON text (pointer prefix ""). Malformed JSON -> one "json_syntax" issue. */
int dir_scene_parse(dir_scene *s, const char *json, size_t len, dir_issues *is);
/* Canonical deterministic serialisation (compact). */
void dir_scene_write(const dir_scene *s, dir_buf *b);
char *dir_scene_to_json(const dir_scene *s);               /* caller frees */
int dir_scene_copy(dir_scene *dst, const dir_scene *src);  /* deep copy, 0 = ok */
int dir_scene_find_object(const dir_scene *s, const char *id);
int dir_scene_find_shot(const dir_scene *s, const char *id);
/* Shots sorted by (order, id): the shot-list order. idx receives n_shots indices. */
void dir_scene_shot_order(const dir_scene *s, int *idx);

/* contract string formats */
int dir_is_uuid(const char *s);
int dir_is_ident(const char *s, int maxtail);
int dir_is_package_id(const char *s);
int dir_is_sha256(const char *s);
int dir_is_exact_version(const char *s);   /* exact SemVer 2.0.0, no ranges */

/* bounded JSON limits used for untrusted input */
#define DIR_JSON_MAX_BYTES (16u << 20)
#endif
