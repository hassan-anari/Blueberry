/* DIR-03 Director Studio — scene editor (PH05-DS-I01; compiled only with -DBB_ENG_DIRECTOR_STUDIO=ON).
 *
 * The page of the approved design (docs/design/layouts/DIR-03-Director-Scene-Editor.png) on the real services: the
 * viewport shows frames the canonical packaged engine rendered through the native host (bb_director.c), every action is
 * a director_view@1 call on a host job, and every saved state is the storage document entity. Nothing here is a
 * mockup: a value the services did not answer is not drawn. States: no host, engine not installed (engineering kit
 * install), engine refused, no workspace, scene list (empty / populated), opening, open refused (pinned pack missing =
 * NOT_FOUND and identity mismatch = VERIFY are separate messages with separate actions), ready, and save refusals
 * (stale base, storage errors). Lighting edits are session-only and labelled so (DS-08). Agent proposals are gated (DS-07).
 *
 * PH05-DS-I03 (BB-UX01 DIR-03 delta DM1-DM6, presentation only; the approved editor structure is kept: scene tree +
 * asset library | toolbar, viewport, shot strip | portrait preview + inspector):
 *   DM1 shot views are letterboxed to 9:16 with action / title safe guides; the portrait preview renders at 9:16
 *   DM2 bottom shot strip of 9:16 renders; the asset library region stays in place as unavailable (no add-object yet)
 *   DM3 no build / admission / renderer / frame-counter chrome on the page: technical facts live in Details
 *   DM4 objects and shots by localized display names (catalogue key fallback), ids only in Details
 *   DM5 distinct orbit glyphs, scene undo / redo of the working copy, one Apply per inspector section (UX-P03 not adopted)
 *   DM6 sidebar rail below 1600 px, inspector never below the fold.
 * PH05-DS-I04 (QA03-F2): DM6 uses the SHARED BB-UX02 S-07 interfaces only - the shell's focused-editor rail
 * (sidebar_collapsed_now: DIR-03 is a focused editor, rail below 1600 px, saved preference untouched) and the shared
 * inspector pane (bb_inspector_pane_begin/end: a column >= 1366 px, an edge strip + side sheet below). The Studio keeps
 * no rail or pane mechanism of its own. */
#include "bb_shell_priv.h"
#include "bb_nav.h"
#include "bb_director.h"
#include "bb_content.h"
#include "bb_ui_kit.h"
#include "bb_present.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static void close_scene(bb_shell *sh);   /* BB-PRODUCT-I01 */

typedef struct ds_view {
    /* object / shot / light drafts bound to what they were loaded from */
    int obj_for, shot_for;
    double opos[3], orot_z;
    double spos[3], stgt[3], sfov;
    int light_sel;
    float lint;
    double lcct;
    bool len;
    int light_for;
    /* viewport pointer */
    bool dragging;
    float last_mx, last_my, drag_dist;
    int view_seg;                    /* 0 perspective, 1 + shot */
    char new_title[200];
    bool details_open, sec_obj, sec_cam, sec_light, sec_rev;
    char scene_for[37];              /* drafts belong to this scene (and its revision) */
    long long rev_for;
} ds_view;
static ds_view g_dv = { .obj_for = -1, .shot_for = -1, .sec_obj = true, .sec_cam = true, .sec_light = true, .sec_rev = true };

static void section_title(bb_shell *sh, const char *t) {
    cui_text(sh->ui, t, .font = sh->f_semibold, .size = 14.5f, .color = bb_c(sh, BB_ROLE_TEXT));
}
static void muted(bb_shell *sh, const char *t) {
    cui_text(sh->ui, t, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
}
static const char *fmt(char *b, size_t n, const char *f, ...) {
    va_list ap; va_start(ap, f); vsnprintf(b, n, f, ap); va_end(ap); return b;
}

/* ------------------------------------------------------------------ state pages */
static void state_page(bb_shell *sh, const char *icon, const char *title, const char *desc, const char *action, int *clicked) {
    cui_box(sh->ui, .width = CUI_FILL, .pad = 40, .bg = bb_c(sh, BB_ROLE_SURFACE), .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .radius = 12) {
        bool hit = cui_empty_state(sh->ui, title, .icon = icon, .description = desc, .action = action);
        if (clicked) *clicked = hit;
    }
}

static const char *pack_state_key(int st) {
    switch (st) {
    case BB_PACK_OK: return "ds.pack.ok";
    case BB_PACK_NOT_INSTALLED: return "ds.pack.not_installed";
    case BB_PACK_OTHER_VERSION: return "ds.pack.other_version";
    case BB_PACK_MISMATCH: return "ds.pack.mismatch";
    default: return "ds.pack.unknown";
    }
}
static cui_tone pack_tone(int st) {
    return st == BB_PACK_OK ? CUI_TONE_SUCCESS : st == BB_PACK_MISMATCH ? CUI_TONE_DANGER : st == BB_PACK_UNKNOWN ? CUI_TONE_NEUTRAL : CUI_TONE_WARNING;
}
static void packs_panel(bb_shell *sh, const bb_ds *d) {
    int i; char b[200];
    section_title(sh, bb_t(sh, "ds.packs"));
    if (!d->npack) { muted(sh, bb_t(sh, "ds.packs_none")); return; }
    for (i = 0; i < d->npack; i++) {
        const bb_ds_pack *p = &d->pack[i];
        cui_id_scope(sh->ui, p->id) {
            cui_column(sh->ui, .gap = 4, .width = CUI_FILL, .pad = 10, .radius = 8, .bg = bb_c(sh, BB_ROLE_ELEVATED)) {
                cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                    cui_icon(sh->ui, CUI_ICON_PACKAGE, 16, bb_c(sh, BB_ROLE_TEXT_SECONDARY));
                    cui_text(sh->ui, fmt(b, sizeof b, "%s %s", p->id, p->version), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true, .width = CUI_FILL);
                    cui_badge(sh->ui, bb_t(sh, pack_state_key(p->state)), .tone = pack_tone(p->state));
                }
                if (p->state == BB_PACK_OTHER_VERSION) muted(sh, fmt(b, sizeof b, "%s %s", bb_t(sh, "ds.pack.installed_is"), p->installed_version));
                if (p->state != BB_PACK_OK && p->state != BB_PACK_UNKNOWN) {
                    if (cui_button(sh->ui, bb_t(sh, p->state == BB_PACK_MISMATCH ? "ds.pack.verify_action" : "ds.pack.install_action"), .size = CUI_SIZE_SM, .icon = CUI_ICON_DOWNLOAD))
                        bb_ov05_open(sh, p->id);
                }
            }
        }
    }
    muted(sh, bb_t(sh, "ds.packs_note"));
}

/* NOT_FOUND and VERIFY are different situations with different remedies: never one generic "error" */
static void open_refused(bb_shell *sh, const bb_ds *d) {
    const char *title, *desc, *icon;
    if (d->open_status == BBF_E_NOT_FOUND) { title = "ds.nf.title"; desc = "ds.nf.desc"; icon = CUI_ICON_PACKAGE; }
    else if (d->open_status == BBF_E_VERIFY) { title = "ds.vf.title"; desc = "ds.vf.desc"; icon = CUI_ICON_SHIELD; }
    else if (d->open_status == BBF_E_BUSY) { title = "ds.busy.title"; desc = "ds.busy.desc"; icon = CUI_ICON_CLOCK; }
    else { title = "ds.err.title"; desc = bb_ds_status_key(d->open_status); icon = CUI_ICON_CIRCLE_ALERT; }
    cui_column(sh->ui, .gap = 12, .width = CUI_FILL) {
        cui_alert(sh->ui, bb_t(sh, title), .description = bb_t(sh, desc), .icon = icon,
                  .tone = d->open_status == BBF_E_VERIFY ? CUI_TONE_DANGER : CUI_TONE_WARNING);
        bb_a11y(sh, 0, CUI_A11Y_TEXT, bb_t(sh, title), d->open_status == BBF_E_NOT_FOUND ? "NOT_FOUND" : d->open_status == BBF_E_VERIFY ? "VERIFY" : bbf_status_name(d->open_status), 0);
        bb_panel_begin(sh, NULL, NULL);
        packs_panel(sh, d);
        bb_panel_end(sh);
        cui_row(sh->ui, .gap = 8) {
            if (cui_button(sh->ui, bb_t(sh, "ds.back_to_scenes"), .icon = CUI_ICON_ARROW_LEFT)) close_scene(sh);
        }
    }
}

/* bb_capability_notice names "the previous component" for assistive technology (bb_a11y id 0); a notice whose own rows
 * carry no id would otherwise rename the control drawn before it (seen: the header Save button). An id'd empty anchor
 * right before the notice takes that annotation. Reported to BB-UX02 (PR #109) as a kit fix. */
static void anchor_paint(cui_ctx *ui, cui_rect r, void *user) { (void)ui; (void)r; (void)user; }
static bool ds_notice(bb_shell *sh, const char *id, const bb_notice *n) {
    char aid[64]; int z = 0;
    snprintf(aid, sizeof aid, "%s-a11y", id);
    cui_canvas(sh->ui, aid, CUI_PX(1), CUI_PX(1), anchor_paint, &z, sizeof z);   /* an id'd component: takes the notice's name */
    return bb_capability_notice(sh, id, n);
}

/* ------------------------------------------------------------------ names (DM4): never an id on the page */
static const char *obj_name(bb_shell *sh, const bb_ds *d, int i, char *out, size_t cap) {
    char key[120], hum[120]; const char *t; int k, same = 0, nth = 0;
    snprintf(key, sizeof key, "ds.asset.%s", d->obj[i].asset);
    t = bb_t(sh, key);
    if (!strcmp(t, key)) { bb_humanize_key(d->obj[i].asset[0] ? d->obj[i].asset : d->obj[i].id, hum, sizeof hum); t = hum; }
    for (k = 0; k < d->nobj; k++) if (!strcmp(d->obj[k].asset, d->obj[i].asset)) { same++; if (k <= i) nth++; }
    if (same > 1) snprintf(out, cap, "%s %d", t, nth); else snprintf(out, cap, "%s", t);
    return out;
}
static const char *shot_name(bb_shell *sh, const bb_ds *d, int i, char *out, size_t cap) {
    char key[120], hum[120]; const char *t;
    snprintf(key, sizeof key, "ds.shot_name.%s", d->shot[i].id);
    t = bb_t(sh, key);
    if (!strcmp(t, key)) { bb_humanize_key(d->shot[i].id, hum, sizeof hum); snprintf(out, cap, "%s %s", bb_t(sh, "ds.shot"), hum); }
    else snprintf(out, cap, "%s", t);
    return out;
}
static const char *scene_title(bb_shell *sh, const bb_ds *d) {
    if (sh->st->locale == BBF_LOCALE_FA && d->title_fa[0]) return d->title_fa;
    return d->title[0] ? d->title : bb_t(sh, "ds.untitled_scene");
}

/* BB-PRODUCT-I01: Director's route carries its content key (director/:id/scene/:scene, NAVIGATION_ROUTING.md §2).
 * Entered FROM a content item (the route carries ?cnt=<uuid>, the origin): the scene list is that item's scenes, a new
 * scene is bound to that item (no new item is created), a scene opens only when it is bound to that item, and the page
 * names the item with "Back to content". Without an origin (sidebar) the accepted standalone behaviour is unchanged.
 * In both, a stored open scene becomes the route, so a restart (or Back) reopens exactly that scene. */
static const char *route_content(bb_shell *sh) {
    const bb_location *loc = bb_router_current(&sh->st->router);
    return !strcmp(bb_router_id(loc->index), "DIR-03") && loc->nparams > 0 && bb_router_uuid_ok(loc->val[0]) ? loc->val[0] : "";
}
static const char *route_scene(bb_shell *sh) {
    const bb_location *loc = bb_router_current(&sh->st->router);
    return !strcmp(bb_router_id(loc->index), "DIR-03") && loc->nparams > 1 && bb_router_uuid_ok(loc->val[1]) ? loc->val[1] : "";
}
static const char *route_origin(bb_shell *sh) {   /* the content item Director was opened for ("" = standalone) */
    const bb_location *loc = bb_router_current(&sh->st->router);
    return !strcmp(bb_router_id(loc->index), "DIR-03") ? loc->cnt : "";
}
static int g_open_rc;   /* the last exact open of a route's scene (0 none) */
static char g_open_for[80];   /* the route (content/scene) already opened or written by this page: never reopened */
/* the route names the open scene once it is stored (doc_rev > 0); the list route has no scene */
static void route_to(bb_shell *sh, const char *content_id, const char *scene_id) {
    const char *p[2];
    char c[37], sc[37];
    snprintf(c, sizeof c, "%s", content_id ? content_id : "");
    snprintf(sc, sizeof sc, "%s", scene_id ? scene_id : "");
    snprintf(g_open_for, sizeof g_open_for, "%s/%s", c, sc);   /* a route this page wrote is not an open request */
    if (!strcmp(route_content(sh), c) && !strcmp(route_scene(sh), sc)) return;
    p[0] = c[0] ? c : NULL; p[1] = sc[0] ? sc : NULL;
    bb_nav_go(sh, "DIR-03", p, 2);
}

static void close_scene(bb_shell *sh) {   /* BB-PRODUCT-I01: back to the list of the route's origin (or all scenes) */
    char origin[37];
    snprintf(origin, sizeof origin, "%s", route_origin(sh));
    bb_ds_close();
    g_open_rc = 0;
    route_to(sh, origin, NULL);
}

static void scene_list(bb_shell *sh, const bb_ds *d) {
    char b[240]; int i, shown = 0;
    char cid[37];
    snprintf(cid, sizeof cid, "%s", route_origin(sh));   /* standalone: every scene (unchanged) */
    bb_panel_begin_id(sh, "ds-scenes", bb_t(sh, "ds.scenes"), NULL);
    if (d->scenes_status != BBF_OK && d->scenes_status != 0) muted(sh, bb_t(sh, bb_ds_status_key(d->scenes_status)));
    if (route_scene(sh)[0] && g_open_rc && g_open_rc != BBF_OK)
        cui_alert(sh->ui, bb_t(sh, "ds.ctx.scene_not_found"), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_CIRCLE_ALERT);
    for (i = 0; i < d->nscenes; i++) if (!cid[0] || !strcmp(d->scenes[i].content_id, cid)) shown++;
    if (!shown) {
        int hit = 0;
        state_page(sh, CUI_ICON_LAYERS, bb_t(sh, "ds.empty.title"), bb_t(sh, cid[0] ? "ds.ctx.empty" : "ds.empty.desc"), bb_t(sh, "ds.new_scene"), &hit);
        if (hit) bb_ds_new_scene_for(cid, bb_t(sh, "ds.new_scene_title"));
    } else {
        for (i = 0; i < d->nscenes; i++) {
            const bb_ds_scene_row *r = &d->scenes[i];
            if (cid[0] && strcmp(r->content_id, cid)) continue;   /* only the exact item's scenes */
            cui_id_scope(sh->ui, r->id) {
                const char *nm = r->title[0] ? r->title : bb_t(sh, "ds.untitled_scene");
                if (cui_list_item(sh->ui, nm, .icon = CUI_ICON_LAYERS,
                                  .subtitle = fmt(b, sizeof b, bb_t(sh, "ds.saved_rev_fmt"), r->rev),
                                  .trailing = bb_t(sh, "ds.open"))) {
                    char rid[37], rc[37];
                    snprintf(rid, sizeof rid, "%s", r->id); snprintf(rc, sizeof rc, "%s", r->content_id);
                    if (bb_ds_open_scene_of(rid, cid) == BBF_OK) route_to(sh, rc, rid);
                }
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, "", 0);
            }
        }
        cui_row(sh->ui, .gap = 8) {
            if (cui_button(sh->ui, bb_t(sh, "ds.new_scene"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_PLUS)) bb_ds_new_scene_for(cid, bb_t(sh, "ds.new_scene_title"));
        }
    }
    bb_panel_end(sh);
}

/* ------------------------------------------------------------------ viewport */
/* cui_color is 8-bit RGBA (CUI_RGB): the viewport well is a fixed neutral dark (a 3D viewport, both themes) and the frame
 * is drawn untinted (opaque white). Text about the frame (selection, shot) is NOT painted into the canvas: it is a
 * real text node under the viewport, so it is shaped, mirrored and bidi-ordered like every other string (FA/RTL).
 * DM1: in a shot view the frame is the 9:16 render of the shot camera, letterboxed in the well, outlined, with the
 * action-safe (5 %) and title-safe (10 %) guides and the caption band (lower 20 %) of vertical video. */
typedef struct vp_paint { uint64_t tex; int w, h; cui_color bg; int shot; } vp_paint;
static void safe_guides(cui_ctx *ui, cui_rect ir) {
    cui_color frame = CUI_RGBA(0xffffffb0), act = CUI_RGBA(0xffffff55), title = CUI_RGBA(0xf2d27a8c);
    cui_rect a = { ir.x + ir.w * 0.05f, ir.y + ir.h * 0.05f, ir.w * 0.90f, ir.h * 0.90f };
    cui_rect t = { ir.x + ir.w * 0.10f, ir.y + ir.h * 0.10f, ir.w * 0.80f, ir.h * 0.80f };
    cui_draw_rect_border(ui, ir, CUI_CORNERS(0), CUI_RGBA(0x00000000), frame, 1.5f);
    cui_draw_rect_border(ui, a, CUI_CORNERS(0), CUI_RGBA(0x00000000), act, 1.0f);
    cui_draw_rect_border(ui, t, CUI_CORNERS(0), CUI_RGBA(0x00000000), title, 1.0f);
    cui_draw_line(ui, (cui_vec2){ t.x, ir.y + ir.h * 0.80f }, (cui_vec2){ t.x + t.w, ir.y + ir.h * 0.80f }, 1.0f, title);   /* caption band */
}
static void vp_paint_fn(cui_ctx *ui, cui_rect r, void *user) {
    vp_paint *p = (vp_paint *)user;
    cui_draw_rect(ui, r, CUI_CORNERS(10), p->bg);
    if (p->tex && p->w > 0 && p->h > 0) {
        float s = fminf(r.w / p->w, r.h / p->h), w = p->w * s, h = p->h * s;
        cui_rect ir = { r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, w, h };
        cui_draw_image(ui, (cui_texture)p->tex, ir, (cui_rect){ 0, 0, 1, 1 }, p->shot ? CUI_CORNERS(0) : CUI_CORNERS(8), CUI_RGB(0xffffff));
        if (p->shot) safe_guides(ui, ir);
    }
}
static void viewport(bb_shell *sh, const bb_ds *d, float h) {
    cui_ctx *ui = sh->ui;
    vp_paint p; cui_canvas_result cr;
    memset(&p, 0, sizeof p);
    p.tex = d->vp_tex; p.w = d->vp_w; p.h = d->vp_h;
    p.bg = CUI_RGB(0x1b1d22);
    p.shot = d->view_shot >= 0 && !d->vp_is_orbit;
    cr = cui_canvas_ex(ui, "ds-viewport", CUI_FILL, CUI_PX(h), vp_paint_fn, &p, sizeof p, &(cui_canvas_opts){ .focusable = true });
    bb_a11y(sh, 0, CUI_A11Y_IMAGE, bb_t(sh, "ds.viewport"), d->vp_w > 0 ? "frame" : "", 0);
    /* B1 (PH05-DS-I02): the render size is the drawable canvas in DEVICE pixels. sh->scale is the headless shell's pixel
     * ratio and 0 in the Win32 window, where the window's own DPI scale applies. In a shot view the Studio renders the
     * 9:16 box of that canvas (bb_director.c want_size). */
    {   float px = sh->scale > 0 ? sh->scale : cui_dpi_scale(ui);
        if (!(px > 0)) px = 1.0f;
        if (cr.rect.w > 16 && cr.rect.h > 16) bb_ds_viewport((int)(cr.rect.w * px + 0.5f), (int)(cr.rect.h * px + 0.5f)); }
    /* pointer: drag orbits (perspective view), a click without drag picks on the displayed orbit frame */
    if (cr.pressed && cui_mouse_down(ui, CUI_MOUSE_LEFT)) {
        if (!g_dv.dragging) { g_dv.dragging = true; g_dv.drag_dist = 0; }
        else if (d->view_shot < 0) {
            float dx = cr.mouse.x - g_dv.last_mx, dy = cr.mouse.y - g_dv.last_my;
            g_dv.drag_dist += fabsf(dx) + fabsf(dy);
            if (g_dv.drag_dist > 4 && (dx != 0 || dy != 0)) bb_ds_orbit(-dx * 0.4f, dy * 0.3f, 0);
        }
        g_dv.last_mx = cr.mouse.x; g_dv.last_my = cr.mouse.y;
    }
    if (cr.clicked) {
        if (g_dv.drag_dist <= 4 && d->vp_w > 0 && d->view_shot < 0) {
            float s = fminf(cr.rect.w / d->vp_w, cr.rect.h / d->vp_h), w = d->vp_w * s, hh = d->vp_h * s;
            float fx = (cr.mouse.x - (cr.rect.w - w) / 2) / s, fy = (cr.mouse.y - (cr.rect.h - hh) / 2) / s;
            bb_ds_pick(fx, fy);
        }
        g_dv.dragging = false;
    }
    if (!cui_mouse_down(ui, CUI_MOUSE_LEFT)) g_dv.dragging = false;
}

/* DM5: orbit glyphs of their own (an orbit ellipse around a centre with the travel arrow), never the undo / redo arrows.
 * The direction is spatial (around the scene), so it is not mirrored in RTL. Focusable: Enter / Space orbit. */
typedef struct orbit_glyph { int dir; cui_color c; int disabled; } orbit_glyph;
static void orbit_paint(cui_ctx *ui, cui_rect r, void *user) {
    orbit_glyph *o = (orbit_glyph *)user;
    cui_vec2 c = { r.x + r.w / 2, r.y + r.h / 2 };
    float rad = fminf(r.w, r.h) * 0.30f, a0 = o->dir < 0 ? 0.55f : 3.70f, a1 = a0 + 4.6f, ae = o->dir < 0 ? a1 : a0;
    cui_color col = o->disabled ? CUI_RGBA(0x88888880) : o->c;
    cui_draw_circle(ui, c, 2.2f, col);
    cui_draw_arc(ui, c, rad, a0, a1, 1.6f, col);
    {   cui_vec2 tip = { c.x + rad * cosf(ae), c.y + rad * sinf(ae) };
        float tx = -sinf(ae) * (o->dir < 0 ? 1.0f : -1.0f), ty = cosf(ae) * (o->dir < 0 ? 1.0f : -1.0f);   /* travel direction */
        cui_vec2 pts[3] = { { tip.x + tx * 4.0f, tip.y + ty * 4.0f },
                            { tip.x - tx * 1.5f + ty * 3.2f, tip.y - ty * 1.5f - tx * 3.2f },
                            { tip.x - tx * 1.5f - ty * 3.2f, tip.y - ty * 1.5f + tx * 3.2f } };
        cui_draw_polygon(ui, pts, 3, col); }
}
static int orbit_button(bb_shell *sh, const char *id, int dir, const char *label, int disabled) {
    orbit_glyph o; cui_canvas_result cr;
    o.dir = dir; o.c = bb_c(sh, BB_ROLE_TEXT_SECONDARY); o.disabled = disabled;
    cr = cui_canvas_ex(sh->ui, id, CUI_PX(30), CUI_PX(30), orbit_paint, &o, sizeof o, &(cui_canvas_opts){ .focusable = !disabled });
    if (cr.hovered && !disabled) cui_tooltip(sh->ui, label);
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, label, "", disabled ? 0 : CUI_A11Y_FOCUSABLE);
    return cr.clicked && !disabled;
}

static void toolbar(bb_shell *sh, const bb_ds *d) {
    const char *items[1 + BB_DS_MAX_SHOT]; char names[BB_DS_MAX_SHOT][100]; int i, n = 1, seg;
    items[0] = bb_t(sh, "ds.perspective");
    for (i = 0; i < d->nshot && n < 1 + BB_DS_MAX_SHOT && i < 4; i++) { shot_name(sh, d, i, names[i], sizeof names[i]); items[n++] = names[i]; }
    seg = d->view_shot < 0 ? 0 : d->view_shot + 1;
    cui_row(sh->ui, .gap = 6, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
        if (orbit_button(sh, "ds-orbit-l", -1, bb_t(sh, "ds.orbit_left"), d->view_shot >= 0)) bb_ds_orbit(-20, 0, 0);
        if (orbit_button(sh, "ds-orbit-r", 1, bb_t(sh, "ds.orbit_right"), d->view_shot >= 0)) bb_ds_orbit(20, 0, 0);
        if (cui_icon_button(sh->ui, CUI_ICON_ZOOM_IN, .tooltip = bb_t(sh, "ds.zoom_in"), .disabled = d->view_shot >= 0)) bb_ds_orbit(0, 0, 0.8f);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ds.zoom_in"), "", 0);
        if (cui_icon_button(sh->ui, CUI_ICON_ZOOM_OUT, .tooltip = bb_t(sh, "ds.zoom_out"), .disabled = d->view_shot >= 0)) bb_ds_orbit(0, 0, 1.25f);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ds.zoom_out"), "", 0);
        cui_spacer(sh->ui);
        if (cui_segmented(sh->ui, "ds-view", items, n, &seg, .size = CUI_SIZE_SM)) bb_ds_view(seg - 1);
        /* DM3: the renderer choice is a view option, not page chrome (only when the optional GPU runtime is installed) */
        if (d->gpu_runtime_installed && d->engine_reports_backend) {
            if (cui_menu_begin(sh->ui, bb_t(sh, "ds.view_options"), &(cui_menu_opts){ .icon = CUI_ICON_SLIDERS_HORIZONTAL, .icon_only = true })) {
                if (cui_menu_item_ex(sh->ui, bb_t(sh, "ds.use_gpu"), &(cui_menu_item_opts){ .checked = d->want_gpu != 0 })) bb_ds_set_gpu(d->want_gpu ? 0 : 1);
                cui_menu_end(sh->ui);
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ds.view_options"), "", 0);
        }
    }
}

/* the one status line under the viewport (DM3): what is selected or which shot is shown, and a renderer limitation
 * only when the user asked for the GPU and the frame was rendered on the CPU (truthful, one sentence) */
static void status_line(bb_shell *sh, const bb_ds *d) {
    char b[200], nm[120];
    cui_row(sh->ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .wrap = true) {
        if (d->view_shot >= 0 && d->view_shot < d->nshot)
            cui_text(sh->ui, fmt(b, sizeof b, bb_t(sh, "ds.looking_through_fmt"), shot_name(sh, d, d->view_shot, nm, sizeof nm)), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
        else if (d->selected >= 0 && d->selected < d->nobj)
            cui_text(sh->ui, fmt(b, sizeof b, "%s: %s", bb_t(sh, "ds.selected"), obj_name(sh, d, d->selected, nm, sizeof nm)), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
        else cui_text(sh->ui, bb_t(sh, "ds.hint_pick"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
        cui_spacer(sh->ui);
        if (d->want_gpu && d->backend_used == 1) {
            bb_notice n; memset(&n, 0, sizeof n);
            n.kind = BB_NOTICE_LIMITATION; n.compact = true;
            n.title = bb_t(sh, d->gpu_status == BBF_E_TIMEOUT ? "ds.gpu_stalled" : "ds.gpu_fallback");
            cui_box(sh->ui, .width = CUI_PX(300)) { ds_notice(sh, "ds-gpu-notice", &n); }
        }
        if (d->last_status != BBF_OK && d->last_status != 0 && d->last_status != BBF_E_STATE)
            cui_text(sh->ui, bb_status_sentence_s(sh, d->last_status), .size = 12.5f, .color = bb_c(sh, BB_ROLE_WARNING));
    }
}

/* DM2: the bottom shot strip - one tile per shot with its own 9:16 render, name and field of view; the selected shot is
 * outlined. bb_thumb_tile caps portrait frames at 1.2:1 to keep media rows even (BB-UX02), which would distort a 9:16
 * render, so the strip uses the same card conventions with an uncropped 9:16 frame. */
static void shot_strip(bb_shell *sh, const bb_ds *d) {
    int i; char nm[120], sub[80], subs[48];
    cui_row(sh->ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
        cui_text(sh->ui, bb_t(sh, "ds.shots"), .font = sh->f_semibold, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true);
        cui_scroll(sh->ui, .id = "ds-strip", .width = CUI_FILL, .height = CUI_PX(150), .horizontal = true) {
            cui_row(sh->ui, .gap = 10, .align = CUI_ALIGN_START) {
                for (i = 0; i < d->nshot; i++) {
                    bool sel = d->selected_shot == i, hit;
                    shot_name(sh, d, i, nm, sizeof nm);
                    /* QA03-F6: the tile shows the short form (never truncated at 1280 / 1600); the full sentence is the
                     * tile's accessible value and tooltip */
                    snprintf(sub, sizeof sub, bb_t(sh, "ds.fov_fmt"), d->shot[i].fov);
                    snprintf(subs, sizeof subs, bb_t(sh, "ds.fov_short_fmt"), d->shot[i].fov);
                    cui_push_id_int(sh->ui, i);
                    hit = cui_card_begin(sh->ui, &(cui_card_opts){ .id = "shot", .width = CUI_PX(176), .pad = 8, .gap = 4, .hoverable = true, .selected = sel });
                    cui_row(sh->ui, .gap = 10, .align = CUI_ALIGN_START) {
                        cui_box(sh->ui, .width = CUI_PX(63), .height = CUI_PX(112), .radius = 6, .clip = true, .bg = CUI_RGB(0x1b1d22)) {
                            if (d->th_tex[i]) cui_image(sh->ui, (cui_texture)d->th_tex[i], .width = CUI_PX(63), .height = CUI_PX(112), .radius = 6);
                        }
                        cui_column(sh->ui, .gap = 4, .width = CUI_FILL) {
                            cui_text(sh->ui, nm, .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
                            cui_text(sh->ui, subs, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
                            cui_badge(sh->ui, "9:16", .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
                        }
                    }
                    cui_card_end(sh->ui);
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, sub, sel ? CUI_A11Y_SELECTED : 0);
                    cui_tooltip(sh->ui, sub);
                    if (hit) bb_ds_preview(i);
                    cui_pop_id(sh->ui);
                }
            }
        }
    }
}

/* left column: the scene's objects by name (DM4) and the asset library kept in place as unavailable (DM2) */
static void scene_tree(bb_shell *sh, const bb_ds *d) {
    int i; char nm[120];
    section_title(sh, bb_t(sh, "ds.scene"));
    for (i = 0; i < d->nobj; i++) {
        cui_push_id_int(sh->ui, i);
        obj_name(sh, d, i, nm, sizeof nm);
        if (cui_list_item(sh->ui, nm, .icon = CUI_ICON_BOX, .selected = d->selected == i)) bb_ds_select(i);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, d->selected == i ? "selected" : "", 0);
        cui_tooltip(sh->ui, nm);   /* QA03-F6: the full name on hover should a very long name still not fit */
        cui_pop_id(sh->ui);
    }
    cui_gap(sh->ui, 4);
    section_title(sh, bb_t(sh, "ds.cameras"));
    for (i = 0; i < d->nshot; i++) {
        cui_push_id_int(sh->ui, 100 + i);
        shot_name(sh, d, i, nm, sizeof nm);
        if (cui_list_item(sh->ui, nm, .icon = CUI_ICON_CAMERA, .selected = d->selected_shot == i)) bb_ds_preview(i);
        cui_pop_id(sh->ui);
    }
}
static void asset_library(bb_shell *sh) {
    bb_notice n; memset(&n, 0, sizeof n);
    n.kind = BB_NOTICE_UNAVAILABLE;
    n.title = bb_t(sh, "ds.assets_unavailable");
    n.body = bb_t(sh, "ds.assets_unavailable_desc");
    bb_region_unavailable(sh, "ds-assets", bb_t(sh, "ds.asset_library"), "package", &n, 90);
}

/* a field of the section being drawn has keyboard focus (its typed text may not be committed yet): Apply stays enabled */
static int g_field_focus;
/* a number field with an accessible name ("<group> <axis>") and its committed value exposed to UIA / the a11y tree; the
 * visible label is the short one. The field is the previous component when bb_a11y annotates it (cui_number sets it). */
static void ds_number(bb_shell *sh, const char *id, double *v, double lo, double hi, const char *label, const char *a11y_name,
                      double step, int decimals, const char *suffix) {
    char val[48];
    cui_number(sh->ui, id, v, lo, hi, .label = label, .step = step, .decimals = decimals, .suffix = suffix, .width = CUI_FILL);
    if (cui_focused_id(sh->ui) == cui_last_id(sh->ui)) g_field_focus = 1;
    snprintf(val, sizeof val, "%.*f", decimals, *v);
    bb_a11y(sh, 0, CUI_A11Y_EDIT, a11y_name, val, CUI_A11Y_FOCUSABLE);
}
static void numbers3(bb_shell *sh, const char *id, const char *group, double v[3], double lo, double hi) {
    static const char *const ax[3] = { "X", "Y", "Z" };
    int k; char nid[64], nm[160];
    for (k = 0; k < 3; k++) {
        snprintf(nid, sizeof nid, "%s-%s", id, ax[k]);
        snprintf(nm, sizeof nm, "%s %s", group, ax[k]);
        cui_row(sh->ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            cui_text(sh->ui, ax[k], .font = sh->f_medium, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_PX(14), .nowrap = true, .direction = CUI_DIRECTION_LTR);
            cui_number(sh->ui, nid, &v[k], lo, hi, .step = 0.05, .decimals = 2, .suffix = "m", .width = CUI_FILL);
            if (cui_focused_id(sh->ui) == cui_last_id(sh->ui)) g_field_focus = 1;
            {   char val[48]; snprintf(val, sizeof val, "%.2f", v[k]); bb_a11y(sh, 0, CUI_A11Y_EDIT, nm, val, CUI_A11Y_FOCUSABLE); }
        }
    }
}
static int differs3(const double a[3], const double b[3]) { return fabs(a[0] - b[0]) > 1e-9 || fabs(a[1] - b[1]) > 1e-9 || fabs(a[2] - b[2]) > 1e-9; }

/* DM1: the shot camera's portrait preview at 9:16 with the same guides as the viewport */
static void pv_paint_fn(cui_ctx *ui, cui_rect r, void *user) {
    vp_paint *p = (vp_paint *)user;
    cui_draw_rect(ui, r, CUI_CORNERS(8), p->bg);
    if (p->tex && p->w > 0 && p->h > 0) {
        float s = fminf(r.w / p->w, r.h / p->h), w = p->w * s, h = p->h * s;
        cui_rect ir = { r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, w, h };
        cui_draw_image(ui, (cui_texture)p->tex, ir, (cui_rect){ 0, 0, 1, 1 }, CUI_CORNERS(0), CUI_RGB(0xffffff));
        safe_guides(ui, ir);
    }
}
static void portrait_preview(bb_shell *sh, const bb_ds *d, const bb_ds_shot *s) {
    vp_paint p; cui_canvas_result cr; float px;
    memset(&p, 0, sizeof p);
    if (d->pv_tex && !strcmp(d->pv_shot, s->id)) { p.tex = d->pv_tex; p.w = d->pv_w; p.h = d->pv_h; }
    p.bg = CUI_RGB(0x1b1d22); p.shot = 1;
    cui_row(sh->ui, .width = CUI_FILL, .justify = CUI_JUSTIFY_CENTER) {
        cr = cui_canvas(sh->ui, "ds-portrait", CUI_PX(135), CUI_PX(240), pv_paint_fn, &p, sizeof p);
    }
    bb_a11y(sh, 0, CUI_A11Y_IMAGE, bb_t(sh, "ds.shot_preview"), p.tex ? "9:16" : "", 0);
    px = sh->scale > 0 ? sh->scale : cui_dpi_scale(sh->ui);
    if (!(px > 0)) px = 1.0f;
    if (cr.rect.w > 16) bb_ds_preview_size((int)(cr.rect.w * px + 0.5f) & ~1, (int)(cr.rect.h * px + 0.5f) & ~1);
    muted(sh, bb_t(sh, "ds.safe_note"));
}

static void inspector(bb_shell *sh, const bb_ds *d) {
    char b[240], nm[120];
    /* shot camera: portrait preview + camera (the approved order: preview first) */
    if (bb_inspector_section_begin(sh, bb_t(sh, "ds.shot_camera"), "camera", &g_dv.sec_cam)) {
        if (d->selected_shot < 0 || d->selected_shot >= d->nshot) muted(sh, bb_t(sh, "ds.shot_none"));
        else {
            const bb_ds_shot *s = &d->shot[d->selected_shot];
            int dirty;
            if (g_dv.shot_for != d->selected_shot) { memcpy(g_dv.spos, s->pos, sizeof g_dv.spos); memcpy(g_dv.stgt, s->target, sizeof g_dv.stgt); g_dv.sfov = s->fov; g_dv.shot_for = d->selected_shot; }
            cui_text(sh->ui, shot_name(sh, d, d->selected_shot, nm, sizeof nm), .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
            portrait_preview(sh, d, s);
            g_field_focus = 0;
            muted(sh, bb_t(sh, "ds.position"));
            {   char grp[160]; snprintf(grp, sizeof grp, "%s %s", bb_t(sh, "ds.shot_camera"), bb_t(sh, "ds.position"));
                numbers3(sh, "ds-spos", grp, g_dv.spos, -50, 50); }
            muted(sh, bb_t(sh, "ds.target"));
            numbers3(sh, "ds-stgt", bb_t(sh, "ds.target"), g_dv.stgt, -50, 50);
            ds_number(sh, "ds-sfov", &g_dv.sfov, 10, 120, bb_t(sh, "ds.fov"), bb_t(sh, "ds.fov"), 1, 0, "°");
            dirty = g_field_focus || differs3(g_dv.spos, s->pos) || differs3(g_dv.stgt, s->target) || fabs(g_dv.sfov - s->fov) > 1e-9;
            cui_row(sh->ui, .gap = 8, .wrap = true) {
                if (cui_button(sh->ui, bb_t(sh, "ds.apply_camera"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .disabled = !dirty)) bb_ds_set_shot(d->selected_shot, g_dv.spos, g_dv.stgt, g_dv.sfov);
                if (cui_button(sh->ui, bb_t(sh, "ds.revert"), .size = CUI_SIZE_SM, .disabled = !dirty)) g_dv.shot_for = -1;
                if (cui_button(sh->ui, bb_t(sh, "ds.view_through"), .size = CUI_SIZE_SM, .icon = CUI_ICON_CAMERA)) bb_ds_view(d->selected_shot);
            }
        }
    }
    bb_inspector_section_end(sh);
    /* object */
    if (bb_inspector_section_begin(sh, bb_t(sh, "ds.object"), "box", &g_dv.sec_obj)) {
        if (d->selected < 0 || d->selected >= d->nobj) muted(sh, bb_t(sh, "ds.object_none"));
        else {
            const bb_ds_obj *o = &d->obj[d->selected];
            int dirty;
            if (g_dv.obj_for != d->selected) { memcpy(g_dv.opos, o->pos, sizeof g_dv.opos); g_dv.orot_z = o->rot[2]; g_dv.obj_for = d->selected; }
            cui_text(sh->ui, obj_name(sh, d, d->selected, nm, sizeof nm), .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
            g_field_focus = 0;
            muted(sh, bb_t(sh, "ds.position"));
            numbers3(sh, "ds-opos", bb_t(sh, "ds.position"), g_dv.opos, -50, 50);
            ds_number(sh, "ds-orot", &g_dv.orot_z, -360, 360, bb_t(sh, "ds.rotation_z"), bb_t(sh, "ds.rotation_z"), 5, 0, "°");
            dirty = g_field_focus || differs3(g_dv.opos, o->pos) || fabs(g_dv.orot_z - o->rot[2]) > 1e-9;
            cui_row(sh->ui, .gap = 8) {
                if (cui_button(sh->ui, bb_t(sh, "ds.apply_move"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .disabled = !dirty)) {
                    double r[3]; r[0] = o->rot[0]; r[1] = o->rot[1]; r[2] = g_dv.orot_z;
                    bb_ds_move(d->selected, g_dv.opos, r);
                }
                if (cui_button(sh->ui, bb_t(sh, "ds.revert"), .size = CUI_SIZE_SM, .disabled = !dirty)) g_dv.obj_for = -1;
            }
        }
    }
    bb_inspector_section_end(sh);
    /* lighting: session-only (DS-08), said so */
    if (bb_inspector_section_begin(sh, bb_t(sh, "ds.lighting"), "sun", &g_dv.sec_light)) {
        static const char *const names[3] = { "ds.light_key", "ds.light_fill", "ds.light_back" };
        const char *items[3]; int k, dirty;
        bb_notice n; memset(&n, 0, sizeof n);
        n.kind = BB_NOTICE_LIMITATION; n.compact = true; n.title = bb_t(sh, "ds.light_session_only"); n.body = bb_t(sh, "ds.light_note");
        ds_notice(sh, "ds-light-note", &n);
        for (k = 0; k < 3; k++) items[k] = bb_t(sh, names[k]);
        cui_segmented(sh->ui, "ds-light-sel", items, 3, &g_dv.light_sel, .size = CUI_SIZE_SM);
        if (g_dv.light_for != g_dv.light_sel + 1) {
            g_dv.lint = (float)d->light[g_dv.light_sel].intensity; g_dv.lcct = d->light[g_dv.light_sel].cct; g_dv.len = d->light[g_dv.light_sel].enabled != 0;
            g_dv.light_for = g_dv.light_sel + 1;
        }
        g_field_focus = 0;
        cui_slider(sh->ui, bb_t(sh, "ds.intensity"), &g_dv.lint, 0, 3, .step = 0.05f, .show_value = true, .format = "%.2f");
        {   char v[24]; snprintf(v, sizeof v, "%.2f", g_dv.lint); bb_a11y(sh, 0, CUI_A11Y_SLIDER, bb_t(sh, "ds.intensity"), v, CUI_A11Y_FOCUSABLE); }
        ds_number(sh, "ds-lcct", &g_dv.lcct, 1800, 12000, bb_t(sh, "ds.color_temp"), bb_t(sh, "ds.color_temp"), 100, 0, "K");
        cui_switch(sh->ui, bb_t(sh, "ds.light_on"), &g_dv.len, .disabled = false);
        dirty = g_field_focus || fabs(g_dv.lint - d->light[g_dv.light_sel].intensity) > 1e-6 || fabs(g_dv.lcct - d->light[g_dv.light_sel].cct) > 1e-6 || (g_dv.len ? 1 : 0) != (d->light[g_dv.light_sel].enabled != 0);
        if (cui_button(sh->ui, bb_t(sh, "ds.apply_light"), .size = CUI_SIZE_SM, .disabled = !dirty))
            bb_ds_set_light(g_dv.light_sel, d->light[g_dv.light_sel].pos, g_dv.lint, g_dv.lcct, g_dv.len);
    }
    bb_inspector_section_end(sh);
    if (d->lights_edited) cui_alert(sh->ui, bb_t(sh, "ds.light_unsaved"), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_TRIANGLE_ALERT);
    /* revisions + persistence (no hashes or ids: those are Details) */
    if (bb_inspector_section_begin(sh, bb_t(sh, "ds.revisions"), "history", &g_dv.sec_rev)) {
        if (d->doc_rev > 0) cui_text(sh->ui, fmt(b, sizeof b, bb_t(sh, "ds.saved_rev_fmt"), d->doc_rev), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
        else cui_text(sh->ui, bb_t(sh, "ds.never_saved"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
        if (d->save_status == BBF_OK && d->saved_rev > 0 && !d->dirty) {
            cui_badge(sh->ui, fmt(b, sizeof b, bb_t(sh, "ds.saved_as_fmt"), d->saved_rev), .tone = CUI_TONE_SUCCESS, .dot = true);
            if (d->pins_status != BBF_OK) muted(sh, bb_t(sh, "ds.pins_failed"));
        }
        muted(sh, bb_t(sh, "ds.agent_gated"));
    }
    bb_inspector_section_end(sh);
}

/* QA02-F3: what the Content Domain policy did or refused, in words (the canonical storage policy decides; nothing here
 * bypasses or predicts it beyond telling the user what the content item's stage means for saving) */
static void save_outcome(bb_shell *sh, const bb_ds *d) {
    bb_notice n; memset(&n, 0, sizeof n);
    if (d->save_status == BBF_E_CONFLICT) {
        cui_alert(sh->ui, bb_t(sh, "ds.conflict.title"), .description = bb_t(sh, "ds.conflict.desc"), .tone = CUI_TONE_DANGER, .icon = CUI_ICON_CIRCLE_ALERT);
        bb_a11y(sh, 0, CUI_A11Y_TEXT, bb_t(sh, "ds.conflict.title"), "CONFLICT", 0);
    } else if (d->save_status == BBF_E_STATE && d->save_reason[0]) {
        char k[80]; snprintf(k, sizeof k, "ds.save_refused.%s", d->save_reason);
        cui_alert(sh->ui, bb_t(sh, "ds.save_refused.title"), .description = bb_t(sh, k), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_LOCK);
        bb_a11y(sh, 0, CUI_A11Y_TEXT, bb_t(sh, "ds.save_refused.title"), bb_t(sh, k), 0);
    } else if (d->save_status != BBF_OK && d->save_status != 0) {
        cui_alert(sh->ui, bb_t(sh, "ds.save_failed"), .description = bb_status_sentence_s(sh, d->save_status), .tone = CUI_TONE_DANGER);
    } else if (d->save_status == BBF_OK && d->save_demoted) {
        n.kind = BB_NOTICE_LIMITATION; n.title = bb_t(sh, "ds.saved_demoted.title"); n.body = bb_t(sh, "ds.saved_demoted.desc");
        ds_notice(sh, "ds-demoted", &n);
    } else if (!strcmp(d->content_stage, "scheduled") || !strcmp(d->content_stage, "published")) {
        n.kind = BB_NOTICE_LIMITATION;
        n.title = bb_t(sh, !strcmp(d->content_stage, "scheduled") ? "ds.stage_scheduled.title" : "ds.stage_published.title");
        n.body = bb_t(sh, "ds.stage_protected.desc");
        ds_notice(sh, "ds-protected", &n);
    } else if (!strcmp(d->content_stage, "approved")) {
        n.kind = BB_NOTICE_LIMITATION; n.compact = true; n.title = bb_t(sh, "ds.stage_approved.title");
        ds_notice(sh, "ds-approved", &n);
    }
}

/* the height save_outcome() adds above the editor row, so the row (and the shot strip) still fits the window */
static float outcome_height(const bb_ds *d) {
    if (d->save_status == BBF_E_CONFLICT || (d->save_status == BBF_E_STATE && d->save_reason[0]) || (d->save_status != BBF_OK && d->save_status != 0)) return 72.0f;
    if (d->save_status == BBF_OK && d->save_demoted) return 96.0f;
    if (!strcmp(d->content_stage, "scheduled") || !strcmp(d->content_stage, "published")) return 96.0f;
    if (!strcmp(d->content_stage, "approved")) return 30.0f;
    return 0.0f;
}

/* DM3: everything technical, collapsed (Copy per row) */
static void details(bb_shell *sh, const bb_ds *d) {
    char b[200]; int i;
    if (!bb_details_begin(sh, "ds-details", &g_dv.details_open)) return;
    bb_details_row(sh, bb_t(sh, "ds.d.build"), bb_t(sh, "ds.engineering"));
    bb_details_row(sh, bb_t(sh, "ds.d.engine"), fmt(b, sizeof b, "bb.director %s · director_view@1 (%s)", d->engine_version, bb_t(sh, "ds.candidate")));
    bb_details_row(sh, bb_t(sh, "ds.d.renderer"), d->busy && d->busy_what ? bb_t(sh, d->busy_what) : bb_t(sh, d->backend_used == 2 ? "ds.gpu_idle" : "ds.cpu_idle"));
    bb_details_row(sh, bb_t(sh, "ds.d.gpu"), bb_t(sh, !d->engine_reports_backend ? "ds.gpu_disabled" : !d->gpu_runtime_installed ? "ds.gpu_not_installed" : d->backend_used == 2 ? "ds.gpu_used" : d->want_gpu ? "ds.gpu_fallback" : "ds.gpu_off"));
    if (d->gpu_reason[0]) bb_details_row(sh, bb_t(sh, "ds.d.gpu_reason"), d->gpu_reason);
    if (d->vp_w > 0) bb_details_row(sh, bb_t(sh, "ds.d.frame"), fmt(b, sizeof b, "%d × %d BGRA8 · %u/%u", d->vp_w, d->vp_h, d->frames_released, d->frames_received));
    bb_details_row(sh, bb_t(sh, "ds.d.units"), bb_t(sh, "ds.units"));
    bb_details_row(sh, bb_t(sh, "ds.d.scene_id"), d->scene_id);
    if (d->doc_rev > 0) bb_details_row(sh, bb_t(sh, "ds.d.revision"), fmt(b, sizeof b, "%lld · scene %lld · sha256 %.16s…", d->doc_rev, d->scene_rev, d->doc_sha));
    if (d->content_stage[0]) bb_details_row(sh, bb_t(sh, "ds.d.content_stage"), d->content_stage);
    if (d->selected >= 0 && d->selected < d->nobj) bb_details_row(sh, bb_t(sh, "ds.d.object"), fmt(b, sizeof b, "%s · %s", d->obj[d->selected].id, d->obj[d->selected].asset));
    for (i = 0; i < d->npack; i++)
        bb_details_row(sh, bb_t(sh, pack_state_key(d->pack[i].state)), fmt(b, sizeof b, "%s %s", d->pack[i].id, d->pack[i].version));
    if (d->last_status != BBF_OK && d->last_status != 0) bb_details_status(sh, d->last_status);
    bb_details_end(sh);
}

/* ------------------------------------------------------------------ header actions */
static void scene_header(bb_shell *sh, const bb_ds *d) {
    char b[260];
    const char *crumbs[2];
    int ready = d->state == BB_DS_READY;   /* requests queue behind a running job (thumbnails never block Save / Undo) */
    crumbs[0] = bb_t(sh, "nav.director"); crumbs[1] = scene_title(sh, d);
    cui_row(sh->ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .wrap = true) {
        if (bb_breadcrumb(sh, "ds-crumbs", crumbs, 2) == 0 && !d->dirty) close_scene(sh);   /* back to the scenes (never over unsaved edits) */
        if (d->dirty) cui_badge(sh->ui, bb_t(sh, "ds.unsaved"), .tone = CUI_TONE_WARNING, .dot = true);
        else if (d->doc_rev > 0) cui_badge(sh->ui, fmt(b, sizeof b, bb_t(sh, "ds.saved_rev_fmt"), d->doc_rev), .tone = CUI_TONE_SUCCESS, .dot = true);   /* number placed by the locale's format (FA order) */
        else cui_badge(sh->ui, bb_t(sh, "ds.never_saved"), .tone = CUI_TONE_NEUTRAL);
        if (d->lights_edited) cui_badge(sh->ui, bb_t(sh, "ds.light_session_only"), .tone = CUI_TONE_WARNING);
        if (d->pin_cleanup_pending > 0) cui_badge(sh->ui, bb_t(sh, "ds.pin_cleanup_pending"), .tone = CUI_TONE_WARNING);
        cui_spacer(sh->ui);
        /* DM5: scene undo / redo of the working copy (the arrows mirror in RTL with the reading direction) */
        if (cui_icon_button(sh->ui, bb_rtl(sh) ? CUI_ICON_REDO_2 : CUI_ICON_UNDO_2, .tooltip = bb_t(sh, "ds.undo"), .disabled = !ready || d->undo_n == 0)) bb_ds_undo();
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ds.undo"), "", 0);
        if (cui_icon_button(sh->ui, bb_rtl(sh) ? CUI_ICON_UNDO_2 : CUI_ICON_REDO_2, .tooltip = bb_t(sh, "ds.redo"), .disabled = !ready || d->redo_n == 0)) bb_ds_redo();
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ds.redo"), "", 0);
        if (d->pin_cleanup_pending > 0 && cui_button(sh->ui, bb_t(sh, "ds.pin_cleanup_retry"), .size = CUI_SIZE_SM)) bb_ds_retry_pin_cleanup();
        if (cui_button(sh->ui, bb_t(sh, "ds.reopen"), .icon = CUI_ICON_REFRESH_CW, .disabled = d->doc_rev <= 0)) bb_ds_reopen();
        if (cui_button(sh->ui, bb_t(sh, "ds.close_scene"), .icon = CUI_ICON_X)) close_scene(sh);
        if (cui_button(sh->ui, bb_t(sh, "ds.save"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_SAVE, .disabled = d->state != BB_DS_READY, .shortcut = "Ctrl S")) bb_ds_save();
    }
    if (d->state == BB_DS_READY && cui_shortcut(sh->ui, CUI_MOD_PRIMARY, CUI_KEY_S)) bb_ds_save();
    if (ready && cui_shortcut(sh->ui, CUI_MOD_PRIMARY, CUI_KEY_Z)) bb_ds_undo();
    if (ready && cui_shortcut(sh->ui, CUI_MOD_PRIMARY | CUI_MOD_SHIFT, CUI_KEY_Z)) bb_ds_redo();
}

/* ------------------------------------------------------------------ page */
void bb_view_director(bb_shell *sh) {
    const bb_ds *d;
    float vh, side, insp, ctx_h = 0.0f;
    int bp, nav = BB_NAV_NONE;
    char cnt[37], scn[37], org[37], key[80];
    bb_ds_poll(sh->ui, sh->st->svc.host, sh->st->svc.jobs);
    d = bb_ds_get();
    if (d->busy || d->install_running) sh->pending_wake = sh->pending_wake > 0 && sh->pending_wake < 0.05f ? sh->pending_wake : 0.05f;
    /* BB-PRODUCT-I01: the exact content item (and scene) the route names, and the item Director was opened for */
    snprintf(cnt, sizeof cnt, "%s", route_content(sh));
    snprintf(scn, sizeof scn, "%s", route_scene(sh));
    snprintf(org, sizeof org, "%s", route_origin(sh));
    if (org[0]) {
        nav = bb_nav_context_bar(sh, org);
        ctx_h = 52.0f;
        if (nav != BB_NAV_LIVE && d->state != BB_DS_READY && d->state != BB_DS_OPENING) return;   /* nothing is created or opened for it */
        if ((d->state == BB_DS_READY || d->state == BB_DS_OPENING) && d->content_id[0] && strcmp(d->content_id, org)) {
            /* a scene of ANOTHER content item is still open from an earlier visit: never shown as this item's scene */
            if (!d->dirty && d->state == BB_DS_READY) { bb_ds_close(); d = bb_ds_get(); }
            else {
                cui_alert(sh->ui, bb_t(sh, "ds.ctx.other_open"), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_CIRCLE_ALERT);
                return;
            }
        }
    }
    snprintf(key, sizeof key, "%s/%s", cnt, scn);
    if (d->state == BB_DS_NO_SCENE && scn[0] && strcmp(g_open_for, key) && d->scenes_status == BBF_OK) {
        /* a route that arrived from outside (restart, Back, a link): open exactly its scene, once */
        snprintf(g_open_for, sizeof g_open_for, "%s", key);
        g_open_rc = bb_ds_open_scene_of(scn, org[0] ? org : cnt);
    } else if (!scn[0]) g_open_rc = 0;
    if (d->state == BB_DS_READY && d->doc_rev > 0 && d->scene_id[0] && (!org[0] || !strcmp(d->content_id, org)))
        route_to(sh, d->content_id, d->scene_id);   /* the open, stored scene is the route (restart reopens it exactly) */
    switch (d->state) {
    case BB_DS_NO_HOST: state_page(sh, CUI_ICON_CPU, bb_t(sh, "ds.nohost.title"), bb_t(sh, "ds.nohost.desc"), NULL, NULL); return;
    case BB_DS_NOT_INSTALLED: {
        int hit = 0;
        state_page(sh, CUI_ICON_PACKAGE, bb_t(sh, "ds.noengine.title"),
                   bb_t(sh, d->install_running ? "ds.busy.install" : d->install_status && d->install_status != BBF_OK ? "ds.install_failed" : "ds.noengine.desc"),
                   d->install_running ? NULL : bb_t(sh, "ds.install_kit"), &hit);
        if (hit) bb_ds_install_engineering();
        return;
    }
    case BB_DS_ENGINE_UNAVAILABLE: state_page(sh, CUI_ICON_CIRCLE_ALERT, bb_t(sh, "ds.unavail.title"), bb_t(sh, bb_ds_status_key(d->last_status)), NULL, NULL); return;
    case BB_DS_NO_WORKSPACE: state_page(sh, CUI_ICON_FOLDER_OPEN, bb_t(sh, "ds.nows.title"), bb_t(sh, "ds.nows.desc"), NULL, NULL); return;
    case BB_DS_NO_SCENE: scene_list(sh, d); return;
    case BB_DS_OPEN_FAILED: open_refused(sh, d); return;
    default: break;
    }
    if (strcmp(g_dv.scene_for, d->scene_id) || g_dv.rev_for != d->doc_rev) {   /* another scene or revision: no stale drafts */
        snprintf(g_dv.scene_for, sizeof g_dv.scene_for, "%s", d->scene_id); g_dv.rev_for = d->doc_rev;
        g_dv.obj_for = g_dv.shot_for = -1; g_dv.light_for = 0;
    }
    /* OPENING / READY: the focused editor. DM6: the shell's shared focused-editor rail applies below 1600 px (BB-UX02
     * S-07); the page asks for nothing itself */
    bp = bb_layout_breakpoint((float)sh->width);
    scene_header(sh, d);
    save_outcome(sh, d);
    side = bp == BB_BP_WIDE ? 250.0f : 264.0f;   /* QA03-F6: object names fit at 1280 (the shared pane frees the width) */
    insp = bp == BB_BP_WIDE ? 330.0f : 296.0f;
    /* page chrome above the editor row (top bar, tabs, scene header) is ~176 pt; under the viewport: the status line and
     * the shot strip (~200 pt). The row fits the window; the side columns scroll on their own. */
    vh = (float)sh->height - 176.0f - 200.0f - 24.0f - outcome_height(d) - ctx_h;
    if (vh < 260) vh = 260;
    cui_row(sh->ui, .gap = 14, .width = CUI_FILL, .align = CUI_ALIGN_START) {
        cui_column(sh->ui, .gap = 0, .width = CUI_PX(side)) {
            cui_scroll(sh->ui, .id = "ds-left", .width = CUI_FILL, .height = CUI_PX(vh + 184.0f), .gap = 12, .fade_edges = true) {
                bb_panel_begin_id(sh, "ds-tree", NULL, NULL);
                scene_tree(sh, d);
                bb_panel_end(sh);
                asset_library(sh);
            }
        }
        cui_column(sh->ui, .gap = 10, .width = CUI_FILL) {
            toolbar(sh, d);
            if (d->state == BB_DS_OPENING && !d->vp_tex) {
                cui_box(sh->ui, .width = CUI_FILL, .height = CUI_PX(vh), .radius = 10, .bg = bb_c(sh, BB_ROLE_ELEVATED), .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER) {
                    bb_thinking(sh, bb_t(sh, "ds.busy.open"));
                }
            } else viewport(sh, d, vh);
            status_line(sh, d);
            shot_strip(sh, d);
        }
        /* the shared inspector pane (S-07): its own scrolling column >= 1366 px, an edge strip with a side sheet below */
        cui_column(sh->ui, .gap = 0, .height = CUI_PX(vh + 184.0f)) {
            if (bb_inspector_pane_begin(sh, "ds-inspector", bb_t(sh, "kit.inspector"), insp)) {
                inspector(sh, d);
                details(sh, d);
            }
            bb_inspector_pane_end(sh);
        }
    }
}
