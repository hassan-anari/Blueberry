/* Shared shell chrome components (owner: B-UI). Phase 03, PH02-DEC-027 backlog.
 *
 * UI-POLISH-05: header icon button. One component for every icon-only header action (Search, Jobs, Notifications,
 *   Help, Account): component spec "Icon button 38 x 38, radius 9, optional pip or count; always has tooltip +
 *   accessible label". The whole 38 x 38 square is the hit area (CUI's SM icon button was 30 x 30); the glyph is
 *   20 px, centred. Hover = +6 % text tint, toggled = elevated fill, focus = 2 px focus ring, disabled = muted.
 * UI-POLISH-06: the ONE shared Back control. Same component and size on every page (the top bar is drawn for every
 *   route, full and bare shells alike), a larger 22 px arrow, the arrow from the semantic resolver (bb_icon_dir.c:
 *   EN points left, FA points right), Alt+Left, keyboard (Enter/Space) and UIA Invoke.
 * UI-POLISH-04: bb_tooltip formats "label  ·  shortcut" the way CUI's tooltip lays it out; the tooltip itself takes
 *   the reading direction of the control it describes (CUI patch 0006). */
#include "bb_shell_priv.h"
#include <stdio.h>
#include <string.h>

typedef struct ib_paint {
    const char *glyph;
    cui_color icon_c, fill, hover, focus;
    float icon_px;
    int hovered, selected, focused;
} ib_paint;

static cui_color alpha_of(cui_color c, int a) { c.a = (uint8_t)a; return c; }

static void paint_ib(cui_ctx *ui, cui_rect r, void *user) {
    ib_paint *p = (ib_paint *)user;
    cui_rect ir;
    if (p->selected) cui_draw_rect(ui, r, CUI_CORNERS(BB_ICON_BTN_RADIUS), p->fill);
    else if (p->hovered) cui_draw_rect(ui, r, CUI_CORNERS(BB_ICON_BTN_RADIUS), p->hover);
    if (p->focused) cui_draw_rect_border(ui, r, CUI_CORNERS(BB_ICON_BTN_RADIUS), alpha_of(p->fill, 0), p->focus, 2);
    ir.w = ir.h = p->icon_px;
    ir.x = r.x + (r.w - p->icon_px) * 0.5f;
    ir.y = r.y + (r.h - p->icon_px) * 0.5f;
    if (p->glyph) cui_draw_text(ui, CUI_FONT_ICONS, ir.w, (cui_vec2){ ir.x, ir.y }, p->icon_c, p->glyph, -1);
}

void bb_tooltip(bb_shell *sh, const char *label, const char *shortcut) {
    char t[256];
    if (!label || !*label) return;
    if (shortcut && *shortcut) {
        snprintf(t, sizeof t, "%s  \xC2\xB7  %s", label, shortcut);   /* CUI's "Label  ·  Keys" form (key caps) */
        cui_tooltip(sh->ui, cui_frame_strdup(sh->ui, t));
    } else cui_tooltip(sh->ui, label);
}

bool bb_icon_btn_px(bb_shell *sh, const char *id, const char *glyph, float icon_px, const char *name, const char *shortcut,
                    bool disabled, bool selected) {
    cui_ctx *ui = sh->ui;
    ib_paint p;
    cui_canvas_opts o;
    cui_canvas_result r;
    cui_id cid = cui_make_id(ui, id);
    memset(&p, 0, sizeof p);
    memset(&o, 0, sizeof o);
    o.focusable = !disabled;
    p.glyph = glyph;
    p.icon_px = icon_px;
    p.icon_c = bb_c(sh, disabled ? BB_ROLE_TEXT_MUTED : (selected ? BB_ROLE_ACCENT : BB_ROLE_TEXT_SECONDARY));
    p.fill = bb_c(sh, BB_ROLE_ELEVATED);
    p.hover = alpha_of(bb_c(sh, BB_ROLE_TEXT), 15);
    p.focus = bb_c(sh, BB_ROLE_FOCUS);
    p.selected = selected;
    p.focused = cui_focus_visible(ui, cid);
    p.hovered = !disabled && sh->ib_hover == cid;   /* last frame's answer: a resting pointer costs no frames */
    r = cui_canvas_ex(ui, id, CUI_PX(BB_ICON_BTN_SIZE), CUI_PX(BB_ICON_BTN_SIZE), paint_ib, &p, sizeof p, &o);
    if (r.hovered && !disabled) sh->ib_hover_next = cid;
    bb_a11y(sh, cid, CUI_A11Y_BUTTON, name, "", (disabled ? CUI_A11Y_DISABLED : 0u) | (selected ? CUI_A11Y_SELECTED : 0u));
    bb_tooltip(sh, name, shortcut);   /* also on disabled controls: the tooltip is the reason it is unavailable */
    if (cui_focused_id(ui) == cid) bb_note_focus(sh, name);
    return !disabled && r.clicked;
}

bool bb_icon_btn(bb_shell *sh, const char *id, const char *glyph, const char *name, const char *shortcut, bool disabled,
                 bool selected) {
    return bb_icon_btn_px(sh, id, glyph, BB_ICON_BTN_GLYPH, name, shortcut, disabled, selected);
}

/* UI-POLISH-06: the shared Back control. Returns 1 when it navigated. */
int bb_back_control(bb_shell *sh) {
    bool can = sh->st->router.pos > 0;
    bool hit = bb_icon_btn_px(sh, "shell-back", bb_dir_icon(sh, BB_SEM_NAV_BACK), BB_BACK_GLYPH, bb_t(sh, "shell.back"),
                              "Alt Left", !can, false);
    sh->back_id = cui_last_id(sh->ui);
    sh->back_controls++;   /* drawn this frame (tests: exactly one per frame, on every route) */
    if (hit) bb_router_back(&sh->st->router);
    return hit ? 1 : 0;
}
