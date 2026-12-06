/* Declarative template packages (blueberry.template/1): strict schema, bounded values, primitive whitelist,
 * capability check, user parameters bound to JSON paths. No scripting of any kind is accepted. */
#include "tpl_internal.h"
#include "bb_platform.h"
#include "bb_sha256.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const CAPS[] = {
    "text.shaping.arabic", "text.bidi", "text.digits", "text.font_fallback",
    "layout.phrase", "layout.word", "layout.stack", "layout.mixed_size", "layout.safe_area",
    "style.fill", "style.gradient", "style.stroke", "style.shadow", "style.glow", "style.layers",
    "bg.box", "bg.pill", "bg.word_pill", "bg.line_box",
    "anim.fade", "anim.pop", "anim.scale", "anim.bounce", "anim.slide", "anim.rotate", "anim.opacity", "anim.color",
    "anim.stroke", "anim.shadow", "anim.bg", "anim.karaoke", "anim.blur", "anim.glow", "anim.keyframes", "anim.trail",
    "anim.word_reveal", "semantic.highlight", "semantic.price", "semantic.question", "effect.behind_subject", 0};
const char *const *bbsi_renderer_capabilities(int *n) { int k = 0; while (CAPS[k]) k++; if (n) *n = k; return CAPS; }
static int has_cap(const char *c) { for (int i = 0; CAPS[i]; i++) if (!strcmp(CAPS[i], c)) return 1; return 0; }

static const char *const PRIM[PR_COUNT] = {"fade", "pop", "scale", "bounce", "slide", "rotate", "opacity", "color", "stroke", "shadow",
                                           "bg", "karaoke", "blur", "glow", "keyframes", "trail"};
static const char *const EZN[EZ_COUNT] = {"linear", "in_quad", "out_quad", "inout_quad", "out_cubic", "inout_cubic", "out_back", "out_elastic", "out_bounce", "step"};
static const char *const TGT[] = {"phrase", "word", "active", "highlight", "background", 0};
static const char *const TRG[] = {"in", "out", "active", "highlight", "loop", 0};
static const char *const KPN[KP_COUNT] = {"opacity", "scale", "dx", "dy", "rotate"};

float tpl_ease(easing ez, float p) {
    if (p <= 0) return 0; if (p >= 1) return 1;
    switch (ez) {
    case EZ_IN_QUAD: return p * p;
    case EZ_OUT_QUAD: return 1 - (1 - p) * (1 - p);
    case EZ_INOUT_QUAD: return p < .5f ? 2 * p * p : 1 - powf(-2 * p + 2, 2) / 2;
    case EZ_OUT_CUBIC: return 1 - powf(1 - p, 3);
    case EZ_INOUT_CUBIC: return p < .5f ? 4 * p * p * p : 1 - powf(-2 * p + 2, 3) / 2;
    case EZ_OUT_BACK: { const float c1 = 1.70158f, c3 = c1 + 1; return 1 + c3 * powf(p - 1, 3) + c1 * powf(p - 1, 2); }
    case EZ_OUT_ELASTIC: { const float c4 = 2.0943951f; return powf(2, -10 * p) * sinf((p * 10 - 0.75f) * c4) + 1; }
    case EZ_OUT_BOUNCE: { const float n1 = 7.5625f, d1 = 2.75f;
        if (p < 1 / d1) return n1 * p * p; if (p < 2 / d1) { p -= 1.5f / d1; return n1 * p * p + .75f; }
        if (p < 2.5f / d1) { p -= 2.25f / d1; return n1 * p * p + .9375f; } p -= 2.625f / d1; return n1 * p * p + .984375f; }
    case EZ_STEP: return p < 1 ? 0 : 1;
    default: return p;
    }
}

/* ---------------------------------------------------------------- strict helpers */
typedef struct { bbsi_err *e; int bad; char path[128]; } ctx;
static int fail(ctx *c, const char *fmt, const char *a) { if (!c->bad) { char m[400]; snprintf(m, sizeof m, fmt, a); bbsi_seterr(c->e, BBSI_ESCHEMA, "%s: %s", c->path, m); } c->bad = 1; return 0; }
static int only_keys(ctx *c, const cJSON *o, const char *const *allowed) {
    if (!o) return 1;
    if (!cJSON_IsObject(o)) return fail(c, "must be an object%s", "");
    const cJSON *x;
    cJSON_ArrayForEach(x, o) { int ok = 0; for (int i = 0; allowed[i]; i++) if (!strcmp(allowed[i], x->string)) ok = 1;
        if (!ok) return fail(c, "unknown key '%s'", x->string); }
    return 1;
}
static double num(ctx *c, const cJSON *o, const char *k, double def, double lo, double hi) {
    const cJSON *x = o ? cJSON_GetObjectItem(o, k) : NULL;
    if (!x) return def;
    if (!cJSON_IsNumber(x)) { fail(c, "'%s' must be a number", k); return def; }
    if (x->valuedouble < lo || x->valuedouble > hi || isnan(x->valuedouble)) { char m[128]; snprintf(m, sizeof m, "%s out of range [%g, %g]", k, lo, hi); fail(c, "%s", m); return def; }
    return x->valuedouble;
}
static const char *str(ctx *c, const cJSON *o, const char *k, const char *def, size_t maxlen) {
    const cJSON *x = o ? cJSON_GetObjectItem(o, k) : NULL;
    if (!x) return def;
    if (!cJSON_IsString(x)) { fail(c, "'%s' must be a string", k); return def; }
    if (strlen(x->valuestring) > maxlen) { fail(c, "'%s' too long", k); return def; }
    return x->valuestring;
}
static int pick(ctx *c, const char *v, const char *const *names, int n, const char *what) {
    for (int i = 0; i < n && names[i]; i++) if (!strcmp(v, names[i])) return i;
    char m[160]; snprintf(m, sizeof m, "unsupported %s '%s'", what, v); fail(c, "%s", m); return 0;
}
static int hexv(char ch) { return ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1; }
static int parse_color(const char *s, rgba_f *o) {
    size_t n = strlen(s); if (s[0] != '#' || (n != 7 && n != 9)) return -1;
    int v[8]; for (size_t i = 1; i < n; i++) { v[i - 1] = hexv(s[i]); if (v[i - 1] < 0) return -1; }
    o->r = (v[0] * 16 + v[1]) / 255.f; o->g = (v[2] * 16 + v[3]) / 255.f; o->b = (v[4] * 16 + v[5]) / 255.f; o->a = n == 9 ? (v[6] * 16 + v[7]) / 255.f : 1.f;
    return 0;
}
static int color(ctx *c, const cJSON *o, const char *k, rgba_f *dst) {
    const char *s = str(c, o, k, NULL, 9); if (!s) return 0;
    if (parse_color(s, dst)) { fail(c, "bad color '%s' (#RRGGBB or #RRGGBBAA)", s); return 0; }
    return 1;
}

static const char *const STYLE_KEYS[] = {"fill", "gradient_to", "stroke", "stroke_width", "shadow", "shadow_dx", "shadow_dy", "shadow_blur",
                                         "glow", "glow_radius", "scale", "opacity", "dy", 0};
static void parse_style(ctx *c, const cJSON *o, word_style *s, int is_override) {
    if (!o) return;
    if (!only_keys(c, o, STYLE_KEYS)) return;
    if (color(c, o, "fill", &s->fill)) s->set_mask |= WS_FILL;
    if (color(c, o, "gradient_to", &s->fill2)) { s->gradient = 1; s->set_mask |= WS_FILL2; }
    if (color(c, o, "stroke", &s->stroke)) s->set_mask |= WS_STROKE;
    if (cJSON_GetObjectItem(o, "stroke_width")) { s->stroke_w = (float)num(c, o, "stroke_width", 0, 0, 0.3); s->set_mask |= WS_STROKEW; }
    if (color(c, o, "shadow", &s->shadow)) s->set_mask |= WS_SHADOW;
    s->shadow_dx = (float)num(c, o, "shadow_dx", s->shadow_dx, -0.5, 0.5); s->shadow_dy = (float)num(c, o, "shadow_dy", s->shadow_dy, -0.5, 0.5);
    s->shadow_blur = (float)num(c, o, "shadow_blur", s->shadow_blur, 0, 0.5);
    if (color(c, o, "glow", &s->glow)) s->set_mask |= WS_GLOW;
    s->glow_r = (float)num(c, o, "glow_radius", s->glow_r, 0, 0.5);
    if (cJSON_GetObjectItem(o, "scale")) { s->scale = (float)num(c, o, "scale", 1, 0.2, 3); s->set_mask |= WS_SCALE; }
    if (cJSON_GetObjectItem(o, "opacity")) { s->opacity = (float)num(c, o, "opacity", 1, 0, 1); s->set_mask |= WS_OPACITY; }
    if (cJSON_GetObjectItem(o, "dy")) { s->dy = (float)num(c, o, "dy", 0, -2, 2); s->set_mask |= WS_DY; }
    (void)is_override;
}
static void parse_bg(ctx *c, const cJSON *o, bg_spec *b) {
    static const char *const K[] = {"type", "color", "pad_x", "pad_y", "radius", "follow_active", "active_color", 0};
    static const char *const BGN[] = {"none", "box", "pill", "word_pill", "line_box", 0};
    if (!o) return;
    if (!only_keys(c, o, K)) return;
    b->kind = (bg_kind)pick(c, str(c, o, "type", "none", 16), BGN, 5, "background type");
    color(c, o, "color", &b->color); if (!color(c, o, "active_color", &b->active_color)) b->active_color = b->color;
    b->pad_x = (float)num(c, o, "pad_x", 0.3, 0, 2); b->pad_y = (float)num(c, o, "pad_y", 0.15, 0, 2);
    b->radius = (float)num(c, o, "radius", 0.2, 0, 1);
    b->follow_active = cJSON_IsTrue(cJSON_GetObjectItem(o, "follow_active"));
}

static void parse_track(ctx *c, const cJSON *o, anim_track *t) {
    static const char *const K[] = {"target", "trigger", "primitive", "easing", "duration_ms", "delay_ms", "stagger_ms", "release_ms",
                                    "from", "to", "amplitude", "color_from", "color_to", "direction", "persist", "property", "keys",
                                    "count", "step_ms", 0};
    if (!only_keys(c, o, K)) return;
    memset(t, 0, sizeof *t);
    t->target = (anim_target)pick(c, str(c, o, "target", "word", 16), TGT, 5, "target");
    t->trigger = (anim_trigger)pick(c, str(c, o, "trigger", "in", 16), TRG, 5, "trigger");
    t->prim = (anim_prim)pick(c, str(c, o, "primitive", "", 16), PRIM, PR_COUNT, "primitive");
    t->ez = (easing)pick(c, str(c, o, "easing", "out_cubic", 16), EZN, EZ_COUNT, "easing");
    t->dur_ms = (float)num(c, o, "duration_ms", 200, 0, 5000); t->delay_ms = (float)num(c, o, "delay_ms", 0, -2000, 5000);
    t->stagger_ms = (float)num(c, o, "stagger_ms", 0, 0, 2000); t->release_ms = (float)num(c, o, "release_ms", 120, 0, 5000);
    t->from = (float)num(c, o, "from", NAN, -360, 360); t->to = (float)num(c, o, "to", NAN, -360, 360); t->amp = (float)num(c, o, "amplitude", 0.2, -5, 5);
    color(c, o, "color_from", &t->c_from); color(c, o, "color_to", &t->c_to);
    const char *d = str(c, o, "direction", "up", 8);
    t->dirx = !strcmp(d, "left") ? -1 : !strcmp(d, "right") ? 1 : 0; t->diry = !strcmp(d, "up") ? 1 : !strcmp(d, "down") ? -1 : 0;
    if (strcmp(d, "left") && strcmp(d, "right") && strcmp(d, "up") && strcmp(d, "down") && strcmp(d, "start") && strcmp(d, "end")) fail(c, "bad direction '%s'", d);
    if (!strcmp(d, "start")) t->dirx = 2; if (!strcmp(d, "end")) t->dirx = -2;  /* reading-direction relative, resolved at render */
    t->persist = cJSON_IsTrue(cJSON_GetObjectItem(o, "persist"));
    t->trail_n = (int)num(c, o, "count", 3, 1, 6); t->trail_step_ms = (float)num(c, o, "step_ms", 40, 5, 200);
    if (t->prim == PR_KEYFRAMES) {
        t->kprop = (key_prop)pick(c, str(c, o, "property", "opacity", 12), KPN, KP_COUNT, "keyframe property");
        const cJSON *ks = cJSON_GetObjectItem(o, "keys"), *k;
        if (!cJSON_IsArray(ks) || cJSON_GetArraySize(ks) < 2 || cJSON_GetArraySize(ks) > TPL_MAX_KEYS) { fail(c, "keyframes need 2..8 keys%s", ""); return; }
        float last = -1;
        cJSON_ArrayForEach(k, ks) {
            static const char *const KK[] = {"t", "v", "easing", 0};
            if (!only_keys(c, k, KK)) return;
            keyf *f = &t->keys[t->nkeys++];
            f->t = (float)num(c, k, "t", 0, 0, 1); f->v = (float)num(c, k, "v", 0, -10, 10);
            f->ez = (easing)pick(c, str(c, k, "easing", "linear", 16), EZN, EZ_COUNT, "easing");
            if (f->t < last) fail(c, "keyframe times must increase%s", ""); last = f->t;
        }
    }
    if (t->prim == PR_KARAOKE && t->target != TGT_ACTIVE && t->target != TGT_WORD) fail(c, "karaoke applies to active/word%s", "");
}

static int set_by_path(cJSON *root, const char *path, const char *op, const tpl_param *p) {
    char buf[64]; snprintf(buf, sizeof buf, "%s", path);
    cJSON *o = root; char *tok = buf, *next;
    while (tok) {
        next = strchr(tok, '.'); if (next) *next++ = 0;
        if (cJSON_IsArray(o)) {   /* animation.<index>.<field>: existing track only, never creates array entries */
            char *end = NULL; long k = strtol(tok, &end, 10);
            if (!tok[0] || *end || k < 0 || k >= cJSON_GetArraySize(o) || !next) return -1;
            cJSON *x = cJSON_GetArrayItem(o, (int)k); if (!cJSON_IsObject(x)) return -1;
            if (!strchr(next, '.') && strcmp(next, "color_to") && strcmp(next, "color_from") && strcmp(next, "amplitude") && strcmp(next, "duration_ms")) return -1;
            o = x; tok = next; continue;
        }
        cJSON *x = cJSON_GetObjectItem(o, tok);
        if (!next) {
            cJSON *v;
            if (!strcmp(p->type, "color") || !strcmp(p->type, "choice")) v = cJSON_CreateString(p->val);
            else if (!strcmp(p->type, "bool")) v = cJSON_CreateBool(!strcmp(p->val, "true"));
            else {
                double d = atof(p->val);
                if (op && !strcmp(op, "mul")) { if (!cJSON_IsNumber(x)) return -1; d *= x->valuedouble; }
                v = cJSON_CreateNumber(d);
            }
            if (x) cJSON_ReplaceItemInObject(o, tok, v); else cJSON_AddItemToObject(o, tok, v);
            return 0;
        }
        if (!x) { if (!strcmp(tok, "animation")) return -1; x = cJSON_CreateObject(); cJSON_AddItemToObject(o, tok, x); }
        if (!cJSON_IsObject(x) && !cJSON_IsArray(x)) return -1;
        o = x; tok = next;
    }
    return -1;
}

static void sha_hex(const char *s, size_t n, char out[72]) {
    bb_sha256_ctx c; uint8_t h[32]; bb_sha256_init(&c); bb_sha256_update(&c, s, n); bb_sha256_final(&c, h);
    for (int i = 0; i < 32; i++) sprintf(out + i * 2, "%02x", h[i]);
}
static int vercmp(const char *a, const char *b) {
    int x[3] = {0}, y[3] = {0}; sscanf(a, "%d.%d.%d", &x[0], &x[1], &x[2]); sscanf(b, "%d.%d.%d", &y[0], &y[1], &y[2]);
    for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1; return 0;
}
static int semver_ok(const char *v) { int a, b, c; char t; return sscanf(v, "%d.%d.%d%c", &a, &b, &c, &t) == 3 && a >= 0 && b >= 0 && c >= 0; }
static int id_ok(const char *s) {
    size_t n = strlen(s); if (n < 3 || n > 95) return 0;
    for (size_t i = 0; i < n; i++) { char ch = s[i]; if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '.' || ch == '-' || ch == '_')) return 0; }
    return 1;
}

int tpl_rebuild(bbsi_tpl *t, bbsi_err *e) {
    cJSON *root = cJSON_Parse(t->raw_json);
    if (!root) { bbsi_seterr(e, BBSI_ESCHEMA, "template JSON does not parse"); return BBSI_ESCHEMA; }
    ctx C = {e, 0, "template"}; ctx *c = &C;
    static const char *const TOP[] = {"schema", "id", "version", "name", "category", "description", "languages", "directions", "renderer",
                                      "requires", "provenance", "fonts", "assets", "typography", "layout", "style", "states", "background",
                                      "layers", "semantic", "animation", "effects", "params", "previews", "package", "$comment", 0};
    only_keys(c, root, TOP);
    if (strcmp(str(c, root, "schema", "", 40), BBSI_TPL_SCHEMA)) fail(c, "schema must be %s", BBSI_TPL_SCHEMA);
    /* apply parameter values (bounded) before reading the rest */
    const cJSON *ps = cJSON_GetObjectItem(root, "params");
    if (ps && (!cJSON_IsArray(ps) || cJSON_GetArraySize(ps) > TPL_MAX_PARAMS)) fail(c, "params: array of at most 16%s", "");
    int first = t->nparams == 0;
    if (ps && !C.bad) {
        const cJSON *p; int i = 0;
        cJSON_ArrayForEach(p, ps) {
            static const char *const PK[] = {"id", "type", "label", "min", "max", "default", "choices", "bind", 0};
            snprintf(C.path, sizeof C.path, "params[%d]", i);
            if (!only_keys(c, p, PK)) break;
            tpl_param *q = &t->params[i];
            if (first) {
                memset(q, 0, sizeof *q);
                snprintf(q->id, sizeof q->id, "%s", str(c, p, "id", "", 31)); snprintf(q->type, sizeof q->type, "%s", str(c, p, "type", "", 11));
                if (strcmp(q->type, "color") && strcmp(q->type, "number") && strcmp(q->type, "bool") && strcmp(q->type, "choice")) fail(c, "bad param type '%s'", q->type);
                const cJSON *lb = cJSON_GetObjectItem(p, "label");
                snprintf(q->label_en, sizeof q->label_en, "%s", str(c, lb, "en", q->id, 63)); snprintf(q->label_fa, sizeof q->label_fa, "%s", str(c, lb, "fa", q->label_en, 127));
                q->min = num(c, p, "min", 0, -1e6, 1e6); q->max = num(c, p, "max", 1, -1e6, 1e6);
                const cJSON *d = cJSON_GetObjectItem(p, "default");
                if (cJSON_IsString(d)) snprintf(q->def, sizeof q->def, "%s", d->valuestring);
                else if (cJSON_IsNumber(d)) snprintf(q->def, sizeof q->def, "%.17g", d->valuedouble);
                else if (cJSON_IsBool(d)) snprintf(q->def, sizeof q->def, "%s", cJSON_IsTrue(d) ? "true" : "false");
                else fail(c, "param default missing%s", "");
                const cJSON *ch = cJSON_GetObjectItem(p, "choices"), *x;
                cJSON_ArrayForEach(x, ch) if (cJSON_IsString(x) && q->nchoices < 6) snprintf(q->choices[q->nchoices++], 32, "%s", x->valuestring);
                const cJSON *bd = cJSON_GetObjectItem(p, "bind");
                if (!cJSON_IsArray(bd) || cJSON_GetArraySize(bd) < 1 || cJSON_GetArraySize(bd) > 4) fail(c, "bind: 1..4 entries%s", "");
                cJSON_ArrayForEach(x, bd) {
                    static const char *const BK[] = {"path", "op", 0};
                    if (!only_keys(c, x, BK)) break;
                    const char *pth = str(c, x, "path", "", 63);
                    /* binding may target only presentation sections, never identity/requirements */
                    if (strncmp(pth, "typography.", 11) && strncmp(pth, "layout.", 7) && strncmp(pth, "style.", 6) && strncmp(pth, "states.", 7) &&
                        strncmp(pth, "background.", 11) && strncmp(pth, "semantic.", 9) && strncmp(pth, "effects.", 8) && strncmp(pth, "animation.", 10)) fail(c, "bind path '%s' not allowed", pth);
                    snprintf(q->bind[q->nbind], 64, "%s", pth); snprintf(q->op[q->nbind], 8, "%s", str(c, x, "op", "set", 7));
                    if (strcmp(q->op[q->nbind], "set") && strcmp(q->op[q->nbind], "mul")) fail(c, "bind op must be set|mul%s", "");
                    q->nbind++;
                }
                snprintf(q->val, sizeof q->val, "%s", q->def);
            }
            i++;
        }
        if (first) t->nparams = i;
        if (!C.bad) for (int k = 0; k < t->nparams; k++) for (int b = 0; b < t->params[k].nbind; b++)
            if (set_by_path(root, t->params[k].bind[b], t->params[k].op[b], &t->params[k])) { snprintf(C.path, sizeof C.path, "params.%s", t->params[k].id); fail(c, "cannot bind '%s'", t->params[k].bind[b]); }
    }
    snprintf(C.path, sizeof C.path, "template");
    snprintf(t->id, sizeof t->id, "%s", str(c, root, "id", "", 95)); if (!id_ok(t->id)) fail(c, "id '%s' must be [a-z0-9._-]{3,95}", t->id);
    snprintf(t->version, sizeof t->version, "%s", str(c, root, "version", "", 23)); if (!semver_ok(t->version)) fail(c, "version '%s' must be MAJOR.MINOR.PATCH", t->version);
    const cJSON *nm = cJSON_GetObjectItem(root, "name");
    snprintf(t->name_en, sizeof t->name_en, "%s", str(c, nm, "en", "", 127)); snprintf(t->name_fa, sizeof t->name_fa, "%s", str(c, nm, "fa", "", 255));
    if (!t->name_en[0] || !t->name_fa[0]) fail(c, "name.fa and name.en required%s", "");
    snprintf(t->category, sizeof t->category, "%s", str(c, root, "category", "", 31));
    static const char *const CATS[] = {"viral", "word-pop", "semantic", "karaoke", "education", "cinematic", "editorial", "podcast", "product",
                                       "kinetic", "pastel", "pill", "outline", "stacking", "qa", "layered", "depth", "minimal", "community", 0};
    pick(c, t->category, CATS, 19, "category");
    const cJSON *ds = cJSON_GetObjectItem(root, "description");
    snprintf(t->desc_en, sizeof t->desc_en, "%s", str(c, ds, "en", "", 511)); snprintf(t->desc_fa, sizeof t->desc_fa, "%s", str(c, ds, "fa", "", 511));
    const cJSON *rr = cJSON_GetObjectItem(root, "renderer");
    snprintf(C.path, sizeof C.path, "renderer");
    { static const char *const K[] = {"min", "max", 0}; only_keys(c, rr, K); }
    snprintf(t->renderer_min, sizeof t->renderer_min, "%s", str(c, rr, "min", "0.1.0", 15)); snprintf(t->renderer_max, sizeof t->renderer_max, "%s", str(c, rr, "max", "0.999.0", 15));
    if (vercmp(BBSI_RENDERER_VERSION, t->renderer_min) < 0 || vercmp(BBSI_RENDERER_VERSION, t->renderer_max) > 0) {
        if (!C.bad) bbsi_seterr(e, BBSI_ECAP, "template needs renderer %s..%s, this is %s", t->renderer_min, t->renderer_max, BBSI_RENDERER_VERSION);
        cJSON_Delete(root); return BBSI_ECAP; }
    const cJSON *rq = cJSON_GetObjectItem(root, "requires"), *x;
    t->nreq = 0;
    if (!cJSON_IsArray(rq)) fail(c, "requires[] missing%s", "");
    cJSON_ArrayForEach(x, rq) {
        if (!cJSON_IsString(x) || t->nreq >= 32) { fail(c, "bad requires entry%s", ""); break; }
        if (!has_cap(x->valuestring)) { if (!C.bad) bbsi_seterr(e, BBSI_ECAP, "unsupported required capability '%s' (renderer %s)", x->valuestring, BBSI_RENDERER_VERSION); cJSON_Delete(root); return BBSI_ECAP; }
        snprintf(t->requires[t->nreq++], 32, "%s", x->valuestring);
    }
    const cJSON *lg = cJSON_GetObjectItem(root, "languages"); int fa = 0;
    cJSON_ArrayForEach(x, lg) if (cJSON_IsString(x) && !strcmp(x->valuestring, "fa")) fa = 1;
    if (!fa) fail(c, "languages must include 'fa' (Persian-first)%s", "");
    const cJSON *pv = cJSON_GetObjectItem(root, "provenance");
    snprintf(C.path, sizeof C.path, "provenance");
    { static const char *const K[] = {"author", "method", "inspired_by", "license", "created", "ai_model", "ai_input", 0}; only_keys(c, pv, K);
      const char *m = str(c, pv, "method", "", 31);
      if (strcmp(m, "manual") && strcmp(m, "ai-assisted") && strcmp(m, "ai-generated")) fail(c, "method must be manual|ai-assisted|ai-generated%s", "");
      if (!str(c, pv, "license", NULL, 63)) fail(c, "license required%s", ""); }
    /* fonts: file names only (no paths), resolved in the package then the renderer font dirs */
    snprintf(C.path, sizeof C.path, "fonts");
    const cJSON *fo = cJSON_GetObjectItem(root, "fonts"); t->nfonts = 0;
    cJSON_ArrayForEach(x, fo) {
        static const char *const K[] = {"file", "family", "license", "sha256", "source", 0};
        if (!only_keys(c, x, K) || t->nfonts >= TPL_MAX_FONTS) { fail(c, "at most 4 fonts%s", ""); break; }
        const char *f = str(c, x, "file", "", 127);
        if (!f[0] || strchr(f, '/') || strchr(f, '\\') || strchr(f, ':') || strstr(f, "..") || f[0] == '.') fail(c, "font file '%s' must be a bare file name", f);
        size_t L = strlen(f); if (L < 5 || (strcmp(f + L - 4, ".ttf") && strcmp(f + L - 4, ".otf"))) fail(c, "font '%s' must be .ttf/.otf", f);
        snprintf(t->fonts[t->nfonts++], 128, "%s", f);
    }
    if (!t->nfonts) fail(c, "at least one font required%s", "");
    /* assets (reserved for image/texture primitives; no renderer primitive consumes them yet): bare file names of allowed
     * data types that must exist inside the package directory when one is given */
    snprintf(C.path, sizeof C.path, "assets");
    const cJSON *as = cJSON_GetObjectItem(root, "assets");
    if (as && (!cJSON_IsArray(as) || cJSON_GetArraySize(as) > 8)) fail(c, "assets: array of at most 8%s", "");
    cJSON_ArrayForEach(x, as) {
        static const char *const K[] = {"file", "sha256", "license", "role", 0};
        if (!only_keys(c, x, K)) break;
        const char *f = str(c, x, "file", "", 127); size_t L = strlen(f);
        if (!f[0] || strchr(f, '/') || strchr(f, '\\') || strchr(f, ':') || strstr(f, "..") || f[0] == '.') { fail(c, "asset '%s' must be a bare file name", f); break; }
        if (L < 5 || (strcmp(f + L - 4, ".png") && strcmp(f + L - 4, ".jpg") && strcmp(f + L - 5, ".webp"))) { fail(c, "asset '%s' must be .png/.jpg/.webp", f); break; }
        if (t->base_dir[0] && strcmp(t->base_dir, ".")) { char ap[1300]; bb_path_join(ap, sizeof ap, t->base_dir, f); if (!bb_file_exists(ap)) { fail(c, "asset '%s' missing from the package", f); break; } }
    }
    /* typography */
    snprintf(C.path, sizeof C.path, "typography");
    const cJSON *ty = cJSON_GetObjectItem(root, "typography");
    { static const char *const K[] = {"size", "line_height", "word_gap", "digits", 0}; only_keys(c, ty, K); }
    t->size = (float)num(c, ty, "size", 0.05, 0.015, 0.25); t->line_height = (float)num(c, ty, "line_height", 1.25, 0.8, 2.5);
    t->word_gap = (float)num(c, ty, "word_gap", 0.28, 0, 1.5);
    { static const char *const D[] = {"keep", "persian", "latin", 0}; t->digits = pick(c, str(c, ty, "digits", "keep", 8), D, 3, "digits"); }
    /* layout */
    snprintf(C.path, sizeof C.path, "layout");
    const cJSON *ly = cJSON_GetObjectItem(root, "layout");
    { static const char *const K[] = {"mode", "align", "x", "y", "max_width", "max_lines", "max_chars", "safe_area", "size_by_emphasis",
                                      "highlight_size", "lead_in_ms", "hold_ms", "question_y", 0}; only_keys(c, ly, K); }
    { static const char *const M[] = {"phrase", "word", "stack", 0}; t->mode = (layout_mode)pick(c, str(c, ly, "mode", "phrase", 8), M, 3, "layout mode"); }
    { static const char *const A[] = {"center", "start", "end", "alternate", 0}; t->align = (align_mode)pick(c, str(c, ly, "align", "center", 10), A, 4, "align"); }
    t->x = (float)num(c, ly, "x", 0.5, 0, 1); t->y = (float)num(c, ly, "y", 0.72, 0, 1); t->max_w = (float)num(c, ly, "max_width", 0.86, 0.2, 1);
    t->max_lines = (int)num(c, ly, "max_lines", 2, 1, 6); t->max_chars = (int)num(c, ly, "max_chars", 24, 4, 80);
    t->size_by_emphasis = (float)num(c, ly, "size_by_emphasis", 0, 0, 1.5); t->highlight_size = (float)num(c, ly, "highlight_size", 1, 0.5, 3);
    t->lead_in_ms = (float)num(c, ly, "lead_in_ms", 120, 0, 2000); t->hold_ms = (float)num(c, ly, "hold_ms", 250, 0, 3000);
    t->has_question_y = cJSON_GetObjectItem(ly, "question_y") != NULL; t->question_y = (float)num(c, ly, "question_y", t->y, 0, 1);
    const cJSON *sa = cJSON_GetObjectItem(ly, "safe_area");
    { static const char *const K[] = {"top", "bottom", "left", "right", 0}; only_keys(c, sa, K); }
    t->safe_t = (float)num(c, sa, "top", 0.08, 0, 0.45); t->safe_b = (float)num(c, sa, "bottom", 0.16, 0, 0.45);
    t->safe_l = (float)num(c, sa, "left", 0.06, 0, 0.45); t->safe_r = (float)num(c, sa, "right", 0.06, 0, 0.45);
    /* styles */
    snprintf(C.path, sizeof C.path, "style");
    memset(&t->base, 0, sizeof t->base);
    t->base.fill = (rgba_f){1, 1, 1, 1}; t->base.scale = 1; t->base.opacity = 1; t->base.shadow_dy = 0.04f; t->base.shadow_blur = 0.05f;
    parse_style(c, cJSON_GetObjectItem(root, "style"), &t->base, 0);
    const cJSON *stt = cJSON_GetObjectItem(root, "states");
    snprintf(C.path, sizeof C.path, "states");
    { static const char *const K[] = {"upcoming", "active", "past", "highlight", "price", "question", 0}; only_keys(c, stt, K); }
    word_style *S[6] = {&t->st_upcoming, &t->st_active, &t->st_past, &t->st_highlight, &t->st_price, &t->st_question};
    const char *SN[6] = {"upcoming", "active", "past", "highlight", "price", "question"};
    for (int i = 0; i < 6; i++) { memset(S[i], 0, sizeof *S[i]); snprintf(C.path, sizeof C.path, "states.%s", SN[i]); parse_style(c, cJSON_GetObjectItem(stt, SN[i]), S[i], 1); }
    snprintf(C.path, sizeof C.path, "background");
    memset(&t->bg, 0, sizeof t->bg); parse_bg(c, cJSON_GetObjectItem(root, "background"), &t->bg);
    memset(&t->q_bg, 0, sizeof t->q_bg);
    const cJSON *lys = cJSON_GetObjectItem(root, "layers"); t->nlayers = 0;
    snprintf(C.path, sizeof C.path, "layers");
    cJSON_ArrayForEach(x, lys) {
        static const char *const K[] = {"dx", "dy", "color", 0};
        if (!only_keys(c, x, K) || t->nlayers >= TPL_MAX_LAYERS) { fail(c, "at most 4 layers%s", ""); break; }
        layer_spec *L = &t->layers[t->nlayers++]; L->dx = (float)num(c, x, "dx", 0, -0.5, 0.5); L->dy = (float)num(c, x, "dy", 0, -0.5, 0.5); color(c, x, "color", &L->color);
    }
    /* semantic rules */
    snprintf(C.path, sizeof C.path, "semantic");
    const cJSON *se = cJSON_GetObjectItem(root, "semantic");
    { static const char *const K[] = {"highlight_threshold", "max_highlight_ratio", "suppress_fillers", "force_highlight", "price_style", "question_background", 0}; only_keys(c, se, K); }
    t->hl_threshold = num(c, se, "highlight_threshold", 0.62, 0, 1.01); t->hl_ratio = num(c, se, "max_highlight_ratio", 0.34, 0, 1);
    t->suppress_fillers = cJSON_GetObjectItem(se, "suppress_fillers") ? cJSON_IsTrue(cJSON_GetObjectItem(se, "suppress_fillers")) : 1;
    t->price_style = cJSON_IsTrue(cJSON_GetObjectItem(se, "price_style"));
    t->force_classes = 0;
    cJSON_ArrayForEach(x, cJSON_GetObjectItem(se, "force_highlight")) {
        static const char *const FC[] = {"number", "price", "name", "latin", "question_word", "cta", "negation", 0};
        static const uint32_t FB[] = {BBSI_TAG_NUMBER, BBSI_TAG_PRICE, BBSI_TAG_NAME, BBSI_TAG_LATIN, BBSI_TAG_QUESTION, BBSI_TAG_CTA, BBSI_TAG_NEGATION};
        if (!cJSON_IsString(x)) { fail(c, "force_highlight entries are strings%s", ""); break; }
        t->force_classes |= FB[pick(c, x->valuestring, FC, 7, "highlight class")];
    }
    parse_bg(c, cJSON_GetObjectItem(se, "question_background"), &t->q_bg);
    /* animation */
    snprintf(C.path, sizeof C.path, "animation");
    const cJSON *an = cJSON_GetObjectItem(root, "animation"); t->ntr = 0;
    if (an && !cJSON_IsArray(an)) fail(c, "animation must be an array of tracks%s", "");
    cJSON_ArrayForEach(x, an) {
        if (t->ntr >= TPL_MAX_TRACKS) { fail(c, "at most 16 animation tracks%s", ""); break; }
        snprintf(C.path, sizeof C.path, "animation[%d]", t->ntr);
        parse_track(c, x, &t->tr[t->ntr++]);
    }
    /* effects */
    snprintf(C.path, sizeof C.path, "effects");
    const cJSON *ef = cJSON_GetObjectItem(root, "effects");
    { static const char *const K[] = {"behind_subject", "behind_highlight_only", "behind_size", 0}; only_keys(c, ef, K); }
    t->behind_subject = cJSON_IsTrue(cJSON_GetObjectItem(ef, "behind_subject"));
    t->behind_highlight_only = cJSON_IsTrue(cJSON_GetObjectItem(ef, "behind_highlight_only"));
    t->behind_size = (float)num(c, ef, "behind_size", 1, 0.5, 4);
    /* every primitive used must be declared in requires (so a host can reject cleanly before rendering) */
    snprintf(C.path, sizeof C.path, "requires");
    for (int i = 0; i < t->ntr && !C.bad; i++) {
        char need[32]; snprintf(need, sizeof need, "anim.%s", PRIM[t->tr[i].prim]);
        int ok = 0; for (int k = 0; k < t->nreq; k++) if (!strcmp(t->requires[k], need)) ok = 1;
        if (!ok) fail(c, "primitive used but not declared: %s", need);
    }
    const cJSON *pr = cJSON_GetObjectItem(root, "previews");
    snprintf(t->preview_image, sizeof t->preview_image, "%s", str(c, pr, "image", "", 127)); snprintf(t->preview_video, sizeof t->preview_video, "%s", str(c, pr, "video", "", 127));
    for (int k = 0; k < 2; k++) { const char *pv = k ? t->preview_video : t->preview_image;
        if (pv[0] && (strchr(pv, '/') || strchr(pv, '\\') || strchr(pv, ':') || strstr(pv, "..") || pv[0] == '.')) fail(c, "preview '%s' must be a bare file name inside the package", pv); }
    free(t->eff_json); t->eff_json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return C.bad ? BBSI_ESCHEMA : 0;
}

bbsi_tpl *bbsi_tpl_parse(const char *json, const char *base_dir, bbsi_err *e) {
    if (strlen(json) > 256 * 1024) { bbsi_seterr(e, BBSI_ELIMIT, "template.json larger than 256 KiB"); return NULL; }
    bbsi_tpl *t = (bbsi_tpl *)calloc(1, sizeof *t);
    size_t n = strlen(json); t->raw_json = (char *)malloc(n + 1); memcpy(t->raw_json, json, n + 1);
    sha_hex(json, n, t->sha256);
    snprintf(t->base_dir, sizeof t->base_dir, "%s", base_dir ? base_dir : ".");
    if (tpl_rebuild(t, e)) { bbsi_tpl_free(t); return NULL; }
    return t;
}
bbsi_tpl *bbsi_tpl_load(const char *path, bbsi_err *e) {
    char *s = bb_read_file(path, NULL);
    if (!s) { bbsi_seterr(e, BBSI_EIO, "cannot read %s", path); return NULL; }
    char dir[1024]; snprintf(dir, sizeof dir, "%s", path);
    char *sl = strrchr(dir, '/'); char *bs = strrchr(dir, '\\'); if (bs > sl) sl = bs;
    if (sl) *sl = 0; else snprintf(dir, sizeof dir, ".");
    bbsi_tpl *t = bbsi_tpl_parse(s, dir, e); free(s); return t;
}
void bbsi_tpl_free(bbsi_tpl *t) { if (!t) return; free(t->raw_json); free(t->eff_json); free(t); }
const char *bbsi_tpl_id(const bbsi_tpl *t) { return t->id; }
const char *bbsi_tpl_version(const bbsi_tpl *t) { return t->version; }
const char *bbsi_tpl_name(const bbsi_tpl *t, int fa) { return fa ? t->name_fa : t->name_en; }
const char *bbsi_tpl_category(const bbsi_tpl *t) { return t->category; }
const char *bbsi_tpl_json(const bbsi_tpl *t) { return t->eff_json; }
const char *bbsi_tpl_sha256(const bbsi_tpl *t) { return t->sha256; }
int bbsi_tpl_param_count(const bbsi_tpl *t) { return t->nparams; }
int bbsi_tpl_param_info(const bbsi_tpl *t, int i, const char **id, const char **type, const char **len, const char **lfa, double *mn, double *mx) {
    if (i < 0 || i >= t->nparams) return -1;
    const tpl_param *p = &t->params[i];
    if (id) *id = p->id; if (type) *type = p->type; if (len) *len = p->label_en; if (lfa) *lfa = p->label_fa; if (mn) *mn = p->min; if (mx) *mx = p->max;
    return 0;
}
int bbsi_tpl_set_param(bbsi_tpl *t, const char *id, const char *value, bbsi_err *e) {
    for (int i = 0; i < t->nparams; i++) {
        tpl_param *p = &t->params[i]; if (strcmp(p->id, id)) continue;
        rgba_f tmp;
        if (!strcmp(p->type, "color") && parse_color(value, &tmp)) { bbsi_seterr(e, BBSI_EINVAL, "param %s: bad color", id); return BBSI_EINVAL; }
        if (!strcmp(p->type, "number")) { char *end; double v = strtod(value, &end); if (*end || v < p->min || v > p->max) { bbsi_seterr(e, BBSI_EINVAL, "param %s out of [%g,%g]", id, p->min, p->max); return BBSI_EINVAL; } }
        if (!strcmp(p->type, "bool") && strcmp(value, "true") && strcmp(value, "false")) { bbsi_seterr(e, BBSI_EINVAL, "param %s: true|false", id); return BBSI_EINVAL; }
        if (!strcmp(p->type, "choice")) { int ok = 0; for (int k = 0; k < p->nchoices; k++) if (!strcmp(p->choices[k], value)) ok = 1; if (!ok) { bbsi_seterr(e, BBSI_EINVAL, "param %s: not a choice", id); return BBSI_EINVAL; } }
        char old[64]; snprintf(old, sizeof old, "%s", p->val);
        snprintf(p->val, sizeof p->val, "%s", value);
        if (tpl_rebuild(t, e)) { snprintf(p->val, sizeof p->val, "%s", old); tpl_rebuild(t, NULL); return BBSI_EINVAL; }
        return 0;
    }
    bbsi_seterr(e, BBSI_EMISSING, "no param %s", id); return BBSI_EMISSING;
}
int bbsi_tpl_get_param(const bbsi_tpl *t, const char *id, char *out, size_t cap) {
    for (int i = 0; i < t->nparams; i++) if (!strcmp(t->params[i].id, id)) { snprintf(out, cap, "%s", t->params[i].val); return 0; }
    return -1;
}
char *bbsi_tpl_params_json(const bbsi_tpl *t) {
    cJSON *o = cJSON_CreateObject();
    for (int i = 0; i < t->nparams; i++) if (strcmp(t->params[i].val, t->params[i].def)) cJSON_AddStringToObject(o, t->params[i].id, t->params[i].val);
    char *s = cJSON_PrintUnformatted(o); cJSON_Delete(o); return s;
}
int bbsi_tpl_apply_params_json(bbsi_tpl *t, const char *js, bbsi_err *e) {
    if (!js || !js[0]) return 0;
    cJSON *o = cJSON_Parse(js); if (!o) { bbsi_seterr(e, BBSI_EINVAL, "params JSON"); return BBSI_EINVAL; }
    const cJSON *x; int rc = 0;
    cJSON_ArrayForEach(x, o) {
        char v[64];
        if (cJSON_IsString(x)) snprintf(v, sizeof v, "%s", x->valuestring); else if (cJSON_IsNumber(x)) snprintf(v, sizeof v, "%.17g", x->valuedouble);
        else if (cJSON_IsBool(x)) snprintf(v, sizeof v, "%s", cJSON_IsTrue(x) ? "true" : "false"); else continue;
        if ((rc = bbsi_tpl_set_param(t, x->string, v, e))) break;
    }
    cJSON_Delete(o); return rc;
}
void bbsi_tpl_analysis_opts(const bbsi_tpl *t, bbsi_analysis_opts *o) {
    o->highlight_threshold = t->hl_threshold; o->max_highlight_ratio = t->hl_ratio; o->suppress_fillers = t->suppress_fillers;
    o->max_chars_per_line = t->max_chars; o->max_lines = t->mode == LM_WORD ? 1 : t->max_lines;
}
