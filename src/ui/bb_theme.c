/* Colour maths and the single semantic theme resolver (owner: B-UI).
 * Defaults, editable/derived role sets and thresholds come from the generated DESIGN_TOKENS tables; nothing here
 * hardcodes a palette. Contrast follows WCAG 2.x relative luminance (a measurement aid, not a certification).
 * Provenance: derivation rules are new B-UI code; the threshold values are DESIGN_TOKENS.json "contrast". */
#include "bb_ui_core.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int hexv(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int bb_color_parse(const char *s, uint32_t *rgb) {
    uint32_t v = 0;
    int i;
    if (!s || s[0] != '#' || strlen(s) != 7) return -1;
    for (i = 1; i < 7; i++) {
        int h = hexv((unsigned char)s[i]);
        if (h < 0) return -1;
        v = (v << 4) | (uint32_t)h;
    }
    if (rgb) *rgb = v;
    return 0;
}

void bb_color_format(uint32_t rgb, char out[8]) { snprintf(out, 8, "#%06X", (unsigned)(rgb & 0xFFFFFFu)); }

static double lin(int c8) {
    double c = c8 / 255.0;
    return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}
static int unlin(double v) {
    double c = v <= 0.0031308 ? v * 12.92 : 1.055 * pow(v, 1.0 / 2.4) - 0.055;
    int r = (int)floor(c * 255.0 + 0.5);
    return r < 0 ? 0 : r > 255 ? 255 : r;
}

double bb_color_luminance(uint32_t rgb) {
    return 0.2126 * lin((int)((rgb >> 16) & 255)) + 0.7152 * lin((int)((rgb >> 8) & 255)) + 0.0722 * lin((int)(rgb & 255));
}

double bb_contrast(uint32_t a, uint32_t b) {
    double la = bb_color_luminance(a), lb = bb_color_luminance(b);
    if (la < lb) { double t = la; la = lb; lb = t; }
    return (la + 0.05) / (lb + 0.05);
}

uint32_t bb_color_mix(uint32_t a, uint32_t b, double t) {
    int sh, r = 0;
    uint32_t out = 0;
    if (t <= 0) return a & 0xFFFFFFu;
    if (t >= 1) return b & 0xFFFFFFu;
    for (sh = 16; sh >= 0; sh -= 8) {
        double x = lin((int)((a >> sh) & 255)), y = lin((int)((b >> sh) & 255));
        r = unlin(x + (y - x) * t);
        out |= (uint32_t)r << sh;
    }
    return out;
}

uint32_t bb_color_fix_contrast(uint32_t fg, uint32_t bg, double ratio) {
    uint32_t target = bb_color_luminance(bg) > 0.18 ? 0x000000u : 0xFFFFFFu;
    int i;
    if (bb_contrast(fg, bg) >= ratio) return fg;
    for (i = 1; i <= 100; i++) {
        uint32_t c = bb_color_mix(fg, target, i / 100.0);
        if (bb_contrast(c, bg) >= ratio) return c;
    }
    return target;
}

/* ------------------------------------------------------------------ palettes */
int bb_role_is_editable(int role) {
    int i;
    for (i = 0; i < BB_EDITABLE_COUNT; i++)
        if (bb_gen_tok.editable[i] == role) return 1;
    return 0;
}

static const uint32_t *defaults(int which) { return which == BB_PAL_LIGHT ? bb_gen_tok.light : bb_gen_tok.dark; }

void bb_palette_default(bb_palette *p, int which) {
    memset(p, 0, sizeof *p);
    memcpy(p->c, defaults(which), sizeof p->c);
}

static int editable_equal_default(const bb_palette *p, int which) {
    int i;
    for (i = 0; i < BB_EDITABLE_COUNT; i++) {
        int r = bb_gen_tok.editable[i];
        if (p->c[r] != defaults(which)[r]) return 0;
    }
    return 1;
}

/* Derived states. With unchanged editable roles the approved design values are used verbatim; otherwise they are
 * computed from the user's colours and pushed to the documented thresholds (on-accent and muted text 4.5:1, focus
 * 3:1). Semantic colours (success/warning/error/info) stay the safe defaults (design: "advanced changes only with
 * validation"; not editable in V1). */
void bb_palette_derive(bb_palette *p, int which) {
    const uint32_t *d = defaults(which);
    uint32_t bg, sf, el, ac, tx, ts, cand[3];
    double best = 0;
    int i;
    if (!p->custom || editable_equal_default(p, which)) {
        for (i = 0; i < BB_ROLE_COUNT; i++)
            if (!bb_role_is_editable(i)) p->c[i] = d[i];
        return;
    }
    bg = p->c[BB_ROLE_BACKGROUND]; sf = p->c[BB_ROLE_SURFACE]; el = p->c[BB_ROLE_ELEVATED];
    ac = p->c[BB_ROLE_ACCENT]; tx = p->c[BB_ROLE_TEXT]; ts = p->c[BB_ROLE_TEXT_SECONDARY];
    /* on-accent: the best of the default on-accent, the background and the primary text */
    cand[0] = d[BB_ROLE_ON_ACCENT]; cand[1] = bg; cand[2] = tx;
    for (i = 0; i < 3; i++) {
        double c = bb_contrast(cand[i], ac);
        if (c > best) { best = c; p->c[BB_ROLE_ON_ACCENT] = cand[i]; }
    }
    p->c[BB_ROLE_ACCENT_HOVER] = bb_color_mix(ac, tx, which == BB_PAL_DARK ? 0.22 : 0.14);
    p->c[BB_ROLE_ACCENT_SOFT] = bb_color_mix(ac, bg, which == BB_PAL_DARK ? 0.16 : 0.24);
    {
        uint32_t f = which == BB_PAL_DARK ? ac : p->c[BB_ROLE_ACCENT_SOFT];
        f = bb_color_fix_contrast(f, bg, 3.0);
        f = bb_color_fix_contrast(f, sf, 3.0);
        p->c[BB_ROLE_FOCUS] = f;
    }
    {
        uint32_t m = bb_color_mix(ts, bg, 0.22);
        m = bb_color_fix_contrast(m, bg, bb_gen_tok.contrast_normal);
        m = bb_color_fix_contrast(m, sf, bb_gen_tok.contrast_normal);
        m = bb_color_fix_contrast(m, el, bb_gen_tok.contrast_normal);
        p->c[BB_ROLE_TEXT_MUTED] = m;
    }
    p->c[BB_ROLE_SUCCESS] = d[BB_ROLE_SUCCESS];
    p->c[BB_ROLE_WARNING] = d[BB_ROLE_WARNING];
    p->c[BB_ROLE_ERROR] = d[BB_ROLE_ERROR];
    p->c[BB_ROLE_INFO] = d[BB_ROLE_INFO];
}

static void add_issue(bb_validation *v, int kind, int role, int against, double ratio, double req, uint32_t sug) {
    v->ok = 0;
    if (v->count < (int)(sizeof v->issue / sizeof v->issue[0])) {
        bb_issue *i = &v->issue[v->count++];
        i->kind = kind; i->role = role; i->against = against; i->ratio = ratio; i->required = req; i->suggestion = sug;
    }
}

static uint32_t suggest(const bb_palette *p, int which, int role, int against, double req) {
    uint32_t def = defaults(which)[role];
    if (bb_contrast(def, p->c[against]) >= req) return def;
    return bb_color_fix_contrast(p->c[role], p->c[against], req);
}

void bb_palette_validate(const bb_palette *p, int which, bb_validation *v) {
    static const int text_roles[] = { BB_ROLE_TEXT, BB_ROLE_TEXT_SECONDARY, BB_ROLE_TEXT_MUTED };
    static const int grounds[] = { BB_ROLE_BACKGROUND, BB_ROLE_SURFACE, BB_ROLE_ELEVATED };
    bb_palette q = *p;
    double need = bb_gen_tok.contrast_normal;
    int i, j;
    memset(v, 0, sizeof *v);
    v->ok = 1;
    v->text_ratio = 99; v->focus_ratio = 99;
    for (i = 0; i < BB_ROLE_COUNT; i++)
        if (q.c[i] > 0xFFFFFFu) add_issue(v, BB_ISSUE_SYNTAX, i, -1, 0, 0, defaults(which)[i]);
    if (!v->ok) return;
    bb_palette_derive(&q, which);
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++) {
            double c = bb_contrast(q.c[text_roles[i]], q.c[grounds[j]]);
            if (text_roles[i] == BB_ROLE_TEXT && c < v->text_ratio) v->text_ratio = c;
            if (c + 1e-9 < need) {
                /* muted text is derived: a failure there is reported on the secondary text the user edited */
                int role = text_roles[i] == BB_ROLE_TEXT_MUTED ? BB_ROLE_TEXT_SECONDARY : text_roles[i];
                add_issue(v, BB_ISSUE_CONTRAST, role, grounds[j], c, need, suggest(&q, which, role, grounds[j], need));
            }
        }
    {
        double c = bb_contrast(q.c[BB_ROLE_ON_ACCENT], q.c[BB_ROLE_ACCENT]);
        if (c + 1e-9 < need)
            add_issue(v, BB_ISSUE_CONTRAST, BB_ROLE_ACCENT, BB_ROLE_ON_ACCENT, c, need, defaults(which)[BB_ROLE_ACCENT]);
    }
    for (j = 0; j < 2; j++) {
        double c = bb_contrast(q.c[BB_ROLE_FOCUS], q.c[grounds[j]]);
        if (c < v->focus_ratio) v->focus_ratio = c;
        if (c + 1e-9 < 3.0) add_issue(v, BB_ISSUE_FOCUS, BB_ROLE_ACCENT, grounds[j], c, 3.0, defaults(which)[BB_ROLE_ACCENT]);
    }
    /* status colours must stay legible as text/icons on surfaces (>= 3:1, labels/icons supplement colour) */
    for (i = BB_ROLE_SUCCESS; i <= BB_ROLE_INFO; i++) {
        double c = bb_contrast(q.c[i], q.c[BB_ROLE_SURFACE]);
        if (c + 1e-9 < 3.0) add_issue(v, BB_ISSUE_SEMANTIC, BB_ROLE_SURFACE, i, c, 3.0, defaults(which)[BB_ROLE_SURFACE]);
    }
}

/* ------------------------------------------------------------------ theme state */
void bb_theme_init(bb_theme *t) {
    memset(t, 0, sizeof *t);
    t->mode = BBF_THEME_SYSTEM;     /* DESIGN_TOKENS themeModes.default */
    bb_palette_default(&t->saved[0], BB_PAL_DARK);
    bb_palette_default(&t->saved[1], BB_PAL_LIGHT);
    t->draft[0] = t->saved[0];
    t->draft[1] = t->saved[1];
    t->draft_mode = t->mode;
    t->generation = 1;
}

static int effective(const bb_theme *t, int mode) {
    if (mode == BBF_THEME_DARK) return BB_PAL_DARK;
    if (mode == BBF_THEME_LIGHT) return BB_PAL_LIGHT;
    if (!t->os_known) return BB_PAL_DARK;   /* DESIGN_TOKENS themeModes.fallback */
    return t->os_dark ? BB_PAL_DARK : BB_PAL_LIGHT;
}

int bb_theme_effective(const bb_theme *t, int use_draft) { return effective(t, use_draft ? t->draft_mode : t->mode); }

const uint32_t *bb_theme_colors(const bb_theme *t, int use_draft) {
    int w = bb_theme_effective(t, use_draft);
    return use_draft ? t->draft[w].c : t->saved[w].c;
}

static void touch(bb_theme *t) {
    t->generation++;
    t->editing = t->draft_mode != t->mode || memcmp(&t->draft, &t->saved, sizeof t->draft) != 0;
}

void bb_theme_set_os(bb_theme *t, int known, int dark) {
    t->os_known = known ? 1 : 0;
    t->os_dark = dark ? 1 : 0;
    t->generation++;
}

int bb_theme_set_mode(bb_theme *t, int mode) {
    if (mode != BBF_THEME_SYSTEM && mode != BBF_THEME_DARK && mode != BBF_THEME_LIGHT) return BBF_E_ARG;
    t->draft_mode = mode;
    touch(t);
    return BBF_OK;
}

int bb_theme_set_role(bb_theme *t, int which, int role, const char *hex) {
    uint32_t c;
    if ((which != BB_PAL_DARK && which != BB_PAL_LIGHT) || role < 0 || role >= BB_ROLE_COUNT || !bb_role_is_editable(role))
        return BBF_E_ARG;
    if (bb_color_parse(hex, &c) != 0) return BBF_E_FORMAT;
    t->draft[which].c[role] = c;
    t->draft[which].custom = !editable_equal_default(&t->draft[which], which);
    bb_palette_derive(&t->draft[which], which);
    touch(t);
    return BBF_OK;
}

int bb_theme_apply(bb_theme *t, bb_validation *why) {
    bb_validation v[2];
    int i;
    for (i = 0; i < 2; i++) bb_palette_validate(&t->draft[i], i, &v[i]);
    if (why) *why = v[0].ok ? v[1] : v[0];
    if (!v[0].ok || !v[1].ok) return BBF_E_ARG;   /* inaccessible essential combination: rejected, saved unchanged */
    t->saved[0] = t->draft[0];
    t->saved[1] = t->draft[1];
    t->mode = t->draft_mode;
    touch(t);
    return BBF_OK;
}

void bb_theme_cancel(bb_theme *t) {
    t->draft[0] = t->saved[0];
    t->draft[1] = t->saved[1];
    t->draft_mode = t->mode;
    touch(t);
}

void bb_theme_reset_palette(bb_theme *t, int which) {
    if (which != BB_PAL_DARK && which != BB_PAL_LIGHT) return;
    bb_palette_default(&t->draft[which], which);
    touch(t);
}

void bb_theme_reset_all(bb_theme *t) {
    bb_palette_default(&t->draft[0], BB_PAL_DARK);
    bb_palette_default(&t->draft[1], BB_PAL_LIGHT);
    t->draft_mode = BBF_THEME_SYSTEM;
    touch(t);
}

/* ------------------------------------------------------------------ persistence mapping (bbf_settings.h) */
static int load_palette(const bbf_palette *in, int which, bb_palette *out) {
    const char *f[7];
    int i;
    bb_palette p;
    bb_validation v;
    bb_palette_default(&p, which);
    if (in->abi != 1 || in->size < (uint32_t)sizeof *in) return -1;
    if (!strcmp(in->preset, "default")) { *out = p; return 0; }
    if (strcmp(in->preset, "custom") != 0) return -1;
    f[0] = in->background; f[1] = in->surface; f[2] = in->elevated; f[3] = in->border; f[4] = in->accent;
    f[5] = in->text_primary; f[6] = in->text_secondary;
    for (i = 0; i < 7; i++) {
        char tmp[9];
        memcpy(tmp, f[i], 8);
        tmp[8] = 0;
        if (bb_color_parse(tmp, &p.c[bb_gen_tok.editable[i]]) != 0) return -1;
    }
    p.custom = 1;
    bb_palette_derive(&p, which);
    bb_palette_validate(&p, which, &v);
    if (!v.ok) return -1;   /* a stored inaccessible palette is never applied silently */
    *out = p;
    return 0;
}

void bb_theme_from_appearance(bb_theme *t, const bbf_appearance *a, int *fell_back) {
    int fb = 0;
    bb_theme_init(t);
    if (!a || a->abi != 1 || a->size < (uint32_t)sizeof *a) {
        fb = 1;
    } else {
        if (a->mode == BBF_THEME_SYSTEM || a->mode == BBF_THEME_DARK || a->mode == BBF_THEME_LIGHT) t->mode = a->mode;
        else fb = 1;
        if (load_palette(&a->dark, BB_PAL_DARK, &t->saved[0]) != 0) { bb_palette_default(&t->saved[0], BB_PAL_DARK); fb = 1; }
        if (load_palette(&a->light, BB_PAL_LIGHT, &t->saved[1]) != 0) { bb_palette_default(&t->saved[1], BB_PAL_LIGHT); fb = 1; }
    }
    t->draft[0] = t->saved[0];
    t->draft[1] = t->saved[1];
    t->draft_mode = t->mode;
    t->generation++;
    if (fell_back) *fell_back = fb;
}

static void store_palette(const bb_palette *p, bbf_palette *o) {
    char *f[7];
    int i;
    BBF_STRUCT_INIT_HEADER(*o, bbf_palette, 1);
    bbf_strlcpy(o->preset, p->custom ? "custom" : "default", sizeof o->preset);
    f[0] = o->background; f[1] = o->surface; f[2] = o->elevated; f[3] = o->border; f[4] = o->accent;
    f[5] = o->text_primary; f[6] = o->text_secondary;
    for (i = 0; i < 7; i++) bb_color_format(p->c[bb_gen_tok.editable[i]], f[i]);
}

void bb_theme_to_appearance(const bb_theme *t, int locale, bbf_appearance *a) {
    BBF_STRUCT_INIT_HEADER(*a, bbf_appearance, 1);
    a->mode = t->mode;
    a->locale = locale;
    store_palette(&t->saved[0], &a->dark);
    store_palette(&t->saved[1], &a->light);
}
