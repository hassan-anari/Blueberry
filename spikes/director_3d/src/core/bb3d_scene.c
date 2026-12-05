#include "bb3d_scene.h"
#include "bb3d_json.h"
#include "bb3d_assets.h"
#include "bb3d_sys.h"
#include "bb3d_math.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>

static const char *POSE_N[] = { "standing", "sitting", "talking", "pointing", "walking" };
static const char *LTYPE_N[] = { "softbox", "ring", "spot", "point", "sun", "panel" };
static const char *ROLE_N[] = { "key", "fill", "back", "practical", "ambient" };
static const char *FRAMING_N[] = { "custom", "wide", "medium", "closeup" };
static const char *MOVE_N[] = { "static", "push_in", "pull_out", "pan", "orbit", "dolly" };
static const char *CERT_N[] = { "measured", "estimated", "unknown" };
const char *bb3d_pose_name(bb3d_pose p) { return (unsigned)p < BB3D_POSE_COUNT ? POSE_N[p] : "?"; }
const char *bb3d_light_type_name(bb3d_light_type t) { return (unsigned)t < BB3D_LIGHT_TYPE_COUNT ? LTYPE_N[t] : "?"; }
const char *bb3d_light_role_name(bb3d_light_role r) { return (unsigned)r < BB3D_ROLE_COUNT ? ROLE_N[r] : "?"; }
const char *bb3d_framing_name(bb3d_framing f) { return (unsigned)f < BB3D_FRAMING_COUNT ? FRAMING_N[f] : "?"; }
const char *bb3d_move_name(bb3d_move_type m) { return (unsigned)m < BB3D_MOVE_COUNT ? MOVE_N[m] : "?"; }

void bb3d_scene_init(bb3d_scene *s) {
    memset(s, 0, sizeof *s);
    s->revision = 1;
    s->room.indoor = 1; s->room.width = 4; s->room.depth = 4; s->room.height = 2.7f; s->room.certainty = BB3D_CERT_ESTIMATED;
    s->room.floor_color[0] = 0.62f; s->room.floor_color[1] = 0.58f; s->room.floor_color[2] = 0.54f;
    s->room.wall_color[0] = 0.86f; s->room.wall_color[1] = 0.85f; s->room.wall_color[2] = 0.82f;
}

/* ------------------------------------------------------------------ parsing context */
typedef struct {
    const bj_doc *d; bb3d_errors *e; char path[160];
} pctx;
static void err(pctx *c, const char *fmt, ...) {
    va_list ap; char m[160];
    if (!c->e || c->e->n >= BB3D_MAX_ERRORS) return;
    va_start(ap, fmt); vsnprintf(m, sizeof m, fmt, ap); va_end(ap);
    snprintf(c->e->msg[c->e->n++], 200, "%s: %s", c->path[0] ? c->path : "$", m);
}
static void verr(bb3d_errors *e, const char *fmt, ...) {
    va_list ap;
    if (!e || e->n >= BB3D_MAX_ERRORS) return;
    va_start(ap, fmt); vsnprintf(e->msg[e->n++], 200, fmt, ap); va_end(ap);
}
static void setpath(pctx *c, const char *fmt, ...) { va_list ap; va_start(ap, fmt); vsnprintf(c->path, sizeof c->path, fmt, ap); va_end(ap); }

static int check_keys(pctx *c, const bj_node *obj, const char *const *allowed) {
    int k, bad = 0;
    for (k = obj->first; k >= 0; k = c->d->nodes[k].next) {
        const char *key = c->d->nodes[k].key; int i, ok = 0;
        for (i = 0; allowed[i]; i++) if (!strcmp(allowed[i], key)) { ok = 1; break; }
        if (!ok) { err(c, "unknown field \"%.40s\"", key); bad = 1; }
    }
    return bad;
}
static int valid_id(const char *s) {
    size_t n = strlen(s), i;
    if (n < 1 || n >= BB3D_ID_LEN) return 0;
    if (!((s[0] >= 'a' && s[0] <= 'z') || (s[0] >= '0' && s[0] <= '9'))) return 0;
    for (i = 0; i < n; i++) { char ch = s[i]; if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' || ch == ':')) return 0; }
    return 1;
}
static void get_str(pctx *c, const bj_node *o, const char *key, char *out, size_t cap, int required, int is_id) {
    const bj_node *n = bj_get(c->d, o, key);
    if (!n) { if (required) err(c, "missing \"%s\"", key); return; }
    if (n->type != BJ_STR) { err(c, "\"%s\" must be a string", key); return; }
    if (strlen(n->str) >= cap) { err(c, "\"%s\" longer than %d bytes", key, (int)cap - 1); return; }
    if (is_id && !valid_id(n->str)) { err(c, "\"%s\" = \"%.40s\" is not a valid id ([a-z0-9][a-z0-9_:-]*)", key, n->str); return; }
    strcpy(out, n->str);
}
static int get_num(pctx *c, const bj_node *o, const char *key, float *out, float lo, float hi, int required) {
    const bj_node *n = bj_get(c->d, o, key);
    if (!n) { if (required) err(c, "missing \"%s\"", key); return 0; }
    if (n->type != BJ_NUM) { err(c, "\"%s\" must be a number", key); return 0; }
    if (n->num < (double)lo - 1e-6 || n->num > (double)hi + 1e-6) { err(c, "\"%s\" = %g out of range [%g, %g]", key, n->num, (double)lo, (double)hi); return 0; }
    *out = (float)n->num; return 1;
}
static int get_int(pctx *c, const bj_node *o, const char *key, int *out, int lo, int hi, int required) {
    float f = 0;
    if (!get_num(c, o, key, &f, (float)lo, (float)hi, required)) return 0;
    if (f != floorf(f)) { err(c, "\"%s\" must be an integer", key); return 0; }
    *out = (int)f; return 1;
}
static int get_bool(pctx *c, const bj_node *o, const char *key, int *out) {
    const bj_node *n = bj_get(c->d, o, key);
    if (!n) return 0;
    if (n->type != BJ_BOOL) { err(c, "\"%s\" must be true/false", key); return 0; }
    *out = n->boolean; return 1;
}
static int get_vec(pctx *c, const bj_node *o, const char *key, float *out, int dim, float lo, float hi, int required) {
    const bj_node *n = bj_get(c->d, o, key); int i;
    if (!n) { if (required) err(c, "missing \"%s\"", key); return 0; }
    if (n->type != BJ_ARR || n->count != dim) { err(c, "\"%s\" must be an array of %d numbers", key, dim); return 0; }
    for (i = 0; i < dim; i++) {
        const bj_node *v = bj_child(c->d, n, i);
        if (v->type != BJ_NUM) { err(c, "\"%s\"[%d] must be a number", key, i); return 0; }
        if (v->num < (double)lo - 1e-6 || v->num > (double)hi + 1e-6) { err(c, "\"%s\"[%d] = %g out of range [%g, %g]", key, i, v->num, (double)lo, (double)hi); return 0; }
        out[i] = (float)v->num;
    }
    return 1;
}
static int get_enum(pctx *c, const bj_node *o, const char *key, const char *const *names, int count, int *out, int required) {
    const bj_node *n = bj_get(c->d, o, key); int i;
    if (!n) { if (required) err(c, "missing \"%s\"", key); return 0; }
    if (n->type != BJ_STR) { err(c, "\"%s\" must be a string", key); return 0; }
    for (i = 0; i < count; i++) if (!strcmp(n->str, names[i])) { *out = i; return 1; }
    err(c, "\"%s\" = \"%.40s\" is not one of the allowed values", key, n->str);
    return 0;
}
static void get_text(pctx *c, const bj_node *o, const char *key, bb3d_text *t, int required) {
    const bj_node *n = bj_get(c->d, o, key);
    static const char *const K[] = { "fa", "en", NULL };
    if (!n) { if (required) err(c, "missing \"%s\"", key); return; }
    if (n->type != BJ_OBJ) { err(c, "\"%s\" must be an object {\"fa\",\"en\"}", key); return; }
    check_keys(c, n, K);
    get_str(c, n, "fa", t->fa, sizeof t->fa, 0, 0);
    get_str(c, n, "en", t->en, sizeof t->en, 0, 0);
}
static const bj_node *get_arr(pctx *c, const bj_node *o, const char *key, int maxn) {
    const bj_node *n = bj_get(c->d, o, key);
    if (!n) return NULL;
    if (n->type != BJ_ARR) { err(c, "\"%s\" must be an array", key); return NULL; }
    if (n->count > maxn) { err(c, "\"%s\" has %d entries, limit %d", key, n->count, maxn); return NULL; }
    return n;
}

int bb3d_scene_from_json(bb3d_scene *s, const char *json, size_t len, const char *base_dir, bb3d_errors *errs) {
    bj_doc d; bj_limits lim; pctx c; const bj_node *root, *n, *arr; int i, j, iv = 0; float fv;
    char tmp[64];
    static const char *const TOP[] = { "schema", "schema_version", "scene_id", "content_id", "script_ref", "revision", "parent_revision", "provenance",
        "title", "units", "up_axis", "handedness", "forward_axis", "room", "objects", "actors", "lights", "cameras", "shots", "assumptions", "imports", NULL };
    static const char *const ROOM[] = { "type", "width", "depth", "height", "certainty", "walls", "floor_color", "wall_color", NULL };
    static const char *const OBJ[] = { "id", "asset", "pos", "rot", "scale", "color", "label", "locked", NULL };
    static const char *const ACT[] = { "id", "asset", "pos", "yaw", "height", "pose", "color", "path", NULL };
    static const char *const LGT[] = { "id", "type", "role", "pos", "target", "intensity", "color_temp_k", "size", "cone_deg", "enabled", "show_fixture", NULL };
    static const char *const CAM[] = { "id", "body", "pos", "target", "roll", "fov_v_deg", "focal_equiv_mm", "aspect", NULL };
    static const char *const SHT[] = { "id", "name", "camera", "subject", "framing", "duration_s", "lights", "move", "note", NULL };
    static const char *const MOV[] = { "type", "amount", NULL };
    static const char *const WP[] = { "t", "pos", NULL };
    static const char *const ASM[] = { "id", "field", "certainty", "text", NULL };
    static const char *const IMP[] = { "id", "file", "sha256", NULL };
    static const char *const WALLS[] = { "north", "south", "east", "west" };
    const float P = BB3D_POS_LIMIT;

    if (errs) errs->n = 0;
    bb3d_scene_init(s);
    bj_default_limits(&lim);
    if (bj_parse(&d, json, len, &lim)) { verr(errs, "JSON: %s", d.error); bj_free(&d); return -1; }
    memset(&c, 0, sizeof c); c.d = &d; c.e = errs;
    root = bj_root(&d);
    if (!root || root->type != BJ_OBJ) { verr(errs, "$: top level must be an object"); bj_free(&d); return -1; }
    check_keys(&c, root, TOP);
    n = bj_get(&d, root, "schema");
    if (!n || n->type != BJ_STR || strcmp(n->str, BB3D_SCHEMA_NAME)) err(&c, "\"schema\" must be \"%s\"", BB3D_SCHEMA_NAME);
    if (get_int(&c, root, "schema_version", &iv, 0, 1000, 1) && iv != BB3D_SCHEMA_VERSION) err(&c, "unsupported schema_version %d (this build reads %d)", iv, BB3D_SCHEMA_VERSION);
    get_str(&c, root, "scene_id", s->scene_id, sizeof s->scene_id, 1, 1);
    get_str(&c, root, "content_id", s->content_id, sizeof s->content_id, 1, 1);
    get_str(&c, root, "script_ref", s->script_ref, sizeof s->script_ref, 0, 1);
    get_str(&c, root, "provenance", s->provenance, sizeof s->provenance, 0, 1);
    get_int(&c, root, "revision", &s->revision, 1, 1000000, 1);
    get_int(&c, root, "parent_revision", &s->parent_revision, 0, 1000000, 0);
    get_text(&c, root, "title", &s->title, 0);
    tmp[0] = 0; get_str(&c, root, "units", tmp, sizeof tmp, 1, 0); if (tmp[0] && strcmp(tmp, "m")) err(&c, "\"units\" must be \"m\"");
    tmp[0] = 0; get_str(&c, root, "up_axis", tmp, sizeof tmp, 1, 0); if (tmp[0] && strcmp(tmp, "z")) err(&c, "\"up_axis\" must be \"z\"");
    tmp[0] = 0; get_str(&c, root, "handedness", tmp, sizeof tmp, 1, 0); if (tmp[0] && strcmp(tmp, "right")) err(&c, "\"handedness\" must be \"right\"");
    tmp[0] = 0; get_str(&c, root, "forward_axis", tmp, sizeof tmp, 0, 0); if (tmp[0] && strcmp(tmp, "+y")) err(&c, "\"forward_axis\" must be \"+y\"");

    /* room */
    n = bj_get(&d, root, "room");
    setpath(&c, "room");
    if (!n || n->type != BJ_OBJ) err(&c, "missing room object");
    else {
        static const char *const RT[] = { "indoor", "outdoor" };
        int t = 0;
        check_keys(&c, n, ROOM);
        if (get_enum(&c, n, "type", RT, 2, &t, 1)) s->room.indoor = t == 0;
        get_num(&c, n, "width", &s->room.width, 1, BB3D_ROOM_LIMIT, 1);
        get_num(&c, n, "depth", &s->room.depth, 1, BB3D_ROOM_LIMIT, 1);
        get_num(&c, n, "height", &s->room.height, 2, 20, s->room.indoor);
        if (get_enum(&c, n, "certainty", CERT_N, 3, &t, 1)) s->room.certainty = (bb3d_certainty)t;
        get_vec(&c, n, "floor_color", s->room.floor_color, 3, 0, 1, 0);
        get_vec(&c, n, "wall_color", s->room.wall_color, 3, 0, 1, 0);
        arr = get_arr(&c, n, "walls", 4);
        if (arr) for (i = 0; i < arr->count; i++) {
            const bj_node *w = bj_child(&d, arr, i); int k = -1, q;
            if (w->type == BJ_STR) for (q = 0; q < 4; q++) if (!strcmp(w->str, WALLS[q])) k = q;
            if (k < 0) { err(&c, "walls[%d] must be north|south|east|west", i); continue; }
            if (k == 0) s->room.wall_north = 1; else if (k == 1) s->room.wall_south = 1; else if (k == 2) s->room.wall_east = 1; else s->room.wall_west = 1;
        }
    }
    /* objects */
    setpath(&c, "");
    arr = get_arr(&c, root, "objects", BB3D_MAX_OBJECTS);
    if (arr) for (i = 0; i < arr->count; i++) {
        bb3d_object *o = &s->objects[s->n_objects++]; const bj_node *e = bj_child(&d, arr, i);
        setpath(&c, "objects[%d]", i);
        o->scale[0] = o->scale[1] = o->scale[2] = 1;
        if (e->type != BJ_OBJ) { err(&c, "must be an object"); continue; }
        check_keys(&c, e, OBJ);
        get_str(&c, e, "id", o->id, sizeof o->id, 1, 1);
        get_str(&c, e, "asset", o->asset, sizeof o->asset, 1, 1);
        get_vec(&c, e, "pos", o->pos, 3, -P, P, 1);
        get_vec(&c, e, "rot", o->rot, 3, -360, 360, 0);
        get_vec(&c, e, "scale", o->scale, 3, 0.05f, 20, 0);
        if (get_vec(&c, e, "color", o->color, 3, 0, 1, 0)) o->has_color = 1;
        get_str(&c, e, "label", o->label, sizeof o->label, 0, 0);
        get_bool(&c, e, "locked", &o->locked);
    }
    /* actors */
    setpath(&c, "");
    arr = get_arr(&c, root, "actors", BB3D_MAX_ACTORS);
    if (arr) for (i = 0; i < arr->count; i++) {
        bb3d_actor *a = &s->actors[s->n_actors++]; const bj_node *e = bj_child(&d, arr, i), *pa; int pose = 0;
        setpath(&c, "actors[%d]", i);
        a->height = 1.75f; a->color[0] = 0.25f; a->color[1] = 0.36f; a->color[2] = 0.52f;
        if (e->type != BJ_OBJ) { err(&c, "must be an object"); continue; }
        check_keys(&c, e, ACT);
        get_str(&c, e, "id", a->id, sizeof a->id, 1, 1);
        strcpy(a->asset, "mannequin"); get_str(&c, e, "asset", a->asset, sizeof a->asset, 0, 1);
        get_vec(&c, e, "pos", a->pos, 3, -P, P, 1);
        get_num(&c, e, "yaw", &a->yaw, -360, 360, 0);
        get_num(&c, e, "height", &a->height, 0.5f, 2.3f, 0);
        if (get_enum(&c, e, "pose", POSE_N, BB3D_POSE_COUNT, &pose, 0)) a->pose = (bb3d_pose)pose;
        get_vec(&c, e, "color", a->color, 3, 0, 1, 0);
        pa = get_arr(&c, e, "path", BB3D_MAX_PATH);
        if (pa) for (j = 0; j < pa->count; j++) {
            const bj_node *w = bj_child(&d, pa, j); bb3d_waypoint *wp = &a->path[a->n_path++];
            setpath(&c, "actors[%d].path[%d]", i, j);
            if (w->type != BJ_OBJ) { err(&c, "must be an object"); continue; }
            check_keys(&c, w, WP);
            get_num(&c, w, "t", &wp->t, 0, 600, 1);
            get_vec(&c, w, "pos", wp->pos, 3, -P, P, 1);
            if (j > 0 && wp->t <= a->path[j - 1].t) err(&c, "waypoint times must increase");
        }
    }
    /* lights */
    setpath(&c, "");
    arr = get_arr(&c, root, "lights", BB3D_MAX_LIGHTS);
    if (arr) for (i = 0; i < arr->count; i++) {
        bb3d_light *l = &s->lights[s->n_lights++]; const bj_node *e = bj_child(&d, arr, i); int t = 0;
        setpath(&c, "lights[%d]", i);
        l->intensity = 1; l->color_temp_k = 5600; l->cone_deg = 60; l->enabled = 1; l->show_fixture = 1;
        if (e->type != BJ_OBJ) { err(&c, "must be an object"); continue; }
        check_keys(&c, e, LGT);
        get_str(&c, e, "id", l->id, sizeof l->id, 1, 1);
        if (get_enum(&c, e, "type", LTYPE_N, BB3D_LIGHT_TYPE_COUNT, &t, 1)) l->type = (bb3d_light_type)t;
        if (get_enum(&c, e, "role", ROLE_N, BB3D_ROLE_COUNT, &t, 1)) l->role = (bb3d_light_role)t;
        get_vec(&c, e, "pos", l->pos, 3, -P, P, 1);
        get_vec(&c, e, "target", l->target, 3, -P, P, 1);
        get_num(&c, e, "intensity", &l->intensity, 0, 10, 0);
        get_num(&c, e, "color_temp_k", &l->color_temp_k, 1800, 12000, 0);
        get_vec(&c, e, "size", l->size, 2, 0, 3, 0);
        get_num(&c, e, "cone_deg", &l->cone_deg, 5, 170, 0);
        get_bool(&c, e, "enabled", &l->enabled);
        get_bool(&c, e, "show_fixture", &l->show_fixture);
    }
    /* cameras */
    setpath(&c, "");
    arr = get_arr(&c, root, "cameras", BB3D_MAX_CAMERAS);
    if (arr) for (i = 0; i < arr->count; i++) {
        bb3d_camera *k = &s->cameras[s->n_cameras++]; const bj_node *e = bj_child(&d, arr, i); char asp[16] = "9:16";
        int has_fov, has_mm; float mm = 0;
        setpath(&c, "cameras[%d]", i);
        k->fov_v_deg = 60; k->aspect_w = 9; k->aspect_h = 16;
        if (e->type != BJ_OBJ) { err(&c, "must be an object"); continue; }
        check_keys(&c, e, CAM);
        get_str(&c, e, "id", k->id, sizeof k->id, 1, 1);
        get_str(&c, e, "body", k->body, sizeof k->body, 0, 1);
        get_vec(&c, e, "pos", k->pos, 3, -P, P, 1);
        get_vec(&c, e, "target", k->target, 3, -P, P, 1);
        get_num(&c, e, "roll", &k->roll, -90, 90, 0);
        get_str(&c, e, "aspect", asp, sizeof asp, 0, 0);
        if (!strcmp(asp, "9:16")) { k->aspect_w = 9; k->aspect_h = 16; }
        else if (!strcmp(asp, "16:9")) { k->aspect_w = 16; k->aspect_h = 9; }
        else if (!strcmp(asp, "4:5")) { k->aspect_w = 4; k->aspect_h = 5; }
        else if (!strcmp(asp, "1:1")) { k->aspect_w = 1; k->aspect_h = 1; }
        else err(&c, "\"aspect\" must be 9:16, 16:9, 4:5 or 1:1");
        has_fov = bj_get(&d, e, "fov_v_deg") != NULL; has_mm = bj_get(&d, e, "focal_equiv_mm") != NULL;
        if (has_fov && has_mm) err(&c, "give either fov_v_deg or focal_equiv_mm, not both");
        else if (has_fov) get_num(&c, e, "fov_v_deg", &k->fov_v_deg, 5, 120, 1);
        else if (has_mm) { if (get_num(&c, e, "focal_equiv_mm", &mm, 8, 400, 1)) k->fov_v_deg = bb3d_fov_from_focal_equiv(mm, k->aspect_w, k->aspect_h); }
        else err(&c, "missing \"fov_v_deg\" (or \"focal_equiv_mm\")");
    }
    /* shots */
    setpath(&c, "");
    arr = get_arr(&c, root, "shots", BB3D_MAX_SHOTS);
    if (arr) for (i = 0; i < arr->count; i++) {
        bb3d_shot *sh = &s->shots[s->n_shots++]; const bj_node *e = bj_child(&d, arr, i), *la, *mv; int t = 0;
        setpath(&c, "shots[%d]", i);
        sh->duration_s = 5; sh->framing = BB3D_FRAMING_CUSTOM;
        if (e->type != BJ_OBJ) { err(&c, "must be an object"); continue; }
        check_keys(&c, e, SHT);
        get_str(&c, e, "id", sh->id, sizeof sh->id, 1, 1);
        get_text(&c, e, "name", &sh->name, 0);
        get_text(&c, e, "note", &sh->note, 0);
        get_str(&c, e, "camera", sh->camera, sizeof sh->camera, 1, 1);
        get_str(&c, e, "subject", sh->subject, sizeof sh->subject, 0, 1);
        if (get_enum(&c, e, "framing", FRAMING_N, BB3D_FRAMING_COUNT, &t, 0)) sh->framing = (bb3d_framing)t;
        get_num(&c, e, "duration_s", &sh->duration_s, 0.5f, 600, 1);
        la = get_arr(&c, e, "lights", BB3D_MAX_SHOT_LIGHTS);
        if (la) for (j = 0; j < la->count; j++) {
            const bj_node *w = bj_child(&d, la, j);
            if (w->type != BJ_STR || !valid_id(w->str)) { err(&c, "lights[%d] must be a light id", j); continue; }
            strcpy(sh->lights[sh->n_lights++], w->str);
        }
        mv = bj_get(&d, e, "move");
        if (mv) {
            setpath(&c, "shots[%d].move", i);
            if (mv->type != BJ_OBJ) err(&c, "must be an object");
            else {
                check_keys(&c, mv, MOV);
                if (get_enum(&c, mv, "type", MOVE_N, BB3D_MOVE_COUNT, &t, 1)) sh->move.type = (bb3d_move_type)t;
                fv = 0;
                if (get_num(&c, mv, "amount", &fv, -360, 360, sh->move.type != BB3D_MOVE_STATIC)) sh->move.amount = fv;
                if ((sh->move.type == BB3D_MOVE_PUSH_IN || sh->move.type == BB3D_MOVE_PULL_OUT) && (fv < 0 || fv > 0.9f)) err(&c, "push/pull amount is a fraction of distance in [0, 0.9]");
                if (sh->move.type == BB3D_MOVE_DOLLY && fabsf(fv) > 10) err(&c, "dolly amount is metres in [-10, 10]");
            }
        }
    }
    /* assumptions */
    setpath(&c, "");
    arr = get_arr(&c, root, "assumptions", BB3D_MAX_ASSUMPTIONS);
    if (arr) for (i = 0; i < arr->count; i++) {
        bb3d_assumption *a = &s->assumptions[s->n_assumptions++]; const bj_node *e = bj_child(&d, arr, i); int t = 0;
        setpath(&c, "assumptions[%d]", i);
        if (e->type != BJ_OBJ) { err(&c, "must be an object"); continue; }
        check_keys(&c, e, ASM);
        get_str(&c, e, "id", a->id, sizeof a->id, 1, 1);
        get_str(&c, e, "field", a->field, sizeof a->field, 0, 0);
        if (get_enum(&c, e, "certainty", CERT_N, 3, &t, 1)) a->certainty = (bb3d_certainty)t;
        get_text(&c, e, "text", &a->text, 1);
    }
    /* imports (untrusted file references) */
    setpath(&c, "");
    arr = get_arr(&c, root, "imports", BB3D_MAX_IMPORTS);
    if (arr) for (i = 0; i < arr->count; i++) {
        bb3d_import *im = &s->imports[s->n_imports++]; const bj_node *e = bj_child(&d, arr, i);
        setpath(&c, "imports[%d]", i);
        if (e->type != BJ_OBJ) { err(&c, "must be an object"); continue; }
        check_keys(&c, e, IMP);
        get_str(&c, e, "id", im->id, sizeof im->id, 1, 1);
        get_str(&c, e, "file", im->file, sizeof im->file, 1, 0);
        get_str(&c, e, "sha256", im->sha256, sizeof im->sha256, 1, 0);
        if (im->file[0]) {
            size_t fl = strlen(im->file);
            if (!bb3d_safe_relpath(im->file) || fl < 5 || strcmp(im->file + fl - 4, ".glb")) err(&c, "\"file\" must be a safe relative path to a .glb inside the scene folder");
            else if (!base_dir) err(&c, "imports are not allowed for scenes loaded from memory");
            else {
                char full[600], hex[65]; long long sz;
                bb3d_join(full, sizeof full, base_dir, im->file);
                sz = bb3d_file_size(full);
                if (sz < 0) err(&c, "missing asset file \"%s\"", im->file);
                else if (sz > (long long)BB3D_IMPORT_MAX_BYTES) err(&c, "asset file is %lld bytes, limit %u", sz, BB3D_IMPORT_MAX_BYTES);
                else if (bb3d_sha256_file(full, hex) || strcmp(hex, im->sha256)) err(&c, "sha256 mismatch for \"%s\"", im->file);
            }
        }
    }
    bj_free(&d);
    if (errs && errs->n) return -1;
    return bb3d_scene_validate(s, errs);
}

int bb3d_scene_load(bb3d_scene *s, const char *path, bb3d_errors *errs) {
    size_t n; char dir[600]; int r;
    char *txt = bb3d_read_file(path, &n, (size_t)1 << 20);
    if (errs) errs->n = 0;
    if (!txt) { long long sz = bb3d_file_size(path); verr(errs, sz < 0 ? "cannot read \"%s\"" : "\"%s\" is larger than the 1 MiB scene limit", path); bb3d_scene_init(s); return -1; }
    bb3d_dirname(dir, sizeof dir, path);
    r = bb3d_scene_from_json(s, txt, n, dir, errs);
    free(txt);
    return r;
}

/* ------------------------------------------------------------------ semantic validation */
int bb3d_find_object(const bb3d_scene *s, const char *id) { int i; for (i = 0; i < s->n_objects; i++) if (!strcmp(s->objects[i].id, id)) return i; return -1; }
int bb3d_find_actor(const bb3d_scene *s, const char *id) { int i; for (i = 0; i < s->n_actors; i++) if (!strcmp(s->actors[i].id, id)) return i; return -1; }
int bb3d_find_light(const bb3d_scene *s, const char *id) { int i; for (i = 0; i < s->n_lights; i++) if (!strcmp(s->lights[i].id, id)) return i; return -1; }
int bb3d_find_camera(const bb3d_scene *s, const char *id) { int i; for (i = 0; i < s->n_cameras; i++) if (!strcmp(s->cameras[i].id, id)) return i; return -1; }
int bb3d_find_shot(const bb3d_scene *s, const char *id) { int i; for (i = 0; i < s->n_shots; i++) if (!strcmp(s->shots[i].id, id)) return i; return -1; }

int bb3d_scene_validate(const bb3d_scene *s, bb3d_errors *errs) {
    const char *ids[BB3D_MAX_OBJECTS + BB3D_MAX_ACTORS + BB3D_MAX_LIGHTS + BB3D_MAX_CAMERAS + BB3D_MAX_SHOTS]; int nid = 0, i, j, k;
    int before = errs ? errs->n : 0;
#define ADDID(x) do { for (k = 0; k < nid; k++) if (!strcmp(ids[k], (x))) verr(errs, "duplicate id \"%s\"", (x)); ids[nid++] = (x); } while (0)
    for (i = 0; i < s->n_objects; i++) ADDID(s->objects[i].id);
    for (i = 0; i < s->n_actors; i++) ADDID(s->actors[i].id);
    for (i = 0; i < s->n_lights; i++) ADDID(s->lights[i].id);
    for (i = 0; i < s->n_cameras; i++) ADDID(s->cameras[i].id);
    for (i = 0; i < s->n_shots; i++) ADDID(s->shots[i].id);
#undef ADDID
    for (i = 0; i < s->n_objects; i++) {
        const bb3d_object *o = &s->objects[i];
        if (!strncmp(o->asset, "import:", 7)) {
            int found = 0; for (j = 0; j < s->n_imports; j++) if (!strcmp(s->imports[j].id, o->asset + 7)) found = 1;
            if (!found) verr(errs, "objects[%d] (\"%s\"): unknown import \"%s\"", i, o->id, o->asset + 7);
        } else if (!bb3d_asset_find(o->asset)) verr(errs, "objects[%d] (\"%s\"): unknown asset \"%s\"", i, o->id, o->asset);
        else if (!strcmp(o->asset, "mannequin")) verr(errs, "objects[%d] (\"%s\"): people go in \"actors\", not \"objects\"", i, o->id);
    }
    for (i = 0; i < s->n_actors; i++) if (strcmp(s->actors[i].asset, "mannequin")) verr(errs, "actors[%d]: asset must be \"mannequin\"", i);
    for (i = 0; i < s->n_lights; i++) {
        const bb3d_light *l = &s->lights[i];
        float dx = l->target[0] - l->pos[0], dy = l->target[1] - l->pos[1], dz = l->target[2] - l->pos[2];
        if (l->type != BB3D_LIGHT_POINT && dx * dx + dy * dy + dz * dz < 0.0025f) verr(errs, "lights[%d] (\"%s\"): target must be at least 5 cm from pos", i, l->id);
    }
    for (i = 0; i < s->n_cameras; i++) {
        const bb3d_camera *c = &s->cameras[i];
        float dx = c->target[0] - c->pos[0], dy = c->target[1] - c->pos[1], dz = c->target[2] - c->pos[2];
        if (dx * dx + dy * dy + dz * dz < 0.0025f) verr(errs, "cameras[%d] (\"%s\"): target must be at least 5 cm from pos", i, c->id);
        if (c->fov_v_deg < 5 || c->fov_v_deg > 120) verr(errs, "cameras[%d]: fov out of range", i);
        if (c->body[0] && strcmp(c->body, "phone_on_tripod") && strcmp(c->body, "camera_on_tripod") && strcmp(c->body, "handheld_phone"))
            verr(errs, "cameras[%d]: body must be phone_on_tripod, camera_on_tripod or handheld_phone", i);
    }
    for (i = 0; i < s->n_shots; i++) {
        const bb3d_shot *sh = &s->shots[i];
        if (bb3d_find_camera(s, sh->camera) < 0) verr(errs, "shots[%d] (\"%s\"): unknown camera \"%s\"", i, sh->id, sh->camera);
        if (sh->subject[0] && bb3d_find_actor(s, sh->subject) < 0 && bb3d_find_object(s, sh->subject) < 0) verr(errs, "shots[%d] (\"%s\"): unknown subject \"%s\"", i, sh->id, sh->subject);
        if (sh->framing != BB3D_FRAMING_CUSTOM && !sh->subject[0]) verr(errs, "shots[%d]: framing preset needs a subject", i);
        for (j = 0; j < sh->n_lights; j++) if (bb3d_find_light(s, sh->lights[j]) < 0) verr(errs, "shots[%d] (\"%s\"): unknown light \"%s\"", i, sh->id, sh->lights[j]);
    }
    if (s->n_cameras == 0) verr(errs, "scene needs at least one camera");
    if (s->n_shots == 0) verr(errs, "scene needs at least one shot");
    return errs && errs->n > before ? -1 : 0;
}

/* ------------------------------------------------------------------ serialisation */
static void w_text(bj_writer *w, const char *key, const bb3d_text *t) { bjw_obj_begin(w, key); bjw_str(w, "fa", t->fa); bjw_str(w, "en", t->en); bjw_obj_end(w); }
static void w_object(bj_writer *w, const bb3d_object *o) {
    bjw_obj_begin(w, NULL);
    bjw_str(w, "id", o->id); bjw_str(w, "asset", o->asset); bjw_vec3(w, "pos", o->pos); bjw_vec3(w, "rot", o->rot); bjw_vec3(w, "scale", o->scale);
    if (o->has_color) bjw_vec3(w, "color", o->color);
    if (o->label[0]) bjw_str(w, "label", o->label);
    if (o->locked) bjw_bool(w, "locked", 1);
    bjw_obj_end(w);
}
static void w_actor(bj_writer *w, const bb3d_actor *a) {
    int j;
    bjw_obj_begin(w, NULL);
    bjw_str(w, "id", a->id); bjw_str(w, "asset", a->asset); bjw_vec3(w, "pos", a->pos); bjw_num(w, "yaw", a->yaw); bjw_num(w, "height", a->height);
    bjw_str(w, "pose", bb3d_pose_name(a->pose)); bjw_vec3(w, "color", a->color);
    if (a->n_path) { bjw_arr_begin(w, "path"); for (j = 0; j < a->n_path; j++) { bjw_obj_begin(w, NULL); bjw_num(w, "t", a->path[j].t); bjw_vec3(w, "pos", a->path[j].pos); bjw_obj_end(w); } bjw_arr_end(w); }
    bjw_obj_end(w);
}
static void w_light(bj_writer *w, const bb3d_light *l) {
    float sz[3]; sz[0] = l->size[0]; sz[1] = l->size[1]; sz[2] = 0;
    bjw_obj_begin(w, NULL);
    bjw_str(w, "id", l->id); bjw_str(w, "type", bb3d_light_type_name(l->type)); bjw_str(w, "role", bb3d_light_role_name(l->role));
    bjw_vec3(w, "pos", l->pos); bjw_vec3(w, "target", l->target); bjw_num(w, "intensity", l->intensity); bjw_num(w, "color_temp_k", l->color_temp_k);
    bjw_arr_begin(w, "size"); bjw_num(w, NULL, sz[0]); bjw_num(w, NULL, sz[1]); bjw_arr_end(w);
    bjw_num(w, "cone_deg", l->cone_deg); bjw_bool(w, "enabled", l->enabled); bjw_bool(w, "show_fixture", l->show_fixture);
    bjw_obj_end(w);
}
static void w_camera(bj_writer *w, const bb3d_camera *c) {
    char asp[16];
    bjw_obj_begin(w, NULL);
    bjw_str(w, "id", c->id); if (c->body[0]) bjw_str(w, "body", c->body);
    bjw_vec3(w, "pos", c->pos); bjw_vec3(w, "target", c->target); bjw_num(w, "roll", c->roll); bjw_num(w, "fov_v_deg", c->fov_v_deg);
    snprintf(asp, sizeof asp, "%d:%d", c->aspect_w, c->aspect_h); bjw_str(w, "aspect", asp);
    bjw_obj_end(w);
}
static void w_shot(bj_writer *w, const bb3d_shot *sh) {
    int j;
    bjw_obj_begin(w, NULL);
    bjw_str(w, "id", sh->id); w_text(w, "name", &sh->name); bjw_str(w, "camera", sh->camera);
    if (sh->subject[0]) bjw_str(w, "subject", sh->subject);
    bjw_str(w, "framing", bb3d_framing_name(sh->framing)); bjw_num(w, "duration_s", sh->duration_s);
    bjw_arr_begin(w, "lights"); for (j = 0; j < sh->n_lights; j++) bjw_str(w, NULL, sh->lights[j]); bjw_arr_end(w);
    bjw_obj_begin(w, "move"); bjw_str(w, "type", bb3d_move_name(sh->move.type)); bjw_num(w, "amount", sh->move.amount); bjw_obj_end(w);
    if (sh->note.fa[0] || sh->note.en[0]) w_text(w, "note", &sh->note);
    bjw_obj_end(w);
}
static void scene_write(bj_writer *w, const bb3d_scene *s) {
    int i;
    bjw_obj_begin(w, NULL);
    bjw_str(w, "schema", BB3D_SCHEMA_NAME); bjw_int(w, "schema_version", BB3D_SCHEMA_VERSION);
    bjw_str(w, "scene_id", s->scene_id); bjw_str(w, "content_id", s->content_id);
    if (s->script_ref[0]) bjw_str(w, "script_ref", s->script_ref);
    bjw_int(w, "revision", s->revision); bjw_int(w, "parent_revision", s->parent_revision);
    if (s->provenance[0]) bjw_str(w, "provenance", s->provenance);
    w_text(w, "title", &s->title);
    bjw_str(w, "units", "m"); bjw_str(w, "up_axis", "z"); bjw_str(w, "handedness", "right"); bjw_str(w, "forward_axis", "+y");
    bjw_obj_begin(w, "room");
    bjw_str(w, "type", s->room.indoor ? "indoor" : "outdoor");
    bjw_num(w, "width", s->room.width); bjw_num(w, "depth", s->room.depth);
    if (s->room.indoor) bjw_num(w, "height", s->room.height);
    bjw_str(w, "certainty", CERT_N[s->room.certainty]);
    if (s->room.indoor) {
        bjw_arr_begin(w, "walls");
        if (s->room.wall_north) bjw_str(w, NULL, "north"); if (s->room.wall_south) bjw_str(w, NULL, "south");
        if (s->room.wall_east) bjw_str(w, NULL, "east"); if (s->room.wall_west) bjw_str(w, NULL, "west");
        bjw_arr_end(w);
    }
    bjw_vec3(w, "floor_color", s->room.floor_color); bjw_vec3(w, "wall_color", s->room.wall_color);
    bjw_obj_end(w);
    bjw_arr_begin(w, "objects"); for (i = 0; i < s->n_objects; i++) w_object(w, &s->objects[i]); bjw_arr_end(w);
    bjw_arr_begin(w, "actors"); for (i = 0; i < s->n_actors; i++) w_actor(w, &s->actors[i]); bjw_arr_end(w);
    bjw_arr_begin(w, "lights"); for (i = 0; i < s->n_lights; i++) w_light(w, &s->lights[i]); bjw_arr_end(w);
    bjw_arr_begin(w, "cameras"); for (i = 0; i < s->n_cameras; i++) w_camera(w, &s->cameras[i]); bjw_arr_end(w);
    bjw_arr_begin(w, "shots"); for (i = 0; i < s->n_shots; i++) w_shot(w, &s->shots[i]); bjw_arr_end(w);
    bjw_arr_begin(w, "assumptions");
    for (i = 0; i < s->n_assumptions; i++) {
        const bb3d_assumption *a = &s->assumptions[i];
        bjw_obj_begin(w, NULL); bjw_str(w, "id", a->id); if (a->field[0]) bjw_str(w, "field", a->field);
        bjw_str(w, "certainty", CERT_N[a->certainty]); w_text(w, "text", &a->text); bjw_obj_end(w);
    }
    bjw_arr_end(w);
    if (s->n_imports) {
        bjw_arr_begin(w, "imports");
        for (i = 0; i < s->n_imports; i++) { bjw_obj_begin(w, NULL); bjw_str(w, "id", s->imports[i].id); bjw_str(w, "file", s->imports[i].file); bjw_str(w, "sha256", s->imports[i].sha256); bjw_obj_end(w); }
        bjw_arr_end(w);
    }
    bjw_obj_end(w);
}
char *bb3d_scene_to_json(const bb3d_scene *s) {
    bj_writer w; bjw_init(&w); scene_write(&w, s);
    if (w.failed) { bjw_free(&w); return NULL; }
    return w.buf;
}
int bb3d_scene_save(const bb3d_scene *s, const char *path) {
    char *j = bb3d_scene_to_json(s); int r;
    if (!j) return -1;
    r = bb3d_write_file(path, j, strlen(j));
    free(j); return r;
}
uint64_t bb3d_fnv1a(const void *data, size_t n, uint64_t h) {
    const unsigned char *p = (const unsigned char *)data; size_t i;
    if (!h) h = 0xcbf29ce484222325ull;
    for (i = 0; i < n; i++) { h ^= p[i]; h *= 0x100000001b3ull; }
    return h;
}
uint64_t bb3d_scene_hash(const bb3d_scene *s) { char *j = bb3d_scene_to_json(s); uint64_t h = j ? bb3d_fnv1a(j, strlen(j), 0) : 0; free(j); return h; }
#define ENTITY_HASH(fn, T, writer) uint64_t fn(const T *x) { bj_writer w; uint64_t h; bjw_init(&w); writer(&w, x); h = w.buf ? bb3d_fnv1a(w.buf, w.len, 0) : 0; bjw_free(&w); return h; }
ENTITY_HASH(bb3d_object_hash, bb3d_object, w_object)
ENTITY_HASH(bb3d_actor_hash, bb3d_actor, w_actor)
ENTITY_HASH(bb3d_light_hash, bb3d_light, w_light)
ENTITY_HASH(bb3d_camera_hash, bb3d_camera, w_camera)
ENTITY_HASH(bb3d_shot_hash, bb3d_shot, w_shot)

/* ------------------------------------------------------------------ cinematography helpers */
int bb3d_shot_light_on(const bb3d_scene *s, const bb3d_shot *sh, int li) {
    int j;
    if (!s->lights[li].enabled) return 0;
    if (!sh || sh->n_lights == 0) return 1;
    for (j = 0; j < sh->n_lights; j++) if (!strcmp(sh->lights[j], s->lights[li].id)) return 1;
    return 0;
}
static float smooth01(float u) { u = bb3d_clampf(u, 0, 1); return u * u * (3 - 2 * u); }
void bb3d_shot_camera(const bb3d_scene *s, const bb3d_shot *sh, float t, bb3d_cam_state *o) {
    int ci = bb3d_find_camera(s, sh->camera); const bb3d_camera *c; v3 p, tg; float u, a;
    if (ci < 0) ci = 0;
    c = &s->cameras[ci];
    p = v3make(c->pos[0], c->pos[1], c->pos[2]); tg = v3make(c->target[0], c->target[1], c->target[2]);
    u = smooth01(sh->duration_s > 0 ? t / sh->duration_s : 0); a = sh->move.amount;
    switch (sh->move.type) {
    case BB3D_MOVE_PUSH_IN: p = v3lerp(p, tg, a * u); break;
    case BB3D_MOVE_PULL_OUT: p = v3add(tg, v3scale(v3sub(p, tg), 1 + a * u)); break;
    case BB3D_MOVE_PAN: { m4 R = m4mul(m4translate(p), m4mul(m4rotz(a * u), m4translate(v3scale(p, -1)))); tg = m4point(R, tg); break; }
    case BB3D_MOVE_ORBIT: { m4 R = m4mul(m4translate(tg), m4mul(m4rotz(a * u), m4translate(v3scale(tg, -1)))); p = m4point(R, p); break; }
    case BB3D_MOVE_DOLLY: { v3 f = v3sub(tg, p), r = v3norm(v3cross(f, v3make(0, 0, 1))); p = v3add(p, v3scale(r, a * u)); tg = v3add(tg, v3scale(r, a * u)); break; }
    default: break;
    }
    o->pos[0] = p.x; o->pos[1] = p.y; o->pos[2] = p.z; o->target[0] = tg.x; o->target[1] = tg.y; o->target[2] = tg.z;
    o->roll = c->roll; o->fov_v_deg = c->fov_v_deg; o->aspect = (float)c->aspect_w / (float)c->aspect_h;
}
void bb3d_actor_at(const bb3d_actor *a, float t, float out[3], float *yaw) {
    int j;
    out[0] = a->pos[0]; out[1] = a->pos[1]; out[2] = a->pos[2]; if (yaw) *yaw = a->yaw;
    if (a->n_path == 0) return;
    if (t <= a->path[0].t) { memcpy(out, a->path[0].pos, sizeof(float) * 3); }
    else if (t >= a->path[a->n_path - 1].t) { memcpy(out, a->path[a->n_path - 1].pos, sizeof(float) * 3); }
    else for (j = 0; j + 1 < a->n_path; j++) if (t >= a->path[j].t && t <= a->path[j + 1].t) {
        float u = (t - a->path[j].t) / (a->path[j + 1].t - a->path[j].t); int k;
        for (k = 0; k < 3; k++) out[k] = a->path[j].pos[k] + (a->path[j + 1].pos[k] - a->path[j].pos[k]) * u;
        if (yaw) { float dx = a->path[j + 1].pos[0] - a->path[j].pos[0], dy = a->path[j + 1].pos[1] - a->path[j].pos[1];
                   if (dx * dx + dy * dy > 1e-6f) *yaw = BB3D_RAD2DEG(atan2f(-dx, dy)); }
        break;
    }
}
int bb3d_subject_point(const bb3d_scene *s, const char *id, float out[3]) {
    int i = bb3d_find_actor(s, id);
    if (i >= 0) {
        const bb3d_actor *a = &s->actors[i]; float h = a->pose == BB3D_POSE_SITTING ? a->height * 0.75f : a->height;
        out[0] = a->pos[0]; out[1] = a->pos[1]; out[2] = a->pos[2] + h * 0.80f; return 0;
    }
    i = bb3d_find_object(s, id);
    if (i >= 0) {
        const bb3d_object *o = &s->objects[i]; const bb3d_asset_info *ai = bb3d_asset_find(o->asset);
        float h = ai ? ai->nominal_size[2] * o->scale[2] : 0.5f;
        out[0] = o->pos[0]; out[1] = o->pos[1]; out[2] = o->pos[2] + h * 0.5f; return 0;
    }
    return -1;
}
int bb3d_apply_framing(bb3d_scene *s, int shot_index, bb3d_framing f) {
    /* Presets are defined on the subject, not on the lens: the frame covers a body extent measured down from
     * the top of the head plus headroom (actors), or a multiple of the object's height (objects). The camera keeps
     * its horizontal direction to the subject, moves to the distance that makes that extent fill the vertical
     * field of view, and sits at the frame's centre height (level camera). */
    bb3d_shot *sh; bb3d_camera *c; int ci, ai; float top, below, head, tz, k; v3 tg, dir, p; float d, extent;
    if (shot_index < 0 || shot_index >= s->n_shots) return -1;
    sh = &s->shots[shot_index]; ci = bb3d_find_camera(s, sh->camera);
    if (ci < 0 || !sh->subject[0]) return -1;
    if (f == BB3D_FRAMING_CUSTOM) { sh->framing = f; return 0; }
    c = &s->cameras[ci];
    ai = bb3d_find_actor(s, sh->subject);
    if (ai >= 0) {
        const bb3d_actor *a = &s->actors[ai]; float visible;
        k = a->height / 1.75f;
        visible = a->pose == BB3D_POSE_SITTING ? a->height * 0.74f : a->height;
        top = a->pos[2] + visible;
        tg = v3make(a->pos[0], a->pos[1], 0);
        switch (f) {
        case BB3D_FRAMING_CLOSEUP: below = 0.45f * k; head = 0.07f * k; break;
        case BB3D_FRAMING_MEDIUM:  below = 0.85f * k; head = 0.11f * k; break;
        default:                   below = visible + 0.25f * k; head = 0.16f * k; break;
        }
    } else {
        float sp[3]; int oi = bb3d_find_object(s, sh->subject); float h;
        if (oi < 0 || bb3d_subject_point(s, sh->subject, sp)) return -1;
        h = (sp[2] - s->objects[oi].pos[2]) * 2; top = s->objects[oi].pos[2] + h;
        tg = v3make(sp[0], sp[1], 0);
        switch (f) {
        case BB3D_FRAMING_CLOSEUP: below = h * 1.6f; head = h * 0.35f; break;
        case BB3D_FRAMING_MEDIUM:  below = h * 3.0f; head = h * 0.7f; break;
        default:                   below = h * 6.0f; head = h * 1.5f; break;
        }
    }
    extent = below + head;
    tz = top + head - extent * 0.5f;
    tg.z = tz;
    dir = v3sub(v3make(c->pos[0], c->pos[1], 0), v3make(tg.x, tg.y, 0));
    if (v3len(dir) < 0.05f) dir = v3make(0, -1, 0);
    dir = v3norm(dir);
    d = (extent * 0.5f) / tanf(BB3D_DEG2RAD(c->fov_v_deg) * 0.5f);
    p = v3add(tg, v3scale(dir, d));
    p.z = tz;
    if (f == BB3D_FRAMING_WIDE && ai >= 0) {
        /* wide: camera at roughly the subject's eye line, tilted down to the frame centre, so foreground
         * furniture does not hide the subject; distance kept so the same extent fills the frame */
        float eye = top - 0.12f * (s->actors[ai].height / 1.75f);
        if (eye > tz) { float dz = eye - tz, hd = sqrtf(d * d - (dz < d ? dz * dz : 0)); p = v3add(tg, v3scale(dir, hd)); p.z = eye; }
    }
    c->pos[0] = p.x; c->pos[1] = p.y; c->pos[2] = p.z;
    c->target[0] = tg.x; c->target[1] = tg.y; c->target[2] = tg.z;
    sh->framing = f;
    return 0;
}
float bb3d_focal_equiv_mm(const bb3d_camera *c) {
    float aspect = (float)c->aspect_w / (float)c->aspect_h;
    float half_v = tanf(BB3D_DEG2RAD(c->fov_v_deg) * 0.5f);
    float half_long = aspect < 1 ? half_v : half_v * aspect;   /* long edge half-extent at unit distance */
    return 18.0f / half_long;
}
float bb3d_fov_from_focal_equiv(float mm, int aw, int ah) {
    float aspect = (float)aw / (float)ah, half_long = 18.0f / mm;
    float half_v = aspect < 1 ? half_long : half_long / aspect;
    return BB3D_RAD2DEG(2.0f * atanf(half_v));
}
