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
/* versioned asset-pack model reference "pack:<model_id>@<major>.<minor>.<patch>" (renderer refinement, additive).
 * The exact version is part of the scene; the model resolves only if an installed pack provides that version. */
int bb3d_pack_ref_parse(const char *s, char *model, size_t mcap, char *ver, size_t vcap) {
    const char *at; size_t n, i; int dots = 0;
    if (!s || strncmp(s, "pack:", 5)) return -1;
    s += 5; at = strchr(s, '@'); if (!at) return -1;
    n = (size_t)(at - s); if (n < 1 || n >= mcap || n > 40) return -1;
    if (!((s[0] >= 'a' && s[0] <= 'z') || (s[0] >= '0' && s[0] <= '9'))) return -1;
    for (i = 0; i < n; i++) { char ch = s[i]; if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-')) return -1; }
    if (strlen(at + 1) < 5 || strlen(at + 1) >= vcap || strlen(at + 1) > 16) return -1;
    for (i = 1; at[i]; i++) { if (at[i] == '.') { if (at[i - 1] == '.' || at[i - 1] == '@' || !at[i + 1]) return -1; dots++; } else if (at[i] < '0' || at[i] > '9') return -1; }
    if (dots != 2) return -1;
    if (model) { memcpy(model, s, n); model[n] = 0; }
    if (ver) snprintf(ver, vcap, "%s", at + 1);
    return 0;
}
static int valid_asset_id(const char *s) { return valid_id(s) || (strlen(s) < BB3D_ID_LEN && bb3d_pack_ref_parse(s, NULL, 64, NULL, 32) == 0); }
static void get_str(pctx *c, const bj_node *o, const char *key, char *out, size_t cap, int required, int is_id) {
    const bj_node *n = bj_get(c->d, o, key);
    if (!n) { if (required) err(c, "missing \"%s\"", key); return; }
    if (n->type != BJ_STR) { err(c, "\"%s\" must be a string", key); return; }
    if (strlen(n->str) >= cap) { err(c, "\"%s\" longer than %d bytes", key, (int)cap - 1); return; }
    if (is_id && !(valid_id(n->str) || (!strcmp(key, "asset") && valid_asset_id(n->str)))) { err(c, "\"%s\" = \"%.40s\" is not a valid id ([a-z0-9][a-z0-9_:-]*)", key, n->str); return; }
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


/* ------------------------------------------------------------------ location layer (photo-derived environment) */
static const char *PROV_N[] = { "observed", "inferred", "user_provided", "unknown" };
const char *bb3d_prov_name(bb3d_prov p) { return (unsigned)p < BB3D_PROV_COUNT ? PROV_N[p] : "?"; }
/* {"value": <num | [n numbers]>, "provenance": observed|inferred|user_provided|unknown, "confidence": 0..1, "note": "..."} */
static int get_pv(pctx *c, const bj_node *o, const char *key, float *out, int dim, float lo, float hi, int required, bb3d_pv *pv) {
    static const char *const K[] = { "value", "provenance", "confidence", "note", NULL };
    const bj_node *n = bj_get(c->d, o, key); char save[160]; int ok = 0, p = 3; float conf = 0;
    if (!n) { if (required) err(c, "missing \"%s\"", key); return 0; }
    if (n->type != BJ_OBJ) { err(c, "\"%s\" must be an object {\"value\", \"provenance\", \"confidence\"}", key); return 0; }
    snprintf(save, sizeof save, "%s", c->path); { size_t L = strlen(c->path); snprintf(c->path + L, sizeof c->path - L, ".%s", key); }
    check_keys(c, n, K);
    if (dim == 0) ok = get_num(c, n, "value", out, lo, hi, 1); else ok = get_vec(c, n, "value", out, dim, lo, hi, 1);
    if (get_enum(c, n, "provenance", PROV_N, BB3D_PROV_COUNT, &p, 1) && get_num(c, n, "confidence", &conf, 0, 1, 1)) {
        if (p == BB3D_PROV_UNKNOWN && conf > 0.5f) err(c, "a value with provenance \"unknown\" cannot have confidence above 0.5");
        if (pv) { pv->prov = (uint8_t)p; pv->conf = conf; pv->set = (uint8_t)ok; }
    } else ok = 0;
    { const bj_node *nt = bj_get(c->d, n, "note"); if (nt && (nt->type != BJ_STR || strlen(nt->str) > 300)) err(c, "\"note\" must be a string of at most 300 bytes"); }
    snprintf(c->path, sizeof c->path, "%s", save);
    return ok;
}
static int get_prov_conf(pctx *c, const bj_node *o, bb3d_pv *pv) {
    int p = 3; float conf = 0;
    if (get_enum(c, o, "provenance", PROV_N, BB3D_PROV_COUNT, &p, 1) && get_num(c, o, "confidence", &conf, 0, 1, 1)) { pv->prov = (uint8_t)p; pv->conf = conf; pv->set = 1; return 1; }
    return 0;
}
static int parse_location(bb3d_scene *s, const char *json, size_t len, bb3d_errors *errs) {
    bj_doc d; bj_limits lim; pctx c; const bj_node *root, *n, *arr; int i, j, iv = 0; bb3d_location *L = &s->loc;
    static const char *const TOP[] = { "schema", "schema_version", "location_id", "revision", "title", "units", "up_axis", "handedness", "forward_axis",
        "generator", "source_photos", "scale", "camera_estimate", "assessment", "room", "objects", "light_sources", "walk_paths", "uncertain", NULL };
    static const char *const GEN[] = { "kind", "name", "prompt_ref", "note", NULL };
    static const char *const GENK[] = { "agent-multimodal-model", "external-multimodal-model", "manual-reference", "human-measured" };
    static const char *const PH[] = { "id", "file", "sha256", "width_px", "height_px", "rights", "view", NULL };
    static const char *const SC[] = { "method", "reference", "provenance", "confidence", NULL };
    static const char *const SCM[] = { "assumed_typical_sizes", "user_measurement" };
    static const char *const CE[] = { "pos", "target", "fov_v_deg", "aspect", NULL };
    static const char *const AS[] = { "summary", "materials", "lighting", NULL };
    static const char *const RM[] = { "type", "width", "depth", "height", "walls", "floor_color", "wall_color", "floor_material", "wall_material", NULL };
    static const char *const OB[] = { "id", "asset", "label", "pos", "yaw", "scale", "color", "material", "note", NULL };
    static const char *const LS[] = { "id", "kind", "type", "pos", "target", "intensity", "color_temp_k", "size", NULL };
    static const char *const LSK[] = { "window", "pendant", "ceiling_spot", "lamp", "practical" };
    static const char *const WP[] = { "id", "points", "provenance", "confidence", NULL };
    static const char *const UN[] = { "id", "area", "text", NULL };
    static const char *const WALLS[] = { "north", "south", "east", "west" };
    const float P = BB3D_POS_LIMIT; char tmp[64];

    bj_default_limits(&lim); lim.max_bytes = BB3D_LOCATION_MAX_BYTES;
    if (bj_parse(&d, json, len, &lim)) { verr(errs, "location JSON: %s", d.error); bj_free(&d); return -1; }
    memset(&c, 0, sizeof c); c.d = &d; c.e = errs;
    root = bj_root(&d);
    if (!root || root->type != BJ_OBJ) { verr(errs, "location: top level must be an object"); bj_free(&d); return -1; }
    snprintf(c.path, sizeof c.path, "location");
    check_keys(&c, root, TOP);
    n = bj_get(&d, root, "schema");
    if (!n || n->type != BJ_STR || strcmp(n->str, BB3D_LOCATION_SCHEMA_NAME)) err(&c, "\"schema\" must be \"%s\"", BB3D_LOCATION_SCHEMA_NAME);
    if (get_int(&c, root, "schema_version", &iv, 0, 1000, 1) && iv != BB3D_LOCATION_SCHEMA_VERSION) err(&c, "unsupported schema_version %d (this build reads %d)", iv, BB3D_LOCATION_SCHEMA_VERSION);
    get_str(&c, root, "location_id", L->id, sizeof L->id, 1, 1);
    L->revision = 1; get_int(&c, root, "revision", &L->revision, 1, 1000000, 0);
    get_text(&c, root, "title", &L->title, 1);
    tmp[0] = 0; get_str(&c, root, "units", tmp, sizeof tmp, 1, 0); if (tmp[0] && strcmp(tmp, "m")) err(&c, "\"units\" must be \"m\"");
    tmp[0] = 0; get_str(&c, root, "up_axis", tmp, sizeof tmp, 1, 0); if (tmp[0] && strcmp(tmp, "z")) err(&c, "\"up_axis\" must be \"z\"");
    tmp[0] = 0; get_str(&c, root, "handedness", tmp, sizeof tmp, 0, 0); if (tmp[0] && strcmp(tmp, "right")) err(&c, "\"handedness\" must be \"right\"");
    tmp[0] = 0; get_str(&c, root, "forward_axis", tmp, sizeof tmp, 0, 0); if (tmp[0] && strcmp(tmp, "+y")) err(&c, "\"forward_axis\" must be \"+y\"");
    /* generator */
    n = bj_get(&d, root, "generator"); snprintf(c.path, sizeof c.path, "location.generator");
    if (!n || n->type != BJ_OBJ) err(&c, "missing generator object (who produced this interpretation)");
    else { int k = 0; check_keys(&c, n, GEN); if (get_enum(&c, n, "kind", GENK, 4, &k, 1)) snprintf(L->gen_kind, sizeof L->gen_kind, "%s", GENK[k]);
           get_str(&c, n, "name", L->gen_name, sizeof L->gen_name, 1, 0); get_str(&c, n, "prompt_ref", L->gen_prompt_ref, sizeof L->gen_prompt_ref, 0, 0); get_str(&c, n, "note", L->gen_note, sizeof L->gen_note, 0, 0); }
    /* photos: referenced by name + hash only; the image itself is never required to load the layer */
    snprintf(c.path, sizeof c.path, "location");
    arr = get_arr(&c, root, "source_photos", BB3D_MAX_PHOTOS);
    if (!arr || arr->count < 1) err(&c, "\"source_photos\" must list 1..%d photos", BB3D_MAX_PHOTOS);
    else for (i = 0; i < arr->count; i++) {
        const bj_node *e = bj_child(&d, arr, i); bb3d_photo *ph = &L->photos[L->n_photos++]; float wv = 0;
        snprintf(c.path, sizeof c.path, "location.source_photos[%d]", i);
        if (e->type != BJ_OBJ) { err(&c, "must be an object"); continue; }
        check_keys(&c, e, PH);
        get_str(&c, e, "id", ph->id, sizeof ph->id, 1, 1);
        get_str(&c, e, "file", ph->file, sizeof ph->file, 1, 0);
        if (ph->file[0] && (!bb3d_safe_relpath(ph->file) || strchr(ph->file, '/') || strchr(ph->file, '\\'))) err(&c, "\"file\" must be a bare file name (no folders)");
        get_str(&c, e, "sha256", ph->sha256, sizeof ph->sha256, 1, 0);
        if (ph->sha256[0] && strlen(ph->sha256) != 64) err(&c, "\"sha256\" must be 64 lowercase hex characters");
        { size_t q; for (q = 0; q < strlen(ph->sha256); q++) if (!((ph->sha256[q] >= '0' && ph->sha256[q] <= '9') || (ph->sha256[q] >= 'a' && ph->sha256[q] <= 'f'))) { err(&c, "\"sha256\" must be lowercase hex"); break; } }
        if (get_num(&c, e, "width_px", &wv, 1, 20000, 0)) ph->width_px = (int)wv;
        if (get_num(&c, e, "height_px", &wv, 1, 20000, 0)) ph->height_px = (int)wv;
        get_str(&c, e, "rights", ph->rights, sizeof ph->rights, 1, 0);
        get_str(&c, e, "view", ph->view, sizeof ph->view, 0, 0);
    }
    /* scale */
    n = bj_get(&d, root, "scale"); snprintf(c.path, sizeof c.path, "location.scale");
    if (!n || n->type != BJ_OBJ) err(&c, "missing scale object (how metric size was set)");
    else { int k = 0; check_keys(&c, n, SC); if (get_enum(&c, n, "method", SCM, 2, &k, 1)) snprintf(L->scale_method, sizeof L->scale_method, "%s", SCM[k]);
           get_str(&c, n, "reference", L->scale_reference, sizeof L->scale_reference, 1, 0); get_prov_conf(&c, n, &L->scale_pv);
           if (k == 1 && L->scale_pv.prov != BB3D_PROV_USER_PROVIDED) err(&c, "method user_measurement needs provenance \"user_provided\""); }
    /* assessment */
    n = bj_get(&d, root, "assessment"); snprintf(c.path, sizeof c.path, "location.assessment");
    if (n) { if (n->type != BJ_OBJ) err(&c, "must be an object"); else { check_keys(&c, n, AS); get_text(&c, n, "summary", &L->summary, 1); get_text(&c, n, "materials", &L->materials, 0); get_text(&c, n, "lighting", &L->lighting, 0); } }
    /* room */
    n = bj_get(&d, root, "room"); snprintf(c.path, sizeof c.path, "location.room");
    if (!n || n->type != BJ_OBJ) err(&c, "missing room object");
    else {
        static const char *const RT[] = { "indoor", "outdoor" }; int t = 0; const bj_node *w;
        check_keys(&c, n, RM);
        if (get_enum(&c, n, "type", RT, 2, &t, 1)) s->room.indoor = t == 0;
        get_pv(&c, n, "width", &s->room.width, 0, 1, BB3D_ROOM_LIMIT, 1, &L->room_w);
        get_pv(&c, n, "depth", &s->room.depth, 0, 1, BB3D_ROOM_LIMIT, 1, &L->room_d);
        get_pv(&c, n, "height", &s->room.height, 0, 2, 20, s->room.indoor, &L->room_h);
        get_pv(&c, n, "floor_color", s->room.floor_color, 3, 0, 1, 0, &L->floor_c);
        get_pv(&c, n, "wall_color", s->room.wall_color, 3, 0, 1, 0, &L->wall_c);
        get_str(&c, n, "floor_material", L->floor_material, sizeof L->floor_material, 0, 0);
        get_str(&c, n, "wall_material", L->wall_material, sizeof L->wall_material, 0, 0);
        s->room.certainty = (L->room_w.prov == BB3D_PROV_USER_PROVIDED && L->room_d.prov == BB3D_PROV_USER_PROVIDED) ? BB3D_CERT_MEASURED : BB3D_CERT_ESTIMATED;
        w = get_arr(&c, n, "walls", 4);
        if (w) for (i = 0; i < w->count; i++) {
            const bj_node *x = bj_child(&d, w, i); int k = -1, q;
            if (x->type == BJ_STR) for (q = 0; q < 4; q++) if (!strcmp(x->str, WALLS[q])) k = q;
            if (k < 0) { err(&c, "walls[%d] must be north|south|east|west", i); continue; }
            if (k == 0) s->room.wall_north = 1; else if (k == 1) s->room.wall_south = 1; else if (k == 2) s->room.wall_east = 1; else s->room.wall_west = 1;
        }
    }
    /* observed objects */
    snprintf(c.path, sizeof c.path, "location");
    arr = get_arr(&c, root, "objects", BB3D_MAX_OBJECTS - 16);
    if (arr) for (i = 0; i < arr->count; i++) {
        const bj_node *e = bj_child(&d, arr, i); bb3d_object *o = &s->objects[s->n_objects++]; float yaw = 0;
        snprintf(c.path, sizeof c.path, "location.objects[%d]", i);
        o->scale[0] = o->scale[1] = o->scale[2] = 1; o->origin = 1;
        if (e->type != BJ_OBJ) { err(&c, "must be an object"); continue; }
        check_keys(&c, e, OB);
        get_str(&c, e, "id", o->id, sizeof o->id, 1, 1);
        get_str(&c, e, "asset", o->asset, sizeof o->asset, 1, 1);
        if (o->asset[0] && (!bb3d_asset_find(o->asset) || !strcmp(o->asset, "mannequin"))) err(&c, "\"asset\" = \"%s\" is not an allowed location asset (see the contract's asset list)", o->asset);
        get_str(&c, e, "label", o->label, sizeof o->label, 0, 0);
        get_pv(&c, e, "pos", o->pos, 3, -P, P, 1, &o->pv_pos);
        if (get_pv(&c, e, "yaw", &yaw, 0, -360, 360, 0, &o->pv_yaw)) o->rot[0] = yaw;
        get_pv(&c, e, "scale", o->scale, 3, 0.05f, 20, 0, &o->pv_scale);
        if (get_pv(&c, e, "color", o->color, 3, 0, 1, 0, &o->pv_color)) o->has_color = 1;
        get_str(&c, e, "material", o->material, sizeof o->material, 0, 0);
        get_str(&c, e, "note", o->note, sizeof o->note, 0, 0);
    }
    /* light sources seen in the photo (planning lights, origin = location, no stand drawn: the fixture is an object) */
    snprintf(c.path, sizeof c.path, "location");
    arr = get_arr(&c, root, "light_sources", BB3D_MAX_LOC_LIGHTS);
    if (arr) for (i = 0; i < arr->count; i++) {
        const bj_node *e = bj_child(&d, arr, i); bb3d_light *l = &s->lights[s->n_lights++]; int k = 0, t = 0;
        snprintf(c.path, sizeof c.path, "location.light_sources[%d]", i);
        l->origin = 1; l->role = BB3D_ROLE_PRACTICAL; l->enabled = 1; l->show_fixture = 0; l->intensity = 0.5f; l->color_temp_k = 4000; l->cone_deg = 90;
        if (e->type != BJ_OBJ) { err(&c, "must be an object"); continue; }
        check_keys(&c, e, LS);
        get_str(&c, e, "id", l->id, sizeof l->id, 1, 1);
        if (get_enum(&c, e, "kind", LSK, 5, &k, 1)) snprintf(l->kind, sizeof l->kind, "%s", LSK[k]);
        if (get_enum(&c, e, "type", LTYPE_N, BB3D_LIGHT_TYPE_COUNT, &t, 1)) l->type = (bb3d_light_type)t;
        if (k == 0) l->role = BB3D_ROLE_AMBIENT;
        get_pv(&c, e, "pos", l->pos, 3, -P, P, 1, &l->pv_pos);
        get_vec(&c, e, "target", l->target, 3, -P, P, 1);
        get_pv(&c, e, "intensity", &l->intensity, 0, 0, 10, 1, &l->pv_intensity);
        get_pv(&c, e, "color_temp_k", &l->color_temp_k, 0, 1800, 12000, 1, &l->pv_cct);
        get_vec(&c, e, "size", l->size, 2, 0, 3, 0);
    }
    /* estimated viewpoint of the (first) reference photo -> a camera so the plan can compare framing */
    n = bj_get(&d, root, "camera_estimate"); snprintf(c.path, sizeof c.path, "location.camera_estimate");
    if (n) {
        if (n->type != BJ_OBJ) err(&c, "must be an object");
        else {
            bb3d_camera *k = &s->cameras[s->n_cameras++]; char asp[16] = "3:2";
            memset(k, 0, sizeof *k); snprintf(k->id, BB3D_ID_LEN, "photo_view"); k->origin = 1; k->fov_v_deg = 50; k->aspect_w = 3; k->aspect_h = 2;
            check_keys(&c, n, CE);
            get_pv(&c, n, "pos", k->pos, 3, -P, P, 1, &k->pv_view);
            get_vec(&c, n, "target", k->target, 3, -P, P, 1);
            get_num(&c, n, "fov_v_deg", &k->fov_v_deg, 5, 120, 1);
            get_str(&c, n, "aspect", asp, sizeof asp, 0, 0);
            if (sscanf(asp, "%d:%d", &k->aspect_w, &k->aspect_h) != 2 || k->aspect_w < 1 || k->aspect_h < 1 || k->aspect_w > 32 || k->aspect_h > 32) { err(&c, "\"aspect\" must look like 3:2"); k->aspect_w = 3; k->aspect_h = 2; }
        }
    }
    /* walking paths (e.g. customer circulation in a shop) */
    snprintf(c.path, sizeof c.path, "location");
    arr = get_arr(&c, root, "walk_paths", BB3D_MAX_WALKPATHS);
    if (arr) for (i = 0; i < arr->count; i++) {
        const bj_node *e = bj_child(&d, arr, i), *pts; bb3d_walkpath *wp = &L->walk[L->n_walk++];
        snprintf(c.path, sizeof c.path, "location.walk_paths[%d]", i);
        if (e->type != BJ_OBJ) { err(&c, "must be an object"); continue; }
        check_keys(&c, e, WP);
        get_str(&c, e, "id", wp->id, sizeof wp->id, 1, 1);
        get_prov_conf(&c, e, &wp->pv);
        pts = get_arr(&c, e, "points", BB3D_MAX_WALKPTS);
        if (!pts || pts->count < 2) { err(&c, "\"points\" needs 2..%d [x, y] pairs", BB3D_MAX_WALKPTS); continue; }
        for (j = 0; j < pts->count; j++) {
            const bj_node *pt = bj_child(&d, pts, j), *a, *b;
            if (pt->type != BJ_ARR || pt->count != 2 || (a = bj_child(&d, pt, 0))->type != BJ_NUM || (b = bj_child(&d, pt, 1))->type != BJ_NUM || fabs(a->num) > P || fabs(b->num) > P) { err(&c, "points[%d] must be [x, y] within +-%g m", j, (double)P); continue; }
            wp->pts[wp->n][0] = (float)a->num; wp->pts[wp->n][1] = (float)b->num; wp->n++;
        }
    }
    /* explicit uncertainty: occluded / ambiguous areas become scene assumptions */
    arr = get_arr(&c, root, "uncertain", BB3D_MAX_UNCERTAIN);
    if (arr) for (i = 0; i < arr->count; i++) {
        const bj_node *e = bj_child(&d, arr, i); bb3d_uncertain *u = &L->uncertain[L->n_uncertain++];
        snprintf(c.path, sizeof c.path, "location.uncertain[%d]", i);
        if (e->type != BJ_OBJ) { err(&c, "must be an object"); continue; }
        check_keys(&c, e, UN);
        get_str(&c, e, "id", u->id, sizeof u->id, 1, 1);
        get_str(&c, e, "area", u->area, sizeof u->area, 1, 0);
        get_text(&c, e, "text", &u->text, 1);
        if (s->n_assumptions < BB3D_MAX_ASSUMPTIONS) {
            bb3d_assumption *a = &s->assumptions[s->n_assumptions++];
            snprintf(a->id, BB3D_ID_LEN, "loc_%.40s", u->id); snprintf(a->field, sizeof a->field, "location.%s", u->area); a->certainty = BB3D_CERT_UNKNOWN; a->text = u->text; a->origin = 1;
        }
    }
    bj_free(&d);
    L->present = 1;
    return errs && errs->n ? -1 : 0;
}
static int load_location_file(bb3d_scene *s, const char *full, const char *expect_sha, bb3d_errors *errs) {
    size_t n; char hex[65]; int r; char *txt;
    long long sz = bb3d_file_size(full);
    if (sz < 0) { verr(errs, "location: cannot read \"%s\"", full); return -1; }
    if (sz > (long long)BB3D_LOCATION_MAX_BYTES) { verr(errs, "location: file is %lld bytes, limit %u", sz, BB3D_LOCATION_MAX_BYTES); return -1; }
    txt = bb3d_read_file(full, &n, BB3D_LOCATION_MAX_BYTES);
    if (!txt) { verr(errs, "location: cannot read \"%s\"", full); return -1; }
    bb3d_sha256(txt, n, hex);
    if (expect_sha && strcmp(hex, expect_sha)) { verr(errs, "location: sha256 mismatch for \"%s\" (file changed since the shot plan referenced it)", full); free(txt); return -1; }
    r = parse_location(s, txt, n, errs);
    free(txt);
    snprintf(s->loc.sha256, sizeof s->loc.sha256, "%s", hex);
    snprintf(s->loc.path, sizeof s->loc.path, "%s", full);
    return r;
}

/* ---- writing the layer back (canonical; reflects edits made in the Lab) */
static void w_pvnum(bj_writer *w, const char *key, float v, const bb3d_pv *pv) {
    bjw_obj_begin(w, key); bjw_num(w, "value", v); bjw_str(w, "provenance", PROV_N[pv->prov < BB3D_PROV_COUNT ? pv->prov : 3]); bjw_num(w, "confidence", pv->conf); bjw_obj_end(w);
}
static void w_pvvec(bj_writer *w, const char *key, const float *v, const bb3d_pv *pv) {
    bjw_obj_begin(w, key); bjw_vec3(w, "value", v); bjw_str(w, "provenance", PROV_N[pv->prov < BB3D_PROV_COUNT ? pv->prov : 3]); bjw_num(w, "confidence", pv->conf); bjw_obj_end(w);
}
static void w_text2(bj_writer *w, const char *key, const bb3d_text *t) { bjw_obj_begin(w, key); if (t->fa[0]) bjw_str(w, "fa", t->fa); bjw_str(w, "en", t->en); bjw_obj_end(w); }
char *bb3d_location_to_json(const bb3d_scene *s) {
    const bb3d_location *L = &s->loc; bj_writer w; int i, j;
    if (!L->present) return NULL;
    bjw_init(&w); bjw_obj_begin(&w, NULL);
    bjw_str(&w, "schema", BB3D_LOCATION_SCHEMA_NAME); bjw_int(&w, "schema_version", BB3D_LOCATION_SCHEMA_VERSION);
    bjw_str(&w, "location_id", L->id); bjw_int(&w, "revision", L->revision); w_text2(&w, "title", &L->title);
    bjw_str(&w, "units", "m"); bjw_str(&w, "up_axis", "z"); bjw_str(&w, "handedness", "right"); bjw_str(&w, "forward_axis", "+y");
    bjw_obj_begin(&w, "generator"); bjw_str(&w, "kind", L->gen_kind); bjw_str(&w, "name", L->gen_name); if (L->gen_prompt_ref[0]) bjw_str(&w, "prompt_ref", L->gen_prompt_ref); if (L->gen_note[0]) bjw_str(&w, "note", L->gen_note); bjw_obj_end(&w);
    bjw_arr_begin(&w, "source_photos");
    for (i = 0; i < L->n_photos; i++) { const bb3d_photo *p = &L->photos[i]; bjw_obj_begin(&w, NULL); bjw_str(&w, "id", p->id); bjw_str(&w, "file", p->file); bjw_str(&w, "sha256", p->sha256);
        if (p->width_px) bjw_int(&w, "width_px", p->width_px); if (p->height_px) bjw_int(&w, "height_px", p->height_px); bjw_str(&w, "rights", p->rights); if (p->view[0]) bjw_str(&w, "view", p->view); bjw_obj_end(&w); }
    bjw_arr_end(&w);
    bjw_obj_begin(&w, "scale"); bjw_str(&w, "method", L->scale_method); bjw_str(&w, "reference", L->scale_reference); bjw_str(&w, "provenance", PROV_N[L->scale_pv.prov]); bjw_num(&w, "confidence", L->scale_pv.conf); bjw_obj_end(&w);
    for (i = 0; i < s->n_cameras; i++) if (s->cameras[i].origin) {
        const bb3d_camera *k = &s->cameras[i]; char asp[16];
        bjw_obj_begin(&w, "camera_estimate"); w_pvvec(&w, "pos", k->pos, &k->pv_view); bjw_vec3(&w, "target", k->target); bjw_num(&w, "fov_v_deg", k->fov_v_deg);
        snprintf(asp, sizeof asp, "%d:%d", k->aspect_w, k->aspect_h); bjw_str(&w, "aspect", asp); bjw_obj_end(&w); break;
    }
    if (L->summary.en[0]) { bjw_obj_begin(&w, "assessment"); w_text2(&w, "summary", &L->summary); if (L->materials.en[0]) w_text2(&w, "materials", &L->materials); if (L->lighting.en[0]) w_text2(&w, "lighting", &L->lighting); bjw_obj_end(&w); }
    bjw_obj_begin(&w, "room");
    bjw_str(&w, "type", s->room.indoor ? "indoor" : "outdoor");
    w_pvnum(&w, "width", s->room.width, &L->room_w); w_pvnum(&w, "depth", s->room.depth, &L->room_d); if (s->room.indoor) w_pvnum(&w, "height", s->room.height, &L->room_h);
    bjw_arr_begin(&w, "walls");
    if (s->room.wall_north) bjw_str(&w, NULL, "north"); if (s->room.wall_south) bjw_str(&w, NULL, "south");
    if (s->room.wall_east) bjw_str(&w, NULL, "east"); if (s->room.wall_west) bjw_str(&w, NULL, "west");
    bjw_arr_end(&w);
    if (L->floor_c.set) w_pvvec(&w, "floor_color", s->room.floor_color, &L->floor_c);
    if (L->wall_c.set) w_pvvec(&w, "wall_color", s->room.wall_color, &L->wall_c);
    if (L->floor_material[0]) bjw_str(&w, "floor_material", L->floor_material);
    if (L->wall_material[0]) bjw_str(&w, "wall_material", L->wall_material);
    bjw_obj_end(&w);
    bjw_arr_begin(&w, "objects");
    for (i = 0; i < s->n_objects; i++) if (s->objects[i].origin) {
        const bb3d_object *o = &s->objects[i];
        bjw_obj_begin(&w, NULL); bjw_str(&w, "id", o->id); bjw_str(&w, "asset", o->asset); if (o->label[0]) bjw_str(&w, "label", o->label);
        w_pvvec(&w, "pos", o->pos, &o->pv_pos);
        if (o->pv_yaw.set || o->rot[0] != 0) w_pvnum(&w, "yaw", o->rot[0], &o->pv_yaw);
        if (o->pv_scale.set || o->scale[0] != 1 || o->scale[1] != 1 || o->scale[2] != 1) w_pvvec(&w, "scale", o->scale, &o->pv_scale);
        if (o->has_color) w_pvvec(&w, "color", o->color, &o->pv_color);
        if (o->material[0]) bjw_str(&w, "material", o->material); if (o->note[0]) bjw_str(&w, "note", o->note);
        bjw_obj_end(&w);
    }
    bjw_arr_end(&w);
    bjw_arr_begin(&w, "light_sources");
    for (i = 0; i < s->n_lights; i++) if (s->lights[i].origin) {
        const bb3d_light *l = &s->lights[i];
        bjw_obj_begin(&w, NULL); bjw_str(&w, "id", l->id); bjw_str(&w, "kind", l->kind); bjw_str(&w, "type", bb3d_light_type_name(l->type));
        w_pvvec(&w, "pos", l->pos, &l->pv_pos); bjw_vec3(&w, "target", l->target);
        w_pvnum(&w, "intensity", l->intensity, &l->pv_intensity); w_pvnum(&w, "color_temp_k", l->color_temp_k, &l->pv_cct);
        if (l->size[0] > 0 || l->size[1] > 0) { bjw_arr_begin(&w, "size"); bjw_num(&w, NULL, l->size[0]); bjw_num(&w, NULL, l->size[1]); bjw_arr_end(&w); }
        bjw_obj_end(&w);
    }
    bjw_arr_end(&w);
    if (L->n_walk) {
        bjw_arr_begin(&w, "walk_paths");
        for (i = 0; i < L->n_walk; i++) { const bb3d_walkpath *p = &L->walk[i]; bjw_obj_begin(&w, NULL); bjw_str(&w, "id", p->id); bjw_arr_begin(&w, "points");
            for (j = 0; j < p->n; j++) { bjw_arr_begin(&w, NULL); bjw_num(&w, NULL, p->pts[j][0]); bjw_num(&w, NULL, p->pts[j][1]); bjw_arr_end(&w); }
            bjw_arr_end(&w); bjw_str(&w, "provenance", PROV_N[p->pv.prov]); bjw_num(&w, "confidence", p->pv.conf); bjw_obj_end(&w); }
        bjw_arr_end(&w);
    }
    bjw_arr_begin(&w, "uncertain");
    for (i = 0; i < L->n_uncertain; i++) { const bb3d_uncertain *u = &L->uncertain[i]; bjw_obj_begin(&w, NULL); bjw_str(&w, "id", u->id); bjw_str(&w, "area", u->area); w_text2(&w, "text", &u->text); bjw_obj_end(&w); }
    bjw_arr_end(&w);
    bjw_obj_end(&w);
    if (w.failed) { bjw_free(&w); return NULL; }
    return w.buf;
}
int bb3d_scene_save_layers(bb3d_scene *s, const char *plan_path) {
    char dir[600], lp[800], name[160], hex[65]; char *lj;
    if (!s->loc.present) return bb3d_scene_save(s, plan_path);
    lj = bb3d_location_to_json(s);
    if (!lj) return -1;
    bb3d_dirname(dir, sizeof dir, plan_path);
    snprintf(name, sizeof name, "%.60s_r%d.location.json", s->loc.id, s->loc.revision);
    bb3d_join(lp, sizeof lp, dir, name);
    if (bb3d_write_file(lp, lj, strlen(lj))) { free(lj); return -1; }
    bb3d_sha256(lj, strlen(lj), hex); free(lj);
    snprintf(s->loc.file, sizeof s->loc.file, "%s", name); snprintf(s->loc.sha256, sizeof s->loc.sha256, "%s", hex); snprintf(s->loc.path, sizeof s->loc.path, "%s", lp);
    return bb3d_scene_save(s, plan_path);
}

/* ---- deterministic starter plan for an imported bare location */
typedef struct { float x0, y0, x1, y1; } rect2;
static int footprint(const bb3d_object *o, rect2 *r) {
    const bb3d_asset_info *ai = bb3d_asset_find(o->asset); float hx, hy, c, sn, ex, ey;
    if (!ai) return 0;
    if (o->pos[2] > 1.2f || ai->nominal_size[2] * o->scale[2] < 0.05f) return 0;     /* hanging / flat things do not block the floor */
    if (!strcmp(o->asset, "rug") || !strcmp(o->asset, "window") || !strcmp(o->asset, "picture_frame") || !strcmp(o->asset, "wall_panel")) return 0;
    hx = ai->nominal_size[0] * o->scale[0] * 0.5f; hy = ai->nominal_size[1] * o->scale[1] * 0.5f;
    c = fabsf(cosf(BB3D_DEG2RAD(o->rot[0]))); sn = fabsf(sinf(BB3D_DEG2RAD(o->rot[0])));
    ex = hx * c + hy * sn; ey = hx * sn + hy * c;
    r->x0 = o->pos[0] - ex; r->x1 = o->pos[0] + ex; r->y0 = o->pos[1] - ey; r->y1 = o->pos[1] + ey; return 1;
}
static float clearance(const bb3d_scene *s, float x, float y) {
    float best = 99; int i; rect2 r;
    for (i = 0; i < s->n_objects; i++) if (footprint(&s->objects[i], &r)) {
        float dx = fmaxf(fmaxf(r.x0 - x, 0), x - r.x1), dy = fmaxf(fmaxf(r.y0 - y, 0), y - r.y1), d = sqrtf(dx * dx + dy * dy);
        if (d < best) best = d;
    }
    return best;
}
int bb3d_plan_starter(bb3d_scene *s) {
    float hw = s->room.width * 0.5f, hd = s->room.depth * 0.5f, best = -1e9f, bp[2] = {0, 0}, bdir[2] = {0, -1};
    int gx, gy, dk; static const float DIRS[4][2] = { {0, -1}, {0, 1}, {1, 0}, {-1, 0} };
    if (s->n_actors || s->n_shots) return -1;
    if (s->n_actors >= BB3D_MAX_ACTORS || s->n_cameras + 1 > BB3D_MAX_CAMERAS || s->n_lights + 1 > BB3D_MAX_LIGHTS || s->n_shots + 3 > BB3D_MAX_SHOTS) return -1;
    /* presenter: a free floor spot with a free line toward the open side for a ~2.2 m camera distance */
    for (gy = 0; gy <= 24; gy++) for (gx = 0; gx <= 24; gx++) for (dk = 0; dk < 4; dk++) {
        float x = -hw + 0.6f + (s->room.width - 1.2f) * (float)gx / 24.0f, y = -hd + 0.6f + (s->room.depth - 1.2f) * (float)gy / 24.0f;
        float cx = x + DIRS[dk][0] * 2.2f, cy = y + DIRS[dk][1] * 2.2f, cp = clearance(s, x, y), cc = clearance(s, cx, cy), cm = clearance(s, (x + cx) * 0.5f, (y + cy) * 0.5f), score;
        if (s->room.width < 1.2f || s->room.depth < 1.2f) continue;
        if (fabsf(cx) > hw - 0.3f || fabsf(cy) > hd - 0.3f) continue;
        if (cp < 0.45f || cc < 0.35f || cm < 0.25f) continue;
        score = -0.6f * sqrtf(x * x + y * y) + fminf(cp, 1.2f) + 0.5f * fminf(cc, 1.0f) + (dk == 0 ? 0.4f : 0) - 0.001f * (float)(gx + gy * 25);
        if (score > best) { best = score; bp[0] = x; bp[1] = y; bdir[0] = DIRS[dk][0]; bdir[1] = DIRS[dk][1]; }
    }
    if (best < -1e8f) { bp[0] = 0; bp[1] = 0; bdir[0] = 0; bdir[1] = -1; }
    {
        bb3d_actor *a = &s->actors[s->n_actors++]; bb3d_camera *k = &s->cameras[s->n_cameras++]; bb3d_light *l = &s->lights[s->n_lights++]; int i;
        float cx = bp[0] + bdir[0] * 2.2f, cy = bp[1] + bdir[1] * 2.2f;
        memset(a, 0, sizeof *a); snprintf(a->id, BB3D_ID_LEN, "presenter"); strcpy(a->asset, "mannequin");
        a->pos[0] = bp[0]; a->pos[1] = bp[1]; a->height = 1.72f; a->pose = BB3D_POSE_TALKING; a->color[0] = 0.33f; a->color[1] = 0.45f; a->color[2] = 0.62f;
        a->yaw = BB3D_RAD2DEG(atan2f(-bdir[0], bdir[1]));
        memset(k, 0, sizeof *k); snprintf(k->id, BB3D_ID_LEN, "phone_cam"); strcpy(k->body, "phone_on_tripod");
        k->pos[0] = cx; k->pos[1] = cy; k->pos[2] = 1.45f; k->target[0] = bp[0]; k->target[1] = bp[1]; k->target[2] = 1.4f; k->fov_v_deg = 62; k->aspect_w = 9; k->aspect_h = 16;
        memset(l, 0, sizeof *l); snprintf(l->id, BB3D_ID_LEN, "ring_key"); l->type = BB3D_LIGHT_RING; l->role = BB3D_ROLE_KEY;
        l->pos[0] = cx - bdir[1] * 0.35f + bdir[0] * 0.1f; l->pos[1] = cy + bdir[0] * 0.35f + bdir[1] * 0.1f; l->pos[2] = 1.6f;
        l->target[0] = bp[0]; l->target[1] = bp[1]; l->target[2] = 1.5f; l->intensity = 1.2f; l->color_temp_k = 5600; l->size[0] = 0.46f; l->cone_deg = 80; l->enabled = 1; l->show_fixture = 1;
        for (i = 0; i < 3; i++) {
            static const char *ID[3] = { "s1_wide", "s2_medium", "s3_closeup" }, *EN[3] = { "Wide: presenter in the space", "Medium: talking to camera", "Close-up: key line" };
            static const char *FA[3] = { "نمای باز: مجری در فضا", "نمای متوسط: صحبت رو به دوربین", "نمای نزدیک: جمله کلیدی" };
            bb3d_shot *sh = &s->shots[s->n_shots++];
            memset(sh, 0, sizeof *sh); snprintf(sh->id, BB3D_ID_LEN, "%s", ID[i]); snprintf(sh->camera, BB3D_ID_LEN, "phone_cam"); snprintf(sh->subject, BB3D_ID_LEN, "presenter");
            snprintf(sh->name.en, sizeof sh->name.en, "%s", EN[i]); snprintf(sh->name.fa, sizeof sh->name.fa, "%s", FA[i]);
            sh->framing = (bb3d_framing)(BB3D_FRAMING_WIDE + i); sh->duration_s = i == 1 ? 6 : 4;
            if (i == 2) { sh->move.type = BB3D_MOVE_PUSH_IN; sh->move.amount = 0.2f; }
        }
        for (i = 0; i < 3; i++) bb3d_apply_framing(s, s->n_shots - 3 + i, (bb3d_framing)(BB3D_FRAMING_WIDE + i));
        if (s->n_assumptions < BB3D_MAX_ASSUMPTIONS) {
            bb3d_assumption *as = &s->assumptions[s->n_assumptions++]; memset(as, 0, sizeof *as);
            snprintf(as->id, BB3D_ID_LEN, "starter_plan"); snprintf(as->field, sizeof as->field, "actors,cameras,lights,shots"); as->certainty = BB3D_CERT_ESTIMATED;
            snprintf(as->text.en, sizeof as->text.en, "Starter shot plan placed automatically on free floor space; edit presenter, camera and light freely.");
            snprintf(as->text.fa, sizeof as->text.fa, "برنامه نمای اولیه به‌طور خودکار در فضای خالی چیده شده؛ مجری، دوربین و نور قابل ویرایش‌اند.");
        }
    }
    return 0;
}
int bb3d_location_import(bb3d_scene *s, const char *path, bb3d_errors *errs) {
    const char *b = strrchr(path, '/'), *b2 = strrchr(path, '\\');
    if (errs) errs->n = 0;
    bb3d_scene_init(s);
    s->room.wall_north = s->room.wall_south = s->room.wall_east = s->room.wall_west = 0;
    if (load_location_file(s, path, NULL, errs)) return -1;
    if (b2 > b) b = b2;
    snprintf(s->loc.file, sizeof s->loc.file, "%s", b ? b + 1 : path);
    snprintf(s->scene_id, BB3D_ID_LEN, "%.30s-plan", s->loc.id); snprintf(s->content_id, BB3D_ID_LEN, "imported-location");
    snprintf(s->provenance, BB3D_ID_LEN, "location-import"); s->revision = 1;
    s->title = s->loc.title;
    if (bb3d_plan_starter(s)) { verr(errs, "could not place a starter shot plan in this location"); return -1; }
    return bb3d_scene_validate(s, errs);
}

int bb3d_scene_from_json(bb3d_scene *s, const char *json, size_t len, const char *base_dir, bb3d_errors *errs) {
    bj_doc d; bj_limits lim; pctx c; const bj_node *root, *n, *arr; int i, j, iv = 0; float fv;
    char tmp[64];
    static const char *const TOP[] = { "schema", "schema_version", "scene_id", "content_id", "script_ref", "revision", "parent_revision", "provenance",
        "title", "units", "up_axis", "handedness", "forward_axis", "room", "location", "objects", "actors", "lights", "cameras", "shots", "assumptions", "imports", NULL };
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

    /* location layer reference (room + observed environment come from it) */
    n = bj_get(&d, root, "location");
    if (n) {
        static const char *const LREF[] = { "file", "sha256", NULL };
        setpath(&c, "location");
        if (n->type != BJ_OBJ) err(&c, "must be an object {\"file\", \"sha256\"}");
        else {
            check_keys(&c, n, LREF);
            get_str(&c, n, "file", s->loc.file, sizeof s->loc.file, 1, 0);
            get_str(&c, n, "sha256", s->loc.sha256, sizeof s->loc.sha256, 1, 0);
            if (bj_get(&d, root, "room")) err(&c, "a plan that references a location layer must not also define \"room\"");
            if (s->loc.file[0]) {
                size_t fl = strlen(s->loc.file);
                if (!bb3d_safe_relpath(s->loc.file) || fl < 15 || strcmp(s->loc.file + fl - 14, ".location.json")) err(&c, "\"file\" must be a safe relative path to a .location.json next to the plan");
                else if (!base_dir) err(&c, "location layers are not allowed for scenes loaded from memory");
                else if (!errs || errs->n == 0) {
                    char full[800], file[128], sha[65];
                    snprintf(file, sizeof file, "%s", s->loc.file); snprintf(sha, sizeof sha, "%s", s->loc.sha256);
                    bb3d_join(full, sizeof full, base_dir, file);
                    s->room.wall_north = s->room.wall_south = s->room.wall_east = s->room.wall_west = 0;
                    load_location_file(s, full, sha, errs);
                    snprintf(s->loc.file, sizeof s->loc.file, "%s", file);
                }
            }
        }
    }
    /* room */
    n = bj_get(&d, root, "room");
    setpath(&c, "room");
    if (bj_get(&d, root, "location")) { /* room comes from the location layer */ }
    else if (!n || n->type != BJ_OBJ) err(&c, "missing room object");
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
    arr = get_arr(&c, root, "objects", BB3D_MAX_OBJECTS - s->n_objects);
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
    arr = get_arr(&c, root, "lights", BB3D_MAX_LIGHTS - s->n_lights);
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
    arr = get_arr(&c, root, "cameras", BB3D_MAX_CAMERAS - s->n_cameras);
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
        else if (!strcmp(asp, "3:2")) { k->aspect_w = 3; k->aspect_h = 2; }
        else err(&c, "\"aspect\" must be 9:16, 16:9, 4:5, 1:1 or 3:2");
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
    arr = get_arr(&c, root, "assumptions", BB3D_MAX_ASSUMPTIONS - s->n_assumptions);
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
        } else if (!strncmp(o->asset, "pack:", 5)) {
            if (bb3d_pack_ref_parse(o->asset, NULL, 64, NULL, 32)) verr(errs, "objects[%d] (\"%s\"): malformed pack reference \"%s\" (pack:<model>@<x.y.z>)", i, o->id, o->asset);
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
    if (s->loc.present) { bjw_obj_begin(w, "location"); bjw_str(w, "file", s->loc.file); bjw_str(w, "sha256", s->loc.sha256); bjw_obj_end(w); }
    else {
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
    }
    bjw_arr_begin(w, "objects"); for (i = 0; i < s->n_objects; i++) if (!s->objects[i].origin) w_object(w, &s->objects[i]); bjw_arr_end(w);
    bjw_arr_begin(w, "actors"); for (i = 0; i < s->n_actors; i++) w_actor(w, &s->actors[i]); bjw_arr_end(w);
    bjw_arr_begin(w, "lights"); for (i = 0; i < s->n_lights; i++) if (!s->lights[i].origin) w_light(w, &s->lights[i]); bjw_arr_end(w);
    bjw_arr_begin(w, "cameras"); for (i = 0; i < s->n_cameras; i++) if (!s->cameras[i].origin) w_camera(w, &s->cameras[i]); bjw_arr_end(w);
    bjw_arr_begin(w, "shots"); for (i = 0; i < s->n_shots; i++) w_shot(w, &s->shots[i]); bjw_arr_end(w);
    bjw_arr_begin(w, "assumptions");
    for (i = 0; i < s->n_assumptions; i++) {
        const bb3d_assumption *a = &s->assumptions[i];
        if (a->origin) continue;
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
uint64_t bb3d_scene_hash(const bb3d_scene *s) {
    char *j = bb3d_scene_to_json(s), *l = bb3d_location_to_json(s); uint64_t h = j ? bb3d_fnv1a(j, strlen(j), 0) : 0;
    if (l) h = bb3d_fnv1a(l, strlen(l), h);     /* plan + (possibly edited) location layer */
    free(j); free(l); return h;
}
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
