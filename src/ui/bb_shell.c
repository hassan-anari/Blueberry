/* Native application shell on CUI (owner: B-UI).
 *
 * One window, one shell: leading sidebar (252 px, 68 px rail), top bar (74 px), module tab rail, content, optional
 * trailing agent dock, overlays (search OV-02, job center OV-03, notifications, agent dock OV-01). Colours come only
 * from the semantic resolver (bb_theme), strings only from the catalogs, product strings only from the identity.
 * The same frame function drives the Win32 window and the headless software-rendered surface used by tests.
 * Reference metrics: docs/design/specifications/COMPONENT_SPECIFICATIONS.md. Reused from PR #9
 * (apps/foundation_lab.c @ e078bf7): only the CUI frame/headless-render pattern (sw renderer + viewport); no Lab
 * composition is reused as product UI. */
#include "bb_shell_priv.h"
#ifdef BB_ENG_SUBTITLE_STUDIO
#include "bb_subtitle.h"
#include "bb_semantic_opt.h"   /* PH06-SEM-ACT01 */
#endif
#ifdef BB_ENG_DIRECTOR_STUDIO
#include "bb_director.h"
#endif
#include "bb_shell_calendar.h"   /* PH03-W03-A PLAN-02 */
#include "bb_shell_plan.h"       /* PH03-W06-I01 PLAN-03 */
#include "bb_shell_discovery.h"  /* PH04-DISC-I01 DISC-01..03 */
#include "bb_ui_kit.h"
#include <cui/cui_render.h>
#if defined(BB_UI_WIN32)
#include <cui/cui_app.h>
#include <windows.h>
#endif
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct bb_res { const char *name; const unsigned char *data; size_t size; const char *sha256; } bb_res;
extern const bb_res bb_resources[];

/* ------------------------------------------------------------------ helpers */
void bb_localtime(time_t t, struct tm *out) {
#if defined(_WIN32)
    localtime_s(out, &t);
#else
    struct tm *p = localtime(&t);   /* UI thread only (bb_ui_core.h); copied immediately */
    if (p) *out = *p;
    else memset(out, 0, sizeof *out);
#endif
}
cui_color bb_rgb(uint32_t rgb) {
    cui_color c;
    c.r = (uint8_t)(rgb >> 16); c.g = (uint8_t)(rgb >> 8); c.b = (uint8_t)rgb; c.a = 255;
    return c;
}
cui_color bb_c(bb_shell *sh, int role) { return bb_rgb(bb_theme_colors(&sh->st->theme, 1)[role]); }
cui_color bb_c_saved(bb_shell *sh, int role) { return bb_rgb(bb_theme_colors(&sh->st->theme, 0)[role]); }
const char *bb_t(bb_shell *sh, const char *key) { return bb_tr(sh->st->locale, key); }
int bb_rtl(bb_shell *sh) { return sh->st->locale == BBF_LOCALE_FA; }
/* BB-UX03-I02: copy, never retain. Callers hand in stack buffers (bb_ws_sidebar's tip, bb_nav_row/calendar nm) that die
 * when they return; a later frame (bb_shell_focus_name, the keyboard probe) must read the shell's own bytes. A name longer
 * than the buffer is cut on a UTF-8 code-point boundary so the stored name is always valid text. */
void bb_note_focus(bb_shell *sh, const char *name) {
    size_t n;
    if (!sh) return;
    if (!name) name = "";
    if (name == sh->focus_name) return;
    n = strlen(name);
    if (n >= sizeof sh->focus_name) {
        n = sizeof sh->focus_name - 1;
        while (n > 0 && ((unsigned char)name[n] & 0xC0u) == 0x80u) n--;   /* do not split a multi-byte sequence */
    }
    memmove(sh->focus_name, name, n);
    sh->focus_name[n] = '\0';
}

const bb_icon_glyph_def *bb_icon_glyph_find(const char *name) {
    int lo = 0, hi = bb_icon_glyph_count - 1;
    if (!name) return NULL;
    while (lo <= hi) {
        int mid = (lo + hi) / 2, c = strcmp(bb_icon_glyphs[mid].name, name);
        if (!c) return &bb_icon_glyphs[mid];
        if (c < 0) lo = mid + 1;
        else hi = mid - 1;
    }
    return NULL;
}

const char *bb_icon_glyph(const char *name, int rtl) {
    const bb_icon_glyph_def *d = bb_icon_glyph_find(name);
    if (!d) return NULL;
    return rtl && d->utf8_rtl ? d->utf8_rtl : d->utf8;
}

static cui_color with_alpha(cui_color c, int a) { c.a = (uint8_t)a; return c; }

static const bb_res *res(const char *name) {
    int i;
    for (i = 0; bb_resources[i].name; i++)
        if (!strcmp(bb_resources[i].name, name)) return &bb_resources[i];
    return NULL;
}

/* ------------------------------------------------------------------ icons: Hugeicons glyphs from the icon font
 * Application icons are glyphs of the same font CUI's widgets use (CUI_FONT_ICONS = Blueberry-Hugeicons-SR.ttf), drawn
 * in a square of the requested size; the font's em box is that square (ascent 1000, descent 0, 1000 units/em). */
typedef struct icon_paint { const char *glyph; cui_color color; } icon_paint;

static void paint_glyph(cui_ctx *ui, cui_rect r, const char *glyph, cui_color color) {
    if (glyph) cui_draw_text(ui, CUI_FONT_ICONS, r.w, (cui_vec2){ r.x, r.y }, color, glyph, -1);
}

static void paint_icon(cui_ctx *ui, cui_rect r, void *user) {
    icon_paint *p = (icon_paint *)user;
    paint_glyph(ui, r, p->glyph, p->color);
}

void bb_icon(bb_shell *sh, const char *name, float size, cui_color color) {
    icon_paint p;
    p.glyph = bb_icon_glyph(name, bb_rtl(sh));   /* rtl=mirror ids (send, log-out, ...) use their mirrored glyph */
    if (!p.glyph) { cui_gap(sh->ui, size); return; }
    p.color = cui_color_of(sh->ui, color);
    cui_canvas(sh->ui, NULL, CUI_PX(size), CUI_PX(size), paint_icon, &p, sizeof p);
}

/* ------------------------------------------------------------------ directional icons (one resolver)
 * bb_icon_dir.c decides which way a semantic icon points (EN: collapse left / expand right; FA: collapse right /
 * expand left; playback and time axes never mirror); the answer is a PHYSICAL glyph name. Its Blueberry code point
 * (U+F500 range) is outside CUI's RTL left/right swap set (CUI swaps only its own CUI_ICON_* chevrons/arrows for its
 * built-in widgets), so what is resolved is what is drawn, in every container direction. test_ui_icondir reads the
 * rendered pixels back. */
const char *bb_dir_icon(bb_shell *sh, bb_sem_icon sem) {
    bb_icon_resolved r = bb_icon_resolve(sem, bb_rtl(sh));
    const char *g = r.glyph ? bb_icon_glyph(r.glyph, 0) : NULL;
    return g ? g : CUI_ICON_CHEVRON_RIGHT;
}

/* ------------------------------------------------------------------ sidebar row (spec: 40 h, icon 20, gap 13,
 * selected = elevated fill + accent icon + 3 px leading indicator, disabled = muted + "V2" tag) */
typedef struct nav_paint {
    const char *icon;
    const char *label, *tag;
    cui_color fill, fg, icon_c, ind, tag_c, focus;
    int selected, rtl, collapsed, focused;
    cui_font font;
    float size;
    int hovered;
    cui_color hover;
} nav_paint;

static void paint_nav(cui_ctx *ui, cui_rect r, void *user) {
    nav_paint *p = (nav_paint *)user;
    float ix, tx;
    cui_rect ir;
    if (p->fill.a) cui_draw_rect(ui, r, CUI_CORNERS(8), p->fill);
    else if (p->hovered) cui_draw_rect(ui, r, CUI_CORNERS(8), p->hover);
    if (p->selected) {
        cui_rect ind = { p->rtl ? r.x + r.w - 3 : r.x, r.y + 9, 3, r.h - 18 };
        cui_draw_rect(ui, ind, CUI_CORNERS(1.5f), p->ind);
    }
    if (p->focused) cui_draw_rect_border(ui, r, CUI_CORNERS(8), with_alpha(p->fill, 0), p->focus, 2);
    ix = p->collapsed ? r.x + (r.w - 20) / 2 : (p->rtl ? r.x + r.w - 14 - 20 : r.x + 14);
    ir.x = ix; ir.y = r.y + (r.h - 20) / 2; ir.w = 20; ir.h = 20;
    paint_glyph(ui, ir, p->icon, p->icon_c);
    if (p->collapsed) return;
    {
        cui_text_metrics m = cui_measure_text(ui, p->font, p->size, p->label, -1);
        tx = p->rtl ? ix - 13 - m.width : ix + 20 + 13;
        cui_draw_text(ui, p->font, p->size, (cui_vec2){ tx, r.y + (r.h - m.height) / 2 }, p->fg, p->label, -1);
    }
    if (p->tag && *p->tag) {
        cui_text_metrics m = cui_measure_text(ui, p->font, 11, p->tag, -1);
        float w = m.width + 12, x = p->rtl ? r.x + 10 : r.x + r.w - 10 - w;
        cui_rect tr = { x, r.y + (r.h - 20) / 2, w, 20 };
        cui_draw_rect_border(ui, tr, CUI_CORNERS(6), with_alpha(p->tag_c, 0), p->tag_c, 1);
        cui_draw_text(ui, p->font, 11, (cui_vec2){ x + 6, tr.y + (20 - m.height) / 2 }, p->tag_c, p->tag, -1);
    }
}

void bb_a11y(bb_shell *sh, cui_id id, int role, const char *name, const char *value, unsigned state) {
    cui_a11y(sh->ui, id, (cui_a11y_role)role, name, value, state);
}

bool bb_nav_row(bb_shell *sh, const char *id, const char *icon, const char *label, const char *tag, bool selected,
                bool disabled, bool collapsed) {
    cui_ctx *ui = sh->ui;
    nav_paint p;
    cui_canvas_opts o;
    cui_canvas_result r;
    cui_id cid = cui_make_id(ui, id);
    memset(&p, 0, sizeof p);
    memset(&o, 0, sizeof o);
    o.focusable = !disabled;
    p.icon = bb_icon_glyph(icon, bb_rtl(sh));
    p.label = cui_frame_strdup(ui, label);
    p.tag = tag ? cui_frame_strdup(ui, tag) : NULL;
    p.selected = selected;
    p.rtl = bb_rtl(sh);
    p.collapsed = collapsed;
    p.font = selected ? sh->f_medium : sh->f_regular;
    p.size = 14.5f;
    p.fg = bb_c(sh, disabled ? BB_ROLE_TEXT_MUTED : (selected ? BB_ROLE_TEXT : BB_ROLE_TEXT_SECONDARY));
    p.icon_c = bb_c(sh, disabled ? BB_ROLE_TEXT_MUTED : (selected ? BB_ROLE_ACCENT : BB_ROLE_TEXT_SECONDARY));
    p.ind = bb_c(sh, BB_ROLE_ACCENT);
    p.tag_c = bb_c(sh, BB_ROLE_TEXT_MUTED);
    p.focus = bb_c(sh, BB_ROLE_FOCUS);
    p.focused = cui_focus_visible(ui, cid);
    if (selected) p.fill = bb_c(sh, BB_ROLE_ELEVATED);
    /* Hover (owner report 2026-12-08): 27f99c6 called cui_request_redraw() on EVERY frame while a row stayed hovered,
     * i.e. continuous rendering under a resting pointer, and painted nothing for it. Now the row paints the hover
     * tint from the previous frame's answer and the frame asks for exactly one more frame when the hovered row
     * changes (frame(): nav_hover vs nav_hover_next). A resting pointer costs nothing. */
    p.hovered = !selected && !disabled && sh->nav_hover == cid;
    p.hover = with_alpha(bb_c(sh, BB_ROLE_TEXT), 15);   /* the shell's hover tint (+6 % text, sync_theme) */
    r = cui_canvas_ex(ui, id, collapsed ? CUI_PX(40) : CUI_FILL, CUI_PX(40), paint_nav, &p, sizeof p, &o);
    if (r.hovered && !selected && !disabled) sh->nav_hover_next = cid;
    if (!strcmp(id, "nav-settings")) sh->probe_nav_rect = cui_last_rect(ui);
    {
        char nm[160];
        snprintf(nm, sizeof nm, "%s%s%s", label, tag ? ", " : "", tag ? tag : "");
        bb_a11y(sh, cid, CUI_A11Y_LIST_ITEM, nm, "", (selected ? CUI_A11Y_SELECTED : 0u) | (disabled ? CUI_A11Y_DISABLED : 0u));
    }
    if (cui_focused_id(ui) == cid) {
        bb_note_focus(sh, label);
        sh->nav_focus_row = cid;   /* BB-UX03: sidebar() reveals it when the focus came from the keyboard */
    }
    if (collapsed || disabled) cui_tooltip(ui, disabled ? bb_t(sh, "nav.editor_tip") : label);
    return !disabled && r.clicked;
}

/* ------------------------------------------------------------------ panels and text */
cui_id bb_panel_begin(bb_shell *sh, const char *title, const char *icon) { return bb_panel_begin_id(sh, NULL, title, icon); }
cui_id bb_panel_begin_id(bb_shell *sh, const char *box_id, const char *title, const char *icon) {
    cui_id id = cui_column_begin(sh->ui, &(cui_box){ .id = box_id, .bg = bb_c(sh, BB_ROLE_SURFACE), .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER),
                                         .radius = 12, .pad = 16, .gap = 12, .width = CUI_FILL });
    if (title) {
        cui_row(sh->ui, .gap = 8) {
            if (icon) bb_icon(sh, icon, 18, bb_c(sh, BB_ROLE_TEXT_SECONDARY));
            cui_text(sh->ui, title, .font = sh->f_semibold, .size = 16.5f, .color = bb_c(sh, BB_ROLE_TEXT));
        }
    }
    return id;
}
void bb_panel_end(bb_shell *sh) { cui_box_end(sh->ui); }

void bb_page_title(bb_shell *sh, const char *title, const char *sub) {
    cui_column(sh->ui, .gap = 2) {
        cui_text(sh->ui, title, .font = sh->f_semibold, .size = 26, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true);
        if (sub) cui_text(sh->ui, sub, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .nowrap = true);
    }
}

void bb_status_line(bb_shell *sh, const char *icon, int role, const char *text) {
    cui_row(sh->ui, .gap = 8, .align = CUI_ALIGN_START) {
        bb_icon(sh, icon, 16, bb_c(sh, role));
        cui_text(sh->ui, text, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
    }
}

/* ------------------------------------------------------------------ theme -> CUI tokens (every frame, so CUI's own
 * mode animation can never leak its palette; one semantic resolver, no per-screen colours) */
static void sync_theme(bb_shell *sh) {
    cui_theme *t = cui_theme_get(sh->ui);
    const uint32_t *c = bb_theme_colors(&sh->st->theme, 1);
    int dark = bb_theme_effective(&sh->st->theme, 1) == BB_PAL_DARK;
    cui_color tx = bb_rgb(c[BB_ROLE_TEXT]);
    if ((cui_get_theme_mode(sh->ui) == CUI_THEME_DARK) != dark) cui_set_theme(sh->ui, dark ? CUI_THEME_DARK : CUI_THEME_LIGHT);
    t->colors[CUI_TOKEN_BACKGROUND] = bb_rgb(c[BB_ROLE_BACKGROUND]);
    t->colors[CUI_TOKEN_SURFACE] = bb_rgb(c[BB_ROLE_SURFACE]);
    t->colors[CUI_TOKEN_SURFACE_RAISED] = bb_rgb(c[BB_ROLE_ELEVATED]);
    t->colors[CUI_TOKEN_SURFACE_MUTED] = bb_rgb(c[BB_ROLE_ELEVATED]);
    t->colors[CUI_TOKEN_FOREGROUND] = tx;
    t->colors[CUI_TOKEN_TEXT_SECONDARY] = bb_rgb(c[BB_ROLE_TEXT_SECONDARY]);
    t->colors[CUI_TOKEN_TEXT_MUTED] = bb_rgb(c[BB_ROLE_TEXT_MUTED]);
    t->colors[CUI_TOKEN_BORDER] = bb_rgb(c[BB_ROLE_BORDER]);
    t->colors[CUI_TOKEN_BORDER_SUBTLE] = bb_rgb(bb_color_mix(c[BB_ROLE_BORDER], c[BB_ROLE_SURFACE], 0.45));
    t->colors[CUI_TOKEN_BORDER_STRONG] = bb_rgb(c[BB_ROLE_TEXT_MUTED]);
    t->colors[CUI_TOKEN_ACCENT] = bb_rgb(c[BB_ROLE_ACCENT]);
    t->colors[CUI_TOKEN_ACCENT_STRONG] = bb_rgb(c[BB_ROLE_ACCENT_HOVER]);
    t->colors[CUI_TOKEN_ACCENT_SUBTLE] = bb_rgb(bb_color_mix(c[BB_ROLE_SURFACE], c[BB_ROLE_ACCENT], 0.12));
    t->colors[CUI_TOKEN_ACCENT_FOREGROUND] = bb_rgb(c[BB_ROLE_ON_ACCENT]);
    t->colors[CUI_TOKEN_SUCCESS] = bb_rgb(c[BB_ROLE_SUCCESS]);
    t->colors[CUI_TOKEN_WARNING] = bb_rgb(c[BB_ROLE_WARNING]);
    t->colors[CUI_TOKEN_DANGER] = bb_rgb(c[BB_ROLE_ERROR]);
    t->colors[CUI_TOKEN_INFO] = bb_rgb(c[BB_ROLE_INFO]);
    t->colors[CUI_TOKEN_CONTROL_ON] = bb_rgb(c[BB_ROLE_ACCENT]);
    t->colors[CUI_TOKEN_CONTROL_GLYPH] = bb_rgb(c[BB_ROLE_ON_ACCENT]);
    t->colors[CUI_TOKEN_CONTROL_TRACK] = bb_rgb(c[BB_ROLE_BORDER]);
    t->colors[CUI_TOKEN_CONTROL_TRACK_HOVER] = bb_rgb(bb_color_mix(c[BB_ROLE_BORDER], c[BB_ROLE_TEXT_MUTED], 0.4));
    t->colors[CUI_TOKEN_CONTROL_THUMB] = bb_rgb(c[BB_ROLE_TEXT_SECONDARY]);
    t->colors[CUI_TOKEN_CONTROL_THUMB_ON] = bb_rgb(c[BB_ROLE_ON_ACCENT]);
    t->colors[CUI_TOKEN_HOVER] = with_alpha(tx, 15);    /* +6 % text tint */
    t->colors[CUI_TOKEN_ACTIVE] = with_alpha(tx, 31);   /* +12 % */
    t->colors[CUI_TOKEN_SCRIM] = with_alpha(bb_rgb(0), 140);   /* 55 % */
    t->colors[CUI_TOKEN_FOCUS_RING] = bb_rgb(c[BB_ROLE_FOCUS]);
    t->colors[CUI_TOKEN_SERIES_1] = bb_rgb(c[BB_ROLE_TEXT_SECONDARY]);
    t->colors[CUI_TOKEN_SERIES_2] = bb_rgb(c[BB_ROLE_ACCENT]);
    t->colors[CUI_TOKEN_SERIES_3] = bb_rgb(c[BB_ROLE_INFO]);
    t->colors[CUI_TOKEN_SERIES_4] = bb_rgb(c[BB_ROLE_SUCCESS]);
    t->colors[CUI_TOKEN_SERIES_5] = bb_rgb(c[BB_ROLE_WARNING]);
    t->colors[CUI_TOKEN_SERIES_6] = bb_rgb(c[BB_ROLE_ERROR]);
    t->radius_control = (float)bb_gen_tok.radius_controls[1];
    t->radius_panel = (float)bb_gen_tok.radius_cards[1];
    t->radius_surface = 14;                      /* dialogs (component spec) */
    t->control_sm = 30; t->control_md = (float)bb_gen_tok.control_height[0]; t->control_lg = (float)bb_gen_tok.control_height[1];
    t->text_xs = 11.5f; t->text_sm = 13; t->text_body = (float)bb_gen_tok.body[0]; t->text_lg = 16.5f;
    t->heading[0] = 26; t->heading[1] = 20; t->heading[2] = 16.5f; t->heading[3] = 15;
    {   /* minimal shadow, floating layers only */
        int i;
        for (i = 0; i < 2; i++) {
            t->shadow_resting[i].alpha = 0;
            t->shadow_raised[i].alpha = 0;
        }
    }
    sh->applied_generation = sh->st->theme.generation;
}

static void sync_strings(bb_shell *sh) {
    static cui_strings s;
    static int built_for = -1;
    int i;
    if (built_for == sh->st->locale) return;
    memset(&s, 0, sizeof s);
    for (i = 0; i < 7; i++) {
        char k[24];
        snprintf(k, sizeof k, "cal.wd.%d", i);
        s.weekday[i] = bb_t(sh, k);
        snprintf(k, sizeof k, "cal.wds.%d", i);
        s.weekday_short[i] = bb_t(sh, k);
        s.weekday_min[i] = bb_t(sh, k);
    }
    for (i = 0; i < 12; i++) {
        char k[24];
        snprintf(k, sizeof k, "cal.gm.%d", i);
        s.month[i] = bb_t(sh, k);
        s.month_short[i] = bb_t(sh, k);
    }
    cui_set_strings(sh->ui, &s);
    built_for = sh->st->locale;
}

/* ------------------------------------------------------------------ fonts: Inter 4.1 + Vazirmatn 33.003 (one stack) */
static int load_fonts(bb_shell *sh) {
    static const char *names[6] = { "Inter-Regular.ttf", "Inter-Medium.ttf", "Inter-SemiBold.ttf",
                                    "Vazirmatn-Regular.ttf", "Vazirmatn-Medium.ttf", "Vazirmatn-SemiBold.ttf" };
    cui_font f[6];
    int i;
    for (i = 0; i < 6; i++) {
        const bb_res *r = res(names[i]);
        f[i] = r ? cui_font_load_memory(sh->ui, r->data, r->size, false) : -1;
        if (f[i] < 0) return 0;
    }
    for (i = 0; i < 3; i++) cui_font_add_fallback(sh->ui, f[i], f[i + 3]);   /* Persian glyphs via Vazirmatn */
    cui_font_set_role(sh->ui, CUI_FONT_BODY, f[0]);
    cui_font_set_role(sh->ui, CUI_FONT_MEDIUM, f[1]);
    cui_font_set_role(sh->ui, CUI_FONT_DISPLAY, f[2]);           /* no second (Geist) display stack */
    cui_font_set_role(sh->ui, CUI_FONT_MONO, f[0]);              /* CUI's Geist Mono is not shipped; tabular Inter */
    {   /* one icon font for CUI's widget icons (CUI_ICON_* code points) and the shell's icons: Hugeicons Stroke Rounded
         * 4.4.0 (MIT), assets/ui/icons/Blueberry-Hugeicons-SR.ttf, verified at build time (tools/bb_iconfont_check.py) */
        const bb_res *r = res("Blueberry-Hugeicons-SR.ttf");
        cui_font ic = r ? cui_font_load_memory(sh->ui, r->data, r->size, false) : -1;
        if (ic < 0) return 0;
        cui_font_set_role(sh->ui, CUI_FONT_ICONS, ic);
    }
    sh->f_regular = CUI_FONT_BODY;
    sh->f_medium = CUI_FONT_MEDIUM;
    sh->f_semibold = f[2];
    return 1;
}

/* ------------------------------------------------------------------ chrome */
static const char *nav_label(bb_shell *sh, const char *key) {
    char k[40];
    snprintf(k, sizeof k, "nav.%s", key);
    return bb_t(sh, k);
}

/* BB-UX02 S-07: focused editors collapse the sidebar to the rail below 1600 px logical. The saved preference is never
 * changed by this; expanding it from the rail in the editor wins for the rest of that visit (rail_override). */
static int sidebar_collapsed_now(bb_shell *sh) {
    const char *rid = bb_router_id(bb_router_current(&sh->st->router)->index);
    sh->rail_auto = !sh->st->sidebar_collapsed && bb_route_is_focused_editor(rid) && bb_layout_editor_rail((float)sh->width);
    if (!sh->rail_auto) sh->rail_override = 0;
    return sh->st->sidebar_collapsed || (sh->rail_auto && !sh->rail_override);
}

/* BB-UX03 (Media I05-F1, Publishing PH07-PUB-QA01): a sidebar row that receives KEYBOARD focus is scrolled into the
 * "sidebar-nav" viewport (Packages and Settings sit below it at 1280 x 720), with a 4 px margin so the whole row and its
 * focus ring show. Once per focus change, the least movement, from the latest layout (retried for a few frames until
 * the rectangles are known), so a wheel scroll afterwards is never pulled back. Pointer focus (a click) never scrolls;
 * the expanded sidebar, the collapsed rail and the focused-editor rail behave alike; nothing is saved. */
#define NAV_REVEAL_MARGIN 4.0f
static void nav_reveal(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    cui_id f = sh->nav_focus_row;
    cui_rect r, v, l;
    if (f != sh->nav_reveal_last) {
        sh->nav_reveal_last = f;
        sh->nav_reveal_tries = f && cui_focus_visible(ui, f) ? 4 : 0;
    }
    if (sh->nav_reveal_tries <= 0) return;
    r = cui_get_rect(ui, f);
    v = cui_get_rect(ui, cui_make_id(ui, "sidebar-nav"));
    l = cui_get_rect(ui, cui_make_id(ui, "sidebar-nav-list"));
    if (r.h > 0 && v.h > 0 && l.h > 0) {
        float off = v.y - l.y, ty = off, top = r.y - NAV_REVEAL_MARGIN, bot = r.y + r.h + NAV_REVEAL_MARGIN;
        if (top < v.y || bot - top > v.h) ty = off - (v.y - top);
        else if (bot > v.y + v.h) ty = off + (bot - (v.y + v.h));
        if (ty < 0) ty = 0;
        if (ty < off - 0.25f || ty > off + 0.25f) cui_scroll_to(ui, "sidebar-nav", ty);
        sh->nav_reveal_tries = 0;
        sh->nav_reveal_count++;
    } else {
        sh->nav_reveal_tries--;
    }
    cui_request_redraw(ui);
}

static void sidebar(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    int collapsed, i;
    const char *active = bb_router_active_nav(&sh->st->router);
    /* UI-POLISH-02: the width follows mo_side (0 expanded .. 1 collapsed); the rows switch to the rail layout once the
     * width no longer fits labels, and the column clips while it moves. Settled widths are exactly 252 / 68. */
    float w = 252.0f - (252.0f - 68.0f) * sh->mo_side.value;
    collapsed = w < 200.0f;
    cui_column(ui, .width = CUI_PX(w), .height = CUI_FILL, .pad_x = 14, .pad_top = 16, .pad_bottom = 14, .clip = sh->mo_side.active,
               .gap = 2, .bg = bb_c(sh, BB_ROLE_BACKGROUND), .id = "sidebar") {
        /* product identity (central) + collapse control */
        cui_row(ui, .gap = 10, .pad_x = collapsed ? 0 : 6, .pad_bottom = 14, .justify = collapsed ? CUI_JUSTIFY_CENTER : CUI_JUSTIFY_START) {
            if (!collapsed) {
                bb_icon(sh, "sparkles", 22, bb_c(sh, BB_ROLE_ACCENT));   /* placeholder mark (identity: builtin) */
                cui_text(ui, bb_identity_short(sh->st->locale), .font = sh->f_semibold, .size = 19, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true);
                cui_spacer(ui);
            }
            bool hit = cui_icon_button(ui, bb_dir_icon(sh, collapsed ? BB_SEM_SIDEBAR_EXPAND : BB_SEM_SIDEBAR_COLLAPSE), .size = CUI_SIZE_SM,
                                       .tooltip = bb_t(sh, collapsed ? "shell.expand" : "shell.collapse"));
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, collapsed ? "shell.expand" : "shell.collapse"), "", 0);
            if (hit && sh->rail_auto) sh->rail_override = !sh->rail_override;   /* auto rail: session-only, pref untouched */
            else if (hit) {
                sh->st->sidebar_collapsed = !collapsed;
                bb_ui_state_save_ui(sh->st, "ui.sidebar_collapsed");
            }
            if (cui_focused_id(ui) == cui_last_id(ui)) bb_note_focus(sh, bb_t(sh, collapsed ? "shell.expand" : "shell.collapse"));
        }
        /* Phase 03: the module list scrolls when the window is short (1280 x 720 minimum), so the workspace identity
         * below it is always visible; at the standard size nothing scrolls and the layout is unchanged */
        sh->nav_focus_row = 0;
        cui_scroll(ui, .id = "sidebar-nav", .width = CUI_FILL, .height = CUI_FILL) {
            cui_column(ui, .id = "sidebar-nav-list", .width = CUI_FILL, .gap = 2) {
                for (i = 0; i < BB_SIDEBAR_COUNT; i++) {
                    const bb_gen_nav *n = &bb_gen_sidebar[i];
                    char id[32];
                    if (!strcmp(n->key, "templates")) {
                        cui_gap(ui, 6);
                        cui_box(ui, .height = CUI_PX(1), .width = CUI_FILL, .bg = bb_c(sh, BB_ROLE_BORDER)) {}
                        cui_gap(ui, 6);
                    }
                    snprintf(id, sizeof id, "nav-%s", n->key);
                    if (bb_nav_row(sh, id, n->icon, nav_label(sh, n->key), n->disabled ? bb_t(sh, "nav.v2_tag") : NULL,
                                   !strcmp(active, n->key), n->disabled != 0, collapsed != 0)) {
                        bbf_error e;
                        const char *target = n->target;
#ifdef BB_ENG_DIRECTOR_STUDIO
                        if (!strcmp(n->key, "director")) bb_router_navigate_id(&sh->st->router, "DIR-03", NULL, 0, &e);   /* PH05-DS-I01 */
#else
                        if (!strcmp(n->key, "director")) bb_router_navigate_id(&sh->st->router, "DIR-01", NULL, 0, &e);
#endif
                        else bb_router_navigate_path(&sh->st->router, target, &e);
                    }
                }
            }
        }
        nav_reveal(sh);
        cui_gap(ui, 8);
        /* Phase 03: the open workspace and brand (real identity from the live context), local/online and sync state;
         * the switcher opens AUTH-03 */
        bb_ws_sidebar(sh, collapsed);
    }
    cui_box(ui, .width = CUI_PX(1), .height = CUI_FILL, .bg = bb_c(sh, BB_ROLE_BORDER)) {}
}

/* icon-only controls have no text for the accessible name: name them from their tooltip (BB-CUI-003) */
static bool named(bb_shell *sh, bool hit, const char *name, bool disabled) {
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, name, "", disabled ? CUI_A11Y_DISABLED : 0u);
    return hit;
}

/* Top bar (74 h). Phase 03:
 *  UI-POLISH-06 the shared Back control (bb_back_control) is the first element on every page;
 *  UI-POLISH-07 the Overview uses the same header as every other page: Back + title, no subtitle, no date line;
 *  UI-POLISH-05 Search is a compact 38 x 38 icon button opening the existing OV-02 palette (Ctrl K unchanged), and the
 *               header icon actions share one component with 38 x 38 hit areas, 20 px glyphs and a 4 px gap. */
static void topbar(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bb_location *loc = bb_router_current(&sh->st->router);
    char key[40];
    const char *title, *sub = NULL;
    if (loc->index == BB_ROUTE_LIB_INDEX) snprintf(key, sizeof key, "screen.LIB-01");
    else snprintf(key, sizeof key, "screen.%s", bb_router_id(loc->index));
    title = bb_t(sh, key);
    if (loc->index < BB_SCREEN_COUNT && !strcmp(bb_gen_screens[loc->index].module, "Settings")) { title = bb_t(sh, "set.title"); sub = bb_t(sh, "set.sub"); }
    /* BB-UX02 S-06: the page title matches the navigation label that opened it (nav "Packages" -> "Packages") */
    if (!strcmp(bb_router_active_nav(&sh->st->router), "packages")) title = bb_t(sh, "nav.packages");
    /* BB-UX02 S-06: crumbs the page set last frame (bb_shell_context); dropped when the page stops setting them */
    if (!sh->ctx.fresh || sh->ctx.route != loc->index) sh->ctx.n = 0;
    sh->ctx.fresh = 0;
    {   /* PH03-W01 D-1 / D-5: Content Board subtitle (counts + sync), Content Detail breadcrumb */
        static char ct[400], cs[300];
        int avail = loc->index < BB_SCREEN_COUNT && sh->st->router.state[loc->index] == BBF_ROUTE_AVAILABLE;
        ct[0] = cs[0] = 0;
        if (avail && (bb_content_header(sh, loc->index, ct, sizeof ct, cs, sizeof cs) ||
                      bb_brand_header(sh, loc->index, ct, sizeof ct, cs, sizeof cs))) {
            if (ct[0]) title = ct;
            if (cs[0]) sub = cs;
        }
#ifdef BB_ENG_MEDIA_WORKFLOW
        else if (avail && bb_media_header(sh, loc->index, ct, sizeof ct, cs, sizeof cs)) {   /* PH06-MA-I02 MEDIA-01 subtitle, MEDIA-02 breadcrumb */
            if (ct[0]) title = ct;
            if (cs[0]) sub = cs;
        }
#endif
        if (avail && bb_calendar_header(sh, loc->index, cs, sizeof cs) && cs[0]) sub = cs;   /* PH03-W03-A */
        if (avail && bb_analytics_header(sh, loc->index, ct, sizeof ct) && ct[0]) title = ct;   /* PH08-ANL-I01 */
        if (avail && bb_publish_header(sh, loc->index, ct, sizeof ct) && ct[0]) title = ct;   /* PH07-PUB-I01 */
        if (avail && bb_plan_header(sh, loc->index, cs, sizeof cs) && cs[0]) sub = cs;       /* PH03-W06-I01 */
        if (avail && bb_discovery_header(sh, loc->index, ct, sizeof ct, cs, sizeof cs)) {   /* PH04-DISC-I01 */
            if (ct[0]) title = ct;
            sub = cs[0] ? cs : NULL;
        }
    }
    cui_row(ui, .height = CUI_PX(74), .width = CUI_FILL, .pad_x = 22, .gap = 10, .align = CUI_ALIGN_CENTER, .id = "topbar") {
        bb_back_control(sh);
        if (sh->ctx.n > 0) {
            const char *labels[BB_CTX_MAX];
            int i, hit;
            for (i = 0; i < sh->ctx.n; i++) labels[i] = sh->ctx.label[i];
            cui_column(ui, .gap = 2) {
                cui_text(ui, title, .font = sh->f_semibold, .size = 26, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true);
                hit = bb_breadcrumb(sh, "page-ctx", labels, sh->ctx.n);
            }
            if (hit >= 0 && sh->ctx.route_id[hit][0]) {
                bbf_error e;
                const char *param = sh->ctx.param[hit];
                char cnt[37];
                /* BB-PRODUCT-I01: a page crumb stays in the page's module, so it keeps the route's content context */
                bbf_strlcpy(cnt, loc->cnt, sizeof cnt);
                bb_router_navigate_ctx(&sh->st->router, sh->ctx.route_id[hit], param[0] ? &param : NULL, param[0] ? 1 : 0, cnt, &e);
            }
        } else bb_page_title(sh, title, sub);
        cui_spacer(ui);
#ifdef BB_ENG_SUBTITLE_STUDIO
        if (loc->index < BB_SCREEN_COUNT && sh->st->router.state[loc->index] == BBF_ROUTE_AVAILABLE && !strncmp(bb_router_id(loc->index), "SUB-0", 5)) bb_ss_header_actions(sh);   /* PH06-SS-I01 / I03 */
#endif
        if (loc->index == bb_router_find_id("AGENT-01")) bb_agent_topbar_actions(sh);   /* Phase 04 (L-AGENT-UI) */
        if (loc->index == bb_router_find_id("HOME-01")) {
            if (cui_button(ui, bb_t(sh, "shell.ask_agent"), .variant = CUI_BUTTON_GHOST, .icon = CUI_ICON_SPARKLES, .shortcut = "Ctrl J"))
                sh->dock_open = !sh->dock_open;
            sh->dock_opener = cui_last_id(ui);
            /* creating content needs workspace storage (C); disabled with the reason, never a fake item */
            cui_button(ui, bb_t(sh, "home.new_content"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_PLUS, .disabled = true,
                       .tooltip = bb_t(sh, "home.storage_unavailable"));
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "home.new_content"), "", CUI_A11Y_DISABLED);
            cui_gap(ui, 6);
        }
        if (loc->index < BB_SCREEN_COUNT && sh->st->router.state[loc->index] == BBF_ROUTE_AVAILABLE) {
            bb_content_header_actions(sh, loc->index);
#ifdef BB_ENG_MEDIA_WORKFLOW
            if (!strncmp(bb_router_id(loc->index), "MEDIA-0", 7))
                bb_media_header_actions(sh, loc->index);   /* PH06-MA-I02: Import (MEDIA-01); Relink, Transcribe, Open in Subtitle Studio (MEDIA-02) */
#endif
            bb_calendar_header_actions(sh, loc->index);
            bb_brand_header_actions(sh, loc->index);   /* PH03-W05-I01 BRAND-01: Agent review (unavailable), History, Edit */
            bb_discovery_header_actions(sh, loc->index);   /* PH04-DISC-I01 DISC-01..03: Import link / Add reference */
        }
        cui_row(ui, .gap = 4, .align = CUI_ALIGN_CENTER, .id = "topbar-actions") {
            if (bb_icon_btn(sh, "hdr-search", CUI_ICON_SEARCH, bb_t(sh, "shell.search_short"), "Ctrl K", false, sh->search_open))
                sh->search_open = true;
            /* OV-03 triggers: one overlay state (bb_shell_jobs.c); the same trigger toggles, the other switches the tab */
            bb_overlay_trigger(sh, BB_OV_TRIGGER_JOBS, BB_OV_JOBS,
                               bb_icon_btn(sh, "hdr-jobs", CUI_ICON_LIST_CHECKS, bb_t(sh, "shell.jobs"), NULL, false, sh->overlay == BB_OV_JOBS));
            bb_job_center(sh);             /* OV-03 popover anchored to the jobs button (frozen design) */
            bb_overlay_trigger(sh, BB_OV_TRIGGER_BELL, BB_OV_NOTIF,
                               bb_icon_btn(sh, "hdr-notif", CUI_ICON_BELL, bb_t(sh, "shell.notifications"), NULL, false, sh->overlay == BB_OV_NOTIF));
            bb_icon_btn(sh, "hdr-help", CUI_ICON_CIRCLE_HELP, bb_t(sh, "shell.help"), NULL, true, false);
            /* AUTH-01: the account entry opens the account page; it states honestly what is available */
            if (bb_icon_btn(sh, "hdr-account", CUI_ICON_CIRCLE_USER, bb_t(sh, "shell.account"), NULL, false,
                            loc->index == bb_router_find_id("AUTH-01") || loc->index == bb_router_find_id("AUTH-02"))) {
                bbf_error e;
                bb_router_navigate_id(&sh->st->router, "AUTH-01", NULL, 0, &e);
            }
        }
    }
}

static void tab_rail(bb_shell *sh) {
    const bb_location *loc = bb_router_current(&sh->st->router);
    int tabs[16], n, i, sel = -1;
    const char *items[16];
    char key[48];
    if (loc->index >= BB_SCREEN_COUNT) return;
    if (!strcmp(bb_gen_screens[loc->index].module, "Settings")) return;   /* settings use the vertical rail (SET-01) */
    if (!strcmp(bb_router_id(loc->index), "PLAN-04")) return;   /* PH03-W01 D-2: a detail page has no planning tab bar */
#ifdef BB_ENG_SUBTITLE_STUDIO
    if (!strncmp(bb_router_id(loc->index), "SUB-0", 5) && sh->st->router.state[loc->index] == BBF_ROUTE_AVAILABLE) return;   /* the Studio draws its own tab row (SUB-01..04 design) */
#endif
    if (!strcmp(bb_router_id(loc->index), "DISC-03")) return;   /* PH04-DISC-I01: the reference detail is a detail page */
    if (!strcmp(bb_router_id(loc->index), "SOC-03")) return;    /* PH07-PUB-I01: composer is a detail (breadcrumb, no tab strip) */
    n = bb_router_tabs(loc->index, tabs, 16);
    if (n < 2) return;
    for (i = 0; i < n; i++) {
        snprintf(key, sizeof key, "tab.%s", bb_gen_screens[tabs[i]].tab);
        items[i] = bb_t(sh, key);
        if (tabs[i] == loc->index) sel = i;
    }
    if (sel < 0) sel = 0;
    /* sub-nav row: module tabs at the start; PH03-W03-A-R02 (QA #102 D-03) adds the page's end slot, so a page's own
     * controls sit end-aligned in this row (prototype shell `subnav`) instead of a second toolbar row. One dispatch per
     * page that uses it; the row itself is unchanged for every other page (shared shell hook, see BB-UX01 P3). */
    cui_row(sh->ui, .pad_x = 26, .pad_bottom = 8, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER, .id = "subnav") {
        int before = sel;
        cui_segmented(sh->ui, "module-tabs", items, n, &sel, .size = CUI_SIZE_MD);
        if (sel != before) {
            bbf_error e;
            char cnt[37];
            bbf_strlcpy(cnt, loc->cnt, sizeof cnt);   /* BB-PRODUCT-I01: a module tab keeps the route's content context */
            bb_router_navigate_ctx(&sh->st->router, bb_router_id(tabs[sel]), NULL, 0, cnt, &e);
        }
        if (sh->st->router.state[loc->index] == BBF_ROUTE_AVAILABLE && loc->index == bb_router_find_id("PLAN-02")) {
            cui_spacer(sh->ui);
            bb_calendar_subnav(sh, loc->index);
        }
    }
}

static void overlays(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    /* OV-02 global search: real search over the registered screens; content search needs storage (said so) */
    if (sh->search_open) {
        cui_command cmds[BB_SCREEN_COUNT + 1];
        int idx[BB_SCREEN_COUNT], n = bb_router_search(sh->st->locale, "", idx, BB_SCREEN_COUNT), i, pick;
        for (i = 0; i < n; i++) {
            char key[32];
            snprintf(key, sizeof key, "screen.%s", bb_gen_screens[idx[i]].id);
            memset(&cmds[i], 0, sizeof cmds[i]);
            cmds[i].title = bb_t(sh, key);
            cmds[i].group = bb_t(sh, "search.screens");
            cmds[i].shortcut = bb_gen_screens[idx[i]].id;
        }
        pick = cui_command_palette(ui, &sh->search_open, cmds, n);
        if (pick >= 0) {
            bbf_error e;
            bb_router_navigate_id(&sh->st->router, bb_gen_screens[idx[pick]].id, NULL, 0, &e);
            sh->search_open = false;
        }
    }
}

/* OV-01 dock on the trailing edge (right in LTR, left in RTL: the row's direction places it). UI-POLISH-02: it slides
 * open/closed by its width with a fade (mo_dock). Its controls exist only while it is open or opening: a closing dock
 * is an empty surface, so Tab, UIA and the pointer never reach controls that are going away; closing it with its own
 * button returns focus to "Ask Agent". */
/* PH04-L02 QA-L-05: below BB_DOCK_PUSH_MIN_W the pushed dock left the page too narrow for its content's minimum width,
 * so the row overflowed and the dock's Close, composer and Send were laid out past the window edge at 1280 x 720 and
 * 1366 x 768 (inherited from the accepted shell, bf29a61). There the open dock now OVERLAYS the content instead of
 * pushing it (SCREEN_SPECIFICATIONS OV-01 "Overlays content below 1280 px instead of pushing it", applied where pushing
 * does not fit; frozen OV-01 overlay geometry: below the 74 px top bar, 12 px from the trailing and bottom edges, radius
 * 12, floating elevation; trailing edge mirrored in RTL). The page keeps its full width, so the Overview's contextual
 * actions stay where they are (Ask Agent in the top bar is never covered). Wider windows keep the accepted push layout. */
#define BB_DOCK_PUSH_MIN_W 1440

static int dock_overlays(bb_shell *sh) { return sh->width < BB_DOCK_PUSH_MIN_W; }

static void agent_dock_frame_click_guard(cui_ctx *ui) {
    /* an overlay panel takes the pointer: a click on its empty surface must not reach the page under it. A plain box
     * is not hit-opaque in CUI, an unpainted canvas is (not focusable, not in the accessibility tree). */
    cui_canvas(ui, "agent-dock-guard", CUI_FILL, CUI_FILL, NULL, NULL, 0);
}

static void agent_dock(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    float d = sh->mo_dock.value;
    int over = dock_overlays(sh);
    if (d <= 0.0f && !sh->dock_open) return;
    if (!over) cui_box(ui, .width = CUI_PX(1), .height = CUI_FILL, .bg = bb_c(sh, BB_ROLE_BORDER), .opacity = d > 0.001f ? d : 0.001f) {}
    if (!sh->dock_open) {   /* closing: the surface only */
        if (over) cui_box(ui, .width = CUI_PX(340.0f * d), .height = CUI_FILL, .radius = 12, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER),
                          .elevation = CUI_ELEVATION_FLOATING, .bg = bb_c(sh, BB_ROLE_SURFACE), .opacity = d > 0.001f ? d : 0.001f) {}
        else cui_box(ui, .width = CUI_PX(340.0f * d), .height = CUI_FILL, .bg = bb_c(sh, BB_ROLE_SURFACE), .opacity = d > 0.001f ? d : 0.001f) {}
        return;
    }
    if (over) {
        cui_box_begin(ui, &(cui_box){ .dir = CUI_STACK, .width = CUI_PX(340.0f * (d > 0.001f ? d : 0.001f)), .height = CUI_FILL, .radius = 12,
                                      .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .elevation = CUI_ELEVATION_FLOATING,
                                      .clip = true, .opacity = d > 0.001f ? d : 0.001f, .bg = bb_c(sh, BB_ROLE_SURFACE), .id = "agent-dock-overlay" });
        agent_dock_frame_click_guard(ui);
    }
    cui_column(ui, .width = over ? CUI_FILL : CUI_PX(340.0f * (d > 0.001f ? d : 0.001f)), .height = CUI_FILL, .pad = 16, .gap = 12,
               .clip = sh->mo_dock.active, .opacity = over ? 0.0f : (d > 0.001f ? d : 0.001f), .bg = over ? (cui_color){ 0 } : bb_c(sh, BB_ROLE_SURFACE),
               .id = "agent-dock") {
        cui_row(ui, .gap = 8) {
            bb_icon(sh, "sparkles", 18, bb_c(sh, BB_ROLE_ACCENT));
            cui_text(ui, bb_t(sh, "agent.title"), .font = sh->f_semibold, .size = 16.5f, .color = bb_c(sh, BB_ROLE_TEXT));
            cui_spacer(ui);
            if (named(sh, cui_icon_button(ui, CUI_ICON_X, .size = CUI_SIZE_SM, .tooltip = bb_t(sh, "common.close")), bb_t(sh, "common.close"), false)) {
                sh->dock_open = false;
                if (sh->dock_opener) cui_focus_id(ui, sh->dock_opener);
            }
        }
        bb_agent_dock_body(sh);   /* Phase 04 (L-AGENT-UI): the Agent itself, sharing AGENT-01's conversation and draft */
    }
    if (over) cui_box_end(ui);
}

static void content(bb_shell *sh) {
    const bb_location *loc = bb_router_current(&sh->st->router);
    int i = loc->index;
    float v = sh->mo_nav.value;   /* UI-POLISH-02: a new page fades in and rises 8 px; settled = exactly as before */
    if (sh->st->router.state[i] == BBF_ROUTE_AVAILABLE && !strcmp(bb_router_id(i), "AGENT-01")) {
        /* Phase 04 (L-AGENT-UI): the chat owns its scroll areas (rail, transcript) and an anchored composer */
        cui_column(sh->ui, .width = CUI_FILL, .height = CUI_FILL, .pad_top = 4.0f + 8.0f * (1.0f - v),
                   .opacity = v < 1.0f ? (v > 0.001f ? v : 0.001f) : 0.0f) {
            bb_view_agent(sh);
        }
        return;
    }
    cui_scroll(sh->ui, .id = "content", .width = CUI_FILL, .height = CUI_FILL) {
        cui_column(sh->ui, .pad_x = 26, .pad_top = 4.0f + 8.0f * (1.0f - v), .pad_bottom = 26, .gap = 16, .width = CUI_FILL,
                   .opacity = v < 1.0f ? (v > 0.001f ? v : 0.001f) : 0.0f) {
            if (i == BB_ROUTE_LIB_INDEX) bb_view_showcase(sh);
            else if (sh->st->router.state[i] == BBF_ROUTE_AVAILABLE && !strcmp(bb_router_id(i), "HOME-01")) bb_view_home(sh);
            else if (sh->st->router.state[i] == BBF_ROUTE_AVAILABLE && !strcmp(bb_router_id(i), "AUTH-03")) bb_view_workspaces(sh);
            else if (sh->st->router.state[i] == BBF_ROUTE_AVAILABLE && !strcmp(bb_router_id(i), "PLAN-01")) bb_view_board(sh);
            else if (sh->st->router.state[i] == BBF_ROUTE_AVAILABLE && !strcmp(bb_router_id(i), "PLAN-04")) bb_view_content(sh);
#ifdef BB_ENG_MEDIA_WORKFLOW
            else if (sh->st->router.state[i] == BBF_ROUTE_AVAILABLE && !strncmp(bb_router_id(i), "MEDIA-0", 7)) bb_view_media(sh);   /* PH06-MA-I01 */
#endif
#ifdef BB_ENG_SUBTITLE_STUDIO
            else if (sh->st->router.state[i] == BBF_ROUTE_AVAILABLE && !strncmp(bb_router_id(i), "SUB-0", 5)) bb_view_subtitles(sh);   /* PH06-SS-I01 */
#endif
#ifdef BB_ENG_DIRECTOR_STUDIO
            else if (sh->st->router.state[i] == BBF_ROUTE_AVAILABLE && !strcmp(bb_router_id(i), "DIR-03")) bb_view_director(sh);
#endif
            else if (sh->st->router.state[i] == BBF_ROUTE_AVAILABLE && !strcmp(bb_router_id(i), "PLAN-02")) bb_view_calendar(sh);
            else if (sh->st->router.state[i] == BBF_ROUTE_AVAILABLE && !strcmp(bb_router_id(i), "PLAN-03")) bb_view_plan(sh);
            else if (sh->st->router.state[i] == BBF_ROUTE_AVAILABLE && !strcmp(bb_router_id(i), "BRAND-01")) bb_view_brand(sh);
            else if (sh->st->router.state[i] == BBF_ROUTE_AVAILABLE && !strcmp(bb_router_id(i), "AUTH-04")) bb_view_onboarding(sh);
            else if (sh->st->router.state[i] == BBF_ROUTE_AVAILABLE && bb_discovery_is_screen(i)) bb_view_discovery(sh, i);   /* PH04-DISC-I01 */
            else if (sh->st->router.state[i] == BBF_ROUTE_AVAILABLE && !strcmp(bb_router_id(i), "ANL-01")) bb_view_analytics(sh);          /* PH08-ANL-I01 */
            else if (sh->st->router.state[i] == BBF_ROUTE_AVAILABLE && !strcmp(bb_router_id(i), "ANL-02")) bb_view_content_insights(sh);   /* PH08-ANL-I01 */
            else if (sh->st->router.state[i] == BBF_ROUTE_AVAILABLE && !strcmp(bb_router_id(i), "ANL-03")) bb_view_analytics_review(sh);   /* PH08-ANL-I01 */
            else if (sh->st->router.state[i] == BBF_ROUTE_AVAILABLE && !strcmp(bb_router_id(i), "SOC-02")) bb_view_publishing(sh);   /* PH07-PUB-I01 */
            else if (sh->st->router.state[i] == BBF_ROUTE_AVAILABLE && !strcmp(bb_router_id(i), "SOC-03")) bb_view_composer(sh);     /* PH07-PUB-I01 */
            else if (sh->st->router.state[i] == BBF_ROUTE_AVAILABLE && !strcmp(bb_router_id(i), "AUTH-01")) bb_view_account(sh);
            else if (sh->st->router.state[i] == BBF_ROUTE_AVAILABLE && !strcmp(bb_router_id(i), "AUTH-02")) bb_view_recovery(sh);
            else if (sh->st->router.state[i] == BBF_ROUTE_AVAILABLE && !strncmp(bb_router_id(i), "SET-0", 5)) bb_view_settings(sh);
            else if (i < BB_SCREEN_COUNT && !strcmp(bb_gen_screens[i].module, "Settings")) bb_view_settings(sh);   /* rail + placeholder */
            else bb_view_placeholder(sh, i);
        }
    }
#ifdef BB_ENG_MEDIA_WORKFLOW
    bb_media_content_after(sh);   /* PH06-MA-I05 Q2-B1: MEDIA-02 keyboard focus scrolled into the content viewport */
#endif
    bb_pkg_content_after(sh);     /* PRV-INT01: SET-02 opened at "Add packages from a folder" (R03 card, first use) */
#ifdef BB_HAVE_PREP
    bb_models_content_after(sh);  /* PRV-INT01: SET-02 opened at "Models prepared on this device" (ASR picker, Subtitle) */
#endif
}

static void shortcuts(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    if (cui_shortcut(ui, CUI_MOD_PRIMARY, CUI_KEY_K)) sh->search_open = true;
    if (cui_shortcut(ui, CUI_MOD_PRIMARY, CUI_KEY_J)) sh->dock_open = !sh->dock_open;
    if (cui_shortcut(ui, CUI_MOD_ALT, CUI_KEY_LEFT)) bb_router_back(&sh->st->router);
    if (cui_shortcut(ui, CUI_MOD_ALT, CUI_KEY_RIGHT)) bb_router_forward(&sh->st->router);
    if (cui_shortcut(ui, CUI_MOD_PRIMARY | CUI_MOD_SHIFT, CUI_KEY_L)) {
        bbf_error e;
        bb_router_navigate_id(&sh->st->router, "LIB-01", NULL, 0, &e);
    }
}

int bb_motion_snap(bb_shell *sh) { return sh->st->reduce_motion || sh->minimized || !sh->motion_started; }

/* Targets from the state; Reduce Motion, a minimized window and the very first frame snap. Called at the start of
 * the frame (values used for drawing) and again at its end (a state change made by this frame's input starts its
 * transition and asks for the next frame now). */
static void motion_targets(bb_shell *sh) {
    int snap = bb_motion_snap(sh), k[2];
    k[0] = bb_router_current(&sh->st->router)->index;
    k[1] = sh->st->router.pos;
    if (k[0] != sh->nav_key[0] || k[1] != sh->nav_key[1]) {
        sh->nav_key[0] = k[0];
        sh->nav_key[1] = k[1];
        if (!snap) bb_motion_init(&sh->mo_nav, 0.0f);   /* a new page always starts its own fade */
    }
    bb_motion_set(&sh->mo_nav, 1.0f, BB_MOTION_NAV, snap);
    bb_motion_set(&sh->mo_dock, sh->dock_open ? 1.0f : 0.0f, BB_MOTION_PANEL, snap);
    bb_motion_set(&sh->mo_side, sidebar_collapsed_now(sh) ? 1.0f : 0.0f, BB_MOTION_PANEL, snap);
}

static void motion_step(bb_shell *sh) {
    float dt = cui_delta_time(sh->ui);
    motion_targets(sh);
    bb_motion_step(&sh->mo_nav, dt);
    bb_motion_step(&sh->mo_dock, dt);
    bb_motion_step(&sh->mo_side, dt);
}

/* Event-driven rendering (owner report 2026-12-08). CUI draws a frame only for input, a requested redraw, or a
 * wakeup that is due; this decides the latter two for the shell, once per frame:
 *  - hovered sidebar row changed: one more frame (the tint follows), never a frame per frame;
 *  - jobs queued or running: a frame every 0.5 s for progress, only while some job is active and the window is not
 *    minimized (the summary text is also the UIA live region, so it must keep updating while visible);
 *  - the Overview week strip (today's day): one wakeup at the next local midnight (capped at an hour, CUI's timer range).
 * Animations, caret blink, tooltips and toasts ask CUI themselves; UIA events and IME input arrive as messages. */
static void schedule(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    motion_targets(sh);
    sh->motion_started = 1;
    if (!sh->minimized && sh->skel_animating) {   /* a pending operation's skeleton pulses: ~15 fps timed wakes */
        cui_request_wakeup(ui, 1.0f / 15.0f);
        sh->skel_frames++;
    }
    if (sh->pending_wake > 0) cui_request_wakeup(ui, sh->pending_wake + 0.01f);   /* its deadline (timeout) */
    if (sh->mo_nav.active || sh->mo_dock.active || sh->mo_side.active) {   /* only while something moves */
        cui_request_redraw(ui);
        sh->motion_frames++;
    }
    if (sh->nav_hover_next != sh->nav_hover) {
        sh->nav_hover = sh->nav_hover_next;
        cui_request_redraw(ui);
    }
    sh->nav_hover_next = 0;
    if (sh->ib_hover_next != sh->ib_hover) {
        sh->ib_hover = sh->ib_hover_next;
        cui_request_redraw(ui);
    }
    sh->ib_hover_next = 0;
    if (!sh->minimized && sh->st->jobs_status == BBF_OK && sh->st->svc.jobs &&
        bbf_jobs_active((bbf_jobs *)sh->st->svc.jobs, NULL) > 0)
        cui_request_wakeup(ui, 0.5f);
    {
        time_t now = time(NULL);
        struct tm tmv;
        long left;
        bb_localtime(now, &tmv);
        left = 86400L - (tmv.tm_hour * 3600L + tmv.tm_min * 60L + tmv.tm_sec) + 1;
        cui_request_wakeup(ui, (float)(left < 3600 ? left : 3600));
    }
}

int bb_shell_wants_frame(bb_shell *sh, float *wake) {
    if (wake) *wake = sh && sh->ui ? cui_next_wakeup(sh->ui) : -1.0f;
    return sh && sh->ui && cui_needs_redraw(sh->ui);
}

static void frame(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    int bare;
    const bb_location *loc;
    sync_theme(sh);
    sync_strings(sh);
    cui_set_reduced_motion(ui, sh->st->reduce_motion != 0);
    motion_step(sh);
    sh->clock += cui_delta_time(ui);
    sh->skel_animating = 0;
    sh->pending_wake = 0;
    sh->back_controls = 0;
    shortcuts(sh);
    bb_shell_agent_tick(sh);      /* Phase 04: Agent scope and transport events (no-op without a bound transport) */
    if (bb_startup_gate(sh)) {   /* PRV-R01: recovery screen / workspace entry, before any normal shell surface */
        cui_box_begin(ui, &(cui_box){ .dir = CUI_STACK, .width = CUI_FILL, .height = CUI_FILL, .bg = bb_c(sh, BB_ROLE_BACKGROUND),
                                      .direction = bb_rtl(sh) ? CUI_DIRECTION_RTL : CUI_DIRECTION_LTR, .id = "startup-gate" });
        cui_scroll(ui, .id = "startup-content", .width = CUI_FILL, .height = CUI_FILL) {
            cui_row(ui, .width = CUI_FILL, .justify = CUI_JUSTIFY_CENTER) {
                cui_column(ui, .pad_x = 26, .pad_top = 48, .pad_bottom = 26, .gap = 16, .width = CUI_PX(640)) { bb_startup_view(sh); }
            }
        }
        cui_box_end(ui);
        bb_ws_overlay(sh);
        bb_ops_poll(sh);
        schedule(sh);
        sh->frame_count++;
        return;
    }
    loc = bb_router_current(&sh->st->router);
    bare = loc->index < BB_SCREEN_COUNT && bb_gen_screens[loc->index].shell != BB_SHELL_FULL;
    /* two layers (PH04-L02 QA-L-05): the page row, and the OV-01 overlay layer used below BB_DOCK_PUSH_MIN_W */
    cui_box_begin(ui, &(cui_box){ .dir = CUI_STACK, .width = CUI_FILL, .height = CUI_FILL, .bg = bb_c(sh, BB_ROLE_BACKGROUND),
                                  .direction = bb_rtl(sh) ? CUI_DIRECTION_RTL : CUI_DIRECTION_LTR, .id = "root-layers" });
    cui_row_begin(ui, &(cui_box){ .width = CUI_FILL, .height = CUI_FILL, .bg = bb_c(sh, BB_ROLE_BACKGROUND),
                                  .direction = bb_rtl(sh) ? CUI_DIRECTION_RTL : CUI_DIRECTION_LTR, .id = "root" });
    if (!bare) sidebar(sh);
    cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .gap = 0) {
        topbar(sh);
        tab_rail(sh);
        content(sh);
    }
    if (!dock_overlays(sh)) agent_dock(sh);
    cui_box_end(ui);
    if (dock_overlays(sh) && (sh->dock_open || sh->mo_dock.value > 0.0f)) {
        cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .pad_top = 74, .pad_bottom = 12, .pad_x = 12, .align = CUI_ALIGN_END,
                   .id = "agent-dock-layer") {
            agent_dock(sh);
        }
    }
    cui_box_end(ui);
    overlays(sh);
    bb_agent_overlays(sh);        /* Phase 04 Agent dialogs: OV-04, OV-06, OV-09, link, save (only when opened) */
    bb_ov05(sh);                  /* OV-05 resource install (only when opened) */
    bb_ws_overlay(sh);            /* workspace / brand switch confirmation (only when asked) */
    bb_ops_poll(sh);              /* service jobs: completion, deadlines, end of network grants */
#ifdef BB_ENG_DIRECTOR_STUDIO
    /* PH05-DS-I02 (C3): Studio not drawn this frame -> hidden-view session cleanup (bounded; work runs on host jobs) */
    if (bb_ds_frame_end(sh->st->svc.host, sh->st->svc.jobs)) sh->pending_wake = sh->pending_wake > 0 && sh->pending_wake < 0.05f ? sh->pending_wake : 0.05f;
#endif
    bb_overlay_check_route(sh);   /* any navigation this frame (sidebar, tabs, Alt+arrows, palette) closes OV-03 */
    if (sh->st->settings_status == BBF_OK) bb_ui_state_save_ui(sh->st, "ui.route");   /* writes only on change */
    schedule(sh);
    sh->back_controls_last = sh->back_controls;
    sh->frame_count++;
}

/* ------------------------------------------------------------------ lifecycle */
static bb_shell *alloc_shell(bb_ui_state *st) {
    bb_shell *sh = (bb_shell *)bbf_alloc(sizeof *sh);
    if (!sh) return NULL;
    memset(sh, 0, sizeof *sh);
    sh->st = st;
    sh->last_os_dark = -1;
    sh->set.scale_pct = 100;
    sh->show.path_verdict = -1;
    bb_motion_init(&sh->mo_nav, 1.0f);
    bb_motion_init(&sh->mo_dock, 0.0f);
    bb_motion_init(&sh->mo_side, st->sidebar_collapsed ? 1.0f : 0.0f);
    sh->nav_key[0] = -1;
    return sh;
}

int bb_shell_available(void) { return 1; }

int bb_shell_default_locale(void) {
#if defined(BB_UI_WIN32)
    return (GetUserDefaultUILanguage() & 0x3FF) == 0x29 /* LANG_PERSIAN */ ? BBF_LOCALE_FA : BBF_LOCALE_EN;
#else
    return BBF_LOCALE_EN;
#endif
}

bb_shell *bb_shell_create_headless(bb_ui_state *st, int width, int height, float scale, bbf_error *err) {
    bb_shell *sh;
    cui_ctx_desc d;
    if (!st || width < 320 || height < 240 || scale < 0.5f || scale > 4.0f) {
        bbf_err(err, BBF_E_ARG, "ui", "bad headless surface");
        return NULL;
    }
    sh = alloc_shell(st);
    if (!sh) { bbf_err(err, BBF_E_INTERNAL, "ui", "out of memory"); return NULL; }
    sh->sw = cui_sw_create();
    cui_sw_set_threads((cui_sw_renderer *)sh->sw, 1);
    memset(&d, 0, sizeof d);
    d.renderer = cui_sw_iface((cui_sw_renderer *)sh->sw);
    d.theme = CUI_THEME_DARK;
    d.no_default_fonts = true;
    sh->ui = cui_create(&d);
    if (!sh->ui || !load_fonts(sh)) {
        bb_shell_destroy(sh);
        bbf_err(err, BBF_E_INTERNAL, "ui", "CUI context or embedded fonts failed");
        return NULL;
    }
    sh->fonts_ok = 1;
    if (bb_shell_resize(sh, width, height, scale) != BBF_OK) {
        bb_shell_destroy(sh);
        bbf_err(err, BBF_E_INTERNAL, "ui", "out of memory");
        return NULL;
    }
    bbf_err_clear(err);
    return sh;
}

int bb_shell_resize(bb_shell *sh, int width, int height, float scale) {
    size_t n;
    if (!sh || sh->app) return BBF_E_STATE;
    sh->width = width;
    sh->height = height;
    sh->scale = scale;
    n = (size_t)(width * scale + 0.5f) * (size_t)(height * scale + 0.5f) * 4;
    bbf_free(sh->pixels);
    sh->pixels = (unsigned char *)bbf_alloc(n);
    if (!sh->pixels) return BBF_E_INTERNAL;
    memset(sh->pixels, 0, n);
    cui_set_viewport(sh->ui, (float)width, (float)height, scale);
    return BBF_OK;
}

void bb_shell_frame(bb_shell *sh, double dt) {
    int wpx, hpx;
    if (!sh || sh->app) return;
    cui_begin_frame(sh->ui, (float)dt);
    frame(sh);
    cui_end_frame(sh->ui);
    wpx = (int)(sh->width * sh->scale + 0.5f);
    hpx = (int)(sh->height * sh->scale + 0.5f);
    cui_sw_render((cui_sw_renderer *)sh->sw, cui_get_draw_data(sh->ui), sh->pixels, wpx, hpx, wpx * 4, CUI_SW_RGBA);
}

int bb_shell_write_png(bb_shell *sh, const char *path) {
    int wpx, hpx;
    if (!sh || !sh->pixels || !path) return BBF_E_ARG;
    wpx = (int)(sh->width * sh->scale + 0.5f);
    hpx = (int)(sh->height * sh->scale + 0.5f);
    return cui_write_png(path, sh->pixels, wpx, hpx, wpx * 4) ? BBF_OK : BBF_E_IO;
}

void *bb_shell_cui(bb_shell *sh) { return sh ? sh->ui : NULL; }
const char *bb_shell_focus_name(bb_shell *sh) { return sh ? sh->focus_name : ""; }   /* shell-owned; valid until the next focus change */

const unsigned char *bb_shell_pixels(bb_shell *sh, int *w, int *h);
const unsigned char *bb_shell_pixels(bb_shell *sh, int *w, int *h) {
    if (w) *w = (int)(sh->width * sh->scale + 0.5f);
    if (h) *h = (int)(sh->height * sh->scale + 0.5f);
    return sh->pixels;
}

#if defined(BB_UI_WIN32)
static void win_frame(cui_ctx *ui, void *user) {
    bb_shell *sh = (bb_shell *)user;
    cui_vec2 v = cui_viewport_size(ui);
    int os = cui_get_theme_mode(ui) == CUI_THEME_DARK;
    sh->ui = ui;
    sh->width = (int)v.x;
    sh->height = (int)v.y;
    (void)os;
    frame(sh);
}

static int os_dark_now(void) {
    HKEY key;
    DWORD value = 1, size = sizeof value;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0, KEY_READ, &key) != ERROR_SUCCESS)
        return -1;
    if (RegQueryValueExW(key, L"AppsUseLightTheme", NULL, NULL, (LPBYTE)&value, &size) != ERROR_SUCCESS) { RegCloseKey(key); return -1; }
    RegCloseKey(key);
    return value == 0 ? 1 : 0;
}

/* ------------------------------------------------------------------ BB_UI_SELFTEST=1 (Windows engineering evidence)
 * Drives the real Win32 window through a fixed list of routes x theme x locale x size and saves what the Win32
 * backend rendered (cui_app_screenshot: the OpenGL back buffer, or the GDI software frame when GL is unavailable).
 * Output: $BB_UI_SELFTEST_DIR, else ./evidence/ui-selftest when ./evidence exists (the CI evidence folder), else no
 * screenshots (frames only). Each file is listed in manifest.tsv with the size the window really had. This is visual
 * evidence of the native build, not an input, IME, Narrator or DPI test. */
/* PH04-AB-INT02 (IP-1): one self-test list type, the shared W01 form bb_selftest_shot (route, look, jobs, uia, label;
 * bb_shell_priv.h) used by every caller (Content, Calendar, the Agent preview). The built-in list alone also carries
 * whether the OV-01 dock is open for the shot (PH04-L02 QA-L-05), outside the shared type so no caller changes. */
typedef bb_selftest_shot selftest_shot;
typedef struct selftest_builtin { selftest_shot s; int dock; } selftest_builtin;
static const selftest_builtin selftest_builtin_list[] = {   /* uia = 1: an in-process UIA client walks the window after the capture */
    { { "HOME-01", 0, 0, 1600, 1000, 0, 0, 1, NULL }, 0 }, { { "HOME-01", 1, 0, 1600, 1000, 0, 0, 0, NULL }, 0 },
    { { "HOME-01", 0, 1, 1600, 1000, 0, 0, 1, NULL }, 0 }, { { "HOME-01", 1, 1, 1600, 1000, 0, 0, 0, NULL }, 0 },
    { { "SET-01", 0, 0, 1600, 1000, 0, 0, 1, NULL }, 0 },  { { "SET-01", 1, 0, 1600, 1000, 0, 0, 0, NULL }, 0 },
    { { "SET-01", 0, 1, 1600, 1000, 0, 0, 1, NULL }, 0 },  { { "SET-01", 1, 1, 1600, 1000, 0, 0, 0, NULL }, 0 },
    { { "LIB-01", 0, 0, 1600, 1000, 0, 0, 1, NULL }, 0 },  { { "LIB-01", 1, 1, 1600, 1000, 0, 0, 0, NULL }, 0 },
    { { "DIR-03", 0, 0, 1600, 1000, 0, 0, 1, NULL }, 0 },  { { "DIR-03", 1, 1, 1600, 1000, 0, 0, 0, NULL }, 0 },
    { { "HOME-01", 0, 0, 1600, 1000, 0, 1, 1, NULL }, 0 }, { { "HOME-01", 1, 1, 1600, 1000, 0, 1, 0, NULL }, 0 },
    { { "HOME-01", 0, 0, 1280, 800, 1, 0, 0, NULL }, 0 },  { { "SET-01", 1, 1, 1280, 800, 1, 0, 0, NULL }, 0 },
    /* final UI pass: SET-02 / SET-05 as the product shows them in this build (services unavailable, stated) and the
     * Overview stacked below 1440 px with the sidebar expanded */
    { { "SET-02", 0, 0, 1600, 1000, 0, 0, 1, NULL }, 0 },  { { "SET-02", 1, 1, 1600, 1000, 0, 0, 0, NULL }, 0 },
    { { "SET-05", 0, 1, 1600, 1000, 0, 0, 1, NULL }, 0 },  { { "SET-05", 1, 0, 1600, 1000, 0, 0, 0, NULL }, 0 },
    { { "HOME-01", 1, 1, 1366, 768, 0, 0, 0, NULL }, 0 },
    /* Phase 03 (PH03-B01): shared header + Back + Overview header (UI-POLISH-05..07) at the 1280 x 720 minimum with the
     * sidebar expanded (scrolling module list, workspace identity), and the workspace / account pages as the product
     * shows them in this build (operations unavailable, stated; no test adapter is ever compiled into the product) */
    { { "HOME-01", 0, 0, 1280, 720, 0, 0, 0, NULL }, 0 },  { { "HOME-01", 1, 1, 1280, 720, 0, 0, 0, NULL }, 0 },
    { { "AUTH-03", 0, 0, 1600, 1000, 0, 0, 1, NULL }, 0 }, { { "AUTH-03", 1, 0, 1600, 1000, 0, 0, 0, NULL }, 0 },
    { { "AUTH-03", 0, 1, 1600, 1000, 0, 0, 0, NULL }, 0 }, { { "AUTH-03", 1, 1, 1600, 1000, 0, 0, 0, NULL }, 0 },
    { { "AUTH-01", 0, 0, 1600, 1000, 0, 0, 1, NULL }, 0 }, { { "AUTH-01", 1, 1, 1600, 1000, 0, 0, 0, NULL }, 0 },
    { { "AUTH-02", 1, 0, 1600, 1000, 0, 0, 0, NULL }, 0 }, { { "AUTH-02", 0, 1, 1280, 720, 0, 0, 0, NULL }, 0 },
    /* PH03-W01: Content Board / Content Detail as the product shows them with whatever the run has open (the CI
     * self-test opens no workspace: the honest "no workspace" state; PLAN-04 without an id: "not a content identity").
     * Populated real-storage pages are the headless test_ui_content snapshots (labelled headless). */
    { { "PLAN-01", 0, 0, 1600, 1000, 0, 0, 1, NULL }, 0 }, { { "PLAN-01", 1, 1, 1600, 1000, 0, 0, 0, NULL }, 0 },
    { { "PLAN-01", 0, 1, 1280, 720, 0, 0, 0, NULL }, 0 },  { { "PLAN-04", 0, 0, 1600, 1000, 0, 0, 1, NULL }, 0 },
    /* BB-UX02 wave 2: shared kit specimens scrolled into view (inspector column at 1600, edge strip below 1366), the
     * focused-editor rail below 1600 px (saved preference: expanded), and the Settings footer (name + version) */
    { { "LIB-01", 0, 0, 1600, 1000, 0, 0, 0, "LIB-01-kit" }, 0 }, { { "LIB-01", 1, 1, 1600, 1000, 0, 0, 0, "LIB-01-kit" }, 0 },
    { { "LIB-01", 0, 0, 1280, 720, 0, 0, 0, "LIB-01-kit-compact" }, 0 }, { { "LIB-01", 1, 1, 1280, 720, 0, 0, 0, "LIB-01-kit-compact" }, 0 },
    { { "DIR-03", 0, 0, 1280, 720, 0, 0, 0, "DIR-03-rail" }, 0 }, { { "DIR-03", 1, 1, 1366, 768, 0, 0, 0, "DIR-03-rail" }, 0 },
    { { "SET-05", 0, 0, 1600, 1000, 0, 0, 0, "SET-05-footer" }, 0 }, { { "SET-02", 1, 1, 1600, 1000, 0, 0, 0, "SET-02-title" }, 0 },
    /* Phase 04 (L-AGENT-UI): AGENT-01 as the product shows it in this build (Agent service not connected, stated;
     * the labelled fixture exists only in the separate owner-review preview, never in blueberry.exe) */
    { { "AGENT-01", 0, 0, 1600, 1000, 0, 0, 1, NULL }, 0 }, { { "AGENT-01", 1, 1, 1600, 1000, 0, 0, 1, NULL }, 0 },
    { { "AGENT-01", 1, 0, 1280, 720, 0, 0, 0, NULL }, 0 },  { { "AGENT-01", 0, 1, 1280, 720, 0, 0, 0, NULL }, 0 },
    /* PH04-L02 QA-L-05: the OV-01 dock open on the Overview as the product shows it (not connected) at the minimum and
     * the push breakpoints: 1280 x 720 and 1366 x 768 overlay the page, 1440 x 900 and 1600 x 1000 push it */
    { { "HOME-01", 0, 0, 1280, 720, 0, 0, 1, NULL }, 1 },  { { "HOME-01", 1, 1, 1280, 720, 0, 0, 0, NULL }, 1 },
    { { "HOME-01", 1, 0, 1366, 768, 0, 0, 0, NULL }, 1 },  { { "HOME-01", 0, 1, 1366, 768, 0, 0, 1, NULL }, 1 },
    { { "HOME-01", 0, 0, 1440, 900, 0, 0, 0, NULL }, 1 },  { { "HOME-01", 1, 1, 1440, 900, 0, 0, 0, NULL }, 1 },
    { { "HOME-01", 1, 0, 1600, 1000, 0, 0, 0, NULL }, 1 }, { { "HOME-01", 0, 1, 1600, 1000, 0, 0, 0, NULL }, 1 },
    /* BB-UX03: sidebar keyboard reveal (Tab posted to the window procedure as WM_KEYDOWN / WM_KEYUP until Packages, then
     * Settings, has the focus; measured, captured with the focus ring, then a UIA client reads the row's bounds) at
     * 1280 x 720 EN/FA x Light/Dark (expanded), the collapsed rail, the DIR-03 focused-editor rail and 1366 x 768;
     * capability-notice naming read by the UIA client on SET-05 (1280 x 720) and LIB-01; the uncropped 9:16 specimen */
    { { "HOME-01", 0, 0, 1280, 720, 0, 0, 1, "UX03-NAV-KEY" }, 0 },  { { "HOME-01", 1, 0, 1280, 720, 0, 0, 1, "UX03-NAV-KEY" }, 0 },
    { { "HOME-01", 0, 1, 1280, 720, 0, 0, 1, "UX03-NAV-KEY" }, 0 },  { { "HOME-01", 1, 1, 1280, 720, 0, 0, 1, "UX03-NAV-KEY" }, 0 },
    { { "HOME-01", 0, 0, 1280, 720, 1, 0, 1, "UX03-NAV-KEY-rail" }, 0 }, { { "HOME-01", 1, 1, 1280, 720, 1, 0, 1, "UX03-NAV-KEY-rail" }, 0 },
    { { "DIR-03", 0, 0, 1280, 720, 0, 0, 1, "UX03-NAV-KEY-DIR03" }, 0 }, { { "DIR-03", 1, 1, 1280, 720, 0, 0, 1, "UX03-NAV-KEY-DIR03" }, 0 },
    { { "HOME-01", 1, 0, 1366, 768, 0, 0, 0, "UX03-NAV-KEY" }, 0 },  { { "HOME-01", 0, 1, 1366, 768, 0, 0, 0, "UX03-NAV-KEY" }, 0 },
    { { "SET-05", 0, 0, 1280, 720, 0, 0, 1, "UX03-NTC-SET-05" }, 0 }, { { "SET-05", 1, 0, 1280, 720, 0, 0, 1, "UX03-NTC-SET-05" }, 0 },
    { { "SET-05", 0, 1, 1280, 720, 0, 0, 1, "UX03-NTC-SET-05" }, 0 }, { { "SET-05", 1, 1, 1280, 720, 0, 0, 1, "UX03-NTC-SET-05" }, 0 },
    { { "LIB-01", 0, 0, 1600, 1000, 0, 0, 1, "UX03-NTC-LIB-01" }, 0 }, { { "LIB-01", 1, 1, 1600, 1000, 0, 0, 1, "UX03-NTC-LIB-01" }, 0 },
    { { "LIB-01", 1, 0, 1600, 1000, 0, 0, 0, "UX03-THB" }, 0 },      { { "LIB-01", 0, 1, 1600, 1000, 0, 0, 0, "UX03-THB" }, 0 },
};
#define SELFTEST_BUILTIN_N ((int)(sizeof selftest_builtin_list / sizeof selftest_builtin_list[0]))
static const selftest_shot *selftest_shots;   /* a caller's list (bb_shell_selftest_shots), NULL = the built-in list */
static int selftest_nshots;
static bb_selftest_before_fn selftest_before;
static bb_selftest_after_fn selftest_after_obs;
static void *selftest_obs_user;
static void (*g_st_prepare)(bb_shell *, int, void *);   /* bb_shell_selftest_set_prepare (Agent preview) */
static void *g_st_user;
static const selftest_shot *st_shot(int i) { return selftest_shots ? &selftest_shots[i] : &selftest_builtin_list[i].s; }
static int st_dock(int i) { return selftest_shots ? 0 : selftest_builtin_list[i].dock; }
#define SELFTEST_SHOTS (selftest_shots ? selftest_nshots : SELFTEST_BUILTIN_N)
#define SELFTEST_SETTLE 45     /* frames per state: gliding highlights and fades settle */
typedef struct selftest_cap {
    char dir[400]; FILE *manifest; int shot, frame, saved, walking, walk_frames, uia_run, uia_pass; ULONGLONG walk_t0;
    /* BB-UX03 checks: keyboard phase (kphase 0 start, 1 pressing Tab, 2 settling on a target, 3 done), results */
    FILE *ux03; int kphase, kpress, kwait, kti, ux03_run, ux03_pass; long kvp[4]; char ext[520];
} selftest_cap;
int bb_uia_walk_start(void *hwnd, const char *tsv_path);   /* bb_uia_selftest_win32.c */
int bb_uia_walk_start_full(void *hwnd, const char *tsv_path, const char *ext_path, const char *invoke_name);   /* BB-PRODUCT-INT05: UX03 bounds + W06 invoke */
/* PH04-DISC-I01 adopts the PH03-W06-I01 opt-in UIA invoke unchanged (same names, same semantics; PR #119 is not yet on the
 * baseline): invoke[k] is the UIA Name the in-process client invokes after shot k (needs uia = 1) */
static const char *const *selftest_invoke;   /* PH03-W06-I01 opt-in, parallel to selftest_shots; NULL = off */
static int selftest_ninvoke;
static const char *shot_invoke(int k) { return selftest_invoke && k >= 0 && k < selftest_ninvoke ? selftest_invoke[k] : NULL; }
int bb_uia_walk_poll(char *summary, size_t cap);

/* One window subclass for every mode.
 * - WM_SETTINGCHANGE / WM_THEMECHANGED / WM_SYSCOLORCHANGE: Windows broadcasts these when the app theme or the
 *   animation setting changes; the message itself wakes the event loop, and the shell re-reads the registry once.
 *   (27f99c6 re-read it every 120 frames, which only worked because the window was redrawn continuously.)
 * - Selftest only: CI desktops are often 1024 x 768, and Windows clamps a window to the screen through
 *   WM_GETMINMAXINFO. The hidden self-test window lifts that clamp so the requested design sizes are really rendered. */
static WNDPROC shell_prev_proc;
static bb_shell *shell_proc_owner;
static int shell_proc_unclamp;
static LRESULT CALLBACK shell_proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    LRESULT r = CallWindowProcW(shell_prev_proc, w, m, wp, lp);
    if ((m == WM_SETTINGCHANGE || m == WM_THEMECHANGED || m == WM_SYSCOLORCHANGE) && shell_proc_owner)
        shell_proc_owner->os_settings_dirty = 1;
    if (m == WM_GETMINMAXINFO && shell_proc_unclamp) {
        MINMAXINFO *mm = (MINMAXINFO *)lp;
        mm->ptMaxTrackSize.x = 8192;
        mm->ptMaxTrackSize.y = 8192;
        return 0;
    }
    return r;
}

static void shell_subclass(bb_shell *sh, cui_app *app, int unclamp) {
    HWND w = (HWND)cui_app_native_window(app);
    if (!w) return;
    shell_proc_owner = sh;
    shell_proc_unclamp = unclamp;
    shell_prev_proc = (WNDPROC)(LONG_PTR)GetWindowLongPtrW(w, GWLP_WNDPROC);
    if (shell_prev_proc) SetWindowLongPtrW(w, GWLP_WNDPROC, (LONG_PTR)shell_proc);
}

static void read_os_settings(bb_shell *sh) {
    int dark = os_dark_now();
    if (dark != sh->last_os_dark) { sh->last_os_dark = dark; bb_theme_set_os(&sh->st->theme, dark >= 0, dark > 0); }
    if (sh->st->reduce_motion_follow_os) {   /* ui.reduce_motion absent: Windows "Animation effects" */
        BOOL anim = TRUE;
        if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &anim, 0)) sh->st->reduce_motion = !anim;
    }
}

/* ------------------------------------------------------------------ BB_UI_IDLE_PROBE=1 (Windows engineering evidence)
 * Measures what the PRODUCTION loop does when nothing happens: no forced redraws (unlike the self-test), the real
 * event wait, the real backend (CUI_RENDERER=software|opengl picks one; auto otherwise). A hidden window, then:
 *   idle     3 s, pointer outside the window;
 *   hover    3 s after ONE WM_MOUSEMOVE that leaves the pointer resting on the "Settings" sidebar row;
 *   overlay  3 s with OV-03 open (popover entrance animation included), pointer resting on the content.
 * Each frame here is one render and one present by CUI. The probe only observes between frames and asks CUI for a
 * single wake at the end of each window, which is counted. Prints one line, writes it to $BB_UI_SELFTEST_DIR or
 * ./evidence/ui-idle.txt when ./evidence exists, and fails when a window exceeds its bound. This is a frame count
 * on whatever machine runs it (CI: no physical GPU), not a CPU/GPU utilisation measurement. */
typedef struct idle_probe { int phase, f0, frames[3]; ULONGLONG t0; } idle_probe;
#define PROBE_WINDOW_MS 3000
static const int probe_bound[3] = { 3, 30, 45 };
static const char *const probe_name[3] = { "idle", "hover", "overlay" };

static void probe_mouse(cui_app *app, float x, float y) {
    HWND w = (HWND)cui_app_native_window(app);
    float s = cui_dpi_scale(cui_app_ui(app));
    if (w) PostMessageW(w, WM_MOUSEMOVE, 0, MAKELPARAM((int)(x * s), (int)(y * s)));
}

/* returns 1 when finished */
static int idle_probe_after(bb_shell *sh, cui_app *app, idle_probe *p) {
    ULONGLONG now = GetTickCount64();
    float wake;
    if (p->phase == 0) {   /* settle: start once a frame asks for nothing more (fonts, first layout, fades) */
        int busy = 0;
#ifdef BB_ENG_DIRECTOR_STUDIO
        busy = bb_ds_pending();   /* PRV-R08: Studio work in flight (the frames a new window context asks for) is not idle */
#endif
        if ((++p->f0 < 3 || bb_shell_wants_frame(sh, &wake) || busy) && p->f0 < 600) {
            cui_request_wakeup(cui_app_ui(app), 0.05f);
            return 0;
        }
        p->phase = 1;
        p->t0 = now;
        p->f0 = sh->frame_count;
    } else if (now - p->t0 >= PROBE_WINDOW_MS) {
        p->frames[p->phase - 1] = sh->frame_count - p->f0;
        if (p->phase == 3) return 1;
        p->phase++;
        p->t0 = now;
        p->f0 = sh->frame_count;
        if (p->phase == 2) {   /* one pointer move onto a sidebar row, then nothing */
            cui_rect r = sh->probe_nav_rect;
            probe_mouse(app, r.x + r.w / 2, r.y + r.h / 2);
        } else {
            bb_overlay_set(sh, BB_OV_JOBS, 0);
            probe_mouse(app, sh->width * 0.5f, sh->height * 0.75f);
        }
    }
    cui_request_wakeup(cui_app_ui(app), (float)(PROBE_WINDOW_MS - (int)(GetTickCount64() - p->t0) + 5) / 1000.0f);
    return 0;
}

static int idle_probe_report(bb_shell *sh, cui_app *app, const idle_probe *p) {
    char line[320], path[460];
    const char *env = getenv("BB_UI_SELFTEST_DIR");
    DWORD a = GetFileAttributesA("evidence");
    int i, ok = 1;
    FILE *f = NULL;
    for (i = 0; i < 3; i++) ok &= p->frames[i] <= probe_bound[i];
    snprintf(line, sizeof line,
             "ui idle probe: backend %s, renderer %s (CUI_RENDERER=%s), %s %d frames/3 s (bound %d), %s %d frames/3 s (bound %d), %s %d frames/3 s (bound %d), %s\n",
             cui_app_backend(app), cui_app_is_software(app) ? "software" : "hardware (OpenGL)",
             getenv("CUI_RENDERER") ? getenv("CUI_RENDERER") : "auto", probe_name[0], p->frames[0], probe_bound[0], probe_name[1], p->frames[1], probe_bound[1],
             probe_name[2], p->frames[2], probe_bound[2], ok ? "PASS" : "FAIL");
    fputs(line, stdout);
    (void)sh;
    if (env && *env) snprintf(path, sizeof path, "%s/ui-idle.txt", env);
    else if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) snprintf(path, sizeof path, "evidence/ui-idle.txt");
    else path[0] = 0;
    if (path[0]) f = fopen(path, "ab");
    if (f) { fputs(line, f); fclose(f); }
    return ok;
}

static void selftest_open(selftest_cap *c) {
    const char *env = getenv("BB_UI_SELFTEST_DIR");
    DWORD a = GetFileAttributesA("evidence");
    if (env && *env) snprintf(c->dir, sizeof c->dir, "%s", env);
    else if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) snprintf(c->dir, sizeof c->dir, "evidence/ui-selftest");
    else return;
    CreateDirectoryA(c->dir, NULL);
    {
        char p[460];
        snprintf(p, sizeof p, "%s/manifest.tsv", c->dir);
        c->manifest = fopen(p, "wb");
        if (c->manifest) fprintf(c->manifest, "# file\troute\ttheme\tlocale\trequested\tframe_px\tscale\tbackend\n");
        snprintf(p, sizeof p, "%s/ux03_checks.tsv", c->dir);
        c->ux03 = fopen(p, "wb");
        if (c->ux03) fprintf(c->ux03, "# result\tcheck\tshot\tconfig\tdetail\n");
    }
}

/* BB-UX02: content scroll offset for labelled captures that show a part of a long page (shot struct unchanged) */
static float selftest_scroll(const char *label) {
    if (!label) return 0.0f;
    if (!strcmp(label, "LIB-01-kit")) return 1350.0f;
    if (!strcmp(label, "LIB-01-kit-compact")) return 5000.0f;   /* clamps to the end of the page */
    if (!strcmp(label, "UX03-NTC-LIB-01") || !strcmp(label, "UX03-THB")) return 1350.0f;
    return 0.0f;
}

/* ------------------------------------------------------------------ BB-UX03 self-test checks (Windows evidence) */
static int ux03_is(const selftest_shot *s, const char *prefix) { return s->label && !strncmp(s->label, prefix, strlen(prefix)); }
#if defined(__GNUC__)
__attribute__((format(printf, 5, 6)))
#endif
static void ux03_result(selftest_cap *c, const selftest_shot *s, int ok, const char *check, const char *fmt, ...);
static void ux03_result(selftest_cap *c, const selftest_shot *s, int ok, const char *check, const char *fmt, ...) {
    char d[600];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(d, sizeof d, fmt, ap);
    va_end(ap);
    c->ux03_run++;
    if (ok) c->ux03_pass++;
    fprintf(stdout, "ui selftest ux03: %s %s %s-%s %dx%d %s %s\n", check, s->label, s->fa ? "fa" : "en", s->light ? "light" : "dark", s->w, s->h,
            d, ok ? "PASS" : "FAIL");
    if (c->ux03)
        fprintf(c->ux03, "%s\t%s\t%s\t%s-%s_%dx%d\t%s\n", ok ? "PASS" : "FAIL", check, s->label, s->fa ? "fa" : "en", s->light ? "light" : "dark",
                s->w, s->h, d);
}
/* reads the UIA bounds TSV (bb_uia_walk_start_ex): elements of control type ct (< 0 any) named `name`, focusable only
 * when need_focusable; returns how many; the first one's rectangle (screen pixels) in rect */
static int ux03_uia_find(const char *path, long ct, const char *name, int need_focusable, long rect[4]) {
    FILE *f = fopen(path, "rb");
    char line[1400];
    int n = 0;
    if (!f) return -1;
    while (fgets(line, sizeof line, f)) {
        long t, l, tp, r, b;
        int idx, foc, tabs = 0;
        char fw[40], *nm = line, *e;
        if (line[0] == '#') continue;
        if (sscanf(line, "%d\t%39[^\t]\t%ld\t%d\t%ld\t%ld\t%ld\t%ld", &idx, fw, &t, &foc, &l, &tp, &r, &b) != 8) continue;
        while (*nm && tabs < 8) if (*nm++ == '\t') tabs++;
        e = nm + strlen(nm);
        while (e > nm && (e[-1] == '\n' || e[-1] == '\r')) *--e = 0;
        if ((ct < 0 || t == ct) && !strcmp(nm, name) && (!need_focusable || foc)) {
            if (!n && rect) { rect[0] = l; rect[1] = tp; rect[2] = r; rect[3] = b; }
            n++;
        }
    }
    fclose(f);
    return n;
}
/* keyboard phase of a UX03-NAV-KEY shot: Tab (posted to the window) until Packages, then Settings, has the focus; each
 * measured after the scroll settles. Returns 1 when finished. */
static int ux03_keys(bb_shell *sh, cui_app *app, selftest_cap *c, const selftest_shot *s) {
    cui_ctx *ui = cui_app_ui(app);
    HWND w = (HWND)cui_app_native_window(app);
    const char *tg = bb_t(sh, c->kti == 0 ? "nav.packages" : "nav.settings");
    if (c->kphase == 0) { c->kphase = 1; c->kpress = 0; c->kwait = 0; c->kti = 0; return 0; }
    if (c->kwait > 0) { c->kwait--; return 0; }
    if (c->kphase == 2) {
        cui_id f = cui_focused_id(ui);
        cui_rect r = cui_get_rect(ui, f), v = cui_get_rect(ui, cui_make_id(ui, "sidebar-nav"));
        int ok = f && cui_focus_visible(ui, f) && r.h > 0 && v.h > 0 && r.y >= v.y - 0.5f && r.y + r.h <= v.y + v.h + 0.5f &&
                 r.y + r.h <= (float)sh->height + 0.5f;
        ux03_result(c, s, ok, "nav-key", "focus=\"%s\" tabs=%d row_y=%.1f..%.1f viewport_y=%.1f..%.1f window_h=%d ring=%d", tg, c->kpress, r.y,
                    r.y + r.h, v.y, v.y + v.h, sh->height, f && cui_focus_visible(ui, f));
        if (c->kti == 1) {   /* the sidebar viewport in screen pixels, for the UIA client's reading of the row */
            float sc = cui_dpi_scale(ui);
            POINT a, b;
            a.x = (LONG)(v.x * sc); a.y = (LONG)(v.y * sc);
            b.x = (LONG)((v.x + v.w) * sc); b.y = (LONG)((v.y + v.h) * sc);
            if (w) { ClientToScreen(w, &a); ClientToScreen(w, &b); }
            c->kvp[0] = a.x; c->kvp[1] = a.y; c->kvp[2] = b.x; c->kvp[3] = b.y;
            c->kphase = 3;
            return 1;
        }
        c->kti = 1;
        c->kphase = 1;
        return 0;
    }
    if (!strcmp(bb_shell_focus_name(sh), tg)) { c->kphase = 2; c->kwait = 30; return 0; }
    if (c->kpress >= 80 || !w) {
        ux03_result(c, s, 0, "nav-key", "focus=\"%s\" not reached after %d tabs", tg, c->kpress);
        c->kphase = 3;
        return 1;
    }
    PostMessageW(w, WM_KEYDOWN, VK_TAB, (LPARAM)0x000F0001);
    PostMessageW(w, WM_KEYUP, VK_TAB, (LPARAM)0xC00F0001u);
    c->kpress++;
    c->kwait = 3;
    return 0;
}
/* after the UIA walk of a UX03 shot: what a real UIA client reads */
static void ux03_uia_checks(bb_shell *sh, selftest_cap *c, const selftest_shot *s) {
    long r[4] = { 0, 0, 0, 0 };
    int n;
    if (!c->ext[0]) return;
    if (ux03_is(s, "UX03-NAV-KEY")) {
        const char *se = bb_t(sh, "nav.settings");
        n = ux03_uia_find(c->ext, 50007 /* UIA_ListItemControlTypeId */, se, 1, r);
        ux03_result(c, s, n == 1 && r[3] > r[1] && r[1] >= c->kvp[1] - 1 && r[3] <= c->kvp[3] + 1, "uia-nav",
                    "ListItem \"%s\" found=%d bounds_px=%ld,%ld..%ld,%ld sidebar_viewport_px=%ld,%ld..%ld,%ld", se, n, r[0], r[1], r[2], r[3],
                    c->kvp[0], c->kvp[1], c->kvp[2], c->kvp[3]);
    } else if (ux03_is(s, "UX03-NTC-SET-05")) {
        const char *ex = bb_t(sh, "diag.export"), *t1 = bb_t(sh, "upd.notes_none"), *t2 = bb_t(sh, "upd.history_na");
        int b = ux03_uia_find(c->ext, 50000 /* Button */, ex, 0, NULL), f1 = ux03_uia_find(c->ext, -1, t1, 1, NULL),
            f2 = ux03_uia_find(c->ext, -1, t2, 1, NULL), x1 = ux03_uia_find(c->ext, 50020 /* Text */, t1, 0, NULL),
            g = ux03_uia_find(c->ext, 50026 /* Group */, bb_t(sh, "upd.notes_title"), 0, NULL);
        ux03_result(c, s, b == 1 && f1 == 0 && f2 == 0 && x1 == 1 && g == 1, "uia-notice",
                    "Button \"%s\"=%d focusable_named_title=%d/%d Text \"%s\"=%d region Group=%d", ex, b, f1, f2, t1, x1, g);
    } else if (ux03_is(s, "UX03-NTC-LIB-01")) {
        const char *rt = bb_t(sh, "kit.retry"), *ti = bb_t(sh, "status.interrupted"), *tn = bb_t(sh, "status.not_implemented");
        int b = ux03_uia_find(c->ext, 50000, rt, 0, NULL), g1 = ux03_uia_find(c->ext, 50026, ti, 0, NULL),
            g2 = ux03_uia_find(c->ext, 50026, tn, 0, NULL), f1 = ux03_uia_find(c->ext, -1, ti, 1, NULL), f2 = ux03_uia_find(c->ext, -1, tn, 1, NULL);
        ux03_result(c, s, b >= 1 && g1 == 1 && g2 == 1 && f1 == 0 && f2 == 0, "uia-notice",
                    "Button \"%s\"=%d Group \"%s\"=%d Group \"%s\"=%d focusable_named_title=%d/%d", rt, b, ti, g1, tn, g2, f1, f2);
    }
}

static void selftest_step(bb_shell *sh, cui_app *app, selftest_cap *c, int frames_run) {
    const selftest_shot *s;
    bbf_error e;
    (void)frames_run;
    if (!c->dir[0] || c->shot >= SELFTEST_SHOTS || c->frame != 0) return;
    s = st_shot(c->shot);
    cui_app_set_size(app, s->w, s->h);
    if (!s->route) { /* keep the current page: the result of the previous shot's invoked action */ }
    else if (strchr(s->route, '/')) bb_router_navigate_path(&sh->st->router, s->route, &e);
    else bb_router_navigate_id(&sh->st->router, s->route, NULL, 0, &e);
    bb_theme_cancel(&sh->st->theme);
    bb_theme_set_mode(&sh->st->theme, s->light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(sh->st, NULL);
    bb_ui_state_set_locale(sh->st, s->fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
    sh->st->sidebar_collapsed = s->collapsed;
    bb_overlay_set(sh, s->jobs ? BB_OV_JOBS : BB_OV_NONE, 0);
    if (!selftest_shots) sh->dock_open = st_dock(c->shot) != 0;   /* built-in list only; a caller's list prepares its own */
    if (selftest_before) selftest_before(selftest_obs_user, c->shot, cui_app_ui(app));
    cui_scroll_to(sh->ui, "content", selftest_scroll(s->label));   /* every shot sets it: 0 returns to the top */
    if (ux03_is(s, "UX03-NAV-KEY")) {   /* BB-UX03: from the top of the module list, nothing focused */
        cui_scroll_to(sh->ui, "sidebar-nav", 0.0f);
        cui_focus_id(sh->ui, 0);
    }
    c->kphase = 0;
    c->ext[0] = 0;
    if (g_st_prepare) g_st_prepare(sh, c->shot, g_st_user);
#ifdef BB_ENG_MEDIA_WORKFLOW
    if (s->label && !strncmp(s->label, "MA-", 3)) bb_media_selftest_prepare(sh, s->label);   /* PH06-MA-I01 page state */
#endif
}

/* returns 1 when the self-test is finished */
static int selftest_after(bb_shell *sh, cui_app *app, selftest_cap *c) {
    const selftest_shot *s;
    const cui_draw_data *dd;
    if (!c->dir[0]) return ++c->frame >= 30;
    if (c->shot >= SELFTEST_SHOTS) return 1;
    s = st_shot(c->shot);
    if (c->walking) {   /* the UIA client thread is reading the window; keep drawing frames for it */
        char sum[256];
        int r = bb_uia_walk_poll(sum, sizeof sum);
        if (r < 0) {   /* the walk may take a while on a large tree: wait for it (2 minutes at most), never overlap two */
            if (!c->walk_t0) c->walk_t0 = GetTickCount64();
            if (GetTickCount64() - c->walk_t0 < 120000) return 0;
            snprintf(sum, sizeof sum, "timeout after 120 s FAIL");
        }
        c->walk_t0 = 0;
        c->walking = 0;
        c->uia_run++;
        if (r == 1) c->uia_pass++;
        fprintf(stdout, "ui selftest uia: %s %s-%s%s %s\n", s->label ? s->label : s->route, s->fa ? "fa" : "en", s->light ? "light" : "dark",
                s->jobs ? " OV-03" : "", sum);
        ux03_uia_checks(sh, c, s);
        bb_overlay_set(sh, BB_OV_NONE, 0);
        c->shot++;
        c->frame = 0;
        return c->shot >= SELFTEST_SHOTS;
    }
#ifdef BB_ENG_MEDIA_WORKFLOW
    /* keyboard traversal running: hold the capture. FINAL: the hold must leave c->frame > 0 - selftest_step prepares a
     * shot only on its frame 0, and with the counter stuck at 0 it re-ran the MA-KEY prepare every frame and restarted
     * the traversal (run 48672926040: "forward 0, backward 0, INCOMPLETE" every frame until the step's timeout) */
    if (s->label && !strncmp(s->label, "MA-", 3) && bb_media_selftest_holding()) { if (!c->frame) c->frame = 1; return 0; }
#endif
#ifdef BB_ENG_SUBTITLE_STUDIO
    /* PH06-SS-I01: a Studio frame is captured only after the engine answered (bounded: 60 s per shot) */
    if (c->frame >= SELFTEST_SETTLE - 2 && bb_ss_pending() && c->frame < SELFTEST_SETTLE + 3600) { c->frame++; Sleep(16); return 0; }
#endif
#ifdef BB_ENG_DIRECTOR_STUDIO
    /* PH05-DS-I01: a Studio frame is captured only after the engine delivered it (bounded: 60 s per shot) */
    if (c->frame >= SELFTEST_SETTLE - 2 && bb_ds_pending() && c->frame < SELFTEST_SETTLE + 3600) { c->frame++; Sleep(16); return 0; }
#endif
    /* BB-UX02: re-apply the capture scroll once the new page has laid out (a scroll set on the navigation frame is
     * clamped to the previous page's height) */
    if (c->frame == 8) cui_scroll_to(sh->ui, "content", selftest_scroll(s->label));
    if (++c->frame < SELFTEST_SETTLE) return 0;
    if (ux03_is(s, "UX03-NAV-KEY") && c->kphase < 3 && !ux03_keys(sh, app, c, s)) return 0;   /* BB-UX03 keyboard phase */
    dd = cui_get_draw_data(cui_app_ui(app));
    if (dd && dd->width_px > 0 && dd->height_px > 0) {
        int w = dd->width_px, h = dd->height_px;
        unsigned char *px = (unsigned char *)malloc((size_t)w * (size_t)h * 4);
        char name[96], path[520];
        snprintf(name, sizeof name, "%s_%s-%s_%dx%d%s%s%s.png", s->label ? s->label : s->route, s->fa ? "fa" : "en", s->light ? "light" : "dark",
                 s->w, s->h, s->collapsed ? "_collapsed" : "", s->jobs ? "_OV-03" : "", st_dock(c->shot) ? "_OV-01" : "");
        snprintf(path, sizeof path, "%s/%s", c->dir, name);
        if (px && cui_app_screenshot(app, px, w, h) && cui_write_png(path, px, w, h, w * 4)) {
            c->saved++;
#ifdef BB_ENG_MEDIA_WORKFLOW
            if (s->label && !strncmp(s->label, "MA-", 3)) bb_media_selftest_captured(sh, c->dir, name, w, h);   /* same frame */
#endif
            if (selftest_after_obs) selftest_after_obs(selftest_obs_user, c->shot, name, cui_app_ui(app), px, w, h);
            if (c->manifest)
                fprintf(c->manifest, "%s\t%s\t%s\t%s\t%dx%d\t%dx%d\t%.2f\t%s\n", name, s->label ? s->label : s->route, s->light ? "light" : "dark",
                        s->fa ? "fa" : "en", s->w, s->h, w, h, sh->width > 0 ? (double)w / sh->width : 0.0, cui_app_backend(app));
        } else {
            fprintf(stderr, "ui selftest: could not capture %s\n", name);
        }
        free(px);
    }
    if (s->uia) {
        char tsv[520];
        char dk[32] = "";
        if (st_dock(c->shot)) snprintf(dk, sizeof dk, "_OV-01_%dx%d", s->w, s->h);
        snprintf(tsv, sizeof tsv, "%s/uia_%s_%s-%s%s%s.tsv", c->dir, s->label ? s->label : s->route, s->fa ? "fa" : "en", s->light ? "light" : "dark",
                 s->jobs ? "_OV-03" : "", dk);
        if (ux03_is(s, "UX03-")) snprintf(c->ext, sizeof c->ext, "%s/uia-bounds_%s_%s-%s_%dx%d.tsv", c->dir, s->label, s->fa ? "fa" : "en",
                                          s->light ? "light" : "dark", s->w, s->h);
        if (bb_uia_walk_start_full(cui_app_native_window(app), tsv, c->ext[0] ? c->ext : NULL, shot_invoke(c->shot))) { c->walking = 1; c->walk_frames = 0; return 0; }
        c->uia_run++;
        fprintf(stdout, "ui selftest uia: %s could not start the client thread FAIL\n", s->label ? s->label : s->route ? s->route : "(current)");
    }
    bb_overlay_set(sh, BB_OV_NONE, 0);
    c->shot++;
    c->frame = 0;
    return c->shot >= SELFTEST_SHOTS;
}
#endif

void bb_shell_selftest_invokes(const char *const *invoke, int n) {
#if defined(BB_UI_WIN32)
    selftest_invoke = invoke && n > 0 ? invoke : NULL;
    selftest_ninvoke = invoke && n > 0 ? n : 0;
#else
    (void)invoke; (void)n;
#endif
}

void bb_shell_selftest_observe(bb_selftest_before_fn before, bb_selftest_after_fn after, void *user) {
#if defined(BB_UI_WIN32)
    selftest_before = before; selftest_after_obs = after; selftest_obs_user = user;
#else
    (void)before; (void)after; (void)user;
#endif
}

void bb_shell_selftest_shots(const bb_selftest_shot *shots, int n) {
#if defined(BB_UI_WIN32)
    if (shots && n > 0) { selftest_shots = shots; selftest_nshots = n; }
    else { selftest_shots = NULL; selftest_nshots = 0; g_st_prepare = NULL; g_st_user = NULL; }
#else
    (void)shots; (void)n;
#endif
}
void bb_shell_selftest_set_prepare(void (*prepare)(bb_shell *, int, void *), void *user) {
#if defined(BB_UI_WIN32)
    g_st_prepare = prepare;
    g_st_user = user;
#else
    (void)prepare; (void)user;
#endif
}

bb_shell *bb_shell_create(bb_ui_state *st, bbf_error *err) {
#if defined(BB_UI_WIN32)
    bb_shell *sh = alloc_shell(st);
    int dark;
    if (!sh) { bbf_err(err, BBF_E_INTERNAL, "ui", "out of memory"); return NULL; }
    dark = os_dark_now();
    bb_theme_set_os(&st->theme, dark >= 0, dark > 0);
    bbf_err_clear(err);
    return sh;
#else
    (void)st;
    bbf_err(err, BBF_E_UNSUPPORTED, "ui", "native window backend is Windows-only in Phase 02 (headless shell available)");
    return NULL;
#endif
}

/* PH05-DS-I04: the window's CUI context is destroyed by cui_app_destroy INSIDE bb_shell_run, before bb_shell_destroy.
 * The Studio's textures (viewport, preview, shot-strip thumbnails) belong to that context: the session is quiesced and
 * the textures are released / forgotten while the context is still alive (a later quiesce in bb_shell_destroy would
 * otherwise destroy thumbnails on a context that no longer exists - use after free on window close). */
#if defined(BB_UI_WIN32)
static void studio_detach_ctx(void) {
#ifdef BB_ENG_DIRECTOR_STUDIO
    bb_ds_quiesce(5000);
    bb_ds_forget_textures();
#endif
}
#endif
int bb_shell_run(bb_shell *sh, bbf_error *err) {
#if defined(BB_UI_WIN32)
    cui_app_desc d;
    cui_app *app;
    int selftest, probe, frames_run = 0;
    selftest_cap cap;
    idle_probe prb;
    if (!sh) return bbf_err(err, BBF_E_ARG, "ui", "NULL shell");
    memset(&cap, 0, sizeof cap);
    memset(&prb, 0, sizeof prb);
    memset(&d, 0, sizeof d);
    d.title = bb_identity_name(sh->st->locale);
    d.width = 1440; d.height = 900;
    d.min_width = 1280; d.min_height = 720;   /* design minimum (specifications/VALIDATION.md: 1280 x 720 logical) */
    d.theme = bb_theme_effective(&sh->st->theme, 0) == BB_PAL_DARK ? CUI_THEME_DARK : CUI_THEME_LIGHT;
    d.follow_system_theme = false;
    /* BB_UI_SELFTEST=1: hidden window, a bounded number of real frames through the Win32 backend, then exit 0.
     * Lets CI smoke-test the native shell without an interactive session (not a visual or input test). */
    selftest = getenv("BB_UI_SELFTEST") && !strcmp(getenv("BB_UI_SELFTEST"), "1");
    /* BB_UI_IDLE_PROBE=1: hidden window, production scheduling, frame counts while idle (see idle_probe_after) */
    probe = !selftest && getenv("BB_UI_IDLE_PROBE") && !strcmp(getenv("BB_UI_IDLE_PROBE"), "1");
    d.hidden = selftest || probe;
    app = cui_app_create(&d);
    if (!app) return bbf_err(err, BBF_E_UNAVAILABLE, "ui", "could not create the native window");
    sh->app = app;
    sh->ui = cui_app_ui(app);
    if (!load_fonts(sh)) {
        studio_detach_ctx();
        cui_app_destroy(app);
        sh->app = NULL;
        return bbf_err(err, BBF_E_INTERNAL, "ui", "embedded fonts failed to load");
    }
    sh->fonts_ok = 1;
    if (selftest) selftest_open(&cap);
#ifdef BB_ENG_MEDIA_WORKFLOW
    /* PH06-MA-I01 engineering evidence (BB_MA_SELFTEST=1 with BB_UI_SELFTEST=1): the Media workflow shot list, after the
     * shell opened the last selected workspace through the product's own switch path (OD-6) */
    if (selftest && getenv("BB_MA_SELFTEST") && !strcmp(getenv("BB_MA_SELFTEST"), "1")) bb_media_selftest_begin(sh);
#endif
    shell_subclass(sh, app, selftest);
    snprintf(sh->title_set, sizeof sh->title_set, "%s", d.title);
    if (!selftest) read_os_settings(sh);   /* the self-test sets its own themes; it never followed the OS */
    while (cui_app_frame(app)) {
        if (sh->os_settings_dirty && !selftest) { sh->os_settings_dirty = 0; read_os_settings(sh); }
        sh->minimized = cui_app_window_state(app) == CUI_WINDOW_MINIMIZED;
        if (selftest) selftest_step(sh, app, &cap, frames_run);
#ifdef BB_ENG_MEDIA_WORKFLOW
        /* PH06-MA-I02-CONT: cui_app_frame() ended the previous frame and began this one; a key must be applied here,
         * before the shell builds, or cui_end_frame clears it (CONT-A injected after win_frame, i.e. inside the frame) */
        /* BB-PRODUCT-I01: st_shot(), not selftest_shots[]: with the built-in shot list selftest_shots is NULL and the
         * direct index crashed the self-test (reproduced on 538d4db2 in the integrated configuration, run 48845508936) */
        if (selftest && cap.dir[0] && cap.shot < SELFTEST_SHOTS && st_shot(cap.shot)->label && !strncmp(st_shot(cap.shot)->label, "MA-", 3))
            bb_media_selftest_before_build(sh);
#endif
        win_frame(cui_app_ui(app), sh);
        /* CR-003 §6 step 8: once, after the first frame that left nothing to redraw (the shell is usable and idle) */
        if (!selftest && !probe && !sh->first_idle_done && !cui_needs_redraw(cui_app_ui(app))) {
            const bbf_ui_context *c = sh->st->svc.context;
            sh->first_idle_done = 1;
            if (c && c->first_idle) c->first_idle(c->user);
        }
        {   /* the title only when it changes: cui_app_set_title() also requests a redraw, and 27f99c6 called it after
             * every frame, which kept the window redrawing at the display rate forever (owner report 2026-12-08) */
            const char *t = bb_identity_name(sh->st->locale);
            if (strcmp(t, sh->title_set)) { snprintf(sh->title_set, sizeof sh->title_set, "%s", t); cui_app_set_title(app, t); }
        }
        if (selftest) {   /* self-test scheduling only: it captures screenshots on a fixed frame budget */
            cui_request_redraw(cui_app_ui(app));
            frames_run++;
            if (selftest_after(sh, app, &cap)) cui_app_quit(app);
        } else if (probe && idle_probe_after(sh, app, &prb)) {
            cui_app_quit(app);
        }
    }
    if (probe && !idle_probe_report(sh, app, &prb)) {
        studio_detach_ctx();
        cui_app_destroy(app);
        sh->app = NULL;
        sh->ui = NULL;
        return bbf_err(err, BBF_E_IO, "ui", "idle probe: the window rendered while idle");
    }
    if (selftest) {
        if (cap.manifest) fclose(cap.manifest);
        if (cap.ux03) fclose(cap.ux03);
        fprintf(stdout, "ui selftest: %d frames, fonts %s, backend %s, screenshots %d/%d%s%s, uia walks %d/%d\n", frames_run,
                sh->fonts_ok ? "ok" : "missing", cui_app_backend(app), cap.saved, cap.dir[0] ? SELFTEST_SHOTS : 0,
                cap.dir[0] ? " in " : "", cap.dir, cap.uia_pass, cap.uia_run);
        if (cap.ux03_run) fprintf(stdout, "ui selftest ux03: %d/%d checks %s\n", cap.ux03_pass, cap.ux03_run, cap.ux03_pass == cap.ux03_run ? "PASS" : "FAIL");
        if (cap.dir[0] && (cap.saved != SELFTEST_SHOTS || cap.uia_pass != cap.uia_run || cap.ux03_pass != cap.ux03_run)) {
            studio_detach_ctx();
        cui_app_destroy(app);
            sh->app = NULL;
            sh->ui = NULL;
            return bbf_err(err, BBF_E_IO, "ui", "selftest screenshots or UIA walks incomplete");
        }
    }
    studio_detach_ctx();
    cui_app_destroy(app);
    sh->app = NULL;
    sh->ui = NULL;
    bbf_err_clear(err);
    return BBF_OK;
#else
    (void)sh;
    return bbf_err(err, BBF_E_UNSUPPORTED, "ui", "native window backend is Windows-only in Phase 02");
#endif
}

void bb_shell_destroy(bb_shell *sh) {
    if (!sh) return;
#ifdef BB_ENG_MEDIA_WORKFLOW
    bb_media_view_quiesce(sh, 10000);   /* PH06-MA-I01: per-job cancel of every media job, bounded; nothing outlives the shell */
#endif
#ifdef BB_ENG_SUBTITLE_STUDIO
    bb_ss_quiesce(5000);        /* PH06-SS-I01: no Studio job outlives the shell */
    bb_semopt_quiesce(5000);    /* PH06-SEM-ACT01: install job cancelled, FP32 session + reservation released */
    bb_ss_forget_textures();    /* the preview texture belongs to the CUI context destroyed below */
#endif
#ifdef BB_ENG_DIRECTOR_STUDIO
    bb_ds_quiesce(5000);        /* PH05-DS-I01: close the Studio session while the host still exists */
    bb_ds_forget_textures();    /* they belong to the CUI context destroyed below */
#endif
    bb_ops_cancel_all();
    bb_shell_agent_free(sh);   /* Phase 04: cancels the Agent's requests and streams (disconnect is not cancel) */
    if (sh->ui && !sh->app) cui_destroy(sh->ui);
    if (sh->sw) cui_sw_destroy((cui_sw_renderer *)sh->sw);
    bbf_free(sh->pixels);
    bbf_free(sh);
}
