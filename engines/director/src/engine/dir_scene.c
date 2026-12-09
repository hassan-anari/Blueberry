/* Canonical scene: parse, validate, serialise (see dir_scene.h). C99. */
#include "dir_scene.h"
#include "../core/bb3d_json.h"
#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ issues */
int dir_issues_init(dir_issues *is) {
    memset(is, 0, sizeof *is);
    is->v = (dir_issue *)calloc(DIR_MAX_ISSUES, sizeof(dir_issue));
    return is->v ? 0 : -1;
}
void dir_issues_free(dir_issues *is) { free(is->v); memset(is, 0, sizeof *is); }
void dir_issue_add(dir_issues *is, const char *pointer, const char *code, const char *fmt, ...) {
    dir_issue *x; va_list ap;
    if (!is || !is->v) return;
    if (is->n >= DIR_MAX_ISSUES) { is->truncated = 1; return; }
    x = &is->v[is->n++];
    snprintf(x->pointer, sizeof x->pointer, "%s", pointer ? pointer : "");
    snprintf(x->code, sizeof x->code, "%s", code);
    va_start(ap, fmt); vsnprintf(x->message, sizeof x->message, fmt, ap); va_end(ap);
}

/* ------------------------------------------------------------------ small validators */
static int is_lower_hex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }
int dir_is_uuid(const char *s) {
    int i;
    if (!s || strlen(s) != 36) return 0;
    for (i = 0; i < 36; i++) {
        if (i == 8 || i == 13 || i == 18 || i == 23) { if (s[i] != '-') return 0; }
        else if (!is_lower_hex(s[i])) return 0;
    }
    return 1;
}
static int is_nil_uuid(const char *s) { return !strcmp(s, "00000000-0000-0000-0000-000000000000"); }
int dir_is_ident(const char *s, int maxtail) {       /* ^[a-z][a-z0-9_]{0,maxtail}$ */
    int n = 0;
    if (!s || !(s[0] >= 'a' && s[0] <= 'z')) return 0;
    for (s++; *s; s++, n++) if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '_')) return 0;
    return n <= maxtail;
}
static int is_kind(const char *s) {                 /* ^[a-z][a-z_]{0,30}$ */
    int n = 0;
    if (!s || !(s[0] >= 'a' && s[0] <= 'z')) return 0;
    for (s++; *s; s++, n++) if (!((*s >= 'a' && *s <= 'z') || *s == '_')) return 0;
    return n <= 30;
}
int dir_is_package_id(const char *s) {              /* ^[a-z0-9._-]{1,128}$ */
    size_t n = s ? strlen(s) : 0, i;
    if (n < 1 || n > 128) return 0;
    for (i = 0; i < n; i++) { char c = s[i]; if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')) return 0; }
    return 1;
}
/* Engine safety bounds for untrusted scenes (M6). The contract leaves positions/rotations unbounded; values far
 * outside any plausible set would overflow the renderer's math, so they are reported as `out_of_bounds` issues.
 * These are engine diagnostics, not contract fields (DIRECTOR_ENGINE.md, "Engine semantic checks"). */
#define DIR_COORD_LIMIT 1000.0   /* metres, any axis, objects and cameras (room is at most 100 m) */
#define DIR_ROT_LIMIT 3600.0     /* degrees, any axis */
/* exact SemVer 2.0.0 version (no ranges, no 'v' prefix, no leading zeros) — an asset pin names one immutable revision */
int dir_is_exact_version(const char *s) {
    int part, n, numeric, section = 0;   /* section 0 = core, 1 = pre-release, 2 = build */
    for (part = 0; part < 3; part++) {
        if (!isdigit((unsigned char)*s)) return 0;
        if (*s == '0' && isdigit((unsigned char)s[1])) return 0;
        while (isdigit((unsigned char)*s)) s++;
        if (part < 2) { if (*s != '.') return 0; s++; }
    }
    while (*s) {
        if (*s == '-' && section == 0) section = 1;
        else if (*s == '+' && section < 2) section = 2;
        else if (*s == '.' && section > 0) { /* next identifier in the same section */ }
        else return 0;
        s++;
        for (n = 0, numeric = 1; isalnum((unsigned char)s[n]) || s[n] == '-'; n++) if (!isdigit((unsigned char)s[n])) numeric = 0;
        if (n == 0) return 0;
        if (section == 1 && numeric && n > 1 && s[0] == '0') return 0;
        s += n;
    }
    return 1;
}
int dir_is_sha256(const char *s) {
    int i;
    if (!s || strlen(s) != 64) return 0;
    for (i = 0; i < 64; i++) if (!is_lower_hex(s[i])) return 0;
    return 1;
}
static size_t utf8_chars(const char *s) {           /* code points (JSON Schema maxLength) */
    size_t n = 0;
    for (; *s; s++) if (((unsigned char)*s & 0xC0) != 0x80) n++;
    return n;
}

/* ------------------------------------------------------------------ parse context */
typedef struct { const bj_doc *d; dir_issues *is; } pctx;

static void ptr_join(char *out, size_t cap, const char *base, const char *key) {
    size_t n; const char *k;
    snprintf(out, cap, "%s/", base);
    n = strlen(out);
    for (k = key; *k && n + 3 < cap; k++) {           /* RFC 6901 escaping */
        if (*k == '~') { out[n++] = '~'; out[n++] = '0'; }
        else if (*k == '/') { out[n++] = '~'; out[n++] = '1'; }
        else out[n++] = *k;
    }
    out[n] = 0;
}
static void ptr_idx(char *out, size_t cap, const char *base, int i) { snprintf(out, cap, "%s/%d", base, i); }

static const char *type_name(int t) {
    switch (t) { case BJ_NULL: return "null"; case BJ_BOOL: return "boolean"; case BJ_NUM: return "number";
                 case BJ_STR: return "string"; case BJ_ARR: return "array"; default: return "object"; }
}

/* checks the object's members against the allowed list (additionalProperties:false) and required list */
static int check_members(pctx *c, const bj_node *o, const char *ptr, const char *const *allowed, const char *const *required) {
    const bj_node *m; int bad = 0, i; char p[600];
    for (m = o->first >= 0 ? bj_at(c->d, o->first) : NULL; m; m = m->next >= 0 ? bj_at(c->d, m->next) : NULL) {
        int ok = 0;
        for (i = 0; allowed[i]; i++) if (!strcmp(allowed[i], m->key)) { ok = 1; break; }
        if (!ok) { ptr_join(p, sizeof p, ptr, m->key); dir_issue_add(c->is, p, "unknown_member", "member '%.64s' is not allowed", m->key); bad++; }
    }
    for (i = 0; required[i]; i++) if (!bj_get(c->d, o, required[i])) {
        ptr_join(p, sizeof p, ptr, required[i]); dir_issue_add(c->is, p, "required", "required member '%s' missing", required[i]); bad++;
    }
    return bad;
}
static const bj_node *want(pctx *c, const bj_node *o, const char *key, int type, const char *ptr, char *p, size_t pc) {
    const bj_node *n = bj_get(c->d, o, key);
    ptr_join(p, pc, ptr, key);
    if (!n) return NULL;
    if ((int)n->type != type) { dir_issue_add(c->is, p, "type", "expected %s, got %s", type_name(type), type_name(n->type)); return NULL; }
    return n;
}
static int get_int(pctx *c, const bj_node *n, const char *p, int64_t lo, int64_t hi, int64_t *out) {
    if (n->type != BJ_NUM) { dir_issue_add(c->is, p, "type", "expected integer, got %s", type_name(n->type)); return -1; }
    if (n->num != floor(n->num)) { dir_issue_add(c->is, p, "type", "expected integer"); return -1; }
    if (n->num < (double)lo || n->num > (double)hi) { dir_issue_add(c->is, p, "range", "%.17g outside [%lld, %lld]", n->num, (long long)lo, (long long)hi); return -1; }
    *out = (int64_t)n->num;
    return 0;
}
static void check_bounds(pctx *c, const char *ptr, const char *key, const double v[3], double lim) {
    char p[600], pi[620]; int i;
    ptr_join(p, sizeof p, ptr, key);
    for (i = 0; i < 3; i++) if (!(fabs(v[i]) <= lim)) { ptr_idx(pi, sizeof pi, p, i); dir_issue_add(c->is, pi, "out_of_bounds", "%.17g outside [-%g, %g]", v[i], lim, lim); }
}
static int get_vec3(pctx *c, const bj_node *o, const char *key, const char *ptr, double out[3], int unit_range) {
    char p[600], pi[620]; const bj_node *a = want(c, o, key, BJ_ARR, ptr, p, sizeof p); int i, bad = 0;
    if (!a) return -1;
    if (a->count != 3) { dir_issue_add(c->is, p, a->count < 3 ? "min_items" : "max_items", "expected exactly 3 numbers, got %d", a->count); return -1; }
    for (i = 0; i < 3; i++) {
        const bj_node *e = bj_child(c->d, a, i); ptr_idx(pi, sizeof pi, p, i);
        if (e->type != BJ_NUM) { dir_issue_add(c->is, pi, "type", "expected number, got %s", type_name(e->type)); bad++; continue; }
        if (unit_range && (e->num < 0 || e->num > 1)) { dir_issue_add(c->is, pi, "range", "%.17g outside [0, 1]", e->num); bad++; continue; }
        out[i] = e->num;
    }
    return bad ? -1 : 0;
}
static int get_str(pctx *c, const bj_node *o, const char *key, const char *ptr, char *out, size_t cap) {
    char p[600]; const bj_node *n = want(c, o, key, BJ_STR, ptr, p, sizeof p);
    if (!n) return -1;
    if (strlen(n->str) >= cap) { dir_issue_add(c->is, p, "max_length", "string too long"); return -1; }
    memcpy(out, n->str, strlen(n->str) + 1);
    return 0;
}

static int parse_revision_ref(pctx *c, const bj_node *n, const char *p, dir_scene *s) {
    static const char *const allowed[] = { "kind", "id", "rev", "sha256", NULL };
    static const char *const req[] = { "kind", "id", "rev", NULL };
    char q[600]; const bj_node *e;
    check_members(c, n, p, allowed, req);
    if (get_str(c, n, "kind", p, s->script_kind, sizeof s->script_kind) == 0 && !is_kind(s->script_kind)) {
        ptr_join(q, sizeof q, p, "kind"); dir_issue_add(c->is, q, "pattern", "kind must match ^[a-z][a-z_]{0,30}$");
    }
    if (get_str(c, n, "id", p, s->script_id, sizeof s->script_id) == 0 && !dir_is_uuid(s->script_id)) {
        ptr_join(q, sizeof q, p, "id"); dir_issue_add(c->is, q, "pattern", "id must be a canonical lowercase UUID");
    } else if (bj_get(c->d, n, "id") && dir_is_uuid(s->script_id) && is_nil_uuid(s->script_id)) {
        ptr_join(q, sizeof q, p, "id"); dir_issue_add(c->is, q, "nil_uuid", "the nil UUID is never an entity id");
    }
    if ((e = bj_get(c->d, n, "rev")) != NULL) { ptr_join(q, sizeof q, p, "rev"); get_int(c, e, q, 1, 9007199254740991LL, &s->script_rev); }
    if ((e = bj_get(c->d, n, "sha256")) != NULL) {
        s->script_has_sha = 1;
        if (get_str(c, n, "sha256", p, s->script_sha256, sizeof s->script_sha256) == 0 && !dir_is_sha256(s->script_sha256)) {
            ptr_join(q, sizeof q, p, "sha256"); dir_issue_add(c->is, q, "pattern", "sha256 must be 64 lowercase hex digits");
        }
    }
    return 0;
}

static char *dup_text(const char *s) { size_t n = strlen(s) + 1; char *r = (char *)malloc(n); if (r) memcpy(r, s, n); return r; }

static void parse_title(pctx *c, const bj_node *n, const char *p, dir_scene *s) {
    static const char *const allowed[] = { "fa", "en", NULL };
    static const char *const req[] = { NULL };
    char q[600]; const bj_node *e;
    check_members(c, n, p, allowed, req);
    if (n->count < 1) dir_issue_add(c->is, p, "min_properties", "title needs at least one of fa/en");
    if ((e = want(c, n, "fa", BJ_STR, p, q, sizeof q)) != NULL) {
        if (utf8_chars(e->str) > DIR_TEXT_MAX) dir_issue_add(c->is, q, "max_length", "longer than %d characters", DIR_TEXT_MAX);
        else { s->has_title_fa = 1; s->title_fa = dup_text(e->str); }
    }
    if ((e = want(c, n, "en", BJ_STR, p, q, sizeof q)) != NULL) {
        if (utf8_chars(e->str) > DIR_TEXT_MAX) dir_issue_add(c->is, q, "max_length", "longer than %d characters", DIR_TEXT_MAX);
        else { s->has_title_en = 1; s->title_en = dup_text(e->str); }
    }
}

static void check_const(pctx *c, const bj_node *o, const char *key, const char *val, const char *ptr) {
    char p[600]; const bj_node *n = want(c, o, key, BJ_STR, ptr, p, sizeof p);
    if (n && strcmp(n->str, val)) dir_issue_add(c->is, p, "const", "must be \"%s\" (Blueberry Z-up, right-handed, metres, +Y forward)", val);
}
static int check_enum(pctx *c, const bj_node *o, const char *key, const char *const *vals, const char *ptr, char *out, size_t cap) {
    char p[600]; const bj_node *n = want(c, o, key, BJ_STR, ptr, p, sizeof p); int i;
    if (!n) return -1;
    for (i = 0; vals[i]; i++) if (!strcmp(vals[i], n->str)) { snprintf(out, cap, "%s", n->str); return 0; }
    dir_issue_add(c->is, p, "enum", "'%.64s' is not an allowed value", n->str);
    return -1;
}
static void get_num_range(pctx *c, const bj_node *o, const char *key, const char *ptr, double exmin, double max, int exclusive_max, double *out) {
    char p[600]; const bj_node *n = want(c, o, key, BJ_NUM, ptr, p, sizeof p);
    if (!n) return;
    if (!(n->num > exmin) || (exclusive_max ? !(n->num < max) : n->num > max)) {
        dir_issue_add(c->is, p, "range", "%.17g outside (%g, %g%s", n->num, exmin, max, exclusive_max ? ")" : "]");
        return;
    }
    *out = n->num;
}

static void parse_room(pctx *c, const bj_node *n, const char *p, dir_scene *s) {
    static const char *const allowed[] = { "type", "width", "depth", "height", "certainty", NULL };
    static const char *const req[] = { "type", "width", "depth", "height", "certainty", NULL };
    static const char *const types[] = { "indoor", "outdoor", NULL };
    static const char *const cert[] = { "measured", "estimated", "unknown", NULL };
    check_members(c, n, p, allowed, req);
    check_enum(c, n, "type", types, p, s->room_type, sizeof s->room_type);
    get_num_range(c, n, "width", p, 0, 100, 0, &s->room_w);
    get_num_range(c, n, "depth", p, 0, 100, 0, &s->room_d);
    get_num_range(c, n, "height", p, 0, 50, 0, &s->room_h);
    check_enum(c, n, "certainty", cert, p, s->room_certainty, sizeof s->room_certainty);
}

static void parse_object(pctx *c, const bj_node *n, const char *p, dir_object *o) {
    static const char *const allowed[] = { "id", "asset", "pos", "rot", "scale", "color", NULL };
    static const char *const req[] = { "id", "asset", "pos", "rot", "scale", NULL };
    char q[600]; const bj_node *e;
    check_members(c, n, p, allowed, req);
    if ((e = want(c, n, "id", BJ_STR, p, q, sizeof q)) != NULL) {
        if (!dir_is_ident(e->str, DIR_ID_MAX - 1)) dir_issue_add(c->is, q, "pattern", "object id must match ^[a-z][a-z0-9_]{0,47}$");
        else snprintf(o->id, sizeof o->id, "%s", e->str);
    }
    if ((e = want(c, n, "asset", BJ_STR, p, q, sizeof q)) != NULL) {
        if (!dir_is_ident(e->str, DIR_ASSET_MAX - 1))
            dir_issue_add(c->is, q, "pattern", "asset must be a catalogue id ^[a-z][a-z0-9_]{0,63}$ (never a path or URL)");
        else snprintf(o->asset, sizeof o->asset, "%s", e->str);
    }
    if (get_vec3(c, n, "pos", p, o->pos, 0) == 0) check_bounds(c, p, "pos", o->pos, DIR_COORD_LIMIT);
    if (get_vec3(c, n, "rot", p, o->rot, 0) == 0) check_bounds(c, p, "rot", o->rot, DIR_ROT_LIMIT);
    if (get_vec3(c, n, "scale", p, o->scale, 0) == 0) {
        int i;
        for (i = 0; i < 3; i++) if (!(o->scale[i] > 0) || o->scale[i] > 100) {
            ptr_join(q, sizeof q, p, "scale"); dir_issue_add(c->is, q, "invalid_scale", "scale components must be in (0, 100] (degenerate or mirrored geometry)");
            break;
        }
    }
    if ((e = bj_get(c->d, n, "color")) != NULL) {
        o->color_present = 1;
        if (e->type == BJ_NULL) o->has_color = 0;
        else if (e->type == BJ_ARR) { if (get_vec3(c, n, "color", p, o->color, 1) == 0) o->has_color = 1; }
        else { ptr_join(q, sizeof q, p, "color"); dir_issue_add(c->is, q, "type", "expected [r,g,b] in 0..1 or null"); }
    }
}

static void parse_shot(pctx *c, const bj_node *n, const char *p, dir_shot *sh) {
    static const char *const allowed[] = { "id", "order", "camera", "script_ref", "duration_us", NULL };
    static const char *const req[] = { "id", "order", "camera", NULL };
    static const char *const cam_allowed[] = { "pos", "target", "fov_deg", NULL };
    static const char *const sr_allowed[] = { "document_id", "rev", "anchor", NULL };
    char q[600], q2[620]; const bj_node *e; int64_t v;
    check_members(c, n, p, allowed, req);
    if ((e = want(c, n, "id", BJ_STR, p, q, sizeof q)) != NULL) {
        if (!dir_is_ident(e->str, DIR_ID_MAX - 1)) dir_issue_add(c->is, q, "pattern", "shot id must match ^[a-z][a-z0-9_]{0,47}$");
        else snprintf(sh->id, sizeof sh->id, "%s", e->str);
    }
    if ((e = bj_get(c->d, n, "order")) != NULL) { ptr_join(q, sizeof q, p, "order"); if (get_int(c, e, q, 0, 999, &v) == 0) sh->order = (int)v; }
    if ((e = want(c, n, "camera", BJ_OBJ, p, q, sizeof q)) != NULL) {
        check_members(c, e, q, cam_allowed, cam_allowed);
        if (get_vec3(c, e, "pos", q, sh->cam_pos, 0) == 0) check_bounds(c, q, "pos", sh->cam_pos, DIR_COORD_LIMIT);
        if (get_vec3(c, e, "target", q, sh->cam_target, 0) == 0) check_bounds(c, q, "target", sh->cam_target, DIR_COORD_LIMIT);
        get_num_range(c, e, "fov_deg", q, 1, 179, 1, &sh->fov_deg);
        if (bj_get(c->d, e, "pos") && bj_get(c->d, e, "target")) {
            double dx = sh->cam_target[0] - sh->cam_pos[0], dy = sh->cam_target[1] - sh->cam_pos[1], dz = sh->cam_target[2] - sh->cam_pos[2];
            if (dx * dx + dy * dy + dz * dz < 1e-8) dir_issue_add(c->is, q, "degenerate_camera", "camera target equals camera position");
        }
    }
    if ((e = bj_get(c->d, n, "script_ref")) != NULL) {
        sh->script_ref_present = 1;
        ptr_join(q, sizeof q, p, "script_ref");
        if (e->type == BJ_OBJ) {
            const bj_node *f;
            sh->has_script_ref = 1;
            check_members(c, e, q, sr_allowed, sr_allowed);
            if ((f = want(c, e, "document_id", BJ_STR, q, q2, sizeof q2)) != NULL) {
                if (!dir_is_uuid(f->str)) dir_issue_add(c->is, q2, "pattern", "document_id must be a canonical lowercase UUID");
                else snprintf(sh->sr_document_id, sizeof sh->sr_document_id, "%s", f->str);
            }
            if ((f = bj_get(c->d, e, "rev")) != NULL) { ptr_join(q2, sizeof q2, q, "rev"); get_int(c, f, q2, 1, 9007199254740991LL, &sh->sr_rev); }
            if ((f = want(c, e, "anchor", BJ_STR, q, q2, sizeof q2)) != NULL) {
                if (utf8_chars(f->str) > 64) dir_issue_add(c->is, q2, "max_length", "anchor longer than 64 characters");
                else snprintf(sh->sr_anchor, sizeof sh->sr_anchor, "%s", f->str);
            }
        } else if (e->type != BJ_NULL) dir_issue_add(c->is, q, "type", "expected object or null");
    }
    if ((e = bj_get(c->d, n, "duration_us")) != NULL) {
        sh->duration_present = 1;
        ptr_join(q, sizeof q, p, "duration_us");
        if (e->type == BJ_NULL) sh->has_duration = 0;
        else if (get_int(c, e, q, 0, 9007199254740991LL, &sh->duration_us) == 0) sh->has_duration = 1;
    }
}

static void parse_packages(pctx *c, const bj_node *a, const char *p, dir_scene *s) {
    static const char *const allowed[] = { "package_id", "version", "sha256", NULL };
    int i; char q[600], q2[620];
    if (a->count > DIR_MAX_PACKAGES) { dir_issue_add(c->is, p, "max_items", "at most %d asset packages", DIR_MAX_PACKAGES); return; }
    for (i = 0; i < a->count; i++) {
        const bj_node *e = bj_child(c->d, a, i), *f; dir_pkgref *r = &s->packages[s->n_packages];
        ptr_idx(q, sizeof q, p, i);
        if (e->type != BJ_OBJ) { dir_issue_add(c->is, q, "type", "expected object"); continue; }
        check_members(c, e, q, allowed, allowed);
        if ((f = want(c, e, "package_id", BJ_STR, q, q2, sizeof q2)) != NULL) {
            if (!dir_is_package_id(f->str)) dir_issue_add(c->is, q2, "pattern", "package_id must match ^[a-z0-9._-]{1,128}$");
            else snprintf(r->package_id, sizeof r->package_id, "%s", f->str);
        }
        if ((f = want(c, e, "version", BJ_STR, q, q2, sizeof q2)) != NULL) {
            if (utf8_chars(f->str) > 64) dir_issue_add(c->is, q2, "max_length", "version longer than 64 characters");
            else if (!dir_is_exact_version(f->str)) dir_issue_add(c->is, q2, "version_not_exact", "asset pin version must be one exact SemVer version (no range, prefix or wildcard)");
            else snprintf(r->version, sizeof r->version, "%s", f->str);
        }
        if ((f = want(c, e, "sha256", BJ_STR, q, q2, sizeof q2)) != NULL) {
            if (!dir_is_sha256(f->str)) dir_issue_add(c->is, q2, "pattern", "sha256 must be 64 lowercase hex digits");
            else snprintf(r->sha256, sizeof r->sha256, "%s", f->str);
        }
        s->n_packages++;
    }
}

void dir_scene_init(dir_scene *s) { memset(s, 0, sizeof *s); }
void dir_scene_free(dir_scene *s) {
    free(s->title_fa); free(s->title_en); free(s->objects); free(s->shots);
    memset(s, 0, sizeof *s);
}

int dir_scene_from_node(dir_scene *s, const bj_doc *d, const bj_node *n, const char *ptr, dir_issues *is) {
    static const char *const allowed[] = { "schema", "scene_id", "content_id", "revision", "parent_revision", "script", "provenance",
        "title", "units", "up_axis", "handedness", "forward_axis", "room", "objects", "shots", "asset_packages", NULL };
    static const char *const req[] = { "schema", "scene_id", "content_id", "revision", "parent_revision", "script", "provenance",
        "title", "units", "up_axis", "forward_axis", "handedness", "room", "objects", "shots", "asset_packages", NULL };
    static const char *const prov[] = { "user", "ai_proposal_approved", "imported", "fixture", NULL };
    pctx c; char p[600], q[620]; const bj_node *e; int start = is->n, i, j;
    c.d = d; c.is = is;
    dir_scene_free(s);
    if (!n || n->type != BJ_OBJ) { dir_issue_add(is, ptr, "type", "scene must be an object"); return is->n - start; }
    check_members(&c, n, ptr, allowed, req);
    check_const(&c, n, "schema", "blueberry.director_scene.v1", ptr);
    if ((e = want(&c, n, "scene_id", BJ_STR, ptr, p, sizeof p)) != NULL) {
        if (!dir_is_uuid(e->str)) dir_issue_add(is, p, "pattern", "scene_id must be a canonical lowercase UUID");
        else if (is_nil_uuid(e->str)) dir_issue_add(is, p, "nil_uuid", "the nil UUID is never an entity id");
        else snprintf(s->scene_id, sizeof s->scene_id, "%s", e->str);
    }
    if ((e = want(&c, n, "content_id", BJ_STR, ptr, p, sizeof p)) != NULL) {
        if (!dir_is_uuid(e->str)) dir_issue_add(is, p, "pattern", "content_id must be the canonical content item UUID");
        else if (is_nil_uuid(e->str)) dir_issue_add(is, p, "nil_uuid", "the nil UUID is never an entity id");
        else snprintf(s->content_id, sizeof s->content_id, "%s", e->str);
    }
    if ((e = bj_get(d, n, "revision")) != NULL) { ptr_join(p, sizeof p, ptr, "revision"); get_int(&c, e, p, 1, 9007199254740991LL, &s->revision); }
    if ((e = bj_get(d, n, "parent_revision")) != NULL) {
        ptr_join(p, sizeof p, ptr, "parent_revision");
        if (e->type != BJ_NULL && get_int(&c, e, p, 1, 9007199254740991LL, &s->parent_revision) == 0) s->has_parent = 1;
    }
    if ((e = bj_get(d, n, "script")) != NULL) {
        ptr_join(p, sizeof p, ptr, "script");
        if (e->type == BJ_OBJ) { s->has_script = 1; parse_revision_ref(&c, e, p, s); }
        else if (e->type != BJ_NULL) dir_issue_add(is, p, "type", "expected RevisionRef object or null");
    }
    check_enum(&c, n, "provenance", prov, ptr, s->provenance, sizeof s->provenance);
    if ((e = want(&c, n, "title", BJ_OBJ, ptr, p, sizeof p)) != NULL) parse_title(&c, e, p, s);
    check_const(&c, n, "units", "m", ptr);
    check_const(&c, n, "up_axis", "z", ptr);
    check_const(&c, n, "handedness", "right", ptr);
    check_const(&c, n, "forward_axis", "+y", ptr);
    if ((e = want(&c, n, "room", BJ_OBJ, ptr, p, sizeof p)) != NULL) parse_room(&c, e, p, s);
    if ((e = want(&c, n, "objects", BJ_ARR, ptr, p, sizeof p)) != NULL) {
        if (e->count > DIR_MAX_OBJECTS) dir_issue_add(is, p, "max_items", "at most %d objects", DIR_MAX_OBJECTS);
        else if (e->count > 0) {
            s->objects = (dir_object *)calloc((size_t)e->count, sizeof(dir_object));
            if (!s->objects) dir_issue_add(is, p, "resource", "out of memory");
            else for (i = 0; i < e->count; i++) {
                const bj_node *o = bj_child(d, e, i); ptr_idx(q, sizeof q, p, i);
                if (o->type != BJ_OBJ) { dir_issue_add(is, q, "type", "expected object"); continue; }
                parse_object(&c, o, q, &s->objects[s->n_objects++]);
            }
        }
    }
    if ((e = want(&c, n, "shots", BJ_ARR, ptr, p, sizeof p)) != NULL) {
        if (e->count > DIR_MAX_SHOTS) dir_issue_add(is, p, "max_items", "at most %d shots", DIR_MAX_SHOTS);
        else if (e->count > 0) {
            s->shots = (dir_shot *)calloc((size_t)e->count, sizeof(dir_shot));
            if (!s->shots) dir_issue_add(is, p, "resource", "out of memory");
            else for (i = 0; i < e->count; i++) {
                const bj_node *o = bj_child(d, e, i); ptr_idx(q, sizeof q, p, i);
                if (o->type != BJ_OBJ) { dir_issue_add(is, q, "type", "expected object"); continue; }
                parse_shot(&c, o, q, &s->shots[s->n_shots++]);
            }
        }
    }
    if ((e = want(&c, n, "asset_packages", BJ_ARR, ptr, p, sizeof p)) != NULL) parse_packages(&c, e, p, s);

    /* ---- semantic rules (contractlib "Scene" + engine consistency) ---- */
    for (i = 0; i < s->n_objects + s->n_shots; i++) {
        const char *a = i < s->n_objects ? s->objects[i].id : s->shots[i - s->n_objects].id;
        if (!a[0]) continue;
        for (j = 0; j < i; j++) {
            const char *b = j < s->n_objects ? s->objects[j].id : s->shots[j - s->n_objects].id;
            if (!strcmp(a, b)) {
                if (i < s->n_objects) snprintf(p, sizeof p, "%s/objects/%d/id", ptr, i);
                else snprintf(p, sizeof p, "%s/shots/%d/id", ptr, i - s->n_objects);
                dir_issue_add(is, p, "duplicate_id", "id '%s' is not unique within the scene (objects and shots share one id space)", a);
                break;
            }
        }
    }
    if (s->has_parent && s->revision >= 1 && s->parent_revision != s->revision - 1) {
        ptr_join(p, sizeof p, ptr, "parent_revision");
        dir_issue_add(is, p, "revision_chain", "parent_revision %lld must be revision - 1 (%lld)", (long long)s->parent_revision, (long long)(s->revision - 1));
    }
    for (i = 0; i < s->n_shots; i++) {
        const dir_shot *sh = &s->shots[i];
        if (!sh->has_script_ref) continue;
        snprintf(p, sizeof p, "%s/shots/%d/script_ref", ptr, i);
        if (!s->has_script) dir_issue_add(is, p, "script_ref_without_script", "shot references a script but the scene has no script");
        else if (sh->sr_document_id[0] && s->script_id[0] && (strcmp(sh->sr_document_id, s->script_id) || sh->sr_rev != s->script_rev))
            dir_issue_add(is, p, "script_ref_mismatch", "script_ref must point at the scene's script revision (%s rev %lld)", s->script_id, (long long)s->script_rev);
    }
    for (i = 0; i < s->n_packages; i++) for (j = 0; j < i; j++)
        if (s->packages[i].package_id[0] && !strcmp(s->packages[i].package_id, s->packages[j].package_id)) {
            snprintf(p, sizeof p, "%s/asset_packages/%d/package_id", ptr, i);
            dir_issue_add(is, p, "duplicate_package", "package '%s' pinned twice (one exact revision per package)", s->packages[i].package_id);
            break;
        }
    return is->n - start;
}

int dir_scene_parse(dir_scene *s, const char *json, size_t len, dir_issues *is) {
    bj_doc d; bj_limits lim; int r;
    memset(&d, 0, sizeof d);
    bj_default_limits(&lim);
    lim.max_bytes = DIR_JSON_MAX_BYTES; lim.max_string = 16384; lim.max_nodes = 1 << 20;
    if (bj_parse(&d, json, len, &lim)) {
        dir_issue_add(is, "", "json_syntax", "%s", d.error);
        bj_free(&d);
        dir_scene_free(s);
        return 1;
    }
    r = dir_scene_from_node(s, &d, bj_root(&d), "", is);
    bj_free(&d);
    return r;
}

/* ------------------------------------------------------------------ serialise */
static void w_vec3(dir_buf *b, const double v[3]) {
    dir_buf_put(b, "["); dir_buf_jnum(b, v[0]); dir_buf_put(b, ","); dir_buf_jnum(b, v[1]); dir_buf_put(b, ","); dir_buf_jnum(b, v[2]); dir_buf_put(b, "]");
}
void dir_scene_write(const dir_scene *s, dir_buf *b) {
    int i;
    dir_buf_put(b, "{\"schema\":\"blueberry.director_scene.v1\",\"scene_id\":"); dir_buf_jstr(b, s->scene_id);
    dir_buf_put(b, ",\"content_id\":"); dir_buf_jstr(b, s->content_id);
    dir_buf_printf(b, ",\"revision\":%lld,\"parent_revision\":", (long long)s->revision);
    if (s->has_parent) dir_buf_printf(b, "%lld", (long long)s->parent_revision); else dir_buf_put(b, "null");
    dir_buf_put(b, ",\"script\":");
    if (s->has_script) {
        dir_buf_put(b, "{\"kind\":"); dir_buf_jstr(b, s->script_kind); dir_buf_put(b, ",\"id\":"); dir_buf_jstr(b, s->script_id);
        dir_buf_printf(b, ",\"rev\":%lld", (long long)s->script_rev);
        if (s->script_has_sha) { dir_buf_put(b, ",\"sha256\":"); dir_buf_jstr(b, s->script_sha256); }
        dir_buf_put(b, "}");
    } else dir_buf_put(b, "null");
    dir_buf_put(b, ",\"provenance\":"); dir_buf_jstr(b, s->provenance);
    dir_buf_put(b, ",\"title\":{");
    if (s->has_title_fa) { dir_buf_put(b, "\"fa\":"); dir_buf_jstr(b, s->title_fa); }
    if (s->has_title_en) { if (s->has_title_fa) dir_buf_put(b, ","); dir_buf_put(b, "\"en\":"); dir_buf_jstr(b, s->title_en); }
    dir_buf_put(b, "},\"units\":\"m\",\"up_axis\":\"z\",\"handedness\":\"right\",\"forward_axis\":\"+y\",\"room\":{\"type\":");
    dir_buf_jstr(b, s->room_type);
    dir_buf_put(b, ",\"width\":"); dir_buf_jnum(b, s->room_w); dir_buf_put(b, ",\"depth\":"); dir_buf_jnum(b, s->room_d);
    dir_buf_put(b, ",\"height\":"); dir_buf_jnum(b, s->room_h); dir_buf_put(b, ",\"certainty\":"); dir_buf_jstr(b, s->room_certainty);
    dir_buf_put(b, "},\"objects\":[");
    for (i = 0; i < s->n_objects; i++) {
        const dir_object *o = &s->objects[i];
        if (i) dir_buf_put(b, ",");
        dir_buf_put(b, "{\"id\":"); dir_buf_jstr(b, o->id); dir_buf_put(b, ",\"asset\":"); dir_buf_jstr(b, o->asset);
        dir_buf_put(b, ",\"pos\":"); w_vec3(b, o->pos); dir_buf_put(b, ",\"rot\":"); w_vec3(b, o->rot); dir_buf_put(b, ",\"scale\":"); w_vec3(b, o->scale);
        if (o->color_present) { dir_buf_put(b, ",\"color\":"); if (o->has_color) w_vec3(b, o->color); else dir_buf_put(b, "null"); }
        dir_buf_put(b, "}");
    }
    dir_buf_put(b, "],\"shots\":[");
    for (i = 0; i < s->n_shots; i++) {
        const dir_shot *sh = &s->shots[i];
        if (i) dir_buf_put(b, ",");
        dir_buf_put(b, "{\"id\":"); dir_buf_jstr(b, sh->id); dir_buf_printf(b, ",\"order\":%d,\"camera\":{\"pos\":", sh->order);
        w_vec3(b, sh->cam_pos); dir_buf_put(b, ",\"target\":"); w_vec3(b, sh->cam_target); dir_buf_put(b, ",\"fov_deg\":"); dir_buf_jnum(b, sh->fov_deg);
        dir_buf_put(b, "}");
        if (sh->script_ref_present) {
            dir_buf_put(b, ",\"script_ref\":");
            if (sh->has_script_ref) {
                dir_buf_put(b, "{\"document_id\":"); dir_buf_jstr(b, sh->sr_document_id); dir_buf_printf(b, ",\"rev\":%lld,\"anchor\":", (long long)sh->sr_rev);
                dir_buf_jstr(b, sh->sr_anchor); dir_buf_put(b, "}");
            } else dir_buf_put(b, "null");
        }
        if (sh->duration_present) {
            dir_buf_put(b, ",\"duration_us\":");
            if (sh->has_duration) dir_buf_printf(b, "%lld", (long long)sh->duration_us); else dir_buf_put(b, "null");
        }
        dir_buf_put(b, "}");
    }
    dir_buf_put(b, "],\"asset_packages\":[");
    for (i = 0; i < s->n_packages; i++) {
        if (i) dir_buf_put(b, ",");
        dir_buf_put(b, "{\"package_id\":"); dir_buf_jstr(b, s->packages[i].package_id); dir_buf_put(b, ",\"version\":");
        dir_buf_jstr(b, s->packages[i].version); dir_buf_put(b, ",\"sha256\":"); dir_buf_jstr(b, s->packages[i].sha256); dir_buf_put(b, "}");
    }
    dir_buf_put(b, "]}");
}
char *dir_scene_to_json(const dir_scene *s) { dir_buf b; dir_buf_init(&b); dir_scene_write(s, &b); return dir_buf_take(&b); }

int dir_scene_copy(dir_scene *dst, const dir_scene *src) {
    dir_scene_init(dst);
    *dst = *src;
    dst->title_fa = dst->title_en = NULL; dst->objects = NULL; dst->shots = NULL;
    if (src->title_fa && !(dst->title_fa = dup_text(src->title_fa))) goto fail;
    if (src->title_en && !(dst->title_en = dup_text(src->title_en))) goto fail;
    if (src->n_objects) {
        if (!(dst->objects = (dir_object *)malloc(sizeof(dir_object) * (size_t)src->n_objects))) goto fail;
        memcpy(dst->objects, src->objects, sizeof(dir_object) * (size_t)src->n_objects);
    }
    if (src->n_shots) {
        if (!(dst->shots = (dir_shot *)malloc(sizeof(dir_shot) * (size_t)src->n_shots))) goto fail;
        memcpy(dst->shots, src->shots, sizeof(dir_shot) * (size_t)src->n_shots);
    }
    return 0;
fail:
    dir_scene_free(dst);
    return -1;
}
int dir_scene_find_object(const dir_scene *s, const char *id) { int i; for (i = 0; i < s->n_objects; i++) if (!strcmp(s->objects[i].id, id)) return i; return -1; }
int dir_scene_find_shot(const dir_scene *s, const char *id) { int i; for (i = 0; i < s->n_shots; i++) if (!strcmp(s->shots[i].id, id)) return i; return -1; }
void dir_scene_shot_order(const dir_scene *s, int *idx) {
    int i, j;
    for (i = 0; i < s->n_shots; i++) idx[i] = i;
    /* insertion sort (n <= 200): stable, no shared state */
    for (i = 1; i < s->n_shots; i++) {
        int k = idx[i];
        for (j = i - 1; j >= 0; j--) {
            const dir_shot *a = &s->shots[idx[j]], *b = &s->shots[k];
            if (a->order < b->order || (a->order == b->order && strcmp(a->id, b->id) <= 0)) break;
            idx[j + 1] = idx[j];
        }
        idx[j + 1] = k;
    }
}
