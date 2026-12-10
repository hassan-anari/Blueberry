/* DIR-03 Director Studio — scene editor (PH05-DS-I01; compiled only with -DBB_ENG_DIRECTOR_STUDIO=ON).
 *
 * The page of the approved design (docs/design/layouts/DIR-03-Director-Scene-Editor.png) on the real services: the
 * viewport shows frames the canonical packaged engine rendered through the native host (bb_director.c), every action is
 * a director_view@1 call on a host job, and every saved state is the storage document entity. Nothing here is a
 * mockup: a value the services did not answer is not drawn. States: no host, engine not installed (engineering kit
 * install), engine refused, no workspace, scene list (empty / populated), opening, open refused (pinned pack missing =
 * NOT_FOUND and identity mismatch = VERIFY are separate messages with separate actions), ready, and save refusals
 * (stale base, storage errors). Lighting edits are session-only and labelled so (DS-08). Agent proposals are gated (DS-07). */
#include "bb_shell_priv.h"
#include "bb_director.h"
#include "bb_content.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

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
} ds_view;
static ds_view g_dv = { .obj_for = -1, .shot_for = -1 };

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
            if (cui_button(sh->ui, bb_t(sh, "ds.back_to_scenes"), .icon = CUI_ICON_ARROW_LEFT)) bb_ds_close();
        }
    }
}

static void scene_list(bb_shell *sh, const bb_ds *d) {
    char b[240]; int i;
    bb_panel_begin_id(sh, "ds-scenes", bb_t(sh, "ds.scenes"), NULL);
    if (d->scenes_status != BBF_OK && d->scenes_status != 0) muted(sh, bb_t(sh, bb_ds_status_key(d->scenes_status)));
    if (!d->nscenes) {
        int hit = 0;
        state_page(sh, CUI_ICON_LAYERS, bb_t(sh, "ds.empty.title"), bb_t(sh, "ds.empty.desc"), bb_t(sh, "ds.new_scene"), &hit);
        if (hit) bb_ds_new_scene(bb_t(sh, "ds.new_scene_title"));
    } else {
        for (i = 0; i < d->nscenes; i++) {
            const bb_ds_scene_row *r = &d->scenes[i];
            cui_id_scope(sh->ui, r->id) {
                if (cui_list_item(sh->ui, r->title[0] ? r->title : r->id, .icon = CUI_ICON_LAYERS,
                                  .subtitle = fmt(b, sizeof b, "%s %lld · %s %lld", bb_t(sh, "ds.doc_rev"), r->rev, bb_t(sh, "ds.scene_rev"), r->scene_rev),
                                  .trailing = bb_t(sh, "ds.open")))
                    bb_ds_open_scene(r->id);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, r->title[0] ? r->title : r->id, r->id, 0);
            }
        }
        cui_row(sh->ui, .gap = 8) {
            if (cui_button(sh->ui, bb_t(sh, "ds.new_scene"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_PLUS)) bb_ds_new_scene(bb_t(sh, "ds.new_scene_title"));
        }
    }
    bb_panel_end(sh);
}

/* ------------------------------------------------------------------ viewport */
/* cui_color is 8-bit RGBA (CUI_RGB): the viewport well is a fixed neutral dark (a 3D viewport, both themes) and the frame
 * is drawn untinted (opaque white). Text about the frame (selection, shot) is NOT painted into the canvas: it is a
 * real text node in the status row, so it is shaped, mirrored and bidi-ordered like every other string (FA/RTL). */
typedef struct vp_paint { uint64_t tex; int w, h; cui_color bg; } vp_paint;
static void vp_paint_fn(cui_ctx *ui, cui_rect r, void *user) {
    vp_paint *p = (vp_paint *)user;
    cui_draw_rect(ui, r, CUI_CORNERS(10), p->bg);
    if (p->tex && p->w > 0 && p->h > 0) {
        float s = fminf(r.w / p->w, r.h / p->h), w = p->w * s, h = p->h * s;
        cui_rect ir = { r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, w, h };
        cui_draw_image(ui, (cui_texture)p->tex, ir, (cui_rect){ 0, 0, 1, 1 }, CUI_CORNERS(8), CUI_RGB(0xffffff));
    }
}
static void viewport(bb_shell *sh, const bb_ds *d, float h) {
    cui_ctx *ui = sh->ui;
    vp_paint p; cui_canvas_result cr;
    memset(&p, 0, sizeof p);
    p.tex = d->vp_tex; p.w = d->vp_w; p.h = d->vp_h;
    p.bg = CUI_RGB(0x1b1d22);
    cr = cui_canvas_ex(ui, "ds-viewport", CUI_FILL, CUI_PX(h), vp_paint_fn, &p, sizeof p, &(cui_canvas_opts){ .focusable = true });
    bb_a11y(sh, 0, CUI_A11Y_IMAGE, bb_t(sh, "ds.viewport"), d->vp_w > 0 ? "frame" : "", 0);
    /* B1 (PH05-DS-I02): the render size is the drawable canvas in DEVICE pixels. sh->scale is the headless shell's pixel
     * ratio and 0 in the Win32 window, where the window's own DPI scale applies; with 0 the window never asked for a
     * frame of its own size (the empty / stale real-window viewport). */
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

static void toolbar(bb_shell *sh, const bb_ds *d) {
    const char *items[1 + BB_DS_MAX_SHOT]; char names[BB_DS_MAX_SHOT][100]; int i, n = 1, seg;
    items[0] = bb_t(sh, "ds.perspective");
    for (i = 0; i < d->nshot && n < 1 + BB_DS_MAX_SHOT && i < 4; i++) { snprintf(names[i], sizeof names[i], "%s %s", bb_t(sh, "ds.camera"), d->shot[i].id); items[n++] = names[i]; }
    seg = d->view_shot < 0 ? 0 : d->view_shot + 1;
    cui_row(sh->ui, .gap = 6, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
        if (cui_icon_button(sh->ui, CUI_ICON_ROTATE_CCW, .tooltip = bb_t(sh, "ds.orbit_left"), .disabled = d->view_shot >= 0)) bb_ds_orbit(-20, 0, 0);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ds.orbit_left"), "", 0);
        if (cui_icon_button(sh->ui, CUI_ICON_REFRESH_CW, .tooltip = bb_t(sh, "ds.orbit_right"), .disabled = d->view_shot >= 0)) bb_ds_orbit(20, 0, 0);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ds.orbit_right"), "", 0);
        if (cui_icon_button(sh->ui, CUI_ICON_ZOOM_IN, .tooltip = bb_t(sh, "ds.zoom_in"), .disabled = d->view_shot >= 0)) bb_ds_orbit(0, 0, 0.8f);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ds.zoom_in"), "", 0);
        if (cui_icon_button(sh->ui, CUI_ICON_ZOOM_OUT, .tooltip = bb_t(sh, "ds.zoom_out"), .disabled = d->view_shot >= 0)) bb_ds_orbit(0, 0, 1.25f);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ds.zoom_out"), "", 0);
        if (d->gpu_runtime_installed && d->engine_reports_backend) {   /* optional GPU runtime installed: the user's choice */
            bool gpu = d->want_gpu != 0;
            if (cui_switch(sh->ui, bb_t(sh, "ds.use_gpu"), &gpu)) bb_ds_set_gpu(gpu ? 1 : 0);
        }
        cui_spacer(sh->ui);
        if (cui_segmented(sh->ui, "ds-view", items, n, &seg, .size = CUI_SIZE_SM)) bb_ds_view(seg - 1);
    }
}

static void status_chips(bb_shell *sh, const bb_ds *d) {
    char b[160];
    cui_row(sh->ui, .gap = 8, .wrap = true, .width = CUI_FILL) {
        if (d->selected >= 0 && d->selected < d->nobj && d->view_shot < 0) cui_badge(sh->ui, fmt(b, sizeof b, "%s: %s", bb_t(sh, "ds.selected"), d->obj[d->selected].id), .tone = CUI_TONE_INFO);
        else if (d->view_shot >= 0 && d->view_shot < d->nshot) cui_badge(sh->ui, fmt(b, sizeof b, "%s %s", bb_t(sh, "ds.shot"), d->shot[d->view_shot].id), .tone = CUI_TONE_INFO);
        /* PH05-DS-I02 (C2): the renderer the LAST frame really used (engine frame_info), never the requested one */
        cui_badge(sh->ui, d->busy && d->busy_what ? bb_t(sh, d->busy_what) : bb_t(sh, d->backend_used == 2 ? "ds.gpu_idle" : "ds.cpu_idle"), .tone = d->busy ? CUI_TONE_INFO : CUI_TONE_NEUTRAL, .dot = true);
        if (!d->gpu_runtime_installed || !d->engine_reports_backend) cui_badge(sh->ui, bb_t(sh, d->engine_reports_backend ? "ds.gpu_not_installed" : "ds.gpu_disabled"), .tone = CUI_TONE_NEUTRAL);
        else if (d->want_gpu && d->backend_used == 1) cui_badge(sh->ui, bb_t(sh, d->gpu_status == BBF_E_TIMEOUT ? "ds.gpu_stalled" : "ds.gpu_fallback"), .tone = CUI_TONE_WARNING);
        else if (d->backend_used == 2) cui_badge(sh->ui, bb_t(sh, "ds.gpu_used"), .tone = CUI_TONE_SUCCESS);
        cui_badge(sh->ui, fmt(b, sizeof b, "bb.director %s · director_view@1", d->engine_version), .tone = CUI_TONE_VIOLET);
        if (d->pin_cleanup_pending > 0) cui_badge(sh->ui, bb_t(sh, "ds.pin_cleanup_pending"), .tone = CUI_TONE_WARNING);
        if (d->vp_w > 0) cui_badge(sh->ui, fmt(b, sizeof b, "%d × %d BGRA8 · %u/%u", d->vp_w, d->vp_h, d->frames_released, d->frames_received), .tone = CUI_TONE_NEUTRAL);
        cui_badge(sh->ui, bb_t(sh, "ds.units"), .tone = CUI_TONE_NEUTRAL);
        if (d->last_status != BBF_OK && d->last_status != 0) cui_badge(sh->ui, bb_t(sh, bb_ds_status_key(d->last_status)), .tone = CUI_TONE_WARNING);
    }
}

static void scene_tree(bb_shell *sh, const bb_ds *d) {
    int i; char b[200];
    section_title(sh, bb_t(sh, "ds.scene"));
    for (i = 0; i < d->nobj; i++) {
        cui_id_scope(sh->ui, d->obj[i].id) {
            if (cui_list_item(sh->ui, d->obj[i].id, .icon = CUI_ICON_BOX, .subtitle = d->obj[i].asset, .selected = d->selected == i)) bb_ds_select(i);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, d->obj[i].id, d->selected == i ? "selected" : "", 0);
        }
    }
    cui_gap(sh->ui, 4);
    section_title(sh, bb_t(sh, "ds.shots"));
    for (i = 0; i < d->nshot; i++) {
        cui_id_scope(sh->ui, d->shot[i].id) {
            if (cui_list_item(sh->ui, fmt(b, sizeof b, "%s %s", bb_t(sh, "ds.camera"), d->shot[i].id), .icon = CUI_ICON_CAMERA,
                              .subtitle = fmt(b + 100, 100, bb_t(sh, "ds.fov_fmt"), d->shot[i].fov), .selected = d->selected_shot == i))
                bb_ds_preview(i);
        }
    }
}

/* a number field with an accessible name ("<group> <axis>") and its committed value exposed to UIA / the a11y tree; the
 * visible label is the short one. The field is the previous component when bb_a11y annotates it (cui_number sets it). */
static void ds_number(bb_shell *sh, const char *id, double *v, double lo, double hi, const char *label, const char *a11y_name,
                      double step, int decimals, const char *suffix) {
    char val[48];
    cui_number(sh->ui, id, v, lo, hi, .label = label, .step = step, .decimals = decimals, .suffix = suffix, .width = CUI_FILL);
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
            cui_text(sh->ui, ax[k], .font = sh->f_medium, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_PX(14), .nowrap = true);
            cui_number(sh->ui, nid, &v[k], lo, hi, .step = 0.05, .decimals = 2, .suffix = "m", .width = CUI_FILL);
            {   char val[48]; snprintf(val, sizeof val, "%.2f", v[k]); bb_a11y(sh, 0, CUI_A11Y_EDIT, nm, val, CUI_A11Y_FOCUSABLE); }
        }
    }
}

static void inspector(bb_shell *sh, const bb_ds *d) {
    char b[240];
    /* object */
    bb_panel_begin_id(sh, "ds-object", bb_t(sh, "ds.object"), NULL);
    if (d->selected < 0 || d->selected >= d->nobj) muted(sh, bb_t(sh, "ds.object_none"));
    else {
        const bb_ds_obj *o = &d->obj[d->selected];
        if (g_dv.obj_for != d->selected) { memcpy(g_dv.opos, o->pos, sizeof g_dv.opos); g_dv.orot_z = o->rot[2]; g_dv.obj_for = d->selected; }
        cui_text(sh->ui, fmt(b, sizeof b, "%s · %s", o->id, o->asset), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
        muted(sh, bb_t(sh, "ds.position"));
        numbers3(sh, "ds-opos", bb_t(sh, "ds.position"), g_dv.opos, -50, 50);
        ds_number(sh, "ds-orot", &g_dv.orot_z, -360, 360, bb_t(sh, "ds.rotation_z"), bb_t(sh, "ds.rotation_z"), 5, 0, "°");
        cui_row(sh->ui, .gap = 8) {
            if (cui_button(sh->ui, bb_t(sh, "ds.apply_move"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM)) {
                double r[3]; r[0] = o->rot[0]; r[1] = o->rot[1]; r[2] = g_dv.orot_z;
                bb_ds_move(d->selected, g_dv.opos, r);
            }
            if (cui_button(sh->ui, bb_t(sh, "ds.revert"), .size = CUI_SIZE_SM)) g_dv.obj_for = -1;
        }
    }
    bb_panel_end(sh);
    /* shot camera + preview */
    bb_panel_begin_id(sh, "ds-shotcam", bb_t(sh, "ds.shot_camera"), NULL);
    if (d->selected_shot < 0 || d->selected_shot >= d->nshot) muted(sh, bb_t(sh, "ds.shot_none"));
    else {
        const bb_ds_shot *s = &d->shot[d->selected_shot];
        if (g_dv.shot_for != d->selected_shot) { memcpy(g_dv.spos, s->pos, sizeof g_dv.spos); memcpy(g_dv.stgt, s->target, sizeof g_dv.stgt); g_dv.sfov = s->fov; g_dv.shot_for = d->selected_shot; }
        if (d->pv_tex && !strcmp(d->pv_shot, s->id)) cui_image(sh->ui, (cui_texture)d->pv_tex, .width = CUI_FILL, .height = CUI_PX(150), .radius = 8);
        else cui_box(sh->ui, .width = CUI_FILL, .height = CUI_PX(150), .radius = 8, .bg = bb_c(sh, BB_ROLE_ELEVATED)) {}
        bb_a11y(sh, 0, CUI_A11Y_IMAGE, bb_t(sh, "ds.shot_preview"), d->pv_shot, 0);
        muted(sh, bb_t(sh, "ds.position"));
        {   char grp[160]; snprintf(grp, sizeof grp, "%s %s", bb_t(sh, "ds.shot_camera"), bb_t(sh, "ds.position"));
            numbers3(sh, "ds-spos", grp, g_dv.spos, -50, 50); }
        muted(sh, bb_t(sh, "ds.target"));
        numbers3(sh, "ds-stgt", bb_t(sh, "ds.target"), g_dv.stgt, -50, 50);
        ds_number(sh, "ds-sfov", &g_dv.sfov, 10, 120, bb_t(sh, "ds.fov"), bb_t(sh, "ds.fov"), 1, 0, "°");
        cui_row(sh->ui, .gap = 8, .wrap = true) {
            if (cui_button(sh->ui, bb_t(sh, "ds.apply_camera"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM)) bb_ds_set_shot(d->selected_shot, g_dv.spos, g_dv.stgt, g_dv.sfov);
            if (cui_button(sh->ui, bb_t(sh, "ds.preview_shot"), .size = CUI_SIZE_SM, .icon = CUI_ICON_PLAY)) bb_ds_preview(d->selected_shot);
            if (cui_button(sh->ui, bb_t(sh, "ds.view_through"), .size = CUI_SIZE_SM, .icon = CUI_ICON_CAMERA)) bb_ds_view(d->selected_shot);
        }
    }
    bb_panel_end(sh);
    /* lighting: session-only (DS-08) */
    bb_panel_begin_id(sh, "ds-light", bb_t(sh, "ds.lighting"), NULL);
    cui_badge(sh->ui, bb_t(sh, "ds.light_session_only"), .tone = CUI_TONE_WARNING);
    muted(sh, bb_t(sh, "ds.light_note"));
    {   static const char *const names[3] = { "ds.light_key", "ds.light_fill", "ds.light_back" };
        const char *items[3]; int k;
        for (k = 0; k < 3; k++) items[k] = bb_t(sh, names[k]);
        cui_segmented(sh->ui, "ds-light-sel", items, 3, &g_dv.light_sel, .size = CUI_SIZE_SM);
        if (g_dv.light_for != g_dv.light_sel + 1) {
            g_dv.lint = (float)d->light[g_dv.light_sel].intensity; g_dv.lcct = d->light[g_dv.light_sel].cct; g_dv.len = d->light[g_dv.light_sel].enabled != 0;
            g_dv.light_for = g_dv.light_sel + 1;
        }
        cui_slider(sh->ui, bb_t(sh, "ds.intensity"), &g_dv.lint, 0, 3, .step = 0.05f, .show_value = true, .format = "%.2f");
        {   char v[24]; snprintf(v, sizeof v, "%.2f", g_dv.lint); bb_a11y(sh, 0, CUI_A11Y_SLIDER, bb_t(sh, "ds.intensity"), v, CUI_A11Y_FOCUSABLE); }   /* the slider track is the focusable element: give it the label's name (UIA) */
        ds_number(sh, "ds-lcct", &g_dv.lcct, 1800, 12000, bb_t(sh, "ds.color_temp"), bb_t(sh, "ds.color_temp"), 100, 0, "K");
        cui_switch(sh->ui, bb_t(sh, "ds.light_on"), &g_dv.len, .disabled = false);
        if (cui_button(sh->ui, bb_t(sh, "ds.apply_light"), .size = CUI_SIZE_SM))
            bb_ds_set_light(g_dv.light_sel, d->light[g_dv.light_sel].pos, g_dv.lint, g_dv.lcct, g_dv.len);
        if (d->lights_edited) cui_alert(sh->ui, bb_t(sh, "ds.light_unsaved"), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_TRIANGLE_ALERT);
    }
    bb_panel_end(sh);
    /* revisions + persistence */
    bb_panel_begin_id(sh, "ds-revisions", bb_t(sh, "ds.revisions"), NULL);
    if (d->doc_rev > 0) cui_text(sh->ui, fmt(b, sizeof b, "%s %lld · %s %lld", bb_t(sh, "ds.doc_rev"), d->doc_rev, bb_t(sh, "ds.scene_rev"), d->scene_rev), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
    else cui_text(sh->ui, bb_t(sh, "ds.never_saved"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
    if (d->doc_rev > 0) muted(sh, fmt(b, sizeof b, "sha256 %.16s…", d->doc_sha));
    if (d->save_status == BBF_OK && d->saved_rev > 0 && !d->dirty) {
        cui_badge(sh->ui, fmt(b, sizeof b, bb_t(sh, "ds.saved_as_fmt"), d->saved_rev), .tone = CUI_TONE_SUCCESS, .dot = true);
        if (d->pins_status == BBF_OK) muted(sh, fmt(b, sizeof b, "%s (%d)", bb_t(sh, "ds.pins_ok"), d->pins_added));
        else muted(sh, bb_t(sh, "ds.pins_failed"));
    } else if (d->save_status == BBF_E_CONFLICT) {
        cui_alert(sh->ui, bb_t(sh, "ds.conflict.title"), .description = bb_t(sh, "ds.conflict.desc"), .tone = CUI_TONE_DANGER, .icon = CUI_ICON_CIRCLE_ALERT);
        bb_a11y(sh, 0, CUI_A11Y_TEXT, bb_t(sh, "ds.conflict.title"), "CONFLICT", 0);
    } else if (d->save_status != BBF_OK && d->save_status != 0) {
        cui_alert(sh->ui, bb_t(sh, "ds.save_failed"), .description = bb_t(sh, bb_ds_status_key(d->save_status)), .tone = CUI_TONE_DANGER);
    }
    muted(sh, bb_t(sh, "ds.agent_gated"));
    bb_panel_end(sh);
}

/* ------------------------------------------------------------------ header actions */
static void scene_header(bb_shell *sh, const bb_ds *d) {
    char b[260];
    cui_row(sh->ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .wrap = true) {
        cui_icon(sh->ui, CUI_ICON_LAYERS, 18, bb_c(sh, BB_ROLE_TEXT_SECONDARY));
        cui_text(sh->ui, sh->st->locale == BBF_LOCALE_FA && d->title_fa[0] ? d->title_fa : d->title[0] ? d->title : d->scene_id, .font = sh->f_semibold, .size = 16, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true);
        if (d->dirty) cui_badge(sh->ui, bb_t(sh, "ds.unsaved"), .tone = CUI_TONE_WARNING, .dot = true);
        else if (d->doc_rev > 0) cui_badge(sh->ui, fmt(b, sizeof b, bb_t(sh, "ds.saved_rev_fmt"), d->doc_rev), .tone = CUI_TONE_SUCCESS, .dot = true);   /* number placed by the locale's format (FA order) */
        else cui_badge(sh->ui, bb_t(sh, "ds.never_saved"), .tone = CUI_TONE_NEUTRAL);
        if (d->lights_edited) cui_badge(sh->ui, bb_t(sh, "ds.light_session_only"), .tone = CUI_TONE_WARNING);
        cui_spacer(sh->ui);
        if (cui_button(sh->ui, bb_t(sh, "ds.save"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_SAVE, .disabled = d->state != BB_DS_READY || d->busy, .shortcut = "Ctrl S")) bb_ds_save();
        if (cui_button(sh->ui, bb_t(sh, "ds.reopen"), .icon = CUI_ICON_REFRESH_CW, .disabled = d->doc_rev <= 0)) bb_ds_reopen();
        if (cui_button(sh->ui, bb_t(sh, "ds.close_scene"), .icon = CUI_ICON_X)) bb_ds_close();
        if (d->pin_cleanup_pending > 0 && cui_button(sh->ui, bb_t(sh, "ds.pin_cleanup_retry"), .size = CUI_SIZE_SM)) bb_ds_retry_pin_cleanup();
    }
    if (d->state == BB_DS_READY && cui_shortcut(sh->ui, CUI_MOD_PRIMARY, CUI_KEY_S)) bb_ds_save();
}

/* ------------------------------------------------------------------ page */
void bb_view_director(bb_shell *sh) {
    const bb_ds *d;
    float cw, vh;
    int wide;
    bb_ds_poll(sh->ui, sh->st->svc.host, sh->st->svc.jobs);
    d = bb_ds_get();
    if (d->busy || d->install_running) sh->pending_wake = sh->pending_wake > 0 && sh->pending_wake < 0.05f ? sh->pending_wake : 0.05f;
    cui_row(sh->ui, .gap = 8, .width = CUI_FILL) {
        cui_badge(sh->ui, bb_t(sh, "ds.engineering"), .tone = CUI_TONE_VIOLET);
        cui_badge(sh->ui, bb_t(sh, "ds.candidate"), .tone = CUI_TONE_NEUTRAL);
    }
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
    /* OPENING / READY: the editor */
    scene_header(sh, d);
    cw = (float)sh->width - (sh->st->sidebar_collapsed ? 72.0f : 248.0f) - 52.0f;
    wide = cw >= 1180.0f;
    /* page chrome above the editor row (header, tabs, badges, scene header) is ~212 pt; the centre column adds the
     * toolbar and the status row, which may wrap to two lines (~116 pt with gaps). The row then fits the window, and the
     * wide inspector column gets the same height as its own scroll area (independently scrollable: its panels are taller
     * than the window). */
    vh = (float)sh->height - 212.0f - 116.0f - 12.0f;
    if (vh < 300) vh = 300;
    if (!wide && vh > 520) vh = 520;
    cui_row(sh->ui, .gap = 14, .width = CUI_FILL, .align = CUI_ALIGN_START) {
        cui_column(sh->ui, .gap = 12, .width = CUI_PX(wide ? 250 : 220)) {
            bb_panel_begin_id(sh, "ds-tree", NULL, NULL);
            scene_tree(sh, d);
            bb_panel_end(sh);
            bb_panel_begin_id(sh, "ds-assets", NULL, NULL);
            packs_panel(sh, d);
            bb_panel_end(sh);
        }
        cui_column(sh->ui, .gap = 10, .width = CUI_FILL) {
            toolbar(sh, d);
            if (d->state == BB_DS_OPENING && !d->vp_tex) {
                cui_box(sh->ui, .width = CUI_FILL, .height = CUI_PX(vh), .radius = 10, .bg = bb_c(sh, BB_ROLE_ELEVATED), .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER) {
                    bb_thinking(sh, bb_t(sh, "ds.busy.open"));
                }
            } else viewport(sh, d, vh);
            status_chips(sh, d);
            if (!wide) inspector(sh, d);
        }
        if (wide) cui_column(sh->ui, .gap = 0, .width = CUI_PX(330)) {
            cui_scroll(sh->ui, .id = "ds-inspector", .width = CUI_FILL, .height = CUI_PX(vh + 116.0f), .gap = 12, .fade_edges = true) { inspector(sh, d); }
        }
    }
}
