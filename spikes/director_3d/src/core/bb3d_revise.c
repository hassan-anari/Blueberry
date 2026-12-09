#include "bb3d_revise.h"
#include "bb3d_json.h"
#include "bb3d_sys.h"
#include "bb3d_math.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

static void e(bb3d_errors *er, const char *fmt, ...) { va_list ap; if (!er || er->n >= BB3D_MAX_ERRORS) return; va_start(ap, fmt); vsnprintf(er->msg[er->n++], 200, fmt, ap); va_end(ap); }
static const char *sget(const bj_doc *d, const bj_node *o, const char *k) { const bj_node *n = bj_get(d, o, k); return n && n->type == BJ_STR ? n->str : NULL; }
static void cp(char *dst, size_t cap, const char *src) { snprintf(dst, cap, "%s", src ? src : ""); }
static void text(const bj_doc *d, const bj_node *o, const char *k, bb3d_text *t) {
    const bj_node *n = bj_get(d, o, k);
    if (!n || n->type != BJ_OBJ) return;
    cp(t->fa, sizeof t->fa, sget(d, n, "fa")); cp(t->en, sizeof t->en, sget(d, n, "en"));
}
static int load_doc(bj_doc *d, const char *path, bb3d_errors *errs) {
    size_t n; char *txt = bb3d_read_file(path, &n, 1u << 20); int r;
    if (!txt) { e(errs, "cannot read %s", path); return -1; }
    r = bj_parse(d, txt, n, NULL);
    free(txt);
    if (r) { e(errs, "%s: %s", path, d->error); bj_free(d); }
    return r;
}
int bb3d_script_load(bb3d_script *sc, const char *path, bb3d_errors *errs) {
    bj_doc d; const bj_node *r, *a; int i; const char *k;
    memset(sc, 0, sizeof *sc); if (errs) errs->n = 0;
    if (load_doc(&d, path, errs)) return -1;
    r = bj_root(&d);
    k = sget(&d, r, "kind");
    if (!k || strcmp(k, "blueberry.approved_script")) e(errs, "kind must be blueberry.approved_script");
    cp(sc->content_id, sizeof sc->content_id, sget(&d, r, "content_id")); cp(sc->script_id, sizeof sc->script_id, sget(&d, r, "script_id"));
    cp(sc->status, sizeof sc->status, sget(&d, r, "status"));
    if (strcmp(sc->status, "approved")) e(errs, "script status is \"%s\", expected \"approved\"", sc->status);
    text(&d, r, "title", &sc->title);
    a = bj_get(&d, r, "shots");
    if (!a || a->type != BJ_ARR || a->count > BB3D_MAX_SCRIPT_SHOTS) e(errs, "shots must be an array (max %d)", BB3D_MAX_SCRIPT_SHOTS);
    else for (i = 0; i < a->count; i++) {
        const bj_node *s = bj_child(&d, a, i), *du = bj_get(&d, s, "duration_s");
        cp(sc->shots[i].id, sizeof sc->shots[i].id, sget(&d, s, "id"));
        text(&d, s, "description", &sc->shots[i].description);
        sc->shots[i].duration_s = du && du->type == BJ_NUM ? (float)du->num : 0;
        sc->n_shots++;
    }
    bj_free(&d);
    return errs && errs->n ? -1 : 0;
}
int bb3d_script_check(const bb3d_script *sc, const bb3d_scene *s, bb3d_errors *errs) {
    int i, before = errs ? errs->n : 0;
    if (strcmp(sc->content_id, s->content_id)) e(errs, "scene content_id %s does not match approved script %s", s->content_id, sc->content_id);
    if (strcmp(sc->script_id, s->script_ref)) e(errs, "scene script_ref %s does not match approved script %s", s->script_ref, sc->script_id);
    for (i = 0; i < sc->n_shots; i++) if (bb3d_find_shot(s, sc->shots[i].id) < 0) e(errs, "approved shot %s has no scene shot", sc->shots[i].id);
    for (i = 0; i < s->n_shots; i++) { int j, f = 0; for (j = 0; j < sc->n_shots; j++) if (!strcmp(sc->shots[j].id, s->shots[i].id)) f = 1; if (!f) e(errs, "scene shot %s is not in the approved script", s->shots[i].id); }
    return errs && errs->n > before ? -1 : 0;
}
int bb3d_constraint_load(bb3d_constraint *c, const char *path, bb3d_errors *errs) {
    bj_doc d; const bj_node *r, *eq, *lt, *br, *n; int i, t; const char *k;
    static const char *LT[] = { "softbox", "ring", "spot", "point", "sun", "panel" };
    memset(c, 0, sizeof *c); if (errs) errs->n = 0;
    if (load_doc(&d, path, errs)) return -1;
    r = bj_root(&d);
    k = sget(&d, r, "kind");
    if (!k || strcmp(k, "blueberry.director3d.constraint_update")) e(errs, "kind must be blueberry.director3d.constraint_update");
    cp(c->scene_id, sizeof c->scene_id, sget(&d, r, "scene_id"));
    n = bj_get(&d, r, "base_revision"); c->base_revision = n && n->type == BJ_NUM ? (int)n->num : 0;
    text(&d, r, "reason", &c->reason);
    eq = bj_get(&d, r, "equipment");
    if (eq && eq->type == BJ_OBJ) {
        lt = bj_get(&d, eq, "lights");
        if (lt && lt->type == BJ_ARR) for (i = 0; i < lt->count && i < BB3D_LIGHT_TYPE_COUNT; i++) {
            const bj_node *x = bj_child(&d, lt, i), *cn = bj_get(&d, x, "count"); const char *ty = sget(&d, x, "type"); int f = -1;
            for (t = 0; ty && t < 6; t++) if (!strcmp(ty, LT[t])) f = t;
            if (f < 0) { e(errs, "equipment.lights[%d].type unknown", i); continue; }
            c->light_types[c->n_light_types] = (bb3d_light_type)f;
            c->light_counts[c->n_light_types] = cn && cn->type == BJ_NUM && cn->num >= 0 && cn->num <= 12 ? (int)cn->num : 1;
            c->n_light_types++;
        }
        br = bj_get(&d, eq, "camera");
        if (br && br->type == BJ_OBJ) {
            const bj_node *mm = bj_get(&d, br, "focal_equiv_mm");
            cp(c->camera_body, sizeof c->camera_body, sget(&d, br, "body"));
            if (mm && mm->type == BJ_NUM && mm->num >= 8 && mm->num <= 400) c->camera_focal_equiv_mm = (float)mm->num;
        }
    }
    bj_free(&d);
    return errs && errs->n ? -1 : 0;
}

static void logf_(bb3d_revision_report *r, const char *fmt, ...) { va_list ap; if (r->n_log >= 24) return; va_start(ap, fmt); vsnprintf(r->log[r->n_log++], 160, fmt, ap); va_end(ap); }

int bb3d_apply_constraint(const bb3d_scene *in, const bb3d_constraint *c, bb3d_scene *out, bb3d_revision_report *rep, bb3d_errors *errs) {
    int i, j, t, keep[BB3D_MAX_LIGHTS], used[BB3D_LIGHT_TYPE_COUNT]; char removed[BB3D_MAX_LIGHTS][BB3D_ID_LEN]; int n_removed = 0;
    char new_key[BB3D_ID_LEN] = "";
    memset(rep, 0, sizeof *rep);
    if (strcmp(in->scene_id, c->scene_id)) { e(errs, "constraint is for scene %s, not %s", c->scene_id, in->scene_id); return -1; }
    if (c->base_revision != in->revision) { e(errs, "constraint expects base revision %d, scene is at %d", c->base_revision, in->revision); return -1; }
    *out = *in;
    out->revision = in->revision + 1; out->parent_revision = in->revision;
    snprintf(out->provenance, sizeof out->provenance, "simulated-ai-revision");
    /* lights: keep only what the creator has, by role priority (key > fill > back > others) */
    if (c->n_light_types > 0) {
        memset(used, 0, sizeof used);
        for (i = 0; i < in->n_lights; i++) keep[i] = 0;
        for (t = 0; t < BB3D_ROLE_COUNT; t++) for (i = 0; i < in->n_lights; i++) {
            const bb3d_light *l = &in->lights[i]; int ok = -1;
            if (l->origin) { keep[i] = 1; continue; }    /* light observed in the location (window, pendant): environment, not equipment */
            if ((int)l->role != t) continue;
            for (j = 0; j < c->n_light_types; j++) if (c->light_types[j] == l->type && used[l->type] < c->light_counts[j]) ok = j;
            if (ok >= 0) { keep[i] = 1; used[l->type]++; }
        }
        out->n_lights = 0;
        for (i = 0; i < in->n_lights; i++) {
            if (keep[i]) out->lights[out->n_lights++] = in->lights[i];
            else { snprintf(removed[n_removed++], BB3D_ID_LEN, "%s", in->lights[i].id); logf_(rep, "removed light %s (%s, not in available equipment)", in->lights[i].id, bb3d_light_type_name(in->lights[i].type)); }
        }
        /* add the available lights that the scene does not have yet, placed by rule */
        for (j = 0; j < c->n_light_types; j++) while (used[c->light_types[j]] < c->light_counts[j] && out->n_lights < BB3D_MAX_LIGHTS) {
            bb3d_light *l = &out->lights[out->n_lights]; const bb3d_shot *s0 = in->n_shots ? &in->shots[0] : NULL; int ci = s0 ? bb3d_find_camera(in, s0->camera) : -1;
            float sp[3] = {0, 0, 1.5f};
            memset(l, 0, sizeof *l);
            l->type = c->light_types[j]; l->intensity = 1.0f; l->color_temp_k = 5600; l->enabled = 1; l->show_fixture = 1;
            if (s0 && s0->subject[0]) bb3d_subject_point(in, s0->subject, sp);
            if (l->type == BB3D_LIGHT_RING && ci >= 0) {
                /* ring light mounted around the phone/camera lens: the classic single-light creator setup */
                const bb3d_camera *cam = &in->cameras[ci]; v3 p = v3make(cam->pos[0], cam->pos[1], cam->pos[2]), tg = v3make(sp[0], sp[1], sp[2]);
                v3 d = v3norm(v3sub(tg, p)); v3 q = v3add(p, v3scale(d, 0.03f));
                l->pos[0] = q.x; l->pos[1] = q.y; l->pos[2] = q.z; l->target[0] = tg.x; l->target[1] = tg.y; l->target[2] = tg.z;
                l->size[0] = l->size[1] = 0.46f; l->cone_deg = 80; l->role = BB3D_ROLE_KEY;
            } else {
                l->pos[0] = sp[0] + 1.2f; l->pos[1] = sp[1] - 1.2f; l->pos[2] = 1.9f; memcpy(l->target, sp, sizeof sp);
                l->size[0] = 0.6f; l->size[1] = 0.9f; l->cone_deg = 70; l->role = BB3D_ROLE_KEY;
            }
            for (t = 1; t < 100; t++) {
                snprintf(l->id, sizeof l->id, "%s_%d", l->type == BB3D_LIGHT_RING ? "ring" : bb3d_light_type_name(l->type), t);
                if (bb3d_find_light(out, l->id) < 0 && bb3d_find_object(out, l->id) < 0 && bb3d_find_actor(out, l->id) < 0 && bb3d_find_camera(out, l->id) < 0 && bb3d_find_shot(out, l->id) < 0) break;
            }
            if (!new_key[0]) snprintf(new_key, sizeof new_key, "%s", l->id);
            logf_(rep, "added light %s (%s, role %s) at (%.2f, %.2f, %.2f)", l->id, bb3d_light_type_name(l->type), bb3d_light_role_name(l->role), (double)l->pos[0], (double)l->pos[1], (double)l->pos[2]);
            out->n_lights++; used[c->light_types[j]]++;
        }
        /* shot light lists: drop removed ids, use the new light where a shot lost its lights */
        for (i = 0; i < out->n_shots; i++) {
            bb3d_shot *sh = &out->shots[i]; int lost = 0, n = 0;
            for (j = 0; j < sh->n_lights; j++) {
                int k, gone = 0; for (k = 0; k < n_removed; k++) if (!strcmp(sh->lights[j], removed[k])) gone = 1;
                if (gone) lost++; else { if (n != j) memcpy(sh->lights[n], sh->lights[j], BB3D_ID_LEN); n++; }
            }
            sh->n_lights = n;
            if (lost && new_key[0] && n < BB3D_MAX_SHOT_LIGHTS) { snprintf(sh->lights[sh->n_lights++], BB3D_ID_LEN, "%s", new_key); logf_(rep, "shot %s now lit by %s", sh->id, new_key); }
        }
    }
    if (c->camera_body[0]) for (i = 0; i < out->n_cameras; i++) {
        bb3d_camera *cam = &out->cameras[i];
        if (cam->origin) continue;                   /* the reference-photo viewpoint is part of the location layer */
        if (strcmp(cam->body, c->camera_body)) { logf_(rep, "camera %s body %s -> %s", cam->id, cam->body[0] ? cam->body : "-", c->camera_body); snprintf(cam->body, sizeof cam->body, "%s", c->camera_body); }
        if (c->camera_focal_equiv_mm > 0) {
            float f = bb3d_fov_from_focal_equiv(c->camera_focal_equiv_mm, cam->aspect_w, cam->aspect_h);
            if (fabsf(f - cam->fov_v_deg) > 0.01f) { logf_(rep, "camera %s FOV %.1f -> %.1f deg (%.0f mm FF-eq)", cam->id, (double)cam->fov_v_deg, (double)f, (double)c->camera_focal_equiv_mm); cam->fov_v_deg = f; }
        }
    }
    if (out->n_assumptions < BB3D_MAX_ASSUMPTIONS) {
        bb3d_assumption *a = &out->assumptions[out->n_assumptions++];
        memset(a, 0, sizeof *a);
        snprintf(a->id, sizeof a->id, "constraint_r%d", out->revision);
        snprintf(a->field, sizeof a->field, "lights");
        a->certainty = BB3D_CERT_MEASURED;
        a->text = c->reason;
    }
    if (bb3d_scene_validate(out, errs)) return -1;
    {
        bb3d_revision_report d; bb3d_scene_diff(in, out, &d);
        rep->removed = d.removed; rep->added = d.added; rep->modified = d.modified; rep->unchanged = d.unchanged;
    }
    return 0;
}

#define DIFF_KIND(NAME, ARR, CNT, HASH) \
    for (i = 0; i < a->CNT; i++) { int k = -1; for (j = 0; j < b->CNT; j++) if (!strcmp(a->ARR[i].id, b->ARR[j].id)) k = j; \
        if (k < 0) r->removed++; else if (HASH(&a->ARR[i]) == HASH(&b->ARR[k])) r->unchanged++; else { r->modified++; logf_(r, "modified %s %s", NAME, a->ARR[i].id); } } \
    for (j = 0; j < b->CNT; j++) { int k = -1; for (i = 0; i < a->CNT; i++) if (!strcmp(a->ARR[i].id, b->ARR[j].id)) k = i; if (k < 0) r->added++; }
void bb3d_scene_diff(const bb3d_scene *a, const bb3d_scene *b, bb3d_revision_report *r) {
    int i, j;
    memset(r, 0, sizeof *r);
    DIFF_KIND("object", objects, n_objects, bb3d_object_hash)
    DIFF_KIND("actor", actors, n_actors, bb3d_actor_hash)
    DIFF_KIND("light", lights, n_lights, bb3d_light_hash)
    DIFF_KIND("camera", cameras, n_cameras, bb3d_camera_hash)
    DIFF_KIND("shot", shots, n_shots, bb3d_shot_hash)
}
